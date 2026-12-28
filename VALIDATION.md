# Validation of public beta

## After the second snapshot (2026-12-28)

Two faults reported by a reader of the code, and what a full read-through found
after that. Tested on a PC, except where noted:

- Installed by OTA on the same board as 37ae724.1228-0858, 095cf5c.1228-1353 and 1f3d322.1228-1400; each passed its trial. The owner looked at the time since the last session on the clock screen and found it right.
- Not tried on a board: the silence and pressure changes, an update during brushing, the restarted Bluetooth scan, the microphone's mute switch, holding a brush's button and "Pin to clock", the web page's switch for it, and two small fixes made after 1f3d322 (a rough "just now" on the clock screen; no question while the other brush is in use).

What changed:

- When adverts stopped, the too-hard warning stayed for up to 15 s (now 2 s) and the timer stood still (now runs on for up to 5 s; only the brush's own time is saved).
- A gap in the adverts while pressing too hard was marked as too hard from end to end.
- A session whose end was never heard was only saved at the brush's next advert.
- `/history.csv` could list a resumed session twice when both brushes were in use.
- A Bluetooth scan that failed to start was not tried again; microphone setup leaked memory; an update during brushing lost what was brushed before it (now one session, taken up again after the restart); the settings page was silent when the Box did not answer.
- New: the clock screen shows for each brush the time since its last session, or the running time and warning while in use, also for two at once; a brush can be left out by holding its button or on the web page, and brought back on its own screen.

## Second snapshot (firmware 46806d8.1227-1919)

- GitHub Actions run on every change: eight host suites, the real screen code drawn on a PC with simulated touches and a check for overlapping texts, and an unsigned ESP-IDF 6.0.1 build.
- Installed by OTA on one ESP32-S3-BOX-3. The owner went through the navigation buttons, the question before forgetting a brush, the weather screen and tapping while brushing, and reported that all of it works.
- Only tested on a PC: the plain clock without Wi-Fi and setting the time on the screen.
- Going back after a broken update, tried on the same board on 2026-12-27: a signed test version whose screen hangs 6 s after the start (Bluetooth, Wi-Fi and the web page kept working) was installed by OTA. It was never confirmed; 182 s after its start the Box restarted by itself into the previous version (cd43aea.1227-2017), and `tools/remote.py update` reported it.
- Not tested on a board: versions broken in other ways (no start, no Bluetooth, no Wi-Fi), and power loss during an update.

## First snapshot (v0.1.0-beta.1)

- Clean build from isolated original tracked source, ESP-IDF 6.0.1 target ESP32-S3: 2,076/2,076 steps passed.
- Incremental compile of final opt-in privacy changes: 17/17 steps passed; generated unsigned ESP32-S3 application is 2,031,616 bytes (0x1f0000) in a 3,145,728-byte app partition (35% free). No firmware included in export; no signing or flash.
- Final project host test entry point `tests/run.sh`: seven host suites passed using address and undefined-behavior sanitizers (auth, brightness, form, oral-b decoder, brushes, weather, OTA image). Weather suite adds 12 assertions for opt-in, legacy migration, malformed enable value, and network gating.
- Actual final generated firmware header accepted by project OTA-image test (header check only, not signature validation or actual OTA).
- Inline web page JavaScript passes Node syntax check. No actual browser interaction, ESP32 board flash, BLE sample, weather network call or screen rendering verification performed.
- Source-only beta; no prebuilt binary distributed. Broader device testing and complete linked-component notice review are required before distributing firmware binaries.
- Real-world smoke check: the uniquely tagged `ebfa77b.rc1-1227` source candidate was successfully signed with the existing local key and installed by OTA to an existing ESP32-S3-BOX-3. The new version returned after reboot; web service was reachable after the confirmation interval. The device owner reported the update looks good. This is a single-device smoke test, not broad hardware/firmware compatibility validation. No signed image, device identity, personal data, credentials or private key are distributed.
