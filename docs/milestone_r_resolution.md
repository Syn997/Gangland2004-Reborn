# Milestone R - resolution: Full HD and 4K (2026-11-24)

The user's request (2026-11-24): "we need to take care of the resolution ... we need full hd texts and stuff, also 4k
support so my screen gets the game right". Their log showed Borderless 1600x900, then exclusive 1600x900 and
1280x1024 - the game never ran at the screen's own size.

## What was wrong

* **Windows display scaling.** On a 4K screen Windows usually scales by 150 %. A program that does not declare itself
  DPI aware gets a smaller, virtual desktop (2560 x 1440) and Windows stretches its picture - blurred, and the
  resolution list did not match the screen.
* **The default** was a 1600 x 900 window, whatever the screen.
* **Text.** The game's fonts are bitmaps (data/fonts/ansi/<face>/<size>.mmf, 12 - 50 pixels). Reborn lays the menus
  out on the original's 1024 x 768 canvas and scales it up - x1.4 at Full HD, x2.8 at 4K - so every letter was a
  blown-up bitmap.
* **Render scale "Auto"** drew the world at 67 % on any screen above 1440p, even on a fast card (RTX 5080).

## What Reborn does now

* **DPI aware** (SDL_HINT_WINDOWS_DPI_AWARENESS = permonitorv2, main.cpp): the game gets the screen's real pixels.
* **First start** (no settings.ini, and RESET): borderless at the desktop's size. The resolution list always has the
  desktop's size (marked "native"); borderless shows "Desktop 3840 x 2160". A window as large as the screen is fitted
  to the work area so its title bar stays visible. The log line names the window, drawable and desktop sizes.
* **Sharp text** (ui/ui.h UiFont, setting INTERFACE / "Sharp text", settings.ini [Interface] SharpText): the game's
  faces are Windows fonts (Impact, Arial, Times New Roman, Verdana, Palatino Linotype). Reborn reads the same face
  from Windows\Fonts (stb_truetype), fits it to the bitmap font - scale from the advances (the system's font is used
  only when they agree within 6 %, so a different font of the same name is not taken), baseline and cap height from
  the bitmap's "H" - and draws the letters for the screen's pixel size (steps of 4 %, on whole pixels). Layout keeps
  the original's sizes; a face that is missing (Terminal) stays the bitmap. Nothing is shipped: the fonts are the
  player's system's; `Reborn/fonts/<face>.ttf` (e.g. impact.ttf) replaces a face with any font.
* **Render scale "Auto"** = 100 %. Only when a game on a screen above 1440p runs below 45 fps (or 80 % of the frame
  limit) for 4 s does it go to 77 %, then 67 % (FSR 1 upscales).

## Not changed

* The original's menu and HUD pictures are 2004 artwork (up to 1600 x 1200); they are drawn smoothly scaled.
* The HUD keeps the original's proportions (as at 1600 x 1200); INTERFACE / "HUD size" makes it up to 200 %.

## Tests

* Settings screen and chapter 1 at 1920 x 1080 and 3840 x 2160: text sharp (checked with a stand-in Impact in
  Reborn/fonts, Liberation Sans Narrow Bold - the Linux test machine has no Impact), layout unchanged; "Sharp text
  Off" gives the bitmap look again.
* Regression (every scenario, chapter 1, the skirmish maps, the Lua self-test).
