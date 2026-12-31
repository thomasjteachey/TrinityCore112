# The trails behind sprinting and charging fighters in the battleground fight (charfight_trails.lua).
# Exit code 0: enough pictures were taken. What colour the trails have is for the eye: Sprint pale blue, Dash green, Charge red. About 70 s.
#   pwsh charfight_trails.ps1 -Exe <automation build with CharacterFightScene::Trail> [-Size 1280x720]
param(
    [Parameter(Mandatory)][string]$Exe,
    [string]$Size = '1280x720',
    [string]$Archive = 'D:\mados-forever\art\roster\patch-S.MPQ',
    [string]$Profile = 'C:\Projects\Gamedev\wow\clients\roster-qa'
)
$ErrorActionPreference = 'Stop'
$qa = Split-Path $PSScriptRoot -Parent
& "$PSScriptRoot\roster.ps1" -Exe $Exe -Archive $Archive -DataOnly
& "$qa\make_qa_profile.ps1" -Profile $Profile | Out-Null
$config = "$Profile\WTF\Config.wtf"
@(Get-Content $config | Where-Object { $_ -notmatch '^SET (character(Group|Place|Fight)|gxResolution) ' }) + 'SET characterGroup "2"' + 'SET characterPlace "0"' + 'SET characterFight "11"' + "SET gxResolution `"$Size`"" | Set-Content $config -Encoding ASCII
$began = Get-Date
& "$qa\run_qa.ps1" -Exe $Exe -Profile $Profile -KeepConfig -Scenario "$PSScriptRoot\charfight_trails.lua" -GlueScript "$PSScriptRoot\charfight_trails.lua" -TimeoutSeconds 150 | Write-Host
$said = @(Get-Content "$Profile\Logs\DevClientAutomation.log" | Where-Object { $_ -match '^(CHECK|TRAIL|shot|done)' })
$said | Write-Host
$crash = @(Get-ChildItem "$Profile\Errors" -ErrorAction SilentlyContinue | Where-Object LastWriteTime -gt $began)
$crash | ForEach-Object { Write-Host "CRASH: $($_.FullName)" }
$bad = @($said -match 'CHECK FAIL').Count + $crash.Count + [int](-not ($said -match '^done'))
"== charfight trails: $(@($said -match 'CHECK ok').Count) ok, $bad bad"
exit [int]($bad -gt 0)
