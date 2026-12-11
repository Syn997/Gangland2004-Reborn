# Milestone S - the next renderer

Classic stays exactly as it is: the original's look, drawn by the OpenGL renderer. Everything here is for the
**Modern** look. Each step is tested against the step before (screenshots of the same scenes; Classic must stay
pixel-identical).

| Step | What | State |
|---|---|---|
| S.1 | The code sorted for it: subfolders per topic, shaders as GLSL files, only `render/` talks to the graphics API (`render/gpu.h`, `render/ui_batch.h`), the renderer split into its passes (`render/passes/`) | done 2026-12-11 |
| S.2 | Motion vectors and temporal anti-aliasing on OpenGL | done 2026-12-11 |
| S.3 | A Vulkan backend for Modern, next to the OpenGL one (the same GLSL, compiled to SPIR-V) | next |
| S.4 | DLSS, FSR and XeSS on Vulkan (they need what S.2 made: jitter, velocity, depth) | |
| S.5 | Ray-traced shadows, then reflections, then global illumination | |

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
