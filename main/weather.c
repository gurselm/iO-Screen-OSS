#include "weather.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "net.h"
#include "nvs.h"
#include "wallclock.h"
#include "weather_policy.h"
#include "form.h"

#define REFRESH_S (30 * 60)
#define RETRY_S (5 * 60)
#define LOCATE_EVERY_S (24 * 3600)
#define LOCATE_RETRY_S (10 * 60)
#define MAX_BODY 4096

static const char *TAG = "weather";
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static weather_place_t s_place;    /* the one in use */
static volatile bool s_changed;
static weather_t s_wx;
static uint32_t s_gen, s_fetched, s_revision;

static void save(void)
{
    weather_place_t p;
    weather_get_place(&p);
    nvs_handle_t h;
    if (nvs_open("weather", NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    nvs_set_u8(h, "auto", p.automatic);
    nvs_set_u8(h, "enabled", p.enabled);
    nvs_set_u8(h, "f", p.fahrenheit);
    if (!p.automatic) {
        nvs_set_str(h, "lat", p.lat);
        nvs_set_str(h, "lon", p.lon);
        nvs_set_str(h, "name", p.name);
    }
    nvs_commit(h);
    nvs_close(h);
}

static void load(void)
{
    weather_place_t p = { .automatic = true };
    nvs_handle_t h;
    if (nvs_open("weather", NVS_READONLY, &h) == ESP_OK) {
        uint8_t a = 1, f = 0, enabled = 0;
        size_t la = sizeof p.lat, lo = sizeof p.lon, n = sizeof p.name;
        bool has_auto = nvs_get_u8(h, "auto", &a) == ESP_OK;
        bool has_enabled = nvs_get_u8(h, "enabled", &enabled) == ESP_OK;
        p.enabled = weather_policy_enabled(has_enabled, enabled, has_auto && a <= 1);
        nvs_get_u8(h, "f", &f);
        p.fahrenheit = f;
        /* Invalid or missing saved location mode must never silently opt in to IP lookup. */
        if (!has_auto || a > 1) {
            p.enabled = false;
        } else if (!a) {
            p.automatic = false;
            if (nvs_get_str(h, "lat", p.lat, &la) == ESP_OK && nvs_get_str(h, "lon", p.lon, &lo) == ESP_OK &&
                form_coordinate(p.lat, 90) && form_coordinate(p.lon, 180)) {
                p.known = true;
                if (nvs_get_str(h, "name", p.name, &n) != ESP_OK) {
                    p.name[0] = '\0';
                }
            } else {
                p.enabled = false;
            }
        }
        nvs_close(h);
    }
    s_place = p;
}

void weather_get_place(weather_place_t *out)
{
    portENTER_CRITICAL(&s_lock);
    *out = s_place;
    portEXIT_CRITICAL(&s_lock);
}

static void place_changed(void)
{
    portENTER_CRITICAL(&s_lock);
    s_gen = 0;   /* the old forecast is no longer shown */
    s_revision++;
    portEXIT_CRITICAL(&s_lock);
    s_changed = true;
}

void weather_set_manual(const char *lat, const char *lon, const char *name)
{
    portENTER_CRITICAL(&s_lock);
    s_place.enabled = true;
    s_place.automatic = false;
    s_place.known = true;
    strlcpy(s_place.lat, lat, sizeof s_place.lat);
    strlcpy(s_place.lon, lon, sizeof s_place.lon);
    strlcpy(s_place.name, name ? name : "", sizeof s_place.name);
    portEXIT_CRITICAL(&s_lock);
    place_changed();
    save();
}

void weather_set_auto(void)
{
    portENTER_CRITICAL(&s_lock);
    s_place.enabled = true;
    s_place.automatic = true;
    s_place.known = false;
    s_place.lat[0] = s_place.lon[0] = '\0';
    s_place.name[0] = '\0';
    portEXIT_CRITICAL(&s_lock);
    place_changed();
    save();
}

void weather_set_off(void)
{
    portENTER_CRITICAL(&s_lock);
    s_place.enabled = false;
    portEXIT_CRITICAL(&s_lock);
    place_changed();
    save();
}

void weather_set_unit(bool fahrenheit)
{
    portENTER_CRITICAL(&s_lock);
    bool same = s_place.fahrenheit == fahrenheit;
    s_place.fahrenheit = fahrenheit;
    portEXIT_CRITICAL(&s_lock);
    if (!same) {
        place_changed();
        save();
    }
}

uint32_t weather_get(weather_t *out, uint32_t *fetched)
{
    portENTER_CRITICAL(&s_lock);
    uint32_t gen = s_place.enabled ? s_gen : 0;
    *out = s_wx;
    if (fetched) {
        *fetched = s_fetched;
    }
    portEXIT_CRITICAL(&s_lock);
    return gen;
}

/* GET url into a new buffer (free it), or NULL. */
static char *get(const char *url)
{
    esp_http_client_config_t cfg = {
        .url = url,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 15000,
        .user_agent = "io-screen",
    };
    char *body = malloc(MAX_BODY + 1);
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    bool ok = false;
    if (body && c && esp_http_client_open(c, 0) == ESP_OK && esp_http_client_fetch_headers(c) >= 0 &&
        esp_http_client_get_status_code(c) == 200) {
        int n = 0, r;
        while (n < MAX_BODY && (r = esp_http_client_read(c, body + n, MAX_BODY - n)) > 0) {
            n += r;
        }
        body[n] = '\0';
        ok = true;
    } else {
        ESP_LOGW(TAG, "request failed: %.40s", url);
    }
    if (c) {
        esp_http_client_cleanup(c);
    }
    if (!ok) {
        free(body);
        return NULL;
    }
    return body;
}

/* Where the home is, from its internet address. */
static bool locate(void)
{
    static const char *const services[] = { "https://ipapi.co/json/", "https://ipwho.is/" };
    for (size_t i = 0; i < sizeof services / sizeof services[0]; i++) {
        portENTER_CRITICAL(&s_lock);
        bool permitted = weather_policy_locate(s_place.enabled, s_place.automatic);
        uint32_t revision = s_revision;
        portEXIT_CRITICAL(&s_lock);
        if (!permitted) {
            return false;
        }
        char *body = get(services[i]);
        ip_place_t ip;
        bool ok = body && ip_place_parse(body, &ip);
        free(body);
        if (!ok) {
            continue;
        }
        /* About 1 km is plenty for a forecast. Formatted outside the lock:
         * printing a float may allocate memory. */
        char lat[16], lon[16];
        snprintf(lat, sizeof lat, "%.2f", ip.lat);
        snprintf(lon, sizeof lon, "%.2f", ip.lon);
        portENTER_CRITICAL(&s_lock);
        bool still_auto = weather_policy_locate(s_place.enabled, s_place.automatic) && revision == s_revision;
        if (still_auto) {
            strlcpy(s_place.lat, lat, sizeof s_place.lat);
            strlcpy(s_place.lon, lon, sizeof s_place.lon);
            strlcpy(s_place.name, ip.city, sizeof s_place.name);
            s_place.known = true;
        }
        portEXIT_CRITICAL(&s_lock);
        if (still_auto) {
            ESP_LOGI(TAG, "located: %s", ip.city);
        }
        return still_auto;
    }
    return false;
}

static bool fetch(void)
{
    char url[400];
    weather_place_t p;
    portENTER_CRITICAL(&s_lock);
    p = s_place;
    uint32_t revision = s_revision;
    portEXIT_CRITICAL(&s_lock);
    if (!weather_policy_fetch(p.enabled, p.known)) {
        return false;
    }
    snprintf(url, sizeof url,
             "https://api.open-meteo.com/v1/forecast?latitude=%s&longitude=%s"
             "&current=temperature_2m,weather_code,is_day"
             "&daily=weather_code,temperature_2m_max,temperature_2m_min"
             "&hourly=precipitation_probability&past_hours=0&forecast_hours=%d"
             "&timezone=auto&past_days=1&forecast_days=%d%s",
             p.lat, p.lon, WEATHER_HOURS, WEATHER_DAYS - 1, p.fahrenheit ? "&temperature_unit=fahrenheit" : "");
    char *body = get(url);
    weather_t w;
    bool ok = body && weather_parse(body, &w);
    free(body);
    if (!ok) {
        return false;
    }
    uint32_t now = wallclock_now(NULL);
    portENTER_CRITICAL(&s_lock);
    if (!s_place.enabled || revision != s_revision) {
        portEXIT_CRITICAL(&s_lock);
        return false;
    }
    s_wx = w;
    s_gen++;
    s_gen += s_gen == 0;
    s_fetched = now;
    portEXIT_CRITICAL(&s_lock);
    ESP_LOGI(TAG, "%.0f now, code %d", w.temp, w.code);
    return true;
}

static void task(void *arg)
{
    (void)arg;
    int64_t next_fetch = 0, next_locate = 0;
    for (;;) {
        int64_t now = esp_timer_get_time();
        if (s_changed) {
            s_changed = false;
            next_fetch = next_locate = 0;
        }
        weather_place_t p;
        weather_get_place(&p);
        if (p.enabled && net_connected(NULL, 0)) {
            if (weather_policy_locate(p.enabled, p.automatic) && now >= next_locate) {
                bool ok = locate();
                next_locate = now + (ok ? LOCATE_EVERY_S : LOCATE_RETRY_S) * 1000000LL;
                weather_get_place(&p);
            }
            if (weather_policy_fetch(p.enabled, p.known) && now >= next_fetch) {
                next_fetch = now + (fetch() ? REFRESH_S : RETRY_S) * 1000000LL;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(2000));
    }
}

void weather_start(void)
{
    load();
    xTaskCreate(task, "weather", 6144, NULL, 2, NULL);
}
