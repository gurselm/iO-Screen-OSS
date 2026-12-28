#pragma once

#include <stdbool.h>
#include <stdint.h>

void ui_start(void);
/* Goes up about 10 times a second while the screen works. */
uint32_t ui_beats(void);
