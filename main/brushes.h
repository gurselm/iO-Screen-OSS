/*
 * Per-brush state. The first two Oral-B brushes heard are bound to the two
 * screen slots by Bluetooth address and remembered in NVS, so a neighbour's
 * brush can't take a slot once both are set. Long-pressing a slot on the
 * screen forgets it.
 *
 * Updated from the NimBLE host task and brushes_poll, read from the LVGL task.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "oralb.h"

#define BRUSH_SLOTS 2
#define BRUSH_MIN_SESSION_S 5 /* shorter runs aren't counted as a session */

#define BRUSH_RESUME_S 300    /* a pause up to this long continues the session */

/* How long the last advert still says something about now: */
#define BRUSH_PRESSURE_S 2    /* pressing too hard */
#define BRUSH_COUNT_ON_S 5    /* still brushing: the timer shown runs on */
#define BRUSH_SILENT_S 15     /* in range; after this the session is saved */

#define BRUSH_NAME_MAX 15
#define BRUSH_MAP_S 120 /* seconds covered by the pressure map */

/* One bit per second of brushing: bit n = too hard between n and n+1 s. */
typedef struct {
    uint32_t w[(BRUSH_MAP_S + 31) / 32];
} pressure_map_t;

static inline bool pressure_map_get(const pressure_map_t *m, int s)
{
    return (m->w[s / 32] >> (s % 32)) & 1;
}

typedef struct {
    /* User-given name of the brush ("" = default). Remembered by address
     * even when the brush is forgotten. */
    char name[BRUSH_NAME_MAX + 1];
    bool clock_hidden;          /* not on the clock screen; remembered like the name */
    bool assigned;
    uint8_t addr[6];            /* little-endian, as NimBLE reports it */
    bool has_model;             /* model id known (saved in NVS) */
    uint8_t model_id;

    bool heard;                 /* any advertisement since boot */
    int64_t last_heard_us;
    int8_t rssi;
    oralb_adv_t adv;            /* latest decoded advertisement */

    /* Current / last session */
    bool running;
    int64_t last_running_us;    /* latest advertisement while running */
    uint16_t session_s;         /* brush time of the current (or last) run */
    uint16_t high_pressure_count;
    pressure_map_t high_map;
    bool has_last_session;
    uint16_t last_session_s;
    uint16_t last_high_pressure_count;
    pressure_map_t last_high_map;
    int64_t last_session_end_us;   /* 0 = before this boot, see the time below */
    uint32_t last_session_time;    /* Unix time it ended, 0 = unknown */
    bool last_session_approx;
    uint32_t session_id;           /* in the history, 0 = not stored yet */
} brush_t;

/* Heard while brushing, and not silent since. */
static inline bool brush_live(const brush_t *b, int64_t now)
{
    return b->running && now - b->last_heard_us < BRUSH_SILENT_S * 1000000LL;
}

/* Pressing too hard right now, as far as known. */
static inline bool brush_high(const brush_t *b, int64_t now)
{
    return b->running && now - b->last_heard_us < BRUSH_PRESSURE_S * 1000000LL &&
           oralb_pressure(b->adv.pressure_raw) == ORALB_PRESSURE_HIGH;
}

/* The brushing time to show: runs on between adverts, for a few seconds.
 * Only session_s, the brush's own time, is ever saved. */
static inline unsigned brush_shown_s(const brush_t *b, int64_t now)
{
    int64_t quiet = (now - b->last_heard_us) / 1000000;
    if (!b->running || quiet < 0) {
        return b->session_s;
    }
    return b->session_s + (unsigned)(quiet < BRUSH_COUNT_ON_S ? quiet : BRUSH_COUNT_ON_S);
}

void brushes_init(void);
/* Saves the session of a brush that went silent; call often. */
void brushes_poll(void);
/* Saves sessions still going on; call before a restart. */
void brushes_save(void);
void brushes_on_adv(const uint8_t addr[6], int8_t rssi, const oralb_adv_t *adv,
                    const uint8_t *raw, int raw_len);
void brushes_snapshot(brush_t out[BRUSH_SLOTS]);
void brushes_forget(int slot);
/* Names the brush in the slot, if any. Saves to NVS; NULL or "" restores the default "Brush N". */
void brushes_set_name(int slot, const char *name);
/* Whether the clock screen shows the brush while it isn't in use. Saves to NVS. */
void brushes_set_clock(int slot, bool show);
