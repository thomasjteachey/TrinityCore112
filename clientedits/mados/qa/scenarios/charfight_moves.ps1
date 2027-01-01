# Who casts looks at whom it casts, hunters turn in the air, a rogue with daggers backstabs, and loading comes to an end
# (charfight_moves*.lua). Exit code 0: all passed. About 2.5 minutes.   pwsh charfight_moves.ps1 -Exe <automation build>
param(
    [Parameter(Mandatory)][string]$Exe,
    [int[]]$Fields = @(0),
    [int]$Seconds = 45,     # with the hunter, and then with the rogue
    [string]$Archive = 'D:\mados-forever\art\roster\patch-S.MPQ',
    [string]$Profile = 'C:\Projects\Gamedev\wow\clients\roster-qa'
)
$ErrorActionPreference = 'Stop'
$qa = Split-Path $PSScriptRoot -Parent
function Sql([string]$File) { Get-Content "$PSScriptRoot\$File" -Raw | & 'C:\Program Files\PuTTY\plink.exe' -agent -batch 'brokilodeluxe@192.168.1.226' '~/wq.sh world' }
& "$PSScriptRoot\roster.ps1" -Exe $Exe -Archive $Archive -DataOnly
& "$qa\make_qa_profile.ps1" -Profile $Profile | Out-Null
$config = "$Profile\WTF\Config.wtf"
@(Get-Content $config | Where-Object { $_ -notmatch '^SET character(Group|Place|Fight) ' }) + 'SET characterGroup "2"' + 'SET characterPlace "0"' + "SET characterFight `"$(10 + $Fields[0])`"" | Set-Content $config -Encoding ASCII
Remove-Item "$Profile\WTF\CharacterFight.talents", "$Profile\Logs\CharacterFight.log" -ErrorAction SilentlyContinue
$script = Join-Path ([IO.Path]::GetTempPath()) 'charfight_moves_run.lua'
"local FIELDS, SECONDS, HUNTER, ROGUE = {$($Fields -join ', ')}, $Seconds, 'Madoshunt', 'Madosshape'`n" + (Get-Content "$PSScriptRoot\charfight_moves.lua" -Raw) | Set-Content $script -Encoding ASCII
$began = Get-Date
try {
    Sql charfight_moves_setup.sql
    & "$qa\run_qa.ps1" -Exe $Exe -Profile $Profile -KeepConfig -Scenario "$PSScriptRoot\charfight_fixes_world.lua" -GlueScript $script -TimeoutSeconds (150 + 2 * $Seconds * $Fields.Count) | Write-Host
} finally { $env:MADOS_DEV_GLUE_SCRIPT = $null; Remove-Item $script -ErrorAction SilentlyContinue; Sql charfight_moves_cleanup.sql }
$said = @(Get-Content "$Profile\Logs\DevClientAutomation.log" | Where-Object { $_ -match '^(CHECK|FOLLOWED|REPORT|hunter|shot|done)' })
$said | Write-Host
$waits = @(Get-Content "$Profile\Logs\CharacterFight.log" -ErrorAction SilentlyContinue)
$waits | ForEach-Object { Write-Host "LOG $_" }
$logged = @($waits -match 'shown after').Count -ge 2
Write-Host "CHECK $(if ($logged) { 'ok' } else { 'FAIL' }) the log says what the loading picture waited for"
$crash = @(Get-ChildItem "$Profile\Errors" -ErrorAction SilentlyContinue | Where-Object LastWriteTime -gt $began)
$crash | ForEach-Object { Write-Host "CRASH: $($_.FullName)" }
$bad = @($said -match 'CHECK FAIL').Count + $crash.Count + [int](-not ($said -match '^done')) + [int](-not $logged)
"== charfight moves: $(@($said -match 'CHECK ok').Count) ok, $bad bad"
exit [int]($bad -gt 0)
