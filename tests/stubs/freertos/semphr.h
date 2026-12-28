#pragma once
typedef int *SemaphoreHandle_t;
#define portMAX_DELAY 0
static inline SemaphoreHandle_t xSemaphoreCreateMutex(void) { static int m; return &m; }
#define xSemaphoreTake(m, t) ((void)(m))
#define xSemaphoreGive(m) ((void)(m))
