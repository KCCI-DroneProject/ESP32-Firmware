#include "KApp.h"
#include "KLogger.h"
#include "freertos/task.h"

extern "C" void app_main(void)
{
    // KLOG_DEBUG가 실제로 출력되려면 실행 중 로그 레벨도 올려야 한다.
    if constexpr (KDrone::K_DEBUG)
        esp_log_level_set("*", ESP_LOG_DEBUG);
    KLOG_INFO("K-Drone ESP32 v%s (%s)", KDrone::K_ESP_VERSION, KDrone::K_DEBUG ? "debug" : "release");

    static KDrone::KApp app;
    esp_err_t result;
    while ((result = app.init()) != ESP_OK)
    {
        KLOG_WARN("initialization failed: %s; retrying in 1 second",
                  esp_err_to_name(result));
        vTaskDelay(pdMS_TO_TICKS(1000));
    }

    result = app.start();
    if (result == ESP_OK)
    {
        while (!app.shouldStop())
            vTaskDelay(pdMS_TO_TICKS(100));
    }

    const auto cleanupResult = app.end();
    ESP_ERROR_CHECK(result);
    ESP_ERROR_CHECK(cleanupResult);
}
