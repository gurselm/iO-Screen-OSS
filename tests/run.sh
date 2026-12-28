#!/usr/bin/env bash
# Runs the host tests (no board or ESP-IDF needed).
set -euo pipefail
cd "$(dirname "$0")"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
flags=(-std=gnu17 -Wall -Wextra -g -fsanitize=address,undefined -Istubs -I../main)
${CC:-cc} "${flags[@]}" -o "$out/oralb" test_oralb.c ../main/oralb.c
${CC:-cc} "${flags[@]}" -o "$out/brushes" test_brushes.c ../main/history.c ../main/stats.c ../main/oralb.c
${CC:-cc} "${flags[@]}" -o "$out/auth" test_auth.c ../main/auth.c
${CC:-cc} "${flags[@]}" -o "$out/weather" test_weather.c ../main/weather_json.c -lm
${CC:-cc} "${flags[@]}" -o "$out/ota_image" test_ota_image.c ../main/ota_image.c
${CC:-cc} "${flags[@]}" -o "$out/form" test_form.c ../main/form.c ../main/weather_json.c -lm
${CC:-cc} "${flags[@]}" -o "$out/brightness" test_brightness.c ../main/brightness.c
${CC:-cc} "${flags[@]}" -o "$out/health" test_health.c
"$out/auth"
"$out/health"
"$out/brightness"
"$out/form"
"$out/oralb"
"$out/brushes"
"$out/weather"
image=../build-server/io_screen.bin
[ -f "$image" ] || image=
"$out/ota_image" ${image:+"$image"}
