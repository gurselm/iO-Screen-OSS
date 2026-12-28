#include "form.h"

#include <stdlib.h>
#include <string.h>

static int hex(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

form_t form_value(const char *body, const char *key, char *out, size_t n)
{
    size_t k = strlen(key);
    out[0] = '\0';
    for (const char *p = body; p; p = strchr(p, '&') ? strchr(p, '&') + 1 : NULL) {
        if (strncmp(p, key, k) != 0 || p[k] != '=') {
            continue;
        }
        size_t i = 0;
        for (p += k + 1; *p && *p != '&'; p++) {
            char c = *p == '+' ? ' ' : *p;
            if (*p == '%') {
                int hi = hex(p[1]), lo = hi < 0 ? -1 : hex(p[2]);
                if (lo < 0) {
                    out[0] = '\0';
                    return FORM_BAD;
                }
                c = (char)(hi << 4 | lo);
                p += 2;
            }
            if (!c || i + 1 >= n) {
                out[0] = '\0';
                return FORM_BAD;
            }
            out[i++] = c;
        }
        out[i] = '\0';
        return FORM_OK;
    }
    return FORM_ABSENT;
}

form_t form_int(const char *body, const char *key, int min, int max, int *out)
{
    char v[6];
    form_t r = form_value(body, key, v, sizeof v);
    if (r != FORM_OK) {
        return r;
    }
    if (!v[0] || strspn(v, "0123456789") != strlen(v) || atoi(v) < min || atoi(v) > max) {
        return FORM_BAD;
    }
    *out = atoi(v);
    return FORM_OK;
}

bool form_coordinate(const char *s, double limit)
{
    size_t n = strlen(s);
    if (n == 0 || strspn(s, "-.0123456789") != n) {   /* no spaces, hex, exponents, nan */
        return false;
    }
    char *e;
    double v = strtod(s, &e);
    return e != s && *e == '\0' && v >= -limit && v <= limit;
}
