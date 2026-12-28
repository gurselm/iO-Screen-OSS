#include "auth.h"

#include <stddef.h>
#include <string.h>
#include <strings.h>

static int b64(char c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

bool auth_ok(const char *header, const char *password)
{
    if (!header || !password || !password[0] || strncasecmp(header, "Basic ", 6) != 0) {
        return false;
    }
    /* Decode "user:password". */
    char text[192];
    size_t n = 0;
    unsigned acc = 0;
    int bits = 0;
    const char *p = header + 6;
    while (*p == ' ') {
        p++;
    }
    for (; *p && *p != '='; p++) {
        int v = b64(*p);
        if (v < 0 || n >= sizeof(text) - 1) {
            return false;
        }
        acc = (acc << 6 | (unsigned)v) & 0xFFFF;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            text[n++] = (char)(acc >> bits);
        }
    }
    text[n] = '\0';
    const char *colon = memchr(text, ':', n);
    if (!colon) {
        return false;
    }
    const char *given = colon + 1;
    size_t gn = n - (size_t)(given - text), pn = strlen(password);
    /* Same time whatever the first wrong character is. */
    unsigned char diff = gn != pn;
    for (size_t i = 0; i < gn; i++) {
        diff |= (unsigned char)(given[i] ^ password[i % pn]);
    }
    return diff == 0;
}
