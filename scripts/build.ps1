# Builds everything that is shipped or tested.
#
#   scripts\build.ps1                 mod, dashboard, test tools, ReShade add-on
#   scripts\build.ps1 -Only mod,ui    some of: ui, mod, tools, addon
#
# Needs Visual Studio 2022 C++ build tools (v143), Node.js, the librespotclib
# and airplayclib Release|x64 builds (cloned beside this repository, or pass
# their folders), and for the add-on the ReShade v6.8.0 headers (RESHADE_SDK).
param(
    [ValidateSet('ui', 'mod', 'tools', 'addon')]
    [string[]]$Only = @('ui', 'mod', 'tools', 'addon'),
    [string]$LibrespotcRoot,
    [string]$AirplaycRoot
)
. (Join-Path $PSScriptRoot 'common.ps1')

if ('ui' -in $Only) {
    Push-Location (Join-Path $Root 'bridge\ui')
    try {
        if (-not (Test-Path 'node_modules')) { Invoke-Checked npm ci }
        Invoke-Checked npm run build
    } finally { Pop-Location }
}
if ('mod' -in $Only) {
    $arguments = @((Join-Path $Root 'bridge\version.vcxproj'),
        '/p:Configuration=Release', '/p:Platform=x64', '/m', '/v:minimal', '/nologo')
    if ($LibrespotcRoot) { $arguments += "/p:LibrespotcRoot=$LibrespotcRoot" }
    if ($AirplaycRoot) { $arguments += "/p:AirplaycRoot=$AirplaycRoot" }
    $quoted = $arguments | ForEach-Object { '"' + $_ + '"' }
    Invoke-VcCommand ('msbuild ' + ($quoted -join ' '))
}
if ('tools' -in $Only) {
    Invoke-VcCommand "`"$Root\bridge\tools\build_rattle_test.cmd`""
    Invoke-VcCommand "`"$Root\bridge\tools\build_probe.cmd`""
}
if ('addon' -in $Only) {
    Invoke-VcCommand "`"$Root\reshade\addon\build_addon.cmd`""
}
Write-Host "Built: $($Only -join ', ')"
