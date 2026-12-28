# One pass of clientedits\mados\qa\scenarios\legacy_window.lua on Eternity. Hold the DevServer and Queue locks.
#   run_window_qa.ps1 -Exe <automation build> -Source <Mados worktree> -Archive <eternity.MPQ>
# By default verify the MPQ before starting the client. Loose files in a reused QA
# profile can otherwise hide missing package assets. Use -LooseArt for art iteration.
param([Parameter(Mandatory)][string]$Exe, [Parameter(Mandatory)][string]$Archive,
    [string]$Source = 'D:\mados-forever\wt-legacy', [int]$TimeoutSeconds = 300,
    [switch]$LooseArt, [string]$RealmDbc = 'D:\mados-forever\dbc\legacy\server')
$ErrorActionPreference = 'Stop'
$art = 'D:\mados-forever\art\legacy'
if ($LooseArt) {
    foreach ($folder in 'Interface\Centurion\Legacy', 'Interface\Icons') {
        $target = Join-Path 'C:\Projects\Gamedev\wow\clients\eternity-qa' $folder
        New-Item -ItemType Directory -Force $target | Out-Null
        Copy-Item (Join-Path $art "$folder\*") $target -Force
    }
} else {
    $previous = $env:PYTHONPATH
    try {
        $env:PYTHONPATH = "C:\Projects\Gamedev\wow\tools\mpqpy;$previous"
        python -B (Join-Path $PSScriptRoot '..\stage_window.py') $Archive --art $art --realm-dbc $RealmDbc
        if ($LASTEXITCODE -ne 0) { throw 'Legacy archive verification failed' }
    } finally {
        $env:PYTHONPATH = $previous
    }
}
$env:MADOS_DEV_UI_DIR = Join-Path $Source 'WoW\Source\Ui\Centurion\Gameplay'
$scenario = Join-Path $PSScriptRoot '..\..\..\clientedits\mados\qa\scenarios\legacy_window.lua'
$out = & 'C:\Projects\Gamedev\wow\servers\tc-lplus\centurion\eternity\tools\run_eternity_qa.ps1' -Scenario $scenario -Exe $Exe -Archive $Archive -TimeoutSeconds $TimeoutSeconds
$out
$run = ($out | Select-String '^run: (.+?) \(\d+ s').Matches[0].Groups[1].Value
Get-Content "$run\MadosSelfTestLog.lua" | Select-String 'LEGQA' | ForEach-Object { $_.Line.Trim() }
