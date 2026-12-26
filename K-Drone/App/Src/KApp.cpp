#include "KApp.h"
#include "driver/gpio.h"
#include "freertos/task.h"

namespace KDrone
{
KApp::KApp()
    : cameraTask(KCameraTask::GetInstance()), networkTask(KNetworkTask::GetInstance())
{
}

esp_err_t KApp::InitializeTokayPower()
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

esp_err_t KApp::Init()
{
    if (frameQueues.readyFrames || frameQueues.returnedFrames)
        return ESP_ERR_INVALID_STATE;
    auto result = InitializeTokayPower();
    if (result != ESP_OK)
        return result;

    frameQueues.readyFrames = xQueueCreate(kFrameQueueLength, sizeof(Frame));
    frameQueues.returnedFrames = xQueueCreate(kReturnedFrameQueueLength, sizeof(Frame));
    if (!frameQueues.readyFrames || !frameQueues.returnedFrames)
    {
        End();
        return ESP_ERR_NO_MEM;
    }
    result = networkTask.InitNetwork();
    if (result != ESP_OK)
    {
        End();
        return result;
    }
    networkInitialized = true;
    result = cameraTask.InitCamera();
    if (result != ESP_OK)
    {
        End();
        return result;
    }
    cameraInitialized = true;
    return ESP_OK;
}

esp_err_t KApp::Start()
{
    if (!cameraInitialized || !networkInitialized || started)
        return ESP_ERR_INVALID_STATE;
    auto result = networkTask.Start(frameQueues);
    if (result == ESP_OK)
        result = cameraTask.Start(frameQueues);
    if (result != ESP_OK)
    {
        End();
        return result;
    }
    cameraTask.SetNetworkReady(true);
    started = true;
    return ESP_OK;
}

bool KApp::ShouldStop() const noexcept
{
    return !started || networkTask.CheckStopRequested() ||
           !networkTask.CheckIsStarted() || !cameraTask.CheckIsStarted();
}

esp_err_t KApp::End()
{
    cameraTask.RequestStop();
    networkTask.End();
    // 카메라가 모든 버퍼를 돌려받을 때까지 Network Task의 반환 처리를 유지합니다.
    while (cameraTask.CheckIsStarted() || networkTask.CheckIsStarted())
        vTaskDelay(pdMS_TO_TICKS(100));
    started = false;

    esp_err_t result = ESP_OK;
    if (cameraInitialized)
    {
        result = cameraTask.DeinitCamera();
        if (result == ESP_OK)
            cameraInitialized = false;
    }
    if (networkInitialized)
    {
        const auto networkResult = networkTask.DeinitNetwork();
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
