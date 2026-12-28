#!/usr/bin/env python3
"""Talks to the Box over Wi-Fi (no USB needed).

  tools/remote.py version                 which firmware the Box runs
  tools/remote.py update [FILE]           install a signed firmware
                                          (default build-server/io_screen.bin)
  tools/remote.py location PLACE [--fahrenheit]
                                          where the weather forecast is for,
                                          e.g. "Istanbul" or "Berlin, Germany";
                                          "auto" = from the internet address
                                          (the default; also on the web page)

The Box is found as io-screen.local; set BOX_HOST=192.0.2.10 (in the
environment or tools/local.env) when that name doesn't work on this network.
Asks for the page password; BOX_PASSWORD skips the question.
"""
import base64
import getpass
import json
import os
import sys
import time
import urllib.error
import urllib.parse
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))


def local_env(name):
    try:
        with open(os.path.join(HERE, "local.env")) as f:
            for line in f:
                k, _, v = line.strip().partition("=")
                if k == name:
                    return v.strip("'\"")
    except FileNotFoundError:
        pass
    return None


HOST = os.environ.get("BOX_HOST") or local_env("BOX_HOST") or "io-screen.local"
_password = os.environ.get("BOX_PASSWORD")


def request(path, data=None, content_type=None, timeout=20):
    global _password
    if _password is None:
        _password = getpass.getpass(f"Password for the page on {HOST} (not shown): ")
    req = urllib.request.Request(f"http://{HOST}{path}", data=data)
    req.add_header("Authorization", "Basic " + base64.b64encode(b"io:" + _password.encode()).decode())
    req.add_header("X-IO-Screen", "1")   # the Box wants this on every change
    if content_type:
        req.add_header("Content-Type", content_type)
    try:
        with urllib.request.urlopen(req, timeout=timeout) as r:
            return r.read().decode()
    except urllib.error.HTTPError as e:
        if e.code == 401:
            sys.exit("Wrong password.")
        sys.exit(f"The Box said: {e.code} {e.read().decode().strip()}")
    except (urllib.error.URLError, OSError) as e:
        sys.exit(f"Could not reach the Box at {HOST} ({getattr(e, 'reason', e)}). "
                 "Set BOX_HOST to its IP address if needed.")


def update(path):
    with open(path, "rb") as f:
        image = f.read()
    if image[:1] != b"\xe9":
        sys.exit(f"{path} is not a firmware image.")
    print("Box runs:", request("/api/version").strip())
    print(f"Sending {len(image) // 1024} KB...")
    print(request("/api/update", image, "application/octet-stream", timeout=180).strip())
    print("Waiting for the Box to come back...")
    time.sleep(8)
    for _ in range(30):
        try:
            print("Box runs:", request("/api/version", timeout=5).strip())
            break
        except SystemExit:
            time.sleep(2)
    else:
        sys.exit("The Box did not come back within a minute. If the new version is broken, "
                 "the Box goes back to the old one within about 4 minutes.")
    # The Box keeps the new version only once everything in it works.
    want = image[48:80].split(b"\0")[0].decode(errors="replace")
    waiting, said = "", None
    for _ in range(80):
        try:
            now = request("/api/version", timeout=5).strip()
        except SystemExit:
            time.sleep(3)
            continue
        if now.split(" ")[0] != want:
            sys.exit(f"The new version did not pass its trial{waiting}. The Box went back: {now}")
        if " | on trial" not in now:
            print("The new version is confirmed.")
            return
        waiting = " (" + now.split(" | on trial, ")[-1] + ")"
        if waiting != said:
            print("On trial" + waiting)
            said = waiting
        time.sleep(3)
    sys.exit("The new version is still not confirmed; check it with: tools/remote.py version")


def location(place, fahrenheit):
    unit = "f" if fahrenheit else "c"
    if place == "auto":
        request("/api/settings", urllib.parse.urlencode({"place": "auto", "unit": unit}).encode(),
                "application/x-www-form-urlencoded")
        print("Weather place: automatic, from the internet address.")
        return
    # Place name -> coordinates, with Open-Meteo's free geocoder.
    q = urllib.parse.urlencode({"name": place.split(",")[0].strip(), "count": 10, "format": "json"})
    with urllib.request.urlopen(f"https://geocoding-api.open-meteo.com/v1/search?{q}", timeout=15) as r:
        found = json.load(r).get("results") or []
    rest = [p.strip().lower() for p in place.split(",")[1:]]
    found = [f for f in found
             if all(any(p in str(f.get(k, "")).lower() for k in ("country", "admin1", "country_code"))
                    for p in rest)]
    if not found:
        sys.exit(f'No place called "{place}". Try "City, Country".')
    f = found[0]
    where = ", ".join(x for x in (f.get("name"), f.get("admin1"), f.get("country")) if x)
    body = urllib.parse.urlencode({"place": "manual", "lat": f"{f['latitude']:.4f}",
                                   "lon": f"{f['longitude']:.4f}", "name": f["name"], "unit": unit}).encode()
    request("/api/settings", body, "application/x-www-form-urlencoded")
    print(f"Weather is now for {where}. The Box shows it within a minute.")


def main():
    args = sys.argv[1:]
    if args[:1] == ["version"] and len(args) == 1:
        print(request("/api/version").strip())
    elif args[:1] == ["update"] and len(args) <= 2:
        update(args[1] if len(args) == 2 else os.path.join(HERE, "..", "build-server", "io_screen.bin"))
    elif args[:1] == ["location"] and len(args) in (2, 3) and args[2:] in ([], ["--fahrenheit"]):
        location(args[1], len(args) == 3)
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
