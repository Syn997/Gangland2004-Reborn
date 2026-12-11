#!/usr/bin/env python3
"""score.py - measure Reborn's pictures against the original's (milestone Q.0).

    python score.py [--reference G:/gangland/GangLand/RebornNew/reference] [--looks classic,modern]

Reads the scenes of scenes.ini from <reference>/original/ and <reference>/reborn/<look>/ (record_original.ps1,
capture.py), measures each scene's region (the HUD left out), prints a table and writes <reference>/report.html
with the pictures side by side. Needs Pillow and numpy.

The numbers (sRGB 0-255 unless said):
  lum      mean brightness (Rec. 709 weights)        contrast  its standard deviation
  p95      the brightness 95 % of the pixels stay below (how bright the highlights are)
  sat      mean HSV saturation (0-1)                 warm      mean red minus blue (> 0: warmer)
  green    mean green minus (red + blue) / 2         a*, b*    mean CIELAB green-red and blue-yellow
  hist     distance of the a*b* colour histograms (0 = the same colours, 1 = none shared)
A delta is Reborn minus original; Classic should come out near 0 in every column (milestone Q.2).
"""
import argparse
import configparser
import html
import os
import sys
from pathlib import Path

import numpy as np
from PIL import Image

HERE = Path(__file__).resolve().parent
DEFAULT_REGION = (0.10, 0.04, 0.84, 0.84)   # left of the minimap, right of the portraits, above the bottom bar
COLUMNS = ["lum", "contrast", "p95", "sat", "warm", "green", "a*", "b*"]


def load_scenes():
    ini = configparser.ConfigParser(inline_comment_prefixes=(";",))
    ini.read(HERE / "scenes.ini", encoding="utf-8")
    return {name: dict(ini[name]) for name in ini.sections()}


def region_of(scene):
    if "region" in scene:
        return tuple(float(v) for v in scene["region"].split(","))
    return DEFAULT_REGION


def load(path, region, size=(1600, 1200)):
    im = Image.open(path).convert("RGB")
    if im.size != size:
        im = im.resize(size, Image.BICUBIC)
    x0, y0, x1, y1 = region
    box = (int(x0 * size[0]), int(y0 * size[1]), int(x1 * size[0]), int(y1 * size[1]))
    return np.asarray(im.crop(box), np.float64)


def to_lab(rgb):
    c = rgb / 255.0
    lin = np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)
    m = np.array([[0.4124, 0.3576, 0.1805], [0.2126, 0.7152, 0.0722], [0.0193, 0.1192, 0.9505]])
    xyz = lin @ m.T / np.array([0.95047, 1.0, 1.08883])
    f = np.where(xyz > 216 / 24389, np.cbrt(xyz), (24389 / 27 * xyz + 16) / 116)
    return np.stack([116 * f[..., 1] - 16, 500 * (f[..., 0] - f[..., 1]), 200 * (f[..., 1] - f[..., 2])], -1)


def measure(rgb):
    r, g, b = rgb[..., 0], rgb[..., 1], rgb[..., 2]
    lum = 0.2126 * r + 0.7152 * g + 0.0722 * b
    mx, mn = rgb.max(-1), rgb.min(-1)
    sat = np.where(mx > 0, (mx - mn) / np.maximum(mx, 1e-6), 0)
    lab = to_lab(rgb)
    hist, _, _ = np.histogram2d(lab[..., 1].ravel(), lab[..., 2].ravel(), bins=32, range=[[-64, 64], [-64, 64]])
    return {
        "lum": lum.mean(), "contrast": lum.std(), "p95": np.percentile(lum, 95), "sat": sat.mean(),
        "warm": (r - b).mean(), "green": (g - (r + b) / 2).mean(),
        "a*": lab[..., 1].mean(), "b*": lab[..., 2].mean(), "_hist": hist / hist.sum(),
    }


def hist_distance(p, q):
    return float(np.sqrt(max(0.0, 1.0 - np.sum(np.sqrt(p * q)))))   # Hellinger


def fmt(v, col):
    return f"{v:.2f}" if col == "sat" else f"{v:.1f}"


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--reference", default=str(HERE.parents[2] / "reference"))
    ap.add_argument("--looks", default="classic,modern")
    args = ap.parse_args()
    ref = Path(args.reference)
    looks = args.looks.split(",")
    scenes = load_scenes()

    rows = []   # (scene, source, metrics)
    missing = 0
    for name, scene in scenes.items():
        region = region_of(scene)
        orig_path = ref / "original" / scene["original"]
        if not orig_path.exists():
            print(f"{name}: no original picture {orig_path}", file=sys.stderr)
            missing += 1
            continue
        orig = measure(load(orig_path, region))
        rows.append((name, "original", orig, orig_path))
        for look in looks:
            path = ref / "reborn" / look / f"{name}.png"
            if not path.exists():
                print(f"{name}: no {look} picture {path}", file=sys.stderr)
                missing += 1
                continue
            m = measure(load(path, region))
            m["hist"] = hist_distance(m["_hist"], orig["_hist"])
            rows.append((name, look, m, path))

    # the table: originals with their values, Reborn as deltas
    head = f"{'scene':<12} {'source':<9}" + "".join(f"{c:>9}" for c in COLUMNS) + f"{'hist':>7}"
    print(head)
    print("-" * len(head))
    originals = {r[0]: r[2] for r in rows if r[1] == "original"}
    for name, source, m, _ in rows:
        if source == "original":
            line = "".join(f"{fmt(m[c], c):>9}" for c in COLUMNS) + f"{'':>7}"
        else:
            o = originals[name]
            line = "".join(f"{'%+.2f' % (m[c] - o[c]) if c == 'sat' else '%+.1f' % (m[c] - o[c]):>9}"
                           for c in COLUMNS) + f"{m['hist']:>7.2f}"
        print(f"{name:<12} {source:<9}" + line)
    for look in looks:
        hs = [m["hist"] for _, s, m, _ in rows if s == look]
        ls = [abs(m["lum"] - originals[n]["lum"]) for n, s, m, _ in rows if s == look]
        if hs:
            print(f"{look}: mean |lum delta| {np.mean(ls):.1f}, mean hist {np.mean(hs):.2f}")

    write_report(ref, rows, originals, looks, scenes)
    print(f"report: {ref / 'report.html'}")
    return 1 if missing else 0


def write_report(ref, rows, originals, looks, scenes):
    out = ref / "report.html"
    rel = lambda p: html.escape(os.path.relpath(p, ref).replace(os.sep, "/"))
    parts = ["<!DOCTYPE html><meta charset='utf-8'><title>Reborn vs original</title><style>",
             "body{background:#111;color:#ddd;font:14px sans-serif;margin:20px}",
             "h2{margin:28px 0 8px}.row{display:flex;gap:8px}.row figure{margin:0;flex:1}",
             "img{width:100%;display:block}figcaption{padding:4px 0;color:#aaa}",
             "table{border-collapse:collapse;margin-top:8px}td,th{padding:3px 10px;text-align:right;"
             "border-bottom:1px solid #333}th:first-child,td:first-child{text-align:left}",
             ".bad{color:#f88}.ok{color:#8c8}</style>",
             "<h1>Reborn against the original</h1><p>Generated by tools/compare/score.py. Deltas are Reborn minus "
             "original in the measured region (the HUD left out); hist 0 = the same colours.</p>"]
    by_scene = {}
    for r in rows:
        by_scene.setdefault(r[0], []).append(r)
    limits = {"lum": 4, "contrast": 4, "p95": 8, "sat": 0.04, "warm": 4, "green": 3, "a*": 2, "b*": 3}
    for name, items in by_scene.items():
        parts.append(f"<h2>{html.escape(name)}</h2><div class='row'>")
        for _, source, _, path in items:
            parts.append(f"<figure><a href='{rel(path)}'><img src='{rel(path)}' loading='lazy'></a>"
                         f"<figcaption>{html.escape(source)}</figcaption></figure>")
        parts.append("</div><table><tr><th>source</th>" + "".join(f"<th>{c}</th>" for c in COLUMNS) +
                     "<th>hist</th></tr>")
        o = originals[name]
        for _, source, m, _ in items:
            cells = []
            for c in COLUMNS:
                if source == "original":
                    cells.append(f"<td>{fmt(m[c], c)}</td>")
                else:
                    d = m[c] - o[c]
                    cls = "ok" if abs(d) <= limits[c] else "bad"
                    cells.append(f"<td class='{cls}'>{d:+.2f}</td>" if c == "sat" else
                                 f"<td class='{cls}'>{d:+.1f}</td>")
            h = "" if source == "original" else f"{m['hist']:.2f}"
            parts.append(f"<tr><td>{html.escape(source)}</td>{''.join(cells)}<td>{h}</td></tr>")
        parts.append("</table>")
    out.write_text("\n".join(parts), encoding="utf-8")


if __name__ == "__main__":
    sys.exit(main())
