#include "KNetworkTask.h"
#include "driver/gpio.h"
#include "esp_err.h"
#include "freertos/idf_additions.h"

namespace KDrone
{
void initializeTokayPower()
{
    constexpr gpio_num_t powerEnablePin = GPIO_NUM_14;

    gpio_config_t config{};
    config.pin_bit_mask = 1ULL << powerEnablePin;
    config.mode = GPIO_MODE_OUTPUT;
    config.pull_up_en = GPIO_PULLUP_DISABLE;
    config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    config.intr_type = GPIO_INTR_DISABLE;

    // 출력으로 전환하기 전에 HIGH 값을 준비합니다.
    ESP_ERROR_CHECK(gpio_set_level(powerEnablePin, 1));
    ESP_ERROR_CHECK(gpio_config(&config));
}

} // namespace KDrone

extern "C" void app_main(void)
{
    KDrone::initializeTokayPower();

    // 두 Task가 같은 Queue를 참조하도록 한 번만 생성하고 수명을 유지합니다.
    static KDrone::FrameQueues frameQueues{};
    frameQueues.readyFrames = xQueueCreate(KDrone::kFrameQueueLength, sizeof(Frame));
    frameQueues.returnedFrames = xQueueCreate(KDrone::kReturnedFrameQueueLength, sizeof(Frame));
    if (frameQueues.readyFrames == nullptr || frameQueues.returnedFrames == nullptr)
    {
        if (frameQueues.readyFrames != nullptr)
        {
            vQueueDelete(frameQueues.readyFrames);
        }
        if (frameQueues.returnedFrames != nullptr)
        {
            vQueueDelete(frameQueues.returnedFrames);
        }
        ESP_ERROR_CHECK(ESP_ERR_NO_MEM);
    }

    const esp_err_t result = KDrone::KNetworkTask::start(frameQueues);
    if (result != ESP_OK)
    {
        vQueueDelete(frameQueues.readyFrames);
        vQueueDelete(frameQueues.returnedFrames);
        ESP_ERROR_CHECK(result);
    }
}
