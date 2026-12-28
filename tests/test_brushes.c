/* Host test for pairing, names, sessions, history and the pressure map. Includes
 * brushes.c directly so a reboot can be simulated by clearing its state. */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../main/brushes.c"
#include "stats.h"
#include <stdlib.h>
#include <time.h>
#include "esp_partition.h"

/* ---- in-memory NVS ---- */
static struct { char key[16]; uint8_t val[32]; size_t len; } kv[32];

static int find(const char *k)
{
    for (int i = 0; i < 32; i++) {
        if (kv[i].key[0] && strcmp(kv[i].key, k) == 0) return i;
    }
    return -1;
}
esp_err_t nvs_open(const char *ns, int mode, nvs_handle_t *h) { (void)ns; (void)mode; *h = 1; return ESP_OK; }
void nvs_close(nvs_handle_t h) { (void)h; }
esp_err_t nvs_commit(nvs_handle_t h) { (void)h; return ESP_OK; }
esp_err_t nvs_set_blob(nvs_handle_t h, const char *k, const void *v, size_t n)
{
    (void)h;
    assert(strlen(k) <= 15);   /* the real NVS key limit */
    int i = find(k);
    for (int j = 0; i < 0; j++) {
        assert(j < 32);
        if (!kv[j].key[0]) i = j;
    }
    strcpy(kv[i].key, k);
    memcpy(kv[i].val, v, n);
    kv[i].len = n;
    return ESP_OK;
}
esp_err_t nvs_get_blob(nvs_handle_t h, const char *k, void *v, size_t *n)
{
    (void)h;
    int i = find(k);
    if (i < 0) return ESP_FAIL;
    if (!v) {   /* length query */
        *n = kv[i].len;
        return ESP_OK;
    }
    if (kv[i].len > *n) return ESP_FAIL;
    memcpy(v, kv[i].val, kv[i].len);
    *n = kv[i].len;
    return ESP_OK;
}
esp_err_t nvs_set_str(nvs_handle_t h, const char *k, const char *v) { return nvs_set_blob(h, k, v, strlen(v) + 1); }
esp_err_t nvs_get_str(nvs_handle_t h, const char *k, char *v, size_t *n) { return nvs_get_blob(h, k, v, n); }
esp_err_t nvs_set_u8(nvs_handle_t h, const char *k, uint8_t v) { return nvs_set_blob(h, k, &v, 1); }
esp_err_t nvs_get_u8(nvs_handle_t h, const char *k, uint8_t *v) { size_t n = 1; return nvs_get_blob(h, k, v, &n); }
esp_err_t nvs_erase_key(nvs_handle_t h, const char *k)
{
    (void)h;
    int i = find(k);
    if (i < 0) return ESP_FAIL;
    kv[i].key[0] = '\0';
    return ESP_OK;
}

static int64_t s_now;
int64_t esp_timer_get_time(void) { return s_now; }

/* ---- clock and flash ---- */
static uint32_t s_wall;
static bool s_wall_approx;
uint32_t wallclock_now(bool *approx) { if (approx) *approx = s_wall_approx; return s_wall; }

#define SECTORS 3   /* small, to test wrapping */
static uint8_t flash[SECTORS * 4096];
static int s_torn = -1;   /* write only this many bytes, then "lose power" */
static const esp_partition_t part = {sizeof flash};
const esp_partition_t *esp_partition_find_first(int t, int st, const char *l) { (void)t; (void)st; (void)l; return &part; }
esp_err_t esp_partition_read(const esp_partition_t *p, size_t off, void *dst, size_t n)
{
    assert(off + n <= p->size);
    memcpy(dst, flash + off, n);
    return ESP_OK;
}
esp_err_t esp_partition_write(const esp_partition_t *p, size_t off, const void *src, size_t n)
{
    assert(*s_store == 1);   /* an advert in another task waits until this is stored */
    assert(off + n <= p->size);
    for (size_t i = 0; i < n && (s_torn < 0 || i < (size_t)s_torn); i++) {
        flash[off + i] &= ((const uint8_t *)src)[i];   /* NOR flash only clears bits */
    }
    return s_torn < 0 ? ESP_OK : ESP_FAIL;
}
esp_err_t esp_partition_erase_range(const esp_partition_t *p, size_t off, size_t n)
{
    assert(off % 4096 == 0 && n % 4096 == 0 && off + n <= p->size);
    memset(flash + off, 0xFF, n);
    return ESP_OK;
}

/* ---- helpers ---- */
static const uint8_t A[6] = {1, 0, 0, 0, 0, 0xAA}, B[6] = {2, 0, 0, 0, 0, 0xBB},
                     C[6] = {3, 0, 0, 0, 0, 0xCC};
static brush_t s[BRUSH_SLOTS];

static void adv(const uint8_t *addr, int state, int secs, bool high)
{
    uint8_t raw[13] = {0xDC, 0, 6, 53, 0, state, high ? 0x92 : 0x32, secs / 60, secs % 60, 0, 1, 0, 4};
    oralb_adv_t a;
    s_now += 1000000;
    assert(oralb_parse(raw, sizeof raw, &a));
    brushes_on_adv(addr, -50, &a, raw, sizeof raw);
    brushes_snapshot(s);
}
static void reboot(void)
{
    memset(s_slots, 0, sizeof s_slots);
    s_now = 0;
    history_init();
    brushes_init();
    brushes_snapshot(s);
}
static void factory_reset(void)
{
    memset(kv, 0, sizeof kv);
    memset(flash, 0x5A, sizeof flash);   /* leftovers of another firmware */
    reboot();
}

static void test_history(void)
{
    history_rec_t r[200];
    factory_reset();
    assert(history_recent(A, r, 200) == 0);

    /* A finished session is stored and comes back after a power loss. */
    s_wall = 1800000000;
    adv(A, 3, 1, false);
    adv(A, 3, 50, true);
    adv(A, 2, 50, false);
    assert(history_recent(A, r, 200) == 1 && r[0].secs == 50 && r[0].high_count == 1);
    assert(r[0].time == s_wall - 1 && !r[0].approx);   /* last running advert */
    reboot();
    assert(s[0].has_last_session && s[0].last_session_s == 50 && s[0].last_session_end_us == 0);
    assert(s[0].last_session_time == s_wall - 1 && pressure_map_get(&s[0].last_high_map, 49));

    /* Pausing and resuming is one session; counts carry on. */
    adv(A, 3, 1, false);
    adv(A, 3, 60, true);
    adv(A, 2, 60, false);
    adv(A, 3, 60, false);
    adv(A, 3, 120, true);
    adv(A, 2, 120, false);
    assert(history_recent(A, r, 200) == 2 && r[0].secs == 120 && r[0].high_count == 2);
    assert(r[1].secs == 50);

    /* Starting over right away is a new one, even if the stop was missed. */
    adv(A, 3, 1, false);
    adv(A, 3, 40, false);
    adv(A, 3, 2, false);
    assert(history_recent(A, r, 200) == 3 && r[0].secs == 40);
    adv(A, 3, 30, false);
    s_now += 3600 * 1000000LL;   /* silence, then a later run */
    s_wall += 3600;
    adv(A, 3, 45, false);
    assert(history_recent(A, r, 200) == 4 && r[0].secs == 30 && r[0].time == s_wall - 3601);
    adv(A, 2, 45, false);
    assert(history_recent(A, r, 200) == 5 && r[0].secs == 45);

    /* Brushes are kept apart; forgetting one keeps its history. */
    adv(B, 3, 70, false);
    adv(B, 2, 70, false);
    assert(history_recent(B, r, 200) == 1 && history_recent(A, r, 200) == 5);
    brushes_forget(1);
    adv(B, 3, 1, false);
    assert(s[1].has_last_session && s[1].last_session_s == 70);
    adv(B, 2, 1, false);

    /* A write cut short is skipped, before and after a reboot. */
    s_torn = 30;
    adv(A, 3, 99, false);
    adv(A, 2, 99, false);
    s_torn = -1;
    s_wall += BRUSH_RESUME_S;
    reboot();
    assert(history_recent(A, r, 200) == 5);
    s_wall_approx = true;
    adv(A, 3, 77, false);
    adv(A, 2, 77, false);
    s_wall_approx = false;
    reboot();
    assert(history_recent(A, r, 200) == 6 && r[0].secs == 77 && r[0].approx && r[1].secs == 45);

    /* The log wraps: always the newest, in order, at least two sectors. */
    for (int i = 0; i < 1000; i++) {
        adv(A, 3, 5 + i, false);
        adv(A, 2, 5 + i, false);
        s_now += BRUSH_RESUME_S * 1000000LL;
        s_wall += BRUSH_RESUME_S;
        if (i % 7 == 0) reboot();
        int n = history_recent(A, r, 200);
        assert(n <= 192 && (i < 192 || n >= 128));
        for (int k = 0; k < n && k <= i; k++) assert(r[k].secs == 5 + i - k);
    }

    /* No clock: stored without a date. */
    s_wall = 0;
    adv(A, 3, 20, false);
    adv(A, 2, 20, false);
    assert(history_recent(A, r, 1) == 1 && r[0].secs == 20 && r[0].time == 0);
}

/* Adverts stop without a word: out of range, or the last ones were missed. */
static void test_silence(void)
{
    history_rec_t r[10];
    factory_reset();
    s_wall = 1800000000;
    adv(A, 3, 1, false);
    adv(A, 3, 40, true);
    assert(brush_high(&s[0], s_now) && brush_shown_s(&s[0], s_now) == 40);
    /* The timer runs on, but not for ever; the warning ends soon. */
    assert(brush_shown_s(&s[0], s_now + 999999) == 40 && brush_shown_s(&s[0], s_now + 1000000) == 41);
    assert(brush_high(&s[0], s_now + 1900000) && !brush_high(&s[0], s_now + 2000000));
    assert(brush_shown_s(&s[0], s_now + 14000000) == 40 + BRUSH_COUNT_ON_S);
    assert(brush_live(&s[0], s_now + 14000000) && !brush_live(&s[0], s_now + 15000000));

    s_now += 14 * 1000000, s_wall += 14;
    brushes_poll();
    assert(history_recent(A, r, 10) == 0);
    /* Saved without another advert, with the brush's own time and the real end. */
    s_now += 1000000, s_wall += 1;
    brushes_poll();
    brushes_poll();
    brushes_snapshot(s);
    assert(history_recent(A, r, 10) == 1 && r[0].secs == 40 && r[0].time == s_wall - 15);
    assert(!s[0].running && s[0].last_session_s == 40 && brush_shown_s(&s[0], s_now) == 40);

    /* Back within the pause limit: the same session goes on, one record. The
     * silence isn't marked as pressing too hard. */
    adv(A, 3, 60, true);
    assert(s[0].high_pressure_count == 2);
    adv(A, 3, 90, true);    /* still high after 30 missed seconds */
    adv(A, 3, 91, false);
    adv(A, 2, 91, false);
    assert(history_recent(A, r, 10) == 1 && r[0].secs == 91 && r[0].high_count == 2);
    for (int i = 0; i < BRUSH_MAP_S; i++) {
        assert(pressure_map_get(&r[0].high_map, i) == (i == 39 || (i >= 59 && i <= 61) || i == 89));
    }

    /* The first press counts, whatever the session before ended with. */
    s_now += BRUSH_RESUME_S * 1000000LL;
    adv(A, 3, 20, true);
    assert(s[0].high_pressure_count == 1);
    s_now += 20 * 1000000;
    brushes_poll();
    s_now += BRUSH_RESUME_S * 1000000LL;
    adv(A, 3, 7, true);
    assert(s[0].high_pressure_count == 1);
    adv(A, 2, 7, false);

    /* The brush comes back as soon as its session is written: still one. */
    int n = history_recent(A, r, 10);
    s_now += BRUSH_RESUME_S * 1000000LL;
    adv(A, 3, 30, false);
    s_now += 20 * 1000000;
    brushes_poll();
    adv(A, 3, 45, false);
    adv(A, 3, 50, false);
    adv(A, 2, 50, false);
    assert(history_recent(A, r, 10) == n + 1 && r[0].secs == 50);
}

/* Hidden from the clock screen: kept with the brush, like its name. */
static void test_clock_setting(void)
{
    factory_reset();
    brushes_set_clock(0, false);        /* no brush there: nothing happens */
    brushes_set_clock(-1, false);
    brushes_set_clock(BRUSH_SLOTS, false);
    adv(A, 3, 5, false);
    adv(B, 3, 5, false);
    assert(!s[0].clock_hidden && !s[1].clock_hidden);
    brushes_set_clock(1, false);
    brushes_set_clock(1, false);
    reboot();
    assert(!s[0].clock_hidden && s[1].clock_hidden);
    brushes_forget(0);
    brushes_forget(1);
    adv(B, 3, 5, false);                /* now in the first place */
    adv(A, 3, 5, false);
    assert(s[0].clock_hidden && !s[1].clock_hidden);
    brushes_set_clock(0, true);
    reboot();
    assert(!s[0].clock_hidden && !s[1].clock_hidden);
}

static history_rec_t s_rows[20];
static int s_n;
static void row(const history_rec_t *r, void *arg) { (void)arg; s_rows[s_n++] = *r; }

/* Two brushes at once, one paused: every session once, in its final form. */
static void test_sessions(void)
{
    factory_reset();
    s_n = 0;
    history_sessions(row, NULL);
    assert(s_n == 0);
    adv(A, 3, 40, false);
    adv(B, 3, 50, false);
    adv(A, 2, 40, false);
    adv(B, 2, 50, false);
    adv(A, 3, 45, false);
    adv(A, 2, 80, false);
    adv(A, 3, 90, false);
    brushes_save();                     /* an update restarts the Box */
    brushes_save();
    history_sessions(row, NULL);
    assert(s_n == 2 && s_rows[0].secs == 90 && s_rows[1].secs == 50);
    for (int i = 0; i < 12; i++) {      /* more than are held back */
        s_now += BRUSH_RESUME_S * 1000000LL;
        adv(A, 3, 100 + i, false);
        adv(A, 2, 100 + i, false);
    }
    s_n = 0;
    history_sessions(row, NULL);
    assert(s_n == 14 && s_rows[1].secs == 50 && s_rows[2].secs == 100 && s_rows[13].secs == 111);
}

/* The Box restarts while brushing goes on (an update): one session. */
static void test_restart(void)
{
    history_rec_t r[10];
    factory_reset();
    s_wall = 1800000000;
    adv(A, 3, 10, true);
    adv(A, 3, 60, false);
    brushes_save();
    s_wall += 8;
    reboot();
    assert(!s[0].running && s[0].last_session_s == 60);
    adv(A, 3, 70, true);
    assert(s[0].high_pressure_count == 2);
    adv(A, 2, 70, false);
    assert(history_recent(A, r, 10) == 1 && r[0].secs == 70 && r[0].high_count == 2);
    assert(pressure_map_get(&r[0].high_map, 9) && pressure_map_get(&r[0].high_map, 69));

    /* Restarted, but the brush began again: a new one. */
    reboot();
    adv(A, 3, 30, false);
    adv(A, 2, 30, false);
    assert(history_recent(A, r, 10) == 2 && r[0].secs == 30 && r[0].high_count == 0);

    /* Too long ago, a clock that lost its place or went back, no clock. */
    for (int i = 0; i < 4; i++) {
        s_wall = 1800100000 + i * 1000;
        s_wall_approx = false;
        adv(A, 3, 40 + 10 * i, false);
        s_now += BRUSH_RESUME_S * 1000000LL;
        s_wall += BRUSH_RESUME_S;
        brushes_poll();
        int n = history_recent(A, r, 10);
        s_wall = i == 0 ? r[0].time + BRUSH_RESUME_S : i == 1 ? r[0].time + 5 : i == 2 ? r[0].time - 1 : 0;
        s_wall_approx = i == 1;
        reboot();
        assert(s[0].session_s == 0);
        adv(A, 3, 45 + 10 * i, false);
        adv(A, 2, 45 + 10 * i, false);
        assert(history_recent(A, r, 10) == n + 1 && r[0].secs == 45 + 10 * i);
        s_now += BRUSH_RESUME_S * 1000000LL;
    }
    s_wall_approx = false;
}

static uint32_t local(int mon, int day, int hour, int min)
{
    struct tm tm = {.tm_year = 126, .tm_mon = mon - 1, .tm_mday = day, .tm_hour = hour, .tm_min = min, .tm_isdst = -1};
    return (uint32_t)mktime(&tm);
}

static void test_stats(void)
{
    setenv("TZ", "PST8PDT,M3.2.0,M11.1.0", 1);
    tzset();
    /* Newest first, across the end of DST on 1 November 2026. */
    const history_rec_t r[] = {
        {.time = local(11, 10, 0, 5), .secs = 130, .high_count = 2},
        {.time = local(11, 9, 23, 55), .secs = 60},
        {.time = local(11, 9, 7, 0), .secs = 120, .high_count = 1},
        {.time = 0, .secs = 500},                        /* no date: left out */
        {.time = local(10, 31, 23, 30), .secs = 100},
        {.time = local(10, 12, 0, 1), .secs = 90},       /* 29 days ago: in */
        {.time = local(10, 11, 23, 59), .secs = 900},    /* 30 days ago: out */
    };
    stats_t s;
    stats_compute(r, 7, local(11, 10, 8, 0), &s);
    assert(s.days == 30 && s.active_days == 4 && s.sessions == 5 && s.full == 2);
    assert(s.total_s == 500 && s.high_count == 3);
    assert(s.day_s[29] == 130 && s.day_s[28] == 180 && s.day_s[19] == 100 && s.day_s[0] == 90);
    /* A new user is measured from the first day, not over 30. */
    stats_compute(r, 3, local(11, 10, 8, 0), &s);
    assert(s.days == 2 && s.active_days == 2 && s.sessions == 3);
    stats_compute(r, 7, 0, &s);
    assert(s.sessions == 0 && s.days == 0);
}

int main(void)
{
    test_stats();
    factory_reset();
    /* Only a running brush pairs; a third one finds no free slot. */
    adv(A, 2, 0, false);
    assert(!s[0].assigned);
    adv(A, 3, 1, false);
    adv(B, 3, 1, false);
    adv(C, 3, 1, false);
    assert(!memcmp(s[0].addr, A, 6) && !memcmp(s[1].addr, B, 6));

    /* Names follow the brush through forgetting and the opposite order. */
    brushes_set_name(0, "  Ann ");
    brushes_set_name(1, "Bob");
    brushes_forget(0);
    brushes_forget(1);
    brushes_snapshot(s);
    assert(!s[0].assigned && !s[0].name[0]);
    brushes_set_name(0, "Nobody");   /* empty slot: ignored */
    adv(B, 3, 1, false);
    adv(A, 3, 1, false);
    assert(!memcmp(s[0].addr, B, 6) && !strcmp(s[0].name, "Bob"));
    assert(!memcmp(s[1].addr, A, 6) && !strcmp(s[1].name, "Ann"));
    reboot();
    assert(!strcmp(s[0].name, "Bob") && !strcmp(s[1].name, "Ann"));
    assert(s[0].has_model && s[0].model_id == 53);
    brushes_set_name(0, "");
    reboot();
    assert(!s[0].name[0] && !strcmp(s[1].name, "Ann"));

    /* Old per-slot names move to the brush in that slot. */
    factory_reset();
    nvs_set_blob(1, "slot0", B, 6);
    nvs_set_str(1, "name0", "Bob");
    reboot();
    assert(!strcmp(s[0].name, "Bob") && find("name0") < 0);
    brushes_forget(0);
    adv(A, 3, 1, false);
    assert(!s[0].name[0]);
    adv(B, 3, 1, false);
    assert(!strcmp(s[1].name, "Bob"));

    /* ...or, if the slot is empty, to the next brush paired there. */
    factory_reset();
    nvs_set_blob(1, "slot1", A, 6);
    nvs_set_str(1, "name0", "Bob");
    nvs_set_str(1, "name1", "Ann");
    reboot();
    assert(!s[0].assigned && !strcmp(s[1].name, "Ann"));
    adv(B, 3, 1, false);
    assert(!strcmp(s[0].name, "Bob") && find("name0") < 0);
    reboot();
    assert(!strcmp(s[0].name, "Bob") && !strcmp(s[1].name, "Ann"));

    /* Presses are counted once each and marked by second, gaps included. */
    factory_reset();
    adv(A, 3, 1, false);
    adv(A, 3, 10, true);    /* marks 9 */
    adv(A, 3, 13, true);    /* missed adverts: marks 10..12 */
    adv(A, 3, 14, false);
    adv(A, 3, 30, true);    /* second press: marks 29 only */
    adv(A, 3, 31, false);
    adv(A, 3, 130, true);   /* past 2:00: counted, not marked */
    assert(s[0].high_pressure_count == 3);
    for (int i = 0; i < BRUSH_MAP_S; i++) {
        assert(pressure_map_get(&s[0].high_map, i) == ((i >= 9 && i <= 12) || i == 29));
    }

    /* The result survives stopping, and a too-short run after it. */
    adv(A, 2, 130, false);
    assert(s[0].has_last_session && s[0].last_session_s == 130 && s[0].last_high_pressure_count == 3);
    adv(A, 3, 1, false);
    assert(s[0].high_pressure_count == 0 && !pressure_map_get(&s[0].high_map, 29));
    adv(A, 3, 3, false);
    adv(A, 2, 3, false);
    assert(s[0].last_session_s == 130 && pressure_map_get(&s[0].last_high_map, 29));

    test_history();
    test_silence();
    test_sessions();
    test_restart();
    test_clock_setting();

    puts("brushes: all tests passed");
    return 0;
}
