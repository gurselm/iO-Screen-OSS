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
static const char *s_place = "Springfield";
static bool s_failed, s_weather_on = true, s_wifi = true;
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
static int s_forgotten = -1;
void brushes_forget(int slot) { s_forgotten = slot; s_b[slot].assigned = false; }
void brushes_set_name(int slot, const char *n) { (void)slot; (void)n; }
void brushes_set_clock(int slot, bool show) { s_b[slot].clock_hidden = !show; }
static int s_samples;   /* made-up sessions, for the README pictures */
int history_recent(const uint8_t a[6], history_rec_t *o, int max);
void stats_load(const uint8_t a[6], stats_t *o);
static bool s_wall_rough;
uint32_t wallclock_now(bool *approx) { if (approx) *approx = s_wall_rough; return s_wall; }
int history_recent(const uint8_t a[6], history_rec_t *o, int max)
{
    (void)a;
    int n = LV_MIN(s_samples, max);
    for (int i = 0; i < n; i++) {   /* evening and morning, newest first */
        static const int secs[] = { 124, 131, 118, 127, 140, 122, 96, 125 };
        o[i] = (history_rec_t){ .time = s_wall - 9 * 3600 - i * 43200 - (i * 7 % 5) * 420, .secs = secs[i % 8],
                                .high_count = i % 5 == 2 ? 2 : 0 };
    }
    return n;
}
void stats_load(const uint8_t a[6], stats_t *o)
{
    (void)a;
    memset(o, 0, sizeof *o);
    for (int d = 0; s_samples && d < STATS_DAYS; d++) {
        int n = d == 11 ? 0 : d % 9 == 4 || d == STATS_DAYS - 1 ? 1 : 2;
        o->day_s[d] = n * (112 + d * 7 % 23);
        o->sessions += n, o->active_days += n > 0, o->total_s += o->day_s[d];
        o->full += o->day_s[d] >= n * 120 ? n : 0;
    }
    if (s_samples) o->days = STATS_DAYS, o->high_count = 9;
}
bool wallclock_set_local(const struct tm *l) { struct tm t = *l; t.tm_isdst = -1; s_wall = (uint32_t)mktime(&t); s_wall_rough = false; return true; }
bool net_connected(char *ip, size_t n) { if (ip) snprintf(ip, n, "192.0.2.10"); return true; }
bool net_configured(void) { return s_wifi; }
int64_t sound_last_us(void) { return 0; }
int backlight_level(bool on) { return on ? 50 : 0; }
void weather_get_place(weather_place_t *p) { *p = (weather_place_t){ .enabled = s_weather_on, .automatic = true, .known = true, .fahrenheit = s_fahrenheit };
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
    int n = labels(s_hist ? s_hist : panel ? s_p.panel : s_home, l, 0);
    {
        lv_area_t p = { 2, 2, 317, 237 }, a, b;
        for (int i = 0; i < n; i++) {
            lv_obj_get_coords(l[i], &a);
            if (a.x1 < p.x1 || a.x2 > p.x2 || (a.y2 > p.y2 && !s_hist))   /* the history scrolls */
                printf("%s: \"%s\" leaves the panel\n", name, lv_label_get_text(l[i])), s_failed = true;
            for (int k = i + 1; k < n; k++) {
                lv_obj_get_coords(l[k], &b);
                if (a.x1 <= b.x2 && b.x1 <= a.x2 && a.y1 <= b.y2 && b.y1 <= a.y2)
                    printf("%s: \"%s\" touches \"%s\"\n", name, lv_label_get_text(l[i]), lv_label_get_text(l[k])), s_failed = true;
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

static bool visible(lv_obj_t *o) { return !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN); }

/* A brush's place on the clock screen has this text, on this colour. */
static bool bar(int i, const char *t, lv_color_t c)
{
    lv_obj_t *l[8], *o = home_brush_card(i);
    int n = labels(o, l, 0);
    bool ok = false;
    for (int k = 0; k < n; k++) ok |= !strcmp(lv_label_get_text(l[k]), t);
    ok = ok && lv_color_eq(lv_obj_get_style_bg_color(o, 0), c);
    for (int k = 0; k < n && !ok; k++) printf("brush %d shows \"%s\"\n", i, lv_label_get_text(l[k]));
    return ok;
}
#define COL_IDLE lv_color_hex(0x151B23)

static void test_taps(void)
{
    s_b[0].running = true;
    s_b[0].adv.state = ORALB_STATE_RUNNING;
    s_b[0].session_s = 83;
    s_gen++, s_wall = 1797990000, s_temp = 11, s_low_t = 4, s_high_t = 15, s_rain_pct = 35, s_place = "Springfield";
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

static void check(const char *what, bool ok)
{
    if (!ok) {
        printf("FAIL %s\n", what);
        s_failed = true;
    }
}

/* Lets time pass without any brush being heard. */
static void quiet(int seconds)
{
    for (int i = 0; i < seconds * 5; i++) {
        s_now += 200000;
        tick(NULL);
        lv_tick_inc(200);
        lv_timer_handler();   /* deletes closed overlays */
    }
}

/* A finger moved across the screen, through LVGL's own touch handling. */
static lv_point_t s_finger;
static bool s_down;
static void read_finger(lv_indev_t *i, lv_indev_data_t *d)
{
    (void)i;
    d->point = s_finger;
    d->state = s_down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}
static lv_indev_t *s_indev;
static void finger(int x, int y, bool down)
{
    s_finger = (lv_point_t){ x, y };
    s_down = down;
    /* As on the Box: LVGL's own timer reads the touch, the screen keeps up. */
    lv_tick_inc(LV_DEF_REFR_PERIOD);
    s_now += LV_DEF_REFR_PERIOD * 1000;
    lv_timer_handler();
}
static void swipe(int x0, int y0, int x1, int y1)
{
    for (int i = 0; i <= 8; i++) finger(x0 + (x1 - x0) * i / 8, y0 + (y1 - y0) * i / 8, true);
    finger(x1, y1, false);
    quiet(1);
}
static void touch(int x, int y, int ms)
{
    for (int t = 0; t <= ms; t += LV_DEF_REFR_PERIOD) finger(x, y, true);
    finger(x, y, false);
    quiet(1);
}
static void centre(lv_obj_t *o, int *x, int *y)
{
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    *x = (a.x1 + a.x2) / 2, *y = (a.y1 + a.y2) / 2;
}
static void touch_obj(lv_obj_t *o, int ms)
{
    int x, y;
    centre(o, &x, &y);
    touch(x, y, ms);
}

static void test_navigation(void)
{
    s_indev = lv_indev_create();
    lv_indev_set_type(s_indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(s_indev, read_finger);
    memset(s_b, 0, sizeof s_b);
    s_shown = 0;
    quiet(200);                      expect("asleep", true, false);

    /* No brush: the pairing hint, and only the way back. */
    touch_obj(home_brush_button(), 60); expect("first touch only wakes", true, true);
    touch_obj(home_brush_button(), 60); expect("no brush: pairing", false, true);
    shot("nav-unpaired");
    check("no brush: no history button", lv_obj_has_flag(s_p.nav[1], LV_OBJ_FLAG_HIDDEN));
    swipe(160, 200, 160, 60);        check("no brush: no history", !s_hist);
    touch(160, 120, 900);            check("no brush: nothing to forget", !s_edit);
    touch_obj(s_p.nav[3], 60);       expect("back to the clock", true, true);

    /* One brush. */
    s_b[0] = (brush_t){ .name = "ABCDEFGHIJKLMNO", .assigned = true, .has_model = true, .model_id = 53, .has_last_session = true, .last_session_s = 131 };
    s_b[0].adv.is_io = true;
    swipe(240, 180, 60, 180);        expect("one brush: swipe from the clock", false, true);
    check("one brush: no Other", lv_obj_has_flag(s_p.nav[0], LV_OBJ_FLAG_HIDDEN));
    shot("nav-one");
    touch_obj(s_p.nav[1], 60);       check("History opens", s_hist);
    expect("History keeps the light", false, true);
    touch(200, 150, 60);             check("a tap closes it", !s_hist);
    expect("and only that", false, true);
    touch_obj(s_p.nav[2], 60);       check("Stats opens", s_hist);
    touch(300, 18, 60);              check("the cross closes it", !s_hist);

    /* Two brushes. */
    s_b[1] = s_b[0];
    strcpy(s_b[1].name, "Second");
    quiet(1);
    shot("nav-two");
    touch_obj(s_p.nav[0], 60);       check("Other", s_shown == 1);
    swipe(240, 120, 60, 120);        check("swipe to the other", s_shown == 0);
    touch_obj(s_p.nav[3], 60);       expect("Clock", true, true);
    touch_obj(home_brush_card(0), 60); check("the same brush again", s_shown == 0);
    expect("brush button", false, true);
    touch(250, 170, 60);             expect("a tap beside the buttons: off", true, false);

    /* Forgetting asks first. */
    quiet(20);
    touch(160, 120, 60);
    touch_obj(home_brush_card(0), 60); expect("brush screen", false, true);
    touch(100, 120, 900);            check("a long press asks", s_edit && s_forgotten == -1);
    shot("nav-forget");
    lv_obj_t *keep = lv_obj_get_child(s_edit, 2);
    touch_obj(keep, 60);             check("Keep keeps it", !s_edit && s_forgotten == -1);
    touch(100, 120, 900);
    quiet(65);                       check("unanswered: closes, keeps", !s_edit && s_forgotten == -1);
    if (!s_backlight_on) touch(160, 120, 60);
    if (visible(s_home)) touch_obj(home_brush_card(0), 60);
    touch(100, 120, 900);            check("asks again", s_edit);
    lv_obj_t *forget = s_edit ? lv_obj_get_child(s_edit, 3) : NULL;
    if (forget) touch_obj(forget, 60);
    check("Forget forgets", s_forgotten == 0 && !s_edit);

    /* While brushing: quadrants, no buttons, no history. */
    s_b[1].heard = s_b[1].running = true;
    s_b[1].adv.state = ORALB_STATE_RUNNING;
    s_b[1].last_heard_us = s_now + 60000000;
    quiet(1);                        check("brushing takes over", s_shown == 1);
    expect("brushing", false, true);
    check("no buttons while brushing", lv_obj_has_flag(s_p.nav[3], LV_OBJ_FLAG_HIDDEN) && !lv_obj_has_flag(s_p.seg[0], LV_OBJ_FLAG_HIDDEN));
    swipe(160, 200, 160, 60);        check("no history while brushing", !s_hist);
    touch(160, 120, 60);             expect("tap to the clock", true, true);
    touch_obj(home_brush_card(1), 60); expect("button back to the brush", false, true);

    /* Put down but still awake: the clock can be chosen and stays. */
    s_b[1].running = false;
    s_b[1].adv.state = ORALB_STATE_IDLE;
    quiet(12);                       expect("result", false, true);
    touch_obj(s_p.nav[3], 60);       expect("Clock with an awake brush", true, true);
    quiet(5);                        expect("it stays", true, true);
    s_b[1].running = true;
    s_b[1].adv.state = ORALB_STATE_RUNNING;
    quiet(1);                        expect("brushing again takes over", false, true);

    /* Without weather or without Wi-Fi: the plain clock. */
    s_b[1].running = false;
    s_b[1].adv.state = ORALB_STATE_SLEEPING;
    s_wifi = false;
    s_b[0] = s_b[1];
    strcpy(s_b[0].name, "ABCDEFGHIJKLMNO");
    s_b[0].last_session_s = 95;
    s_b[0].last_session_end_us = s_now - 5 * 3600 * 1000000LL;
    s_b[1].last_session_time = s_wall - 3 * 86400;
    s_b[1].last_session_end_us = 0;
    quiet(140);                      expect("asleep again", true, false);
    touch(160, 40, 60);              expect("plain clock", true, true);
    check("it is plain", home_plain());
    shot("plain-two");
    touch_obj(home_brush_card(0), 60); check("card 1 opens brush 1", s_shown == 0);
    expect("card 1", false, true);
    touch_obj(s_p.nav[3], 60);       expect("back", true, true);
    touch_obj(home_brush_card(1), 60); check("card 2 opens brush 2", s_shown == 1);
    touch_obj(s_p.nav[3], 60);
    s_b[0].assigned = false;
    s_b[1].last_session_time = 0;
    shot("plain-one");
    s_b[1].has_last_session = false;
    s_wall = 0;
    shot("plain-no-time");
    s_b[1].assigned = false;
    s_wall = 1797990000;
    shot("plain-unpaired");
    touch(160, 180, 60);             expect("a tap turns it off", true, false);
    s_b[1].assigned = s_b[1].running = true;
    s_b[1].session_s = 83;
    s_b[1].adv.state = ORALB_STATE_RUNNING;
    s_b[1].last_heard_us = s_now + 60000000;
    quiet(1);                        expect("brushing", false, true);
    touch(160, 120, 60);             expect("tap to the plain clock", true, true);
    shot("plain-brushing");
    s_b[1].running = false;
    s_b[1].adv.state = ORALB_STATE_SLEEPING;
    s_wifi = true, s_weather_on = false;
    quiet(140);
    touch(160, 40, 60);              check("weather off: plain", home_plain());
    s_weather_on = true;
    s_gen++;
    quiet(1);                        check("weather on: not plain", !home_plain());
    shot("weather-back");

    /* Setting the time by hand. */
    char text[32], want[32];
    time_t at;
    const int leap = (first_year() + 3) / 4 * 4;   /* the tests must not age */
    snprintf(want, sizeof want, "%d-02-29 23:59", leap);
#define TIME_IS(what, want) (at = s_wall, strftime(text, sizeof text, "%F %H:%M", localtime(&at)), \
                             strcmp(text, want) ? printf("got %s\n", text) : 0, check(what, !strcmp(text, want)))
    s_b[0].assigned = true;
    s_wifi = false, s_wall = 0;
    quiet(200);                      expect("dark", true, false);
    touch(160, 50, 60);              check("a waking touch doesn't open it", !s_edit);
    touch(160, 50, 60);              check("a tap on the unset clock opens it", s_edit);
    shot("time-unset");
    expect("with the clock behind", true, true);
    touch(80, 215, 60);              check("Cancel changes nothing", !s_edit && !s_wall);
    touch(160, 110, 60);             check("open again", s_edit);
    lv_roller_set_selected(s_roller[R_MONTH], 1, LV_ANIM_OFF);
    lv_roller_set_selected(s_roller[R_DAY], 30, LV_ANIM_OFF);
    lv_roller_set_selected(s_roller[R_YEAR], leap - first_year(), LV_ANIM_OFF);
    lv_roller_set_selected(s_roller[R_HOUR], 23, LV_ANIM_OFF);
    lv_roller_set_selected(s_roller[R_MINUTE], 59, LV_ANIM_OFF);
    touch(240, 215, 60);             TIME_IS("Feb 31 in a leap year", want);
    check("closed", !s_edit);
    touch(160, 50, 60);              expect("a right clock: a tap turns it off", true, false);
    touch(160, 50, 60);
    touch(160, 50, 900);             check("holding opens it", s_edit);
    for (int i = 0; i <= 10; i++) finger(236, 100 - i * 4, true);   /* one row up, slowly */
    for (int i = 0; i < 10; i++) finger(236, 60, true);
    finger(236, 60, false);
    quiet(2);
    check("the hour goes round from 23 to 0", lv_roller_get_selected(s_roller[R_HOUR]) == 0);
    shot("time-set");
    snprintf(want, sizeof want, "%d-02-29 00:59", leap);
    touch(240, 215, 60);             TIME_IS("saved by finger", want);
    s_wall_rough = true;
    shot("time-after-power-loss");
    touch(160, 50, 60);              check("a rough clock: a tap opens it", s_edit);
    quiet(65);                       check("left alone: closes, nothing saved", !s_edit && s_wall_rough);
    s_wifi = true, s_weather_on = false;
    if (!s_backlight_on) touch(160, 50, 60);
    touch(160, 50, 900);             check("with Wi-Fi it is not set by hand", !s_edit);
    s_wall_rough = false, s_weather_on = true;
    puts(s_failed ? "navigation: FAILED" : "navigation: all as expected");
}

/* Pictures for the README, with made-up names and sessions. */
static void readme_pictures(void)
{
    s_indev = lv_indev_create();
    lv_indev_set_type(s_indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(s_indev, read_finger);
    s_samples = 30;
    s_temp = 11, s_low_t = 4, s_high_t = 15, s_rain_pct = 35;
    for (int i = 0; i < 2; i++) {
        s_b[i] = (brush_t){ .assigned = true, .heard = true, .has_model = true, .model_id = 53, .has_last_session = true };
        s_b[i].adv.is_io = true, s_b[i].adv.model_id = 53, s_b[i].adv.state = ORALB_STATE_SLEEPING;
        s_b[i].last_session_s = i ? 131 : 124;
        s_b[i].last_session_time = s_wall - (i ? 10 : 9) * 3600;
    }
    strcpy(s_b[0].name, "Alex");
    strcpy(s_b[1].name, "Sam");
    touch(160, 40, 60);
    shot("readme-clock");
    touch_obj(home_brush_card(0), 60);
    shot("readme-brush");
    touch_obj(s_p.nav[1], 60);
    check("history for the README", s_hist);
    shot("readme-history");
    touch(200, 150, 60);
    touch_obj(s_p.nav[2], 60);
    check("statistics for the README", s_hist);
    shot("readme-statistics");
    touch(300, 18, 60);
    s_wifi = false;
    touch_obj(s_p.nav[3], 60);
    shot("readme-plain-clock");
    s_wifi = true, s_gen++;
    s_b[0].running = true, s_b[0].session_s = 83;
    s_b[0].adv.state = ORALB_STATE_RUNNING, s_b[0].adv.sector_raw = 2;
    pass(1);
    shot("readme-brushing");
    s_b[0].session_s = 97, s_b[0].adv.sector_raw = 3;
    s_b[0].high_pressure_count = 2, s_b[0].high_map.w[1] = 0x70, s_b[0].adv.pressure_raw = 0x80;
    pass(1);
    shot("readme-too-hard");
    s_b[0].adv.pressure_raw = 0;
    tap(), pass(1);
    shot("readme-clock-brushing");
    puts(s_failed ? "README pictures: FAILED" : "README pictures: as expected");
}

static bool shows(lv_obj_t *l, const char *t)
{
    bool ok = !strcmp(lv_label_get_text(l), t);
    if (!ok) printf("got \"%s\"\n", lv_label_get_text(l));
    return ok;
}

/* The brush stops being heard in the middle of brushing. */
static void test_silence(void)
{
    memset(s_b, 0, sizeof s_b);
    s_b[0] = (brush_t){ .name = "Alex", .assigned = true, .heard = true, .running = true, .session_s = 60, .last_heard_us = s_now };
    s_b[0].adv.state = ORALB_STATE_RUNNING, s_b[0].adv.pressure_raw = 0x80, s_b[0].high_pressure_count = 1;
    s_want_clock = false;
    tick(NULL);
    check("too hard", shows(s_p.state, "Ease off") && lv_obj_get_style_outline_width(s_p.panel, 0) == 3);
    quiet(3);
    check("the warning ends", shows(s_p.state, "Brushing") && lv_obj_get_style_outline_width(s_p.panel, 0) == 0);
    check("the timer runs on", shows(s_p.time, "1:03"));
    s_want_clock = true, tick(NULL), tick(NULL);
    check("no red frame on the clock", !lv_obj_has_flag(s_home, LV_OBJ_FLAG_HIDDEN) && lv_obj_has_flag(s_alert, LV_OBJ_FLAG_HIDDEN));
    check("the same time there", bar(0, "1:03", COL_RUN));
    s_want_clock = false;
    quiet(9);
    check("but not for ever", shows(s_p.time, "1:05"));
    s_b[0].session_s = 72, s_b[0].last_heard_us = s_now;
    tick(NULL);
    check("heard again: the brush's own time", shows(s_p.time, "1:12") && shows(s_p.state, "Ease off"));
    quiet(16);
    check("silent for long: no longer brushing", shows(s_p.state, "Asleep"));
    puts(s_failed ? "silence: FAILED" : "silence: all as expected");
}

/* The brushes on the clock screen: how long ago, in use, hidden. */
static void test_brush_bar(void)
{
    s_b[0] = (brush_t){ .name = "Alex", .assigned = true, .heard = true, .has_last_session = true, .last_session_s = 124 };
    s_b[0].adv.state = ORALB_STATE_SLEEPING;
    s_b[1] = s_b[0];
    strcpy(s_b[1].name, "Sam");
    s_b[0].last_session_time = s_wall - 5 * 3600;
    s_b[1].last_session_time = s_wall - 3 * 86400;
    s_wifi = s_weather_on = true, s_gen++;
    quiet(200);
    touch(160, 40, 60);              expect("clock", true, true);
    check("how long ago", bar(0, "5h", COL_IDLE) && bar(1, "3d", COL_IDLE) && !visible(home_brush_button()));
    s_b[0].last_session_end_us = s_now, s_b[1].last_session_time = 0;
    quiet(1);
    check("just now, unknown", bar(0, "now", COL_IDLE) && bar(1, "-", COL_IDLE));
    s_b[1].last_session_time = s_wall - 23 * 3600, s_wall_rough = true;
    s_b[0].last_session_end_us = s_now - 47 * 3600 * 1000000LL;
    strcpy(s_b[0].name, "ABCDEFGHIJKLMNO");
    shot("bar-long");
    strcpy(s_b[0].name, "Morgan");
    shot("bar-six-letters");
    check("six letters fit", bar(0, "Morgan", COL_IDLE));
    check("a rough clock", bar(1, "~23h", COL_IDLE));
    s_b[1].last_session_time = s_wall - 20;
    quiet(1);                        check("just now, by a rough clock", bar(1, "~now", COL_IDLE));
    s_b[1].last_session_time = s_wall - 23 * 3600;
    s_wall_rough = false;
    s_b[0].has_last_session = false, s_b[0].last_session_end_us = 0, s_b[0].last_session_time = 0;
    quiet(1);                        check("never brushed", bar(0, "-", COL_IDLE));
    touch_obj(home_brush_card(1), 60); check("opens its brush", s_shown == 1);
    expect("the brush", false, true);
    touch_obj(s_p.nav[3], 60);       expect("back", true, true);

    /* Hidden ones leave the room to the other, and still lead somewhere. */
    s_b[0].clock_hidden = true;
    quiet(1);                        check("one hidden", !visible(home_brush_card(0)) && visible(home_brush_card(1)));
    check("the other has the room", lv_obj_get_width(home_brush_card(1)) == 300 || (lv_obj_update_layout(s_home), lv_obj_get_width(home_brush_card(1)) == 300));
    shot("bar-one");
    s_b[1].clock_hidden = true;
    quiet(1);                        check("both hidden: one button", !visible(home_brush_card(1)) && visible(home_brush_button()));
    shot("bar-none");
    s_wifi = false;
    quiet(1);                        check("the same on the plain clock", home_plain() && visible(home_brush_button()) && !visible(home_brush_card(0)));
    shot("plain-hidden");
    s_wifi = true, s_gen++;
    quiet(1);
    touch_obj(home_brush_button(), 60); expect("Brushes", false, true);
    touch_obj(s_p.nav[3], 60);

    /* The same with a finger: hold to take one off, pin to bring it back. */
    s_b[0].clock_hidden = s_b[1].clock_hidden = false;
    strcpy(s_b[0].name, "ABCDEFGHIJKLMNO");
    quiet(1);
    touch_obj(home_brush_card(1), 900); check("holding asks", s_edit && !s_b[1].clock_hidden);
    expect("over the clock", true, true);
    touch_obj(lv_obj_get_child(s_edit, 2), 60); check("Keep keeps it", !s_edit && !s_b[1].clock_hidden);
    expect("still the clock", true, true);
    touch_obj(home_brush_card(0), 900);
    lv_obj_t *box = s_edit;
    shot("bar-ask");
    quiet(65);                       check("unanswered: closes, keeps", box && !s_edit && !s_b[0].clock_hidden);
    if (!s_backlight_on) touch(160, 40, 60);
    touch_obj(home_brush_card(1), 900);
    touch_obj(lv_obj_get_child(s_edit, 3), 60); check("taken off", !s_edit && s_b[1].clock_hidden && !s_b[0].clock_hidden);
    expect("on the clock without it", true, true);
    check("its button is gone", !visible(home_brush_card(1)) && visible(home_brush_card(0)));
    touch_obj(home_brush_card(0), 60); check("not hidden: no pin", !visible(s_p.pin));
    touch_obj(s_p.nav[0], 60);       check("the hidden one can be pinned", s_shown == 1 && visible(s_p.pin));
    s_b[1].last_high_pressure_count = 12;
    shot("pin-too-hard");
    s_b[1].last_high_pressure_count = 0;
    shot("pin");
    touch_obj(s_p.pin, 60);          expect("pinned: the clock", true, true);
    check("with it", !s_b[1].clock_hidden && visible(home_brush_card(1)));
    quiet(200);                      expect("dark", true, false);
    touch_obj(home_brush_card(1), 900); check("holding a dark screen only wakes", !s_edit && s_backlight_on);
    touch_obj(home_brush_card(1), 900); check("asks", s_edit);
    s_b[0].running = true, s_b[0].adv.state = ORALB_STATE_RUNNING, s_b[0].last_heard_us = s_now;
    quiet(1);                        check("brushing closes the question", !s_edit && !s_b[1].clock_hidden);
    expect("and shows", false, true);
    s_b[0].clock_hidden = true;
    quiet(1);                        check("no pin while brushing", !visible(s_p.pin));
    s_b[0].last_heard_us = s_now;
    tap(), quiet(1);                 expect("the clock", true, true);
    touch_obj(home_brush_card(0), 900); check("in use: holding does nothing", !s_edit && s_b[0].clock_hidden);
    lv_obj_send_event(home_brush_card(1), LV_EVENT_LONG_PRESSED, NULL);
    check("nor on the other one: no question flashes up", !s_edit);
    s_b[0].running = false, s_b[0].adv.state = ORALB_STATE_SLEEPING;
    quiet(20);

    /* Both at once: each its own time and warning, hidden or not. */
    s_b[1].clock_hidden = false;
    for (int i = 0; i < 2; i++) {
        s_b[i].running = true, s_b[i].adv.state = ORALB_STATE_RUNNING, s_b[i].last_heard_us = s_now;
        s_b[i].session_s = i ? 47 : 130;
    }
    strcpy(s_b[0].name, "Alex");
    tick(NULL);
    s_want_clock = true;
    s_shown = 0;
    s_b[1].adv.pressure_raw = 0x80;
    tick(NULL);
    check("both in use", bar(0, "2:10", COL_DONE) && bar(1, "0:47", COL_HIGH));
    check("the frame warns for either", visible(s_alert) && s_shown == 0);
    s_b[1].last_heard_us = s_now + 200000;
    shot("bar-both");
    quiet(3);                        check("the warning ends", bar(1, "0:50", COL_RUN) && !visible(s_alert));
    s_b[1].running = false, s_b[1].adv.state = ORALB_STATE_IDLE, s_b[1].last_session_end_us = s_now;
    for (int i = 0; i < 60; i++) s_b[0].last_heard_us = s_now, quiet(1);
    check("one stops, the other goes on", bar(0, "2:11", COL_DONE) && bar(1, "1m", COL_IDLE) && visible(s_home));
    s_wifi = false;
    s_b[0].last_heard_us = s_now, quiet(1);
    check("the same on the plain clock", home_plain() && bar(0, "Brushing", COL_DONE) && bar(1, "1m ago", COL_IDLE));
    s_wifi = true, s_gen++;
    quiet(30);                       check("silent: ends", !visible(home_brush_card(0)) || !visible(s_home));
    puts(s_failed ? "brushes on the clock: FAILED" : "brushes on the clock: all as expected");
}

int main(int argc, char **argv)
{
    (void)argv;
    setvbuf(stdout, NULL, _IOLBF, 0);   /* what failed is shown even if it gets stuck */
    setenv("TZ", "PST8PDT,M3.2.0,M11.1.0", 1);
    tzset();
    s_wall = 1797990000;                 /* Tue Dec 22 2026, 17:40 */
    ui_start();
    if (argc > 1) {
        readme_pictures();
        return s_failed;
    }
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
    test_navigation();
    test_silence();
    test_brush_bar();
    return s_failed;
}
