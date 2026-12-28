#include "ota.h"

#include <stdio.h>
#include <stdlib.h>

#include "ble_scan.h"
#include "brushes.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "net.h"
#include "ota_health.h"
#include "ota_image.h"
#include "ui.h"

#define PART 4096   /* smaller than the smallest size accepted below */

static const char *TAG = "ota";

static volatile bool s_trial;     /* this version isn't confirmed yet */
static volatile bool s_started;
static health_t s_health;         /* written by trial_task only */

/* Asks our own web server for the page, as a phone would. */
static bool web_answers(void)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        return false;
    }
    struct timeval limit = { .tv_sec = 5 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof limit);
    struct sockaddr_in to = {
        .sin_family = AF_INET, .sin_port = htons(80), .sin_addr.s_addr = htonl(INADDR_LOOPBACK),
    };
    static const char ask[] = "GET / HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n";
    char answer[16] = "";
    size_t n = 0;
    if (connect(fd, (struct sockaddr *)&to, sizeof to) == 0 && send(fd, ask, sizeof ask - 1, 0) == sizeof ask - 1) {
        int r;
        while (n < sizeof answer - 1 && (r = recv(fd, answer + n, sizeof answer - 1 - n, 0)) > 0) {
            n += r;
        }
    }
    close(fd);
    return health_web_answer(answer);
}

/* A new version must show that everything works before it may stay;
 * otherwise the previous one comes back. */
static void trial_task(void *arg)
{
    (void)arg;
    int good_since = -1;
    uint32_t beats = ui_beats();
    health_verdict_t v;
    do {
        vTaskDelay(pdMS_TO_TICKS(2000));
        health_t h = { .started = s_started };
        uint32_t b = ui_beats();
        h.screen = b != beats;
        beats = b;
        if (h.started) {
            h.bluetooth = ble_scan_active();
            h.wifi = !net_configured() || net_connected(NULL, 0);
            h.web = h.wifi && (!net_configured() || web_answers());
        }
        s_health = h;
        v = health_judge(&h, (int)(esp_timer_get_time() / 1000000), &good_since);
    } while (v == HEALTH_WAIT);
    if (v == HEALTH_KEEP) {
        if (esp_ota_mark_app_valid_cancel_rollback() == ESP_OK) {
            s_trial = false;
            ESP_LOGI(TAG, "new version confirmed");
        }
    } else {
        ESP_LOGE(TAG, "new version failed its trial; going back");
        /* Nothing of the failed version may be needed for this, saving included. */
        esp_ota_mark_app_invalid_rollback_and_reboot();
    }
    vTaskDelete(NULL);
}

void ota_start(void)
{
    esp_ota_img_states_t state;
    const esp_partition_t *p = esp_ota_get_running_partition();
    if (esp_ota_get_state_partition(p, &state) == ESP_OK && state == ESP_OTA_IMG_PENDING_VERIFY) {
        s_trial = true;
        if (xTaskCreate(trial_task, "ota_trial", 4096, NULL, 2, NULL) != pdPASS) {
            ESP_LOGE(TAG, "no trial task");   /* unconfirmed: the next restart goes back */
        }
    }
}

void ota_started(void)
{
    s_started = true;
}

void ota_trial_text(char *buf, size_t n)
{
    buf[0] = '\0';
    if (s_trial) {
        health_t h = s_health;
        snprintf(buf, n, " | on trial, waiting for:%s%s%s%s%s%s", h.started ? "" : " startup",
                 h.screen ? "" : " screen", h.bluetooth ? "" : " bluetooth", h.wifi ? "" : " wifi",
                 h.web ? "" : " web",
                 h.started && h.screen && h.bluetooth && h.wifi && h.web ? " a few more seconds" : "");
    }
}

static esp_err_t fail(httpd_req_t *req, const char *status, const char *msg)
{
    ESP_LOGE(TAG, "%s", msg);
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_sendstr(req, msg);
}

static void restart_task(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(1000));   /* let the answer go out */
    brushes_save();
    esp_restart();
}

/* Exactly n bytes of the body; gives up after 4 timeouts in a row. */
static bool receive(httpd_req_t *req, char *buf, size_t n)
{
    int timeouts = 0;
    while (n > 0) {
        int r = httpd_req_recv(req, buf, n);
        if (r == HTTPD_SOCK_ERR_TIMEOUT && ++timeouts < 4) {
            continue;
        }
        if (r <= 0) {
            return false;
        }
        timeouts = 0;
        buf += r;
        n -= r;
    }
    return true;
}

esp_err_t ota_receive(httpd_req_t *req)
{
    const esp_partition_t *next = esp_ota_get_next_update_partition(NULL);
    if (!next) {
        return fail(req, "500 Internal Server Error", "No update partition: flash once over USB first\n");
    }
    if (req->content_len < 0x10000 || req->content_len > next->size) {
        return fail(req, "400 Bad Request", "Wrong size for a firmware image\n");
    }
    /* The first part is checked in memory; a wrong file never reaches flash. */
    char *buf = malloc(PART);
    if (!buf) {
        return fail(req, "500 Internal Server Error", "Out of memory\n");
    }
    if (!receive(req, buf, PART)) {
        free(buf);
        return fail(req, "400 Bad Request", "Upload interrupted. Nothing was changed.\n");
    }
    const char *problem = ota_image_problem((const uint8_t *)buf, PART);
    if (problem) {
        free(buf);
        return fail(req, "400 Bad Request", problem);
    }
    esp_ota_handle_t h;
    if (esp_ota_begin(next, OTA_WITH_SEQUENTIAL_WRITES, &h) != ESP_OK) {
        free(buf);
        return fail(req, "500 Internal Server Error", "Could not start the update\n");
    }
    ESP_LOGI(TAG, "receiving %u bytes into %s", (unsigned)req->content_len, next->label);
    size_t left = req->content_len - PART;
    esp_err_t err = esp_ota_write(h, buf, PART);
    while (left > 0 && err == ESP_OK) {
        size_t n = left < PART ? left : PART;
        err = receive(req, buf, n) ? esp_ota_write(h, buf, n) : ESP_FAIL;
        left -= n;
    }
    free(buf);
    if (err != ESP_OK) {
        esp_ota_abort(h);
        return fail(req, "400 Bad Request", "Upload interrupted. The running version is unchanged.\n");
    }
    /* Checks the image, including its signature. */
    err = esp_ota_end(h);
    if (err != ESP_OK) {
        return fail(req, "400 Bad Request",
                    err == ESP_ERR_OTA_VALIDATE_FAILED ? "Rejected: not signed with this Box's key\n"
                                                       : "Rejected: the image is damaged\n");
    }
    if (esp_ota_set_boot_partition(next) != ESP_OK) {
        return fail(req, "500 Internal Server Error", "Could not switch to the new version\n");
    }
    ESP_LOGI(TAG, "update stored; restarting");
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_sendstr(req, "OK, restarting\n");
    xTaskCreate(restart_task, "ota_restart", 4096, NULL, 5, NULL);
    return ESP_OK;
}
