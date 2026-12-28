#pragma once
#include <stdio.h>
/* Type-checked but never printed. */
#define ESP_LOGI(tag, ...) do { (void)(tag); if (0) printf(__VA_ARGS__); } while (0)
#define ESP_LOGD ESP_LOGI
#define ESP_LOGE ESP_LOGI
#define ESP_LOGW ESP_LOGI
