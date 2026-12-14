# Milestone X - the menu like the original, and the ray tracing's grain and blue glass (guide, 2026-12-13)

Two jobs from the user's test of 2026-12-13, written for the agent who implements them. They do not depend on
each other; do them as two separate changes (X.A and X.B), each in its own worktree.

House rules (as for milestones T and V): edit only under `git/`; do not commit - the main session reviews, runs
the regression and commits; the build must stay free of compiler warnings; no game content in the repo (no
original pictures, no screenshots that show them); do not research the original yourself (Ghidra, game data) -
where this guide says "ask", stop and ask the main session. Build and automated runs: `docs/development.md`.

---

## X.A  Ray tracing: grey grain on the street, blue and white patches in glass

### What the user sees

Vulkan, `Look = modern`, `SmoothEdges = temporal`, `RayTracing = 1`, `RenderScale = auto`, at night:

1. A woven grey grain over the dark street, strongest where the street lamps light it. It does not go away
   when the camera stands still.
2. Car windows (and building windows) show hard, bright grey-white patches and a blue cast; the user calls it
   "blue reflections on the windows, sometimes".

### What the code says (read, not yet measured)

* `RayTracing = 1` means `rayBounce` is **off** (`app.cpp:146-147`). So `RayIndirect` is not running in the
  user's picture. What traces: `RaySun`, `RayLamp` and the reflections (`RayReflect` from `lit.frag:441-463`).
* A reflection is **one ray per pixel** in a cone of `mirrorRough^2 * 0.5` radians (`lit.frag:455`). A damp
  street has `rough = mix(0.82, 0.08, wet * 0.75)`, so the cone is wide and every pixel sees something else.
  Check how `kNightDew` (`renderer_internal.h`) feeds `uRainState.z`: if the street is damp every night, every
  street pixel takes this path every night.
* The ray's result is two-valued. A miss mixes **nothing** in (`seen.a == 0`), a hit mixes `seen.rgb` in at
  `amount`. Lit windows return `albedo * (1.5 + 0.7 * uNight)` and glows `* 1.6`, with no upper limit
  (`raytrace.glsl:109, 157`). Rare bright hits among dark ones are what the temporal pass smooths worst: its new
  frame share is at least 0.1 (`taa.frag:93`), about 19 frames of averaging.
* `RayRandom` (`raytrace.glsl:47-52`) is interleaved gradient noise; its second number is the same noise moved by
  (47, 13), so the two are not independent. The woven look of the grain is this noise's own pattern.
* What a reflection ray hits is lit by a formula of its own (`raytrace.glsl:158-165`): the sky hemisphere with
  `uSkyTint` - at night `kNightSkyTint` (0.38, 0.45, 0.78), blue - without the haze, without the fog of war
  (`Explored()`), without the room light. The street itself is drawn darker than that, so mirrored facades come
  out brighter and bluer than the facades.
* See-through glass is in the scene as solid. `RayModel` kinds 1 and 2 (`renderer_vk.cpp:140-152`) are not
  cut-outs, so `RayBlocked` is never asked and the ray stops on the pane; `RayReflect` then shades the pane's
  texture colour as an opaque wall, ignoring its alpha and the batch's opacity. A blue-tinted pane becomes a flat
  blue slab in every mirror. Untextured geometry comes back as grey 0.2.

These are ranked guesses. X.A.0 decides which of them make the picture.

### X.A.0  Isolate first

Add a debug switch (command line `--ray-debug N`, a uniform `uRayDebug` in the ray-traced programs; keep it,
it will be needed again):

| N | Effect |
|---|---|
| 1 | no reflection rays (the `RAYTRACED` block of `lit.frag:441-463` skipped) |
| 2 | lamps unshadowed (`RayLamp` returns 1) |
| 3 | sun / moon unshadowed (`RaySun` returns 1) |
| 4 | output only the reflection term (`seen.rgb * amount + glow * amount`), black elsewhere |
| 5 | output the hit kind as a colour: miss, opaque, glass kind 1 / 2, lit window, lamp, untextured |

Make one fixed night shot and one fixed rainy-day shot (a street with parked cars and lit windows; `--shot`
with `--shot-every` so the temporal pass has its history, see `development.md`), at 2560 x 1440, for N = 0 - 5.
Write down which N removes the grain and what colour the blue patches have in N = 5. Then do only the fixes
below that the shots call for; say in your report which ones you skipped and why.

### X.A.1  The grain

* **Do not trace where a mirror would not show.** Fade the traced reflection out with roughness: full below
  `mirrorRough` 0.25, none above 0.5; below `amount` 0.03 skip the ray. A damp street without puddles keeps the
  sky sheen it already gets at `lit.frag:430-440` and costs no ray. Puddles, water, car paint and glass still
  trace.
* **A miss is the sky, not nothing.** On a miss mix the same sky colour the wet path uses
  (`ToLinear(uFogColor) * uLightScale * 0.6`) at `amount`. Then hit and miss differ by what was seen, not by
  whether anything was mixed.
* **Limit what one ray may bring.** Clamp `seen.rgb` and `glow` to a ceiling tied to the scene's light level
  (start with 4 x the luminance of `ToLinear(uAmbient) * uLightScale` plus the lamp term; tune on the night shot).
  Lit windows must still read as lit windows in a puddle.
* **Better numbers.** Give `RayRandom` two independent values (a second hash with other constants, or a small
  tiling blue-noise texture made by a script in `tools/` - made by us, so it may live in the repo). Keep the
  per-frame R2 step.
* If N = 2 or N = 3 removed grain: in `RayLamp` / `RaySun` the two-ray shortcut returns early when both agree;
  check the lamp's 2-ray case in half shadow (it takes 4 rays in all where the sun takes 8) and raise it to match.

### X.A.2  The blue and the white patches

* **Glass in a mirror.** Give the geometry record a second flag bit, "see-through", and the batch's opacity
  (the record's `pad` word is free). Build kinds 1 and 2 as non-opaque geometry so the loop in `RayReflect` sees
  them as candidates. A see-through pane does not end the ray: remember its tint and opacity (as the glows are
  remembered, nearest-first matters only against the committed hit) and darken what lies behind by it. Lit
  windows (`kGlowWindow`) keep ending the ray. `RayVisible` is unchanged - glass is not in the shadow masks.
* **Light the hit like the world.** In `RayReflect`'s shading apply the haze and the fog of war at the hit
  point (`Haze()` and `Explored()` read `vWorld`; add versions that take a position), and scale the sky
  hemisphere term by the same day / night factor the primary shading ends up with, so a mirrored facade is not
  brighter than the facade. Compare in the N = 4 shot against the plain picture: same facade, same brightness
  within about 10 %.
* **Lit windows in a mirror** take the clamp from X.A.1 and nothing else.
* Untextured hits: use the instance's colour if the record can carry it; otherwise leave grey 0.2.

### Done when

* Night shot and rainy-day shot, before and after, at 1440p with `RayTracing` 1 and 2: with the camera still
  for one second no grain is visible on the street at 100 % zoom; with `--pan-speed` no trails behind cars and men.
* Car glass and puddles show the street in the street's own colours; no flat blue slabs (N = 5 shows panes as
  passed through).
* Frame time on the night shot within 5 % of before (the skipped street rays should make it faster).
* OpenGL, the classic look and `RayTracing = 0` give byte-identical shots to before. Validation layers clean.
* The regression runs green.

### What the shots showed, what was done (2026-12-13)

Shots: a street with three parked cars, lamps and a facade (`movement` scenario, no traffic, no civilians, camera
132,80,3.14,0.6,22 on Little Italy), at 22:00 and at 12:00 with `--weather rain`, plus 22:00 with rain; 2560 x 1440,
`--seconds 5 --shot-every 4.9`, the user's settings (Vulkan, modern, temporal, `RayTracing = 1`, render scale auto).
The shots stay out of the repository (they show the original's pictures).

* **`--ray-debug 1` removed the grain**, nothing else did: the woven pattern in the lamp pools on the street and on the
  car roofs is gone with the reflection rays (high-frequency energy in a lamp pool 6.0 -> 3.7, on a roof 6.0 -> 2.0);
  N = 2 and N = 3 left it as it was. So the lamps' and the sun's shadow rays are not part of it, and the last point of
  X.A.1 (the lamp's four rays in half shadow) was skipped.
* N = 5 showed the cause at night: the dew (`kNightDew`, `uRainState.z` = 0.35 every night) made every street pixel
  trace (a quarter of the picture green, the rest grey misses). **The blue patches are blue in N = 5: a solid item's
  glass** (kind 1: car glass, the lamps' glass, 0.2 - 0.3 % of the picture), with see-through items (kind 2, cyan, 0.65 %)
  near the facades; in N = 4 the mirrored light is bluer than red by about a quarter (the night's sky tint).
* Car windows that are pale grey-white by day are as pale with `RayTracing = 0` and with N = 1: that is the glass's own
  shading, not the ray tracing. A hard white patch showed in the night with rain: a puddle where N = 5 has lamp hits
  (red), burnt white with the noise's weave (gone with the ceiling below).

Done (X.A.1): the traced reflection fades out between `mirrorRough` 0.25 and 0.5 and is not traced below `amount`
0.03 (the dewy street no longer traces: only cars, glass, water and puddles do); cut-outs mirror nothing (wet leaf cards
facing the sky turned white in the rain once the misses were sky - their texture's smallest mip has alpha < 0.98);
a hit and the glows are limited to 12 x the ambient's luminance + the lamps' light where the ray starts (4 x, the
guide's start, left a lamp in a puddle a grey smudge; 12 x keeps it a warm glint without the weave); `RayRandom`'s second
number is an integer hash of the pixel instead of the same noise moved (the R2 step per frame is kept).

**Not done as written: "a miss is the sky".** Mixing `ToLinear(uFogColor) * uLightScale * 0.6` at `amount` on a miss
made the rainy day's streets 54 % brighter (mean 54 -> 83 on 0-255 over the street) and, in the night with rain
(`02_little_italy_night --weather rain`), laid a blue sheen over every wet street - the night's fog colour is blue. A
miss keeps what it had: the wet path's own sky sheen (`lit.frag`, before the traced block). With the ceiling and the
roughness fade the street's grain is gone anyway. Open question for the main session: wanted as written after all?

Done (X.A.2): glass is passed through - the ray geometry's record has a glass bit (2; 4 = a see-through item's, for
N = 5) and the batch's opacity in its last word; kinds 1 and 2 are built non-opaque, `RayReflect` keeps up to four panes
in front of the hit and tints what lies behind by `mix(1, texture colour, texture alpha x opacity)`; lit windows and lamp
heads still end the ray. N = 5 after: no blue, no cyan left (0.00 %). The hit gets the haze between the mirror and it
(`HazeAt(p, from)`) and the fog of war (`ExploredAt(p)`). The sky term needed no day / night factor: it already uses the
same `uOutdoorLight` as the primary shading. Measured on the rainy day (a facade mirrored in the pavement, `amount`
taken out): the mirrored facade is darker than the facade (35 against 66 on 0-255), not brighter - the 10 % match was
not reached; the hit has no batch colour / shade, no bloom, and sees the facade's darker foot. Untextured hits stay grey
0.2 (an instance colour would need a record per instance).

Results: grain in a lamp pool 6.0 -> 3.7 (= N 1), with `RayTracing = 2` 6.4 -> 4.0; the night with rain 5.6 -> 5.0; the
rainy day's street brightness unchanged (54.1 / 54.1). `--pan-speed 2,0`: no trails, the weave on the moving street is
gone. GPU time on the night shot 7.47 -> 7.09 ms (-5 %, interleaved runs, other programs on the card), the rainy day
3.59 -> 3.62 ms. RayTracing 0, the classic look and OpenGL give byte-identical shots (OpenGL in the rain flickers one
pixel by one level from run to run, with the old build too). Validation: nothing new (the vertex attribute warning of
before).

**X.A.3 (lamp reflections).** Chapter 1 at 21:00 in the rain (`--cam 0,0,-1.5708,0.75,13 --pan 0,-8`): with
`RayTracing = 1` the lamp heads were nearly gone from the wet street, with beige smudges and a fine speckle around them.
Not the ceiling (taken out, the picture hardly changed). `--ray-debug 5` showed the lamp heads hit (red) only as a
cloud of dots: the reflection ray was spread over a cone of `mirrorRough`^2 x 0.5 (about 0.03 rad on the wet street)
by a random number per pixel and frame, wider than a lamp head, and the smoothing over time could not gather the dots.
The beige smudges are the lit windows of the facades across the street (hit as lit windows, 15 - 20 m away) blurred
the same way, the speckle their dotted rims. Done: the ray goes along the mirror direction itself (the ripples still
bend it in the puddles); what gives its own light - lamp heads, lit windows, the unlit items (neon signs: new instance
flag `kGlowSign` = 3, white in N = 5) and the additive glows on the way - is not capped and at night mirrors
`kRayGlowGain` (2.5) x as strongly (`min(amount x 2.5, 0.9)`), as bright as the screen-space reflection shows the lamps;
the glowing hits get the haze and the fog of war too. Lamp heads in the wet: brightest fifth 92 / 81 / 47 -> 151 / 137 /
71 (`RayTracing = 0`: 160 / 139 / 42); the windows are now sharp mirrored windows, the BISTRO sign shows pink in the
puddles. Lamp pool grain (night) 3.02 -> 3.02, the night with rain 4.85 -> 4.90, the rainy day 9.04 -> 9.02 (mean
59.4 / 59.4); no blue or cyan in N = 5; `--pan-speed 2,0` no trails; GPU time on the street 5.72 -> 5.75 ms.
`RayTracing = 0`, classic and OpenGL byte-identical (but the minimap's blinking marker, which differs from run to run
too). Left as it was: a speckle on the pavement round a lamp post's foot - the lamp's own shadow rays in the half
shadow of its post (stays with N = 1, gone with N = 2), the point X.A.1 skipped; twelve rays there instead of four did
not help (likely the two-ray shortcut: two rays that agree in the half shadow answer 0 or 1 at once).

**X.A.4 (the speckle round the lamp posts).** The same street at 21:00, dry and in the rain. With `RayTracing = 1` the
lamp pools were speckled, most densely in the metre or two round each post's foot, and the temporal smoothing did not
take it out (with every frame drawn, `--shot-every`, the same). The cause was not the shortcut but what the rays saw:
the post's top and fitting, a few decimetres under the light (the light is at 3.8 m on the post, the ray ends 0.5 m
short of it), stood in front of part of the light's 12 cm ball for much of its own pool, so a large area was a half
shadow, which the two-ray shortcut drew as lit and dark pixels (ending the rays 1.5 m short left only a small speckled
ring at the foot: the post it was). The point shadow pass already leaves a lamp's own parts out ("a lamp's own post and
head do not hide its light", `DrawStaticItems`). Done: the lamp's shadow rays (`RayVisibleLamp`) take every triangle as
a candidate (`gl_RayFlagsNoOpaqueEXT`) and pass over those of an instance whose point 3.8 m above its origin is this
lamp (its own post, within 1 cm); cut-outs are tested against their texture as before (new record flag 8,
`kRecordCutOut`), everything else ends the ray. The two-ray shortcut, the sun and every other shadow are unchanged.
Grain (luminance minus its 3 x 3 mean, standard deviation, on 0-255) beside the right-hand post's foot, with every
frame drawn: dry 14.6 / 11.9 -> 3.0 / 2.4, in the rain 8.7 / 5.7 -> 6.2 / 2.6 (the rest is the pavement and the
mirrored rain; dry it equals `--ray-debug 2` exactly); a street box away from the lamps 0.47 -> 0.47. The pools are a
little brighter (the right one 47.7 -> 52.0, `RayTracing = 0`: 50.5), the post's foot has no shadow of its own lamp
(`RayTracing = 0` shows a small square there). GPU time on the street (`REBORN_VK_PROFILE`, 8 interleaved runs, best
run; a `--shot` run times only four frames and the card was shared, the medians scatter by 2x): dry 2.38 -> 2.20 ms, in
the rain 2.38 -> 2.53 ms - no difference above the noise. `RayTracing = 0`, classic and OpenGL byte-identical (but the
minimap's marker).

---


## X.B  The main menu like the original: a top bar, a stage, visuals

### What the user wants

The menu today is a column of eight buttons (`App::DrawMainMenu`, `app_screens.cpp:139`). The user: "all of it
is structured from top to bottom, that's a no go"; the original had more visuals; keep it closer to the
original, in a 2026 style, with a top bar. Sections: **character selection and screen**, **Campaign**,
**Free Mode**, **Scenarios**; **a button for the settings and one for mods**. Free Mode (the planned endless /
sandbox mode, milestone U) needs its screen restructured too.

### The design

Open `docs/design/main_menu_mockup.html` in a browser (click the tabs; `#profile`, `#campaign`, `#free`,
`#scenarios`, `#settings`, `#mods` open a tab directly). **It is the specification**: every element inside
`.canvas` is placed in the game's 1024 x 768 canvas units, so `left / top / width / height` go straight into
`Ui` calls, and the colours at the top of its style sheet are given as `UiColor` values. Elements with the class
`bleed` span the whole visible width (`VisibleLeft()` to `VisibleLeft() + VisibleWidth()`). Its backdrop,
portraits and pictures are stand-ins; the game draws its own artwork there.

The composition is the original's (top tabs, the city behind, a band between rails with the green title on the
top rail, a strip of cards below), widened for more content:

```
y   0 -  52   top bar (black): brand left, four tabs centred, MODS / SETTINGS / QUIT right
y  52 - 716   the city backdrop (menu/bg.png, drifting as now)
y 150         top rail; sub-tabs sit on it from x 122, the section title sits on it, right edge at x 902
y 156 - 546   the band: the section's panels, x 122 - 902
y 546 - 558   double rail
y 556 - 672   the strip: cards and the one primary action (PLAY / START), right edge at x 902
y 672         bottom rail
y 716 - 768   footer (black): version, mods active, status / error line
```

| Tab | Screen | Band | Strip |
|---|---|---|---|
| PROFILE | `PlayerSelect` (+ `CreateProfile`) | name, unlocked super units and progress; the boss large on the fire background with arrows; his description and four facts. Sub-tabs: GENERAL, HALL OF FAME (the four tables over all maps) | the profile cards as a row with arrows; CREATE PROFILE as the last card; delete as a small x on the selected card (with the confirmation it has now) |
| CAMPAIGN | `Campaign` | sub-tabs = the districts (as now); the chapter cards in a row; the selected chapter's picture and text | difficulty; CONTINUE card (newest save: thumbnail, title, date); LOAD GAME; **PLAY** |
| FREE MODE | `Skirmish` | sub-tabs SKIRMISH and SANDBOX; three numbered panels: 1 MAP, 2 FAMILIES, 3 RULES | the map's Hall of Fame in short (click: the four full tables replace panel 1 - 3 until clicked again); LOAD; **START** |
| SCENARIOS | `Scenarios`, `FreeRoam` | sub-tabs SCENARIOS and MAP VIEWER (today's FREE ROAM list); list left, picture and text right | a help line; **START** |
| MODS (button) | `Mods` | today's content in two panels | help line; OPEN FOLDER |
| SETTINGS (button) | `Settings`, `Controls` | today's rows; sub-tabs for its groups (CONTROLS = today's `Controls` screen) | the hovered row's explanation; DEFAULTS |
| QUIT (button) | - | the existing confirmation box, then the good-bye sound as now | |

**Free Mode restructured.** Today's SKIRMISH screen has a text list, a middle panel that the boss's description
and the victory help cover on hover, and the victory option squeezed under the slots. New: panel 1 picks the map
by picture (district chips filter the list under it); panel 2 is you, your boss and the computer families, with
a fixed help area at its foot where hover texts appear; panel 3 holds the rules. Today that is only *Victory*
(Defeat all bosses / Endless / No winner). Milestone U's settings (U.3 - U.6: start resources, world, rivals
and economy, goals) go into panel 3 as further rows, scrolling if needed, and are live under the SANDBOX
sub-tab; under SKIRMISH they are not shown (the mock-up shows them greyed with a tag only to show where they
go). The SANDBOX sub-tab is live since milestone U (2026-12-14; milestone_u_sandbox_plan.md, "As built"). This replaces U.2's "SANDBOX screen next to
SKIRMISH"; note that in `milestone_u_sandbox_plan.md`.

### How to build it

* **One shell.** A new `App::DrawMenuShell(tab, title, subTabs, selectedSub)` in a new file
  `app/screens/app_menu_shell.cpp` draws the backdrop, bands, rails, top bar, title, sub-tabs and footer, handles
  the clicks on tabs and buttons (`GoTo`), and returns the clicked sub-tab. Every menu screen calls it first and
  then draws its panels. The constants of the layout above live in one place (`app/screens/menu_layout.h`).
  `Ui` gets what is missing as small general widgets - a tab, a bordered panel with a heading on its border
  (`Panel` has the heading inside), a card - not one-off code in the screens.
* **`Screen::MainMenu` stays in the enum** (many places go "to the menu") but draws nothing of its own: it
  forwards to the tab last used; PROFILE when there is no profile yet, CAMPAIGN on the first start with one.
  Remember the last tab in the profile store. The intro ends on it as now.
* **Back.** The four tabs have no BACK button. Esc on a tab asks to quit (the confirmation box). Sub-screens
  (`CreateProfile`, `LoadGame`, `Controls`) keep Back / Esc and return to their tab. `LoadGame` runs in the
  shell with the title LOAD GAME.
* **From the pause menu** (`mBackScreen == Screen::Paused`) `Settings`, `Controls` and `LoadGame` use the shell
  **without** the tabs and the MODS / QUIT buttons - only the title, the sub-tabs and BACK. The pause menu
  itself (`DrawPause`) is not part of this job.
* **Artwork.** Use the original's art where the code already does: `preplay/main_button_*.png` for tabs and
  buttons, `profileview/*` for profile cards, portraits and the fire background, `preplay/map/map_back*.png`
  for chapter cards, `preplay/map/arrow-*.png` for arrows, `menu/bg.png` for the city, the level's lobby and
  splash pictures. Rails, bands, the top bar and the footer are `Rect`s: a rail is three rows (2 units
  `{0.60, 0.65, 0.69, 0.9}`, 3 units `{0.11, 0.14, 0.16, 1}`, 1 unit `{0.78, 0.82, 0.85, 0.5}`); the band is
  `{0.02, 0.08, 0.10, 0.66}`. The large boss picture on the PROFILE tab and the super-unit icons need art
  this guide does not name. **This lookup is yours** (the user's decision, 2026-12-13 - an exception to the
  house rule above, for this item only): find in the original's data (`G:\gangland\GangLand\Data\*.lfm`, the
  `data/user_interface/preplay/` folders; read only) which files its profile screen uses for the boss figure and
  the super-unit icons, and whether it has rail art. The original's profile screen shows a posed 3D figure; if
  that is a model and not a picture, use the 64 x 64 portrait scaled up and say so in your report. Write what
  you found into this guide.
* **The section title** is Impact 50 scaled 1.1, green `{0.22, 1.00, 0.18}`, drawn four times offset by 2
  units in dark green `{0.02, 0.19, 0.04}` underneath as its outline.
* **Motion** (all from `mTime`, nothing new in the engine): a tab change fades the panels in over 0.14 s while
  they rise 6 units; the active tab's underline glides to the new tab in 0.12 s; hovered cards rise 2 units;
  the active tab and the primary button carry a soft additive glow (`SetAdditive`). Sounds as `Pressable`
  already plays them.
* **Keyboard.** 1 - 4 pick a tab, Q / E the tab to the left / right, Tab the next sub-tab, Enter the primary
  action, Esc as above.
* **Text.** Every label through `Tr`; German labels are longer, so tabs, sub-tabs, rows and captions shrink to
  fit as the campaign captions do now (`std::min(1.f, width / TextWidth)`). Texts the original has
  (`OriginalText`) keep coming from there.
* **Screen sizes.** Content stays inside x 122 - 902 of the canvas; only the `bleed` elements and the top bar's
  two ends move with the window: the brand at `VisibleLeft() + 20`, the MODS / SETTINGS / QUIT group ending at
  `VisibleLeft() + VisibleWidth() - 20`. At 4:3 (visible width 1024) that gives exactly the mock-up's x values.
  Check 1280 x 1024, 1920 x 1080, 2560 x 1440, 3840 x 2160 and 3440 x 1440.
* **Automated shots.** `--screen main|player|newprofile|campaign|skirmish|load|settings|scenarios|freeroam|mods`
  keep working (`main` = the landing tab, `freeroam` = SCENARIOS with the MAP VIEWER sub-tab); add `--screen
  sandbox` when U.2 lands.

### Packages

| # | What | Done when |
|---|---|---|
| X.B.1 | The shell and the `Ui` widgets; `MainMenu` forwards; SETTINGS, MODS and QUIT in the bar; the old column of buttons gone | every menu screen shows the bar and its title; all `--screen` shots work |
| X.B.2 | CAMPAIGN in the stage, with the strip (difficulty, CONTINUE, LOAD GAME, PLAY) | a chapter starts, CONTINUE loads the newest save |
| X.B.3 | PROFILE: the boss, the facts, the profile row, create and delete; HALL OF FAME sub-tab | a new profile is made, the boss changed, a profile deleted |
| X.B.4 | FREE MODE: three panels, the help area, the Hall of Fame strip; SANDBOX sub-tab disabled | a skirmish starts with every option changed; nothing covers the map picture on hover |
| X.B.5 | SCENARIOS with MAP VIEWER; MODS; SETTINGS with sub-tabs; LOAD GAME; the pause-menu variant of the shell | settings opened from the pause menu show no tabs and return to the pause menu |
| X.B.6 | Motion, keyboard, German, the five screen sizes | shots of all six tabs at the five sizes, English and German, nothing cut off or overlapping |

Send the main session the shots of X.B.1 + X.B.2 before going on: the user looks at the stage in the game once
before the other tabs are built on it.

### The original's art for the stage, the boss and the super units (looked up 2026-12-13)

From `user_interface.lfm`, folder `data/user_interface/preplay/` (read only, nothing copied into the repo):

* **Rail art exists.** `preplay/bg-green.png` (8 x 512) and `preplay/bg-blue.png` (8 x 256) are the original's
  bands with their rails, meant to be stretched across the screen: rows 0 - 6 the top rail (light grey 179/187/193
  over darker rows), then the band (teal 96/147/159 at alpha 77), then the bottom rail (green: rows 319 - 327, blue:
  137 - 145), transparent below. X.B.1 draws the band from `bg-green.png` and the strip from `bg-blue.png`, the
  rails at their own height and the band stretched, over the guide's dark band colour (the original's tint alone
  is too light behind text); without the files it falls back to the `Rect` rails above. `options/options_4pixelsgreenbar.png`
  (1024 x 4) is the options screen's green bar, not used.
* **The boss figure is a model, not a picture.** The profile view has no large boss picture: only the 64 x 64
  portraits `profileview/pic_mario|angelo|romano|sonny.png`, the fire `profileview/herobackground.png` (256 x 256,
  with its own cyan rounded frame) and frames (`bg_characterbg.png` = the fire in a grey frame, `bg_characterdata.png`
  "Character Data", `herotextbackground.png`, `herotransparentbg.png`); `characterviewer/chex00r.png` is a checker
  test texture of a 3D character viewer. So the PROFILE tab shows the portrait scaled up on the fire.
* **Super-unit icons.** `profileview/bg_unlockedcharacters.png` (256 x 256) is the panel "Unlocked Characters" with
  a 4 x 3 grid of dark slots baked in, `profileview/unlockedcharacters.png` (256 x 128) the same grid lit with
  green borders - both show the same few placeholder figures, not one picture per unit. The units' own icons are
  `data/user_interface/functionbar/character_icons_32x32/<type>.png` (32 x 32; there are `assassin`, `bazookaunit`,
  `blackwidow`, `bodyguard`, `bomber`, `businessman`, `fakecop`, `infiltrator`, `ninja`, `sniper`,
  `storemanager`, `superbouncer`, `superninja`, `thief`, ... - the types `game/campaign/hall_of_fame.cpp` lists as
  super units). For X.B.3: the twelve slots from the challenges' unit types, each its 32 x 32 icon, grey while
  locked.

### X.B.1 and X.B.2 as built (2026-12-13)

* `app/screens/app_menu_shell.cpp` + `menu_layout.h`: `App::DrawMenuShell(tab, title, subTabs, selectedSub, back,
  disabledSubs)`; `Ui` gained `RoundRect`, `RoundFrame`, `Frame` (heading on the border), `Tab` (on
  `main_button_*.png`), `SubTab`, `ToolButton`, `Card`, `PrimaryButton`, `Pill`, `TextFit` / `TextFitRaw`, and
  `TextBox(..., maxLines)`; `Button` shrinks a label wider than itself. `MainMenu` forwards to `LandingScreen()`;
  the tab is remembered as `[Profiles] Tab` in `savefiles/profiles.ini`. The underline glide (0.12 s), the card
  rise and the glows are in; the panel fade, the keyboard (1 - 4, Q / E, Tab, Enter) and the five sizes are X.B.6.
* Every menu screen is in the shell already, the not yet restructured ones as an interim fit: PROFILE (band: name
  and progress with LOAD GAME / DELETE, the boss on the fire, his description and facts; strip: the profile cards
  with arrows, CREATE PROFILE as the last card - boss arrows, super units, the x on the card and HALL OF FAME
  remain X.B.3); FREE MODE (today's three panels in x 122 - 902, SANDBOX disabled, *Victory* and START in the
  strip - X.B.4); SCENARIOS / MAP VIEWER, MODS and LOAD GAME close to the mock-up; SETTINGS had to get its
  sub-tabs now (today's two long columns do not fit the band): DISPLAY, GRAPHICS, INTERFACE, AUDIO, GAMEPLAY, KEYS
  (the general keys, two columns) and CONTROLS (the men's and the car's keys, car options, the mouse) - KEYS and
  CONTROLS are the `Controls` screen. From the pause menu SETTINGS / LOAD GAME show no tabs, MODS or QUIT, and
  BACK in the strip. SETTINGS' rows still lack the hover explanation (X.B.5).
* Esc on a tab asks to quit; on SETTINGS / MODS it returns to the tab it came from; QUIT asks first, then the
  good-bye sound.

### X.B.3 - X.B.6 as built (2026-12-13)

* **PROFILE** (`app_player_screens.cpp`): sub-tabs GENERAL and HALL OF FAME. GENERAL: *Profile name*; *Unlocked super
  units* - twelve slots in the challenges' order, each the unit of its challenge folder (`assassin` ASSASSIN,
  `bazooka` BAZOOKAUNIT, `big_mamma` STOREMANAGER, `black_widow` BLACKWIDOW, `bodyguard`, `bomber`, `businessman`,
  `infiltrator`, `ninja` NINJA, `sniper`, `super_bouncer` SUPERBOUNCER, `thief`) with its
  `character_icons_32x32/<type>.png`, lit when the challenge is won or the type is in the profile's `superUnits`, grey
  otherwise; the mouse over one shows its name (the Hall of Fame's unit name) and "win challenge N"; then *Conquests*
  a / 16, *Challenges* b / 12 and the difficulty as a pill. *Your boss* has the arrows (they change and save the
  profile's portrait). The strip's selected card has the x (`profileview/profileclosewindow2.png`) with the old
  confirmation; LOAD GAME and DELETE left the band (LOAD GAME is on CAMPAIGN). HALL OF FAME: the four tabs over all
  maps - `hof::Table` with an empty map adds the counters of every map, takes the highest peak and the shortest
  *Fastest Death*.
* **FREE MODE** (`app_skirmish_screen.cpp`): 1 MAP (lobby picture with arrows, name, setup and families, the
  districts as chips - a chip picks its first map -, the district's maps), 2 FAMILIES (boss and cycler, the computer
  slots, a help area at the foot: the hovered boss's description, the map's story when the mouse is on the picture,
  the slot explanation, else the boss's four facts), 3 RULES (*Victory* with its explanation; a grey line where U's
  settings go - under SKIRMISH they are not shown). Strip: *Hall of Fame - this map* (victories, cash peak, boss kills,
  take-overs; a click shows the four full tables instead of the panels and back), *Load free mode game* (LOAD GAME
  under the FREE MODE tab, only saves with `[Save] SkirmishBoss` - `SaveInfo::skirmish`), START.
* **SETTINGS**: `Ui::HoveredRow()` is the label of the Selector / Slider under the mouse; `RowHelp` in
  `app_settings_screen.cpp` maps it to an explanation shown in the strip (else the old "Changes apply immediately"
  line), on the five settings pages and on CONTROLS; KEYS keeps its key help.
* **Motion and keys**: `Ui::SetFade(alpha, dy)` fades and lowers what is drawn after the shell; the shell fades the
  panels in over 0.14 s rising 6 units when the screen or its sub-tab changes (not in automated runs, so shots are
  stable). `App::MenuKey`: 1 - 4 a tab, Q / E the tab left / right (not over the paused game), Tab the next enabled
  sub-tab, Enter the screen's `PrimaryButton` (`Ui::PressPrimary`). Name entry (CREATE PROFILE) and key rebinding
  keep their keys.

### Not part of this

The pause menu, the in-game HUD, the intro, the loading screen; milestone U's settings themselves (only their
place is prepared); multiplayer (the original's third tab) - Reborn has none.
