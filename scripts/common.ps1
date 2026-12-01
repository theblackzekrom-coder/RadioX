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

# The ReShade v6.8.0 source tree (headers for the add-on, compiler for the shader).
function Get-ReShadeSdk {
    $sdk = if ($env:RESHADE_SDK) { $env:RESHADE_SDK } else { Join-Path $Root '..\reshade-sdk' }
    if (-not (Test-Path (Join-Path $sdk 'include\reshade.hpp'))) {
        throw "ReShade source not found at $sdk. Clone https://github.com/crosire/reshade (tag v6.8.0) there or set RESHADE_SDK."
    }
    (Resolve-Path $sdk).Path
}
