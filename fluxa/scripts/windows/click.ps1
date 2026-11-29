# SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL
# Clicks at a position inside a window (coordinates as in a screenshot taken by screenshot.ps1).
#   click.ps1 -ProcessId 1234 -X 1397 -Y 828
param(
    [Parameter(Mandatory)][int]$ProcessId,
    [Parameter(Mandatory)][int]$X,
    [Parameter(Mandatory)][int]$Y,
    [int]$Wheel = 0     # if set: scroll the mouse wheel by this much (negative = down, 120 = one notch) instead of clicking
)
$ErrorActionPreference = 'Stop'
Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class FluxaClick {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
    [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")] public static extern void mouse_event(uint flags, uint dx, uint dy, uint data, IntPtr extra);
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
}
"@
[void][FluxaClick]::SetProcessDPIAware()
$p = Get-Process -Id $ProcessId
[void][FluxaClick]::SetForegroundWindow($p.MainWindowHandle)
Start-Sleep -Milliseconds 300
$r = New-Object FluxaClick+RECT
[void][FluxaClick]::GetWindowRect($p.MainWindowHandle, [ref]$r)
[void][FluxaClick]::SetCursorPos($r.Left + $X, $r.Top + $Y)
Start-Sleep -Milliseconds 150
if ($Wheel -ne 0) {
    [FluxaClick]::mouse_event(0x0800, 0, 0, [uint32]([int64]$Wheel -band 0xFFFFFFFFL), [IntPtr]::Zero)   # wheel
    "scrolled $Wheel at ($X,$Y)"
} else {
    [FluxaClick]::mouse_event(0x0002, 0, 0, 0, [IntPtr]::Zero)   # left down
    [FluxaClick]::mouse_event(0x0004, 0, 0, 0, [IntPtr]::Zero)   # left up
    "clicked ($X,$Y) in window at ($($r.Left),$($r.Top))"
}
