# Milestone M - modern graphics and HD textures (2026-11-24)

The user's request (2026-11-24): "now to the lightning / graphics / weather and interior lightning we need something
modern also we need to upgrade the textures used in game". Their choices: both looks, switchable (modern with the
original's mood, and a full modern grade); textures upscaled by AI on their own PC.

Everything here is Reborn's own (the original has one lighting model, see G.1 / G.7) and ships no game art.

## M.1 HD textures, made on the player's PC

* **The tool**: `UpscaleTextures.bat` (next to the exe) downloads Real-ESRGAN (realesrgan-ncnn-vulkan 20220424,
  BSD, from its GitHub release) into `tools\realesrgan` once, then runs `GanglandReborn.exe --upscale-textures`
  (app/tools/texture_upscale.h). It reads every DDS texture of the copy's archives (2874 with the German copy), skips those
  under 16 pixels and over 1024, wraps each picture around by an eighth of its size (so tiling textures stay
  seamless), has Real-ESRGAN (`realesrgan-x4plus`, the general model) upscale it 4x on the graphics card in batches of
  120, cuts the wrap off, scales the alpha up smoothly itself (Real-ESRGAN sees colour only), caps at 2048 pixels and
  writes DXT1 (opaque) or DXT5 (alpha) with the full mip chain (cut-outs keep their coverage, as G.9) into
  `Reborn/textures/hd/<game path>`, plus `index.txt` (path, size of the game's file). Stopped and started again it
  goes on where it was. About 1.4 GB. Options: `--upscaler <path>`, `--upscale-model <name>`, `--upscale-limit N`.
* **In the game** (render/assets/texture_pack.h): a texture comes from the pack when the game's file has the recorded size
  (another language's or version's file keeps the original) and comes from the archives (a mod's texture wins).
  Setting GRAPHICS / "HD textures" (settings.ini [Graphics] HdTextures), "Not made yet" until the pack exists;
  switching reloads the loaded textures in place.
* stb_dxt (DXT1/5 encoding) and stb_image_write (the PNGs for the upscaler) joined stb in third_party.

## M.2 The modern light

Setting "Look": Original / Remaster / **Modern** / **Cinematic** (settings.ini Look; a settings file from before keeps
its choice except Remaster, which becomes Modern once - the user's wish). Modern and Cinematic need the remaster
(OpenGL 4.5) and build the lit shader a second time with MODERN (#version 450):

* **Linear light**: textures and the original's light values are taken to linear light (x2.3); the picture is tone
  mapped at the end. In linear light the original's half sky, half sun gives pale shadows, so the sky is ~55 % and
  the sun 1.6x - shadows as deep as the original's.
* **Sky and ground**: the ambient comes from above (the sky, a little blue) and from the street below (darker).
* **Highlights**: GGX for the sun and every lamp (roughness 0.82; wet 0.08 - 0.3).
* **Relief**: every surface gets a normal from its texture's brightness (screen-space derivatives, no tangents or
  extra textures; strength 3, people 1.5) - bricks, cobbles and roof tiles catch the light.
* **Lamps**: the original's attenuation 1 / (c + q d^2) is a gamma-space amount; in linear light it is taken to the
  power 2.2, so the pools of light keep the original's width with a bright core (not a grey veil over the street).
  Lamp posts warm (1, 0.8, 0.58); their lit heads glow.
* **Many lights**: every light reaching the view (lamp posts, headlights, muzzle flashes, fires, the rooms' lamps,
  the doors' light) is sorted into screen tiles (about 20 across), up to 48 per tile, 1024 in all, in two texture
  buffers; the shader reads only its tile's list.
* **The haze** is mixed in the original's gamma space (in linear light a thin morning fog buried the dark roofs).
* **Tone curve**: Modern - linear up to 0.6, then a soft shoulder (bright lamps do not clip), gamma 2.2: the original's
  mood. Cinematic - ACES, a little more colour, cool shadows and warm lights, a vignette.
* Sprites (smoke, flashes, sparks) and rain are taken to linear light too.

## M.3 Lit rooms

* The original draws interiors unlit at full texture colour. Modern: each interior gets a grid of warm lamps under its
  ceiling (one every ~6 m, 2.5 m above its floor), lighting only what is inside the building's box **and under a
  roof** (the rain map, now made for the modern looks too) - the room's light does not fall on the street. Plus a
  room ambient (daylight through the windows, dimmer at night). Muzzle flashes light the room.
* At night the room's light spills out at each building's street door (a warm light at the door point).
* Lit windows glow into the bloom (1.5 - 2.2x).

## M.4 Weather

* **Light in the air** (post, half size): along each view ray 24 steps through the haze and the ground fog; the sun
  where the shadow map lets it through (shafts between the houses on a foggy morning) and the 16 nearest lamps (halos
  in rain and fog).
* **Wet streets**: the scene's alpha carries how much a surface mirrors; the composite marches the reflected ray in
  screen space (40 steps) and mixes in what it hits - the city mirrored in puddles. Plus the remaster's broad shine of
  the lamps and the sun along the wet street, in linear light.
* Snow, rain, fog and their timing are unchanged (G.10 / G.11).

## Tests

* Chapter 1 by day, at 23:00, in morning fog; the restaurant scenario at 17:00, 22:00, in rain, and inside the opened
  restaurant during the shootout (day and night), each in Remaster, Modern and Cinematic.
* The HD tool over all 2874 textures with a stand-in upscaler (Lanczos with Real-ESRGAN's command line; the test
  machine has no Vulkan): 2874 written, 1.4 GB, the game loads them ("HD textures: 2874"), HD on / off in place.
  Real-ESRGAN itself runs on the player's PC.
* Regression (every scenario, chapter 1, the skirmish maps, the Lua self-test) with the Modern look as the default.

## M.5 Shadows of the lamps (2026-11-24, the user's next wish)

* **The 8 nearest casting lights in view** - lit lamp posts and the rooms' lamps - get a depth cube each (a cube
  map array, 512 x 512 per face, 24-bit depth = distance to the light / its reach). Each frame the newly chosen ones
  and four more (the longest undrawn first) are drawn again, so moving people's shadows follow; a light keeps its cube
  while it stays chosen. Drawn into them: the city as shown (without the lamp posts themselves and anything within
  0.7 m of the light - its own head and arm), cars and people.
* **Lookup**: hardware-filtered comparison (samplerCubeArrayShadow), the point pushed off its surface and a
  slope-scaled bias (a cube texel covers more at a glancing angle) - no acne on floors far from a room's lamp.
* **What it shows**: people throw shadows away from the lamp posts, furniture and people in a room throw shadows from
  its lamps, the walls keep a room's light in it.
* **The rooms' lamps now light only their building's footprint** (the tiles, set by the App) instead of the model's
  box: the models reach over the pavement and into the neighbours, whose lamps lit the next room through the wall.
  Stronger lamps (x4) make up for the light that leaked before.
* Setting GRAPHICS / "Lamp shadows" ("Schatten der Lampen", settings.ini [Graphics] LampShadows), shown with Modern
  and Cinematic; on by default.

## Release polish - two looks instead of a dozen switches (2026-11-24)

The user's wish: "remove unneeded settings and pack them into modern look / classic look". GRAPHICS now has:

* **Look: Classic / Modern** ("Darstellung: Klassisch / Modern"). Classic is the original's renderer (its sun
  shadows, nothing else - what was "Original"); Modern switches on everything Reborn has: the remaster's smooth edges,
  shading in corners and glow, the modern light, lit rooms, lamp shadows, the light in the air and the reflections.
  The remaster's own light (G.6 / G.7) is no longer offered (Modern replaces it).
* **Film look** (modern only): the film grade that was the "Cinematic" look.
* **Weather**, **HD textures**, **Open building under cursor** (moved here), **Render scale (FSR)** (modern only - the
  one performance switch, for 4K on slower cards).
* Gone from the screen and from settings.ini: Shadows, Building cut-away (always on, as in the original), Smooth
  edges, Shading in corners, Glow, Lamp shadows. F2 still toggles the sun's shadows for debugging (not saved).
* settings.ini [Graphics] Look = classic | modern, FilmLook = 0 | 1; older files are read as before: original ->
  classic, remaster / modern -> modern, cinematic -> modern with the film look. `--look classic|modern|film`.

## Not done

* Headlights, muzzle flashes and fires cast no shadows (too short-lived or moving for a cube each).
* The rooms' lamps are a grid, not the models' own lamps (the interiors have no light objects in their data).
