# Measures the companion app's memory and processor use against the desktop
# probe: shown and idle (paused), shown while playing, and minimised, for
# -Seconds each. Fails if the average working set passes 80 MB.
#
#   tests\app\measure.ps1 [-Seconds 40] [-Exe path]
param([int]$Seconds = 40, [string]$Exe, [string]$Out)
$ErrorActionPreference = 'Stop'
$root = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
if (-not $Exe) { $Exe = Join-Path $root 'companion\target\release\RadioX.exe' }
if (-not $Out) { $Out = Join-Path $root 'bridge\bin\probe\app-measure' }
if (Test-Path $Out) { Remove-Item -Recurse -Force $Out }
New-Item -ItemType Directory -Force $Out | Out-Null
Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class Shown {
    [DllImport("user32.dll")] public static extern bool ShowWindowAsync(IntPtr h, int how);
    [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr h);
}
'@
$port = 8197
$probe = Start-Process -PassThru -WindowStyle Hidden (Join-Path $root 'bridge\bin\probe\desktop_probe.exe') `
    -ArgumentList "--source app --fake --serve --port $port --seconds $($Seconds * 3 + 120) --mod-dir `"$Out\mod`""
$env:RADIOX_COMPANION_DIR = Join-Path $Out 'app'
$app = $null
$failed = $false
function Send-Toggle {
    Invoke-WebRequest "http://127.0.0.1:$port/api/transport" -Method Post -ContentType 'application/json' `
        -Body '{"action":"toggle"}' -UseBasicParsing | Out-Null
}
function Measure-Phase([string]$Name) {
    $app.Refresh()
    $cpu = $app.TotalProcessorTime.TotalMilliseconds
    $clock = [Diagnostics.Stopwatch]::StartNew()
    $set = @(); $private = @()
    while ($clock.Elapsed.TotalSeconds -lt $Seconds) {
        Start-Sleep -Milliseconds 1000
        $app.Refresh()
        if ($app.HasExited) { throw 'the app exited' }
        $set += $app.WorkingSet64 / 1MB
        $private += $app.PrivateMemorySize64 / 1MB
    }
    $used = ($app.TotalProcessorTime.TotalMilliseconds - $cpu) / $clock.Elapsed.TotalMilliseconds * 100
    $average = ($set | Measure-Object -Average).Average
    [pscustomobject]@{
        Phase = $Name
        WorkingSetAvgMB = [Math]::Round($average, 1)
        WorkingSetMaxMB = [Math]::Round(($set | Measure-Object -Maximum).Maximum, 1)
        PrivateAvgMB = [Math]::Round(($private | Measure-Object -Average).Average, 1)
        CpuPercentOfOneCore = [Math]::Round($used, 2)
    }
}
try {
    Start-Sleep -Seconds 3
    $app = Start-Process -PassThru $Exe -ArgumentList "--port $port --allow-second"
    Start-Sleep -Seconds 8
    $app.Refresh()
    $window = $app.MainWindowHandle
    $results = @()
    $results += Measure-Phase 'shown, idle'
    Send-Toggle
    Start-Sleep -Seconds 2
    $results += Measure-Phase 'shown, playing'
    [void][Shown]::ShowWindowAsync($window, 6)  # minimise
    Start-Sleep -Seconds 3
    if (-not [Shown]::IsIconic($window)) { Write-Host 'FAIL  the window did not minimise'; $failed = $true }
    $results += Measure-Phase 'minimised, playing'
    $results | Format-Table -AutoSize | Out-String | Write-Host
    $results | ConvertTo-Json | Set-Content -Encoding utf8 (Join-Path $Out 'results.json')
    foreach ($r in $results) {
        $ok = $r.WorkingSetAvgMB -lt 80
        Write-Output ("{0}  app memory under 80 MB ({1}: {2} MB, target 40)" -f $(if ($ok) { 'pass' } else { 'FAIL' }), $r.Phase, $r.WorkingSetAvgMB)
        if (-not $ok) { $failed = $true }
    }
    foreach ($r in $results | Where-Object { $_.Phase -ne 'shown, playing' }) {
        $ok = $r.CpuPercentOfOneCore -lt 3
        Write-Output ("{0}  app near-idle processor use ({1}: {2}% of one core)" -f $(if ($ok) { 'pass' } else { 'FAIL' }), $r.Phase, $r.CpuPercentOfOneCore)
        if (-not $ok) { $failed = $true }
    }
} finally {
    if ($app -and -not $app.HasExited) { Stop-Process -Id $app.Id -Force }
    Stop-Process -Id $probe.Id -Force -ErrorAction SilentlyContinue
    Remove-Item Env:RADIOX_COMPANION_DIR -ErrorAction SilentlyContinue
}
if ($failed) { exit 1 }
exit 0
