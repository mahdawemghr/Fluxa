# SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL
# Compile-checks a libplacebo/mpv user shader (like fluxa\shaders\Sharpen.glsl) with the Vulkan SDK's
# glslc, without running the app: the hook is wrapped in a tiny fragment shader that provides the
# names libplacebo would provide (HOOKED_tex, HOOKED_pos, HOOKED_texOff, the PARAM variable).
#   shader_check.ps1 -Shader fluxa\shaders\Sharpen.glsl [-Param sharpness]
param(
    [Parameter(Mandatory)][string]$Shader,
    [string]$Param = 'sharpness'
)
$ErrorActionPreference = 'Stop'
$glslc = "$env:VULKAN_SDK\Bin\glslc.exe"
if (-not (Test-Path $glslc)) { $glslc = 'C:\VulkanSDK\1.4.363.0\Bin\glslc.exe' }
$body = (Get-Content $Shader -Raw -Encoding UTF8) -split "`r?`n" | Where-Object { $_ -notmatch '^\s*//' -and $_ -notmatch '^\s*[0-9.]+\s*$' }
$wrapper = @"
#version 450
layout(location = 0) in vec2 HOOKED_pos;
layout(location = 0) out vec4 out_color;
layout(binding = 0) uniform sampler2D HOOKED_raw;
const vec2 HOOKED_pt = vec2(1.0 / 1920.0, 1.0 / 1080.0);
const float $Param = 0.3;
vec4 HOOKED_tex(vec2 p) { return texture(HOOKED_raw, p); }
vec4 HOOKED_texOff(vec2 off) { return texture(HOOKED_raw, HOOKED_pos + HOOKED_pt * off); }
$($body -join "`n")
void main() { out_color = hook(); }
"@
$tmp = Join-Path $env:TEMP 'fluxa_shader_check.frag'
Set-Content $tmp $wrapper -Encoding ascii
& $glslc -fshader-stage=frag -o "$env:TEMP\fluxa_shader_check.spv" $tmp
if ($LASTEXITCODE) { throw "shader does not compile" }
"OK: $Shader compiles ($((Get-Item "$env:TEMP\fluxa_shader_check.spv").Length) bytes of SPIR-V)"
