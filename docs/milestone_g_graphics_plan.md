# Milestone G - graphics and animations (milestones 13 + 14)

Started 2026-11-09, after 9D. Packages in order; each is delivered and tested on its own.

| # | What | Status |
|---|---|---|
| G.1 | The original's lights: lamp posts lit at night (their heads, their pool of light, the light on the street and the people), headlights, muzzle flashes, fires | done 2026-11-09 |
| G.2 | Running animations and foot sliding: walk and run played at the speed the feet move in the animation (measured from the .vta), startframe, slowing while turning | done 2026-11-09 |
| G.3 | People drawn in batches (instancing): one draw call per character type, skin and material for all men who share them | done 2026-11-10 |
| G.4 | Buildings opening under the mouse cursor: the building pointed at is cut open (inside shown when explored, else cut to its ground floor) | done 2026-11-11 |
| G.5 | The weapon shop's 3D weapon models (the `_ui.mmo` models of data/text/weaponproperties [Display] Object) | done 2026-11-11 |
| G.6 | Renderer: OpenGL 4.6 (4.5 accepted, 3.3 kept for the original look), shaders in files, a program cache, the city shadow map kept between frames, and the remastered look (4x MSAA, 8x anisotropic textures, soft shadows, ambient occlusion, bloom) | done 2026-11-11 |
| G.7 | The original's light (half ambient, half sun / moon with its strength table and path, a daylight table per game day), the lamp drop_shadow fix, one setting per remaster effect | done 2026-11-11 |
| G.8 | 4K: the world drawn smaller and upscaled with AMD FSR 1 (EASU + RCAS), the UI after it at full size; setting "Render scale (FSR)" | done 2026-11-11 |
| G.9 | Particles (the original's smoke system: car exhaust, gun smoke, explosion smoke and sparks; burning ruins) and texture quality (mipmaps in the remastered look) | done 2026-11-11 |
| G.10 | Weather (the user's wish, 2026-11-11; Reborn - the original has none): morning fog, rain (falling streaks, wet streets that mirror the lights, puddles, splashes, darker sky, rain sound), its own option; snow later as a separate package (footprints and tyre tracks in the snow are the hard part) | done 2026-11-12 |
| G.11 | Snow (the user's wish; Reborn - the original has none): the setting "Weather: Winter" - the showers fall as snow, white streets and roofs under the open sky, falling flakes, footprints and tyre tracks that new snow fills in | done 2026-11-17 |

## G.1 The original's lights (2026-11-09, done)

* **Shadows** - the research showed Reborn's shadows already match: the original's stencil shadow volumes (each
  character's `*_shadow.mmo` with its shadow `.vta` per animation, character.ini `shadowfile`, 0x4b1660; pass
  0x5fc850 / 0x5fc400) are cast only by the sun - and by the moon at night (NightShadows = 1) - because that is the
  only light added with "casts shadows" (0x5336d0 -> AddLight 0x5fb6c0). Where a volume falls, the receivers are
  drawn again without that light (0x5fbfe0), i.e. ambient only: the same as Reborn's sun shadow map. Lamps never
  cast shadows. No shadow volumes needed.
* **The lights** (AddLight 0x5fb6c0: position, directional, colour, ambient, attenuation constant / linear /
  quadratic - Direct3D's 1 / (c + l d + q d^2), range where it is 1/25; each object gets the 8 lights reaching it
  most, 0x5fbfe0):
  * lamp posts (tile object Type = lightpost, 0x524af0): white, 3.8 m above the foot, 1 / (0.1 + 0.15 d^2) (about
    13 m) - while lit and LightPostLighting = 1;
  * headlights (0x4ddf20): white at the vehicle ini's [Visual] LightPosX/Y/Z, 1 / (0.5 + 0.3 d^2) (9 m);
  * muzzle flashes (ShotsLighting, 0x4b3cc0) and a car's gun: white, 1 / (0.5 + 0.5 d^2) (7 m), for the flash;
  * explosion fires (0x4e6ff0): 1 / (0.5 + 0.5 d^2); a burning building (0x4ea4f0): 1 / (0.1 + 0.004 d^2) (79 m),
    fading.
* **When lamps are lit** - the darkness (0x5336d0, TileEngine+0x60): 1.5, 1, 0.5, 0, 0, 0, 0, 0, 0, 1, 2, 2 at 0:00,
  2:00 ... 22:00, linear between. A lamp is lit when its offset ((tile x * -0x5efef3 + tile y * -0x4a9eff) & 0xffffff
  / 2^24 * 0.05) plus the darkness passes 0.4: they go on one after another around 18:45 and off around 4:30.
* **The lamp model's layers** (0x5248c0): "post" always; "light" (the lit head) and "drop_shadow" (the pool of light
  on the pavement, additive) while lit; "no_light" (the dark head) otherwise. Reborn drew all of them always.
* **Reborn** - Renderer::lights (the game adds headlights, flashes and fires each frame) plus the lit lamps of the
  scene; the lit shader adds them per pixel (the original per vertex). The 32 lights reaching the view, nearest to
  the camera's point first. Interiors stay unlit as in the original.

## G.2 Running animations and foot sliding (2026-11-09, done)

* **The original** plays every state at its character.ini `fps` from the moment it started, whatever the speed
  (0x4b6830 keeps the time since the state began, 0x4b0770 turns it into the pose: (ms x 0.001 + startframe / fps) x
  fps / frames). A man moves at his type's WalkSpeed / RunSpeed (text/characterproperties, cm/s; 0x4c3b70: speed x
  factor x 0.00001 per ms). The two are not matched: the run cycles' feet move at 2.2-5.9 m/s, the RunSpeeds are
  4-6 m/s, so most men skate when they run (the hero: feet 3.6 m/s, RunSpeed 5.1 m/s). Walks are close (1.2-2.0 m/s
  against 1.1-2.4 m/s).
* **startframe** (0x4b0a60, state +0x70): the time offset every playback adds; walk and run start at frame 3-8
  (a step under way). Reborn read it but did not use it.
* **Turning** (0x4c4660): the movement factor is `1 - |angle still to turn| x 0.382` (0x671d38, 1.2 / pi), 0 from 150
  degrees: a man stops and turns on the spot at a sharp corner. Reborn moved at full speed while turning (sliding
  sideways).
* **Reborn**: at load each walk / run .vta is measured: the soles are the vertices that come within 1.5 cm of the
  clip's lowest point; between key frames where a foot is on the ground (within 2.5 cm) it slides back (+Z) as fast as
  the body moves. That speed x fps is CharacterAnimation::groundSpeed (0 when fewer than 3 steps are found or outside
  0.3-8 m/s; then the type's speed is used as before). Walk and run play at movement speed / groundSpeed (0.5-2.5 x),
  so the feet stay where they step; they start at startframe / fps; the turn factor slows him as in the original.
  The measured speeds are in the log ("Character HERO: ... feet walk 1.59 m/s (moves 1.65), run 3.60 m/s (moves 5.10)").
* Checks: full regression passes; chapter 1 is won after 693 s (740 before - the men turn before they run on); in
  chapter 5 the AI families' fight came out differently (family 3's boss was killed by family 1).

## G.3 People drawn in batches (2026-11-10, done)

* **Before**: every man cost one draw call per material (3-4) in the shadow pass and again in the main pass, plus
  four vertex-attribute changes to point at his two key frames.
* **Now** (OpenGL 3.3, no new requirement): all key frames of all animations of a character type sit in one buffer
  (MorphMesh::frameBuffer; MorphAnimation::firstFrame), also seen as a texture buffer of floats. The men in view are
  sorted by type and skin; each group is one glDrawElementsInstanced per material. Per man the instance data gives
  position, yaw, key frame A and B, lerp, glow and colour; the vertex shader (kCrowdVertex / kCrowdShadowVertex)
  fetches his two frames by gl_VertexID. The poses are chosen exactly as before (crossfades included), the
  fragment shader is kLitFragment with colour and glow per man.
* **Fallback**: a type whose frames exceed the driver's texture buffer size, or a driver that cannot build the
  shaders, is drawn one man at a time as before. The HUD portraits stay single draws.
* **Result**: the picture is the same (crowd scenario: 4 pixels of 921600 differ). People's draw calls: 85 -> 46 for
  29 men in the crowd scenario, 27 in chapter 1 at its end. The log line "frame times" now gives the people's calls.
* **Finding for G.6**: the people were not the big cost. The shadow map redraws the city's static objects every
  frame: 1100-1900 of 1500-2500 draw calls. Keeping that shadow map between frames (redrawn when the camera moves
  far or the sun turns) is the next large saving.

## G.4 Buildings opening under the cursor (2026-11-11, done)

* **The original** (0x533af0, the per-frame building pass, called by the map draw 0x531b30 with the camera's eye and
  target): +0x94 cut away (the line 4 m in front of the target, as Reborn had), +0x97 interior shown, +0x96 the
  building is opened for walking (0x535100). The interior is shown when the tile is not seen by the player's family
  or when the building is opened and its tiles are seen (0x573ac0 / 0x574400). **There is no mouse rule** in it: the
  cursor does not open buildings in the exe. The user's bugs list asks for it, so Reborn adds it as an option.
* **Reborn**: the view ray under the cursor is tested against every building's box (its tiles, from the ground to
  its highest point - model, upper floors and roof, Renderer::BuildingTops). The nearest building it passes through,
  once pointed at for 0.25 s (no flicker when sweeping the mouse over the city), is cut like a building in the way:
  Open (inside shown) when your men have been in it this session, else cut down to its ground floor with its lid.
  The test uses the full height, so it stays cut while the cursor is over the street seen through it. Both halves of
  a business share the state as before.
* Settings: "Open building under cursor" (settings.ini [Graphics] CursorOpens, on by default; German "Gebaeude unter
  dem Mauszeiger oeffnen"). Tests: `--mouse x,y` rests the cursor at a window pixel; the cursor starts outside the
  window (-1) so nothing opens before the mouse moves.

## G.5 The weapon shop's 3D weapons (2026-11-11, done)

* **The original** (weapon loader 0x4d0040): `[Display] Object` (e.g. `weapons/tommygun_ui.mmo`, under
  data/models/general/items/) is loaded beside the hand model `[Properties] Object`; its layer "weapon" becomes the
  shop's render object. The shop window (0x4078d0, cards at window +0x30..+0x38, each card's weapon at +0x4c,
  selected weapon at window +0x64, 0x4085c0) shows it per card. How the original moves the model in its card was not
  found (the drawing sits in the GUI library); Reborn's motion below is its own.
* **Reborn**: WeaponDef::displayModel; the renderer draws "model views" like the HUD portraits - each model alone in
  a 256 x 256 picture, framed by its bounds (whole in any turn), lit from above front, transparent background
  (Renderer::modelViews, ModelViewTexture). The cards show the model between the name and the price: the three
  weapons of the page swing gently, the selected one turns all the way round. A weapon without a display model shows
  its hand model; none at all: the name as before.

## G.6 Renderer and the remastered look (2026-11-11, done)

The user chose "Remaster" (the original's colours and mood, cleaner) and OpenGL 4.6 for it.

* **Context**: Reborn asks for OpenGL 4.6, then 4.5, then 3.3 (app.cpp). The log says which ("OpenGL ... (4.5)").
  4.x-only functions are loaded when present (gl_api.h REBORN_GL_OPTIONAL) so 3.3 drivers still start.
* **The city's shadow map kept between frames**: the static casters go into their own 4096^2 map, redrawn only when
  its box moves (it follows the camera in steps of 128 shadow texels, its size in 10 m steps), the sun turns more than
  0.25 degrees, a building is opened / cut / closed or ruined, the night switches or the lamps switch. Each frame that
  map is copied (glBlitFramebuffer) and cars, people and weapons are drawn on top. Chapter 1's last frame: 1482 -> 405
  draw calls (shadow pass 1108 -> 31); the crowd test 2482 -> under 600. The stepping also stops shadow edges crawling
  while the camera pans. Both looks use it. The log gives "city shadow map drawn N times".
* **Remastered look** (settings "Look": Remaster / Original, settings.ini [Graphics] Look; `--look` for one run;
  needs OpenGL 4.5 - older cards show Original only), render/post/post_process.h:
  * the world into a 16-bit float buffer with 4x multisampling (smooth edges), resolved;
  * ambient occlusion at half size from the depth (12 samples, 0.7 m, strength 0.75, softened 3 x 3): corners,
    the foot of walls, kerbs, under cars;
  * bloom at a quarter size: what is brighter than 0.8 (soft start), blurred twice, added at 0.5: lamp heads, lit
    windows, muzzle flashes, fires;
  * soft shadow edges (16 rotated taps on a 2.5 texel disc instead of 3 x 3);
  * 8x anisotropic texture filtering (streets and roofs stay sharp at an angle).
  No tone curve and no colour grade: the original's colours stay. The HUD portraits and the shop models are drawn
  without it. Original look: exactly the old renderer.
* **Shaders in files**: `--dump-shaders` writes every built-in program to `shaders/<name>.vert / .frag` next to the
  exe; a file there that differs from the built-in source replaces it (one that does not build falls back, logged).
* **Program cache**: with OpenGL 4.1+ linked programs are stored in `cache/shaders/<name>_<hash>.bin` and loaded from
  there next start (hash of the sources and the driver); the log says "programs N cached / M compiled".

## G.7 The original's light (2026-11-11, done)

* **Light balance** (gangland.exe 0x5336d0, every frame): the level's colour of the hour (DaylightValues file, 2-hour
  keys, interpolated) goes half into the ambient light and half into the sun's (the moon's by night) light, the
  latter x a strength 1, 1, 0.5, 0, 1, 1, 1, 1, 1, 0, 0.5, 1 at 0:00, 2:00 ... 22:00: 0 at 6:00 and 18:00 where sun
  and moon hand over, full by day and by night. Reborn had its own mix (38 % ambient + 95 % sun, a 35 % moon): days
  had a third more contrast, nights were darker than the original's. Now exactly the original's numbers.
* **Sun and moon path**: the light travels along (-sin a, -|cos(hour x pi / 12)| - 0.3, cos a) with
  a = (fmod(hour / 2 + 9, 6) + 3) x pi / 6 (0x6701d8 = 12, 0x66f358 = 6, 0x66ea08 = 3, 0x66e4e8 = 0.3): from 6:00 to
  18:00 the sun sweeps from -X over -Z to +X, the moon takes the same way through the night. Shadows now fall the
  original's way at every hour.
* **A daylight table per game day**: the files hold several tables (con01.ini [Daylight1..4]); the original takes table
  (day % count) with day = StartHour / 24 + seconds / 720 (0x4efd10). Reborn only ever used [Daylight1]; GameClock::day
  counts the days now.
* **Lamp "drop_shadow"**: G.1 drew it as an additive pool of light. Its material is the dark blob texture
  fire_hydrat_shadow_16.tga: a projected contact shadow, which Reborn replaces with real shadows (like "outside
  shadow"), so it is not drawn. The light around a lamp is its point light (13 m), as in G.1.
* **Settings**: the remaster's effects one by one - "Smooth edges" (4x multisampling), "Shading in corners" (ambient
  occlusion), "Glow" (bloom) - settings.ini SmoothEdges / Occlusion / Glow. The settings screen has two columns now
  (display, interface, audio | graphics).

## G.8 4K with FSR 1 (2026-11-11, done)

* **Render scale** (settings "Render scale (FSR)", settings.ini [Graphics] RenderScale = auto | 100 | 77 | 67 | 59 | 50;
  `--render-scale` for one run): the world is drawn at that share of the window and AMD FidelityFX Super Resolution 1
  brings it up: EASU (edge-adaptive Lanczos-2 upscale, 12 taps by textureGather) to the window's size, then RCAS
  (contrast-adaptive sharpening, 0.5 stops) onto the window; the HUD, menus and texts are drawn after it at the full
  size. Auto: 67 % above 2560 x 1440 (4K draws 2573 x 1447 = 44 % of the pixels), 100 % up to 1440p.
* Part of the remastered look (needs OpenGL 4.0 textureGather; the remaster needs 4.5 anyway). The ambient occlusion
  and bloom run at the smaller size too.
* Textures get a mip bias of log2(scale) while upscaling (AMD's advice), so they are sampled as sharp as at the full
  size; without it the walls turned crunchy at 50 %.
* Port of the 32-bit paths of ffx_fsr1.h (FsrEasuF, FsrRcasF; constants as FsrEasuCon / FsrRcasCon) to GLSL in
  render/shaders/shader_sources.cpp. MIT licence: docs/third_party_fsr1.txt.
* Checked at 2560 x 1440: 67 % (1715 x 965) is hard to tell from native. At 1280 x 720, 50 % (640 x 360) is soft and
  outlined - the scale is meant for 4K.

## G.11 Snow (2026-11-17, done; the user's wish)

Reborn's own like G.10 (the original has no weather). Setting "Weather" now has three states: Off, On (fog and rain),
Winter (fog and snow); `--weather snow` for tests (snowing on a white city).
* **When** (game/world/weather.h): in winter the day's showers fall as snow (no wet streets, no rain sound). The city lies
  under snow: a cover of 55 % that grows to full while it snows (about two game hours) and settles back over six.
  Falling snow hides the distance a little more than rain.
* **Snow lying** (lit shader): everything that faces the open sky (the rain map) gets the snow - streets, pavements,
  roofs, awnings, sills, tree crowns, parked cars; thin cover leaves patches (noise). People do not. The rain map's
  edge is now read with four taps a little apart (and a small noise shift), so the shelter of a roof or a tree has a
  soft edge instead of the map's squares - this also softens the wet streets' edge.
* **Flakes**: a third mode of the rain shader - soft round flakes falling at about 1.1 m/s, swaying, drifting with the
  wind, stopped by the rain map's surface; up to 20 000 around what the camera looks at, one draw call.
* **Tracks** (Renderer::StampTrail / StampTrailLine, World::StampTrails): one byte per texel over the rain map's area
  (4096^2): every person outdoors leaves a footprint each 0.7 m, left and right of his way; every car's four wheels
  draw lines. The shader shows trodden snow there (greyer, the ground through it). New snow fills them in once a
  second (heavy snow: gone in about 12 s), without snow they stay about 8 minutes. Only kept while snow lies (the
  16 MB buffer is made then).
* Screenshots: g11_snow_footprints.png (the gang's and the passers-by's footprints, flakes, a snowy tree),
  g11_snow_tracks.png (the traffic's tyre tracks around the square).

## G.10 Weather (2026-11-12, done; the user's wish)

The original has no weather: no fog or rain in its code, data or sounds (its sky is the daylight tables of G.7; the
only rain is a loading-screen headline in con15). Everything here is Reborn's own and works in both looks; setting
"Weather" (Wetter), `--weather clear|fog|rain` for tests.
* **When** (game/world/weather.h): a pure function of the game day and hour with dice of its own seeded by the level, so it
  needs no saving and never touches the game's dice (fights play out the same). Morning fog on ~45 % of the days
  (3:30 - about 10:30, thickest 5 - 8); 0 - 2 showers a day of 1.5 - 4 game hours (on average 1.8 rainy hours a day),
  clouds 45 min before and an hour after; the streets get wet while it rains and dry over two hours. A game hour is
  30 s at normal speed. The save now keeps the game day (the original's daylight table per day used it too).
* **Light** (render/scene/lighting.cpp ApplyWeather): clouds take up to 75 % of the sun (and so the shadows), grey the
  ambient light and switch the lamp posts on a little earlier on a dark evening; the fog is a pale veil lit by the day.
* **Fog**: the even haze plus a ground layer that thins by e every 5 m - its integral along each view ray in the lit
  shader - drifting slowly; streets disappear in it, the roofs stand out.
* **Rain map**: what is under a roof stays dry. The city is drawn once from straight above (every building closed)
  into a 2048^2 depth map; the shaders read the highest surface at any point from it (renderer RenderRainMap; redone
  when a building becomes a ruin).
* **Wet surfaces**: under the open sky darker, faces up shine with the grey sky (Fresnel), the sun and the lamp posts
  (pools of reflected light around the lamps at night); flat places collect puddles (noise), where rings run while it
  rains. People are not given the wet look.
* **Rain**: up to 24 000 streaks in a box around what the camera looks at, fixed in the world, slanted by the day's
  wind and stopped at the rain map's surface (roofs, awnings, the street), plus splashes on the street - made in the
  vertex shader from the drop's number, two draw calls, no data.
* **Sound**: no rain sound in the copy, so it is made in the mixer (audio SetRain): band-passed noise (hiss), single
  drops left and right, a low rush in heavy rain; follows the effects volume, only while the city is on the screen.
* Snow stays a later package: falling snow, white roofs and streets, footprints and tyre tracks.

## G.9 Particles and texture quality (2026-11-11, done)

* **The original's particles** (engine ParticleSystem 0x6147c0: update 0x615600, emit 0x6154f0; the game's
  SmokeParticleSystem 0x4e9190, texture particles/emission_0000.dds; also Blood-, BlessCurse- and FWParticleSystem):
  a particle starts at size 0, grows at `growth` m/s for its raise time, then shrinks (or fades its alpha) at the
  decay speed; it is pushed by ((r - 0.5) x spread x gravity, -gravity, (r - 0.5) x spread x gravity) with a new random
  r each frame (smoke: gravity -3 rises, spread 6). A particle-density setting (0x69d0b0) drops emissions at random.
  15 places emit smoke (cars 0x4ddf20, weapons 0x4b3f40, explosions 0x4d6aa0 / 0x4e45b0 / 0x4e4f80, ...).
* **Car exhaust**: text/vehicleproperties [Visual] ExhaustPosX/Y/Z, ExhaustColorR/G/B/A, ExhaustGravity (default -3),
  ExhaustDecaySpeed (2), ExhaustRaiseTime (0.3), ExhaustVertical (0x4df710). Per frame (0x4ddf20): frame ms x 0.016
  puffs (16 a second), 3 m/s backwards (heading + pi), or 3.2 m/s straight up for vertical exhausts. SmokePos and the
  fire frames (data/effect_textures/fire/fire_NN, 15 loaded, 10 exist; 0x4dc7c0) are a damaged / burning car's -
  Reborn has no car damage yet.
* **Reborn** (game/world/particles.h): the same physics and the original's data; puffs drawn blended (farthest first, in the
  day's light), sparks and flames additive. Emitters: car exhaust (cars within 70 m of the camera, while the engine
  runs), 3 puffs at the muzzle per shot, explosion smoke and sparks (12 / 24, a building 28 / 40), a blown-up building
  burns 30 s (the car fire frames, a flickering light) and smokes 60 s (Reborn). Their own dice: fights unchanged.
* **Texture quality**: all 2962 DDS files of the original have one level, and its D3D renderer creates every texture
  with one level (rendererd3d.dll: CreateTexture(.., Levels = 1, ..)) - distant walls and streets shimmer. Reborn now
  builds the mipmaps at load (2 x 2, colour weighted by alpha; cut-outs keep the share passing the alpha test so
  trees and fences do not melt away; re-encoded to DXT3, a third more memory), shown in the remastered look with the
  8x anisotropic filtering (which had nothing to work on before); the original look keeps the single level.
