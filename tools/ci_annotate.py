#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Turns a build log's compiler errors and warnings (gcc / clang / MSVC) into GitHub annotations.

    python tools/ci_annotate.py build.log

GitHub shows annotations on the run's page without logging in, unlike the log itself. At most 50 are printed
(GitHub keeps 10 errors and 10 warnings per step anyway); a CMake error and the first lines of a failure are kept
when no compiler line matches.
"""
import re
import sys

GCC = re.compile(r"^(?P<file>[^:\s][^:]*):(?P<line>\d+):(?:(?P<col>\d+):)?\s*(?P<kind>error|warning|fatal error):\s*(?P<msg>.*)$")
MSVC = re.compile(r"^(?P<file>[^(\s][^(]*)\((?P<line>\d+)(?:,(?P<col>\d+))?\)\s*:\s*(?P<kind>error|warning|fatal error)\s+(?P<msg>.*)$")


def escape(text: str) -> str:
    return text.replace("%", "%25").replace("\r", "").replace("\n", "%0A")


def main() -> int:
    lines = open(sys.argv[1], encoding="utf-8", errors="replace").read().splitlines()
    seen, count = set(), 0
    for line in lines:
        m = GCC.match(line.strip()) or MSVC.match(line.strip())
        if not m:
            continue
        key = (m["file"], m["line"], m["msg"])
        if key in seen:
            continue
        seen.add(key)
        level = "warning" if m["kind"] == "warning" else "error"
        path = m["file"].replace("\\", "/")
        for root in ("/src/", "/tools/"):
            if root in path:
                path = path[path.index(root) + 1:]
                break
        print(f"::{level} file={path},line={m['line']}::{escape(m['kind'] + ': ' + m['msg'])}")
        count += 1
        if count >= 50:
            break
    if count == 0:   # no compiler line: the linker, CMake or a tool failed - show the end of the log
        tail = [l for l in lines if l.strip()][-15:]
        print(f"::error::{escape(chr(10).join(tail))}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
