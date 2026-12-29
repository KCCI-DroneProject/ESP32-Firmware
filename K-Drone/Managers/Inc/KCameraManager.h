#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "esp_camera.h"
#include "KLightSensor.h"
#include "KIrControl.h"
#include "KSingleton.h"

#include "esp_err.h"
#include "esp_pm.h"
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
    // ReleaseFrame(frame) 이후에는 data와 bufferHandle을 사용할 수 없습니다.
    const std::uint8_t *data = nullptr;
    FrameMetadata metadata{};
    // Network Task는 이 핸들을 수정하거나 드라이버에 직접 반환하지 않습니다.
    camera_fb_t *bufferHandle = nullptr;
};

namespace KDrone
{
constexpr std::size_t K_CAMERA_FRAME_BUFFER_COUNT = 2;

class KCameraManager final : public KSingleton<KCameraManager>
{
  public:
    esp_err_t Init() override;
    esp_err_t Deinit() override;
    esp_err_t AcquireFrame(Frame &outFrame);
    esp_err_t ReleaseFrame(Frame &frame);
    esp_err_t InitializeNightVision();
    void SampleAmbientLight();
    void StopNightVision();
    bool CheckIsInitialized() const { return isInitialized; }
    bool HasAcquiredFrame() const;
    bool CanAcquireFrame() const;
    // Camera Task에서만 변경합니다. 획득을 중지한 동안에도 ReleaseFrame은 가능합니다.
    void SetAcquisitionEnabled(bool enabled);
    esp_err_t SuspendCapture();
    esp_err_t ResumeCapture();

  private:
    K_DECLARE_SINGLETON(KCameraManager);
    esp_err_t DeinitPowerLock();

    esp_err_t ValidateConfig(const camera_config_t &config) const;
    esp_err_t ValidateFrame(const camera_fb_t &frame) const;
    FrameMetadata CreateMetadata(const camera_fb_t &frame, std::uint32_t frameId, std::int64_t acquiredAtUs) const;

  private:
    KLightSensor lightSensor;
    KIrControl irControl;
    bool nightMode = false;
    unsigned consecutiveSamples = 0;
    bool isInitialized = false;
    bool isAcquisitionEnabled = false;
    bool isCaptureSuspended = false;
    bool isCaptureLockHeld = false;
    esp_pm_lock_handle_t capturePowerLock = nullptr;
    std::size_t framesToDiscard = 0;
    camera_config_t config{};
    struct AcquiredFrame
    {
        camera_fb_t *buffer = nullptr;
        std::uint32_t frameId = 0;
    };
    std::array<AcquiredFrame, K_CAMERA_FRAME_BUFFER_COUNT> acquiredFrames{};
    std::uint32_t nextFrameId = 0;
};

} // namespace KDrone
