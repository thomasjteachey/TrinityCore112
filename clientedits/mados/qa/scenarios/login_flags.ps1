# The login screen's two flag rooms in one client run, the published ones and the rebuilt ones (login_flags.lua).
#   pwsh login_flags.ps1 -Exe <automation build> -Archive <both, packed by tools\loginscene\packrooms.py>
param([Parameter(Mandatory)][string]$Exe, [Parameter(Mandatory)][string]$Archive)
$ErrorActionPreference = 'Stop'
$profile = 'C:\Projects\Gamedev\wow\clients\roster-qa'
& "$PSScriptRoot\roster.ps1" -Exe $Exe -Archive $Archive -Profile $profile -DataOnly
& "$PSScriptRoot\..\run_qa.ps1" -Exe $Exe -Scenario "$PSScriptRoot\make_character.lua" -GlueScript "$PSScriptRoot\login_flags.lua" -Profile $profile -TimeoutSeconds 100
$run = Get-ChildItem "$profile\qa-runs" -Directory | Sort-Object Name | Select-Object -Last 1
$log = Get-Content "$($run.FullName)\DevClientAutomation.log"
$log | Where-Object { $_ -match '^(CHECK|shot|done)' }
$fine = @($log -match '^CHECK ok').Count -eq 4 -and -not ($log -match 'FAIL') -and ($log -contains 'done')
"== login flags: $(if ($fine) { 'ran' } else { 'FAILED' }), pictures in $($run.FullName)"
exit [int](-not $fine)
