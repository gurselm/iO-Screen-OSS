#!/usr/bin/env bash
# Draws the Box's screens on the build server, without the Box, into
# build-screens/*.png here. Needs a firmware build there first (for LVGL).
set -euo pipefail
HERE=$(cd "$(dirname "$0")/.." && pwd)
[ ! -f "$HERE/tools/local.env" ] || . "$HERE/tools/local.env"
HOST=${BUILD_HOST:?set BUILD_HOST=user@host in tools/local.env}
rsync -a --no-times --checksum --delete "$HERE/main" "$HERE/tests" "$HOST:io-screen-render/"
ssh "$HOST" 'set -e; cd io-screen-render; L=~/io-screen/managed_components/lvgl__lvgl
D="-DLV_CONF_SKIP -DLV_COLOR_DEPTH=32 -DLV_USE_STDLIB_MALLOC=1 -DLV_USE_STDLIB_STRING=1 -DLV_USE_STDLIB_SPRINTF=1"
for f in $(grep -oP "CONFIG_LV_FONT_MONTSERRAT_\K[0-9]+(?==y)" ~/io-screen/sdkconfig.defaults) 14 20 24 28 36 48; do D="$D -DLV_FONT_MONTSERRAT_$f=1"; done
D=$(echo $D | tr " " "\n" | sort -u | tr "\n" " ")
mkdir -p ../io-screen-lvgl; cd ../io-screen-lvgl
if [ "$(cat flags 2>/dev/null)" != "$D" ]; then
    rm -f *.o; find $L/src -name "*.c" | xargs -P 8 -I{} sh -c "gcc -O1 -w $D -I$L -c {} -o \$(echo {} | md5sum | cut -c1-16).o"
    rm -f liblvgl.a; ar rcs liblvgl.a *.o; echo "$D" > flags
fi
cd ../io-screen-render; rm -f *.ppm
gcc -O1 -g -Wall -Wno-format-truncation $D -Itests/render/stubs -Itests/stubs -Imain -I$L tests/render/render.c main/home.c main/oralb.c main/weather_json.c ../io-screen-lvgl/liblvgl.a -lm -o render && ./render'
mkdir -p "$HERE/build-screens"
rsync -a --delete --include '*.ppm' --exclude '*' "$HOST:io-screen-render/" "$HERE/build-screens/"
python3 - "$HERE/build-screens" <<'PY'
import glob, os, struct, sys, zlib
for p in glob.glob(sys.argv[1] + "/*.ppm"):   # PPM -> PNG, twice the size
    d = open(p, "rb").read().split(b"\n", 1)[1]
    rows = b"".join((b"\0" + b"".join(d[(y * 320 + x) * 3:(y * 320 + x) * 3 + 3] * 2 for x in range(320))) * 2 for y in range(240))
    c = lambda t, b: struct.pack(">I", len(b)) + t + b + struct.pack(">I", zlib.crc32(t + b))
    open(p[:-3] + "png", "wb").write(b"\x89PNG\r\n\x1a\n" + c(b"IHDR", struct.pack(">IIBBBBB", 640, 480, 8, 2, 0, 0, 0)) + c(b"IDAT", zlib.compress(rows)) + c(b"IEND", b""))
    os.remove(p)
PY
ls "$HERE/build-screens"
