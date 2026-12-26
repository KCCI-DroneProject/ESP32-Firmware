#include "KApp.h"
#include "KLogger.h"
#include "esp_system.h"
#include "freertos/task.h"

extern "C" void app_main(void)
{
    // KLOG_DEBUG가 실제로 출력되려면 실행 중 로그 레벨도 올려야 한다.
    if constexpr (KDrone::K_DEBUG)
        esp_log_level_set("*", ESP_LOG_DEBUG);
    KLOG_INFO("K-Drone ESP32 v%s (%s)", KDrone::K_ESP_VERSION, KDrone::K_DEBUG ? "debug" : "release");

    // 송신 버퍼까지 들고 있어 메인 태스크 스택에 두기에는 크다.
    static KDrone::KApp app;
    esp_err_t result = app.Init();
    if (result != ESP_OK)
    {
        KLOG_ERROR("initialization failed: %s; restarting in 1 second", esp_err_to_name(result));
        vTaskDelay(pdMS_TO_TICKS(1000));
        esp_restart();
    }

    result = app.Run();
    const esp_err_t cleanupResult = app.Deinit();
    ESP_ERROR_CHECK(result);
    ESP_ERROR_CHECK(cleanupResult);
}
