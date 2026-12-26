#include "KCameraTask.h"
#include "KCameraManager.h"
#include "esp_err.h"
#include "KLogger.h"
#include "freertos/projdefs.h"
#include "freertos/task.h"
#include "freertos/timers.h"
#include <cinttypes>

using namespace KDrone;

esp_err_t KCameraTask::Start(const FrameQueues &queues)
{
    if (queues.readyFrames == nullptr || queues.returnedFrames == nullptr)
    {
        return ESP_ERR_INVALID_ARG;
    }
    KCameraTask &task = KCameraTask::GetInstance();

    if (task.isStarted.exchange(true))
    {
        return ESP_ERR_INVALID_STATE;
    }
    if (!task.captureEvents)
        task.captureEvents = xEventGroupCreate();
    if (!task.captureEvents)
    {
        task.isStarted.store(false);
        return ESP_ERR_NO_MEM;
    }
    xEventGroupClearBits(task.captureEvents, BIT0 | BIT1);
    task.isRunning.store(false);
    task.isStopRequested.store(false);
    task.frameQueues = queues;
    if (!KCameraManager::GetInstance().CheckIsInitialized())
    {
        task.isStarted.store(false);
        return ESP_ERR_INVALID_STATE;
    }

    const BaseType_t result =
        xTaskCreatePinnedToCore(TaskEntry, "camera task", kStackBytes, &task, kPriority, nullptr, kCoreId);
    if (result != pdPASS)
    {
        KLOG_ERROR("failed to create camera task");
        task.isStarted.store(false);
        task.isRunning.store(false);
        return ESP_ERR_NO_MEM;
    }

    return ESP_OK;
}

void KCameraTask::RequestStop() noexcept
{
    isStopRequested.store(true);
    if (captureEvents)
        xEventGroupSetBits(captureEvents, BIT1);
}

void KCameraTask::SetNetworkReady(bool ready) noexcept
{
    if (!captureEvents)
        return;
    if (ready)
        xEventGroupSetBits(captureEvents, BIT0);
    else
        xEventGroupClearBits(captureEvents, BIT0);
}

bool KCameraTask::CheckIsRunning() const noexcept { return this->isRunning.load(); }
bool KCameraTask::CheckIsStarted() const noexcept { return this->isStarted.load(); }

void KCameraTask::TaskEntry(void *arg)
{
    if (arg != nullptr)
    {
        KCameraTask &obj = *static_cast<KCameraTask *>(arg);
        obj.isRunning.store(true);
        obj.Run();
        obj.isRunning.store(false);
        obj.isStarted.store(false);
    }
    vTaskDelete(nullptr);
}
esp_err_t KCameraTask::InitCamera()
{
    if (isStarted.load())
        return ESP_ERR_INVALID_STATE;
    return KCameraManager::GetInstance().Init();
}

esp_err_t KCameraTask::DeinitCamera()
{
    if (isStarted.load())
        return ESP_ERR_INVALID_STATE;
    return KCameraManager::GetInstance().Deinit();
}

void KCameraTask::Run()
{
    KCameraManager &manager = KCameraManager::GetInstance();
    TimerHandle_t lightTimer = nullptr;
    auto lightResult = manager.InitializeNightVision();
    if (lightResult == ESP_OK)
    {
        lightSampleDue.store(false);
        // The timer only signals the singleton. I2C and filter changes run between frames.
        lightTimer =
            xTimerCreate("light", pdMS_TO_TICKS(500), pdTRUE, this, [](TimerHandle_t timer)
                         { static_cast<KCameraTask *>(pvTimerGetTimerID(timer))->lightSampleDue.store(true); });
        if (!lightTimer || xTimerStart(lightTimer, portMAX_DELAY) != pdPASS)
            lightResult = ESP_ERR_NO_MEM;
    }
    if (lightResult != ESP_OK)
    {
        KLOG_WARN("automatic night vision unavailable: %s", esp_err_to_name(lightResult));
        manager.StopNightVision();
    }

    const auto releaseReturnedFrame = [&manager](Frame &frame)
    {
        const esp_err_t result = manager.ReleaseFrame(frame);
        if (result != ESP_OK)
        {
            KLOG_ERROR("failed to release returned frame: %s", esp_err_to_name(result));
        }
    };

    KLOG_INFO("camera task started on core=%d with %zu frame buffers",
              static_cast<int>(xPortGetCoreID()), kCameraFrameBufferCount);
    while (!this->isStopRequested.load())
    {
        Frame frame{};
        const esp_err_t result = manager.AcquireFrame(frame);
        if (result == ESP_OK)
        {
            if (!ProcessFrame(frame))
            {
                releaseReturnedFrame(frame);
            }
        }
        else
        {
            KLOG_WARN("failed to acquire frame: %s", esp_err_to_name(result));
        }
        // 프레임을 먼저 전달한 뒤 주기적인 조도 측정을 처리합니다.
        if (lightSampleDue.exchange(false))
            manager.SampleAmbientLight();
        Frame returnedFrame{};
        while (xQueueReceive(this->frameQueues.returnedFrames, &returnedFrame, 0) == pdTRUE)
        {
            releaseReturnedFrame(returnedFrame);
        }

        if (this->isStopRequested.load())
        {
            break;
        }
        if (!(xEventGroupGetBits(captureEvents) & BIT0))
        {
            // 송신 중인 버퍼를 모두 회수한 뒤 재연결 또는 종료 알림까지 Blocked 상태로 대기합니다.
            if (manager.HasAcquiredFrame())
            {
                if (xQueueReceive(frameQueues.returnedFrames, &returnedFrame, pdMS_TO_TICKS(100)) == pdTRUE)
                    releaseReturnedFrame(returnedFrame);
            }
            else
                xEventGroupWaitBits(captureEvents, BIT0 | BIT1, pdFALSE, pdFALSE, portMAX_DELAY);
            continue;
        }
        if (!manager.CanAcquireFrame())
        {
            // 두 버퍼가 모두 전달된 동안에는 반환을 기다리며 Blocked 상태로 대기합니다.
            if (xQueueReceive(this->frameQueues.returnedFrames, &returnedFrame, pdMS_TO_TICKS(100)) == pdTRUE)
            {
                releaseReturnedFrame(returnedFrame);
            }
            continue;
        }

        // 기존 캡처 간격을 유지합니다. 촬영 주기 변경은 별도로 조정할 수 있습니다.
        vTaskDelay(pdMS_TO_TICKS(16));
    }

    if (lightTimer)
        xTimerDelete(lightTimer, portMAX_DELAY);
    manager.StopNightVision();

    // Network Task가 아직 읽고 있는 버퍼를 해제하지 않습니다.
    while (manager.HasAcquiredFrame())
    {
        Frame returnedFrame{};
        if (xQueueReceive(this->frameQueues.returnedFrames, &returnedFrame, pdMS_TO_TICKS(100)) == pdTRUE)
        {
            releaseReturnedFrame(returnedFrame);
        }
    }
}

bool KCameraTask::ProcessFrame(Frame &frame) noexcept
{
    const FrameMetadata metadata = frame.metadata;
    if (xQueueSend(this->frameQueues.readyFrames, &frame, 0) != pdTRUE)
    {
        KLOG_WARN("frame queue full; dropping frame id=%" PRIu32, metadata.frameId);
        return false;
    }
    // 전송 성공 후에는 Network Task가 반환할 때까지 이 버퍼를 사용하지 않습니다.
    frame = {};
    KLOG_INFO("frame queued: id=%" PRIu32 " resolution=%zu*%zu size=%zu", metadata.frameId,
              metadata.width, metadata.height, metadata.payloadSize);
    return true;
}
