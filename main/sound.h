/*
 * Wakes the screen on sound. The microphones are only measured for
 * loudness, 20 ms at a time; no sound is recorded, kept or sent (the web
 * page can show the last seconds of loudness). The
 * hardware mute switch stops it.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

void sound_start(void);
/* Settings from the web page, kept across restarts. sensitivity 1..3
 * (low, normal, high). */
void sound_set_config(bool enabled, int sensitivity);
void sound_get_config(bool *enabled, int *sensitivity);
/* esp_timer time of the latest loud sound, 0 = none yet. */
int64_t sound_last_us(void);

/* For the meter on the web page. Levels are dB below full scale. */
#define SOUND_SLOTS 32
typedef struct {
    bool enabled, muted;
    uint32_t seq;                 /* slots measured so far, 100 ms each */
    int8_t level[SOUND_SLOTS];    /* oldest first; the last one is slot seq-1 */
    int background;
    int need[3];                  /* what wakes the screen at low, normal, high */
} sound_meter_t;
void sound_get_meter(sound_meter_t *out);
