#include "stats.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "wallclock.h"

/* Number of the local calendar day, so DST changes don't shift sessions. */
static int32_t day_number(uint32_t t)
{
    time_t tt = t;
    struct tm tm;
    localtime_r(&tt, &tm);
    int y = tm.tm_year + 1900, m = tm.tm_mon + 1;
    y -= m <= 2;
    int era = y / 400, yoe = y - era * 400;
    int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + tm.tm_mday - 1;
    return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy;
}

void stats_compute(const history_rec_t *r, int n, uint32_t now, stats_t *out)
{
    memset(out, 0, sizeof(*out));
    if (!now) {
        return;
    }
    int32_t today = day_number(now);
    for (int i = 0; i < n; i++) {
        if (!r[i].time) {
            continue;   /* date unknown */
        }
        int32_t ago = today - day_number(r[i].time);
        if (ago < 0) {
            continue;
        }
        if (ago >= STATS_DAYS) {
            out->days = STATS_DAYS;
            continue;
        }
        if (ago + 1 > out->days) {
            out->days = ago + 1;
        }
        uint16_t *day = &out->day_s[STATS_DAYS - 1 - ago];
        out->active_days += *day == 0;
        *day += r[i].secs;
        out->sessions++;
        out->full += r[i].secs >= STATS_FULL_S;
        out->total_s += r[i].secs;
        out->high_count += r[i].high_count;
    }
}

void stats_load(const uint8_t addr[6], stats_t *out)
{
    memset(out, 0, sizeof(*out));
    history_rec_t *r = malloc(STATS_MAX_RECS * sizeof(*r));   /* large: lands in PSRAM */
    if (r) {
        int n = history_recent(addr, r, STATS_MAX_RECS);
        stats_compute(r, n, wallclock_now(NULL), out);
        free(r);
    }
}
