# Milestone Q - "a real 2026 Reborn": the quality plan (2026-12-10)

Everything of the original is playable (milestones 1 - 12, G, P, R, M). Milestone Q is about quality, measured against
footage of the original ([comparison](footage_compare_2026_12_10.md)).

**Decisions (2026-12-10):** Classic = the original, *cleaned up*; Modern keeps the original's mood (the film look stays
optional, not the default) and should simply look nice - at night like a modern 1920s top-down game (Q.3b); ultrawide 21:9 / 32:9 screens: yes; controller: no.

## Ground rules

* The player's original game files stay required; nothing from them goes into the repository or the release
  (HD textures, colour tables made from the original's pictures, sounds - all built on the player's PC or read at run
  time). Reference frames of the original are kept outside the repository.
* Reborn's own new texts get German entries in `src/core/localization.cpp`.
* **Classic** = the original's colours, light, fog, camera and layout, without its 2004 defects (smooth edges,
  mipmaps and anisotropic filtering, no shimmer, sharp text, correct aspect at any screen size). No new effects.
  **Modern** = a 2026 renderer that keeps the original's palette, warmth and contrast and adds detail. Classic is
  fixed first; Modern is graded against it.
* Every package ends with the regression (all scenarios, chapter 1 won by the autopilot, the 16 skirmish maps, the Lua
  self-test) and the comparison harness (Q.0) showing the package's scenes moved towards the reference.

## Q.0 Comparison harness (first - everything else is measured with it)

* `tools/compare/` (Python, not shipped): `reference/` holds frame descriptions only (scene, chapter, time, camera
  `x,z,yaw,pitch,dist`, hour); the pictures live outside the repository.
* `capture.py` runs GanglandReborn for each scene with `--cam`, `--hour`, `--weather clear`, `--seconds`, both looks,
  at 16:9 and 21:9.
* `score.py` crops the HUD away and reports mean luminance, contrast (luminance std), saturation, warmth (R-B), green
  cast, the 95th percentile and a Lab colour-histogram distance; writes `report.html` with side-by-sides.
* Targets for day scenes: saturation 0.45 - 0.55, warmth +0.07, contrast >= 0.11 (Reborn today: 0.24 - 0.27 /
  +0.04 / 0.09 - 0.11).
* Scenes v1 (chapter 1): loading splash, arms dealer deal dialog, restaurant, safehouse, street by day, street at
  night, T-Gun's den, end splash.

**Q.0 done (2026-12-11)** - against the original itself instead of footage ([tools/compare/](../tools/compare/README.md)):

* `drive_original.ps1` drives the player's own `gangland.exe` (windowed 1600 x 1200): it moves the game's cursor by
  raw mouse steps, clicks, turns the wheel, presses keys, waits for a screen by its brightness and saves the window.
  `record_original.ps1` records the scenes with it in about a minute (from the start through the intro, the menu and
  chapter 1's splash to the game).
* `capture.py` renders the same scenes (`scenes.ini`) with a private copy of Reborn at 1600 x 1200, both looks, fixed
  settings (no HD pack). `--pan right,forward[@s]` is new for scenes away from where the script puts the camera.
* `score.py` measures the scenes without the HUD and writes `reference/report.html` (the pictures side by side).
* Scenes v1: chapter 1's story splash, its first view, the wheel's farthest and nearest zoom. The original's arrow
  keys do not scroll, so other places of the map need clicks on the minimap (next scenes).
* The footage targets above are replaced by the original's own numbers (day, chapter 1 start): luminance 54.7,
  contrast 29.6, p95 107, saturation 0.31, warmth (R-B) +11.8 on 0-255.
* Baseline: the splash matches (luminance +1, histogram 0.04). Classic's world is **~12 levels (~22 %) darker**, with
  less contrast (-7 to -10) and dimmer highlights (p95 -17 to -24); hue and warmth are close (Q.2's job). Modern is
  near in brightness (-6 to +1) but less saturated (-0.05 to -0.09). The numbers include content differences (the
  closed safehouse, the missing neon sign).
* Camera, found with it: the original **starts at zoom 0.3** (the camera call at gangland.exe 0x5b04c3: zoom 0.3,
  pitch 0.8), and zoom is the *vertical* view angle. Q.1's reading (zoom 0.4 as the horizontal angle) gave the same
  start picture but a too short zoom range: the wheel's farthest view is 1.72 x the start, the nearest 1 / 1.9 -
  Reborn now 1.69 x and 1 / 1.89 (limits 7.2 - 22.9 m, ZoomMin 0.16 / ZoomMax 0.5 as in the exe).

## Q.1 Bugs found in the footage

1. **End-of-chapter splash** shows the music path as headline, the headline as body, no story text, START instead of
   GO ON!. Check every `fw.splashscreen` call in the chapter scripts (argument count and order) against the
   original's binding in `gangland.exe` and map them the same way (`script/original_api.cpp`,
   `modes/conquest/conquest_mode.cpp` HostSplash, `ui/hud/splash_screen.cpp`).
2. **Stun effect** (HIT_PARALYZE, `game/world/world_combat.cpp`) draws as white triangle shards (Classic) / a blue blob
   (Modern). Check its texture lookup, blend mode, size and that it is a camera-facing sprite above the head; keep it
   out of the bloom.
3. **Default camera** turned 34 deg (`render/scene/camera.h`, yaw 0.6): use the original's start yaw (looking along the
   streets); re-check the distance and which FOV is kept at wide aspects (keep the vertical FOV).
4. **Splash layout** at 16:9 / 21:9: the picture fills the screen (letterboxed, not a 4:3 box), text sized to it.

**Q.1 done (2026-12-10)** - checked against the original itself: the original was started on the developer's PC
(windowed, 1600 x 1200) and driven to the same moments (chapter 1's story splash and its first frame), next to
Reborn's automated run at the same size.

1. Splash: `fw.splashscreen` is (picture, headline, text, music) - the order of the string constants at every call
   in the 16 chapters and 12 challenges; Reborn read (picture, text, music, headline). Chapter 1 now shows
   KONKURRENZ IM NORDOSTEN! / WICHTIGE ANGELEGENHEIT! / GUTE NACHT, JIMMY ... with their story text, translated, and
   the button of the original during a level, GO ON! (gangland.exe 0x6860b4, next to the SplashScreen fonts; WEITER!
   on a German copy). The chapter was won by the autopilot at 529 s.
2. Stun: the stars (`Stun_stars.mmo`, material "Gunfire", `hit_effect_64` - a blue glow on black) were drawn opaque:
   now added like the muzzle flash. A punch's blue hit flash (`fist_01.mmo` is only that layer) is the original's;
   in the modern look it and the stars stay below the bloom (`DynamicDraw::noGlow`), so there is no blue blob.
3. Camera: the original's start view is Reborn's yaw -90 deg (along the streets, the safehouse front above the hero)
   at pitch 0.8, zoom 0.4. The zoom value is the original's *horizontal* field of view at 4:3: read as the vertical
   one, everything was 1.33 x too small (door 120 / 160 px, hero 110 / 145 px, the hero - newspaper distance
   125 / 165 px). Start 13.6 m, limits 5.4 - 17.2 m; the vertical view is kept at wide aspects. The game modes start
   with it unless a scenario or `--cam` sets a camera. Checked on chapter 1 and 3 skirmish maps.
   *Corrected in Q.0: the start zoom is 0.3 and the angle the vertical one - same start picture, limits 7.2 - 22.9 m.*
4. Splash layout: the picture's scene (rows 101 - 666 of its upper 1024 x 768, the same in all 125 pictures) fills
   the screen width on wide screens, fitted to the height when it would be cut (21:9); headline and text sit on the
   picture and grow with it; the button stays in the screen's corner. 4:3 is unchanged (matches the original).

Found on the way (for Q.2 / later):
* The original shows **the safehouse opened** (Vincenzo's room) at the start of chapter 1; Reborn keeps it closed.
* The **"GIRLS" neon sign** on the building east of the safehouse is missing in Reborn.
* **HD textures** (`UpscaleTextures.bat`): the pack loads, but makes the world ~20 % *darker* (roof 18 vs 23) and
  smoother (Real-ESRGAN x4plus removes the painted grain) - against Q.2's goal. Parked; off by default is better.
* The repository did not build (SDL2, Lua 5.0 and the engine's lowest layers had been deleted in October); restored
  from history, a build draws chapter 1 like the shipped exe pixel for pixel. MSVC 14.51 miscompiles Lua's
  `ltable.c` with optimization (built with /Od).

## Q.2 Classic: the original's colours, cleaned up

1. The original's Direct3D setup of the world pass in `gangland.exe` / `gangland.dll` (texture stage COLOROP -
   MODULATE vs MODULATE2X -, vertex lighting, ambient, material colours), mirrored in the Classic shader
   (`render/shaders/shader_sources.cpp`, `render/scene/lighting.cpp`).
2. Fog: the original's fog mode, start / end and colour instead of Reborn's exponential haze with an invented tint.
3. Daylight tables and texture sampling without an sRGB conversion in Classic.
4. Rooms as bright as the original (interiors are unlit at full texture colour there): find what darkens them.
5. Night: deep navy, crisp lamp pools (the lamp post's `drop_shadow` layer) and window light.
6. Clean-up: 4x MSAA, trilinear + 8x anisotropic filtering, alpha-to-coverage for trees, fences and railings, HD
   textures that keep the original's colours, a sun shadow map that does not swim. No bloom, AO, volumetrics or
   colour grading in Classic.

Acceptance: day scenes within +-10 % of the reference saturation, warmth and contrast, night scenes within +-15 %.

**Q.2 progress (2026-12-11)** - measured against the running original (tools/compare):

* **Light level:** the global ambient of Direct3D is only ever set to black (rendererd3d.dll 0x10008af2); the sun is
  one light with diffuse = colour x 0.5 x strength and its own ambient = colour x 0.5. The original still comes out
  **1.25 x** Reborn's plain sum: shade, facades turned from the sun, sunlit pavement and trees alike (frame without
  sun: light / texture ratios). Classic multiplies sun and ambient by 1.25. Classic's mean luminance error is now
  1.7 levels (was 8.4); at 11:45, with normal shadows, shaded pavement matches (66 / 67) and sunlit pavement is
  within 5 % (126 / 118).
* **Clock:** the original's levels always run: 1 game hour per 30 s (object 0x6aff88: steps x ms x 0.024 / 720).
  Before the first frame it simulates `[Startup] SimulationSteps` (300, at least 16) steps of 100 ms, i.e. +1 h, so
  chapter 1 (StartHour 9) opens at 10:00. Reborn now does both (`kOriginalClockSpeed`; chapters ignore a save's
  stopped clock) and the chapters reach dusk and night as in the original.
* **Sun direction:** the G.7 formula (0x5336d0) was checked constant by constant and against a time series of the
  original (10:15 - 16:15, every 1.5 h): lamp and tree shadows point the same way at the same hour. Before about
  11:00 the original's frames look different - nearly all pavement dark, a few patches lit - because its z-pass
  stencil shadow volumes (the untextured "outside shadow" / "misc dropshadow" boxes, 0x5fc850) then reach the camera
  30 m up and the test turns over: lit and shaded swap (a Reborn render with the shadow term inverted looks like it).
  Reborn does not copy that fault. **The chapter 1 reference frames are recorded at 10:00, inside that window**, so
  their shadow layout is not comparable; the next scenes should be recorded after 11:00.
* **Camera:** the game's own focus moves (double click, minimap, selection key, the first man of a chapter) aim
  1 m above the ground (0x570452 / 0x570a50 / 0x570aae), which puts the view centre ~1 m north of the man; Reborn's
  `Camera::LookAtMan` does the same. The script's `ui.lookat` keeps the ground point. The start call sets the eye at
  22 m (30 m is the constructor's value); renders at 22 and 30 m cannot be told apart, Reborn keeps 30 m.
* **Lamp blob:** the lamp post's `drop_shadow` layer (the dark blob under a lit lamp) is drawn in Classic again.
* `--no-autopilot` keeps an automated run's camera where the scene puts it (capture.py uses it); the driver answers
  the original's "did not exit properly" question after a forced stop.

**Q.2, second part (2026-12-11)** - with a new series of the original from noon into the night
(`record_daynight.ps1`: the start view at 12:00, then 18:30, 19:30, 21:00 and 23:00 - by 18:30 the hero has gone in
to Vincenzo and the original's camera looks at the opened safehouse from farther out; scenes `ch01_h*`):

* **Fog:** the original has none. rendererd3d.dll sets 39 render states and no D3DRS_FOG* among them (lighting,
  ambient, material sources, z, stencil, blend, alpha test, cull, texture factor). Classic drops Reborn's
  clear-weather haze (`Lighting::clearHaze`) and keeps only the weather's (Reborn's own, G.10); Modern keeps its haze.
* **The 1.25 is the whole world's:** rooms, lit windows and neon signs come out 1.25 x their texture too (the
  safehouse floor at noon 152 / 132 / 106 against 120 / 106 / 79, a lit window at 21:00 171 against 117), the menus
  and splash pictures do not. Classic now scales its whole world light by 1.25 (unlit surfaces and the street lamps'
  light included) and draws lit windows at full strength (Modern keeps their glow).
* **Neon signs** (`topgenerator/misc.ini` Type sign / rotatingsign) show their texture's colour by day and night,
  not lit like a wall (`StaticObject::unlit`).
* **Which rooms show:** the building pass (0x533af0) sets "interior shown" (+0x97) when the tile is not seen, or when
  the building is opened for walking (+0x96) and its business passes 0x573ac0 / its vtable +0x38. Chapter 1 opens
  with the safehouse shown open although the hero stands outside; read as "the player's own business", Reborn now
  shows the player's own opened businesses open (`GameMode::AppendShownRooms`).
* **Which buildings are cut:** the original tests a corner of the building's tiles (anchor + size - 1, 0x533f1d),
  not its centre, against the line 4 m in front of the target - from its view the far corner, so a long building
  reaching past the line stays whole. Reborn takes the footprint corner farthest along the view. Reborn's own "in
  the way" rays to the lower screen (for its free camera) now only work when the camera is turned away from the
  original's view; the rays to your men always. Together they bring back the houses beside the safehouse and the
  **GIRLS sign** (it hangs on the house east of the safehouse and went with its cut upper floors).
* **Night:** the original's night is the same daylight formula with the level's colours; with the gain, the lit
  windows and the cut rule, Classic's night scenes are within +-4 levels of luminance, -3 to +0.5 of contrast and
  -6 to +4 of p95 (score.py, 18:30 - 23:00). `--no-fog-of-war` keeps Reborn's run from blacking out the street the
  original's hero has seen (the night scenes use it).
* Classic's mean luminance error over the nine scenes is 2.4 levels, histogram distance 0.15.

**Q.2 clean-up (2026-12-11):**

* **Alpha-to-coverage:** in a multisampled picture (the window's 4x MSAA, the remaster's buffer) Classic's opaque
  passes write the cut-out alpha sharpened around the threshold (`(a - ref) / fwidth(a) + 0.5`) with
  GL_SAMPLE_ALPHA_TO_COVERAGE on: leaves, fences and railings get smooth edges instead of stairs. Without
  multisampling the old alpha test stays; Modern keeps its own (its opaque alpha carries the reflections).
* **Trilinear and 8x anisotropic filtering** in Classic too (Reborn's mipmaps from G.9; anisotropy is now found on
  OpenGL 3.3 as well). Still frames are alike - the game's textures are mostly magnified at its zooms - but the
  pavement and facades in the distance no longer shimmer while the camera moves. (A first look said "blurrier
  trees": that was the player's HD pack in the comparison, not the mipmaps.)
* **Stable shadows:** already in G.6 - the shadow box moves in 128-texel steps and the sun in 0.25 degree steps.
* `--msaa N` multisamples an automated run (normal play always asks for 4x), to check the above in captures.
* Classic's scores are unchanged by the clean-up (mean luminance error 2.4, histogram 0.15); Modern's too.

Left from Q.2:
* **Shadow shapes:** the original's are hard shapes from its shadow boxes ("outside shadow"), Reborn's shadow map
  draws the geometry, soft, trees included - at 12:00 Classic is 4.5 levels darker, contrast -14 %, highlights 19
  lower, mostly from the tree's shadow on the sunlit street. The other day scenes are within the +-10 %.
* **HD textures that keep the original's colours** (the pack is ~20 % darker and smoother, see Q.0): parked.
* Content: the men at the safehouse's front windows; how far the fog of war reaches (the original shows the street
  around the safehouse at night where Reborn's run is black).

## Q.3 Modern: nice graphics with the original's mood

Already there: linear light, clustered lights, lamp shadow cubes, volumetric light, reflections on wet streets,
FSR 1, HD textures, the film look.

1. **Colour graded to the original**: a 3D colour table (33^3) after the tone curve, fitted on the player's PC by
   matching Modern's colours of the Q.0 scenes to Classic's. Setting "Colour: Original / Neutral / Film", default
   Original.
2. No washed-out haze in clear weather (follows Q.2's fog finding).
3. Ambient occlusion (GTAO, half resolution) and contact shadows; the characters' own shadow models (`*_shadow.mmo`)
   in both looks.
4. Temporal anti-aliasing with motion vectors, plus FSR 1 sharpening or a port of FSR 2 for 4K and ultrawide.
5. Materials by texture: glass, metal, wet asphalt, wood, cloth (roughness / metal), tuned relief strength.
6. Warmer afternoons and cooler nights in the colour table, lit windows at night.
7. Characters and cars: a thin sky rim light on the men at night, reflections on car paint and glass.
8. Night and weather polish: soft lamp pools in the original's shape with a little bounce light, lit shop windows and
   neon in the bloom, rain lit by the lamps.

Acceptance: within +-15 % of Classic's palette numbers, more depth, stable edges in motion, 60 fps at 1440p and
3440x1440 on a current high-end card.

**Q.3 first part (2026-12-11)** - Modern measured with the harness against the original's frames (and Classic):

* **Before:** Modern was 4.8 levels off in luminance on average, 0.10 - 0.16 less saturated, 6 - 12 levels cooler
  (R - B) and its highlights 10 - 40 levels dimmer; rooms dark (a room ambient of 0.3, 0.17 at night, where the
  original draws its rooms at full texture colour).
* **No haze in clear weather** (item 2): Modern drops `Lighting::clearHaze` like Classic, and the light in the air
  keeps half of it only at night (the lamps' halos).
* **The original's gain:** Modern's exposure is 1.55 - the original's 1.25 in its gamma space is about 1.6 in linear
  light. **Neutral sky light** (0.56, 0.56, 0.58 instead of a blue 0.52, 0.56, 0.64: the shade was cool and grey).
  **Rooms** lit about as bright as the original draws them (room ambient 0.8 / 0.72 / 0.62, 0.9 of it at night), their
  lamps on top. The "Original" tone curve adds 10 % saturation (the soft light and the occlusion mute the colours).
* Instead of the planned 3D colour table these few fitted numbers were enough: Modern's mean luminance error is now
  **2.0 levels by day** (Classic 2.4), the histogram distance 0.13 - 0.18 by day (was 0.30 - 0.48); saturation within
  +-0.02, warmth within +-2. The colour setting stays Original / Film (a "Neutral" would differ only by the 10 %).
* **Night (Q.3b), faded in with the darkness:** the sky light a dark blue-grey (0.38, 0.45, 0.78), sky and moon at
  45 % so the lamps, the doors' light and the lit windows win, lit windows warm amber (1, 0.82, 0.6), the streets damp
  with dew (wetness 0.35). The start street at 22:00: contrast 0.114, p99 0.61, hue of the brightest 3 % 42 (warm), of
  the darker half 209 (at 01:00: 0.110 / 0.61 / 42 / 231) - the Q.3b targets (>= 0.11, 0.6 - 0.7, 25 - 45, 210 - 230)
  met or at their edge. The night scenes of the harness move away from the original on purpose (cooler, darker
  street) but stay within -3 to +1 levels of luminance.
* **Night starts at 18:00** (both looks): the original has its windows lit at 18:30 (some at 17:00), when its darkness
  has reached 1; Reborn switched windows, the cars' lights and the night music at 19:30. Classic's 18:30 scene: contrast
  -3.1 -> +0.9, histogram 0.20 -> 0.17.

* **Rain at night:** the puddles under a lamp burnt out white - Modern mirrored each lamp twice, as the GGX highlight
  of its light and again with the original look's broad shine (boosted ~8 x). Only the GGX highlight is kept.
* **Rim light (item 7):** at night the men catch a cool edge of the sky (fresnel, outdoors only, faded in with the
  darkness), so they stand out of the dark street.
* The characters' own shadow models (item 3) are not needed: the men already cast into the sun's shadow map and the
  lamps' shadow cubes with their real meshes.
* Regression: Lua self-test 167 / 0, the 13 scenarios in both looks, the 16 skirmish maps, chapter 1 by the autopilot
  (to the main mission) - all without errors.

**Q.3 second part (2026-12-11):**

* **Edges in motion (item 4):** geometry was already 4x multisampled; now the cut-outs too - Modern writes the
  alpha-to-coverage value straight into the sample mask (gl_SampleMask, dithered), since its alpha carries the
  reflections. And **specular anti-aliasing** (Kaplanyan & Hoffman): a normal that turns within a pixel (the cobbles'
  relief, ripples) widens the highlight instead of single-pixel sparkles that flicker while the camera moves. A
  temporal AA was not needed for that and is left out (no ghosting on the men); FSR 1 stays the upscaler.
* **Materials by texture (item 5):** from the texture's folder (`SurfaceMaterial`): streets (asphalt, cobblestones,
  pavement) relief x 1.5 (Q.3b.6); car paint glossy (roughness 0.3) with a little screen-space reflection on bonnet and
  roof; car and shop-window glass smooth; painted metal (lamp posts, containers, cranes, hydrants, signs ...) satin;
  wood (pallets, piers, planks, benches) matte. The buildings' textures are atlases and stay as they were.
* **Cars at night (Q.3b.7):** the beams and their pools on the street warm like the lamps instead of a grey veil.
* **Performance (acceptance):** Modern draws in 7 - 10 ms at 2560 x 1440 and 8 - 11 ms at 3440 x 1440 (95 % within
  11.3 ms; chapter 1 by day and at night, Little Italy at night, the car scenario; GPU time incl. glFinish) - well
  above 60 fps.
* Scores and regression as before (Modern 2.0 / 0.22, all runs without errors).

Not done in Q.3: GTAO (the half-size SSAO stays), a port of FSR 2, a light per headlight colour.

**Q.3 third part (2026-12-11):**

* **GTAO** (Jimenez et al. 2016) replaces the SSAO in Modern: half size, two slices per pixel turned by a 4 x 4
  noise, 6 steps a side within 1 m, horizons clamped to the half sphere around the normal, the visible part
  integrated cosine-weighted. The depth is read texel by texel and the normal from the nearer neighbour on each
  axis (filtered depths and normals across an edge drew black rims round thin things). The composite filters it 4 x 4
  along the depth (no dark halos across edges) and adds the light a bright surface bounces back (Jimenez's
  multi-bounce fit); used at 0.75 like the SSAO, so no corner goes black. Classic and the remaster keep the SSAO.
  Same cost (17.4 ms at 2560 x 1440, Little Italy at night); scores 2.2 / 0.22 (were 2.0 / 0.22).
* **Headlights:** the light a car throws on the street has the warm colour of its beams in Modern (it was white
  under warm beams).
* **FSR 2: not done.** It needs a jittered camera, motion vectors for everything that moves (the men's animated
  meshes and the cars included), a reactive mask for the additive effects and history buffers - Reborn has none of
  them, and Q.3 left a temporal AA out on purpose (ghosting on the men). FSR 1 stays the upscaler.

## Q.3b The night look for Modern (the target picture, 2026-12-10)

The target for Modern at night: a night street from *Empire of Sin* (2020) - the reference picture:
https://thumb.pccomponentes.com/w-530-530/articles/33/336741/3403-empire-of-sin-day-one-pc-mejor-precio.jpg
(link only; the picture is not stored in the repository). Same kind of view as Gangland: top-down, 1920s street.

What makes that look (seen in the picture, measured on it):

| | Reference | Reborn Modern night | Reborn Classic night | Original night |
|---|---|---|---|---|
| Contrast (luminance std) | 0.120 | 0.076 | 0.071 | 0.074 |
| Brightest 1 % (p99) | 0.67 | 0.52 | 0.30 | 0.32 |
| Hue of the darker half | 223 (cool blue) | 227 | 225 | 197 |
| Hue of the brightest 3 % | **36 (warm amber)** | 219 (blue) | 214 (blue) | 102 |
| Saturation | 0.24 | 0.41 | 0.33 | 0.37 |

(The reference is a marketing shot, so its overall brightness is no target; its contrast, warm/cool split and
highlight range are.) The darks already match; **Reborn's lights are blue instead of warm and far too weak.**

1. **Warm practical lights against cool darkness** (split toning): lamp posts, shop fronts, marquees and windows
   warm amber (~2700 K, the lamp colour (1, 0.8, 0.58) of M.2 is right, but the lights must win over the blue night
   ambient), the night ambient a dark desaturated blue-grey (hue ~220, not purple). In the colour table (Q.3.1) the
   night keeps cool shadows and pushes highlights warm; less saturation in the darks.
2. **Much stronger, wider light pools**: lamp intensity x3-x5 in Modern at night, physically based falloff with a
   longer reach, the pools overlapping along the street; door and shop-front lights as small area lights (a row of
   points along the opening) so the pavement in front of every lit shop glows.
3. **Damp streets every night**: Modern sets a base wetness of ~0.35 at night (dew) even without rain, so the cobbles
   catch long specular streaks of every lamp and window (the GGX highlights + SSR of M.4 already exist; wet roughness
   0.08 - 0.3). Vary roughness per pixel from the texture's brightness so the reflection breaks up on the cobbles
   instead of a mirror.
4. **Emissive signs and marquees**: bulbs, neon and lit signs (the BISTRO sign, marquee bulbs, lit windows) as
   emissive parts that feed a soft, wide bloom (threshold ~1.0 in linear light, low intensity), with a faint halo in
   the night haze (the volumetric light of M.4).
5. **Dynamic range and exposure**: the tone curve lets the brightest 1 % reach ~0.65 - 0.7 (lamps, reflections), the
   street between pools stays dark (~0.08 - 0.12); a slow automatic exposure with a fixed night key so the picture
   neither flattens nor goes black, clamped so the game stays readable.
6. **Grounding detail**: ambient occlusion in the gutters and at walls (Q.3.3), contact shadows, the lamp shadows of
   M.5 on people and cars, stronger derived relief on cobbles (strength x1.5 on street materials).
7. **Cars at night**: headlight cones in the haze and their pools and reflections on the wet street; tail lights
   emissive.
8. **Readability**: men keep a light of their own at night (Q.3.7; since the campaign review an even neutral fill, `kNightMenFill`, in place of the blue sky rim, which read as a glow), health bars and selection rings unaffected by the grade.

Acceptance (night scenes of the harness, Modern): contrast >= 0.11, p99 0.6 - 0.7, hue of the brightest 3 % in
25 - 45 (warm), hue of the darker half 210 - 230, the street between lamps still readable; the user compares a
night capture with the reference picture. Classic keeps the original's night (Q.2.5) - this is Modern only.

## Q.4 Motion and feel

Clips of walking, running, shooting, dying, driving and camera moves compared with the original; animation keys
interpolated at display rate; rendering interpolated between fixed simulation steps (no jitter at 144 Hz); camera
zoom / pan smooth within the original's limits.

**Q.4 done (2026-12-11):**

* **No fixed simulation step to interpolate:** Reborn simulates every drawn frame with that frame's own time (at most
  0.1 s), so a 144 Hz screen gets 144 world updates a second - nothing steps at a lower rate. Movement speeds and
  animation timing were matched to the exe in G.2.
* **Animation at display rate:** the key frames were already blended between every frame, except during a crossfade
  (walk -> run, stop, turn to shoot): both animations then jumped to their nearest key frame, which stepped through
  the fade. The crowd shader now blends all four key frames (old animation A/B, new A/B, then the fade).
* **Smooth zoom:** a wheel notch eases the zoom over ~0.2 s instead of jumping (notches add up; the original's 15
  notches and its limits unchanged; a script's or a focus move's zoom cancels it). Panning (keys, screen edge) and
  turning were already continuous.
* Regression as before, without errors. Not done: a side-by-side clip comparison with the original (its frames are
  recorded as stills; G.2's measured speeds stand).

## Q.5 Interface for today's screens

* "HUD size: Auto" follows the screen height (the original's art is fixed-pixel); dialogs scale with it.
* **Ultrawide 21:9 and 32:9**: the desktop's ultrawide size in the resolution list; a wider view (vertical FOV kept,
  never stretched); HUD in the corners; dialogs, deal cards and the shop centred; story pictures and the round minimap
  correct; fog of war, cut-away, culling and edge scrolling over the full width. Tested at 2560x1080, 3440x1440 and
  5120x1440.
* Controller support: not planned.

**Q.5 done (2026-12-11)** - checked at 2560 x 1080, 3440 x 1440 and 5120 x 1440 (menus, settings, the story splash,
chapter 1, all 13 scenarios at each size without errors):

* Most of it was already there: the HUD follows the screen height (Settings "HUD size" is on top of that; 100 % now
  shows as **Auto**), the vertical view is kept (Q.1), the menus and dialogs sit on the centred 4:3 canvas, the story
  pictures fill the width (fitted to the height at 32:9, Q.1), the desktop's own size is the first of the resolution
  list, the minimap's view shape comes from the window's corners, edge scrolling, culling and the cut-away use the
  whole window. The fog of war covers the full width - on 32:9 the sides of chapter 1's start are black because the
  men have not seen them yet, as in the original.
* Fixed: the selected car's panel sat at the 4:3 canvas' bottom right (towards the middle on wide screens) - now in the
  screen's corner; the shootout's "SPACE: skip" and the hire price next to the mouse keep to the screen's edge; the
  mission end screen's picture fills wide screens like the splash (`DrawSplashPicture`).

## Q.6 Sound

Car engines, doors, explosions' own sounds, the remaining speech situations, 3D positional mixing with distance and
occlusion by buildings.

**Q.6 done (2026-12-11):**

* **Already there:** the engines per vehicle class (0x4dfc40: towncar, hummer, viper, chrysler, truck, police, the
  rest the mini), crashes, burning and exploding cars, bombs, grenades, the bazooka, ricochets, the weapons' own
  [Sound] files, death cries, the scripts' `sound.playuisound`. The original's other samples are not played by it
  either (car_horn, lock_pick, bell; alarm.wav only sounds when a mission script fails).
* **Menu buttons:** the original's image buttons play `ui/highlight.wav` when the mouse moves onto them (0x4407c0) and
  `ui/click.wav` when clicked (0x4408b0); Reborn's menus were silent. `Ui::Pressable` does both for the buttons, list
  rows, selectors and the screens' own buttons (main menu, skirmish, profiles, deals, shop, the story's START).
* **Doors** play as the door kind (0, 0x578b28), not as an attack.
* **Speech:** the calls of the exe's Say wrapper 0x4b00e0 were listed (40 places). New in Reborn: 32 a man takes a
  move order (20 %, one voice per group), 33 an attack order, 34 a bought weapon, 95 out of breath (0x4acdad), 94
  thrown out of a burning car (0x4dbc1a), 25 a store manager shot at by your men (0x494be6), 89 / 90 the boss: low on
  cash / no bullets left. Still open: 11 / 12 / 77 (the boss's call to arms, fire at will, hold back), 21,
  37 / 38, 40, 41-44 (spotting a mole, ninja, bomber, thief), 57, 60 and the family talk (9 / 10, 15, 17-19, 35 /
  36, 87 / 88) - their triggers need more of the exe read.
* **Occlusion (Reborn's own; FMOD 3 had no geometry here):** World keeps the building on each 5 m tile; a sound with
  other buildings between it and the listener (the camera's ground point) is up to half as loud and low-passed (two
  one-pole stages near 800 Hz), full at 4 m of building. A sound in the building the camera looks at is not muffled.
  The minute's sound log counts them ("behind buildings": about one in six in chapter 1's town).
* Regression as before, without errors.

**Q.6 second part, the remaining speech (2026-12-11):**

* **Scripts:** `charactercmd.talk` / `character.talk(family, character, event[, listener])` (0x583890 / 0x583990
  -> 0x5838a0) pass the speech event as the third argument - Reborn always played the greeting. All events the
  scripts ask for (favours, contracts, the family's lines) now play, logged as "says speech event N".
* **From the exe:** 11 a man of yours comes through the door of your safehouse (0x5788e0, the door's message; new
  `GameMode::DoorOpened`); 12 / 77 `family.setautoattack` on / off is message 0x2B (0x56eab0 -> 0x4f4a80), the
  boss orders to fire at will / to hold back; 15 grown children near their father (10 m); 16-19 the Chief of
  Police (impatient, greets, refused or ignored, paid); 37 / 38 a man for hire offers himself / is hired; 57
  the priest begins the blessing and 59 now when you are married (Reborn had 59 at the start; 0x4966be /
  0x4967ef); 60 the wife goes home for a child; 87 a beauty does not listen without a safehouse (0x4baaa5 asks
  for the family's safehouse, 0x4f6520 - now also in Reborn); 88 the fiancee asked for a child before the
  wedding. 41-44 (a hidden man found) were already there.
* **Reborn's moments** (the exe raises them where Reborn has no such state, or through tables not read yet): 21 /
  29 a store manager greets your men (a stranger's / your own), 47 / 93 a thief steals / got something, 48 an
  infiltrator hides, 51 / 52 a bomber plants a bomb / it brought the building down, 53 a businessman sits down in
  the office, 54 a bazooka shot, 55 a hurt civilian when cops come, 62 / 63 a beauty engaged / turned down, 64 a
  bomber in a burning car, 91 / 92 a bouncer picks out your capo / a grown-up leader.
* **A dialog of two:** your man's demand (13 pay up / 14 half the business) and the store manager's answer after
  it (`World::SayAfter` waits until the first line is over).
* **Still not raised:** none since Q.7 (below). The F5 hold-fire toggle is in since Q.8 (below).

### Q.7 The newspaper boys (done)

* **Who:** `World::UpdateNewspaperBoys` (gangland.exe 0x5bdd90) puts a NEWSPAPERBOY (type 0x33) on every point of
  the map's helper layer `NewspaperboyPositions` when the map starts between 8 and 20 o'clock: 5-44 on the story
  maps, none on the challenges. Reborn spawns them before the traffic (its reseed keeps the fights' dice as they
  were); `[Units] NewsBoys = 0` leaves them out.
* **What:** a priority list of news, each item 10 s (`AddNews` 0x4946d0): 71 the sixth cop killed brings the FBI
  (0x57d004, per station in the original, all stations together in Reborn), 72 the chief of police murdered, 73 a
  boss killed (priority 10), 74 a civilian killed by a gang, 75 a business extorted, 76 a business blown up. A boy
  shouts now and then (0x4942e4: a chance of 0.004 a think, a think every world tick of 64 ms) the most urgent item that has not expired. The item
  stays in the list, so every boy who shouts in its 10 s shouts it (corrected in the campaign review, 2026-12-13:
  Reborn first gave each item to one boy only, usually one far from the camera, so the news was hardly ever heard).
* **Filler** (0x494490): after 30 s with nothing new a boy shouts the wanted level of the family that owns the
  business nearest to him: < 50 his complaint about his arm (101), < 100 / < 600 / more 80 / 81 / 82.

### Q.7 Favours and the boss's errands (done)

* **Favours** (the Prospect's FavorCycle, 0x4985e0; family message 0x2C answers it): a prospect on a family's block
  walks to its safehouse (state 1), asks the boss for a favour there (40, 30 s for an answer), and once it is taken
  (160 s) one or two men are marked (0x4987a5: (rand & 1) + 1, the nearest); with them dead he owes you and joins.
  Reborn: every minute from 90 s a 35 % chance that a man for hire in one of your businesses - else a man on the
  street within 40 m of one, who becomes a GUNMAN - walks to your safehouse; a dialog (ACCEPT / NOT NOW) asks; the
  targets are the rival men nearest your safehouse, blue on the minimap; done, he says 86 and joins for nothing.
  Automated tests leave favours out unless `[Test] Favor = seconds` (and `AcceptFavor = 1`) asks for one.
* **Errands** (0x4a5ff0 / 0x4a5f70, picked by MissionManager::AcceptedMission 0x580670): with a job on offer that
  you have not taken, sending one of your men to another makes him say 9 (he should see the boss) and the
  other answer 35 (the boss wants him); with the job taken 10 / 36. Your capo answers the boss's offer with
  65 (yes) or, on LATER, 66.
* **Fixed on the way:** the mattresses line (11) looked for your safehouse in a list only a saved game fills; it
  now asks the economy, like the favours.

## Q.8 Hold fire (done)

* The original's function bar place 4 (0x428b20, command 0x1E, Character+0x191): a man on hold fire picks no fight by
  himself (the idle searches 0x4cc3d0 / 0x4d0b30) and does not shoot back when hit (0x4bfd87); he shoots whom he
  is sent at. The button shows what the selected men do (attack / hold_fire / attack_hold for a mix) with the
  original's help lines; a click or **F5** (as in the original) sets all to hold fire, or all back. Saved with the man; `charactercmd.toggleautoattack(family, character)` for the
  scripts.
* German texts added for Q.7's favour dialog and messages, which had none.
* Keys as in the original (2026-12-11): **F5** hold fire, **H** the camera to your safehouse (pressed again: the next
  one). Reborn's quick save moved from F5 to **F6**; F9 still loads it.

## Q.9 The safehouse's function bar (done)

The original's bar for a selected building of your family (0x428b20) - Reborn shows it as a row of the four icons
in the building's panel when it is one of your safehouses; the help lines are the original's, without their keys.
* **Lock / unlock door** (lock_door): the business's door state 2 (0x579480; 0 open, 1 closed, 3 broken open by
  0x5794b0). Locked, nobody but the family's own men and the police walks in - a path through the door ends in front
  of it; the AI does not storm a locked safehouse and it cannot be taken; the chief's raid breaks the door open, a
  bomb takes the lock with the building. Saved with the business.
* **Go to the mattresses / stand down** (matresses): every safehouse of the family locked (the boss calls it, 11) /
  all open again; the button says "Stand down" while all are locked (0x429bd3).
* **Put out contract** (contract / contract_disabled): family message 0x31 (0x4f5b03): $20,000 (the AI's own
  contracts 0x56ef4e cost the same), then a click on a man of another family (not one who has a contract already).
  Whoever's family kills him gets the bounty (0x4f6a50, "Bounty paid: $%d!" for yours); the AI families go after
  contracts with their top person priority; the men are marked on the minimap. The next contract after a minute
  (the button's [mm:ss]).
* **Toggle auto-attack** (attack / hold_fire): the family's own (family.setautoattack, the boss's 12 / 77).
* Tests: `[Test] Mattresses = seconds`, `[Test] Contract = seconds`.

## Q.10 Controls like the original (done)

The original's key table (its defaults at 0x44e000, DirectInput scan codes; the KEY CONFIG screen of the options
lets the player change them, saved per profile as `Key_%c`). Groups: general (always), character (men selected),
vehicle (a car of yours selected), fixed. "Reborn today" is the state on 2026-12-11.

| Original key | Action (original name) | Reborn today |
| --- | --- | --- |
| F1 / F2 / F3 / F4 / F5 | medikit, reload, crouch, secondary attack, hold fire (function bar) | yes (F5 since today; quick save moved to F6) |
| E | Use MedKit (Character_MedKit) | yes (Q.10 first part) |
| R | Reload (Character_Reload) | yes |
| C | Crouch / Stand | yes |
| F | Toggle Secondary Attack | yes (leaving the car: X, or F1 with the car selected) |
| Q | Show Stamina (held: the men's stamina bars) | yes |
| W A S D (men selected) | Turn selected men forward / left / back / right | yes, as a setting: "W A S D with men selected: Scroll / Turn them" (default scroll) |
| W A S D (car selected) | Drive the car yourself: accelerate, brake / reverse, steer | yes, as a setting (below) |
| E (car selected) | Toggle Rotation (Vehicle_ToggleFree) | yes: the view turns with the car you drive, or stays |
| H | Camera to the main safehouse | yes (since today; pressed again: the next safehouse) |
| M | Camera to the last action (the last event / message) | yes: the latest minimap alert |
| V / B | Turn the camera 90 degrees clockwise / counter-clockwise | yes, eased (the clock test keys are Ctrl + T / N / B now) |
| T | Telephone (the boss's phone view) | yes |
| G | Toggle Boss Detail View (Mario's detail view) | yes: the boss's XP PROGRESS window (health and skill levels) |
| X | Toggle Bullet Type: normal / dum-dum / explosive bullets | yes (Q.10 second part, below) |
| Z | Force Select | **left out**: in gangland.exe only the default key table names it (slot +0x258), no code reads it - what it did is unknown |
| P | Pause | yes: the world stands still, the camera moves, "PAUSED" blinks |
| 0 - 9 / Ctrl + 0 - 9 | Select / define selection group (Team0-9) | yes (twice: the camera goes there; not saved yet) |
| Space (held) | Move Camera (drag the world) | yes; a tap without moving the mouse centres on the selection (Reborn) |
| Left Alt (held) | Rotate Camera (with the mouse) | yes; right / middle mouse drag turns too |
| Left Ctrl | Force Attack | yes: Ctrl + right click (Alt + right click too; Ctrl + right click no longer runs - double click) |
| Left Shift | Toggle Select (add / remove a man) | yes (Shift + click) |
| - | Delay Commands, Master Volume up / down, Show / Hide Console, Show Game Statistics, Cycle keyboard layout | **missing** (unbound by default in the original too, apart from the console) |

Options screen: the original's KEY CONFIG (four groups, a prompt for the key, DEFAULT KEYS) and the mouse
settings (Invert X / Y, Invert Drag, Invert Rotation, Sensitivity, Rotation Speed, Drag Speed, Border Scroll Speed).
Reborn: done, see "Keys and mouse" below.

Plan:
1. A key table like the original's (actions, groups, defaults above), stored per profile; Reborn's own keys (F6 / F9
   quick save and load, F11, F12, the test keys) are added to it as a "Reborn" group, the test keys only in
   development builds.
2. The missing actions: medikit / reload / secondary on E / R / F, stamina bars on Q, turning the men with WASD,
   selection groups, the camera keys (M, V / B, Space drag, Alt rotate), Force Attack on Ctrl, Force Select, P pause,
   T telephone.
3. Bigger pieces of their own: **special bullets** (X; dum-dum and explosive bullets from the family stocks, the
   original's damage rules to be read from gangland.exe), **driving a car yourself** (WASD), the **boss detail view**
   (G).
4. The KEY CONFIG and mouse settings screens.
5. Scrolling: the original scrolls with the arrow keys and the screen edge only; WASD stays a Reborn option
   (Settings: "WASD scrolls the camera" off = the original's keys).

### Q.10 Keys and mouse (done)

Settings > **KEYS AND MOUSE** (app_settings_screen.cpp DrawControls), the keys in core/keys.h:
- Every action of the table above is rebindable: a click on the row, then the new key ("Press a key - Esc keeps it");
  keys that clash (the same key twice in a group, or in a group and the general keys) are red; DEFAULT KEYS. Kept in
  settings.ini [Keys] by SDL key name (one set for all profiles - the original kept them per profile). Fixed: the
  arrows (always scroll), 0 - 9, F1 - F4 (the function bar), F6 / F9, Esc, F11, F12.
- Reborn's scroll keys W A S D are actions of their own; with "W A S D with men selected: Turn them" the scroll keys
  turn the selected men that stand (relative to the view) and the arrows scroll.
- The mouse: border scroll speed (0 = off; 50 % = the scroll keys' speed), drag speed (Space), turn speed (Alt and
  the right drag), invert drag, invert turning. Left out: the original's invert X / Y and sensitivity (the system's
  own mouse settings do that).
- Car driving (click / W A S D) moved here from Settings > Interface.

### Q.10 Special bullets (done)

From gangland.exe: the family's bullet type is Family+0x148 (0 normal, 1 dum-dum, 2 explosive; family command 0x28,
Lua family.getcurrentammopool 0x584f50 / setammopool / getammopoolvalue). Every gun of the bullet pools (AmmoPool < 3
with an AmmoUsage, 0x4ab1c4) fires from that stock, and the shot's damage is x (1 + 0.5 x pool) (0x4ab31c: x 1, x 1.5,
x 2). X (0x57090d) goes to the next of the three stocks that is not empty. The AI families keep normal bullets.
Reborn: a click on a bullet row of the stock column picks it too; the men change magazines at once (Reborn loads a
magazine at a time, the original takes each shot from the stock); used up, the family goes back to normal bullets
with a message (the original leaves the men without ammunition). Saved with the family and the man.

### Q.10 Driving yourself (done)

The original drives a selected car with W A S D (its vehicle key group); players found it clumsy, so Reborn keeps the
right click as the default and offers both: Settings > Keys and mouse > **Car driving: Click / W A S D keys**
(settings.ini [Controls] CarDriving = click | keys). With the keys, the one selected car of yours with a driver
(no men selected) goes by W / S (gas; brake, then reverse) and A / D (steering), the arrows too; the camera keeps it
in the middle and E turns the view with it. The car uses its [Engine] values; the front (or rear) bumper must stay
on ground people can walk - walls, trees and other cars stop it, and the crash costs health by the speed lost
(the existing crash rules). People step aside; nobody is run over (a man right in front stops the car). A pressed
key takes over from a clicked destination; a right click drives on as before.
Test: `[Test] KeyDrive = throttle,steer,seconds; ...` after `Board = 1`.

## Q.11 Differences found frame by frame (done)

Chapter 1, the original against Reborn at the same moments (tools/compare, 2026-12-11):
1. **Men behind the safehouse's front windows.** The original shows men sitting behind the ground-floor windows
   (a table row hidden below the wall's top); Reborn's windows show the empty room. Whose men they are (Vincenzo's
   gang, men for hire, customers) is still open - next step: read the original's placement. *Done:* they are the
   four HENCHMEN the map setup sends with charactercmd.fortify to the safehouse front (setupStaticDefendUnits);
   the front's cost map marks one defend spot (bit 12, 0x1000) behind each window. Reborn's fortify put them on
   random spots in the room - now on those cells, at the glass, facing out (placed there during the map setup).
   Found with it: charactercmd.setdirection(family, character, dir) - Reborn read the family's number as the
   character and turned a civilian instead of the boss's men.
2. **The open room at night.** The original keeps the room you look into lit and its men clear at night;
   Reborn darkens it with the hour. *Done:* the room itself is drawn unlit in both (its full texture colour at any
   hour); what went dark were the men in it, lit by the night sky like the street. A man standing on a building
   tile now takes the room's even light in Classic, faded in with the darkness (Modern lights him with the rooms'
   lamps).
3. **Long building shadows at noon.** The original's safehouse throws a big hard shadow over the street at 12:00;
   Reborn's Classic has almost none there. *Checked, not copied:* the original's 10:00 frame shows the same picture -
   nearly everything dark, one lit wedge whose edge runs the same way - which is its z-pass stencil fault (the
   shadow volumes reach the camera, lit and shaded swap; see render/scene/lighting.cpp), not a building's shadow. At
   12:00 the sun travels towards -Z at about 52 degrees, and the safehouse's shadow falls away from the street.
4. **Health bar over the head** grows with the zoom in the original, stays small in Reborn. *Done:* the man's size
   (36 x 6 pixels of 640 at 7.2 m, 11 x 1 at 22.9 m - width 415 / camera distance on the canvas), pure green in a
   black frame.
5. **Selection ring**: one solid red ring in the original, dotted pieces in Reborn. *Done:* team_color.mmo (solid);
   0x4b74d3 picks the dashed team_color_s / team_color_s2 only for two states of the man (+0x190, +0x1A8, open).
6. **A red marker on the street** at the far zoom in Reborn that the original does not show. *Done:* the map
   editor's Red_cross.mmo (ground_general.ini [200], the border of a chapter's area) is no longer drawn; the walk
   grid still reads it.
7. **The info line**: the original shows the boss's call (0x694db0) at the
   start, Reborn "Fuehren Sie Vincenzos Befehle aus!". *Done:* the boss calls 1 s after the start (Reborn's guess
   was 4 s; the original waits at 2 s already).
8. **Splash screen**: the text wraps a little wider; a stray mouse cursor at the top left in Reborn's captures.
   *Done:* measured at 1600 x 1200 - text from x 170, letters 21.65 pixels (3 % wider), lines 21.5 pixels apart,
   a black outline round every letter, wrapped at 1245 pixels: the chapter 1 splash now breaks its lines at the
   same words; automated captures show no cursor unless --mouse places one.
9. **Window shopping**: civilians next to a shop window lean in and look (IDLE_WINDOW, civilian_male / female,
   chosen by the civilian's idle 0x490560 when a building is beside him); Reborn's civilians never do. *Done:* a
   standing civilian with a building tile 2 m to -x / +x / -z / +z (the original's order) turns to it and plays
   idle_window (0x490560 also checks a building flag, +0x96, not traced). Found on the way: a man whose path a car
   parked across walked on the spot for ever - after a second without getting anywhere he now finds a new way.

## Order

Q.10 controls and Q.11 come first now (the player's own wish: every feature of the original, then extended).
Q.0 harness → Q.1 bugs → Q.2 Classic → Q.3 Modern → Q.5 interface (with ultrawide) → Q.4 motion → Q.6 sound.
Milestone 15 (the setup program) goes on in parallel.
