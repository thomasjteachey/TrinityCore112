// Rolled gear: Nick's own examples, the shares of his table, and that no roll breaks a rule. Run by test_rolled_gear.py.
#include "RolledGearTable.h"
#include <cstring>
#include <set>
using namespace RolledGear;

static uint64_t const GOLDEN = 15913479508496117409ull;

static int s_bad = 0;
static void Check(bool ok, char const* what) { if (!ok) { ++s_bad; std::printf("FAILED: %s\n", what); } }
static bool Near(float a, float b) { return std::fabs(a - b) < 0.051f; }

int main()
{
    // His formula and his staff at item level 100: 20 * 1.8, 7 * 5.4, 30 * 5.4
    Check(Near(Scaled(20 * 1.8f, 100), 36.0f) && Near(Scaled(7 * 5.4f, 100), 37.8f) && Near(Scaled(30 * 5.4f, 100), 162.0f), "values at item level 100");
    Check(Near(Scaled(40, 1), 4.0f), "item level 1 of the Mender");
    Check(Near(Scaled(2 * 1.8f, 100), 3.6f), "Slicing on a two-hander");

    // Names players saw in the client before 12-31: they stay, whatever compiler builds this (the server's is clang)
    Check(Name(302464, 14997, "") == "Hatestrike Helm" && Name(302464, 15762, "") == "Bloodvow, Helm of the First Light"
        && Name(302464, 20667, "") == "Bloodwrath" && Name(303464, 9589, "") == "Band of the Broken Crown"
        && Name(303664, 25937, "") == "Gravemourn Bulwark" && Name(304269, 24079, "") == "Dreadfury Blade", "names of orange pieces");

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
    // What people own stays what it is: a sum over every piece a seed can make, taken before some modifiers stopped to roll (12-31)
    {
        uint64_t sum = 1469598103934665603ull;
        auto add = [&](uint32_t n) { sum = (sum ^ n) * 1099511628211ull; };
        for (uint32_t kind = 0; kind < KIND_COUNT; ++kind)
            for (uint32_t band = 0; band < BAND_COUNT; ++band)
                for (uint32_t rarity = GREEN; rarity < RARITY_COUNT; ++rarity)
                    for (int32_t seed = 1; seed <= int32_t(MAX_SEED); seed += 61)
                    {
                        Rolled const r = Roll(EntryOf(kind, band, rarity), seed);
                        add(r.prefixCount); add(r.suffixCount);
                        for (int i = 0; i < 4; ++i) { add(r.prefixes[i]); add(r.triple[i]); add(r.suffixes[i]); }
                    }
        std::printf("every seed: %llu\n", static_cast<unsigned long long>(sum));
        Check(sum == GOLDEN, "a seed that says something else than it did");
    }
    // New pieces: nothing on them that helps nobody, and still 30/30/40
    {
        auto can = [](uint32_t kind, uint32_t band, uint8_t stat) { return Helps(EntryOf(kind, band, GREEN), stat); };
        Check(!can(17, 11, HOLY) && !can(17, 3, SHADOW) && can(17, 3, HOLY) && can(25, 11, HOLY) && can(1, 11, HOLY), "Holy: plate and cloth, and mail before there is plate");
        Check(can(17, 11, FIRE) && can(48, 11, FIRE) && can(48, 11, NATURE) && can(48, 11, SPELL_POWER) && !can(48, 11, FROST) && !can(48, 11, HOLY), "hunters: fire, nature and Arcane Shot");
        Check(can(9, 11, NATURE) && !can(9, 11, FIRE) && can(9, 3, FIRE) && !can(1, 11, STR) && !can(51, 11, RANGED_DAMAGE) && can(51, 11, RANGED_HASTE), "leather, cloth and wands");
        for (uint32_t band : { 3u, 11u })
            for (uint32_t kind = 0; kind < KIND_COUNT; ++kind)
            {
                uint32_t const entry = EntryOf(kind, band, GREEN);
                std::string never;
                for (uint32_t row = 0; row < PREFIX_COUNT; ++row)
                    if (Fits(PrefixAt(row).needs, KindAt(kind).hold) && !PrefixHelps(entry, row)) never += std::string(" ") + PrefixAt(row).name + ",";
                for (uint32_t row = 0; row < SUFFIX_COUNT; ++row)
                    if (!SuffixHelps(entry, row)) never += std::string(" of ") + SuffixAt(row).name + ",";
                std::printf("   item level %u %s:%s\n", ItemLevelOf(entry), KindAt(kind).noun, never.empty() ? " all can roll" : never.c_str());
            }
        long shapes[3] = {}, all = 0;
        Dice fresh(1231);
        for (uint32_t kind = 0; kind < KIND_COUNT; ++kind)
            for (uint32_t rarity = GREEN; rarity < RARITY_COUNT; ++rarity)
            {
                std::set<int32_t> seeds;
                for (int n = 0; n < 1500; ++n)
                {
                    uint32_t const entry = EntryOf(kind, n % 2 ? 11 : 3, rarity);
                    int32_t const seed = NewSeedFor(entry, fresh);
                    Rolled const r = Roll(entry, seed);
                    Check(seed > 0 && seed <= int32_t(MAX_SEED) && AllHelp(entry, r), "a new piece with a modifier that helps nobody");
                    ++shapes[r.prefixCount == r.suffixCount ? 0 : r.prefixCount > r.suffixCount ? 1 : 2]; ++all;
                    seeds.insert(seed);
                }
                Check(seeds.size() > 1000, "too few different pieces");
            }
        std::printf("new pieces: both %.1f%%, prefix only %.1f%%, suffix only %.1f%%\n", 100.0 * shapes[0] / all, 100.0 * shapes[1] / all, 100.0 * shapes[2] / all);
        Check(std::fabs(100.0 * shapes[0] / all - 40) < 1 && std::fabs(100.0 * shapes[1] / all - 30) < 1 && std::fabs(100.0 * shapes[2] / all - 30) < 1, "30/30/40 of new pieces");
    }
    // Rerolls: what a new item may have, nothing else, one modifier changed, and the number says the same as the modifiers
    Dice dice(20261231);
    uint32_t biggest = 0;
    long rerolls = 0, strengths = 0;
    for (uint32_t kind = 0; kind < KIND_COUNT; ++kind)
        for (uint32_t rarity = GREEN; rarity < RARITY_COUNT; ++rarity)
        {
            uint32_t const entry = EntryOf(kind, dice.Below(BAND_COUNT), rarity);
            uint8_t const hold = KindAt(kind).hold;
            Rolled item;
            for (int32_t n = 0; n < 4000; ++n)
            {
                if (n % 40 == 0)
                    item = Roll(entry, 1 + int32_t(dice.Below(MAX_SEED)));      // a new piece now and then, else the same one on and on
                uint32_t const which = dice.Below(item.prefixCount + item.suffixCount);
                Rolled const next = Reroll(entry, item, which, dice);
                ++rerolls;
                Check(next.prefixCount == item.prefixCount && next.suffixCount == item.suffixCount, "a reroll keeps the numbers of prefixes and suffixes");

                std::set<int> had, has, rows;
                for (int i = 0; i < item.prefixCount; ++i) had.insert(item.prefixes[i] + 100 * item.triple[i]);
                for (int i = 0; i < item.suffixCount; ++i) had.insert(1000 + item.suffixes[i]);
                for (int i = 0; i < next.prefixCount; ++i)
                {
                    has.insert(next.prefixes[i] + 100 * next.triple[i]);
                    Check(rows.insert(next.prefixes[i]).second, "a rerolled prefix twice");
                    Check(Fits(PrefixAt(next.prefixes[i]).needs, hold), "a rerolled prefix on the wrong item");
                    Check(!next.triple[i] || (Fits(NEEDS_WEAPON, hold) && PrefixAt(next.prefixes[i]).needs == ANY), "a rerolled 300% on the wrong item");
                }
                for (int i = 0; i < next.suffixCount; ++i) has.insert(1000 + next.suffixes[i]);
                int kept = 0;
                for (int mod : has)
                {
                    kept += int(had.count(mod));
                    Check(had.count(mod) || (mod >= 1000 ? SuffixHelps(entry, mod - 1000) : PrefixHelps(entry, mod % 100)), "a rerolled modifier that helps nobody");
                }
                Check(int(has.size()) == next.prefixCount + next.suffixCount && kept == int(has.size()) - 1, "exactly one modifier is another one");
                if (which < item.prefixCount)
                    strengths += rows.count(item.prefixes[which]) != 0;

                int32_t const seed = Pack(entry, next);
                Rolled const back = Roll(entry, seed);
                Check(IsCode(seed) && IsSeed(entry, seed) && !std::memcmp(&back, &next, sizeof(Rolled)), "there and back");
                Totals t; AddItem(entry, seed, t);
                float sum = 0;
                for (float value : t.value) sum += value;
                Check(sum > 0 && !Name(entry, seed, "Base Item").empty(), "a rerolled item has bonuses and a name");
                item = next;
            }

            // The numbers of the last sets are the last numbers
            Options const options(hold);
            uint64_t sets = 0;
            for (uint32_t shape = 0; shape < ShapesOf(rarity); ++shape)
                sets += uint64_t(Choose(options.count, ShapeAt(shape, rarity).prefixes)) * Choose(SUFFIX_COUNT, ShapeAt(shape, rarity).suffixes);
            Check(FIRST_CODE + sets < (1ull << 32), "too many sets for 32 bits");
            Check(!IsSeed(entry, int32_t(uint32_t(FIRST_CODE + sets))) && !IsSeed(entry, int32_t(MAX_SEED) + 1) && !IsSeed(entry, FIRST_CODE - 1), "a number that is nothing");
            if (sets > biggest) biggest = uint32_t(sets);
        }
    Check(biggest == 2738571927u, "the biggest number of sets");

    // The shapes: Nick's three first, as they were before the orbs, then every other one once
    for (uint32_t rarity = GREEN; rarity < RARITY_COUNT; ++rarity)
    {
        std::set<std::pair<uint32_t, uint32_t>> shapes;
        for (uint32_t shape = 0; shape < ShapesOf(rarity); ++shape)
        {
            Shape const is = ShapeAt(shape, rarity);
            Check(is.prefixes <= rarity && is.suffixes <= rarity && is.prefixes + is.suffixes > 0, "a shape within its rarity");
            shapes.insert({ is.prefixes, is.suffixes });
        }
        Check(shapes.size() == ShapesOf(rarity), "every shape once");
        Check(ShapeAt(0, rarity).prefixes == rarity && ShapeAt(0, rarity).suffixes == rarity && ShapeAt(1, rarity).suffixes == rarity - 1
            && ShapeAt(1, rarity).prefixes == rarity && ShapeAt(2, rarity).prefixes == rarity - 1 && ShapeAt(2, rarity).suffixes == rarity, "Nick's three first");
    }
    // Numbers embers have made: an orb must never change what they say
    for (uint32_t entry : { EntryOf(43, 11, ORANGE), EntryOf(0, 3, GREEN), EntryOf(36, 9, PURPLE), EntryOf(49, 17, BLUE) })
        for (uint32_t n = 0; n < 2000; ++n)
        {
            uint32_t const tier = RarityOf(entry);
            Options const options(KindAt(KindOf(entry)).hold);
            uint32_t const first = Choose(options.count, tier) * Choose(SUFFIX_COUNT, tier);
            int32_t const seed = int32_t(FIRST_CODE + dice.Below(first));
            Rolled const r = Roll(entry, seed);
            Check((!r.prefixCount && !r.suffixCount) || (r.prefixCount == tier && r.suffixCount == tier && Pack(entry, r) == seed), "an ember's number");
        }

    // Orbs, one after another on the same piece: only what they are for changes, and the number says the same
    long added = 0, removed = 0, stuck = 0;
    for (uint32_t kind = 0; kind < KIND_COUNT; ++kind)
        for (uint32_t rarity = GREEN; rarity < RARITY_COUNT; ++rarity)
        {
            uint32_t const entry = EntryOf(kind, dice.Below(BAND_COUNT), rarity);
            uint8_t const hold = KindAt(kind).hold;
            Rolled item = Roll(entry, 1 + int32_t(dice.Below(MAX_SEED)));
            for (int32_t n = 0; n < 3000; ++n)
            {
                bool const prefixes = dice.Below(2) != 0;
                bool const whole = dice.Below(2) != 0;
                Rolled const next = whole ? RerollSide(entry, item, prefixes, dice) : AddOrRemove(entry, item, prefixes, dice);
                int const step = int(next.prefixCount + next.suffixCount) - int(item.prefixCount + item.suffixCount);
                Rolled a = item, b = next;
                if (prefixes) { a.prefixCount = b.prefixCount = 0; } else { a.suffixCount = b.suffixCount = 0; }
                Check(SameModifiers(a, b), "the other side stays");
                if (whole)
                    Check(!step && (SameModifiers(item, next) == !(prefixes ? item.prefixCount : item.suffixCount)), "one side anew, as many as before");
                else if (CanAdd(entry, item, prefixes) || CanRemove(item, prefixes))
                {
                    Check(step == 1 || step == -1, "one more or one less");
                    std::set<int> had, has;
                    for (int i = 0; i < item.prefixCount; ++i) had.insert(item.prefixes[i] + 100 * item.triple[i]);
                    for (int i = 0; i < item.suffixCount; ++i) had.insert(1000 + item.suffixes[i]);
                    for (int i = 0; i < next.prefixCount; ++i) has.insert(next.prefixes[i] + 100 * next.triple[i]);
                    for (int i = 0; i < next.suffixCount; ++i) has.insert(1000 + next.suffixes[i]);
                    std::set<int> const& big = step > 0 ? has : had;
                    for (int mod : step > 0 ? had : has) Check(big.count(mod) == 1, "the others stay");
                    for (int mod : has) Check(had.count(mod) || (mod >= 1000 ? SuffixHelps(entry, mod - 1000) : PrefixHelps(entry, mod % 100)), "an orb adds what helps nobody");
                    (step > 0 ? added : removed)++;
                }
                else
                {
                    ++stuck;
                    Check(!step, "nothing to do");
                }
                std::set<int> rows;
                for (int i = 0; i < next.prefixCount; ++i)
                    Check(rows.insert(next.prefixes[i]).second && Fits(PrefixAt(next.prefixes[i]).needs, hold), "an orb's prefix fits, once");
                Check(next.prefixCount <= rarity && next.suffixCount <= rarity && next.prefixCount + next.suffixCount > 0, "never more than the rarity has, never nothing");
                int32_t const seed = Pack(entry, next);
                Rolled const back = Roll(entry, seed);
                Check(IsCode(seed) && IsSeed(entry, seed) && !std::memcmp(&back, &next, sizeof(Rolled)), "an orb's number there and back");
                if (next.prefixCount + next.suffixCount)
                {
                    Rolled const ember = Reroll(entry, next, dice.Below(next.prefixCount + next.suffixCount), dice);
                    Check(Pack(entry, ember) != 0 && ember.prefixCount == next.prefixCount && ember.suffixCount == next.suffixCount, "an ember after an orb");
                }
                item = next;
            }
        }
    std::printf("orbs: %ld added, %ld removed, %ld could do nothing\n", added, removed, stuck);
    Check(!IsSeed(EntryOf(0, 5, WHITE), int32_t(FIRST_CODE)), "a white one has nothing to reroll");

    // Every orb on every kind of piece in every rarity, with each number of modifiers: where it is not refused it does what its
    // text says, and what comes out is a piece the realm and the client read back the same
    {
        auto keeps = [](Rolled const& less, Rolled const& more)
        {
            Taken const all = TakenOf(more, true, true);
            for (int i = 0; i < less.prefixCount; ++i)
                if (!all.prefix[less.prefixes[i]]) return false;
            for (int i = 0; i < less.suffixCount; ++i)
                if (!all.suffix[less.suffixes[i]]) return false;
            return true;
        };
        long used[ORB_COUNT] = {}, refused[ORB_COUNT] = {}, vaal[5] = {}, chance[RARITY_COUNT] = {};
        for (uint32_t kind = 0; kind < KIND_COUNT; ++kind)
            for (uint32_t rarity = WHITE; rarity < RARITY_COUNT; ++rarity)
                for (uint32_t n = 0; n < 1200; ++n)
                {
                    uint32_t const entry = EntryOf(kind, dice.Below(BAND_COUNT), rarity);
                    int32_t seed = 1 + int32_t(dice.Below(MAX_SEED));
                    for (uint32_t less = rarity ? dice.Below(2 * rarity) : 0; less; --less)
                        if (Rolled const r = Roll(entry, seed); r.prefixCount + r.suffixCount > 1)
                            seed = Pack(entry, RemoveOne(r, dice));
                    Rolled const old = Roll(entry, seed);
                    int const had = old.prefixCount + old.suffixCount;
                    Orb const orb = Orb(dice.Below(ORB_COUNT));
                    Check(Refusal(FIRST_ORB + orb, entry, seed, CORRUPTED) && Refusal(FIRST_ORB + orb, entry, seed, MIRROR_IMAGE)
                        && Refusal(EMBER, entry, seed, CORRUPTED) && Refusal(FIRST_ORB + orb, 2828, seed, 0), "locked pieces and other items");
                    Check((Refusal(EMBER, entry, seed, 0) != nullptr) == !had, "the ember wants a modifier");
                    if (Refusal(FIRST_ORB + orb, entry, seed, 0))
                    {
                        ++refused[orb];
                        continue;
                    }
                    ++used[orb];
                    uint32_t next = entry;
                    int32_t after = seed;
                    Change(orb, next, after, dice);
                    Rolled const now = Roll(next, after);
                    int const has = now.prefixCount + now.suffixCount, step = int(RarityOf(next)) - int(rarity);
                    Check(KindOf(next) == KindOf(entry) && BandOf(next) == BandOf(entry) && IsRolled(next), "the same kind and level");
                    Check(IsSeed(next, after) && now.prefixCount <= RarityOf(next) && now.suffixCount <= RarityOf(next) && (has > 0) == (RarityOf(next) != WHITE), "a piece that can be");
                    std::set<int> rows;
                    for (int i = 0; i < now.prefixCount; ++i)
                        Check(rows.insert(now.prefixes[i]).second && Fits(PrefixAt(now.prefixes[i]).needs, KindAt(kind).hold), "its prefixes fit, each once");
                    for (int i = 0; i < now.suffixCount; ++i)
                        Check(rows.insert(1000 + now.suffixes[i]).second, "its suffixes, each once");
                    bool const same = SameModifiers(old, now);
                    if (orb == REFORGING || orb == ALTERATION || orb == CHAOS || orb == ASCENSION || orb == TRANSMUTATION || orb == ALCHEMY || orb == CHANCE)
                        Check(AllHelp(next, now), "a piece made anew with what helps nobody");
                    switch (orb)
                    {
                        case REFORGING:     Check(!step && !same, "reforging"); break;
                        case ASCENSION:     Check(step == 1, "ascension"); break;
                        case TRANSMUTATION: Check(rarity == WHITE && step == GREEN, "transmutation"); break;
                        case ALCHEMY:       Check(rarity == WHITE && step == BLUE, "alchemy"); break;
                        case CHANCE:        Check(rarity == WHITE && step >= GREEN, "chance"); ++chance[RarityOf(next)]; break;
                        case AUGMENTATION:  Check(rarity == GREEN && !step && has == had + 1 && keeps(old, now), "augmentation"); break;
                        case ALTERATION:    Check(rarity == GREEN && !step && !same, "alteration"); break;
                        case REGAL:         Check(rarity == GREEN && step == 1 && has == had + 1 && keeps(old, now), "regal"); break;
                        case CHAOS:         Check(rarity >= BLUE && !step && !same, "chaos"); break;
                        case EXALTED:       Check(rarity >= BLUE && !step && has == had + 1 && keeps(old, now), "exalted"); break;
                        case ANNULMENT:     Check(!step && has == had - 1 && has && keeps(now, old), "annulment"); break;
                        case SCOURING:      Check(RarityOf(next) == WHITE && !has, "scouring"); break;
                        case VAAL:
                            Check(step == 0 || step == 1, "vaal");
                            if (step) Check(has == had + 1 && keeps(old, now), "vaal: a rarity up keeps what was there");
                            Check(RarityOf(next) != ORANGE || rarity == ORANGE, "vaal makes nothing legendary");
                            if (rarity < PURPLE) ++vaal[step ? 3 : same ? 0 : 1];
                            break;
                        case MIRROR:        Check(next == entry && after == seed, "the mirror changes nothing"); break;
                        default:            Check(!step && !same, "one side"); break;
                    }
                }
        for (uint8_t orb = 0; orb < ORB_COUNT; ++orb)
            Check(used[orb] > 500 && (refused[orb] > 0), "every orb used and refused");
        double const all = vaal[0] + vaal[1] + vaal[3], lucky = chance[GREEN] + chance[BLUE] + chance[PURPLE] + chance[ORANGE];
        std::printf("vaal: %.1f%% nothing, %.1f%% changed, %.1f%% a rarity up; chance: %.1f%% green, %.1f%% blue, %.1f%% purple, %.1f%% orange\n",
            100 * vaal[0] / all, 100 * vaal[1] / all, 100 * vaal[3] / all, 100 * chance[GREEN] / lucky, 100 * chance[BLUE] / lucky, 100 * chance[PURPLE] / lucky, 100 * chance[ORANGE] / lucky);
        Check(std::fabs(100 * vaal[0] / all - 25) < 3 && std::fabs(100 * vaal[3] / all - 25) < 3, "vaal's four ends");
        {
            long made[RARITY_COUNT] = {};
            for (int i = 0; i < 1000000; ++i)
            {
                uint32_t entry = EntryOf(0, 11, WHITE);
                int32_t seed = 1;
                Change(CHANCE, entry, seed, dice);
                ++made[RarityOf(entry)];
            }
            double const want[RARITY_COUNT] = { 0, 320 / 575.0, 213 / 575.0, 40 / 575.0, 2 / 575.0 };
            for (int r = 0; r < RARITY_COUNT; ++r)
                Check(std::fabs(made[r] / 1e6 - want[r]) < 0.002 && (made[r] > 0) == (r != WHITE), "the Orb of Chance has the shares of what drops");
        }

        // Path of Exile's rarity: each as often as its share, none of the quest orbs, and the order of the table
        long drops[ORB_COUNT] = {};
        long const picks = 20000000;
        double weights = 0;
        for (uint8_t orb = 0; orb < ORB_COUNT; ++orb) weights += OrbWeight(orb);
        // as the realm does it: new dice for every drop
        for (long i = 0; i < picks; ++i)
        {
            Dice fresh((uint64_t(dice.Below(0xFFFFFFFFu)) << 32) | dice.Below(0xFFFFFFFFu));
            ++drops[PickOrb(fresh)];
        }
        for (uint8_t orb = 0; orb < ORB_COUNT; ++orb)
        {
            double const want = double(picks) * OrbWeight(orb) / weights;
            Check(OrbWeight(orb) ? std::fabs(drops[orb] - want) < 5 * std::sqrt(want) : !drops[orb], "an orb's share of the drops");
            if (OrbWeight(orb)) std::printf("   orb %2u: %8.4f%%, one in %.1f (%ld of %ld)\n", orb, 100 * OrbWeight(orb) / weights, weights / OrbWeight(orb), drops[orb], picks);
        }
    }
    std::printf("%ld rerolls, %ld of them the same modifier at another strength\n", rerolls, strengths);

    // Each modifier has the share it has on a new item: a blue two-handed axe that lost one of its two prefixes
    {
        uint32_t const entry = EntryOf(43, 11, BLUE);
        Rolled axe;
        axe.prefixCount = 2; axe.suffixCount = 1;
        axe.prefixes[0] = 0; axe.prefixes[1] = 15;          // Crushing, Swift
        int const tries = 200000;
        int triple = 0, held = 0, swift = 0;
        for (int i = 0; i < tries; ++i)
        {
            Rolled const r = Reroll(entry, axe, 0, dice);
            uint32_t const at = r.prefixes[0] == 15 && !r.triple[0] ? 1 : 0;
            triple += r.triple[at]; held += r.prefixes[at] < HELD_PREFIXES; swift += r.prefixes[at] == 15;
        }
        // 9 held rows left (Crushing went), 19 general ones, 4 at 300%
        Check(std::fabs(100.0 * triple / tries - 100.0 * 4 / 32) < 0.4 && std::fabs(100.0 * held / tries - 100.0 * 9 / 32) < 0.4 && !swift, "the shares of a reroll");
    }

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
