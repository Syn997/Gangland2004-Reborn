# Milestone S - the next renderer

Classic stays exactly as it is: the original's look, drawn by the OpenGL renderer. Everything here is for the
**Modern** look. Each step is tested against the step before (screenshots of the same scenes; Classic must stay
pixel-identical).

| Step | What | State |
|---|---|---|
| S.1 | The code sorted for it: subfolders per topic, shaders as GLSL files, only `render/` talks to the graphics API (`render/gpu.h`, `render/ui_batch.h`), the renderer split into its passes (`render/passes/`) | done 2026-12-11 |
| S.2 | Motion vectors and temporal anti-aliasing on OpenGL | done 2026-12-11 |
| S.3 | A Vulkan backend for Modern, next to the OpenGL one (the same GLSL, compiled to SPIR-V) | S.3a (device, frames, menus) and S.3b (the world, both looks) done 2026-12-12 |
| S.4 | DLSS, FSR and XeSS on Vulkan (they need what S.2 made: jitter, velocity, depth) | done 2026-12-12 (S.4a FSR 3.1, S.4b XeSS, S.4c DLSS) |
| S.5 | Ray-traced shadows, then reflections, then global illumination | done 2026-12-12 (S.5a shadows, S.5b reflections, S.5c global illumination) |
| Review | The Vulkan renderer looked over before it becomes the default: speed, failures, what S.3 - S.5 left | done 2026-12-12 |
| Default | Vulkan as the default renderer; ray tracing in three levels | done 2026-12-12 |

## Vulkan as the default

* *Settings → Graphics → Renderer (after restart)*: Vulkan or OpenGL, `Renderer = vulkan | opengl` in settings.ini,
  Vulkan when nothing is set. `--renderer` still wins for a run; automated runs follow the settings too.
* Where Vulkan 1.3 is missing the window is made again for OpenGL, as before. New: when Vulkan starts but the renderer
  cannot be made on it (its shaders, its targets), the renderer, the 2D layer, the device and the window go and all of
  it starts again on OpenGL. The settings screen then says "Vulkan (not available: OpenGL)".
* **Ray tracing in three levels** (`RayTracing = 0 | 1 | 2`, `--raytracing off | on | full`): Off (shadow maps), On
  (the sun's and the lamps' shadows and the reflections traced; the default) and Full (also the ambient light, S.5c's
  global illumination, while the picture is smoothed over time). Full is no longer the default: its one ray a pixel
  is smoothed only where the history holds, so whatever moves (the men above all) and the first frames after a cut
  showed a dotted pattern, and at night it costs about 4 ms on an RTX 5080. With On, GTAO shades the corners as
  without ray tracing.
* The traced shadows smoothed over time had the same pattern where a shadow moves (a walking man's on the pavement):
  one ray a pixel took a new point of the sun's disc each frame. Now two rays go to opposite sides of the disc; where
  they agree, nearly everywhere, that is the answer, and only in a half shadow six more follow. The lamps: two rays,
  two more where they disagree.
* The lost-device message now points to the Renderer setting.

**Validation.** Khronos' validation layer (built from its source, `REBORN_VK_VALIDATION=1`, its reports now in the
log) over eleven setups: the menus, Classic, Modern with TAA, MSAA, FSR 3 and DLSS, ray tracing off / on / full,
night and rain, snow, a crowd, a car, a shoot-out. Fixed:
* the frame's target was copied onto (`BlitToFrame`) without being made for it (transfer destination);
* the passes with a velocity target that a draw leaves unwritten need `independentBlend`, now switched on;
* `privateData` (Vulkan 1.3) switched on, which Streamline uses.
Left: the vertex streams and the velocity output a shader does not use (warnings only, harmless), and reports from
inside FidelityFX (a storage image's format) and Streamline (its copies' layouts), which are theirs. Pixel-identical
to before in six setups.

**Tested.**
* The settings screen in English and German at 1600 x 900 and 2560 x 1440: the new row fits.
* The fallback, forced in a test build: Vulkan starts, the renderer "fails", the game comes up on OpenGL and draws.
* The gallery's walking man with TAA: his shadow without the dots. A shot without history: the floor clean (it was
  dotted all over with global illumination).

## The review of the Vulkan renderer

Before Vulkan becomes the default it was gone through for what it does wrong or slowly.

**Measuring.** The test runs' "drawing" time on Vulkan had left out the GPU's work: `WaitIdle` did not submit what was
recorded, so it waited for nothing. `Device::Finish` now submits, waits and carries on recording. The S.5 numbers
above are therefore the CPU's alone. Two tools came in for this:
* `REBORN_VK_PROFILE=1`: GPU timestamps around each pass, the CPU's time in submit, acquire, present and waiting,
  draws and descriptor sets per frame; written to the log at the end.
* `--throughput`: a test run draws every frame without waiting for the GPU, as in play, and logs how fast frames
  follow each other ("frame intervals"); "frame recording" is the CPU's share.

**Faster recording.** The CPU took 19.5 ms to record a Modern frame by day (OpenGL: 5.3). Most of it went into
writing a descriptor set per draw (about 6900 a frame). Now:
* The uniform block is bound with a dynamic offset, so a changed block needs no new set.
* A program keeps its set within a frame while its textures stay the same.
* Each texture's material set (`uTexture`, set 2) is made once and kept until the texture goes.
* Pipelines are looked up by a hashed key, the last one first.
* The frame's uniform and vertex memory lies in video memory the CPU can write (resizable BAR) where the card has it.

The result: 14 sets written a frame, recording 7.4 ms. On the GPU, Modern by day without ray tracing takes 2.3 ms. At
night with ray tracing and TAA it takes 11.3 ms, of which global illumination is 4.2 (its lamps at the hit 1.7) and
the lamps' shadow rays 1.1. Classic draws faster than on OpenGL (1.5 ms a frame against 1.8).

**Failures.**
* A failed `vkQueueSubmit` or a lost device (driver reset) used to hang on the frame's fence. Now it is logged, a
  message (English and German) says so, and the game quits; nothing more is drawn or waited for.
* The device is made with what the upscalers ask for and ray tracing. If that fails, the upscalers' wishes go first,
  then ray tracing; before, ray tracing went first.
* The descriptor pools now reserve texel buffers (the lamps' tile lists).

**The men in rooms at night** (both renderers, Modern): the floor of a room has the room's ambient and its lamps, a
man standing on it only the lamps and the night sky's dim ambient, so he was near black. A man inside a room's box
(its building's footprint) and under its roof (the rain map), where the rooms' lamps light, now takes the room's
ambient, as by day and as the original lights them; under a tree or an awning outside nothing changes. The yellow
arrows beside the man in chapter 1's office are the game's markers.

**Tested.** See the next section's checks. The Vulkan pictures are pixel-identical to before the faster recording in
six setups (Classic and Modern, multisampled and TAA, ray tracing on and off).

## S.5 - ray tracing on Vulkan

| Step | What | Status |
|---|---|---|
| S.5a | The sun's and the lamps' shadows by ray queries | done 2026-12-12 |
| S.5b | Reflections (wet streets, puddles, car paint, glass) in place of the screen-space ones | done 2026-12-12 |
| S.5c | Global illumination (light bouncing off the street and the walls) | done 2026-12-12 |

**S.5a - shadows.** On a card with `VK_KHR_ray_query` (and acceleration structures, buffer addresses, an array of
textures indexed per hit) the device is made with them; otherwise, or if that fails, it is made as before and the
shadow maps stay. `render/backend/vk/vk_raytracing.cpp` keeps the scene:
* Each model's layer is a bottom-level acceleration structure made the first time it is drawn (one geometry per
  batch, glass left out as in the shadow maps), kept for the run in 64 MB blocks.
* Each man is posed by a compute shader (`raytrace/pose.comp`: his key frames as the crowd's vertex shader mixes
  them) and gets a structure of his own each frame; men within the shadow map's reach of the camera's target.
* The top level is made every frame from the city's opaque items as the shadow pass picks them (rooms cut open,
  ruins, lit lamps ...), the cars and the men. Instance masks: the lamps' switched heads are left out of the lamps'
  own rays.
* The geometry of cut-outs (leaves, fences) is not opaque: the shader looks up the hit's texture coordinates through
  the buffers' addresses and lets the ray through where the texture's alpha is below 0.45, as the shadow maps did.
* The programs that trace (`shaders::RayTraced`, `world/raytrace.glsl`) read the scene as descriptor set 1. The sun:
  a disc of 0.7 degrees, one ray at a new point each frame while the picture is smoothed over time (TAA or an
  upscaler averages them into soft edges), else eight on a Vogel spiral. The lamps that cast shadows: a ray to a
  point of a 12 cm sphere around the light, ending half a metre short of it (the light sits inside its fitting).
* The sun's shadow map is still drawn for the light in the air (post/volume.frag); the lamps' cubes are not.
* *Settings → Graphics → Ray tracing* (Modern look, on cards that can; on by default), `RayTracing = 1` in
  settings.ini, `--raytracing on|off` for a run.

**Tested (S.5a)** (RTX 5080, 1440p):
* Little Italy by day: every caster sharp at its foot and soft with distance - the bare tree's branches, the lamp
  posts, wires, flags, the signs; the trees' leaves let the sun through as before. Men in the crowded city cast their
  posed shadows (the shadow maps gave blobs). At night the lamps' pools as before, with the posts' and wires' shadows.
* Faster than the shadow maps (they cost draw calls: the city's map and six cube faces a lamp): drawing per frame
  4.8 ms instead of 13.3 (crowded city), 4.2 instead of 11.7 (night), 4.2 instead of 14.5 (day), panning.
* Panning with TAA and DLSS: no noise or smearing. Multisampled (no temporal smoothing): smooth by day, faint
  speckle in the lamps' half shadows at night.
* `--raytracing off`: pixel-identical to S.4; OpenGL pixel-identical; the regression run.

**S.5b - reflections.** With ray tracing on, `lit.frag` traces what a surface mirrors itself and the screen-space pass
(post/ssr.frag) gets nothing to do: car paint and glass (on every face, not only those facing the sky), wet streets
and puddles along their ripples, the water.
* One ray per pixel in a cone as wide as the surface is rough (its own roughness: the specular anti-aliasing's
  widening would blur the wet street's mirror). It sees the hit's texture (a coarser mip the farther it is) lit by
  the ambient sky and the sun, with a shadow ray of its own; lit windows and lit lamp heads glow as they are drawn.
* What the shadows do not see is in the scene for the reflections only (instance mask 8): the glass of solid items,
  see-through items and the additive glows. Those glows are never solid: the ray gathers the light of each it passes
  before the surface it ends on.
* Every geometry record now also carries the address of its positions (the model's vertex buffer, or the man's
  posed one), for the hit's face normal.

**Tested (S.5b)** (RTX 5080):
* Little Italy at night in the rain: the lamp heads, the lit windows and the city mirrored in the wet street and the
  puddles, also what is off the screen (SSR loses it at the edges). By day the taxi's paint and windscreen, the
  water at the docks mirroring the pier.
* Drawing per frame at 1440p (take a car): 10.6 ms at the 95th percentile instead of 22.3 with shadow maps and SSR.
* Multisampled (one ray, no temporal smoothing): a faint grain in the wet street.
* `--raytracing off`: pixel-identical to S.4; OpenGL pixel-identical; the regression run.

**S.5c - global illumination.** While the picture is smoothed over time (TAA or an upscaler), the outdoor ambient
light (the sky above, a fixed share of it from the ground below) is traced instead: one ray a pixel a frame, spread
as a surface takes light in (cosine-weighted). Where it meets something within 60 m that surface gives back its light
as a reflection ray sees it - its texture lit by the sky, the sun (with its shadow ray), the street lamps of the
pixel's tile (`RayLampsAt`, without their shadows), and lit windows and glows; where it leaves, the sky's light.
* So the shade under trees, awnings and in narrow streets darkens where the sky is hidden, the walls facing a sunlit
  street or a lamp's pool take its light, the corners get their contact shadow. The screen-space occlusion (GTAO) is
  left out then: the rays occlude already. The reflections now see the lamps' pools too.
* Multisampled (no temporal smoothing) one ray leaves a pattern: there the ambient stays as before, with GTAO.
* Rooms keep their own ambient light.

**Tested (S.5c)** (RTX 5080, 1440p, TAA):
* Little Italy by day: the open streets and roofs unchanged, the shade under the trees and the buildings' shadow sides
  darker and grounded, contact shadows at the walls' feet; no noise with TAA or DLSS. At night the shops' steps and
  walls and the phone booths beside the lamps lit by the pavement's light.
* Drawing per frame at the 95th percentile: 7.5 ms instead of 5.8 (day), 6.7 instead of 6.4 (night), 4.5 instead of
  4.4 (crowded city). (The CPU's time only, see the review above.)
* Multisampled: as S.5b (3 pixels differ by one step); `--raytracing off`: pixel-identical to S.4; OpenGL
  pixel-identical; the regression run.

## S.4 - the GPU makers' upscalers on Vulkan

**The plan.** One small interface (`render/upscale/upscaler.h`) and one class per upscaler. It takes the place of
Reborn's TAA / EASU / RCAS: the composite (tone mapped), the depth and the velocity at the scene's size go in, the
smoothed picture at the window's size comes out and is copied onto the frame. Each one's library is loaded at run time
from the exe's folder; without it the choice is not offered, and if it fails Reborn's TAA does the frame.

| Step | What | Library | Status |
|---|---|---|---|
| S.4a | AMD FSR 3.1 | `amd_fidelityfx_vk.dll`, built from the MIT source of the FidelityFX SDK 1.1.4 (`tools/build_fsr3.ps1`); shipped with the release | done 2026-12-12 |
| S.4b | Intel XeSS | `libxess.dll` (Intel's, binary only; headers MIT): used when the player puts it next to the exe, never shipped | done 2026-12-12 |
| S.4c | NVIDIA DLSS through Streamline | the `sl.*` DLLs and `nvngx_dlss.dll` (NVIDIA's, binary only; Streamline's headers MIT): the same | done 2026-12-12 |

Reborn is GPL-3.0: it ships only what is built from open source. XeSS and DLSS come as closed DLLs, so Reborn can use
them when they are there but does not carry them.

**S.4a - FSR 3.1.** `render/upscale/fsr3_upscaler.cpp` loads the DLL with `SDL_LoadObject` and takes the FidelityFX
API's five functions (`ffxCreateContext` ...). The context is made on Reborn's device for the scene and window sizes
(again when either changes, after `vkDeviceWaitIdle`). Each frame `Device::BeginExternal` ends the pass that runs and
hands over the frame's command buffer; the inputs are moved to `SHADER_READ_ONLY`, the output (RGBA16F with the
storage bit) to `GENERAL`, which is what FidelityFX is told they are in and leaves them in.
* Jitter: the camera's offset in pixels, `(halton2 - 0.5, halton3 - 0.5)`, with as many positions as FSR asks for at
  the ratio (`ffxQueryDescUpscaleGetJitterPhaseCount`: 8 at 100 %, 18 at 67 %). The device's targets keep OpenGL's
  rows (row 0 at the bottom), which FSR reads as rows going down; jitter and motion are both in those rows, so neither
  is flipped.
* Motion: Reborn's velocity is (now - then) in UV; FSR wants (then - now) in pixels: `motionVectorScale = -size`.
* Depth: 0 near, 1 far, finite. Near, far and the vertical field of view are read back from the projection.
* Colour: the composite after the tone curve (`FFX_UPSCALE_ENABLE_NON_LINEAR_COLORSPACE`); FSR's own RCAS at 0.6,
  as crisp as Reborn's TAA + RCAS.
* FidelityFX asks for `vkGetBufferMemoryRequirements2KHR`; the device is Vulkan 1.3 and has it in its core as
  `vkGetBufferMemoryRequirements2`, the extension is not switched on. The procedure lookup Reborn hands over falls
  back to the core name for `...KHR` names.
* The device switches on what FidelityFX's shaders assume when the card has it (16-bit types, subgroup size control,
  storage images without format).

**Settings.** *Settings → Graphics → Smooth edges* now cycles Temporal, FSR 3, DLSS and XeSS (Vulkan, each when its DLLs
are there and the card can), Multisample; `SmoothEdges = fsr3 | dlss | xess` in settings.ini, `--aa fsr3 | dlss | xess`
for a run. The render scale
(*Render scale*, no longer labelled FSR) works with them as with FSR 1.

**Tested** (RTX 5080, Vulkan; the automated runs draw 30 frames before the shot with `--shot-every`, so the history
fills - with only the last two frames drawn, as the plain `--seconds` run does, no temporal method can show detail):
* Little Italy by day, 67 %: about as sharp as TAA + EASU + RCAS. Gliding at 6 m/s: clean; with the motion's sign
  flipped it smears (so the sign is right); with each jitter sign flipped the still picture gets softer.
* 100 % (FSR 3 as anti-aliasing only), the night with rain and the film look at 1440p, the restaurant shootout at
  67 % in 1440p (tracers, smoke, muzzle flashes): no artefacts.
* Without the DLL or on OpenGL the choice is not offered; a settings.ini asking for it falls back to Reborn's TAA.
* OpenGL pixel-identical to the build before (day classic, day modern TAA, night film MSAA rain, settings).
* The regression run: Lua 167 / 0, missions 1, 2_1, 3_3, the first T-gun job to its end, mission 7.
* `tools/build_fsr3.ps1` from a clean checkout (VS 2026 here; the release runs it with VS 2022). The SDK's shader
  compiler writes about 150 characters deep, so its work folder must be short (`build\ffx` in the repository).

**S.4b - XeSS.** `render/upscale/xess_upscaler.cpp`. XeSS needs extensions and features that only the instance
and device being made can switch on (`VK_EXT_mutable_descriptor_type`, storage writes without format, and 8-bit
integers and dot products where the card has them). So `libxess.dll` is loaded as the instance is made, and
`vk::Device` asks `render/upscale/vk_requirements.h` for what to add: XeSS's instance extensions, then its device
extensions and its features patched into the device's feature chain. If the device cannot be made with them, it is
made again without, and XeSS is not offered.
* The context is made for the window's size and the preset whose ratio matches the render scale: 100 % AA, 77 %
  Ultra Quality Plus (1.3), 67 % Ultra Quality (1.5), 59 % Quality (1.7), 50 % Balanced (2.0).
* The inputs as for FSR 3 (`XESS_INIT_FLAG_LDR_INPUT_COLOR`: the composite is tone mapped); the motion scale is set
  every frame (`xessSetVelocityScale(-width, -height)`); jitter phases 8 x the area ratio, as Intel's guide asks.
* XeSS does no synchronisation of its own; the device's layout changes are full barriers (all stages).
* It does not sharpen: Reborn's RCAS follows, as after its own TAA.

**Tested (S.4b)** (RTX 5080, XeSS 2.0.2 through its DP4a path):
* Little Italy, 67 %, still: as sharp as Reborn's TAA + EASU + RCAS (edge measure 9.1 against 8.5); each jitter sign
  flipped makes it softer (5.5), the motion's sign flipped smears while gliding (3.5 against 7.1).
* FSR 3 with XeSS's extensions on the device: bit-identical to before. Without `libxess.dll`: the device is made as
  before and a settings.ini asking for XeSS gets Reborn's TAA.
* The settings menu cycles Temporal, FSR 3, XeSS, Multisample. OpenGL pixel-identical apart from the render scale's
  label.

**S.4c - DLSS.** `render/upscale/dlss_upscaler.cpp`, through NVIDIA's Streamline 2.14 (the way NVIDIA has DLSS used).
When `sl.interposer.dll`, `sl.common.dll`, `sl.dlss.dll` and `nvngx_dlss.dll` are all next to the exe, the
interposer's NVIDIA signature is checked, Streamline is started (DLSS only, manual hooking, no downloads, resources
tagged per frame) and Vulkan's functions are taken from it: `vk_requirements.h` gives the device the loader entry,
tells Streamline's DLSS check the device once it is made, and shuts Streamline down before the device goes. DLSS is
offered when `slIsFeatureSupported` says the card has it.
* Mode by the render scale: 100 % DLAA, 67 % Quality, 58 % Balanced, 50 % Performance, below that Ultra Performance.
* Each frame: a frame token, the camera's constants (the view and projection without jitter, the previous frame's
  view-projection for `clipToPrevClip`, jitter and motion scale as for FSR 3: pixels, `-1` per pixel of motion), the
  options, then the four resources tagged (colour, depth and motion at the scene's size, output at the window's)
  and `slEvaluateFeature` on the frame's command buffer.
* The colour is the tone-mapped composite (`colorBuffersHDR = false`). DLSS does not sharpen: Reborn's RCAS follows.
* With the DLLs present, Vulkan always goes through the interposer, whichever method is chosen.

**Tested (S.4c)** (RTX 5080, Streamline 2.14.16):
* Little Italy, 67 % at 1080p (1286 x 724 to 1920 x 1080, Quality): the sharpest of all (edge measure 10.9 with
  RCAS, 7.2 without); each jitter sign flipped makes it softer (9.7, 9.5); gliding 9.2, the motion's sign flipped
  8.8 with smears. The restaurant shootout at 67 % in 1440p: clean.
* FSR 3, XeSS and TAA through the interposer: bit-identical to before. Without the DLLs DLSS is not offered.
* OpenGL pixel-identical; the regression run as for S.4a.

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
| b8 | Modern: the lamps' shadow cubes, the tiles' light lists; its post: occlusion, light in the air, composite, TAA (velocity, colour masks), FSR 1; Classic's 4x multisampling | OpenGL pixel-identical; Vulkan Modern vs OpenGL Modern | done |
| b9 | Portraits and the shop's model pictures | Vulkan vs OpenGL | done |

**One frame for both.** `Renderer::Draw` draws on both APIs; what differs is in a few branches (the device's
passes where OpenGL binds framebuffers, matrices with Vulkan's depth range) and in `renderer_vk.cpp` (the
programs and targets at the start, the sun's shadow map).

**Targets** (`render/backend/vk/vk_targets.cpp`). Colour and depth targets of any format, multisampled ones
resolved as their pass ends, a depth cube array drawn one face at a time (the lamps' shadows). A target pass
draws into up to two colour targets and a depth target; the frame's pass (or its scene) goes on where it was
afterwards. Its viewport is not flipped: rows come out as OpenGL's render to texture, so the post passes read them
with the same texture coordinates, and `gl_FragCoord` counts from the bottom as on OpenGL (the tiles' light lists,
FSR). What faces the camera turns round with the flip, so a pipeline knows whether its pass is flipped
(`gl_FrontFacing`, which turns the normals of the two-sided data). The post's last pass draws into a picture of
the window's size that is copied onto the frame (the interface is drawn after it).

**Light lists.** The tiles' lists are new texel buffers each frame (the last frame's are deleted once it is done).

**Tested** (1920 x 1080, mean difference per pixel of 255, Vulkan vs OpenGL): Modern by day with TAA 2.3 (the
history of the first frames), Cinematic at night with rain and 4x multisampling 0.39, Render scale 67 % (FSR 1)
2.1 / 0.45, the restaurant shootout in Modern 0.34, a skirmish's HUD in Modern at 2560 x 1440 0.36, the HUD's
portrait 0.005. Classic with 4x multisampling on Vulkan too. OpenGL pixel-identical in every case (day, Modern TAA,
night film MSAA rain, menu, men in Classic and Modern, the shootout, the skirmish's HUD).

**Left for later.** Vulkan spends more of the processor per draw than OpenGL (a descriptor set each draw): Modern's
~9000 draws (the lamps' shadow cubes) take ~16 ms to record against ~6 ms; pipelines are made when first needed
(a hitch of 80 - 160 ms in the first frames; a pipeline cache on disk would keep them).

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
