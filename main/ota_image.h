/* Looks at the start of an uploaded file. Plain C, tested on the host. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#define OTA_HEAD_MIN 288   /* image header, first segment header, app description */

/* NULL if the first bytes are an iO Screen firmware for the ESP32-S3,
 * otherwise why not. Doesn't replace the signature check. */
const char *ota_image_problem(const uint8_t *head, size_t n);
