#!/usr/bin/env python3
"""Check the phone setup page on a running tablet, from this computer over Wi-Fi.

Usage: webtest.py PORT
Needs the tablet and this computer on the same network, and pyserial. It opens the
setup screen over USB, tries the page's rules, then removes what it added. Prints
only pass or fail: no network names, passwords or addresses.
"""
import http.client
import re
import sys
import time
import urllib.parse
from pathlib import Path

import serial

import tablet

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "scripts"))
from env_to_header import access_points, parse_env  # noqa: E402

failures = []
seen = []  # what recent requests got, to explain a failure


def check(name, ok):
    print(f"{'PASS' if ok else 'FAIL'}  {name}" + ("" if ok else f"  (got {seen[-1:]})"))
    if not ok:
        failures.append(name)


def command(port, text, wait=0.8):
    port.write((text + "\n").encode())
    time.sleep(wait)


def web_state(port):
    port.reset_input_buffer()
    port.write(b"WEB\n")
    end = time.time() + 5
    while time.time() < end:
        line = port.readline().decode("utf-8", "replace")
        at = line.find("WEB running=")
        if at >= 0:
            return dict(part.split("=", 1) for part in line[at + 4:].split())
    return {}


def request(ip, method, path, form=None, host=None, origin=True):
    """(status, body), or (None, "") if nothing answers."""
    connection = http.client.HTTPConnection(ip, 80, timeout=6)
    try:
        headers = {"Host": host or ip}
        body = None
        if method == "POST":
            body = urllib.parse.urlencode(form or {})
            headers["Content-Type"] = "application/x-www-form-urlencoded"
            if origin:
                headers["Origin"] = origin if isinstance(origin, str) else f"http://{host or ip}"
        connection.request(method, path, body, headers)
        reply = connection.getresponse()
        seen.append(reply.status)
        return reply.status, reply.read().decode("utf-8", "replace")
    except OSError as error:
        seen.append(type(error).__name__)
        return None, ""
    finally:
        connection.close()


def main():
    env = Path(__file__).resolve().parent.parent / ".env"
    secrets = [p for _, p in access_points(parse_env(env.read_text())) if p] if env.exists() else []

    def leaks(text):
        return any(secret in text for secret in secrets)

    port = serial.Serial()
    port.port, port.baudrate, port.timeout = sys.argv[1], 115200, 2
    port.dtr, port.rts = False, False
    port.open()
    tablet.lines(port, 8, until="[sky] card=")
    time.sleep(20)  # time to join Wi-Fi
    command(port, "MASK")
    command(port, "TAP 822 664")  # settings
    command(port, "TAP 1216 142", 6)  # phone setup
    state = web_state(port)
    ip, pin = state.get("home", ""), state.get("pin", "")
    check("setup is running with the tablet's own network and the home one",
          state.get("running") == "1" and bool(state.get("own")) and bool(ip))
    if not ip:
        sys.exit("the tablet is not on Wi-Fi")

    status, page = request(ip, "GET", "/")
    check("first page asks for the PIN and lists nothing", status == 200 and "/unlock" in page and "<li>" not in page)
    check("a foreign Host is refused", request(ip, "GET", "/", host="evil.example")[0] == 403)
    check("a change with a foreign Origin is refused",
          request(ip, "POST", "/unlock", {"pin": pin}, origin="http://evil.example")[0] == 403)
    check("a change with no Origin is refused", request(ip, "POST", "/unlock", {"pin": pin}, origin=False)[0] == 403)
    status, _ = request(ip, "POST", "/network", {"ssid": "skymap-test-net", "password": "password123"})
    check("a change without unlocking is refused", status == 403)

    wrong = "0000" if pin != "0000" else "1111"
    status, page = request(ip, "POST", "/unlock", {"pin": wrong})
    check("a wrong PIN is refused and counted", status == 403 and "4 tries left" in page)
    status, page = request(ip, "POST", "/unlock", {"pin": pin})
    match = re.search(r"name=token value=([0-9a-f]{32})", page)
    check("the right PIN unlocks", status == 200 and match is not None)
    check("the unlocked page sends no saved password", not leaks(page))
    token = match.group(1) if match else ""

    status, page = request(ip, "POST", "/network", {"token": token, "ssid": "skymap-test-net", "password": "short"})
    check("a short password is not saved", "too short" in page)
    status, page = request(ip, "POST", "/network",
                           {"token": token, "ssid": "skymap-test-net", "password": "password123"})
    check("a network is saved", status == 200 and "Network saved" in page)
    check("the reply does not echo the password", "password123" not in page and not leaks(page))
    status, page = request(ip, "POST", "/location", {"token": token, "lat": "95", "lon": "0"})
    check("an impossible location is refused", "Not saved" in page)
    status, page = request(ip, "POST", "/location", {"token": token, "lat": "12.5", "lon": "-45"})
    check("a location is saved", "Location saved" in page)

    for _ in range(4):
        status, page = request(ip, "POST", "/unlock", {"pin": wrong})
    check("the fifth wrong PIN closes setup", "Setup closed" in page)
    time.sleep(2)
    check("nothing answers afterwards", request(ip, "GET", "/")[0] is None)
    check("the tablet says why", web_state(port).get("closed") == "2")

    command(port, "TAP 64 142")    # back to the sky
    command(port, "TAP 822 664")
    command(port, "TAP 1216 142", 6)
    again = web_state(port)
    check("a new session has a new PIN", again.get("running") == "1" and again.get("pin") != pin)
    check("the old token no longer works",
          request(ip, "POST", "/network", {"token": token, "ssid": "x"})[0] == 403)
    command(port, "TAP 64 142", 3)  # leave the screen
    check("leaving the screen stops the server", request(ip, "GET", "/")[0] is None)
    command(port, "FORGETTEST", 2)
    print(f"{len(failures)} failed")
    sys.exit(1 if failures else 0)


if __name__ == "__main__":
    main()
