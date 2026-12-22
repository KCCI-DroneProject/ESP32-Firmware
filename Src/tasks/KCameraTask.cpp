#include "KCameraTask.h"
#include "KCameraManager.h"
#include "freertos/timers.h"
#include "esp_camera.h"
#include "esp_err.h"
#include "esp_log.h"
#include "freertos/projdefs.h"
#include "freertos/task.h"
#include <cinttypes>

using namespace KDrone;

namespace KDrone
{

camera_config_t createCameraConfig()
{
    camera_config_t config{};

    config.pin_pwdn = 9;
    config.pin_reset = 11;
    config.pin_xclk = 8;

    // 카메라 드라이버가 이 핀으로 I2C를 초기화합니다.
    config.pin_sccb_sda = 13;
    config.pin_sccb_scl = 3;

    config.pin_d0 = 7;
    config.pin_d1 = 5;
    config.pin_d2 = 4;
    config.pin_d3 = 6;
    config.pin_d4 = 15;
    config.pin_d5 = 17;
    config.pin_d6 = 18;
    config.pin_d7 = 12;

    config.pin_vsync = 10;
    config.pin_href = 40;
    config.pin_pclk = 16;

    config.xclk_freq_hz = 15000000;
    config.ledc_timer = LEDC_TIMER_0;
    config.ledc_channel = LEDC_CHANNEL_0;

    config.pixel_format = PIXFORMAT_JPEG;
    config.frame_size = FRAMESIZE_HVGA; // 640x480
    config.jpeg_quality = 8;            // OV2640은 값이 작을수록 JPEG 압축 손실이 줄어듭니다.
    // VGA JPEG 프레임당 PSRAM 버퍼 크기는 128 KiB입니다.
    config.jpeg_buffer_size = 256 * 1024;

    config.fb_count = kCameraFrameBufferCount;
    config.fb_location = CAMERA_FB_IN_PSRAM;
    config.grab_mode = CAMERA_GRAB_WHEN_EMPTY;

    return config;
}

} // namespace KDrone

esp_err_t KCameraTask::start(const FrameQueues &queues)
{
    if (queues.readyFrames == nullptr || queues.returnedFrames == nullptr)
    {
        return ESP_ERR_INVALID_ARG;
    }
    KCameraTask &task = KCameraTask::getInstance();

    if (task.isStarted.exchange(true))
    {
        return ESP_ERR_INVALID_STATE;
    }
    task.isRunning.store(false);
    task.isStopRequested.store(false);
    task.frameQueues = queues;
    task.initConfig(createCameraConfig());

    const BaseType_t result =
        xTaskCreatePinnedToCore(taskEntry, "camera task", kStackBytes, &task, kPriority, nullptr, kCoreId);
    if (result != pdPASS)
    {
        ESP_LOGE(kCameraTaskTag, "failed to create camera task\n");
        task.isStarted.store(false);
        task.isRunning.store(false);
        return ESP_ERR_NO_MEM;
    }

    return ESP_OK;
}

void KCameraTask::requestStop() noexcept { this->isStopRequested.store(true); }

bool KCameraTask::checkIsRunning() const noexcept { return this->isRunning.load(); }
bool KCameraTask::checkIsStarted() const noexcept { return this->isStarted.load(); }

void KCameraTask::taskEntry(void *arg)
{
    if (arg != nullptr)
    {
        KCameraTask &obj = *static_cast<KCameraTask *>(arg);
        obj.isRunning.store(true);
        obj.run();
        obj.isRunning.store(false);
        obj.isStarted.store(false);
    }
    vTaskDelete(nullptr);
}
void KCameraTask::initConfig(const camera_config_t &config) { this->cameraConfig = config; }
void KCameraTask::run()
{
    KCameraManager &manager = KCameraManager::getInstance();
    const esp_err_t initResult = manager.initialize(this->cameraConfig);
    if (initResult != ESP_OK)
    {
        ESP_LOGE(kCameraTaskTag, "failed to initialize camera manager: %s", esp_err_to_name(initResult));
        return;
    }

    TimerHandle_t lightTimer = nullptr;
    auto lightResult = manager.initializeNightVision();
    if (lightResult == ESP_OK)
    {
        lightSampleDue.store(false);
        // The timer only signals the singleton. I2C and filter changes run between frames.
        lightTimer = xTimerCreate("light", pdMS_TO_TICKS(500), pdTRUE, this, [](TimerHandle_t timer)
        {
            static_cast<KCameraTask *>(pvTimerGetTimerID(timer))->lightSampleDue.store(true);
        });
        if (!lightTimer || xTimerStart(lightTimer, portMAX_DELAY) != pdPASS)
            lightResult = ESP_ERR_NO_MEM;
    }
    if (lightResult != ESP_OK)
    {
        ESP_LOGW(kCameraTaskTag, "automatic night vision unavailable: %s", esp_err_to_name(lightResult));
        manager.stopNightVision();
    }

    const auto releaseReturnedFrame = [&manager](Frame &frame)
    {
        const esp_err_t result = manager.releaseFrame(frame);
        if (result != ESP_OK)
        {
            ESP_LOGE(kCameraTaskTag, "failed to release returned frame: %s", esp_err_to_name(result));
        }
    };

    ESP_LOGI(kCameraTaskTag, "camera task started on core=%d with %zu frame buffers",
             static_cast<int>(xPortGetCoreID()), kCameraFrameBufferCount);
    while (!this->isStopRequested.load())
    {
        Frame returnedFrame{};
        while (xQueueReceive(this->frameQueues.returnedFrames, &returnedFrame, 0) == pdTRUE)
        {
            releaseReturnedFrame(returnedFrame);
        }

        if (this->isStopRequested.load())
        {
            break;
        }
        if (lightSampleDue.exchange(false))
            manager.sampleAmbientLight();
        if (!manager.canAcquireFrame())
        {
            // 두 버퍼가 모두 전달된 동안에는 반환을 기다리며 Blocked 상태로 대기합니다.
            if (xQueueReceive(this->frameQueues.returnedFrames, &returnedFrame, pdMS_TO_TICKS(100)) == pdTRUE)
            {
                releaseReturnedFrame(returnedFrame);
            }
            continue;
        }

        Frame frame{};
        const esp_err_t result = manager.acquireFrame(frame);
        if (result == ESP_OK)
        {
            if (!processFrame(frame))
            {
                releaseReturnedFrame(frame);
            }
        }
        else
        {
            ESP_LOGW(kCameraTaskTag, "failed to acquire frame: %s", esp_err_to_name(result));
        }
        // 기존 캡처 간격을 유지합니다. 촬영 주기 변경은 별도로 조정할 수 있습니다.
        vTaskDelay(pdMS_TO_TICKS(66));
    }

    if (lightTimer)
        xTimerDelete(lightTimer, portMAX_DELAY);
    manager.stopNightVision();

    // Network Task가 아직 읽고 있는 버퍼를 해제하지 않습니다.
    while (manager.hasAcquiredFrame())
    {
        Frame returnedFrame{};
        if (xQueueReceive(this->frameQueues.returnedFrames, &returnedFrame, pdMS_TO_TICKS(100)) == pdTRUE)
        {
            releaseReturnedFrame(returnedFrame);
        }
    }
    const esp_err_t deinitResult = manager.deinitialize();
    if (deinitResult != ESP_OK)
    {
        ESP_LOGE(kCameraTaskTag, "failed to deinitialize camera: %s", esp_err_to_name(deinitResult));
    }
}

bool KCameraTask::processFrame(Frame &frame) noexcept
{
    const FrameMetadata metadata = frame.metadata;
    if (xQueueSend(this->frameQueues.readyFrames, &frame, 0) != pdTRUE)
    {
        ESP_LOGW(kCameraTaskTag, "frame queue full; dropping frame id=%" PRIu32, metadata.frameId);
        return false;
    }
    // 전송 성공 후에는 Network Task가 반환할 때까지 이 버퍼를 사용하지 않습니다.
    frame = {};
    ESP_LOGI(kCameraTaskTag, "frame queued: id=%" PRIu32 " resolution=%zu*%zu size=%zu", metadata.frameId,
             metadata.width, metadata.height, metadata.payloadSize);
    return true;
}
