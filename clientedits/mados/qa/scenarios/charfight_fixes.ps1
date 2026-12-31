# The battleground fight after a logout, in a very wide window (charfight_fixes.lua). Exit code 0: all passed. About 90 s.
#   pwsh charfight_fixes.ps1 -Exe <automation build> [-Size 1720x720]
param(
    [Parameter(Mandatory)][string]$Exe,
    [string]$Size = '1720x720',
    [string]$Archive = 'D:\mados-forever\art\roster\patch-S.MPQ',
    [string]$Profile = 'C:\Projects\Gamedev\wow\clients\roster-qa'
)
$ErrorActionPreference = 'Stop'
$qa = Split-Path $PSScriptRoot -Parent
function Sql([string]$File) { Get-Content "$PSScriptRoot\$File" -Raw | & 'C:\Program Files\PuTTY\plink.exe' -agent -batch 'brokilodeluxe@192.168.1.226' '~/wq.sh world' }
& "$PSScriptRoot\roster.ps1" -Exe $Exe -Archive $Archive -DataOnly
& "$qa\make_qa_profile.ps1" -Profile $Profile | Out-Null
$config = "$Profile\WTF\Config.wtf"
@(Get-Content $config | Where-Object { $_ -notmatch '^SET (character(Group|Place|Fight)|gxResolution) ' }) + 'SET characterGroup "2"' + 'SET characterPlace "0"' + 'SET characterFight "1"' + "SET gxResolution `"$Size`"" | Set-Content $config -Encoding ASCII
$env:MADOS_DEV_GLUE_AFTER_WORLD = '1'
$began = Get-Date
try {
    Sql charfight_fixes_setup.sql
    & "$qa\run_qa.ps1" -Exe $Exe -Profile $Profile -KeepConfig -Scenario "$PSScriptRoot\charfight_fixes_world.lua" -GlueScript "$PSScriptRoot\charfight_fixes.lua" -TimeoutSeconds 240 | Write-Host
} finally {
    $env:MADOS_DEV_GLUE_AFTER_WORLD = $null; $env:MADOS_DEV_GLUE_SCRIPT = $null
    Sql charfight_fixes_cleanup.sql
}
$said = @(Get-Content "$Profile\Logs\DevClientAutomation.log" | Where-Object { $_ -match '^(CHECK|FIGHT|shot|done)' })
$said | Write-Host
$crash = @(Get-ChildItem "$Profile\Errors" -ErrorAction SilentlyContinue | Where-Object LastWriteTime -gt $began)
$crash | ForEach-Object { Write-Host "CRASH: $($_.FullName)" }
$bad = @($said -match 'CHECK FAIL').Count + $crash.Count + [int](-not ($said -match '^done'))
"== charfight fixes: $(@($said -match 'CHECK ok').Count) ok, $bad bad"
exit [int]($bad -gt 0)
