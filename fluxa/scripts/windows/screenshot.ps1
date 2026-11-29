# SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL
# Saves a screenshot of a running app window (default: the chiaki window) as a PNG.
#   screenshot.ps1 -Out C:\temp\home.png [-ProcessId 1234]
param(
    [Parameter(Mandatory)][string]$Out,
    [int]$ProcessId = 0
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class FluxaWin {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
    [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int cmd);
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
}
"@
[void][FluxaWin]::SetProcessDPIAware()
$p = if ($ProcessId) { Get-Process -Id $ProcessId } else { Get-Process chiaki* -ErrorAction Stop | Where-Object { $_.MainWindowHandle -ne 0 } | Select-Object -First 1 }
if (-not $p -or $p.MainWindowHandle -eq 0) { throw "no window found" }
[void][FluxaWin]::ShowWindow($p.MainWindowHandle, 9)       # restore if minimised
[void][FluxaWin]::SetForegroundWindow($p.MainWindowHandle)
Start-Sleep -Milliseconds 700                               # let it repaint
$r = New-Object FluxaWin+RECT
[void][FluxaWin]::GetWindowRect($p.MainWindowHandle, [ref]$r)
$w = $r.Right - $r.Left; $h = $r.Bottom - $r.Top
$bmp = New-Object System.Drawing.Bitmap $w, $h
$g = [System.Drawing.Graphics]::FromImage($bmp)
$g.CopyFromScreen($r.Left, $r.Top, 0, 0, (New-Object System.Drawing.Size $w, $h))
$g.Dispose()
$bmp.Save($Out, [System.Drawing.Imaging.ImageFormat]::Png)
$bmp.Dispose()
"saved $Out ($w x $h)"
