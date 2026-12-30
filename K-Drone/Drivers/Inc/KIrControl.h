#pragma once
#include "esp_err.h"

namespace KDrone
{
// Tokay-Lite의 IR-cut 필터와 IR LED 출력 제어입니다.
class KIrControl final
{
  public:
    static esp_err_t Initialize();
    static esp_err_t SetNightMode(bool night);
    static void Deinitialize();

  private:
    inline static bool isInitialized = false;
};
}
