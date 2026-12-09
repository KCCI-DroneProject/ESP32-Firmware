#include "KNetworkTask.h"
#include "KCameraTask.h"
#include "KNetworkManager.h"

#include "esp_log.h"
#include "freertos/task.h"
#include <cinttypes>

namespace
{
constexpr const char *kNetworkTaskTag = "KNetworkTask";
}

namespace KDrone
{
std::atomic<bool> KNetworkTask::isStarted{false};
std::atomic<bool> KNetworkTask::isStopRequested{false};
FrameQueues KNetworkTask::frameQueues{};

esp_err_t KNetworkTask::start(const FrameQueues &queues)
{
    if (queues.readyFrames == nullptr || queues.returnedFrames == nullptr)
    {
        return ESP_ERR_INVALID_ARG;
    }
    if (isStarted.exchange(true))
    {
        return ESP_ERR_INVALID_STATE;
    }

    isStopRequested.store(false);
    frameQueues = queues;
    const BaseType_t result = xTaskCreate(networkTaskFun, "network task", kStackBytes, nullptr, kPriority, nullptr);
    if (result != pdPASS)
    {
        isStarted.store(false);
        ESP_LOGE(kNetworkTaskTag, "failed to create network task");
        return ESP_ERR_NO_MEM;
    }

    return ESP_OK;
}

void KNetworkTask::end() noexcept { isStopRequested.store(true); }

void KNetworkTask::wifiEvnetHandler(void *arg, esp_event_base_t eventBase, std::int32_t eventId,
                                    void *eventData) noexcept
{
    if (arg == nullptr)
    {
        return;
    }

    KNetworkManager &manager = *static_cast<KNetworkManager *>(arg);
    manager.handleWIFIEvent(eventBase, eventId, eventData);
}

void KNetworkTask::networkTaskFun(void *arg)
{
    (void)arg;

    {
        KNetworkManager &manager = KNetworkManager::getInstance();
        const FrameQueues queues = frameQueues;
        KCameraTask &cameraTask = KCameraTask::getInstance();
        const esp_err_t initResult = manager.WIFIInit(&KNetworkTask::wifiEvnetHandler);
        if (initResult != ESP_OK)
        {
            ESP_LOGE(kNetworkTaskTag, "failed to initialize wifi: %s", esp_err_to_name(initResult));
        }
        else
        {
            const esp_err_t connectResult = manager.WIFIConnect();
            if (connectResult != ESP_OK)
            {
                ESP_LOGE(kNetworkTaskTag, "failed to request wifi connection: %s", esp_err_to_name(connectResult));
            }
            else
            {
                ESP_LOGI(kNetworkTaskTag, "network task started");
                bool cameraStartAttempted = false;
                bool ownsCameraTask = false;
                const auto receiveAndReturnFrame = [&](TickType_t timeout)
                {
                    Frame frame{};
                    if (xQueueReceive(queues.readyFrames, &frame, timeout) != pdTRUE)
                    {
                        return;
                    }
                    if (manager.isWIFIConnected())
                    {
                        ESP_LOGI(kNetworkTaskTag, "frame received: id=%" PRIu32 " size=%zu", frame.metadata.frameId,
                                 frame.metadata.payloadSize);
                        // 실제 UDP 송신은 추후 이 위치에 Manager 호출로 추가합니다.
                        // 송신에서 프레임 데이터 사용이 끝난 뒤에만 아래 반환을 수행합니다.
                    }
                    else
                    {
                        ESP_LOGW(kNetworkTaskTag, "dropping frame while wifi is disconnected: id=%" PRIu32,
                                 frame.metadata.frameId);
                    }

                    // 반환 Queue 길이는 전체 버퍼 수와 같아서 반환 정보를 버리지 않습니다.
                    xQueueSend(queues.returnedFrames, &frame, portMAX_DELAY);
                };

                while (!isStopRequested.load())
                {
                    if (manager.isWIFIConnected())
                    {
                        if (!cameraStartAttempted && !cameraTask.checkIsStarted())
                        {
                            const esp_err_t cameraResult = KCameraTask::start(queues);
                            cameraStartAttempted = true;
                            if (cameraResult == ESP_OK)
                            {
                                ownsCameraTask = true;
                            }
                            else
                            {
                                ESP_LOGE(kNetworkTaskTag, "failed to start camera task: %s",
                                         esp_err_to_name(cameraResult));
                            }
                        }
                    }
                    else
                    {
                        if (ownsCameraTask)
                        {
                            cameraTask.requestStop();
                        }
                        cameraStartAttempted = false;
                    }

                    receiveAndReturnFrame(pdMS_TO_TICKS(100));
                }

                if (ownsCameraTask)
                {
                    cameraTask.requestStop();
                    // 카메라가 종료될 때까지 대기 프레임도 계속 반환하여 교착을 방지합니다.
                    while (cameraTask.checkIsStarted())
                    {
                        receiveAndReturnFrame(pdMS_TO_TICKS(100));
                    }
                }
            }

            const esp_err_t cleanupResult = manager.WIFIDeinit();
            if (cleanupResult != ESP_OK)
            {
                ESP_LOGE(kNetworkTaskTag, "failed to deinitialize wifi: %s", esp_err_to_name(cleanupResult));
            }
        }
    }

    isStarted.store(false);
    vTaskDelete(nullptr);
}
} // namespace KDrone
