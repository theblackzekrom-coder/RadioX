# Builds and runs every test that does not need the game.
#
#   scripts\test.ps1              build, then test
#   scripts\test.ps1 -SkipBuild   test what is already built
#
# The dashboard tests start a stand-in server on ports 8190-8194 (one briefly
# listens on the network) and drive Microsoft Edge headless; they need a network
# adapter, an audio output device and a free UDP port 5391; the Any app test
# plays a very quiet tone for a few seconds. The DLL test needs port 8103, which the mod
# uses, so close the game first. Nothing in the game folder is touched.
param([switch]$SkipBuild, [string]$LibrespotcRoot, [string]$AirplaycRoot)
. (Join-Path $PSScriptRoot 'common.ps1')

if (-not $SkipBuild) {
    & (Join-Path $PSScriptRoot 'build.ps1') -LibrespotcRoot $LibrespotcRoot -AirplaycRoot $AirplaycRoot
}
$probe = Join-Path $Root 'bridge\bin\probe'
$output = Join-Path $probe 'test-output'
if (Test-Path $output) { Remove-Item -Recurse -Force $output }
New-Item -ItemType Directory -Force $output | Out-Null
$results = [ordered]@{}
# While the game is open, the tests that use its port or follow its process are
# skipped (never run against a live game session).
$gameRunning = [bool](Get-Process -Name 'ForzaHorizon*' -ErrorAction SilentlyContinue)
function Skip-Test([string]$Name) {
    Write-Host "== $Name (skipped: the game is running)"
    $script:results[$Name] = [pscustomobject]@{ Test = $Name; Passed = 0; Failed = 0; Result = 'skipped (game running)' }
}

function Invoke-Test([string]$Name, [scriptblock]$Body) {
    Write-Host "== $Name"
    $log = Join-Path $output "$Name.log"
    $ErrorActionPreference = 'Continue'
    & $Body | Out-File -Encoding utf8 $log
    $code = $LASTEXITCODE
    $lines = Get-Content $log
    $passed = @($lines | Where-Object { $_ -match '^pass ' }).Count
    $failed = @($lines | Where-Object { $_ -match '^FAIL ' }).Count
    $lines | Where-Object { $_ -match '^FAIL ' } | ForEach-Object { Write-Host $_ }
    $ok = $code -eq 0 -and $failed -eq 0
    $script:results[$Name] = [pscustomobject]@{ Test = $Name; Passed = $passed
        Failed = $failed; Result = $(if ($ok) { 'ok' } else { "FAILED (exit $code)" }) }
}

Invoke-Test 'engine-and-skip' {
    & (Join-Path $probe 'rattle_test.exe') (Join-Path $Root 'bridge\data\cars.json')
}
Invoke-Test 'safety-and-access' { & (Join-Path $probe 'safety_test.exe') }
Invoke-Test 'haptics' { & (Join-Path $probe 'haptics_test.exe') }
Invoke-Test 'cabin-acoustics' { & (Join-Path $probe 'cabin_test.exe') }
Invoke-Test 'sources-and-hud' {
    & (Join-Path $probe 'hud_test.exe') (Join-Path $output 'hud')
}
# The block sees Invoke-Test's variables, so the loop uses its own name.
foreach ($suite in 'transport', 'car_audio', 'safety', 'any_app', 'hud_live', 'buttons', 'gear') {
    Invoke-Test "dashboard-$suite" {
        & node (Join-Path $Root "tests\ui\$suite.mjs") (Join-Path $output $suite)
    }
}

# The companion app: unit and client tests, no lint warnings, licenses, and
# memory and processor use over two minutes.
Invoke-Test 'app-tests' {
    Push-Location (Join-Path $Root 'companion')
    try {
        & cargo test --release --locked 2>&1 | ForEach-Object {
            if ("$_" -match '^test (.*) \.\.\. ok$') { "pass  $($Matches[1])" }
            elseif ("$_" -match '^test (.*) \.\.\. FAILED$') { "FAIL  $($Matches[1])" }
            else { "$_" }
        }
    } finally { Pop-Location }
}
Invoke-Test 'app-lint' {
    Push-Location (Join-Path $Root 'companion')
    try {
        & cargo clippy --release --locked --all-targets -- -D warnings 2>&1 | ForEach-Object { "$_" }
        if ($LASTEXITCODE -eq 0) { 'pass  cargo clippy: no warnings' } else { 'FAIL  cargo clippy' }
        $code = $LASTEXITCODE
        & cargo fmt --check 2>&1 | ForEach-Object { "$_" }
        if ($LASTEXITCODE -eq 0) { 'pass  cargo fmt' } else { 'FAIL  cargo fmt'; $code = 1 }
        & python -I (Join-Path $Root 'scripts\gen-rust-licenses.py') --check 2>&1 |
            ForEach-Object { "$_" }
        if ($LASTEXITCODE -eq 0) { 'pass  Rust licenses listed and compatible' }
        else { 'FAIL  Rust license list'; $code = 1 }
        cmd /c "exit $code"
    } finally { Pop-Location }
}
Invoke-Test 'app-resources' {
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $Root 'tests\app\measure.ps1') `
        -Seconds 40 -Out (Join-Path $output 'app')
}

# The app's buttons, tray, single instance and start with the game.
if ($gameRunning) { Skip-Test 'app-behaviour' } else { Invoke-Test 'app-behaviour' {
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $Root 'tests\app\behaviour.ps1') `
        -Out (Join-Path $output 'app-behaviour')
} }

# The built version.dll itself, in a stand-in process in a temporary folder.
if ($gameRunning) { Skip-Test 'dll-smoke' } else { Invoke-Test 'dll-smoke' {
    & node (Join-Path $Root 'tests\dll\smoke.mjs') (Join-Path $output 'dll')
} }

# The screen shake shader, compiled with ReShade's own effect compiler.
Invoke-Test 'shader-compile' {
    $sdk = Get-ReShadeSdk
    $fx = Join-Path $probe 'fxc'
    $compiler = Join-Path $fx 'fxc.exe'
    $tests = Join-Path $Root 'tests\shader'
    if (-not (Test-Path $compiler)) {
        New-Item -ItemType Directory -Force $fx | Out-Null
        $sources = @("$sdk\tools\fxc.cpp") + @('effect_lexer', 'effect_preprocessor',
            'effect_parser_exp', 'effect_parser_stmt', 'effect_expression', 'effect_symbol_table',
            'effect_codegen_hlsl', 'effect_codegen_glsl', 'effect_codegen_dxbc' |
            ForEach-Object { "$sdk\source\$_.cpp" }) + @("$tests\stub.cpp")
        $quoted = ($sources | ForEach-Object { '"' + $_ + '"' }) -join ' '
        Invoke-VcCommand "cl /nologo /std:c++20 /Zc:char8_t- /EHsc /O1 /MT /W0 /DNOMINMAX /I`"$tests`" /I`"$sdk\source`" /Fo`"$fx\\`" /Fe`"$compiler`" $quoted d3dcompiler.lib" |
            Out-Null
    }
    $shader = Join-Path $Root 'reshade\Shaders\BassShake.fx'
    foreach ($entry in 'BassShakePS', 'PostProcessVS') {
        $binary = Join-Path $output "$entry.cso"
        # The compiler knows functions by their mangled names.
        & $compiler --dxbc --width 1920 --height 1080 -I $tests -E "F__$entry" -Fo $binary $shader
        if ($LASTEXITCODE -eq 0 -and (Test-Path $binary) -and (Get-Item $binary).Length -gt 100) {
            "pass  BassShake.fx $entry compiles"
        } else {
            "FAIL  BassShake.fx $entry"
        }
    }
}

# Built files that the release ships.
Invoke-Test 'build-outputs' {
    foreach ($file in 'bridge\bin\version.dll', 'bridge\ui\dist\index.html',
        'companion\target\release\RadioX.exe',
        'reshade\bin\RadioXRattle.addon64') {
        if (Test-Path (Join-Path $Root $file)) { "pass  $file" } else { "FAIL  $file missing" }
    }
    $dll = [Text.Encoding]::ASCII.GetString(
        [IO.File]::ReadAllBytes((Join-Path $Root 'bridge\bin\version.dll')))
    if ($dll.Contains($VersionInfo.version)) { "pass  version.dll carries $($VersionInfo.version)" }
    else { 'FAIL  version.dll does not carry the version from version.json' }
    $app = (Get-Item (Join-Path $Root 'companion\target\release\RadioX.exe')).VersionInfo
    if ($app.ProductVersion -eq $VersionInfo.version) { 'pass  RadioX.exe carries the version' }
    else { "FAIL  RadioX.exe says $($app.ProductVersion)" }
    $symbols = Join-Path $Root 'companion\target\release\RadioX.pdb'
    if (Test-Path $symbols) { 'pass  RadioX.pdb kept for debugging' } else { 'FAIL  no RadioX.pdb' }
    $notices = Get-Content -Raw (Join-Path $Root 'THIRD_PARTY_NOTICES.md')
    foreach ($commit in $VersionInfo.libraries.PSObject.Properties) {
        if ($notices.Contains($commit.Value)) { "pass  notices name the $($commit.Name) commit" }
        else { "FAIL  THIRD_PARTY_NOTICES.md lacks the $($commit.Name) commit" }
    }
    cmd /c exit 0
}

$results.Values | Format-Table -AutoSize | Out-String | Write-Host
Write-Host "Logs and screenshots: $output"
$skipped = @($results.Values | Where-Object { $_.Result -like 'skipped*' })
$bad = @($results.Values | Where-Object { $_.Result -ne 'ok' -and $_.Result -notlike 'skipped*' })
if ($bad) { throw "Tests failed: $(($bad | ForEach-Object { $_.Test }) -join ', ')" }
Write-Host ('All tests that ran passed ({0} checks){1}.' -f ($results.Values | Measure-Object Passed -Sum).Sum, $(if ($skipped) { ', ' + $skipped.Count + ' skipped because the game is running' } else { '' }))
