idf_component_register(
    SRCS "main.c" "oralb.c" "brushes.c" "ble_scan.c" "ui.c"
         "history.c" "wallclock.c" "console.c"
         "stats.c" "net.c" "web.c" "auth.c"
         "brightness.c" "backlight.c" "form.c" "ota.c" "ota_image.c" "sound.c" "weather.c" "weather_json.c" "home.c" "font_clock.c"
    INCLUDE_DIRS "."
    EMBED_TXTFILES "index.html"
    REQUIRES bt nvs_flash esp_timer esp_partition
             esp_wifi esp_netif esp_event esp_http_server
             app_update esp_app_format esp_http_client mbedtls esp_driver_gpio
)
