#include "KNetworkTask.h"
#include "KNetworkManager.h"

#include "KLogger.h"
#include "KDefine.h"
#include "freertos/task.h"
#include <algorithm>
#include <cinttypes>
#include <cstring>

namespace
{
constexpr const char *K_UDP_SERVER_IP = "10.10.16.172";
constexpr std::uint16_t K_UDP_SERVER_PORT = 9900;
// 진행 중인 연결 시도와 겹치지 않도록 여유를 둔 간격입니다.
constexpr TickType_t K_WIFI_RETRY_INTERVAL = pdMS_TO_TICKS(5000);
constexpr TickType_t K_WIFI_TEST_DISCONNECT_DELAY = pdMS_TO_TICKS(10000);
} // namespace

namespace KDrone
{
esp_err_t KNetworkTask::Start(const FrameQueues &queues)
{
    if (queues.readyFrames == nullptr || queues.returnedFrames == nullptr || queues.captureEvents == nullptr)
    {
        return ESP_ERR_INVALID_ARG;
    }
    if (CheckIsStarted())
    {
        return ESP_ERR_INVALID_STATE;
    }
    frameQueues = queues;
    return StartTask("network task", K_STACK_BYTES, K_PRIORITY, K_CORE_ID);
}

esp_err_t KNetworkTask::ConstructPacket(const struct Frame &frame, struct FramePacket &outPacket,
                                        std::uint8_t chunkIndex)
{
    outPacket = {};
    const FrameMetadata &metadata = frame.metadata;
    if (frame.data == nullptr || metadata.pixelFormat != PIXFORMAT_JPEG)
    {
        return ESP_ERR_INVALID_ARG;
    }
    constexpr std::size_t K_CHUNK_CAPACITY = FramePacket::K_MAX_CHUNK_BYTES;
    constexpr std::size_t K_MAX_FRAME_SIZE = K_CHUNK_CAPACITY * FrameHeader::K_MAX_CHUNK_COUNT;
    if (metadata.payloadSize == 0 || metadata.payloadSize > K_MAX_FRAME_SIZE)
    {
        return ESP_ERR_INVALID_SIZE;
    }

    FramePacket packet{};
    FrameHeader &header = packet.header;
    const std::size_t chunkCount = 1 + (metadata.payloadSize - 1) / K_CHUNK_CAPACITY;
    if (chunkIndex >= chunkCount)
    {
        return ESP_ERR_INVALID_ARG;
    }

    const std::size_t offset = static_cast<std::size_t>(chunkIndex) * K_CHUNK_CAPACITY;
    header.frameId = static_cast<std::uint16_t>(metadata.frameId);
    header.chunkIndex = chunkIndex;
    header.chunkCount = static_cast<std::uint8_t>(chunkCount);
    header.chunkSize = static_cast<std::uint16_t>(std::min(metadata.payloadSize - offset, K_CHUNK_CAPACITY));
    // 공통 payload는 프레임 Header와 실제 JPEG 조각을 모두 포함합니다.
    packet.commonHeader.payloadSize = FrameHeader::K_SERIALIZED_SIZE + header.chunkSize;

    // JPEG를 복사하지 않고 요청한 조각의 시작 위치를 참조합니다.
    packet.data = frame.data + offset;
    outPacket = packet;
    return ESP_OK;
}

esp_err_t KNetworkTask::SerializePacket(const FramePacket &packet, std::uint8_t *buffer, std::size_t capacity,
                                        std::size_t &outSize)
{
    outSize = 0;
    const FrameHeader &header = packet.header;
    if (buffer == nullptr || packet.data == nullptr)
    {
        return ESP_ERR_INVALID_ARG;
    }
    if (header.chunkCount == 0 || header.chunkIndex >= header.chunkCount || header.chunkSize == 0 ||
        header.chunkSize > FramePacket::K_MAX_CHUNK_BYTES ||
        packet.commonHeader.payloadSize != FrameHeader::K_SERIALIZED_SIZE + header.chunkSize)
    {
        return ESP_ERR_INVALID_SIZE;
    }
    const std::size_t packetSize = KCommonHeader::K_SERIALIZED_SIZE + packet.commonHeader.payloadSize;
    if (packetSize > capacity || packetSize > FramePacket::K_MAX_DATAGRAM_BYTES)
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
    constexpr std::size_t K_JPEG_OFFSET = KCommonHeader::K_SERIALIZED_SIZE + FrameHeader::K_SERIALIZED_SIZE;
    std::memcpy(buffer + K_JPEG_OFFSET, packet.data, header.chunkSize);
    outSize = packetSize;
    return ESP_OK;
}

esp_err_t KNetworkTask::SendFrame(KNetworkManager &manager, const Frame &frame)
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
        if (CheckStopRequested() || !manager.IsUDPReady())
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

void KNetworkTask::Run()
{
    auto &manager = KNetworkManager::GetInstance();
    TickType_t lastUDPAttempt = xTaskGetTickCount();
    TickType_t lastWIFIAttempt = lastUDPAttempt - K_WIFI_RETRY_INTERVAL; // 첫 연결은 바로 시도합니다.
    const TickType_t testStartedAt = lastUDPAttempt;
    bool hasDisconnectTestRun = false;
    KLOG_INFO("network task started on core=%d", static_cast<int>(xPortGetCoreID()));
    // 카메라가 모든 프레임을 회수한 뒤에 종료를 요청해야 합니다. (순서는 KApp::Deinit이 보장)
    while (!CheckStopRequested())
    {
        // 프레임이 도착하면 송신과 버퍼 반환을 먼저 처리합니다.
        Frame frame{};
        // 단절 중에는 최대 1초씩 Blocked 상태로 대기하고, 기존 5초 주기로 연결을 재시도합니다.
        const TickType_t receiveTimeout = pdMS_TO_TICKS(manager.IsUDPReady() ? 100 : 1000);
        if (xQueueReceive(frameQueues.readyFrames, &frame, receiveTimeout) == pdTRUE)
        {
            if (!CheckStopRequested() && manager.IsUDPReady())
            {
                const auto result = SendFrame(manager, frame);
                if (result != ESP_OK)
                    KLOG_WARN("dropping frame id=%" PRIu32 ": %s", frame.metadata.frameId,
                              esp_err_to_name(result));
            }
            xQueueSend(frameQueues.returnedFrames, &frame, portMAX_DELAY);
        }
        // TODO: 카메라 대기·재개 검증이 끝나면 이 임시 단절 테스트를 제거합니다.
        // Debug에서 Task 시작 10초 이후 연결 상태일 때 한 번만 실행합니다.
        if constexpr (K_DEBUG)
        {
            const TickType_t now = xTaskGetTickCount();
            if (!CheckStopRequested() && !hasDisconnectTestRun && manager.IsWIFIConnected() &&
                now - testStartedAt >= K_WIFI_TEST_DISCONNECT_DELAY)
            {
                hasDisconnectTestRun = true;
                const esp_err_t result = manager.WIFIDisconnect();
                if (result == ESP_OK)
                {
                    // 기존 재연결 주기(5초) 동안 카메라의 대기 상태를 확인할 수 있게 합니다.
                    lastWIFIAttempt = now;
                    KLOG_WARN("test: wifi disconnect requested; reconnect attempt in 5 seconds");
                }
                else
                {
                    KLOG_WARN("test: wifi disconnect request failed: %s", esp_err_to_name(result));
                }
            }
        }
        // 수신 시간 초과 시에도 네트워크 복구와 카메라 대기 상태를 갱신합니다.
        if (!CheckStopRequested() && !manager.IsUDPReady())
        {
            // 카메라의 네트워크 준비 비트(K_NETWORK_READY_BIT)를 해제하여 새 프레임 획득을 멈추도록 요청합니다.
            // Camera Task는 송신 중이던 버퍼를 모두 회수한 뒤 xEventGroupWaitBits에서
            // Blocked 상태로 대기합니다. ESP32 전체의 Light-sleep 진입을 의미하지 않습니다.
            xEventGroupClearBits(frameQueues.captureEvents, K_NETWORK_READY_BIT);
            const auto now = xTaskGetTickCount();
            if (!manager.IsWIFIConnected() && now - lastWIFIAttempt >= K_WIFI_RETRY_INTERVAL)
            {
                lastWIFIAttempt = now;
                const esp_err_t result = manager.WIFIConnect();
                if (result != ESP_OK)
                    KLOG_WARN("wifi connect request failed: %s", esp_err_to_name(result));
            }
            if (now - lastUDPAttempt >= pdMS_TO_TICKS(1000))
            {
                lastUDPAttempt = now;
                const esp_err_t cleanupResult = manager.UDPDeinit();
                if (cleanupResult != ESP_OK)
                    KLOG_WARN("UDP cleanup failed: %s", esp_err_to_name(cleanupResult));
                if (manager.IsIPReady())
                {
                    const esp_err_t result = manager.UDPInit(K_UDP_SERVER_IP, K_UDP_SERVER_PORT);
                    if (result != ESP_OK)
                        KLOG_WARN("UDP initialization failed: %s", esp_err_to_name(result));
                }
            }
        }
        // UDP가 준비되면 K_NETWORK_READY_BIT를 설정하여 대기 중인 Camera Task가 촬영을 재개하게 합니다.
        // UDP 미준비 또는 종료 요청 상태에서는 해제하여 촬영을 대기시킵니다.
        if (!CheckStopRequested() && manager.IsUDPReady())
            xEventGroupSetBits(frameQueues.captureEvents, K_NETWORK_READY_BIT);
        else
            xEventGroupClearBits(frameQueues.captureEvents, K_NETWORK_READY_BIT);
    }
}
} // namespace KDrone
