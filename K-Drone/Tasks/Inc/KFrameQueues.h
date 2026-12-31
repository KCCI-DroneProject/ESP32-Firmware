#pragma once

#include <type_traits>

#include "KCameraManager.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/queue.h"

namespace KDrone
{
constexpr UBaseType_t K_FRAME_QUEUE_LENGTH = 1;
// 모든 프레임의 반환을 수용하여 Network Task가 반환 정보를 잃지 않도록 합니다.
constexpr UBaseType_t K_RETURNED_FRAME_QUEUE_LENGTH = K_CAMERA_FRAME_BUFFER_COUNT;
static_assert(std::is_trivially_copyable<Frame>::value, "Frame must support FreeRTOS Queue byte copying");

// captureEvents의 비트. 네트워크가 준비된 동안에만 촬영한다.
constexpr EventBits_t K_NETWORK_READY_BIT = BIT0;
constexpr EventBits_t K_CAPTURE_STOP_BIT = BIT1;

// KApp이 만들고 해제한다. Task는 서로를 모르고 이 핸들로만 프레임과 신호를 주고받는다.
struct FrameQueues
{
    QueueHandle_t readyFrames = nullptr;
    QueueHandle_t returnedFrames = nullptr;
    EventGroupHandle_t captureEvents = nullptr;
};
} // namespace KDrone
