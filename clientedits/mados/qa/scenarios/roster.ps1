# The character screen with one, three, ten and fourteen characters in one client run (roster.lua, a glue script).
#   pwsh roster.ps1 -Exe <automation build> [-Archive <the rooms, packed by tools\loginscene\packrooms.py>] [-Script roster.lua]
# The client reads the rooms from an archive only, so the profile has its own Data folder: hard links to the installed
# client's archives, which are never written to, and the rooms' archive as patch-S.
# roster_setup.sql makes the characters on the dev realm. While the client runs, the script asks for a list by logging
# "WANT <set>", and this gives the test account those characters. At the end they are deleted and the account has its own
# three back; if the run was cut off, run roster_cleanup.sql through ~/wq.sh.
param(
    [Parameter(Mandatory)][string]$Exe,
    [string]$Archive = 'D:\mados-forever\art\roster\patch-S.MPQ',
    [string]$Script = 'roster.lua',
    [string]$Client = 'C:\Projects\Gamedev\wow\clients\centurion',
    [string]$Profile = 'C:\Projects\Gamedev\wow\clients\roster-qa',
    [int]$TimeoutSeconds = 420,
    [switch]$DataOnly       # just the profile's archives, for another test in it
)
$ErrorActionPreference = 'Stop'
$sets = @{
    one      = '990001'
    three    = '990001,990002,990003'
    ten      = '990001,990002,990003,990004,990005,990006,990007,990008,990009,990010'
    fourteen = '990001,990002,990003,990004,990005,990006,990007,990008,990009,990010,990011,990012,990013,990014'
    alliance = '990004,990005,990007,990008,990011'
}
$sql = {
    param($Text)
    $Text | & 'C:\Program Files\PuTTY\plink.exe' -agent -batch 'brokilodeluxe@192.168.1.226' '~/wq.sh world'
}
$watch = $null
foreach ($sub in 'Data', 'Data\enUS') {
    $dir = Join-Path $Profile $sub
    New-Item -ItemType Directory -Force $dir | Out-Null
    foreach ($file in Get-ChildItem (Join-Path $Client $sub) -File -Filter *.MPQ | Where-Object Extension -eq '.MPQ') {
        $link = Join-Path $dir $file.Name
        $have = Get-Item -LiteralPath $link -ErrorAction SilentlyContinue
        # the launcher replaces an archive it updates, which leaves the old one behind this link
        if ($have -and $have.Length -eq $file.Length -and $have.LastWriteTimeUtc -eq $file.LastWriteTimeUtc) { continue }
        if ($have) { Remove-Item -LiteralPath $link -Force }
        New-Item -ItemType HardLink -Path $link -Target $file.FullName | Out-Null
    }
}
$slot = Join-Path $Profile 'Data\patch-S.MPQ'
Remove-Item -LiteralPath $slot -Force -ErrorAction SilentlyContinue
Copy-Item -LiteralPath $Archive -Destination $slot
if ($DataOnly) { return }
try {
    & $sql (Get-Content "$PSScriptRoot\roster_setup.sql" -Raw)
    # the test before this one may still be logging out
    for ($i = 0; $i -lt 20 -and (& $sql 'SELECT guid FROM centuriondevcharacters.characters WHERE account = 440 AND online = 1;') -match '\d'; $i++) { Start-Sleep 3 }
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
}
