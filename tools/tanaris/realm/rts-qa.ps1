# One client run on the War for Tanaris test realm (rts.sh): waits for the PC's client queue, starts the realm, opens the SSH tunnel, plays
# the scenario and stops everything it started.
#   pwsh -NoProfile -File tools\tanaris\realm\rts-qa.ps1 -Exe D:\mados-forever\exe\<sha>\WowClient64.exe -Scenario <file.lua>
#        [-Server <commit>]   installs that finished build of rts.sh first, when it is this run's turn: another session's may be there by then
#        [-Drive <file.sh>]   a Git Bash script that plays the server's side (rts.sh cmd ...) while the client runs; its argument is its log file
#        [-Sql <file.sql>]    run on the realm's world database before the realm starts      [-Place 'x,y,z,o' -Map 1] [-TimeoutSeconds 300]
#        [-Lua <file.lua>]    more Lua for the client to load, before the scenario (a UI file you are still writing)
#        [-Pack <file.MPQ>]   an archive of yours, above every other one
#        [-Packs <folder>]    archives in place of the installed client's of the same name: how players get them. Before you publish a pack, test
#                             it this way: -Pack hides that another pack comes before yours. Model packs (all, players, stock) need a -Profile
#                             whose CenturionOptions\ModelProfiles is a folder of its own: the usual one is a link into the installed client
# Run it in the background. Pictures (png) and logs: clients\centurion-qa-rts\qa-runs\<time>-<scenario>\.
param(
    [Parameter(Mandatory)][string]$Exe,
    [Parameter(Mandatory)][string]$Scenario,
    [string]$Server = '', [string]$Drive = '', [string]$Sql = '', [string]$Lua = '', [string]$Pack = '', [string]$Packs = '', [string]$Profile = 'C:\Projects\Gamedev\wow\clients\centurion-qa-rts',
    [string]$Place = '-7100,-3770,9,0', [int]$Map = 1, [int]$TimeoutSeconds = 300
)
$ErrorActionPreference = 'Stop'
$profile_ = $Profile; $client = 'C:\Projects\Gamedev\wow\clients\centurion'
$bash = 'C:\Program Files\Git\bin\bash.exe'; $rts = (Join-Path $PSScriptRoot 'rts.sh') -replace '\\', '/'
$qa = Resolve-Path (Join-Path $PSScriptRoot '..\..\..\clientedits\mados\qa')
foreach ($file in $Exe, $Scenario, $Drive, $Sql, $Lua, $Pack, $Packs) { if ($file -and -not (Test-Path -LiteralPath $file)) { throw "not found: $file" } }

$queue = New-Object System.Threading.Mutex($false, 'Global\MadosForeverBuild')
$held = $env:MF_HELD -split ',' -contains 'Queue'    # mf-lock.ps1 has it for us
Write-Output 'Waiting for the build/test queue...'
if (-not $held) { try { [void]$queue.WaitOne() } catch [System.Threading.AbandonedMutexException] { } }
$tunnel = $null; $driver = $null; $up = $false
try {
    $until = (Get-Date).AddMinutes(15)
    while (((Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory / 1MB) -lt 1.8 -and (Get-Date) -lt $until) { Start-Sleep 20 }

    # Data: links to the installed client's archives, and a slot for yours.
    foreach ($sub in 'Data', 'Data\enUS') {
        $dir = Join-Path $profile_ $sub; New-Item -ItemType Directory -Force $dir | Out-Null
        Get-ChildItem (Join-Path $client $sub) -File | Where-Object Extension -eq '.MPQ' | ForEach-Object {
            $link = Join-Path $dir $_.Name; $have = Get-Item -LiteralPath $link -ErrorAction SilentlyContinue
            if ($have -and ($have.Length -ne $_.Length -or $have.LastWriteTimeUtc -ne $_.LastWriteTimeUtc)) { Remove-Item -LiteralPath $link -Force; $have = $null }
            if (-not $have) { New-Item -ItemType HardLink -Path $link -Target $_.FullName | Out-Null }
        }
    }
    $slot = Join-Path $profile_ 'Data\patch-}.MPQ'
    Remove-Item -LiteralPath $slot -Force -ErrorAction SilentlyContinue
    if ($Pack) { Copy-Item -LiteralPath $Pack -Destination $slot }
    if ($Packs) {
        foreach ($file in Get-ChildItem $Packs -File -Filter *.MPQ) {
            $to = 'Data', 'Data\enUS', 'CenturionOptions\ModelProfiles' | ForEach-Object { Join-Path (Join-Path $profile_ $_) $file.Name } | Where-Object { Test-Path -LiteralPath $_ }
            if (@($to).Count -ne 1) { throw "$($file.Name): the installed client has no pack of that name" }
            foreach ($up_ in (Split-Path $to), (Split-Path (Split-Path $to))) { if ((Get-Item -LiteralPath $up_).LinkType) { throw "$up_ is the installed client's own folder: use a -Profile of make_own_packs_profile.ps1 with real model packs" } }
            Remove-Item -LiteralPath $to -Force          # a link: never write into it, that would change the installed client
            Copy-Item -LiteralPath $file.FullName -Destination $to
        }
    }

    # The rows first: a realm reads most tables only when it starts. One that still runs would keep its old build and rows.
    if ($Server -or $Sql) { & $bash $rts stop }
    if ($Server) { & $bash $rts install $Server; if ($LASTEXITCODE) { throw 'that server build is not there' } }
    if ($Sql) { & $bash -c "'$rts' sql world < '$($Sql -replace '\\','/')'"; if ($LASTEXITCODE) { throw 'the SQL failed' } }
    & $bash $rts start; if ($LASTEXITCODE) { throw 'the test realm did not start' }; $up = $true
    $tunnel = Start-Process 'C:\Program Files\PuTTY\plink.exe' -ArgumentList '-agent -batch -N -L 3735:127.0.0.1:3735 -L 8103:127.0.0.1:8103 brokilodeluxe@192.168.1.226' -WindowStyle Hidden -PassThru
    Start-Sleep 3; if ($tunnel.HasExited) { throw 'the SSH tunnel did not open' }

    $play = $Scenario
    if ($Lua) { $play = Join-Path $env:TEMP ([IO.Path]::GetFileName($Scenario)); [IO.File]::WriteAllText($play, "(function()`n" + [IO.File]::ReadAllText($Lua) + "`nend)();`n" + [IO.File]::ReadAllText($Scenario)) }
    if ($Drive) {
        $log = Join-Path $profile_ 'drive.log'; Remove-Item $log -ErrorAction SilentlyContinue
        $env:RTS_CMD = "$rts cmd"; $env:RTS_CLIENT = 'centurion-qa-rts'
        $driver = Start-Process $bash -ArgumentList ('"{0}" "{1}"' -f ($Drive -replace '\\', '/'), ($log -replace '\\', '/')) -WindowStyle Hidden -PassThru
    }
    $said = & pwsh -NoProfile -File (Join-Path $qa 'run_qa.ps1') -Exe $Exe -Scenario $play -Profile $profile_ -Map $Map -Place $Place -TimeoutSeconds $TimeoutSeconds -RealmList '127.0.0.1:3735' -CharacterDb rtstest_characters
    $said
    $out = ($said | Select-String '^run: (.*) \(\d+ s').Matches | ForEach-Object { $_.Groups[1].Value } | Select-Object -Last 1
    if ($out) {
        if ($Drive) { Copy-Item $log $out -ErrorAction SilentlyContinue }
        & python -c "import glob,os,sys;from PIL import Image`nfor f in glob.glob(sys.argv[1]+'/*.tga'): t=os.path.getmtime(f); Image.open(f).convert('RGB').save(f[:-4]+'.png'); os.utime(f[:-4]+'.png',(t,t)); os.remove(f)" $out
    }
} finally {
    if ($driver) { & taskkill /T /F /PID $driver.Id 2>&1 | Out-Null }
    if ($tunnel) { Stop-Process -Id $tunnel.Id -Force -ErrorAction SilentlyContinue }
    if ($up) { & $bash $rts stop }
    if (-not $held) { $queue.ReleaseMutex() }
}
