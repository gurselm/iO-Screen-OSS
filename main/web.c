/*
 *   GET  /              statistics and settings page (index.html)
 *   GET  /api/stats     paired brushes: 30-day totals and recent sessions, JSON
 *   GET  /history.csv   every stored session
 *   GET  /api/version   running firmware
 *   GET  /api/settings  settings, JSON
 *   GET  /api/sound     loudness of the last seconds, JSON
 *   POST /api/settings  change them
 *   POST /api/update    install signed firmware (ota.c)
 * All need the password. Browsers attach a remembered password to requests
 * made by other sites too, so POST also needs the X-IO-Screen header, which
 * another site can't send without a permission this server never gives.
 */
#include "web.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "auth.h"
#include "backlight.h"
#include "brushes.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "form.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "history.h"
#include "nvs.h"
#include "ota.h"
#include "sound.h"
#include "stats.h"
#include "wallclock.h"
#include "weather.h"

#define RECENT 30
#define PURGE_MAX 4096   /* read at most this much from someone without the password */

extern const char index_html[] asm("_binary_index_html_start");

static char s_pass[AUTH_PASS_MAX + 1];
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;

/* Answers the request itself and returns false unless the password is right. */
static bool allowed(httpd_req_t *req)
{
    char pass[sizeof s_pass], header[256] = "";
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
    httpd_resp_set_hdr(req, "Referrer-Policy", "no-referrer");
    httpd_resp_set_hdr(req, "Content-Security-Policy",
                       "default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; "
                       "connect-src 'self' https://geocoding-api.open-meteo.com; "
                       "base-uri 'none'; form-action 'none'; frame-ancestors 'none'");
    portENTER_CRITICAL(&s_lock);
    memcpy(pass, s_pass, sizeof pass);
    portEXIT_CRITICAL(&s_lock);
    if (!pass[0]) {
        httpd_resp_set_status(req, "403 Forbidden");
        httpd_resp_set_type(req, "text/plain");
        httpd_resp_sendstr(req, "Set a password first: connect the Box over USB and run "
                                "tools/box.py web-password\n");
        return false;
    }
    bool sent = httpd_req_get_hdr_value_str(req, "Authorization", header, sizeof header) == ESP_OK;
    if (sent && auth_ok(header, pass)) {
        return true;
    }
    if (sent) {
        vTaskDelay(pdMS_TO_TICKS(1000));   /* slows down guessing */
    }
    httpd_resp_set_status(req, "401 Unauthorized");
    httpd_resp_set_hdr(req, "WWW-Authenticate", "Basic realm=\"iO Screen\", charset=\"UTF-8\"");
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_sendstr(req, "Password needed\n");
    return false;
}

/* What a handler returns after allowed() or same_site() said no. The server
 * reads the rest of a request after ESP_OK; for a large one that would let
 * anyone keep it busy, so the connection is closed instead. */
static esp_err_t refused(httpd_req_t *req)
{
    return req->content_len > PURGE_MAX ? ESP_FAIL : ESP_OK;
}

/* For requests that change something; answers itself if not. */
static bool same_site(httpd_req_t *req)
{
    char v[4];
    if (httpd_req_get_hdr_value_str(req, "X-IO-Screen", v, sizeof v) == ESP_OK && strcmp(v, "1") == 0) {
        return true;
    }
    httpd_resp_set_status(req, "403 Forbidden");
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_sendstr(req, "Changes are only accepted from this Box's own page or tools/remote.py\n");
    return false;
}

void web_set_password(const char *pass)
{
    portENTER_CRITICAL(&s_lock);
    strlcpy(s_pass, pass, sizeof s_pass);
    portEXIT_CRITICAL(&s_lock);
    nvs_handle_t h;
    if (nvs_open("web", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_str(h, "pass", pass);
        nvs_commit(h);
        nvs_close(h);
    }
}

static esp_err_t post_update(httpd_req_t *req)
{
    if (!allowed(req)) {
        return refused(req);
    }
    if (!same_site(req)) {
        return refused(req);
    }
    return ota_receive(req);
}

static esp_err_t get_version(httpd_req_t *req)
{
    if (!allowed(req)) {
        return refused(req);
    }
    const esp_app_desc_t *d = esp_app_get_description();
    static const char *const why[] = {
        [ESP_RST_POWERON] = "power on", [ESP_RST_EXT] = "reset pin", [ESP_RST_SW] = "restart",
        [ESP_RST_PANIC] = "CRASH", [ESP_RST_INT_WDT] = "HANG", [ESP_RST_TASK_WDT] = "HANG",
        [ESP_RST_WDT] = "HANG", [ESP_RST_BROWNOUT] = "LOW VOLTAGE", [ESP_RST_USB] = "USB",
    };
    unsigned r = esp_reset_reason();
    char buf[360], trial[96];
    ota_trial_text(trial, sizeof trial);
    /* Lowest values since the start; the stack is this web server's. */
    snprintf(buf, sizeof buf, "%s %s %s | up %u s after %s | lowest free: memory %u, block %u, stack %u%s\n",
             d->version, d->date, d->time, (unsigned)(esp_timer_get_time() / 1000000),
             r < sizeof why / sizeof why[0] && why[r] ? why[r] : "unknown",
             (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
             (unsigned)uxTaskGetStackHighWaterMark(NULL), trial);
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_sendstr(req, buf);
}

static esp_err_t get_index(httpd_req_t *req)
{
    if (!allowed(req)) {
        return refused(req);
    }
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_sendstr(req, index_html);
}

/* Names come from the on-screen keyboard: escape for JSON. */
static void json_str(char *out, size_t n, const char *s)
{
    size_t k = 0;
    for (; *s && k + 7 < n; s++) {
        unsigned char c = *s;
        if (c == '"' || c == '\\') {
            out[k++] = '\\';
            out[k++] = c;
        } else if (c < 0x20) {
            k += snprintf(out + k, n - k, "\\u%04x", c);
        } else {
            out[k++] = c;
        }
    }
    out[k] = '\0';
}

static void brush_name(char *out, size_t n, const brush_t *b, int slot)
{
    if (b->name[0]) {
        json_str(out, n, b->name);
    } else {
        snprintf(out, n, "Brush %d", slot + 1);
    }
}

static esp_err_t get_stats(httpd_req_t *req)
{
    if (!allowed(req)) {
        return refused(req);
    }
    brush_t b[BRUSH_SLOTS];
    brushes_snapshot(b);
    bool approx;
    uint32_t now = wallclock_now(&approx);
    history_rec_t *r = malloc(RECENT * sizeof(*r));
    if (!r) {
        return httpd_resp_send_500(req);
    }
    char buf[256], name[6 * BRUSH_NAME_MAX + 8];
    httpd_resp_set_type(req, "application/json");
    snprintf(buf, sizeof buf, "{\"now\":%u,\"approx\":%s,\"brushes\":[", (unsigned)now,
             approx ? "true" : "false");
    httpd_resp_sendstr_chunk(req, buf);
    const char *sep = "";
    for (int i = 0; i < BRUSH_SLOTS; i++) {
        if (!b[i].assigned) {
            continue;
        }
        stats_t s;
        stats_load(b[i].addr, &s);
        brush_name(name, sizeof name, &b[i], i);
        snprintf(buf, sizeof buf,
                 "%s{\"name\":\"%s\",\"model\":\"%s\",\"days\":%d,\"active_days\":%d,"
                 "\"sessions\":%d,\"full\":%d,\"total_s\":%u,\"too_hard\":%u,\"day_s\":[",
                 sep, name, b[i].has_model ? oralb_model_str(b[i].model_id) : "", s.days,
                 s.active_days, s.sessions, s.full, (unsigned)s.total_s, (unsigned)s.high_count);
        httpd_resp_sendstr_chunk(req, buf);
        for (int d = 0; d < STATS_DAYS; d++) {
            snprintf(buf, sizeof buf, "%s%u", d ? "," : "", s.day_s[d]);
            httpd_resp_sendstr_chunk(req, buf);
        }
        httpd_resp_sendstr_chunk(req, "],\"recent\":[");
        int n = history_recent(b[i].addr, r, RECENT);
        for (int k = 0; k < n; k++) {
            snprintf(buf, sizeof buf, "%s{\"time\":%u,\"approx\":%s,\"s\":%u,\"too_hard\":%u}",
                     k ? "," : "", (unsigned)r[k].time, r[k].approx ? "true" : "false", r[k].secs,
                     r[k].high_count);
            httpd_resp_sendstr_chunk(req, buf);
        }
        httpd_resp_sendstr_chunk(req, "]}");
        sep = ",";
    }
    free(r);
    httpd_resp_sendstr_chunk(req, "]}");
    return httpd_resp_sendstr_chunk(req, NULL);
}

static void csv_row(const history_rec_t *r, void *arg)
{
    httpd_req_t *req = arg;
    char when[24] = "", buf[96];
    if (r->time) {
        time_t t = r->time;
        struct tm tm;
        localtime_r(&t, &tm);
        strftime(when, sizeof when, "%Y-%m-%d %H:%M", &tm);
    }
    snprintf(buf, sizeof buf, "%s,%u,%02X%02X%02X%02X%02X%02X,%u,%u\n", when, r->approx, r->addr[5],
             r->addr[4], r->addr[3], r->addr[2], r->addr[1], r->addr[0], r->secs, r->high_count);
    httpd_resp_sendstr_chunk(req, buf);
}

static esp_err_t get_csv(httpd_req_t *req)
{
    if (!allowed(req)) {
        return refused(req);
    }
    httpd_resp_set_type(req, "text/csv");
    httpd_resp_sendstr_chunk(req, "ended,approximate,brush,seconds,too_hard\n");
    history_sessions(csv_row, req);
    return httpd_resp_sendstr_chunk(req, NULL);
}

static esp_err_t get_settings(httpd_req_t *req)
{
    if (!allowed(req)) {
        return refused(req);
    }
    weather_place_t p;
    weather_get_place(&p);
    bool sound;
    int sens;
    sound_get_config(&sound, &sens);
    const esp_app_desc_t *d = esp_app_get_description();
    brightness_cfg_t l;
    backlight_get_config(&l);
    char name[100], buf[560], one[6 * BRUSH_NAME_MAX + 60];
    json_str(name, sizeof name, p.name);
    snprintf(buf, sizeof buf,
             "{\"weather_enabled\":%s,\"auto\":%s,\"known\":%s,\"lat\":\"%s\",\"lon\":\"%s\",\"name\":\"%s\","
             "\"unit\":\"%c\",\"sound\":%s,\"sens\":%d,\"version\":\"%s %s %s\","
             "\"light\":[%d,%d,%d],\"period\":%d,\"nfrom\":%d,\"nto\":%d,\"brushes\":[",
             p.enabled ? "true" : "false", p.automatic ? "true" : "false", p.known ? "true" : "false", p.lat, p.lon, name,
             p.fahrenheit ? 'f' : 'c', sound ? "true" : "false", sens, d->version, d->date, d->time,
             l.level[0], l.level[1], l.level[2], backlight_period(), l.night_from, l.night_to);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr_chunk(req, buf);
    brush_t b[BRUSH_SLOTS];
    brushes_snapshot(b);
    const char *sep = "";
    for (int i = 0; i < BRUSH_SLOTS; i++) {
        if (b[i].assigned) {
            brush_name(name, sizeof name, &b[i], i);
            snprintf(one, sizeof one, "%s{\"slot\":%d,\"name\":\"%s\",\"clock\":%s}", sep, i, name,
                     b[i].clock_hidden ? "false" : "true");
            httpd_resp_sendstr_chunk(req, one);
            sep = ",";
        }
    }
    httpd_resp_sendstr_chunk(req, "]}");
    return httpd_resp_sendstr_chunk(req, NULL);
}

/* The last 3.2 s of loudness, polled by the settings page while it is open. */
static esp_err_t get_sound(httpd_req_t *req)
{
    if (!allowed(req)) {
        return refused(req);
    }
    sound_meter_t m;
    sound_get_meter(&m);
    char buf[320];
    int n = snprintf(buf, sizeof buf, "{\"on\":%s,\"muted\":%s,\"seq\":%u,\"bg\":%d,\"need\":[%d,%d,%d],\"db\":[",
                     m.enabled ? "true" : "false", m.muted ? "true" : "false", (unsigned)m.seq,
                     m.background, m.need[0], m.need[1], m.need[2]);
    for (int i = 0; i < SOUND_SLOTS; i++) {   /* at most 5 characters each: fits */
        n += snprintf(buf + n, sizeof buf - n, "%s%d", i ? "," : "", m.level[i]);
    }
    snprintf(buf + n, sizeof buf - n, "]}");
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, buf);
}

/* Form fields, each optional: place=auto | place=manual&lat=..&lon=..&name=..,
 * unit=c|f, sound=0|1, sens=1..3, light0|light1|light2 (day, evening, night)
 * =2..100, nfrom|nto=0..23, clock0|clock1=0|1 (show that brush on the clock
 * screen). A changed light level is shown for a moment. */
static esp_err_t post_settings(httpd_req_t *req)
{
    if (!allowed(req) || !same_site(req)) {
        return refused(req);
    }
    char body[384], lat[16], lon[16], name[sizeof((weather_place_t *)0)->name];
    char place[8], unit[2], sound[2], sens[2];
    size_t got = 0;
    if (req->content_len == 0 || req->content_len >= sizeof body) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Bad settings");
        return refused(req);
    }
    while (got < req->content_len) {   /* may come in pieces */
        int n = httpd_req_recv(req, body + got, req->content_len - got);
        if (n <= 0) {
            return ESP_FAIL;
        }
        got += n;
    }
    body[got] = '\0';
    /* Check everything before changing anything. */
    form_t has_name = form_value(body, "name", name, sizeof name);
    bool ok = strlen(body) == got && has_name != FORM_BAD &&
              form_value(body, "place", place, sizeof place) != FORM_BAD &&
              form_value(body, "unit", unit, sizeof unit) != FORM_BAD &&
              form_value(body, "sound", sound, sizeof sound) != FORM_BAD &&
              form_value(body, "sens", sens, sizeof sens) != FORM_BAD;
    brightness_cfg_t light;
    backlight_get_config(&light);
    int preview = -1, hours = 0;
    for (int i = 0; i < 3 && ok; i++) {
        int v = 0;
        const char key[] = { 'l', 'i', 'g', 'h', 't', (char)('0' + i), '\0' };
        form_t r = form_int(body, key, BRIGHT_MIN, 100, &v);
        ok = r != FORM_BAD;
        if (r == FORM_OK) {
            light.level[i] = v;
            preview = i;
        }
    }
    int from = light.night_from, to = light.night_to;
    form_t rf = form_int(body, "nfrom", 0, 23, &from), rt = form_int(body, "nto", 0, 23, &to);
    ok = ok && rf != FORM_BAD && rt != FORM_BAD;
    hours = rf == FORM_OK || rt == FORM_OK;
    light.night_from = from;
    light.night_to = to;
    int clock[BRUSH_SLOTS];
    bool clocks = false;
    brush_t b[BRUSH_SLOTS];
    brushes_snapshot(b);
    for (int i = 0; i < BRUSH_SLOTS; i++) {
        const char key[] = { 'c', 'l', 'o', 'c', 'k', (char)('0' + i), '\0' };
        clock[i] = -1;
        form_t r = form_int(body, key, 0, 1, &clock[i]);
        ok = ok && r != FORM_BAD && (r != FORM_OK || b[i].assigned);
        clocks |= r == FORM_OK;
    }
    bool manual = ok && strcmp(place, "manual") == 0;
    ok = ok && (!place[0] || manual || strcmp(place, "auto") == 0 || strcmp(place, "off") == 0) &&
         (!manual || (form_value(body, "lat", lat, sizeof lat) == FORM_OK && form_coordinate(lat, 90) &&
                      form_value(body, "lon", lon, sizeof lon) == FORM_OK && form_coordinate(lon, 180))) &&
         (!unit[0] || unit[0] == 'c' || unit[0] == 'f') &&
         (!sound[0] || sound[0] == '0' || sound[0] == '1') &&
         (!sens[0] || (sens[0] >= '1' && sens[0] <= '3')) &&
         (place[0] || unit[0] || sound[0] || sens[0] || preview >= 0 || hours || clocks);
    if (!ok) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Bad settings");
        return ESP_OK;
    }
    if (manual) {
        weather_set_manual(lat, lon, name);
    } else if (strcmp(place, "off") == 0) {
        weather_set_off();
    } else if (place[0]) {
        weather_set_auto();
    }
    if (unit[0]) {
        weather_set_unit(unit[0] == 'f');
    }
    if (preview >= 0 || hours) {
        backlight_set_config(&light);
    }
    if (preview >= 0) {
        backlight_preview(preview);
    }
    for (int i = 0; i < BRUSH_SLOTS; i++) {
        if (clock[i] >= 0) {
            brushes_set_clock(i, clock[i]);
        }
    }
    if (sound[0] || sens[0]) {
        bool on;
        int level;
        sound_get_config(&on, &level);
        sound_set_config(sound[0] ? sound[0] == '1' : on, sens[0] ? sens[0] - '0' : level);
    }
    return get_settings(req);
}

void web_start(void)
{
    nvs_handle_t n;
    size_t len = sizeof s_pass;
    if (nvs_open("web", NVS_READONLY, &n) == ESP_OK) {
        if (nvs_get_str(n, "pass", s_pass, &len) != ESP_OK) {
            s_pass[0] = '\0';
        }
        nvs_close(n);
    }
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.stack_size = 8192;
    cfg.lru_purge_enable = true;
    cfg.max_uri_handlers = 12;
    cfg.max_resp_headers = 12;
    httpd_handle_t h;
    if (httpd_start(&h, &cfg) != ESP_OK) {
        ESP_LOGE("web", "server did not start");
        return;
    }
    const httpd_uri_t uris[] = {
        { .uri = "/", .method = HTTP_GET, .handler = get_index },
        { .uri = "/api/stats", .method = HTTP_GET, .handler = get_stats },
        { .uri = "/history.csv", .method = HTTP_GET, .handler = get_csv },
        { .uri = "/api/version", .method = HTTP_GET, .handler = get_version },
        { .uri = "/api/settings", .method = HTTP_GET, .handler = get_settings },
        { .uri = "/api/sound", .method = HTTP_GET, .handler = get_sound },
        { .uri = "/api/settings", .method = HTTP_POST, .handler = post_settings },
        { .uri = "/api/update", .method = HTTP_POST, .handler = post_update },
    };
    for (size_t i = 0; i < sizeof uris / sizeof uris[0]; i++) {
        httpd_register_uri_handler(h, &uris[i]);
    }
}
