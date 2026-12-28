/* Per-day totals of one brush over the last 30 days, today included. */
#pragma once

#include <stdint.h>

#include "history.h"

#define STATS_DAYS 30
#define STATS_FULL_S 120    /* a session this long counts as complete */
#define STATS_MAX_RECS 400  /* 30 days at 13 sessions a day */

typedef struct {
    uint16_t day_s[STATS_DAYS]; /* seconds brushed; last = today */
    int days;                   /* days since the first session, up to 30 */
    int active_days;            /* days with at least one session */
    int sessions;
    int full;                   /* sessions of 2:00 or more */
    uint32_t total_s;
    uint32_t high_count;        /* times pressed too hard */
} stats_t;

/* r is newest first, as history_recent returns it; days are local time. */
void stats_compute(const history_rec_t *r, int n, uint32_t now, stats_t *out);
/* Reads the history of a brush. Needs the clock; all zero without it. */
void stats_load(const uint8_t addr[6], stats_t *out);
