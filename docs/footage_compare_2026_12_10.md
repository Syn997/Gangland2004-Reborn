# Footage comparison: original vs Reborn, chapter 1 (2026-12-10)

The first step of milestone Q ([plan](milestone_q_2026_reborn_plan.md)): footage of the original, compared with
Reborn's automated chapter-1 run in both looks.

## Sources

* **Original:** a public 1080p playthrough of Conquest 1, "Meeting Vincenzo" (YouTube, BaqFish,
  https://www.youtube.com/watch?v=RnXN3s6lhdU): 18 frames at 5 ... 590 s, checked against screenshots of the original
  taken on the developer's own copy (they measure the same, so video compression is not the cause). The frames are
  kept locally for the comparison and are **not** part of this repository.
* **Reborn:** Linux build, chapter 1 with the test autopilot (`Chapter = 1`, `[Test] PlayerDamageTaken = 0.15`),
  1600x900, English, clear weather, `--shot-every 10`, both looks. Won after 521 s. Night: `--hour 20 --seconds 250`.

## Measured (game area, HUD cut off; mean over matched in-game frames)

| | brightness | contrast (lum std) | saturation | warmth (R-B) |
|---|---|---|---|---|
| Original, day (video) | 0.153 | 0.111 | 0.53 | +0.079 |
| Original, own screenshots | 0.11 - 0.19 | 0.10 - 0.15 | 0.41 - 0.57 | +0.07 |
| Reborn Modern | 0.215 | 0.094 | 0.24 | +0.039 |
| Reborn Classic | 0.185 | 0.107 | 0.27 | +0.045 |

## Gaps, most visible first

1. **Colour grade (both looks).** Reborn has half the saturation and half the warmth of the original, a green-grey
   cast, and Modern is brighter with less contrast (a hazy, overcast look). The original's day is warm sepia/yellow
   with hard, dark, long shadows (trees, lamp posts); its interiors are saturated warm wood and red/brown. Even
   Classic is too grey-green - so it is likely the light values / texture colour path (gamma, the x2.3 linear
   conversion, daylight table, fog colour) and not only Modern's tone curve.
2. **Stun effect bug:** during melee fights the stun effect draws as big **white triangle shards** (Classic) and a
   **blue glowing blob** (Modern, bloom) around the fighters - reproducible in chapter 1 at ~230-260 s near the
   newspaper stand (T-Gun's henchmen).
3. **Story splash at the chapter end:** Reborn shows the file path `data/streams/Challenges/Italian_splash.ogg` as the
   headline, the headline ("GOODNIGHT JIMMY...") as the body, and no story text; the button says START instead of
   GO ON!. The loading splash is right.
4. **Splash layout at 16:9:** the original fills the screen width with the picture (bars top and bottom only) and the
   story text is about twice as large; Reborn draws a 4:3 picture with bars on all sides and small text.
5. **Camera:** the original's default view looks straight along the streets (north up, buildings axis-aligned);
   Reborn's chapter camera is turned ~35 deg (`render/scene/camera.h`, yaw 0.6), so every street is diagonal. People are
   also ~20 % smaller on screen (original ~10 % of the screen height, Reborn ~8 %).
6. **Interiors:** the original's rooms are brighter and warmer than the street; Reborn's rooms are as dark as or darker
   than the street, checker floors read grey.
7. **Night:** the original's night is deep navy with crisp, bright light pools on the pavement under each lamp and
   from windows; Reborn's night has a purple cast and the lamp pools on the ground are faint.
8. **Dialogs:** the original's deal / Vincenzo cards are large on screen; Reborn's are small at 1600x900 (HUD 100 %).
   Partly resolution (the original's art is fixed-pixel), but the default HUD size could follow the screen height.

## Not compared yet

Motion (walk/run cycles, death falls, muzzle flashes, car driving), sound, the later chapters. A clip-by-clip
animation check needs short frame runs (`--shot-every 0.0667`) against the same moments of the video.
