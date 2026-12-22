"""Import local WoW Forever sky models referenced by Mados into patch-K.MPQ."""

import argparse
from collections import Counter
from contextlib import ExitStack
from pathlib import Path, PurePosixPath
import struct
import sys
from tempfile import TemporaryDirectory


PREFIX = PurePosixPath("environments/foreverskyboxes")
LEGACY_VERSION = 264
BATCH = struct.Struct("<BbHHHh7H")
SKIN_SECTION = struct.Struct("<10H7f")


def catalogue(path):
    models = Counter()
    for line in path.read_text(encoding="utf-8-sig").splitlines():
        if not line.startswith("S "):
            continue
        name = PurePosixPath(line.split(maxsplit=3)[3].strip('"').replace("\\", "/").lower())
        if name.is_absolute() or ".." in name.parts or name.suffix not in {".m2", ".mdl", ".mdx"}:
            raise ValueError(f"Unsupported skybox path in {path}: {name}")
        models[name.with_suffix(".m2")] += 1
    if not models:
        raise ValueError(f"No skybox records in {path}")
    return models


def file_ids(data, tag):
    return tuple(value for value, in struct.iter_unpack("<I", data.get(tag, b"")))


def add_block(data, block):
    data.extend(bytes(-len(data) % 4))
    offset = len(data)
    data.extend(block)
    return offset


def add_array(data, header, values, item_type):
    offset = add_block(data, struct.pack(f"<{len(values)}{item_type}", *values)) if values else 0
    struct.pack_into("<2I", data, header, len(values), offset)


def read_file_id(root, ids, file_id, extension, archives=()):
    try:
        return ids.resolve((root,), file_id, extension).read_bytes()
    except FileNotFoundError:
        name = ids.names.get(file_id)
        if name:
            for archive in archives:
                data = archive.extract(name.replace("/", "\\"))
                if data:
                    return data
        raise


def legacy_texture(data):
    if data[:4] != b"BLP2" or len(data) < 148:
        raise ValueError("Expected a BLP2 texture")
    encoding, alpha, pixel_format = data[8:11]
    if encoding == 2 and pixel_format in (0, 1, 7):
        return data  # Existing DXT1, DXT3 and DXT5 encodings.
    if encoding == 3 and pixel_format in (2, 8) and alpha in (8, 0x88):
        # Raw BGRA pixels are identical. Mados expects ARGB8888 to use format 2.
        return data[:9] + bytes((8, 2)) + data[11:]
    if encoding == 1:
        return data  # Palette BLP2 from the legacy client.
    raise ValueError(f"Unsupported BLP encoding {encoding}, alpha {alpha}, format {pixel_format}")


def legacy_combiner(shader, texture_count):
    if not shader & 0x8000:
        return ((shader >> 4) & 7, shader & 7)[:texture_count]
    # WotLK has two texture stages. Preserve the base/additive pair where it
    # exists and use the first color stage for unsupported depth/crossfades.
    if shader == 0x8005:  # Opaque + alpha-weighted additive texture
        return (0, 3)
    if shader in (0x8012, 0x8016):  # Dual and masked dual crossfade
        return (1,)
    raise ValueError(f"Unsupported modern skybox shader {shader:#06x}")


def combo_index(table, values):
    if values not in table:
        table[values] = sum(map(len, table))
    return table[values]


def convert_skin(data, model, combiners, coordinates, approximated):
    if data[:4] != b"SKIN" or len(data) < 56:
        raise ValueError("Expected a modern SKIN profile")
    skin = bytearray(data)
    lookup, vertex_offset = array_range(data, 4, 2)
    triangles, _ = array_range(data, 12, 2)
    properties, _ = array_range(data, 20, 4)
    section_count, section_offset = array_range(data, 28, SKIN_SECTION.size)
    batch_count, batch_offset = array_range(data, 36, BATCH.size)
    vertex_base = struct.unpack_from("<I", data, 44)[0]
    if properties != lookup or triangles % 3:
        raise ValueError("Invalid geometry arrays")
    for index in range(lookup):
        at = vertex_offset + 2 * index
        vertex = struct.unpack_from("<H", data, at)[0] + vertex_base
        if vertex >= model["vertices"] or vertex > 0xFFFF:
            raise ValueError("SKIN vertex is outside the legacy model range")
        struct.pack_into("<H", skin, at, vertex)

    max_bones = 1
    for index in range(section_count):
        section = SKIN_SECTION.unpack_from(skin, section_offset + index * SKIN_SECTION.size)
        _, level, v_start, v_count, i_start, i_count, bones, bone_start = section[:8]
        if level or v_start + v_count > lookup or i_start + i_count > triangles or i_count % 3:
            raise ValueError("Invalid skybox skin section bounds")
        if not bones or bone_start + bones > model["bone_combos"]:
            raise ValueError("Invalid skybox skin bone palette")
        max_bones = max(max_bones, bones)
    struct.pack_into("<I", skin, 44, max_bones)

    for index in range(batch_count):
        at = batch_offset + index * BATCH.size
        flags, priority, shader, section, geoset, color, material, layer, count, *combos = BATCH.unpack_from(skin, at)
        if section >= section_count or material >= model["materials"] or layer > index:
            raise ValueError("Invalid skybox batch reference")
        ops = legacy_combiner(shader, count)
        if not 1 <= len(ops) <= min(count, 2):
            raise ValueError(f"Invalid texture count {count} for shader {shader:#06x}")
        if shader & 0x8000:
            approximated[shader] += 1
        texture, _, weight, transform = combos
        for combo, size, key in ((texture, len(ops), "texture_combos"), (weight, 1, "weights"),
                                 (transform, len(ops), "transforms")):
            if combo + size > model[key]:
                raise ValueError(f"Invalid skybox batch {key} index {combo}")
        if len(ops) == 1:
            uv = (0xFFFF if shader & 0x80 else int(bool(shader & 0x4000)),)
        else:
            uv = (0xFFFF if shader & 0x80 else 0, 0xFFFF if shader & 8 else 1)
        BATCH.pack_into(skin, at, flags, priority, combo_index(combiners, ops), section, geoset, color, material,
                        layer, len(ops), texture, combo_index(coordinates, uv), weight, transform)
    return bytes(skin)


def convert_model(source, root, ids, archives, textures, approximated):
    fields = chunks(source.read_bytes())
    if b"MD21" not in fields or b"SKID" in fields or b"AFID" in fields:
        raise ValueError("Expected a self-contained modern model")
    model = bytearray(fields[b"MD21"])
    if model[:4] != b"MD20" or struct.unpack_from("<I", model, 4)[0] not in (272, 274):
        raise ValueError("Unexpected MD20 payload version")
    struct.pack_into("<I", model, 4, LEGACY_VERSION)

    for header in (264, 288, 296):
        if struct.unpack_from("<I", model, header)[0]:
            raise ValueError("Skybox uses an unsupported light, ribbon or particle array")
    # DayNight renders these models around the world camera. Embedded camera
    # tracks are unused and have a different layout in the legacy client.
    struct.pack_into("<4I", model, 272, 0, 0, 0, 0)
    sequences, sequence_offset = array_range(model, 28, 64)
    for offset in range(sequence_offset, sequence_offset + sequences * 64, 64):
        if not struct.unpack_from("<I", model, offset + 12)[0] & 0x20:
            raise ValueError("Skybox uses an external animation sequence")
        blend_in, blend_out = struct.unpack_from("<2H", model, offset + 28)
        struct.pack_into("<I", model, offset + 28, max(blend_in, blend_out))

    texture_count, texture_offset = array_range(model, 80, 16)
    source_textures = file_ids(fields, b"TXID")
    if len(source_textures) != texture_count:
        raise ValueError("Skybox texture table does not match TXID")
    for index, file_id in enumerate(source_textures):
        at = texture_offset + 16 * index
        tex_type, tex_flags, _, _ = struct.unpack_from("<4I", model, at)
        if tex_type or not file_id:
            raise ValueError("Skybox uses a replaceable or unnamed texture")
        path = PREFIX / "textures" / f"{file_id}.blp"
        if path not in textures:
            textures[path] = legacy_texture(read_file_id(root, ids, file_id, ".blp", archives))
        name = str(path).replace("/", "\\").encode("ascii") + b"\0"
        offset = add_block(model, name)
        struct.pack_into("<4I", model, at, 0, tex_flags & 3, len(name), offset)

    layout = {name: array_range(model, offset, stride)[0] for name, offset, stride in (
        ("vertices", 60, 48), ("materials", 112, 4), ("bone_combos", 120, 2),
        ("texture_combos", 128, 2), ("weights", 144, 2), ("transforms", 152, 2),
    )}
    view_count = struct.unpack_from("<I", model, 68)[0]
    skin_ids = file_ids(fields, b"SFID")[:view_count]
    if not 1 <= view_count <= 4 or len(skin_ids) != view_count or not all(skin_ids):
        raise ValueError("Skybox has an invalid SFID profile list")
    combiners = {}
    coordinates = {}
    skins = [convert_skin(read_file_id(root, ids, file_id, ".skin"), layout, combiners, coordinates, approximated)
             for file_id in skin_ids]
    add_array(model, 136, [coord for uv in coordinates for coord in uv], "H")

    # The modern header omits the legacy combiner descriptor. Move any model
    # name, global sequences or clips that start in those eight bytes.
    if combiners:
        for offset, stride in ((8, 1), (20, 4), (28, 64)):
            count, at = array_range(model, offset, stride)
            if count and at < 0x138:
                block = model[at:at + count * stride]
                struct.pack_into("<I", model, offset + 4, add_block(model, block))
        for offset in (36, 44, 52, 60, 72, 80, 88, 96, 104, 112, 120, 128, 136, 144, 152,
                       216, 224, 232, 240, 248, 256, 264, 272, 280, 288, 296):
            count, at = struct.unpack_from("<2I", model, offset)
            if count and at < 0x138:
                raise ValueError("Legacy combiner header overlaps a model array")
        add_array(model, 0x130, [op for ops in combiners for op in ops], "H")
    struct.pack_into("<I", model, 16, 8 if combiners else 0)
    return bytes(model), skins


def archive_files(files, output):
    if output.exists():
        raise FileExistsError(output)
    with TemporaryDirectory(prefix="forever-skyboxes-", dir=output.parent) as temporary:
        stage = Path(temporary)
        archive = stage / "skyboxes.MPQ"
        payload = stage / "payload"
        storm = Storm()
        storm.detect_path_width()
        handle = storm.create(str(archive), 2 * len(files))
        try:
            for name, data in sorted(files.items()):
                payload.write_bytes(data)
                storm.add(handle, str(payload), str(name).replace("/", "\\"))
        finally:
            storm.close(handle)
        check = MPQ(archive)
        try:
            for name, expected in files.items():
                if check.extract(str(name).replace("/", "\\")) != expected:
                    raise ValueError(f"Archive verification failed for {name}")
        finally:
            check.f.close()
        archive.rename(output)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--wow-tools", type=Path, required=True)
    parser.add_argument("--forever-root", type=Path, required=True)
    parser.add_argument("--listfile", type=Path, required=True)
    parser.add_argument("--world-light", type=Path, required=True)
    parser.add_argument("--fallback-archive", action="append", type=Path, default=[],
                        help="Optional legacy MPQs for missing textures, highest priority first")
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()

    # Use the established M2, FileDataID and MPQ readers from the WoW tools tree.
    sys.path[:0] = [str(args.wow_tools / directory) for directory in ("hdplayers", "mpqpy")]
    sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/arenas"))
    global FileIds, Model, MPQ, Storm, array_range, chunks, read_skin
    from convert import FileIds, Model, array_range, chunks, read_skin
    from mpqread import MPQ
    from mpqwrite import Storm

    models = catalogue(args.world_light)
    ids = FileIds(args.listfile)
    files = {}
    textures = {}
    missing = []
    approximated = Counter()
    model_count = row_count = 0
    with ExitStack() as stack:
        archives = [MPQ(path) for path in args.fallback_archive]
        for archive in archives:
            stack.callback(archive.f.close)
        for path, rows in sorted(models.items()):
            source = args.forever_root / path
            if not source.is_file():
                missing.append((path, rows))
                continue
            try:
                data, skins = convert_model(source, args.forever_root, ids, archives, textures, approximated)
                parsed = Model.read(data)
                for skin in skins:
                    read_skin(skin, parsed, check_palette=True)
            except (ValueError, FileNotFoundError, struct.error) as error:
                raise ValueError(f"{path}: {error}") from error
            path = PREFIX / path
            files[path] = data
            for index, skin in enumerate(skins):
                files[path.with_name(f"{path.stem}{index:02d}.skin")] = skin
            model_count += 1
            row_count += rows
    if not model_count:
        raise ValueError("No Forever skybox models matched the Mados catalogue")
    archive_files(files | textures, args.output.resolve())
    for path, rows in missing:
        print(f"Existing client fallback: {path} ({rows} row{'s' if rows != 1 else ''})")
    print(f"Verified {model_count} distinct models for {row_count} skybox rows, "
          f"{len(files) - model_count} skins and {len(textures)} textures")
    print(f"Modern material batches using legacy shader approximations: {sum(approximated.values())}")


if __name__ == "__main__":
    main()
