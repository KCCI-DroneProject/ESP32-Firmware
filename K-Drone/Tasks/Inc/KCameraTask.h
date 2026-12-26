#pragma once
#include "KFrameQueues.h"
#include <atomic>
namespace KDrone
{
constexpr const uint32_t kStackBytes = 4096;
constexpr UBaseType_t kPriority = 5;

class KCameraTask final
{
  public:
    explicit KCameraTask() = default;
    ~KCameraTask() = default;
    KCameraTask(const KCameraTask &) = delete;
    KCameraTask(KCameraTask &&) = delete;
    KCameraTask &operator=(const KCameraTask &) = delete;
    KCameraTask &operator=(KCameraTask &&) = delete;

    esp_err_t InitCamera();
    esp_err_t DeinitCamera();
    esp_err_t Start(const FrameQueues &queues);
    void RequestStop() noexcept;
    bool CheckIsRunning() const noexcept { return isRunning.load(); }
    bool CheckIsStarted() const noexcept { return isStarted.load(); }

  private:
    static constexpr BaseType_t kCoreId = 1;
    static void TaskEntry(void *arg);
    void Run();
    // 성공하면 Queue로 소유권을 전달하고 로컬 Frame을 비웁니다.
    bool ProcessFrame(Frame &frame) noexcept;

  private:
    FrameQueues frameQueues{};
    std::atomic<bool> lightSampleDue{false};
    std::atomic<bool> isStarted{false};
    std::atomic<bool> isRunning{false};
    std::atomic<bool> isStopRequested{false};
};

} // namespace KDrone
