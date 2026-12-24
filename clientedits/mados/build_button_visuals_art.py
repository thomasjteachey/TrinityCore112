#!/usr/bin/env python3
"""Draw the art and sounds for Mados's spell alerts and loss-of-control alert.

Everything here is drawn or synthesised by this script: no pixels or samples come from another
game's files. It writes

  <out>/ProcStart.tga      30-frame flipbook (5 columns x 6 rows): a gold ring closing on a button
  <out>/ProcLoop.tga       30-frame flipbook: the glow that then circles the button
  <out>/LoCRedLine.tga     the red bar above and below the loss-of-control alert
  <out>/LoCShadow.tga      the dark band behind its text
  <out>/LoCEdge.tga        the leading edge of the red cooldown sweep
  <out>/SpellAlert.wav     the chime of a spell alert
  <out>/LossOfControl.wav  the thud of a loss-of-control alert
  <out>/Overlays/*.tga     the spell alert pictures (OVERLAYS below; build_spell_alert_data.py says
                           which proc shows which)
  <lua>                    CenturionButtonVisualsArt = { name = { file, columns, rows, frames,
                           cell width, cell height, texture width, texture height } }

usage: build_button_visuals_art.py <out dir> <lua file> [--qa <dir>]

--qa also writes the same files into <dir>, plus Overlays/TestOverlay.tga: a plain gold arc the
self-test harness uses as the picture of a made-up spell alert.

<out dir> mirrors the MPQ path: ...\\Interface\\Centurion\\ButtonVisuals. The TGAs go into the Mados
patch-R there.

How the flipbooks are laid out on a button (CenturionButtonVisuals.lua draws them this way):
the loop cell covers 1.4 x the button, so the button's edge is at 1/1.4 of the cell; the start
cell covers 150/45 x the button, so the edge is at 0.3 of the cell.
"""
import math
import os
import struct
import sys
import wave

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from build_combined_bags_art import write_tga  # noqa: E402

COLUMNS, ROWS, FRAMES = 5, 6, 30
GOLD = np.array([1.0, 0.80, 0.30])
HOT = np.array([1.0, 0.97, 0.82])


def grid(size):
    """x and y in -1..1 across a square cell, y up."""
    axis = (np.arange(size) + 0.5) / size * 2 - 1
    return np.meshgrid(axis, -axis)


def round_box(x, y, half, radius):
    """Signed distance to a rounded square: negative inside."""
    qx = np.abs(x) - (half - radius)
    qy = np.abs(y) - (half - radius)
    outside = np.hypot(np.maximum(qx, 0), np.maximum(qy, 0))
    return outside + np.minimum(np.maximum(qx, qy), 0) - radius


def to_image(rgb, alpha):
    """rgb: HxWx3 floats 0..1, alpha: HxW floats 0..1."""
    data = np.dstack([np.clip(rgb, 0, 1), np.clip(alpha, 0, 1)[..., None]])
    return Image.fromarray((data * 255 + 0.5).astype(np.uint8), 'RGBA')


def glow_frame(size, half, radius, core, halo, strength, heat):
    """A glowing rounded-square outline. heat: HxW 0..1, how white the gold burns."""
    x, y = grid(size)
    d = round_box(x, y, half, radius)
    line = np.exp(-(d / core) ** 2)
    soft = np.exp(-np.abs(d) / halo) * np.where(d > 0, 0.45, 0.25)
    # nothing reaches the cell's own edge, or the cell would show as a faint square
    margin = np.clip((1 - np.maximum(np.abs(x), np.abs(y))) / 0.12, 0, 1)
    alpha = np.clip((line + soft) * strength, 0, 1) * margin * margin * (3 - 2 * margin)
    heat = np.clip(heat * line, 0, 1)[..., None]
    rgb = GOLD * (1 - heat) + HOT * heat
    return rgb, alpha


def proc_loop(frame, size):
    """Two bright points run round the button's outline; the outline itself breathes."""
    x, y = grid(size)
    phase = math.pi * frame / FRAMES       # two points half a turn apart: one loop is half a turn
    angle = np.arctan2(y, x)
    spark = np.zeros_like(x)
    for offset in (0.0, math.pi):
        diff = np.angle(np.exp(1j * (angle - phase - offset)))
        spark += np.exp(-(diff / 0.55) ** 2)
    breathe = 0.5 + 0.5 * math.cos(2 * math.pi * frame / FRAMES)
    rgb, alpha = glow_frame(size, 1 / 1.4, 0.12, 0.055, 0.16, 0.62 + 0.18 * breathe + 0.55 * spark, 0.25 + 0.75 * spark)
    return to_image(rgb, alpha)


def proc_start(frame, size):
    """A wide faint ring closes on the button and ends as the loop's first frame looks."""
    t = frame / (FRAMES - 1)
    ease = 1 - (1 - t) ** 3
    half = 0.94 + (0.30 - 0.94) * ease
    core = 0.085 + (0.024 - 0.085) * ease           # the loop's line, at this cell's scale
    halo = 0.20 + (0.07 - 0.20) * ease
    fade_in = min(1.0, t / 0.12)
    x, y = grid(size)
    rgb, alpha = glow_frame(size, half, 0.12 * half / 0.714, core, halo, fade_in * (0.75 + 0.5 * math.sin(math.pi * t)), np.full_like(x, 0.35 + 0.65 * math.sin(math.pi * t)))
    # a flash over the button's face as the ring lands
    if t > 0.55:
        inside = np.clip(-round_box(x, y, 0.30, 0.05) / 0.04, 0, 1)
        flash = 0.42 * math.sin(math.pi * (t - 0.55) / 0.45) * inside
        rgb = rgb * (1 - flash[..., None]) + HOT * flash[..., None]
        alpha = np.maximum(alpha, flash)
    return to_image(rgb, alpha)


def flipbook(draw, cell, sheet_size):
    sheet = Image.new('RGBA', (sheet_size, sheet_size), (0, 0, 0, 0))
    for frame in range(FRAMES):
        sheet.paste(draw(frame, cell), ((frame % COLUMNS) * cell, (frame // COLUMNS) * cell))
    return sheet


def red_line(width=128, height=32):
    """A bright line along the bottom with a red glow rising from it, fading at both ends."""
    x = (np.arange(width) + 0.5) / width
    y = (np.arange(height) + 0.5) / height            # 0 at the top
    ends = np.clip(np.minimum(x, 1 - x) / 0.14, 0, 1)
    ends = ends * ends * (3 - 2 * ends)
    rise = y[:, None] ** 2.4
    alpha = rise * 0.85 * ends[None, :]
    line = np.clip((y[:, None] - (1 - 2.2 / height)) * height / 1.2, 0, 1)
    alpha = np.maximum(alpha, line * ends[None, :])
    red = np.array([1.0, 0.16, 0.10])
    bright = np.array([1.0, 0.86, 0.78])
    rgb = red + (bright - red) * line[..., None]
    return to_image(np.broadcast_to(rgb, (height, width, 3)), alpha)


def shadow(width=256, height=64):
    """Black, solid in the middle and gone at the left and right ends."""
    x = np.abs((np.arange(width) + 0.5) / width * 2 - 1)
    y = np.abs((np.arange(height) + 0.5) / height * 2 - 1)
    alpha = (1 - x[None, :] ** 2.2) * (1 - 0.12 * y[:, None] ** 6) * 0.98
    return to_image(np.zeros((height, width, 3)), alpha)


def edge(size=64):
    """The engine turns this about its centre: a line from the centre to the top."""
    x = np.arange(size) + 0.5
    y = np.arange(size) + 0.5
    across = np.clip(1.6 - np.abs(x - size / 2), 0, 1)
    along = np.clip((size / 2 - y) / (size / 2), 0, 1) ** 0.6
    alpha = across[None, :] * along[:, None]
    rgb = np.broadcast_to(np.array([1.0, 0.46, 0.36]), (size, size, 3))
    return to_image(rgb, alpha)


def test_overlay(width=256, height=512):
    """A gold arc bowed to the left: the picture of the harness's test spell alert."""
    y, x = np.mgrid[0:height, 0:width].astype(np.float64)
    u = (x + 0.5) / width
    v = (y + 0.5) / height * 2 - 1
    centre = 0.25 + 0.55 * v * v            # the arc's spine, further right at both ends
    dist = np.abs(u - centre)
    core = np.exp(-(dist / 0.035) ** 2)
    halo = np.exp(-(dist / 0.14) ** 2)
    fade = np.clip(1 - np.abs(v) ** 3, 0, 1)
    alpha = np.clip((0.9 * core + 0.45 * halo) * fade, 0, 1)
    rgb = GOLD[None, None, :] * (0.7 + 0.3 * halo[..., None]) + 0.35 * core[..., None]
    return to_image(np.clip(rgb, 0, 1), alpha)


# ---- the spell alert pictures ----
# "Side" pictures are 256x512 and stand left of the character (the client mirrors them on the
# right), so their inner side is the right edge. "Top" pictures are 512x256 and stand above. The
# pale ones (Clearcasting, SurgeOfLight) take their colour from the row.

def canvas(width, height):
    """x 0..1 left to right, y -1..1 top to bottom (side) for a width x height picture."""
    y, x = np.mgrid[0:height, 0:width].astype(np.float64)
    return (x + 0.5) / width, (y + 0.5) / height * 2 - 1


def smooth(low, high, value):
    t = np.clip((value - low) / (high - low), 0, 1)
    return t * t * (3 - 2 * t)


def paint(glow, core, tint, hot, edge):
    """glow: soft light in tint; core: the bright middle in hot; edge: fades to nothing at the border."""
    glow, core = np.clip(glow, 0, 1), np.clip(core, 0, 1)
    rgb = np.array(tint) * (1 - core[..., None]) + np.array(hot) * core[..., None]
    return to_image(rgb, np.maximum(glow, core) * edge)


def border(u, v, reach=0.10):
    """1 inside, 0 at the picture's border, so no edge of the square ever shows."""
    return smooth(0, reach, np.minimum(np.minimum(u, 1 - u), (1 - np.abs(v)) / 2))


def stroke(u, v, points, width, aspect):
    """Distance field of a tapering polyline: 1 on the line, 0 beyond its width."""
    best = np.zeros_like(u)
    px, py = u * aspect, (v + 1) / 2
    count = len(points) - 1
    for i in range(count):
        ax, ay = points[i][0] * aspect, points[i][1]
        bx, by = points[i + 1][0] * aspect, points[i + 1][1]
        dx, dy = bx - ax, by - ay
        t = np.clip(((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy + 1e-9), 0, 1)
        dist = np.hypot(px - ax - t * dx, py - ay - t * dy)
        along = (i + t) / count
        w = width * np.sin(math.pi * np.clip(along, 0.02, 0.98)) ** 0.7
        best = np.maximum(best, np.exp(-(dist / np.maximum(w, 1e-4)) ** 2))
    return best


def clearcasting():
    """A thin crescent with a second one inside it and motes rising between them."""
    u, v = canvas(256, 512)
    outer = np.abs(u - (0.24 + 0.52 * v * v))
    inner = np.abs(u - (0.46 + 0.40 * v * v))
    ends = np.clip(1 - np.abs(v) ** 2.4, 0, 1)
    core = 0.95 * np.exp(-(outer / 0.020) ** 2) * ends + 0.55 * np.exp(-(inner / 0.010) ** 2) * ends ** 2
    glow = (0.55 * np.exp(-(outer / 0.10) ** 2) + 0.22 * np.exp(-(inner / 0.09) ** 2)) * ends
    rng = np.random.default_rng(11)
    for _ in range(26):
        my = rng.uniform(-0.75, 0.75)
        mx = 0.35 + 0.46 * my * my + rng.normal(0, 0.07)
        size = rng.uniform(0.010, 0.024)
        d = np.hypot(u - mx, (v - my))
        core = np.maximum(core, 0.9 * np.exp(-(d / size) ** 2))
        glow = np.maximum(glow, 0.5 * np.exp(-(d / (size * 2.6)) ** 2))
    return paint(glow, core, (0.80, 0.80, 0.80), (1, 1, 1), border(u, v))


def surge_of_light():
    """A wing of light: feathers fanning up and out from the character's side."""
    u, v = canvas(256, 512)
    core, glow = np.zeros_like(u), np.zeros_like(u)
    for i in range(9):
        t = i / 8
        root = (0.88 - 0.05 * t, 0.80 - 0.42 * t)
        tip = (0.10 + 0.52 * t ** 1.6, 0.74 - 0.66 * t ** 0.75)
        bend = ((root[0] + tip[0]) / 2 - 0.10 * (1 - t), (root[1] + tip[1]) / 2 + 0.06)
        points = [((1 - s) ** 2 * root[0] + 2 * s * (1 - s) * bend[0] + s * s * tip[0],
                   (1 - s) ** 2 * root[1] + 2 * s * (1 - s) * bend[1] + s * s * tip[1]) for s in np.linspace(0, 1, 9)]
        core = np.maximum(core, 0.9 * stroke(u, v, points, 0.0085, 0.5))
        glow = np.maximum(glow, 0.55 * stroke(u, v, points, 0.030, 0.5))
    return paint(glow, core, (0.86, 0.86, 0.86), (1, 1, 1), border(u, v, 0.06))


def shadow_trance():
    """Violet fire licking up a dark crescent."""
    u, v = canvas(256, 512)
    wave = 0.05 * np.sin(7 * v + 1.0) + 0.025 * np.sin(17 * v + 2.2)
    d = u - (0.34 + 0.44 * v * v + wave)
    ends = np.clip(1 - np.abs(v) ** 2.6, 0, 1)
    body = np.exp(-(d / 0.075) ** 2) * ends
    tongues = np.zeros_like(u)
    for start, lean, height in ((0.72, -0.05, 0.42), (0.42, -0.20, 0.44), (0.10, -0.24, 0.46), (-0.22, -0.20, 0.44), (-0.50, -0.08, 0.36)):
        root = 0.32 + 0.44 * start * start
        points = [(root + lean * s ** 1.3 + 0.035 * math.sin(5 * s), (start + 1) / 2 - height / 2 * s) for s in np.linspace(0, 1, 10)]
        tongues = np.maximum(tongues, stroke(u, v, points, 0.020, 0.5))
    core = np.maximum(0.85 * np.exp(-(d / 0.020) ** 2) * ends, 0.45 * tongues ** 3)
    glow = np.maximum(0.80 * body, 0.85 * tongues)
    return paint(glow, core, (0.46, 0.12, 0.80), (0.93, 0.72, 1.0), border(u, v))


def predators_swiftness():
    """Three claw slashes with green light in them."""
    u, v = canvas(512, 256)
    core, glow = np.zeros_like(u), np.zeros_like(u)
    for i in range(3):
        x = 0.30 + 0.17 * i
        points = [(x + 0.13 * s + 0.03 * math.sin(math.pi * s), 0.90 - 0.78 * s + 0.05 * abs(i - 1)) for s in np.linspace(0, 1, 9)]
        core = np.maximum(core, 0.95 * stroke(u, v, points, 0.022, 2.0))
        glow = np.maximum(glow, 0.65 * stroke(u, v, points, 0.075, 2.0))
    return paint(glow, core, (0.20, 0.78, 0.22), (0.90, 1.0, 0.72), border(u, v, 0.05))


def blurry():
    """Wind drawn out in streaks, with a fork of lightning through it."""
    u, v = canvas(512, 256)
    core, glow = np.zeros_like(u), np.zeros_like(u)
    for y, left, right, width in ((0.30, 0.26, 0.80, 0.016), (0.44, 0.12, 0.70, 0.020), (0.60, 0.22, 0.88, 0.020), (0.74, 0.34, 0.76, 0.014)):
        points = [(left + (right - left) * s, y + 0.07 * math.sin(math.pi * s) * (1 if y < 0.5 else -1)) for s in np.linspace(0, 1, 12)]
        core = np.maximum(core, 0.40 * stroke(u, v, points, width * 0.6, 2.0))
        glow = np.maximum(glow, 0.60 * stroke(u, v, points, width * 2.4, 2.0))
    bolt = [(0.36, 0.08), (0.44, 0.34), (0.40, 0.42), (0.52, 0.56), (0.48, 0.64), (0.62, 0.94)]
    core = np.maximum(core, stroke(u, v, bolt, 0.020, 2.0))
    glow = np.maximum(glow, 0.7 * stroke(u, v, bolt, 0.075, 2.0))
    return paint(glow, core, (0.22, 0.50, 1.0), (0.90, 0.97, 1.0), border(u, v, 0.05))


def kindled_zeal():
    """A row of golden flames on an arch."""
    u, v = canvas(512, 256)
    y = (v + 1) / 2
    core, glow = np.zeros_like(u), np.zeros_like(u)
    arch = lambda x: 0.74 + 0.75 * (x - 0.5) ** 2
    for x, height in ((0.18, 0.26), (0.31, 0.40), (0.42, 0.50), (0.50, 0.62), (0.58, 0.50), (0.69, 0.40), (0.82, 0.26)):
        rise = np.clip((arch(x) - y) / height, 0, 1)
        below = smooth(arch(x) + 0.05, arch(x) - 0.02, y)
        sway = 0.012 * np.sin(6 * rise + 20 * x)
        width = 0.044 * (0.25 + np.sin(math.pi * np.clip(rise * 0.85 + 0.15, 0, 1))) * (1 - rise) ** 0.45
        flame = np.exp(-((u - x - sway) / np.maximum(width, 1e-3)) ** 2) * below * smooth(1.0, 0.85, rise)
        inner = np.exp(-((u - x - sway) / np.maximum(width * 0.42, 1e-3)) ** 2) * below * smooth(0.75, 0.3, rise)
        glow, core = np.maximum(glow, 0.85 * flame), np.maximum(core, 0.95 * inner)
    line = np.exp(-((y - arch(u) - 0.05) / 0.018) ** 2) * smooth(0.06, 0.25, u) * smooth(0.94, 0.75, u)
    return paint(np.maximum(glow, 0.6 * line), np.maximum(core, 0.8 * line), (1.0, 0.52, 0.10), (1.0, 0.96, 0.70), border(u, v, 0.05))


def netherwind_focus():
    """The upper half of a turning violet ring with an arcane star at its height."""
    u, v = canvas(512, 256)
    x, y = (u - 0.5) * 2, 1 - (v + 1) / 2            # x -1..1, y 0 at the bottom
    radius, angle = np.hypot(x, y * 0.98 / 0.86 * 0.86), np.arctan2(y, x)
    fade = smooth(0.03, 0.35, y)
    ring = np.exp(-((radius - 0.74) / 0.016) ** 2) + 0.7 * np.exp(-((radius - 0.60) / 0.010) ** 2)
    ticks = np.exp(-((radius - 0.67) / 0.045) ** 4) * (np.cos(angle * 28) > 0.72)
    halo = 0.55 * np.exp(-((radius - 0.68) / 0.13) ** 2)
    sx, sy = np.abs(x), np.abs(y - 0.70)
    star = np.exp(-(sx / 0.016 + sy / 0.20) ** 1.2) + np.exp(-(sy / 0.016 + sx / 0.20) ** 1.2)
    shine = 0.6 * np.exp(-(np.hypot(sx, sy) / 0.13) ** 2)
    return paint(np.maximum(halo * fade, shine), np.maximum((0.8 * ring + 0.55 * ticks) * fade, star), (0.50, 0.28, 1.0), (0.94, 0.86, 1.0), border(u, v, 0.05))


def warriors_wrath():
    """The red arc of a wide swing, thick in the middle, with sparks thrown off its edge."""
    u, v = canvas(512, 256)
    x, y = (u - 0.5) * 2, (v + 1) / 2
    d = y - (0.30 + 0.62 * x * x)
    ends = np.clip(1 - np.abs(x / 0.86) ** 2.2, 0, 1)
    thick = 0.075 * ends + 1e-3
    blade = np.where(d < 0, np.exp(-(d / 0.016) ** 2), np.exp(-(d / thick) ** 2)) * ends
    core = 0.95 * np.exp(-((d - 0.012) / 0.022) ** 2) * ends ** 1.5
    glow = np.maximum(0.9 * blade, 0.45 * np.exp(-(d / 0.17) ** 2) * ends)
    for at, length in ((-0.52, 0.12), (-0.30, 0.17), (-0.09, 0.20), (0.13, 0.20), (0.34, 0.17), (0.55, 0.12)):
        top = 0.30 + 0.62 * at * at
        points = [((at * (1 + 0.16 * s) + 1) / 2, top - 0.03 - length * s) for s in np.linspace(0, 1, 5)]
        core = np.maximum(core, 0.75 * stroke(u, v, points, 0.011, 2.0))
        glow = np.maximum(glow, 0.6 * stroke(u, v, points, 0.035, 2.0))
    return paint(glow, core, (0.92, 0.10, 0.06), (1.0, 0.86, 0.70), border(u, v, 0.05))


OVERLAYS = {
    'Clearcasting': clearcasting, 'SurgeOfLight': surge_of_light, 'ShadowTrance': shadow_trance,
    'PredatorsSwiftness': predators_swiftness, 'Blurry': blurry, 'KindledZeal': kindled_zeal,
    'NetherwindFocus': netherwind_focus, 'WarriorsWrath': warriors_wrath,
}


def write_wav(path, samples, rate=44100):
    data = np.clip(samples, -1, 1)
    with wave.open(path, 'wb') as out:
        out.setnchannels(1)
        out.setsampwidth(2)
        out.setframerate(rate)
        out.writeframes((data * 32767).astype('<i2').tobytes())


def spell_alert_sound(rate=44100):
    """A soft two-note chime."""
    t = np.arange(int(rate * 0.55)) / rate
    out = np.zeros_like(t)
    for start, pitch, level in ((0.0, 987.8, 0.30), (0.07, 1318.5, 0.26), (0.07, 1975.5, 0.08)):
        local = np.clip(t - start, 0, None)
        envelope = np.where(t >= start, np.minimum(local / 0.006, 1) * np.exp(-local / 0.13), 0)
        out += level * envelope * np.sin(2 * math.pi * pitch * local)
    return out


def loss_of_control_sound(rate=44100):
    """A low thud that drops in pitch, with a short click on top."""
    t = np.arange(int(rate * 0.5)) / rate
    pitch = 55 + 95 * np.exp(-t / 0.05)
    phase = 2 * math.pi * np.cumsum(pitch) / rate
    thud = 0.75 * np.minimum(t / 0.004, 1) * np.exp(-t / 0.12) * np.sin(phase)
    rng = np.random.default_rng(7)
    click = 0.18 * rng.uniform(-1, 1, t.size) * np.exp(-t / 0.008)
    return thud + click


def main():
    out, lua = sys.argv[1:3]
    build(out, lua)
    if len(sys.argv) > 4 and sys.argv[3] == '--qa':
        qa = sys.argv[4]
        build(qa, None)
        write_tga(test_overlay(), os.path.join(qa, 'Overlays', 'TestOverlay.tga'))
        print('wrote', qa)


def build(out, lua):
    os.makedirs(out, exist_ok=True)
    start_cell, loop_cell = 160, 80
    sheets = {
        'ProcStart': (flipbook(proc_start, start_cell, 1024), start_cell),
        'ProcLoop': (flipbook(proc_loop, loop_cell, 512), loop_cell),
    }
    lines = ['-- Generated by tc-lplus clientedits/mados/build_button_visuals_art.py, which draws the art.',
             '-- Flipbooks: { file, columns, rows, frames, cell width, cell height, texture width,',
             '-- texture height }. Do not edit by hand.',
             'CenturionButtonVisualsArt = {']
    for name in sorted(sheets):
        sheet, cell = sheets[name]
        write_tga(sheet, os.path.join(out, name + '.tga'))
        lines.append('\t%s = { "%s.tga", %d, %d, %d, %d, %d, %d, %d },' % (
            name, name, COLUMNS, ROWS, FRAMES, cell, cell, sheet.width, sheet.height))
    lines.append('};')
    if lua:
        open(lua, 'w', encoding='utf-8', newline='\n').write('\n'.join(lines) + '\n')

    os.makedirs(os.path.join(out, 'Overlays'), exist_ok=True)
    for name in sorted(OVERLAYS):
        write_tga(OVERLAYS[name](), os.path.join(out, 'Overlays', name + '.tga'))

    write_tga(red_line(), os.path.join(out, 'LoCRedLine.tga'))
    write_tga(shadow(), os.path.join(out, 'LoCShadow.tga'))
    write_tga(edge(), os.path.join(out, 'LoCEdge.tga'))
    write_wav(os.path.join(out, 'SpellAlert.wav'), spell_alert_sound())
    write_wav(os.path.join(out, 'LossOfControl.wav'), loss_of_control_sound())
    print('wrote', out, 'and', lua)


if __name__ == '__main__':
    main()
