#pragma once

#include "KFrameQueues.h"
#include "KNetworkManager.h"
#include "KPacketType.h"
#include "KTask.h"
#include <array>
#include <cstdint>

#include "esp_err.h"

namespace KDrone
{
class KNetworkTask final : public KTask
{
  public:
    // KNetworkManager를 초기화한 뒤 호출합니다. Wi-Fi 연결과 UDP 준비는 Task 안에서 합니다.
    esp_err_t Start(const FrameQueues &queues);

  private:
    void Run() override;

    static constexpr std::uint32_t K_STACK_BYTES = 4096;
    static constexpr UBaseType_t K_PRIORITY = 5;
    static constexpr BaseType_t K_CORE_ID = 0;
    FrameQueues frameQueues{};
    // 하나의 Network Task가 재사용하는 송신 버퍼로, Task 스택에 큰 배열을 만들지 않습니다.
    std::array<std::uint8_t, KFrameHeader::K_MAX_PACKET_SIZE> txBuffer{};
    esp_err_t SendFrame(KNetworkManager &manager, const Frame &frame);
};
} // namespace KDrone
