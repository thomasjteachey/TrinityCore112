"""Package local Forever weather textures for Mados's legacy weather renderer."""

import argparse
from contextlib import closing
from pathlib import Path
import struct
import sys
from tempfile import TemporaryDirectory


REPO = Path(__file__).resolve().parents[2]
WOW_TOOLS = REPO.parents[1] / "tools"
sys.path[:0] = [str(WOW_TOOLS / "recolor"), str(WOW_TOOLS / "mpqpy"), str(REPO / "tools" / "arenas")]

from blp import HEADER, PALETTE, Blp
from mpqread import MPQ
from mpqwrite import Storm


RAIN = ("RainDrop01.blp", "RainDropSplash01.blp")
MIST = ("SnowMist01.blp", "WeatherMistGrainy01.blp")
WEATHER_PATH = "Textures\\Weather\\"

# Mod2x produces 2 * source RGB * destination RGB. Convert the original light
# contribution into a lift above the neutral midpoint while keeping its alpha.
MODULATE_RGB = bytes(min(255, 128 + (value + 1) // 2) for value in range(256))


def convert_rain(data):
    source = Blp(data)
    levels = max(source.width, source.height).bit_length() if source.hasMips else 1
    if source.version != 1 or source.alphaDepth != 8 or not 1 <= levels <= 16:
        raise ValueError("Unexpected rain texture format")

    header = bytearray(HEADER + PALETTE)
    header[:4] = b"BLP2"
    # Mados uses pixel format 2 for ARGB8888. The mip bytes are BGRA.
    struct.pack_into("<IBBBBII", header, 4, 1, 3, 8, 2, source.hasMips, source.width, source.height)
    result = bytearray(header)
    for level in range(levels):
        offset, size = source.mipOffsets[level], source.mipSizes[level]
        if offset < HEADER or size <= 0 or offset + size > len(data):
            raise ValueError(f"Invalid rain mip level {level}")
        mip = bytearray(source.image(level).tobytes("raw", "BGRA"))
        for channel in range(3):
            mip[channel::4] = mip[channel::4].translate(MODULATE_RGB)
        struct.pack_into("<I", result, 20 + 4 * level, len(result))
        struct.pack_into("<I", result, 84 + 4 * level, len(mip))
        result.extend(mip)
    return bytes(result)


def build(textures, output):
    files = {name: convert_rain((textures / name.lower()).read_bytes()) for name in RAIN}
    files.update({name: (textures / name.lower()).read_bytes() for name in MIST})

    if output.exists():
        raise FileExistsError(output)
    with TemporaryDirectory(prefix="forever-weather-", dir=output.parent) as temporary:
        stage = Path(temporary)
        archive = stage / "weather.MPQ"
        storm = Storm()
        storm.detect_path_width()
        handle = storm.create(str(archive), 16)
        try:
            for name, data in files.items():
                source = stage / name
                source.write_bytes(data)
                storm.add(handle, str(source), WEATHER_PATH + name)
        finally:
            storm.close(handle)

        mpq = MPQ(archive)
        with closing(mpq.f):
            for name, data in files.items():
                if mpq.extract(WEATHER_PATH + name) != data:
                    raise ValueError(f"Weather archive verification failed for {name}")
        archive.rename(output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--textures", type=Path, required=True, help="Local Forever textures/weather directory")
    parser.add_argument("--output", type=Path, required=True, help="Path for the new patch-J.MPQ")
    args = parser.parse_args()
    build(args.textures.resolve(), args.output.resolve())
