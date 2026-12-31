# Tokay-Lite 2단계 부트로더 — 파티션·OTA 기록 조회

ESP-IDF v5.5.6 / ESP32-S3 / 16MB Flash용 독립 실습 프로젝트입니다.
상위 카메라 펌웨어의 코드와 설정은 변경하지 않습니다.

## 이번 구현 범위

Flash 초기화가 완료된 `bootloader_after_init` 훅에서
`KDrone::KPartitionTable::Read_ota_partitions()`에 이어 `Read_ota_data()`를 호출합니다.

1. Flash 오프셋 `0x8000`의 파티션 테이블을 읽습니다.
2. SDK의 `bootloader_utility_load_partition_table()`로 매핑·테이블 검증·분류를 수행합니다.
3. 이름이 아닌 Type/SubType으로 `data/ota`, `app/ota_0`, `app/ota_1`을 확인합니다.
4. 세 파티션의 존재 여부와 크기를 확인하고 위치·크기를 로그로 출력합니다.
5. 찾은 `data/ota`의 시작 주소를 사용해 두 OTA 기록을 읽습니다.
6. 각 기록의 `ota_seq`, 숫자·문자열 형태의 `ota_state`, 저장 CRC와 계산 CRC를 출력합니다.
7. CRC 일치 여부, SDK 기준 기록 유효 여부, 전체 32바이트가 지워진 상태인지 출력합니다.
8. SDK 기본 부팅 절차로 이어집니다. 확인용 Factory 앱은 보드 전원을 유지하고 메시지를 출력합니다.

사용자 코드는 `K-Drone/`에 있습니다. 변수는 camelCase, 함수는 첫 글자가 대문자인
Snake_case(`Read_ota_partitions`),
자체 이벤트 함수는 `On_` 접두사를 사용하며 클래스·구조체는 `K`로 시작합니다.
코드의 네임스페이스는 `KDrone`입니다. `bootloader_after_init`,
`bootloader_hooks_include`, `app_main`은 ESP-IDF와 연결되는 고정 C 심볼입니다.

앱과 부트로더의 소스·헤더 경로는 루트 `CMakeLists.txt` 하나에서 관리합니다.
앱은 루트 디렉터리를 컴포넌트로 등록하고, 부트로더는
`CMAKE_PROJECT_bootloader_INCLUDE`로 같은 파일을 읽어 SDK의 main 컴포넌트에 소스를 추가합니다.
이때 `cmake_language(DEFER)`를 사용하므로 CMake 3.19 이상이 필요합니다.

이 단계의 조회 함수는 Flash를 기록하거나 부팅 대상을 변경하지 않습니다.
OTA 다운로드와 자체 앱 선택·롤백 정책은 다음 단계입니다.
읽기/검증 오류나 OTA 파티션 누락은 로그로 보고하며 SDK 기본 부팅 절차가 이후 처리를 담당합니다.

`Read_ota_data()`는 두 기록을 모두 확인한 뒤, 유효한 기록이 하나 이상 있거나
두 기록이 모두 비어 있으면 `ESP_OK`를 반환합니다. 그 외에는 `ESP_FAIL`을 반환합니다.
파티션 입력 오류와 SDK의 Flash 읽기 오류는 기존 오류값을 유지합니다.
빈 기록이나 손상된 기록이 있어도 다른 기록의 조회를 중단하지 않습니다.
`crc_valid`는 `ota_seq`의 CRC 일치 여부이며, `record_valid`는 SDK의
`bootloader_common_ota_select_valid()` 결과입니다. 이 검사는 순번이 지워진 값인지,
CRC가 일치하는지, 상태가 `INVALID` 또는 `ABORTED`인지를 확인합니다.
앱 이미지 검증이나 최종 실행 가능 여부의 판정은 아닙니다. 특히 `PENDING_VERIFY`에 대한
롤백 처리는 이 조회 함수에서 수행하지 않습니다. 정의되지 않은 상태값은 `UNKNOWN`으로 출력합니다.
`otadata[0]`, `otadata[1]`은 기록 번호이며 앱 슬롯 `ota_0`, `ota_1`의 고정 대응 번호가 아닙니다.

## 확인용 파티션

ESP-IDF 기본 `partitions_two_ota.csv`를 사용합니다. 최종 제품의 Flash 배치는 아직 정하지 않았습니다.

| Type/SubType | Flash 시작 오프셋 | 크기 |
| --- | --- | --- |
| data/nvs | 0x9000 | 0x4000 |
| data/ota | 0xD000 | 0x2000 |
| data/phy | 0xF000 | 0x1000 |
| app/factory | 0x10000 | 1MB |
| app/ota_0 | 0x110000 | 1MB |
| app/ota_1 | 0x210000 | 1MB |

`0x8000`은 파티션 테이블의 위치이며, `otadata`의 위치는 테이블에서 찾은 `0xD000`입니다.
OTA 슬롯이 테이블에 존재한다는 것과 해당 슬롯에 유효한 펌웨어가 기록되어 있다는 것은 별개입니다.

## 빌드

이 디렉터리를 ESP-IDF 프로젝트 루트로 사용합니다.

```sh
source ~/.espressif/tools/activate_idf_v5.5.6.sh
cd /Users/wooseok_kim/projects/On_Device_AI/final_project/ESP32/temp_bootloader

idf.py -B build/Debug -D IDF_TARGET=esp32s3 -D SDKCONFIG=build/Debug/sdkconfig -D SDKCONFIG_DEFAULTS=sdkconfig.defaults build
idf.py -B build/Release -D IDF_TARGET=esp32s3 -D SDKCONFIG=build/Release/sdkconfig -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.release" build
```

기존 생성 설정과 섞이지 않도록 Debug/Release별로 sdkconfig를 분리합니다.

## VS Code 헤더 검색

`temp_bootloader` 폴더를 프로젝트 루트로 열고 clangd를 사용합니다.
`.clangd`가 앱에는 `build/Debug/compile_commands.json`, 부트로더 소스·헤더에는
`build/Debug/bootloader/compile_commands.json`을 적용합니다.
부트로더 전용 SDK 헤더는 앱의 컴파일 정보만으로 찾을 수 없습니다.

상위 `ESP32` 폴더를 열어도 이 폴더의 `.clangd`가 해당 파일에 적용됩니다.
상위 VS Code 설정에서 컴파일 DB를 고정하던 `--compile-commands-dir` 인자는 제거했습니다.
이 인자가 있으면 파일별 `.clangd` 설정 대신 하나의 DB만 사용하게 됩니다.
설정 후 표시가 남아 있으면 `clangd: Restart language server`를 실행합니다.
최초 사용 또는 빌드 폴더 삭제 후에는 Debug 빌드를 먼저 실행해 컴파일 정보를 생성합니다.

## 보드 실행

이 실습 프로젝트를 Flash하면 기존 카메라 앱과 파티션 테이블이 덮어써집니다.
실습용 Flash 레이아웃 사용을 결정한 뒤 포트를 지정해 실행합니다.

```sh
idf.py -B build/Debug -p PORT flash monitor
```

정상 시 테스트 앱 시작 메시지 전에 다음 정보가 나옵니다. 타임스탬프와 로그 태그는 생략했습니다.

```text
reading partition table at 0x00008000
... SDK 파티션 테이블 출력 ...
data/ota:  offset=0x0000d000 size=0x00002000
app/ota_0: offset=0x00110000 size=0x00100000
app/ota_1: offset=0x00210000 size=0x00100000
... otadata[0]과 otadata[1]의 순번·상태·CRC·유효 여부 출력 ...
step 1 test app started; see the partition inspection logs before this message
```

훅에서 테이블을 확인한 다음 SDK가 기본 부팅을 위해 다시 읽으므로 전체 파티션 표는 두 번 출력됩니다.
