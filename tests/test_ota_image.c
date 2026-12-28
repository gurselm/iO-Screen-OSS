/* Host test for the check of an uploaded file's first bytes. With a file
 * name, checks that real firmware image is accepted. */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "ota_image.h"

int main(int argc, char **argv)
{
    uint8_t h[4096] = { 0xE9 };
    h[12] = 9;
    memcpy(h + 32, "\x32\x54\xCD\xAB", 4);
    strcpy((char *)h + 80, "io_screen");
    assert(!ota_image_problem(h, sizeof h) && !ota_image_problem(h, OTA_HEAD_MIN));
    assert(ota_image_problem(h, OTA_HEAD_MIN - 1) && ota_image_problem(h, 0));

    strcpy((char *)h + 80, "io_screen2");
    assert(strstr(ota_image_problem(h, sizeof h), "iO Screen"));
    strcpy((char *)h + 80, "io_screen");
    h[32] = 0;
    assert(strstr(ota_image_problem(h, sizeof h), "iO Screen"));
    h[32] = 0x32;
    h[12] = 5;
    assert(strstr(ota_image_problem(h, sizeof h), "chip"));
    uint8_t jpeg[4096] = { 0xFF, 0xD8, 0xFF, 0xE0 };
    assert(strstr(ota_image_problem(jpeg, sizeof jpeg), "Not a firmware"));

    if (argc > 1) {
        FILE *f = fopen(argv[1], "rb");
        assert(f);
        size_t n = fread(h, 1, sizeof h, f);
        fclose(f);
        assert(!ota_image_problem(h, n));
        printf("ota image: %s accepted\n", argv[1]);
    }
    puts("ota image: all tests passed");
    return 0;
}
