#include "ota.h"

#include <stdlib.h>

#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "net.h"
#include "ota_image.h"

#define CONFIRM_TIMEOUT_S 180
#define PART 4096   /* smaller than the smallest size accepted below */

static const char *TAG = "ota";

/* A new version proves itself by getting back online, so a broken one can
 * still be replaced over Wi-Fi; without Wi-Fi set up, by running a while. */
static void confirm_task(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(20000));
    for (int s = 20; s < CONFIRM_TIMEOUT_S && net_configured() && !net_connected(NULL, 0); s++) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    if (!net_configured() || net_connected(NULL, 0)) {
        esp_ota_mark_app_valid_cancel_rollback();
        ESP_LOGI(TAG, "new version confirmed");
    } else {
        ESP_LOGE(TAG, "new version did not get online; going back");
        esp_ota_mark_app_invalid_rollback_and_reboot();
    }
    vTaskDelete(NULL);
}

void ota_start(void)
{
    esp_ota_img_states_t state;
    const esp_partition_t *p = esp_ota_get_running_partition();
    if (esp_ota_get_state_partition(p, &state) == ESP_OK && state == ESP_OTA_IMG_PENDING_VERIFY) {
        xTaskCreate(confirm_task, "ota_confirm", 3072, NULL, 2, NULL);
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
    xTaskCreate(restart_task, "ota_restart", 2048, NULL, 5, NULL);
    return ESP_OK;
}
