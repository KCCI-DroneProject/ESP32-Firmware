#pragma once
#include "KFrameQueues.h"
#include "KTask.h"
#include <atomic>
namespace KDrone
{
class KCameraTask final : public KTask
{
  public:
    esp_err_t Start(const FrameQueues &queues);
    void RequestStop() override;

  private:
    static constexpr std::uint32_t K_STACK_BYTES = 4096;
    static constexpr UBaseType_t K_PRIORITY = 5;
    static constexpr BaseType_t K_CORE_ID = 1;
    void Run() override;
    // 성공하면 Queue로 소유권을 전달하고 로컬 Frame을 비웁니다.
    bool ProcessFrame(Frame &frame);

  private:
    FrameQueues frameQueues{};
    std::atomic<bool> lightSampleDue{false};
};

} // namespace KDrone
