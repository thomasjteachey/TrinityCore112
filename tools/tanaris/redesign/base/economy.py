"""Income against spending over the first twelve minutes of a War for Tanaris with gold mines: is a second Core worth it, and a second
building that trains?   python economy.py      Its numbers are TanarisWarTech.h's; a peon's round trip is worked out from the distances there.
"""
import re, os
H = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), *[os.pardir] * 4, 'src/server/game/Battlegrounds/Zones/TanarisWarTech.h')).read()
num = lambda n: float(re.search(n + r'(?:\[\w*\])? = ([\d.]+)', H)[1])
LOAD, DIG, REACH, WALK = num('PEON_LOAD'), num('PEON_DIG_MS') / 1000, 32 - num('MINE_RADIUS') - num('CORE_DROP'), 3.5
TRIP = DIG + 2 * REACH / WALK + .8                      # and what is lost to a look every 0.4 s
PEON, PEON_S, CORE, CORE_S, HALL, HALL_S, SOLDIER, SOLDIER_S, TIER, TIER_S = 50, 12, 400, 60, 150, 30, 65, 30, 300, 60
UPKEEP = [(int(a) / 100, int(k) / 100) for a, k in re.findall(r'\{ (\d+), (\d+) \}', H[H.index('UPKEEP[]'):][:80])]
CAP, LOSSES = 20, 4                                     # soldiers a side can have; how many fall a minute once there are eight


def play(halls_wanted, expand_at, tier_at=240, minutes=12):
    gold, mines, peons, cores, halls, army, bought, spent = 500., [num('HOME_MINE_GOLD'), 0], [5, 0], [0], [], 0., 0, 0
    training, making, idle, rows, earned, tier, building, dead = [0., 0.], [], 0, [], 0., 0, None, 0.
    for t in range(minutes * 60):
        for i in range(len(cores)):
            got = min(mines[i], peons[i] * LOAD / TRIP); mines[i] -= got; got *= next((k for a, k in UPKEEP if army > a * CAP), 1); gold += got; earned += got
            if training[i] > 0:
                training[i] -= 1
                if training[i] <= 0: peons[i] += 1
            elif peons[i] < 8 and gold >= PEON and mines[i] > 200: gold -= PEON; training[i] = PEON_S
        if building and t >= building: cores.append(t); mines[1] = num('MINE_GOLD'); building = None
        if expand_at and t >= expand_at and len(cores) == 1 and not building:
            if gold >= CORE: gold -= CORE; building = t + CORE_S
            saving = True
        else: saving = False
        if t >= tier_at and not tier and gold >= TIER and not saving: gold -= TIER; tier = 1
        if len(halls) < halls_wanted[min(t // 60, len(halls_wanted) - 1)] and gold >= HALL and not saving: gold -= HALL; halls.append([t + HALL_S, 0])
        for h in halls:
            if t < h[0]: continue
            if h[1] > 0:
                h[1] -= 1
                if h[1] == 0: army += 1; bought += 1
            elif army < CAP and gold >= SOLDIER and not saving: gold -= SOLDIER; h[1] = SOLDIER_S
            else: idle += 1
        if army >= 8: dead += LOSSES / 60
        if dead >= 1: army -= 1; dead -= 1
        if t % 120 == 119: rows.append((t // 60 + 1, round(earned / 2), round(gold), sum(peons), len([h for h in halls if t >= h[0]]), bought)); earned = 0.
    return rows, idle


if __name__ == '__main__':
    print('a peon brings %.2f gold a second; eight %.0f a minute, a building that trains without a break spends %.0f' % (LOAD / TRIP, 480 * LOAD / TRIP, SOLDIER * 60 / SOLDIER_S))
    for name, halls, expand in (('one building, one Core', [1], 0), ('two buildings, one Core', [1, 1, 2], 0), ('four buildings, one Core', [1, 1, 2, 2, 3, 4], 0),
                                ('two buildings, second Core at 3:00', [1, 1, 2], 180), ('four buildings, second Core at 3:00', [1, 1, 2, 2, 2, 3, 4], 180)):
        rows, idle = play(halls, expand); print('\n%s (%d s of a building standing idle)\n  minute  gold a minute  in hand  peons  buildings  soldiers bought so far' % (name, idle))
        for r in rows: print('  %4d %12d %10d %7d %8d %12d' % r)
