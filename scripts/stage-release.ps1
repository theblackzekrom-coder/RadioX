# Packages a built tree into dist\spotify-radio.zip, laid out for extraction
# into the game folder. Build bridge\ui and the Release|x64 solution first.
param(
    [string]$Version = 'car-audio-2',
    [string]$LibrespotcRoot,
    [string]$AirplaycRoot
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
if (-not $LibrespotcRoot) { $LibrespotcRoot = Join-Path $root '..\librespotclib' }
if (-not $AirplaycRoot) { $AirplaycRoot = Join-Path $root '..\airplayclib' }

$dll = Join-Path $root 'bridge\bin\version.dll'
$ui = Join-Path $root 'bridge\ui\dist'
foreach ($required in $dll, (Join-Path $ui 'index.html')) {
    if (-not (Test-Path $required)) { throw "Missing build output: $required" }
}

$stage = Join-Path $root 'dist\release'
$zip = Join-Path $root 'dist\spotify-radio.zip'
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
$mod = Join-Path $stage 'spotify-radio'
$licenses = Join-Path $mod 'licenses'
New-Item -ItemType Directory -Force (Join-Path $mod 'ui'), $licenses | Out-Null

Copy-Item $dll $stage
Copy-Item -Recurse $ui (Join-Path $mod 'ui\dist')
Copy-Item -Recurse (Join-Path $root 'bridge\locales') (Join-Path $mod 'locales')
Set-Content -Encoding ascii (Join-Path $mod 'ui\dist\release.json') `
    "{`"version`": `"$Version`"}"

Copy-Item (Join-Path $root 'LICENSE'), (Join-Path $root 'THIRD_PARTY_NOTICES.md'),
    (Join-Path $root 'README.md') $licenses
Copy-Item (Join-Path $root 'LICENSES\*') $licenses
# Notices of the statically linked libraries.
foreach ($library in $LibrespotcRoot, $AirplaycRoot) {
    $name = Split-Path (Resolve-Path $library) -Leaf
    $target = New-Item -ItemType Directory -Force (Join-Path $licenses $name)
    Copy-Item (Join-Path $library 'LICENSE'),
        (Join-Path $library 'THIRD_PARTY_NOTICES.md') $target
    Get-ChildItem -Recurse -File (Join-Path $library 'deps'),
        (Join-Path $library 'LICENSES') -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -match 'LICENSE|COPYING|NOTICE|\.txt$' } |
        ForEach-Object {
            Copy-Item $_.FullName (Join-Path $target "$($_.Directory.Name)-$($_.Name)")
        }
}

# CarOrdinal table for Car Audio (source and license are noted inside).
Copy-Item (Join-Path $root 'bridge\data\cars.json') $mod

# Folder for the user's optional rattle samples.
$rattles = New-Item -ItemType Directory -Force (Join-Path $mod 'rattles')
Set-Content -Encoding ascii (Join-Path $rattles 'README.txt') `
    ('Optional WAV layers: trunk, plate, rear_glass, door_left, door_right, ' +
     'dash, mirror_left, mirror_right (.wav). See licenses\README.md.')

# Optional ReShade screen shake. Kept in its own folder so that extracting the
# zip never touches an existing ReShade installation.
$addon = Join-Path $root 'reshade\bin\SpotifyRadioRattle.addon64'
if (Test-Path $addon) {
    $shake = New-Item -ItemType Directory -Force (Join-Path $stage 'bass-shake-optional')
    Copy-Item $addon, (Join-Path $root 'reshade\Shaders\BassShake.fx') $shake
} else {
    Write-Warning 'ReShade add-on not built; zip has no screen shake files.'
}

if (Test-Path $zip) { Remove-Item -Force $zip }
Compress-Archive -Path (Join-Path $stage '*') -DestinationPath $zip
Write-Output "Staged $zip"
