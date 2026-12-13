#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""unlock_chapters.py - open every campaign chapter in the original's and in Reborn's player profile, for comparing.

    python tools/unlock_chapters.py original <Gangland folder> [xp per chapter]
    python tools/unlock_chapters.py reborn   <Reborn profile.ini> [xp per chapter]

Both games keep the same progress: a chapter is selectable once the chapter before it is won, and a chapter starts the
hero with the sum of the experience earned in the chapters before it. This marks every chapter and challenge won,
sets each chapter's hero experience to the same amount (default 3000) and unlocks the challenges' super units, so
chapter N starts alike in both games. The other values a profile has are kept. The file is backed up first (<name>.bak, once).

The original's profile (profiles/<id>.pro) is an ini file followed by "SIGN" and a 32-bit big-endian checksum
(gangland.exe 0x601af0): sum = 0xEAD67, factor = 1; for every byte >= 0x20 of the text: sum += byte x factor,
factor = factor x 0x570C6A7 + 0x427407B (all mod 2^32). Its campaign keys are [level_<LevelID>_<difficulty - 1>]
(0x508d30, the LevelIDs of data/maps/singleplayer.ini): level_is_unlocked, level_is_completed, hero_xp and, for a
challenge, usu_<super unit> = 1. This writes them for all three difficulties.
"""
import os
import re
import shutil
import sys

# data/maps/singleplayer.ini: (LevelID, Reborn's mission id, super unit of a challenge)
CHAPTERS = [
    (0, "little_italy/con1/little_italy"), (2, "little_italy/con2/little_italy"), (4, "little_italy/con3/little_italy"),
    (6, "little_italy/con4/little_italy"), (8, "docks/con5/docks"), (10, "docks/con6/docks"), (12, "docks/con7/docks"),
    (14, "docks/con8/docks"), (16, "poor/con9/poor"), (18, "poor/con10/poor"), (20, "poor/con11/poor"),
    (22, "vegas/con12/vegas"), (24, "vegas/con13/vegas"), (26, "vegas/con14/vegas"), (28, "vegas/con15/vegas"),
    (30, "vegas/con16/vegas"),
]
CHALLENGES = [
    (3, "sniper/sniper", "SNIPER"), (5, "big_mamma/big_mamma", "STOREMANAGER"), (7, "thief/thief", "THIEF"),
    (11, "infiltrator/infiltrator", "INFILTRATOR"), (13, "assassin/assassin", "ASSASSIN"),
    (15, "bomber/bomber", "BOMBER"), (17, "super_bouncer/super_bouncer", "SUPERBOUNCER"),
    (21, "bodyguard/bodyguard", "BODYGUARD"), (23, "ninja/ninja", "SUPERNINJA"),
    (25, "black_widow/black_widow", "BLACKWIDOW"), (27, "bazooka/bazooka", "BAZOOKAUNIT"),
    (29, "businessman/businessman", "BUSINESSMAN"),
]


def backup(path):
    if not os.path.exists(path + ".bak"):
        shutil.copyfile(path, path + ".bak")


def checksum(text):
    total, factor = 0xEAD67, 1
    for b in text:
        if b >= 0x20:
            total = (total + b * factor) & 0xFFFFFFFF
            factor = (factor * 0x570C6A7 + 0x427407B) & 0xFFFFFFFF
    return total


def parse_ini(text):
    """[(section, [(key, value)])] in file order; keys keep their case."""
    sections, current = [], None
    for line in text.splitlines():
        line = line.strip()
        m = re.fullmatch(r"\[(.+)\]", line)
        if m:
            current = (m.group(1), [])
            sections.append(current)
        elif "=" in line and current is not None:
            key, value = line.split("=", 1)
            current[1].append((key.strip(), value.strip()))
    return sections


def set_value(sections, section, key, value, keep=True):
    for name, keys in sections:
        if name.lower() == section.lower():
            for i, (k, _) in enumerate(keys):
                if k.lower() == key.lower():
                    if not keep:
                        keys[i] = (k, value)
                    return
            keys.append((key, value))
            return
    sections.append((section, [(key, value)]))


def original(folder, xp):
    profiles = os.path.join(folder, "profiles")
    names = [n for n in os.listdir(profiles) if re.fullmatch(r"\d+\.pro", n)]
    if not names:
        sys.exit("no profile in " + profiles)
    for name in names:
        path = os.path.join(profiles, name)
        data = open(path, "rb").read()
        sign = data.rfind(b"SIGN")
        body = data[:sign] if sign >= 0 else data
        if sign >= 0 and int.from_bytes(data[sign + 4:sign + 8], "big") != checksum(body):
            sys.exit(name + ": the checksum does not match - not changed")
        backup(path)
        sections = parse_ini(body.decode("latin-1"))
        for difficulty in range(3):
            for level, _ in CHAPTERS:
                s = "level_%d_%d" % (level, difficulty)
                set_value(sections, s, "hero_xp", str(xp), keep=False)
                set_value(sections, s, "level_is_completed", "1")
                set_value(sections, s, "level_is_unlocked", "1")
            for level, _, unit in CHALLENGES:
                s = "level_%d_%d" % (level, difficulty)
                set_value(sections, s, "level_is_completed", "1")
                set_value(sections, s, "level_is_unlocked", "1")
                set_value(sections, s, "usu_" + unit, "1")
        text = "".join("[%s]\n%s\n" % (n, "".join("%s = %s\n" % kv for kv in keys)) for n, keys in sections)
        body = text.encode("latin-1")
        open(path, "wb").write(body + b"SIGN" + checksum(body).to_bytes(4, "big"))
        print("%s: %d chapters and %d challenges open, %d XP each chapter" % (name, len(CHAPTERS), len(CHALLENGES), xp))


def reborn(path, xp):
    text = open(path, encoding="utf-8").read()
    backup(path)

    def get(key):
        m = re.search(r"^%s\s*=(.*)$" % key, text, re.M | re.I)
        return [v.strip() for v in m.group(1).split(",") if v.strip()] if m else []

    completed = get("Completed")
    hero = dict(e.split("=", 1) for e in get("HeroXp") if "=" in e)
    units = get("SuperUnits")
    for _, mission in CHAPTERS:
        mid = "data/maps/conquest/%s.ini" % mission
        if mid not in completed:
            completed.append(mid)
        hero[mid] = str(xp)
    for _, mission, unit in CHALLENGES:
        mid = "data/maps/challenge/%s.ini" % mission
        if mid not in completed:
            completed.append(mid)
        if unit not in units:
            units.append(unit)

    def put(key, values):
        nonlocal text
        text = re.sub(r"^%s\s*=.*$" % key, "%s = %s" % (key, ", ".join(values)), text, count=1, flags=re.M | re.I)

    put("Completed", completed)
    put("HeroXp", ["%s=%s" % (k, v) for k, v in hero.items()])
    put("SuperUnits", units)
    open(path, "w", encoding="utf-8", newline="\n").write(text)
    print("%s: %d chapters and %d challenges open, %d XP each chapter" % (path, len(CHAPTERS), len(CHALLENGES), xp))


if __name__ == "__main__":
    if len(sys.argv) < 3 or sys.argv[1] not in ("original", "reborn"):
        sys.exit(__doc__)
    amount = int(sys.argv[3]) if len(sys.argv) > 3 else 3000
    (original if sys.argv[1] == "original" else reborn)(sys.argv[2], amount)
