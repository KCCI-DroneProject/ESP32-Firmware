#include "KCmd.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace KDrone
{
static void PrintMemory()
{
    KCmd::Printf("internal heap free=%u min=%u bytes\n",
                 static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
                 static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)));
}

K_COMMAND_GROUP(sys, "version, uptime, memory, log level and reboot")

K_RELEASE_COMMAND(sys, version, "", "print firmware version")
{
    KCmd::Printf("%s\n  ESP32 Firmware v%s\n", K_BANNER, K_ESP_VERSION);
    return true;
}

K_RELEASE_COMMAND(sys, tick, "", "print uptime in ms")
{
    KCmd::Printf("tick=%lu ms\n", static_cast<unsigned long>(esp_timer_get_time() / 1000));
    return true;
}

K_RELEASE_COMMAND(sys, mem, "", "start or stop printing free memory every 1s")
{
    constexpr std::uint32_t K_PERIOD_MS = 1000;
    KCmd::ToggleRepeat(PrintMemory, K_PERIOD_MS);
    return true;
}

K_RELEASE_COMMAND(sys, log, "[0:none 1:error 2:warn 3:info 4:debug]", "get or set log level")
{
    if (!args.empty())
    {
        const std::optional<std::int32_t> level = KCmd::NextInt(args, ESP_LOG_NONE, ESP_LOG_DEBUG);
        if (!level)
        {
            return false;
        }
        esp_log_level_set("*", static_cast<esp_log_level_t>(*level));
    }
    KCmd::Printf("log level=%d\n", static_cast<int>(esp_log_level_get("*")));
    return true;
}

// TODO: 비행 중인지 확인하지 않는다, 시동(arm) 상태를 알 수 있게 되면 시동 중에는 거부한다.
K_RELEASE_COMMAND(sys, reboot, "", "restart the firmware")
{
    constexpr TickType_t K_OUTPUT_DELAY = pdMS_TO_TICKS(100);
    KCmd::Printf("rebooting...\n");
    vTaskDelay(K_OUTPUT_DELAY);
    esp_restart();
    return true;
}
} // namespace KDrone
