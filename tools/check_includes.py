#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Checks the module rules of docs/architecture.md: a module includes only the modules on the lines below its own.

    python tools/check_includes.py          (from the repository's root; exit code 1 when a rule is broken)

Modules on the same line do not include each other, with one exception: modes/ includes app/game_mode.h.
"""
import pathlib
import re
import sys

# the lines of the diagram in docs/architecture.md, top first
LAYERS = [
    ["app", "modes"],
    ["script", "hud"],
    ["game"],
    ["ui"],
    ["render", "audio"],
    ["formats"],
    ["core"],
]
ALLOWED = {("modes", "app/game_mode.h")}   # the one exception on a line

LEVEL = {m: i for i, line in enumerate(LAYERS) for m in line}
INCLUDE = re.compile(r'^\s*#\s*include\s+"([^"]+)"')


def main() -> int:
    src = pathlib.Path(__file__).resolve().parent.parent / "src"
    broken = []
    for path in sorted(src.rglob("*")):
        if path.suffix not in (".h", ".cpp"):
            continue
        rel = path.relative_to(src)
        module = rel.parts[0] if len(rel.parts) > 1 else None
        if module not in LEVEL:
            continue   # main.cpp, third_party
        for number, line in enumerate(path.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
            m = INCLUDE.match(line)
            if not m:
                continue
            target = m.group(1)
            other = target.split("/")[0]
            if other not in LEVEL or other == module or (module, target) in ALLOWED:
                continue
            if LEVEL[other] <= LEVEL[module]:   # above, or on the same line
                broken.append(f"src/{rel.as_posix()}:{number}: {module}/ includes {target}")
    for b in broken:
        print(b)
    print(f"check_includes: {len(broken)} include(s) against the module rules")
    return 1 if broken else 0


if __name__ == "__main__":
    sys.exit(main())
