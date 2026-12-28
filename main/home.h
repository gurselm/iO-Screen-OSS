/*
 * The clock screen: date, time, today's weather and the next 3 days, shown
 * whenever no brush is in use. Call only with the display lock held.
 */
#pragma once

#include "lvgl.h"

lv_obj_t *home_create(lv_obj_t *parent);
/* Redraws what changed; cheap to call every tick. */
void home_update(void);
/* Brushing time in place of the city, on a label of this colour; secs < 0
 * brings the city back. */
void home_brushing(int secs, lv_color_t c);
