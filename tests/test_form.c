/* Host test for the settings form, plus random damage to everything that is
 * read from the network. ASan/UBSan (run.sh) catch reads past the end. */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "form.h"
#include "weather_json.h"

/* Own exact-size heap copy, so one byte too far is caught. */
static form_t get(const char *body, const char *key, char *out, size_t n)
{
    char *b = strdup(body);
    form_t r = form_value(b, key, out, n);
    free(b);
    return r;
}

static void fuzz(const char *seed, void (*fn)(const char *))
{
    size_t n = strlen(seed);
    for (int i = 0; i < 40000; i++) {
        size_t len = rand() % 3 ? n : (size_t)rand() % (n + 1);
        char *s = malloc(len + 1);
        memcpy(s, seed, len);
        s[len] = '\0';
        for (int k = rand() % 6; k > 0 && len; k--) {
            s[rand() % len] = "\"\\{}[]:,%u0-9e&=+ \xC4\xFF"[rand() % 21];
        }
        fn(s);
        free(s);
    }
}

static void on_form(const char *s)
{
    static const char *const keys[] = { "place", "lat", "lon", "name", "unit" };
    char out[16];
    for (int i = 0; i < 5; i++) {
        form_value(s, keys[i], out, sizeof out);
        form_coordinate(out, 90);
    }
}

static void on_weather(const char *s)
{
    weather_t w;
    if (weather_parse(s, &w)) {
        assert(weather_rain_left(&w, 1797948000) <= 100);
        for (int i = 0; i < w.days; i++) {
            assert(w.day[i].month >= 1 && w.day[i].month <= 12);
        }
    }
}

static void on_place(const char *s)
{
    ip_place_t p;
    char a[20];
    if (ip_place_parse(s, &p)) {
        ascii_fold(p.city, a, sizeof a);
    }
}

int main(void)
{
    char v[16], tiny[2];
    assert(get("place=manual&lat=41.01&name=New+York", "name", v, sizeof v) == FORM_OK && !strcmp(v, "New York"));
    assert(get("name=%C4%B0zmir", "name", v, sizeof v) == FORM_OK && !strcmp(v, "\xC4\xB0zmir"));
    assert(get("xlat=1&lat=2", "lat", v, sizeof v) == FORM_OK && !strcmp(v, "2"));
    assert(get("a=1", "lat", v, sizeof v) == FORM_ABSENT && !v[0]);
    assert(get("name=%4", "name", v, sizeof v) == FORM_BAD);
    assert(get("name=%", "name", v, sizeof v) == FORM_BAD && get("name=%zz", "name", v, sizeof v) == FORM_BAD);
    assert(get("name=a%00b", "name", v, sizeof v) == FORM_BAD);
    assert(get("unit=cc", "unit", tiny, sizeof tiny) == FORM_BAD && !tiny[0]);

    int n = 7;
    assert(form_int("a=50", "a", 2, 100, &n) == FORM_OK && n == 50);
    assert(form_int("a=50", "b", 2, 100, &n) == FORM_ABSENT && n == 50);
    static const char *const no[] = { "a=", "a=1", "a=101", "a=-5", "a=5x", "a=+5", "a= 5", "a=999999", "a=4.5" };
    for (size_t i = 0; i < sizeof no / sizeof no[0]; i++) {
        assert(form_int(no[i], "a", 2, 100, &n) == FORM_BAD && n == 50);
    }
    assert(form_coordinate("41.0082", 90) && form_coordinate("-122.08", 180) && form_coordinate("0", 90));
    static const char *const bad[] = { "", "91", "-90.1", "nan", "inf", "0x10", "1e1", " 41", "41 ",
                                       "\r\n41", "41\r\nHost:x", "4-1", "--4", "41&x=1", "." };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        assert(!form_coordinate(bad[i], 90));
    }

    srand(1);
    fuzz("place=manual&lat=41.0082&lon=28.9784&name=%C4%B0stanbul+x&unit=c", on_form);
    fuzz("{\"current\":{\"temperature_2m\":-3.4,\"weather_code\":71,\"is_day\":0},"
         "\"daily\":{\"time\":[\"2026-12-22\",\"2026-12-23\"],\"weather_code\":[71,3],"
         "\"temperature_2m_max\":[1.2,4],\"temperature_2m_min\":[-5,null],"
         "\"x\":[80,10]},\"utc_offset_seconds\":-28800,"
         "\"hourly\":{\"time\":[\"2026-12-22T15:00\"],\"precipitation_probability\":[80,null,10]}}", on_weather);
    fuzz("{\"city\":\"\\u0130stanbul \xC4\xB0\",\"latitude\":41.01,\"longitude\":28.94}", on_place);
    on_place("{\"latitude\":1,\"longitude\":1,\"city\":\"\\u1");
    puts("form and damaged input: all tests passed");
    return 0;
}
