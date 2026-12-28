/* iO Screen: live Oral-B brushing display for the ESP32-S3-BOX-3. */
#include "backlight.h"
#include "ble_scan.h"
#include "brushes.h"
#include "console.h"
#include "esp_log.h"
#include "history.h"
#include "net.h"
#include "nvs_flash.h"
#include "ota.h"
#include "sound.h"
#include "ui.h"
#include "wallclock.h"
#include "weather.h"

void app_main(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
    ota_start();

    wallclock_init();
    history_init();
    brushes_init();
    backlight_init();
    ui_start();
    ble_scan_start();
    console_start();
    net_start();
    weather_start();
    sound_start();
    ota_started();
    ESP_LOGI("main", "iO Screen running");
}
