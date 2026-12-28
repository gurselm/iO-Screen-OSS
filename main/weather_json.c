#include "weather_json.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

/* The {...} after "name": in json, as [*start, *end). */
static bool object(const char *json, const char *name, const char **start, const char **end)
{
    char key[32];
    snprintf(key, sizeof key, "\"%s\":", name);
    const char *p = strstr(json, key);
    if (!p) {
        return false;
    }
    p += strlen(key);
    while (*p == ' ') {
        p++;
    }
    if (*p != '{') {
        return false;
    }
    int depth = 0;
    bool in_str = false;
    for (const char *q = p; *q; q++) {
        if (in_str) {
            if (*q == '\\' && q[1]) {
                q++;
            } else if (*q == '"') {
                in_str = false;
            }
        } else if (*q == '"') {
            in_str = true;
        } else if (*q == '{') {
            depth++;
        } else if (*q == '}' && --depth == 0) {
            *start = p;
            *end = q + 1;
            return true;
        }
    }
    return false;
}

/* Where the value of "name" starts inside [start, end), or NULL. */
static const char *value(const char *start, const char *end, const char *name)
{
    char key[40];
    snprintf(key, sizeof key, "\"%s\":", name);
    size_t n = strlen(key);
    for (const char *p = start; p + n <= end; p++) {
        if (memcmp(p, key, n) == 0) {
            p += n;
            while (p < end && *p == ' ') {
                p++;
            }
            return p < end ? p : NULL;
        }
    }
    return NULL;
}

static bool number(const char *start, const char *end, const char *name, float *out)
{
    const char *v = value(start, end, name);
    char *e;
    if (!v) {
        return false;
    }
    float f = strtof(v, &e);
    if (e == v) {
        return false;
    }
    *out = f;
    return true;
}

/* Numbers of an array; null becomes `missing`. Returns how many. */
static int numbers(const char *start, const char *end, const char *name, float *out, int max,
                   float missing)
{
    const char *p = value(start, end, name);
    if (!p || *p != '[') {
        return 0;
    }
    int n = 0;
    p++;
    while (p < end && n < max && *p != ']') {
        while (*p == ' ' || *p == ',') {
            p++;
        }
        if (strncmp(p, "null", 4) == 0) {
            out[n++] = missing;
            p += 4;
            continue;
        }
        char *e;
        float f = strtof(p, &e);
        if (e == p) {
            break;
        }
        out[n++] = f;
        p = e;
    }
    return n;
}

/* Days since 1970-01-01. */
static int32_t days_since_1970(int y, int m, int d)
{
    y -= m <= 2;
    int era = y / 400, yoe = y - era * 400;
    int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}

/* The hourly chance of rain. Optional: without it only the chance is missing. */
static void parse_rain(const char *json, weather_t *out)
{
    const char *hs, *he;
    float pct[WEATHER_HOURS];
    double offset;
    int y, m, d, h;
    if (!object(json, "hourly", &hs, &he) || !json_number(json, "utc_offset_seconds", &offset) ||
        !(offset >= -86400 && offset <= 86400)) {
        return;
    }
    const char *t = value(hs, he, "time");
    t = t ? strchr(t, '"') : NULL;
    if (!t || sscanf(t + 1, "%4d-%2d-%2dT%2d", &y, &m, &d, &h) != 4 || y < 2000 || y > 2199 ||
        m < 1 || m > 12 || d < 1 || d > 31 || h < 0 || h > 23) {
        return;
    }
    int n = numbers(hs, he, "precipitation_probability", pct, WEATHER_HOURS, -1);
    for (int i = 0; i < n; i++) {
        out->rain_pct[i] = pct[i] >= 0 && pct[i] <= 100 ? (int8_t)pct[i] : -1;
    }
    out->utc_offset = (int32_t)offset;
    /* A value is for the hour before its time: 21:00 means 20:00 to 21:00. */
    out->rain_from = days_since_1970(y, m, d) * 24 + h - 1;
    out->hours = n;
}

bool weather_parse(const char *json, weather_t *out)
{
    const char *cs, *ce, *ds, *de;
    memset(out, 0, sizeof(*out));
    if (!json || !object(json, "current", &cs, &ce) || !object(json, "daily", &ds, &de)) {
        return false;
    }
    float code, day = 1;
    if (!number(cs, ce, "temperature_2m", &out->temp) || !number(cs, ce, "weather_code", &code)) {
        return false;
    }
    number(cs, ce, "is_day", &day);
    out->code = (int)code;
    out->is_day = day != 0;

    float codes[WEATHER_DAYS], max[WEATHER_DAYS], min[WEATHER_DAYS];
    int n = numbers(ds, de, "weather_code", codes, WEATHER_DAYS, 0);
    if (numbers(ds, de, "temperature_2m_max", max, WEATHER_DAYS, 0) < n ||
        numbers(ds, de, "temperature_2m_min", min, WEATHER_DAYS, 0) < n) {
        return false;
    }
    /* "time":["2026-12-22",...] */
    const char *t = value(ds, de, "time");
    for (int i = 0; i < n; i++) {
        t = t ? strchr(t, '"') : NULL;
        if (!t || sscanf(t + 1, "%d-%d-%d", &out->day[i].year, &out->day[i].month,
                         &out->day[i].day) != 3 ||
            out->day[i].year < 2000 || out->day[i].year > 2199 || out->day[i].month < 1 ||
            out->day[i].month > 12 || out->day[i].day < 1 || out->day[i].day > 31) {
            return false;
        }
        t = strchr(t + 1, '"');
        if (!t) {
            return false;
        }
        t++;
        out->day[i].code = (int)codes[i];
        out->day[i].max = max[i];
        out->day[i].min = min[i];
    }
    out->days = n;
    parse_rain(json, out);
    return n > 0;
}

int weather_rain_left(const weather_t *w, uint32_t now)
{
    int32_t hour = (int32_t)(((int64_t)now + w->utc_offset) / 3600);
    int32_t midnight = (hour / 24 + 1) * 24;
    int most = -1;
    for (int i = 0; i < w->hours; i++) {
        int32_t h = w->rain_from + i;
        if (h >= hour && h < midnight && w->rain_pct[i] > most) {
            most = w->rain_pct[i];
        }
    }
    return most;
}

wx_kind_t weather_kind(int c)
{
    if (c <= 0) return WX_CLEAR;
    if (c <= 2) return WX_PARTLY;
    if (c == 3) return WX_CLOUDY;
    if (c == 45 || c == 48) return WX_FOG;
    if ((c >= 71 && c <= 77) || c == 85 || c == 86) return WX_SNOW;
    if (c >= 95) return WX_STORM;
    if (c >= 51) return WX_RAIN;
    return WX_CLOUDY;
}

/* Value after "key": anywhere in json (first match). */
static const char *find_key(const char *json, const char *key)
{
    char k[40];
    snprintf(k, sizeof k, "\"%s\"", key);
    const char *p = json ? strstr(json, k) : NULL;
    if (!p) {
        return NULL;
    }
    p += strlen(k);
    while (*p == ' ') {
        p++;
    }
    if (*p++ != ':') {
        return NULL;
    }
    while (*p == ' ') {
        p++;
    }
    return p;
}

bool json_number(const char *json, const char *key, double *out)
{
    const char *p = find_key(json, key);
    char *e;
    if (!p) {
        return false;
    }
    double v = strtod(p, &e);
    if (e == p) {
        return false;
    }
    *out = v;
    return true;
}

bool json_string(const char *json, const char *key, char *out, size_t n)
{
    const char *p = find_key(json, key);
    if (!p || *p != '"' || n == 0) {
        return false;
    }
    size_t k = 0;
    for (p++; *p && *p != '"'; p++) {
        char c = *p;
        if (c == '\\') {
            p++;
            if (!*p) {
                break;
            }
            if (*p == 'u') {   /* \uXXXX: kept only if ASCII */
                unsigned v = 0;
                if (strspn(p + 1, "0123456789abcdefABCDEF") < 4 || sscanf(p + 1, "%4x", &v) != 1) {
                    return false;
                }
                p += 4;
                c = v >= 0x20 && v < 0x80 ? (char)v : '?';
            } else {
                c = *p == 'n' ? ' ' : *p == 't' ? ' ' : *p;
            }
        }
        if (k + 1 < n) {
            out[k++] = c;
        }
    }
    out[k] = '\0';
    return *p == '"';
}

bool ip_place_parse(const char *json, ip_place_t *out)
{
    memset(out, 0, sizeof(*out));
    char flag[8];
    if (json_string(json, "error", flag, sizeof flag) || strstr(json ? json : "", "\"error\":true") ||
        strstr(json ? json : "", "\"success\":false")) {
        return false;
    }
    if (!json_number(json, "latitude", &out->lat) || !json_number(json, "longitude", &out->lon) ||
        out->lat < -90 || out->lat > 90 || out->lon < -180 || out->lon > 180) {
        return false;
    }
    json_string(json, "city", out->city, sizeof out->city);
    return true;
}

void ascii_fold(const char *in, char *out, size_t n)
{
    /* Two-byte UTF-8 letters seen in European and Turkish place names. */
    static const struct { unsigned short cp; char a; } map[] = {
        {0xC0,'A'},{0xC1,'A'},{0xC2,'A'},{0xC3,'A'},{0xC4,'A'},{0xC5,'A'},{0xC7,'C'},{0xC8,'E'},
        {0xC9,'E'},{0xCA,'E'},{0xCB,'E'},{0xCC,'I'},{0xCD,'I'},{0xCE,'I'},{0xCF,'I'},{0xD1,'N'},
        {0xD2,'O'},{0xD3,'O'},{0xD4,'O'},{0xD5,'O'},{0xD6,'O'},{0xD8,'O'},{0xD9,'U'},{0xDA,'U'},
        {0xDB,'U'},{0xDC,'U'},{0xDD,'Y'},{0xDF,'s'},{0xE0,'a'},{0xE1,'a'},{0xE2,'a'},{0xE3,'a'},
        {0xE4,'a'},{0xE5,'a'},{0xE7,'c'},{0xE8,'e'},{0xE9,'e'},{0xEA,'e'},{0xEB,'e'},{0xEC,'i'},
        {0xED,'i'},{0xEE,'i'},{0xEF,'i'},{0xF1,'n'},{0xF2,'o'},{0xF3,'o'},{0xF4,'o'},{0xF5,'o'},
        {0xF6,'o'},{0xF8,'o'},{0xF9,'u'},{0xFA,'u'},{0xFB,'u'},{0xFC,'u'},{0xFD,'y'},{0xFF,'y'},
        {0x11E,'G'},{0x11F,'g'},{0x130,'I'},{0x131,'i'},{0x15E,'S'},{0x15F,'s'},{0x141,'L'},
        {0x142,'l'},{0x160,'S'},{0x161,'s'},{0x17D,'Z'},{0x17E,'z'},{0x106,'C'},{0x107,'c'},
        {0x10C,'C'},{0x10D,'c'},{0x118,'E'},{0x119,'e'},{0x143,'N'},{0x144,'n'},{0x15A,'S'},
        {0x15B,'s'},{0x179,'Z'},{0x17A,'z'},{0x17B,'Z'},{0x17C,'z'},{0x158,'R'},{0x159,'r'},
        {0x11A,'E'},{0x11B,'e'},{0x150,'O'},{0x151,'o'},{0x170,'U'},{0x171,'u'},
    };
    size_t k = 0;
    if (n == 0) {
        return;
    }
    for (const unsigned char *p = (const unsigned char *)in; *p && k + 1 < n;) {
        if (*p < 0x80) {
            out[k++] = (char)*p++;
            continue;
        }
        unsigned cp = 0;
        int len = (*p & 0xE0) == 0xC0 ? 2 : (*p & 0xF0) == 0xE0 ? 3 : (*p & 0xF8) == 0xF0 ? 4 : 1;
        if (len == 2 && (p[1] & 0xC0) == 0x80) {
            cp = (unsigned)(*p & 0x1F) << 6 | (p[1] & 0x3F);
        }
        char a = '?';
        for (size_t i = 0; i < sizeof map / sizeof map[0]; i++) {
            if (map[i].cp == cp) {
                a = map[i].a;
                break;
            }
        }
        out[k++] = a;
        for (int i = 0; i < len && *p; i++) {
            p++;
        }
    }
    out[k] = '\0';
}
