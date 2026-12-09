# ESP32

DFR0602 ESP32-CAM 펌웨어 프로젝트입니다.
ESP-IDF v5.5.6 / 타깃 `esp32` / 애플리케이션 C++17을 사용합니다.
현재는 C++ 개발 환경과 클래스 작성 위치를 구성한 단계이며, 카메라 및 태스크 기능은 아직 구현하지 않았습니다.

## 폴더 구조

```text
ESP32/
├── CMakeLists.txt
├── README.md
├── .vscode/
│   ├── settings.json       # ESP-IDF SDK 선택 및 IntelliSense 빌드 정보
│   └── extensions.json     # ESP-IDF / C·C++ 확장 권장
└── main/
    ├── CMakeLists.txt
    ├── include/              # 헤더 파일: 외부 인터페이스 및 타입 선언
    │   └── KCameraManager.h
    └── src/                  # 구현 파일
        ├── app_main.cpp      # C linkage를 사용하는 ESP-IDF 진입점
        └── KCameraManager.cpp
```

위 구조는 현재 빌드 대상을 표시합니다. 이전 C 기반 `camera_task.c`,
`frame_processor.c` 및 관련 헤더는 보존하되 현재 빌드 목록에서 제외합니다.

`app_main.cpp`는 ESP-IDF가 호출하는 진입점이므로 별도 헤더를 두지 않습니다.
진입점은 `extern "C" void app_main(void)`로 정의합니다.
클래스는 같은 이름의 `.h`와 `.cpp`를 각각 `include/`, `src/`에 배치합니다.
헤더에 함수 구현을 작성하지 않고, 공개할 선언만 작성합니다.

`main/CMakeLists.txt`의 `SRCS`에 구현 파일을 등록하고, `INCLUDE_DIRS`에는
`include`를 지정합니다. 소스에서 헤더는 `#include "KCameraManager.h"`와 같이
파일 이름으로 포함할 수 있습니다. `.cpp` 파일을 추가하면 `SRCS`에도 등록합니다.

## 예정된 클래스 역할

- `KCameraManager`: 카메라 모듈 초기화·해제, JPEG 프레임 획득·반환,
  기본 검사 및 메타데이터 생성. FreeRTOS Task 생성은 담당하지 않습니다.
- `KCameraTask`: `KCameraManager` 객체의 생명주기 관리, FreeRTOS Task 실행 및
  Manager의 프레임 획득 함수 호출. 선언과 구현은 다음 단계에서 추가합니다.

## VS Code 빌드

1. 프로젝트 루트 `ESP32` 폴더를 엽니다.
2. `ESP-IDF: Select Current ESP-IDF Version`에서 v5.5.6을 선택합니다.
3. 타깃은 `esp32`를 사용합니다. 이미 설정된 프로젝트에서 다시 설정할 필요는 없습니다.
4. `ESP-IDF: Build your Project`를 실행합니다.

일반 터미널에서는 다음 명령을 사용합니다.

```sh
source ~/.espressif/tools/activate_idf_v5.5.6.sh
cd /Users/wooseok_kim/projects/On_Device_AI/final_project/ESP32
idf.py build
```

`main/CMakeLists.txt`에서 C++ 소스에 `-std=c++17`을 지정합니다.
VS Code C/C++ 확장은 `build/compile_commands.json`의 실제 컴파일 옵션과
헤더 경로를 사용합니다. 새 파일을 등록한 뒤에는 다시 빌드하거나
`ESP-IDF: Run idf.py reconfigure Task`를 실행해 빌드 정보를 갱신합니다.
예외 처리와 RTTI는 ESP-IDF의 기본 비활성 설정을 사용합니다.

[ESP-IDF C++ 개발 안내](https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32/api-guides/cplusplus.html)

## 카메라 드라이버 의존성

`esp_camera.h`는 ESP-IDF 기본 헤더가 아니라 `espressif/esp32-camera`
컴포넌트에서 제공합니다. `main/idf_component.yml`에 의존성을 선언하며,
Component Manager가 다운로드와 헤더 검색 경로 구성을 담당합니다.
이미 빌드한 프로젝트에 매니페스트를 처음 추가했다면
`idf.py reconfigure build`를 실행해 CMake 재구성과 빌드를 수행합니다.
설치 이후에는 `idf.py build`를 사용합니다.

```yaml
dependencies:
  espressif/esp32-camera: "^2.1.9"
```

설치 후 헤더 위치는 `managed_components/espressif__esp32-camera/driver/include/esp_camera.h`입니다.
VS Code에서만 헤더 오류가 남으면 빌드 완료 후 `C/C++: Reset IntelliSense Database`를
실행하고, 필요하면 `Developer: Reload Window`를 실행합니다.

[공식 카메라 드라이버 설치 안내](https://components.espressif.com/components/espressif/esp32-camera)

네트워크 송신 모듈은 송신 단계에서 같은 규칙으로 추가합니다.
`build/`, `managed_components/`, `sdkconfig`는 로컬 생성 파일로 Git에서 제외하며,
생성되는 `dependencies.lock`은 저장소에 포함합니다.

## ESP32-CAM MB에서 UART GDB Stub 디버깅

MB는 USB-UART 변환 보드이므로 이 구성에서는 OpenOCD를 실행하지 않습니다.
`sdkconfig.defaults`에서 런타임 GDB Stub을 활성화하며, 현재 로컬 `sdkconfig`에도
동일한 설정을 적용했습니다. 변경한 펌웨어를 Build → UART Flash한 뒤 사용합니다.

1. ESP-IDF Serial Monitor 및 같은 포트를 사용하는 터미널을 닫습니다.
2. VS Code 실행 및 디버그 목록에서 `ESP32-CAM: UART GDB Stub (MB)`를 선택합니다.
3. 보드가 정상 부팅한 상태에서 F5를 누릅니다. `idf.port`의 UART에 115200 baud로
   연결하며 Ctrl+C 신호로 실행을 중단합니다. ELF와 보드의 펌웨어는 같은 빌드여야 합니다.
4. 변수, 호출 스택, 태스크를 확인하고 필요에 따라 중단점·단계 실행을 사용합니다.
   재개 후 UART 로그는 디버거와 섞일 수 있으므로 로그 관찰은 별도 Monitor 세션을 사용합니다.
5. 디버깅 종료 후 보드가 멈춰 있으면 RESET을 눌러 일반 실행으로 복귀합니다.

`launch.json`의 `sessionID`는 설치된 ESP-IDF 확장 2.3.0이 자체 GDB Stub 세션에
사용하는 식별자입니다. 이 값으로 확장이 JTAG용 `target remote :3333` 및
`monitor reset halt` 명령을 자동 삽입하는 것을 방지합니다. 확장 업데이트 후
직접 연결이 동작하지 않으면 다음 공식 IDF Monitor 절차로 사용할 수 있습니다.

ESP-IDF 터미널에서 `idf.py -p /dev/tty.usbserial-140 monitor`를 실행하고,
부팅 완료 후 Ctrl+C를 누르면 터미널 GDB가 실행됩니다. `bt`, `info locals`,
`info threads`로 상태를 조회하고 `continue`로 실행을 재개합니다.
Monitor 종료 키는 Ctrl+]입니다. 포트가 바뀌면 `idf.port`와 Monitor 포트도 변경합니다.

런타임 Stub은 UART0 입력을 사용하며, ESP32의 제한된 중단점 자원을 공유합니다.
패닉 후 진입한 GDB Stub은 정상 실행 중 진입한 런타임 Stub보다 기능이 제한됩니다.
이 설정은 개발용이며, UART 입력을 애플리케이션 명령 수신에 사용할 때는 다시 검토합니다.

[ESP-IDF 런타임 GDB Stub 안내](https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32/api-guides/tools/idf-monitor.html)
