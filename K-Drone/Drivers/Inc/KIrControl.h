#pragma once
#include "esp_err.h"

namespace KDrone
{
// Tokay-Lite의 IR-cut 필터와 IR LED 출력 제어입니다.
class KIrControl final
{
  public:
    esp_err_t initialize();
    esp_err_t setNightMode(bool night);
    void deinitialize();

  private:
    bool initialized = false;
};
}
