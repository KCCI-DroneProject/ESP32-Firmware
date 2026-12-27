#pragma once

#include "sdkconfig.h"
#include <cstddef>
#include <cstdint>

namespace KDrone
{
/* Version */
constexpr const char *K_ESP_VERSION = "0.2.2";
constexpr const char *K_BANNER = R"(
----------------------------------------------------------------------------
 ___  __              ________  ________  ________  ________   _______
|\  \|\  \           |\   ___ \|\   __  \|\   __  \|\   ___  \|\  ___ \
\ \  \/  /|_  _______\ \  \_|\ \ \  \|\  \ \  \|\  \ \  \\ \  \ \   __/|
 \ \   ___  \|\_______\ \  \ \\ \ \   _  _\ \  \\\  \ \  \\ \  \ \  \_|/__
  \ \  \\ \  \|_______|\ \  \_\\ \ \  \\  \\ \  \\\  \ \  \\ \  \ \  \_|\ \
   \ \__\\ \__\         \ \_______\ \__\\ _\\ \_______\ \__\\ \__\ \_______\
    \|__| \|__|          \|_______|\|__|\|__|\|_______|\|__| \|__|\|_______|
----------------------------------------------------------------------------)";

/* System */
// sdkconfig.defaults로 빌드하면 true, sdkconfig.release를 겹치면 false가 된다.
#ifdef CONFIG_COMPILER_OPTIMIZATION_DEBUG
constexpr bool K_DEBUG = true;
#else
constexpr bool K_DEBUG = false;
#endif

/* CLI */
constexpr std::size_t K_CMD_LINE_SIZE = 64;          // 명령 한 줄의 최대 글자 수
constexpr std::uint32_t K_CMD_POLL_INTERVAL_MS = 20; // 터미널 입력 확인 주기
constexpr std::size_t K_CMD_REPEAT_COUNT = 4;        // 동시에 켤 수 있는 반복 출력 개수
} // namespace KDrone
