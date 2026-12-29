"""Stage the drinker-only Predatory Senses visual from local Forever and Eternity data."""

import argparse
from pathlib import Path
import sys

import build_data as dbc

sys.path.insert(0, str(Path(dbc.__file__).parent / "visuals"))
import forever
import build_art
import kits
import model


SPELL, VISUAL, KIT, EFFECT = 1250900, 167321, 240683, 52233
STEM = r"eternity\predatory_senses\heat_signature"


class HeatSignature(model.SpellModel):
    def put(self, at, fmt, rows):
        # CEffect::CreateModelFromEffect always starts sequence zero. Keep the
        # clip selected by Forever's AnimKit 33385 and its matching track indices.
        if at == 28:
            (index,) = [i for i, row in enumerate(rows) if row[:2] == [158, 0]]
            self.clips = [self.clips[index]]
            sequence = rows[index].copy()
            sequence[0] = 0
            sequence[-2:] = [-1, 0]
            rows = [sequence]
        super().put(at, fmt, rows)


def assets():
    link = forever.T["SpellXSpellVisual"][492828]
    if (link["SpellID"], link["SpellVisualID"]) != (SPELL, VISUAL):
        raise ValueError("Forever's Predatory Senses visual has changed")
    kit = kits.f_visual(VISUAL, [])["instantarea"]
    ((effect, attachment, offset, rotation),) = kit["models"]
    if (effect.model, attachment, offset, rotation) != (370074, -1, kits.EMPTY, kits.EMPTY):
        raise ValueError("Unexpected heat signature attachment")
    anim = forever.T["SpellVisualKitModelAttach"][584676]["AnimKitID"]
    if [s["AnimID"] for s in forever.T["AnimKitSegment"].values() if s["ParentAnimKitID"] == anim] != [158]:
        raise ValueError("Unexpected heat signature animation")

    converter = HeatSignature(effect.model, forever.by_id(effect.model, ".m2"),
                              lambda fid: rf"eternity\predatory_senses\{fid}.blp")
    result = converter.run()
    model.convert_m2.validate(result.m2, result.skin)
    if result.notes or converter.made or converter.models:
        raise ValueError(f"Review heat signature dependencies and conversion notes: {result.notes}")
    files = {STEM + ".m2": result.m2, STEM + "00.skin": result.skin}
    for fid, path in result.textures.items():
        texture = forever.by_id(fid, ".blp")
        if not texture:
            raise FileNotFoundError(f"Missing Forever texture {fid}")
        files[path], _ = build_art.texture(texture, False)
    return effect, files


def stage(source, output):
    if output.exists():
        raise FileExistsError("Use a new staging directory")
    tables = {}

    def new_row(name, fields, key):
        table = dbc.Dbc(source / (name + ".dbc"))
        if table.fields != fields or key in table.rows:
            raise ValueError(f"Unexpected {name} layout or occupied ID {key}")
        tables[name] = table
        row = [key] + [0] * (fields - 1)
        table.rows[key] = row
        return row

    spell = new_row("Spell", 234, SPELL)
    if 1250889 not in tables["Spell"].rows:
        raise ValueError("Use the Eternity realm overlay containing the potion")
    visual = new_row("SpellVisual", 32, VISUAL)
    kit = new_row("SpellVisualKit", 38, KIT)
    name = new_row("SpellVisualEffectName", 7, EFFECT)
    effect, files = assets()

    # Only a client record for the destination-only SMSG_SPELL_GO.
    spell[dbc.F_ATTR] = 0x80
    spell[dbc.F_TARGETS] = 0x40
    spell[dbc.F_CASTTIME], spell[dbc.F_RANGE], spell[dbc.F_EQUIP_CLASS] = 1, 13, 0xFFFFFFFF
    spell[dbc.F_EFFECT], spell[dbc.F_TARGET_A], spell[dbc.F_SCHOOLMASK] = 3, 87, 1
    spell[dbc.F_VISUAL] = VISUAL
    spell[dbc.F_NAME] = tables["Spell"].add("Potion of Predatory Senses")
    visual[16] = 0xFFFFFFFF
    visual[kits.SLOTS["instantarea"]] = KIT
    kit[1:3] = [0xFFFFFFFF] * 2
    kit[17:21] = [0xFFFFFFFF] * 4
    kit[kits.COLUMN[-1]] = EFFECT
    name[1] = tables["SpellVisualEffectName"].add("Eternity heat signature")
    name[2] = tables["SpellVisualEffectName"].add(STEM + ".mdx")
    name[3:] = [dbc.f2u(v) for v in (1.0, effect.scale, effect.low, effect.high)]

    (output / "DBFilesClient").mkdir(parents=True)
    for key, table in tables.items():
        table.write(output / "DBFilesClient" / (key + ".dbc"))
    for path, data in files.items():
        target = output.joinpath(*path.split("\\"))
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)
    print(f"Staged {len(tables)} client tables and {len(files)} model files in {output}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="extracted Eternity client DBFilesClient directory")
    parser.add_argument("output", type=Path, help="new staging directory outside the realm and game")
    args = parser.parse_args()
    stage(args.source, args.output)
