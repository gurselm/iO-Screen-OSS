/* Draws the Box's real screen code on a PC and writes one PPM per case, so
 * sizes and overlaps can be seen without the Box. Run: tools/render-screens.sh */
#include "../../main/ui.c"

#include "weather.h"

static brush_t s_b[BRUSH_SLOTS];
static int64_t s_now = 100000000;
static uint32_t s_wall;
static uint8_t s_px[320 * 240 * 4];
static float s_temp = 7, s_low_t = 4, s_high_t = 15;
static int s_rain_pct = 20;
static bool s_fahrenheit;
static const char *s_place = "San Jose";
static bool s_failed;
static uint32_t s_gen = 1;   /* 0 = no weather yet */

int64_t esp_timer_get_time(void) { return s_now; }
bool bsp_display_lock(unsigned ms) { (void)ms; return true; }
void bsp_display_unlock(void) {}
int bsp_display_brightness_set(int p) { (void)p; return 0; }
static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *px) { (void)a; (void)px; lv_display_flush_ready(d); }
lv_display_t *bsp_display_start_with_config(const bsp_display_cfg_t *c)
{
    (void)c;
    lv_init();
    lv_display_t *d = lv_display_create(320, 240);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_XRGB8888);
    lv_display_set_buffers(d, s_px, NULL, sizeof s_px, LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(d, flush);
    return d;
}
void brushes_snapshot(brush_t out[BRUSH_SLOTS]) { memcpy(out, s_b, sizeof s_b); }
void brushes_forget(int slot) { (void)slot; }
void brushes_set_name(int slot, const char *n) { (void)slot; (void)n; }
int history_recent(const uint8_t a[6], history_rec_t *o, int max) { (void)a; (void)o; (void)max; return 0; }
void stats_load(const uint8_t a[6], stats_t *o) { (void)a; memset(o, 0, sizeof *o); }
uint32_t wallclock_now(bool *approx) { if (approx) *approx = false; return s_wall; }
bool net_connected(char *ip, size_t n) { if (ip) snprintf(ip, n, "192.0.2.10"); return true; }
int64_t sound_last_us(void) { return 0; }
int backlight_level(bool on) { return on ? 50 : 0; }
void weather_get_place(weather_place_t *p) { *p = (weather_place_t){ .enabled = true, .automatic = true, .known = true, .fahrenheit = s_fahrenheit };
    snprintf(p->name, sizeof p->name, "%s", s_place); }
uint32_t weather_get(weather_t *w, uint32_t *fetched)
{
    *w = (weather_t){ .temp = s_temp, .code = 2, .is_day = false, .days = 5 };
    for (int i = 0; i < 5; i++) {
        static const int codes[] = { 0, 0, 61, 3, 95 };
        time_t t = (time_t)s_wall + (i - 1) * 86400;
        struct tm tm;
        localtime_r(&t, &tm);
        w->day[i].year = tm.tm_year + 1900, w->day[i].month = tm.tm_mon + 1, w->day[i].day = tm.tm_mday;
        w->day[i].code = codes[i], w->day[i].max = s_high_t + i - 1, w->day[i].min = s_low_t - i + 1;
    }
    w->hours = WEATHER_HOURS;
    w->rain_from = s_wall / 3600;
    memset(w->rain_pct, s_rain_pct, sizeof w->rain_pct);
    if (fetched) *fetched = s_wall;
    return s_gen;
}

/* Every visible label with text, in any screen. */
static int labels(lv_obj_t *o, lv_obj_t **out, int n)
{
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return n;
    if (lv_obj_check_type(o, &lv_label_class) && lv_label_get_text(o)[0] && n < 32) out[n++] = o;
    for (unsigned i = 0; i < lv_obj_get_child_count(o); i++) n = labels(lv_obj_get_child(o, i), out, n);
    return n;
}

static void shot(const char *name)
{
    s_now += 200000;
    s_b[0].last_heard_us = s_now;
    tick(NULL);
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(NULL);
    char path[64];
    snprintf(path, sizeof path, "%s.ppm", name);
    FILE *f = fopen(path, "wb");
    fprintf(f, "P6 320 240 255\n");
    for (int i = 0; i < 320 * 240; i++) {
        const uint8_t bgr[3] = { s_px[i * 4 + 2], s_px[i * 4 + 1], s_px[i * 4] };
        fwrite(bgr, 1, 3, f);
    }
    fclose(f);
    /* Labels that touch each other or leave the panel. */
    bool panel = lv_obj_has_flag(s_home, LV_OBJ_FLAG_HIDDEN);
    lv_obj_t *l[32];
    int n = labels(panel ? s_p.panel : s_home, l, 0);
    {
        lv_area_t p = { 2, 2, 317, 237 }, a, b;
        for (int i = 0; i < n; i++) {
            lv_obj_get_coords(l[i], &a);
            if (a.x1 < p.x1 || a.x2 > p.x2 || a.y2 > p.y2) printf("%s: \"%s\" leaves the panel\n", name, lv_label_get_text(l[i]));
            for (int k = i + 1; k < n; k++) {
                lv_obj_get_coords(l[k], &b);
                if (a.x1 <= b.x2 && b.x1 <= a.x2 && a.y1 <= b.y2 && b.y1 <= a.y2)
                    printf("%s: \"%s\" touches \"%s\"\n", name, lv_label_get_text(l[i]), lv_label_get_text(l[k]));
            }
        }
    }
    if (panel) {
        lv_point_t sz;
        lv_text_get_size(&sz, lv_label_get_text(s_p.date), lv_obj_get_style_text_font(s_p.date, 0), 0, 0, LV_COORD_MAX, 0);
        printf("%s: date \"%s\" %d x %d px\n", name, lv_label_get_text(s_p.date), (int)sz.x, (int)sz.y);
    }
}

/* A finger tap on the screen that shows. */
static void tap(void)
{
    lv_obj_t *o = lv_obj_has_flag(s_home, LV_OBJ_FLAG_HIDDEN) ? s_p.panel : s_home;
    lv_obj_send_event(o, LV_EVENT_PRESSED, NULL);
    lv_obj_send_event(o, LV_EVENT_SHORT_CLICKED, NULL);
}

/* Lets time pass; the brush is heard all along. */
static void pass(int seconds)
{
    for (int i = 0; i < seconds * 5; i++) {
        s_now += 200000;
        s_b[0].last_heard_us = s_now;
        tick(NULL);
    }
}

static void expect(const char *what, bool clock, bool lit)
{
    bool c = !lv_obj_has_flag(s_home, LV_OBJ_FLAG_HIDDEN);
    if (c != clock || s_backlight_on != lit) {
        printf("FAIL %s: %s screen, %s\n", what, c ? "clock" : "brush", s_backlight_on ? "lit" : "dark");
        s_failed = true;
    }
}

/* The brushing time on the clock screen: the label with a background. */
static lv_obj_t *s_brushing_label(void)
{
    for (unsigned i = 0; i < lv_obj_get_child_count(s_home); i++) {
        lv_obj_t *o = lv_obj_get_child(s_home, i);
        if (lv_obj_check_type(o, &lv_label_class) && lv_obj_get_style_bg_opa(o, 0) == LV_OPA_COVER) return o;
    }
    abort();
}

static void test_taps(void)
{
    s_b[0].running = true;
    s_b[0].adv.state = ORALB_STATE_RUNNING;
    s_b[0].session_s = 83;
    s_gen++, s_wall = 1797990000, s_temp = 11, s_low_t = 4, s_high_t = 15, s_rain_pct = 35, s_place = "San Jose";
    pass(1);                expect("brushing", false, true);
    tap(), pass(1);         expect("tap while brushing", true, true);
    shot("clock-brushing");
    s_b[0].session_s = 754;
    shot("clock-brushing-long");
    s_wall = 1790200000 + 7 * 86400;     /* widest date */
    pass(60);               expect("stays on the clock", true, true);
    s_b[0].adv.pressure_raw = 0x80;
    shot("clock-too-hard");
    expect("too hard", true, true);
    s_failed |= lv_obj_has_flag(s_alert, LV_OBJ_FLAG_HIDDEN);
    tap(), pass(1);         expect("second tap", false, true);
    s_failed |= !lv_obj_has_flag(s_alert, LV_OBJ_FLAG_HIDDEN);
    s_b[0].adv.pressure_raw = 0;
    tap(), pass(1);         expect("third tap", true, true);
    s_b[0].running = false;
    s_b[0].adv.state = ORALB_STATE_IDLE;
    pass(5);                expect("short pause", true, true);
    pass(8);                expect("finished: the result", false, true);
    s_failed |= !lv_obj_has_flag(s_brushing_label(), LV_OBJ_FLAG_HIDDEN);
    tap(), pass(1);         expect("tap after brushing", false, false);
    s_b[0].running = true;
    s_b[0].adv.state = ORALB_STATE_RUNNING;
    pass(1);                expect("brushing again", false, true);
    s_b[0].running = false;
    s_b[0].adv.state = ORALB_STATE_SLEEPING;
    pass(130);              expect("long after", true, false);
    tap(), pass(1);         expect("tap on a dark screen", true, true);
    tap(), pass(1);         expect("tap on the clock", true, false);
    puts(s_failed ? "taps: FAILED" : "taps: all as expected");
}

int main(void)
{
    setenv("TZ", "PST8PDT,M3.2.0,M11.1.0", 1);
    tzset();
    s_wall = 1797990000;                 /* Tue Dec 22 2026, 17:40 */
    ui_start();
    shot("clock");
    s_gen++, s_temp = 28, s_low_t = 19, s_high_t = 31, s_rain_pct = 65;
    shot("clock-warm");
    s_gen++, s_rain_pct = 0;
    shot("clock-dry");
    s_gen++, s_wall += 8 * 86400 + 86400 * 273, s_temp = -12, s_low_t = -14, s_high_t = -3;   /* widest date, below zero */
    s_place = "Llanfairpwllgwyngyllgogerychwyrndrobwll", s_rain_pct = 100;
    shot("clock-cold");
    s_gen++, s_fahrenheit = true, s_temp = 104, s_low_t = 78, s_high_t = 102, s_place = "Phoenix";   /* above the forecast */
    shot("clock-hot");
    s_gen = 0;
    shot("clock-offline");
    s_gen = 9, s_fahrenheit = false, s_wall = 1797990000;
    s_b[0] = (brush_t){ .name = "Brush 1", .assigned = true, .heard = true, .has_model = true, .model_id = 53,
                        .running = true, .session_s = 83 };
    s_b[0].adv.state = ORALB_STATE_RUNNING;
    s_b[0].adv.is_io = true;
    s_b[0].adv.model_id = 53;
    s_b[0].adv.sector_raw = 2;
    shot("brushing");
    s_b[0].high_pressure_count = 3;
    s_b[0].high_map.w[1] = 0x70;
    s_b[0].adv.pressure_raw = 0x80;
    s_wall = 1790200000 + 6 * 86400;     /* Wed, wide letters */
    strcpy(s_b[0].name, "ABCDEFGHIJKLMNO");
    shot("too-hard");
    s_b[0].running = false;
    s_b[0].adv.state = ORALB_STATE_IDLE;
    s_b[0].adv.pressure_raw = 0;
    s_b[0].has_last_session = true;
    s_b[0].last_session_s = 131;
    s_b[0].last_session_end_us = s_now - 60000000;
    shot("finished");
    test_taps();
    return s_failed;
}
