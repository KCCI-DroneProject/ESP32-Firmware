#pragma once

#include "KDefine.h"
#include "esp_log.h"

// Debug 빌드에서는 이 헤더를 쓰는 소스만 DEBUG 로그까지 컴파일한다. (ESP-IDF 내부 로그는 그대로)
#undef LOG_LOCAL_LEVEL
#define LOG_LOCAL_LEVEL (KDrone::K_DEBUG ? static_cast<int>(ESP_LOG_DEBUG) : CONFIG_LOG_MAXIMUM_LEVEL)

/* STM·ESP·C++·Python 프로젝트와 같은 이름을 쓴다. 태그(파일 이름)와 줄바꿈은 자동으로 붙는다. ISR에서는 쓰지 않는다. */
#define KLOG_ERROR(...) ESP_LOGE(__FILE_NAME__, __VA_ARGS__)
#define KLOG_WARN(...)  ESP_LOGW(__FILE_NAME__, __VA_ARGS__)
#define KLOG_INFO(...)  ESP_LOGI(__FILE_NAME__, __VA_ARGS__)
#define KLOG_DEBUG(...) ESP_LOGD(__FILE_NAME__, __VA_ARGS__)
