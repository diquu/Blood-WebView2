$ErrorActionPreference = "Stop"
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$bloodDir = Join-Path $repoRoot ".blood-upstream"
$revision = "e81cbcb1b714fe58b5f7105029795fb684385674"
$patch = Join-Path $repoRoot "patches/blood-0.0.29-host-lease.patch"

if (Test-Path $bloodDir) {
    Remove-Item -Recurse -Force $bloodDir
}
New-Item -ItemType Directory -Path $bloodDir | Out-Null
git -C $bloodDir init
if ($LASTEXITCODE -ne 0) { throw "git init for pinned Blood source failed." }
git -C $bloodDir remote add origin https://github.com/anomalyco/blood.git
if ($LASTEXITCODE -ne 0) { throw "Adding the upstream Blood remote failed." }
git -C $bloodDir fetch --depth 1 origin $revision
if ($LASTEXITCODE -ne 0) { throw "Fetching pinned Blood revision $revision failed." }
git -C $bloodDir checkout --detach FETCH_HEAD
if ($LASTEXITCODE -ne 0) { throw "Checking out pinned Blood revision failed." }

$actual = (git -C $bloodDir rev-parse HEAD).Trim()
if ($LASTEXITCODE -ne 0 -or $actual -ne $revision) {
    throw "Blood source revision mismatch: expected $revision, got $actual"
}

git -C $bloodDir apply --check $patch
if ($LASTEXITCODE -ne 0) { throw "Pinned Blood host-lease patch does not apply cleanly." }
git -C $bloodDir apply --whitespace=error $patch
if ($LASTEXITCODE -ne 0) { throw "Applying the pinned Blood host-lease patch failed." }

# The app workspace is the only workspace for this CI checkout. The upstream
# repository's workspace manifest is irrelevant to this package-only source member.
$upstreamWorkspace = Join-Path $bloodDir "workspace.blood"
if (Test-Path $upstreamWorkspace) {
    Move-Item $upstreamWorkspace (Join-Path $bloodDir "workspace.upstream.blood")
}

$patchedHeader = Join-Path $bloodDir "pkg/ui/ui_win_host_lease.h"
$patchedSource = Join-Path $bloodDir "pkg/ui/win/shell_win.c"
if (!(Test-Path $patchedHeader) -or !(Select-String -Quiet -Path $patchedSource -Pattern "blood_ui_win_host_lease_acquire")) {
    throw "Patched pkg/ui lease API was not found after applying the patch."
}

"Blood source: $revision"
"Blood patch: $patch"
"Patched pkg/ui: $patchedHeader"
"BLOOD_UI_SOURCE_DIR=$($bloodDir.Replace('\','/'))" | Out-File -FilePath $env:GITHUB_ENV -Append -Encoding utf8
