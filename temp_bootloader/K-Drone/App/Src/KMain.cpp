#include "KLogger.h"
#include "KPins.h"

#include "driver/gpio.h"

namespace KDrone
{
extern "C" void app_main(void)
{
    // 기존 Tokay-Lite 펌웨어와 동일하게 보드 전원 유지 핀을 활성화합니다.
    esp_err_t result = gpio_set_level(K_POWER_ENABLE_PIN, 1);
    if (result == ESP_OK)
    {
        result = gpio_set_direction(K_POWER_ENABLE_PIN, GPIO_MODE_OUTPUT);
    }
    if (result == ESP_OK)
    {
        result = gpio_hold_en(K_POWER_ENABLE_PIN);
    }
    if (result != ESP_OK)
    {
        KLOG_ERROR("Tokay-Lite power initialization failed: error=0x%x", result);
        return;
    }

    KLOG_INFO("step 1 test app started; see the partition inspection logs before this message");
}
} // namespace KDrone
