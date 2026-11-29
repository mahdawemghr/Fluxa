$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\env.ps1"
Set-Location (Resolve-Path "$PSScriptRoot\..\..\..").Path
if (-not (Test-Path SPIRV-Cross)) { git clone --depth 1 https://github.com/KhronosGroup/SPIRV-Cross.git }
Set-Location SPIRV-Cross
cmake -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$((Resolve-Path "$PSScriptRoot\..\..\..").Path)\deps" -DSPIRV_CROSS_SHARED=ON -S . -B build -G Ninja
if ($LASTEXITCODE) { throw "configure failed" }
cmake --build build --config Release
if ($LASTEXITCODE) { throw "build failed" }
cmake --install build
if ($LASTEXITCODE) { throw "install failed" }
"SPIRV-CROSS DONE"

