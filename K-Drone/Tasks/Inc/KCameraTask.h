#pragma once
#include "KFrameQueues.h"
#include <atomic>
#include "freertos/event_groups.h"
namespace KDrone
{
constexpr const char *kCameraTaskTag = "KCameraTask";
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

    esp_err_t initCamera();
    esp_err_t deInitCamera();
    static esp_err_t start(const FrameQueues &queues);
    void requestStop() noexcept;
    void setNetworkReady(bool ready) noexcept;
    bool checkIsRunning() const noexcept;
    bool checkIsStarted() const noexcept;
    static KCameraTask &getInstance()
    {
        static KCameraTask task;
        return task;
    }

  private:
    static constexpr BaseType_t kCoreId = 1;
    static void taskEntry(void *arg);
    void run();
    void initConfig(const camera_config_t &config);
    // 성공하면 Queue로 소유권을 전달하고 로컬 Frame을 비웁니다.
    bool processFrame(Frame &frame) noexcept;

  private:
    EventGroupHandle_t captureEvents = nullptr;
    camera_config_t cameraConfig{};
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
