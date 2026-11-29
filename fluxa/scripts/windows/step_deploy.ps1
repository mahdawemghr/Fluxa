param([string]$Dest = "build\Fluxa-run")   # relative to the repo root; use another folder if the app is running
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\env.ps1"
$repo = (Resolve-Path "$PSScriptRoot\..\..\..").Path
Set-Location $repo
$out = Join-Path $repo $Dest
$vc  = "$repo\build\vcpkg_installed\x64-windows\bin"
$dep = "$repo\deps\bin"
if (Test-Path $out) { Remove-Item -Recurse -Force $out }
New-Item -ItemType Directory $out | Out-Null

Copy-Item build\gui\chiaki.exe $out
Copy-Item build\third-party\cpp-steam-tools\cpp-steam-tools.dll $out
# vcpkg runtime DLLs (the CI list; hidapi/fftw3 are skipped if this build did not produce them)
foreach ($p in 'libcrypto-*-x64.dll','libssl-*-x64.dll','hidapi.dll','fftw3.dll','opus.dll','libspeexdsp.dll','lcms2*.dll','miniupnpc.dll','json-c.dll','event*.dll','legacy.dll') {
    Copy-Item "$vc\$p" $out -ErrorAction SilentlyContinue
}
# deps DLLs: SDL, FFmpeg, libplacebo, shader compilers
foreach ($p in 'SDL2.dll','SDL3.dll','swresample-*.dll','swscale-*.dll','avcodec-*.dll','avutil-*.dll','avformat-*.dll','libplacebo-*.dll','spirv-cross-c-shared.dll') {
    Copy-Item "$dep\$p" $out
}
Copy-Item "$env:VULKAN_SDK\Bin\shaderc_shared.dll" $out

# Fluxa frame generation: RIFE model next to the exe (used when FLUXA_FRAMEGEN=2x)
New-Item -ItemType Directory -Force "$out\fluxa\models" | Out-Null
Copy-Item "$repo\fluxa\third-party\rife\models\rife-v4.6" "$out\fluxa\models\rife-v4.6" -Recurse

# Qt runtime (QML files, plugins, DLLs)
Copy-Item scripts\qtwebengine_import.qml gui\src\qml\ -ErrorAction SilentlyContinue
windeployqt.exe --no-translations --qmldir=gui\src\qml --release "$out\chiaki.exe"
$exit = $LASTEXITCODE
Remove-Item gui\src\qml\qtwebengine_import.qml -ErrorAction SilentlyContinue   # temporary copy, keep the source tree clean
if ($exit) { throw "windeployqt failed ($exit)" }
"DEPLOY DONE -> $out"

