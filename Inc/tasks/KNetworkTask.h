#pragma once

#include "KFrameQueues.h"
#include <atomic>
#include <cstdint>

#include "esp_err.h"
#include "esp_event.h"
#include "freertos/FreeRTOS.h"

namespace KDrone
{
class KNetworkTask final
{
  public:
    // ESP_OK는 Task 생성 성공을 의미하며 Wi-Fi 연결 완료는 비동기입니다.
    static esp_err_t start(const FrameQueues &queues);
    // 실행 중인 Task에 종료를 요청합니다. 자원 정리는 Task에서 수행합니다.
    static void end() noexcept;

  private:
    KNetworkTask() = delete;

    static void networkTaskFun(void *arg);
    static void wifiEvnetHandler(void *arg, esp_event_base_t eventBase, std::int32_t eventId, void *eventData) noexcept;

    static constexpr std::uint32_t kStackBytes = 4096;
    static constexpr UBaseType_t kPriority = 5;
    static std::atomic<bool> isStarted;
    static std::atomic<bool> isStopRequested;
    static FrameQueues frameQueues;
};
} // namespace KDrone
