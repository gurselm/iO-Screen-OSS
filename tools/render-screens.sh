#!/usr/bin/env bash
# Runs tests/render/run.sh on the build server and brings the pictures to
# build-screens/ here. Needs a firmware build there first (for LVGL).
# The README's pictures are the readme-*.png ones, copied to docs/screens/.
set -euo pipefail
HERE=$(cd "$(dirname "$0")/.." && pwd)
[ ! -f "$HERE/tools/local.env" ] || . "$HERE/tools/local.env"
HOST=${BUILD_HOST:?set BUILD_HOST=user@host in tools/local.env}
rsync -a --no-times --checksum --delete "$HERE/main" "$HERE/tests" "$HERE/sdkconfig.defaults" "$HOST:io-screen-render/"
rc=0
ssh "$HOST" 'io-screen-render/tests/render/run.sh io-screen/managed_components/lvgl__lvgl io-screen-render/out io-screen-lvgl' || rc=$?
mkdir -p "$HERE/build-screens"
rsync -a --delete --include '*.png' --exclude '*' "$HOST:io-screen-render/out/" "$HERE/build-screens/"
ls "$HERE/build-screens"
exit $rc
