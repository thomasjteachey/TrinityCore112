# One scenario with other versions of a graphics pack, one after the other, without touching the installed client:
#   try_packs.ps1 -Name patch-G.MPQ -Pack old.MPQ,new.MPQ -Exe <WowClient64.exe> -Scenario scenarios\spell_missiles.lua -Character Madoshunt -Place '-13211,275,21.9,0'
# The profile gets a Data folder of its own: hard links to the installed packs, and copies of the one that is tried. (In the ordinary
# QA profile Data IS the installed client's folder: a pack copied there would replace the owner's.) Delete the profile's links before
# the folder itself: junctions with [IO.Directory]::Delete($path, $false), hard links as files.
param(
    [Parameter(Mandatory)][string]$Name, [Parameter(Mandatory)][string[]]$Pack, [Parameter(Mandatory)][string]$Exe, [Parameter(Mandatory)][string]$Scenario,
    [string]$Character = 'Madosprobe', [string]$Place, [int]$TimeoutSeconds = 150,
    [string]$Profile = 'C:\Projects\Gamedev\wow\clients\packs-qa', [string]$Client = 'C:\Projects\Gamedev\wow\clients\centurion'
)
$ErrorActionPreference = 'Stop'
$Pack = $Pack -split ','       # pwsh -File hands a list over as one text
$data = "$Profile\Data"; $tried = "$data\$Name"
if (-not (Test-Path "$Client\Data\$Name")) { throw "$Name is not a pack of the installed client" }
if (-not (Test-Path $data)) {
    New-Item -ItemType Directory -Force $data | Out-Null
    Get-ChildItem "$Client\Data" -File -Filter *.MPQ | Where-Object Name -ne $Name | ForEach-Object { New-Item -ItemType HardLink -Path "$data\$($_.Name)" -Target $_.FullName | Out-Null }
    Get-ChildItem "$Client\Data" -Directory | Where-Object Name -ne 'backup' | ForEach-Object { New-Item -ItemType Junction -Path "$data\$($_.Name)" -Target $_.FullName | Out-Null }
    & "$PSScriptRoot\make_own_packs_profile.ps1" -Profile $Profile -Client $Client
}
if ((Get-Item $data).LinkType) { throw "$data is the installed client's folder" }
if ((Test-Path $tried) -and (Get-Item $tried).LinkType) { throw "$tried is a link to the installed pack: use another -Profile" }
$queue = New-Object System.Threading.Mutex($false, 'Global\MadosForeverBuild')     # one build or one client at a time on this PC
try { [void]$queue.WaitOne() } catch [System.Threading.AbandonedMutexException] { }
try {
    foreach ($one in $Pack) {
        Copy-Item $one $tried -Force; "pack $one"
        & pwsh -NoProfile -File "$PSScriptRoot\run_qa.ps1" -Exe $Exe -Scenario $Scenario -Profile $Profile -Character $Character -Place $Place -TimeoutSeconds $TimeoutSeconds | Select-Object -Last 2
    }
} finally { $queue.ReleaseMutex() }
