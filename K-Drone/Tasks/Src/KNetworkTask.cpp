#include "KNetworkTask.h"
#include "KNetworkManager.h"

#include "KLogger.h"
#include "freertos/task.h"
#include <algorithm>
#include <cinttypes>
#include <cstring>

namespace
{
constexpr const char *kUDPServerIp = "10.10.16.172";
constexpr std::uint16_t kUDPServerPort = 9900;
} // namespace

namespace KDrone
{
esp_err_t KNetworkTask::Start(const FrameQueues &queues)
{
    if (!KNetworkManager::GetInstance().IsUDPReady())
        return ESP_ERR_INVALID_STATE;
    if (queues.readyFrames == nullptr || queues.returnedFrames == nullptr || queues.captureEvents == nullptr)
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
        xTaskCreatePinnedToCore(NetworkTaskFun, "network task", kStackBytes, this, kPriority, nullptr, kCoreId);
    if (result != pdPASS)
    {
        isStarted.store(false);
        KLOG_ERROR("failed to create network task");
        return ESP_ERR_NO_MEM;
    }

    return ESP_OK;
}

void KNetworkTask::End() noexcept { isStopRequested.store(true); }

esp_err_t KNetworkTask::ConstructPacket(const struct Frame &frame, struct FramePacket &outPacket,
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

esp_err_t KNetworkTask::SerializePacket(const FramePacket &packet, std::uint8_t *buffer, std::size_t capacity,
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

esp_err_t KNetworkTask::SendFrame(KNetworkManager &manager, const Frame &frame) noexcept
{
    FramePacket packet{};
    esp_err_t result = ConstructPacket(frame, packet);
    if (result != ESP_OK)
    {
        return result;
    }
    const std::uint8_t chunkCount = packet.header.chunkCount;
    for (std::uint8_t index = 0; index < chunkCount; ++index)
    {
        if (isStopRequested.load() || !manager.IsUDPReady())
        {
            return ESP_ERR_INVALID_STATE;
        }
        if (index != 0)
        {
            result = ConstructPacket(frame, packet, index);
            if (result != ESP_OK)
            {
                return result;
            }
        }
        std::size_t packetSize = 0;
        result = SerializePacket(packet, txBuffer.data(), txBuffer.size(), packetSize);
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
    KLOG_DEBUG("frame sent: id=%" PRIu32 " bytes=%zu chunks=%u", frame.metadata.frameId,
               frame.metadata.payloadSize, static_cast<unsigned>(chunkCount));
    return ESP_OK;
}

esp_err_t KNetworkTask::InitNetwork()
{
    if (isStarted.load())
        return ESP_ERR_INVALID_STATE;
    auto &manager = KNetworkManager::GetInstance();
    // Init 내부에서 기존 SSID/password로 SetWIFIConfig를 호출합니다.
    esp_err_t result = manager.Init();
    if (result == ESP_OK)
        result = manager.WIFIConnect();
    const TickType_t startedAt = xTaskGetTickCount();
    while (result == ESP_OK && !manager.IsIPReady())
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
        DeinitNetwork();
    return result;
}

esp_err_t KNetworkTask::DeinitNetwork()
{
    if (isStarted.load())
        return ESP_ERR_INVALID_STATE;
    auto &manager = KNetworkManager::GetInstance();
    const auto udpResult = manager.UDPDeinit();
    const auto wifiResult = manager.Deinit();
    return udpResult != ESP_OK ? udpResult : wifiResult;
}

bool KNetworkTask::CheckIsStarted() const noexcept { return isStarted.load(); }
bool KNetworkTask::CheckStopRequested() const noexcept { return isStopRequested.load(); }

void KNetworkTask::NetworkTaskFun(void *arg)
{
    KNetworkTask &task = *static_cast<KNetworkTask *>(arg);
    task.Run();
    task.isStarted.store(false);
    vTaskDelete(nullptr);
}

void KNetworkTask::Run()
{
    auto &manager = KNetworkManager::GetInstance();
    TickType_t lastUDPAttempt = xTaskGetTickCount();
    KLOG_INFO("network task started on core=%d", static_cast<int>(xPortGetCoreID()));
    // 카메라가 모든 프레임을 회수한 뒤에 종료를 요청해야 합니다. (순서는 KApp::Deinit이 보장)
    while (!isStopRequested.load())
    {
        // 프레임이 도착하면 송신과 버퍼 반환을 먼저 처리합니다.
        Frame frame{};
        if (xQueueReceive(frameQueues.readyFrames, &frame, pdMS_TO_TICKS(100)) == pdTRUE)
        {
            if (!isStopRequested.load() && manager.IsUDPReady())
            {
                const auto result = SendFrame(manager, frame);
                if (result != ESP_OK)
                    KLOG_WARN("dropping frame id=%" PRIu32 ": %s", frame.metadata.frameId,
                              esp_err_to_name(result));
            }
            xQueueSend(frameQueues.returnedFrames, &frame, portMAX_DELAY);
        }
        // 수신 시간 초과 시에도 네트워크 복구와 카메라 대기 상태를 갱신합니다.
        if (!isStopRequested.load() && !manager.IsUDPReady())
        {
            // 카메라의 네트워크 준비 비트(NETWORK_READY_BIT)를 해제하여 새 프레임 획득을 멈추도록 요청합니다.
            // Camera Task는 송신 중이던 버퍼를 모두 회수한 뒤 xEventGroupWaitBits에서
            // Blocked 상태로 대기합니다. ESP32 전체의 Light-sleep 진입을 의미하지 않습니다.
            xEventGroupClearBits(frameQueues.captureEvents, NETWORK_READY_BIT);
            const auto now = xTaskGetTickCount();
            if (now - lastUDPAttempt >= pdMS_TO_TICKS(1000))
            {
                lastUDPAttempt = now;
                manager.UDPDeinit();
                if (manager.IsIPReady())
                    manager.UDPInit(kUDPServerIp, kUDPServerPort);
            }
        }
        // UDP가 준비되면 NETWORK_READY_BIT를 설정하여 대기 중인 Camera Task가 촬영을 재개하게 합니다.
        // UDP 미준비 또는 종료 요청 상태에서는 해제하여 촬영을 대기시킵니다.
        if (!isStopRequested.load() && manager.IsUDPReady())
            xEventGroupSetBits(frameQueues.captureEvents, NETWORK_READY_BIT);
        else
            xEventGroupClearBits(frameQueues.captureEvents, NETWORK_READY_BIT);
    }
}
} // namespace KDrone
