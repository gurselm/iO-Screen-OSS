/* Screen brightness by time of day; the BOX-3 has no light sensor. Plain C,
 * tested on the host. */
#pragma once

#include <stdint.h>

#define BRIGHT_MIN 2   /* percent; still readable in the dark */

typedef enum { BRIGHT_DAY, BRIGHT_EVENING, BRIGHT_NIGHT } bright_period_t;

typedef struct {
    uint8_t level[3];               /* percent, by bright_period_t */
    uint8_t night_from, night_to;   /* hours; equal = no night */
} brightness_cfg_t;

#define BRIGHTNESS_DEFAULT { .level = { 50, 20, 8 }, .night_from = 22, .night_to = 7 }

/* hour: 0-23, or -1 if the time is unknown. sun: 1 up, 0 down, -1 unknown
 * (then 7:00-19:00 counts as day). Night hours come first; otherwise it is
 * day while the sun is up and evening while it isn't. */
bright_period_t brightness_period(const brightness_cfg_t *c, int hour, int sun);
