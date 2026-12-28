/*
 * Forecast from Open-Meteo (free, no account), refreshed every 30 minutes
 * while on Wi-Fi. The place is found from the home's internet address
 * (ipapi.co, falling back to ipwho.is) unless one is chosen on the web page.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "weather_json.h"

typedef struct {
    bool enabled;        /* weather enabled only after explicit choice */
    bool automatic;      /* from the internet address */
    bool fahrenheit;
    bool known;          /* coordinates available */
    char lat[16], lon[16];
    char name[48];       /* UTF-8 */
} weather_place_t;

void weather_start(void);
void weather_get_place(weather_place_t *out);
/* lat/lon as decimal text; name is shown on the page. */
void weather_set_manual(const char *lat, const char *lon, const char *name);
void weather_set_auto(void);
void weather_set_off(void);
void weather_set_unit(bool fahrenheit);
/* Copies the latest forecast; returns its number (0 = none yet), which
 * changes with every new one. fetched is the Unix time it came. */
uint32_t weather_get(weather_t *out, uint32_t *fetched);
