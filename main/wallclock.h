/*
 * Date and time, from the internet when Wi-Fi is set up. The BOX-3 has no
 * battery-backed clock: without Wi-Fi the time is set on the screen or over
 * USB (tools/box.py time) and saved every 10 minutes. After a power loss it
 * carries on from the last saved time, so it runs late by however long the
 * power was off and is marked approximate until the next sync.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

void wallclock_init(void);
/* Unix time, 0 if it was never set. approx may be NULL. */
uint32_t wallclock_now(bool *approx);
/* tz is a POSIX TZ string such as "PST8PDT,M3.2.0,M11.1.0". */
void wallclock_set(uint32_t epoch, const char *tz);
/* Set by hand, as a clock on the wall shows it: tm_year to tm_min. Keeps the
 * time zone. False if there is no such time. */
struct tm;
bool wallclock_set_local(const struct tm *local);
/* The system time was just set from the internet; safe from any task. */
void wallclock_synced(void);
/* Call regularly; saves the time when it is due. */
void wallclock_poll(void);
