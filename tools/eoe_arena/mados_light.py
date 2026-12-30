"""Add the Eye's map-wide light to a staged Mados ar_world_light.txt."""
import argparse
from pathlib import Path

import layout as L


def arena_light(data: bytes) -> bytes:
    rows = [line.split() for line in data.decode("latin-1").splitlines()
            if line.startswith(("R Light ", "P ", "S "))]
    lights = [r for r in rows if r[:2] == ["R", "Light"]]
    source, = [r for r in lights if r[2] == str(L.LIGHT_SOURCE)]
    if len(source) != 17 or source[3] != str(L.SOURCE_MAP_ID) or source[4:7] != ["h00000000"] * 3:
        raise ValueError("Expected the raid's map-wide light")

    # Both packages must resolve the raid's clear-weather slot to the starry sky.
    params, = [r for r in rows if r[:2] == ["P", source[9]]]
    sky, = [r for r in rows if r[:2] == ["S", params[3]]]
    if not sky[3].lower().endswith(r"\nexusraid_starrysky.mdx"):
        raise ValueError(f"Unexpected Eye skybox {sky[3]}")

    arena = ["R", "Light", str(L.LIGHT_ID), str(L.MAP_ID), *source[4:]]
    existing = [r for r in lights if r[2] == arena[2] or
                (r[3] == arena[3] and r[4:7] == arena[4:7])]
    if existing == [arena]:
        return data
    if existing:
        raise ValueError(f"Conflicting arena lighting {existing}")

    newline = b"\r\n" if b"\r\n" in data else b"\n"
    separator = b"" if data.endswith(b"\n") else newline
    return data + separator + " ".join(arena).encode("ascii") + newline


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    args.output.write_bytes(arena_light(args.source.read_bytes()))
