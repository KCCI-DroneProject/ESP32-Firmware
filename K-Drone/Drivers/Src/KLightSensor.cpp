#include "KLightSensor.h"
#include "sdkconfig.h"

namespace KDrone
{
float KLightSensor::VisibleLux(std::uint16_t ch0, std::uint16_t ch1)
{
    if (ch0 + ch1 == 0)
        return 0;
    const float ratio = static_cast<float>(ch1) / (ch0 + ch1);
    // LTR-303ALS, gain 1x and 100 ms integration.
    if (ratio < 0.45f)
        return 1.7743f * ch0 + 1.1059f * ch1;
    if (ratio < 0.64f)
        return 4.2785f * ch0 - 1.9548f * ch1;
    if (ratio < 0.85f)
        return 0.5926f * ch0 + 0.1185f * ch1;
    return 0;
}

esp_err_t KLightSensor::Initialize()
{
    if (lightSensor)
        return ESP_ERR_INVALID_STATE;
    esp_err_t result;
    i2c_master_bus_handle_t bus = nullptr;
#if CONFIG_SCCB_HARDWARE_I2C_PORT1
    constexpr int K_CAMERA_BUS_PORT = 1;
#else
    constexpr int K_CAMERA_BUS_PORT = 0;
#endif
    result = i2c_master_get_bus_handle(K_CAMERA_BUS_PORT, &bus);
    if (result != ESP_OK)
        return result;
    i2c_device_config_t device{};
    device.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    device.device_address = 0x29;
    device.scl_speed_hz = 100000;
    result = i2c_master_bus_add_device(bus, &device, &lightSensor);
    if (result != ESP_OK)
        return result;
    const uint8_t rate[] = {0x85, 0x01}; // 100 ms integration, 100 ms repeat
    const uint8_t active[] = {0x80, 0x01};
    result = i2c_master_transmit(lightSensor, rate, sizeof(rate), 20);
    if (result == ESP_OK)
        result = i2c_master_transmit(lightSensor, active, sizeof(active), 20);
    if (result != ESP_OK)
        KLightSensor::Deinitialize();
    return result;
}

esp_err_t KLightSensor::ReadLux(float &lux)
{
    if (!lightSensor)
        return ESP_ERR_INVALID_STATE;
    const uint8_t reg = 0x88;
    const uint8_t statusReg = 0x8c;
    uint8_t status = 0;
    if (i2c_master_transmit_receive(lightSensor, &statusReg, 1, &status, 1, 20) != ESP_OK ||
        !(status & 0x04) || (status & 0x80))
    {
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t data[4]{};
    // Burst order: CH1 low/high, CH0 low/high.
    const auto result = i2c_master_transmit_receive(lightSensor, &reg, 1, data, sizeof(data), 20);
    if (result != ESP_OK)
    {
        return result;
    }
    lux = KLightSensor::VisibleLux(data[2] | (data[3] << 8), data[0] | (data[1] << 8));
    return ESP_OK;
}

void KLightSensor::Deinitialize()
{
    if (!lightSensor)
        return;
    const uint8_t standby[] = {0x80, 0};
    i2c_master_transmit(lightSensor, standby, sizeof(standby), 20);
    i2c_master_bus_rm_device(lightSensor);
    lightSensor = nullptr;
}
}
