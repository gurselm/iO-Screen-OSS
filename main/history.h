/*
 * Session history in its own flash partition: a circular log of fixed-size
 * records that survives power loss. When it is full, the oldest 64 sessions
 * are erased to make room. Every record has a CRC, so one cut short by a
 * power loss is skipped.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "brushes.h"

typedef struct {
    uint32_t magic, seq;        /* filled in by history_append */
    /* Records with the same id are one session that was paused and resumed;
     * the newest one counts. 0 on append = new session. */
    uint32_t id;
    uint32_t time;              /* Unix time of the end, 0 = unknown */
    uint8_t addr[6];
    uint16_t secs;
    uint16_t high_count;
    uint8_t approx;             /* clock was not synced since a power loss */
    uint8_t mode;
    pressure_map_t high_map;
    uint8_t reserved[16];
    uint32_t crc;
} history_rec_t;

_Static_assert(sizeof(history_rec_t) == 64, "flash layout");

void history_init(void);
/* Stores the record and returns its session id (0 if it could not). */
uint32_t history_append(history_rec_t *r);
/* Newest first; returns how many sessions were found, up to max. */
int history_recent(const uint8_t addr[6], history_rec_t *out, int max);
/* Every stored record, oldest first, superseded ones included. */
void history_each(void (*cb)(const history_rec_t *r, void *arg), void *arg);
/* Every session once, in its final form, oldest first. */
void history_sessions(void (*cb)(const history_rec_t *r, void *arg), void *arg);
