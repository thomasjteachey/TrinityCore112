"""Transcode W3ModelViewer's skinned glTF to local WoW 3.3.5a creature files.

The glTF must retain the writer's coordinate convention: an orientation-only
scene root wrapping native Z-up mesh and joints with translation-only rest
poses. Optional per-primitive extras from the source exporter preserve geoset
alpha and the original blend mode. No client or server archives are modified.

With --mdx-dir, the source MDX (<name>.mdx) and its WC3 portrait model
(<name>_portrait.mdx) supply what the glTF export drops: the portrait camera,
attachment points, sequence rarity and event timing. --reuse-textures takes the
BLPs of an earlier conversion (<dir>/<name>/<name>_NN.blp) instead of
re-encoding the glTF images, so hand-picked skins survive a re-export.
"""

import argparse
import bisect
from collections import defaultdict
from dataclasses import dataclass, field
import json
import math
from pathlib import Path
import re
import shutil
import struct
import sys
from tempfile import TemporaryDirectory

import numpy as np

from wmo2m2 import Blocks
import mdxinfo


COMPONENTS = {5121: "B", 5123: "H", 5125: "I", 5126: "f"}
WIDTHS = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}
BLEND_MODES = {"Opaque": 0, "AlphaTest": 1, "AlphaBlend": 2, "Additive": 4}
TRACKS = (("translation", "3f"), ("rotation", "4h"), ("scale", "3f"))
BLP_HEADER_SIZE = 148
BLP_PALETTE_SIZE = 1024
SCALE = 0.025  # yards per WC3 model unit


class Gltf:
    def __init__(self, path):
        self.folder = path.parent
        self.doc = json.loads(path.read_text(encoding="utf-8"))
        if self.doc["asset"].get("generator") != "Wc3ModelViewer":
            raise ValueError("expected a W3ModelViewer glTF export")
        self.buffers = [
            (self.folder / row["uri"]).read_bytes() for row in self.doc["buffers"]
        ]

    def read(self, index):
        accessor = self.doc["accessors"][index]
        view = self.doc["bufferViews"][accessor["bufferView"]]
        layout = struct.Struct(
            "<" + str(WIDTHS[accessor["type"]]) + COMPONENTS[accessor["componentType"]]
        )
        start = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
        count = accessor["count"]
        stride = view.get("byteStride", layout.size)
        data = self.buffers[view["buffer"]]
        if stride == layout.size:
            return list(layout.iter_unpack(data[start:start + count * stride]))
        return [layout.unpack_from(data, start + i * stride) for i in range(count)]


@dataclass
class Sequence:
    name: str
    slots: tuple
    duration: int
    loop: bool
    speed: float
    tracks: dict
    visibility: list
    extent: tuple = None
    source: int = -1          # index into the WC3 sequence table, -1 = synthesized
    category: str = ""
    rarity: float = 0.0
    events: dict = field(default_factory=dict)   # WoW event id -> [ms]


# ---------------------------------------------------------------- sequence mapping
#
# WC3 names one clip per behaviour ("Stand - 2", "Attack Slam", "Walk Fast") and picks among the
# clips of a name by Rarity. WoW looks clips up by AnimationData id; ids without a clip fall back
# along AnimationData.FallbackID (17 -> 16, 9 -> 8 -> 25 -> 0, 51 -> 52 -> 31 -> 0, 6 -> 1 ...).
# Clips that are mode variants (alternate/morph, gold/lumber carrying, swimming, defend stance)
# or decays are kept as custom slots only, never as a variation of a basic id.

# WC3 picks clips by animation tags; First..Fifth are cinematic tags, so "Stand Fifth" (Arthas
# catching Frostmourne from the sky) is never an idle variation. "Stand - 2", "Stand 3",
# "Stand - Var1", "Stand - Itch Head" are untagged stands.
CINEMATIC = {"first", "second", "third", "fourth", "fifth"}
MODE_WORDS = {"alternate", "morph", "gold", "lumber", "swim", "only", "upgrade"}
CATEGORY_IDS = {
    "stand": (0,),
    "ready": (25, 29, 48, 108),       # 26-28 fall back to 25
    "walk": (4,),
    "run": (5,),
    "attack": (16, 46, 49, 107),      # 17-19, 85, 87, 88, 117 fall back to 16
    "slam": (57, 118),
    "spell": (2, 32, 53, 54),         # 33 -> 32
    "channel": (124, 125, 31),        # 51 -> 52 -> 31 (precast loop while a cast bar runs)
    "hit": (8, 9, 10),
    "defend": (24, 36),
    "victory": (68,),
    "talk": (60,),
    "work": (62,),
    "birth": (127,),
    "sleep": (100,),
    "death": (1,),
}
CORE_CATEGORIES = {"stand", "ready", "walk", "run", "attack", "slam", "spell", "spell2", "channel",
                   "hit", "death", "dead"}
BLEND = {"stand": 300, "ready": 200, "walk": 250, "run": 250, "dead": 0}


def classify(source_name):
    words = re.findall("[a-z]+", source_name.lower())
    if not words:
        return ""
    head, rest = words[0], words[1:]
    if head == "stand" and rest[:1] == ["talk"]:
        return "talk"
    if set(words) & MODE_WORDS:
        return ""
    if head in ("stand", "portrait", "base"):
        if rest and rest[0] in CINEMATIC:
            return ""
        if not rest or rest[0] == "var" or rest in (["itch", "head"], ["stretch"]):
            return "stand"
        if rest == ["talk", "gesture"] or rest[0] == "talk":
            return "talk"
        return {"ready": "ready", "hit": "hit", "victory": "victory", "work": "work",
                "channel": "channel", "defend": "defend"}.get(rest[0], "")
    if head == "walk":
        if not rest or rest[0] == "var":
            return "walk"
        return "run" if rest == ["fast"] else ""
    if head == "attack":
        if not rest:
            return "attack"
        return "slam" if rest == ["slam"] else ""
    if head == "spell":
        if not rest:
            return "spell"
        if rest == ["channel"]:
            return "channel"
        return "spell2" if rest[0] in ("slam", "throw", "attack", "callstorm") else ""
    if head == "death":
        return "death" if not rest else ""
    if head in ("birth", "sleep"):
        return head
    return ""


def plan_slots(clips):
    """Assign WoW animation ids to each clip (clip.slots); returns nothing."""
    by_category = defaultdict(list)
    for clip in clips:
        by_category[clip.category].append(clip)
    if "attack" not in by_category:
        # WC3 attacks with any clip tagged Attack: Medivh (Gandalf) and the Kel'Thuzad ghost
        # have no plain "Attack", only "Spell Attack", and swing with it.
        tagged = [c for c in by_category.get("spell2", [])
                  if "attack" in re.findall("[a-z]+", c.name.lower())]
        if tagged:
            by_category["attack"] = tagged
    if "spell" not in by_category and "spell2" in by_category:
        by_category["spell"] = by_category.pop("spell2")
    if "slam" not in by_category and "spell" in by_category:
        # A WC3 ability plays "Spell" unless it names another clip (Balin's Tomb Legolas's Sword
        # Slash), while the WoW visual standing in for it may play Special1H (Mortal Strike's).
        # Without a slot of its own that cast showed nothing, so a model with no Attack Slam
        # gives its special-strike ids to its Spell clip.
        by_category["slam"] = by_category["spell"]
    if "run" not in by_category and "walk" in by_category:
        by_category["run"] = by_category["walk"]
    if "channel" not in by_category and "ready" in by_category:
        by_category["precast"] = by_category["ready"]
    slots = defaultdict(list)
    for category, members in by_category.items():
        ids = CATEGORY_IDS.get(category, (31,) if category == "precast" else ())
        for clip in members:
            slots[id(clip)].extend(ids)
    custom = iter((153, 154, 155, 156, *range(213, 223)))
    for clip in clips:
        clip.slots = tuple(dict.fromkeys(slots[id(clip)])) or (next(custom, 156),)
    if not any(0 in c.slots for c in clips):
        clips[0].slots = (0,) + clips[0].slots


def variation_weights(variants):
    """Frequencies (sum 32767) and replay ranges for the clips sharing one id."""
    if len(variants) == 1:
        return [(32767, 0, 0)]
    if variants[0].category != "stand":
        share = 32767 // len(variants)
        return [(share, 0, 0)] * len(variants)
    # WC3 Rarity: 0 = the common clip, higher = rarer. The common stand keeps most of the time
    # and repeats a few loops before WoW rolls again, as stock creatures do.
    primary = min(range(len(variants)), key=lambda i: (max(0.0, variants[i].rarity), i))
    others = [1.0 / (1.0 + max(0.0, v.rarity)) for i, v in enumerate(variants) if i != primary]
    total_other = 0.3 * 32767
    rows, scale = [], total_other / sum(others)
    for i, clip in enumerate(variants):
        if i == primary:
            rows.append((32767 - int(total_other), 2, 5))
        else:
            rows.append((max(1, int(scale / (1.0 + max(0.0, clip.rarity)))), 0, 0))
    return rows


def read_joints(gltf):
    joints = gltf.doc["skins"][0]["joints"]
    nodes = gltf.doc["nodes"]
    parents = {child: i for i, node in enumerate(nodes) for child in node.get("children", [])}
    joint_nodes = set(joints)
    bone_ids = {}
    bones = []
    pivots = {}

    def pivot(index):
        if index not in pivots:
            parent = parents.get(index)
            base = pivot(parent) if parent in joint_nodes else (0.0, 0.0, 0.0)
            pivots[index] = tuple(a + b for a, b in zip(base, nodes[index]["translation"]))
        return pivots[index]

    def add_bone(index):
        if index not in bone_ids:
            parent = parents.get(index)
            bone_parent = add_bone(parent) if parent in joint_nodes else -1
            bone_ids[index] = len(bones)
            bones.append((bone_parent, pivot(index)))
        return bone_ids[index]

    if not 1 <= len(joints) <= 256:
        raise ValueError("bone count outside the WotLK vertex index range")
    return [add_bone(index) for index in joints], bone_ids, bones


def read_sequences(gltf, source, bone_ids, primitives, mdx_sequences):
    clips = []
    definitions = source["sequences"]
    for index, (animation, details) in enumerate(zip(gltf.doc["animations"], definitions, strict=True)):
        name = animation["name"]
        if name != details.get("ExportName", details["Name"].strip()):
            raise ValueError(f"source animation order mismatch for {name}")
        duration = max(details["IntervalEnd"] - details["IntervalStart"], 1)
        tracks = {}
        for channel in animation["channels"]:
            sampler = animation["samplers"][channel["sampler"]]
            field_name = channel["target"]["path"]
            node = channel["target"]["node"]
            values = gltf.read(sampler["output"])
            times = [round(t[0] * 1000) for t in gltf.read(sampler["input"])]
            if field_name == "translation":
                rest = gltf.doc["nodes"][node]["translation"]
                values = [tuple(a - b for a, b in zip(value, rest)) for value in values]
            tracks[(bone_ids[node], field_name)] = list(zip(times, values, strict=True))
        visibility = [
            [(time, (alpha,)) for time, alpha in p.get("extras", {}).get(
                "geosetAlpha", [[(0, 32767)]] * len(definitions)
            )[index]] for p in primitives
        ]
        rarity = 0.0
        source_index = index
        if mdx_sequences is not None:
            match = [i for i, s in enumerate(mdx_sequences)
                     if s.start == details["IntervalStart"] and s.end == details["IntervalEnd"]]
            if match:
                source_index = match[0]
                rarity = mdx_sequences[source_index].rarity
        clip = Sequence(name, (), duration, not (details["Flags"] & 1),
                        float(details.get("MoveSpeed", 0)) * SCALE, tracks, visibility,
                        source=source_index, category=classify(details["Name"]), rarity=rarity)
        clip.interval = (details["IntervalStart"], details["IntervalEnd"])
        clips.append(clip)
    if not clips:
        raise ValueError("no source sequences")
    plan_slots(clips)
    for clip in clips:
        if 4 in clip.slots or 5 in clip.slots:
            clip.speed = clip.speed if clip.speed > 0 else 2.5
        else:
            clip.speed = 0.0
    return clips


def held_clip(source, slots, name):
    """The last frame of a clip, held (a loop of one key per track)."""
    tracks = {key: [(0, keys[-1][1])] for key, keys in source.tracks.items() if keys}
    visibility = [[(0, keys[-1][1])] if keys else [] for keys in source.visibility]
    clip = Sequence(name, slots, 1000, True, 0.0, tracks, visibility, category="dead")
    clip.interval = None
    return clip


def dead_clip(death):
    """WoW's Dead (6) is a held corpse pose. WC3 has none (its decays sink the body), so hold
    the last frame of Death."""
    return held_clip(death, (6,), "Dead (held Death pose)")


def door_slots(clips, dead):
    """A WC3 gate as a WoW door game object. The client plays Close/Closed (146/147) for
    GO_STATE_READY, Open/Opened (148/149) for GO_STATE_ACTIVE and Destroy/Destroyed (150/151) for
    GO_STATE_DESTROYED; AnimationData falls Closed back to Close and Close back to Open, so a
    door missing them would swing open while shut. WC3's ModifyGateBJ opens a gate with its
    "Death Alternate" (plain "Death" when the model has none) and destroys it with "Death"; a
    dead destructable holds its last frame. Returns the extra clip (the held open pose)."""
    stand = next(c for c in clips if 0 in c.slots)
    death = next(c for c in clips if c.category == "death")
    opening = next((c for c in clips if c.name.strip().lower() == "death alternate"), death)
    stand.slots += (146, 147)
    opening.slots += (148,)
    death.slots += (150,)
    dead.slots += (151,)
    if opening is death:
        dead.slots += (149,)
        return None
    return held_clip(opening, (149,), "Opened (held Death Alternate pose)")


# ---------------------------------------------------------------- posing (bounds, footfalls)

def _sample(keys, t, rotation=False):
    if not keys:
        return None
    if t <= keys[0][0] or len(keys) == 1:
        return np.array(keys[0][1], dtype=float)
    i = bisect.bisect_left(keys, t, key=lambda k: k[0])
    if i >= len(keys):
        return np.array(keys[-1][1], dtype=float)
    (t0, v0), (t1, v1) = keys[i - 1], keys[i]
    f = (t - t0) / (t1 - t0) if t1 > t0 else 0.0
    a, b = np.array(v0, dtype=float), np.array(v1, dtype=float)
    if rotation and np.dot(a, b) < 0:
        b = -b
    v = a + (b - a) * f
    return v / np.linalg.norm(v) if rotation else v


def _quat_matrix(q):
    x, y, z, w = q
    return np.array([
        [1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
        [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
        [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)],
    ])


def bone_matrices(bones, clip, t):
    """Model-space 4x4 per bone, WoW style: parent * T(pivot) T(t) R S T(-pivot)."""
    out = np.zeros((len(bones), 4, 4))
    for index, (parent, pivot) in enumerate(bones):
        local = np.eye(4)
        tr = _sample(clip.tracks.get((index, "translation"), []), t)
        rot = _sample(clip.tracks.get((index, "rotation"), []), t, rotation=True)
        scl = _sample(clip.tracks.get((index, "scale"), []), t)
        m = np.eye(3)
        if rot is not None:
            m = _quat_matrix(rot)
        if scl is not None:
            m = m * scl[np.newaxis, :]
        local[:3, :3] = m
        p = np.array(pivot)
        local[:3, 3] = p + (tr if tr is not None else 0) - m @ p
        out[index] = out[parent] @ local if parent >= 0 else local
    return out


class Poser:
    def __init__(self, bones, vertices, groups, solid_groups=None):
        self.bones = bones
        self.solid = None if solid_groups is None else np.array(solid_groups, dtype=bool)
        self.positions = np.array([v[0] for v in vertices], dtype=float)
        self.joints = np.array([v[3] for v in vertices], dtype=int)
        self.weights = np.array([v[4] for v in vertices], dtype=float) / 255.0
        self.groups = np.array(groups, dtype=int)
        self.homogeneous = np.c_[self.positions, np.ones(len(self.positions))]

    def skinned(self, mats):
        out = np.zeros_like(self.positions)
        for k in range(4):
            m = mats[self.joints[:, k]]                       # (N, 4, 4)
            p = np.einsum("nij,nj->ni", m, self.homogeneous)[:, :3]
            out += p * self.weights[:, k:k + 1]
        return out

    def visible(self, clip, t):
        alive = []
        for keys in clip.visibility:
            alpha = 32767
            for time, (value,) in keys:
                if time <= t:
                    alpha = value
            alive.append(alpha > 0)
        alive = np.array(alive) if alive else np.ones(self.groups.max() + 1, bool)
        if self.solid is not None:
            alive = alive & self.solid
        return alive[self.groups]

    def times(self, clip, step=50):
        n = max(2, min(120, clip.duration // step + 1))
        return np.linspace(0, clip.duration, n)

    def extent(self, clip):
        lo, hi = np.full(3, np.inf), np.full(3, -np.inf)
        for t in self.times(clip):
            pts = self.skinned(bone_matrices(self.bones, clip, t))[self.visible(clip, t)]
            if len(pts):
                lo, hi = np.minimum(lo, pts.min(0)), np.maximum(hi, pts.max(0))
        if not np.isfinite(lo).all():
            lo, hi = self.positions.min(0), self.positions.max(0)
        radius = float(np.linalg.norm(hi - lo) / 2)
        return (*lo.tolist(), *hi.tolist(), radius)

    def point_track(self, clip, bone, pivot, step=20):
        times = np.arange(0, clip.duration + 1, step)
        p = np.array([*pivot, 1.0])
        return times, np.array([(bone_matrices(self.bones, clip, t) @ p)[bone][:3] for t in times])


def footfalls(poser, clip, feet):
    """Times (ms) at which each foot attachment reaches its lowest point in a walk cycle."""
    out = []
    for bone, pivot in feet:
        times, pts = poser.point_track(clip, bone, pivot)
        z = pts[:, 2]
        if z.max() - z.min() < 0.02:
            continue
        out.append(int(times[int(np.argmin(z))]))
    return sorted(set(out))


# ---------------------------------------------------------------- WC3 extras

ATTACHMENT_IDS = {
    # WC3 attachment name (lower, letters only, "ref" dropped) -> WoW attachment ids
    "origin": (19,),
    "chest": (34, 15, 16, 12),
    "head": (20, 11, 17),
    "overhead": (18, 29),
    "hand right": (1, 22, 35, 36),
    "hand left": (2, 21, 37, 38),
    "weapon": (),           # resolved below: bow/staff hand
    "weapon right": (),
    "weapon left": (),
}


def attachment_key(name):
    words = [w for w in re.findall("[a-z]+", name.lower()) if w != "ref"]
    return " ".join(words)


def plan_attachments(nodes, node_bones, bones):
    """[(wow id, bone, position)] from WC3 attachment nodes. A Weapon Ref (bow, staff, blade
    tip) also serves as the hand-arrow / bullet / spell-hand point of the hand that holds it."""
    found = {}
    for node, bone in zip(nodes, node_bones):
        if node.kind != "Attachment" or bone is None:
            continue
        key = attachment_key(node.name)
        if key in ATTACHMENT_IDS and key not in found:
            found[key] = (bone, tuple(c * SCALE for c in node.pivot))
    rows = {}
    for key, ids in ATTACHMENT_IDS.items():
        if key in found:
            for wow in ids:
                rows.setdefault(wow, found[key])
    weapon = found.get("weapon") or found.get("weapon right") or found.get("weapon left")
    if weapon:
        # missiles (arrows, bolts) leave from the weapon: HandArrow, Bullet, SpellHandDirected
        for wow in (35, 36, 38):
            rows[wow] = weapon
        rows.setdefault(1, weapon)
        rows.setdefault(22, weapon)
    if 18 not in rows and 20 in rows:
        bone, (x, y, z) = rows[20]
        rows[18] = rows[29] = (bone, (x, y, z + 0.4))
    return sorted((wow, bone, pos) for wow, (bone, pos) in rows.items())


def fit_similarity(pairs, tolerance=2.0):
    """Scale + translation taking portrait-model points onto unit-model points, fitted on the
    largest consistent subset (custom portraits reuse node names for unrelated meshes and may
    be a scaled copy of the head). Returns None without three agreeing nodes."""
    best = []
    for i, (u0, p0) in enumerate(pairs):
        for u1, p1 in pairs[i + 1:]:
            dp = np.linalg.norm(p1 - p0)
            if dp < 1.0:
                continue
            scale = np.linalg.norm(u1 - u0) / dp
            if not 0.5 <= scale <= 2.0:
                continue
            shift = u0 - scale * p0
            inliers = [(u, p) for u, p in pairs if np.linalg.norm(scale * p + shift - u) < tolerance]
            if len(inliers) > len(best):
                best = inliers
    if len(best) < 3:
        return None
    u = np.array([b[0] for b in best])
    p = np.array([b[1] for b in best])
    pc, uc = p - p.mean(0), u - u.mean(0)
    scale = float((pc * uc).sum() / (pc * pc).sum())
    return scale, u.mean(0) - scale * p.mean(0), len(best)


def _head_key(text):
    """Bone_Head01, Bone_Portrait_Head01, Portrait_Head - Ref01 -> 'bonehead' / 'headref'."""
    return re.sub(r"[^a-z]", "", text.lower().replace("portrait", ""))


def head_anchor(nodes):
    keyed = {_head_key(n.name): np.array(n.pivot) for n in nodes
             if n.kind in ("Bone", "Helper", "Attachment")}
    for key in ("bonehead", "headref", "head"):
        if key in keyed:
            return key, keyed[key]
    return None, None


def portrait_camera(name, mdx_dir, unit_nodes):
    """The WC3 portrait camera in unit-model yards, or None. Portrait models sit at their own
    offset (Footman's 217 units to the side), sometimes at their own scale (custom imports),
    and Blizzard renames their nodes (Bone_Head -> Bone_Head01, Bone_Portrait_Head01). When
    three or more same-named nodes agree they give scale + shift; otherwise the head bone pins
    the shift at scale 1, which keeps the WC3 framing of the face."""
    for candidate, own in ((mdx_dir / f"{name}_portrait.mdx", False), (mdx_dir / f"{name}.mdx", True)):
        if not candidate.exists():
            continue
        _, nodes, cameras = mdxinfo.read(candidate)
        if not cameras:
            continue
        cam = cameras[0]
        scale, shift, how = 1.0, np.zeros(3), "own camera"
        if not own:
            unit = {n.name.strip(): np.array(n.pivot) for n in unit_nodes}
            pairs = [(unit[n.name.strip()], np.array(n.pivot)) for n in nodes
                     if n.name.strip() in unit and n.kind in ("Bone", "Helper", "Attachment")]
            fit = fit_similarity(pairs)
            if fit is not None:
                scale, shift, used = fit
                how = f"{used} named nodes"
            else:
                key, port_head = head_anchor(nodes)
                unit_key, unit_head = head_anchor(unit_nodes)
                if port_head is None or unit_head is None:
                    return None
                shift, how = unit_head - port_head, f"head {key} -> {unit_key}"
        print(f"  {name}: portrait camera via {how}, scale {scale:.3f}, shift "
              f"{np.round(shift, 1).tolist()}", file=sys.stderr)
        pos = (scale * np.array(cam.position) + shift) * SCALE
        tgt = (scale * np.array(cam.target) + shift) * SCALE
        return cam.fov, tuple(pos.tolist()), tuple(tgt.tolist())
    return None


def default_portrait(bounds):
    lo, hi = np.array(bounds[:3]), np.array(bounds[3:6])
    height = hi[2] - lo[2]
    target = np.array([(lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, lo[2] + 0.8 * height])
    pos = target + np.array([max(0.6, 0.6 * height), 0, 0])
    return 0.785398, tuple(pos.tolist()), tuple(target.tolist())


def character_camera(bounds):
    lo, hi = np.array(bounds[:3]), np.array(bounds[3:6])
    target = (lo + hi) / 2
    height = max(hi[2] - lo[2], 0.5)
    fov = 0.97991
    distance = 1.1 * (height / 2) / math.tan(fov / 2) + (hi[0] - target[0])
    pos = target + np.array([distance, 0, 0])
    return fov, tuple(pos.tolist()), tuple(target.tolist())


# ---------------------------------------------------------------- writing

def compressed_component(value):
    value = min(1, max(-1, value))
    return round(value * 32767 + (32767 if value < 0 else -32768))


def vertex_weights(values):
    total = sum(values)
    if not math.isfinite(total) or total <= 0:
        raise ValueError("vertex without valid skin weights")
    exact = [255 * v / total for v in values]
    result = [int(v) for v in exact]
    order = sorted(range(4), key=lambda i: exact[i] - result[i], reverse=True)
    for i in order[:255 - sum(result)]:
        result[i] += 1
    return result


def read_mesh(gltf, primitives, joint_map):
    vertices = []
    groups = []
    sections = []
    for group, primitive in enumerate(primitives):
        attributes = primitive["attributes"]
        streams = [gltf.read(attributes[key]) for key in (
            "POSITION", "NORMAL", "TEXCOORD_0", "JOINTS_0", "WEIGHTS_0"
        )]
        base = len(vertices)
        for position, normal, uv, joints, weights in zip(*streams, strict=True):
            quantized = vertex_weights(weights)
            if any(j >= len(joint_map) for j, w in zip(joints, quantized) if w):
                raise ValueError("vertex references a missing glTF joint")
            joints = tuple(joint_map[j] if w else 0 for j, w in zip(joints, quantized))
            vertices.append((position, normal, uv, joints, quantized))
            groups.append(group)
        indices = [idx + base for (idx,) in gltf.read(primitive["indices"])]
        for tri in zip(indices[::3], indices[1::3], indices[2::3], strict=True):
            if max(tri) >= len(vertices):
                raise ValueError("triangle references a missing vertex")
            palette = {bone for idx in tri for bone, w in zip(*vertices[idx][3:]) if w}
            if sections and sections[-1][0] == group and len(sections[-1][1] | palette) <= 64:
                sections[-1][1].update(palette)
            else:
                sections.append((group, set(palette), []))
            sections[-1][2].append(tri)
    if not 0 < len(vertices) <= 65535 or not sections:
        raise ValueError("empty model or WotLK vertex limit exceeded")
    return vertices, groups, sections


def put_array(header, offset, blocks, fmt, values):
    values = list(values)
    payload = b"".join(struct.pack("<" + fmt, *row) for row in values)
    struct.pack_into("<2I", header, offset, len(values), blocks.add(payload))


def track(blocks, fmt, clips):
    time_arrays = []
    value_arrays = []
    for keys in clips:
        if keys and all(row[1] == keys[0][1] for row in keys):
            keys = [(0, keys[0][1])]
        timestamps = blocks.add(b"".join(struct.pack("<I", t) for t, _ in keys))
        values = blocks.add(b"".join(struct.pack("<" + fmt, *v) for _, v in keys))
        time_arrays.append(struct.pack("<2I", len(keys), timestamps))
        value_arrays.append(struct.pack("<2I", len(keys), values))
    t = blocks.add(b"".join(time_arrays))
    v = blocks.add(b"".join(value_arrays))
    return struct.pack("<Hh4I", 1, -1, len(clips), t, len(clips), v)


def static_track(blocks, fmt, value, interpolation=0):
    """One sub-array, one key at 0 (attachment visibility, camera splines)."""
    timestamps = blocks.add(struct.pack("<I", 0))
    values = blocks.add(struct.pack("<" + fmt, *value))
    t = blocks.add(struct.pack("<2I", 1, timestamps))
    v = blocks.add(struct.pack("<2I", 1, values))
    return struct.pack("<Hh4I", interpolation, -1, 1, t, 1, v)


def event_track(blocks, per_sequence):
    arrays = []
    for times in per_sequence:
        offset = blocks.add(b"".join(struct.pack("<I", t) for t in times)) if times else 0
        arrays.append(struct.pack("<2I", len(times), offset))
    return struct.pack("<Hh2I", 0, -1, len(per_sequence), blocks.add(b"".join(arrays)))


def flatten_sections(vertices, sections, bounds):
    indices, triangles, properties, palette, skin_rows, batches = [], [], [], [], [], []
    center = tuple((a + b) / 2 for a, b in zip(bounds[:3], bounds[3:6]))
    for group, used_bones, faces in sections:
        bone_list = sorted(used_bones)
        bone_ids = {bone: idx for idx, bone in enumerate(bone_list)}
        used_vertices = sorted({idx for tri in faces for idx in tri})
        vertex_ids = {vertex: i + len(indices) for i, vertex in enumerate(used_vertices)}
        skin_rows.append((
            0, 0, len(indices), len(used_vertices), len(triangles), len(faces) * 3,
            len(bone_list), len(palette), 4, 0, *center, *center, bounds[-1]
        ))
        batch_index = len(batches)
        batches.append((16, 0, 0, batch_index, batch_index, group, group, 0, 1, group, 0, 0, 0))
        indices.extend((i,) for i in used_vertices)
        triangles.extend((vertex_ids[i],) for face in faces for i in face)
        for i in used_vertices:
            joints, weights = vertices[i][3:]
            properties.append(tuple(bone_ids[j] if w else 0 for j, w in zip(joints, weights)))
        palette.extend((b,) for b in bone_list)
    if max(len(indices), len(triangles), len(palette)) > 65535:
        raise ValueError("64K limit exceeded in SKIN index or bone tables")
    return palette, indices, triangles, properties, skin_rows, batches


def emit(gltf, source, name, texture_paths, mdx_dir=None, door=False):
    joint_map, bone_ids, bones = read_joints(gltf)
    primitives = gltf.doc["meshes"][0]["primitives"]
    vertices, groups, sections = read_mesh(gltf, primitives, joint_map)

    mdx_sequences = mdx_nodes = None
    if mdx_dir is not None:
        mdx_sequences, mdx_nodes, _ = mdxinfo.read(mdx_dir / f"{name}.mdx")
    clips = read_sequences(gltf, source, bone_ids, primitives, mdx_sequences)
    death = next((c for c in clips if c.category == "death"), None)
    if death is not None:
        clips.append(dead_clip(death))
    if door:
        if death is None:
            raise ValueError("--door needs a Death sequence")
        opened = door_slots(clips, clips[-1])
        if opened is not None:
            clips.append(opened)

    solid = [BLEND_MODES[p.get("extras", {}).get("blend", "Opaque")] < 4 for p in primitives]
    poser = Poser(bones, vertices, groups, solid if any(solid) else None)
    for clip in clips:
        clip.extent = poser.extent(clip)
    stand = next(c for c in clips if 0 in c.slots)
    rest_bounds = stand.extent
    # Only the everyday clips size the model box: decays sink the body, a hero's Dissipate
    # ascends, and victory/emote clips may loose an arrow into the sky. Additive geosets (glows,
    # auras) never count.
    basic = [c for c in clips if c.category in CORE_CATEGORIES] or clips
    bounds = (*[min(c.extent[i] for c in basic) for i in range(3)],
              *[max(c.extent[i] for c in basic) for i in range(3, 6)])
    bounds = (*bounds, float(np.linalg.norm(np.array(bounds[3:6]) - np.array(bounds[:3])) / 2))

    # WC3 nodes that became glTF joints, in the exporter's order (events and collision shapes
    # are not exported as joints).
    node_bones = []
    if mdx_nodes is not None:
        exported = [n for n in mdx_nodes if n.kind not in ("Event", "CollisionShape")]
        if [n.name for n in exported] != [row["Name"] for row in source["nodes"]]:
            raise ValueError("MDX node list does not match the glTF export")
        by_mdx = {id(n): bone_ids[1 + i] for i, n in enumerate(exported)}
        node_bones = [by_mdx.get(id(n)) for n in mdx_nodes]

    palette, indices, triangles, properties, skin_rows, batches = flatten_sections(
        vertices, sections, bounds
    )
    b = Blocks(304)
    header = bytearray(304)
    model_name = name.encode("ascii") + b"\0"
    struct.pack_into("<4s4I", header, 0, b"MD20", 264, len(model_name), b.add(model_name), 0x10)
    struct.pack_into("<14f", header, 160, *bounds, *rest_bounds)
    struct.pack_into("<I", header, 68, 1)

    animation_map = defaultdict(list)
    for clip in clips:
        for animation_id in clip.slots:
            animation_map[animation_id].append(clip)
    ordered = []
    lookup = [-1] * max(506, max(animation_map) + 1)
    for animation_id, variants in sorted(animation_map.items()):
        lookup[animation_id] = len(ordered)
        weights = variation_weights(variants)
        for variation, clip in enumerate(variants):
            next_index = len(ordered) + 1 if variation + 1 < len(variants) else -1
            ordered.append((animation_id, variation, next_index, clip, weights[variation]))
    seqs = [clip for _, _, _, clip, _ in ordered]
    put_array(header, 28, b, "HHIfIhHIII7fhH", (
        (aid, var, clip.duration, clip.speed, 32 if clip.loop else 33, freq,
         0, rmin, rmax, BLEND.get(clip.category, 150), *clip.extent, following, index)
        for index, (aid, var, following, clip, (freq, rmin, rmax)) in enumerate(ordered)
    ))
    put_array(header, 36, b, "h", ((i,) for i in lookup))
    bone_rows = []
    for index, (parent, pivot) in enumerate(bones):
        row = struct.pack("<iIhHI", -1, 512, parent, 0, 0)
        for field_name, layout in TRACKS:
            keys = [clip.tracks.get((index, field_name), []) for clip in seqs]
            if field_name == "rotation":
                keys = [[(t, tuple(compressed_component(a) for a in q)) for t, q in k] for k in keys]
            row += track(b, layout, keys)
        bone_rows.append(row + struct.pack("<3f", *pivot))
    put_array(header, 44, b, "88s", ((row,) for row in bone_rows))
    put_array(header, 52, b, "h", [(-1,)] * 27)
    put_array(header, 60, b, "3f4B4B3f4f", (
        (*position, *weights, *joints, *normal, *uv, 0, 0)
        for position, normal, uv, joints, weights in vertices
    ))
    texture_rows, colors, material_rows = [], [], []
    for group, primitive in enumerate(primitives):
        material = gltf.doc["materials"][primitive["material"]]
        extras = primitive.get("extras", {})
        blend = BLEND_MODES[extras.get("blend", {
            "OPAQUE": "Opaque", "MASK": "AlphaTest", "BLEND": "AlphaBlend",
        }[material.get("alphaMode", "OPAQUE")])]
        flags = (4 if extras.get("twoSided", material.get("doubleSided")) else 0)
        flags |= 1 if extras.get("unshaded") else 0
        flags |= 16 if blend >= 2 else 0
        path = texture_paths[primitive["material"]].encode("ascii") + b"\0"
        texture_rows.append((0, 3, len(path), b.add(path)))
        color = track(b, "3f", [[(0, (1, 1, 1))]] * len(seqs))
        alpha = track(b, "h", [clip.visibility[group] for clip in seqs])
        colors.append((color + alpha,))
        material_rows.append((flags, blend))
    put_array(header, 72, b, "40s", colors)
    put_array(header, 80, b, "4I", texture_rows)
    put_array(header, 88, b, "20s", [(track(b, "h", [[(0, (32767,))]] * len(seqs)),)])
    put_array(header, 112, b, "2H", material_rows)
    put_array(header, 120, b, "H", palette)
    put_array(header, 128, b, "H", ((i,) for i in range(len(texture_rows))))
    put_array(header, 136, b, "H", [(0,)])
    put_array(header, 144, b, "H", [(0,)])
    put_array(header, 152, b, "h", [(-1,)])

    summary_attachments, summary_events = [], {}
    if mdx_nodes is not None:
        # attachments (0xF0) + lookup (0xF8)
        attachments = plan_attachments(mdx_nodes, node_bones, bones)
        rows = [struct.pack("<IHH3f", wow, bone, 0, *pos) + static_track(b, "B", (1,))
                for wow, bone, pos in attachments]
        put_array(header, 0xF0, b, "40s", ((r,) for r in rows))
        att_lookup = [-1] * (max((w for w, _, _ in attachments), default=-1) + 1)
        for i, (wow, _, _) in enumerate(attachments):
            att_lookup[wow] = i
        put_array(header, 0xF8, b, "h", ((i,) for i in att_lookup))
        summary_attachments = [w for w, _, _ in attachments]

        # events (0x100): footfalls from the foot attachments; swing/impact/missile-release
        # points on attacks; the body thud on death
        feet = [(bone, tuple(c * SCALE for c in node.pivot))
                for node, bone in zip(mdx_nodes, node_bones)
                if node.kind == "Attachment" and bone is not None
                and attachment_key(node.name).startswith("foot")]
        root_bone = next((bone for wow, bone, _ in attachments if wow == 19), 0)
        events = defaultdict(lambda: [[] for _ in seqs])
        for index, clip in enumerate(seqs):
            if clip.category in ("walk", "run") and feet:
                events["$FSD"][index] = footfalls(poser, clip, feet)
            elif clip.category in ("attack", "slam"):
                d = clip.duration
                events["$CSS"][index] = [int(d * 0.23)]
                for ident in ("$CAH", "$HIT", "$CST"):
                    events[ident][index] = [int(d * 0.3)]
            elif clip.category == "death":
                events["$DTH"][index] = [int(clip.duration * 0.6)]
        rows = [struct.pack("<4sIHH3f", ident.encode("ascii"), 0, root_bone, 0, 0, 0, 0)
                + event_track(b, per_seq) for ident, per_seq in sorted(events.items())
                if any(per_seq)]
        put_array(header, 0x100, b, "36s", ((r,) for r in rows))
        summary_events = {ident: sum(map(len, per)) for ident, per in events.items()}

        # cameras (0x110) + lookup (0x118): 0 = portrait (WC3's), 1 = character view
        portrait = portrait_camera(name, mdx_dir, mdx_nodes) or default_portrait(rest_bounds)
        cams = []
        for kind, (fov, pos, tgt) in ((0, portrait), (1, character_camera(rest_bounds))):
            cams.append(struct.pack("<I3f", kind, fov, 27.777779, 0.222222)
                        + static_track(b, "9f", (0,) * 9) + struct.pack("<3f", *pos)
                        + static_track(b, "9f", (0,) * 9) + struct.pack("<3f", *tgt)
                        + static_track(b, "3f", (0, 0, 0)))
        put_array(header, 0x110, b, "100s", ((c,) for c in cams))
        put_array(header, 0x118, b, "h", [(0,), (1,)])

    sb = Blocks(48)
    sh = bytearray(48)
    struct.pack_into("<4s", sh, 0, b"SKIN")
    struct.pack_into("<I", sh, 44, 64)
    for offset, fmt, data in (
        (4, "H", indices), (12, "H", triangles), (20, "4B", properties),
        (28, "10H7f", skin_rows), (36, "BB3Hh7H", batches)
    ):
        put_array(sh, offset, sb, fmt, data)
    summary = {
        "source_sequences": [{"name": c.name, "wow_animation_ids": c.slots} for c in clips],
        "source_bones": len(bones), "vertex_count": len(vertices),
        "triangle_count": len(triangles) // 3, "skin_sections": len(skin_rows),
        "bounds": [round(v, 3) for v in bounds],
        "attachments": summary_attachments, "events": summary_events,
    }
    return bytes(header) + b.blob(), bytes(sh) + sb.blob(), summary


def encode_textures(gltf, stage, name, install_prefix, blp_tools):
    sys.path.insert(0, str(blp_tools))
    from blp import DXT1, DXT5, write_dxt
    from PIL import Image

    texture_paths = {}
    for i, material in enumerate(gltf.doc["materials"]):
        texture = material["pbrMetallicRoughness"]["baseColorTexture"]["index"]
        image = gltf.doc["images"][gltf.doc["textures"][texture]["source"]]["uri"]
        filename = f"{name}_{i:02}.blp"
        with Image.open(gltf.folder / image) as source_image:
            rgba = source_image.convert("RGBA")
            if any(size & (size - 1) for size in rgba.size):
                rgba = rgba.resize(tuple(1 << (size - 1).bit_length() for size in rgba.size),
                                   Image.Resampling.LANCZOS)
            compression = DXT1 if rgba.getchannel("A").getextrema() == (255, 255) else DXT5
            raw = bytearray(write_dxt(rgba, compression))
            offsets = struct.unpack_from("<16I", raw, 20)
            if not offsets[0]:
                raise ValueError(f"texture is too small for DXT blocks: {image}")
            if offsets[0] == BLP_HEADER_SIZE:
                # Some generic decoders read the reserved BLP2 palette even for DXT.
                struct.pack_into("<16I", raw, 20, *(off + BLP_PALETTE_SIZE if off else 0
                                                    for off in offsets))
                raw[BLP_HEADER_SIZE:BLP_HEADER_SIZE] = bytes(BLP_PALETTE_SIZE)
            (stage / filename).write_bytes(raw)
        texture_paths[i] = f"{install_prefix}\\{name}\\{filename}"
    return texture_paths


def convert_file(source, output, blp_tools, install_prefix, mdx_dir=None, reuse_textures=None, door=False):
    gltf = Gltf(source)
    metadata = json.loads((source.parent / "source.json").read_text(encoding="utf-8"))
    if metadata["provenance"]["Missing"]:
        raise ValueError("source model has missing texture references")
    name = source.stem
    with TemporaryDirectory(prefix="moria-m2-", dir=output.parent) as scratch:
        stage = Path(scratch) / name
        stage.mkdir()
        if reuse_textures is not None:
            old = sorted((reuse_textures / name).glob(f"{name}_[0-9][0-9].blp"))
            if len(old) != len(gltf.doc["materials"]):
                raise ValueError(f"{name}: {len(old)} old BLPs for {len(gltf.doc['materials'])} materials")
            texture_paths = {}
            for i, path in enumerate(old):
                shutil.copyfile(path, stage / path.name)
                texture_paths[i] = f"{install_prefix}\\{name}\\{path.name}"
        else:
            texture_paths = encode_textures(gltf, stage, name, install_prefix, blp_tools)
        model, skin, info = emit(gltf, metadata, name, texture_paths, mdx_dir, door)
        (stage / f"{name}.m2").write_bytes(model)
        (stage / f"{name}00.skin").write_bytes(skin)
        (stage / "conversion.json").write_text(json.dumps(info, indent=2) + "\n", encoding="utf-8")
        stage.rename(output)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("gltf", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--blp-tools", type=Path)
    parser.add_argument("--archive-prefix", default="Creature\\Moria")
    parser.add_argument("--mdx-dir", type=Path, help="folder with <name>.mdx and <name>_portrait.mdx")
    parser.add_argument("--reuse-textures", type=Path, help="earlier output root holding <name>/<name>_NN.blp")
    parser.add_argument("--door", action="store_true",
                        help="a WC3 gate as a door game object: Close/Open/Destroy animations")
    args = parser.parse_args()
    if args.output.exists():
        parser.error(f"output already exists: {args.output}")
    if args.reuse_textures is None and args.blp_tools is None:
        parser.error("--blp-tools is required unless --reuse-textures is given")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    convert_file(args.gltf, args.output, args.blp_tools, args.archive_prefix,
                 args.mdx_dir, args.reuse_textures, args.door)


if __name__ == "__main__":
    main()
