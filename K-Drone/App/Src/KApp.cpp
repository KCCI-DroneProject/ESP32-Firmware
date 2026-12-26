#include "KApp.h"
#include "driver/gpio.h"
#include "freertos/task.h"

namespace KDrone
{
KApp::KApp()
    : cameraTask(KCameraTask::getInstance()), networkTask(KNetworkTask::getInstance())
{
}

esp_err_t KApp::initializeTokayPower()
{
    constexpr gpio_num_t powerEnablePin = GPIO_NUM_14;
    gpio_config_t config{};
    config.pin_bit_mask = 1ULL << powerEnablePin;
    config.mode = GPIO_MODE_OUTPUT;
    config.pull_up_en = GPIO_PULLUP_DISABLE;
    config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    config.intr_type = GPIO_INTR_DISABLE;
    const auto result = gpio_set_level(powerEnablePin, 1);
    return result == ESP_OK ? gpio_config(&config) : result;
}

esp_err_t KApp::init()
{
    if (frameQueues.readyFrames || frameQueues.returnedFrames)
        return ESP_ERR_INVALID_STATE;
    auto result = initializeTokayPower();
    if (result != ESP_OK)
        return result;

    frameQueues.readyFrames = xQueueCreate(kFrameQueueLength, sizeof(Frame));
    frameQueues.returnedFrames = xQueueCreate(kReturnedFrameQueueLength, sizeof(Frame));
    if (!frameQueues.readyFrames || !frameQueues.returnedFrames)
    {
        end();
        return ESP_ERR_NO_MEM;
    }
    result = networkTask.initNetwork();
    if (result != ESP_OK)
    {
        end();
        return result;
    }
    networkInitialized = true;
    result = cameraTask.initCamera();
    if (result != ESP_OK)
    {
        end();
        return result;
    }
    cameraInitialized = true;
    return ESP_OK;
}

esp_err_t KApp::start()
{
    if (!cameraInitialized || !networkInitialized || started)
        return ESP_ERR_INVALID_STATE;
    auto result = networkTask.start(frameQueues);
    if (result == ESP_OK)
        result = cameraTask.start(frameQueues);
    if (result != ESP_OK)
    {
        end();
        return result;
    }
    cameraTask.setNetworkReady(true);
    started = true;
    return ESP_OK;
}

bool KApp::shouldStop() const noexcept
{
    return !started || networkTask.checkStopRequested() ||
           !networkTask.checkIsStarted() || !cameraTask.checkIsStarted();
}

esp_err_t KApp::end()
{
    cameraTask.requestStop();
    networkTask.end();
    // 카메라가 모든 버퍼를 돌려받을 때까지 Network Task의 반환 처리를 유지합니다.
    while (cameraTask.checkIsStarted() || networkTask.checkIsStarted())
        vTaskDelay(pdMS_TO_TICKS(100));
    started = false;

    esp_err_t result = ESP_OK;
    if (cameraInitialized)
    {
        result = cameraTask.deInitCamera();
        if (result == ESP_OK)
            cameraInitialized = false;
    }
    if (networkInitialized)
    {
        const auto networkResult = networkTask.deInitNetwork();
        if (networkResult == ESP_OK)
            networkInitialized = false;
        if (result == ESP_OK)
            result = networkResult;
    }
    if (frameQueues.readyFrames)
        vQueueDelete(frameQueues.readyFrames);
    if (frameQueues.returnedFrames)
        vQueueDelete(frameQueues.returnedFrames);
    frameQueues = {};
    return result;
}
}
