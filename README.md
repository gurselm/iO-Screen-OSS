# iO Screen

**Public beta — source-only (ESP32-S3-BOX-3).** This version has passed host tests and a successful real-device OTA smoke test on one board. Broader toothbrush/model compatibility has not yet been validated.

Live Oral-B iO brushing display for the ESP32-S3-BOX-3, with no phone needed.

**Concept illustration (AI-generated).** Illustrative hardware and screen design; not a photograph or screenshot of the actual device. The real firmware screen renders are shown below.

![AI-generated iO Screen concept illustration](docs/images/io-screen-concept.jpg)

The BOX-3 passively listens for the brushes' Bluetooth advertisements
(manufacturer ID `0x00DC`). It never connects to them, so the Oral-B app keeps
working alongside it. The screen shows whichever brush is active: a progress
ring to 2:00, a timer, quadrant segments, the mode, and a red warning when you
press too hard. When a session ends, the result stays on screen and is saved
to the history.

| | | |
|:-:|:-:|:-:|
| ![Clock and weather](docs/screens/clock.png)<br>Clock and weather | ![Brushing](docs/screens/brushing.png)<br>Brushing | ![Pressing too hard](docs/screens/too-hard.png)<br>Pressing too hard |
| ![Clock while brushing](docs/screens/clock-brushing.png)<br>Tap while brushing | ![Last session](docs/screens/brush.png)<br>Last session | ![History](docs/screens/history.png)<br>History |
| ![Statistics](docs/screens/statistics.png)<br>30 days | ![Plain clock](docs/screens/plain-clock.png)<br>Without Wi-Fi or weather | |

<sub>Drawn on a PC by the Box's own screen code, with made-up names, sessions and weather.</sub>

- **Clock screen:** while no brush is in use the Box is a small clock: time,
  date, today's weather with the day's range as an arc (the thin inner arc is
  the chance of rain for the rest of the day), and the next 3 days. Below it,
  each brush shows the time since its last session; tap it to open that brush.
  To take a brush off, hold its button while nobody is brushing; "Pin to clock" on that brush's own
  screen brings it back. Settings on the web page can do both too. A brush in
  use always shows. Weather starts off on fresh installations. Enable it
  explicitly in Settings. The place is found from the home's internet address (ipapi.co, or ipwho.is), or chosen under Settings
  on the web page. The forecast comes from Open-Meteo (free, no account)
  every 30 minutes. Picking up a brush, or swiping left/right, shows the
  brush panel.
- **Without Wi-Fi or weather:** Wi-Fi is optional. If none is set, or weather
  is off, the clock screen is plain: a large clock, the date and each brush's
  last session; tap a brush to open it. Without Wi-Fi the time is set on the
  screen: tap the clock while it is unset or after a power loss (`~`), or hold
  it at any other time. Summer time then has to be changed by hand too, unless
  the time zone was set once over USB (`tools/box.py time`).
- **Settings page:** the web page's Settings section sets the weather place,
  °C/°F, brightness, which brushes the clock screen shows and wake on sound (off, low, normal, high), and shows the firmware
  version. Updates are sent from the terminal only.
- **Wakes on sound:** a sound clearly louder than the room's background
  turns the screen on for 1 minute when enabled in Settings (off by default). The microphones are only measured for
  loudness; no sound is recorded, kept or sent. The mute switch turns this
  off. To choose the sensitivity, open Settings on the web page (a phone
  works): a live graph shows the last 15 s of loudness and what each level
  needs.
- **Pairing:** the first two brushes seen *while brushing* are bound to slots
  1 and 2 and remembered across reboots. Long-press the
  brush screen to forget the brush shown; it asks first.
- **Active brush:** a brush takes over the screen when it starts, and stays
  there when idle. If both run at once, the first keeps the screen until it
  stops. On the clock screen each brush has its own button; a swipe left or
  right shows the last brush used. Under an idle
  brush are buttons for the other brush, its history, its statistics and the
  clock; swiping still works too.
- **Pressure:** pressing too hard shows a warning and a running count, and
  leaves red marks on the ring at those moments (first 2:00). Both stay in the
  last-session summary.
- **History:** swipe up for the brush's last 30 sessions; tap to close. About
  4000 sessions are kept in flash (a circular log, so the oldest go first) and
  survive power loss. `tools/box.py history` prints them all as CSV.
- **Statistics:** swipe down for the brush's last 30 days: days brushed,
  sessions, average, share of 2:00 or more, too-hard count and a bar per day.
- **Wi-Fi (optional):** `tools/box.py wifi` asks for the network and stores it
  on the Box. It then keeps the time by itself and serves the statistics to the
  home network at `http://io-screen.local`, or at the IP address shown on the statistics
  screen (needed from behind another router) (`/api/stats` for JSON,
  `/history.csv` for everything). The page needs a password, set with
  `tools/box.py web-password`; the user name can be anything. It is plain HTTP,
  so use a password of its own and don't expose it to the internet.
- **Date without Wi-Fi:** set from the computer when flashing, or any time with
  `tools/box.py time`. The BOX-3 has no battery-backed clock: after a power
  loss it carries on from the last saved time, so it runs late by however long
  the power was off. Dates are marked `~` until the next sync.
- **Names:** tap the name to change it with the on-screen keyboard (✓ saves, ✕
  cancels, empty = "Brush N"). Names belong to the brush itself, so they
  come back if it is forgotten and paired again, in any order.
- **Backlight:** turns on when a brush starts, stays on 2 min after, and turns
  on for 30 s on touch and 1 min on sound. While brushing, a tap switches
  between the brush and the clock screen, where each brush in use shows its
  time (blue, green from 2:00, red when pressing too hard);
  otherwise a tap on a lit screen turns it off, and sound then leaves it off for 15 s. Brightness has three
  levels, set on the settings page: day, evening (after sunset) and night
  (between two hours you choose; 22:00 to 7:00 at first). Settings are at the top of `main/ui.c`.
- **Not available without the app's private protocol:** 3D zone tracking,
  scores, battery %.

## Build and flash

With ESP-IDF v6 set up on this machine:

```sh
idf.py set-target esp32s3
idf.py build
```

The build is unsigned. Before a first USB installation, sign it with **your own**
RSA-3072 OTA signing key. Make the key once, and never publish it. Keep an
existing key for boards already installed with it; do not make a new one.

```sh
# Only once, if you have no key yet:
mkdir -p keys
espsecure generate-signing-key --version 2 --scheme rsa3072 keys/ota_signing_key.pem
```

```sh
# Sign; this replaces only the local build artifact.
python -m espsecure sign-data --version 2 --keyfile keys/ota_signing_key.pem \
  --output build/io_screen.bin.signed build/io_screen.bin
mv build/io_screen.bin.signed build/io_screen.bin
# Flash only when your attached board is ready for this image:
# idf.py flash
# tools/box.py time
```

Or build on another machine over SSH and flash over USB here. Put
`BUILD_HOST=user@host` in `tools/local.env` first:

```sh
tools/build-on-server.sh --flash        # PORT=/dev/ttyACM0 if several boards
idf.py -p /dev/ttyACM0 monitor          # optional: watch the logs
```

### Updates over Wi-Fi

After one flash over USB with this version, updates go over Wi-Fi:

```sh
tools/build-on-server.sh --ota          # build, sign and send
tools/remote.py update                  # or send build-server/io_screen.bin
tools/remote.py version
```

A file that isn't an iO Screen firmware is refused in memory, before flash is
touched. `tests/device_web.py` tries wrong files, unsigned firmware and other
bad requests against the real Box (it asks for the page password).

The Box accepts only images signed with the same key as the version it runs:
`keys/ota_signing_key.pem`, made once as shown above. It is not in git and is never copied to the build server; keep a copy
somewhere safe, because without it the Box can only be updated over USB.
The page password is needed too. A new version is on
trial at first: it is kept once the screen, Bluetooth, Wi-Fi and the web page
have all worked for 10 seconds (Wi-Fi and the page only if a
network is set). If that doesn't happen within 3 minutes, or it
restarts before, the Box goes back to the previous version. `update` waits and
says which it was. Set `BOX_HOST=<ip>` in
`tools/local.env` if `io-screen.local` doesn't resolve on your network.

The serial log prints every changed advertisement as raw hex plus the decoded
fields. Use it to check the byte layout on your brushes.

Tests for decoding, pairing, names and pressure tracking run on the PC, with
no board or ESP-IDF needed:

```sh
tests/run.sh
```

`tests/render/run.sh` draws the real screen code on a PC, plays through the
touches and checks for overlapping texts, without the Box;
`tools/render-screens.sh` does it on the build server and saves the pictures in
`build-screens/`. GitHub runs all of this and an unsigned build on every change
(`.github/workflows/test.yml`).

Packet layout follows the MIT-licensed [oralb-ble](https://github.com/Bluetooth-Devices/oralb-ble) and [bleparser](https://github.com/Ernst79/bleparser) decoders used by Home Assistant. See [third-party notices](THIRD_PARTY_NOTICES.md).

Unofficial project, not affiliated with Oral-B or Espressif. Compatible models vary. This is not medical advice.

**Privacy:** new installations leave weather off even when Wi-Fi is configured. Existing stored location preferences are retained. Enable automatic lookup or choose a city in Settings; choose Off to stop subsequent requests (a request already in flight may finish). The forecast provider receives location and source IP. Use local/offline operation if this is not desired. Web endpoints use password-protected HTTP only, not TLS. Use a separate password and a trusted private LAN.

## License

Original iO Screen source is released under the [MIT License](LICENSE). See [third-party notices](THIRD_PARTY_NOTICES.md) for upstream attributions and separately licensed components.
