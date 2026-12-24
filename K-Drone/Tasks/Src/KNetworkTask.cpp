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
    if (!KNetworkManager::getInstance().isUDPReady())
        return ESP_ERR_INVALID_STATE;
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

esp_err_t KNetworkTask::initNetwork()
{
    if (isStarted.load())
        return ESP_ERR_INVALID_STATE;
    auto &manager = KNetworkManager::getInstance();
    // WIFIInit 내부에서 기존 SSID/password로 setWIFIConfig를 호출합니다.
    esp_err_t result = manager.WIFIInit(&KNetworkTask::wifiEvnetHandler);
    if (result == ESP_OK)
        result = manager.WIFIConnect();
    const TickType_t startedAt = xTaskGetTickCount();
    while (result == ESP_OK && !manager.isIPReady())
    {
        if (xTaskGetTickCount() - startedAt >= pdMS_TO_TICKS(15000))
        {
            result = ESP_ERR_TIMEOUT;
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    if (result == ESP_OK)
        result = manager.UDPInit(kUDPServerIp, kUDPServerPort);
    if (result != ESP_OK)
        deInitNetwork();
    return result;
}

esp_err_t KNetworkTask::deInitNetwork()
{
    if (isStarted.load())
        return ESP_ERR_INVALID_STATE;
    auto &manager = KNetworkManager::getInstance();
    const auto udpResult = manager.UDPDeinit();
    const auto wifiResult = manager.WIFIDeinit();
    return udpResult != ESP_OK ? udpResult : wifiResult;
}

bool KNetworkTask::checkIsStarted() noexcept { return isStarted.load(); }
bool KNetworkTask::checkStopRequested() noexcept { return isStopRequested.load(); }

void KNetworkTask::networkTaskFun(void *arg)
{
    (void)arg;
    auto &manager = KNetworkManager::getInstance();
    auto &cameraTask = KCameraTask::getInstance();
    TickType_t lastUDPAttempt = xTaskGetTickCount();
    ESP_LOGI(kNetworkTaskTag, "network task started on core=%d", static_cast<int>(xPortGetCoreID()));
    // 종료 요청 후에도 카메라가 모든 프레임을 회수할 때까지 반환 Queue를 처리합니다.
    while (!isStopRequested.load() || cameraTask.checkIsStarted())
    {
        // 프레임이 도착하면 송신과 버퍼 반환을 먼저 처리합니다.
        Frame frame{};
        if (xQueueReceive(frameQueues.readyFrames, &frame, pdMS_TO_TICKS(100)) == pdTRUE)
        {
            if (!isStopRequested.load() && manager.isUDPReady())
            {
                const auto result = sendFrame(manager, frame);
                if (result != ESP_OK)
                    ESP_LOGW(kNetworkTaskTag, "dropping frame id=%" PRIu32 ": %s",
                             frame.metadata.frameId, esp_err_to_name(result));
            }
            xQueueSend(frameQueues.returnedFrames, &frame, portMAX_DELAY);
        }
        // 수신 시간 초과 시에도 네트워크 복구와 카메라 대기 상태를 갱신합니다.
        if (!isStopRequested.load() && !manager.isUDPReady())
        {
            // 카메라의 네트워크 준비 비트(BIT0)를 해제하여 새 프레임 획득을 멈추도록 요청합니다.
            // Camera Task는 송신 중이던 버퍼를 모두 회수한 뒤 xEventGroupWaitBits에서
            // Blocked 상태로 대기합니다. ESP32 전체의 Light-sleep 진입을 의미하지 않습니다.
            cameraTask.setNetworkReady(false);
            const auto now = xTaskGetTickCount();
            if (now - lastUDPAttempt >= pdMS_TO_TICKS(1000))
            {
                lastUDPAttempt = now;
                manager.UDPDeinit();
                if (manager.isIPReady())
                    manager.UDPInit(kUDPServerIp, kUDPServerPort);
            }
        }
        // UDP가 준비되면 BIT0를 설정하여 대기 중인 Camera Task가 촬영을 재개하게 합니다.
        // UDP 미준비 또는 종료 요청 상태에서는 BIT0를 해제하여 촬영을 대기시킵니다.
        cameraTask.setNetworkReady(!isStopRequested.load() && manager.isUDPReady());

    }
    isStarted.store(false);
    vTaskDelete(nullptr);
}
} // namespace KDrone
