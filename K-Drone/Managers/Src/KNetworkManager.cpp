#include "KNetworkManager.h"

#include "KLogger.h"
#include "esp_wifi_default.h"
#include "lwip/inet.h"
#include "nvs_flash.h"

#include <cerrno>
#include <cstring>

namespace KDrone
{
KNetworkManager::~KNetworkManager()
{
    const esp_err_t result = this->Deinit();
    if (result != ESP_OK)
    {
        KLOG_ERROR("failed to deinitialize wifi: %s", esp_err_to_name(result));
    }
}

esp_err_t KNetworkManager::UDPInit(const char *serverIp, std::uint16_t serverPort)
{
    if (serverIp == nullptr || serverPort == 0)
    {
        return ESP_ERR_INVALID_ARG;
    }

    sockaddr_in destination{};
    destination.sin_family = AF_INET;
    destination.sin_port = htons(serverPort);
    if (inet_pton(AF_INET, serverIp, &destination.sin_addr) != 1)
    {
        return ESP_ERR_INVALID_ARG;
    }
    if (!this->IsIPReady() || this->udpSocket >= 0)
    {
        return ESP_ERR_INVALID_STATE;
    }

    const int descriptor = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (descriptor < 0)
    {
        KLOG_ERROR("failed to create UDP socket: errno=%d", errno);
        return ESP_FAIL;
    }

    // 송신 대기가 프레임 반환이나 Task 종료를 오래 막지 않도록 제한합니다.
    timeval timeout{};
    timeout.tv_usec = 20000;
    if (setsockopt(descriptor, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout)) != 0)
    {
        KLOG_ERROR("failed to set UDP send timeout: errno=%d", errno);
        close(descriptor);
        return ESP_FAIL;
    }
    // 상대가 먼저 명령을 보낼 수 있도록 수신 포트를 고정합니다. 목적지와 같은 번호를 씁니다.
    sockaddr_in local{};
    local.sin_family = AF_INET;
    local.sin_port = htons(serverPort);
    local.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(descriptor, reinterpret_cast<const sockaddr *>(&local), sizeof(local)) != 0)
    {
        KLOG_ERROR("failed to bind UDP port %u: errno=%d", static_cast<unsigned>(serverPort), errno);
        close(descriptor);
        return ESP_FAIL;
    }
    if (!this->IsIPReady())
    {
        close(descriptor);
        return ESP_ERR_INVALID_STATE;
    }

    this->serverAddress = destination;
    this->udpSocket = descriptor;
    KLOG_INFO("UDP socket ready: destination=%s:%u", serverIp, static_cast<unsigned>(serverPort));
    return ESP_OK;
}

esp_err_t KNetworkManager::Send(const std::uint8_t *data, std::size_t size)
{
    if (data == nullptr)
    {
        return ESP_ERR_INVALID_ARG;
    }
    if (size == 0 || size > 65507)
    {
        return ESP_ERR_INVALID_SIZE;
    }
    if (!this->IsUDPReady())
    {
        return ESP_ERR_INVALID_STATE;
    }

    const ssize_t sent = sendto(this->udpSocket, data, size, 0,
                                reinterpret_cast<const sockaddr *>(&this->serverAddress), sizeof(this->serverAddress));
    if (sent < 0)
    {
        const int error = errno;
        KLOG_WARN("UDP send failed: errno=%d", error);
        if (error == EAGAIN || error == EWOULDBLOCK)
        {
            return ESP_ERR_TIMEOUT;
        }
        if (error == ENOMEM || error == ENOBUFS)
        {
            return ESP_ERR_NO_MEM;
        }
        return ESP_FAIL;
    }
    return static_cast<std::size_t>(sent) == size ? ESP_OK : ESP_FAIL;
}

esp_err_t KNetworkManager::Receive(std::uint8_t *buffer, std::size_t capacity, std::size_t &outSize)
{
    outSize = 0;
    if (buffer == nullptr || capacity == 0)
    {
        return ESP_ERR_INVALID_ARG;
    }
    if (!this->HasUDPSocket())
    {
        return ESP_ERR_INVALID_STATE;
    }

    const ssize_t received = recv(this->udpSocket, buffer, capacity, MSG_DONTWAIT);
    if (received < 0)
    {
        const int error = errno;
        if (error == EAGAIN || error == EWOULDBLOCK)
        {
            return ESP_ERR_NOT_FOUND;
        }
        KLOG_WARN("UDP receive failed: errno=%d", error);
        return ESP_FAIL;
    }
    outSize = static_cast<std::size_t>(received);
    return ESP_OK;
}

esp_err_t KNetworkManager::UDPDeinit()
{
    const int descriptor = this->udpSocket;
    this->udpSocket = -1;
    this->serverAddress = {};
    if (descriptor >= 0 && close(descriptor) != 0)
    {
        KLOG_WARN("failed to close UDP socket: errno=%d", errno);
        return ESP_FAIL;
    }
    return ESP_OK;
}

void KNetworkManager::HandleWIFIEvent(esp_event_base_t eventBase, std::int32_t eventId, void *eventData)
{
    if (eventBase == IP_EVENT)
    {
        if (eventId == IP_EVENT_STA_GOT_IP)
        {
            const auto *event = static_cast<const ip_event_got_ip_t *>(eventData);
            if (event == nullptr || event->ip_info.ip.addr == 0 || !this->wifiConnected.load())
            {
                return;
            }
            this->ipReady.store(true);
            KLOG_INFO("station got IP: " IPSTR, IP2STR(&event->ip_info.ip));
        }
        else if (eventId == IP_EVENT_STA_LOST_IP)
        {
            this->ipReady.store(false);
            KLOG_WARN("station lost IP");
        }
        return;
    }
    if (eventBase != WIFI_EVENT)
    {
        return;
    }

    if (eventId == WIFI_EVENT_STA_CONNECTED)
    {
        this->ipReady.store(false);
        this->wifiInitialized.store(true);
        this->wifiStarted.store(true);
        this->wifiDisconnectRequested.store(false);
        this->wifiConnected.store(true);
        KLOG_INFO("wifi connected to AP");
    }
    else if (eventId == WIFI_EVENT_STA_DISCONNECTED)
    {
        this->ipReady.store(false);
        this->wifiConnected.store(false);
        // AP 해제 후에도 드라이버는 초기화 및 시작 상태를 유지합니다.
        // 드라이버 종료 시에는 먼저 이 콜백을 해제합니다.
        this->wifiInitialized.store(true);
        this->wifiStarted.store(true);
        const bool disconnectRequested = this->wifiDisconnectRequested.exchange(false);
        const auto *event = static_cast<const wifi_event_sta_disconnected_t *>(eventData);
        if (event != nullptr)
        {
            KLOG_WARN("wifi disconnected: reason=%u, requested=%s",
                      static_cast<unsigned>(event->reason), disconnectRequested ? "yes" : "no");
        }
    }
}

esp_err_t KNetworkManager::SetInitWIFIConfig()
{
    this->InitWIFIConfig = WIFI_INIT_CONFIG_DEFAULT();
    return ESP_OK;
}

esp_err_t KNetworkManager::SetWIFIConfig(const char ssid[], const char pwd[])
{
    if (ssid == nullptr || pwd == nullptr)
    {
        return ESP_ERR_INVALID_ARG;
    }
    strncpy((char *)this->wifiConfig.sta.ssid, ssid, sizeof(this->wifiConfig.sta.ssid) - 1);
    this->wifiConfig.sta.ssid[sizeof(this->wifiConfig.sta.ssid) - 1] = '\0';
    strncpy((char *)this->wifiConfig.sta.password, pwd, sizeof(this->wifiConfig.sta.password) - 1);
    this->wifiConfig.sta.password[sizeof(this->wifiConfig.sta.password) - 1] = '\0';

    return ESP_OK;
}

esp_err_t KNetworkManager::Init()
{
    if (this->wifiNetif != nullptr || this->wifiInitialized.load())
    {
        return ESP_ERR_INVALID_STATE;
    }

    this->wifiConnected.store(false);
    this->ipReady.store(false);
    this->wifiDisconnectRequested.store(false);

    // Wi-Fi 드라이버 설정을 저장할 기본 NVS를 준비.
    esp_err_t result = nvs_flash_init();
    if (result != ESP_OK)
    {
        return result;
    }
    // 네트워크 인터페이스와 이벤트 루프를 준비.
    result = esp_netif_init();
    if (result != ESP_OK)
    {
        return result;
    }
    result = esp_event_loop_create_default();
    if (result != ESP_OK && result != ESP_ERR_INVALID_STATE)
    {
        return result;
    }

    const auto failInitialization = [this](esp_err_t error)
    {
        const esp_err_t cleanupResult = this->Deinit();
        if (cleanupResult != ESP_OK)
        {
            KLOG_WARN("wifi cleanup failed: %s", esp_err_to_name(cleanupResult));
        }
        return error;
    };

    // 기본 Station 네트워크 인터페이스 만듦
    this->wifiNetif = esp_netif_create_default_wifi_sta();
    if (this->wifiNetif == nullptr)
    {
        return ESP_ERR_NO_MEM;
    }
    // wifi driver 초기화
    result = SetInitWIFIConfig();
    if (result != ESP_OK)
    {
        return failInitialization(result);
    }
    result = esp_wifi_init(&this->InitWIFIConfig);
    if (result != ESP_OK)
    {
        return failInitialization(result);
    }
    this->wifiInitialized.store(true);

    const esp_event_handler_t eventHandler = [](void *arg, esp_event_base_t eventBase, std::int32_t eventId,
                                                void *eventData)
    { static_cast<KNetworkManager *>(arg)->HandleWIFIEvent(eventBase, eventId, eventData); };

    // 드라이버를 시작하기 전에 콜백을 등록하여 초기 이벤트도 처리합니다.
    result = esp_event_handler_instance_register(WIFI_EVENT, WIFI_EVENT_STA_CONNECTED, eventHandler, this,
                                                 &this->wifiConnectedEventHandler);
    if (result != ESP_OK)
    {
        return failInitialization(result);
    }
    result = esp_event_handler_instance_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, eventHandler, this,
                                                 &this->wifiDisconnectedEventHandler);
    if (result != ESP_OK)
    {
        return failInitialization(result);
    }

    result = esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, eventHandler, this,
                                                 &this->ipGotEventHandler);
    if (result != ESP_OK)
    {
        return failInitialization(result);
    }
    result = esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_LOST_IP, eventHandler, this,
                                                 &this->ipLostEventHandler);
    if (result != ESP_OK)
    {
        return failInitialization(result);
    }

    result = esp_wifi_set_mode(WIFI_MODE_STA);
    if (result != ESP_OK)
    {
        return failInitialization(result);
    }
    result = esp_wifi_start();
    if (result != ESP_OK)
    {
        return failInitialization(result);
    }
    this->wifiStarted.store(true);
    return ESP_OK;
}

esp_err_t KNetworkManager::Deinit()
{
    this->wifiDisconnectRequested.store(true);
    this->wifiConnected.store(false);
    this->ipReady.store(false);
    const esp_err_t udpResult = this->UDPDeinit();
    if (udpResult != ESP_OK)
    {
        KLOG_WARN("UDP cleanup failed: %s", esp_err_to_name(udpResult));
    }

    // 정지로 발생하는 해제 이벤트가 드라이버 상태를 다시 true로 바꾸지 않도록
    // 콜백을 먼저 해제한 뒤 드라이버를 정지합니다.
    if (this->ipGotEventHandler != nullptr)
    {
        const esp_err_t result =
            esp_event_handler_instance_unregister(IP_EVENT, IP_EVENT_STA_GOT_IP, this->ipGotEventHandler);
        if (result != ESP_OK)
        {
            return result;
        }
        this->ipGotEventHandler = nullptr;
    }
    if (this->ipLostEventHandler != nullptr)
    {
        const esp_err_t result =
            esp_event_handler_instance_unregister(IP_EVENT, IP_EVENT_STA_LOST_IP, this->ipLostEventHandler);
        if (result != ESP_OK)
        {
            return result;
        }
        this->ipLostEventHandler = nullptr;
    }
    if (this->wifiConnectedEventHandler != nullptr)
    {
        const esp_err_t result = esp_event_handler_instance_unregister(WIFI_EVENT, WIFI_EVENT_STA_CONNECTED,
                                                                       this->wifiConnectedEventHandler);
        if (result != ESP_OK)
        {
            return result;
        }
        this->wifiConnectedEventHandler = nullptr;
    }
    if (this->wifiDisconnectedEventHandler != nullptr)
    {
        const esp_err_t result = esp_event_handler_instance_unregister(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED,
                                                                       this->wifiDisconnectedEventHandler);
        if (result != ESP_OK)
        {
            return result;
        }
        this->wifiDisconnectedEventHandler = nullptr;
    }

    this->wifiConnected.store(false);
    this->wifiDisconnectRequested.store(false);
    if (this->wifiStarted.load())
    {
        const esp_err_t result = esp_wifi_stop();
        if (result != ESP_OK)
        {
            return result;
        }
        this->wifiStarted.store(false);
    }

    if (this->wifiInitialized.load())
    {
        const esp_err_t result = esp_wifi_deinit();
        if (result != ESP_OK)
        {
            return result;
        }
        this->wifiInitialized.store(false);
    }
    if (this->wifiNetif != nullptr)
    {
        esp_netif_destroy_default_wifi(this->wifiNetif);
        this->wifiNetif = nullptr;
    }

    // 기본 이벤트 루프, ESP-NETIF 기반, NVS는 다른 컴포넌트와 공유하므로 유지합니다.
    return ESP_OK;
}

esp_err_t KNetworkManager::WIFIConnect(const char ssid[], const char password[])
{
    if (!this->wifiStarted.load())
    {
        return ESP_ERR_WIFI_NOT_STARTED;
    }

    esp_err_t result = SetWIFIConfig(ssid, password);
    if (result != ESP_OK)
    {
        return result;
    }
    result = esp_wifi_set_config(WIFI_IF_STA, &this->wifiConfig);
    if (result != ESP_OK)
    {
        return result;
    }
    this->wifiDisconnectRequested.store(false);
    result = esp_wifi_connect();
    if (result != ESP_OK)
    {
        return result;
    }
    KLOG_INFO("wifi connection requested; waiting for AP connection");
    return ESP_OK;
}

esp_err_t KNetworkManager::WIFIDisconnect()
{
    this->wifiDisconnectRequested.store(true);
    this->wifiConnected.store(false);
    this->ipReady.store(false);
    if (!this->wifiStarted.load())
    {
        return ESP_ERR_WIFI_NOT_STARTED;
    }
    return esp_wifi_disconnect();
}

} // namespace KDrone
