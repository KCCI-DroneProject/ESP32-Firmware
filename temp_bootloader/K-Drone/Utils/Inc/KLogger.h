#pragma once

#include "esp_log.h"

#define KLOG_ERROR(...) ESP_LOGE(__FILE_NAME__, __VA_ARGS__)
#define KLOG_INFO(...) ESP_LOGI(__FILE_NAME__, __VA_ARGS__)
