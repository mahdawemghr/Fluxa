$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\env.ps1"
$repo = (Resolve-Path "$PSScriptRoot\..\..\..").Path
Set-Location $repo
$tag = 'v7.387.0'
$vk  = 'C:/VulkanSDK/1.4.363.0'
$vc  = "$repo/build/vcpkg_installed/x64-windows" -replace '\\','/'
$dep = "$repo/deps" -replace '\\','/'

if (-not (Test-Path libplacebo)) { git clone --recursive https://github.com/haasn/libplacebo.git; if ($LASTEXITCODE) { throw 'clone failed' } }
Set-Location libplacebo
git checkout --recurse-submodules $tag
if ($LASTEXITCODE) { throw 'checkout failed' }

if (Test-Path build) { Remove-Item -Recurse -Force build }
meson setup `
  --prefix $dep `
  --native-file ../meson.ini `
  "--pkg-config-path=['$vc/lib/pkgconfig','$vc/share/pkgconfig','$dep/lib/pkgconfig']" `
  "--cmake-prefix-path=['$vc', '$vk', '$dep']" `
  "-Dc_args=/I $vk/Include" `
  "-Dcpp_args=/I $vk/Include" `
  "-Dc_link_args=/LIBPATH:$vk/Lib" `
  "-Dcpp_link_args=/LIBPATH:$vk/Lib" `
  -Ddemos=false `
  ./build
if ($LASTEXITCODE) { throw 'meson setup failed' }
ninja -C ./build
if ($LASTEXITCODE) { throw 'ninja build failed' }
ninja -C ./build install
if ($LASTEXITCODE) { throw 'ninja install failed' }
"LIBPLACEBO DONE"

