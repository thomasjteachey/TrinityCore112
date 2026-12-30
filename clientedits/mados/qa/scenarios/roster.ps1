# The character screen with one, three, ten and fourteen characters in one client run (roster.lua, a glue script).
#   pwsh roster.ps1 -Exe <automation build> [-Art <folder holding Interface\Glues\Models\UI_FlagRoom*>] [-Script roster.lua]
# roster_setup.sql makes the characters on the dev realm. While the client runs, the script asks for a list by logging
# "WANT <set>", and this gives the test account those characters. At the end they are deleted and the account has its own
# three back; if the run was cut off, run roster_cleanup.sql through ~/wq.sh.
param(
    [Parameter(Mandatory)][string]$Exe,
    [string]$Art = 'D:\mados-forever\art\roster',
    [string]$Script = 'roster.lua',
    [string]$Profile = 'C:\Projects\Gamedev\wow\clients\centurion-qa',
    [int]$TimeoutSeconds = 420
)
$ErrorActionPreference = 'Stop'
$sets = @{
    one      = '990001'
    three    = '990001,990002,990003'
    ten      = '990001,990002,990003,990004,990005,990006,990007,990008,990009,990010'
    fourteen = '990001,990002,990003,990004,990005,990006,990007,990008,990009,990010,990011,990012,990013,990014'
    alliance = '990004,990005,990007,990008,990011'
}
$glue = Join-Path $Profile 'Interface\Glues\Models'
$rooms = Get-ChildItem (Join-Path $Art 'Interface\Glues\Models') -Directory -Filter 'UI_FlagRoom*'
$sql = {
    param($Text)
    $Text | & 'C:\Program Files\PuTTY\plink.exe' -agent -batch 'brokilodeluxe@192.168.1.226' '~/wq.sh world'
}
$watch = $null
try {
    New-Item -ItemType Directory -Force $glue | Out-Null
    $rooms | Copy-Item -Destination $glue -Recurse -Force
    & $sql (Get-Content "$PSScriptRoot\roster_setup.sql" -Raw)
    & $sql 'UPDATE centuriondevcharacters.characters SET account = 1000440 WHERE account = 440 AND online = 0 AND guid < 990001;'
    & $sql "UPDATE centuriondevcharacters.characters SET account = 440 WHERE guid = 990001;"
    $log = Join-Path $Profile 'Logs\DevClientAutomation.log'
    Remove-Item $log -ErrorAction SilentlyContinue
    $watch = Start-ThreadJob -ArgumentList $log, $sets, $sql.ToString() {
        param($Log, $Sets, $Sql)
        $sql = [scriptblock]::Create($Sql)
        $done = 0
        while ($true) {
            Start-Sleep -Milliseconds 300
            $wants = @(Get-Content $Log -ErrorAction SilentlyContinue | Where-Object { $_ -match '^WANT (\w+)' } | ForEach-Object { $_.Substring(5).Trim() })
            while ($done -lt $wants.Count) {
                & $sql ("UPDATE centuriondevcharacters.characters SET account = IF(guid IN ({0}), 440, 1000441) WHERE guid BETWEEN 990001 AND 990014;" -f $Sets[$wants[$done]])
                $done++
            }
        }
    }
    & "$PSScriptRoot\..\run_qa.ps1" -Exe $Exe -Scenario "$PSScriptRoot\make_character.lua" -GlueScript "$PSScriptRoot\$Script" -Profile $Profile -TimeoutSeconds $TimeoutSeconds
} finally {
    if ($watch) { $watch | Stop-Job -PassThru | Remove-Job -Force }
    & $sql (Get-Content "$PSScriptRoot\roster_cleanup.sql" -Raw)
    $rooms | ForEach-Object { Remove-Item (Join-Path $glue $_.Name) -Recurse -Force -ErrorAction SilentlyContinue }
}
