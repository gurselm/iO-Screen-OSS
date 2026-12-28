#include "net.h"

#include <stdio.h>
#include <string.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "mdns.h"
#include "nvs.h"
#include "wallclock.h"
#include "web.h"

static const char *TAG = "net";
static esp_timer_handle_t s_retry;
static volatile bool s_configured, s_connected;
static volatile int s_error;
static int s_fails;
static bool s_driver;           /* Wi-Fi driver initialised */
static char s_ip[16];

static void on_time(struct timeval *tv)
{
    (void)tv;
    wallclock_synced();
}

static void retry(void *arg)
{
    (void)arg;
    if (s_configured) {
        esp_wifi_connect();
    }
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        s_connected = false;
        s_error = ((wifi_event_sta_disconnected_t *)data)->reason;
        if (s_configured) {
            int wait = s_fails < 3 ? 2 << s_fails : 16;   /* a router may ignore us for a while after a power cut */
            s_fails++;
            ESP_LOGW(TAG, "disconnected, reason %d; next try in %d s", s_error, wait);
            esp_timer_stop(s_retry);
            esp_timer_start_once(s_retry, wait * 1000000LL);
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *e = data;
        snprintf(s_ip, sizeof s_ip, IPSTR, IP2STR(&e->ip_info.ip));
        s_connected = true;
        s_error = 0;
        s_fails = 0;
        ESP_LOGI(TAG, "connected, http://%s", s_ip);
        esp_netif_sntp_start();
    }
}

static bool init_driver(void)
{
    if (s_driver) {
        return true;
    }
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_t *sta = esp_netif_create_default_wifi_sta();
    esp_netif_set_hostname(sta, "io-screen");
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    esp_err_t err = esp_wifi_init(&cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "wifi init failed: %s", esp_err_to_name(err));
        return false;
    }
    const esp_timer_create_args_t t = { .callback = retry, .name = "wifi_retry" };
    ESP_ERROR_CHECK(esp_timer_create(&t, &s_retry));
    /* Only our own saved network is used, not one another firmware left. */
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL));
    s_driver = true;

    esp_sntp_config_t sntp = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    sntp.sync_cb = on_time;
    sntp.start = false;   /* on connecting: a request sent earlier is lost and retried late */
    esp_netif_sntp_init(&sntp);
    if (mdns_init() == ESP_OK) {
        mdns_hostname_set("io-screen");
        mdns_instance_name_set("iO Screen");
        mdns_service_add(NULL, "_http", "_tcp", 80, NULL, 0);
    }
    web_start();
    return true;
}

static void connect(const char *ssid, const char *pass)
{
    if (!init_driver()) {
        return;
    }
    wifi_config_t c = { 0 };
    memcpy(c.sta.ssid, ssid, strnlen(ssid, sizeof c.sta.ssid));
    memcpy(c.sta.password, pass, strnlen(pass, sizeof c.sta.password));
    c.sta.threshold.authmode = pass[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    c.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    s_configured = false;   /* no retries for the old network */
    esp_timer_stop(s_retry);
    esp_wifi_stop();
    s_connected = false;
    s_error = 0;
    s_fails = 0;
    esp_err_t err = esp_wifi_set_mode(WIFI_MODE_STA);
    if (err == ESP_OK) {
        err = esp_wifi_set_config(WIFI_IF_STA, &c);
    }
    if (err == ESP_OK) {
        s_configured = true;
        err = esp_wifi_start();
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "wifi start failed: %s", esp_err_to_name(err));
    }
}

void net_start(void)
{
    char ssid[33] = "", pass[65] = "";
    size_t sn = sizeof ssid, pn = sizeof pass;
    nvs_handle_t h;
    if (nvs_open("wifi", NVS_READONLY, &h) == ESP_OK) {
        nvs_get_str(h, "ssid", ssid, &sn);
        nvs_get_str(h, "pass", pass, &pn);
        nvs_close(h);
    }
    if (ssid[0]) {
        connect(ssid, pass);
    } else {
        ESP_LOGI(TAG, "Wi-Fi not set up");
    }
}

void net_set_wifi(const char *ssid, const char *pass)
{
    nvs_handle_t h;
    if (nvs_open("wifi", NVS_READWRITE, &h) == ESP_OK) {
        if (ssid[0]) {
            nvs_set_str(h, "ssid", ssid);
            nvs_set_str(h, "pass", pass);
        } else {
            nvs_erase_all(h);
        }
        nvs_commit(h);
        nvs_close(h);
    }
    if (ssid[0]) {
        connect(ssid, pass);
    } else if (s_driver) {
        s_configured = false;
        esp_timer_stop(s_retry);
        esp_wifi_stop();
        s_connected = false;
    }
}

bool net_connected(char *ip, size_t n)
{
    bool c = s_connected;
    if (ip) {
        snprintf(ip, n, "%s", c ? s_ip : "");
    }
    return c;
}

bool net_configured(void)
{
    return s_configured;
}

int net_last_error(void)
{
    return s_error;
}
