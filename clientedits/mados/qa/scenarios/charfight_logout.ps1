# How long the character screen's fight is to wait for after a logout, at three places one after the other
# (charfight_logout.lua). Exit code 0: all passed. About 70 s.
#   pwsh charfight_logout.ps1 -Exe <automation build> [-Fields <first>,<last>] [-Place 'x,y,z,o' -Map 0]
# -Fields are numbers in CharacterFightFields.h; -Place is where the character logs out.
param(
    [Parameter(Mandatory)][string]$Exe,
    [int[]]$Fields = @(0, 2),
    [string]$Place = '',
    [int]$Map = 0,
    [string]$Archive = 'D:\mados-forever\art\roster\patch-S.MPQ',
    [string]$Profile = 'C:\Projects\Gamedev\wow\clients\roster-qa'
)
$ErrorActionPreference = 'Stop'
$qa = Split-Path $PSScriptRoot -Parent
& "$PSScriptRoot\roster.ps1" -Exe $Exe -Archive $Archive -DataOnly
& "$qa\make_qa_profile.ps1" -Profile $Profile | Out-Null
$config = "$Profile\WTF\Config.wtf"
@(Get-Content $config | Where-Object { $_ -notmatch '^SET character(Group|Place|Fight) ' }) + 'SET characterGroup "2"' + "SET characterFight `"$(10 + $Fields[0])`"" | Set-Content $config -Encoding ASCII
$env:MADOS_DEV_GLUE_AFTER_WORLD = '2'
$glue = Join-Path ([IO.Path]::GetTempPath()) 'charfight_logout_run.lua'
(Get-Content "$PSScriptRoot\charfight_logout.lua" -Raw) -replace 'local LAST = 12', "local LAST = $(10 + $Fields[1])" | Set-Content $glue -Encoding ASCII
$where = @{}
if ($Place) { $where = @{ Place = $Place; Map = $Map } }
$began = Get-Date
try {
    & "$qa\run_qa.ps1" -Exe $Exe -Profile $Profile -KeepConfig -Scenario "$PSScriptRoot\charfight_logout_world.lua" -GlueScript $glue @where -TimeoutSeconds 150 | Write-Host
} finally { $env:MADOS_DEV_GLUE_AFTER_WORLD = $null; $env:MADOS_DEV_GLUE_SCRIPT = $null; Remove-Item $glue -ErrorAction SilentlyContinue }
$said = @(Get-Content "$Profile\Logs\DevClientAutomation.log" | Where-Object { $_ -match '^(CHECK|FIGHT|done)' })
$said
$crash = @(Get-ChildItem "$Profile\Errors" -ErrorAction SilentlyContinue | Where-Object LastWriteTime -gt $began)
$crash | ForEach-Object { "CRASH: $($_.FullName)" }
$bad = @($said -match 'CHECK FAIL').Count + $crash.Count + [int](-not ($said -match '^done'))
"== charfight logout: $(@($said -match 'CHECK ok').Count) ok, $bad bad"
exit [int]($bad -gt 0)
