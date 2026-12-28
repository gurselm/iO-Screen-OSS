#include "ota_image.h"

#include <string.h>

/* Offsets from ESP-IDF's esp_image_header_t and esp_app_desc_t. */
#define CHIP_ID_AT 12
#define CHIP_ESP32S3 9
#define DESC_AT 32
#define PROJECT_AT (DESC_AT + 48)

const char *ota_image_problem(const uint8_t *h, size_t n)
{
    static const uint8_t desc_magic[4] = { 0x32, 0x54, 0xCD, 0xAB };
    if (n < OTA_HEAD_MIN || h[0] != 0xE9) {
        return "Not a firmware file. Nothing was changed.\n";
    }
    if ((h[CHIP_ID_AT] | h[CHIP_ID_AT + 1] << 8) != CHIP_ESP32S3) {
        return "Firmware for a different chip. Nothing was changed.\n";
    }
    if (memcmp(h + DESC_AT, desc_magic, 4) != 0 ||
        memcmp(h + PROJECT_AT, "io_screen", sizeof "io_screen") != 0) {
        return "Not an iO Screen firmware. Nothing was changed.\n";
    }
    return NULL;
}
