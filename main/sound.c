#include "sound.h"

#include <math.h>
#include <stdlib.h>

#include "bsp/esp-bsp.h"
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"

#define RATE 16000
#define BLOCK (RATE / 50)        /* 20 ms */
#define MIC_GAIN_DB 30.0f

static const char *TAG = "sound";
static volatile int64_t s_last_us;
static volatile float s_floor = -100;
static volatile bool s_enabled = false;
static volatile int s_sens = 2;

/* Loudness kept for the meter. Written by the task only; a reader may see a
 * slot change under it, which a meter can live with. */
static volatile int8_t s_slot[SOUND_SLOTS];
static volatile uint32_t s_seq;

/* What wakes the screen at a sensitivity: this much above the background,
 * and never below a minimum. */
static float needed_db(int sens, float floor)
{
    static const float above[] = { 18.0f, 12.0f, 8.0f }, least[] = { -50.0f, -55.0f, -60.0f };
    return fmaxf(floor + above[sens - 1], least[sens - 1]);
}

void sound_set_config(bool enabled, int sensitivity)
{
    s_enabled = enabled;
    s_sens = sensitivity < 1 ? 1 : sensitivity > 3 ? 3 : sensitivity;
    nvs_handle_t h;
    if (nvs_open("sound", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, "on", enabled);
        nvs_set_u8(h, "sens", (uint8_t)s_sens);
        nvs_commit(h);
        nvs_close(h);
    }
}

void sound_get_config(bool *enabled, int *sensitivity)
{
    *enabled = s_enabled;
    *sensitivity = s_sens;
}

int64_t sound_last_us(void)
{
    return s_last_us;
}

static bool muted(void)
{
    return gpio_get_level(BSP_BUTTON_MUTE_IO) == 0;
}

void sound_get_meter(sound_meter_t *m)
{
    uint32_t seq = s_seq;
    float f = s_floor;
    m->enabled = s_enabled;
    m->muted = muted();
    m->seq = seq;
    m->background = (int)lroundf(f);
    for (int i = 0; i < SOUND_SLOTS; i++) {
        m->level[i] = s_slot[(seq + i) % SOUND_SLOTS];
    }
    for (int i = 0; i < 3; i++) {
        m->need[i] = (int)lroundf(needed_db(i + 1, f));
    }
}

/* The mute switch cuts the microphone chip's power, which resets it; it is
 * set up again each time the switch is turned off. As in the BSP's
 * bsp_audio_codec_microphone_init, which keeps no way to free the parts. */
static const audio_codec_ctrl_if_t *s_ctrl;
static const audio_codec_if_t *s_codec;
static esp_codec_dev_handle_t s_mic;

static void close_mic(void)
{
    if (s_mic) {
        esp_codec_dev_close(s_mic);
        esp_codec_dev_delete(s_mic);
        s_mic = NULL;
    }
    if (s_codec) {
        audio_codec_delete_codec_if(s_codec);
        s_codec = NULL;
    }
    if (s_ctrl) {
        audio_codec_delete_ctrl_if(s_ctrl);
        s_ctrl = NULL;
    }
}

static bool open_mic(void)
{
    if (bsp_i2c_init() == ESP_OK && (bsp_audio_get_codec_itf() || bsp_audio_init(NULL) == ESP_OK)) {
        audio_codec_i2c_cfg_t i2c = {
            .port = BSP_I2C_NUM, .addr = ES7210_CODEC_DEFAULT_ADDR, .bus_handle = bsp_i2c_get_handle(),
        };
        s_ctrl = audio_codec_new_i2c_ctrl(&i2c);
    }
    if (s_ctrl) {
        es7210_codec_cfg_t es = { .ctrl_if = s_ctrl };
        s_codec = es7210_codec_new(&es);
    }
    if (s_codec) {
        esp_codec_dev_cfg_t dev = {
            .dev_type = ESP_CODEC_DEV_TYPE_IN, .codec_if = s_codec, .data_if = bsp_audio_get_codec_itf(),
        };
        s_mic = esp_codec_dev_new(&dev);
    }
    esp_codec_dev_sample_info_t fs = {
        .sample_rate = RATE, .channel = 2, .bits_per_sample = 16,
    };
    if (!s_mic || esp_codec_dev_open(s_mic, &fs) != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "microphone not available");
        close_mic();
        return false;
    }
    esp_codec_dev_set_in_gain(s_mic, MIC_GAIN_DB);
    return true;
}

static void task(void *arg)
{
    (void)arg;
    int16_t *buf = malloc(BLOCK * 2 * sizeof(int16_t));
    int warmup = 0, loud = 0, blocks = 0;
    float before = -100, peak = -100;
    while (buf) {
        if (muted() || !s_enabled) {
            close_mic();
            vTaskDelay(pdMS_TO_TICKS(200));
            continue;
        }
        if (!s_mic) {
            vTaskDelay(pdMS_TO_TICKS(300));   /* let the chip power up */
            if (!open_mic()) {
                vTaskDelay(pdMS_TO_TICKS(5000));
                continue;
            }
            warmup = 25;                      /* skip 0.5 s of startup noise */
        }
        if (esp_codec_dev_read(s_mic, buf, BLOCK * 2 * sizeof(int16_t)) != ESP_CODEC_DEV_OK) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        double sum = 0, mean = 0;
        for (int i = 0; i < BLOCK * 2; i++) {
            mean += buf[i];
        }
        mean /= BLOCK * 2;   /* without the DC offset */
        for (int i = 0; i < BLOCK * 2; i++) {
            double v = buf[i] - mean;
            sum += v * v;
        }
        float db = 10.0f * log10f((float)(sum / (BLOCK * 2)) / (32768.0f * 32768.0f) + 1e-12f);
        if (warmup > 0) {
            warmup--;
            s_floor = s_floor < -99 ? db : s_floor;
            continue;
        }
        /* Background: follows quiet quickly and noise slowly (about half a minute),
         * so a running dishwasher doesn't keep the screen on. */
        float f = s_floor;
        f += (db < f ? 0.05f : 0.0007f) * (db - f);
        s_floor = f;
        /* Two blocks in a row must be loud (40 ms: not a single click), so the
         * quieter of them is what counts, for the meter too. */
        float both = fminf(db, before);
        before = db;
        peak = fmaxf(peak, both);
        if (++blocks == 5) {
            s_slot[s_seq % SOUND_SLOTS] = (int8_t)lroundf(peak);
            s_seq = s_seq + 1;
            blocks = 0;
            peak = -100;
        }
        loud = both > needed_db(s_sens, f) ? loud + 1 : 0;
        if (loud == 1) {
            s_last_us = esp_timer_get_time();
            ESP_LOGD(TAG, "sound %.0f dB over %.0f", db, f);
        }
    }
    vTaskDelete(NULL);
}

void sound_start(void)
{
    nvs_handle_t h;
    if (nvs_open("sound", NVS_READONLY, &h) == ESP_OK) {
        uint8_t on = 0, sens = 2;
        nvs_get_u8(h, "on", &on);
        nvs_get_u8(h, "sens", &sens);
        nvs_close(h);
        s_enabled = on;
        s_sens = sens >= 1 && sens <= 3 ? sens : 2;
    }
    xTaskCreate(task, "sound", 4096, NULL, 3, NULL);
}
