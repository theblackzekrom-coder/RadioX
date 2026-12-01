# Creates (or updates) the public GitHub repository: a fork of the upstream mod
# under the name in version.json, with its description and topics, and pushes
# this branch to it. No release is made; that is scripts\release.ps1.
#
#   scripts\publish-repo.ps1 -DryRun
#   scripts\publish-repo.ps1
#
# Sign in first with: gh auth login
param([switch]$DryRun)
. (Join-Path $PSScriptRoot 'common.ps1')

$fork = $VersionInfo.forkRepo
$upstream = $VersionInfo.upstreamRepo
$owner, $name = $fork.Split('/')
$branch = $VersionInfo.releaseBranch
$url = "https://github.com/$fork.git"
if ($fork -ieq $upstream) { throw 'version.json: forkRepo must not be the upstream repository' }

$gh = (Get-Command gh -ErrorAction SilentlyContinue).Source
if (-not $gh) { $gh = $env:RADIOX_GH }
if (-not $gh -or -not (Test-Path $gh)) {
    throw 'GitHub CLI (gh) not found: install it, or set RADIOX_GH to gh.exe.'
}

function Get-Output {
    # No named parameter: git's -C would be taken for it.
    $command = $args[0]
    $rest = @($args | Select-Object -Skip 1)
    $ErrorActionPreference = 'Continue'
    $out = & $command @rest 2>$null
    if ($LASTEXITCODE -ne 0) { return $null }
    ($out -join "`n").Trim()
}

if (Get-Output git -C $Root status --porcelain) { throw 'Commit your changes first.' }
if ((Get-Output git -C $Root branch --show-current) -ne $branch) { throw "Check out $branch first." }
# Commit authors become public. Refuse anything but GitHub no-reply addresses.
$authors = Get-Output git -C $Root log '--format=%ae%n%ce'
$exposed = @($authors -split "`n" | Where-Object { $_ -and $_ -notmatch '@users\.noreply\.github\.com$' })
if ($exposed) {
    throw "$($exposed.Count) commit author or committer entries use a personal address. Rewrite them to your GitHub no-reply address before publishing."
}

$login = Get-Output $gh api user --jq .login
if (-not $login) { throw 'Not signed in: run gh auth login.' }
if ($login -ine $owner) { throw "Signed in as $login, but version.json publishes to $owner." }
$existing = Get-Output $gh repo view $fork --json isFork,parent
if ($existing) {
    $info = $existing | ConvertFrom-Json
    if (-not $info.isFork -or "$($info.parent.owner.login)/$($info.parent.name)" -ine $upstream) {
        throw "$fork exists but is not a fork of $upstream. Nothing changed."
    }
}
$remote = Get-Output git -C $Root remote get-url origin
if ($remote -and $remote -notmatch "github\.com[:/]$([regex]::Escape($fork))(\.git)?/?$") {
    throw "The 'origin' remote points at $remote, not $fork."
}

$edit = @('repo', 'edit', $fork, '--description', $VersionInfo.description,
    '--enable-issues', '--default-branch', $branch)
foreach ($topic in $VersionInfo.topics) { $edit += '--add-topic', $topic }

if ($DryRun) {
    Write-Host 'Dry run. A real run would:'
    if (-not $existing) { Write-Host "  gh repo fork $upstream --clone=false --fork-name $name" }
    if (-not $remote) { Write-Host "  git remote add origin $url" }
    Write-Host "  git push -u origin ${branch}:$branch"
    Write-Host "  gh $($edit -join ' ')"
    return
}

if (-not $existing) {
    Invoke-Checked $gh repo fork $upstream --clone=false --fork-name $name
    # GitHub creates forks in the background.
    for ($i = 0; $i -lt 30 -and -not (Get-Output $gh repo view $fork --json name); $i++) {
        Start-Sleep -Seconds 2
    }
}
if (-not $remote) { Invoke-Checked git -C $Root remote add origin $url }
# Use the CLI's sign-in for this push, without changing the machine's git settings.
$helper = "!'$($gh -replace '\\', '/')' auth git-credential"
Invoke-Checked git -C $Root -c 'credential.helper=' -c "credential.helper=$helper" `
    push -u origin "${branch}:$branch"
Invoke-Checked $gh @edit
Write-Host "Published: https://github.com/$fork"
