# Cuts a DRAFT GitHub release on your fork.
#
#   scripts\release.ps1 -DryRun       everything except tagging and uploading
#   scripts\release.ps1               the real thing
#   scripts\release.ps1 -CreateFork   also create the fork if you have none yet
#
# To publish only the source and set up the repository page, use
# scripts\publish-repo.ps1.
#
# It checks for a clean working tree, builds, runs every test, packages the zip,
# writes its SHA-256, tags v<version>, pushes the branch and tag to your fork and
# creates a draft release with the zip, checksum, library sources and the
# CHANGELOG section as notes. It never pushes to upstream, never opens a pull
# request and never publishes a release: you do that on the website.
#
# Needs the GitHub CLI once:  winget install --id GitHub.cli   then   gh auth login
param([switch]$DryRun, [switch]$CreateFork, [string]$LibrespotcRoot, [string]$AirplaycRoot)
. (Join-Path $PSScriptRoot 'common.ps1')

$version = $VersionInfo.version
$tag = "v$version"
$fork = $VersionInfo.forkRepo
$upstream = $VersionInfo.upstreamRepo
$branch = $VersionInfo.releaseBranch
$forkUrl = "https://github.com/$fork.git"
$Remote = 'origin' 
$forkName = $fork.Split('/')[-1]
$problems = @()

function Test-ForkUrl([string]$Url) {
    $Url -match "github\.com[:/]$([regex]::Escape($fork))(\.git)?/?$"
}

# A dry run reports what would stop a real run instead of stopping.
function Stop-OrNote([string]$Message) {
    if ($DryRun) { Write-Warning $Message; $script:problems += $Message }
    else { throw $Message }
}
function Get-GitOutput {
    $ErrorActionPreference = 'Continue'
    $out = & git -C $Root @args 2>$null
    if ($LASTEXITCODE -ne 0) { return $null }
    ($out -join "`n").Trim()
}

Write-Host "== Checks for $tag"
if ($fork -ieq $upstream) { throw 'version.json: forkRepo must not be the upstream repository' }
if ($fork -notmatch '^[\w.-]+/[\w.-]+$') { throw 'version.json: forkRepo must be owner/name' }
if (Get-GitOutput status --porcelain) {
    throw 'The working tree is not clean. Commit or stash your changes first.'
}
$current = Get-GitOutput branch --show-current
if ($current -ne $branch) { throw "Check out $branch first (now on '$current')." }
$head = Get-GitOutput rev-parse HEAD

$changelog = Get-Content -Raw -Encoding UTF8 (Join-Path $Root 'CHANGELOG.md')
$section = [regex]::Match($changelog,
    "(?ms)^## \[$([regex]::Escape($version))\][^\r\n]*\r?\n(.*?)(?=^## |\z)")
if (-not $section.Success -or -not $section.Groups[1].Value.Trim()) {
    throw "CHANGELOG.md has no section '## [$version]'."
}
$tagged = Get-GitOutput rev-list -n 1 $tag
if ($tagged -and $tagged -ne $head) {
    throw "Tag $tag already points at another commit. Raise the version in version.json."
}

$libraryRoots = @{
    librespotclib = $(if ($LibrespotcRoot) { $LibrespotcRoot } else { Get-DependencyPath 'librespotclib' })
    airplayclib   = $(if ($AirplaycRoot) { $AirplaycRoot } else { Get-DependencyPath 'airplayclib' })
}
foreach ($library in $VersionInfo.libraries.PSObject.Properties) {
    $path = $libraryRoots[$library.Name]
    $ErrorActionPreference = 'Continue'
    $commit = (& git -C $path rev-parse HEAD 2>$null)
    $dirty = (& git -C $path status --porcelain --untracked-files=no 2>$null)
    $ErrorActionPreference = 'Stop'
    if ($commit -ne $library.Value -or $dirty) {
        throw "$($library.Name) must be a clean checkout of $($library.Value) (the notices name it). Rebuild it if you change the commit."
    }
}

$remoteUrl = Get-GitOutput remote get-url $Remote
if ($remoteUrl -and -not (Test-ForkUrl $remoteUrl)) {
    throw "The '$Remote' remote points at $remoteUrl, not $fork. Fix it or version.json."
}

$gh = Get-Command gh -ErrorAction SilentlyContinue
$forkExists = $false
if (-not $gh) {
    Stop-OrNote 'GitHub CLI (gh) is not installed: winget install --id GitHub.cli, then gh auth login.'
} else {
    $ErrorActionPreference = 'Continue'
    & gh auth status *> $null
    $signedIn = $LASTEXITCODE -eq 0
    if ($signedIn) {
        & gh repo view $fork --json name *> $null
        $forkExists = $LASTEXITCODE -eq 0
        & gh release view $tag --repo $fork *> $null
        $released = $LASTEXITCODE -eq 0
    }
    $ErrorActionPreference = 'Stop'
    if (-not $signedIn) { Stop-OrNote 'GitHub CLI is not signed in: gh auth login.' }
    elseif (-not $forkExists -and -not $CreateFork) {
        Stop-OrNote "Fork $fork not found. Fork $upstream on GitHub, or run with -CreateFork."
    } elseif ($released) { Stop-OrNote "A release for $tag already exists on $fork." }
}

Write-Host '== Build and test'
& (Join-Path $PSScriptRoot 'test.ps1') -LibrespotcRoot $LibrespotcRoot -AirplaycRoot $AirplaycRoot
if (Get-GitOutput status --porcelain) {
    throw 'Building changed tracked files; commit them and run again.'
}

Write-Host '== Package'
$zip = & (Join-Path $PSScriptRoot 'stage-release.ps1') | Select-Object -Last 1
$dist = Split-Path $zip -Parent
$hash = (Get-FileHash -Algorithm SHA256 $zip).Hash.ToLowerInvariant()
$name = Split-Path $zip -Leaf
$checksum = "$zip.sha256"
Set-Content -Encoding ascii $checksum "$hash  $name"
$assets = @($zip, $checksum)
foreach ($library in $VersionInfo.libraries.PSObject.Properties) {
    $short = $library.Value.Substring(0, 8)
    $archive = Join-Path $dist "source-$($library.Name)-$short.zip"
    Invoke-Checked git -C $libraryRoots[$library.Name] archive --format=zip `
        "--prefix=$($library.Name)-$short/" -o $archive $library.Value
    $assets += $archive
}
$notes = Join-Path $dist "release-notes-$tag.md"
Set-Content -Encoding utf8 $notes @(
    $section.Groups[1].Value.Trim(),
    '',
    '**Single-player / offline only.** This is an injected DLL; use it at your own risk.',
    '',
    "SHA-256 of ``$name``:",
    '',
    "``````",
    $hash,
    "``````")
Write-Host "Zip:     $zip"
Write-Host "SHA-256: $hash"

$title = "$($VersionInfo.name) $version"
$create = @('release', 'create', $tag, '--repo', $fork, '--draft', '--verify-tag',
    '--title', $title, '--notes-file', $notes)
if ($version.Contains('-')) { $create += '--prerelease' }
$create += $assets

if ($DryRun) {
    Write-Host "`n== Dry run: nothing was tagged, pushed or uploaded. A real run would:"
    if (-not $forkExists -and $CreateFork) {
        Write-Host "  gh repo fork $upstream --clone=false --fork-name $forkName"
    }
    if (-not $remoteUrl) { Write-Host "  git remote add $Remote $forkUrl" }
    if (-not $tagged) { Write-Host "  git tag -a $tag -m `"$title`"" }
    Write-Host "  git push $Remote HEAD:refs/heads/$branch"
    Write-Host "  git push $Remote refs/tags/$tag"
    Write-Host "  gh $(($create | ForEach-Object { if ($_ -match '\s') { '"' + $_ + '"' } else { $_ } }) -join ' ')"
    if ($problems) {
        Write-Host "`nFix before the real run:"
        $problems | ForEach-Object { Write-Host "  - $_" }
    }
    return
}

Write-Host '== Publish a draft'
if (-not $forkExists) {
    Invoke-Checked gh repo fork $upstream --clone=false --fork-name $forkName
}
if (-not $remoteUrl) { Invoke-Checked git -C $Root remote add $Remote $forkUrl }
if (-not $tagged) { Invoke-Checked git -C $Root tag -a $tag -m $title }
# Only ever to the fork, signed in as the GitHub CLI is.
$helper = "!'$($gh.Source -replace '\\', '/')' auth git-credential"
$auth = @('-C', $Root, '-c', 'credential.helper=', '-c', "credential.helper=$helper")
Invoke-Checked git @auth push $Remote "HEAD:refs/heads/$branch"
Invoke-Checked git @auth push $Remote "refs/tags/$tag"
Invoke-Checked gh @create
Write-Host "`nDraft created. Review and publish it at https://github.com/$fork/releases"
