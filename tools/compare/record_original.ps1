# =====================================================================================================
#  record_original.ps1 - record the comparison scenes (scenes.ini) in the original Gangland
# =====================================================================================================
#  Milestone Q.0. Starts the player's own gangland.exe through drive_original.ps1, opens campaign chapter 1 and
#  saves its pictures into <reference>\original\. Takes about a minute; do not touch mouse or keyboard meanwhile.
#
#      record_original.ps1 [-Game G:\gangland\GangLand] [-Reference <Game>\RebornNew\reference] [-KeepRunning]
#
#  The original must be set to windowed 1600 x 1200 (Renderers\RendererD3D.ini) and a new campaign must start at
#  chapter 1 (the menu's EINZELSPIELER > KAMPAGNE, then chapter 1's tick). Window positions are 1600 x 1200
#  pixels. Each step waits for its screen by brightness: the menu's EINZELSPIELER, the splash's START, the game's
#  top bar. -KeepRunning leaves the game open (drive it on with drive_original.ps1).
# =====================================================================================================
param([string]$Game = 'G:\gangland\GangLand',
      [string]$Reference = (Join-Path $Game 'RebornNew\reference'),
      [switch]$KeepRunning)
$ErrorActionPreference = 'Stop'
$d = Join-Path $PSScriptRoot 'drive_original.ps1'
$out = Join-Path $Reference 'original'
New-Item -ItemType Directory -Force $out | Out-Null

& $d start $Game;              Start-Sleep 5
& $d wait '680,10,780,35' 20 120 esc            # Esc through the intro films until the menu shows
Start-Sleep 2
& $d goto 731 22;              Start-Sleep 1    # EINZELSPIELER: its menu opens while pointed at
& $d step 0 16;                Start-Sleep -Milliseconds 400
& $d step 0 18;                Start-Sleep -Milliseconds 500
& $d click;                    Start-Sleep 3    # KAMPAGNE
& $d tap 1150 808                               # chapter 1's tick: loads, then its splash
& $d wait '1450,1150,1600,1200' 8 90;  Start-Sleep 2
& $d shot (Join-Path $out 'ch01_splash_start.png')
& $d tap 1523 1176                              # START
& $d wait '0,0,600,45' 25 60;    Start-Sleep 5
& $d shot (Join-Path $out 'ch01_start_c.png')
& $d wheel -15;                Start-Sleep 2    # farthest zoom
& $d shot (Join-Path $out 'ch01_far.png')
& $d wheel 40;                 Start-Sleep 2    # nearest zoom
& $d shot (Join-Path $out 'ch01_near.png')
if (-not $KeepRunning) { & $d stop }
"recorded into $out"
