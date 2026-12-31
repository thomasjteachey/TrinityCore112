# The battleground fight behind the character screen, on a build with MADOS_DEV_CLIENT_AUTOMATION. Exit code 0: all passed.
#   pwsh charfight.ps1 -Part doors -Exe <client> [-Archive <the group's rooms>]
# doors: every way out of a running fight. Two client starts, CenturionDev (into the world, twice) and Eternity (another
#        realm and back, the creation screen, the login screen).
# fight: the fight itself with one, ten and fourteen characters, and what it costs next to the classic screen. One start.
# Next to the checks it prints how much memory the client had at each line of its log.
param(
    [Parameter(Mandatory)][ValidateSet('doors', 'fight')][string]$Part,
    [Parameter(Mandatory)][string]$Exe,
    [string]$Archive = 'D:\mados-forever\art\roster\patch-S.MPQ',
    [string]$Eternity = 'C:\Projects\Gamedev\wow\servers\tc-lplus\centurion\eternity\tools\run_eternity_qa.ps1'
)
$ErrorActionPreference = 'Stop'
$qa = Split-Path $PSScriptRoot -Parent
$dev = 'C:\Projects\Gamedev\wow\clients\roster-qa'
$eternityProfile = 'C:\Projects\Gamedev\wow\clients\eternity-qa'
$script:bad = 0; $script:ok = 0

# Runs a test and prints its log's lines, with the memory the client had when each was the newest.
function Watch([string]$Profile, [string]$Name, [scriptblock]$Run, [string[]]$Needs) {
    $log = Join-Path $Profile 'Logs\DevClientAutomation.log'
    $began = Get-Date
    $memory = Start-ThreadJob -ArgumentList $Profile, $log {
        param($Profile, $Log)
        while ($true) {
            $client = Get-Process WowClient64 -ErrorAction SilentlyContinue | Where-Object { $_.Path -and $_.Path.StartsWith($Profile, 'OrdinalIgnoreCase') } | Select-Object -First 1
            if ($client) {
                $line = Get-Content $Log -Tail 1 -ErrorAction SilentlyContinue
                [pscustomobject]@{ Line = "$line"; MB = [int]($client.PrivateMemorySize64 / 1MB) }
            }
            Start-Sleep -Milliseconds 1000
        }
    }
    try { & $Run | Out-String | Write-Host }
    finally { $memory | Stop-Job; $samples = @($memory | Receive-Job); $memory | Remove-Job -Force }
    $said = @(if ((Get-Item $log -ErrorAction SilentlyContinue).LastWriteTime -gt $began) { Get-Content $log })
    $said | Where-Object { $_ -match '^(CHECK|LOAD|FPS|FIGHT|done)' } | Write-Host
    $saved = Get-ChildItem (Join-Path $Profile 'WTF\Account') -Recurse -Filter MadosSelfTest.lua -ErrorAction SilentlyContinue |
        Where-Object LastWriteTime -gt $began | Select-Object -First 1
    $world = @(if ($saved) { Get-Content $saved.FullName | Where-Object { $_ -match 'CHECK|rror' } })
    $world | Write-Host
    $all = $said + $world
    $failed = @($all -match 'CHECK FAIL|LUA ERROR').Count
    foreach ($need in $Needs) { if (-not ($all -match $need)) { $failed++; Write-Host "MISSING: $need" } }
    $script:ok += @($all -match 'CHECK ok').Count; $script:bad += $failed
    $samples | Where-Object { $_.Line -notmatch '^FRAME' } | Group-Object Line | ForEach-Object {
        Write-Host ('memory {0,5} to {1,5} MB after: {2}' -f $_.Group[0].MB, $_.Group[-1].MB, $_.Name)
    }
    Write-Host "== ${Name}: $(@($all -match 'CHECK ok').Count) ok, $failed bad"
}

if ($Part -eq 'fight') {
    Watch $dev 'the fight' { & "$PSScriptRoot\roster.ps1" -Exe $Exe -Archive $Archive -Script charfight.lua -TimeoutSeconds 480 } '^done'
} else {
    & "$PSScriptRoot\roster.ps1" -Exe $Exe -Archive $Archive -DataOnly
    & "$qa\make_qa_profile.ps1" -Profile $dev | Out-Null
    $config = "$dev\WTF\Config.wtf"
    @(Get-Content $config | Where-Object { $_ -notmatch '^SET character(Group|Place) ' }) + 'SET characterGroup "2"' + 'SET characterPlace "0"' | Set-Content $config -Encoding ASCII
    Get-ChildItem "$dev\WTF\Account" -Recurse -Filter 'MadosSelfTest.lua*' -ErrorAction SilentlyContinue | Remove-Item -Force
    $env:MADOS_DEV_GLUE_AFTER_WORLD = '1'
    try {
        Watch $dev 'into the world' {
            & "$qa\run_qa.ps1" -Exe $Exe -Profile $dev -KeepConfig -Scenario "$PSScriptRoot\charfight_world.lua" -GlueScript "$PSScriptRoot\charfight_after.lua" -TimeoutSeconds 240
        } '^done', 'while it was being read', 'from the running fight', 'the option says'
    } finally { $env:MADOS_DEV_GLUE_AFTER_WORLD = $null; $env:MADOS_DEV_GLUE_SCRIPT = $null }

    New-Item -ItemType Directory -Force "$eternityProfile\Data" | Out-Null
    Copy-Item $Archive "$eternityProfile\Data\patch-S.MPQ" -Force
    $env:MADOS_DEV_GLUE_SCRIPT = "$PSScriptRoot\charfight_realm.lua"
    try {
        Watch $eternityProfile 'realm, creation, login' { & $Eternity -Exe $Exe -Scenario "$PSScriptRoot\make_character.lua" -TimeoutSeconds 300 } '^done'
    } finally {
        $env:MADOS_DEV_GLUE_SCRIPT = $null
        Remove-Item "$eternityProfile\Data\patch-S.MPQ" -Force -ErrorAction SilentlyContinue
    }
}
"== charfight ${Part}: $script:ok ok, $script:bad bad"
exit [int]($script:bad -gt 0)
