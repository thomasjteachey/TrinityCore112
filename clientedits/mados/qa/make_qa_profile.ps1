# Builds (or refreshes) the isolated Mados QA profile used by run_qa.ps1.
# Read-only game folders are junctions into the installed client; everything the client
# writes (WTF, Logs, Screenshots, Cache, Errors, the Vulkan pipeline caches) is the profile's own,
# so a test run never touches the owner's settings or caches.
param(
    [string]$Client = 'C:\Projects\Gamedev\wow\clients\centurion',
    [string]$Profile = 'C:\Projects\Gamedev\wow\clients\centurion-qa'
)
$ErrorActionPreference = 'Stop'

New-Item -ItemType Directory -Force $Profile | Out-Null
$junctions = 'Cameras','CataWater','CenturionOptions','Data','dbc','DLSS','doublejump','forever_data','FSR','HD','LICENSES','maps','mmaps','vmaps'
foreach ($name in $junctions) {
    $target = Join-Path $Client $name
    $link = Join-Path $Profile $name
    if ((Test-Path $target) -and -not (Test-Path $link)) {
        New-Item -ItemType Junction -Path $link -Target $target | Out-Null
    }
}
foreach ($name in 'Cache','Errors','Logs','Screenshots','WTF','Interface\AddOns','Vulkan') {
    New-Item -ItemType Directory -Force (Join-Path $Profile $name) | Out-Null
}
Get-ChildItem $Client -File -Filter *.dll | Copy-Item -Destination $Profile -Force

# Vulkan: shader folders shared, pipeline caches the profile's own.
Get-ChildItem (Join-Path $Client 'Vulkan') -Directory | ForEach-Object {
    $link = Join-Path $Profile "Vulkan\$($_.Name)"
    if (-not (Test-Path $link)) { New-Item -ItemType Junction -Path $link -Target $_.FullName | Out-Null }
}
Get-ChildItem (Join-Path $Client 'Vulkan') -File | Copy-Item -Destination (Join-Path $Profile 'Vulkan') -Force

# Interface: Blizzard and Centurion addons only, plus the self-test addon (copied fresh each time).
$addons = Join-Path $Client 'Interface\AddOns'
Get-ChildItem $addons | Where-Object { $_.Name -like 'Blizzard_*' -or $_.Name -like 'CENTURION_*' -or $_.Name -like '*.zip' } | ForEach-Object {
    $link = Join-Path $Profile "Interface\AddOns\$($_.Name)"
    if (Test-Path $link) { return }
    if ($_.PSIsContainer) { New-Item -ItemType Junction -Path $link -Target $_.FullName | Out-Null }
    else { Copy-Item $_.FullName $link }
}
$selfTest = Join-Path $Profile 'Interface\AddOns\MadosSelfTest'
New-Item -ItemType Directory -Force $selfTest | Out-Null
Copy-Item (Join-Path $PSScriptRoot 'addon\MadosSelfTest\*') $selfTest -Force

# Config: the owner's graphics settings, but CenturionDev, a 1600x900 window, full texture
# resolution and lossless screenshots.
$overrides = [ordered]@{
    realmName = 'CenturionDev'; gxMaximize = '0'; gxWindow = '1'; gxResolution = '1600x900'; gxMonitor = '0'
    baseMip = '0'; screenshotFormat = 'tga'; movie = '0'; readTOS = '1'; readEULA = '1'
}
$lines = Get-Content (Join-Path $Client 'WTF\Config.wtf') | Where-Object {
    $_ -notmatch '^SET accountName ' -and $_ -notmatch ('^SET (' + ($overrides.Keys -join '|') + ') ')
}
$lines += $overrides.GetEnumerator() | ForEach-Object { 'SET {0} "{1}"' -f $_.Key, $_.Value }
Set-Content -Path (Join-Path $Profile 'WTF\Config.wtf') -Value $lines -Encoding ASCII
Write-Output "QA profile ready: $Profile"
