$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\env.ps1"
Remove-Item Env:CC, Env:CXX -ErrorAction SilentlyContinue   # vcpkg should use plain MSVC
Set-Location (Resolve-Path "$PSScriptRoot\..\..\..").Path
$sha = 'master'   # upstream CI pins 42bb0d9e (Feb 2024), but that old tool cannot detect VS 17.14 here

if (-not (Test-Path vcpkg\.git)) {
    git init -q vcpkg
    git -C vcpkg remote add origin https://github.com/microsoft/vcpkg.git
}
git -C vcpkg fetch --depth 1 origin $sha
git -C vcpkg checkout -q FETCH_HEAD
if ($LASTEXITCODE) { throw "vcpkg checkout failed" }

if (-not (Test-Path vcpkg\vcpkg.exe)) { cmd /c "vcpkg\bootstrap-vcpkg.bat -disableMetrics" }
if (-not (Test-Path vcpkg\vcpkg.exe)) { throw "vcpkg bootstrap failed" }

$env:VCPKG_DISABLE_METRICS = '1'
Remove-Item Env:VCPKG_ROOT -ErrorAction SilentlyContinue   # vcvars points this at VS's bundled vcpkg; we use our own
$env:VCPKG_VISUAL_STUDIO_PATH = 'C:\Program Files\Microsoft Visual Studio\2022\Community'
vcpkg\vcpkg.exe install --triplet x64-windows --x-manifest-root=. --x-install-root=build\vcpkg_installed
if ($LASTEXITCODE) { throw "vcpkg install failed (exit $LASTEXITCODE)" }
"VCPKG DONE"

