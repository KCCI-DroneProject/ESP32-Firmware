#pragma once

#include <atomic>
#include <cstdint>

#include "esp_err.h"
#include "freertos/FreeRTOS.h"

namespace KDrone
{
// FreeRTOS Task의 생성과 시작·종료 상태를 관리합니다. 상속한 클래스는 Run()에 작업 루프를 구현합니다.
class KTask
{
  public:
    KTask() = default;
    virtual ~KTask() = default;
    KTask(const KTask &) = delete;
    KTask &operator=(const KTask &) = delete;

    // 종료를 요청만 합니다. 실제로 끝났는지는 CheckIsStarted()로 확인합니다.
    virtual void RequestStop() noexcept { isStopRequested.store(true); }
    bool CheckIsStarted() const noexcept { return isStarted.load(); }
    bool CheckStopRequested() const noexcept { return isStopRequested.load(); }

  protected:
    esp_err_t StartTask(const char *name, std::uint32_t stackBytes, UBaseType_t priority, BaseType_t coreId);
    virtual void Run() = 0;

  private:
    static void TaskEntry(void *arg);

    std::atomic<bool> isStarted{false};
    std::atomic<bool> isStopRequested{false};
};
} // namespace KDrone
