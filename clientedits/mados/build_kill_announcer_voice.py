"""python build_kill_announcer_voice.py <out dir> [--voice David|Mark] [--raw <dir>] [--check]

The kill announcer's voice lines (CenturionKillAnnouncer.lua of the Mados client), made here and taken from no game:
Windows' own speech engine says the words, and the rest of this script turns that into an arena announcer - lower and
bigger, a second voice under it, a little grit, a hall around it.

Writes one <key>.wav a line (44.1 kHz, mono, 16 bit). They go into the Mados patch-R at
Interface\\Centurion\\KillAnnouncer\\. A line can be swapped for any other recording of the same name; its length then
belongs in LINES of CenturionKillAnnouncer.lua (this script prints the table).

--raw keeps the speech engine's own output there. --check also has Windows' speech recognizer pick each finished line
out of all of them and some decoys (check_kill_announcer_voice.ps1), at the speed it was spoken: the recognizer does
not know voices this low. It says nothing about how good a line sounds.
"""
import argparse
import os
import subprocess
import sys
import tempfile

import numpy as np
import soundfile
from scipy import signal

RATE = 44100
# key: the words as they are spoken (the marks shape the speech engine's melody)
LINES = {
    'double_kill': 'Double kill!',
    'triple_kill': 'Triple kill!',
    'multi_kill': 'Multi kill!',
    'mega_kill': 'Mega kill!',
    'ultra_kill': 'Ultra kill!',
    'monster_kill': 'Monster kill!',
    'killing_spree': 'Killing spree!',
    'dominating': 'Dominating!',
    'rampage': 'Rampage!',
    'unstoppable': 'Unstoppable!',
    'godlike': 'God like!',
}
DEEPER = 0.86       # everything this much slower and lower, throat and all; the speech engine's own pitch does the rest
HALL, GRIT, SECOND = 0.05, 2.0, 0.30     # how much echo, overdrive and second voice
SPEAK = r'''
param([string]$Voice, [string]$Out)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Runtime.WindowsRuntime
[void][Windows.Media.SpeechSynthesis.SpeechSynthesizer,Windows.Media.SpeechSynthesis,ContentType=WindowsRuntime]
$asTask = ([System.WindowsRuntimeSystemExtensions].GetMethods() | Where-Object { $_.Name -eq 'AsTask' -and
    $_.GetParameters().Count -eq 1 -and $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncOperation`1' })[0]
$synth = New-Object Windows.Media.SpeechSynthesis.SpeechSynthesizer
$synth.Voice = [Windows.Media.SpeechSynthesis.SpeechSynthesizer]::AllVoices | Where-Object { $_.DisplayName -like "*$Voice*" } | Select-Object -First 1
if (-not $synth.Voice) { throw "No voice named $Voice" }
foreach ($line in [Console]::In.ReadToEnd().Trim() -split "`r?`n") {
    $key, $words = $line -split '\|', 2
    $ssml = "<speak version='1.0' xmlns='http://www.w3.org/2001/10/synthesis' xml:lang='en-US'><prosody rate='+10%' pitch='-22%' volume='loud'>$words</prosody></speak>"
    $task = $asTask.MakeGenericMethod([Windows.Media.SpeechSynthesis.SpeechSynthesisStream]).Invoke($null, @($synth.SynthesizeSsmlToStreamAsync($ssml)))
    $stream = [System.IO.WindowsRuntimeStreamExtensions]::AsStreamForRead($task.Result)
    $file = [IO.File]::Create((Join-Path $Out "$key.wav"))
    $stream.CopyTo($file); $file.Close()
}
'''


def speak(voice, out):
    script = os.path.join(out, 'speak.ps1')
    with open(script, 'w', encoding='ascii') as f:
        f.write(SPEAK)
    text = '\n'.join('%s|%s' % line for line in LINES.items())
    subprocess.run(['powershell', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', script, '-Voice', voice, '-Out', out],
                   input=text, text=True, check=True)
    os.remove(script)


def trim(x, floor=0.012):
    loud = np.nonzero(np.abs(x) > floor * np.abs(x).max())[0]
    return x[loud[0]:loud[-1] + 1]


def stretch(x, factor):
    """x played at another speed: factor 2 = twice as long and an octave down"""
    return np.interp(np.arange(0, len(x) - 1, 1 / factor), np.arange(len(x)), x)


def band(x, kind, freq, gain_db, q=0.8):
    """one equalizer band (the RBJ cookbook's peak and shelves)"""
    a, w = 10 ** (gain_db / 40), 2 * np.pi * freq / RATE
    c, alpha = np.cos(w), np.sin(w) / (2 * q)
    if kind == 'peak':
        b, d = [1 + alpha * a, -2 * c, 1 - alpha * a], [1 + alpha / a, -2 * c, 1 - alpha / a]
    else:
        s = 1 if kind == 'low' else -1
        r = 2 * np.sqrt(a) * alpha
        b = [a * ((a + 1) - s * (a - 1) * c + r), s * 2 * a * ((a - 1) - s * (a + 1) * c), a * ((a + 1) - s * (a - 1) * c - r)]
        d = [(a + 1) + s * (a - 1) * c + r, -s * 2 * ((a - 1) + s * (a + 1) * c), (a + 1) + s * (a - 1) * c - r]
    return signal.lfilter(np.array(b) / d[0], np.array(d) / d[0], x)


def level(x, attack=0.004, release=0.09, threshold=0.18, ratio=3.5):
    """a compressor: evens the line out, as a shout is"""
    rise, fall = np.exp(-1 / (attack * RATE)), np.exp(-1 / (release * RATE))
    env, out = 0.0, np.empty_like(x)
    for i, v in enumerate(np.abs(x)):
        k = rise if v > env else fall
        env = k * env + (1 - k) * v
        out[i] = env
    return x * np.where(out > threshold, (np.maximum(out, 1e-9) / threshold) ** (1 / ratio - 1), 1.0)


def hall(rng, seconds=1.1):
    """a hall's echo: noise dying away, its highs first, after a gap of 18 ms"""
    t = np.arange(int(seconds * RATE)) / RATE
    low = signal.sosfilt(signal.butter(2, 1400, 'low', fs=RATE, output='sos'), rng.standard_normal(len(t)))
    high = signal.sosfilt(signal.butter(2, [1400, 6500], 'band', fs=RATE, output='sos'), rng.standard_normal(len(t)))
    tail = low * np.exp(-t / 0.13) + 0.6 * high * np.exp(-t / 0.08)
    tail = signal.sosfilt(signal.butter(2, 180, 'high', fs=RATE, output='sos'), tail)
    return np.concatenate([np.zeros(int(0.018 * RATE)), tail / np.sqrt((tail ** 2).sum())])


def announce(raw, rate, rng):
    x = raw.mean(1) if raw.ndim > 1 else raw
    x = trim(x / np.abs(x).max())
    main = stretch(x, RATE / rate / DEEPER)
    # a second, slightly lower take a moment behind, and a growl well below both
    under = stretch(x, RATE / rate / DEEPER * 1.025)
    growl = signal.sosfilt(signal.butter(4, 420, 'low', fs=RATE, output='sos'), main)
    growl = np.sign(growl) * np.sqrt(np.abs(growl)) * np.abs(growl).max() ** 0.5
    growl = signal.sosfilt(signal.butter(2, [55, 300], 'band', fs=RATE, output='sos'), growl)
    delay = int(0.011 * RATE)
    y = np.zeros(max(len(main), len(under) + delay))
    y[:len(main)] += main + 0.35 * growl
    y[delay:delay + len(under)] += SECOND * under
    y = signal.sosfilt(signal.butter(2, 60, 'high', fs=RATE, output='sos'), y)
    y = band(y, 'low', 170, 4.0)
    y = band(y, 'peak', 420, -3.0)
    y = band(y, 'peak', 2600, 5.0)
    y = band(y, 'high', 5500, 3.0)
    y = level(y / np.abs(y).max())
    y = np.tanh(GRIT * y / np.abs(y).max())
    y /= np.abs(y).max()
    ring = hall(rng)
    wet = signal.fftconvolve(y, ring)
    out = HALL * wet
    out[:len(y)] += y
    end = np.nonzero(np.abs(out) > 0.006 * np.abs(out).max())[0][-1] + 1
    out = out[:end]
    fade = int(0.06 * RATE)
    out[-fade:] *= np.linspace(1, 0, fade)
    return out


def check(lines):
    with tempfile.TemporaryDirectory() as temp:
        for key, x in lines.items():
            x = signal.resample_poly(stretch(x, DEEPER), 160, 441)
            quiet = np.random.default_rng(1).normal(0, 2e-4, 11200)
            soundfile.write(os.path.join(temp, key + '.wav'), np.concatenate([quiet, x * 0.7 / np.abs(x).max(), quiet]), 16000)
        script = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'check_kill_announcer_voice.ps1')
        return subprocess.run(['powershell', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', script, temp]).returncode


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[2])
    parser.add_argument('out')
    parser.add_argument('--voice', default='David')
    parser.add_argument('--raw')
    parser.add_argument('--check', action='store_true')
    options = parser.parse_args()
    os.makedirs(options.out, exist_ok=True)
    with tempfile.TemporaryDirectory() as temp:
        raw_dir = options.raw or temp
        os.makedirs(raw_dir, exist_ok=True)
        speak(options.voice, os.path.abspath(raw_dir))
        lines = {}
        for i, key in enumerate(LINES):
            raw, rate = soundfile.read(os.path.join(raw_dir, key + '.wav'))
            lines[key] = announce(raw, rate, np.random.default_rng(100 + i))
    # equally loud to the ear, the loudest peak at -1 dB
    loud = {k: np.sqrt(np.mean(np.sort(x ** 2)[len(x) // 2:])) for k, x in lines.items()}
    lines = {k: x / loud[k] for k, x in lines.items()}
    top = max(np.abs(x).max() for x in lines.values())
    for key, x in lines.items():
        path = os.path.join(options.out, key + '.wav')
        soundfile.write(path, x / top * 10 ** (-1 / 20), RATE, subtype='PCM_16')
        print('%-14s = %.2f,   -- %d bytes' % (key, len(x) / RATE, os.path.getsize(path)))
    return check(lines) if options.check else 0


if __name__ == '__main__':
    sys.exit(main())
