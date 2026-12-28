#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include "ota_health.h"

int main(void)
{
    const health_t good = { true, true, true, true, true };
    int since = -1, t;
    /* All well: kept after 10 s without a break. */
    for (t = 5; t < 15; t += 2) assert(health_judge(&good, t, &since) == HEALTH_WAIT);
    assert(health_judge(&good, 15, &since) == HEALTH_KEEP);

    /* Any one part missing: never kept, back after 3 minutes. */
    for (int part = 0; part < 5; part++) {
        health_t h = good;
        bool *f[] = { &h.started, &h.screen, &h.bluetooth, &h.wifi, &h.web };
        *f[part] = false;
        since = -1;
        for (t = 0; t < 180; t += 2) assert(health_judge(&h, t, &since) == HEALTH_WAIT);
        assert(health_judge(&h, 180, &since) == HEALTH_GO_BACK);
    }

    /* A break starts the 10 s again. */
    health_t bad = good;
    bad.web = false;
    since = -1;
    assert(health_judge(&good, 20, &since) == HEALTH_WAIT);
    assert(health_judge(&bad, 28, &since) == HEALTH_WAIT);
    assert(health_judge(&good, 32, &since) == HEALTH_WAIT);
    assert(health_judge(&good, 41, &since) == HEALTH_WAIT);
    assert(health_judge(&good, 42, &since) == HEALTH_KEEP);

    /* Slow Wi-Fi that comes just before the limit still gets its 10 s, but
     * one that drops again doesn't. */
    since = -1;
    assert(health_judge(&good, 178, &since) == HEALTH_WAIT);
    assert(health_judge(&good, 184, &since) == HEALTH_WAIT);
    assert(health_judge(&good, 188, &since) == HEALTH_KEEP);
    since = -1;
    assert(health_judge(&good, 178, &since) == HEALTH_WAIT);
    assert(health_judge(&bad, 184, &since) == HEALTH_GO_BACK);

    assert(health_web_answer("HTTP/1.1 401 Unauthorized\r\n") && health_web_answer("HTTP/1.1 403 Forbidden"));
    assert(!health_web_answer("") && !health_web_answer("HTTP/1.1 4") && !health_web_answer("HTTP/1.1 500 x"));
    assert(!health_web_answer("HTTP/1.1 404 Not Found") && !health_web_answer("HTTP/1.1 200 OK"));
    puts("update health: all tests passed");
    return 0;
}
