#include "App.h"
#include "esp_log.h"
#include "freertos/task.h"

extern "C" void app_main(void)
{
    static KDrone::App app;
    esp_err_t result;
    while ((result = app.init()) != ESP_OK)
    {
        ESP_LOGW("app_main", "initialization failed: %s; retrying in 1 second",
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
