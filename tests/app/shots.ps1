# Opens the companion app on each page against the desktop probe and saves a
# picture of its window. Used to review the layout; not part of test.ps1.
#
#   tests\app\shots.ps1 -Out <folder> [-Exe path] [-Pages 0,1,2]
param([Parameter(Mandatory)][string]$Out, [string]$Exe, [int[]]$Pages = @(0, 1, 2, 3, 4))
$ErrorActionPreference = 'Stop'
$root = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
if (-not $Exe) { $Exe = Join-Path $root 'companion\target\release\RadioX.exe' }
New-Item -ItemType Directory -Force $Out | Out-Null
Add-Type -AssemblyName System.Drawing
Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class Win {
    [StructLayout(LayoutKind.Sequential)] public struct Rect { public int L, T, R, B; }
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out Rect r);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr dc, uint flags);
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
}
'@
[void][Win]::SetProcessDPIAware()
$port = 8196
$probe = Start-Process -PassThru -WindowStyle Hidden (Join-Path $root 'bridge\bin\probe\desktop_probe.exe') `
    -ArgumentList "--source app --fake --serve --port $port --seconds 300 --mod-dir `"$Out\mod`""
try {
    Start-Sleep -Seconds 3
    Invoke-WebRequest "http://127.0.0.1:$port/api/transport" -Method Post -ContentType 'application/json' `
        -Body '{"action":"toggle"}' -UseBasicParsing | Out-Null
    foreach ($page in $Pages) {
        $env:RADIOX_COMPANION_DIR = Join-Path $Out "app-$page"
        $app = Start-Process -PassThru $Exe -ArgumentList "--port $port --page $page --allow-second"
        try {
            Start-Sleep -Seconds 4
            $app.Refresh()
            $handle = $app.MainWindowHandle
            $r = New-Object Win+Rect
            [void][Win]::GetWindowRect($handle, [ref]$r)
            $bitmap = New-Object Drawing.Bitmap ([Math]::Max(1, $r.R - $r.L)), ([Math]::Max(1, $r.B - $r.T))
            $graphics = [Drawing.Graphics]::FromImage($bitmap)
            $dc = $graphics.GetHdc()
            [void][Win]::PrintWindow($handle, $dc, 2)
            $graphics.ReleaseHdc($dc)
            $bitmap.Save((Join-Path $Out "page-$page.png"))
            "page $page : $($bitmap.Width) x $($bitmap.Height)"
        } finally { Stop-Process -Id $app.Id -Force -ErrorAction SilentlyContinue }
    }
} finally {
    Stop-Process -Id $probe.Id -Force -ErrorAction SilentlyContinue
    Remove-Item Env:RADIOX_COMPANION_DIR -ErrorAction SilentlyContinue
}
