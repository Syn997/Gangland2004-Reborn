<p align="center">
  <img src="tools/icon/reborn_256.png" width="128" alt="Gangland Reborn">
</p>

<h1 align="center">Gangland Reborn</h1>

<p align="center">
  <b>A new engine for the 2004 mafia classic.</b><br>
  <a href="https://github.com/Syn997/Gangland2004-Reborn/releases/latest">Download</a> ·
  <a href="https://syn997.github.io/Gangland2004-Reborn/">Website</a> ·
  <a href="https://github.com/Syn997/Gangland2004-Reborn/issues">Report a bug</a>
</p>

Gangland Reborn runs **Gangland** (MediaMobsters, 2004) on a new engine, written from scratch: the same city, the
same families and the same story, on today's PCs. That means 4K and widescreen, saving anywhere, and a modern look
if you want one.

> **You need your own copy of Gangland.** Reborn contains no game files. It reads the files of your installed game
> and will not start without them.

<p align="center">
  <a href="https://syn997.github.io/Gangland2004-Reborn/#screens"><img src="site/assets/shots/thumbs/noon.jpg" width="32%" alt="Little Italy at noon: the original on the left, Reborn on the right"></a>
  <a href="https://syn997.github.io/Gangland2004-Reborn/#screens"><img src="site/assets/shots/thumbs/looks.jpg" width="32%" alt="The same street at dusk in Reborn's classic and modern look"></a>
  <a href="https://syn997.github.io/Gangland2004-Reborn/#screens"><img src="site/assets/shots/thumbs/neon.jpg" width="32%" alt="Neon signs and lit windows on a rainy night"></a>
  <br><sub>The original and Reborn at noon · Reborn's classic and modern look · a rainy night.
  <a href="https://syn997.github.io/Gangland2004-Reborn/#screens">Full size, with a slider between the two</a></sub>
</p>

## Install

1. Install Gangland from your CD or your digital copy.
2. [Download Reborn](https://github.com/Syn997/Gangland2004-Reborn/releases/latest) and unzip it. Put the `Reborn`
   folder **inside your Gangland folder**, next to `Data`:
   ```
   Gangland\
   ├── Data\
   ├── gangland.exe
   └── Reborn\
       └── GanglandReborn.exe
   ```
3. Start `Reborn\GanglandReborn.exe`.

Reborn never changes your Gangland installation. Settings, saves and the log (`reborn.log`) stay in the `Reborn`
folder.

**"Windows protected your PC"?** Reborn is a free fan project without a paid code-signing certificate, so Windows
doesn't know the publisher yet. Click *More info* → *Run anyway*. To make sure you have the real file, compare its
SHA-256 (PowerShell: `Get-FileHash GanglandReborn.exe`) with the one listed on the release page.

## What's in it

* **The campaign.** All 16 Conquest chapters and the twelve challenges, from the game's own levels and scripts. Your
  wife and children come along into the next chapter.
* **Skirmish.** The 16 multiplayer maps against up to seven computer families (weak to hard). The Hall of Fame keeps
  your best games.
* **Your family.** Capos and their men, levels and experience, hiring at your tables, the weapon shop, businesses
  to extort or buy, goods and liquor, collectors carrying the takings home.
* **The Dynasty.** The proposal, the wedding, and children who grow up into Enforcers, Lawyers or Seductresses.
* **Rivals and the law.** Computer families that hire, expand and attack; street cops, the wanted level, and the
  Chief of Police who comes for his "taxes".
* **Saving.** Profiles, saves with a picture, quick save (**F6**) and quick load (**F9**), autosaves.
* **Two looks.** *Classic* is the game as it looked in 2004. *Modern* adds real-time light, lit rooms, soft shadows,
  reflections on wet streets, light in the fog and temporal anti-aliasing. Both have weather: morning fog, rain and
  snow.
* **Today's screens.** Full HD, 1440p and 4K, sharp text, keys you can change.
* **HD textures** made on your PC from your own copy (`UpscaleTextures.bat`).
* **Rounder people.** The original's figures have a few hundred corners each; Reborn draws them with four times the
  triangles, made from the game's own models and animations when they load (Settings - Graphics - Smooth characters).
* **Mods.** A mod in `Reborn/mods/<Name>/` can replace or add any game file without touching your installation
  ([how](docs/modding.md)).

Everything is in the language of your copy (German or English).

## Playing

The game plays like the original. **Esc** opens the menu (save, load, settings). All keys can be changed in
*Settings → Keys and mouse*. The defaults:

| Key / mouse | Action |
|---|---|
| left click / drag | select your men |
| right click | walk (double click: run); on an enemy: attack; on a shop manager: deal; on a car: get in; on a man for hire: hire |
| Ctrl + right click | attack anyone outside your family (the police will come) |
| Shift + left click | add a man to the selection, or take him out |
| W A S D / arrows / screen edge | scroll |
| mouse wheel | zoom |
| right or middle drag, or Alt + mouse | rotate and tilt the view |
| Space + mouse / tap Space | drag the world / jump to your selected men |
| V / B | turn the view by a quarter |
| E / R / C / F | medkit / reload / crouch or stand / secondary attack |
| Q (hold) | stamina |
| X | bullet type: normal / dum-dum / explosive |
| 0 - 9 / Ctrl + 0 - 9 | select a group / make a group |
| T | the telephone (your boss's jobs) |
| G | your boss's experience window |
| H | jump to your safehouse |
| M | jump to the last alert |
| P | pause |
| F5 | hold fire |
| F6 / F9 | quick save / quick load |
| F12 | screenshot |

With your car selected, W A S D drive it yourself (if *Car driving* is set to keys).

**Trouble?** Look into `reborn.log` next to the exe first. If something is broken,
[open an issue](https://github.com/Syn997/Gangland2004-Reborn/issues) and attach the log.

## Status

Everything of the original is playable. The current work is **quality**: matching the original's colours and
light, checking the game's systems against the original (police, people in the streets, businesses, rival families:
[plan](docs/milestone_w_systems_plan.md)), and a new main menu.

The new renderer is finished. Vulkan is the default (OpenGL where a PC cannot run it, or by choice: *Settings →
Graphics → Renderer*). On Vulkan the Modern look has temporal anti-aliasing, AMD FSR 3, NVIDIA DLSS and Intel XeSS,
and on cards that can, ray-traced shadows, reflections and global illumination.

| Done | |
|---|---|
| Engine, city, movement, traffic, combat, missions in the original Lua | ✔ |
| Profiles, campaign, settings, saving and loading | ✔ |
| The family: money, businesses, recruiting, weapons, the Dynasty | ✔ |
| The original's interface: HUD, minimap, portraits, dialogs, fog of war | ✔ |
| Computer families, levels, goods; combat that feels like the original | ✔ |
| Skirmish with 16 maps and the Hall of Fame | ✔ |
| Every chapter and challenge tested | ✔ |
| Full HD / 4K, the Modern look, weather, HD textures | ✔ |
| **Quality pass against the original** ([plan](docs/milestone_q_2026_reborn_plan.md)) | in progress |
| **The next renderer**: temporal anti-aliasing ✔, Vulkan ✔, FSR 3 ✔, XeSS ✔, DLSS ✔, ray-traced shadows ✔, reflections ✔, global illumination ✔, review ✔, Vulkan as the default ✔ ([plan](docs/milestone_s_renderer_plan.md)) | done |
| Setup program | planned |

Every step is documented in the milestone plans in [`docs/`](docs/): what the original does, what Reborn does, and
how it was tested.

## Building from source

You need **CMake 3.22+** and a C++17 compiler. Everything else is included (SDL2, Lua 5.0, stb, glslang and the
headers of the upscalers), so nothing has to be downloaded.

```powershell
cmake --preset vs2022            # Visual Studio 2022 (or vs2026)
cmake --build --preset vs2022-release
```

The result is a single `GanglandReborn.exe` that needs no DLLs. FSR 3, DLSS and XeSS are optional and load their
DLLs from the exe's folder when they are there ([details](docs/development.md#fsr-3-vulkan-optional)).
`cmake --install build/vs2022 --config Release --prefix <Gangland>/Reborn` puts it where the game expects it.

On Linux: `cmake --preset linux-release && cmake --build --preset linux-release` (needs the usual SDL2 development
packages). Every release is built on Windows and Linux with warnings as errors; the game is tested on Windows. FSR 3,
DLSS and XeSS are Windows only.

More for developers (layout, command line, test switches, scenarios, conventions, releases):
[docs/development.md](docs/development.md). How the engine works: [docs/architecture.md](docs/architecture.md).

## How it was made

1. **Written from notes.** `gangland.exe` was studied with [Ghidra](https://github.com/NationalSecurityAgency/ghidra).
   The results were written down as notes ([docs/formats.md](docs/formats.md) and the milestone plans): the archive
   format, models, maps, animations, fonts, the building generator and the game's rules. No original code was
   copied. The engine was written from scratch, from those notes.
2. **Data driven, like the original.** Gangland is configured by its own `.ini` files and Lua scripts. Reborn reads
   the same files, so the game's data still decides how the city looks and behaves. Even the original's texts are
   read from your `gangland.exe` at run time.
3. **Reborn's own where the original has nothing.** Weather, snow, the Modern look and a few rules are new. Each
   plan says which parts are Reborn's own.

## License

Gangland Reborn is free software under the **GNU General Public License v3.0 or later** ([LICENSE](LICENSE)): take
it, change it, share it - as long as what you share stays open under the same license, with its source.

One additional permission goes with it ([LICENSE-ADDITIONAL-PERMISSION.txt](LICENSE-ADDITIONAL-PERMISSION.txt)):
Reborn may be combined with the closed NVIDIA DLSS and Intel XeSS libraries, which it loads when you put them next
to the exe, without their source having to be provided.

The license covers Gangland Reborn's own, independently written code. It does not cover Gangland or any of its
content (data, texts, sounds, music, models, the executable), which remain the property of their rights holders.
The third-party parts keep their own licenses ([src/licenses](src/licenses)).

## Legal

Gangland Reborn is an independent, unofficial fan project. It is not affiliated with, endorsed by or sponsored by the
developers, publishers or rights holders of Gangland. Gangland and its content belong to their respective owners.

This project contains **no** game files: no archives, executable, scripts, models, textures, maps, sounds or texts
of the original. Reborn loads them from your own installation, and you are responsible for obtaining your copy
lawfully. The screenshots on the website and above show the game's own artwork, in the original and in Reborn, only
to compare the two.

If you hold rights in Gangland and have a concern about this project, please
[open an issue](https://github.com/Syn997/Gangland2004-Reborn/issues); it will be answered quickly.

Reborn uses SDL2 (zlib), Lua 5.0 (MIT), stb (MIT / public domain), glslang (BSD / MIT / Apache-2.0), AMD FSR 1 and
the AMD FidelityFX SDK (MIT), and the API headers of Intel XeSS and NVIDIA Streamline (MIT; their closed DLLs are
not included). All license texts are in
[`src/licenses/`](src/licenses/README.md) and ship with every release.
