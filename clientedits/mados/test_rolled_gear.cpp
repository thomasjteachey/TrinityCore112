// Rolled gear: Nick's own examples, the shares of his table, and that no roll breaks a rule. Run by test_rolled_gear.py.
#include "RolledGearTable.h"
#include <cstring>
#include <set>
using namespace RolledGear;

static int s_bad = 0;
static void Check(bool ok, char const* what) { if (!ok) { ++s_bad; std::printf("FAILED: %s\n", what); } }
static bool Near(float a, float b) { return std::fabs(a - b) < 0.051f; }

int main()
{
    // His formula and his staff at item level 100: 20 * 1.8, 7 * 5.4, 30 * 5.4
    Check(Near(Scaled(20 * 1.8f, 100), 36.0f) && Near(Scaled(7 * 5.4f, 100), 37.8f) && Near(Scaled(30 * 5.4f, 100), 162.0f), "values at item level 100");
    Check(Near(Scaled(40, 1), 4.0f), "item level 1 of the Mender");
    Check(Near(Scaled(2 * 1.8f, 100), 3.6f), "Slicing on a two-hander");

    long both = 0, prefixOnly = 0, suffixOnly = 0, blues = 0, tripled = 0;
    for (uint32_t kind = 0; kind < KIND_COUNT; ++kind)
        for (uint32_t rarity = 0; rarity < RARITY_COUNT; ++rarity)
        {
            uint32_t const entry = EntryOf(kind, 11, rarity);
            Check(IsRolled(entry) && KindOf(entry) == kind && BandOf(entry) == 11 && RarityOf(entry) == rarity && ItemLevelOf(entry) == 60, "entry round trip");
            for (int32_t seed = 1; seed <= int32_t(MAX_SEED); seed += 7)
            {
                Rolled const r = Roll(entry, seed);
                int const mods = r.prefixCount + r.suffixCount;
                Check(rarity == 0 ? mods == 0 : mods == int(rarity) * 2 - 1 || mods == int(rarity) * 2, "number of modifiers");
                std::set<int> seen;
                for (int i = 0; i < r.prefixCount; ++i)
                {
                    Check(seen.insert(r.prefixes[i]).second, "a prefix twice");
                    Check(Fits(PrefixAt(r.prefixes[i]).needs, KindAt(kind).hold), "a prefix on the wrong item");
                    Check(!r.triple[i] || (Fits(NEEDS_WEAPON, KindAt(kind).hold) && PrefixAt(r.prefixes[i]).scales), "300% on the wrong item");
                    tripled += r.triple[i];
                }
                seen.clear();
                for (int i = 0; i < r.suffixCount; ++i)
                    Check(seen.insert(r.suffixes[i]).second, "a suffix twice");
                if (rarity == BLUE)
                {
                    ++blues;
                    both += mods == 4; prefixOnly += mods == 3 && r.prefixCount == 2; suffixOnly += mods == 3 && r.suffixCount == 2;
                }
                std::string const name = Name(entry, seed, "Base Item");
                Check(!name.empty() && name.size() < 200, "name");
            }
        }
    std::printf("blue: both %.1f%%, prefix only %.1f%%, suffix only %.1f%%; tripled rows %ld\n", 100.0 * both / blues, 100.0 * prefixOnly / blues, 100.0 * suffixOnly / blues, tripled);
    Check(std::fabs(100.0 * both / blues - 40) < 1 && std::fabs(100.0 * prefixOnly / blues - 30) < 1 && std::fabs(100.0 * suffixOnly / blues - 30) < 1, "30/30/40");
    for (uint8_t stat = 0; stat < STAT_COUNT; ++stat)
        Check(StatText(stat) && std::strstr(StatText(stat), "%s") || stat == NO_WEAR, "a line without its number");

    uint32_t const field = WithMonsterMod(WithMonsterMod(WithMonsterMod(MONSTER_MARK | PURPLE, 0, SWIFT), 1, VAMPIRIC), 2, HOARDING);
    Check(IsMonster(field) && MonsterRarity(field) == PURPLE && HasMonsterMod(field, HOARDING) && !HasMonsterMod(field, GIANT), "monster field");
    Check(MonsterName(field, "Murloc") == "Swift Vampiric Hoarding Murloc", "monster name");
    uint32_t const funny = WithMonsterMod(WithMonsterMod(WithMonsterMod(WithMonsterMod(MONSTER_MARK | ORANGE, 0, FEAST), 1, BORROWING), 2, POUNDING), 3, COWARDICE);
    Check(MonsterName(funny, "Murloc") == "Pounding Murloc of the Feast, Borrowing and Cowardice", "three suffixes");
    Check(MonsterName(WithMonsterMod(WithMonsterMod(MONSTER_MARK | BLUE, 0, FEAST), 1, COWARDICE), "Murloc") == "Murloc of the Feast and Cowardice", "two suffixes");
    Check(MonsterModTitle(FEAST) == "The Feast" && MonsterModTitle(JITTERY) == "Jittery", "titles");
    for (uint8_t mod = MOD_NONE + 1; mod < MONSTER_MOD_COUNT; ++mod)
        for (uint32_t i = 0; i < MONSTER_MODS; ++i)
        {
            uint32_t const one = WithMonsterMod(MONSTER_MARK | ORANGE, i, mod);
            Check(IsMonster(one) && MonsterRarity(one) == ORANGE && MonsterModAt(one, i) == mod && HasMonsterMod(one, mod) && MonsterModText(mod)[0] && MonsterModAbout(mod).name[0], "a modifier's place");
        }
    // What a client up to 1.00092 makes of it: the first ten as they are, the others as nothing it has a name for
    for (uint8_t mod = MOD_NONE + 1; mod < MONSTER_MOD_COUNT; ++mod)
        for (uint32_t i = 0; i < MONSTER_MODS; ++i)
        {
            uint32_t const one = WithMonsterMod(MONSTER_MARK | PURPLE, i, mod);
            uint32_t const old = (one >> (4 + i * 4)) & 15;
            Check((one & 0xFF00000Fu) == (0xCE000000u | PURPLE) && (mod <= HOARDING ? old == mod : old == 0 || old > HOARDING), "an old client");
        }
    Check(MonsterModAt(0xCE000000u | ORANGE | SWIFT << 4 | HOARDING << 8 | GIANT << 12 | WARDED << 16, 3) == WARDED, "an old server");
    Check(!IsMonster(0) && !IsMonster(1767100000u) && !HasMonsterMod(0, SWIFT), "no monster field");

    for (uint32_t entry : { EntryOf(21, 11, PURPLE), EntryOf(47, 11, PURPLE), EntryOf(42, 17, ORANGE), EntryOf(36, 5, BLUE) })
    {
        Totals t; AddItem(entry, 4242, t);
        std::printf("\n%s (item level %u)\n", Name(entry, 4242, KindAt(KindOf(entry)).noun).c_str(), ItemLevelOf(entry));
        for (uint8_t stat = 0; stat < STAT_COUNT; ++stat)
            if (std::string const line = StatLine(stat, t[stat]); !line.empty())
                std::printf("   %s\n", line.c_str());
    }
    std::printf("\n%s\n", s_bad ? "FAILED" : "ok");
    return s_bad ? 1 : 0;
}
