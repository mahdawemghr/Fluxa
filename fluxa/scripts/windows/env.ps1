# SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL
# Fluxa build environment for Windows. The other scripts in this folder dot-source it.
# Python 3.12 venv location: $env:FLUXA_VENV, or %USERPROFILE%\fluxa-tools\venv312 (see docs\BUILD_WINDOWS.md).
# Loads MSVC (vcvars64), then adds Ninja, Vulkan SDK, Qt 6.12.1 and the private Python venv to PATH.
$ErrorActionPreference = 'Stop'
$env:PATH = "C:\Program Files (x86)\Microsoft Visual Studio\Installer;$env:PATH"   # vswhere.exe
$vcvars = 'C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat'
cmd /c "`"$vcvars`" >nul && set" | ForEach-Object {
    if ($_ -match '^([^=]+)=(.*)$') { [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2], 'Process') }
}
$venv = "$(if($env:FLUXA_VENV){$env:FLUXA_VENV}else{"$env:USERPROFILE\fluxa-tools\venv312"})"
$env:VULKAN_SDK = 'C:\VulkanSDK\1.4.363.0'
$env:QT_ROOT    = 'C:\Qt\6.12.1\msvc2022_64'
$env:PATH = @(
    "$venv\Scripts",
    "$env:LOCALAPPDATA\Microsoft\WinGet\Links",
    'C:\Program Files\CMake\bin',
    'C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Tools\Llvm\x64\bin',
    "$env:VULKAN_SDK\Bin",
    "$env:QT_ROOT\bin",
    $env:PATH
) -join ';'
$env:CC  = 'clang-cl.exe'
$env:CXX = 'clang-cl.exe'

