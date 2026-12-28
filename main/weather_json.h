/* Reads an Open-Meteo forecast answer. Plain C, tested on the host. */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WEATHER_DAYS 5   /* today, 3 more, and one for after midnight */
#define WEATHER_HOURS 32 /* to the end of the day, even from an older answer */

typedef struct {
    float temp;          /* now */
    int code;            /* WMO weather code */
    bool is_day;
    int days;
    struct {
        int year, month, day;
        int code;
        float max, min;
    } day[WEATHER_DAYS];
    int32_t utc_offset;  /* seconds, of the place */
    int32_t rain_from;   /* hours since 1970, the place's time: start of rain[0] */
    int hours;
    int8_t rain_pct[WEATHER_HOURS];   /* chance in each hour; -1 = unknown */
} weather_t;

bool weather_parse(const char *json, weather_t *out);
/* Highest chance of rain from the current hour to the end of the day at the
 * place, in percent; -1 = unknown. now is Unix time. */
int weather_rain_left(const weather_t *w, uint32_t now);

typedef enum { WX_CLEAR, WX_PARTLY, WX_CLOUDY, WX_FOG, WX_RAIN, WX_SNOW, WX_STORM } wx_kind_t;
wx_kind_t weather_kind(int code);

/* Small JSON helpers for flat answers (IP location). */
bool json_number(const char *json, const char *key, double *out);
bool json_string(const char *json, const char *key, char *out, size_t n);

/* Place from an IP location answer (ipapi.co or ipwho.is). */
typedef struct {
    double lat, lon;
    char city[48];
} ip_place_t;
bool ip_place_parse(const char *json, ip_place_t *out);

/* UTF-8 to plain ASCII for the screen's font: "İstanbul" -> "Istanbul". */
void ascii_fold(const char *in, char *out, size_t n);
