"""PlatformIO pre-build step: turn .env into include/wifi_seed.h (gitignored).

The header holds access points to seed into the device's saved list on first
boot. A missing .env is fine: the header is generated with no entries.
Values are never printed.

Keys: WIFI_SSID / WIFI_PASSWORD, then WIFI_SSID_2 / WIFI_PASSWORD_2, and so on.
"""
from pathlib import Path

MAX_APS = 8


def parse_env(text):
    values = {}
    for line in text.splitlines():
        line = line.strip()
        if not line or line.startswith("#") or "=" not in line:
            continue
        key, value = line.split("=", 1)
        value = value.strip()
        if len(value) >= 2 and value[0] == value[-1] and value[0] in "\"'":
            value = value[1:-1]
        values[key.strip().removeprefix("export ").strip()] = value
    return values


def c_string(text):
    # Octal escapes are always three digits, so a following digit is not absorbed.
    out = []
    for byte in text.encode("utf-8"):
        if 32 <= byte < 127 and byte not in (34, 92, 63):
            out.append(chr(byte))
        else:
            out.append(f"\\{byte:03o}")
    return '"' + "".join(out) + '"'


def access_points(values):
    found = []
    for index in range(1, MAX_APS + 1):
        suffix = "" if index == 1 else f"_{index}"
        ssid = values.get(f"WIFI_SSID{suffix}", "")
        password = values.get(f"WIFI_PASSWORD{suffix}", "")
        if not ssid:
            continue
        if len(ssid.encode()) > 32:
            raise SystemExit(f"WIFI_SSID{suffix} is longer than 32 bytes")
        if password and not 8 <= len(password.encode()) <= 63:
            raise SystemExit(f"WIFI_PASSWORD{suffix} must be 8 to 63 bytes")
        found.append((ssid, password))
    return found


def render(aps):
    lines = [
        "// Generated from .env by scripts/env_to_header.py. Do not edit or commit.",
        "#pragma once",
        "",
        "struct WifiSeed { const char* ssid; const char* password; };",
        "",
        f"constexpr int kWifiSeedCount = {len(aps)};",
        "// The trailing empty entry keeps the array valid when there are no seeds.",
        "constexpr WifiSeed kWifiSeeds[] = {",
    ]
    lines += [f"    {{{c_string(s)}, {c_string(p)}}}," for s, p in aps]
    lines += ['    {"", ""},', "};", ""]
    return "\n".join(lines)


def generate(project_dir):
    project = Path(project_dir)
    env_file = project / ".env"
    values = parse_env(env_file.read_text(encoding="utf-8")) if env_file.exists() else {}
    aps = access_points(values)
    header = project / "include" / "wifi_seed.h"
    content = render(aps)
    if not header.exists() or header.read_text(encoding="utf-8") != content:
        header.write_text(content, encoding="utf-8")
    print(f"wifi_seed.h: {len(aps)} access point(s) from .env")


try:
    Import("env")  # noqa: F821  (provided by PlatformIO's SCons)
except NameError:
    pass
else:
    generate(env["PROJECT_DIR"])  # noqa: F821
