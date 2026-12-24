#pragma once

#include "KFrameQueues.h"
#include "KNetworkManager.h"
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

#include "esp_err.h"
#include "esp_event.h"
#include "freertos/FreeRTOS.h"

namespace KDrone
{

// 필드는 호스트 바이트 순서로 보관하고, 전송 시 Big-endian으로 직렬화합니다.
// 구조체의 메모리나 sizeof 값을 그대로 UDP 전송에 사용하지 않습니다.
struct KCommonHeader
{
    static constexpr std::uint16_t kSerializedSize = 8;

    std::uint16_t magic = KNetworkManager::kPacketMagic; // 0: ASCII "KC"
    std::uint16_t messageId = 0;                         // 2: 메시지 종류 (값은 추후 정의, 0은 임시값)
    std::uint32_t payloadSize = 0;                       // 4: 공통 Header 이후의 바이트 수
};

struct FrameHeader
{
    static constexpr std::uint16_t kSerializedSize = 6;
    static constexpr std::uint8_t kMaxChunkCount = 255;

    std::uint16_t frameId = 0;   // 프레임 Header 기준 0: 프레임 번호의 하위 16비트
    std::uint8_t chunkIndex = 0; // 기준 2: 0부터 chunkCount - 1
    std::uint8_t chunkCount = 0; // 기준 3: 실제 조각 수 (1~255)
    std::uint16_t chunkSize = 0; // 기준 4: 이 패킷에 담긴 실제 JPEG 조각 길이
};

// 선택한 조각의 Header와 JPEG 데이터 뷰입니다. 직렬화된 UDP 버퍼는 아닙니다.
// data는 원본 프레임을 빌려 쓰므로 프레임 반환 이후에는 사용할 수 없습니다.
struct FramePacket
{
    static constexpr std::uint16_t kMaxDatagramBytes = 1200;
    static constexpr std::uint16_t kMaxChunkBytes =
        kMaxDatagramBytes - KCommonHeader::kSerializedSize - FrameHeader::kSerializedSize;

    KCommonHeader commonHeader{};
    FrameHeader header{};
    const std::uint8_t *data = nullptr;
};

class KNetworkTask final
{
  public:
    // initNetwork가 Wi-Fi/IP/UDP를 준비한 뒤 start로 송신 태스크를 생성합니다.
    static esp_err_t initNetwork();
    static esp_err_t deInitNetwork();
    static bool checkIsStarted() noexcept;
    static bool checkStopRequested() noexcept;
    static esp_err_t start(const FrameQueues &queues);
    // 실행 중인 Task에 종료를 요청합니다. 자원 정리는 Task에서 수행합니다.
    static void end() noexcept;
    static KNetworkTask &getInstance()
    {
        static KNetworkTask task;
        return task;
    }
    KNetworkTask(const KNetworkTask &) = delete;
    KNetworkTask &operator=(const KNetworkTask &) = delete;

  private:
    KNetworkTask() = default;

    static void networkTaskFun(void *arg);
    static void wifiEvnetHandler(void *arg, esp_event_base_t eventBase, std::int32_t eventId, void *eventData) noexcept;

    static constexpr std::uint32_t kStackBytes = 4096;
    static constexpr UBaseType_t kPriority = 5;
    static constexpr BaseType_t kCoreId = 0;
    static std::atomic<bool> isStarted;
    static std::atomic<bool> isStopRequested;
    static FrameQueues frameQueues;
    // 하나의 Network Task가 재사용하는 송신 버퍼로, Task 스택에 큰 배열을 만들지 않습니다.
    static std::array<std::uint8_t, FramePacket::kMaxDatagramBytes> txBuffer;
    // messageId는 메시지 규격 확정 전까지 0입니다. 기본 호출은 첫 조각을 구성합니다.
    static esp_err_t constructPacket(const struct Frame &frame, struct FramePacket &outPacket,
                                     std::uint8_t chunkIndex = 0) noexcept;
    static esp_err_t serializePacket(const FramePacket &packet, std::uint8_t *buffer, std::size_t capacity,
                                     std::size_t &outSize) noexcept;
    static esp_err_t sendFrame(KNetworkManager &manager, const Frame &frame) noexcept;
};
} // namespace KDrone
