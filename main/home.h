/*
 * The clock screen: date, time, today's weather and the next 3 days, shown
 * whenever no brush is in use, and each brush with the time since its last
 * session. With weather off or no Wi-Fi set it is plain:
 * a large clock and the last session of each brush. Call only with the display lock held.
 */
#pragma once

#include <stdbool.h>

#include "lvgl.h"

#define HOME_BRUSHES 2

lv_obj_t *home_create(lv_obj_t *parent);
/* "Brushes", when there is none to show; the caller adds what it does. */
lv_obj_t *home_brush_button(void);
typedef struct {
    bool paired;
    bool hidden;        /* not wanted here, except while brushing */
    char name[20];
    int secs;           /* last session, -1 = none yet */
    bool full;          /* it was long enough */
    char when[20];      /* "5h ago", or "" if unknown */
    int brushing;       /* seconds, -1 = not in use */
    lv_color_t color;   /* while brushing */
} home_brush_t;
void home_set_brush(int i, const home_brush_t *b);
bool home_plain(void);
/* The card of a brush; the caller adds what a tap does. */
lv_obj_t *home_brush_card(int i);
/* The large time and date of the plain clock; the caller adds what a touch
 * does. */
lv_obj_t *home_time_area(void);
/* Redraws what changed; cheap to call every tick. */
void home_update(void);
