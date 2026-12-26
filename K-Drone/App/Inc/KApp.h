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

    esp_err_t Init();
    esp_err_t Start();
    esp_err_t End();
    bool ShouldStop() const noexcept;

  private:
    esp_err_t InitializeTokayPower();

    KCameraTask &cameraTask;
    KNetworkTask &networkTask;
    FrameQueues frameQueues{};
    bool cameraInitialized = false;
    bool networkInitialized = false;
    bool started = false;
};
}
