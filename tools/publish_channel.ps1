<#
Point an update channel at a published release: the launcher's updater reads

    https://github.com/<repo>/releases/download/update-channels/<channel>.json

(a plain asset download: no API call, no rate limit) and offers that build
when its commit differs from the installed one.

    pwsh -File tools/publish_channel.ps1 -Channel nightly -Tag nightly-2026-12-08-123 -Assets assets [-Branch main]

-Assets is the folder the publish job verified: the Windows zip and Linux
tarball, their .sha256 files and build-info.json (package_windows.ps1).
Needs gh (GH_TOKEN, GH_REPO) and GITHUB_RUN_ID. A run older than the one that
last wrote the channel never overwrites it, so a late or rerun job cannot move
a channel back.
#>
param(
    [Parameter(Mandatory)][ValidateSet('stable', 'nightly', 'test')][string]$Channel,
    [Parameter(Mandatory)][string]$Tag,
    [Parameter(Mandatory)][string]$Assets,
    [string]$Branch = '',
    [string]$Repo = $env:GH_REPO
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$holder = 'update-channels'
if (-not $Repo) { throw 'GH_REPO (or -Repo) is required' }
$run = [int64]$env:GITHUB_RUN_ID
if ($run -le 0) { throw 'GITHUB_RUN_ID is required' }

$info = Get-Content -Raw -LiteralPath (Join-Path $Assets 'build-info.json') | ConvertFrom-Json
if ($info.channel -ne $Channel) { throw "build-info.json says channel '$($info.channel)', not '$Channel': build.yml was not given channel: $Channel" }
if (-not $info.commit) { throw 'build-info.json has no commit' }

function Get-Package([string]$Name) {
    $file = Join-Path $Assets $Name
    $line = (Get-Content -LiteralPath "$file.sha256" -TotalCount 1).Trim()
    $sha = ($line -split '\s+')[0].ToLowerInvariant()
    if ($sha -notmatch '^[0-9a-f]{64}$') { throw "bad checksum line in $Name.sha256: $line" }
    [ordered]@{
        name   = $Name
        url    = "https://github.com/$Repo/releases/download/$Tag/$Name"
        sha256 = $sha
        size   = (Get-Item -LiteralPath $file).Length
    }
}

$manifest = [ordered]@{
    schema    = 1
    channel   = $Channel
    label     = [string]$info.label
    version   = [string]$info.version
    commit    = [string]$info.commit
    branch    = $Branch
    tag       = $Tag
    published = [DateTime]::UtcNow.ToString('yyyy-MM-ddTHH:mm:ssZ')
    run       = $run
    notes_url = "https://github.com/$Repo/releases/tag/$Tag"
    packages  = [ordered]@{
        windows = Get-Package 'WawConverter-Windows.zip'
        linux   = Get-Package 'WawConverter-Linux-x86_64.tar.gz'
    }
}

$scratch = Join-Path ([IO.Path]::GetTempPath()) "channel-$Channel-$run"
New-Item -ItemType Directory -Force -Path $scratch | Out-Null
try {
    # The full list, so an API error is never mistaken for a missing release (as release.yml does).
    $tags = gh api --paginate "repos/$Repo/releases" --jq '.[].tag_name'
    if ($LASTEXITCODE) { throw 'could not list releases' }
    if ($tags -notcontains $holder) {
        $notes = "Update channel pointers read by the launcher's updater (stable.json, nightly.json, test.json). " +
            'Not a download: each file names the release that channel currently offers.'
        # no --target: the tag only anchors the files (on the default branch; GITHUB_TOKEN cannot tag a commit that changes workflows)
        gh release create $holder --title 'Update channels' --notes $notes --prerelease --latest=false
        # another channel's publish job may have created it at the same moment
        if ($LASTEXITCODE -and ((gh api --paginate "repos/$Repo/releases" --jq '.[].tag_name') -notcontains $holder)) {
            throw "could not create the $holder release"
        }
    }
    else {
        $assetNames = gh release view $holder --json assets --jq '.assets[].name'
        if ($LASTEXITCODE) { throw "could not read the $holder release" }
        if ($assetNames -contains "$Channel.json") {
            gh release download $holder --pattern "$Channel.json" --dir $scratch --clobber
            if ($LASTEXITCODE) { throw "could not download the current $Channel.json" }
            $current = Get-Content -Raw -LiteralPath (Join-Path $scratch "$Channel.json") | ConvertFrom-Json
            if ([int64]$current.run -gt $run) {
                "$Channel already points at $($current.label) from newer run $($current.run); leaving it."
                return
            }
        }
    }
    $path = Join-Path $scratch "$Channel.json"
    [IO.File]::WriteAllText($path, ($manifest | ConvertTo-Json -Depth 5) + "`n", [Text.UTF8Encoding]::new($false))
    gh release upload $holder $path --clobber
    if ($LASTEXITCODE) { throw "could not upload $Channel.json" }
    "$Channel now offers $($manifest.label) ($Tag, $($manifest.commit))."
}
finally { Remove-Item -LiteralPath $scratch -Recurse -Force -ErrorAction SilentlyContinue }
