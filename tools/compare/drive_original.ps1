# =====================================================================================================
#  drive_original.ps1 - drive the original Gangland (gangland.exe, windowed) to capture reference frames
# =====================================================================================================
#  Milestone Q.0. Reborn is compared with the player's own original game: this script starts it, moves its
#  cursor, clicks, scrolls and saves the window's picture. A developer tool, not shipped; the pictures go to
#  the reference folder outside the repository.
#
#      drive_original.ps1 start <gangland folder>     start gangland.exe (config: windowed, Renderers\RendererD3D.ini)
#      drive_original.ps1 shot <file.png>             save the window's picture
#      drive_original.ps1 tap | rtap | goto <x> <y>   left / right click at, or only move to, window pixel x, y
#      drive_original.ps1 step <dx> <dy>              move the cursor on by dx, dy pixels (menus that open on hover)
#      drive_original.ps1 click | rclick              click where the cursor is
#      drive_original.ps1 wheel <notches>             turn the mouse wheel (negative = towards you = zoom out)
#      drive_original.ps1 key <virtual key code>      press a key (27 = Esc; the arrow keys do not scroll its view)
#      drive_original.ps1 wait <x0,y0,x1,y1> <b> [s] [esc]  wait (at most s seconds) until that region's mean
#                                                     brightness reaches b (0-255); esc: press Esc meanwhile
#      drive_original.ps1 stop                        close the game
#
#  The original reads raw mouse motion for its own cursor (DirectInput): the cursor is pushed into its top-left
#  corner and then moved by the measured 1.227 window pixels per mouse step. Before every click the Windows
#  cursor is parked over the middle of the game window, so a click can only reach the game. Do not touch mouse
#  or keyboard while it runs.
# =====================================================================================================
param([string]$cmd, [string]$a, [string]$b)
$ErrorActionPreference = 'Stop'
$rest = $args   # wait's optional seconds and 'esc'
$pidFile = Join-Path $env:TEMP 'reborn_drive_original.pid'
Add-Type -AssemblyName System.Drawing
Add-Type @'
using System; using System.Runtime.InteropServices;
public class GlDrive {
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr h, ref POINT p);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern void mouse_event(uint f, uint x, uint y, uint d, IntPtr e);
  [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint f, IntPtr e);
  [DllImport("user32.dll")] public static extern uint MapVirtualKey(uint c, uint t);
  public struct RECT { public int L, T, R, B; }
  public struct POINT { public int X, Y; }
}
'@
[GlDrive]::SetProcessDPIAware() | Out-Null   # real pixels, also with Windows display scaling

$kStepPixels = 1.2267   # window pixels the original's cursor moves per mouse step (measured at 1600 x 1200)

function Get-GameWindow {
    $p = Get-Process -Id ([int](Get-Content $pidFile)) -ErrorAction Stop
    $h = $p.MainWindowHandle
    [GlDrive]::SetForegroundWindow($h) | Out-Null
    Start-Sleep -Milliseconds 150
    return $h
}
function Get-ClientOrigin($h) {
    $pt = New-Object GlDrive+POINT
    [GlDrive]::ClientToScreen($h, [ref]$pt) | Out-Null
    return $pt
}
function Get-ClientSize($h) {
    $r = New-Object GlDrive+RECT
    [GlDrive]::GetClientRect($h, [ref]$r) | Out-Null
    return $r
}
function Get-Signed([int]$v) { return [BitConverter]::ToUInt32([BitConverter]::GetBytes($v), 0) }
function Move-Raw([int]$dx, [int]$dy) {
    $n = [Math]::Max(1, [int]([Math]::Max([Math]::Abs($dx), [Math]::Abs($dy)) / 20))
    $sx = 0; $sy = 0
    for ($i = 1; $i -le $n; $i++) {
        $nx = [int]($dx * $i / $n); $ny = [int]($dy * $i / $n)
        [GlDrive]::mouse_event(0x1, (Get-Signed ($nx - $sx)), (Get-Signed ($ny - $sy)), 0, [IntPtr]::Zero)
        $sx = $nx; $sy = $ny
        Start-Sleep -Milliseconds 8
    }
}
function Set-ParkedCursor($h) {
    $o = Get-ClientOrigin $h; $r = Get-ClientSize $h
    [GlDrive]::SetCursorPos($o.X + [int]($r.R / 2), $o.Y + [int]($r.B / 2)) | Out-Null
    Start-Sleep -Milliseconds 100
}

switch ($cmd) {
    'start' {
        $folder = if ($a) { $a } else { 'G:\gangland\GangLand' }
        $p = Start-Process -FilePath (Join-Path $folder 'gangland.exe') -WorkingDirectory $folder -PassThru
        Set-Content $pidFile $p.Id
        # after a 'stop' (a forced close) the game first asks whether to pick another renderer: answer Nein
        for ($i = 0; $i -lt 40; $i++) {
            Start-Sleep -Milliseconds 250
            $p.Refresh()
            if ($p.MainWindowHandle -eq [IntPtr]::Zero) { continue }
            $r = Get-ClientSize $p.MainWindowHandle
            if ($r.R -ge 1000) { break }   # the game's own window
            [GlDrive]::SetForegroundWindow($p.MainWindowHandle) | Out-Null
            Start-Sleep -Milliseconds 200
            [GlDrive]::keybd_event(0x4E, 0, 0, [IntPtr]::Zero); Start-Sleep -Milliseconds 80
            [GlDrive]::keybd_event(0x4E, 0, 2, [IntPtr]::Zero)
            "answered the renderer question with Nein"
            break
        }
        "started gangland.exe ($($p.Id))"
    }
    'shot' {
        $h = Get-GameWindow
        Start-Sleep -Milliseconds 200
        $r = Get-ClientSize $h; $o = Get-ClientOrigin $h
        $bmp = New-Object System.Drawing.Bitmap $r.R, $r.B
        $g = [System.Drawing.Graphics]::FromImage($bmp)
        $g.CopyFromScreen($o.X, $o.Y, 0, 0, $bmp.Size)
        $dir = Split-Path -Parent $a
        if ($dir -and -not (Test-Path $dir)) { New-Item -ItemType Directory -Force $dir | Out-Null }
        $bmp.Save($a, [System.Drawing.Imaging.ImageFormat]::Png)
        $g.Dispose(); $bmp.Dispose()
        "shot $($r.R) x $($r.B) -> $a"
    }
    { $_ -in 'tap', 'rtap', 'goto' } {
        $h = Get-GameWindow
        Move-Raw -4000 -4000   # the original's cursor into its top-left corner
        Start-Sleep -Milliseconds 100
        Move-Raw ([int]([int]$a / $kStepPixels)) ([int]([int]$b / $kStepPixels))
        Start-Sleep -Milliseconds 150
        Set-ParkedCursor $h
        if ($cmd -ne 'goto') {
            if ($cmd -eq 'tap') { $down = 0x2; $up = 0x4 } else { $down = 0x8; $up = 0x10 }
            [GlDrive]::mouse_event($down, 0, 0, 0, [IntPtr]::Zero); Start-Sleep -Milliseconds 80
            [GlDrive]::mouse_event($up, 0, 0, 0, [IntPtr]::Zero)
        }
        "$cmd $a, $b"
    }
    'step' {   # move the cursor by x, y window pixels from where it is (menus that open while pointed at)
        $h = Get-GameWindow
        Move-Raw ([int]([int]$a / $kStepPixels)) ([int]([int]$b / $kStepPixels))
        Start-Sleep -Milliseconds 150
        Set-ParkedCursor $h
        "step $a, $b"
    }
    { $_ -in 'click', 'rclick' } {   # click where the cursor is
        $h = Get-GameWindow
        Set-ParkedCursor $h
        if ($cmd -eq 'click') { $down = 0x2; $up = 0x4 } else { $down = 0x8; $up = 0x10 }
        [GlDrive]::mouse_event($down, 0, 0, 0, [IntPtr]::Zero); Start-Sleep -Milliseconds 80
        [GlDrive]::mouse_event($up, 0, 0, 0, [IntPtr]::Zero)
        "$cmd"
    }
    'wheel' {
        $h = Get-GameWindow
        Set-ParkedCursor $h
        $n = [int]$a
        for ($i = 0; $i -lt [Math]::Abs($n); $i++) {
            [GlDrive]::mouse_event(0x800, 0, 0, (Get-Signed ([Math]::Sign($n) * 120)), [IntPtr]::Zero)
            Start-Sleep -Milliseconds 120
        }
        "wheel $n"
    }
    'key' {
        $h = Get-GameWindow
        $vk = [byte][int]$a; $scan = [byte][GlDrive]::MapVirtualKey($vk, 0)
        [GlDrive]::keybd_event($vk, $scan, 0, [IntPtr]::Zero); Start-Sleep -Milliseconds 80
        [GlDrive]::keybd_event($vk, $scan, 2, [IntPtr]::Zero)
        "key $a"
    }
    'wait' {   # wait <x0,y0,x1,y1> <brightness> [seconds] [esc]: until that region's mean brightness (0-255) reaches it
        $box = $a -split '[, ]+' | ForEach-Object { [int]$_ }
        $want = [double]$b
        $limit = if ($rest.Count -ge 1) { [int]$rest[0] } else { 60 }
        $esc = $rest -contains 'esc'
        $h = Get-GameWindow
        $o = Get-ClientOrigin $h
        $w = $box[2] - $box[0]; $hh = $box[3] - $box[1]
        $bmp = New-Object System.Drawing.Bitmap $w, $hh
        $g = [System.Drawing.Graphics]::FromImage($bmp)
        $start = Get-Date; $lum = 0
        while ($true) {
            $g.CopyFromScreen($o.X + $box[0], $o.Y + $box[1], 0, 0, $bmp.Size)
            $sum = 0; $n = 0
            for ($y = 0; $y -lt $hh; $y += 3) { for ($x = 0; $x -lt $w; $x += 3) {
                $c = $bmp.GetPixel($x, $y); $sum += 0.299 * $c.R + 0.587 * $c.G + 0.114 * $c.B; $n++ } }
            $lum = $sum / [Math]::Max(1, $n)
            if ($lum -ge $want) { break }
            if (((Get-Date) - $start).TotalSeconds -gt $limit) { $g.Dispose(); $bmp.Dispose(); throw "wait $a timed out (brightness $([int]$lum))" }
            if ($esc) {
                $scan = [byte][GlDrive]::MapVirtualKey(27, 0)
                [GlDrive]::keybd_event(27, $scan, 0, [IntPtr]::Zero); Start-Sleep -Milliseconds 80
                [GlDrive]::keybd_event(27, $scan, 2, [IntPtr]::Zero)
            }
            Start-Sleep -Milliseconds 1500
        }
        $g.Dispose(); $bmp.Dispose()
        "wait $a -> brightness $([int]$lum) after $([int]((Get-Date) - $start).TotalSeconds) s"
    }
    'stop' {
        Stop-Process -Id ([int](Get-Content $pidFile)) -Force
        "stopped"
    }
    default { 'usage: drive_original.ps1 start|shot|tap|rtap|goto|step|click|rclick|wheel|key|wait|stop ...' }
}
