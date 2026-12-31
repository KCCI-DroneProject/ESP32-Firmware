#include "KLogger.h"
#include "KPartitionTable.h"

namespace KDrone
{
static void On_bootloader_initialized()
{
    KOtaPartitions otaPartitions{};
    esp_err_t result = KPartitionTable::Read_ota_partitions(otaPartitions);
    if (result != ESP_OK)
    {
        KLOG_ERROR("OTA inspection failed: error=0x%x; continuing with the ESP-IDF boot flow", result);
        return;
    }

    result = KPartitionTable::Read_ota_data(otaPartitions.otaData);
    if (result != ESP_OK)
    {
        KLOG_ERROR("OTA record inspection failed: error=0x%x; continuing with the ESP-IDF boot flow", result);
    }
}

// 아래 두 이름은 ESP-IDF가 요구하는 C 심볼이므로 변경하지 않습니다.
extern "C" void bootloader_hooks_include(void)
{
}

extern "C" void bootloader_after_init(void)
{
    On_bootloader_initialized();
}
} // namespace KDrone
