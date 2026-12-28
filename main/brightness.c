#include "brightness.h"

#include <stdbool.h>

bright_period_t brightness_period(const brightness_cfg_t *c, int hour, int sun)
{
    if (hour < 0) {
        return BRIGHT_DAY;
    }
    int from = c->night_from, to = c->night_to;
    bool night = from <= to ? hour >= from && hour < to : hour >= from || hour < to;
    if (night) {
        return BRIGHT_NIGHT;
    }
    bool up = sun >= 0 ? sun > 0 : hour >= 7 && hour < 19;
    return up ? BRIGHT_DAY : BRIGHT_EVENING;
}
