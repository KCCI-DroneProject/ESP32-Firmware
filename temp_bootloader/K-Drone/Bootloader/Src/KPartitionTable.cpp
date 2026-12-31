#include "KPartitionTable.h"
#include "KAddresses.h"
#include "KLogger.h"

#include "bootloader_common.h"
#include "bootloader_utility.h"
#include "sdkconfig.h"
#include <algorithm>
#include <array>
#include <cstdint>

namespace KDrone
{
static const char *Get_ota_state_name(std::uint32_t otaState)
{
    switch (otaState)
    {
    case ESP_OTA_IMG_NEW:
        return "NEW";
    case ESP_OTA_IMG_PENDING_VERIFY:
        return "PENDING_VERIFY";
    case ESP_OTA_IMG_VALID:
        return "VALID";
    case ESP_OTA_IMG_INVALID:
        return "INVALID";
    case ESP_OTA_IMG_ABORTED:
        return "ABORTED";
    case ESP_OTA_IMG_UNDEFINED:
        return "UNDEFINED";
    default:
        return "UNKNOWN";
    }
}

esp_err_t KPartitionTable::Read_ota_partitions(KOtaPartitions &otaPartitions)
{
    // 컴파일 시 SDK 설정과 공통 헤더의 파티션 테이블 주소가 같은지 확인합니다.
    // 주소가 다르면 빌드를 중단하므로, 실행 중 발생하는 오류와는 별개입니다.
    static_assert(CONFIG_PARTITION_TABLE_OFFSET == K_PARTITION_TABLE_OFFSET,
                  "Configured partition table offset differs from K_PARTITION_TABLE_OFFSET.");

    // 1. 출력값과 SDK 임시 저장소를 초기화합니다.
    // 모든 검사를 통과한 뒤에만 출력값을 채워 실패 시 이전 결과가 남지 않도록 합니다.
    otaPartitions = {};
    bootloader_state_t bootState{};

    // 2. 0x8000의 파티션 테이블을 읽고 검증합니다. 실패하면 INVALID_STATE를 반환합니다.
    // SDK가 Flash 매핑, 테이블 검증(MD5 포함), Type/SubType별 분류와 매핑 해제를 담당합니다.
    KLOG_INFO("reading partition table at 0x%08" PRIx32, K_PARTITION_TABLE_OFFSET);
    if (!bootloader_utility_load_partition_table(&bootState))
    {
        KLOG_ERROR("partition table read or validation failed");
        return ESP_ERR_INVALID_STATE;
    }

    // 3. data/ota, app/ota_0, app/ota_1이 모두 존재하는지 확인합니다.
    // SDK 결과에서 offset이 0이면 해당 파티션을 찾지 못한 것이므로 NOT_FOUND를 반환합니다.
    if (bootState.ota_info.offset == 0 || bootState.ota[0].offset == 0 || bootState.ota[1].offset == 0)
    {
        KLOG_ERROR("missing OTA partition: data/ota=%d app/ota_0=%d app/ota_1=%d", bootState.ota_info.offset != 0,
                   bootState.ota[0].offset != 0, bootState.ota[1].offset != 0);
        return ESP_ERR_NOT_FOUND;
    }
    // 4. otadata는 최소 8KB(두 섹터), 각 앱 슬롯은 0보다 큰 크기여야 합니다.
    // 조건을 만족하지 않으면 INVALID_SIZE를 반환합니다.
    if (bootState.ota_info.size < K_OTA_DATA_MIN_SIZE || bootState.ota[0].size == 0 || bootState.ota[1].size == 0)
    {
        KLOG_ERROR("invalid OTA partition size: otadata needs at least 0x%" PRIx32
                   " bytes; app slots must not be empty",
                   K_OTA_DATA_MIN_SIZE);
        return ESP_ERR_INVALID_SIZE;
    }

    // 5. 검증된 세 파티션의 시작 주소와 크기를 호출자의 출력 구조체에 복사합니다.
    // 위치·크기를 로그로 출력한 뒤 ESP_OK를 반환합니다.
    // otadata 내부의 순번·상태와 OTA 슬롯의 실제 펌웨어 유효성은 이번 단계에서 검사하지 않습니다.
    otaPartitions.otaData = bootState.ota_info;
    otaPartitions.otaApp0 = bootState.ota[0];
    otaPartitions.otaApp1 = bootState.ota[1];

    KLOG_INFO("data/ota:  offset=0x%08" PRIx32 " size=0x%08" PRIx32, otaPartitions.otaData.offset,
              otaPartitions.otaData.size);
    KLOG_INFO("app/ota_0: offset=0x%08" PRIx32 " size=0x%08" PRIx32, otaPartitions.otaApp0.offset,
              otaPartitions.otaApp0.size);
    KLOG_INFO("app/ota_1: offset=0x%08" PRIx32 " size=0x%08" PRIx32, otaPartitions.otaApp1.offset,
              otaPartitions.otaApp1.size);
    return ESP_OK;
}

esp_err_t KPartitionTable::Read_ota_data(const esp_partition_pos_t &otaDataPartition)
{
    // 1. 앞 단계에서 얻은 위치·크기를 확인한 뒤 Flash를 읽습니다.
    if (otaDataPartition.offset == 0)
    {
        KLOG_ERROR("otadata partition is missing");
        return ESP_ERR_NOT_FOUND;
    }
    if (otaDataPartition.size < K_OTA_DATA_MIN_SIZE)
    {
        KLOG_ERROR("otadata partition is too small: size=0x%08" PRIx32, otaDataPartition.size);
        return ESP_ERR_INVALID_SIZE;
    }

    // 2. SDK가 첫 섹터와 다음 4KB 섹터에서 각각 32바이트를 읽고 Flash 매핑을 해제합니다.
    // 배열 인덱스는 OTA 기록 번호이며, 실행할 앱의 슬롯 번호가 아닙니다.
    std::array<esp_ota_select_entry_t, 2> otaRecords{};
    const esp_err_t result = bootloader_common_read_otadata(&otaDataPartition, otaRecords.data());
    if (result != ESP_OK)
    {
        KLOG_ERROR("otadata read failed: offset=0x%08" PRIx32 " error=0x%x", otaDataPartition.offset, result);
        return result;
    }

    // 3. 한 기록이 비어 있거나 손상되어도 중단하지 않고 두 기록을 모두 확인합니다.
    bool hasValidRecord = false;
    bool isAllRecordsEmpty = true;
    for (std::size_t recordIndex = 0; recordIndex < otaRecords.size(); ++recordIndex)
    {
        const esp_ota_select_entry_t &otaRecord = otaRecords[recordIndex];
        const auto *recordBytes = reinterpret_cast<const std::uint8_t *>(&otaRecord);
        const bool isEmpty = std::all_of(recordBytes, recordBytes + sizeof(otaRecord),
                                         [](std::uint8_t byteValue) { return byteValue == 0xFFU; });

        // CRC는 ota_seq에 대해서만 계산합니다. 앱 이미지나 ota_state 전체를 검증하는 값이 아닙니다.
        const std::uint32_t calculatedCrc = bootloader_common_ota_select_crc(&otaRecord);
        const bool isCrcValid = otaRecord.crc == calculatedCrc;
        // SDK 기본 유효성 검사만 호출합니다. 활성 기록 선택이나 롤백 상태 전이는 수행하지 않습니다.
        const bool isRecordValid = bootloader_common_ota_select_valid(&otaRecord);
        hasValidRecord = hasValidRecord || isRecordValid;
        isAllRecordsEmpty = isAllRecordsEmpty && isEmpty;

        KLOG_INFO("otadata[%u]: ota_seq=%" PRIu32 " ota_state=0x%08" PRIx32 " (%s)", static_cast<unsigned>(recordIndex),
                  otaRecord.ota_seq, otaRecord.ota_state, Get_ota_state_name(otaRecord.ota_state));
        KLOG_INFO("otadata[%u]: crc=0x%08" PRIx32 " calculated_crc=0x%08" PRIx32
                  " crc_valid=%s record_valid=%s empty=%s",
                  static_cast<unsigned>(recordIndex), otaRecord.crc, calculatedCrc, isCrcValid ? "yes" : "no",
                  isRecordValid ? "yes" : "no", isEmpty ? "yes" : "no");
    }

    // 4. 유효한 기록이 하나 이상 있거나 두 기록이 모두 비어 있는 최초 설치 상태이면 정상입니다.
    if (hasValidRecord || isAllRecordsEmpty)
    {
        return ESP_OK;
    }

    KLOG_ERROR("no valid OTA record found and otadata is not fully erased");
    return ESP_FAIL;
}
} // namespace KDrone
