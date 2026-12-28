"""Stage Eternity's stack-aware Mados aura text, including Plainsrunning."""

import argparse
from pathlib import Path

import stage_plainsrunning
from stage_plainsrunning import HEADER, ROW, TOOLTIP, U32


# Mados multiplies $sN by the live stack count even for a referenced spell.
# The splashed aura has no damage of its own. The server uses the drinker's
# first effect for each dose of Venomous Blood.
DOSE = 1251986
EDITS = {
    1251993: ("When this effect expires, you will suffer 0 Nature damage.",
              "When this effect expires, you will suffer $1251986s1 Nature damage."),
    94303: ("Damage dealt to playerbots increased by $s1% per stack. Damage taken from playerbots reduced by $s2% per stack.",
            "Damage dealt to playerbots increased by $s1%. Damage taken from playerbots reduced by $s2%."),
    94463: ("Damage dealt reduced by $s1% for each application.", "Damage dealt reduced by $s1%."),
    70782: ("Slows target's movement speed by 20%. Stacks up to 4 times.",
            "Slows target's movement speed by $s1%. Stacks up to $u times."),
    # The initial hit isn't repeated by the DoT. Keep it in the cast description.
    92124: ("Breathes venom in a cone: 360 Nature damage and 40 more every 5 sec.",
            "Suffering $s1 Nature damage every $t1 sec."),
    94464: ("One free shop reroll every wave.", "You get $s1 free shop $lreroll:rerolls; each wave."),
    94466: ("Every cleared wave pays you 1 more shard.", "Each cleared wave grants you $s1 extra $lshard:shards;."),
    94469: ("Every killing blow pays you 1 more shard.", "Each killing blow grants you $s1 extra $lshard:shards;."),
    94470: ("Shop cards cost you 1 shard less.", "Shop cards cost you $s1 $lshard:shards; less, down to 1 shard."),
    # These counters belong to the whole party. The wearer's stacks cannot
    # tell us how many slots or locks other players have added.
    94465: ("Lock up to 3 cards in the shop.", "Each stack adds to your party's pool of shop locks."),
    94467: ("The shop shows one more card.", "Each stack adds one card to the shop for your party."),
}

for spell, seal in ((1311703, "Command"), (1311704, "Righteousness"), (1311705, "Justice"),
                    (1328198, "Light"), (1328206, "Wisdom")):
    EDITS[spell] = (
        f"Empowers your next melee attack without Seal of {seal} active with 1 instances of Seal of {seal}.",
        f"You have stored $s3 $lcopy:copies; of Seal of {seal} for your next melee hit with a different Seal.",
    )


def patch(data):
    result = bytearray(stage_plainsrunning.patch(data))
    _, count, _, size, _ = HEADER.unpack_from(result)
    start = HEADER.size + count * size
    wanted = set(EDITS) | {DOSE}
    for pos in range(HEADER.size, start, size):
        spell = U32.unpack_from(result, pos)[0]
        if spell not in EDITS and spell != DOSE:
            continue
        if spell not in wanted:
            raise ValueError(f"Duplicate spell {spell}")
        wanted.remove(spell)
        row = ROW.unpack_from(result, pos)
        if spell == DOSE:
            if (row[71], row[95], row[74], row[80]) != (6, 4, 1, 324):
                raise ValueError("Review the Venomous Blood dose amount")
            continue
        old, new = EDITS[spell]
        if spell != 94465 and row[49] < 2:
            raise ValueError(f"Spell {spell} no longer stacks")
        offset = start + row[TOOLTIP]
        text = result[offset:result.index(0, offset)].decode("utf-8")
        if old not in text:
            if new in text:
                continue
            raise ValueError(f"Review the changed tooltip for {spell}")
        # Append instead of modifying text shared with another spell or the spellbook.
        U32.pack_into(result, pos + TOOLTIP * 4, len(result) - start)
        result.extend(text.replace(old, new).encode("utf-8") + b"\0")
    if wanted:
        raise ValueError(f"Missing Eternity spells {sorted(wanted)}")
    U32.pack_into(result, 16, len(result) - start)
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="Spell.dbc extracted from the published eternity.MPQ")
    parser.add_argument("output", type=Path, help="new staging file outside the game")
    args = parser.parse_args()
    updated = patch(args.source.read_bytes())
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open("xb") as out:
        out.write(updated)
