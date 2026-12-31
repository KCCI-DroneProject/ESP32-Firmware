#include "KNetworkTask.h"
#include "KFrameSplitter.h"
#include "KNetworkManager.h"

#include "KLogger.h"
#include "freertos/task.h"
#include <cinttypes>
#include <cstddef>
#include <span>

namespace
{
const char *K_WIFI_SSID = "kcci603";
const char *K_WIFI_PASSWORD = "@kcci603!";
constexpr const char *K_UDP_SERVER_IP = "10.10.16.172";
constexpr std::uint16_t K_UDP_SERVER_PORT = 9900;
// 진행 중인 연결 시도와 겹치지 않도록 여유를 둔 간격입니다.
constexpr TickType_t K_WIFI_RETRY_INTERVAL = pdMS_TO_TICKS(5000);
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

esp_err_t KNetworkTask::SendFrame(KNetworkManager &manager, const Frame &frame)
{
    const FrameMetadata &metadata = frame.metadata;
    if (frame.data == nullptr || metadata.pixelFormat != PIXFORMAT_JPEG)
    {
        return ESP_ERR_INVALID_ARG;
    }

    // JPEG를 복사하지 않고 참조하므로 프레임을 반환하기 전에 전송을 끝냅니다.
    const KFrameSplitter splitter(KDevice::PI5, static_cast<std::uint16_t>(metadata.frameId),
                                  std::span<const std::uint8_t>(frame.data, metadata.payloadSize));
    const std::uint8_t chunkCount = splitter.GetChunkCount();
    if (chunkCount == 0)
    {
        return ESP_ERR_INVALID_SIZE;
    }

    for (std::uint8_t index = 0; index < chunkCount; ++index)
    {
        if (CheckStopRequested() || !manager.IsUDPReady())
        {
            return ESP_ERR_INVALID_STATE;
        }
        const std::size_t packetSize = splitter.WritePacket(index, txBuffer);
        if (packetSize == 0)
        {
            return ESP_ERR_INVALID_SIZE;
        }
        const esp_err_t result = manager.Send(txBuffer.data(), packetSize);
        if (result != ESP_OK)
        {
            // 일부 조각만 보낸 프레임은 수신 측에서 시간 초과 후 폐기합니다.
            return result;
        }
    }
    KLOG_DEBUG("frame sent: id=%" PRIu32 " bytes=%zu chunks=%u", metadata.frameId, metadata.payloadSize,
               static_cast<unsigned>(chunkCount));
    return ESP_OK;
}

void KNetworkTask::Run()
{
    auto &manager = KNetworkManager::GetInstance();
    TickType_t lastUDPAttempt = xTaskGetTickCount();
    TickType_t lastWIFIAttempt = lastUDPAttempt - K_WIFI_RETRY_INTERVAL; // 첫 연결은 바로 시도합니다.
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
                const esp_err_t result = manager.WIFIConnect(K_WIFI_SSID, K_WIFI_PASSWORD);
                if (result != ESP_OK)
                    KLOG_WARN("wifi connect request failed: %s", esp_err_to_name(result));
            }
            // 최초 소켓 생성 실패만 재시도합니다. 재연결 시에는 기존 FD와 목적지를 사용합니다.
            if (!manager.HasUDPSocket() && manager.IsIPReady() &&
                now - lastUDPAttempt >= pdMS_TO_TICKS(1000))
            {
                lastUDPAttempt = now;
                const esp_err_t result = manager.UDPInit(K_UDP_SERVER_IP, K_UDP_SERVER_PORT);
                if (result != ESP_OK)
                    KLOG_WARN("UDP initialization failed: %s", esp_err_to_name(result));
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
