#pragma once
#include <assert.h>
typedef int *SemaphoreHandle_t;
#define portMAX_DELAY 0
static inline SemaphoreHandle_t xSemaphoreCreateMutex(void) { static int m; return &m; }
/* One task only: taking it twice would wait for ever. */
#define xSemaphoreTake(m, t) (assert(*(m) == 0), (void)(*(m) = 1))
#define xSemaphoreGive(m) (assert(*(m) == 1), (void)(*(m) = 0))
