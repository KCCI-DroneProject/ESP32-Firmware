#include "KNetworkManager.h"

#include "esp_log.h"
#include "esp_wifi_default.h"
#include "nvs_flash.h"

#include <cstring>

namespace
{
constexpr const char *kNetworkManagerTag = "KNetworkManager";
const char *WIFI_SSID = "kcci603";
const char *WIFI_PASSWORD = "@kcci603!";
} // namespace

namespace KDrone
{
KNetworkManager &KNetworkManager::getInstance() noexcept
{
    static KNetworkManager manager;
    return manager;
}

KNetworkManager::~KNetworkManager()
{
    const esp_err_t result = this->WIFIDeinit();
    if (result != ESP_OK)
    {
        ESP_LOGE(kNetworkManagerTag, "failed to deinitialize wifi: %s", esp_err_to_name(result));
    }
}

bool KNetworkManager::isWIFIConnected() const noexcept { return this->wifiConnected.load(); }

void KNetworkManager::handleWIFIEvent(esp_event_base_t eventBase, std::int32_t eventId, void *eventData) noexcept
{
    if (eventBase != WIFI_EVENT)
    {
        return;
    }

    if (eventId == WIFI_EVENT_STA_CONNECTED)
    {
        this->wifiInitialized.store(true);
        this->wifiStarted.store(true);
        this->wifiDisconnectRequested.store(false);
        this->wifiConnected.store(true);
        ESP_LOGI(kNetworkManagerTag, "wifi connected to AP");
    }
    else if (eventId == WIFI_EVENT_STA_DISCONNECTED)
    {
        this->wifiConnected.store(false);
        // AP 해제 후에도 드라이버는 초기화 및 시작 상태를 유지합니다.
        // 드라이버 종료 시에는 먼저 이 콜백을 해제합니다.
        this->wifiInitialized.store(true);
        this->wifiStarted.store(true);
        const bool disconnectRequested = this->wifiDisconnectRequested.exchange(false);
        const auto *event = static_cast<const wifi_event_sta_disconnected_t *>(eventData);
        if (event != nullptr)
        {
            ESP_LOGW(kNetworkManagerTag, "wifi disconnected: reason=%u, requested=%s",
                     static_cast<unsigned>(event->reason), disconnectRequested ? "yes" : "no");
        }
    }
}

esp_err_t KNetworkManager::setInitWIFIConfig() noexcept
{
    this->InitWIFIConfig = WIFI_INIT_CONFIG_DEFAULT();
    return ESP_OK;
}

esp_err_t KNetworkManager::setWIFIConfig(const char ssid[], const char pwd[]) noexcept
{
    strncpy((char *)this->wifiConfig.sta.ssid, ssid, sizeof(this->wifiConfig.sta.ssid));
    strncpy((char *)this->wifiConfig.sta.password, pwd, sizeof(this->wifiConfig.sta.password));

    return ESP_OK;
}

esp_err_t KNetworkManager::WIFIInit(esp_event_handler_t eventHandler) noexcept
{
    if (eventHandler == nullptr)
    {
        return ESP_ERR_INVALID_ARG;
    }
    if (this->wifiNetif != nullptr || this->wifiInitialized.load())
    {
        return ESP_ERR_INVALID_STATE;
    }

    this->wifiConnected.store(false);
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
        const esp_err_t cleanupResult = this->WIFIDeinit();
        if (cleanupResult != ESP_OK)
        {
            ESP_LOGW(kNetworkManagerTag, "wifi cleanup failed: %s", esp_err_to_name(cleanupResult));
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
    result = setInitWIFIConfig();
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

    result = esp_wifi_set_mode(WIFI_MODE_STA);
    if (result != ESP_OK)
    {
        return failInitialization(result);
    }
    result = setWIFIConfig(WIFI_SSID, WIFI_PASSWORD);
    if (result != ESP_OK)
    {
        return failInitialization(result);
    }
    result = esp_wifi_set_config(WIFI_IF_STA, &this->wifiConfig);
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

esp_err_t KNetworkManager::WIFIDeinit() noexcept
{
    this->wifiDisconnectRequested.store(true);
    this->wifiConnected.store(false);

    // 정지로 발생하는 해제 이벤트가 드라이버 상태를 다시 true로 바꾸지 않도록
    // 두 콜백을 먼저 해제한 뒤 드라이버를 정지합니다.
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

esp_err_t KNetworkManager::WIFIConnect() noexcept
{
    if (!this->wifiStarted.load())
    {
        return ESP_ERR_WIFI_NOT_STARTED;
    }

    this->wifiDisconnectRequested.store(false);
    const esp_err_t result = esp_wifi_connect();
    if (result != ESP_OK)
    {
        return result;
    }
    ESP_LOGI(kNetworkManagerTag, "wifi connection requested; waiting for AP connection");
    return ESP_OK;
}

esp_err_t KNetworkManager::WIFIDisconnect() noexcept
{
    this->wifiDisconnectRequested.store(true);
    this->wifiConnected.store(false);
    if (!this->wifiStarted.load())
    {
        return ESP_ERR_WIFI_NOT_STARTED;
    }
    return esp_wifi_disconnect();
}

} // namespace KDrone
