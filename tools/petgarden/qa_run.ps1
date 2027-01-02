# The Pet Garden in a client on the private test realm (tools/tanaris/realm): lends the realm our tables, map data, rows and settings, plays
# clientedits/mados/qa/scenarios/pet_garden.lua and gives everything back.
#   pwsh -NoProfile -File tools\petgarden\qa_run.ps1 -Exe D:\mados-forever\exe\<sha>\WowClient64.exe -Out <build_pets.py's --out> -MapData <regen_map_data's -Work> -Server <commit> [-Parts '1 2 3 4 5 6 7 visit'] [-Ui <the client source's Centurion\Gameplay folder: its Lua instead of what is built in>]
param([Parameter(Mandatory)][string]$Exe, [Parameter(Mandatory)][string]$Out, [Parameter(Mandatory)][string]$MapData, [Parameter(Mandatory)][string]$Server, [string]$Parts = '1 2 3 4 5 6 7 8 9 10 visit', [string]$Ui = '', [string]$Packs = '', [string]$Chars = '', [string]$Profile = '')
$ErrorActionPreference = 'Stop'
if ($Ui) { $env:MADOS_DEV_UI_DIR = (Resolve-Path $Ui).Path }
$repo = Resolve-Path "$PSScriptRoot\..\.."; $Exe, $Out, $MapData = $Exe, $Out, $MapData | ForEach-Object { (Resolve-Path $_).Path }; Set-Location $repo; $bash = 'C:\Program Files\Git\bin\bash.exe'; $qa = "$repo\tools\tanaris\realm\rts-qa.ps1"; $rts = "$repo\tools\tanaris\realm\rts.sh" -replace '\\', '/'
$lend = "$PSScriptRoot\qa_realm.sh" -replace '\\', '/'
$queue = New-Object System.Threading.Mutex($false, 'Global\MadosForeverBuild'); $held = $env:MF_HELD -split ',' -contains 'Queue'
Write-Output "$(Get-Date -Format T) waiting for the client queue"
if (-not $held) { try { [void]$queue.WaitOne() } catch [System.Threading.AbandonedMutexException] { } ; $env:MF_HELD = 'Queue' }
try {
    Write-Output "$(Get-Date -Format T) our turn"
    & $bash $rts stop
    & $bash $lend lend ($Out -replace '\\', '/') ($MapData -replace '\\', '/'); if ($LASTEXITCODE) { throw 'the realm did not take our files' }
    if ($Chars) { & $bash -c "'$rts' sql characters < '$($Chars -replace '\\','/')'"; if ($LASTEXITCODE) { throw 'the SQL failed' } }    # the tables of an older garden, with something in them
    $first = $true
    # The client module, for a client that does not have it built in: twice would be two windows.
    $module = "$PSScriptRoot\..\..\clientedits\petgarden\CENTURION_PetGarden.lua"
    & python -c "import sys; sys.exit(b'CenturionPetBattle' in open(sys.argv[1],'rb').read())" $Exe; $lua_ = if ($LASTEXITCODE) { @{} } else { @{ Lua = $module } }
    $archives = if ($Packs) { @{ Packs = $Packs } } else { @{ Pack = "$Out\petgarden.MPQ" } }      # -Packs: the packs of a release, in the places of the installed ones
    if ($Profile) { $archives.Profile = $Profile }
    foreach ($part in $Parts -split ' ') {
        if ($part -in 'visit', 'quick', 'logout', 'day', 'farm', 'earn', 'full', 'busy', 'many', 'along') {    # two scripted players, no client; many: several of one kind, growing and mind control; along: the one of them that comes along outside, and what is remembered; quick: without the battle, the race and the drills; logout: only logging out and in again; farm: the field; earn: what cups, games and expeditions pay; full: every companion there is, out at once; busy: the same while the realm is slow; day: the shrine's one addon a day (before visit, or without it)
            if ($first) { $first = $false; & $bash $rts install $Server; if ($LASTEXITCODE) { throw 'that server build is not there' }; & $bash -c "'$rts' sql world < '$("$Out\world.sql" -replace '\\','/')'" }
            & $bash $rts start; & $bash $lend visit $(if ($part -ne 'visit') { $part }); & $bash $rts stop; continue
        }
        $lua = "$env:TEMP\pet_garden_part$part.lua"
        [IO.File]::WriteAllText($lua, ([IO.File]::ReadAllText("$repo\clientedits\mados\qa\scenarios\pet_garden.lua") -replace '(?m)^local PART = \d', "local PART = $part"))
        if ($part -eq '11') {    # every companion spell there is
            $b = [IO.File]::ReadAllBytes("$Out\server-dbc\SkillLineAbility.dbc"); $size = [BitConverter]::ToInt32($b, 12)
            $spells = 0..([BitConverter]::ToInt32($b, 4) - 1) | ForEach-Object { $at = 20 + $_ * $size; if ([BitConverter]::ToInt32($b, $at + 4) -eq 778) { [BitConverter]::ToInt32($b, $at + 8) } } | Sort-Object -Unique
            [IO.File]::WriteAllText($lua, "PetGardenAllSpells = '$($spells -join ' ')'`n" + [IO.File]::ReadAllText($lua))
        }
        $sql = "$Out\world.sql"
        if ($part -eq '9') {    # all of the shrine's pets stand in the arena for this one
            if ($first) { $sql = "$env:TEMP\pet_garden_gallery.sql"; Get-Content "$Out\world.sql", "$PSScriptRoot\qa_gallery.sql" | Set-Content $sql } else { & $bash -c "'$rts' sql world < '$("$PSScriptRoot\qa_gallery.sql" -replace '\\','/')'" }
        }
        $more = @{}; if ($first) { $first = $false; $more = @{ Server = $Server; Sql = $sql } }
        if ($part -eq '7') { $more.Drive = "$PSScriptRoot\qa_ornaments.sh" }
        if ($part -eq '10') { $more.Drive = "$PSScriptRoot\qa_farm.sh" }
        & pwsh -NoProfile -File $qa -Exe $Exe -Scenario $lua @archives @lua_ -Map 0 -Place '-13223.2,225.4,33.3,4.2' -TimeoutSeconds 560 @more | Tee-Object -Variable said
        # What failed inside the client: its log holds the runs before this one too.
        $run = ($said | Select-String '^run: (.*) \(\d+ s').Matches | ForEach-Object { $_.Groups[1].Value } | Select-Object -Last 1
        $mine = if ($run) { @(Get-Content "$run\MadosSelfTestLog.lua" | Where-Object { $_ -match ' PET ' }) } else { @() }
        $ends = @(0..($mine.Count) | Where-Object { $mine[$_] -match ' PET RESULT' })
        if ($ends) { $mine = $mine[$(if ($ends.Count -gt 1) { $ends[-2] + 1 } else { 0 })..$ends[-1]] }
        $failed = @($mine -match 'CHECK FAIL'); $failed
        Write-Output "CLIENT part ${part}: $(@($mine -match 'CHECK ok').Count) ok, $($failed.Count) failed$(if (-not $ends) { ', and it did not come to its end' })"
    }
} finally {
    & $bash $rts stop
    & $bash $lend back
    if (-not $held) { $env:MF_HELD = ''; $queue.ReleaseMutex() }
    Write-Output "$(Get-Date -Format T) done"
}
