# The character screen's fight, made ready behind the login screen or not (charfight_ahead.lua): three logins, one at once, one
# after ten seconds at the login screen, and one after ten that remembers nobody. Exit code 0: all passed. About 2 minutes.
#   pwsh charfight_ahead.ps1 -Exe <automation build> [-Field 1]
param(
    [Parameter(Mandatory)][string]$Exe,
    [int]$Field = 1,        # as the CVar characterFight; 10 and more: a certain place
    [string]$Archive = 'D:\mados-forever\art\roster\patch-S.MPQ',
    [string]$Profile = 'C:\Projects\Gamedev\wow\clients\roster-qa'
)
$ErrorActionPreference = 'Stop'
$qa = Split-Path $PSScriptRoot -Parent
& "$PSScriptRoot\roster.ps1" -Exe $Exe -Archive $Archive -DataOnly
& "$qa\make_qa_profile.ps1" -Profile $Profile | Out-Null
$config = "$Profile\WTF\Config.wtf"
@(Get-Content $config | Where-Object { $_ -notmatch '^SET character(Group|Place|Fight) ' }) + 'SET characterGroup "2"' + 'SET characterPlace "0"' + "SET characterFight `"$Field`"" | Set-Content $config -Encoding ASCII
$memory = "$Profile\WTF\CharacterFight.bin", "$Profile\WTF\CharacterFight.try"
$script = Join-Path ([IO.Path]::GetTempPath()) 'charfight_ahead_run.lua'
$bad = 0
foreach ($run in @{ Name = 'at once'; After = 0; Ahead = 'false'; Known = 'false' }, @{ Name = 'after ten seconds'; After = 10; Ahead = 'true'; Known = 'true' }, @{ Name = 'after ten seconds, nobody remembered'; After = 10; Ahead = 'true'; Known = 'false' }) {
    if ($run.Known -eq 'false') { Remove-Item $memory -ErrorAction SilentlyContinue }
    (Get-Content "$PSScriptRoot\charfight_ahead.lua" -Raw) -replace 'local AHEAD, REMEMBERED = false, false', "local AHEAD, REMEMBERED = $($run.Ahead), $($run.Known)" | Set-Content $script -Encoding ASCII
    $began = Get-Date
    $env:MADOS_DEV_LOGIN_AFTER = "$($run.After)"
    try {
        & "$qa\run_qa.ps1" -Exe $Exe -Profile $Profile -KeepConfig -Scenario "$PSScriptRoot\charfight_world.lua" -GlueScript $script -TimeoutSeconds 90 | Write-Host
    } finally { $env:MADOS_DEV_GLUE_SCRIPT = $null; $env:MADOS_DEV_LOGIN_AFTER = $null; Remove-Item $script -ErrorAction SilentlyContinue }
    "-- $($run.Name)"
    $said = @(Get-Content "$Profile\Logs\DevClientAutomation.log" | Where-Object { $_ -match '^(CHECK|FIGHT|done)|frames a second' })
    $said
    $crash = @(Get-ChildItem "$Profile\Errors" -ErrorAction SilentlyContinue | Where-Object LastWriteTime -gt $began)
    $crash | ForEach-Object { "CRASH: $($_.FullName)" }
    if (Test-Path "$Profile\WTF\CharacterFight.try") { 'CHECK FAIL an attempt was left open'; $bad++ }
    $bad += @($said -match 'CHECK FAIL').Count + $crash.Count + [int](-not ($said -match '^done'))
}
"== charfight ahead: $bad bad"
exit [int]($bad -gt 0)
