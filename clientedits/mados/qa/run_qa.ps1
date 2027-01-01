# Runs one Mados self-test in the QA profile and collects its screenshots and logs.
#   run_qa.ps1 -Exe <WowClient64.exe built with MADOS_DEV_CLIENT_AUTOMATION> -Scenario <scenarios\name.lua>
# The client logs in to CenturionDev as the MADOSQA account (password piped from its DPAPI file by
# Start-MadosDevBenchmark.ps1, never printed), enters the world as Madosprobe, runs the scenario
# through the MadosSelfTest addon and quits. Output: <Profile>\qa-runs\<timestamp>-<scenario>\.
# -Place 'x,y,z,o' moves the character first (-Map, default 0), through ~/wq.sh on the game box
# (Pageant key). -Character Madoshunt logs in the orc hunter instead of Madosprobe (orc warrior);
# the client makes the character on its first run. -Sql <file> runs a setup script on the dev
# databases once the character is offline.
# -GlueScript <file> runs that Lua file on the character list instead of entering the world: it logs with
# DevGlueReport(text) to DevClientAutomation.log and has to call QuitGame() itself.
# The dev server keeps a quit character online for about a minute, so the script waits for that.
# Scenes: Gurubashi tunnel facing the Tunnel Watcher (a model the baseMip bug blackens) =
# '-13235,201.5,31,0.23'.
param(
    [Parameter(Mandatory)][string]$Exe,
    [Parameter(Mandatory)][string]$Scenario,
    [string]$Profile = 'C:\Projects\Gamedev\wow\clients\centurion-qa',
    [string]$Account = 'MADOSQAA5E223',
    [string]$CredentialFile = "$env:USERPROFILE\.codex\centurion-dev\MADOSQAA5E223.dpapi",
    [int]$TimeoutSeconds = 300,
    [switch]$KeepConfig,
    [string]$Place,
    [int]$Map = 0,
    [ValidateSet('Madosprobe','Madoshunt','Madosshape')][string]$Character = 'Madosprobe',
    [string]$Sql,
    [string]$GlueScript,
    [string]$GameHost = 'brokilodeluxe@192.168.1.226',
    [string]$RealmList = '',                            # another login server, and
    [string]$CharacterDb = 'centuriondevcharacters'     # that realm's characters (tools\tanaris\realm\rts-qa.ps1)
)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
# One run at a time on this machine: both QA characters share one account, and a second login kicks
# the first, so runs started by different sessions take turns.
$qaLock = New-Object System.Threading.Mutex($false, 'Global\MadosQARun')
try { [void]$qaLock.WaitOne() } catch [System.Threading.AbandonedMutexException] { }
try {
if (-not $KeepConfig -or -not (Test-Path (Join-Path $Profile 'WTF\Config.wtf'))) {
    & (Join-Path $root 'make_qa_profile.ps1') -Profile $Profile | Out-Null
} else {
    Copy-Item (Join-Path $root 'addon\MadosSelfTest\*') (Join-Path $Profile 'Interface\AddOns\MadosSelfTest') -Force
}
if ($RealmList) {
    $config = Join-Path $Profile 'WTF\Config.wtf'
    @(Get-Content $config | Where-Object { $_ -notmatch '^SET realmList ' }) + ('SET realmList "{0}"' -f $RealmList) | Set-Content $config -Encoding ASCII
}
Copy-Item $Scenario (Join-Path $Profile 'Interface\AddOns\MadosSelfTest\Scenario.lua') -Force
Copy-Item $Exe (Join-Path $Profile 'WowClient64.exe') -Force
# Packs that do not fit each other show a crooked face: say so before anybody looks at pictures of it.
& python (Join-Path $root 'check_looks.py') $Profile
if ($LASTEXITCODE) { throw 'the packs of this profile do not fit together (LOOKS lines above): nothing was run' }

$plink = 'C:\Program Files\PuTTY\plink.exe'
function Invoke-DevSql([string]$Sql) { $Sql | & $plink -agent -batch $GameHost '~/wq.sh world' }
for ($i = 0; $i -lt 12; $i++) {
    $online = Invoke-DevSql "SELECT online FROM $CharacterDb.characters WHERE name='$Character';" | Select-String '\|\s*([01])\s*\|'
    if ($online -and $online.Matches[0].Groups[1].Value -eq '0') { break }
    Start-Sleep -Seconds 10
}
if ($Place) {
    $x, $y, $z, $o = $Place.Split(',')
    Invoke-DevSql "UPDATE $CharacterDb.characters SET map=$Map, position_x=$x, position_y=$y, position_z=$z, orientation=$o WHERE name='$Character' AND online=0;" | Out-Null
    # A client that quit inside a battleground leaves its match in here. The realm forgets it at login only for a character saved on a
    # battleground map, and this one no longer is: it would count as in a match for good, and no queue would take it, without a word.
    Invoke-DevSql "UPDATE $CharacterDb.character_battleground_data b JOIN $CharacterDb.characters c ON c.guid=b.guid SET b.instanceId=0 WHERE c.name='$Character' AND c.online=0;" | Out-Null
}
if ($Sql) { Get-Content $Sql -Raw | & $plink -agent -batch $GameHost '~/wq.sh world' }
$env:MADOS_DEV_BENCHMARK_CHARACTER = $Character
$env:MADOS_DEV_GLUE_SCRIPT = if ($GlueScript) { (Resolve-Path $GlueScript).Path } else { $null }

$shots = Join-Path $Profile 'Screenshots'
Get-ChildItem $shots -File -ErrorAction SilentlyContinue | Remove-Item -Force
Remove-Item (Join-Path $Profile 'Logs\DevClientAutomation.log') -ErrorAction SilentlyContinue

$start = Get-Date
$clientId = & 'C:\Projects\Gamedev\wow\clients\centurion-remastered-source\Start-MadosDevBenchmark.ps1' -Profile $Profile -Account $Account -CredentialFile $CredentialFile
$client = Get-Process -Id $clientId
if (-not $client.WaitForExit($TimeoutSeconds * 1000)) {
    Stop-Process -Id $clientId -Force
    Write-Output "TIMEOUT after $TimeoutSeconds s: client stopped"
}
$elapsed = [int]((Get-Date) - $start).TotalSeconds

$name = [IO.Path]::GetFileNameWithoutExtension($Scenario)
$out = Join-Path $Profile ("qa-runs\{0:yyyyMMdd-HHmmss}-{1}" -f $start, $name)
New-Item -ItemType Directory -Force $out | Out-Null
Get-ChildItem $shots -File | Sort-Object LastWriteTime | ForEach-Object -Begin { $i = 0 } -Process {
    $i++; Copy-Item $_.FullName (Join-Path $out ('{0:D2}{1}' -f $i, $_.Extension))
}
foreach ($log in 'DevClientAutomation.log','Vulkan.log','FrameXML.log') {
    $p = Join-Path $Profile "Logs\$log"
    if (Test-Path $p) { Copy-Item $p $out }
}
$saved = Get-ChildItem (Join-Path $Profile 'WTF\Account') -Recurse -Filter MadosSelfTest.lua -ErrorAction SilentlyContinue | Select-Object -First 1
if ($saved) {
    Copy-Item $saved.FullName (Join-Path $out 'MadosSelfTestLog.lua')
    # And the head the client really loaded: its cache once gave the original for the HD one (runtime 1.00078).
    $head = Select-String -LiteralPath $saved.FullName -Pattern '[0-9] HEAD ([^"]+)"' -CaseSensitive | Select-Object -Last 1
    $hd = (Get-Content (Join-Path $Profile 'CenturionOptions\ActiveTestPacks.txt') -Raw -ErrorAction SilentlyContinue) -match 'hd-players'
    if (-not $head -or $head.Matches[0].Groups[1].Value -eq 'not loaded') { Write-Output 'HEAD not looked at' }
    elseif (($head.Matches[0].Groups[1].Value -match '[\\/]hd[\\/]') -eq [bool]$hd) { Write-Output "HEAD ok: $($head.Matches[0].Groups[1].Value)" }
    else { Write-Output "HEAD FAIL: HD players are $(if ($hd) { 'on' } else { 'off' }), the client loaded $($head.Matches[0].Groups[1].Value). Its face is wrong." }
}
Write-Output "run: $out ($elapsed s, $((Get-ChildItem $out -Filter *.tga).Count) screenshot(s))"
} finally {
    $qaLock.ReleaseMutex()
}
