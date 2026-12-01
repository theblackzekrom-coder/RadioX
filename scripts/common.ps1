# Shared by the build, test, packaging and release scripts. Dot-source it.
$ErrorActionPreference = 'Stop'
$Root = Split-Path $PSScriptRoot -Parent
$VersionInfo = Get-Content -Raw -Encoding UTF8 (Join-Path $Root 'version.json') |
    ConvertFrom-Json

# Runs a native command and stops on a non-zero exit code.
function Invoke-Checked {
    $command = $args[0]
    # Always an array: splatting a lone string passes it wrongly.
    $rest = @($args | Select-Object -Skip 1)
    # Tools such as git write progress to stderr; only the exit code counts.
    $ErrorActionPreference = 'Continue'
    & $command @rest
    if ($LASTEXITCODE -ne 0) { throw "'$command $rest' failed with exit code $LASTEXITCODE" }
}

function Get-VcVars {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path $vswhere)) { throw 'Visual Studio installer (vswhere) not found' }
    $install = & $vswhere -latest -products * `
        -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $install) { throw 'Visual Studio C++ build tools not found' }
    Join-Path $install 'VC\Auxiliary\Build\vcvars64.bat'
}

# Runs one command line inside an x64 Visual Studio command prompt.
function Invoke-VcCommand([string]$CommandLine) {
    $vcvars = Get-VcVars
    $script = Join-Path ([IO.Path]::GetTempPath()) "sr-build-$PID.cmd"
    Set-Content -Encoding ascii $script "@echo off`r`ncall `"$vcvars`" >nul 2>&1 || exit /b 1`r`ncall $CommandLine"
    $ErrorActionPreference = 'Continue'
    try {
        & cmd.exe /d /c $script
        if ($LASTEXITCODE -ne 0) { throw "Build command failed ($LASTEXITCODE): $CommandLine" }
    } finally { Remove-Item -Force $script -ErrorAction SilentlyContinue }
}

# A dependency cloned outside this repository: librespotclib, airplayclib or
# reshade-sdk. Looked for in RADIOX_DEPS, then in the "deps" folder named by
# local.paths.json (not committed), then beside this repository.
function Get-DependencyPath([string]$Name) {
    $folders = @()
    if ($env:RADIOX_DEPS) { $folders += $env:RADIOX_DEPS }
    $local = Join-Path $Root 'local.paths.json'
    if (Test-Path $local) {
        $deps = (Get-Content -Raw $local | ConvertFrom-Json).deps
        if (-not [IO.Path]::IsPathRooted($deps)) { $deps = Join-Path $Root $deps }
        $folders += $deps
    }
    $folders += Join-Path $Root '..'
    foreach ($folder in $folders) {
        $path = Join-Path $folder $Name
        if (Test-Path $path) { return (Resolve-Path $path).Path }
    }
    Join-Path $Root "..\$Name"
}

# The GitHub CLI: RADIOX_GH, then PATH, then a portable copy in the user's
# Programs folder. Null if there is none.
function Get-GhPath {
    $candidates = @($env:RADIOX_GH, (Get-Command gh -ErrorAction SilentlyContinue).Source,
        (Join-Path $env:LOCALAPPDATA 'Programs\gh-portable\bin\gh.exe'))
    foreach ($path in $candidates) {
        if ($path -and (Test-Path $path)) { return $path }
    }
}

# The ReShade v6.8.0 source tree (headers for the add-on, compiler for the shader).
function Get-ReShadeSdk {
    $sdk = if ($env:RESHADE_SDK) { $env:RESHADE_SDK } else { Get-DependencyPath 'reshade-sdk' }
    if (-not (Test-Path (Join-Path $sdk 'include\reshade.hpp'))) {
        throw "ReShade source not found at $sdk. Clone https://github.com/crosire/reshade (tag v6.8.0) there or set RESHADE_SDK."
    }
    (Resolve-Path $sdk).Path
}
