#pragma once
#include "KFrameQueues.h"
#include "KTask.h"
#include <atomic>
namespace KDrone
{
constexpr const uint32_t kStackBytes = 4096;
constexpr UBaseType_t kPriority = 5;

class KCameraTask final : public KTask
{
  public:
    esp_err_t Start(const FrameQueues &queues);
    void RequestStop() noexcept override;

  private:
    static constexpr BaseType_t kCoreId = 1;
    void Run() override;
    // 성공하면 Queue로 소유권을 전달하고 로컬 Frame을 비웁니다.
    bool ProcessFrame(Frame &frame) noexcept;

  private:
    FrameQueues frameQueues{};
    std::atomic<bool> lightSampleDue{false};
};

} // namespace KDrone
