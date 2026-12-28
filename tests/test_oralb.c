/* Host test for the decoder: cc -I../main test_oralb.c ../main/oralb.c */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "oralb.h"

int main(void)
{
    oralb_adv_t a;

    /* iO 5, running, high pressure, 1:23, Daily Clean, sector 3 of 4. */
    const uint8_t io[] = {0xDC, 0x00, 0x06, 53, 0x00, 3, 0x92, 1, 23, 0, 3, 5, 4};
    assert(oralb_parse(io, sizeof io, &a));
    assert(a.is_io && a.model_id == 53);
    assert(a.state == ORALB_STATE_RUNNING);
    assert(a.brush_time_s == 83);
    assert(oralb_pressure(a.pressure_raw) == ORALB_PRESSURE_HIGH);
    assert(oralb_sector(&a) == 3 && oralb_sector_count(&a) == 4);
    assert(strcmp(oralb_mode_str(a.is_io, a.mode), "Daily Clean") == 0);
    assert(strcmp(oralb_model_str(a.model_id), "iO 5") == 0);

    /* 9-byte payload, idle, sector 7 = last sector of a default 4. */
    const uint8_t old[] = {0xDC, 0x00, 0x02, 65, 0x00, 2, 0x32, 0, 5, 1, 7};
    assert(oralb_parse(old, sizeof old, &a));
    assert(!a.is_io && !a.has_sector_info);
    assert(oralb_sector(&a) == 4);
    assert(oralb_pressure(0x32) == ORALB_PRESSURE_NORMAL);
    assert(oralb_pressure(0x36) == ORALB_PRESSURE_BUTTON);
    assert(oralb_pressure(0x3A) == ORALB_PRESSURE_POWER_BUTTON);

    /* Wrong company / wrong length. */
    const uint8_t apple[] = {0x4C, 0x00, 1, 2, 3, 4, 5, 6, 7, 8, 9};
    assert(!oralb_parse(apple, sizeof apple, &a));
    assert(!oralb_parse(io, 10, &a));

    puts("oralb decoder: all tests passed");
    return 0;
}
