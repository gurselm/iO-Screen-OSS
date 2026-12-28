/* Reads the settings form. Plain C, tested on the host. */
#pragma once

#include <stdbool.h>
#include <stddef.h>

typedef enum { FORM_ABSENT, FORM_OK, FORM_BAD } form_t;

/* Decoded value of key in a urlencoded body. FORM_BAD if it doesn't fit,
 * or has a broken % code or a zero byte; out is then empty. */
form_t form_value(const char *body, const char *key, char *out, size_t n);
/* Whole number from min to max, digits only. out is set only on FORM_OK. */
form_t form_int(const char *body, const char *key, int min, int max, int *out);
/* Plain decimal such as "-122.08" within +-limit: goes into a URL as is. */
bool form_coordinate(const char *s, double limit);
