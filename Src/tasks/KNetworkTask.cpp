#include "KNetworkTask.h"
#include "KCameraTask.h"
#include "KNetworkManager.h"

#include "esp_log.h"
#include "freertos/task.h"
#include <algorithm>
#include <cinttypes>
#include <cstring>

namespace
{
constexpr const char *kNetworkTaskTag = "KNetworkTask";
constexpr const char *kUDPServerIp = "10.10.16.172";
constexpr std::uint16_t kUDPServerPort = 9900;
} // namespace

namespace KDrone
{
std::atomic<bool> KNetworkTask::isStarted{false};
std::atomic<bool> KNetworkTask::isStopRequested{false};
FrameQueues KNetworkTask::frameQueues{};
std::array<std::uint8_t, FramePacket::kMaxDatagramBytes> KNetworkTask::txBuffer{};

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
    const BaseType_t result =
        xTaskCreatePinnedToCore(networkTaskFun, "network task", kStackBytes, nullptr, kPriority, nullptr, kCoreId);
    if (result != pdPASS)
    {
        isStarted.store(false);
        ESP_LOGE(kNetworkTaskTag, "failed to create network task");
        return ESP_ERR_NO_MEM;
    }

    return ESP_OK;
}

void KNetworkTask::end() noexcept { isStopRequested.store(true); }

esp_err_t KNetworkTask::constructPacket(const struct Frame &frame, struct FramePacket &outPacket,
                                        std::uint8_t chunkIndex) noexcept
{
    outPacket = {};
    const FrameMetadata &metadata = frame.metadata;
    if (frame.data == nullptr || metadata.pixelFormat != PIXFORMAT_JPEG)
    {
        return ESP_ERR_INVALID_ARG;
    }
    constexpr std::size_t chunkCapacity = FramePacket::kMaxChunkBytes;
    constexpr std::size_t maxFrameSize = chunkCapacity * FrameHeader::kMaxChunkCount;
    if (metadata.payloadSize == 0 || metadata.payloadSize > maxFrameSize)
    {
        return ESP_ERR_INVALID_SIZE;
    }

    FramePacket packet{};
    FrameHeader &header = packet.header;
    const std::size_t chunkCount = 1 + (metadata.payloadSize - 1) / chunkCapacity;
    if (chunkIndex >= chunkCount)
    {
        return ESP_ERR_INVALID_ARG;
    }

    const std::size_t offset = static_cast<std::size_t>(chunkIndex) * chunkCapacity;
    header.frameId = static_cast<std::uint16_t>(metadata.frameId);
    header.chunkIndex = chunkIndex;
    header.chunkCount = static_cast<std::uint8_t>(chunkCount);
    header.chunkSize = static_cast<std::uint16_t>(std::min(metadata.payloadSize - offset, chunkCapacity));
    // 공통 payload는 프레임 Header와 실제 JPEG 조각을 모두 포함합니다.
    packet.commonHeader.payloadSize = FrameHeader::kSerializedSize + header.chunkSize;

    // JPEG를 복사하지 않고 요청한 조각의 시작 위치를 참조합니다.
    packet.data = frame.data + offset;
    outPacket = packet;
    return ESP_OK;
}

esp_err_t KNetworkTask::serializePacket(const FramePacket &packet, std::uint8_t *buffer, std::size_t capacity,
                                        std::size_t &outSize) noexcept
{
    outSize = 0;
    const FrameHeader &header = packet.header;
    if (buffer == nullptr || packet.data == nullptr)
    {
        return ESP_ERR_INVALID_ARG;
    }
    if (header.chunkCount == 0 || header.chunkIndex >= header.chunkCount || header.chunkSize == 0 ||
        header.chunkSize > FramePacket::kMaxChunkBytes ||
        packet.commonHeader.payloadSize != FrameHeader::kSerializedSize + header.chunkSize)
    {
        return ESP_ERR_INVALID_SIZE;
    }
    const std::size_t packetSize = KCommonHeader::kSerializedSize + packet.commonHeader.payloadSize;
    if (packetSize > capacity || packetSize > FramePacket::kMaxDatagramBytes)
    {
        return ESP_ERR_INVALID_SIZE;
    }

    const auto write16 = [buffer](std::size_t offset, std::uint16_t value)
    {
        buffer[offset] = static_cast<std::uint8_t>(value >> 8);
        buffer[offset + 1] = static_cast<std::uint8_t>(value);
    };
    write16(0, packet.commonHeader.magic);
    write16(2, packet.commonHeader.messageId);
    const std::uint32_t payloadSize = packet.commonHeader.payloadSize;
    buffer[4] = static_cast<std::uint8_t>(payloadSize >> 24);
    buffer[5] = static_cast<std::uint8_t>(payloadSize >> 16);
    buffer[6] = static_cast<std::uint8_t>(payloadSize >> 8);
    buffer[7] = static_cast<std::uint8_t>(payloadSize);
    write16(8, header.frameId);
    buffer[10] = header.chunkIndex;
    buffer[11] = header.chunkCount;
    write16(12, header.chunkSize);
    constexpr std::size_t jpegOffset = KCommonHeader::kSerializedSize + FrameHeader::kSerializedSize;
    std::memcpy(buffer + jpegOffset, packet.data, header.chunkSize);
    outSize = packetSize;
    return ESP_OK;
}

esp_err_t KNetworkTask::sendFrame(KNetworkManager &manager, const Frame &frame) noexcept
{
    FramePacket packet{};
    esp_err_t result = constructPacket(frame, packet);
    if (result != ESP_OK)
    {
        return result;
    }
    const std::uint8_t chunkCount = packet.header.chunkCount;
    for (std::uint8_t index = 0; index < chunkCount; ++index)
    {
        if (isStopRequested.load() || !manager.isUDPReady())
        {
            return ESP_ERR_INVALID_STATE;
        }
        if (index != 0)
        {
            result = constructPacket(frame, packet, index);
            if (result != ESP_OK)
            {
                return result;
            }
        }
        std::size_t packetSize = 0;
        result = serializePacket(packet, txBuffer.data(), txBuffer.size(), packetSize);
        if (result != ESP_OK)
        {
            return result;
        }
        result = manager.Send(txBuffer.data(), packetSize);
        if (result != ESP_OK)
        {
            // 일부 조각만 보낸 프레임은 수신 측에서 시간 초과 후 폐기합니다.
            return result;
        }
    }
    ESP_LOGD(kNetworkTaskTag, "frame sent: id=%" PRIu32 " bytes=%zu chunks=%u", frame.metadata.frameId,
             frame.metadata.payloadSize, static_cast<unsigned>(chunkCount));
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
                ESP_LOGI(kNetworkTaskTag, "network task started on core=%d", static_cast<int>(xPortGetCoreID()));
                bool cameraStartAttempted = false;
                bool ownsCameraTask = false;
                bool udpInitAttempted = false;
                TickType_t lastUDPInitAt = 0;
                const auto receiveAndReturnFrame = [&](TickType_t timeout)
                {
                    Frame frame{};
                    if (xQueueReceive(queues.readyFrames, &frame, timeout) != pdTRUE)
                    {
                        return;
                    }
                    if (!isStopRequested.load() && manager.isUDPReady())
                    {
                        const esp_err_t sendResult = sendFrame(manager, frame);
                        if (sendResult != ESP_OK)
                        {
                            ESP_LOGW(kNetworkTaskTag, "dropping frame id=%" PRIu32 ": %s", frame.metadata.frameId,
                                     esp_err_to_name(sendResult));
                        }
                    }
                    else
                    {
                        ESP_LOGD(kNetworkTaskTag, "returning frame without sending: id=%" PRIu32,
                                 frame.metadata.frameId);
                    }

                    // 반환 Queue 길이는 전체 버퍼 수와 같아서 반환 정보를 버리지 않습니다.
                    xQueueSend(queues.returnedFrames, &frame, portMAX_DELAY);
                };

                while (!isStopRequested.load())
                {
                    if (!manager.isUDPReady())
                    {
                        // IP가 준비되지 않았으면 소켓을 Task 안에서 정리합니다.
                        manager.UDPDeinit();
                        if (manager.isIPReady())
                        {
                            const TickType_t now = xTaskGetTickCount();
                            if (!udpInitAttempted ||
                                static_cast<TickType_t>(now - lastUDPInitAt) >= pdMS_TO_TICKS(1000))
                            {
                                udpInitAttempted = true;
                                lastUDPInitAt = now;
                                const esp_err_t udpResult = manager.UDPInit(kUDPServerIp, kUDPServerPort);
                                if (udpResult != ESP_OK)
                                {
                                    ESP_LOGW(kNetworkTaskTag, "failed to initialize UDP: %s",
                                             esp_err_to_name(udpResult));
                                }
                            }
                        }
                        else
                        {
                            udpInitAttempted = false;
                        }
                    }
                    if (manager.isUDPReady())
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

                const esp_err_t udpCleanupResult = manager.UDPDeinit();
                if (udpCleanupResult != ESP_OK)
                {
                    ESP_LOGW(kNetworkTaskTag, "failed to deinitialize UDP: %s", esp_err_to_name(udpCleanupResult));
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
