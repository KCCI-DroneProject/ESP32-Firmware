#pragma once

#include "KCameraTask.h"
#include "KNetworkTask.h"

namespace KDrone
{
class KApp final
{
  public:
    KApp() = default;
    KApp(const KApp &) = delete;
    KApp &operator=(const KApp &) = delete;

    esp_err_t Init();
    esp_err_t Run();
    esp_err_t Deinit();

  private:
    esp_err_t InitializeTokayPower();
    esp_err_t InitializePowerManagement();

    KCameraTask cameraTask;
    KNetworkTask networkTask;
    FrameQueues frameQueues{};
    bool cameraInitialized = false;
    bool networkInitialized = false;
};
}
