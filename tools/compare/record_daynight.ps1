# =====================================================================================================
#  record_daynight.ps1 - record chapter 1's first view in the original from noon into the night
# =====================================================================================================
#  Milestone Q.2. The original's clock always runs (1 game hour per 30 s) and chapter 1 opens at 10:00, so the
#  start view is shot at the hours below by waiting. Each picture is named by its hour, e.g. ch01_h12.00.png, and
#  hours.txt lists them with the seconds since the game's top bar showed. Takes about 7 minutes; do not touch mouse
#  or keyboard meanwhile. Same set-up as record_original.ps1 (windowed 1600 x 1200, a new campaign at chapter 1).
#
#      record_daynight.ps1 [-Game G:\gangland\GangLand] [-Reference <Game>\RebornNew\reference] [-Hours 12,17,...]
# =====================================================================================================
param([string]$Game = 'G:\gangland\GangLand',
      [string]$Reference = (Join-Path $Game 'RebornNew\reference'),
      [double[]]$Hours = @(12, 17, 18.5, 19.5, 21, 23),
      [switch]$KeepRunning)
$ErrorActionPreference = 'Stop'
$d = Join-Path $PSScriptRoot 'drive_original.ps1'
$out = Join-Path $Reference 'original'
New-Item -ItemType Directory -Force $out | Out-Null
$log = Join-Path $out 'hours.txt'

& $d start $Game;              Start-Sleep 5
& $d wait '680,10,780,35' 20 120 esc            # Esc through the intro films until the menu shows
Start-Sleep 6                                   # the menu (or the profile page) settles
& $d goto 731 22;              Start-Sleep 1    # EINZELSPIELER
& $d step 0 16;                Start-Sleep -Milliseconds 400
& $d step 0 18;                Start-Sleep -Milliseconds 500
& $d click;                    Start-Sleep 3    # KAMPAGNE
& $d tap 1150 808                               # chapter 1's tick
& $d wait '1450,1150,1600,1200' 8 90;  Start-Sleep 2
& $d tap 1523 1176                              # START
& $d wait '0,0,600,45' 25 60
$t0 = Get-Date                                  # the game shows: 10:00
"# chapter 1 start view; hour = 10 + seconds / 30" | Set-Content $log
foreach ($h in $Hours) {
    $due = $t0.AddSeconds(($h - 10) * 30)
    $left = ($due - (Get-Date)).TotalMilliseconds
    if ($left -gt 0) { Start-Sleep -Milliseconds ([int]$left) }
    $s = ((Get-Date) - $t0).TotalSeconds
    $inv = [Globalization.CultureInfo]::InvariantCulture
    $name = [string]::Format($inv, 'ch01_h{0:00.00}.png', $h)
    & $d shot (Join-Path $out $name)
    [string]::Format($inv, '{0}  hour {1:0.00}  seconds {2:0.0}', $name, (10 + $s / 30), $s) | Add-Content $log
}
if (-not $KeepRunning) { & $d stop }
Get-Content $log
