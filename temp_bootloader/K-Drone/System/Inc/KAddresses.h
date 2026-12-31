#pragma once

// Flash 내 파티션 테이블 시작 오프셋입니다.
// sdkconfig.defaults의 CONFIG_PARTITION_TABLE_OFFSET과 일치해야 합니다.
#define K_PARTITION_TABLE_OFFSET 0x8000U

// otadata 파티션의 최소 크기(바이트)입니다. 주소가 아닙니다.
#define K_OTA_DATA_MIN_SIZE 0x2000U
