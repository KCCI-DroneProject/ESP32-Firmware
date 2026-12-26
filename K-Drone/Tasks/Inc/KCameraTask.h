#pragma once
#include "KFrameQueues.h"
#include <atomic>
#include "freertos/event_groups.h"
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
    static esp_err_t Start(const FrameQueues &queues);
    void RequestStop() noexcept;
    void SetNetworkReady(bool ready) noexcept;
    bool CheckIsRunning() const noexcept;
    bool CheckIsStarted() const noexcept;
    static KCameraTask &GetInstance()
    {
        static KCameraTask task;
        return task;
    }

  private:
    static constexpr BaseType_t kCoreId = 1;
    static void TaskEntry(void *arg);
    void Run();
    // 성공하면 Queue로 소유권을 전달하고 로컬 Frame을 비웁니다.
    bool ProcessFrame(Frame &frame) noexcept;

  private:
    EventGroupHandle_t captureEvents = nullptr;
    FrameQueues frameQueues{};
    std::atomic<bool> lightSampleDue{false};
    std::atomic<bool> isStarted{false};
    std::atomic<bool> isRunning{false};
    std::atomic<bool> isStopRequested{false};
};

typedef struct argType_t
{
    KCameraTask task;
    camera_config_t config;
} argType;

} // namespace KDrone
