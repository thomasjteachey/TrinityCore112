"""The buildings of the War for Tanaris that are made here, and every id they use. TanarisWarField.h's table names the same creatures and
spells; `front`, `radius` and `under` go into it too (build_models.py prints them).

WoW has these houses twice with the same walls, once with blue roofs and once with red: the Alliance and the Horde each get their own.
"""
A = 'world\\wmo\\azeroth\\buildings\\'
ROOF = 'DUNGEONS\\TEXTURES\\ROOF\\'

# name, WMOs (Alliance, Horde); turn: degrees that bring its door to +X, where a creature faces; scale; centre: the WMO point that becomes the
# middle; lift: how far below its zero the ground is; drop: a box, everything wholly in it goes (a portcullis); keep: the inner rooms that stay (None: all) - doorways to the others are walled up; swap: textures replaced, Alliance only;
# seat: where the commander who climbs in stands, on the roof (without one nobody trains there)
BUILDINGS = [
    dict(key='Barracks', wmo=(A + 'human_barracks\\human_barracks.wmo', A + 'redridge_barracks\\redridge_barracks.wmo'), turn=0, scale=.6,
         centre=(-30, 0), seat=(7, 0, 20.7), lift=3.3, drop=((3.5, -2.6, 2.5), (4.3, 2.6, 7)), keep=('barracks_exterior', 'entry', 'stagingarea'), icon=1462, about='Trains warriors and paladins.'),
    dict(key='Lodge', wmo=(A + 'human_barn_silo\\barn.wmo', A + 'redridge_barn\\redridge_barn.wmo'), turn=90, scale=1.0,
         centre=(0, 0), seat=(13, 0, 19.6), lift=-1.7, keep=None, icon=364, about='Trains rogues and hunters.'),
    dict(key='Sanctum', wmo=(A + 'magetower\\magetower.wmo', A + 'redridge_magetower\\redridge_magetower.wmo'), turn=0, scale=.75,
         centre=(-25, 0), seat=(-4.1, 0, 56.5), lift=4.4, keep=('towerexterior', 'towerexterior02', 'towerbottom'), icon=2436, about='Trains mages and warlocks.'),
    dict(key='Temple', wmo=(A + 'chapel\\redridgechapel.wmo', A + 'chapel\\redridgechapel.wmo'), turn=0, scale=.85, seat=(2, 0, 14.3),
         centre=(10, 0), keep=None, icon=299, swap={ROOF + 'MM_ABBEY_ROOF_01.BLP': ROOF + 'MM_STRMWND_ROOF_01.BLP'}, about='Trains priests, shamans and druids.'),
    dict(key='Forge', wmo=(A + 'goldshireblacksmith\\goldshireblacksmith.wmo', A + 'redridge_blacksmith\\redridge_blacksmith.wmo'), turn=0, scale=.85,
         centre=(-6, 4), keep=None, icon=335, about='Makes the whole army stronger.'),
]
# Ids, by place in the list above (side 0 Alliance, 1 Horde). None of them is in use on any of our realms or in any client pack (2026-12-27).
model_data = lambda i, side: 4010 + i * 2 + side        # CreatureModelData
display = lambda i, side: 40010 + i * 2 + side          # CreatureDisplayInfo
shell_display = lambda i: 11010 + i                     # GameObjectDisplayInfo: the solid, invisible shell
shell = lambda i: 900010 + i                            # gameobject_template
creature = lambda i, side: 900130 + i * 2 + side        # creature_template
spell = lambda i, side: 95500 + i * 2 + side            # Spell
vehicle = lambda i: 1010 + i                            # Vehicle, for those with a seat
seat = lambda i: 90010 + i                              # VehicleSeat
hire = lambda soldier: 95530 + soldier                  # Spell on a building's own bar, by the soldier's place in soldiers.json
# The Core has no house: it is the crystal the mode always had (creatures 900120, 900121, four times their models' size). Only a match with the
# tech tree lets one build more of them and climb in, so its vehicle comes from the server's code and not from the creature's row.
CORE = dict(spell=(95510, 95511), display=(40020, 40021), like=(17856, 22669), preview=(900162, 900163), size=4.0, vehicle=1014, seat=90014, at=(1.25, 0, 0), front=16)   # the rider stands before the crystal, on its ground point (attachment 19, the seat's 2)
SIEGE = dict(entry=900164, like=900116, spell=95512)       # the Goblin Workshop of the tech tree: the one of the first rules, with a bar of its own
PEON = dict(entry=(900160, 900161), look=(585, 10038))  # and 18040, or a sack in the hand, with gold: TanarisWarGold.cpp
MINE = dict(entry=900040, display=647, size=3)          # gameobject; the display is the game's own
