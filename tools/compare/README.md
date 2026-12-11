# tools/compare - Reborn against the original (milestone Q.0)

Developer tools, not shipped. They put the same moments of the original Gangland and of Reborn side by side and
measure the difference. The pictures are made from the player's own copy of the game and stay outside the
repository (by default in `RebornNew/reference/`, next to the repository).

| File | What it does |
|---|---|
| `drive_original.ps1` | Drives the original `gangland.exe` (windowed): start, cursor, clicks, wheel, keys, wait for a screen, save the window. |
| `record_original.ps1` | Records the scenes in the original with it (about a minute, hands off mouse and keyboard). |
| `record_daynight.ps1` | Records chapter 1 in the original from noon into the night, waiting on its running clock (about 7 minutes, hands off). |
| `scenes.ini` | The scenes: the original's picture, Reborn's command line, the measured region. |
| `capture.py` | Renders the scenes in Reborn (both looks, 1600 x 1200, fixed settings). |
| `score.py` | Measures them and writes `reference/report.html`. |

## Use

The original must run windowed at 1600 x 1200 (`Renderers\RendererD3D.ini`). On Windows (PowerShell):

```powershell
tools\compare\record_original.ps1 -Game G:\gangland\GangLand          # once, or when scenes change
tools\compare\record_daynight.ps1 -Game G:\gangland\GangLand          # the ch01_h* scenes
python tools\compare\capture.py --exe build\vs2026\src\Release\GanglandReborn.exe --game G:\gangland\GangLand
python tools\compare\score.py                                           # table + reference\report.html
```

Python needs Pillow and numpy. `--reference <folder>` changes where the pictures go (all three tools).

## Notes on the original

* It reads raw mouse motion (DirectInput) for its own cursor: `drive_original.ps1` pushes the cursor into the window's
  top-left corner, then moves it 1.227 window pixels per mouse step (measured at 1600 x 1200). Before every click the
  Windows cursor is parked over the middle of the game window, so a click cannot reach another program.
* Its menus open while pointed at (EINZELSPIELER), hence `goto` + `step` + `click`.
* Its arrow keys do not scroll the view. The mouse wheel zooms (15 notches reach either end).
* Windows display scaling is handled (the script is DPI aware); the captured size is the window's real size.

## Adding a scene

Add the steps to `record_original.ps1` (save with `shot`), then a section to `scenes.ini` with the Reborn command
line that shows the same moment: `--chapter`, `--seconds`, `--cam x,z,yaw,pitch,distance` (Reborn's start view is
yaw -1.5708, pitch 0.8, distance 13.6), `--pan right,forward[@seconds]` (metres, after the scripts placed the camera),
`--hour`, `--screen`.
