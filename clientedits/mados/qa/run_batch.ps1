# Runs a list of self-test scenarios one after another in one turn of the shared queue (mf-qa.ps1's lock) and prints each verdict.
#   pwsh -NoProfile -File clientedits\mados\qa\run_batch.ps1 -Exe <exe> [-Only name,name]
# The regression set for a client release: about 40 minutes for all of it.
param([Parameter(Mandatory)][string]$Exe, [string[]]$Only, [string]$Scen = "$PSScriptRoot\scenarios")
$dummy = '1781.2,344.5,-62.2,6.09'; $far = '1770.4,346.6,-62.2,6.09'
$runs = @(
 @{n='centurion_options'; s='centurion_options'; a=@()}
 @{n='combat_input'; s='combat_input'; a=@('-Character','Madoshunt','-Place',$far); sql='combat_input_setup'}
    @{n='pad_possessed'; s='pad_possessed'; a=@('-Character','Madoshunt','-Map','1','-Place','-5588.8,-3752.2,-58.0,4.2'); sql='pad_possessed_setup'}
 @{n='button_visuals_loc'; s='button_visuals_loc'; a=@('-Place',$dummy); sql='button_visuals_loc_setup'}
 @{n='button_visuals_alerts'; s='button_visuals_alerts'; a=@('-Place',$dummy); sql='button_visuals_alerts_setup'}
 @{n='button_visuals_procs'; s='button_visuals_procs'; a=@('-Place',$dummy); sql='button_visuals_procs_setup'; down='button_visuals_procs_teardown'}
 @{n='cooldown_viewer'; s='cooldown_viewer'; a=@('-Place',$dummy,'-TimeoutSeconds','420'); sql='cooldown_viewer_setup'}
 @{n='cooldown_viewer_warrior'; s='cooldown_viewer_centurion'; a=@('-Place',$dummy); sql='cooldown_viewer_centurion_setup'}
 @{n='cooldown_viewer_hunter'; s='cooldown_viewer_centurion'; a=@('-Character','Madoshunt','-Place',$far); sql='cooldown_viewer_centurion_setup'; down='cooldown_viewer_centurion_teardown'}
 @{n='damage_meter'; s='damage_meter'; a=@('-Place',$dummy)}
 @{n='damage_meter_pet'; s='damage_meter'; a=@('-Character','Madoshunt','-Place',$far); sql='damage_meter_setup'}
 @{n='graphics_profile'; s='graphics_profile'; a=@('-Place',$dummy)}
 @{n='graphics_profile_raid'; s='graphics_profile_raid'; a=@('-KeepConfig','-Map','249','-Place','29.16,-71.34,-8.18,4.58')}
 @{n='target_fps'; s='target_fps'; a=@('-Place',$dummy)}
 @{n='click_cast'; s='click_cast'; a=@('-Character','Madoshunt','-Place',$far); sql='click_cast_setup'}
 @{n='click_cast_relog'; s='click_cast_relog'; a=@('-KeepConfig','-Character','Madoshunt','-Place',$far); sql='click_cast_setup'; down='click_cast_teardown'}
 @{n='soft_interact_npc'; s='soft_interact'; a=@('-Place','1773.6,337.3,-62.2,4.64'); sql='soft_interact_setup'}
 @{n='soft_interact_object'; s='soft_interact'; a=@('-Map','1','-Place','-7153.0,-3826.9,9.2,4.22'); sql='soft_interact_setup'}
 @{n='auto_shot'; s='auto_shot'; a=@('-Character','Madoshunt','-Place',$far)}
 @{n='swing_timer'; s='swing_timer'; a=@('-Place',$dummy)}
 @{n='ragdoll'; s='ragdoll'; a=@('-Place','1936.4,1571.2,83.4,0')}
 @{n='dropped_weapons'; s='dropped_weapons'; a=@('-Place','-13204.6,276.6,22.2,0.6'); sql='dropped_weapons_setup'}
 @{n='dropped_weapons_throw'; s='dropped_weapons_throw'; a=@('-Place','-13204.6,276.6,22.2,0.6','-TimeoutSeconds','150'); sql='dropped_weapons_setup'}
 @{n='killcam_cost'; s='killcam_cost'; a=@('-Map','1','-Place','1629.4,-4373.4,31.5,3.5','-TimeoutSeconds','150')}
 @{n='dead_chat'; s='dead_chat'; a=@('-Place','-13207,275,160,0'); sql='dead_chat_setup'; down='ragdoll_player_cleanup'}
 @{n='killcam'; s='killcam'; a=@('-Place','2782.1,-1603.5,130.9,1.863','-TimeoutSeconds','780'); sql='ragdoll_player_setup'; drive='killcam_drive'; down='ragdoll_player_cleanup'}
 @{n='mail_refresh'; s='mail_refresh'; a=@('-Map','1','-Place','-7153.0,-3826.9,9.2,4.22'); sql='mail_refresh_setup'; down='mail_refresh_cleanup'}
 @{n='swing_anim'; s='swing_anim'; a=@('-Place',$dummy)}
 @{n='body_shape_create'; s='body_shape'; a=@(); glue='body_shape_create'}
 @{n='body_shape_female'; s='body_shape'; a=@('-Character','Madosshape','-Map','1','-Place','-1777.2,-198.8,-9.0,0.8')}
 @{n='body_shape_male'; s='body_shape'; a=@('-Map','1','-Place','-1777.2,-198.8,-9.0,0.8')}
 @{n='appearance_npc'; s='appearance_npc'; a=@('-Character','Madosshape','-Place','-13212.3,218.9,33.5,3.14'); sql='appearance_setup'}
 @{n='appearance_change'; s='body_shape'; a=@(); glue='appearance_change'}
 @{n='appearance_barber'; s='body_shape'; a=@(); sql='appearance_barber'; glue='appearance_barber'}
)
$plink = 'C:\Program Files\PuTTY\plink.exe'
# The addon's log keeps growing across runs: only what this run added counts.
function Get-SavedLog { $f = Get-ChildItem 'C:\Projects\Gamedev\wow\clients\centurion-qa\WTF\Account' -Recurse -Filter MadosSelfTest.lua -ErrorAction SilentlyContinue | Select-Object -First 1; if ($f) { @(Get-Content $f.FullName).Count } else { 0 } }
$lock = New-Object System.Threading.Mutex($false, 'Global\MadosForeverBuild')
"waiting for the queue..."
$held = $env:MF_HELD -split ',' -contains 'Queue'    # mf-lock.ps1 has it for us
if (-not $held) { try { [void]$lock.WaitOne() } catch [System.Threading.AbandonedMutexException] { } }
"got the queue $(Get-Date -Format HH:mm:ss)"
# Runs named in <Scen>\also.txt join in: a batch that already waits for its turn can take more along.
if ($Only) {
    $Only = $Only -split ','
    if (Test-Path "$Scen\also.txt") { $Only += @(Get-Content "$Scen\also.txt" | ForEach-Object Trim | Where-Object { $_ }) }
    $runs = @($runs | Where-Object { $Only -contains $_.n }); "runs: $($runs.n -join ', ')"
}
try {
foreach ($r in $runs) {
    # As mf-qa.ps1: a client takes 1-1.5 GB, so wait (up to 15 min) for memory rather than push the machine into swapping.
    $until = (Get-Date).AddMinutes(15)
    while (((Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory / 1MB) -lt 1.8 -and (Get-Date) -lt $until) { Start-Sleep -Seconds 20 }
    $before = Get-SavedLog
    $args2 = @('-Exe', $Exe, '-Scenario', "$Scen\$($r.s).lua") + $r.a
    if ($r.sql) { $args2 += @('-Sql', "$Scen\$($r.sql).sql") }
    if ($r.glue) { $args2 += @('-GlueScript', "$Scen\$($r.glue).lua") }
    # A scenario's part on the realm's console, beside the client; it gets a moment to take back what it set up.
    $drive = $null
    if ($r.drive) {
        Get-ChildItem 'C:\Projects\Gamedev\wow\clients\centurion-qa\Screenshots' -File -ErrorAction SilentlyContinue | Remove-Item -Force
        $drive = Start-Process 'C:\Program Files\Git\bin\bash.exe' -ArgumentList "`"$Scen\$($r.drive).sh`"", '"C:\Projects\Gamedev\wow\clients\centurion-qa"' -NoNewWindow -PassThru -RedirectStandardOutput "$env:TEMP\$($r.drive).log"
    }
    $out = & pwsh -NoProfile -File "$PSScriptRoot\run_qa.ps1" @args2 2>&1 | Out-String
    if ($drive) {
        if (-not $drive.WaitForExit(250000)) { Stop-Process -Id $drive.Id -Force }
        Get-Content "$env:TEMP\$($r.drive).log" | ForEach-Object { "     $_" }
    }
    if ($r.down) {
        # The cleanups leave a character alone that is still online: the realm keeps it for a minute after the client quits.
        for ($i = 0; $i -lt 15; $i++) {
            $on = "SELECT COUNT(*) FROM centuriondevcharacters.characters WHERE name IN ('Madosprobe','Madoshunt','Madosshape') AND online = 1;" | & $plink -agent -batch brokilodeluxe@192.168.1.226 '~/wq.sh world' | Out-String
            if ($on -match '\|\s*0\s*\|') { break }
            Start-Sleep -Seconds 8
        }
        Get-Content "$Scen\$($r.down).sql" -Raw | & $plink -agent -batch brokilodeluxe@192.168.1.226 '~/wq.sh world' | Out-Null
    }
    $dir = if ($out -match 'run: (.+?) \(') { $Matches[1] }
    $log = if ($dir) { Join-Path $dir 'MadosSelfTestLog.lua' }
    if ($r.glue -and $dir) { $log = Join-Path $dir 'DevClientAutomation.log'; $before = 0 }
    if ($log -and (Test-Path $log)) {
        $all = @(Get-Content $log); $t = if ($r.glue) { $all } elseif ($all.Count -gt $before) { $all[([math]::Max(0, $before - 2))..($all.Count - 1)] } else { $all }
        $t | Set-Content (Join-Path $dir 'new-lines.txt')
        $ok = @($t | Select-String 'CHECK ok|OPT PASS').Count; $bad = @($t | Select-String 'CHECK FAIL|OPT FAIL|LUA ERROR|script error|stopped: ' )
        "== $($r.n): $ok ok, $(@($bad | Where-Object { $_ -notmatch ' 0 failed' }).Count) bad  [$dir]" + $(if ($out -match 'TIMEOUT') { ' TIMEOUT' })
        $bad | Select-Object -First 12 | ForEach-Object { '     ' + $_.Line.Trim().Substring(0, [math]::Min(230, $_.Line.Trim().Length)) }
    } else { "== $($r.n): NO LOG"; $out.Trim() -split "`n" | Select-Object -Last 6 }
}
} finally { if (-not $held) { $lock.ReleaseMutex() } }
"BATCH DONE"
