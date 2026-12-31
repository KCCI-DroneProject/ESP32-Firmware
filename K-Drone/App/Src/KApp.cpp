#include "KApp.h"
#include "KCameraManager.h"
#include "KCmd.h"
#include "KDefine.h"
#include "KNetworkManager.h"
#include "KPacketHandler.h"
#include "driver/gpio.h"
#include "esp_pm.h"
#include "freertos/task.h"
#include <unistd.h>

namespace KDrone
{
esp_err_t KApp::InitializePowerManagement()
{
    esp_pm_config_t config{};
    // 촬영 성능을 유지하고, 유휴 시간에는 Tickless Idle이 자동 절전을 결정합니다.
    config.max_freq_mhz = CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ;
    config.min_freq_mhz = CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ;
    config.light_sleep_enable = true;
    return esp_pm_configure(&config);
}

esp_err_t KApp::InitializeTokayPower()
{
    constexpr gpio_num_t K_POWER_ENABLE_PIN = GPIO_NUM_14;
    gpio_config_t config{};
    config.pin_bit_mask = 1ULL << K_POWER_ENABLE_PIN;
    config.mode = GPIO_MODE_OUTPUT;
    config.pull_up_en = GPIO_PULLUP_DISABLE;
    config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    config.intr_type = GPIO_INTR_DISABLE;
    esp_err_t result = gpio_set_level(K_POWER_ENABLE_PIN, 1);
    if (result == ESP_OK)
    {
        result = gpio_config(&config);
    }
    // 업로드나 디버거가 칩을 리셋해도 보드 전원이 꺼지지 않도록 핀 상태를 고정한다.
    return result == ESP_OK ? gpio_hold_en(K_POWER_ENABLE_PIN) : result;
}

esp_err_t KApp::Init()
{
    if (frameQueues.readyFrames || frameQueues.returnedFrames || frameQueues.captureEvents)
        return ESP_ERR_INVALID_STATE;
    auto result = InitializeTokayPower();
    if (result != ESP_OK)
        return result;
    result = InitializePowerManagement();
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

    KCmd cmd;

    while (!networkTask.CheckStopRequested() && networkTask.CheckIsStarted() && cameraTask.CheckIsStarted())
    {
        // USB 콘솔의 read()는 입력이 없으면 기다리지 않고 바로 돌아온다.
        // TODO: Release에서도 터미널 명령을 받는다, 실제 배포 전에 Debug 전용으로 막는다.
        char c = 0;
        while (read(STDIN_FILENO, &c, 1) == 1)
            cmd.ProcessChar(c);
        KPacketHandler::ProcessPacket();
        KCmd::Update();
        // 단절 중에는 CLI 폴링도 줄여 연속 유휴 시간을 확보합니다.
        const bool isNetworkReady =
            (xEventGroupGetBits(frameQueues.captureEvents) & K_NETWORK_READY_BIT) != 0;
        const TickType_t pollInterval = pdMS_TO_TICKS(isNetworkReady ? K_CMD_POLL_INTERVAL_MS : 1000);
        vTaskDelay(pollInterval);
    }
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
