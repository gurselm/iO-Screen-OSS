/*
 * Updates over Wi-Fi. web.c receives the image; ESP-IDF checks its signature
 * against the key of the running version before switching to it. A new
 * version is on trial: within 3 minutes of starting the screen, Bluetooth,
 * Wi-Fi and the web server must all work for 10 seconds, or the Box goes back
 * to the previous one. So does any restart before that.
 */
#pragma once

#include "esp_http_server.h"

/* Call first at startup, so that a start that gets stuck is undone too. */
void ota_start(void);
/* Call when everything has been started. */
void ota_started(void);
/* " | on trial, waiting for: ..." until this version is confirmed, else "". */
void ota_trial_text(char *buf, size_t n);
/* POST /api/update handler body, after the password check. */
esp_err_t ota_receive(httpd_req_t *req);
