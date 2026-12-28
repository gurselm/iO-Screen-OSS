/* Continuous passive BLE scan; hands Oral-B advertisements to brushes.c. */
#include "ble_scan.h"

#include "brushes.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "oralb.h"

static const char *TAG = "ble";
static uint8_t s_own_addr_type;
static volatile bool s_ready;   /* the Bluetooth host is up */

static void start_scan(void);

static int gap_event(struct ble_gap_event *ev, void *arg)
{
    (void)arg;
    switch (ev->type) {
    case BLE_GAP_EVENT_DISC: {
        struct ble_hs_adv_fields f;
        if (ble_hs_adv_parse_fields(&f, ev->disc.data, ev->disc.length_data) != 0 ||
            !f.mfg_data || f.mfg_data_len < 2) {
            return 0;
        }
        oralb_adv_t adv;
        if (oralb_parse(f.mfg_data, f.mfg_data_len, &adv)) {
            brushes_on_adv(ev->disc.addr.val, ev->disc.rssi, &adv, f.mfg_data, f.mfg_data_len);
        }
        return 0;
    }
    case BLE_GAP_EVENT_DISC_COMPLETE:
        start_scan();
        return 0;
    default:
        return 0;
    }
}

static void start_scan(void)
{
    /* Listen half the time and leave the rest to Wi-Fi; a brush in use
     * advertises many times a second. Duplicates must be reported, since the payload changes. */
    struct ble_gap_disc_params p = {
        .itvl = 160,   /* 100 ms, in 0.625 ms units */
        .window = 80,
        .filter_policy = BLE_HCI_SCAN_FILT_NO_WL,
        .limited = 0,
        .passive = 1,
        .filter_duplicates = 0,
    };
    int rc = ble_gap_disc(s_own_addr_type, BLE_HS_FOREVER, &p, gap_event, NULL);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_gap_disc failed: %d", rc);
    } else {
        ESP_LOGI(TAG, "scanning");
    }
}

static void on_sync(void)
{
    ble_hs_util_ensure_addr(0);
    ble_hs_id_infer_auto(0, &s_own_addr_type);
    s_ready = true;
    start_scan();
}

static void on_reset(int reason)
{
    s_ready = false;
    ESP_LOGW(TAG, "host reset, reason %d", reason);
}

static void host_task(void *arg)
{
    (void)arg;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

void ble_scan_start(void)
{
    ESP_ERROR_CHECK(nimble_port_init());
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.reset_cb = on_reset;
    nimble_port_freertos_init(host_task);
}

void ble_scan_poll(void)
{
    static int64_t next;
    int64_t now = esp_timer_get_time();
    if (now < next) {
        return;
    }
    next = now + 5 * 1000000;
    if (s_ready && !ble_scan_active()) {
        ESP_LOGW(TAG, "not scanning; starting again");
        start_scan();
    }
}

bool ble_scan_active(void)
{
    return ble_hs_synced() && ble_gap_disc_active();
}
