#pragma once

#include <type_traits>

#include "KCameraManager.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

namespace KDrone
{
constexpr UBaseType_t kFrameQueueLength = 1;
// 모든 프레임의 반환을 수용하여 Network Task가 반환 정보를 잃지 않도록 합니다.
constexpr UBaseType_t kReturnedFrameQueueLength = kCameraFrameBufferCount;
static_assert(std::is_trivially_copyable<Frame>::value, "Frame must support FreeRTOS Queue byte copying");

struct FrameQueues
{
    QueueHandle_t readyFrames = nullptr;
    QueueHandle_t returnedFrames = nullptr;
};
} // namespace KDrone
