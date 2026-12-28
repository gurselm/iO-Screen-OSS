# Third-party notices

This source distribution does not vendor ESP-IDF or component source code; the build obtains pinned versions from Espressif's component registry. The relevant license notices are retained under `third_party/` for reference. They do not grant a license to the iO Screen project's original code.

The C advertisement decoder's packet layout follows the MIT-licensed Home Assistant-related decoders [oralb-ble](https://github.com/Bluetooth-Devices/oralb-ble) and [bleparser](https://github.com/Ernst79/bleparser), as credited in `main/oralb.h`. Their full MIT notices are included under `third_party/oralb-ble/` and `third_party/bleparser/`. The retrieved current license blob IDs are `99a33ef7838d3c15f7ad0d6379db40c53c3e0af0` and `09cd4ac644005023afc91bbb7b820e59aafda614`, respectively. The original adaptation revision was not recorded; confirm provenance against the original work before declaring the licensing review complete.

`dependencies.lock` identifies the 14 Espressif managed packages (Apache License, Version 2.0), LVGL 9.5.0 (MIT, with additional attribution in `COPYRIGHTS.md`), and ESP-IDF 6.0.1. All 15 component top-level license files and available copyright notices have been copied from the exact local resolved package versions. ESP-IDF's own [license file and component notices](https://github.com/espressif/esp-idf/tree/v6.0.1) accompany that separate toolchain. A **binary** distribution would also require auditing all actually linked components, fonts, data/assets and their additional notices; this is source-only and ships no flash image.

`main/font_clock.c` holds the digits of Montserrat Medium, converted from the font file that comes with LVGL. It is licensed under the SIL Open Font License 1.1, included under `third_party/montserrat/`.

Names and trademarks remain the property of their respective owners. This is an independent project, not affiliated with Oral-B, Procter & Gamble or Espressif.
