#pragma once

#include "KFrameQueues.h"
#include "KNetworkManager.h"
#include <atomic>
#include <cstdint>

#include "esp_err.h"
#include "esp_event.h"
#include "freertos/FreeRTOS.h"

namespace KDrone
{

// 필드는 호스트 바이트 순서로 보관합니다. 전송 시 아래 순서대로 Big-endian 직렬화가 필요합니다.
// 이 구조체의 메모리나 sizeof(FrameHeader)를 그대로 UDP 전송에 사용하지 않습니다.
struct FrameHeader
{
    static constexpr std::uint16_t kSerializedSize = 40;

    std::uint32_t magic = KNetworkManager::kFrameMagic; // 0: ASCII "KCAM"
    std::uint8_t version = 1;                           // 4: 프로토콜 버전
    std::uint8_t codec = 1;                             // 5: 프로토콜에서 1 = JPEG (pixformat_t와 별개)
    std::uint16_t headerSize = kSerializedSize;         // 6: 직렬화된 Header 길이
    std::uint32_t streamId = 0;                         // 8: 송신 세션 식별자
    std::uint32_t frameId = 0;                          // 12: 프레임 번호
    std::uint64_t timestampUs = 0;                      // 16: ESP32 프레임 획득 시각
    std::uint32_t frameSize = 0;                        // 24: 전체 JPEG 길이
    std::uint16_t chunkIndex = 0;                       // 28: 조각 번호 (0부터 시작)
    std::uint16_t chunkCount = 0;                       // 30: 전체 조각 수
    std::uint16_t chunkSize = 1160;                     // 32: 기준 JPEG 분할 크기 (추후 조정 가능)
    std::uint16_t payloadSize = 0;                      // 34: 이 패킷의 실제 JPEG 조각 길이
    std::uint32_t frameCrc32 = 0;                       // 36: 전체 JPEG의 CRC-32/ISO-HDLC
};

// 최초 조각의 Header와 JPEG 데이터 뷰입니다. 직렬화된 UDP 버퍼는 아닙니다.
// data는 원본 프레임을 빌려 쓰므로 프레임 반환 이후에는 사용할 수 없습니다.
struct FramePacket
{
    FrameHeader header{};
    const std::uint8_t *data = nullptr;
};

class KNetworkTask final
{
  public:
    // ESP_OK는 Task 생성 성공을 의미하며 Wi-Fi 연결 완료는 비동기입니다.
    static esp_err_t start(const FrameQueues &queues);
    // 실행 중인 Task에 종료를 요청합니다. 자원 정리는 Task에서 수행합니다.
    static void end() noexcept;

  private:
    KNetworkTask() = delete;

    static void networkTaskFun(void *arg);
    static void wifiEvnetHandler(void *arg, esp_event_base_t eventBase, std::int32_t eventId, void *eventData) noexcept;
    // JPEG 전체의 CRC-32/ISO-HDLC를 계산합니다. 결과는 호스트 바이트 순서입니다.
    // 실패 시 outCrc32는 0이며, 성공 여부는 반환값으로 확인합니다.
    static esp_err_t crc32(const Frame &frame, std::uint32_t &outCrc32) noexcept;

    static constexpr std::uint32_t kStackBytes = 4096;
    static constexpr UBaseType_t kPriority = 5;
    static std::atomic<bool> isStarted;
    static std::atomic<bool> isStopRequested;
    static FrameQueues frameQueues;
    static esp_err_t constructPacket(const struct Frame &, struct FramePacket &) noexcept;
};
} // namespace KDrone
