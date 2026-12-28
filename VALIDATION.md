# Validation of public beta

- Clean build from isolated original tracked source, ESP-IDF 6.0.1 target ESP32-S3: 2,076/2,076 steps passed.
- Incremental compile of final opt-in privacy changes: 17/17 steps passed; generated unsigned ESP32-S3 application is 2,031,616 bytes (0x1f0000) in a 3,145,728-byte app partition (35% free). No firmware included in export; no signing or flash.
- Final project host test entry point `tests/run.sh`: seven host suites passed using address and undefined-behavior sanitizers (auth, brightness, form, oral-b decoder, brushes, weather, OTA image). Weather suite adds 12 assertions for opt-in, legacy migration, malformed enable value, and network gating.
- Actual final generated firmware header accepted by project OTA-image test (header check only, not signature validation or actual OTA).
- Inline web page JavaScript passes Node syntax check. No actual browser interaction, ESP32 board flash, BLE sample, weather network call or screen rendering verification performed.
- Source-only beta; no prebuilt binary distributed. Broader device testing and complete linked-component notice review are required before distributing firmware binaries.
- Real-world smoke check: the uniquely tagged `ebfa77b.rc1-1227` source candidate was successfully signed with the existing local key and installed by OTA to an existing ESP32-S3-BOX-3. The new version returned after reboot; web service was reachable after the confirmation interval. The device owner reported the update looks good. This is a single-device smoke test, not broad hardware/firmware compatibility validation. No signed image, device identity, personal data, credentials or private key are distributed.
