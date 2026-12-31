# ESP32-Firmware

드론 카메라 영상을 Wi-Fi(UDP)로 보내는 ESP32-S3 펌웨어입니다.
카메라에서 JPEG 프레임(480×320)을 받아 조각으로 나눠 수신 PC로 보내고, 주변 밝기에 따라 IR 필터와 IR LED를 전환합니다.

| 항목 | 값 |
| --- | --- |
| 보드 | Tokay-Lite (ESP32-S3, Flash 16MB, PSRAM 8MB) |
| 카메라 | OV3660 |
| SDK | ESP-IDF v5.5.6 |
| 언어 | C++20 (예외, RTTI 사용 안 함) |

코드 규칙은 [AGENTS.md](AGENTS.md)를 따릅니다.

## 구조

```text
K-Drone/
├── KMain.cpp     # ESP-IDF 진입점(app_main). KApp만 실행
├── App/          # KApp: 큐와 Task 생성, 시작·종료 순서
├── Tasks/        # KTask(공통 부모), KCameraTask, KNetworkTask
├── Commands/     # KSysCmd, KNetCmd: 터미널 CLI 명령
├── Net/          # KPacketHandler: 받은 패킷을 messageId별 함수로 처리
├── Managers/     # KCameraManager, KNetworkManager (싱글턴)
├── Drivers/      # KLightSensor(조도 센서), KIrControl(IR 필터·LED)
├── Common/       # KDefine: 펌웨어 버전, 배너, 디버그 여부
└── Utils/        # KLogger: 로그 매크로, KCmd: CLI 해석기
```

패킷 정의와 직렬화는 서브모듈 `External/Common-NetworkLib`에 있습니다. 다른 장치와 함께 쓰므로 원본 저장소에서 고칩니다.

의존 방향은 App → Tasks·Commands·Net → Managers → Drivers입니다. 모듈마다 헤더는 `Inc/`, 소스는 `Src/`에 있습니다.

### 실행 흐름

1. `KApp::Init()`: 카메라 전원, 큐, Wi-Fi 드라이버, 카메라를 준비합니다. 실패하면 1초 뒤 재시작합니다.
2. `KApp::Run()`: Network Task(코어 0)와 Camera Task(코어 1)를 시작하고, 둘 중 하나가 끝날 때까지 기다리며 터미널 명령을 처리합니다.
3. `KApp::Deinit()`: Camera Task, Network Task 순서로 멈추고 자원을 정리합니다.

두 Task는 서로를 직접 참조하지 않고 `KApp`이 만든 핸들로만 통신합니다.

| 핸들 | 방향 | 내용 |
| --- | --- | --- |
| `readyFrames` | 카메라 → 네트워크 | 보낼 프레임 |
| `returnedFrames` | 네트워크 → 카메라 | 다 쓴 프레임 버퍼 반환 |
| `captureEvents` | 네트워크·KApp → 카메라 | 네트워크 준비, 촬영 종료 신호 |

Wi-Fi 연결은 Network Task가 맡습니다. 연결이 끊기면 5초 간격으로 다시 시도하고, 그동안 촬영은 멈춥니다.

## 빌드

저장소를 받은 뒤 한 번만 실행합니다. 이후에는 `git pull`할 때 서브모듈도 함께 맞춰집니다.

```sh
git submodule update --init
git config submodule.recurse true
```

`Common-NetworkLib`의 최신 커밋으로 올릴 때는 아래를 실행하고 바뀐 `External/Common-NetworkLib`를 커밋합니다.

```sh
git submodule update --remote External/Common-NetworkLib
```

ESP-IDF v5.5.6 환경(ESP-IDF PowerShell 등)에서 실행합니다.

```sh
# debug
idf.py -B build/Debug -D IDF_TARGET=esp32s3 -D SDKCONFIG=build/Debug/sdkconfig -D SDKCONFIG_DEFAULTS=sdkconfig.defaults build

# release: -O2, 경고 이상 로그만 출력, 패닉 시 재시작
idf.py -B build/Release -D IDF_TARGET=esp32s3 -D SDKCONFIG=build/Release/sdkconfig -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.release" build
```

빌드한 뒤 보드에 올리고 로그를 봅니다. 포트는 환경에 맞게 바꿉니다. 모니터는 `Ctrl+]`로 끝냅니다.

```sh
idf.py -B build/Debug -p COM9 flash monitor
```

- VS Code에서는 ESP-IDF 확장에서 v5.5.6을 선택한 뒤 빌드합니다. CMake Tools로는 빌드할 수 없습니다.
- `.cpp` 파일이나 `Inc/` 폴더를 추가하면 `CMakeLists.txt`의 `SRCS`, `INCLUDE_DIRS`에 등록합니다.
- `sdkconfig.defaults`를 바꿔도 이미 만들어진 `sdkconfig`에는 반영되지 않습니다. 해당 빌드 폴더의 `sdkconfig`를 지우고 다시 빌드합니다.
- 카메라 드라이버(`espressif/esp32-camera`)는 `idf_component.yml`에 선언돼 있어 첫 빌드 때 자동으로 받습니다.
- debug 빌드는 패닉이 나면 재시작하지 않고 GDB 연결을 기다리며 멈춥니다.

## 터미널 CLI

`idf.py monitor` 화면에 바로 명령을 입력할 수 있습니다. 형식은 `<그룹> <명령> <인자>`이고 대소문자는 구분하지 않습니다.

| 명령 | 내용 |
| --- | --- |
| `sys version` | 펌웨어 버전 배너 (부팅할 때도 출력) |
| `sys tick` | 부팅 후 지난 시간(ms) |
| `sys mem` | 남은 내부 메모리를 1초마다 출력, 다시 입력하면 멈춤 |
| `sys log [0-4]` | 로그 레벨 확인·변경 (0 없음, 1 오류, 2 경고, 3 정보, 4 디버그) |
| `sys reboot` | 재시작 |
| `net status` | Wi-Fi 연결과 IP 상태 |
| `net disconnect` | Wi-Fi를 끊어 자동 재연결을 시험 |

`help`를 입력하면 그룹 목록이, `sys`처럼 그룹만 입력하면 그 그룹의 명령이 나옵니다.

값을 주기적으로 보여주는 명령은 본문에서 `KCmd::ToggleRepeat(함수, 주기)`를 부르면 됩니다. 같은 명령을 다시 입력하면 꺼지고, 동시에 4개까지 켤 수 있습니다.

명령은 `K-Drone/Commands/Src/`의 `.cpp`에 `K_COMMAND`나 `K_RELEASE_COMMAND`로 추가합니다. 등록은 자동입니다. 새 그룹은 `K_COMMAND_GROUP`으로 소개를 한 줄 적어야 `help`에 나옵니다.

```cpp
K_COMMAND_GROUP(sys, "version, uptime, log level and reboot") // 그룹마다 한 번

K_RELEASE_COMMAND(sys, tick, "", "print uptime in ms")
{
    KCmd::Printf("tick=%lu ms\n", static_cast<unsigned long>(esp_timer_get_time() / 1000));
    return true; // false를 반환하면 사용법이 출력된다
}
```

`K_COMMAND` 명령은 debug 빌드에만 들어가고 release 펌웨어에서는 코드까지 빠집니다. release에도 넣을 명령은 `K_RELEASE_COMMAND`로 정의합니다. 지금은 테스트를 위해 모든 명령이 release에도 들어가 있습니다.

부팅 직후 로그 레벨은 정보(3)입니다. 프레임마다 나오는 로그는 `sys log 4`로 켜고 `sys log 3`으로 끕니다. release에는 경고(2) 이하 로그만 들어 있어 레벨을 올려도 더 나오지 않습니다.

## 받는 패킷

ESP32는 수신 PC 포트와 같은 번호의 UDP 포트에서 패킷을 받고, `KPacketHandler`가 `messageId`에 맞는 함수를 부릅니다. 패킷을 추가할 때는 `KPacketHandler.cpp`에 `On` 함수를 만들고 `K_PACKET_ROUTES`에 한 줄 적습니다.

| `messageId` | 함수 | 동작 |
| --- | --- | --- |
| `0x0103` (`K_REQ_COMMAND` + ESP32) | `OnCommand` | Payload의 터미널 명령 한 줄(최대 64바이트)을 실행. 출력은 USB 터미널에만 나옴 |

## 설정 위치

| 항목 | 파일 |
| --- | --- |
| Wi-Fi 접속 정보 | `K-Drone/Managers/Src/KNetworkManager.cpp` |
| 수신 PC 주소와 포트 | `K-Drone/Tasks/Src/KNetworkTask.cpp` |
| 카메라 핀, 해상도, JPEG 품질 | `K-Drone/Managers/Src/KCameraManager.cpp` |
| 펌웨어 버전, CLI 입력 길이와 확인 주기 | `K-Drone/Common/Inc/KDefine.h` |

## UDP 패킷 형식

프레임 하나를 최대 255개 조각으로 나눠 보냅니다. 패킷은 최대 1200바이트이고 정수는 모두 Big-endian입니다.

| 오프셋 | 크기 | 필드 | 내용 |
| --- | --- | --- | --- |
| 0 | 2 | `magic` | `0x4B43` (ASCII "KC") |
| 2 | 2 | `messageId` | `0x4302` (`K_NFY_SEND_FRAME` + 받는 장치 Pi5) |
| 4 | 4 | `payloadSize` | 오프셋 8부터 끝까지의 바이트 수 |
| 8 | 2 | `frameId` | 프레임 번호의 하위 16비트 |
| 10 | 1 | `chunkIndex` | 조각 번호 (0부터) |
| 11 | 1 | `chunkCount` | 전체 조각 수 |
| 12 | 2 | `chunkSize` | 이 패킷에 담긴 JPEG 바이트 수 |
| 14 | `chunkSize` | - | JPEG 조각 |

수신 측은 같은 `frameId`의 조각이 모두 모이면 `chunkIndex` 순서로 이어 붙입니다. UDP라서 조각이 빠질 수 있으니, 일정 시간 안에 다 모이지 않은 프레임은 버립니다.
