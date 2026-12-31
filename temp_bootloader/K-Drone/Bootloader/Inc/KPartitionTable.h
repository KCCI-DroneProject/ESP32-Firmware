#pragma once

#include "esp_err.h"
#include "esp_flash_partitions.h"

namespace KDrone
{
struct KOtaPartitions final
{
    esp_partition_pos_t otaData{};
    esp_partition_pos_t otaApp0{};
    esp_partition_pos_t otaApp1{};
};

class KPartitionTable final
{
  public:
    // Flash 초기화 후 부트로더에서만 호출합니다. 실패하면 출력은 빈 상태입니다.
    [[nodiscard]] static esp_err_t Read_ota_partitions(KOtaPartitions &otaPartitions);

    // 두 OTA 기록을 읽고 필드·CRC·SDK 기준 유효 여부를 출력합니다. 부팅 대상을 변경하지 않습니다.
    // 유효한 기록이 하나 이상 있거나 두 기록이 모두 비어 있으면 ESP_OK, 그 외에는 ESP_FAIL입니다.
    // 파티션 입력 오류와 Flash 읽기 오류는 해당 오류값을 반환합니다.
    [[nodiscard]] static esp_err_t Read_ota_data(const esp_partition_pos_t &otaDataPartition);
};
} // namespace KDrone
