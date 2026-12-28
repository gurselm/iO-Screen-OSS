#!/usr/bin/env python3
"""Sends the real Box requests it must refuse, and checks that its settings
and firmware stay as they were. Takes about a minute.

  tests/device_web.py            everything; asks for the page password
  tests/device_web.py --no-password   only what needs no password
"""
import base64
import http.client
import os
import re
import socket
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "tools"))
sys.dont_write_bytecode = True
import remote  # noqa: E402

failed = 0


def check(name, ok, detail=""):
    global failed
    failed += not ok
    print(("ok    " if ok else "FAIL  ") + name + (f"  ({detail})" if detail and not ok else ""))


def send(method, path, body=None, headers=None):
    c = http.client.HTTPConnection(remote.HOST, timeout=90)
    try:
        c.request(method, path, body, headers or {})
        r = c.getresponse()
        return r.status, r.read().decode(errors="replace"), r.headers
    finally:
        c.close()


def hold(body, limit):
    """Seconds until the Box closes a 1 GB request that keeps sending body."""
    k = socket.create_connection((remote.HOST, 80), timeout=0.5)
    k.sendall(b"POST /api/update HTTP/1.1\r\nHost: x\r\nContent-Length: 1000000000\r\n\r\n")
    start, sent = time.time(), 0
    try:
        while time.time() - start < limit:
            try:
                if body:
                    sent += k.send(body)
                    time.sleep(0.01)
                elif not k.recv(1024):
                    break
            except socket.timeout:
                pass
    except OSError:   # reset: closed
        pass
    k.close()
    return time.time() - start, sent


def uptime():
    return int(re.search(r"up (\d+) s", remote.request("/api/version")).group(1))


def without_password():
    for path in ("/", "/api/stats", "/history.csv", "/api/version", "/api/settings", "/api/sound"):
        check(f"GET {path} needs the password", send("GET", path)[0] == 401)
    own = {"X-IO-Screen": "1"}
    check("settings need the password", send("POST", "/api/settings", "unit=c", own)[0] == 401)
    check("update needs the password", send("POST", "/api/update", b"x" * 100, own)[0] == 401)
    s, _, h = send("OPTIONS", "/api/settings", None, {
        "Origin": "http://evil.example", "Access-Control-Request-Method": "POST",
        "Access-Control-Request-Headers": "x-io-screen"})
    check("other sites get no permission", "Access-Control-Allow-Origin" not in h, s)
    # Announces 1 GB. Sending: must be cut off right away, not read to the end.
    # Silent: ESP-IDF's server waits 5 s for the first byte, then drops it.
    for name, body, limit in (("a huge upload", bytes(4096), 3), ("a silent one", b"", 7)):
        took, sent = hold(body, limit + 3)
        check(f"{name} without the password is cut off", took < limit, f"{took:.1f} s, {sent} bytes")
    check("and the page still answers", send("GET", "/")[0] == 401)


def with_password():
    before = remote.request("/api/settings")   # asks; stops here if wrong
    started = time.time() - uptime()
    auth = {"Authorization": "Basic " + base64.b64encode(b"io:" + remote._password.encode()).decode()}
    own = {**auth, "X-IO-Screen": "1"}

    def refused(name, path, body, headers, status, text=""):
        begin = time.time()
        try:
            s, answer, _ = send("POST", path, body, headers)
        except OSError as e:   # the Box closes early on a body it won't read
            took = time.time() - begin
            time.sleep(12)   # time to restart, if that is what happened
            state = remote.request("/api/version").strip()
            again = time.time() - uptime() > started + 5
            check(name, False, f"{e} after {took:.1f} s; Box {'RESTARTED' if again else 'did not restart'}: {state}")
            return
        check(name, s == status and text in answer, f"{s} {answer.strip()}")

    s, page, h = send("GET", "/", None, auth)
    check("page opens and can't be framed", s == 200 and "frame-ancestors 'none'" in h.get("Content-Security-Policy", ""))
    refused("settings from another site", "/api/settings", "unit=f&sound=0", auth, 403)
    refused("update from another site", "/api/update", b"x" * 100, auth, 403)
    for body in ("name=%4", "place=manual&lat=nan&lon=1", "place=manual&lat=1%0d%0aX:1&lon=1", "sens=9", "light0=101", "light1=0", "nfrom=24", "clock0=2", "clock1=", "clock0=-1",
                 "unit=cc", "nothing=1", "a" * 1000):
        refused(f"bad settings {body[:34]}", "/api/settings", body, own, 400)

    jpeg = b"\xff\xd8\xff\xe0" + bytes(930_000)
    refused("a JPEG as firmware", "/api/update", jpeg, own, 400, "Not a firmware file")
    refused("too small a file", "/api/update", b"\xe9" + bytes(100), own, 400, "Wrong size")
    with open(os.path.join(HERE, "..", "build-server", "io_screen.bin"), "rb") as f:
        image = f.read()
    other = image.replace(b"io_screen\0", b"xx_screen\0")
    refused("another project's firmware", "/api/update", other, own, 400, "Not an iO Screen")
    # The signature is the last 4 KB sector.
    refused("firmware without a signature", "/api/update", image[:-4096], own, 400, "Rejected")
    changed = bytearray(image)
    changed[len(image) // 2] ^= 1
    refused("signed firmware changed afterwards", "/api/update", bytes(changed), own, 400, "Rejected")
    check("settings and version unchanged", remote.request("/api/settings") == before)
    check("no restart during the test", time.time() - uptime() < started + 5)
    print("Box:", remote.request("/api/version").strip())


without_password()
if sys.argv[1:] != ["--no-password"]:
    with_password()
print("All as expected." if not failed else f"{failed} FAILED")
sys.exit(failed > 0)
