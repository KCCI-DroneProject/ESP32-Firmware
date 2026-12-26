#pragma once
#include "driver/i2c_master.h"
#include "esp_err.h"

namespace KDrone
{
// LTR-303ALS는 카메라 SCCB가 생성한 I2C 버스를 빌려 사용합니다.
class KLightSensor final
{
  public:
    KLightSensor() = default;
    KLightSensor(const KLightSensor &) = delete;
    KLightSensor &operator=(const KLightSensor &) = delete;
    esp_err_t Initialize();
    esp_err_t ReadLux(float &lux);
    void Deinitialize();

  private:
    i2c_master_dev_handle_t lightSensor = nullptr;
};
}
