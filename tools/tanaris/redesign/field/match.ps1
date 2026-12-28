# Matches between two computers on the test realm, watched through `rts state`, in the same queue as the client runs (rts-qa.ps1 stops
# whatever realm it finds). Afterwards story.py makes a readable account of each log.
#   pwsh -NoProfile -File tools\tanaris\redesign\field\match.ps1 -Server <commit> -Out <folder> [-Seconds 420] [-Matches 02,11+1500]
param([Parameter(Mandatory)][string]$Server, [Parameter(Mandatory)][string]$Out, [int]$Seconds = 420, [string[]]$Matches = @('02', '11'))
$plink = 'C:\Program Files\PuTTY\plink.exe'; $at = 'brokilodeluxe@192.168.1.226'
$queue = New-Object System.Threading.Mutex($false, 'Global\MadosForeverBuild')
try { [void]$queue.WaitOne() } catch [System.Threading.AbandonedMutexException] { }
try {
    (Get-Content -Raw (Join-Path $PSScriptRoot 'match.sh')) -replace "`r", '' | & $plink -agent -batch $at 'cat > rts-check/match.sh; chmod +x rts-check/match.sh'
    & $plink -agent -batch $at "rts-check/match.sh $Server $Seconds $(($Matches -split ',') -join ' ') < /dev/null"
} finally { $queue.ReleaseMutex() }
New-Item -ItemType Directory -Force $Out | Out-Null
foreach ($i in 1..($Matches -split ',').Count) { & $plink -agent -batch $at "cat rts-check/match-$i.log" | Set-Content (Join-Path $Out "match-$i.log") }
