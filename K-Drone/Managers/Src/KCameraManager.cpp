#include "KCameraManager.h"

#include "esp_log.h"
#include "esp_timer.h"
using namespace KDrone;

KCameraManager::~KCameraManager() noexcept
{
    const esp_err_t err = deinitialize();
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "failed to Deinitialize : %s", esp_err_to_name(err));
    }
}

esp_err_t KCameraManager::initialize(const camera_config_t &config)
{
    if (isInitialized || esp_camera_sensor_get() != nullptr)
    {
        ESP_LOGE(TAG, "failed to get esp camera sensor. Or camera is running already\n");
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t err = validateConfig(config);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "Invalid camera configuration: %s", esp_err_to_name(err));
        return err;
    }

    // 실제 드라이버 초기화가 성공한 경우에만 초기화 상태로 전환한다.

    err = esp_camera_init(&config);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "Camera initialization failed: %s", esp_err_to_name(err));
        return err;
    }

    this->config = config;
    isInitialized = true;
    nextFrameId = 0;
    acquiredFrames = {};
    return ESP_OK;
}

esp_err_t KCameraManager::deinitialize()
{
    if (!isInitialized)
    {
        return ESP_OK;
    }
    if (hasAcquiredFrame())
    {
        return ESP_ERR_INVALID_STATE;
    }
    const esp_err_t err = esp_camera_deinit();
    if (err == ESP_OK)
    {
        isInitialized = false;
        config = {};
        nextFrameId = 0;
    }
    return err;
}

esp_err_t KCameraManager::acquireFrame(Frame &outFrame)
{
    outFrame = {};
    if (!canAcquireFrame())
    {
        return ESP_ERR_INVALID_STATE;
    }
    camera_fb_t *frame = esp_camera_fb_get();
    if (frame == nullptr)
    {
        ESP_LOGW(TAG, "Failed to acquire frame");
        return ESP_FAIL;
    }
    const std::int64_t acquiredAtUs = esp_timer_get_time();
    const esp_err_t err = validateFrame(*frame);
    if (err != ESP_OK)
    {
        esp_camera_fb_return(frame);
        ESP_LOGW(TAG, "Invalid Frame: %s", esp_err_to_name(err));
        return err;
    }
    outFrame.data = frame->buf;
    outFrame.metadata = createMetadata(*frame, nextFrameId, acquiredAtUs);
    outFrame.bufferHandle = frame;
    for (auto &slot : acquiredFrames)
    {
        if (slot.buffer == nullptr)
        {
            slot.buffer = frame;
            slot.frameId = nextFrameId;
            break;
        }
    }
    ++nextFrameId;
    return ESP_OK;
}

esp_err_t KCameraManager::releaseFrame(Frame &frame) noexcept
{
    for (auto &slot : acquiredFrames)
    {
        if (slot.buffer != nullptr && slot.buffer == frame.bufferHandle && slot.frameId == frame.metadata.frameId)
        {
            esp_camera_fb_return(slot.buffer);
            slot = {};
            frame = {};
            return ESP_OK;
        }
    }
    return ESP_ERR_INVALID_ARG;
}

bool KCameraManager::checkIsInitialized() const noexcept { return isInitialized; }

bool KCameraManager::hasAcquiredFrame() const noexcept
{
    for (const auto &slot : acquiredFrames)
    {
        if (slot.buffer != nullptr)
        {
            return true;
        }
    }
    return false;
}

bool KCameraManager::canAcquireFrame() const noexcept
{
    if (!isInitialized)
    {
        return false;
    }
    std::size_t count = 0;
    for (const auto &slot : acquiredFrames)
    {
        if (slot.buffer != nullptr)
        {
            ++count;
        }
    }
    return count < config.fb_count;
}

esp_err_t KCameraManager::validateConfig(const camera_config_t &config) const
{
    if (config.pixel_format != PIXFORMAT_JPEG)
    {
        return ESP_ERR_INVALID_ARG;
    }
    const int frameSize = static_cast<int>(config.frame_size);
    if (frameSize < static_cast<int>(FRAMESIZE_96X96) || frameSize > static_cast<int>(FRAMESIZE_UXGA))
    {
        return ESP_ERR_INVALID_ARG;
    }
    if (config.jpeg_quality < 0 || config.jpeg_quality > 63 || config.fb_count == 0 ||
        config.fb_count > kCameraFrameBufferCount || config.xclk_freq_hz <= 0)
    {
        return ESP_ERR_INVALID_ARG;
    }
    if (config.fb_location != CAMERA_FB_IN_PSRAM && config.fb_location != CAMERA_FB_IN_DRAM)
    {
        return ESP_ERR_INVALID_ARG;
    }
    if (config.grab_mode != CAMERA_GRAB_WHEN_EMPTY && config.grab_mode != CAMERA_GRAB_LATEST)
    {
        return ESP_ERR_INVALID_ARG;
    }
    return ESP_OK;
}

esp_err_t KCameraManager::validateFrame(const camera_fb_t &frame) const
{
    if (frame.buf == nullptr)
        return ESP_ERR_INVALID_RESPONSE;
    if (frame.len < 4 || frame.width == 0 || frame.height == 0)
        return ESP_ERR_INVALID_SIZE;
    if (frame.format != PIXFORMAT_JPEG)
        return ESP_ERR_INVALID_RESPONSE;
    const bool hasSOI = frame.buf[0] == 0xFF && frame.buf[1] == 0xD8;
    const bool hasEOI = frame.buf[frame.len - 2] == 0xFF && frame.buf[frame.len - 1] == 0xD9;
    return hasSOI && hasEOI ? ESP_OK : ESP_ERR_INVALID_RESPONSE;
}

FrameMetadata KCameraManager::createMetadata(const camera_fb_t &frame, std::uint32_t frameId,
                                             std::int64_t acquiredAtUs) const
{
    FrameMetadata metadata{};
    metadata.frameId = frameId;
    metadata.accquiredAtUs = acquiredAtUs;
    metadata.height = frame.height;
    metadata.width = frame.width;
    metadata.payloadSize = frame.len;
    metadata.pixelFormat = frame.format;
    return metadata;
}

esp_err_t KCameraManager::initializeNightVision()
{
    auto result = irControl.initialize();
    if (result == ESP_OK)
        result = lightSensor.initialize();
    if (result != ESP_OK)
    {
        stopNightVision();
        return result;
    }
    nightMode = false;
    consecutiveSamples = 0;
    return ESP_OK;
}

void KCameraManager::sampleAmbientLight()
{
    float lux = 0;
    if (lightSensor.readLux(lux) != ESP_OK)
    {
        consecutiveSamples = 0;
        return;
    }
    if (nightMode ? lux > 40.0f : lux <= 10.0f)
        ++consecutiveSamples;
    else
        consecutiveSamples = 0;
    if (consecutiveSamples < 2)
        return;
    consecutiveSamples = 0;
    if (irControl.setNightMode(!nightMode) == ESP_OK)
    {
        nightMode = !nightMode;
        ESP_LOGI(TAG, "%s mode at %.1f lux", nightMode ? "night" : "day", lux);
    }
}

void KCameraManager::stopNightVision()
{
    irControl.deinitialize();
    lightSensor.deinitialize();
}
