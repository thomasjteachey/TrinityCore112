"""python kill_announcer_report.py <run folder> <folder with the voice's .wav files>: the verdict on a kill_announcer.lua run.

Its own checks, and whether each line the client was told to play is really in the recording of the client's sound: of all the
lines' files, the one that fits the recording best around that moment has to be the right one. Exit 0 = all well.
"""
import re
import sys
from pathlib import Path

import numpy as np
import soundfile
from scipy import signal

RATE = 12000


def load(path):
    x, rate = soundfile.read(str(path))
    x = x.mean(1) if x.ndim > 1 else x
    x = signal.resample_poly(x, RATE, rate)
    return signal.sosfilt(signal.butter(4, [150, 5000], "band", fs=RATE, output="sos"), x)


def main(run, voice):
    log = (run / "MadosSelfTestLog.lua").read_text(encoding="utf-8", errors="replace")
    lines = re.findall(r'"(KA\|[^\n]*?)",? *(?:--.*)?$', log, re.M)
    bad = 0
    for line in lines:
        print(line.replace('\\"', '"'))
        bad += "CHECK FAIL" in line or "LUA ERROR" in line
    if not any("QUIT|done" in line for line in lines):
        print("CHECK FAIL the scenario did not finish")
        bad += 1
    said = [(float(at), key) for at, key in re.findall(r"SAID\|([\d.]+)\|(\w+)", "\n".join(lines))]
    sound, files = load(run / "sound.wav"), {p.stem: load(p) for p in voice.glob("*.wav")}
    start = float((run / "sound.wav.start").read_text())
    for at, key in said:
        first = max(0, int((at - start - 0.4) * RATE))
        fit = {}
        for name, x in files.items():
            piece = sound[first:first + int(1.4 * RATE) + len(x)]
            if len(piece) <= len(x):
                continue
            match = signal.fftconvolve(piece, x[::-1], "valid")
            power = np.sqrt(np.maximum(signal.fftconvolve(piece ** 2, np.ones(len(x)), "valid"), 1e-12) * (x ** 2).sum())
            fit[name] = (np.abs(match) / power).max()
        best = max(fit, key=fit.get) if fit else None
        good = best == key and fit[key] > 0.35
        bad += not good
        print("HEARD %s %-14s best %s %.2f" % ("ok  " if good else "FAIL", key, best, fit.get(best, 0)))
    if not said:
        bad += 1
    print("== kill announcer: %s, %d lines played" % ("all well" if not bad else "%d BAD" % bad, len(said)))
    return bad != 0


if __name__ == "__main__":
    sys.exit(main(Path(sys.argv[1]), Path(sys.argv[2])))
