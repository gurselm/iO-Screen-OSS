#include "history.h"

#include <stddef.h>
#include <string.h>

#include "esp_log.h"
#include "esp_partition.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#define MAGIC 0x31534F69u   /* "iOS1" */
#define SECTOR 4096
#define PER_SECTOR ((int)(SECTOR / sizeof(history_rec_t)))

static const char *TAG = "history";
static const esp_partition_t *s_part;
static SemaphoreHandle_t s_mutex;
static int s_slots;             /* records that fit in the partition */
static int s_next;              /* where the next record goes */
static uint32_t s_seq;          /* newest record's number, 0 = empty */
static history_rec_t s_buf[SECTOR / sizeof(history_rec_t)];   /* one sector */

static uint32_t crc32(const void *data, size_t n)
{
    const uint8_t *p = data;
    uint32_t c = ~0u;
    while (n--) {
        c ^= *p++;
        for (int i = 0; i < 8; i++) {
            c = (c >> 1) ^ (0xEDB88320u & -(c & 1));
        }
    }
    return ~c;
}

static bool valid(const history_rec_t *r)
{
    return r->magic == MAGIC && r->crc == crc32(r, offsetof(history_rec_t, crc));
}

static bool blank(const history_rec_t *r)
{
    const uint8_t *p = (const uint8_t *)r;
    for (size_t i = 0; i < sizeof(*r); i++) {
        if (p[i] != 0xFF) {
            return false;
        }
    }
    return true;
}

static bool load_sector(int sector)
{
    return esp_partition_read(s_part, (size_t)sector * SECTOR, s_buf, SECTOR) == ESP_OK;
}

void history_init(void)
{
    s_part = NULL;
    s_next = 0;
    s_seq = 0;
    if (!s_mutex) {
        s_mutex = xSemaphoreCreateMutex();
    }
    const esp_partition_t *p =
        esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "history");
    if (!p || !s_mutex) {
        ESP_LOGE(TAG, "no history partition");
        return;
    }
    s_part = p;
    s_slots = p->size / SECTOR * PER_SECTOR;
    int count = 0;
    for (int s = 0; s < s_slots / PER_SECTOR; s++) {
        if (!load_sector(s)) {
            continue;
        }
        for (int i = 0; i < PER_SECTOR; i++) {
            if (valid(&s_buf[i])) {
                count++;
                if (s_buf[i].seq > s_seq) {
                    s_seq = s_buf[i].seq;
                    s_next = (s * PER_SECTOR + i + 1) % s_slots;
                }
            }
        }
    }
    ESP_LOGI(TAG, "%d of %d records used", count, s_slots);
}

uint32_t history_append(history_rec_t *r)
{
    if (!s_part) {
        return 0;
    }
    uint32_t id = 0;
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    /* Skip slots a power loss left half-written. Each sector is erased on
     * reaching its first slot, so this always ends. */
    while (s_next % PER_SECTOR != 0) {
        history_rec_t old;
        if (esp_partition_read(s_part, s_next * sizeof(old), &old, sizeof(old)) == ESP_OK &&
            blank(&old)) {
            break;
        }
        s_next = (s_next + 1) % s_slots;
    }
    esp_err_t err = ESP_OK;
    if (s_next % PER_SECTOR == 0) {
        err = esp_partition_erase_range(s_part, s_next * sizeof(*r), SECTOR);
    }
    if (err == ESP_OK) {
        r->magic = MAGIC;
        r->seq = s_seq + 1;
        if (!r->id) {
            r->id = r->seq;
        }
        memset(r->reserved, 0, sizeof(r->reserved));
        r->crc = crc32(r, offsetof(history_rec_t, crc));
        err = esp_partition_write(s_part, s_next * sizeof(*r), r, sizeof(*r));
    }
    if (err == ESP_OK) {
        s_seq = r->seq;
        s_next = (s_next + 1) % s_slots;
        id = r->id;
        ESP_LOGI(TAG, "saved session %u: %u s, too hard %ux", (unsigned)id, r->secs, r->high_count);
    } else {
        ESP_LOGE(TAG, "write failed: %d", err);
    }
    xSemaphoreGive(s_mutex);
    return id;
}

int history_recent(const uint8_t addr[6], history_rec_t *out, int max)
{
    if (!s_part || !s_seq) {
        return 0;
    }
    int n = 0, loaded = -1;
    uint32_t last_id = 0;
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    for (int k = 1; k <= s_slots && n < max; k++) {
        int slot = (s_next - k + s_slots) % s_slots;
        if (slot / PER_SECTOR != loaded) {
            if (!load_sector(slot / PER_SECTOR)) {
                break;
            }
            loaded = slot / PER_SECTOR;
        }
        const history_rec_t *r = &s_buf[slot % PER_SECTOR];
        if (!valid(r) || memcmp(r->addr, addr, 6) != 0 || r->id == last_id) {
            continue;
        }
        last_id = r->id;
        out[n++] = *r;
    }
    xSemaphoreGive(s_mutex);
    return n;
}

void history_each(void (*cb)(const history_rec_t *r, void *arg), void *arg)
{
    if (!s_part) {
        return;
    }
    for (int k = 0; k < s_slots; k++) {
        history_rec_t r;
        xSemaphoreTake(s_mutex, portMAX_DELAY);
        esp_err_t err = esp_partition_read(s_part, ((s_next + k) % s_slots) * sizeof(r), &r, sizeof(r));
        xSemaphoreGive(s_mutex);
        if (err == ESP_OK && valid(&r)) {
            cb(&r, arg);
        }
    }
}

/* A resumed session is stored again, perhaps after one of another brush. The
 * newest records are held back until no later part of them is to be expected. */
#define HELD 8
typedef struct {
    void (*cb)(const history_rec_t *r, void *arg);
    void *arg;
    history_rec_t r[HELD];
    int n;
} held_t;

static void hold(const history_rec_t *r, void *arg)
{
    held_t *h = arg;
    for (int i = 0; i < h->n; i++) {
        if (h->r[i].id == r->id) {
            h->r[i] = *r;
            return;
        }
    }
    if (h->n == HELD) {
        h->cb(&h->r[0], h->arg);
        memmove(&h->r[0], &h->r[1], sizeof(h->r[0]) * --h->n);
    }
    h->r[h->n++] = *r;
}

void history_sessions(void (*cb)(const history_rec_t *r, void *arg), void *arg)
{
    held_t h = { .cb = cb, .arg = arg };
    history_each(hold, &h);
    for (int i = 0; i < h.n; i++) {
        cb(&h.r[i], arg);
    }
}
