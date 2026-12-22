#include "driver/gpio.h"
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

namespace
{
constexpr gpio_num_t kIrCut = GPIO_NUM_48;
constexpr gpio_num_t kIrLed = GPIO_NUM_46;

float visibleLux(uint16_t ch0, uint16_t ch1)
{
    if (ch0 + ch1 == 0)
        return 0;
    const float ratio = static_cast<float>(ch1) / (ch0 + ch1);
    // LTR-303ALS, gain 1x and 100 ms integration.
    if (ratio < 0.45f)
        return 1.7743f * ch0 + 1.1059f * ch1;
    if (ratio < 0.64f)
        return 4.2785f * ch0 - 1.9548f * ch1;
    if (ratio < 0.85f)
        return 0.5926f * ch0 + 0.1185f * ch1;
    return 0;
}

esp_err_t setNightOutputs(bool night)
{
    // night=true는 야간 모드, false는 주간 모드를 요청합니다.
    // 먼저 IR LED(GPIO46)를 꺼서 필터 전환 중에는 적외선을 비추지 않습니다.
    esp_err_t result = gpio_set_level(kIrLed, 0);

    // IR-cut 제어(GPIO48): LOW는 필터 해제(야간), HIGH는 필터 삽입(주간)입니다.
    // 필터를 해제하면 OV2640에 근적외선이 들어올 수 있습니다.
    if (result == ESP_OK)
        result = gpio_set_level(kIrCut, night ? 0 : 1);

    // 야간에는 필터 해제 제어가 성공한 뒤 IR LED를 켭니다.
    // 주간에는 위에서 끈 LED 상태를 유지합니다.
    if (result == ESP_OK && night)
        result = gpio_set_level(kIrLed, 1);

    // GPIO 제어 오류를 호출자에게 전달합니다. 필터 이동 완료를 검출하는 값은 아닙니다.
    return result;
}
}

esp_err_t KDrone::KCameraManager::initializeNightVision()
{
    gpio_config_t pins{};
    pins.mode = GPIO_MODE_OUTPUT;
    pins.pin_bit_mask = (1ULL << kIrCut) | (1ULL << kIrLed);
    esp_err_t result = gpio_config(&pins);
    if (result != ESP_OK)
        return result;
    result = setNightOutputs(false);
    if (result != ESP_OK)
        return result;
    nightMode = false;
    consecutiveSamples = 0;
    i2c_master_bus_handle_t bus = nullptr;
#if CONFIG_SCCB_HARDWARE_I2C_PORT1
    constexpr int cameraBusPort = 1;
#else
    constexpr int cameraBusPort = 0;
#endif
    result = i2c_master_get_bus_handle(cameraBusPort, &bus);
    if (result != ESP_OK)
        return result;
    i2c_device_config_t device{};
    device.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    device.device_address = 0x29;
    device.scl_speed_hz = 100000;
    result = i2c_master_bus_add_device(bus, &device, &lightSensor);
    if (result != ESP_OK)
        return result;
    const uint8_t rate[] = {0x85, 0x01}; // 100 ms integration, 100 ms repeat
    const uint8_t active[] = {0x80, 0x01};
    result = i2c_master_transmit(lightSensor, rate, sizeof(rate), 20);
    if (result == ESP_OK)
        result = i2c_master_transmit(lightSensor, active, sizeof(active), 20);
    return result;
}

void KDrone::KCameraManager::sampleAmbientLight()
{
    if (!lightSensor)
        return;
    const uint8_t reg = 0x88;
    const uint8_t statusReg = 0x8c;
    uint8_t status = 0;
    if (i2c_master_transmit_receive(lightSensor, &statusReg, 1, &status, 1, 20) != ESP_OK ||
        !(status & 0x04) || (status & 0x80))
    {
        consecutiveSamples = 0;
        return;
    }
    uint8_t data[4]{};
    // Burst order: CH1 low/high, CH0 low/high.
    const auto result = i2c_master_transmit_receive(lightSensor, &reg, 1, data, sizeof(data), 20);
    if (result != ESP_OK)
    {
        consecutiveSamples = 0;
        return;
    }
    const float lux = visibleLux(data[2] | (data[3] << 8), data[0] | (data[1] << 8));
    if (nightMode ? lux > 40.0f : lux <= 10.0f)
        ++consecutiveSamples;
    else
        consecutiveSamples = 0;
    if (consecutiveSamples < 2)
        return;
    consecutiveSamples = 0;
    if (setNightOutputs(!nightMode) == ESP_OK)
    {
        nightMode = !nightMode;
        ESP_LOGI(TAG, "%s mode at %.1f lux", nightMode ? "night" : "day", lux);
    }
}

void KDrone::KCameraManager::stopNightVision()
{
    if (!lightSensor)
        return;
    setNightOutputs(false);
    const uint8_t standby[] = {0x80, 0};
    i2c_master_transmit(lightSensor, standby, sizeof(standby), 20);
    i2c_master_bus_rm_device(lightSensor);
    lightSensor = nullptr;
}
