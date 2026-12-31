# Hot air only over fire spells, and what flies in the battleground fight (charfight_shots*.lua). Exit code 0: all passed. About 100 s.
#   pwsh charfight_shots.ps1 -Exe <automation build> [-Size 1280x720]
param(
    [Parameter(Mandatory)][string]$Exe,
    [string]$Size = '1280x720',
    [string]$Archive = 'D:\mados-forever\art\roster\patch-S.MPQ',
    [string]$Profile = 'C:\Projects\Gamedev\wow\clients\roster-qa'
)
$ErrorActionPreference = 'Stop'
$qa = Split-Path $PSScriptRoot -Parent
function Sql([string]$File) { Get-Content "$PSScriptRoot\$File" -Raw | & 'C:\Program Files\PuTTY\plink.exe' -agent -batch 'brokilodeluxe@192.168.1.226' '~/wq.sh world' }
& "$PSScriptRoot\roster.ps1" -Exe $Exe -Archive $Archive -DataOnly
& "$qa\make_qa_profile.ps1" -Profile $Profile | Out-Null
$config = "$Profile\WTF\Config.wtf"
@(Get-Content $config | Where-Object { $_ -notmatch '^SET (character(Group|Place|Fight)|gxResolution) ' }) + 'SET characterGroup "2"' + 'SET characterPlace "0"' + 'SET characterFight "11"' + "SET gxResolution `"$Size`"" | Set-Content $config -Encoding ASCII
$env:MADOS_DEV_GLUE_AFTER_WORLD = '1'
$began = Get-Date
try {
    Sql charfight_fixes_setup.sql
    & "$qa\run_qa.ps1" -Exe $Exe -Profile $Profile -KeepConfig -Scenario "$PSScriptRoot\charfight_shots_world.lua" -Map 0 -Place '-13207,275,22.2,0.6' -GlueScript "$PSScriptRoot\charfight_shots.lua" -TimeoutSeconds 240 | Write-Host
} finally {
    $env:MADOS_DEV_GLUE_AFTER_WORLD = $null; $env:MADOS_DEV_GLUE_SCRIPT = $null
    Sql charfight_fixes_cleanup.sql
}
$said = @(Get-Content "$Profile\Logs\DevClientAutomation.log" | Where-Object { $_ -match '^(CHECK|FIGHT|FLEW|shot|done)' })
# The world's half is in the addon's saved log.
$world = Get-ChildItem "$Profile\WTF\Account" -Recurse -Filter MadosSelfTest.lua | Where-Object LastWriteTime -gt $began | Select-Object -First 1
# That log goes on from run to run: only what follows the last login counts.
$haze = @(if ($world) {
    $lines = @(Get-Content $world.FullName); $from = ($lines | Select-String 'in world, ' | Select-Object -Last 1).LineNumber
    $lines | Select-Object -Skip $from | Select-String 'HAZE (CHECK [^"]*)' | ForEach-Object { $_.Matches[0].Groups[1].Value } })
if ($haze.Count -lt 2) { $haze += "CHECK FAIL the hot air was not looked at ($($haze.Count) lines)" }
$said = $haze + $said
$said | Write-Host
$crash = @(Get-ChildItem "$Profile\Errors" -ErrorAction SilentlyContinue | Where-Object LastWriteTime -gt $began)
$crash | ForEach-Object { Write-Host "CRASH: $($_.FullName)" }
$bad = @($said -match 'CHECK FAIL').Count + $crash.Count + [int](-not ($said -match '^done'))
"== charfight shots: $(@($said -match 'CHECK ok').Count) ok, $bad bad"
exit [int]($bad -gt 0)
