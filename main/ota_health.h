/* Decides whether a just installed version may stay. Plain C, tested on the
 * host. */
#pragma once

#include <stdbool.h>

#define HEALTH_GOOD_S 10     /* everything must work this long without a break */
#define HEALTH_LIMIT_S 180   /* otherwise the previous version comes back */

typedef struct {
    bool started;    /* app_main got to its end */
    bool screen;     /* the screen is being drawn */
    bool bluetooth;  /* listening for brushes */
    bool wifi;       /* connected, or no network is set */
    bool web;        /* the web server answers, or no network is set */
} health_t;

typedef enum { HEALTH_WAIT, HEALTH_KEEP, HEALTH_GO_BACK } health_verdict_t;

/* now_s: seconds since the start. *good_since: -1 at first, kept between calls. */
static inline health_verdict_t health_judge(const health_t *h, int now_s, int *good_since)
{
    if (h->started && h->screen && h->bluetooth && h->wifi && h->web) {
        if (*good_since < 0) {
            *good_since = now_s;
        }
        if (now_s - *good_since >= HEALTH_GOOD_S) {
            return HEALTH_KEEP;
        }
        return HEALTH_WAIT;   /* about to pass: not cut off by the limit */
    }
    *good_since = -1;
    return now_s >= HEALTH_LIMIT_S ? HEALTH_GO_BACK : HEALTH_WAIT;
}

/* True if this is the server's own answer: asking for the password, or
 * saying that none is set. */
static inline bool health_web_answer(const char *s)
{
    static const char want[] = "HTTP/1.1 40";
    for (int i = 0; want[i]; i++) {
        if (s[i] != want[i]) {
            return false;
        }
    }
    return s[11] == '1' || s[11] == '3';
}
