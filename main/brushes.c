#include "brushes.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "history.h"
#include "nvs.h"
#include "wallclock.h"

static const char *TAG = "brushes";
static brush_t s_slots[BRUSH_SLOTS];
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
/* Last raw payload per slot, so the log only shows changes. */
static uint8_t s_last_raw[BRUSH_SLOTS][16];
static int s_last_raw_len[BRUSH_SLOTS];

/* Marks the seconds leading up to each brush time in from..to. */
static void mark_high(pressure_map_t *m, int from, int to)
{
    for (int t = from; t <= to; t++) {
        int s = t > 0 ? t - 1 : 0;
        if (s < BRUSH_MAP_S) {
            m->w[s / 32] |= 1u << (s % 32);
        }
    }
}

/* Names are stored per Bluetooth address, so they follow the brush whatever
 * slot it lands in, and come back if it is forgotten and paired again. */
static void name_key(const uint8_t addr[6], char key[16])
{
    snprintf(key, 16, "n%02X%02X%02X%02X%02X%02X", addr[5], addr[4], addr[3], addr[2], addr[1],
             addr[0]);
}

static void load_name(nvs_handle_t h, const uint8_t addr[6], char name[BRUSH_NAME_MAX + 1])
{
    char key[16];
    size_t len = BRUSH_NAME_MAX + 1;
    name_key(addr, key);
    if (nvs_get_str(h, key, name, &len) != ESP_OK) {
        name[0] = '\0';
    }
}

/* Earlier versions stored names per slot ("name0"); move them to the brush
 * in that slot, now or when one is next paired to it. */
static void migrate_slot_names(nvs_handle_t h)
{
    for (int i = 0; i < BRUSH_SLOTS; i++) {
        char old[8], slot[8], key[16], name[BRUSH_NAME_MAX + 1];
        uint8_t addr[6];
        size_t nlen = sizeof(name), alen = sizeof(addr);
        snprintf(old, sizeof old, "name%d", i);
        snprintf(slot, sizeof slot, "slot%d", i);
        if (nvs_get_str(h, old, name, &nlen) != ESP_OK ||
            nvs_get_blob(h, slot, addr, &alen) != ESP_OK || alen != 6) {
            continue;
        }
        name_key(addr, key);
        size_t have = 0;
        if (nvs_get_str(h, key, NULL, &have) == ESP_OK || nvs_set_str(h, key, name) == ESP_OK) {
            nvs_erase_key(h, old);
            nvs_commit(h);
            ESP_LOGI(TAG, "moved name of slot %d to its brush", i + 1);
        }
    }
}

/* Turns the current run into the last session and fills in its history
 * record; t is the Unix time now, 0 if unknown. Returns false if it was too short to count. */
static bool finish_session(brush_t *b, int64_t now, uint32_t t, bool approx, history_rec_t *r)
{
    if (b->session_s < BRUSH_MIN_SESSION_S) {
        return false;
    }
    int64_t end = b->last_running_us;
    b->has_last_session = true;
    b->last_session_s = b->session_s;
    b->last_high_pressure_count = b->high_pressure_count;
    b->last_high_map = b->high_map;
    b->last_session_end_us = end;
    b->last_session_time = t ? t - (uint32_t)((now - end) / 1000000) : 0;
    b->last_session_approx = approx;

    memset(r, 0, sizeof(*r));
    r->id = b->session_id;
    r->time = b->last_session_time;
    memcpy(r->addr, b->addr, 6);
    r->secs = b->session_s;
    r->high_count = b->high_pressure_count;
    r->approx = approx;
    r->mode = b->adv.mode;
    r->high_map = b->high_map;
    return true;
}

static void restore_last(brush_t *b, const history_rec_t *r)
{
    b->has_last_session = true;
    b->last_session_s = r->secs;
    b->last_high_pressure_count = r->high_count;
    b->last_high_map = r->high_map;
    b->last_session_end_us = 0;
    b->last_session_time = r->time;
    b->last_session_approx = r->approx;
}

static void save_model(int i, uint8_t model_id)
{
    nvs_handle_t h;
    if (nvs_open("brushes", NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    char key[8];
    snprintf(key, sizeof key, "model%d", i);
    nvs_set_u8(h, key, model_id);
    nvs_commit(h);
    nvs_close(h);
}

static void slot_key(int i, char key[8])
{
    snprintf(key, 8, "slot%d", i);
}

static void save_slot(int i, const uint8_t *addr)
{
    nvs_handle_t h;
    if (nvs_open("brushes", NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    char key[8];
    slot_key(i, key);
    if (addr) {
        nvs_set_blob(h, key, addr, 6);
    } else {
        nvs_erase_key(h, key);
    }
    nvs_commit(h);
    nvs_close(h);
}

void brushes_init(void)
{
    nvs_handle_t h;
    if (nvs_open("brushes", NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    migrate_slot_names(h);
    for (int i = 0; i < BRUSH_SLOTS; i++) {
        char key[8];
        size_t len = 6;
        slot_key(i, key);
        if (nvs_get_blob(h, key, s_slots[i].addr, &len) == ESP_OK && len == 6) {
            s_slots[i].assigned = true;
            load_name(h, s_slots[i].addr, s_slots[i].name);
            history_rec_t last;
            if (history_recent(s_slots[i].addr, &last, 1) == 1) {
                restore_last(&s_slots[i], &last);
            }
            char mkey[8];
            snprintf(mkey, sizeof mkey, "model%d", i);
            s_slots[i].has_model = nvs_get_u8(h, mkey, &s_slots[i].model_id) == ESP_OK;
            const uint8_t *a = s_slots[i].addr;
            ESP_LOGI(TAG, "slot %d: %02X:%02X:%02X:%02X:%02X:%02X \"%s\"", i + 1,
                     a[5], a[4], a[3], a[2], a[1], a[0], s_slots[i].name);
        }
    }
    nvs_close(h);
}

void brushes_on_adv(const uint8_t addr[6], int8_t rssi, const oralb_adv_t *adv,
                    const uint8_t *raw, int raw_len)
{
    int64_t now = esp_timer_get_time();
    bool approx;
    uint32_t wall = wallclock_now(&approx);
    int slot = -1;
    bool newly_assigned = false;
    bool model_changed = false;
    bool finished = false;
    history_rec_t rec;

    portENTER_CRITICAL(&s_lock);
    for (int i = 0; i < BRUSH_SLOTS; i++) {
        if (s_slots[i].assigned && memcmp(s_slots[i].addr, addr, 6) == 0) {
            slot = i;
            break;
        }
    }
    /* Only bind a new brush when it's actually brushing, so a passing
     * neighbour's brush on standby doesn't grab a free slot. */
    if (slot < 0 && adv->state == ORALB_STATE_RUNNING) {
        for (int i = 0; i < BRUSH_SLOTS; i++) {
            if (!s_slots[i].assigned) {
                memset(&s_slots[i], 0, sizeof(s_slots[i]));
                s_slots[i].assigned = true;
                memcpy(s_slots[i].addr, addr, 6);
                slot = i;
                newly_assigned = true;
                break;
            }
        }
    }
    if (slot >= 0) {
        brush_t *b = &s_slots[slot];
        bool was_running = b->running;
        bool was_high = b->heard && oralb_pressure(b->adv.pressure_raw) == ORALB_PRESSURE_HIGH;
        bool running = adv->state == ORALB_STATE_RUNNING;
        bool high = oralb_pressure(adv->pressure_raw) == ORALB_PRESSURE_HIGH;

        /* A long silence, or the timer going back, means a new run whose
         * predecessor's end was never heard. */
        if (was_running && (!running || adv->brush_time_s < b->session_s ||
                            now - b->last_running_us >= BRUSH_RESUME_S * 1000000LL)) {
            finished = finish_session(b, now, wall, approx, &rec);
            was_running = false;
            b->running = false;
        }
        if (running && !was_running) {
            /* The brush keeps its timer over a short pause. */
            bool resumed = b->session_s > 0 && adv->brush_time_s >= b->session_s &&
                           now - b->last_running_us < BRUSH_RESUME_S * 1000000LL;
            if (!resumed) {
                b->session_s = 0;
                b->session_id = 0;
                b->high_pressure_count = 0;
                memset(&b->high_map, 0, sizeof(b->high_map));
            }
        }
        if (running) {
            if (high) {
                /* If it was already high, also cover missed adverts. */
                mark_high(&b->high_map, was_running && was_high ? b->session_s : adv->brush_time_s,
                          adv->brush_time_s);
            }
            b->session_s = adv->brush_time_s;
            b->last_running_us = now;
            if (high && !was_high) {
                b->high_pressure_count++;
            }
        }
        if (!b->has_model || b->model_id != adv->model_id) {
            b->has_model = true;
            b->model_id = adv->model_id;
            model_changed = true;
        }
        b->running = running;
        b->heard = true;
        b->last_heard_us = now;
        b->rssi = rssi;
        b->adv = *adv;
    }
    portEXIT_CRITICAL(&s_lock);

    if (finished) {
        uint32_t id = history_append(&rec);
        portENTER_CRITICAL(&s_lock);
        brush_t *b = &s_slots[slot];
        if (b->assigned && memcmp(b->addr, addr, 6) == 0 && !b->running) {
            b->session_id = id;
        }
        portEXIT_CRITICAL(&s_lock);
    }
    if (newly_assigned) {
        ESP_LOGI(TAG, "bound %s to slot %d", oralb_model_str(adv->model_id), slot + 1);
        save_slot(slot, addr);
        char name[BRUSH_NAME_MAX + 1] = {0};
        nvs_handle_t h;
        if (nvs_open("brushes", NVS_READWRITE, &h) == ESP_OK) {
            migrate_slot_names(h);
            load_name(h, addr, name);
            nvs_close(h);
        }
        history_rec_t last;
        bool have_last = history_recent(addr, &last, 1) == 1;
        portENTER_CRITICAL(&s_lock);
        if (s_slots[slot].assigned && memcmp(s_slots[slot].addr, addr, 6) == 0) {
            memcpy(s_slots[slot].name, name, sizeof(name));
            if (have_last) {
                restore_last(&s_slots[slot], &last);
            }
        }
        portEXIT_CRITICAL(&s_lock);
    }
    if (model_changed) {
        save_model(slot, adv->model_id);   /* once per brush, not per advert */
    }

    /* Raw log of every change, for checking the byte layout on real brushes. */
    int key = slot >= 0 ? slot : -1;
    if (key >= 0 && raw_len <= (int)sizeof(s_last_raw[0]) &&
        (raw_len != s_last_raw_len[key] || memcmp(raw, s_last_raw[key], raw_len) != 0)) {
        memcpy(s_last_raw[key], raw, raw_len);
        s_last_raw_len[key] = raw_len;
        char hex[3 * 16 + 1] = {0};
        for (int i = 0; i < raw_len; i++) {
            snprintf(hex + 3 * i, 4, "%02X ", raw[i]);
        }
        ESP_LOGI(TAG, "slot %d rssi %d: %s| %s %u:%02u %s p=0x%02X sec=%d/%d", key + 1, rssi, hex,
                 oralb_state_str(adv->state), adv->brush_time_s / 60, adv->brush_time_s % 60,
                 oralb_mode_str(adv->is_io, adv->mode), adv->pressure_raw, oralb_sector(adv),
                 oralb_sector_count(adv));
    } else if (key < 0) {
        ESP_LOGD(TAG, "unbound Oral-B %02X:%02X state %u", addr[1], addr[0], adv->state);
    }
}

void brushes_snapshot(brush_t out[BRUSH_SLOTS])
{
    portENTER_CRITICAL(&s_lock);
    memcpy(out, s_slots, sizeof(s_slots));
    portEXIT_CRITICAL(&s_lock);
}

void brushes_forget(int slot)
{
    if (slot < 0 || slot >= BRUSH_SLOTS) {
        return;
    }
    portENTER_CRITICAL(&s_lock);
    memset(&s_slots[slot], 0, sizeof(s_slots[slot]));
    s_last_raw_len[slot] = 0;
    portEXIT_CRITICAL(&s_lock);
    save_slot(slot, NULL);
    ESP_LOGI(TAG, "slot %d cleared", slot + 1);
}

void brushes_set_name(int slot, const char *name)
{
    if (slot < 0 || slot >= BRUSH_SLOTS) {
        return;
    }
    char clean[BRUSH_NAME_MAX + 1] = {0};
    if (name) {
        /* Trim surrounding spaces. */
        while (*name == ' ') {
            name++;
        }
        strncpy(clean, name, BRUSH_NAME_MAX);
        for (int n = strlen(clean); n > 0 && clean[n - 1] == ' '; n--) {
            clean[n - 1] = '\0';
        }
    }
    uint8_t addr[6];
    portENTER_CRITICAL(&s_lock);
    bool assigned = s_slots[slot].assigned;
    if (assigned) {
        memcpy(s_slots[slot].name, clean, sizeof(clean));
        memcpy(addr, s_slots[slot].addr, sizeof(addr));
    }
    portEXIT_CRITICAL(&s_lock);
    if (!assigned) {
        return;
    }

    nvs_handle_t h;
    if (nvs_open("brushes", NVS_READWRITE, &h) == ESP_OK) {
        char nkey[16];
        name_key(addr, nkey);
        if (clean[0]) {
            nvs_set_str(h, nkey, clean);
        } else {
            nvs_erase_key(h, nkey);
        }
        nvs_commit(h);
        nvs_close(h);
    }
    ESP_LOGI(TAG, "slot %d named \"%s\"", slot + 1, clean);
}
