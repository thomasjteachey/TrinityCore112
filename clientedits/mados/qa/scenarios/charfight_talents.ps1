# The battleground fight with the characters' own talents, which the realm tells the client that asks (charfight_talents.lua).
# Exit code 0: all passed. About 30 s.   pwsh charfight_talents.ps1 -Exe <automation build>
param(
    [Parameter(Mandatory)][string]$Exe,
    [string]$Archive = 'D:\mados-forever\art\roster\patch-S.MPQ',
    [string]$Profile = 'C:\Projects\Gamedev\wow\clients\roster-qa'
)
$ErrorActionPreference = 'Stop'
$qa = Split-Path $PSScriptRoot -Parent
function Sql([string]$File) { Get-Content "$PSScriptRoot\$File" -Raw | & 'C:\Program Files\PuTTY\plink.exe' -agent -batch 'brokilodeluxe@192.168.1.226' '~/wq.sh world' }
& "$PSScriptRoot\roster.ps1" -Exe $Exe -Archive $Archive -DataOnly
& "$qa\make_qa_profile.ps1" -Profile $Profile | Out-Null
$config = "$Profile\WTF\Config.wtf"; $kept = "$Profile\WTF\CharacterFight.talents"
@(Get-Content $config | Where-Object { $_ -notmatch '^SET character(Group|Place|Fight) ' }) + 'SET characterGroup "2"' + 'SET characterPlace "0"' + 'SET characterFight "11"' | Set-Content $config -Encoding ASCII
Remove-Item $kept -ErrorAction SilentlyContinue
$began = Get-Date
try {
    Sql charfight_talents_setup.sql
    & "$qa\run_qa.ps1" -Exe $Exe -Profile $Profile -KeepConfig -Scenario "$PSScriptRoot\charfight_fixes_world.lua" -GlueScript "$PSScriptRoot\charfight_talents.lua" -TimeoutSeconds 120 | Write-Host
} finally { $env:MADOS_DEV_GLUE_SCRIPT = $null; Sql charfight_talents_cleanup.sql }
$said = @(Get-Content "$Profile\Logs\DevClientAutomation.log" | Where-Object { $_ -match '^(CHECK|done)' })
$said | Write-Host
$line = @(Get-Content $kept -ErrorAction SilentlyContinue | Where-Object { $_ -match '^30DA2 ' })
$whole = $line.Count -eq 1 -and ($line[0] -split ' ').Count -eq 20
Write-Host "CHECK $(if ($whole) { 'ok' } else { 'FAIL' }) the 19 talents are kept for the next start: $line"
$crash = @(Get-ChildItem "$Profile\Errors" -ErrorAction SilentlyContinue | Where-Object LastWriteTime -gt $began)
$crash | ForEach-Object { Write-Host "CRASH: $($_.FullName)" }
$bad = @($said -match 'CHECK FAIL').Count + $crash.Count + [int](-not ($said -match '^done')) + [int](-not $whole)
"== charfight talents: $bad bad"
exit [int]($bad -gt 0)
