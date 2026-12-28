/*
 * Updates over Wi-Fi. web.c receives the image; ESP-IDF checks its signature
 * against the key of the running version before switching to it. A new
 * version must reconnect to Wi-Fi within 3 minutes of starting, or the Box
 * goes back to the previous one.
 */
#pragma once

#include "esp_http_server.h"

/* Call once at startup. */
void ota_start(void);
/* POST /api/update handler body, after the password check. */
esp_err_t ota_receive(httpd_req_t *req);
