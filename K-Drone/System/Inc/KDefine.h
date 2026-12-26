#pragma once

#include "sdkconfig.h"

namespace KDrone
{
/* Version */
constexpr const char *K_ESP_VERSION = "0.1.0";

/* System */
// sdkconfig.defaults로 빌드하면 true, sdkconfig.release를 겹치면 false가 된다.
#ifdef CONFIG_COMPILER_OPTIMIZATION_DEBUG
constexpr bool K_DEBUG = true;
#else
constexpr bool K_DEBUG = false;
#endif
} // namespace KDrone
