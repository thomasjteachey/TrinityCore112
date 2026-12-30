# A test profile whose graphics pack selection is its own, for tests with other packs than the installed client's (original
# models, for one): make_own_packs_profile.ps1 -Profile <new folder>, then write <folder>\CenturionOptions\ActiveTestPacks.txt
# and pass the folder to run_qa.ps1 as -Profile. In every other profile that file IS the installed client's, through a link.
param(
    [Parameter(Mandatory)][string]$Profile,
    [string]$Client = 'C:\Projects\Gamedev\wow\clients\centurion'
)
$ErrorActionPreference = 'Stop'
$own = "$Profile\CenturionOptions"
New-Item -ItemType Directory -Force $own | Out-Null
foreach ($d in Get-ChildItem "$Client\CenturionOptions" -Directory | Where-Object { $_.Name -in 'DisabledGraphics','LoginScenes','ModelProfiles','Realms' }) {
    if (-not (Test-Path "$own\$($d.Name)")) { New-Item -ItemType Junction -Path "$own\$($d.Name)" -Target $d.FullName | Out-Null }
}
foreach ($f in 'ActiveTestPacks.txt','HDPlayerModels.MPQ','InstalledModelArchive.sha256','LiveGraphics.enabled','RawRenderer.enabled') {
    Copy-Item "$Client\CenturionOptions\$f" "$own\$f" -Force
}
& (Join-Path $PSScriptRoot 'make_qa_profile.ps1') -Client $Client -Profile $Profile
if ((Get-Item $own).LinkType) { throw "$own is a link: this profile was made with the shared settings" }
