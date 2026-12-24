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
  <lua>                    CenturionButtonVisualsArt = { name = { file, columns, rows, frames,
                           cell width, cell height, texture width, texture height } }

usage: build_button_visuals_art.py <out dir> <lua file> [--qa <dir>]

--qa also writes the same files into <dir>, plus Overlays/TestOverlay.tga: a plain gold arc the
self-test harness uses as a spell alert picture (the client ships no spell alert rows of its own).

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
        os.makedirs(os.path.join(qa, 'Overlays'), exist_ok=True)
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

    write_tga(red_line(), os.path.join(out, 'LoCRedLine.tga'))
    write_tga(shadow(), os.path.join(out, 'LoCShadow.tga'))
    write_tga(edge(), os.path.join(out, 'LoCEdge.tga'))
    write_wav(os.path.join(out, 'SpellAlert.wav'), spell_alert_sound())
    write_wav(os.path.join(out, 'LossOfControl.wav'), loss_of_control_sound())
    print('wrote', out, 'and', lua)


if __name__ == '__main__':
    main()
