# iO Screen

ESP32-S3-BOX-3 firmware (ESP-IDF 6.0.1, LVGL) that shows Oral-B iO brushing
from Bluetooth adverts. See README.md for what it does.

## Before calling a change done

1. Ask of every input (adverts, Wi-Fi, web requests, sound, clock, flash):
   what if it stops, comes late, comes twice, or power is lost halfway? Handle
   it and add a test for it. Fake brushes in tests must also go silent.
2. Run `tests/run.sh` and `tools/render-screens.sh`, and look at the pictures
   of the screens that changed. Don't run the latter while
   `tools/build-on-server.sh` runs: both use the same LVGL folder.
3. Check that a new test fails without the change.
4. Review the change with the `code-review` skill, and fix or report what it finds.
5. Say plainly what was only tested on a PC and not on the Box.

## Before pushing to the public repository (iO-Screen-OSS)

- Only when the owner asks. Push one commit with the files as they are, never
  the private history, and with the GitHub noreply address as author.
- Review everything since the last public commit with `code-review`, and with
  `security-review` too if web, update, Wi-Fi or console code changed.
- Search for personal data: names, addresses, MACs, places, keys.
- Bring README.md, VALIDATION.md, RELEASE_VERSION.txt and TODO.md up to date.

## Rules

- The signing key in `keys/` stays on this computer: never in git, never on the
  build server or GitHub.
- Never ask for, type or print the web page's password; the owner enters it.
- Only the brush's own time is saved, never one estimated by the Box.
- The on-screen fonts have only ASCII and the degree sign.
