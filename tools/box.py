#!/usr/bin/env python3
"""Talks to iO Screen over USB. Needs only Python.

  tools/box.py time       set the Box's clock from this computer
  tools/box.py wifi       connect the Box to Wi-Fi (asks for name and password)
  tools/box.py wifi-off   forget the network and turn Wi-Fi off
  tools/box.py web-password   set the password of the statistics page
  tools/box.py history    print the stored sessions as CSV

PORT=/dev/ttyACM0 picks the port if several Espressif boards are connected.
"""
import getpass
import glob
import os
import select
import sys
import termios
import time
import tty


def find_port():
    if os.environ.get("PORT"):
        return os.environ["PORT"]
    ports = glob.glob("/dev/serial/by-id/usb-Espressif*")
    if len(ports) != 1:
        sys.exit(f"Set PORT=...: found {len(ports)} Espressif serial ports {ports}")
    return ports[0]


def posix_tz():
    """This computer's time zone; the last line of a TZif file is its POSIX rule."""
    with open("/etc/localtime", "rb") as f:
        return f.read().rstrip(b"\n").rsplit(b"\n", 1)[-1].decode() or "UTC0"


def command(fd, make_line, attempts=5):
    """Sends a command until it is acknowledged; returns the @ lines."""
    for _ in range(attempts):
        line = make_line()
        os.write(fd, ("\n" + line + "\n").encode())
        buf, end = b"", time.time() + 3
        while time.time() < end:
            if select.select([fd], [], [], 0.2)[0]:
                buf += os.read(fd, 4096)
                end = max(end, time.time() + 1)
            lines = [l.strip() for l in buf.decode(errors="replace").split("\n")[:-1]]
            if any(l.startswith("@OK " + line.split()[0]) for l in lines):
                return [l for l in lines if l.startswith("@")]
    sys.exit("The Box did not answer. Is it running this version of iO Screen?")


def wifi(fd, ssid, password):
    line = f"wifi {ssid.encode().hex()} {password.encode().hex()}"
    command(fd, lambda: line, attempts=1)
    print("Connecting...")
    end = time.time() + 40
    while time.time() < end:
        time.sleep(1)
        state, reason = command(fd, lambda: "status")[-1].split()[2:4]
        if state not in ("connecting", "off"):
            print(f"Connected. Statistics: http://io-screen.local or http://{state}")
            return
    hint = {"201": "network not found (the Box only supports 2.4 GHz)",
            "15": "wrong password?", "202": "wrong password?", "204": "wrong password?",
            "211": "network security is too old (WPA2 or newer is needed)"}
    sys.exit(f"Not connected: {hint.get(reason, 'reason ' + reason)}. The Box keeps trying.")


def main():
    if len(sys.argv) != 2 or sys.argv[1] not in ("time", "history", "wifi", "wifi-off", "web-password"):
        sys.exit(__doc__)
    if sys.argv[1] == "wifi":
        ssid = input("Wi-Fi name (2.4 GHz): ")
        password = getpass.getpass("Password (not shown): ")
        if not 1 <= len(ssid.encode()) <= 32 or (password and not 8 <= len(password.encode()) <= 63):
            sys.exit("The name must be 1-32 characters and the password 8-63.")
    if sys.argv[1] == "web-password":
        password = getpass.getpass("New password for the page (not shown): ")
        if not 8 <= len(password.encode()) <= 64:
            sys.exit("The password must be 8-64 characters.")
        if getpass.getpass("Again: ") != password:
            sys.exit("The two passwords differ. Nothing was changed.")
    fd = os.open(find_port(), os.O_RDWR | os.O_NOCTTY)
    tty.setraw(fd, termios.TCSANOW)
    termios.tcflush(fd, termios.TCIFLUSH)
    if sys.argv[1] == "time":
        tz = posix_tz()
        reply = command(fd, lambda: f"time {round(time.time())} {tz}")
        got = int(reply[-1].split()[2])
        print("Box clock set to", time.strftime("%Y-%m-%d %H:%M:%S", time.localtime(got)))
        return
    if sys.argv[1] == "wifi":
        wifi(fd, ssid, password)
        return
    if sys.argv[1] == "web-password":
        command(fd, lambda: "webpass " + password.encode().hex())
        print("Password set. In the browser, the user name can be anything.")
        return
    if sys.argv[1] == "wifi-off":
        command(fd, lambda: "wifi -")
        print("Wi-Fi is off and the network is forgotten.")
        return
    sessions = {}
    for l in command(fd, lambda: "history"):
        f = l.split()
        if f[0] == "@H" and len(f) == 8:
            sessions[(f[3], f[2])] = f   # a resumed session replaces its earlier part
    print("ended,approximate,brush,seconds,too_hard")
    for f in sessions.values():
        t = int(f[4])
        when = time.strftime("%Y-%m-%d %H:%M", time.localtime(t)) if t else ""
        print(f"{when},{f[5]},{f[3]},{f[6]},{f[7]}")


if __name__ == "__main__":
    main()
