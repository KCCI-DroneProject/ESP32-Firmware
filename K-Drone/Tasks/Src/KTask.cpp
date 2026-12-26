#include "KTask.h"

#include "KLogger.h"
#include "freertos/task.h"

namespace KDrone
{
esp_err_t KTask::StartTask(const char *name, std::uint32_t stackBytes, UBaseType_t priority, BaseType_t coreId)
{
    if (isStarted.exchange(true))
    {
        return ESP_ERR_INVALID_STATE;
    }
    isStopRequested.store(false);
    if (xTaskCreatePinnedToCore(TaskEntry, name, stackBytes, this, priority, nullptr, coreId) != pdPASS)
    {
        KLOG_ERROR("failed to create %s", name);
        isStarted.store(false);
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void KTask::TaskEntry(void *arg)
{
    KTask &task = *static_cast<KTask *>(arg);
    task.Run();
    task.isStarted.store(false);
    vTaskDelete(nullptr);
}
} // namespace KDrone
