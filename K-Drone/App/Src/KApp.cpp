#include "KApp.h"
#include "KCameraManager.h"
#include "KNetworkManager.h"
#include "driver/gpio.h"
#include "freertos/task.h"

namespace KDrone
{
esp_err_t KApp::InitializeTokayPower()
{
    constexpr gpio_num_t K_POWER_ENABLE_PIN = GPIO_NUM_14;
    gpio_config_t config{};
    config.pin_bit_mask = 1ULL << K_POWER_ENABLE_PIN;
    config.mode = GPIO_MODE_OUTPUT;
    config.pull_up_en = GPIO_PULLUP_DISABLE;
    config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    config.intr_type = GPIO_INTR_DISABLE;
    const auto result = gpio_set_level(K_POWER_ENABLE_PIN, 1);
    return result == ESP_OK ? gpio_config(&config) : result;
}

esp_err_t KApp::Init()
{
    if (frameQueues.readyFrames || frameQueues.returnedFrames || frameQueues.captureEvents)
        return ESP_ERR_INVALID_STATE;
    auto result = InitializeTokayPower();
    if (result != ESP_OK)
        return result;

    frameQueues.readyFrames = xQueueCreate(K_FRAME_QUEUE_LENGTH, sizeof(Frame));
    frameQueues.returnedFrames = xQueueCreate(K_RETURNED_FRAME_QUEUE_LENGTH, sizeof(Frame));
    frameQueues.captureEvents = xEventGroupCreate();
    if (!frameQueues.readyFrames || !frameQueues.returnedFrames || !frameQueues.captureEvents)
    {
        Deinit();
        return ESP_ERR_NO_MEM;
    }
    result = KNetworkManager::GetInstance().Init();
    if (result != ESP_OK)
    {
        Deinit();
        return result;
    }
    networkInitialized = true;
    result = KCameraManager::GetInstance().Init();
    if (result != ESP_OK)
    {
        Deinit();
        return result;
    }
    cameraInitialized = true;
    return ESP_OK;
}

esp_err_t KApp::Run()
{
    if (!cameraInitialized || !networkInitialized)
        return ESP_ERR_INVALID_STATE;
    auto result = networkTask.Start(frameQueues);
    if (result == ESP_OK)
        result = cameraTask.Start(frameQueues);
    if (result != ESP_OK)
        return result;

    while (!networkTask.CheckStopRequested() && networkTask.CheckIsStarted() && cameraTask.CheckIsStarted())
        vTaskDelay(pdMS_TO_TICKS(100));
    return ESP_OK;
}

esp_err_t KApp::Deinit()
{
    // 카메라가 모든 버퍼를 돌려받을 때까지 Network Task가 반환을 처리해야 하므로 카메라부터 멈춥니다.
    cameraTask.RequestStop();
    while (cameraTask.CheckIsStarted())
        vTaskDelay(pdMS_TO_TICKS(100));
    networkTask.RequestStop();
    while (networkTask.CheckIsStarted())
        vTaskDelay(pdMS_TO_TICKS(100));

    esp_err_t result = ESP_OK;
    if (cameraInitialized)
    {
        result = KCameraManager::GetInstance().Deinit();
        if (result == ESP_OK)
            cameraInitialized = false;
    }
    if (networkInitialized)
    {
        const auto networkResult = KNetworkManager::GetInstance().Deinit();
        if (networkResult == ESP_OK)
            networkInitialized = false;
        if (result == ESP_OK)
            result = networkResult;
    }
    if (frameQueues.readyFrames)
        vQueueDelete(frameQueues.readyFrames);
    if (frameQueues.returnedFrames)
        vQueueDelete(frameQueues.returnedFrames);
    if (frameQueues.captureEvents)
        vEventGroupDelete(frameQueues.captureEvents);
    frameQueues = {};
    return result;
}
}
