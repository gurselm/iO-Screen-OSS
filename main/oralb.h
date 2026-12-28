/*
 * Oral-B toothbrush BLE advertisement decoder.
 *
 * The brush broadcasts its live status in the manufacturer-specific data of
 * its advertisements (company ID 0x00DC, Procter & Gamble). Layout follows
 * the MIT-licensed oralb-ble / bleparser decoders used by Home Assistant:
 *
 *   [0] protocol version   [1] model id        [2] (unused)
 *   [3] state              [4] pressure flags  [5] minutes  [6] seconds
 *   [7] mode               [8] sector          [9] sector timer  [10] sectors
 *
 * Bytes 9 and 10 are only present in 11-byte payloads. Plain C, no ESP-IDF
 * dependencies, so tests/test_oralb.c builds it on the host.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ORALB_COMPANY_ID 0x00DC

enum {
    ORALB_STATE_UNKNOWN = 0,
    ORALB_STATE_INIT = 1,
    ORALB_STATE_IDLE = 2,
    ORALB_STATE_RUNNING = 3,
    ORALB_STATE_CHARGING = 4,
    ORALB_STATE_SETUP = 5,
    ORALB_STATE_FLIGHT_MENU = 6,
    ORALB_STATE_SELECTION_MENU = 8,
    ORALB_STATE_OFF = 9,
    ORALB_STATE_POST_BRUSH = 10,
    ORALB_STATE_SLEEPING = 115,
    ORALB_STATE_TRANSPORT = 116,
};

typedef enum {
    ORALB_PRESSURE_NORMAL,
    ORALB_PRESSURE_HIGH,
    ORALB_PRESSURE_BUTTON,
    ORALB_PRESSURE_POWER_BUTTON,
} oralb_pressure_t;

typedef struct {
    uint8_t protocol;
    uint8_t model_id;
    uint8_t state;
    uint8_t pressure_raw;
    uint16_t brush_time_s;
    uint8_t mode;
    uint8_t sector_raw;
    bool has_sector_info;  /* 11-byte payload */
    uint8_t sector_timer;
    uint8_t num_sectors;
    bool is_io;
} oralb_adv_t;

/* mfg points at manufacturer data INCLUDING the 2-byte little-endian company
 * ID, as it appears in the advertisement. Returns false if it isn't Oral-B. */
bool oralb_parse(const uint8_t *mfg, size_t len, oralb_adv_t *out);

oralb_pressure_t oralb_pressure(uint8_t raw);
/* 0 = no sector, else 1..N. Only meaningful while running. */
int oralb_sector(const oralb_adv_t *a);
/* Number of sectors in the brushing program (defaults to 4). */
int oralb_sector_count(const oralb_adv_t *a);

const char *oralb_state_str(uint8_t state);
const char *oralb_mode_str(bool is_io, uint8_t mode);
const char *oralb_model_str(uint8_t model_id);
