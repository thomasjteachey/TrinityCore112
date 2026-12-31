# The whole test of "Crunch" in one login: sets Madosprobe up on CenturionDev, runs scenarios\crunch.lua, puts him
# back as he was, prints the verdict and makes the GIFs (<run folder>\gif).
#   pwsh -NoProfile -File run_crunch.ps1 -Exe <WowClient64.exe built with MADOS_DEV_CLIENT_AUTOMATION>
# About 4 minutes; -Only shape,show: those acts alone (timing, moving, shape, options, show, taken). Exit code 0: every
# check passed. It does not take the build queue's turn: call it through mf-lock.ps1.
param([Parameter(Mandatory)][string]$Exe, [string]$Only = '')
$acts = @($Only -split '[ ,]+' | Where-Object { $_ })
$unknown = @($acts | Where-Object { $_ -notin 'timing', 'moving', 'shape', 'options', 'show', 'taken' })
if ($unknown) { "no such act: $unknown"; exit 2 }
$Only = $acts -join ','
$scenarios = Join-Path $PSScriptRoot 'scenarios'
$qaProfile = 'C:\Projects\Gamedev\wow\clients\centurion-qa'
$scenario = "$scenarios\crunch.lua"
if ($Only) {
    $scenario = Join-Path ([IO.Path]::GetTempPath()) "crunch_$($acts -join '_').lua"
    "CRUNCH_ONLY = '$Only'`n" + (Get-Content "$scenarios\crunch.lua" -Raw) | Set-Content $scenario -Encoding utf8NoBOM
}
# A small window: the client saves about 30 pictures a second of it, against 10 of the usual one, and a freeze is short.
& (Join-Path $PSScriptRoot 'make_qa_profile.ps1') -Profile $qaProfile | Out-Null
$config = Join-Path $qaProfile 'WTF\Config.wtf'
(Get-Content $config) -replace '^SET gxResolution .*', 'SET gxResolution "960x540"' | Set-Content $config -Encoding ASCII
try {
    $said = & pwsh -NoProfile -File (Join-Path $PSScriptRoot 'run_qa.ps1') -Exe $Exe -Scenario $scenario -Sql "$scenarios\crunch_setup.sql" `
        -Place '1781.38,345.17,-62.2,5.85' -TimeoutSeconds 370 -KeepConfig | Out-String
} finally {
    # He stays in the world for a while after the client is gone, and would save over it.
    for ($i = 0; $i -lt 20; $i++) {
        $online = "SELECT online FROM centuriondevcharacters.characters WHERE name = 'Madosprobe';" | & 'C:\Program Files\PuTTY\plink.exe' -agent -batch brokilodeluxe@192.168.1.226 '~/wq.sh world' | Out-String
        if ($online -match '\|\s*0\s*\|') { break }
        Start-Sleep -Seconds 5
    }
    Get-Content "$scenarios\crunch_cleanup.sql" -Raw | & 'C:\Program Files\PuTTY\plink.exe' -agent -batch brokilodeluxe@192.168.1.226 '~/wq.sh world' | Out-Null
    & (Join-Path $PSScriptRoot 'make_qa_profile.ps1') -Profile $qaProfile | Out-Null
}
$dir = if ($said -match 'run: (.+?) \(') { $Matches[1] }
$log = if ($dir) { Join-Path $dir 'MadosSelfTestLog.lua' }
if (-not $log -or -not (Test-Path $log)) { "NO LOG"; $said.Trim(); exit 2 }
$all = Get-Content $log -Raw
$from = $all.LastIndexOf('CRUNCH crunch starts')
if ($from -lt 0) { "the scenario never started: $dir"; exit 2 }
$lines = $all.Substring($from) -split "`n" | Where-Object { $_ -match 'CRUNCH|error' } | ForEach-Object { ($_ -replace '^\s*"|",\s*(--.*)?$', '').Trim() }
$lines | Where-Object { $_ -notmatch 'CRUNCH (shot|burst) ' }
$bad = @($lines -match 'CHECK FAIL|LUA ERROR').Count + [int](-not ($lines -match 'CRUNCH leaving'))
"== crunch: $(@($lines -match 'CHECK ok').Count) ok, $bad bad  [$dir]"
if ($lines -match 'burst fight 1 ') { & python (Join-Path $PSScriptRoot 'make_crunch_gifs.py') $dir (Join-Path $dir 'gif') }
exit [int]($bad -gt 0)
