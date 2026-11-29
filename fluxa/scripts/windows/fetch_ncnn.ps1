# SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL
# Fetches the ncnn version that RIFE was benchmarked with (M2a) into <repo>\ncnn (git-ignored).
# Fluxa's CMake builds it together with the app when <repo>\ncnn exists.
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path "$PSScriptRoot\..\..\..").Path
Set-Location $repo
$sha = 'b4ba207c18d3103d6df890c0e3a97b469b196b26'   # Tencent/ncnn, the submodule rife-ncnn-vulkan pins

if (-not (Test-Path ncnn\.git)) {
    git init -q ncnn
    git -C ncnn remote add origin https://github.com/Tencent/ncnn.git
}
git -C ncnn fetch --depth 1 origin $sha
if ($LASTEXITCODE) { throw "fetch failed" }
git -C ncnn checkout -q FETCH_HEAD
if ($LASTEXITCODE) { throw "checkout failed" }
git -C ncnn submodule update --init --depth 1 glslang
if ($LASTEXITCODE) { throw "glslang submodule failed" }

# Fluxa patches for building ncnn with clang-cl (stored in the repo, applied once)
$patch = "$repo\fluxa\third-party\rife\ncnn-clang-cl.patch"
git -C ncnn apply --check $patch 2>$null
if ($LASTEXITCODE -eq 0) { git -C ncnn apply $patch; "patched ncnn: $patch" } else { "ncnn patch already applied (or not needed)" }
"NCNN READY: $(git -C ncnn rev-parse --short HEAD)"
