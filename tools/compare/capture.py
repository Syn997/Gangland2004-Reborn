#!/usr/bin/env python3
"""capture.py - render the comparison scenes (scenes.ini) in Reborn (milestone Q.0).

    python capture.py --exe build/ninja-release/src/GanglandReborn.exe --game G:/gangland/GangLand
                      [--reference G:/gangland/GangLand/RebornNew/reference] [--looks classic,modern]
                      [--scenes ch01_start,ch01_far]

Reborn runs from a private copy in <reference>/reborn/_run with fixed settings (no HD texture pack, no frame
counter), so the player's own settings.ini plays no part. Pictures: <reference>/reborn/<look>/<scene>.png at
1600 x 1200, the size the original's pictures have. Needs Pillow.
"""
import argparse
import configparser
import shlex
import shutil
import subprocess
import sys
from pathlib import Path

from PIL import Image

HERE = Path(__file__).resolve().parent
SETTINGS = """; written by tools/compare/capture.py
[Display]
ShowFps = 0
[Graphics]
HdTextures = 0
RenderScale = 100
[Interface]
Language = auto
"""


def load_scenes(path):
    ini = configparser.ConfigParser(inline_comment_prefixes=(";",))
    ini.read(path, encoding="utf-8")
    return {name: dict(ini[name]) for name in ini.sections()}


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--exe", required=True, help="GanglandReborn.exe to render with")
    ap.add_argument("--game", required=True, help="the original game's folder (its Data)")
    ap.add_argument("--reference", default=str(HERE.parents[2] / "reference"))
    ap.add_argument("--looks", default="classic,modern")
    ap.add_argument("--scenes", default="", help="only these (comma separated)")
    ap.add_argument("--size", default="1600x1200")
    args = ap.parse_args()

    scenes = load_scenes(HERE / "scenes.ini")
    wanted = [s for s in args.scenes.split(",") if s] or list(scenes)
    reference = Path(args.reference)
    run = reference / "reborn" / "_run"
    run.mkdir(parents=True, exist_ok=True)
    exe = run / Path(args.exe).name
    shutil.copy2(args.exe, exe)
    (run / "settings.ini").write_text(SETTINGS, encoding="utf-8")

    failed = 0
    for look in args.looks.split(","):
        out = reference / "reborn" / look
        out.mkdir(parents=True, exist_ok=True)
        for name in wanted:
            if name not in scenes:
                print(f"{name}: not in scenes.ini", file=sys.stderr)
                failed += 1
                continue
            bmp = run / f"{name}_{look}.bmp"
            cmd = [str(exe), "--game", args.game, "--size", args.size, "--look", look, "--weather", "clear", "--no-autopilot",
                   "--shot", str(bmp)] + shlex.split(scenes[name]["reborn"])
            try:
                result = subprocess.run(cmd, cwd=run, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                                        timeout=300)
                code = result.returncode
            except subprocess.TimeoutExpired:
                code = "timeout"
            if code != 0 or not bmp.exists():
                print(f"{look}/{name}: failed ({code}), see {run / 'reborn.log'}", file=sys.stderr)
                failed += 1
                continue
            png = out / f"{name}.png"
            Image.open(bmp).convert("RGB").save(png)
            bmp.unlink()
            print(f"{look}/{name} -> {png}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
