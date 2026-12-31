# One run of scenarios\hd_particles.lua in a profile of its own (hard links to the installed client's archives, never
# written to), with the pack of make_particle_pack.py in its Data folder. Takes the shared client queue's turn.
#   run_particles.ps1 -Exe <QA build> [-Pack qa-particles.MPQ]
param([Parameter(Mandatory)][string]$Exe, [string]$Scenario = "$PSScriptRoot\scenarios\hd_particles.lua", [string]$Pack, [int]$TimeoutSeconds = 240)
$ErrorActionPreference = 'Stop'
$client = 'C:\Projects\Gamedev\wow\clients\centurion'
$profile2 = 'C:\Projects\Gamedev\wow\clients\centurion-qa-particles'
foreach ($sub in 'Data', 'Data\enUS') {
    $dir = Join-Path $profile2 $sub
    New-Item -ItemType Directory -Force $dir | Out-Null
    Get-ChildItem (Join-Path $client $sub) -File | Where-Object { $_.Extension -eq '.MPQ' -and $_.Name -notin 'patch-{.MPQ', 'patch-}.MPQ' } | ForEach-Object {
        $link = Join-Path $dir $_.Name
        $have = Get-Item -LiteralPath $link -ErrorAction SilentlyContinue
        if ($have -and ($have.Length -ne $_.Length -or $have.LastWriteTimeUtc -ne $_.LastWriteTimeUtc)) { Remove-Item -LiteralPath $link -Force; $have = $null }
        if (-not $have) { New-Item -ItemType HardLink -Path $link -Target $_.FullName | Out-Null }
    }
}
$slot = Join-Path $profile2 'Data\patch-}.MPQ'
Remove-Item -LiteralPath $slot -Force -ErrorAction SilentlyContinue
if ($Pack) { Copy-Item -LiteralPath $Pack -Destination $slot }
& pwsh -NoProfile -File 'D:\mados-forever\mf-qa.ps1' -Exe $Exe -Scenario $Scenario -Profile $profile2 -Map 0 -Place '-13207,275,22.2,0.6' -TimeoutSeconds $TimeoutSeconds
$log = Get-ChildItem (Join-Path $profile2 'qa-runs') -Directory -ErrorAction SilentlyContinue | Sort-Object Name | Select-Object -Last 1 | ForEach-Object { Join-Path $_.FullName 'Vulkan.log' }
# The pictures alone do not tell: a draw whose shaders the table does not know falls back to the engine's own in silence.
$built = if ($log -and (Test-Path $log)) { @(Select-String -LiteralPath $log -Pattern 'built #.*vs="HdParticle"').Count } else { 0 }
Write-Host ("CHECK {0} the particle shaders were built ({1} pipelines)" -f $(if ($built) { 'ok' } else { 'FAIL' }), $built)
