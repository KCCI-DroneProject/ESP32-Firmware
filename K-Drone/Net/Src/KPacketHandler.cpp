#include "KPacketHandler.h"

#include "KCmd.h"
#include "KDeserializer.h"
#include "KLogger.h"
#include "KNetworkManager.h"
#include "KProtocol.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace KDrone
{
namespace
{
constexpr std::size_t K_MAX_RECEIVE_PAYLOAD_SIZE = 256; // 더 긴 패킷은 버린다.

struct KPacketRoute
{
    std::uint16_t messageId;
    // payload는 함수가 끝날 때까지만 유효하다.
    void (*handler)(std::span<const std::uint8_t> payload);
};

// 터미널에 입력한 것과 똑같이 실행한다. 출력도 USB 터미널에 나온다.
void OnCommand(std::span<const std::uint8_t> payload)
{
    static KCmd cmd; // USB 터미널에서 입력 중인 줄과 섞이지 않게 따로 둔다.
    for (const std::uint8_t byte : payload)
    {
        cmd.ProcessChar(static_cast<char>(byte));
    }
    cmd.ProcessChar('\n');
}

// ESP32가 받는 패킷과 처리 함수
constexpr std::array K_PACKET_ROUTES{
    KPacketRoute{K_REQ_COMMAND, OnCommand},
};
} // namespace

void KPacketHandler::ProcessPacket()
{
    std::array<std::uint8_t, KPacketHeader::K_SERIALIZED_SIZE + K_MAX_RECEIVE_PAYLOAD_SIZE> packet{};
    std::size_t size = 0;
    if (KNetworkManager::GetInstance().Receive(packet.data(), packet.size(), size) != ESP_OK)
    {
        return;
    }

    const std::span<const std::uint8_t> received(packet.data(), size);
    KDeserializer reader(received);
    KPacketHeader header;
    reader >> header;
    if (!reader.IsValid() || GetDevice(header.messageId) != KDevice::ESP32)
    {
        return;
    }
    const std::span<const std::uint8_t> payload = received.subspan(KPacketHeader::K_SERIALIZED_SIZE);
    // 버퍼보다 길어 잘린 패킷도 여기서 걸러진다.
    if (header.payloadSize != payload.size())
    {
        KLOG_WARN("packet dropped: id=0x%04x size mismatch", static_cast<unsigned>(header.messageId));
        return;
    }

    const std::uint16_t messageId = RemoveDevice(header.messageId);
    for (const KPacketRoute &route : K_PACKET_ROUTES)
    {
        if (route.messageId == messageId)
        {
            route.handler(payload);
            return;
        }
    }
    KLOG_DEBUG("unknown packet: id=0x%04x", static_cast<unsigned>(header.messageId));
}
} // namespace KDrone
