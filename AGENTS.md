# ESP32-Firmware 작업 규칙

## 프로젝트
- 드론 카메라 영상을 Wi-Fi(UDP)로 보내는 ESP32-S3 펌웨어다. C++ / ESP-IDF v5.5.6 / FreeRTOS / CMake + Ninja. 예외와 RTTI는 꺼져 있다.
- 직접 작성하는 코드는 `K-Drone/`에 둔다. 필요한 파일만 읽는다.
- 사용자와의 설명 및 주석은 한국어를 기본으로 하고, 코드 식별자는 영어로 작성한다.

## 폴더 구조
| 경로 | 내용 | 수정 |
| --- | --- | --- |
| `K-Drone/KMain.cpp` | ESP-IDF 진입점(`app_main`). `KApp`만 실행한다 | 자유 |
| `K-Drone/App/` | 큐와 Task의 생성, 시작·종료 순서, CLI 입력 | 자유 |
| `K-Drone/Tasks/` | FreeRTOS Task | 자유 |
| `K-Drone/Commands/` | 터미널 CLI 명령(`KSysCmd.cpp`, `KNetCmd.cpp`). `K_COMMAND`(debug 전용)나 `K_RELEASE_COMMAND`(release에도 포함)로 정의하면 자동 등록되며, 그룹 소개는 `K_COMMAND_GROUP`으로 한 번 적는다. 헤더는 만들지 않는다 | 자유 |
| `K-Drone/Net/` | 받은 패킷을 `messageId`별 함수로 나눠 처리(`KPacketHandler`). 패킷을 추가하면 함수를 만들고 표에 한 줄 적는다 | 자유 |
| `K-Drone/Managers/` | 카메라, 네트워크처럼 하나뿐인 자원을 관리하는 싱글턴 | 자유 |
| `K-Drone/Drivers/` | 센서, GPIO 등 개별 부품 제어 | 자유 |
| `K-Drone/Common/` | 펌웨어 버전, `K_DEBUG` 등 공통 정의(`KDefine.h`) | 자유 |
| `K-Drone/Utils/` | 로그(`KLogger.h`), CLI 해석기(`KCmd.h`) 등 공용 도구 | 자유 |
| `External/Common-NetworkLib/` | 장치 공용 통신 프로토콜(Git 서브모듈). 패킷 정의와 직렬화는 여기 것을 쓴다 | 원본 저장소에서만 |
| `sdkconfig.defaults`, `sdkconfig.release` | 공통 설정, 릴리스에서 덮어쓰는 설정 | 필요할 때만 |
| `managed_components/`, `build*/`, `sdkconfig` | 자동 생성 (Git 제외) | 수정하지 않는다 |

- 모듈마다 헤더는 `Inc/`, 소스는 `Src/`에 둔다. `.cpp`를 추가하면 `CMakeLists.txt`의 `SRCS`에, 새 `Inc/` 폴더를 만들면 `INCLUDE_DIRS`에 등록한다.
- 설정을 바꿀 때는 `sdkconfig`가 아니라 `sdkconfig.defaults`를 고친다. 핀 번호는 `KCameraManager.cpp`, `KApp.cpp`, `KIrControl.cpp`를 확인한다.

### 계층 규칙
- 의존 방향은 App → Tasks·Commands·Net → Managers → Drivers다. 아래 계층은 위 계층을 모르게 작성한다.
- Task끼리 직접 참조하지 않는다. 데이터와 신호는 `KApp`이 만든 큐·이벤트 그룹으로 주고받는다.
- 싱글턴은 Manager에만 쓴다. `KSingleton<T>`를 public 상속하고 private 영역에 `K_DECLARE_SINGLETON(클래스명);`을 선언한 뒤 `Init()`, `Deinit()`, 소멸자를 구현한다.

### 이름 규칙
| 대상 | 규칙 | 예시 |
| --- | --- | --- |
| 네임스페이스 | `KDrone` 하나로 통합 | `namespace KDrone { ... }` |
| 변수·매개변수·멤버 변수 | camelCase, 접두사 없음 | `xPos`, `yPos`, `zPos` |
| bool | `is`, `has`, `can`으로 시작 | `isConnected` |
| 함수·멤버 함수 | PascalCase | `GetXPos()`, `Init()` |
| 이벤트 함수 | 함수 규칙 + `On` 접두사 | `OnLowBattery()`, `OnSignalLost()` |
| 클래스·구조체 | `K` + PascalCase | `KPoint`, `KCameraManager` |
| 상수 | `K_` + 대문자 SNAKE_CASE | `K_MAX_RETRY_COUNT`, `K_PI` |
| 모듈 파일 | 클래스명과 일치하는 `.h` / `.cpp` 짝 | `KMotor.h`, `KMotor.cpp` |

- 인덱스처럼 바로 의미가 보이는 숫자는 상수화하지 않는다. 의미가 드러나지 않는 숫자는 알아보기 쉬운 이름의 상수로 만든다.

### ESP-IDF 예외
- `K_DECLARE_SINGLETON`은 `friend`와 생성자 선언을 함수로 대신할 수 없어 허용한 매크로다. `KLOG_*`도 파일 이름을 태그로 붙이려고 허용한다. `K_COMMAND`, `K_RELEASE_COMMAND`, `K_COMMAND_GROUP`은 명령·그룹의 정의와 등록을 한 번에 하려고 허용한다. 다른 매크로 함수는 만들지 않는다.
- 로그는 `KLOG_ERROR`, `KLOG_WARN`, `KLOG_INFO`, `KLOG_DEBUG`를 쓴다. `ESP_LOGx`를 직접 부르지 않는다. `KLOG_DEBUG`는 Debug 빌드에서 `sys log 4`로 켰을 때만 출력된다. 프레임마다 찍는 로그는 `KLOG_DEBUG`로 쓴다. `std::format`과 `iostream`은 펌웨어 크기를 크게 늘리므로 쓰지 않는다.
- 오류는 예외 대신 `esp_err_t`로 반환하고, 호출한 쪽에서 반드시 확인한다.
- ESP-IDF와 FreeRTOS에 넘기는 콜백은 `static` 멤버 함수나 캡처 없는 람다로 만들고, 객체는 `void*` 인자로 전달한다.

### 하지 말아야 할 것
- `new` / `delete`로 직접 동적 할당하지 않는다. 정적 할당이나 멤버로 해결하고, 꼭 필요하면 `std::make_unique`를 쓴다.
- `mutex`를 `lock()` / `unlock()`으로 직접 다루지 않는다. 중괄호 블록 안에 `std::scoped_lock`을 선언한다.
- `NULL`, `0`을 널 포인터로 쓰지 않는다. `nullptr`을 쓴다.
- 매크로 함수를 만들지 않는다. `inline`(또는 `constexpr`) 함수를 쓴다. 상수도 매크로보다 `const` / `constexpr`을 우선한다.
- `typedef struct`를 쓰지 않는다. `struct KPoint { ... };`로 선언한다.
- `auto`를 남발하지 않는다. 누가 봐도 타입을 추적할 수 있을 때(범위 기반 for, `make_unique` 결과, 반복자 등)만 쓴다.
- Wi-Fi 비밀번호 같은 접속 정보를 코드에 새로 쓰지 않는다. (기존 `KNetworkManager.cpp`의 값은 정리 대상이다)

### 하면 좋은 것
- 값이 변하지 않는 변수와 매개변수, 멤버를 바꾸지 않는 멤버 함수에는 `const`를 붙인다.
- 컴파일 타임에 정해지는 값과 함수는 `constexpr`로 만든다.
- 헤더에는 그 헤더가 직접 쓰는 헤더만 include하고, 나머지는 소스 파일에서 include한다. 포인터·참조만 쓰면 전방 선언을 활용한다. (상호 참조 방지)
- 부모 클래스에는 `virtual` 소멸자를, 상속하지 않을 클래스에는 `final`을, 재정의 함수에는 `override`를 붙인다.
- 복사 생성자·복사 대입이 필요 없으면 `= delete`로 삭제한다.
- 상황에 맞는 애트리뷰트를 쓴다. (`[[nodiscard]]`, `[[maybe_unused]]`, `[[fallthrough]]` 등)
- 크기가 고정된 배열은 `std::array`를 쓴다.

### 형식
- 헤더는 `#pragma once`를 사용한다. `.cpp` 파일에는 넣지 않는다.
- 들여쓰기는 공백 4칸, 중괄호는 여는/닫는 중괄호를 각각 독립된 줄에 둔다. 형식은 `.clang-format`을 따른다.
- 새로 작성하거나 수정하는 코드에만 적용하고, 관련 없는 기존 코드를 재포맷하지 않는다.

```cpp
// KBatteryManager.h
#pragma once

#include "KSingleton.h"

namespace KDrone
{
class KBatteryManager final : public KSingleton<KBatteryManager>
{
  public:
    esp_err_t Init() override;
    esp_err_t Deinit() override;

    void OnLowBattery();

  private:
    K_DECLARE_SINGLETON(KBatteryManager);

    bool isInitialized = false;
};
} // namespace KDrone
```

## 펌웨어 구현 규칙
- Task에서는 바쁜 루프로 기다리지 않는다. 큐, 이벤트 그룹, `vTaskDelay`로 Blocked 상태에서 대기한다.
- ISR에서는 블로킹 호출, 로그, 긴 연산을 하지 않고 `FromISR` API를 쓴다. 타이머와 이벤트 콜백에서는 신호만 남기고 실제 작업은 Task에서 한다.
- Task 사이에 공유하는 데이터는 큐, `std::atomic`, `std::mutex` + `std::scoped_lock`으로 보호한다.
- 카메라 프레임 버퍼는 얻은 만큼 반드시 `ReleaseFrame()`으로 반환한다. 반환한 뒤에는 `data`를 쓰지 않는다.
- 큰 버퍼를 Task 스택에 만들지 않는다. 메인 태스크 스택은 3584바이트다.
- `Init()`이 중간에 실패하면 그때까지 잡은 자원을 정리하고 오류를 반환한다. `Deinit()`은 초기화되지 않은 상태에서 불러도 안전해야 한다.
- 통신 두절과 초기화 실패 때의 동작(재시도, 대기, 종료)을 확인한다.

## 최소 구현 원칙 — Ponytail 기반
공식 원칙: https://github.com/DietrichGebert/ponytail/blob/main/AGENTS.md
이 문서는 프로젝트용 요약 규칙이며 플러그인 설치나 훅·명령어 활성화를 의미하지 않는다.

- 요구사항을 완전히 만족하는 가장 작은 변경을 선택한다. 요청하지 않은 기능, 미래용 옵션, 래퍼, 추상화 계층은 추가하지 않는다.
- 기존 프로젝트 구현 → C++ 표준 라이브러리 → ESP-IDF·FreeRTOS → 필요한 최소 직접 구현 순서로 검토한다. 몇 줄을 줄이려고 의존성을 추가하지 않는다.
- 줄 수보다 가독성과 정확성을 우선한다. 난해한 한 줄 표현, 템플릿·매크로 남용, 의미 없는 축약을 피한다.
- 변경 전에 호출부와 영향을 받는 코드를 검색한다. 공통 원인을 한 곳에서 고치고 필요한 연결부까지 완료한다.
- 입력 검증, 오류 처리, 타임아웃, 페일세이프, 스레드 안전성은 간결화를 이유로 제거하지 않는다.
- 주석은 코드로 드러나지 않는 이유를 짧게 설명한다. 알려진 임시 제약은 `TODO: <제약>, <개선이 필요한 조건>`으로 기록한다.
- 검색은 `rg`(없으면 `grep -rn`)로 범위를 좁히고, 이미 확인한 내용을 불필요하게 다시 읽지 않는다. 문서·로그·답변은 필요한 정보 위주로 유지한다.

## 빌드와 검증
ESP-IDF 환경(ESP-IDF PowerShell 등)에서 실행한다.

```
idf.py -B build/Debug -D IDF_TARGET=esp32s3 -D SDKCONFIG=build/Debug/sdkconfig -D SDKCONFIG_DEFAULTS=sdkconfig.defaults build
idf.py -B build/Release -D IDF_TARGET=esp32s3 -D SDKCONFIG=build/Release/sdkconfig -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.release" build
```

- 코드를 바꾸면 debug를 빌드하고, `sdkconfig*`를 바꾸면 release도 빌드한다. 새 경고를 남기지 않는다. 문서만 바꾼 경우 생략해도 된다.
- 보드에서만 확인할 수 있는 항목(카메라, Wi-Fi, 센서 동작)은 보고에 명시한다.
- 사용자 변경을 보존하고, 완료 전에 diff로 작업 범위 밖 변경이 없는지 살핀다.
- 커밋 메시지는 `[feat] 내용` 형식의 한국어로 쓴다. 태그는 `feat`, `fix`, `refactor`, `chore`를 쓴다.
- 결과는 변경 내용과 검증 결과를 간결하게 보고한다. 확인하지 못한 동작과 실제 남은 제약이 있으면 명시한다.
