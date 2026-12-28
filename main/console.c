/*
 * Line commands over USB, used by tools/box.py:
 *   time <unix time> <POSIX TZ>    set the clock
 *   wifi <hex ssid> <hex password> save the network and connect ("wifi -": off)
 *   webpass <hex password>         set the statistics page's password
 *   status                         is Wi-Fi connected?
 *   history                        list the stored sessions
 */
#include "console.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"
#include "form.h"
#include "ble_scan.h"
#include "brushes.h"
#include "history.h"
#include "net.h"
#include "weather.h"
#include "wallclock.h"
#include "web.h"

static void print_record(const history_rec_t *r, void *arg)
{
    (void)arg;
    printf("@H %u %u %02X%02X%02X%02X%02X%02X %u %u %u %u\n", (unsigned)r->seq, (unsigned)r->id,
           r->addr[5], r->addr[4], r->addr[3], r->addr[2], r->addr[1], r->addr[0],
           (unsigned)r->time, r->approx, r->secs, r->high_count);
}

/* Decodes hex into a string of up to n - 1 bytes. */
static bool unhex(const char *hex, char *out, size_t n)
{
    size_t len = strlen(hex);
    if (len % 2 || len / 2 >= n) {
        return false;
    }
    for (size_t i = 0; i < len / 2; i++) {
        unsigned v;
        if (sscanf(hex + 2 * i, "%2x", &v) != 1) {
            return false;
        }
        out[i] = (char)v;
    }
    out[len / 2] = '\0';
    return true;
}

static void run(const char *line)
{
    static char h1[72], h2[136], ssid[33], pass[65];
    unsigned epoch;
    char tz[64];
    if (sscanf(line, "time %u %63s", &epoch, tz) == 2 && epoch > 1700000000u) {
        wallclock_set(epoch, tz);
        printf("@OK time %u\n", (unsigned)wallclock_now(NULL));
    } else if (strcmp(line, "wifi -") == 0) {
        net_set_wifi("", "");
        printf("@OK wifi\n");
    } else if (strncmp(line, "wifi ", 5) == 0) {
        h2[0] = '\0';   /* no password: open network */
        if (sscanf(line + 5, "%71s %135s", h1, h2) >= 1 && unhex(h1, ssid, sizeof ssid) &&
            unhex(h2, pass, sizeof pass) && ssid[0]) {
            net_set_wifi(ssid, pass);
            printf("@OK wifi\n");
        } else {
            printf("@ERR\n");
        }
        memset(h2, 0, sizeof h2);
        memset(pass, 0, sizeof pass);
    } else if (strncmp(line, "webpass ", 8) == 0) {
        if (unhex(line + 8, pass, sizeof pass) && strlen(pass) >= 8) {
            web_set_password(pass);
            printf("@OK webpass\n");
        } else {
            printf("@ERR\n");
        }
        memset(pass, 0, sizeof pass);
    } else if (strcmp(line, "location off") == 0) {
        weather_set_off();
        printf("@OK location\n");
    } else if (strcmp(line, "location auto") == 0) {
        weather_set_auto();
        printf("@OK location\n");
    } else if (strncmp(line, "location ", 9) == 0) {
        char lat[16], lon[16], unit[2];
        if (sscanf(line + 9, "%15s %15s %1s", lat, lon, unit) == 3 &&
            form_coordinate(lat, 90) && form_coordinate(lon, 180) && (unit[0] == 'c' || unit[0] == 'f')) {
            weather_set_manual(lat, lon, "");
            weather_set_unit(unit[0] == 'f');
            printf("@OK location\n");
        } else {
            printf("@ERR\n");
        }
    } else if (strcmp(line, "status") == 0) {
        char ip[16];
        bool up = net_connected(ip, sizeof ip);
        /* Then internal memory: free now, lowest since the start. */
        printf("@OK status %s %d %u %u\n", up ? ip : net_configured() ? "connecting" : "off",
               net_last_error(), (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
               (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
    } else if (strcmp(line, "history") == 0) {
        history_each(print_record, NULL);
        printf("@OK history\n");
    } else {
        printf("@ERR\n");
    }
}

static void task(void *arg)
{
    (void)arg;
    static char line[256];
    size_t n = 0;
    /* No O_NONBLOCK: without the USB driver installed reads never wait anyway,
     * and with the flag set ESP-IDF only checks the driver's (absent) buffer. */
    for (;;) {
        char c;
        while (read(STDIN_FILENO, &c, 1) == 1) {
            if (c == '\n' || c == '\r') {
                line[n] = '\0';
                if (n) {
                    run(line);
                }
                n = 0;
                memset(line, 0, sizeof line);   /* may hold a password */
            } else if (n < sizeof(line) - 1) {
                line[n++] = c;
            }
        }
        wallclock_poll();
        brushes_poll();
        ble_scan_poll();
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

void console_start(void)
{
    xTaskCreate(task, "console", 4096, NULL, 2, NULL);
}
