# Starts a release exe once at the login screen in the test profile, when the PC's client queue is free, and closes it again.
param([string]$Exe, [string]$Out)
$ErrorActionPreference = 'Stop'
$home_ = 'C:\Projects\Gamedev\wow\clients\centurion-qa-rts'
$queue = New-Object System.Threading.Mutex($false, 'Global\MadosForeverBuild')
try { [void]$queue.WaitOne() } catch [System.Threading.AbandonedMutexException] { }
$p = $null
try {
    Copy-Item -LiteralPath $Exe (Join-Path $home_ 'WowClient64.exe') -Force
    $began = Get-Date
    $p = Start-Process (Join-Path $home_ 'WowClient64.exe') -WorkingDirectory $home_ -PassThru
    Add-Type @'
using System; using System.Runtime.InteropServices;
public static class Who { [StructLayout(LayoutKind.Sequential)] public struct I { public uint S, T; }
 [DllImport("user32.dll")] public static extern bool GetLastInputInfo(ref I i); [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
 public static double Idle() { var i = new I(); i.S = 8; GetLastInputInfo(ref i); return (uint)(Environment.TickCount - (int)i.T) / 1000.0; } }
'@
    $seen = @()
    for ($n = 0; $n -lt 90 -and -not $p.HasExited; $n++) { Start-Sleep -Milliseconds 500; $p.Refresh(); if (-not $p.HasExited) { $seen += '{0:N1}s: in front {1}, last key or mouse {2:N1}s ago' -f (($n + 1) / 2), ([Who]::GetForegroundWindow() -eq $p.MainWindowHandle), [Who]::Idle() } }
    $seen | Select-Object -Last 4
    $p.Refresh()
    if ($p.HasExited) { "FAIL: it exited with $($p.ExitCode)" } else {
        "running after 45 s: responding $($p.Responding), window '$($p.MainWindowTitle)', $([int]($p.WorkingSet64/1MB)) MB"
        Add-Type -AssemblyName System.Drawing
        Add-Type @'
using System; using System.Runtime.InteropServices;
public static class Shot { [StructLayout(LayoutKind.Sequential)] public struct R { public int L, T, Ri, B; }
 [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out R r);
 [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr dc, uint flags); }
'@
        $r = New-Object Shot+R; [void][Shot]::GetWindowRect($p.MainWindowHandle, [ref]$r)
        $b = New-Object Drawing.Bitmap ([Math]::Max(1, $r.Ri - $r.L)), ([Math]::Max(1, $r.B - $r.T)); $g = [Drawing.Graphics]::FromImage($b)
        $dc = $g.GetHdc(); [void][Shot]::PrintWindow($p.MainWindowHandle, $dc, 2); $g.ReleaseHdc($dc); $b.Save($Out)
    }
    Get-ChildItem (Join-Path $home_ 'Errors') -File -ErrorAction SilentlyContinue | Where-Object LastWriteTime -gt $began | ForEach-Object { "error file: $($_.Name)" }
    $log = Get-ChildItem (Join-Path $home_ 'Logs') -Filter 'Vulkan*.log' -ErrorAction SilentlyContinue | Sort-Object LastWriteTime | Select-Object -Last 1
    if ($log) { Select-String -Path $log.FullName -Pattern ' ERROR | FATAL ' | Select-Object -First 5 | ForEach-Object Line; "frames: " + (Select-String -Path $log.FullName -Pattern 'frame\(s\) presented' | Select-Object -Last 1).Line }
} finally {
    if ($p -and -not $p.HasExited) { Stop-Process -Id $p.Id -Force }
    $queue.ReleaseMutex()
}
