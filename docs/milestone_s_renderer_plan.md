# Milestone S - the next renderer

Classic stays exactly as it is: the original's look, drawn by the OpenGL renderer. Everything here is for the
**Modern** look. Each step is tested against the step before (screenshots of the same scenes; Classic must stay
pixel-identical).

| Step | What | State |
|---|---|---|
| S.1 | The code sorted for it: subfolders per topic, shaders as GLSL files, only `render/` talks to the graphics API (`render/gpu.h`, `render/ui_batch.h`), the renderer split into its passes (`render/passes/`) | done 2026-12-11 |
| S.2 | Motion vectors and temporal anti-aliasing on OpenGL | done 2026-12-11 |
| S.3 | A Vulkan backend for Modern, next to the OpenGL one (the same GLSL, compiled to SPIR-V) | S.3a (device, frames, menus) done 2026-12-12; S.3b (the world) under way: the city on Vulkan |
| S.4 | DLSS, FSR and XeSS on Vulkan (they need what S.2 made: jitter, velocity, depth) | |
| S.5 | Ray-traced shadows, then reflections, then global illumination | |

## S.3b - Vulkan: the city (plan)

One renderer for both APIs: the passes keep their shape (set uniforms, bind a model and its texture, draw) and
call a thin layer (`render/gfx.h`) instead of OpenGL. Its OpenGL side issues the very calls the passes issue today,
so Classic stays pixel-identical at every step; its Vulkan side records the same steps and makes the pipelines
(per program, blend / depth / cull state, vertex layout and target formats) and descriptor sets from the state at
each draw. One renderer keeps every later feature (S.4 upscalers, S.5 ray tracing) in one place.

| Step | What | Check | Status |
|---|---|---|---|
| b1 | Programs through the layer (`ShaderProgram`: Build / Use / Set by name; on Vulkan a CPU copy of the uniform block) | OpenGL pixel-identical | done |
| b2 | Textures (the cache's DDS with mips, BC formats, the pictures) and models (vertex / index buffers, layouts) | OpenGL pixel-identical | done |
| b3 | Draw state through `render/gfx.h` (texture units, models, blending, depth); on Vulkan `vk::Draws` makes the pipelines and descriptor sets, the device a scene pass with depth | OpenGL pixel-identical | done |
| b4 | The city and the cars on Vulkan in the original look, no shadows yet (glass, water and additive came along); levels open on Vulkan | Vulkan vs OpenGL Classic side by side | done |
| b5 | People (morph meshes, the crowd's frame buffers as texel buffers, the instances; a man on his own where the card cannot) | OpenGL pixel-identical; Vulkan vs OpenGL Classic | done |
| b6 | The sun's shadows (depth targets, polygon offset, the city's map kept between frames); the lamps' shadow cubes belong to Modern and move to b8 | OpenGL pixel-identical; Vulkan vs OpenGL Classic | done |
| b7 | Sprites, rain, the rain map and the snow's tracks | OpenGL pixel-identical; Vulkan vs OpenGL Classic | done |
| b8 | Modern: the lamps' shadow cubes, the tiles' light lists; its post: occlusion, light in the air, composite, TAA (velocity, colour masks), FSR 1 | Vulkan Modern close to OpenGL Modern | |
| b9 | Portraits and the shop's model pictures | | |

Until b9, a Vulkan run draws what is done and leaves the rest out (the HUD's 3D portraits are missing,
the Modern look stays greyed out); OpenGL is unchanged.

## S.3a - Vulkan: the device, the frames, the menus

**Start.** `--renderer vulkan` for a run. SDL loads the driver's Vulkan loader; Reborn needs Vulkan 1.3 (dynamic
rendering, synchronization 2) and falls back to OpenGL, logged, when the PC has less. S.3a drew only the 2D layer
(every menu); S.3b adds the world.

**Shaders.** The OpenGL GLSL, unchanged, compiled at run time by glslang (`render/backend/vk/spirv_compiler`) with
Vulkan's relaxed rules: the loose uniforms become one block (binding 31, offsets from glslang's reflection, so the
renderer keeps setting uniforms by name). glslang numbers each stage's textures on its own, so Reborn sets the
texture bindings itself in the SPIR-V (texture *i* of the program gets binding *i* in both stages).
`--vk-shader-test` compiles all 25 programs of both looks and fails on any binding clash.

**Frames** (`render/backend/vk/vk_device`). A frame is drawn into an RGBA8 image of its own and copied into the
window's swap chain image when shown, so tests can draw frames they never show and read any of them back
(`--shot`). The viewport is flipped (negative height): y points up as in OpenGL and the same matrices work. Two
frames are in flight; vertices, uniforms, descriptor sets, staging buffers and textures that were replaced or
deleted stay with their frame until it comes round again. Texture uploads are recorded into a command buffer of
their own, submitted just before the frame's drawing.

**The switch.** `render/gpu.cpp` sends `gpu::` and `UiBatch` to OpenGL or Vulkan (`gpu::ActiveApi()`); the app
asks it for the window's size, the swap interval and the present instead of calling SDL's OpenGL functions.

**Tested.**
* OpenGL: settings, campaign and a Modern night scene pixel-identical to the build before.
* Vulkan (RTX 5080, driver 621.47, Vulkan 1.4): skirmish screen pixel-identical to OpenGL; settings, controls and
  campaign the same apart from 1-pixel divider lines that land a row apart (the two APIs round half pixels
  differently) and the Modern choice, which is greyed out on Vulkan for now.
* On screen (a real window, the swap chain, vsync): the menus run on Vulkan, and starting a level returns to the
  menu with its message. The FPS line names the renderer that runs (`Vulkan` / `OpenGL`).

## S.2 - temporal anti-aliasing

**What it does.** Every frame the camera moves by less than a pixel (Halton 2 / 3, 8 positions). The opaque passes
write a second buffer next to the colour: how far each point moved on the screen since the last frame. After the
composite (tone curve, so the blend weighs as the eye does) the new frame is blended into the history of the earlier
ones; FSR 1's RCAS sharpens the result onto the window, or EASU upscales it first when the render scale is below 100 %.

**The motion.** The camera's own motion comes from this and the last frame's view x projection, both without the
jitter. What moves on its own carries a name from frame to frame (`DynamicDraw::motion`, `CharacterDraw::motion`,
`MotionKey` in `render/scene/scene_types.h`): a car's body, each wheel and its lights, every man, his guns and the
collector's briefcase. The renderer keeps where each was for one frame; the people drawn in batches also keep their
pose (key frames), so a walking man's legs carry their own motion. A new level or a jump starts the history again
(`Renderer::ResetHistory`).

**Against ghosts.** The history is fetched with a Catmull-Rom filter at the nearest neighbour's motion, then clipped
to the colours around the pixel now (YCoCg, mean +- the deviation; tighter while moving). About a tenth of the new
frame goes in, more where the history had to be clipped far or the point just came into view.

**Settings.** *Settings → Graphics → Smooth edges*: Temporal (default) or Multisample (the 4x MSAA as before);
`SmoothEdges = temporal | multisample` in settings.ini, `--aa temporal|msaa` for a run. Without OpenGL 4.5 or when its
shader does not build, Modern keeps the multisampling.

**Tested.**
* Classic and Modern with multisampling: pixel-identical to the build before (only the FPS line differs).
* Little Italy by day, still and with the camera gliding at 6 m/s (`--pan-speed 6,3`, new for these tests): edges as
  smooth as with 4x MSAA, textures sharper, no smearing.
* The crowded city (431 people): no trails behind walking men.
* Render scale 67 % (FSR 1 after the TAA) while panning, the strip at night in the rain with the film look, the
  settings screen in German.
* The regression run: Lua 167 / 0, missions 1, 2_1, 3_3, the first T-gun job to its end, mission 7.
