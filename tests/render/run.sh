#!/usr/bin/env bash
# Draws the Box's screens and plays through the touches on this computer
# (Linux, gcc). Fails if a touch does the wrong thing or texts overlap.
#
#   tests/render/run.sh LVGL_FOLDER OUT_FOLDER [CACHE_FOLDER]
#
# LVGL_FOLDER is LVGL 9.5.0's source, e.g. managed_components/lvgl__lvgl after a
# firmware build. The compiled LVGL is kept in CACHE_FOLDER.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
L=$(cd "$1" && pwd)
mkdir -p "$2" "${3:-$2/lvgl}"
OUT=$(cd "$2" && pwd)
CACHE=$(cd "${3:-$2/lvgl}" && pwd)

D="-DLV_CONF_SKIP -DLV_COLOR_DEPTH=32 -DLV_USE_STDLIB_MALLOC=1 -DLV_USE_STDLIB_STRING=1 -DLV_USE_STDLIB_SPRINTF=1"
for f in $(grep -oP 'CONFIG_LV_FONT_MONTSERRAT_\K[0-9]+(?==y)' "$ROOT/sdkconfig.defaults"); do
    D="$D -DLV_FONT_MONTSERRAT_$f=1"
done
if [ "$(cat "$CACHE/flags" 2>/dev/null)" != "$D" ]; then
    rm -f "$CACHE"/*.o "$CACHE/liblvgl.a"
    (cd "$L" && find src -name '*.c' | xargs -P "$(nproc)" -I{} sh -c \
        "gcc -O1 -w $D -I. -c {} -o '$CACHE'/\$(echo {} | md5sum | cut -c1-16).o")
    ar rcs "$CACHE/liblvgl.a" "$CACHE"/*.o
    rm -f "$CACHE"/*.o
    echo "$D" > "$CACHE/flags"
fi
cd "$ROOT"
gcc -O1 -g -Wall -Wno-format-truncation $D -Itests/render/stubs -Itests/stubs -Imain -I"$L" \
    tests/render/render.c main/home.c main/font_clock.c main/oralb.c main/weather_json.c \
    "$CACHE/liblvgl.a" -lm -o "$OUT/render"
cd "$OUT"
rm -f ./*.ppm ./*.png
rc=0
timeout 60 ./render && timeout 60 ./render readme || rc=$?   # a failed check inside LVGL loops forever
[ $rc != 124 ] || echo "FAIL: stopped after 60 s without finishing"
python3 "$ROOT/tests/render/to_png.py" .
exit $rc
