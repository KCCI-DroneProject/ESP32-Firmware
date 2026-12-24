#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "esp_err.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "lwip/sockets.h"

namespace KDrone
{
class KNetworkManager final
{
  public:
    // 공통 Header 식별자: 네트워크 바이트 순서로 기록하면 ASCII "KC"입니다.
    // 정수의 메모리를 그대로 복사하지 않고, 직렬화할 때 Big-endian으로 기록합니다.
    static constexpr std::uint16_t kPacketMagic = 0x4B43U;

    static KNetworkManager &getInstance() noexcept;

    KNetworkManager(const KNetworkManager &) = delete;
    KNetworkManager(KNetworkManager &&) = delete;
    KNetworkManager &operator=(const KNetworkManager &) = delete;
    KNetworkManager &operator=(KNetworkManager &&) = delete;

    esp_err_t WIFIInit(esp_event_handler_t eventHandler) noexcept;
    esp_err_t WIFIConnect() noexcept;
    esp_err_t WIFIDisconnect() noexcept;
    esp_err_t WIFIDeinit() noexcept;
    bool isWIFIConnected() const noexcept;
    bool isIPReady() const noexcept;

    // UDP 함수와 상태 조회는 Network Task 하나에서 순차적으로 호출합니다.
    // 초기화 성공은 로컬 소켓 준비를 뜻하며 상대 프로그램의 수신을 보장하지 않습니다.
    esp_err_t UDPInit(const char *serverIp, std::uint16_t serverPort) noexcept;
    esp_err_t Send(const std::uint8_t *data, std::size_t size) noexcept;
    esp_err_t UDPDeinit() noexcept;
    bool isUDPReady() const noexcept;

    void handleWIFIEvent(esp_event_base_t eventBase, std::int32_t eventId, void *eventData) noexcept;

  private:
    KNetworkManager() = default;
    ~KNetworkManager() noexcept;

    esp_err_t setInitWIFIConfig() noexcept;
    esp_err_t setWIFIConfig(const char ssid[], const char password[]) noexcept;

    wifi_init_config_t InitWIFIConfig{};
    wifi_config_t wifiConfig{};
    esp_netif_t *wifiNetif{nullptr};
    esp_event_handler_instance_t wifiConnectedEventHandler{nullptr};
    esp_event_handler_instance_t wifiDisconnectedEventHandler{nullptr};
    esp_event_handler_instance_t ipGotEventHandler{nullptr};
    esp_event_handler_instance_t ipLostEventHandler{nullptr};
    std::atomic<bool> wifiInitialized{false};
    std::atomic<bool> wifiStarted{false};

    // AP 연결 여부이며, IP 주소 획득 여부는 포함하지 않습니다.
    std::atomic<bool> wifiConnected{false};
    std::atomic<bool> ipReady{false};
    int udpSocket = -1;
    sockaddr_in serverAddress{};
    // 의도적인 해제 요청 후, 해제 이벤트 처리가 끝날 때까지 true입니다.
    std::atomic<bool> wifiDisconnectRequested{false};
};
} // namespace KDrone
