#include "wallclock.h"

#include <stdlib.h>
#include <sys/time.h>
#include <time.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "nvs.h"

#define SAVE_EVERY_US (600 * 1000000LL)
#define TZ_MAX 64

static const char *TAG = "clock";
static volatile bool s_set, s_approx, s_save_now;
static int64_t s_saved_us;

static void save(const char *tz)
{
    nvs_handle_t h;
    if (nvs_open("clock", NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    nvs_set_u32(h, "time", (uint32_t)time(NULL));
    nvs_set_u8(h, "approx", s_approx);
    if (tz) {
        nvs_set_str(h, "tz", tz);
    }
    nvs_commit(h);
    nvs_close(h);
    s_saved_us = esp_timer_get_time();
}

static void set_system_time(uint32_t epoch)
{
    struct timeval tv = { .tv_sec = epoch };
    settimeofday(&tv, NULL);
}

void wallclock_init(void)
{
    nvs_handle_t h;
    uint32_t saved = 0;
    uint8_t approx = 1;
    char tz[TZ_MAX] = "UTC0";
    size_t len = sizeof(tz);
    if (nvs_open("clock", NVS_READONLY, &h) == ESP_OK) {
        nvs_get_u32(h, "time", &saved);
        nvs_get_u8(h, "approx", &approx);
        nvs_get_str(h, "tz", tz, &len);
        nvs_close(h);
    }
    setenv("TZ", tz, 1);
    tzset();
    if (!saved) {
        ESP_LOGW(TAG, "time not set");
        return;
    }
    /* A reset keeps the chip's clock running; a power loss starts it at 0. */
    if ((uint32_t)time(NULL) >= saved) {
        s_approx = approx;
    } else {
        set_system_time(saved);
        s_approx = true;
    }
    s_set = true;
    save(NULL);
    ESP_LOGI(TAG, "%u%s", (unsigned)time(NULL), s_approx ? " (approximate)" : "");
}

uint32_t wallclock_now(bool *approx)
{
    if (approx) {
        *approx = s_approx;
    }
    return s_set ? (uint32_t)time(NULL) : 0;
}

void wallclock_set(uint32_t epoch, const char *tz)
{
    set_system_time(epoch);
    setenv("TZ", tz, 1);
    tzset();
    s_approx = false;
    s_set = true;
    save(tz);
}

bool wallclock_set_local(const struct tm *local)
{
    struct tm t = *local;
    t.tm_sec = 0;
    t.tm_isdst = -1;   /* by the time zone, if one was ever set */
    time_t epoch = mktime(&t);
    if (epoch <= 0) {
        return false;
    }
    set_system_time((uint32_t)epoch);
    s_approx = false;
    s_set = true;
    save(NULL);
    return true;
}

void wallclock_synced(void)
{
    ESP_LOGI(TAG, "set from the internet: %u", (unsigned)time(NULL));
    s_approx = false;
    s_set = true;
    s_save_now = true;
}

void wallclock_poll(void)
{
    if (s_save_now) {
        s_save_now = false;
        save(NULL);
    } else if (s_set && esp_timer_get_time() - s_saved_us >= SAVE_EVERY_US) {
        save(NULL);
    }
}
