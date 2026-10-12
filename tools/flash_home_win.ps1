# Run on DESKTOP-NU80L95 (home-win). Downloader must already be open with ac658.dcf path set.
# Copy app.dcf to D:\test\ac658.dcf before invoking. Only clicks 开始 at ~(215,62); never 擦除 ~(437,125).
param(
    [string]$DcfSrc = "",
    [string]$DcfDst = "D:\test\ac658.dcf",
    [string]$ExpectedSha256 = "87f12d5d15b26232b43512d14c2e889837958c66a846ace67123a0fe0ade2c44"
)

$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing

if ($DcfSrc -ne "") {
    Copy-Item -Force -Path $DcfSrc -Destination $DcfDst
}
$hash = (Get-FileHash -Algorithm SHA256 -Path $DcfDst).Hash.ToLower()
if ($hash -ne $ExpectedSha256) {
    throw "dcf hash mismatch: $hash"
}
Write-Host "dcf ok sha256=$hash mtime=$((Get-Item $DcfDst).LastWriteTime)"

$proc = Get-Process -Name "Downloader" -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $proc) { throw "Downloader.exe not running" }
Add-Type @"
using System;
using System.Runtime.InteropServices;
public class Win32 {
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int X, int Y);
  [DllImport("user32.dll")] public static extern void mouse_event(int dwFlags, int dx, int dy, int dwData, int dwExtraInfo);
  public const int MOUSEEVENTF_LEFTDOWN = 0x02;
  public const int MOUSEEVENTF_LEFTUP = 0x04;
}
"@
function Click-At($x, $y) {
    [Win32]::SetCursorPos($x, $y) | Out-Null
    Start-Sleep -Milliseconds 120
    [Win32]::mouse_event([Win32]::MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0)
    [Win32]::mouse_event([Win32]::MOUSEEVENTF_LEFTUP, 0, 0, 0, 0)
}

# Hover at 开始; screenshot for manual/automation check (scale ~0.615 vs full desktop if needed).
$startX = 215
$startY = 62
$eraseX = 437
$eraseY = 125
Click-At $startX $startY
Write-Host "clicked start at $startX,$startY (not erase $eraseX,$eraseY)"
