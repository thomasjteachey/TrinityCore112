"""Centurion's own additions to the Cooldown Viewer's category table, chosen by hand.

build_cooldown_viewer_data.py reads this after Forever's lists. Forever cannot know Centurion's
talents, so they are listed here, from Talent.dbc and the class trainers. The rules used:

* An ability with a cooldown of its own starts in Essential when it is part of the damage or
  healing rotation, else in Utility (crowd control, movement, defence, interrupts).
* An ability without a cooldown is left out, as Forever does with its filler spells.
* A buff or debuff a talent brings is a Tracked Buff. It is shown from the start when it changes
  what to press next, and starts hidden when it only repeats what the target or the bar shows.
* A row appears only for a character who has the spell or the talent.

Every entry names its spell; the builder stops when Spell.dbc calls the id something else.
"""

HIDE_AURA, HIDDEN, HIGHEST = 1, 2, 4

WARRIOR, PALADIN, HUNTER, ROGUE, PRIEST, SHAMAN, MAGE, WARLOCK, DRUID = 1, 2, 3, 4, 5, 7, 8, 9, 11
HUMAN, ORC, DWARF, NIGHTELF, UNDEAD, TAUREN, GNOME, TROLL = 1, 2, 4, 8, 16, 32, 64, 128

ESSENTIAL, UTILITY, BUFF, GROUP = 0, 1, 2, 4

# In the client's Spell.dbc (patch-W, checked 2026-12-24) but not yet in centurion/dbc/Spell.dbc.
CLIENT_ONLY = {81881: 'Arbitration', 81884: 'Thundercharge', 81886: 'Tempest Shield'}


def row(who, category, spell, name, flags=0, ranks=(), known=(), aura=()):
    """who: a class, or (class or 0, race mask). ranks: the other ids a player can hold instead.
    known: the talent or spell that brings an aura. aura: buffs the spell puts up under other ids."""
    if ranks:
        flags |= HIGHEST
    class_id, race_mask = who if isinstance(who, tuple) else (who, 0)
    return dict(class_id=class_id, race_mask=race_mask, category=category, spell=spell, name=name, flags=flags,
                links=list(ranks) + list(aura), known=list(known) or [spell] + list(ranks))


ROWS = [
    # ---- warrior ----
    row(WARRIOR, ESSENTIAL, 81506, 'Fatal Strike', HIDE_AURA, ranks=(81507, 81508, 81509)),
    row(WARRIOR, ESSENTIAL, 81513, 'Dauntless Spin'),
    row(WARRIOR, UTILITY, 81271, 'Heroic Leap'),
    row(WARRIOR, UTILITY, 3411, 'Intervene'),
    row(WARRIOR, UTILITY, 81518, 'Manhandle', aura=(81520,)),
    row(WARRIOR, UTILITY, 90260, 'Spell Reflection'),
    row(WARRIOR, BUFF, 89753, 'Dancing', known=(89751,)),
    row(WARRIOR, BUFF, 81272, 'Unstoppable', HIDDEN, known=(89764,)),
    row(WARRIOR, BUFF, 81506, 'Fatal Strike', HIDDEN, ranks=(81507, 81508, 81509)),
    row(WARRIOR, BUFF, 81275, 'Sunder Toes', HIDDEN, known=(12308,)),
    row(WARRIOR, BUFF, 5530, 'Mace Stun Effect', HIDDEN, known=(12284,)),

    # ---- paladin ----
    row(PALADIN, ESSENTIAL, 89796, 'Holy Strike', HIDE_AURA),
    row(PALADIN, ESSENTIAL, 32699, "Avenger's Shield", HIDE_AURA),
    row(PALADIN, UTILITY, 81276, 'Rebuke'),
    row(PALADIN, UTILITY, 62124, 'Compel'),
    row(PALADIN, UTILITY, 81800, 'Rewind'),
    row(PALADIN, UTILITY, 81801, 'Wall of Faith'),
    row(PALADIN, BUFF, 81881, 'Arbitration', known=(81880,)),
    row(PALADIN, BUFF, 89796, 'Holy Strike'),
    row(PALADIN, BUFF, 81277, 'Lesser Hand of Freedom', HIDDEN, known=(81278,)),
    row(PALADIN, BUFF, 67, 'Vindication', HIDDEN, known=(9452,)),
    row(PALADIN, BUFF, 20233, 'Lay on Hands', HIDDEN, known=(20234,)),
    row(PALADIN, BUFF, 20218, 'Sanctity Aura', HIDDEN),
    row(PALADIN, BUFF, 83256, 'Sacrificial Aura', HIDDEN),

    # ---- hunter ----
    row(HUNTER, ESSENTIAL, 81542, 'Sniper Shot', ranks=(81543, 81544, 81545)),
    row(HUNTER, ESSENTIAL, 23989, 'Readiness'),
    row(HUNTER, UTILITY, 19386, 'Wyvern Sting', ranks=(24132, 24133)),
    row(HUNTER, UTILITY, 81297, 'Outmaneuver'),
    row(HUNTER, UTILITY, 90263, 'Backflip'),
    row(HUNTER, UTILITY, 19801, 'Tranquilizing Shot'),
    row(HUNTER, BUFF, 81948, 'Melee Weaving', known=(81288,)),
    row(HUNTER, BUFF, 81949, 'Ranged Weaving', known=(81288,)),
    row(HUNTER, BUFF, 24131, 'Wyvern Sting', HIDDEN, known=(19386, 24132, 24133), aura=(24134, 24135)),
    row(HUNTER, BUFF, 19229, 'Improved Wing Clip', HIDDEN, known=(19228,)),
    row(HUNTER, BUFF, 81294, 'Rough Play', HIDDEN, known=(81292,), aura=(81295,)),

    # ---- rogue ----
    row(ROGUE, ESSENTIAL, 81308, 'Deadly Shot', HIDE_AURA),
    row(ROGUE, UTILITY, 51722, 'Dismantle'),
    row(ROGUE, UTILITY, 36554, 'Shadowstep'),
    row(ROGUE, BUFF, 83718, 'Shell Cracker', known=(83719,)),
    row(ROGUE, BUFF, 51722, 'Dismantle', HIDDEN),
    row(ROGUE, BUFF, 1330, 'Garrote - Silence', HIDDEN, known=(81302,)),
    row(ROGUE, BUFF, 5530, 'Mace Stun Effect', HIDDEN, known=(81303,)),

    # ---- priest ----
    row(PRIEST, UTILITY, 81321, 'Spirit of Redemption', aura=(27827,)),
    row(PRIEST, UTILITY, 724, 'Lightwell', ranks=(27870, 27871)),
    row(PRIEST, UTILITY, 89784, 'Shadow Wraith'),
    row(PRIEST, UTILITY, 81802, 'Void Pull'),
    row((PRIEST, HUMAN), UTILITY, 81350, 'Chastise'),
    row((PRIEST, HUMAN), UTILITY, 13908, 'Desperate Prayer', ranks=(19236, 19238, 19240, 19241, 19242, 19243)),
    row((PRIEST, DWARF), UTILITY, 81349, 'Abolish Magic'),
    row((PRIEST, NIGHTELF), UTILITY, 81352, 'Wisp Form'),
    row((PRIEST, NIGHTELF), UTILITY, 81351, "Elune's Grace"),
    row((PRIEST, UNDEAD), UTILITY, 81357, "Wyrm's Shadow"),
    row(PRIEST, BUFF, 81314, 'Righteous Surge', known=(81309,)),
    row(PRIEST, BUFF, 81315, 'Gracious Surge', known=(81309,)),

    # ---- shaman ----
    row(SHAMAN, ESSENTIAL, 81887, 'Thunderstrike'),
    row(SHAMAN, ESSENTIAL, 81888, 'Tempeststrike'),
    row(SHAMAN, ESSENTIAL, 1064, 'Chain Heal', ranks=(10622, 10623)),
    row(SHAMAN, ESSENTIAL, 1535, 'Fire Nova Totem', ranks=(8498, 8499, 11314, 11315)),
    row(SHAMAN, ESSENTIAL, 90261, 'Lava Burst'),
    row(SHAMAN, UTILITY, 81803, 'Tidal Wave'),
    # Purge has a cooldown only for a shaman whose Rehgar's Mercy lets it free friends
    row(SHAMAN, UTILITY, 81324, 'Purge', ranks=(81325,), known=(89774,)),
    row(SHAMAN, UTILITY, 20608, 'Reincarnation', HIDDEN),
    row(SHAMAN, UTILITY, 556, 'Astral Recall', HIDDEN),
    row(SHAMAN, BUFF, 81884, 'Thundercharge', known=(81887,)),
    row(SHAMAN, BUFF, 77800, 'Focused Insight', known=(77795,)),
    row(SHAMAN, BUFF, 89745, 'Blurry', known=(89746,)),
    row(SHAMAN, BUFF, 81328, 'Shocking!', known=(81327,)),
    row(SHAMAN, BUFF, 32593, 'Earth Shield'),
    row(SHAMAN, BUFF, 81886, 'Tempest Shield', HIDDEN, known=(81888,)),
    row(SHAMAN, BUFF, 29203, 'Healing Way', HIDDEN, known=(29206,)),
    row(SHAMAN, BUFF, 29063, 'Focused Casting', HIDDEN, known=(29062,)),
    row(SHAMAN, GROUP, 32593, 'Earth Shield'),

    # ---- mage ----
    row(MAGE, ESSENTIAL, 33041, "Dragon's Breath", HIDE_AURA),
    row(MAGE, UTILITY, 81600, 'Snowball'),
    row(MAGE, UTILITY, 94478, 'Firewall'),
    row(MAGE, BUFF, 89780, 'Time Travel', known=(89776,)),
    row(MAGE, BUFF, 31643, 'Blazing Speed', known=(31641,)),
    row(MAGE, BUFF, 81331, 'Broken Mana Shield', known=(81332,)),
    row(MAGE, BUFF, 81333, 'Recalibrating', HIDDEN, known=(81332,)),
    row(MAGE, BUFF, 64346, 'Fiery Payback', HIDDEN, known=(64353,)),

    # ---- warlock ----
    row(WARLOCK, ESSENTIAL, 48181, 'Haunt', HIDE_AURA),
    row(WARLOCK, ESSENTIAL, 81512, 'Bane of Time'),
    row(WARLOCK, UTILITY, 81337, 'Demonic Concealment', aura=(81335,)),
    row(WARLOCK, UTILITY, 29886, 'Create Soulwell', HIDDEN),
    row(WARLOCK, UTILITY, 18540, 'Ritual of Doom', HIDDEN),
    row(WARLOCK, BUFF, 48181, 'Haunt'),
    row(WARLOCK, BUFF, 81512, 'Bane of Time', HIDDEN),
    row(WARLOCK, BUFF, 18093, 'Pyroclasm', HIDDEN, known=(18096,)),

    # ---- druid ----
    row(DRUID, UTILITY, 49376, 'Feral Charge - Cat'),
    row(DRUID, UTILITY, 83111, 'Feral Charge - Moonkin'),
    row(DRUID, UTILITY, 16857, 'Faerie Fire (Feral)', ranks=(17390, 17391, 17392)),
    row(DRUID, UTILITY, 82423, 'Moon Bash'),
    row(DRUID, UTILITY, 81804, 'Burrow'),
    row(DRUID, BUFF, 69369, "Predator's Swiftness", known=(16972,)),
    row(DRUID, BUFF, 81342, 'Empowered Regrowth', known=(81344,)),
    row(DRUID, BUFF, 81343, 'Empowered Rejuvenation', known=(81344,)),
    row(DRUID, BUFF, 81515, 'Empowered Starfire', known=(81514,)),
    row(DRUID, BUFF, 81516, 'Empowered Wrath', known=(81514,)),
    row(DRUID, BUFF, 89758, 'Thinnervate'),
    row(DRUID, BUFF, 81339, "Predator's Shiftness", HIDDEN, known=(16972,)),
    row(DRUID, BUFF, 5217, "Tiger's Fury", HIDDEN, ranks=(6793, 9845, 9846)),
    row(DRUID, BUFF, 33876, 'Mangled', HIDDEN, known=(48410,)),
    row(DRUID, BUFF, 82423, 'Moon Bash', HIDDEN),

    # ---- racials Centurion added (Forever starts every racial hidden) ----
    row((0, HUMAN), UTILITY, 89148, 'Every Man for Himself', HIDDEN, ranks=(89149, 89150, 89151, 89152)),
    row((0, GNOME), UTILITY, 89160, 'Surprise!', HIDDEN),
]

# Forever's rows whose spell a Centurion player holds under other ids: ranks Forever's lists leave
# out, and the Centurion spell that took the place of the old one. (Spells held as a wrapper of the
# real one, such as Sprint, come from src/server/game/Spells/WrappedSpells.h.)
OTHER_IDS = {
    19574: (81300,),                       # Bestial Wrath
    1495: (81285,),                        # Mongoose Bite
    1499: (14310, 14311),                  # Freezing Trap
    2643: (14288, 14289, 14290),           # Multi-Shot
    3043: (14275, 14276, 14277),           # Scorpid Sting
    16511: (17347, 17348),                 # Hemorrhage
    6770: (2070, 11297),                   # Sap
    20711: (81321,),                       # Spirit of Redemption
    5678: (5675,),                         # Mana Spring Totem
    118: (12824, 12825, 12826),            # Polymorph
    710: (18647,),                         # Banish
    1098: (11725, 11726),                  # Enslave Demon
    5782: (6213, 6215),                    # Fear
    22842: (22895, 22896),                 # Frenzied Regeneration
    20554: (26296, 26297),                 # Berserking
    20572: (33697, 33702),                 # Blood Fury
}

# Forever's rows for an aura that no spellbook holds: the talent or spell that brings it.
BROUGHT_BY = {
    18425: (13754,),                       # Kick - Silenced: Improved Kick
    16922: (16850,),                       # Starfire Stun: Heaven's Fury
    21183: (21082, 20162, 20305, 20306, 20307, 20308),  # Judgement of the Crusader: its seal
    20184: (20164,),                       # Judgement of Justice: Seal of Justice
    20185: (20165, 20347, 20348, 20349),   # Judgement of Light: Seal of Light
    20186: (20166, 20356, 20357),          # Judgement of Wisdom: Seal of Wisdom
    19675: (16979,),                       # Feral Charge Effect: Feral Charge - Bear
}

# Forever's cooldown rows that should stand for another spell here.
STANDS_FOR = {
    19675: 16979,                          # Feral Charge Effect -> Feral Charge - Bear
}

# Forever's racial priest rows that Centurion gives to another race or replaced (RaceChange.cpp has
# the server's list); ROWS above has them for the race that gets them here.
GIVEN_ELSEWHERE = {
    13908: 'Desperate Prayer',             # Forever: dwarf, Centurion: human
    2651: "Elune's Grace",                 # Centurion's is another spell, 81351
}

# Class abilities with a cooldown that are left out on purpose.
LEFT_OUT = {
    'Portal: ': 'travel; the cooldown is a minute',
    "Rehgar's Fury": 'its cooldown is the global one; the 15 s one it starts is on Ghost Wolf',
    'Dispel Magic': 'one second',
    "Tiger's Fury": 'one second; its buff is a tracked row',
}
