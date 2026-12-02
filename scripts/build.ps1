# Builds everything that is shipped or tested.
#
#   scripts\build.ps1                 mod, dashboard, app, test tools, add-on
#   scripts\build.ps1 -Only mod,ui    some of: ui, mod, app, tools, addon
#
# Needs Visual Studio 2022 C++ build tools (v143), Node.js, the librespotclib
# and airplayclib Release|x64 builds, and for the add-on the ReShade v6.8.0
# headers. Clone those beside this repository, name their parent folder in
# local.paths.json ({"deps": "..\\folder"}) or RADIOX_DEPS, or pass the folders.
# The companion app needs a stable Rust toolchain (x86_64-pc-windows-msvc).
param(
    [ValidateSet('ui', 'mod', 'app', 'tools', 'addon')]
    [string[]]$Only = @('ui', 'mod', 'app', 'tools', 'addon'),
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
    if (-not $LibrespotcRoot) { $LibrespotcRoot = Get-DependencyPath 'librespotclib' }
    if (-not $AirplaycRoot) { $AirplaycRoot = Get-DependencyPath 'airplayclib' }
    $arguments += "/p:LibrespotcRoot=$LibrespotcRoot", "/p:AirplaycRoot=$AirplaycRoot"
    $quoted = $arguments | ForEach-Object { '"' + $_ + '"' }
    Invoke-VcCommand ('msbuild ' + ($quoted -join ' '))
}
if ('app' -in $Only) {
    if (-not (Get-Command cargo -ErrorAction SilentlyContinue)) {
        throw 'Rust is needed for the companion app: install it from https://rustup.rs'
    }
    Push-Location (Join-Path $Root 'companion')
    try { Invoke-Checked cargo build --release --locked } finally { Pop-Location }
}
if ('tools' -in $Only) {
    Invoke-VcCommand "`"$Root\bridge\tools\build_rattle_test.cmd`""
    Invoke-VcCommand "`"$Root\bridge\tools\build_probe.cmd`""
    Invoke-VcCommand "`"$Root\bridge\tools\build_haptics_test.cmd`""
    Invoke-VcCommand "`"$Root\bridge\tools\build_cabin_test.cmd`""
    Invoke-VcCommand "`"$Root\bridge\tools\build_controller_probe.cmd`""
}
if ('addon' -in $Only) {
    $env:RESHADE_SDK = Get-ReShadeSdk
    Invoke-VcCommand "`"$Root\reshade\addon\build_addon.cmd`""
}
Write-Host "Built: $($Only -join ', ')"
