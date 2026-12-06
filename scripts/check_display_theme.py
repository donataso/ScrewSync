#!/usr/bin/env python
"""Fail when DisplayTheme.hpp's COLOR_* and a display's app.toml defines disagree.

    python3 scripts/check_display_theme.py <display folder>
"""
import os
import re
import sys
import tomllib

_HPP = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "main", "lib", "Display", "DisplayTheme.hpp")


def main(display):
    with open(_HPP) as f:
        firmware = {m[1]: int(m[2]) for m in re.finditer(r"constexpr int (COLOR_\w+) = (\d+);", f.read())}
    with open(os.path.join(display, "app.toml"), "rb") as f:
        defines = tomllib.load(f).get("defines", {})
    screen = {k: v for k, v in defines.items() if k.startswith("COLOR_")}
    bad = sorted(k for k in firmware.keys() | screen.keys() if firmware.get(k) != screen.get(k))
    for k in bad:
        sys.stderr.write("%s: DisplayTheme.hpp %s, app.toml %s\n" % (k, firmware.get(k), screen.get(k)))
    return not bad


if __name__ == "__main__":
    sys.exit(0 if main(sys.argv[1]) else 1)
