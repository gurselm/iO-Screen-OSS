/*
 * One full-screen 320x240 view that follows the active brush:
 *
 *   Name | iO 5         07:26       title, time
 *     /------\      Mon Dec 21      date
 *    |        |      Brushing       state
 *    |  1:23  |      Daily Clean    mode, or last session when idle
 *     \------/       Too hard!      pressure warning
 *   [######][######][      ][      ] quadrant / sector segments
 *
 * The ring is progress to 2:00, with red marks where the pressure was too
 * high. A brush that starts takes over the screen;
 * when idle, the last one used stays. If both run at once, the first keeps
 * the screen until it stops.
 *
 * Backlight: on while a brush is running and for a while after, on touch,
 * otherwise off. Swipe left/right to see the other brush (a running brush
 * takes the screen back), tap for the clock screen while brushing and to turn
 * the screen off otherwise (an idle brush has buttons for all this), swipe up for the history,
 * down for 30-day statistics, tap the name to rename it, long-press to forget it (asks first).
 */
#include "ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "backlight.h"
#include "brushes.h"
#include "bsp/esp-bsp.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "history.h"
#include "home.h"
#include "lvgl.h"
#include "net.h"
#include "oralb.h"
#include "sound.h"
#include "stats.h"
#include "wallclock.h"

#define TARGET_S 120            /* dentist-recommended 2 minutes */
#define MAX_SECTORS 6
#define AWAKE_AFTER_BRUSH_S 120 /* keep the result on screen this long */
#define AWAKE_AFTER_TOUCH_S 30
#define AWAKE_AFTER_SOUND_S 60
#define IN_USE_S 10             /* a pause this short still counts as brushing */
#define QUIET_AFTER_OFF_S 15    /* sound doesn't relight a screen just turned off */
#define PANEL_W 316
#define NAV 4                   /* buttons under an idle brush */
#define RING_W 14

#define COL_BG lv_color_hex(0x0B0F14)
#define COL_PANEL lv_color_hex(0x151B23)
#define COL_TRACK lv_color_hex(0x26303C)
#define COL_TEXT lv_color_hex(0xE8EEF5)
#define COL_DIM lv_color_hex(0x7D8A99)
#define COL_RUN lv_color_hex(0x3FA9F5)
#define COL_DONE lv_color_hex(0x3DDC84)
#define COL_HIGH lv_color_hex(0xFF4D4F)

static const char *TAG = "ui";

typedef struct {
    lv_obj_t *panel, *title, *clock, *date, *arc, *time, *state, *mode, *warn;
    lv_obj_t *seg[MAX_SECTORS];
    lv_obj_t *nav[NAV], *pin;
} panel_t;

static panel_t s_p;
static pressure_map_t s_marks;  /* red marks drawn on the ring */
static int s_shown;             /* slot on screen */
static int64_t s_awake_until_us;
static bool s_backlight_on;
static lv_obj_t *s_home;        /* clock screen, over the brush panel */
static int64_t s_brush_until_us;  /* show the brush panel until then */
static int64_t s_quiet_until_us;
static int64_t s_ran_us[BRUSH_SLOTS];   /* the brush was last seen running */
static bool s_want_clock;       /* clock screen chosen while brushing */
static lv_obj_t *s_alert;       /* red frame: too hard, on the clock screen */

static void style_label(lv_obj_t *l, const lv_font_t *f, lv_color_t c)
{
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, c, 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
}

static void wake(int seconds)
{
    int64_t until = esp_timer_get_time() + (int64_t)seconds * 1000000;
    if (until > s_awake_until_us) {
        s_awake_until_us = until;
    }
}

static void fmt_mmss(char *buf, size_t n, unsigned s)
{
    snprintf(buf, n, "%u:%02u", s / 60, s % 60);
}

/* ---- Rename screen -------------------------------------------------- */

static lv_obj_t *s_edit;        /* overlay: renaming, forgetting, setting the time */
static lv_obj_t *s_edit_ta;
static int s_edit_slot = -1;
static int s_hide_slot = -1;    /* asked about: taking it off the clock screen */
static bool s_press_was_dark;   /* this press only woke the screen */

static void on_touch(lv_event_t *e)
{
    (void)e;
    s_press_was_dark = !s_backlight_on;
    wake(AWAKE_AFTER_TOUCH_S);
}

static void close_editor(void)
{
    if (s_edit) {
        lv_obj_delete_async(s_edit);   /* called from the keyboard's own event */
        s_edit = NULL;
        s_edit_ta = NULL;
    }
    s_edit_slot = -1;
    s_hide_slot = -1;
}

static void on_keyboard(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_READY && s_edit_ta) {
        brushes_set_name(s_edit_slot, lv_textarea_get_text(s_edit_ta));
    }
    if (code == LV_EVENT_READY || code == LV_EVENT_CANCEL) {
        close_editor();
        wake(AWAKE_AFTER_TOUCH_S);
    }
}

/* Empty full-screen overlay about one brush, or -1. */
static void open_dialog(int slot)
{
    s_edit_slot = slot;
    s_edit = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_edit);
    lv_obj_set_size(s_edit, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(s_edit, COL_BG, 0);
    lv_obj_set_style_bg_opa(s_edit, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_edit, LV_OBJ_FLAG_CLICKABLE);   /* swallow touches */
    lv_obj_remove_flag(s_edit, LV_OBJ_FLAG_SCROLLABLE);
}

/* Button with a text; its presses count as touches like any other. */
static lv_obj_t *button(lv_obj_t *parent, const char *text, const lv_font_t *f, lv_color_t bg, lv_event_cb_t cb)
{
    lv_obj_t *b = lv_obj_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_set_style_bg_color(b, bg, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(b, 8, 0);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(b, on_touch, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(b, cb, LV_EVENT_SHORT_CLICKED, NULL);
    lv_obj_t *l = lv_label_create(b);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, COL_TEXT, 0);
    lv_label_set_text(l, text);
    lv_obj_center(l);
    return b;
}

static void on_forget(lv_event_t *e)
{
    (void)e;
    if (s_edit && !s_press_was_dark) {
        brushes_forget(s_edit_slot);
        close_editor();
    }
}

static void on_keep(lv_event_t *e)
{
    (void)e;
    close_editor();
}

/* A question about a brush; "Keep" or a minute without a touch changes nothing. */
static bool ask(int slot, const char *question, const char *why_text, const char *yes_text, lv_color_t c, lv_event_cb_t cb)
{
    brush_t b[BRUSH_SLOTS];
    brushes_snapshot(b);
    if (s_edit || !b[slot].assigned) {
        return false;
    }
    open_dialog(-1);
    lv_obj_t *q = lv_label_create(s_edit);
    lv_obj_set_style_text_font(q, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(q, COL_TEXT, 0);
    lv_obj_set_style_text_align(q, LV_TEXT_ALIGN_CENTER, 0);
    if (b[slot].name[0]) {
        lv_label_set_text_fmt(q, "%s\n%s", question, b[slot].name);
    } else {
        lv_label_set_text_fmt(q, "%s\nBrush %d", question, slot + 1);
    }
    lv_obj_align(q, LV_ALIGN_TOP_MID, 0, 28);
    lv_obj_t *why = lv_label_create(s_edit);
    lv_obj_set_style_text_font(why, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(why, COL_DIM, 0);
    lv_obj_set_style_text_align(why, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(why, why_text);
    lv_obj_align(why, LV_ALIGN_TOP_MID, 0, 94);
    lv_obj_t *no = button(s_edit, "Keep", &lv_font_montserrat_20, COL_TRACK, on_keep);
    lv_obj_set_size(no, 140, 56);
    lv_obj_align(no, LV_ALIGN_BOTTOM_LEFT, 14, -20);
    lv_obj_t *yes = button(s_edit, yes_text, &lv_font_montserrat_20, c, cb);
    lv_obj_set_size(yes, 140, 56);
    lv_obj_align(yes, LV_ALIGN_BOTTOM_RIGHT, -14, -20);
    return true;
}

/* A long press only asks; the brush goes when the button is tapped. */
static void ask_forget(int slot)
{
    if (ask(slot, "Forget this brush?", "Its name and history are kept.\nBrush with it to pair it again.",
            "Forget", COL_HIGH, on_forget)) {
        s_edit_slot = slot;   /* the brush screen stays behind it */
    }
}

static void on_hide(lv_event_t *e)
{
    (void)e;
    if (s_edit && !s_press_was_dark) {
        brushes_set_clock(s_hide_slot, false);
        close_editor();
    }
}

static void ask_hide(int slot)
{
    if (ask(slot, "Take off the clock screen?", "It still shows while brushing.\nBring it back with \"Pin to clock\"\non its own screen.", "Take off", COL_TRACK, on_hide)) {
        s_hide_slot = slot;
    }
}

static void open_editor(int slot)
{
    if (s_edit) {
        return;
    }
    brush_t b[BRUSH_SLOTS];
    brushes_snapshot(b);
    if (!b[slot].assigned) {
        return;   /* no brush to name yet */
    }
    open_dialog(slot);

    lv_obj_t *hint = lv_label_create(s_edit);
    lv_obj_set_style_text_font(hint, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(hint, COL_DIM, 0);
    lv_label_set_text_fmt(hint, "Name for brush %d  (empty = default)", slot + 1);
    lv_obj_align(hint, LV_ALIGN_TOP_LEFT, 10, 6);

    s_edit_ta = lv_textarea_create(s_edit);
    lv_textarea_set_one_line(s_edit_ta, true);
    lv_textarea_set_max_length(s_edit_ta, BRUSH_NAME_MAX);
    lv_textarea_set_placeholder_text(s_edit_ta, "Brush name");
    lv_textarea_set_text(s_edit_ta, b[slot].name);
    lv_obj_set_style_text_font(s_edit_ta, &lv_font_montserrat_20, 0);
    lv_obj_set_width(s_edit_ta, 300);
    lv_obj_align(s_edit_ta, LV_ALIGN_TOP_MID, 0, 26);
    lv_obj_add_state(s_edit_ta, LV_STATE_FOCUSED);   /* show the cursor */

    lv_obj_t *kb = lv_keyboard_create(s_edit);
    lv_obj_set_size(kb, LV_PCT(100), 160);
    lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_keyboard_set_textarea(kb, s_edit_ta);
    lv_obj_add_event_cb(kb, on_keyboard, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(kb, on_keyboard, LV_EVENT_CANCEL, NULL);
}

/* ---- Setting the time without Wi-Fi ---------------------------------- */

enum { R_MONTH, R_DAY, R_YEAR, R_HOUR, R_MINUTE, ROLLERS };
#define YEARS 20
static lv_obj_t *s_roller[ROLLERS];

static int first_year(void)
{
    return atoi(__DATE__ + 7);   /* "Dec 27 2026": it can't be earlier than this */
}

static int days_in_month(int year, int month)
{
    static const int days[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    return days[month] + (month == 1 && leap);
}

static void on_time_save(lv_event_t *e)
{
    (void)e;
    if (!s_edit) {
        return;
    }
    int v[ROLLERS];
    for (int i = 0; i < ROLLERS; i++) {
        v[i] = (int)lv_roller_get_selected(s_roller[i]);
    }
    int year = first_year() + v[R_YEAR], last = days_in_month(year, v[R_MONTH]);
    struct tm t = {
        .tm_year = year - 1900, .tm_mon = v[R_MONTH],
        .tm_mday = LV_MIN(v[R_DAY] + 1, last),   /* Feb 31: the last day of February */
        .tm_hour = v[R_HOUR], .tm_min = v[R_MINUTE],
    };
    wallclock_set_local(&t);
    close_editor();
}

/* From the internet it would be set again anyway. */
static bool time_by_hand(void)
{
    return !net_configured() || !wallclock_now(NULL);
}

static void open_time(void)
{
    if (s_edit || !time_by_hand()) {
        return;
    }
    struct tm t = { .tm_year = first_year() - 1900, .tm_mday = 1, .tm_hour = 12 };
    time_t now = wallclock_now(NULL);
    if (now) {
        localtime_r(&now, &t);
    }
    open_dialog(-1);
    lv_obj_t *head = lv_label_create(s_edit);
    lv_obj_set_style_text_font(head, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(head, COL_DIM, 0);
    lv_label_set_text(head, "Set the date and time");
    lv_obj_align(head, LV_ALIGN_TOP_MID, 0, 8);

    static const struct { int x, w, count, from; const char *fmt; } r[ROLLERS] = {
        { 8, 62, 12, 0, NULL }, { 74, 46, 31, 1, "%d" }, { 124, 68, YEARS, 0, "%d" },
        { 212, 48, 24, 0, "%02d" }, { 264, 48, 60, 0, "%02d" },
    };
    const int at[ROLLERS] = { t.tm_mon, t.tm_mday - 1, LV_CLAMP(0, t.tm_year + 1900 - first_year(), YEARS - 1),
                              t.tm_hour, t.tm_min };
    for (int i = 0; i < ROLLERS; i++) {
        char text[60 * 5 + 1] = "Jan\nFeb\nMar\nApr\nMay\nJun\nJul\nAug\nSep\nOct\nNov\nDec";
        size_t n = 0;
        for (int k = 0; r[i].fmt && k < r[i].count; k++) {
            n += snprintf(text + n, sizeof text - n, k ? "\n" : "%s", "");
            n += snprintf(text + n, sizeof text - n, r[i].fmt, k + (i == R_YEAR ? first_year() : r[i].from));
        }
        lv_obj_t *o = s_roller[i] = lv_roller_create(s_edit);
        lv_obj_set_style_text_font(o, &lv_font_montserrat_20, 0);
        lv_obj_set_style_text_color(o, COL_DIM, 0);
        lv_obj_set_style_text_line_space(o, 16, 0);
        lv_obj_set_style_bg_color(o, COL_PANEL, 0);
        lv_obj_set_style_border_width(o, 0, 0);
        lv_obj_set_style_pad_hor(o, 0, 0);
        lv_obj_set_style_text_align(o, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_bg_color(o, COL_TRACK, LV_PART_SELECTED);
        lv_obj_set_style_text_color(o, COL_TEXT, LV_PART_SELECTED);
        /* The hour and minute go round. */
        lv_roller_set_options(o, text, i >= R_HOUR ? LV_ROLLER_MODE_INFINITE : LV_ROLLER_MODE_NORMAL);
        lv_roller_set_visible_row_count(o, 3);
        lv_obj_set_width(o, r[i].w);
        lv_obj_set_pos(o, r[i].x, 42);
        lv_roller_set_selected(o, (uint32_t)at[i], LV_ANIM_OFF);
    }
    lv_obj_t *colon = lv_label_create(s_edit);
    lv_obj_set_style_text_font(colon, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(colon, COL_TEXT, 0);
    lv_label_set_text(colon, ":");
    lv_obj_align_to(colon, s_roller[R_HOUR], LV_ALIGN_OUT_RIGHT_MID, 0, 0);
    lv_obj_t *no = button(s_edit, "Cancel", &lv_font_montserrat_20, COL_TRACK, on_keep);
    lv_obj_set_size(no, 148, 52);
    lv_obj_align(no, LV_ALIGN_BOTTOM_LEFT, 8, -8);
    lv_obj_t *yes = button(s_edit, "Save", &lv_font_montserrat_20, COL_RUN, on_time_save);
    lv_obj_set_size(yes, 148, 52);
    lv_obj_align(yes, LV_ALIGN_BOTTOM_RIGHT, -8, -8);
}

/* ---- History and statistics screens --------------------------------- */

#define HISTORY_ROWS 30

static lv_obj_t *s_hist;        /* whichever of the two is open */

static void close_history(void)
{
    if (s_hist) {
        lv_obj_delete_async(s_hist);
        s_hist = NULL;
    }
}

static void on_history_click(lv_event_t *e)
{
    (void)e;
    wake(AWAKE_AFTER_TOUCH_S);
    close_history();
}

static void history_cell(lv_obj_t *list, int row, int x, const char *text, lv_color_t c)
{
    lv_obj_t *l = lv_label_create(list);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(l, c, 0);
    lv_label_set_text(l, text);
    lv_obj_set_pos(l, x, 4 + row * 24);
}

/* Opens an empty overlay titled "<brush>: <what>"; a tap closes it. */
static void open_overlay(const brush_t *b, int slot, const char *what)
{
    s_hist = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_hist);
    lv_obj_set_size(s_hist, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(s_hist, COL_BG, 0);
    lv_obj_set_style_bg_opa(s_hist, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_hist, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(s_hist, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(s_hist, on_history_click, LV_EVENT_SHORT_CLICKED, NULL);

    lv_obj_t *head = lv_label_create(s_hist);
    lv_obj_set_style_text_font(head, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(head, COL_TEXT, 0);
    if (b->name[0]) {
        lv_label_set_text_fmt(head, "%s: %s", b->name, what);
    } else {
        lv_label_set_text_fmt(head, "Brush %d: %s", slot + 1, what);
    }
    lv_obj_set_pos(head, 12, 8);
    lv_obj_t *x = lv_label_create(s_hist);
    lv_obj_set_style_text_font(x, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(x, COL_DIM, 0);
    lv_label_set_text(x, LV_SYMBOL_CLOSE);
    lv_obj_align(x, LV_ALIGN_TOP_RIGHT, -12, 8);
}

/* One figure of the statistics, 3 to a row. */
static void stat_cell(int i, const char *label, const char *value)
{
    int x = 12 + (i % 3) * 102, y = 40 + (i / 3) * 46;
    lv_obj_t *v = lv_label_create(s_hist);
    lv_obj_set_style_text_font(v, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(v, COL_TEXT, 0);
    lv_label_set_text(v, value);
    lv_obj_set_pos(v, x, y);
    lv_obj_t *l = lv_label_create(s_hist);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(l, COL_DIM, 0);
    lv_label_set_text(l, label);
    lv_obj_set_pos(l, x, y + 22);
}

/* The last 30 days of one brush: figures and a bar per day. */
static void open_stats(int slot)
{
    brush_t b[BRUSH_SLOTS];
    brushes_snapshot(b);
    if (s_hist || !b[slot].assigned) {
        return;
    }
    stats_t s;
    stats_load(b[slot].addr, &s);
    open_overlay(&b[slot], slot, "30 days");

    char v[24];
    int n = s.sessions;
    snprintf(v, sizeof v, "%d of %d", s.active_days, s.days);
    stat_cell(0, "Days", v);
    snprintf(v, sizeof v, "%d", n);
    stat_cell(1, "Sessions", v);
    int per10 = s.days ? (10 * n + s.days / 2) / s.days : 0;
    snprintf(v, sizeof v, "%d.%d", per10 / 10, per10 % 10);
    stat_cell(2, "Per day", v);
    fmt_mmss(v, sizeof v, n ? (s.total_s + n / 2) / n : 0);
    stat_cell(3, "Average", v);
    snprintf(v, sizeof v, "%d%%", n ? (100 * s.full + n / 2) / n : 0);
    stat_cell(4, "2+ min", v);
    snprintf(v, sizeof v, "%ux", (unsigned)s.high_count);
    stat_cell(5, "Too hard", v);

    /* Bars: full height is 4 minutes, twice 2:00, or the best day. */
    const int base = 216, height = 74, pitch = 10;
    int top = 2 * TARGET_S;
    for (int d = 0; d < STATS_DAYS; d++) {
        top = s.day_s[d] > top ? s.day_s[d] : top;
    }
    for (int d = 0; d < STATS_DAYS; d++) {
        int h = s.day_s[d] * height / top;
        h = s.day_s[d] ? LV_MAX(h, 3) : 2;
        lv_obj_t *bar = lv_obj_create(s_hist);
        lv_obj_remove_style_all(bar);
        lv_obj_remove_flag(bar, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(bar, 2, 0);
        lv_obj_set_style_bg_color(bar, !s.day_s[d] ? COL_TRACK :
                                  s.day_s[d] >= 2 * TARGET_S ? COL_DONE : COL_RUN, 0);
        lv_obj_set_size(bar, pitch - 3, h);
        lv_obj_set_pos(bar, 11 + d * pitch, base - h);
    }
    lv_obj_t *foot = lv_label_create(s_hist);
    lv_obj_set_style_text_font(foot, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(foot, COL_DIM, 0);
    char ip[16];
    if (!wallclock_now(NULL)) {
        lv_label_set_text(foot, "Set the date to see statistics");
    } else if (net_connected(ip, sizeof ip)) {
        /* The address, not io-screen.local: that name doesn't cross routers. */
        lv_label_set_text_fmt(foot, "Also at http://%s", ip);
    } else {
        lv_label_set_text(foot, "Time per day, today on the right");
    }
    lv_obj_set_pos(foot, 12, 220);
}

/* Newest sessions of one brush; scroll for more, tap to close. */
static void open_history(int slot)
{
    static history_rec_t rec[HISTORY_ROWS];   /* too big for the LVGL stack */
    brush_t b[BRUSH_SLOTS];
    brushes_snapshot(b);
    if (s_hist || !b[slot].assigned) {
        return;
    }
    int n = history_recent(b[slot].addr, rec, HISTORY_ROWS);
    open_overlay(&b[slot], slot, "history");

    lv_obj_t *list = lv_obj_create(s_hist);
    lv_obj_remove_style_all(list);
    lv_obj_set_size(list, 320, 200);
    lv_obj_set_pos(list, 0, 40);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    lv_obj_add_flag(list, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(list, on_history_click, LV_EVENT_SHORT_CLICKED, NULL);

    for (int i = 0; i < n; i++) {
        char buf[32], when[24] = "Date unknown";
        if (rec[i].time) {
            time_t t = rec[i].time;
            struct tm tm;
            localtime_r(&t, &tm);
            strftime(when, sizeof when, rec[i].approx ? "~%a %b %d %H:%M" : "%a %b %d %H:%M", &tm);
        }
        history_cell(list, i, 12, when, COL_TEXT);
        fmt_mmss(buf, sizeof buf, rec[i].secs);
        history_cell(list, i, 168, buf, rec[i].secs >= TARGET_S ? COL_DONE : COL_DIM);
        if (rec[i].high_count) {
            snprintf(buf, sizeof buf, "Too hard %ux", rec[i].high_count);
            history_cell(list, i, 220, buf, COL_HIGH);
        }
    }
    if (!n) {
        history_cell(list, 0, 12, "No sessions yet", COL_DIM);
    }
}

/* ---- Panel touch ---------------------------------------------------- */

static bool slot_in_use(int i, int64_t now)
{
    return s_ran_us[i] && now - s_ran_us[i] < (int64_t)IN_USE_S * 1000000;
}

static bool in_use(int64_t now)
{
    for (int i = 0; i < BRUSH_SLOTS; i++) {
        if (slot_in_use(i, now)) {
            return true;
        }
    }
    return false;
}

/* The time was never set, or is only roughly right after a power loss. */
static bool time_needs_setting(void)
{
    bool approx = false;
    uint32_t now = wallclock_now(&approx);
    return time_by_hand() && (!now || approx) && !in_use(esp_timer_get_time());
}

/* While brushing: the other screen (brush or clock). A clock that is wrong:
 * set it. Otherwise: off. */
static void on_tap(lv_event_t *e)
{
    if (s_press_was_dark || lv_event_get_target_obj(e) == s_p.title || s_edit) {
        return;
    }
    if (lv_event_get_target_obj(e) == home_time_area() && time_needs_setting()) {
        open_time();
        return;
    }
    int64_t now = esp_timer_get_time();
    if (in_use(now)) {
        s_want_clock = !s_want_clock;   /* shown by the next tick */
        return;
    }
    s_awake_until_us = now;
    s_brush_until_us = 0;
    s_quiet_until_us = now + (int64_t)QUIET_AFTER_OFF_S * 1000000;
}

static void on_title_click(lv_event_t *e)
{
    (void)e;
    if (!s_press_was_dark) {
        open_editor(s_shown);
    }
}

/* Shows the brush panel for a while. */
static void show_brush(int slot)
{
    s_shown = slot;   /* drawn by the next tick */
    s_want_clock = false;
    s_brush_until_us = esp_timer_get_time() + (int64_t)AWAKE_AFTER_TOUCH_S * 1000000;
}

/* The next paired brush, starting `first` steps from the shown one; the
 * shown one if there is no other. */
static int next_brush(int first, int step)
{
    brush_t b[BRUSH_SLOTS];
    brushes_snapshot(b);
    for (int n = first; n < BRUSH_SLOTS; n++) {
        int i = (s_shown + n * step) % BRUSH_SLOTS;
        if (b[i].assigned) {
            return i;
        }
    }
    return s_shown;
}

static void on_brush_button(lv_event_t *e)
{
    (void)e;
    if (!s_press_was_dark) {
        show_brush(next_brush(0, 1));
    }
}

/* A brush's card on the plain clock screen. */
static void on_brush_card(lv_event_t *e)
{
    if (!s_press_was_dark) {
        show_brush((int)(intptr_t)lv_event_get_user_data(e));
    }
}

/* Holding it: off the clock screen. Not while brushing, which closes the question. */
static void on_brush_hold(lv_event_t *e)
{
    if (!s_press_was_dark && !in_use(esp_timer_get_time())) {
        ask_hide((int)(intptr_t)lv_event_get_user_data(e));
    }
}

/* Back on the clock screen, which then shows it. */
static void on_pin(lv_event_t *e)
{
    (void)e;
    if (s_press_was_dark || s_edit) {
        return;
    }
    brushes_set_clock(s_shown, true);
    s_brush_until_us = 0;
    s_want_clock = true;
}

static void on_nav(lv_event_t *e)
{
    if (s_press_was_dark || s_edit) {
        return;
    }
    lv_obj_t *o = lv_event_get_current_target_obj(e);
    if (o == s_p.nav[0]) {
        show_brush(next_brush(1, 1));
    } else if (o == s_p.nav[1]) {
        open_history(s_shown);
    } else if (o == s_p.nav[2]) {
        open_stats(s_shown);
    } else {
        s_brush_until_us = 0;
        s_want_clock = true;
    }
}

/* Swipe left/right: from the clock to the brush, then to the other one. */
static void on_gesture(lv_event_t *e)
{
    (void)e;
    lv_indev_t *indev = lv_indev_active();
    lv_dir_t dir = lv_indev_get_gesture_dir(indev);
    lv_indev_wait_release(indev);   /* the swipe is not also a tap or a hold */
    if (s_press_was_dark || s_edit) {
        return;
    }
    if (dir == LV_DIR_TOP || dir == LV_DIR_BOTTOM) {
        if (in_use(esp_timer_get_time())) {
            return;   /* it would close again at once */
        }
        if (dir == LV_DIR_TOP) {
            open_history(s_shown);
        } else {
            open_stats(s_shown);
        }
        return;
    }
    if (dir != LV_DIR_LEFT && dir != LV_DIR_RIGHT) {
        return;
    }
    bool clock = !lv_obj_has_flag(s_home, LV_OBJ_FLAG_HIDDEN);
    show_brush(next_brush(clock ? 0 : 1, dir == LV_DIR_LEFT ? 1 : BRUSH_SLOTS - 1));
}

static void on_time_hold(lv_event_t *e)
{
    (void)e;
    if (!s_press_was_dark && !in_use(esp_timer_get_time())) {
        open_time();
    }
}

static void on_long_press(lv_event_t *e)
{
    (void)e;
    if (!s_press_was_dark) {
        ask_forget(s_shown);
    }
    wake(AWAKE_AFTER_TOUCH_S);
}

_Static_assert(HOME_BRUSHES == BRUSH_SLOTS, "a card for every brush");
_Static_assert(BRUSH_MAP_S == TARGET_S, "ring marks assume one full turn");

/* Draws the too-hard marks over the ring, one arc per run of seconds. */
static void on_ring_draw(lv_event_t *e)
{
    lv_obj_t *arc = lv_event_get_target_obj(e);
    lv_area_t a;
    lv_obj_get_coords(arc, &a);
    lv_draw_arc_dsc_t d;
    lv_draw_arc_dsc_init(&d);
    d.color = COL_HIGH;
    d.width = RING_W;
    d.radius = lv_area_get_width(&a) / 2;
    d.center.x = a.x1 + d.radius;
    d.center.y = a.y1 + d.radius;
    for (int s = 0; s < TARGET_S; s++) {
        if (!pressure_map_get(&s_marks, s)) {
            continue;
        }
        int end = s + 1;
        while (end < TARGET_S && pressure_map_get(&s_marks, end)) {
            end++;
        }
        if (end - s == TARGET_S) {
            d.start_angle = 0;
            d.end_angle = 360;
        } else {
            d.start_angle = (270 + s * 360 / TARGET_S) % 360;
            d.end_angle = (270 + end * 360 / TARGET_S) % 360;
        }
        lv_draw_arc(lv_event_get_layer(e), &d);
        s = end;
    }
}

static void set_marks(panel_t *p, const pressure_map_t *m)
{
    static const pressure_map_t none;
    m = m ? m : &none;
    if (memcmp(&s_marks, m, sizeof(s_marks)) != 0) {
        s_marks = *m;
        lv_obj_invalidate(p->arc);
    }
}

/* Label in the column to the right of the ring. */
static lv_obj_t *side_label(lv_obj_t *parent, const lv_font_t *f, lv_color_t c, int y)
{
    lv_obj_t *l = lv_label_create(parent);
    style_label(l, f, c);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(l, 128);
    lv_obj_set_pos(l, 182, y);
    return l;
}

static void build_panel(lv_obj_t *scr)
{
    panel_t *p = &s_p;
    p->panel = lv_obj_create(scr);
    lv_obj_remove_style_all(p->panel);
    lv_obj_set_size(p->panel, PANEL_W, 236);
    lv_obj_set_pos(p->panel, 2, 2);
    lv_obj_set_style_bg_color(p->panel, COL_PANEL, 0);
    lv_obj_set_style_bg_opa(p->panel, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(p->panel, 12, 0);
    /* Outline, not border: a border would shift the children when it appears. */
    lv_obj_set_style_outline_color(p->panel, COL_HIGH, 0);
    lv_obj_set_style_outline_pad(p->panel, -4, 0);
    lv_obj_set_style_outline_width(p->panel, 0, 0);
    lv_obj_remove_flag(p->panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(p->panel, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(p->panel, on_touch, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(p->panel, on_long_press, LV_EVENT_LONG_PRESSED, NULL);
    lv_obj_add_event_cb(p->panel, on_tap, LV_EVENT_SHORT_CLICKED, NULL);

    p->title = lv_label_create(p->panel);
    style_label(p->title, &lv_font_montserrat_20, COL_DIM);
    lv_label_set_long_mode(p->title, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(p->title, LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_set_size(p->title, 150, 24);
    lv_obj_set_pos(p->title, 12, 8);
    /* Only the name opens the rename screen. Other touches on it (waking,
     * holding) pass on to the panel. */
    lv_obj_add_flag(p->title, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_set_ext_click_area(p->title, 10);
    lv_obj_add_event_cb(p->title, on_title_click, LV_EVENT_SHORT_CLICKED, NULL);

    p->clock = lv_label_create(p->panel);
    style_label(p->clock, &lv_font_montserrat_36, COL_TEXT);
    lv_label_set_text(p->clock, "");
    lv_obj_align(p->clock, LV_ALIGN_TOP_RIGHT, -12, 2);
    p->date = lv_label_create(p->panel);
    style_label(p->date, &lv_font_montserrat_24, COL_TEXT);
    lv_label_set_text(p->date, "");
    lv_obj_align(p->date, LV_ALIGN_TOP_RIGHT, -12, 42);   /* fits beside the ring */

    p->arc = lv_arc_create(p->panel);
    lv_obj_set_size(p->arc, 160, 160);
    lv_obj_set_pos(p->arc, 12, 38);
    lv_arc_set_bg_angles(p->arc, 0, 360);
    lv_arc_set_rotation(p->arc, 270);
    lv_arc_set_range(p->arc, 0, TARGET_S);
    lv_arc_set_value(p->arc, 0);
    lv_obj_remove_style(p->arc, NULL, LV_PART_KNOB);
    lv_obj_remove_flag(p->arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(p->arc, RING_W, LV_PART_MAIN);
    lv_obj_set_style_arc_width(p->arc, RING_W, LV_PART_INDICATOR);
    lv_obj_add_event_cb(p->arc, on_ring_draw, LV_EVENT_DRAW_MAIN_END, NULL);
    lv_obj_set_style_arc_color(p->arc, COL_TRACK, LV_PART_MAIN);
    lv_obj_set_style_arc_color(p->arc, COL_RUN, LV_PART_INDICATOR);

    p->time = lv_label_create(p->arc);
    style_label(p->time, &lv_font_montserrat_48, COL_TEXT);
    lv_obj_center(p->time);

    p->state = side_label(p->panel, &lv_font_montserrat_20, COL_TEXT, 80);
    p->mode = side_label(p->panel, &lv_font_montserrat_14, COL_DIM, 108);
    p->warn = side_label(p->panel, &lv_font_montserrat_20, COL_HIGH, 146);

    for (int s = 0; s < MAX_SECTORS; s++) {
        p->seg[s] = lv_obj_create(p->panel);
        lv_obj_remove_style_all(p->seg[s]);
        lv_obj_remove_flag(p->seg[s], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_bg_opa(p->seg[s], LV_OPA_COVER, 0);
        lv_obj_set_style_radius(p->seg[s], 5, 0);
        lv_obj_set_y(p->seg[s], 210);
        lv_obj_set_height(p->seg[s], 14);
    }
    static const char *const names[NAV] = { "Other", "History", "Stats", "Clock" };
    for (int i = 0; i < NAV; i++) {
        p->nav[i] = button(p->panel, names[i], &lv_font_montserrat_14, COL_TRACK, on_nav);
        lv_obj_set_ext_click_area(p->nav[i], 3);
    }
    p->pin = button(p->panel, "Pin to clock", &lv_font_montserrat_14, COL_TRACK, on_pin);
    lv_obj_set_size(p->pin, 126, 26);
    lv_obj_set_pos(p->pin, 178, 170);
    lv_obj_set_ext_click_area(p->pin, 3);
}

static void layout_segments(panel_t *p, int count, int current, int done_upto, lv_color_t active)
{
    const int gap = 8, total = 292;
    int w = (total - gap * (count - 1)) / count;
    int x0 = (PANEL_W - (w * count + gap * (count - 1))) / 2;
    for (int s = 0; s < MAX_SECTORS; s++) {
        if (s >= count) {
            lv_obj_add_flag(p->seg[s], LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_remove_flag(p->seg[s], LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_x(p->seg[s], x0 + s * (w + gap));
        lv_obj_set_width(p->seg[s], w);
        lv_color_t c = COL_TRACK;
        if (s + 1 == current) {
            c = active;
        } else if (s + 1 <= done_upto) {
            c = lv_color_mix(active, COL_TRACK, LV_OPA_50);
        }
        lv_obj_set_style_bg_color(p->seg[s], c, 0);
    }
}

static void fmt_ago(char *buf, size_t n, int64_t us)
{
    int64_t m = us / 60000000;
    if (m < 1) {
        snprintf(buf, n, "just now");
    } else if (m < 60) {
        snprintf(buf, n, "%dm ago", (int)m);
    } else if (m < 48 * 60) {
        snprintf(buf, n, "%dh ago", (int)(m / 60));
    } else {
        snprintf(buf, n, "%dd ago", (int)(m / 1440));
    }
}

/* How long ago the last session was, "" if unknown; returns whether that is
 * only roughly known. */
static bool last_session_ago(const brush_t *b, int64_t now, char *ago, size_t n)
{
    /* From before this boot, only the clock can tell. */
    bool approx = false;
    uint32_t wall = wallclock_now(&approx);
    ago[0] = '\0';
    if (b->last_session_end_us) {
        fmt_ago(ago, n, now - b->last_session_end_us);
        return false;
    }
    if (b->last_session_time && wall >= b->last_session_time) {
        fmt_ago(ago, n, (int64_t)(wall - b->last_session_time) * 1000000);
        return approx || b->last_session_approx;
    }
    return false;
}

static void render_panel(panel_t *p, int i, const brush_t *b, int64_t now)
{
    char buf[48], t[16];

    if (!b->assigned) {
        snprintf(buf, sizeof buf, "Brush %d", i + 1);
        lv_label_set_text(p->title, buf);
        set_marks(p, NULL);
        lv_label_set_text(p->time, "--:--");
        lv_label_set_text(p->state, "Not paired");
        lv_label_set_text(p->mode, "Start brushing");
        lv_label_set_text(p->warn, "to pair");
        lv_obj_set_style_text_color(p->warn, COL_DIM, 0);
        lv_obj_set_style_text_font(p->warn, &lv_font_montserrat_14, 0);
        lv_arc_set_value(p->arc, 0);
        lv_obj_set_style_outline_width(p->panel, 0, 0);
        layout_segments(p, 4, 0, 0, COL_RUN);
        return;
    }
    lv_obj_set_style_text_font(p->warn, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(p->warn, COL_HIGH, 0);

    const oralb_adv_t *a = &b->adv;
    /* Built-in Montserrat is ASCII-only: no fancy separators. The address
     * suffix is only shown until the brush is named, to tell them apart. */
    const char *model = b->has_model ? oralb_model_str(b->model_id) : "?";
    if (b->name[0]) {
        snprintf(buf, sizeof buf, "%s | %s", b->name, model);
    } else {
        snprintf(buf, sizeof buf, "Brush %d | %s | %02X%02X", i + 1, model, b->addr[1], b->addr[0]);
    }
    lv_label_set_text(p->title, buf);

    bool stale = !b->heard || now - b->last_heard_us >= BRUSH_SILENT_S * 1000000LL;
    bool high = brush_high(b, now);
    int count = oralb_sector_count(a);
    if (count > MAX_SECTORS) {
        count = MAX_SECTORS;
    }

    if (b->running && !stale) {
        unsigned secs = brush_shown_s(b, now);
        fmt_mmss(t, sizeof t, secs);
        lv_label_set_text(p->time, t);
        lv_label_set_text(p->state, high ? "Ease off" : "Brushing");
        lv_arc_set_value(p->arc, secs > TARGET_S ? TARGET_S : secs);
        /* The ring keeps its colour so the red marks stand out. */
        lv_color_t ring = secs >= TARGET_S ? COL_DONE : COL_RUN;
        lv_color_t c = high ? COL_HIGH : ring;
        lv_obj_set_style_arc_color(p->arc, ring, LV_PART_INDICATOR);
        set_marks(p, &b->high_map);
        int sector = oralb_sector(a);
        layout_segments(p, count, sector, sector - 1, c);
        lv_label_set_text(p->mode, oralb_mode_str(a->is_io, a->mode));
        if (high) {
            snprintf(buf, sizeof buf, "Too hard!\n%ux", b->high_pressure_count);
        } else if (b->high_pressure_count) {
            snprintf(buf, sizeof buf, "Too hard\n%ux", b->high_pressure_count);
        } else {
            buf[0] = '\0';
        }
        lv_label_set_text(p->warn, buf);
        lv_obj_set_style_outline_width(p->panel, high ? 3 : 0, 0);
        return;
    }

    lv_obj_set_style_outline_width(p->panel, 0, 0);
    if (b->has_last_session) {
        unsigned secs = b->last_session_s;
        set_marks(p, &b->last_high_map);
        fmt_mmss(t, sizeof t, secs);
        lv_label_set_text(p->time, t);
        lv_arc_set_value(p->arc, secs > TARGET_S ? TARGET_S : secs);
        lv_obj_set_style_arc_color(p->arc, secs >= TARGET_S ? COL_DONE : COL_DIM, LV_PART_INDICATOR);
        layout_segments(p, count, 0, secs >= TARGET_S ? count : 0, COL_DONE);
        char ago[16];
        bool approx = last_session_ago(b, now, ago, sizeof ago);
        snprintf(buf, sizeof buf, "Last session %s%s", approx && ago[0] ? "~" : "", ago);
        lv_label_set_text(p->mode, buf);
        if (b->last_high_pressure_count) {
            snprintf(buf, sizeof buf, "Too hard %ux", b->last_high_pressure_count);
            lv_label_set_text(p->warn, buf);
            lv_obj_set_style_text_font(p->warn, &lv_font_montserrat_14, 0);
        } else {
            lv_label_set_text(p->warn, secs >= TARGET_S ? "Well done" : "");
            lv_obj_set_style_text_color(p->warn, COL_DONE, 0);
        }
    } else {
        set_marks(p, NULL);
        lv_label_set_text(p->time, "0:00");
        lv_arc_set_value(p->arc, 0);
        layout_segments(p, count, 0, 0, COL_RUN);
        lv_label_set_text(p->mode, "");
        lv_label_set_text(p->warn, "");
    }
    lv_label_set_text(p->state, stale ? (b->heard ? "Asleep" : "Waiting") : oralb_state_str(a->state));
}

static void set_backlight(bool on)
{
    static int shown = -1;
    int level = backlight_level(on);   /* may light it for a preview */
    s_backlight_on = level > 0;
    if (level != shown) {
        shown = level;
        bsp_display_brightness_set(level);
        ESP_LOGI(TAG, "backlight %d%%", level);
    }
}

/* While a brush is idle its quadrants say nothing: buttons take their place.
 * Only those that lead somewhere are shown. */
static void layout_nav(panel_t *p, const brush_t *b, bool brushing)
{
    int paired = 0;
    for (int i = 0; i < BRUSH_SLOTS; i++) {
        paired += b[i].assigned;
    }
    bool here = b[s_shown].assigned;
    lv_obj_set_flag(p->pin, LV_OBJ_FLAG_HIDDEN, brushing || !here || !b[s_shown].clock_hidden);
    const bool show[NAV] = { paired > (here ? 1 : 0), here, here, true };
    int n = 0, k = 0;
    for (int i = 0; i < NAV; i++) {
        n += show[i];
    }
    int w = n > 1 ? (292 - 8 * (n - 1)) / n : 120;
    for (int i = 0; i < NAV; i++) {
        lv_obj_set_flag(p->nav[i], LV_OBJ_FLAG_HIDDEN, brushing || !show[i]);
        if (show[i]) {
            lv_obj_set_size(p->nav[i], w, 32);
            lv_obj_set_pos(p->nav[i], (n > 1 ? 12 : (PANEL_W - w) / 2) + k++ * (w + 8), 201);
        }
    }
    for (int s = 0; s < MAX_SECTORS && !brushing; s++) {
        lv_obj_add_flag(p->seg[s], LV_OBJ_FLAG_HIDDEN);
    }
}

static void set_text(lv_obj_t *l, const char *t)
{
    if (strcmp(t, lv_label_get_text(l)) != 0) {
        lv_label_set_text(l, t);
    }
}

static void render_clock(void)
{
    char time_s[16] = "", date_s[24] = "";
    bool approx;
    time_t t = wallclock_now(&approx);
    if (t) {
        struct tm tm;
        localtime_r(&t, &tm);
        strftime(time_s, sizeof time_s, "%H:%M", &tm);
        char wd[8], mon[8];
        strftime(wd, sizeof wd, "%a", &tm);
        strftime(mon, sizeof mon, "%b", &tm);
        snprintf(date_s, sizeof date_s, "%s%s %s %d", approx ? "~" : "", wd, mon, tm.tm_mday);
    }
    set_text(s_p.clock, time_s);
    set_text(s_p.date, date_s);
}

/* Picked up or in use: not on the charger, not asleep. */
static bool brush_awake(const brush_t *b, int64_t now)
{
    if (!b->assigned || !b->heard || now - b->last_heard_us >= BRUSH_SILENT_S * 1000000LL) {
        return false;
    }
    switch (b->adv.state) {
    case ORALB_STATE_UNKNOWN:
    case ORALB_STATE_CHARGING:
    case ORALB_STATE_OFF:
    case ORALB_STATE_SLEEPING:
    case ORALB_STATE_TRANSPORT:
        return false;
    default:
        return true;
    }
}

/* The brush panel while a brush is in use, just after, or after a tap on the
 * clock screen; the clock screen otherwise. A sound lights the screen. */
static void choose_screen(const brush_t *b, int64_t now)
{
    static bool was_awake[BRUSH_SLOTS];
    static int64_t sound_seen_us;
    bool any = false, picked_up = false;
    for (int i = 0; i < BRUSH_SLOTS; i++) {
        bool awake = brush_awake(&b[i], now);
        if (awake && !was_awake[i]) {
            picked_up |= !in_use(now);
            wake(AWAKE_AFTER_TOUCH_S);
            if (!(b[s_shown].running && brush_awake(&b[s_shown], now))) {
                s_shown = i;
            }
        }
        was_awake[i] = awake;
        any |= awake;
    }
    int64_t heard = sound_last_us();
    if (heard != sound_seen_us) {
        sound_seen_us = heard;
        if (now >= s_quiet_until_us) {
            wake(AWAKE_AFTER_SOUND_S);
        }
    }
    /* The clock stays chosen until brushing starts or ends (then the result
     * is shown), a brush is picked up, or nothing else would be shown anyway. */
    static bool was_in_use;
    bool use = in_use(now);
    if (use != was_in_use || picked_up || (!use && !any && now >= s_brush_until_us)) {
        s_want_clock = false;
    }
    was_in_use = use;
    bool brush = (any || now < s_brush_until_us || (s_edit && s_edit_slot >= 0)) && !s_want_clock;
    if (brush == lv_obj_has_flag(s_home, LV_OBJ_FLAG_HIDDEN)) {
        return;
    }
    ESP_LOGI(TAG, "%s screen", brush ? "brush" : "clock");
    if (brush) {
        lv_obj_add_flag(s_home, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_remove_flag(s_home, LV_OBJ_FLAG_HIDDEN);
    }
}

/* What the clock screen shows of a brush. */
static void set_home_brush(int i, const brush_t *b, int64_t now)
{
    home_brush_t h = { .paired = b->assigned, .hidden = b->clock_hidden,
                       .secs = b->has_last_session ? b->last_session_s : -1, .brushing = -1 };
    h.full = h.secs >= TARGET_S;
    if (b->name[0]) {
        snprintf(h.name, sizeof h.name, "%s", b->name);
    } else {
        snprintf(h.name, sizeof h.name, "Brush %d", i + 1);
    }
    char ago[16];
    bool approx = last_session_ago(b, now, ago, sizeof ago);
    snprintf(h.when, sizeof h.when, "%s%s", approx && ago[0] ? "~" : "", ago);
    if (b->assigned && slot_in_use(i, now)) {
        /* Same colours as the ring: blue, green from 2:00, red when too hard. */
        h.brushing = (int)brush_shown_s(b, now);
        h.color = brush_high(b, now) ? COL_HIGH : h.brushing >= TARGET_S ? COL_DONE : COL_RUN;
    }
    home_set_brush(i, &h);
}

static volatile uint32_t s_beats;

uint32_t ui_beats(void)
{
    return s_beats;
}

static void tick(lv_timer_t *t)
{
    (void)t;
    s_beats = s_beats + 1;
    brush_t b[BRUSH_SLOTS];
    brushes_snapshot(b);
    int64_t now = esp_timer_get_time();
    bool live_slot[BRUSH_SLOTS], high = false;
    for (int i = 0; i < BRUSH_SLOTS; i++) {
        bool live = brush_live(&b[i], now);
        if (live) {
            wake(AWAKE_AFTER_BRUSH_S);
            close_history();
            if (s_hide_slot >= 0) {
                close_editor();   /* brushing matters more than the question */
            }
            s_brush_until_us = now + (int64_t)AWAKE_AFTER_BRUSH_S * 1000000;
            s_ran_us[i] = now;
        }
        live_slot[i] = live;
        high |= brush_high(&b[i], now);
    }
    if (!live_slot[s_shown]) {
        for (int i = 0; i < BRUSH_SLOTS; i++) {
            if (live_slot[i]) {
                s_shown = i;
                break;
            }
        }
    }
    choose_screen(b, now);
    if (lv_obj_has_flag(s_home, LV_OBJ_FLAG_HIDDEN)) {
        render_panel(&s_p, s_shown, &b[s_shown], now);
        layout_nav(&s_p, b, live_slot[s_shown]);
        render_clock();
    } else {
        for (int i = 0; i < BRUSH_SLOTS; i++) {
            set_home_brush(i, &b[i], now);
        }
        home_update();
    }
    lv_obj_set_flag(s_alert, LV_OBJ_FLAG_HIDDEN, !high || lv_obj_has_flag(s_home, LV_OBJ_FLAG_HIDDEN));
    if (s_edit) {
        if (lv_display_get_inactive_time(NULL) > 60000) {
            close_editor();          /* abandoned: cancel without saving */
        } else {
            wake(AWAKE_AFTER_TOUCH_S);   /* don't go dark mid-typing */
        }
    }
    if (s_hist && now >= s_awake_until_us) {
        close_history();
    }
    set_backlight(now < s_awake_until_us);
}

void ui_start(void)
{
    bsp_display_cfg_t cfg = {
        .lvgl_port_cfg = ESP_LVGL_PORT_INIT_CONFIG(),
        .buffer_size = BSP_LCD_H_RES * CONFIG_BSP_LCD_DRAW_BUF_HEIGHT,
        .double_buffer = true,
        .flags = { .buff_dma = true, .buff_spiram = false },
    };
    lv_display_t *disp = bsp_display_start_with_config(&cfg);
    ESP_ERROR_CHECK(disp ? ESP_OK : ESP_FAIL);
    s_backlight_on = false;
    wake(AWAKE_AFTER_TOUCH_S);

    bsp_display_lock(0);
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, COL_BG, 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(scr, on_touch, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(scr, on_gesture, LV_EVENT_GESTURE, NULL);   /* bubbles up */
    build_panel(scr);
    s_home = home_create(scr);
    lv_obj_add_event_cb(s_home, on_tap, LV_EVENT_SHORT_CLICKED, NULL);
    lv_obj_t *bb = home_brush_button();
    lv_obj_add_event_cb(bb, on_touch, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(bb, on_brush_button, LV_EVENT_SHORT_CLICKED, NULL);
    lv_obj_add_event_cb(home_time_area(), on_time_hold, LV_EVENT_LONG_PRESSED, NULL);
    for (int i = 0; i < BRUSH_SLOTS; i++) {
        lv_obj_add_event_cb(home_brush_card(i), on_touch, LV_EVENT_PRESSED, NULL);
        lv_obj_add_event_cb(home_brush_card(i), on_brush_card, LV_EVENT_SHORT_CLICKED, (void *)(intptr_t)i);
        lv_obj_add_event_cb(home_brush_card(i), on_brush_hold, LV_EVENT_LONG_PRESSED, (void *)(intptr_t)i);
    }
    s_alert = lv_obj_create(scr);
    lv_obj_remove_style_all(s_alert);
    lv_obj_set_size(s_alert, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_border_color(s_alert, COL_HIGH, 0);
    lv_obj_set_style_border_width(s_alert, 4, 0);
    lv_obj_remove_flag(s_alert, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(s_alert, LV_OBJ_FLAG_HIDDEN);
    home_update();
    /* Until a brush starts, show the first paired one. */
    brush_t b[BRUSH_SLOTS];
    brushes_snapshot(b);
    for (int i = 0; i < BRUSH_SLOTS; i++) {
        if (b[i].assigned) {
            s_shown = i;
            break;
        }
    }
    lv_timer_create(tick, 100, NULL);
    tick(NULL);
    bsp_display_unlock();
}
