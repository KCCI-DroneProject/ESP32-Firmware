#include "KNetworkTask.h"
#include "KCameraTask.h"
#include "KNetworkManager.h"

#include "esp_log.h"
#include "esp_rom_crc.h"
#include "freertos/task.h"
#include <algorithm>
#include <cinttypes>
#include <limits>

namespace
{
constexpr const char *kNetworkTaskTag = "KNetworkTask";
}

namespace KDrone
{
std::atomic<bool> KNetworkTask::isStarted{false};
std::atomic<bool> KNetworkTask::isStopRequested{false};
FrameQueues KNetworkTask::frameQueues{};

esp_err_t KNetworkTask::start(const FrameQueues &queues)
{
    if (queues.readyFrames == nullptr || queues.returnedFrames == nullptr)
    {
        return ESP_ERR_INVALID_ARG;
    }
    if (isStarted.exchange(true))
    {
        return ESP_ERR_INVALID_STATE;
    }

    isStopRequested.store(false);
    frameQueues = queues;
    const BaseType_t result = xTaskCreate(networkTaskFun, "network task", kStackBytes, nullptr, kPriority, nullptr);
    if (result != pdPASS)
    {
        isStarted.store(false);
        ESP_LOGE(kNetworkTaskTag, "failed to create network task");
        return ESP_ERR_NO_MEM;
    }

    return ESP_OK;
}

void KNetworkTask::end() noexcept { isStopRequested.store(true); }

esp_err_t KNetworkTask::crc32(const Frame &frame, std::uint32_t &outCrc32) noexcept
{
    outCrc32 = 0;
    if (frame.data == nullptr || frame.metadata.pixelFormat != PIXFORMAT_JPEG)
    {
        return ESP_ERR_INVALID_ARG;
    }
    if (frame.metadata.payloadSize == 0 || frame.metadata.payloadSize > std::numeric_limits<std::uint32_t>::max())
    {
        return ESP_ERR_INVALID_SIZE;
    }

    // 이 API는 시작과 끝의 반전을 내부에서 처리하므로 초기 인자는 0입니다.
    // JPEG 원본 바이트에 대해 프레임당 한 번 계산하며 Header는 포함하지 않습니다.
    outCrc32 = esp_rom_crc32_le(0, frame.data, static_cast<std::uint32_t>(frame.metadata.payloadSize));
    return ESP_OK;
}

esp_err_t KNetworkTask::constructPacket(const struct Frame &frame, struct FramePacket &outPacket) noexcept
{
    outPacket = {};
    const FrameMetadata &metadata = frame.metadata;
    if (frame.data == nullptr || metadata.pixelFormat != PIXFORMAT_JPEG || metadata.accquiredAtUs < 0)
    {
        return ESP_ERR_INVALID_ARG;
    }
    if (metadata.payloadSize == 0 || metadata.payloadSize > std::numeric_limits<std::uint32_t>::max())
    {
        return ESP_ERR_INVALID_SIZE;
    }

    FramePacket packet{};
    FrameHeader &header = packet.header;
    const std::size_t chunkSize = header.chunkSize;
    if (chunkSize == 0)
    {
        return ESP_ERR_INVALID_SIZE;
    }
    const std::size_t chunkCount = 1 + (metadata.payloadSize - 1) / chunkSize;
    if (chunkCount > std::numeric_limits<std::uint16_t>::max())
    {
        return ESP_ERR_INVALID_SIZE;
    }

    header.headerSize = FrameHeader::kSerializedSize;
    header.frameId = metadata.frameId;
    header.timestampUs = static_cast<std::uint64_t>(metadata.accquiredAtUs);
    header.frameSize = static_cast<std::uint32_t>(metadata.payloadSize);
    header.chunkIndex = 0;
    header.chunkCount = static_cast<std::uint16_t>(chunkCount);
    header.payloadSize = static_cast<std::uint16_t>(std::min(metadata.payloadSize, chunkSize));

    // 픽셀 형식을 검사했으므로 codec은 FrameHeader 기본값인 JPEG(1)을 사용합니다.
    // streamId는 Frame에 없으므로 기본값 0을 유지합니다. 세션 생성 시 별도로 설정해야 합니다.
    const esp_err_t result = crc32(frame, header.frameCrc32);
    if (result != ESP_OK)
    {
        return result;
    }

    // JPEG를 복사하지 않고 첫 조각의 시작 위치를 참조합니다.
    packet.data = frame.data;
    outPacket = packet;
    return ESP_OK;
}

void KNetworkTask::wifiEvnetHandler(void *arg, esp_event_base_t eventBase, std::int32_t eventId,
                                    void *eventData) noexcept
{
    if (arg == nullptr)
    {
        return;
    }

    KNetworkManager &manager = *static_cast<KNetworkManager *>(arg);
    manager.handleWIFIEvent(eventBase, eventId, eventData);
}

void KNetworkTask::networkTaskFun(void *arg)
{
    (void)arg;

    {
        KNetworkManager &manager = KNetworkManager::getInstance();
        const FrameQueues queues = frameQueues;
        KCameraTask &cameraTask = KCameraTask::getInstance();
        const esp_err_t initResult = manager.WIFIInit(&KNetworkTask::wifiEvnetHandler);
        if (initResult != ESP_OK)
        {
            ESP_LOGE(kNetworkTaskTag, "failed to initialize wifi: %s", esp_err_to_name(initResult));
        }
        else
        {
            const esp_err_t connectResult = manager.WIFIConnect();
            if (connectResult != ESP_OK)
            {
                ESP_LOGE(kNetworkTaskTag, "failed to request wifi connection: %s", esp_err_to_name(connectResult));
            }
            else
            {
                ESP_LOGI(kNetworkTaskTag, "network task started");
                bool cameraStartAttempted = false;
                bool ownsCameraTask = false;
                const auto receiveAndReturnFrame = [&](TickType_t timeout)
                {
                    Frame frame{};
                    if (xQueueReceive(queues.readyFrames, &frame, timeout) != pdTRUE)
                    {
                        return;
                    }
                    if (manager.isWIFIConnected())
                    {
                        FramePacket packet{};
                        const esp_err_t packetResult = constructPacket(frame, packet);
                        if (packetResult == ESP_OK)
                        {
                            ESP_LOGI(kNetworkTaskTag,
                                     "frame packet prepared: id=%" PRIu32 " size=%" PRIu32
                                     " chunks=%u crc32=%08" PRIX32,
                                     packet.header.frameId, packet.header.frameSize,
                                     static_cast<unsigned>(packet.header.chunkCount), packet.header.frameCrc32);
                            // 추후 이 위치에서 세션 ID 설정, 나머지 조각 구성, 직렬화 및 UDP 송신을 수행합니다.
                            // 모든 조각의 데이터 사용이 끝난 뒤에만 아래 프레임 반환을 수행합니다.
                        }
                        else
                        {
                            ESP_LOGW(kNetworkTaskTag, "failed to construct frame packet: %s",
                                     esp_err_to_name(packetResult));
                        }
                    }
                    else
                    {
                        ESP_LOGW(kNetworkTaskTag, "dropping frame while wifi is disconnected: id=%" PRIu32,
                                 frame.metadata.frameId);
                    }

                    // 반환 Queue 길이는 전체 버퍼 수와 같아서 반환 정보를 버리지 않습니다.
                    xQueueSend(queues.returnedFrames, &frame, portMAX_DELAY);
                };

                while (!isStopRequested.load())
                {
                    if (manager.isWIFIConnected())
                    {
                        if (!cameraStartAttempted && !cameraTask.checkIsStarted())
                        {
                            const esp_err_t cameraResult = KCameraTask::start(queues);
                            cameraStartAttempted = true;
                            if (cameraResult == ESP_OK)
                            {
                                ownsCameraTask = true;
                            }
                            else
                            {
                                ESP_LOGE(kNetworkTaskTag, "failed to start camera task: %s",
                                         esp_err_to_name(cameraResult));
                            }
                        }
                    }
                    else
                    {
                        if (ownsCameraTask)
                        {
                            cameraTask.requestStop();
                        }
                        cameraStartAttempted = false;
                    }

                    receiveAndReturnFrame(pdMS_TO_TICKS(100));
                }

                if (ownsCameraTask)
                {
                    cameraTask.requestStop();
                    // 카메라가 종료될 때까지 대기 프레임도 계속 반환하여 교착을 방지합니다.
                    while (cameraTask.checkIsStarted())
                    {
                        receiveAndReturnFrame(pdMS_TO_TICKS(100));
                    }
                }
            }

            const esp_err_t cleanupResult = manager.WIFIDeinit();
            if (cleanupResult != ESP_OK)
            {
                ESP_LOGE(kNetworkTaskTag, "failed to deinitialize wifi: %s", esp_err_to_name(cleanupResult));
            }
        }
    }

    isStarted.store(false);
    vTaskDelete(nullptr);
}
} // namespace KDrone
