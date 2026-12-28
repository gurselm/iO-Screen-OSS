#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include "brightness.h"

int main(void)
{
    brightness_cfg_t c = BRIGHTNESS_DEFAULT;   /* night 22-7 */
    assert(brightness_period(&c, 12, 1) == BRIGHT_DAY && brightness_period(&c, 12, -1) == BRIGHT_DAY);
    assert(brightness_period(&c, 17, 0) == BRIGHT_EVENING && brightness_period(&c, 21, 0) == BRIGHT_EVENING);
    assert(brightness_period(&c, 22, 0) == BRIGHT_NIGHT && brightness_period(&c, 3, -1) == BRIGHT_NIGHT);
    assert(brightness_period(&c, 6, 1) == BRIGHT_NIGHT);      /* sun up, still night hours */
    assert(brightness_period(&c, 7, 0) == BRIGHT_EVENING && brightness_period(&c, 7, 1) == BRIGHT_DAY);
    assert(brightness_period(&c, -1, -1) == BRIGHT_DAY);
    c.night_from = 1, c.night_to = 6;                         /* not over midnight */
    assert(brightness_period(&c, 0, 0) == BRIGHT_EVENING && brightness_period(&c, 1, 0) == BRIGHT_NIGHT);
    assert(brightness_period(&c, 5, 0) == BRIGHT_NIGHT && brightness_period(&c, 6, 0) == BRIGHT_EVENING);
    c.night_from = c.night_to = 5;                            /* no night */
    assert(brightness_period(&c, 5, 0) == BRIGHT_EVENING && brightness_period(&c, 3, 0) == BRIGHT_EVENING);
    puts("brightness: all tests passed");
    return 0;
}
