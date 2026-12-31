"""python make_match_music_film.py <run folder of match_music.lua> <out name without ending> [width]

The two filmed moments as one film, <out>.mp4 with the sound the client played (recorded by record_client_sound.ps1) and <out>.gif without.
A bar under the picture says what is heard and why, from the run's own log.
"""

from pathlib import Path
import re
import subprocess
import sys
import tempfile

from PIL import Image, ImageDraw, ImageFont

from match_music_report import lines

PIECES = {"14869": "Wintergrasp battle music", "17346": "Icecrown gunship battle music"}
COLOURS = {"calm": (170, 200, 170), "tense": (240, 190, 80), "climax": (240, 95, 80)}
FPS = 8


def before(events, at, default=None):
    """The last event at or before that time."""
    found = default
    for when, what in events:
        if when > at:
            break
        found = what
    return found


def main():
    run, out = Path(sys.argv[1]), Path(sys.argv[2])
    width = int(sys.argv[3]) if len(sys.argv) > 3 else 960
    log = lines(run)
    clock = next((int(what.split("|")[1]) - at for at, what in log if what.startswith("CLOCK")))    # unix time of the log's zero
    music = [(at, what.split("|")[1:]) for at, what in log if what.startswith("MUSIC")]
    levels = [(at, what.split("|")[1]) for at, what in log if what.startswith("LEVEL")]
    scores = [(at, what.split("|", 1)[1]) for at, what in log if what.startswith("SCORE")]
    matches = [(at, what.split("|", 1)[1]) for at, what in log if what.startswith("MATCH")]
    side = [(at, what.split("side ")[1].split("|")[0]) for at, what in log if what.startswith("IN|")]
    over = [(at, True) for at, what in log if what.startswith("OVER")]
    begins = [(at, False) for at, what in log if what.startswith("IN|")]
    ends = sorted(over + begins)
    shots = sorted((p for p in run.iterdir() if re.fullmatch(r"\d+\.(jpe?g|tga)", p.name, re.I)), key=lambda p: int(p.stem))
    parts, first = [], None
    for _, what in log:
        if m := re.match(r"FILM (.*)\|shot (\d+)", what):
            if m[1] == "ends":
                parts.append(shots[first - 1:int(m[2])])
            else:
                first = int(m[2])
    bold = ImageFont.truetype("C:/Windows/Fonts/arialbd.ttf", width // 34)
    plain = ImageFont.truetype("C:/Windows/Fonts/arial.ttf", width // 48)

    def caption(at):
        level, piece = before(levels, at, "calm"), before(music, at, ["nothing"])
        heard = PIECES.get(piece[0].removeprefix("kit "), "the battleground's own music" if piece[0] != "nothing" else "no music")
        score = before(scores, at, "")
        points = re.match(r"(\d+):(\d+)(.*?)(?:, flags (\d)/(\d))?$", score)
        mine = 4 if before(side, at) == "Alliance" else 5
        if before(ends, at):
            why = "the match is over"
        elif level == "climax":
            why = "one side is about to win"
        elif level == "tense":
            why = "your side carries the flag" if points and points[mine] == "2" else "the score is close"
        else:
            why = "nothing special is going on"
        return f"Music: {heard}", f"{level}: {why}", f"{before(matches, at, '')}:  Alliance {points[1]},  Horde {points[2]}" if points else "", level

    work = Path(tempfile.mkdtemp(prefix="match-music-"))
    clips, gif = [], []
    for number, part in enumerate(parts):
        times = [p.stat().st_mtime for p in part]
        start, count = times[0], int((times[-1] - times[0]) * FPS)
        folder = work / str(number)
        folder.mkdir()
        for i in range(count):
            at = start + i / FPS
            shot = part[max(0, sum(t <= at + 0.02 for t in times) - 1)]
            image = Image.open(shot).convert("RGB")
            image = image.resize((width, round(width * image.height / image.width) // 2 * 2), Image.LANCZOS)
            bar = width // 14 * 2 // 2
            sheet = Image.new("RGB", (width, (image.height + bar) // 2 * 2), (18, 18, 20))
            sheet.paste(image, (0, 0))
            head, why, score, level = caption(at - clock)
            pen = ImageDraw.Draw(sheet)
            pen.rectangle((0, image.height, width // 100, sheet.height), fill=COLOURS[level])
            pen.text((width // 50, image.height + bar * 0.10), head, font=bold, fill=(240, 240, 240))
            pen.text((width // 50, image.height + bar * 0.60), why, font=plain, fill=COLOURS[level])
            pen.text((width - width // 50, image.height + bar * 0.34), score, font=plain, fill=(200, 200, 200), anchor="ra")
            sheet.save(folder / f"{i:04}.png")
            gif.append(sheet)
        clip = work / f"{number}.mp4"
        sound, args = run / "sound.flac", []
        if sound.exists():
            offset = start - float((run / "sound.flac.start").read_text())
            args = ["-ss", f"{offset:.3f}", "-t", f"{count / FPS:.3f}", "-i", str(sound)]
        fade = f"loudnorm=I=-16,afade=t=in:d=0.4,afade=t=out:st={count / FPS - 0.8:.2f}:d=0.8"
        subprocess.run(["ffmpeg", "-hide_banner", "-loglevel", "error", "-y", "-framerate", str(FPS), "-i", str(folder / "%04d.png"), *args,
                        "-c:v", "libx264", "-crf", "21", "-pix_fmt", "yuv420p", "-r", "24", *(["-af", fade, "-c:a", "aac", "-b:a", "160k", "-ar", "48000"] if args else []),
                        str(clip)], check=True)
        clips.append(clip)
        print(f"part {number + 1}: {count / FPS:.1f} s, {len(part)} pictures, {'with' if args else 'without'} sound")
    (work / "list.txt").write_text("".join(f"file '{c.as_posix()}'\n" for c in clips))
    out.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run(["ffmpeg", "-hide_banner", "-loglevel", "error", "-y", "-f", "concat", "-safe", "0", "-i", str(work / "list.txt"), "-c", "copy", str(out.with_suffix(".mp4"))], check=True)
    subprocess.run(["ffmpeg", "-hide_banner", "-loglevel", "error", "-y", "-i", str(out.with_suffix(".mp4")), "-vf",
                    "fps=6,scale=720:-2:flags=lanczos,split[a][b];[a]palettegen=max_colors=160:stats_mode=diff[p];[b][p]paletteuse=dither=none:diff_mode=rectangle",
                    str(out.with_suffix(".gif"))], check=True)
    for ending in (".mp4", ".gif"):
        print(out.with_suffix(ending), out.with_suffix(ending).stat().st_size // 1024, "KB")


main()
