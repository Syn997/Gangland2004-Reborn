# Milestone V - new character models (plan, 2026-12-12)

The original's people have 300 - 850 vertices and one small texture each. Reborn already draws them rounder
(`game/characters/character_smooth.h`, setting SmoothCharacters), but that adds no detail: faces, hands and
clothes stay as coarse as the 2004 models. V makes it possible to **replace a character's model by a detailed
one that plays all of the original's animations**, and delivers the tools to make such models.

Ground rules as for Q and T:

* The original stays the default and untouched; a replacement model is a **mod** (docs/modding.md) and can be
  switched off (Settings - Graphics - "Character models: Original / Replaced").
* **No game content in the repository or a release**: skeletons are computed on the player's PC from their own
  copy and cached in `Reborn/cache/`; exports of the original's models are a developer / modder tool and never
  committed. Models made from the original's art are the modder's business, not the repo's.
* Each package is delivered and tested on its own, warning-free, on Vulkan (the default) and OpenGL.
* Say "Ghidra" where the original's code was looked at; nothing in V needs it so far.

Order (the user, 2026-12-12): **V comes before T and U.** It touches the character loader and the two character shaders, nothing in
the game rules. **Do V.0 - V.3 first; V.4 onwards only after the user has seen V.3's result.**

## Why a skeleton has to be recovered

Characters are vertex animated (docs/formats.md "VTA vertex animation"): every key frame stores the position of
every vertex of *that* model. There are no bones in the files. A different mesh therefore cannot play them.

What the data holds (measured 2026-12-12 from animation.lfm / models.lfm):

| | |
|---|---|
| character folders with animations | 71 |
| clips (`.vta`) | 1651 |
| key frames in all | 31 645 (19 a clip on average) |
| stored positions a model | 84 - 615 (the clone map's count; model vertices 300 - 850) |
| HERO (hero_0) | 93 clips, 1784 key frames, 469 stored positions |

The animations were clearly made with a skeleton and baked: a first, crude test (rigid parts only, no blending,
Python, every 10th frame) already reproduces them closely:

| model | parts | RMS error | 95 % of vertices below | worst vertex |
|---|---|---|---|---|
| hero_0 | 24 | 12.6 mm | 24.5 mm | 43.9 mm |
| hero_0 | 32 | 11.1 mm | 21.7 mm | 43.6 mm |
| gunman | 24 | 12.5 mm | 27.9 mm | 48.7 mm |
| lawyer (long coat) | 32 | 16.4 mm | 33.6 mm | 75.8 mm |
| civilian_female | 32 | 10.8 mm | 20.1 mm | 64.8 mm |

(The men are 1.8 - 1.96 m tall.) With blended weights the usual gain is a factor 3 - 5, so the target below is
realistic. Coats, skirts and hair are the hard parts; they get extra bones.

## The idea in one paragraph

From a model's clone map and all its clips, compute **bones** (one rigid transform per bone and key frame) and
**weights** (each stored position follows up to 4 bones) so that skinning the rest pose reproduces every key
frame. This is "smooth skinning decomposition with rigid bones" (Le & Deng, SIGGRAPH Asia 2012; read the paper,
the method is public). A new mesh that stands in the same rest pose gets its weights **copied from the nearest
surface of the original mesh**, so nobody has to rig or animate anything: any detailed mesh of the same figure
in the same pose plays all 93 clips at once.

## V.0 Facts to settle first (half a day, no engine code)

**Done 2026-12-12** - answers under "Findings" (measured with V.1's `--skeleton-test`, which prints them per type).

Write the answers into this file under "Findings".

1. **The rest pose**: is the `.mmo`'s pose a T / A pose or a frame of an animation? Check HERO, GUNMAN, LAWYER,
   CIVILIAN_FEMALE with `--model-info` and a gallery shot of the bare `.mmo` (a scenario key or a quick debug
   draw). Decomposition does not care, but V.5's modelling does (a T / A pose is what tools expect).
2. **Clips that do not fit**: the loader already skips clips whose position count differs from the clone map
   (`animation ... does not match`). List them for all 74 types (log of scenario 07_gallery).
3. **What shares a skeleton**: hero_0 / hero_1 / hero_2 and the bosses have the same clips on different
   meshes? Compare clip lists and position counts. Shared rigs would be a bonus, not a requirement.
4. **The hand sockets** (material `socket`, two free triangles, character_library.h): confirm each follows one
   hand rigidly (error of a single rigid transform over all frames below 1 mm).
5. **Shadow models** (`*_shadow.mmo` + their own `.vta`, formats.md "Character shadows"): unused by Reborn's
   Modern look (the men cast into the shadow map / are ray traced). Confirm Classic does not need them for a
   replaced model either, or note what it needs.

## V.1 The decomposition (`src/formats/skin_decomposition.{h,cpp}`, no engine dependencies)

**Done 2026-12-12**, with three changes to the plan below (why: "Findings", V.1): the rest pose is solved too, the
sockets get bones of their own only where their triangle is rigid, and up to 64 bones. 70 of 74 types meet the
acceptance; the 4 that do not (3 rigs) are 33 - 38 mm off in their worst frame, at RMS <= 2.4 mm.

```cpp
struct SkinBone   { int parent = -1; float restPosition[3]; };               // joint, model space
struct SkinPose   { float rotation[4]; float translation[3]; };              // of one bone in one key frame
struct RecoveredSkin {
    std::vector<SkinBone> bones;
    std::vector<uint8_t>  boneIndex;      // stored positions x 4
    std::vector<float>    boneWeight;     // stored positions x 4, sum 1
    std::vector<SkinPose> poses;          // key frames x bones (in the order the clips were given)
    float rmsError = 0, maxError = 0;     // metres, over every position and key frame
};
bool DecomposeSkin(const float* rest, size_t positions, const std::vector<const float*>& keyFrames,
                   const SkinOptions& options, RecoveredSkin& out);
```

Input: the **stored** positions (the clone map's, not the model's vertices) of the rest pose and of every key
frame of every clip of the type. Steps:

1. **Start**: k-means over the positions' paths (each position's coordinates through a sample of ~200 frames,
   relative to the rest pose) into `options.bones` clusters (start 24); fit a rigid transform per cluster and
   frame (Kabsch with the SVD of a 3 x 3 matrix; write a small Jacobi SVD, no library).
2. **Alternate** up to 20 rounds or until the error drops less than 1 % a round:
   * weights: per position a non-negative least squares over its 4 best bones, weights sum to 1;
   * bones: per bone and frame the weighted rigid fit of the residual (the paper's section 4.2);
   * a bone with fewer than 4 positions is moved to the region with the largest error.
3. **More bones where needed**: while the RMS error is above `options.targetRms` (default 4 mm) and there are
   fewer than `options.maxBones` (48): split the bone with the largest summed error, run step 2 again.
4. **Hierarchy** (needed for the export and for sane editing, not for playback): bones are neighbours when
   positions share weight between them; build the minimum spanning tree over "how rigidly the joint holds"
   (for two bones the point that moves least differently under both through all frames - a 3 x 3 linear least
   squares - and its residual), root = the bone containing the model's centre at hip height. The joint point is
   the child's `restPosition`.
5. The sockets' positions are forced onto a single bone each (weight 1) so weapons do not wobble.

Must be deterministic (fixed seeds) and fast: HERO (469 x 1784 frames) in under 3 s in a Release build;
frames can be subsampled for steps 1 - 3 (every 4th) and all frames solved once at the end.

**Accept** (`--skeleton-test [TYPE]`, a new command line test next to `--lua-test`; prints a table for one or
all types, needs no window): every type RMS <= 5 mm and worst vertex <= 30 mm; the ten types with the worst
error are listed in "Findings" with what part of them it is (coat tail, hair ...).

## V.2 The cache and the skinned path on the CPU (still the original mesh)

**Done 2026-12-12.** `GetCharacterSkin` / `CharacterType::Skin()` (computed or read from `cache/skins/<TYPE>.skin`
next to the exe), `CharacterLibrary::GetSkinned(id)` (the twin whose key frames are baked from the skin; its
weapon sockets are skinned too), `[Gallery] Skinned = 1`, `Weapons = 1`, `Animation = walk, run, shoot, attack, die`
(a list; a word that is no state picks the first state starting with it; `rest` = the rest pose) and
`scenarios/15_skin_test.ini`. Tested: see "Findings", V.2.

* `game/characters/character_skin.{h,cpp}`: `const RecoveredSkin* CharacterType::Skin()` computes on first
  use and stores `Reborn/cache/skins/<type>.skin` (a version number, a hash of the `.mmo`, `.mmc` and every
  clip's size and first bytes; a stale or broken file is rebuilt). Nothing is computed for types that do not
  need it (V.3's test, V.4's replaced models).
* A test mode that proves the whole chain without new art: `[Gallery] Skinned = 1` (gallery_mode.cpp) draws
  each type twice side by side - the original vertex animation and the **same mesh driven by the recovered
  skin**, baked into ordinary morph frames by the loader (so the renderer is untouched in this package).
* **Accept**: scenario `scenarios/15_skin_test.ini` (gallery, HERO, GUNMAN, LAWYER, CIVILIAN_FEMALE, BOUNCER,
  walk / run / a shooting clip / die); captures with `--shot-from 2 --shot-every 0.0334` show no visible
  difference between the pairs at the play camera and none worth naming in the close-up; weapons sit in the
  hands as before.

## V.3 Export for modellers (`--export-character TYPE out.glb`)

**Done 2026-12-12.** `GanglandReborn.exe --game <folder> --export-character HERO out/hero.glb [--embed-textures]`
(`src/app/tools/character_export.cpp`). Without `--embed-textures` the textures (clothing variant 0) are written
as `<texture>.png` next to the file and referenced by name. A socket that stretches (V.0) gets an extra joint
`hand_r` / `hand_l` fitted rigidly per frame under its socket's bone, so every type has both hand joints.
Tested: see "Findings", V.3.

A glTF 2.0 binary written by a small writer of our own (`src/app/tools/character_export.cpp`; JSON + one
buffer, no library): the original mesh in its rest pose with its texture **referenced by name, not embedded
unless `--embed-textures`**, the skeleton (joints named `bone_00` ... and `hand_r` / `hand_l` for the socket
bones), the weights, and every clip as a glTF animation named after its character.ini state. Plus
`out_front.png` / `out_side.png`: the rest pose rendered from the front and the side (the input pictures for
V.5).

* **Accept**: the file opens in Blender 4.x (File - Import - glTF) with the armature, and the clips play there
  looking like the game. This is the point where the user looks at the result and decides on V.4 - V.6.

## V.4 Replaced models in the game

**The mod's files** (docs/modding.md gets a section):

```
Reborn/mods/<Mod>/characters/<TYPE>/
    model.glb            the new mesh in the original's rest pose; with or without a skin
    character.ini        optional: [Model] Scale, TextureVariants = 4, PoorVariants = 2, Sockets = keep
    skin_00.png ...      one albedo per clothing variant (as NumTextures / NumPoorTextures of the original:
                         skin_NN.png, skin_poor_NN.png); optional normal_NN.png, later
```

* **Reading glTF**: `cgltf` (one header, MIT) into `src/third_party/cgltf/`, its licence into `src/licenses/`
  and the README's list. Only meshes, skins and materials' base colour texture names are read.
* **Weights**: a `model.glb` that carries joints named as V.3 exported them is used as it is. One without a
  skin gets its weights **from the original**: for each new vertex the closest point on the original rest mesh
  (a triangle and barycentric coordinates; brute force is fine, done once and cached), weights = the corners'
  weights blended, the 4 largest kept and normalised. Vertices farther than 5 cm from the original's surface
  are logged (a count and the worst) so the modder sees a pose that does not match.
* **Sockets**: the original's socket triangles are kept and skinned on the CPU (6 vertices), so
  `CharacterType::HandTransform` works unchanged.
* **Animation data**: per type one buffer `key frames x bones x 12 floats` (3 x 4 matrices, bone-to-model times
  the inverse rest matrix); `CharacterAnimation` gets the same `firstFrame / keyTimes` as today. The two key
  frames around a moment are blended per bone on the GPU (a matrix lerp is enough between neighbouring key
  frames 1/25 s apart; renormalise the normal).
* **Renderer** (the only package that touches it; coordinate with whoever works there): `MorphMesh` gets
  `skinned`, a buffer of `{position, normal, uv, 4 indices, 4 weights}` and the bone buffer as a texel buffer
  (as `frameTexture` today). New vertex shaders `character_skinned.vert`, `crowd_skinned.vert` and their
  shadow / point-shadow twins next to the existing ones (`src/render/shaders/world`, `.../shadow`), sharing
  the fragment shaders. Same instancing as the crowd path (per man: bone frame A, B, lerp, the crossfade
  pair). Motion vectors: the previous frame's pose the same way as `mPrevCharacters` does for morphs. Ray
  tracing (`mRayManGeometry`, renderer_vk.cpp): the skinned positions written per man as today's morphed ones,
  or by a compute pass; whichever the existing morph path does, do the same.
* **Level of detail**: a replaced model above ~8000 triangles is drawn as the original (smoothed) mesh when
  it covers fewer than ~120 pixels in height; the switch is per man and uses the same animation times. The
  crowded-city scenario (14) must not get slower by more than 10 % with one replaced type everywhere.
* **Portraits** (`PortraitDraw`) and the Classic look draw replaced models too.
* **Accept**: a stand-in replacement made *without any art*: the original HERO mesh subdivided twice (the
  code of character_smooth.h run offline through V.3's export, or Blender's subdivision modifier) dropped in
  as `model.glb` **without a skin**, texture = the original's. It must look like the smoothed HERO in every
  clip, hold weapons right, cast shadows, show in the portrait, work in ray tracing and on OpenGL; setting
  "Character models" switches between both without restart of the level's logic (types reload).

## V.5 Making the models (a guide and one real example, the user's decision how far)

`docs/character_models.md`, a how-to for modders, with both roads:

* **By hand / artist**: import V.3's `.glb` into Blender, model over it, weights by Data Transfer from the
  original (or none at all - V.4 copies them), export `.glb`.
* **Generated**: V.3's front / side pictures (optionally redrawn at high resolution first) into an
  image-to-3D tool; the result scaled and posed onto the original in Blender (it must overlap the original's
  rest pose: that is the one manual step), decimated to 5 - 15 k triangles, exported without a skin. Tools
  and their licences are the modder's choice; the guide names none as required.
* One example made and judged with the user: HERO. Shown close up and at the play camera next to the
  original, in the walk, a shooting clip and the death. **The user decides after this example** whether the
  remaining ~70 figures are worth doing, by whom, and in what order (suggested: the four bosses and the
  hero's family, then the gang's men, then townsfolk; townsfolk share few meshes, so each is its own job).

## V.6 Later, only if V.5 convinces

* Normal and roughness maps for replaced models (lit.frag has no per-character normal map yet).
* Blending between clips on bones instead of the crossfade of positions; looking at a target with the head
  bone; ragdoll-like deaths. None of these is needed for the goal of V.

## Risks and how they are handled

| Risk | Handling |
|---|---|
| Loose parts (coat tails, skirts, hair, the briefcase) do not fit rigid bones | extra bones where the error is (V.1 step 3); the acceptance numbers are per type, and a type that fails stays on its original model |
| The rest pose is an awkward pose for modelling | V.0 item 1; if so, V.3 also exports a chosen clip frame as "model pose" and V.4 accepts models in that pose (weights are copied in that pose instead) |
| Weight copying smears near armpits / between the legs | nearest point is searched only among triangles whose normal faces the new vertex's normal within 90 degrees; V.4's log shows outliers |
| Memory | bones are tiny (HERO: 1784 frames x 32 bones x 48 bytes = 2.7 MB, against 60 MB of smoothed morph frames); a detailed mesh is stored once |
| The renderer is being worked on by someone else | V.0 - V.3 touch no renderer file; V.4's renderer part is agreed with that session first |

## Findings

### V.0 (2026-12-12)

Measured over the clips each type's character.ini plays (`--skeleton-test`, the log has a block per type). The
plan's "93 clips, 1784 key frames" for HERO counted every `.vta` in the folder; the character.ini plays 39 of
them with 740 key frames (HERO_1 39 / 696, HERO_2 37 / 666, SONNY 37 / 711). The decomposition uses the played ones.

1. **The rest pose is a T or A pose, never a frame of an animation.** The nearest key frame of any clip is 200 -
   500 mm RMS away for every type. The hand sockets in the rest pose: 35 types at 72 - 82 % of the height and
   47 - 61 % of it out from the middle (a T pose, arms level: HERO, SONNY, ROMANO, ANGELO, the bosses, COP,
   STREETCOP, BOUNCER ...), the others at 50 - 69 % and 31 - 45 % out (an A pose: GUNMAN, HENCHMAN, LAWYER,
   CIVILIAN_FEMALE, CIVILIAN_MALE, FBI_AGENT ...). Several stand with the legs spread wide (feet up to 0.5 m out,
   0.1 m up: HENCHMAN, HOODLUM, NINJA, BAZOOKAUNIT, NPCBOSS). Good for modelling (V.5): the pose tools expect.
2. **Clips that do not fit: none.** Every clip any character.ini names has the clone map's position count (the
   loader's "does not match" never fires for the 74 types; `--skeleton-test` lists them as "clip does not match").
3. **Shared rigs: hardly.** 13 groups of ids play the same clip files, but 12 of them are the same model under two
   or three ids (HERO / MARIO, COP / CHIEFOFPOLICE, STREETCOP / FAKECOP / TEST_GUY, BOUNCER / LOANSHARK,
   DANCER / PROSTITUTE ...). Only NINJA and SUPERNINJA put the same clips on two meshes (ninja.mmo / ninja_elite.mmo,
   281 positions each). hero_0 / hero_1 / hero_2 have their own clip folders and position counts (469 / 465 / 505),
   ANGELO plays romanno's clips and ROMANO angelo's. So: one skin per type (cached per id; the duplicates cost 1 s).
4. **The hand sockets are not all rigid.** Of 129 socket triangles (74 types; a few have one or none), 61 keep their
   shape within 4.5 mm (edges change 0.07 - 4.5 mm; a rigid transform of their own fits them within 2.7 mm, HERO
   2.1 / 2.7 mm) - not the hoped-for 1 mm, but far below what a weapon shows. The other 68 stretch by 6 - 66 mm
   (LAWYER 35 / 66 mm, GUNMAN 42 / 25 mm): their corners follow different parts of the hand. A weapon built from
   such a triangle (`HandTransform`) turns a little with the stretch in the original too. Consequence: a rigid
   socket gets a bone of its own (`hand_r` / `hand_l` in V.3); a stretching one is skinned like any position (the
   game keeps using the triangle's positions, so the weapon moves exactly as before).
5. **Shadow models are not needed.** Reborn never reads `shadowfile` (72 of 74 types name one: a shared
   shadow.mmo / shadow_woman.mmo or their own `*_shadow.mmo`). Both looks, Classic and Modern, draw the characters'
   own meshes into the sun's shadow map (render/passes/shadows.cpp, renderer_vk.cpp: `mCharacterShadowProgram`,
   the crowd variant; the point lights the same) and ray tracing uses the morphed mesh. A replaced model therefore
   casts its shadow through the same path, nothing else is needed for Classic.

### V.1 (2026-12-12)

`--skeleton-test` over all 74 types (Release build): **all RMS <= 3.3 mm (median 1.4 mm), 70
types with the worst vertex <= 30 mm**, 24 - 63 bones, 0.1 - 1.9 s a type, 35 s for all. HERO: 469 positions x 740
key frames, 52 bones, RMS 0.83 mm, worst 22.9 mm, 1.4 s. Deterministic (two runs write identical cache files).

What it took beyond the plan's steps:

* **The rest pose is solved too.** Some positions of a model's rest pose are not where the animations' rig had
  them: BAZOOKAUNIT's #170 sits 9 cm off, LOANSHARK (the bouncer's clips on its own mesh) up to 14 cm, GUNMAN's coat
  tail 6 cm. With the model's rest pose these were 100 - 270 mm off in every frame of every clip, whatever the
  bones. Each round now also solves each position's rest location from its bones (3 x 3 least squares over the
  frames, pulled 1 % towards the model's), so `RecoveredSkin::rest` is the pose to skin. 0 - 177 positions a type
  move by more than 1 cm (SUPERBOUNCER's whole mesh is a little off), the most 15 cm.
* **Weights among the bones that fit, not the nearest.** Candidates by rest-pose distance let positions stick to
  wrong bones (worst vertices of 100 - 200 mm); the 10 bones whose motion alone predicts the position best (ranked
  on 200 frames) are tried, every subset of up to 4 solved exactly (non-negative, sum 1).
* **Steps 1 - 3 on every 4th frame, then all of step 2 and 3 again on all frames.** Weights fitted to every 4th
  frame were up to 105 mm off in the frames between (HERO) - the key frames are 2 - 5 frame numbers apart and the
  poses change a lot between them.
* **Bones added for the worst vertex too**, not only for the RMS (target RMS 4 mm and worst 25 mm on the solved
  frames), up to **64 bones** (48 left GUNMAN, COP, NINJA, BOMBER, STREETGIRL at 34 - 38 mm). The best state of all
  rounds and splits is kept (a round can make things worse: STOREMANAGER ended at 15 mm RMS without that).
* The hierarchy (step 4) and everything else as planned.

The ten worst types (worst vertex in its worst key frame; RMS over every position and key frame):

| type | RMS mm | worst mm | bones | where | clip of the worst frame |
|---|---|---|---|---|---|
| HERO_2 (= MARIO_2) | 1.77 | 37.8 | 63 | left shoulder | shootmachinegun: the whole clip 6.6 mm RMS - its 3 key frames do not fit the other clips' weights (made with a different skin?) |
| STOREMANAGER | 2.32 | 33.0 | 55 | belly / apron front | die (33.0), run (30.4: coat tail) |
| HENCHMAN | 1.52 | 32.8 | 44 | left foot (toes) | run |
| NINJA (= SUPERNINJA) | 2.08 | 26.9 | 63 | left foot | - |
| CONSTRUCTION_WORKER | 2.43 | 24.9 | 29 | belly / coat front | - |
| NPCBOSS | 1.99 | 24.9 | 49 | right lower leg | - |
| HOODLUM | 1.16 | 24.8 | 27 | right foot | - |
| STREETGIRL | 0.47 | 24.8 | 59 | left foot | - |
| INFILTRATOR | 2.22 | 24.7 | 38 | coat front, left thigh | - |
| SONNY | 0.98 | 24.7 | 26 | right forearm | - |

(Ids that share a model - MARIO_2, SUPERNINJA, CONSTRUCTIONWORKER, ... - are listed once. Every other type: worst
<= 24.4 mm.)

The four failing types (3 rigs) are off by 33 - 38 mm only in single key frames of single clips (toes in a run, a
coat in a fall, HERO_2's machine gun clip), RMS <= 2.4 mm. By the plan's rule they stay on their original model for
V.4 unless the user accepts them; V.2's side-by-side test is where to judge whether 3 - 4 cm on a toe in one frame
is visible at all.

### V.2 (2026-12-12)

* **Cache.** First start of scenario 15 computes the five skins in 5.0 s in all (HERO 2.0 s, GUNMAN 1.1 s, LAWYER
  0.9 s, CIVILIAN_FEMALE 0.7 s, BOUNCER 0.5 s; the load screen waits), later starts read them ("Skin HERO: from the
  cache"). A file is 0.1 - 1.4 MB (all 74: 19 MB); it holds a version, the hash of the model, clone map and every
  clip (size and first 4 KB) and is rebuilt when any differs or it does not read back whole. Scenario 07 (the plain
  gallery) computes nothing.
* **Side by side** (`scenarios/15_skin_test.ini`, 2560x1440, Vulkan and OpenGL, captures with `--shot-from S-0.3
  --shot-every 0.0334`, at the play camera (17 m) and close (8 m, `--cam 208.1,146,0,0.35,8` and two more)): walk,
  run, shoot2handgun (HERO with two pistols, GUNMAN), the lawyer's briefcase blow, die (HERO falling flat, GUNMAN on
  his knees, CIVILIAN_FEMALE, BOUNCER): **no difference visible between any pair at either distance**; the pistols
  sit in the same place in both hands of both twins, the lawyer's briefcase (part of his mesh) swings the same.
  Vulkan and OpenGL draw the same. The rest pose (`Animation = rest`): the twin stands in the recovered rest pose,
  indistinguishable from the model's T / A pose.
* What the side by side cannot show: the largest errors are single key frames of single clips (V.1's table:
  feet in a run, HERO_2's machine gun clip), none of the five test types is among the four that miss 30 mm.

### V.3 (2026-12-12)

* **Export.** HERO: 635 vertices, 922 triangles, 52 joints (`hand_r` / `hand_l` are the rigid socket bones), 41
  animations, 2.2 MB with the texture embedded, about 2 s. GUNMAN 337 / 434 / 43 joints (41 bones + 2 socket
  joints) / 20 animations; CIVILIAN_FEMALE 349 / 446 / 32 (30 + 2) / 10; BOUNCER 526 / 740 / 28 / 10; LAWYER 38
  joints (2 extra) / 8 animations. The model space is kept: metres, Y up, the figure looks down -Z; the rest pose
  is the model's own T / A pose (V.0).
* **Self-check in the exporter.** The joints are rebuilt from the file's own quaternions / translations, the rest
  mesh is skinned with them and compared with the original key frames of every clip: HERO rms 0.83 mm / worst
  22.87 mm, GUNMAN 1.62 / 22.33, CIVILIAN_FEMALE 1.73 / 24.31, BOUNCER 0.91 / 17.28, LAWYER 1.30 / 24.44 - the
  skin's own errors (V.1), so writing the file loses nothing.
* **Blender 5.1** (4.x was not at hand; the glTF importer is the same add-on), File - Import - glTF 2.0, run
  headless and checked by script: one armature with all joints, the mesh with one vertex group per joint and an
  Armature modifier, one action per character.ini state, the texture (embedded, or the `.png` next to the file for
  GUNMAN, CIVILIAN_FEMALE, BOUNCER). The mesh Blender deforms for HERO's walk at keys 0, 4, 9 and 14 matches an
  independent skinning of the file after the glTF specification (numpy) within 0.001 mm. Rendered in Blender:
  walk, run, shoot2handgun and die look like the game.
* **Pictures.** `<out>_front.png` / `<out>_side.png`, 1024x1024, orthographic, textured, transparent background,
  the rest pose (checked: HERO, GUNMAN, CIVILIAN_FEMALE, BOUNCER).
* **Open for the user**: the rest pose is exported as it is (T or A pose, feet spread up to 0.5 m for some types)
  - whether V.4 / V.5 want a chosen clip frame as model pose instead (Risks) is the user's call at this point.
