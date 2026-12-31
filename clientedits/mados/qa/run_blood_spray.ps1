# The tests of "Blood Spray", one login of Madosprobe on CenturionDev each:
#   -Part look   scenarios\blood_spray.lua, about 3 minutes: what bleeds, where the drops land, the switches; and the film
#   -Part cost   scenarios\blood_spray_cost.lua, about 5 minutes: thirty in a close fight with spray and wear off and on, and the
#                longest frame at the first blood with no pipelines kept from before
# Prints the verdict and the numbers. Exit code 0: every check passed. It takes no lock: call it through mf-lock.ps1 or from the
# release block. Its profile is its own, so is the pipeline cache it throws away.
param([Parameter(Mandatory)][string]$Exe, [Parameter(Mandatory)][ValidateSet('look', 'cost')][string]$Part, [string]$Profile = 'D:\mados-forever\wear-qa')
$scenarios = Join-Path $PSScriptRoot 'scenarios'
$plink = 'C:\Program Files\PuTTY\plink.exe'
& (Join-Path $PSScriptRoot 'make_qa_profile.ps1') -Profile $Profile | Out-Null
$config = Join-Path $Profile 'WTF\Config.wtf'
$lines = Get-Content $config | Where-Object { $_ -notmatch '^SET (battleWear|bloodSpray) ' }
if ($Part -eq 'look') {
    # A small window: the client saves about 30 pictures a second of it, against 10 of the usual one.
    $lines = $lines -replace '^SET gxResolution .*', 'SET gxResolution "960x540"'
    $setup = 'blood_spray_setup.sql'; $scenario = 'blood_spray.lua'; $map = 1; $place = '-1777.2,-198.8,-9.0,0.8'; $seconds = 330
} else {
    $lines += 'SET battleWear "0"', 'SET bloodSpray "0"'
    $setup = 'battle_wear_life_setup.sql'; $scenario = 'blood_spray_cost.lua'; $map = 530; $place = '-261.8,1093.0,42.4,5.5'; $seconds = 420
    foreach ($name in 'pipeline-cache.bin', 'pipeline-keys.bin') {      # copies of the installed client's, made a moment ago
        $file = Get-Item (Join-Path $Profile "Vulkan\$name") -ErrorAction SilentlyContinue
        if ($file -and -not $file.LinkType -and -not (Get-Item $file.DirectoryName).LinkType) { Remove-Item $file.FullName }
    }
}
$lines | Set-Content $config -Encoding ASCII
try {
    $said = & pwsh -NoProfile -File (Join-Path $PSScriptRoot 'run_qa.ps1') -Exe $Exe -Scenario "$scenarios\$scenario" -Profile $Profile `
        -Sql "$scenarios\$setup" -Map $map -Place $place -TimeoutSeconds $seconds -KeepConfig | Out-String
} finally {
    if ($Part -eq 'look') {
        # He stays in the world for a while after the client is gone, and would save over it.
        for ($i = 0; $i -lt 20; $i++) {
            $online = "SELECT online FROM centuriondevcharacters.characters WHERE name = 'Madosprobe';" | & $plink -agent -batch brokilodeluxe@192.168.1.226 '~/wq.sh world' | Out-String
            if ($online -match '\|\s*0\s*\|') { break }
            Start-Sleep -Seconds 5
        }
        Get-Content "$scenarios\blood_spray_cleanup.sql" -Raw | & $plink -agent -batch brokilodeluxe@192.168.1.226 '~/wq.sh world'
    }
}
$dir = if ($said -match 'run: (.+?) \(') { $Matches[1] }
if (-not $dir -or -not (Test-Path (Join-Path $dir 'MadosSelfTestLog.lua'))) { 'NO LOG'; $said.Trim(); exit 2 }
"run: $dir"
& python (Join-Path $PSScriptRoot 'blood_spray_report.py') $dir
$code = $LASTEXITCODE
if ($Part -eq 'look') { & python (Join-Path $PSScriptRoot 'make_blood_spray_gif.py') $dir (Join-Path $dir 'blood_spray.gif') }
exit $code
