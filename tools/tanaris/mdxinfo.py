"""Read the parts of a Warcraft III classic MDX (v800) that the glTF export drops.

sequences (with Rarity), nodes in object-id order (name, kind, parent, flags, pivot),
event-object key frames (KEVT) and cameras. Positions stay in WC3 model units.
"""

from dataclasses import dataclass, field
import struct

NODE_KINDS = {
    b"BONE": "Bone", b"HELP": "Helper", b"ATCH": "Attachment", b"LITE": "Light",
    b"PREM": "ParticleEmitter", b"PRE2": "ParticleEmitter2", b"RIBB": "RibbonEmitter",
    b"EVTS": "Event", b"CLID": "CollisionShape", b"CORN": "PopcornEmitter",
}
# Per-key payload floats for the tracks we may have to skip.
TRACK_WIDTH = {
    b"KGTR": 3, b"KGRT": 4, b"KGSC": 3, b"KATV": 1, b"KCTR": 3, b"KTTR": 3, b"KCRL": 1,
}


@dataclass
class Sequence:
    name: str
    start: int
    end: int
    move_speed: float
    flags: int
    rarity: float
    radius: float
    minimum: tuple
    maximum: tuple


@dataclass
class Node:
    name: str
    kind: str
    object_id: int
    parent: int
    flags: int
    pivot: tuple = (0.0, 0.0, 0.0)
    event_frames: list = field(default_factory=list)
    event_global_seq: int = -1


@dataclass
class Camera:
    name: str
    position: tuple
    fov: float
    far: float
    near: float
    target: tuple


def _chunks(data):
    if data[:4] != b"MDLX":
        raise ValueError("not an MDX file")
    pos, out = 4, {}
    while pos + 8 <= len(data):
        tag = data[pos:pos + 4]
        size = struct.unpack_from("<I", data, pos + 4)[0]
        out[tag] = data[pos + 8:pos + 8 + size]
        pos += 8 + size
    return out


def _cstr(raw):
    return raw.split(b"\0", 1)[0].decode("latin-1")


def _skip_tracks(blob, pos, end):
    """Skip K??? tracks until end; returns the KEVT frames if one shows up."""
    frames, gseq = [], -1
    while pos + 4 <= end:
        tag = blob[pos:pos + 4]
        if tag == b"KEVT":
            count, gseq = struct.unpack_from("<Ii", blob, pos + 4)
            frames = list(struct.unpack_from("<%dI" % count, blob, pos + 12))
            pos += 12 + 4 * count
            continue
        width = TRACK_WIDTH.get(tag)
        if width is None:
            break
        count, interp, _ = struct.unpack_from("<IIi", blob, pos + 4)
        per_key = 4 + 4 * width * (3 if interp > 1 else 1)
        pos += 16 + count * per_key
    return pos, frames, gseq


def _node(blob, pos):
    size = struct.unpack_from("<I", blob, pos)[0]
    name = _cstr(blob[pos + 4:pos + 84])
    object_id, parent, flags = struct.unpack_from("<IiI", blob, pos + 84)
    return pos + size, name, object_id, parent, flags


def read(path_or_bytes):
    data = path_or_bytes if isinstance(path_or_bytes, (bytes, bytearray)) else open(path_or_bytes, "rb").read()
    chunks = _chunks(bytes(data))
    # Classic models: 800 for hand-made ones, 1800 for the SD files of the Reforged archive.
    # The node, sequence and camera records read here have the same layout in both.
    if struct.unpack("<I", chunks[b"VERS"])[0] not in (800, 1800):
        raise ValueError("expected a classic MDX (version 800 or 1800)")
    sequences = []
    raw = chunks.get(b"SEQS", b"")
    for off in range(0, len(raw), 132):
        name = _cstr(raw[off:off + 80])
        start, end, speed, flags, rarity, _sync, radius = struct.unpack_from("<IIfIfIf", raw, off + 80)
        mn = struct.unpack_from("<3f", raw, off + 108)
        mx = struct.unpack_from("<3f", raw, off + 120)
        sequences.append(Sequence(name, start, end, speed, flags, rarity, radius, mn, mx))

    nodes = {}
    for tag in chunks:  # file order, like the glTF exporter's node list
        kind = NODE_KINDS.get(tag)
        blob = chunks[tag]
        if kind is None or not blob:
            continue
        pos = 0
        while pos < len(blob):
            if tag in (b"ATCH", b"LITE", b"PREM", b"PRE2", b"RIBB", b"CORN"):
                outer = struct.unpack_from("<I", blob, pos)[0]
                _, name, oid, parent, flags = _node(blob, pos + 4)
                nodes[oid] = Node(name, kind, oid, parent, flags)
                pos += outer
            elif tag == b"BONE":
                npos, name, oid, parent, flags = _node(blob, pos)
                nodes[oid] = Node(name, kind, oid, parent, flags)
                pos = npos + 8
            elif tag == b"HELP":
                pos, name, oid, parent, flags = _node(blob, pos)
                nodes[oid] = Node(name, kind, oid, parent, flags)
            elif tag == b"EVTS":
                npos, name, oid, parent, flags = _node(blob, pos)
                pos, frames, gseq = _skip_tracks(blob, npos, len(blob))
                nodes[oid] = Node(name, kind, oid, parent, flags, event_frames=frames, event_global_seq=gseq)
            elif tag == b"CLID":
                npos, name, oid, parent, flags = _node(blob, pos)
                nodes[oid] = Node(name, kind, oid, parent, flags)
                shape = struct.unpack_from("<I", blob, npos)[0]
                # box/plane: two vertices; sphere: one vertex + radius; cylinder: two + radius
                pos = npos + 4 + {0: 24, 1: 24, 2: 16, 3: 28}[shape]
    pivots = chunks.get(b"PIVT", b"")
    for oid, node in nodes.items():
        if 12 * oid + 12 <= len(pivots):
            node.pivot = struct.unpack_from("<3f", pivots, 12 * oid)

    cameras = []
    raw = chunks.get(b"CAMS", b"")
    pos = 0
    while pos < len(raw):
        size = struct.unpack_from("<I", raw, pos)[0]
        name = _cstr(raw[pos + 4:pos + 84])
        cpos = struct.unpack_from("<3f", raw, pos + 84)
        fov, far, near = struct.unpack_from("<3f", raw, pos + 96)
        target = struct.unpack_from("<3f", raw, pos + 108)
        cameras.append(Camera(name, cpos, fov, far, near, target))
        pos += size
    return sequences, list(nodes.values()), cameras
