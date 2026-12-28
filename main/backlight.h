/* Brightness settings from the web page, kept across restarts. */
#pragma once

#include <stdbool.h>

#include "brightness.h"

void backlight_init(void);
void backlight_get_config(brightness_cfg_t *out);
void backlight_set_config(const brightness_cfg_t *c);
/* Which level applies now, by the clock and the weather's sunset. */
bright_period_t backlight_period(void);
/* Lights the screen at a period's level for a few seconds, to judge it. */
void backlight_preview(bright_period_t p);
/* Percent for the screen now; 0 = off. on: somebody is using it. */
int backlight_level(bool on);
