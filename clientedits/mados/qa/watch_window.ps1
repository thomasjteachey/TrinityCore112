# Writes a line whenever the window of the client in -Profile moves, changes size or is made anew, until that client has
# come and gone. Start it before run_qa.ps1. The client itself cannot tell on which monitor Windows put it.
param([string]$Profile = 'C:\Projects\Gamedev\wow\clients\centurion-qa', [int]$StartSeconds = 300, [int]$RunSeconds = 200)
Add-Type -Namespace Qa -Name Win -MemberDefinition @'
[StructLayout(LayoutKind.Sequential)] public struct Rect { public int L, T, R, B; }
[DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out Rect r);
[DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
[DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
'@
Add-Type -AssemblyName System.Windows.Forms
$exe = Join-Path $Profile 'WowClient64.exe'
$until = (Get-Date).AddSeconds($StartSeconds)
do {
    $client = Get-Process WowClient64 -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $exe } | Select-Object -First 1
    if (-not $client) { Start-Sleep -Milliseconds 300 }
} while (-not $client -and (Get-Date) -lt $until)
if (-not $client) { 'no client came'; exit 1 }
$start = Get-Date; $last = ''
while (-not $client.HasExited -and ((Get-Date) - $start).TotalSeconds -lt $RunSeconds) {
    $client.Refresh(); $r = New-Object Qa.Win+Rect
    if ($client.MainWindowHandle -ne 0 -and [Qa.Win]::GetWindowRect($client.MainWindowHandle, [ref]$r)) {
        $screen = [Windows.Forms.Screen]::FromHandle($client.MainWindowHandle).DeviceName
        $now = "$($r.L),$($r.T) $($r.R - $r.L)x$($r.B - $r.T) on $screen"
        if ($now -ne $last) { '{0,6:N1} s  {1}' -f ((Get-Date) - $start).TotalSeconds, $now; $last = $now }
    }
    Start-Sleep -Milliseconds 200
}
