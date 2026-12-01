# Drives the real companion app against the desktop probe: clicks (sent to its
# window only; the mouse is not moved), close-to-tray, the single instance and
# start with the game, using a stand-in process named like the game.
#
#   tests\app\behaviour.ps1 [-Exe path] [-Out folder] [-Capture]
#
# -Capture only saves pictures of each page at the test's window size.
param([string]$Exe, [string]$Out, [switch]$Capture)
$ErrorActionPreference = 'Stop'
$root = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
if (-not $Exe) { $Exe = Join-Path $root 'companion\target\release\RadioX.exe' }
if (-not $Out) { $Out = Join-Path $root 'bridge\bin\probe\app-behaviour' }
if (Test-Path $Out) { Remove-Item -Recurse -Force $Out }
New-Item -ItemType Directory -Force (Join-Path $Out 'app') | Out-Null
Add-Type -ReferencedAssemblies System.Drawing @'
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Runtime.InteropServices;
using System.Text;
public static class AppWindow {
    delegate bool Each(IntPtr h, IntPtr p);
    [DllImport("user32.dll")] static extern bool EnumWindows(Each each, IntPtr p);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr h);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
    [DllImport("user32.dll")] static extern bool PrintWindow(IntPtr h, IntPtr dc, uint flags);
    [StructLayout(LayoutKind.Sequential)] struct Rect { public int L, T, R, B; }
    [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr h, out Rect r);
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
    // The titled window of a process, shown or not.
    public static IntPtr Find(int process) {
        IntPtr found = IntPtr.Zero;
        EnumWindows((h, p) => {
            uint pid; GetWindowThreadProcessId(h, out pid);
            var title = new StringBuilder(64); GetWindowText(h, title, 64);
            if (pid == process && title.ToString() == "RadioX Companion") { found = h; return false; }
            return true;
        }, IntPtr.Zero);
        return found;
    }
    public static void Click(IntPtr h, int x, int y) {
        IntPtr at = (IntPtr)((y << 16) | (x & 0xffff));
        PostMessage(h, 0x200, IntPtr.Zero, at);   // move
        System.Threading.Thread.Sleep(120);
        PostMessage(h, 0x201, (IntPtr)1, at);     // press
        System.Threading.Thread.Sleep(80);
        PostMessage(h, 0x202, IntPtr.Zero, at);   // release
    }
    public static string Save(IntPtr h, string path) {
        Rect r; GetClientRect(h, out r);
        using (var b = new Bitmap(Math.Max(1, r.R), Math.Max(1, r.B)))
        using (var g = Graphics.FromImage(b)) {
            IntPtr dc = g.GetHdc(); PrintWindow(h, dc, 3); g.ReleaseHdc(dc);
            b.Save(path);
        }
        return r.R + " x " + r.B;
    }
}
'@
[void][AppWindow]::SetProcessDPIAware()

$port = 8198
$base = "http://127.0.0.1:$port"
function Get-Api([string]$Path) { Invoke-RestMethod "$base$Path" -TimeoutSec 5 }
$script:failures = 0
function Assert([string]$Name, [scriptblock]$Condition, [int]$Seconds = 12) {
    $until = (Get-Date).AddSeconds($Seconds)
    do {
        try { if (& $Condition) { Write-Output "pass  $Name"; return } } catch {}
        Start-Sleep -Milliseconds 250
    } while ((Get-Date) -lt $until)
    Write-Output "FAIL  $Name"
    $script:failures++
}

$settings = Join-Path $Out 'app\companion.json'
Set-Content -Encoding ascii $settings `
    '{"close_to_tray":true,"start_with_game":true,"window":{"x":40,"y":40,"width":420,"height":600}}'
$env:RADIOX_COMPANION_DIR = Join-Path $Out 'app'
$env:SLINT_SCALE_FACTOR = '1'
$app = $null; $game = $null; $probe = $null
function Start-Probe {
    Start-Process -PassThru -WindowStyle Hidden (Join-Path $root 'bridge\bin\probe\desktop_probe.exe') `
        -ArgumentList "--source app --fake --serve --port $port --seconds 300 --mod-dir `"$Out\mod`""
}
try {
    if (Get-Process -Name ForzaHorizon5, ForzaHorizon6 -ErrorAction SilentlyContinue) {
        Write-Output 'FAIL  close the game first: this test pretends to be it'
        exit 1
    }
    # Before the mod is there.
    $app = Start-Process -PassThru $Exe -ArgumentList "--port $port"
    Start-Sleep -Seconds 4
    $window = [AppWindow]::Find($app.Id)
    Assert 'the window opens without the mod' { [AppWindow]::IsWindowVisible($window) }
    [void][AppWindow]::Save($window, (Join-Path $Out 'waiting.png'))
    $probe = Start-Probe
    Start-Sleep -Seconds 5
    [void][AppWindow]::Save($window, (Join-Path $Out 'now.png'))

    if ($Capture) {
        $x = @(80, 153, 223, 292, 370)
        foreach ($i in 1..4) {
            [AppWindow]::Click($window, $x[$i], 25); Start-Sleep -Seconds 2
            [void][AppWindow]::Save($window, (Join-Path $Out "page-$i.png"))
        }
        return
    }

    # Clicks reach the mod. Coordinates are for the 420 x 600 window at 100%.
    function Click([int]$X, [int]$Y) { [AppWindow]::Click($window, $X, $Y) }
    $title = (Get-Api '/api/state').track.title
    Click 322 363
    Assert 'Next skips the track' { (Get-Api '/api/state').track.title -ne $title }
    Click 210 363
    Assert 'Play starts playback' { (Get-Api '/api/transport').playing -eq $true }
    Click 213 445
    Assert 'a source button switches the source' { (Get-Api '/api/state').activeSource -eq 'spotify' }
    Start-Sleep -Seconds 1
    Click 71 445
    Assert 'and back to Any app' { (Get-Api '/api/state').activeSource -eq 'app' }

    Click 292 26   # HUD page
    Start-Sleep -Seconds 2
    [void][AppWindow]::Save($window, (Join-Path $Out 'hud.png'))
    Click 370 26   # Safety page
    Start-Sleep -Seconds 2
    [void][AppWindow]::Save($window, (Join-Path $Out 'safety.png'))
    Click 385 101
    Assert 'the safe mode switch turns safe mode on' { (Get-Api '/api/system').safeMode.active -eq $true }
    Start-Sleep -Seconds 1
    [void][AppWindow]::Save($window, (Join-Path $Out 'safe-mode.png'))
    Click 385 101
    Assert 'safe mode can be left again' { (Get-Api '/api/system').safeMode.active -eq $false }

    # The mod going away and coming back.
    Click 80 26
    Stop-Process -Id $probe.Id -Force
    Start-Sleep -Seconds 4
    [void][AppWindow]::Save($window, (Join-Path $Out 'disconnected.png'))
    $probe = Start-Probe
    Start-Sleep -Seconds 5
    $title = (Get-Api '/api/state').track.title
    Click 322 363
    Assert 'it reconnects and controls again' { (Get-Api '/api/state').track.title -ne $title }

    # Closing keeps it in the tray; a second start shows that window again.
    [void][AppWindow]::PostMessage($window, 0x10, [IntPtr]::Zero, [IntPtr]::Zero)
    Assert 'closing hides the window' { -not [AppWindow]::IsWindowVisible($window) }
    Start-Sleep -Seconds 1
    Assert 'the app keeps running in the tray' { -not $app.HasExited } 1
    $second = Start-Process -PassThru $Exe -ArgumentList "--port $port"
    Assert 'a second start exits' { $second.HasExited }
    Assert 'and shows the first window' { [AppWindow]::IsWindowVisible($window) }

    # Start with the game: a harmless program under the game's name.
    [void][AppWindow]::PostMessage($window, 0x10, [IntPtr]::Zero, [IntPtr]::Zero)
    Assert 'closed to the tray again' { -not [AppWindow]::IsWindowVisible($window) }
    $stand = Join-Path $Out 'game\ForzaHorizon5.exe'
    New-Item -ItemType Directory -Force (Split-Path $stand) | Out-Null
    Copy-Item (Join-Path $env:SystemRoot 'System32\PING.EXE') $stand
    $game = Start-Process -PassThru -WindowStyle Hidden $stand -ArgumentList '-n 200 127.0.0.1'
    Assert 'the game starting shows the app' { [AppWindow]::IsWindowVisible($window) } 12
    Stop-Process -Id $game.Id -Force
    Assert 'the game closing exits the app' { $app.HasExited } 12

    # With start with Windows as well, it goes back to the tray instead.
    Set-Content -Encoding ascii $settings '{"start_with_game":true,"start_with_windows":true}'
    $app = Start-Process -PassThru $Exe -ArgumentList "--port $port --tray"
    Start-Sleep -Seconds 4
    $window = [AppWindow]::Find($app.Id)
    Assert '--tray starts hidden' { -not [AppWindow]::IsWindowVisible($window) } 2
    $game = Start-Process -PassThru -WindowStyle Hidden $stand -ArgumentList '-n 200 127.0.0.1'
    Assert 'the game starting shows it' { $window = [AppWindow]::Find($app.Id); [AppWindow]::IsWindowVisible($window) }
    Stop-Process -Id $game.Id -Force
    Assert 'the game closing returns it to the tray' {
        -not $app.HasExited -and -not [AppWindow]::IsWindowVisible([AppWindow]::Find($app.Id)) }
    $log = Join-Path $Out 'app\companion.log'
    Assert 'no errors logged' { -not (Test-Path $log) } 1
} finally {
    foreach ($p in $app, $game, $probe) {
        if ($p -and -not $p.HasExited) { Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue }
    }
    Remove-Item Env:RADIOX_COMPANION_DIR, Env:SLINT_SCALE_FACTOR -ErrorAction SilentlyContinue
}
if ($script:failures) { exit 1 }
exit 0
