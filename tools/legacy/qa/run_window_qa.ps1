# One pass of clientedits\mados\qa\scenarios\legacy_window.lua on Eternity. Hold the DevServer and Queue locks.
#   run_window_qa.ps1 -Exe <automation build> -Source <Mados worktree> -Archive <eternity.MPQ>
# The window's art comes loose from D:\mados-forever\art\legacy, its scripts from the worktree, so a
# change to either needs no new build.
param([Parameter(Mandatory)][string]$Exe, [Parameter(Mandatory)][string]$Archive,
    [string]$Source = 'D:\mados-forever\wt-legacy', [int]$TimeoutSeconds = 300)
$ErrorActionPreference = 'Stop'
$art = 'C:\Projects\Gamedev\wow\clients\eternity-qa\Interface\Centurion\Legacy'
New-Item -ItemType Directory -Force $art | Out-Null
Copy-Item 'D:\mados-forever\art\legacy\Interface\Centurion\Legacy\*.tga' $art -Force
$icons = 'C:\Projects\Gamedev\wow\clients\eternity-qa\Interface\Icons'
New-Item -ItemType Directory -Force $icons | Out-Null
Copy-Item 'D:\mados-forever\art\legacy\Interface\Icons\*.blp' $icons -Force
$env:MADOS_DEV_UI_DIR = Join-Path $Source 'WoW\Source\Ui\Centurion\Gameplay'
$scenario = Join-Path $PSScriptRoot '..\..\..\clientedits\mados\qa\scenarios\legacy_window.lua'
$out = & 'C:\Projects\Gamedev\wow\servers\tc-lplus\centurion\eternity\tools\run_eternity_qa.ps1' -Scenario $scenario -Exe $Exe -Archive $Archive -TimeoutSeconds $TimeoutSeconds
$out
$run = ($out | Select-String '^run: (.+?) \(\d+ s').Matches[0].Groups[1].Value
Get-Content "$run\MadosSelfTestLog.lua" | Select-String 'LEGQA' | ForEach-Object { $_.Line.Trim() }
