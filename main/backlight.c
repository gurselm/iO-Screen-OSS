#include "backlight.h"

#include <time.h>

#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "nvs.h"
#include "wallclock.h"
#include "weather.h"

#define PREVIEW_S 5

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static brightness_cfg_t s_cfg = BRIGHTNESS_DEFAULT;
static bright_period_t s_preview;
static int64_t s_preview_until_us;

void backlight_init(void)
{
    nvs_handle_t h;
    brightness_cfg_t c;
    size_t n = sizeof c;
    if (nvs_open("light", NVS_READONLY, &h) == ESP_OK) {
        if (nvs_get_blob(h, "cfg", &c, &n) == ESP_OK && n == sizeof c) {
            s_cfg = c;
        }
        nvs_close(h);
    }
}

void backlight_get_config(brightness_cfg_t *out)
{
    portENTER_CRITICAL(&s_lock);
    *out = s_cfg;
    portEXIT_CRITICAL(&s_lock);
}

void backlight_set_config(const brightness_cfg_t *c)
{
    portENTER_CRITICAL(&s_lock);
    s_cfg = *c;
    portEXIT_CRITICAL(&s_lock);
    nvs_handle_t h;
    if (nvs_open("light", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_blob(h, "cfg", c, sizeof *c);
        nvs_commit(h);
        nvs_close(h);
    }
}

bright_period_t backlight_period(void)
{
    weather_t w;
    uint32_t fetched, now = wallclock_now(NULL);
    int hour = -1, sun = -1;
    if (now) {
        time_t t = now;
        struct tm tm;
        localtime_r(&t, &tm);
        hour = tm.tm_hour;
    }
    if (weather_get(&w, &fetched) && now - fetched < 3600) {   /* comes every 30 min */
        sun = w.is_day;
    }
    brightness_cfg_t c;
    backlight_get_config(&c);
    return brightness_period(&c, hour, sun);
}

void backlight_preview(bright_period_t p)
{
    portENTER_CRITICAL(&s_lock);
    s_preview = p;
    s_preview_until_us = esp_timer_get_time() + PREVIEW_S * 1000000LL;
    portEXIT_CRITICAL(&s_lock);
}

int backlight_level(bool on)
{
    bright_period_t p = backlight_period();
    int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&s_lock);
    if (now < s_preview_until_us) {
        p = s_preview;
        on = true;
    }
    int level = on ? s_cfg.level[p] : 0;
    portEXIT_CRITICAL(&s_lock);
    return level;
}
