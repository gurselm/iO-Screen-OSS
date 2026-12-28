#include "home.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "net.h"
#include "wallclock.h"
#include "weather.h"

#define COL_BG lv_color_hex(0x0B0F14)
#define COL_CARD lv_color_hex(0x151B23)
#define COL_TEXT lv_color_hex(0xE8EEF5)
#define COL_DIM lv_color_hex(0x7D8A99)
#define COL_SUN lv_color_hex(0xFFC531)
#define COL_MOON lv_color_hex(0xE8E2C8)
#define COL_CLOUD lv_color_hex(0xC9D3DD)
#define COL_STORM lv_color_hex(0x8A96A3)
#define COL_RAIN lv_color_hex(0x3FA9F5)
#define COL_TRACK lv_color_hex(0x26303C)
#define COL_GOOD lv_color_hex(0x3DDC84)
#define COL_SNOW lv_color_hex(0xFFFFFF)
#define DEG "\xC2\xB0"
#define CARDS 3
#define BAR_Y 198           /* the brushes, under the forecast */
#define BAR_H 36
#define GAUGE 112           /* box of the temperature gauge */
#define GAUGE_X 200
#define GAUGE_START 135     /* degrees, clockwise from the right */
#define GAUGE_SWEEP 270

LV_FONT_DECLARE(font_clock)

static lv_obj_t *s_root, *s_time, *s_date, *s_now_icon, *s_now_temp, *s_rain, *s_city, *s_hint, *s_brush_btn;
static lv_obj_t *s_bcard[HOME_BRUSHES], *s_bname[HOME_BRUSHES], *s_bsecs[HOME_BRUSHES], *s_bwhen[HOME_BRUSHES], *s_bicon[HOME_BRUSHES];
static lv_obj_t *s_time_area;
static bool s_plain;
static home_brush_t s_brush[HOME_BRUSHES];
static lv_obj_t *s_gauge, *s_low, *s_high;
static struct { float low, high, now; bool fahrenheit; int rain; } s_range;   /* rain: %, -1 = unknown */
static lv_obj_t *s_card[CARDS], *s_card_day[CARDS], *s_card_icon[CARDS], *s_card_temp[CARDS];
static uint32_t s_shown_gen = UINT32_MAX;

/* ---- Weather icons, drawn so they scale and need no image files ----- */

static void circle(lv_layer_t *l, int cx, int cy, int r, lv_color_t c)
{
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = c;
    d.radius = LV_RADIUS_CIRCLE;
    lv_area_t a = { cx - r, cy - r, cx + r, cy + r };
    lv_draw_rect(l, &d, &a);
}

static void line(lv_layer_t *l, int x1, int y1, int x2, int y2, int w, lv_color_t c)
{
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.color = c;
    d.width = w;
    d.round_start = d.round_end = 1;
    d.p1.x = x1;
    d.p1.y = y1;
    d.p2.x = x2;
    d.p2.y = y2;
    lv_draw_line(l, &d);
}

static void sun(lv_layer_t *l, int cx, int cy, int r)
{
    circle(l, cx, cy, r, COL_SUN);
    int w = r / 4 > 2 ? r / 4 : 2;
    for (int deg = 0; deg < 360; deg += 45) {
        int s = lv_trigo_sin(deg), c = lv_trigo_cos(deg);
        line(l, cx + c * r * 14 / 10 / LV_TRIGO_SIN_MAX, cy + s * r * 14 / 10 / LV_TRIGO_SIN_MAX,
             cx + c * r * 18 / 10 / LV_TRIGO_SIN_MAX, cy + s * r * 18 / 10 / LV_TRIGO_SIN_MAX, w, COL_SUN);
    }
}

static void moon(lv_layer_t *l, int cx, int cy, int r, lv_color_t bg)
{
    circle(l, cx, cy, r, COL_MOON);
    circle(l, cx + r / 2, cy - r * 35 / 100, r * 85 / 100, bg);
}

/* Cloud in the box x..x+w, height 0.6 w from y. */
static void cloud(lv_layer_t *l, int x, int y, int w, lv_color_t c, lv_color_t bg)
{
    int h = w * 6 / 10;
    /* Outline in the background colour so it stands out from a sun behind it. */
    for (int pass = 0; pass < 2; pass++) {
        int g = pass ? 0 : (w / 24 > 1 ? w / 24 : 1);
        lv_color_t col = pass ? c : bg;
        lv_draw_rect_dsc_t d;
        lv_draw_rect_dsc_init(&d);
        d.bg_color = col;
        d.radius = h / 4 + g;
        lv_area_t a = { x - g, y + h * 45 / 100 - g, x + w + g, y + h + g };
        lv_draw_rect(l, &d, &a);
        circle(l, x + w * 30 / 100, y + h * 55 / 100, w * 22 / 100 + g, col);
        circle(l, x + w * 60 / 100, y + h * 42 / 100, w * 30 / 100 + g, col);
    }
}

static void on_icon_draw(lv_event_t *e)
{
    lv_obj_t *o = lv_event_get_target_obj(e);
    int v = (int)(intptr_t)lv_obj_get_user_data(o);
    if (v < 0) {
        return;
    }
    lv_layer_t *l = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    lv_color_t bg = lv_obj_get_style_bg_color(lv_obj_get_parent(o), 0);
    int s = lv_area_get_width(&a), x = a.x1, y = a.y1;
    bool day = v & 1;
#define P(f) ((int)(s * (f)))
    switch ((wx_kind_t)(v >> 1)) {
    case WX_CLEAR:
        if (day) {
            sun(l, x + P(.5), y + P(.5), P(.24));
        } else {
            moon(l, x + P(.48), y + P(.52), P(.32), bg);
        }
        break;
    case WX_PARTLY:
        if (day) {
            sun(l, x + P(.36), y + P(.34), P(.19));
        } else {
            moon(l, x + P(.36), y + P(.34), P(.24), bg);
        }
        cloud(l, x + P(.2), y + P(.4), P(.76), COL_CLOUD, bg);
        break;
    case WX_CLOUDY:
        cloud(l, x + P(.06), y + P(.22), P(.88), COL_CLOUD, bg);
        break;
    case WX_FOG:
        for (int i = 0; i < 3; i++) {
            line(l, x + P(.14) + (i == 1 ? P(.08) : 0), y + P(.36) + i * P(.16), x + P(.86),
                 y + P(.36) + i * P(.16), P(.08), COL_STORM);
        }
        break;
    case WX_RAIN:
    case WX_SNOW:
        cloud(l, x + P(.08), y + P(.06), P(.84), COL_CLOUD, bg);
        for (int i = 0; i < 3; i++) {
            if ((v >> 1) == WX_RAIN) {
                line(l, x + P(.32) + i * P(.18), y + P(.68), x + P(.26) + i * P(.18), y + P(.9),
                     P(.07) > 2 ? P(.07) : 2, COL_RAIN);
            } else {
                circle(l, x + P(.3) + i * P(.2), y + P(.8) + (i == 1 ? P(.06) : 0), P(.055), COL_SNOW);
            }
        }
        break;
    case WX_STORM:
        cloud(l, x + P(.08), y + P(.06), P(.84), COL_STORM, bg);
        line(l, x + P(.56), y + P(.6), x + P(.42), y + P(.78), P(.07), COL_SUN);
        line(l, x + P(.42), y + P(.78), x + P(.57), y + P(.78), P(.07), COL_SUN);
        line(l, x + P(.57), y + P(.78), x + P(.45), y + P(.97), P(.07), COL_SUN);
        break;
    }
#undef P
}

static lv_obj_t *icon(lv_obj_t *parent, int size)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, size, size);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_user_data(o, (void *)(intptr_t)-1);
    lv_obj_add_event_cb(o, on_icon_draw, LV_EVENT_DRAW_MAIN, NULL);
    return o;
}

static void set_icon(lv_obj_t *o, int code, bool day)
{
    intptr_t v = code < 0 ? -1 : (intptr_t)(weather_kind(code) << 1 | (day ? 1 : 0));
    if ((intptr_t)lv_obj_get_user_data(o) != v) {
        lv_obj_set_user_data(o, (void *)v);
        lv_obj_invalidate(o);
    }
}

/* ---- Today's range as an arc, like the watch and phone widgets ------- */

/* Colour of a temperature: the same everywhere, so a cold day is blue all
 * along the arc and a hot one is yellow to red. */
static lv_color_t temp_color(float t, bool fahrenheit)
{
    static const struct { float c; uint32_t rgb; } stop[] = {
        { -10, 0x6F7BFF }, { 0, 0x3FA9F5 }, { 10, 0x35CDBB }, { 17, 0x3DDC84 },
        { 23, 0xFFD23F }, { 29, 0xFF9A3C }, { 36, 0xFF4D4F },
    };
    const int n = sizeof stop / sizeof stop[0];
    float c = fahrenheit ? (t - 32) / 1.8f : t;
    if (c <= stop[0].c) {
        return lv_color_hex(stop[0].rgb);
    }
    for (int i = 1; i < n; i++) {
        if (c < stop[i].c) {
            float f = (c - stop[i - 1].c) / (stop[i].c - stop[i - 1].c);
            return lv_color_mix(lv_color_hex(stop[i].rgb), lv_color_hex(stop[i - 1].rgb), (uint8_t)(f * 255));
        }
    }
    return lv_color_hex(stop[n - 1].rgb);
}

static void arc_piece(lv_layer_t *l, int cx, int cy, int r, int w, int from, int to, lv_color_t c, bool round)
{
    lv_draw_arc_dsc_t d;
    lv_draw_arc_dsc_init(&d);
    d.color = c;
    d.width = w;
    d.rounded = round;
    d.center.x = cx;
    d.center.y = cy;
    d.radius = r;
    d.start_angle = from;
    d.end_angle = to;
    lv_draw_arc(l, &d);
}

/* Outside the day's temperatures, inside the chance of rain (full = 100%). */
static void on_gauge_draw(lv_event_t *e)
{
    const int w = 9, mid = GAUGE / 2 - 8, step = 6, rain_r = mid - 7, rain_w = 5;   /* mid: radius of the arc's middle */
    lv_layer_t *l = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target_obj(e), &a);
    int cx = a.x1 + GAUGE / 2, cy = a.y1 + GAUGE / 2;
    float span = s_range.high - s_range.low;
#define AT(deg, r, trigo) ((int)lroundf((float)(r) * trigo(deg) / LV_TRIGO_SIN_MAX))
    circle(l, cx + AT(GAUGE_START, mid, lv_trigo_cos), cy + AT(GAUGE_START, mid, lv_trigo_sin), w / 2,
           temp_color(s_range.low, s_range.fahrenheit));
    int end = GAUGE_START + GAUGE_SWEEP - 360;
    circle(l, cx + AT(end, mid, lv_trigo_cos), cy + AT(end, mid, lv_trigo_sin), w / 2,
           temp_color(s_range.high, s_range.fahrenheit));
    for (int d = 0; d < GAUGE_SWEEP; d += step) {
        /* One degree under the next piece, so no gap shows between them. */
        arc_piece(l, cx, cy, mid + w / 2 + 1, w, GAUGE_START + d, GAUGE_START + d + step + (d + step < GAUGE_SWEEP),
                  temp_color(s_range.low + span * (d + step / 2) / GAUGE_SWEEP, s_range.fahrenheit), false);
    }
    if (s_range.rain >= 0) {
        arc_piece(l, cx, cy, rain_r, rain_w, GAUGE_START, GAUGE_START + GAUGE_SWEEP, COL_TRACK, true);
    }
    if (s_range.rain > 0) {
        arc_piece(l, cx, cy, rain_r, rain_w, GAUGE_START, GAUGE_START + GAUGE_SWEEP * s_range.rain / 100, COL_RAIN, true);
    }
    float f = span > 0 ? (s_range.now - s_range.low) / span : 0.5f;
    int at = (GAUGE_START + (int)lroundf(f * GAUGE_SWEEP)) % 360;
    int x = cx + AT(at, mid, lv_trigo_cos), y = cy + AT(at, mid, lv_trigo_sin);
    circle(l, x, y, 8, COL_BG);
    circle(l, x, y, 6, COL_SNOW);
#undef AT
}

/* A small toothbrush, 18 x 24. */
static void on_brush_draw(lv_event_t *e)
{
    lv_layer_t *l = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target_obj(e), &a);
    int x = a.x1, y = a.y1;
    line(l, x + 5, y + 3, x + 5, y + 21, 4, COL_CLOUD);          /* handle and head */
    for (int i = 0; i < 3; i++) {
        line(l, x + 9, y + 3 + i * 3, x + 14, y + 3 + i * 3, 1, COL_RAIN);   /* bristles */
    }
}

static lv_obj_t *brush_icon(lv_obj_t *parent)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, 18, 24);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(o, on_brush_draw, LV_EVENT_DRAW_MAIN, NULL);
    return o;
}

lv_obj_t *home_brush_button(void)
{
    return s_brush_btn;
}

/* ---- Layout ---------------------------------------------------------- */

static lv_obj_t *label(lv_obj_t *parent, const lv_font_t *f, lv_color_t c)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, c, 0);
    lv_label_set_text(l, "");
    return l;
}

lv_obj_t *home_create(lv_obj_t *parent)
{
    s_root = lv_obj_create(parent);
    lv_obj_remove_style_all(s_root);
    lv_obj_set_size(s_root, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(s_root, COL_BG, 0);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_EVENT_BUBBLE);

    s_time_area = lv_obj_create(s_root);
    lv_obj_remove_style_all(s_time_area);
    lv_obj_set_size(s_time_area, 320, 130);
    lv_obj_remove_flag(s_time_area, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_time_area, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_EVENT_BUBBLE | LV_OBJ_FLAG_HIDDEN);

    s_time = label(s_root, &lv_font_montserrat_48, COL_TEXT);
    lv_obj_set_pos(s_time, 14, 4);
    s_date = label(s_root, &lv_font_montserrat_20, COL_DIM);
    lv_obj_set_pos(s_date, 16, 56);   /* two lines: weekday, day */

    s_now_icon = icon(s_root, 46);
    lv_obj_set_pos(s_now_icon, 152, 27);
    s_rain = label(s_root, &lv_font_montserrat_14, COL_RAIN);
    lv_obj_align(s_rain, LV_ALIGN_TOP_RIGHT, -(320 - GAUGE_X + 6), 105);
    s_city = label(s_root, &lv_font_montserrat_14, COL_DIM);
    lv_label_set_long_mode(s_city, LV_LABEL_LONG_DOT);
    lv_obj_set_size(s_city, 102, 18);   /* leaves room for "Rain 100%" */
    lv_obj_set_pos(s_city, 16, 105);

    s_brush_btn = lv_obj_create(s_root);
    lv_obj_remove_style_all(s_brush_btn);
    lv_obj_set_size(s_brush_btn, 300, BAR_H);
    lv_obj_set_pos(s_brush_btn, 10, BAR_Y);
    lv_obj_set_style_bg_color(s_brush_btn, COL_CARD, 0);
    lv_obj_set_style_bg_opa(s_brush_btn, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_brush_btn, 12, 0);
    lv_obj_remove_flag(s_brush_btn, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_align(brush_icon(s_brush_btn), LV_ALIGN_CENTER, -52, 0);
    lv_obj_t *all = label(s_brush_btn, &lv_font_montserrat_20, COL_DIM);
    lv_label_set_text(all, "Brushes");
    lv_obj_align(all, LV_ALIGN_CENTER, 6, 0);

    s_gauge = lv_obj_create(s_root);
    lv_obj_remove_style_all(s_gauge);
    lv_obj_set_size(s_gauge, GAUGE, GAUGE);
    lv_obj_set_pos(s_gauge, GAUGE_X, 0);
    lv_obj_remove_flag(s_gauge, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_gauge, on_gauge_draw, LV_EVENT_DRAW_MAIN, NULL);
    const int cx = GAUGE_X + GAUGE / 2 - 160;   /* from the middle of the screen */
    s_now_temp = label(s_root, &lv_font_montserrat_36, COL_TEXT);
    lv_obj_align(s_now_temp, LV_ALIGN_TOP_MID, cx, GAUGE / 2 - 20);
    s_low = label(s_root, &lv_font_montserrat_20, COL_TEXT);
    lv_obj_align(s_low, LV_ALIGN_TOP_MID, cx - 28, 101);
    s_high = label(s_root, &lv_font_montserrat_20, COL_TEXT);
    lv_obj_align(s_high, LV_ALIGN_TOP_MID, cx + 28, 101);

    int w = (320 - 2 * 10 - (CARDS - 1) * 8) / CARDS;
    for (int i = 0; i < CARDS; i++) {
        lv_obj_t *c = s_card[i] = lv_obj_create(s_root);
        lv_obj_remove_style_all(c);
        lv_obj_set_size(c, w, 66);
        lv_obj_set_pos(c, 10 + i * (w + 8), 126);
        lv_obj_set_style_bg_color(c, COL_CARD, 0);
        lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(c, 12, 0);
        lv_obj_remove_flag(c, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        s_card_day[i] = label(c, &lv_font_montserrat_20, COL_DIM);
        lv_obj_set_pos(s_card_day[i], 7, 7);
        s_card_icon[i] = icon(c, 32);
        lv_obj_set_pos(s_card_icon[i], w - 36, 3);
        s_card_temp[i] = label(c, &lv_font_montserrat_20, COL_TEXT);
        lv_obj_align(s_card_temp[i], LV_ALIGN_TOP_MID, 0, 39);
    }
    for (int i = 0; i < HOME_BRUSHES; i++) {
        lv_obj_t *c = s_bcard[i] = lv_obj_create(s_root);
        lv_obj_remove_style_all(c);
        lv_obj_set_style_bg_color(c, COL_CARD, 0);
        lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(c, 12, 0);
        lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(c, LV_OBJ_FLAG_HIDDEN);
        s_bname[i] = label(c, &lv_font_montserrat_20, COL_DIM);
        lv_label_set_long_mode(s_bname[i], LV_LABEL_LONG_DOT);
        s_bsecs[i] = label(c, &lv_font_montserrat_36, COL_TEXT);
        lv_obj_align(s_bsecs[i], LV_ALIGN_TOP_MID, 0, 31);
        s_bwhen[i] = label(c, &lv_font_montserrat_14, COL_DIM);
        s_bicon[i] = brush_icon(c);
        lv_obj_set_pos(s_bicon[i], 8, (BAR_H - 24) / 2);
    }
    s_hint = label(s_root, &lv_font_montserrat_14, COL_DIM);
    lv_label_set_long_mode(s_hint, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(s_hint, 288);
    lv_obj_set_style_text_align(s_hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_hint, LV_ALIGN_BOTTOM_MID, 0, -62);
    return s_root;
}

static void set_text(lv_obj_t *l, const char *t)
{
    if (strcmp(lv_label_get_text(l), t) != 0) {
        lv_label_set_text(l, t);
    }
}

bool home_plain(void)
{
    return s_plain;
}

lv_obj_t *home_time_area(void)
{
    return s_time_area;
}

lv_obj_t *home_brush_card(int i)
{
    return s_bcard[i];
}

void home_set_brush(int i, const home_brush_t *b)
{
    s_brush[i] = *b;
}

/* On the plain clock: name, brushing time and how long ago, one below the other. */
static void draw_card(int i, int w)
{
    const home_brush_t *b = &s_brush[i];
    bool on = b->brushing >= 0;
    int secs = on ? b->brushing : b->secs;
    char t[16] = "-:--";
    if (secs >= 0) {
        snprintf(t, sizeof t, "%d:%02d", secs / 60, secs % 60);
    }
    lv_obj_add_flag(s_bicon[i], LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_size(s_bname[i], w - 16, 24);
    lv_obj_align(s_bname[i], LV_ALIGN_TOP_MID, 0, 5);
    lv_obj_set_style_text_align(s_bname[i], LV_TEXT_ALIGN_CENTER, 0);
    set_text(s_bname[i], b->name);
    set_text(s_bsecs[i], t);
    lv_obj_set_style_text_font(s_bwhen[i], &lv_font_montserrat_14, 0);
    set_text(s_bwhen[i], on ? "Brushing" : secs < 0 ? "No sessions yet" : b->when[0] ? b->when : "Last session");
    lv_obj_align(s_bwhen[i], LV_ALIGN_TOP_MID, 0, 74);
    lv_obj_set_style_text_color(s_bsecs[i], on ? COL_BG : secs >= 0 && b->full ? COL_GOOD : COL_TEXT, 0);
    lv_obj_set_style_text_color(s_bwhen[i], on ? COL_BG : COL_DIM, 0);
}

/* Under the weather: "Alex 5h", or the time while brushing, on one line. */
static void draw_bar(int i, int w)
{
    const home_brush_t *b = &s_brush[i];
    bool on = b->brushing >= 0;
    char t[20];
    if (on) {
        snprintf(t, sizeof t, "%d:%02d", b->brushing / 60, b->brushing % 60);
    } else if (strstr(b->when, "just now")) {
        strcpy(t, b->when[0] == '~' ? "~now" : "now");
    } else {
        snprintf(t, sizeof t, "%s", b->when[0] ? b->when : "-");
        char *ago = strstr(t, " ago");
        if (ago) {
            *ago = '\0';
        }
    }
    lv_point_t size, name;
    lv_text_get_size(&size, t, &lv_font_montserrat_20, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    lv_text_get_size(&name, b->name, &lv_font_montserrat_20, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    /* The name matters more than the icon; the colour in use says enough. */
    bool icon = !on && 28 + name.x + 8 + size.x + 10 < w;
    int x = icon ? 28 : 10;
    lv_obj_set_flag(s_bicon[i], LV_OBJ_FLAG_HIDDEN, !icon);
    lv_obj_set_size(s_bname[i], w - x - size.x - 18, 24);
    lv_obj_align(s_bname[i], LV_ALIGN_TOP_LEFT, x, 7);
    lv_obj_set_style_text_align(s_bname[i], LV_TEXT_ALIGN_LEFT, 0);
    set_text(s_bname[i], b->name);
    lv_obj_set_style_text_font(s_bwhen[i], &lv_font_montserrat_20, 0);
    set_text(s_bwhen[i], t);
    lv_obj_align(s_bwhen[i], LV_ALIGN_TOP_RIGHT, -10, 7);
    lv_obj_set_style_text_color(s_bwhen[i], on ? COL_BG : COL_TEXT, 0);
}

/* The brushes share the width. One in use always shows, also if it was
 * hidden: its time is what the clock is for then. */
static void layout_brushes(void)
{
    static home_brush_t drawn[HOME_BRUSHES];
    static int drawn_plain = -1;
    if (drawn_plain == s_plain && memcmp(drawn, s_brush, sizeof drawn) == 0) {
        return;
    }
    drawn_plain = s_plain;
    memcpy(drawn, s_brush, sizeof drawn);
    bool show[HOME_BRUSHES], paired = false;
    int n = 0, k = 0;
    for (int i = 0; i < HOME_BRUSHES; i++) {
        show[i] = s_brush[i].paired && (!s_brush[i].hidden || s_brush[i].brushing >= 0);
        paired |= s_brush[i].paired;
        n += show[i];
    }
    int w = n ? (300 - (n - 1) * 8) / n : 0;
    for (int i = 0; i < HOME_BRUSHES; i++) {
        lv_obj_set_flag(s_bcard[i], LV_OBJ_FLAG_HIDDEN, !show[i]);
        if (!show[i]) {
            continue;
        }
        bool on = s_brush[i].brushing >= 0;
        lv_obj_set_size(s_bcard[i], w, s_plain ? 98 : BAR_H);
        lv_obj_set_pos(s_bcard[i], 10 + k++ * (w + 8), s_plain ? 134 : BAR_Y);
        lv_obj_set_style_bg_color(s_bcard[i], on ? s_brush[i].color : COL_CARD, 0);
        lv_obj_set_style_text_color(s_bname[i], on ? COL_BG : COL_DIM, 0);
        lv_obj_set_flag(s_bsecs[i], LV_OBJ_FLAG_HIDDEN, !s_plain);
        if (s_plain) {
            draw_card(i, w);
        } else {
            draw_bar(i, w);
        }
    }
    /* None to show: one button still leads to them, or to pairing. */
    lv_obj_set_flag(s_brush_btn, LV_OBJ_FLAG_HIDDEN, n > 0 || (s_plain && !paired));
}

/* Places the time and date for one kind of screen, hides what belongs to
 * the other. */
static void set_plain(bool plain)
{
    s_plain = plain;
    s_shown_gen = UINT32_MAX;   /* the weather part draws itself again */
    lv_obj_set_style_text_font(s_time, plain ? &font_clock : &lv_font_montserrat_48, 0);
    lv_obj_align(s_time, plain ? LV_ALIGN_TOP_MID : LV_ALIGN_TOP_LEFT, plain ? 0 : 14, plain ? 14 : 4);
    lv_obj_align(s_date, plain ? LV_ALIGN_TOP_MID : LV_ALIGN_TOP_LEFT, plain ? 0 : 16, plain ? 101 : 56);
    lv_obj_set_flag(s_time_area, LV_OBJ_FLAG_HIDDEN, !plain);
    lv_obj_t *const texts[] = { s_now_temp, s_rain, s_city, s_low, s_high, s_hint };
    for (size_t i = 0; i < sizeof texts / sizeof texts[0] && plain; i++) {
        set_text(texts[i], "");
    }
    if (plain) {
        set_icon(s_now_icon, -1, true);
        lv_obj_add_flag(s_gauge, LV_OBJ_FLAG_HIDDEN);
    }
    for (int i = 0; i < CARDS && plain; i++) {
        lv_obj_add_flag(s_card[i], LV_OBJ_FLAG_HIDDEN);
    }
}

/* 0 = Sunday (Sakamoto). */
static int weekday(int y, int m, int d)
{
    static const int t[] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    y -= m < 3;
    return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}

static void temp(char *buf, size_t n, float t)
{
    snprintf(buf, n, "%ld" DEG, lroundf(t));
}

void home_update(void)
{
    char buf[64], a[12], b[12];
    bool approx;
    weather_place_t place;
    weather_get_place(&place);
    bool plain = !net_configured() || !place.enabled;
    if (plain != s_plain) {
        set_plain(plain);
    }
    time_t now = wallclock_now(&approx);
    struct tm tm;
    if (now) {
        localtime_r(&now, &tm);
        strftime(buf, sizeof buf, "%H:%M", &tm);
        set_text(s_time, buf);
        /* US style, without a leading zero: "Tuesday", "December 2". */
        char day[16], month[16];
        strftime(day, sizeof day, "%A", &tm);
        strftime(month, sizeof month, "%B", &tm);
        snprintf(buf, sizeof buf, s_plain ? "%s%s, %s %d" : "%s%s\n%s %d", approx ? "~" : "", day, month, tm.tm_mday);
        if (s_plain && approx && !net_configured()) {   /* after a power loss */
            snprintf(buf, sizeof buf, "~%.3s, %.3s %d: tap to set", day, month, tm.tm_mday);
        }
        set_text(s_date, buf);
    } else {
        set_text(s_time, "--:--");
        set_text(s_date, net_configured() ? s_plain ? "Waiting for the time" : "Waiting for\nthe time"
                                          : "Tap to set the time");
    }
    layout_brushes();
    if (s_plain) {
        bool paired = false;
        for (int i = 0; i < HOME_BRUSHES; i++) {
            paired |= s_brush[i].paired;
        }
        set_text(s_hint, paired ? "" : "Start brushing to pair a brush.");
        return;
    }

    weather_t w;
    uint32_t fetched;
    uint32_t gen = weather_get(&w, &fetched);
    /* Old forecast (no Wi-Fi for hours) is worse than none. */
    if (gen && now && fetched && now - (time_t)fetched > 6 * 3600) {
        gen = 0;
    }
    /* Days by the Box's own date: the forecast is in the place's time
     * zone and starts yesterday there, so today is always in it. */
    int today_key = now ? (tm.tm_year + 1900) * 10000 + (tm.tm_mon + 1) * 100 + tm.tm_mday : 0;
    int today = -1, next = w.days;
    for (int i = gen ? w.days - 1 : -1; i >= 0; i--) {
        int k = w.day[i].year * 10000 + w.day[i].month * 100 + w.day[i].day;
        if (k == today_key) {
            today = i;
        }
        if (k > today_key) {
            next = i;
        }
    }
    /* Only what is still to come: this morning's rain doesn't matter tonight. */
    int rain = gen && now ? weather_rain_left(&w, (uint32_t)now) : -1;
    uint32_t key = gen ? gen * 8192 + (uint32_t)(rain + 1) * 64 + (uint32_t)(today + 1) * 8 + (uint32_t)next : 0;
    key ^= (uint32_t)place.name[0] << 24;
    if (key == s_shown_gen) {
        return;
    }
    s_shown_gen = key;
    if (!gen || !now) {
        set_icon(s_now_icon, -1, true);
        set_text(s_now_temp, "");
        set_text(s_rain, "");
        set_text(s_city, "");
        set_text(s_low, "");
        set_text(s_high, "");
        lv_obj_add_flag(s_gauge, LV_OBJ_FLAG_HIDDEN);
        for (int i = 0; i < CARDS; i++) {
            lv_obj_add_flag(s_card[i], LV_OBJ_FLAG_HIDDEN);
        }
        set_text(s_hint, place.automatic ? "Weather appears when the Box is online."
                                         : "Weather appears when the Box is online.\n"
                                           "The place is set on the web page.");
        return;
    }
    set_text(s_hint, "");
    set_icon(s_now_icon, w.code, w.is_day);
    temp(buf, sizeof buf, w.temp);
    set_text(s_now_temp, buf);
    /* Three digits (Fahrenheit) would touch the arc. */
    bool wide = lroundf(w.temp) >= 100;
    lv_obj_set_style_text_font(s_now_temp, wide ? &lv_font_montserrat_28 : &lv_font_montserrat_36, 0);
    lv_obj_set_y(s_now_temp, GAUGE / 2 - (wide ? 16 : 20));
    char city[32];
    ascii_fold(place.name, city, sizeof city);
    set_text(s_city, city);
    if (today >= 0) {
        /* The measured temperature can be outside the forecast's range. */
        s_range.low = fminf(w.day[today].min, w.temp);
        s_range.high = fmaxf(w.day[today].max, w.temp);
        s_range.now = w.temp;
        s_range.fahrenheit = place.fahrenheit;
        s_range.rain = rain;
        temp(a, sizeof a, s_range.low);
        temp(b, sizeof b, s_range.high);
        set_text(s_low, a);
        set_text(s_high, b);
        lv_obj_remove_flag(s_gauge, LV_OBJ_FLAG_HIDDEN);
        lv_obj_invalidate(s_gauge);
    } else {
        set_text(s_low, "");
        set_text(s_high, "");
        lv_obj_add_flag(s_gauge, LV_OBJ_FLAG_HIDDEN);
    }
    if (rain >= 0) {
        snprintf(buf, sizeof buf, "Rain %d%%", rain);
        set_text(s_rain, buf);
    } else {
        set_text(s_rain, "");
    }
    static const char *names[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
    for (int i = 0; i < CARDS; i++) {
        int d = next + i;
        if (d >= w.days) {
            lv_obj_add_flag(s_card[i], LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_remove_flag(s_card[i], LV_OBJ_FLAG_HIDDEN);
        set_text(s_card_day[i], names[weekday(w.day[d].year, w.day[d].month, w.day[d].day)]);
        set_icon(s_card_icon[i], w.day[d].code, true);
        temp(a, sizeof a, w.day[d].max);
        temp(b, sizeof b, w.day[d].min);
        snprintf(buf, sizeof buf, "%s %s", a, b);
        set_text(s_card_temp[i], buf);
    }
}
