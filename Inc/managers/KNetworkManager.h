#pragma once

#include <atomic>
#include <cstdint>

#include "esp_err.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_wifi.h"

namespace KDrone
{
class KNetworkManager final
{
  public:
    // UDP 영상 Header 식별자: 네트워크 바이트 순서로 기록하면 ASCII "KCAM"입니다.
    // 정수의 메모리를 그대로 복사하지 않고, 직렬화할 때 Big-endian으로 기록합니다.
    static constexpr std::uint32_t kFrameMagic = 0x4B43414DU;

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
    std::atomic<bool> wifiInitialized{false};
    std::atomic<bool> wifiStarted{false};

    // AP 연결 여부이며, IP 주소 획득 여부는 포함하지 않습니다.
    std::atomic<bool> wifiConnected{false};
    // 의도적인 해제 요청 후, 해제 이벤트 처리가 끝날 때까지 true입니다.
    std::atomic<bool> wifiDisconnectRequested{false};
};
} // namespace KDrone
