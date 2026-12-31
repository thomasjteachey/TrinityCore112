# The battleground fight as the realm's bots fight it (charfight_bots.lua): a minute each at some places, with a picture
# every few seconds. Exit code 0: all passed. About 4 minutes; -Fields 0 stays at one place (CharacterFightFields.h).
param(
    [Parameter(Mandatory)][string]$Exe,
    [int[]]$Fields = @(0, 1, 3),
    [string]$Archive = 'D:\mados-forever\art\roster\patch-S.MPQ',
    [string]$Profile = 'C:\Projects\Gamedev\wow\clients\roster-qa'
)
$ErrorActionPreference = 'Stop'
$qa = Split-Path $PSScriptRoot -Parent
& "$PSScriptRoot\roster.ps1" -Exe $Exe -Archive $Archive -DataOnly
& "$qa\make_qa_profile.ps1" -Profile $Profile | Out-Null
$config = "$Profile\WTF\Config.wtf"
@(Get-Content $config | Where-Object { $_ -notmatch '^SET character(Group|Place|Fight) ' }) + 'SET characterGroup "2"' + 'SET characterPlace "0"' + "SET characterFight `"$(10 + $Fields[0])`"" | Set-Content $config -Encoding ASCII
$script = Join-Path ([IO.Path]::GetTempPath()) 'charfight_bots_run.lua'
(Get-Content "$PSScriptRoot\charfight_bots.lua" -Raw) -replace 'local FIELDS = \{0, 1, 3\}', "local FIELDS = {$($Fields -join ', ')}" | Set-Content $script -Encoding ASCII
$began = Get-Date
try {
    & "$qa\run_qa.ps1" -Exe $Exe -Profile $Profile -KeepConfig -Scenario "$PSScriptRoot\charfight_fixes_world.lua" -GlueScript $script -TimeoutSeconds 480 | Write-Host
} finally { $env:MADOS_DEV_GLUE_SCRIPT = $null; Remove-Item $script -ErrorAction SilentlyContinue }
$said = @(Get-Content "$Profile\Logs\DevClientAutomation.log" | Where-Object { $_ -match '^(CHECK|shot|done)' })
$said | Write-Host
$crash = @(Get-ChildItem "$Profile\Errors" -ErrorAction SilentlyContinue | Where-Object LastWriteTime -gt $began)
$crash | ForEach-Object { Write-Host "CRASH: $($_.FullName)" }
$bad = @($said -match 'CHECK FAIL').Count + $crash.Count + [int](-not ($said -match '^done'))
"== charfight bots: $(@($said -match 'CHECK ok').Count) ok, $bad bad"
exit [int]($bad -gt 0)
