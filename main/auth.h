/* HTTP Basic authentication check. Plain C, tested on the host. */
#pragma once

#include <stdbool.h>

#define AUTH_PASS_MAX 64

/* header is the Authorization header's value. Any user name is accepted;
 * an empty password never matches. */
bool auth_ok(const char *header, const char *password);
