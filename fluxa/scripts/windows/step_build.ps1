param([switch]$Configure, [switch]$Build)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\env.ps1"
Remove-Item Env:VCPKG_ROOT -ErrorAction SilentlyContinue
$repo = (Resolve-Path "$PSScriptRoot\..\..\..").Path
Set-Location $repo
$env:VCPKG_INSTALLED_DIR = "$repo\build\vcpkg_installed"
$env:VCPKG_DISABLE_METRICS = '1'
$py = "$venv\Scripts\python.exe"

if ($Configure) {
    cmake -S . -B build -G Ninja `
      "-DCMAKE_TOOLCHAIN_FILE:STRING=vcpkg/scripts/buildsystems/vcpkg.cmake" `
      -DCMAKE_EXPORT_COMPILE_COMMANDS:BOOL=TRUE `
      -DCMAKE_BUILD_TYPE=Release `
      -DCHIAKI_ENABLE_CLI=OFF `
      -DCHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER=ON `
      -DCHIAKI_ENABLE_STEAMDECK_NATIVE=OFF `
      "-DPYTHON_EXECUTABLE=$py" `
      "-DCMAKE_PREFIX_PATH=$repo\deps;$env:VULKAN_SDK;$env:QT_ROOT"
    if ($LASTEXITCODE) { throw "CONFIGURE FAILED ($LASTEXITCODE)" }
    "CONFIGURE DONE"
}
if ($Build) {
    cmake --build build --config Release --target chiaki
    if ($LASTEXITCODE) { throw "BUILD FAILED ($LASTEXITCODE)" }
    "BUILD DONE"
}

