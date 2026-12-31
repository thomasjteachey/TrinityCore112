# check_kill_announcer_voice.ps1 <folder>: are the kill announcer's lines still understood after all the processing?
# Run by build_kill_announcer_voice.py --check, which first undoes the speed change and puts silence around each line.
# Windows' speech recognizer hears each <key>.wav and has to pick its words out of all the lines and some others.
# Exit 0 = every line heard right.
param([Parameter(Mandatory)][string]$Folder)
Add-Type -AssemblyName System.Speech
$words = 'double kill', 'triple kill', 'multi kill', 'mega kill', 'ultra kill', 'monster kill', 'killing spree', 'dominating',
    'rampage', 'unstoppable', 'godlike'
$others = 'trouble bill', 'ripple hill', 'melting till', 'hello there', 'good night', 'denominating', 'unthinkable', 'stamp age', 'filling free'
$engine = New-Object System.Speech.Recognition.SpeechRecognitionEngine
$choices = New-Object System.Speech.Recognition.Choices (, [string[]]($words + $others))
# forced choice: which phrase is it most like? By itself the engine turns down any voice this low, however clear
$engine.UpdateRecognizerSetting('CFGConfidenceRejectionThreshold', 0)
$engine.LoadGrammar((New-Object System.Speech.Recognition.Grammar (New-Object System.Speech.Recognition.GrammarBuilder $choices)))
$wrong = 0
foreach ($word in $words) {
    $engine.SetInputToWaveFile((Join-Path (Resolve-Path $Folder) (($word -replace ' ', '_') + '.wav')))
    $heard = $engine.Recognize()
    $ok = $heard -and $heard.Text -eq $word
    if (-not $ok) { $wrong++ }
    '{0,-4} {1,-14} heard "{2}" {3:N2}' -f $(if ($ok) { 'ok' } else { 'FAIL' }), $word, $heard.Text, $heard.Confidence
}
$engine.Dispose()
"$($words.Count - $wrong) of $($words.Count) lines understood"
exit [int]($wrong -gt 0)
