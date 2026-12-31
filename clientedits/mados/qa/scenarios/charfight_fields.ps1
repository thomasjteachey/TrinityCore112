# The battleground fight at every one of its places (charfight_fields.lua), without entering the world. Exit code 0: all
# passed. About 4 minutes; -Fields 5,5 does one place again (its number in CharacterFightFields.h) in half a minute.
param(
    [Parameter(Mandatory)][string]$Exe,
    [int[]]$Fields = @(0, 19),
    [string]$Archive = 'D:\mados-forever\art\roster\patch-S.MPQ',
    [string]$Profile = 'C:\Projects\Gamedev\wow\clients\roster-qa'
)
$ErrorActionPreference = 'Stop'
$qa = Split-Path $PSScriptRoot -Parent
& "$PSScriptRoot\roster.ps1" -Exe $Exe -Archive $Archive -DataOnly
& "$qa\make_qa_profile.ps1" -Profile $Profile | Out-Null
$config = "$Profile\WTF\Config.wtf"
@(Get-Content $config | Where-Object { $_ -notmatch '^SET character(Group|Place|Fight) ' }) + 'SET characterGroup "2"' + 'SET characterPlace "0"' + "SET characterFight `"$(10 + $Fields[0])`"" | Set-Content $config -Encoding ASCII
$script = Join-Path ([IO.Path]::GetTempPath()) 'charfight_fields_run.lua'
(Get-Content "$PSScriptRoot\charfight_fields.lua" -Raw) -replace 'local FIRST, LAST = 0, 19', "local FIRST, LAST = $($Fields[0]), $($Fields[1])" | Set-Content $script -Encoding ASCII
$began = Get-Date
try {
    & "$qa\run_qa.ps1" -Exe $Exe -Profile $Profile -KeepConfig -Scenario "$PSScriptRoot\charfight_fixes_world.lua" -GlueScript $script -TimeoutSeconds 480 | Write-Host
} finally { $env:MADOS_DEV_GLUE_SCRIPT = $null; Remove-Item $script -ErrorAction SilentlyContinue }
$said = @(Get-Content "$Profile\Logs\DevClientAutomation.log" | Where-Object { $_ -match '^(CHECK|shot|done)' })
$said | Write-Host
$crash = @(Get-ChildItem "$Profile\Errors" -ErrorAction SilentlyContinue | Where-Object LastWriteTime -gt $began)
$crash | ForEach-Object { Write-Host "CRASH: $($_.FullName)" }
$bad = @($said -match 'CHECK FAIL').Count + $crash.Count + [int](-not ($said -match '^done'))
"== charfight fields: $(@($said -match 'CHECK ok').Count) ok, $bad bad"
exit [int]($bad -gt 0)
