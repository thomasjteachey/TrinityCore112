# Taps Shift in the test client's window (never the player's own), so that it does not go Away.
Add-Type -Namespace Qa -Name Win -MemberDefinition '[DllImport("user32.dll")] public static extern bool PostMessage(System.IntPtr h, uint m, System.IntPtr w, System.IntPtr l);'
Get-Process WowClient64 -ErrorAction SilentlyContinue | Where-Object { $_.Path -like '*centurion-qa*' -and $_.MainWindowHandle -ne 0 } | ForEach-Object {
    [void][Qa.Win]::PostMessage($_.MainWindowHandle, 0x100, [IntPtr]0x10, [IntPtr]0x2A0001)
    [void][Qa.Win]::PostMessage($_.MainWindowHandle, 0x101, [IntPtr]0x10, [IntPtr]0x2A0001)
}
