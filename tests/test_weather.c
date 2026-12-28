/* Host test for reading Open-Meteo answers. */
#undef NDEBUG
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "weather_json.h"
#include "weather_policy.h"

static const char *ANSWER =
    "{\"latitude\":52.52,\"longitude\":13.42,\"utc_offset_seconds\":3600,\"timezone\":\"Europe/Berlin\","
    "\"current_units\":{\"time\":\"iso8601\",\"temperature_2m\":\"\xC2\xB0""C\",\"weather_code\":\"wmo code\"},"
    "\"current\":{\"time\":\"2026-12-22T15:00\",\"interval\":900,\"temperature_2m\":-3.4,\"weather_code\":71,\"is_day\":0},"
    "\"hourly_units\":{\"time\":\"iso8601\",\"precipitation_probability\":\"%\"},"
    "\"hourly\":{\"time\":[\"2026-12-22T15:00\",\"2026-12-22T16:00\"],"   /* the first one is enough */
    "\"precipitation_probability\":[90,70,30,null,10,5,5,20,8,40,60]},"      /* 14-15, 15-16, ... 0-1 */
    "\"daily_units\":{\"time\":\"iso8601\",\"weather_code\":\"wmo code\",\"temperature_2m_max\":\"\xC2\xB0""C\"},"
    "\"daily\":{\"time\":[\"2026-12-22\",\"2026-12-23\",\"2026-12-24\",\"2026-12-25\"],"
    "\"weather_code\":[71,3,61,0],\"temperature_2m_max\":[1.2,4.0,6.5,8.0],"
    "\"temperature_2m_min\":[-5.1,-1.0,2.0,3.3]}}";

int main(void)
{
    /* New setup defaults off; explicit prior/legacy choices persist. */
    assert(!weather_policy_enabled(false, 0, false));
    assert(weather_policy_enabled(false, 0, true));
    assert(!weather_policy_enabled(true, 1, false));
    assert(weather_policy_enabled(true, 1, true));
    assert(!weather_policy_enabled(true, 0, true));
    assert(!weather_policy_enabled(true, 255, true));
    assert(!weather_policy_locate(false, true));
    assert(!weather_policy_fetch(false, true));
    assert(!weather_policy_locate(true, false));
    assert(!weather_policy_fetch(true, false));
    assert(weather_policy_locate(true, true));
    assert(weather_policy_fetch(true, true));
    weather_t w;
    assert(weather_parse(ANSWER, &w));
    assert(fabsf(w.temp + 3.4f) < 0.01f && w.code == 71 && !w.is_day && w.days == 4);
    assert(w.day[0].year == 2026 && w.day[0].month == 12 && w.day[0].day == 22);
    assert(w.day[3].day == 25 && w.day[3].code == 0 && fabsf(w.day[3].max - 8.0f) < 0.01f);
    assert(fabsf(w.day[0].min + 5.1f) < 0.01f);

    /* Rain still to come today. 2026-12-22 15:00 in Berlin = 14:00 UTC. */
    const uint32_t t15 = 1797948000;
    assert(w.hours == 11 && w.rain_pct[3] == -1 && w.utc_offset == 3600);
    assert(weather_rain_left(&w, t15 - 1) == 90);          /* 14:59: that hour still counts */
    assert(weather_rain_left(&w, t15) == 70);              /* 15:00: 14-15 is over */
    assert(weather_rain_left(&w, t15 + 3600) == 40);       /* 16:00: 23-24 is the highest left */
    assert(weather_rain_left(&w, t15 + 9 * 3600 - 1) == 40);   /* 23:59; after midnight not counted */
    assert(weather_rain_left(&w, t15 + 9 * 3600) == 60);   /* 0:00: the new day */
    assert(weather_rain_left(&w, t15 + 10 * 3600) == -1);  /* past the end of the forecast */
    static weather_t old;
    char cut[1600];
    snprintf(cut, sizeof cut, "%s", ANSWER);
    memcpy(strstr(cut, "\"hourly\":"), "\"hourlx\"", 8);     /* no hourly part: the rest still works */
    assert(weather_parse(cut, &old) && old.days == 4 && old.hours == 0 && weather_rain_left(&old, t15) == -1);

    assert(!weather_parse("{\"error\":true,\"reason\":\"Latitude must be in range\"}", &w));
    assert(!weather_parse("", &w) && !weather_parse(NULL, &w));
    assert(!weather_parse("{\"current\":{\"temperature_2m\":1}", &w));   /* cut short */

    assert(weather_kind(0) == WX_CLEAR && weather_kind(2) == WX_PARTLY && weather_kind(3) == WX_CLOUDY);
    assert(weather_kind(48) == WX_FOG && weather_kind(53) == WX_RAIN && weather_kind(82) == WX_RAIN);
    assert(weather_kind(75) == WX_SNOW && weather_kind(86) == WX_SNOW && weather_kind(99) == WX_STORM);
    ip_place_t ip;
    assert(ip_place_parse("{\"ip\":\"203.0.113.9\",\"city\":\"\\u0130stanbul\",\"region\":\"Istanbul\","
                          "\"country_name\":\"Turkey\",\"latitude\": 41.0138, \"longitude\": 28.9497}", &ip));
    assert(fabs(ip.lat - 41.0138) < 1e-6 && fabs(ip.lon - 28.9497) < 1e-6 && strcmp(ip.city, "?stanbul") == 0);
    assert(ip_place_parse("{\"success\":true,\"city\":\"Mountain View\",\"latitude\":37.38,\"longitude\":-122.08}", &ip));
    assert(strcmp(ip.city, "Mountain View") == 0 && ip.lon < -122);
    assert(!ip_place_parse("{\"error\":true,\"reason\":\"RateLimited\"}", &ip));
    assert(!ip_place_parse("{\"success\":false,\"message\":\"Reserved range\"}", &ip));
    assert(!ip_place_parse("{\"latitude\":95,\"longitude\":0}", &ip));
    assert(!ip_place_parse(NULL, &ip));

    char out[32];
    ascii_fold("\xC4\xB0stanbul \xC3\x9Csk\xC3\xBC" "dar \xC5\x9Fi\xC5\x9Fli \xC4\x9F\xC4\xB1", out, sizeof out);
    assert(strcmp(out, "Istanbul Uskudar sisli gi") == 0);
    ascii_fold("Z\xC3\xBC" "rich \xE6\x9D\xB1\xE4\xBA\xAC", out, sizeof out);   /* CJK: one ? each */
    assert(strcmp(out, "Zurich ??") == 0);
    ascii_fold("abcdef", out, 4);
    assert(strcmp(out, "abc") == 0);
    puts("weather: all tests passed");
    return 0;
}
