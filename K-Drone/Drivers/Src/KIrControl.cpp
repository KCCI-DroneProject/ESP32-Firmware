#include "KIrControl.h"
#include "driver/gpio.h"

namespace
{
constexpr gpio_num_t K_IR_CUT_PIN = GPIO_NUM_48;
constexpr gpio_num_t K_IR_LED_PIN = GPIO_NUM_46;
}
namespace KDrone
{
esp_err_t KIrControl::Initialize()
{
    gpio_config_t pins{};
    pins.mode = GPIO_MODE_OUTPUT;
    pins.pin_bit_mask = (1ULL << K_IR_CUT_PIN) | (1ULL << K_IR_LED_PIN);
    const auto result = gpio_config(&pins);
    if (result != ESP_OK)
        return result;
    isInitialized = true;
    return KIrControl::SetNightMode(false);
}

esp_err_t KIrControl::SetNightMode(bool night)
{
    if (!isInitialized)
        return ESP_ERR_INVALID_STATE;
    // night=true는 야간 모드, false는 주간 모드를 요청합니다.
    // 먼저 IR LED(GPIO46)를 꺼서 필터 전환 중에는 적외선을 비추지 않습니다.
    esp_err_t result = gpio_set_level(K_IR_LED_PIN, 0);

    // IR-cut 제어(GPIO48): LOW는 필터 해제(야간), HIGH는 필터 삽입(주간)입니다.
    // 필터를 해제하면 OV2640에 근적외선이 들어올 수 있습니다.
    if (result == ESP_OK)
        result = gpio_set_level(K_IR_CUT_PIN, night ? 0 : 1);

    // 야간에는 필터 해제 제어가 성공한 뒤 IR LED를 켭니다.
    // 주간에는 위에서 끈 LED 상태를 유지합니다.
    if (result == ESP_OK && night)
        result = gpio_set_level(K_IR_LED_PIN, 1);

    // GPIO 제어 오류를 호출자에게 전달합니다. 필터 이동 완료를 검출하는 값은 아닙니다.
    return result;
}

void KIrControl::Deinitialize()
{
    if (isInitialized)
        KIrControl::SetNightMode(false);
    isInitialized = false;
}
}
