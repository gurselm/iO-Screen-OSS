#!/usr/bin/env bash
# Builds the firmware on the build server, brings the result back to
# build-server/ here and signs it with keys/ota_signing_key.pem (which never
# leaves this computer). --flash then writes it to the BOX-3 on this
# machine's USB, --ota sends it over Wi-Fi, --clean builds from scratch.
#
#   tools/build-on-server.sh [--clean] [--flash | --ota]
#   PORT=/dev/ttyACM0 tools/build-on-server.sh --flash   # if several boards
set -euo pipefail

HERE=$(cd "$(dirname "$0")/.." && pwd)
# The build server: BUILD_HOST=user@host in the environment or in
# tools/local.env (not committed). It needs ESP-IDF in ~/esp/esp-idf-v6.
[ ! -f "$HERE/tools/local.env" ] || . "$HERE/tools/local.env"
HOST=${BUILD_HOST:?set BUILD_HOST=user@host in tools/local.env}
REMOTE=io-screen
CLEAN=0
FLASH=0
OTA=0
for a in "$@"; do
    case $a in
        --clean) CLEAN=1 ;;
        --flash) FLASH=1 ;;
        --ota) OTA=1 ;;
        *) echo "usage: $0 [--clean] [--flash | --ota]" >&2; exit 2 ;;
    esac
done

KEY=$HERE/keys/ota_signing_key.pem
[ -f "$KEY" ] || { echo "No signing key: $KEY (see README, Updates over Wi-Fi)" >&2; exit 1; }

# Shown on the web page and by tools/remote.py version, e.g. e7dcf7a-dirty.1222-1547.
echo "$(git -C "$HERE" describe --always --dirty --exclude '*').$(date +%m%d-%H%M)" > "$HERE/version.txt"

# Changed files (by content) get the server's current time: with the original
# times, an edit made while a build was running looked older than its output
# and was never compiled.
rsync -a --no-times --checksum --delete \
    --exclude /build/ --exclude /keys/ --exclude /build-server/ --exclude /.git/ --exclude /tools/local.env --exclude '*.log' \
    --exclude /tests/test_oralb \
    "$HERE/" "$HOST:$REMOTE/"

start=$(date +%s)
ssh "$HOST" "set -o pipefail; cd $REMOTE && . ~/esp/esp-idf-v6/export.sh >/dev/null \
    && export PATH=\$HOME/.local/bin:\$PATH IDF_CCACHE_ENABLE=1 \
    && { [ $CLEAN = 0 ] || rm -rf build sdkconfig; } \
    && idf.py build > build.log 2>&1; rc=\$?; \
    grep -E 'error:|warning:' build.log | head -n 40; tail -n 3 build.log; exit \$rc"
echo "built on the server in $(( $(date +%s) - start )) s"

mkdir -p "$HERE/build-server"
rsync -a --delete \
    --include 'flash_args' --include '*.bin' --include '*.elf' --include '*.map' \
    --include 'bootloader/' --include 'bootloader/bootloader.bin' \
    --include 'partition_table/' --include 'partition_table/partition-table.bin' \
    --exclude '*' \
    "$HOST:$REMOTE/build/" "$HERE/build-server/"

# Sign here. The Box accepts an update only if it is signed with the same key
# as the version it runs.
. ~/esp/esp-idf-v6/export.sh >/dev/null
APP=$HERE/build-server/io_screen.bin
python -m espsecure sign-data --version 2 --keyfile "$KEY" --output "$APP.signed" "$APP" >/dev/null
mv "$APP.signed" "$APP"
echo "signed $(basename "$APP") ($(stat -c %s "$APP") bytes)"

if [ $OTA = 1 ]; then
    "$HERE/tools/remote.py" update "$APP"
fi

if [ $FLASH = 1 ]; then
    if [ -z "${PORT:-}" ]; then
        ports=(/dev/serial/by-id/usb-Espressif*)
        if [ ${#ports[@]} -ne 1 ] || [ ! -e "${ports[0]}" ]; then
            echo "Set PORT=...: found ${#ports[@]} Espressif serial ports: ${ports[*]}" >&2
            exit 1
        fi
        PORT=${ports[0]}
    fi
    cd "$HERE/build-server"
    python -m esptool --chip esp32s3 -p "$PORT" -b 460800 --before default-reset --after hard-reset \
        write-flash @flash_args
    # Give the Box this computer's date and time zone.
    PORT=$PORT "$HERE/tools/box.py" time
fi
