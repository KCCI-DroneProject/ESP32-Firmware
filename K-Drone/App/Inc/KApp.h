#pragma once

#include "KCameraTask.h"
#include "KNetworkTask.h"

namespace KDrone
{
class KApp final
{
  public:
    KApp();
    KApp(const KApp &) = delete;
    KApp &operator=(const KApp &) = delete;

    esp_err_t init();
    esp_err_t start();
    esp_err_t end();
    bool shouldStop() const noexcept;

  private:
    esp_err_t initializeTokayPower();

    KCameraTask &cameraTask;
    KNetworkTask &networkTask;
    FrameQueues frameQueues{};
    bool cameraInitialized = false;
    bool networkInitialized = false;
    bool started = false;
};
}
