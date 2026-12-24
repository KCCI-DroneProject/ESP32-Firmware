#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "esp_camera.h"
#include "KLightSensor.h"
#include "KIrControl.h"

#include "esp_err.h"
/* KCameraTask 하나에서 순차적으로 호출합니다. 드라이버를 외부에서 해제하지 않습니다. */
struct FrameMetadata
{
    std::uint32_t frameId = 0;
    std::int64_t accquiredAtUs = 0;
    std::size_t width = 0;
    std::size_t height = 0;
    std::size_t payloadSize = 0;
    pixformat_t pixelFormat = PIXFORMAT_JPEG;
};

struct Frame
{
    // releaseFrame(frame) 이후에는 data와 bufferHandle을 사용할 수 없습니다.
    const std::uint8_t *data = nullptr;
    FrameMetadata metadata{};
    // Network Task는 이 핸들을 수정하거나 드라이버에 직접 반환하지 않습니다.
    camera_fb_t *bufferHandle = nullptr;
};

namespace KDrone
{
constexpr const char *TAG = "KCameraManager";
constexpr std::size_t kCameraFrameBufferCount = 2;

class KCameraManager final
{
  public:
    KCameraManager() = default;
    ~KCameraManager() noexcept;
    KCameraManager(const KCameraManager &) = delete;
    KCameraManager &operator=(const KCameraManager &) = delete;
    KCameraManager(KCameraManager &&) = delete;
    KCameraManager &operator=(KCameraManager &&) = delete;
    esp_err_t initialize(const camera_config_t &config);
    esp_err_t deinitialize();
    esp_err_t acquireFrame(Frame &outFrame);
    esp_err_t releaseFrame(Frame &frame) noexcept;
    esp_err_t initializeNightVision();
    void sampleAmbientLight();
    void stopNightVision();
    bool checkIsInitialized() const noexcept;
    bool hasAcquiredFrame() const noexcept;
    bool canAcquireFrame() const noexcept;
    static KCameraManager &getInstance() noexcept
    {
        static KCameraManager manager;
        return manager;
    }

  private:
    esp_err_t validateConfig(const camera_config_t &config) const;
    esp_err_t validateFrame(const camera_fb_t &frame) const;
    FrameMetadata createMetadata(const camera_fb_t &frame, std::uint32_t frameId, std::int64_t acquiredAtUs) const;

  private:
    KLightSensor lightSensor;
    KIrControl irControl;
    bool nightMode = false;
    unsigned consecutiveSamples = 0;
    bool isInitialized = false;
    camera_config_t config{};
    struct AcquiredFrame
    {
        camera_fb_t *buffer = nullptr;
        std::uint32_t frameId = 0;
    };
    std::array<AcquiredFrame, kCameraFrameBufferCount> acquiredFrames{};
    std::uint32_t nextFrameId = 0;
};

} // namespace KDrone
