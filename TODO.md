# iO Screen — TODO

Current baseline: source-only public beta, tested by its owner on one ESP32-S3-BOX-3 (see VALIDATION.md). This is a backlog, not an implementation or release approval.

## P0 — Secure Wi-Fi OTA and local web access

- [ ] Design HTTPS/TLS for the embedded web dashboard and OTA endpoint; measure available heap, upload memory use, latency, and recovery on BOX-3.
- [ ] Establish device-specific certificate trust (local CA or explicit certificate/public-key pinning, with a documented first-trust process and rotation/recovery). Do not silently fall back to HTTP or disable certificate validation.
- [ ] Update `tools/remote.py` and web UI to use verified HTTPS. Keep credentials out of URLs, CLI arguments, logs, public repositories and firmware defaults. Continue hidden local password prompts; document password reset, unique strong password and no internet-facing port exposure.
- [ ] Preserve an authenticated upload endpoint and explicit request-origin/CSRF protection. Review rate limiting, request timeouts, body-size limits, interruption handling and concurrent requests; reject unauthenticated or malformed requests before flash when possible.
- [ ] Preserve RSA-3072 application image signing and verification with the matching device key. Keep each private signing key local, never include it in builds distributed to others or commit it. Clarify distinction between signature verification, transport encryption, and hardware Secure Boot.
- [ ] Evaluate rollback and anti-rollback policy: reject unintended downgrade/replay if appropriate while preserving a tested recovery path. Document security-vs-recoverability tradeoffs before changing image version enforcement.
- [ ] Evaluate ESP32-S3 hardware Secure Boot and flash encryption separately: document threat model, key enrollment/recovery, existing hardware migration and irreversible eFuse risk. **Do not program eFuses or enable irreversible settings on an existing device without a separate explicit decision, dedicated spare test hardware, and verified recovery.**
- [ ] Add negative and integration tests: missing/wrong password, untrusted/wrong certificate, missing request header, wrong board/application image, unsigned/wrong-key/tampered image, interrupted upload, too-large payload, downgrade rejection when implemented; validate boot partition and previous firmware remain intact upon rejection.
- [ ] Exercise reboot and automatic rollback on a spare board: Wi-Fi unavailable after upgrade; application startup fails; web service unreachable; OTA interrupted; previous trusted image restored. Current automatic confirmation checks connectivity, not full application health. Preserve old signed image and NVS/history across updates, document safe recovery and verify new version/health after reboot.

Review 2026-12-27. Already there: X-IO-Screen header against CSRF, 1 s delay on a
wrong password, size limits, timeouts, the first 4 KB checked before flash is
touched, hidden password prompts, tests/device_web.py for wrong, unsigned and
oversized uploads. Added: an update is kept only if the screen, Bluetooth, Wi-Fi and
the web server all work; going back from a version with a hung screen worked on
a real board (2026-12-27, see VALIDATION.md). HTTPS is open: it protects the password from others on
the same network, but costs a certificate warning or setup on every phone.
Not planned: Secure Boot, flash encryption (irreversible), anti-rollback (gets in
the way of recovery; replaying an old version needs the password anyway).

## P1 — Discoverable, consistent touch navigation (320×240 BOX-3)

- [x] Add a visible `Brushes` control on the clock screen that takes the user to the current/first assigned brush (or pairing prompt). Today the swipe implementation can fail to open the brush screen when only one brush is paired because it searches only other assigned brushes.
- [x] Provide clearly tappable compact controls on the brush screen: `Other` (disabled if no other brush), `History`, `Stats`, and `Clock`. Prevent accidental screen-off when tapping a navigation control; protect the first touch that wakes a dark display.
- [x] Retain existing swipe shortcuts: left/right other brush, up history, down 30-day stats. Add unobtrusive hints for swipe directions where they help, without obscuring timer, brushing progress or pressure warning. Keep active-brushing takeover and clock/brush toggle behavior consistent.
- [x] Give history/statistics overlays an explicit `Back` or close button, and make scrolling/tapping history rows safe without unintended dismissal. Preserve the brush screen underneath. Disable or defer actions that cannot work while actively brushing.
- [x] Make editing/disconnection discoverable and safe: keep explicit brush-name edit; require an explicit confirmation before forgetting a paired brush so an accidental hold cannot disconnect it.
- [x] Render the actual 320×240 screens via the existing LVGL host renderer, verify no overlaps/clipping at normal and long names, temperature and pressure-warning cases. Add navigation tests for 0/1/2 paired brushes, dark vs lit, swipe/tap, overlay close/scroll, active brushing and return to normal clock. Validate on real touchscreen before deploying.

Done 2026-12-27, tested on the PC with simulated touches and by the owner on the
real touchscreen. Decided differently: `Other` is hidden, not disabled, without
a second brush; the buttons take the place of the quadrant bar only while the
brush is idle; a tap anywhere still closes history and statistics, next to the
cross.

## P2 — Public beta quality and documentation

- [ ] Expand the tested toothbrush model/firmware and ESP32-S3-BOX-3 compatibility matrix; clearly distinguish verified hardware from untested devices.
- [ ] Verify fresh-install privacy defaults for weather and microphone wake on spare hardware, and verify settings/history survive reboot and OTA across existing-device migration. Document manual weather city search vs explicit automatic IP lookup and offline operation.
- [ ] (Pictures drawn from sample data are in the README; the guide is open.) Add anonymized real-screen screenshots or a short demo and a concise interaction guide after navigation work; no personal oral-care logs, MAC addresses, network names or location details in public assets.
- [x] Add reproducible CI for the seven existing host test suites, navigation tests and pinned ESP-IDF 6.0.1 build. (Done 2026-12-27 in `.github/workflows/test.yml`; the license audit stays open.) Audit component/license notices before any binary distribution; keep source-only releases until a safe per-device signing and recovery workflow is documented.
- [ ] Review public beta feedback and triage regressions. Keep private development history and local configuration separate from the public source repository. Do not ship live keys, signed personal firmware or settings.
