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
    if (queues.readyFrames == nullptr || queues.returnedFrames == nullptr || queues.captureEvents == nullptr)
    {
        return ESP_ERR_INVALID_ARG;
    }
    if (CheckIsStarted() || !KCameraManager::GetInstance().CheckIsInitialized())
    {
        return ESP_ERR_INVALID_STATE;
    }
    xEventGroupClearBits(queues.captureEvents, K_CAPTURE_STOP_BIT);
    frameQueues = queues;
    return StartTask("camera task", K_STACK_BYTES, K_PRIORITY, K_CORE_ID);
}

void KCameraTask::RequestStop()
{
    KTask::RequestStop();
    // 시작하지 않았거나 이미 끝났으면 핸들이 해제됐을 수 있다.
    if (CheckIsStarted())
        xEventGroupSetBits(frameQueues.captureEvents, K_CAPTURE_STOP_BIT);
}

void KCameraTask::Run()
{
    KCameraManager &manager = KCameraManager::GetInstance();
    TimerHandle_t lightTimer = nullptr;
    auto lightResult = manager.InitializeNightVision();
    if (lightResult == ESP_OK)
    {
        lightSampleDue.store(false);
        // The timer only signals this task. I2C and filter changes run between frames.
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
    bool isLightTimerRunning = lightTimer != nullptr && lightResult == ESP_OK;

    const auto releaseReturnedFrame = [&manager](Frame &frame)
    {
        const esp_err_t result = manager.ReleaseFrame(frame);
        if (result != ESP_OK)
        {
            KLOG_ERROR("failed to release returned frame: %s", esp_err_to_name(result));
        }
    };

    KLOG_INFO("camera task started on core=%d with %zu frame buffers",
              static_cast<int>(xPortGetCoreID()), K_CAMERA_FRAME_BUFFER_COUNT);
    while (!CheckStopRequested())
    {
        Frame returnedFrame{};
        if (!(xEventGroupGetBits(frameQueues.captureEvents) & K_NETWORK_READY_BIT))
        {
            // 새 획득을 막은 상태에서 Network Task가 사용을 마친 버퍼만 회수합니다.
            manager.SetAcquisitionEnabled(false);
            while (manager.HasAcquiredFrame() && !CheckStopRequested())
            {
                if (xQueueReceive(frameQueues.returnedFrames, &returnedFrame, pdMS_TO_TICKS(100)) == pdTRUE)
                {
                    releaseReturnedFrame(returnedFrame);
                }
            }
            if (CheckStopRequested())
            {
                break;
            }

            if (isLightTimerRunning)
            {
                if (xTimerStop(lightTimer, portMAX_DELAY) != pdPASS)
                {
                    KLOG_ERROR("failed to stop light timer");
                    break;
                }
                isLightTimerRunning = false;
            }
            const esp_err_t suspendResult = manager.SuspendCapture();
            if (suspendResult != ESP_OK)
            {
                KLOG_ERROR("failed to suspend capture: %s", esp_err_to_name(suspendResult));
                break;
            }
            // 버퍼 회수 후 재연결 또는 종료 알림까지 Blocked 상태로 대기합니다.
            xEventGroupWaitBits(frameQueues.captureEvents, K_NETWORK_READY_BIT | K_CAPTURE_STOP_BIT, pdFALSE,
                                pdFALSE, portMAX_DELAY);
            continue;
        }
        const esp_err_t resumeResult = manager.ResumeCapture();
        if (resumeResult != ESP_OK)
        {
            KLOG_ERROR("failed to resume capture: %s", esp_err_to_name(resumeResult));
            break;
        }
        if (lightTimer != nullptr && lightResult == ESP_OK && !isLightTimerRunning)
        {
            lightSampleDue.store(false);
            if (xTimerStart(lightTimer, portMAX_DELAY) != pdPASS)
            {
                KLOG_ERROR("failed to restart light timer");
                break;
            }
            isLightTimerRunning = true;
        }
        manager.SetAcquisitionEnabled(true);

        while (xQueueReceive(frameQueues.returnedFrames, &returnedFrame, 0) == pdTRUE)
        {
            releaseReturnedFrame(returnedFrame);
        }
        if (CheckStopRequested())
        {
            break;
        }
        if (!manager.CanAcquireFrame())
        {
            // 버퍼가 모두 송신 측에 있으면 반환을 기다린 뒤 네트워크 상태부터 다시 확인합니다.
            if (xQueueReceive(frameQueues.returnedFrames, &returnedFrame, pdMS_TO_TICKS(100)) == pdTRUE)
            {
                releaseReturnedFrame(returnedFrame);
            }
            continue;
        }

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

        // 기존 캡처 간격을 유지합니다. 촬영 주기 변경은 별도로 조정할 수 있습니다.
        vTaskDelay(pdMS_TO_TICKS(16));
    }

    manager.SetAcquisitionEnabled(false);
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

bool KCameraTask::ProcessFrame(Frame &frame)
{
    const FrameMetadata metadata = frame.metadata;
    if (xQueueSend(this->frameQueues.readyFrames, &frame, 0) != pdTRUE)
    {
        KLOG_WARN("frame queue full; dropping frame id=%" PRIu32, metadata.frameId);
        return false;
    }
    // 전송 성공 후에는 Network Task가 반환할 때까지 이 버퍼를 사용하지 않습니다.
    frame = {};
    KLOG_DEBUG("frame queued: id=%" PRIu32 " resolution=%zu*%zu size=%zu", metadata.frameId,
               metadata.width, metadata.height, metadata.payloadSize);
    return true;
}
