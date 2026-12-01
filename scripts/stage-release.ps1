# Packages a built tree into dist\<slug>-v<version>.zip, laid out for extraction
# into the game folder. Run scripts\build.ps1 first (or scripts\release.ps1,
# which does everything).
#
#   version.dll
#   radiox\          dashboard, languages, car table, licenses
#   radiox\app\RadioX.exe   the companion app (optional to run)
#   optional\bass-shake\    ReShade add-on and shader; copied by hand if wanted
. (Join-Path $PSScriptRoot 'common.ps1')

$dll = Join-Path $Root 'bridge\bin\version.dll'
$ui = Join-Path $Root 'bridge\ui\dist'
$addon = Join-Path $Root 'reshade\bin\RadioXRattle.addon64'
$app = Join-Path $Root 'companion\target\release\RadioX.exe'
foreach ($required in $dll, (Join-Path $ui 'index.html'), $addon, $app) {
    if (-not (Test-Path $required)) { throw "Missing build output: $required" }
}

$dist = Join-Path $Root 'dist'
$stage = Join-Path $dist 'release'
$zip = Join-Path $dist "$($VersionInfo.slug)-v$($VersionInfo.version).zip"
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
$mod = Join-Path $stage 'radiox'
$licenses = Join-Path $mod 'licenses'
$shake = Join-Path $stage 'optional\bass-shake'
New-Item -ItemType Directory -Force (Join-Path $mod 'ui'), $licenses, $shake | Out-Null

Copy-Item $dll $stage
New-Item -ItemType Directory -Force (Join-Path $mod 'app') | Out-Null
Copy-Item $app (Join-Path $mod 'app')
Copy-Item -Recurse $ui (Join-Path $mod 'ui\dist')
Copy-Item -Recurse (Join-Path $Root 'bridge\locales') (Join-Path $mod 'locales')
Copy-Item -Recurse (Join-Path $Root 'bridge\logos') (Join-Path $mod 'logos')
# CarOrdinal table for Car Audio (source and license are noted inside).
Copy-Item (Join-Path $Root 'bridge\data\cars.json') $mod
Copy-Item (Join-Path $Root 'README.md'), (Join-Path $Root 'CHANGELOG.md') $mod

Copy-Item (Join-Path $Root 'LICENSE'), (Join-Path $Root 'THIRD_PARTY_NOTICES.md') $licenses
Copy-Item (Join-Path $Root 'LICENSES\*') $licenses
$source = @(
    "$($VersionInfo.name) $($VersionInfo.version) - GPL-3.0-only",
    '',
    'Complete corresponding source:',
    "  https://github.com/$($VersionInfo.forkRepo) at tag v$($VersionInfo.version)"
)
foreach ($library in $VersionInfo.libraries.PSObject.Properties) {
    $source += "  https://github.com/matkhl/$($library.Name) at commit $($library.Value)"
}
$source += '', 'The release page also attaches source archives of both libraries.',
    'RadioX.exe is built from companion/ with the crate versions in Cargo.lock',
    '(sources on crates.io); see rust-crates.txt.'
Set-Content -Encoding utf8 (Join-Path $licenses 'SOURCE.txt') $source

# Double-click to open the app on its install page.
Set-Content -Encoding ascii (Join-Path $stage 'Install RadioX.cmd') `
    '@start "" "%~dp0radiox\app\RadioX.exe" --setup'

# Folder for the user's optional rattle samples.
$rattles = New-Item -ItemType Directory -Force (Join-Path $mod 'rattles')
Set-Content -Encoding ascii (Join-Path $rattles 'README.txt') `
    ('Optional WAV layers: trunk, plate, rear_glass, door_left, door_right, ' +
     'dash, mirror_left, mirror_right (.wav). See ..\README.md.')

# Optional screen shake, kept apart so extracting never touches a ReShade install.
Copy-Item $addon, (Join-Path $Root 'reshade\Shaders\BassShake.fx'),
    (Join-Path $Root 'reshade\README.md') $shake
Copy-Item (Join-Path $Root 'LICENSE'),
    (Join-Path $Root 'LICENSES\reshade-BSD-3-Clause.txt') $shake

# Nothing personal may ship.
$forbidden = Get-ChildItem -Recurse -File $stage | Where-Object {
    $_.Name -match '^(options|rattle|radio-stations)\.json$|\.log$|^session\.state$|credentials'
}
if ($forbidden) { throw "User files in the package: $($forbidden.FullName -join ', ')" }

# Written entry by entry: Compress-Archive on Windows PowerShell stores
# backslashes, which some unzip tools and mod managers reject.
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
if (Test-Path $zip) { Remove-Item -Force $zip }
$archive = [IO.Compression.ZipFile]::Open($zip, 'Create')
try {
    $base = (Resolve-Path $stage).Path.Length + 1
    foreach ($file in Get-ChildItem -Recurse -File $stage | Sort-Object FullName) {
        $name = $file.FullName.Substring($base).Replace('\', '/')
        [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile(
            $archive, $file.FullName, $name, 'Optimal')
    }
} finally { $archive.Dispose() }
Write-Host "Staged $zip"
$zip
