/*
 * Centurion: rolled gear (Nick's random loot) and monster rarity, the part the server and the Mados client share.
 *
 * THIS FILE IS THE SAME, BYTE FOR BYTE, IN BOTH REPOSITORIES:
 *   tc-lplus          src/server/game/Miscellaneous/RolledGearTable.h
 *   centurion-mados   WoW/Source/Object/RolledGearTable.h
 * clientedits/mados/test_rolled_gear.py compares the two copies and checks the numbers.
 *
 * An item is two numbers the game already carries everywhere (bags, links, loot rolls, mail, auctions):
 *   its entry                300000 + kind * 100 + band * 5 + rarity
 *   its random property id   1..32767, the seed; or, once a modifier was rerolled, all 32 bits: the modifiers themselves
 * Both sides work out the same modifiers from them, so nothing else is stored or sent. For the same reason a change of
 * the ORDER or NUMBER of rows below, or of Roll(), changes the items people already own. Changing a value does too, on
 * purpose: that is how the system is balanced. What may be DRAWN for a new piece (Helps() and below) changes nothing anybody
 * owns: Roll() reads every number as it always did.
 */

#ifndef CENTURION_ROLLED_GEAR_TABLE_H
#define CENTURION_ROLLED_GEAR_TABLE_H

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace RolledGear
{
    enum : uint32_t
    {
        FIRST_ENTRY = 300000,
        KIND_COUNT  = 52,
        BAND_COUNT  = 18,
        BAND_STEP   = 5,
        MAX_SEED    = 32767,
        FIRST_CODE  = 65536,        // from here on the number is no seed but a list of modifiers, see Pack()
        EMBER       = 305900,       // the item that rerolls one modifier
        FIRST_ORB   = 305901        // the orbs, in the order of the enum Orb
    };

    enum Orb : uint8_t
    {
        // from quests
        REFORGING, ASCENSION, ALL_PREFIXES_ANEW, ALL_SUFFIXES_ANEW, ONE_PREFIX, ONE_SUFFIX,
        // Path of Exile's, from creatures and chests
        TRANSMUTATION, AUGMENTATION, ALTERATION, ALCHEMY, CHANCE, REGAL, CHAOS, EXALTED, ANNULMENT, SCOURING, VAAL, MIRROR,
        ORB_COUNT
    };

    // Bits of an item's flags (ITEM_FIELD_FLAGS) that the game leaves unused: nothing changes such an item any more. The
    // database keeps 24 bits of them (item_instance.flags is a MEDIUMINT): with a higher one the character is not saved at all.
    enum Lock : uint32_t { CORRUPTED = 0x00400000, MIRROR_IMAGE = 0x00800000 };
    static_assert((CORRUPTED | MIRROR_IMAGE) < (1u << 24), "item_instance.flags cannot hold it");

    // What players call it: the line under an item's name.
    inline constexpr char GEAR_NAME[] = "Wildforged";

    enum Rarity : uint8_t { WHITE, GREEN, BLUE, PURPLE, ORANGE, RARITY_COUNT };

    enum Stat : uint8_t
    {
        STR, AGI, STA, INT_, SPI,
        FIRE, HOLY, FROST, SHADOW, NATURE, SPELL_POWER, HEALING,
        RUN_SPEED, MOUNT_SPEED,
        MELEE_CRIT, RANGED_CRIT, SPELL_CRIT, ALL_CRIT,
        MELEE_HASTE, RANGED_HASTE, CAST_HASTE, ALL_HASTE,
        MELEE_DAMAGE, RANGED_DAMAGE, SPELL_DAMAGE, ALL_DAMAGE,
        PHYSICAL_TAKEN, SPELL_TAKEN, ALL_TAKEN,
        RESIST, DODGE, BLOCK, PARRY,
        DEBUFF_TAKEN, DEBUFF_DONE,
        DISARM, NO_WEAR, GOLD, LUCK,
        STAT_COUNT
    };

    // How a line reads on the tooltip; %s is the number.
    inline char const* StatText(uint8_t stat)
    {
        static char const* const text[STAT_COUNT] =
        {
            "+%s Strength", "+%s Agility", "+%s Stamina", "+%s Intellect", "+%s Spirit",
            "+%s Fire Spell Damage", "+%s Holy Spell Damage", "+%s Frost Spell Damage", "+%s Shadow Spell Damage",
            "+%s Nature Spell Damage", "+%s Spell Damage and Healing", "+%s Healing",
            "+%s%% run speed", "+%s%% mounted speed",
            "+%s%% melee critical strike chance", "+%s%% ranged critical strike chance",
            "+%s%% spell critical strike chance", "+%s%% critical strike chance",
            "+%s%% melee attack speed", "+%s%% ranged attack speed", "+%s%% casting speed", "+%s%% attack and casting speed",
            "+%s%% melee damage", "+%s%% ranged damage", "+%s%% spell damage", "+%s%% damage",
            "%s%% less physical damage taken", "%s%% less spell damage taken", "%s%% less damage taken",
            "+%s%% chance to resist spells", "+%s%% chance to dodge", "+%s%% chance to block", "+%s%% chance to parry",
            "Debuffs on you last %s%% less time", "Your debuffs last %s%% longer",
            "Disarms on you last %s%% less time", "Never loses durability", "+%s%% gold from loot",
            "Items you loot roll for rarity %s more time"
        };
        return stat < STAT_COUNT ? text[stat] : "";
    }

    // ---- what kinds of item there are ----

    enum Hold : uint8_t { WORN, MELEE_1H, MELEE_2H, RANGED, SHIELD, OFF_HAND };

    struct Kind
    {
        uint8_t itemClass;
        uint8_t subClass;
        uint8_t inventoryType;
        uint8_t hold;
        char const* noun;       // what an orange item's made-up name ends in
    };

    inline Kind const& KindAt(uint32_t kind)
    {
        static Kind const kinds[KIND_COUNT] =
        {
            { 4, 1,  1, WORN, "Hood" },    { 4, 1,  3, WORN, "Mantle" },   { 4, 1,  5, WORN, "Vestment" }, { 4, 1,  9, WORN, "Cuffs" },
            { 4, 1, 10, WORN, "Gloves" },  { 4, 1,  6, WORN, "Sash" },     { 4, 1,  7, WORN, "Leggings" }, { 4, 1,  8, WORN, "Slippers" },
            { 4, 2,  1, WORN, "Cowl" },    { 4, 2,  3, WORN, "Shoulders" },{ 4, 2,  5, WORN, "Tunic" },    { 4, 2,  9, WORN, "Bracers" },
            { 4, 2, 10, WORN, "Grips" },   { 4, 2,  6, WORN, "Belt" },     { 4, 2,  7, WORN, "Breeches" }, { 4, 2,  8, WORN, "Boots" },
            { 4, 3,  1, WORN, "Coif" },    { 4, 3,  3, WORN, "Spaulders" },{ 4, 3,  5, WORN, "Hauberk" },  { 4, 3,  9, WORN, "Wristguards" },
            { 4, 3, 10, WORN, "Gauntlets" },{ 4, 3, 6, WORN, "Girdle" },   { 4, 3,  7, WORN, "Legguards" },{ 4, 3,  8, WORN, "Treads" },
            { 4, 4,  1, WORN, "Helm" },    { 4, 4,  3, WORN, "Pauldrons" },{ 4, 4,  5, WORN, "Breastplate" },{ 4, 4, 9, WORN, "Vambraces" },
            { 4, 4, 10, WORN, "Fists" },   { 4, 4,  6, WORN, "Waistguard" },{ 4, 4, 7, WORN, "Legplates" },{ 4, 4,  8, WORN, "Greaves" },
            { 4, 1, 16, WORN, "Cloak" },   { 4, 0,  2, WORN, "Pendant" },  { 4, 0, 11, WORN, "Band" },     { 4, 0, 12, WORN, "Charm" },
            { 4, 6, 14, SHIELD, "Bulwark" },{ 4, 0, 23, OFF_HAND, "Orb" },
            { 2, 15, 13, MELEE_1H, "Fang" },{ 2, 13, 13, MELEE_1H, "Claw" },{ 2, 0, 13, MELEE_1H, "Hatchet" },{ 2, 4, 13, MELEE_1H, "Gavel" },
            { 2, 7, 13, MELEE_1H, "Blade" },
            { 2, 1, 17, MELEE_2H, "Cleaver" },{ 2, 5, 17, MELEE_2H, "Maul" },{ 2, 6, 17, MELEE_2H, "Glaive" },{ 2, 8, 17, MELEE_2H, "Greatsword" },
            { 2, 10, 17, MELEE_2H, "Stave" },
            { 2, 2, 15, RANGED, "Longbow" },{ 2, 3, 26, RANGED, "Rifle" },{ 2, 18, 26, RANGED, "Arbalest" },{ 2, 19, 26, RANGED, "Wand" }
        };
        return kinds[kind < KIND_COUNT ? kind : 0];
    }

    inline uint32_t EntryOf(uint32_t kind, uint32_t band, uint32_t rarity) { return FIRST_ENTRY + kind * 100 + band * BAND_STEP + rarity; }
    inline uint32_t KindOf(uint32_t entry)      { return (entry - FIRST_ENTRY) / 100; }
    inline uint32_t BandOf(uint32_t entry)      { return (entry - FIRST_ENTRY) % 100 / 5; }
    inline uint8_t RarityOf(uint32_t entry)     { return uint8_t((entry - FIRST_ENTRY) % 5); }
    inline uint32_t ItemLevelOf(uint32_t entry) { return (BandOf(entry) + 1) * BAND_STEP; }
    inline bool IsRolled(uint32_t entry)
    {
        return entry >= FIRST_ENTRY && entry < FIRST_ENTRY + KIND_COUNT * 100 && BandOf(entry) < BAND_COUNT;
    }

    // ---- Nick's tables: values at item level 100 ----

    enum Needs : uint8_t { ANY, NEEDS_MELEE, NEEDS_RANGED, NEEDS_NOT_RANGED, NEEDS_SHIELD_OR_OFF_HAND, NEEDS_SHIELD, NEEDS_WEAPON, NEEDS_DURABILITY };

    struct Prefix
    {
        char const* name;
        uint8_t stat;
        float value;
        bool scales;
        uint8_t needs;
    };

    enum : uint32_t { HELD_PREFIXES = 15, TRIPLE_ROW = 10, TRIPLE_ROWS = 4, ALL_PREFIXES = 21, PREFIX_COUNT = HELD_PREFIXES + ALL_PREFIXES, SUFFIX_COUNT = 23 };

    // The ones for items held in hands first, as names list them first.
    inline Prefix const& PrefixAt(uint32_t row)
    {
        static Prefix const prefixes[PREFIX_COUNT] =
        {
            { "Crushing",      MELEE_DAMAGE,   20.0f, true,  NEEDS_MELEE },
            { "Striking",      RANGED_DAMAGE,  20.0f, true,  NEEDS_RANGED },
            { "Blazing",       SPELL_DAMAGE,   20.0f, true,  NEEDS_NOT_RANGED },
            { "Eternal",       ALL_TAKEN,      10.0f, true,  NEEDS_SHIELD_OR_OFF_HAND },
            { "Vivacious",     MELEE_HASTE,    30.0f, true,  NEEDS_MELEE },
            { "Reloading",     RANGED_HASTE,   30.0f, true,  NEEDS_RANGED },
            { "Gibbering",     CAST_HASTE,     30.0f, true,  NEEDS_NOT_RANGED },
            { "Glorious",      MELEE_CRIT,     20.0f, true,  NEEDS_MELEE },
            { "Assassinating", RANGED_CRIT,    20.0f, true,  NEEDS_RANGED },
            { "Disturbing",    SPELL_CRIT,     20.0f, true,  NEEDS_NOT_RANGED },
            { "Solid",         BLOCK,          10.0f, true,  NEEDS_SHIELD },
            { "Parrying",      PARRY,          10.0f, true,  NEEDS_MELEE },
            // Nick: cannot be disarmed. The realm's rule (2026-10-31) is that gear never makes anyone immune to disarms, it halves them.
            { "Iron",          DISARM,         50.0f, false, NEEDS_MELEE },
            { "Golden",        GOLD,           50.0f, false, NEEDS_WEAPON },
            { "Lucky",         LUCK,            1.0f, false, NEEDS_WEAPON },

            { "Swift",         RUN_SPEED,       2.0f, true,  ANY },
            { "Slicing",       MELEE_CRIT,      2.0f, true,  ANY },
            { "Detonating",    SPELL_CRIT,      2.0f, true,  ANY },
            { "Precise",       RANGED_CRIT,     2.0f, true,  ANY },
            { "Critical",      ALL_CRIT,        1.5f, true,  ANY },
            { "Dueling",       MELEE_HASTE,     3.0f, true,  ANY },
            { "Chattering",    CAST_HASTE,      3.0f, true,  ANY },
            { "Quickdraw",     RANGED_HASTE,    3.0f, true,  ANY },
            { "Hasted",        ALL_HASTE,       2.0f, true,  ANY },
            { "Heavy",         MELEE_DAMAGE,    2.0f, true,  ANY },
            { "Sorcerous",     SPELL_DAMAGE,    2.0f, true,  ANY },
            { "Pinpoint",      RANGED_DAMAGE,   2.0f, true,  ANY },
            { "Brutal",        ALL_DAMAGE,      1.5f, true,  ANY },
            { "Mercurial",     DEBUFF_TAKEN,    4.0f, true,  ANY },
            { "Galloping",     MOUNT_SPEED,     4.0f, true,  ANY },
            { "Defensive",     PHYSICAL_TAKEN,  4.0f, true,  ANY },
            { "Warding",       SPELL_TAKEN,     4.0f, true,  ANY },
            { "Wicked",        RESIST,          2.0f, true,  ANY },
            { "Evasive",       DODGE,           2.0f, true,  ANY },
            { "Hexing",        DEBUFF_DONE,     3.0f, true,  ANY },
            // Nick: cannot lose durability. Nothing on this realm has any, so the line would be a wasted one: it never rolls.
            { "Pristine",      NO_WEAR,         1.0f, false, NEEDS_DURABILITY }
        };
        return prefixes[row < PREFIX_COUNT ? row : 0];
    }

    struct Suffix
    {
        char const* name;
        float value;
        uint8_t stats[5];
        uint8_t count;
    };

    inline Suffix const& SuffixAt(uint32_t row)
    {
        static Suffix const suffixes[SUFFIX_COUNT] =
        {
            { "Strength",      20.0f, { STR }, 1 },      { "Agility",      20.0f, { AGI }, 1 },      { "Stamina",     20.0f, { STA }, 1 },
            { "Intelligence",  20.0f, { INT_ }, 1 },     { "Spirit",       20.0f, { SPI }, 1 },
            { "the Tiger",     12.0f, { STR, AGI }, 2 }, { "the Bear",     12.0f, { STR, STA }, 2 }, { "the Gorilla", 12.0f, { STR, INT_ }, 2 },
            { "the Boar",      12.0f, { STR, SPI }, 2 }, { "the Monkey",   12.0f, { AGI, STA }, 2 }, { "the Falcon",  12.0f, { AGI, INT_ }, 2 },
            { "the Wolf",      12.0f, { AGI, SPI }, 2 }, { "the Eagle",    12.0f, { STA, INT_ }, 2 },{ "the Whale",   12.0f, { STA, SPI }, 2 },
            { "the Owl",       12.0f, { INT_, SPI }, 2 },{ "the Rainbow",   7.0f, { STR, AGI, STA, INT_, SPI }, 5 },
            { "Inferno",       30.0f, { FIRE }, 1 },     { "Light",        30.0f, { HOLY }, 1 },     { "Rime",        30.0f, { FROST }, 1 },
            { "Death",         30.0f, { SHADOW }, 1 },   { "Storm",        30.0f, { NATURE }, 1 },
            { "the Channeler", 20.0f, { SPELL_POWER }, 1 },                                          { "the Mender",  40.0f, { HEALING }, 1 }
        };
        return suffixes[row < SUFFIX_COUNT ? row : 0];
    }

    // ---- the roll ----

    // splitmix64: the same numbers on every compiler, which <random>'s distributions do not promise
    struct Dice
    {
        uint64_t state;
        explicit Dice(uint64_t seed) : state(seed) { }
        uint32_t Below(uint32_t n)
        {
            state += 0x9E3779B97F4A7C15ull;
            uint64_t z = state;
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
            z ^= z >> 31;
            return n ? uint32_t((z >> 32) % n) : 0;
        }
    };

    inline bool Fits(uint8_t needs, uint8_t hold)
    {
        switch (needs)
        {
            case NEEDS_MELEE:              return hold == MELEE_1H || hold == MELEE_2H;
            case NEEDS_RANGED:             return hold == RANGED;
            case NEEDS_NOT_RANGED:         return hold != WORN && hold != RANGED;
            case NEEDS_SHIELD_OR_OFF_HAND: return hold == SHIELD || hold == OFF_HAND;
            case NEEDS_SHIELD:             return hold == SHIELD;
            case NEEDS_WEAPON:             return hold == MELEE_1H || hold == MELEE_2H || hold == RANGED;
            case NEEDS_DURABILITY:         return false;
            default:                       return true;
        }
    }

    // ---- what never helps ----
    //
    // The owner, 2026-12-31: a modifier that will never help anyone who wears such an item never rolls, like Holy damage on mail:
    // paladins wear plate and priests cloth. Each class counts for the armor it is meant to wear, not for all it could put on;
    // before level 40, where there is no plate, warriors and paladins wear mail and hunters and shamans leather.

    enum Class : uint32_t
    {
        WARRIOR = 1, PALADIN = 2, HUNTER = 4, ROGUE = 8, PRIEST = 16, SHAMAN = 32, MAGE = 64, WARLOCK = 128, DRUID = 256,
        EVERYBODY = 511, FIGHTERS = WARRIOR | PALADIN | HUNTER | ROGUE | SHAMAN | DRUID, WAND_USERS = PRIEST | MAGE | WARLOCK
    };

    inline uint32_t WearersOf(uint32_t entry)
    {
        Kind const& kind = KindAt(KindOf(entry));
        bool const noPlateYet = BandOf(entry) < 8;
        if (kind.itemClass == 4)
        {
            if (kind.inventoryType == 16)
                return EVERYBODY;                           // cloaks are cloth
            switch (kind.subClass)
            {
                case 1:  return WAND_USERS;
                case 2:  return ROGUE | DRUID | (noPlateYet ? HUNTER | SHAMAN : 0u);
                case 3:  return HUNTER | SHAMAN | (noPlateYet ? WARRIOR | PALADIN : 0u);
                case 4:  return WARRIOR | PALADIN;
                case 6:  return WARRIOR | PALADIN | SHAMAN;
                default: return EVERYBODY;                  // necklaces, rings, trinkets, orbs
            }
        }
        switch (kind.subClass)
        {
            case 0:                                                                                     // axes
            case 1:  return WARRIOR | PALADIN | HUNTER | SHAMAN;
            case 2: case 3: case 18: return WARRIOR | HUNTER | ROGUE;                                   // bows, guns, crossbows
            case 4:  return WARRIOR | PALADIN | ROGUE | PRIEST | SHAMAN | DRUID;                        // maces
            case 5:  return WARRIOR | PALADIN | SHAMAN | DRUID;
            case 6:                                                                                     // polearms, two-handed swords
            case 8:  return WARRIOR | PALADIN | HUNTER;
            case 7:  return WARRIOR | PALADIN | HUNTER | ROGUE | MAGE | WARLOCK;                        // swords
            case 10: return WARRIOR | HUNTER | PRIEST | SHAMAN | MAGE | WARLOCK | DRUID;                // staves
            case 13: return WARRIOR | HUNTER | ROGUE | SHAMAN | DRUID;                                  // fist weapons
            case 15: return EVERYBODY & ~uint32_t(PALADIN);                                             // daggers
            case 19: return WAND_USERS;
            default: return EVERYBODY;
        }
    }

    // Who has a use for a stat, by the spells of this realm (its Spell.dbc and spell_bonus_data).
    inline uint32_t UsersOf(uint8_t stat)
    {
        switch (stat)
        {
            case STR:
            case MELEE_CRIT: case MELEE_HASTE: case MELEE_DAMAGE:
                return FIGHTERS;
            case RANGED_CRIT: case RANGED_DAMAGE:
                return HUNTER;                              // a wand's shots are spells to the game
            case RANGED_HASTE:
                return HUNTER | WAND_USERS;                 // but they do come faster
            case FIRE:   return HUNTER | SHAMAN | MAGE | WARLOCK;       // hunters: traps
            case HOLY:   return PALADIN | PRIEST;
            case FROST:  return SHAMAN | MAGE;
            case SHADOW: return PRIEST | WARLOCK;
            case NATURE: return HUNTER | ROGUE | SHAMAN | DRUID;        // hunters: stings; rogues: poisons
            case HEALING: return PALADIN | HUNTER | PRIEST | SHAMAN | DRUID;    // hunters: Mend Pet
            case SPELL_POWER:                                           // hunters: Arcane Shot; rogues: poisons
            case SPELL_CRIT: case SPELL_DAMAGE:                         // hunters: traps; rogues: poisons
                return EVERYBODY & ~uint32_t(WARRIOR);
            case CAST_HASTE:
                return PALADIN | PRIEST | SHAMAN | MAGE | WARLOCK | DRUID;
            default:
                return EVERYBODY;
        }
    }

    inline bool Helps(uint32_t entry, uint8_t stat)      { return (WearersOf(entry) & UsersOf(stat)) != 0; }
    inline bool PrefixHelps(uint32_t entry, uint32_t row) { return Helps(entry, PrefixAt(row).stat); }
    inline bool SuffixHelps(uint32_t entry, uint32_t row)
    {
        Suffix const& suffix = SuffixAt(row);
        for (uint32_t i = 0; i < suffix.count; ++i)
            if (Helps(entry, suffix.stats[i]))
                return true;                                // one of "the Gorilla"'s two is enough
        return false;
    }

    struct Rolled
    {
        uint8_t prefixCount = 0;
        uint8_t suffixCount = 0;
        uint8_t prefixes[4] = { };      // in the order of the name
        bool    triple[4] = { };        // one of the "300% its value" rows
        uint8_t suffixes[4] = { };
    };

    // What an item has, by row.
    struct Taken
    {
        bool prefix[PREFIX_COUNT] = { };
        bool triple[PREFIX_COUNT] = { };
        bool suffix[SUFFIX_COUNT] = { };
    };

    // One more prefix. Every row that fits and is not on the item yet has the same chance; a weapon has Nick's four extra
    // rows, each of them any row of the general table at 300%. A new modifier has to help on this entry; without one, as Roll()
    // reads a seed, every row counts.
    inline void DrawPrefix(Dice& dice, uint8_t hold, Taken& taken, uint32_t entry = 0)
    {
        uint8_t rows[PREFIX_COUNT];
        uint32_t count = 0;
        for (uint32_t row = 0; row < PREFIX_COUNT; ++row)
            if (!taken.prefix[row] && Fits(PrefixAt(row).needs, hold) && (!entry || PrefixHelps(entry, row)))
                rows[count++] = uint8_t(row);

        uint32_t const pick = dice.Below(count + (Fits(NEEDS_WEAPON, hold) ? uint32_t(TRIPLE_ROWS) : 0u));
        if (pick < count)
        {
            taken.prefix[rows[pick]] = true;
            return;
        }
        count = 0;
        for (uint32_t row = HELD_PREFIXES; row < PREFIX_COUNT; ++row)
            if (!taken.prefix[row] && PrefixAt(row).needs == ANY && (!entry || PrefixHelps(entry, row)))
                rows[count++] = uint8_t(row);
        uint8_t const row = rows[dice.Below(count)];
        taken.prefix[row] = taken.triple[row] = true;
    }

    // One more suffix, every one that is not on the item yet with the same chance. The entry as for a prefix.
    inline void DrawSuffix(Dice& dice, Taken& taken, uint32_t entry = 0)
    {
        auto can = [&](uint32_t row) { return !taken.suffix[row] && (!entry || SuffixHelps(entry, row)); };
        uint32_t left = 0;
        for (uint32_t row = 0; row < SUFFIX_COUNT; ++row)
            left += can(row);
        uint32_t pick = dice.Below(left);
        for (uint32_t row = 0; row < SUFFIX_COUNT; ++row)
            if (can(row) && pick-- == 0)
            {
                taken.suffix[row] = true;
                return;
            }
    }

    // The order of the name: the rows for held items, the tripled ones (their place in Nick's table), the general ones.
    inline Rolled InOrder(Taken const& taken)
    {
        Rolled out;
        for (uint32_t pass = 0; pass < 4; ++pass)
        {
            uint32_t const from = pass == 0 ? 0 : pass == 2 ? uint32_t(TRIPLE_ROW) : uint32_t(HELD_PREFIXES);
            uint32_t const to   = pass == 0 ? uint32_t(TRIPLE_ROW) : pass == 2 ? uint32_t(HELD_PREFIXES) : uint32_t(PREFIX_COUNT);
            for (uint32_t row = from; row < to; ++row)
                if (taken.prefix[row] && (pass == 1 ? taken.triple[row] : !taken.triple[row]) && out.prefixCount < 4)
                {
                    out.prefixes[out.prefixCount] = uint8_t(row);
                    out.triple[out.prefixCount++] = taken.triple[row];
                }
        }
        for (uint32_t row = 0; row < SUFFIX_COUNT; ++row)
            if (taken.suffix[row] && out.suffixCount < 4)
                out.suffixes[out.suffixCount++] = uint8_t(row);
        return out;
    }

    // ---- a rerolled item: its modifiers as one number ----
    //
    // The modifiers of an item with a seed follow from the seed. Once one of them was rerolled no seed gives the others and
    // the new one, so the number lists them: FIRST_CODE + the place of this set among all the sets an item of this kind and
    // rarity can have. The biggest, an orange weapon for melee, has 2,620,725,800 of them, which is why the number needs all
    // 32 bits and reads as a negative one half of the time.

    // n over k, for the few items of a set
    inline uint32_t Choose(uint32_t n, uint32_t k)
    {
        uint64_t out = 1;
        for (uint32_t i = 0; i < k; ++i)
            out = out * (n >= i ? n - i : 0) / (i + 1);
        return uint32_t(out);
    }

    // The place of a set of k different numbers, lowest first, among all such sets; and back.
    inline uint32_t RankOf(uint8_t const* sorted, uint32_t k)
    {
        uint32_t rank = 0;
        for (uint32_t i = 0; i < k; ++i)
            rank += Choose(sorted[i], i + 1);
        return rank;
    }
    inline void SetAt(uint32_t rank, uint32_t k, uint32_t n, uint8_t* sorted)
    {
        for (uint32_t i = k; i-- > 0;)
        {
            while (n > 0 && Choose(n - 1, i + 1) > rank)
                --n;
            sorted[i] = uint8_t(n ? --n : 0);
            rank -= Choose(sorted[i], i + 1);
        }
    }

    // The prefixes this kind of item can have: the rows that fit, then, on weapons, the general rows at 300%.
    struct Options
    {
        uint32_t count = 0;
        uint8_t row[PREFIX_COUNT + ALL_PREFIXES] = { };
        bool triple[PREFIX_COUNT + ALL_PREFIXES] = { };
        explicit Options(uint8_t hold)
        {
            for (uint32_t i = 0; i < PREFIX_COUNT; ++i)
                if (Fits(PrefixAt(i).needs, hold))
                    row[count++] = uint8_t(i);
            if (Fits(NEEDS_WEAPON, hold))
                for (uint32_t i = HELD_PREFIXES; i < PREFIX_COUNT; ++i)
                    if (PrefixAt(i).needs == ANY)
                    {
                        triple[count] = true;
                        row[count++] = uint8_t(i);
                    }
        }
    };

    // Nick's three ways to have the modifiers of a rarity come first: one more prefix and suffix than the rarity below, or only
    // one of them. The others only orbs make, by adding and removing: any number of each up to the rarity's, but not none at all.
    // They stand behind the three, so the numbers of the three are what they were before there were orbs.
    struct Shape { uint32_t prefixes, suffixes; };
    inline uint32_t ShapesOf(uint32_t tier) { return (tier + 1) * (tier + 1) - 1; }
    inline Shape ShapeAt(uint32_t shape, uint32_t tier)
    {
        if (shape < 3)
            return Shape{ tier - (shape == 2 ? 1 : 0), tier - (shape == 1 ? 1 : 0) };
        uint32_t at = 3;
        for (uint32_t prefixes = 0; prefixes <= tier; ++prefixes)
            for (uint32_t suffixes = 0; suffixes <= tier; ++suffixes)
            {
                uint32_t const all = prefixes + suffixes;
                if (all && all + 1 < 2 * tier && at++ == shape)     // two less than the most, or fewer: not one of the three
                    return Shape{ prefixes, suffixes };
            }
        return Shape{ 0, 0 };
    }

    inline bool IsCode(int32_t seed) { return uint32_t(seed) >= FIRST_CODE; }

    inline int32_t Pack(uint32_t entry, Rolled const& rolled)
    {
        uint32_t const tier = RarityOf(entry);
        Options const options(KindAt(KindOf(entry)).hold);
        uint8_t chosen[4] = { };
        uint32_t found = 0;
        for (uint32_t i = 0; i < options.count; ++i)
            for (uint32_t j = 0; j < rolled.prefixCount; ++j)
                if (options.row[i] == rolled.prefixes[j] && options.triple[i] == rolled.triple[j] && found < 4)
                    chosen[found++] = uint8_t(i);

        uint32_t code = FIRST_CODE;
        for (uint32_t shape = 0; shape < ShapesOf(tier); ++shape)
        {
            uint32_t const prefixes = ShapeAt(shape, tier).prefixes, suffixes = ShapeAt(shape, tier).suffixes;
            if (prefixes == rolled.prefixCount && suffixes == rolled.suffixCount && found == prefixes)
                return int32_t(code + RankOf(chosen, prefixes) * Choose(SUFFIX_COUNT, suffixes) + RankOf(rolled.suffixes, suffixes));
            code += Choose(options.count, prefixes) * Choose(SUFFIX_COUNT, suffixes);
        }
        return 0;
    }

    // Nothing for a number that is no set of modifiers this item can have.
    inline Rolled Unpack(uint32_t entry, int32_t seed)
    {
        uint32_t const tier = RarityOf(entry);
        if (tier == WHITE || !IsCode(seed))
            return Rolled();

        Options const options(KindAt(KindOf(entry)).hold);
        uint32_t code = uint32_t(seed) - FIRST_CODE;
        for (uint32_t shape = 0; shape < ShapesOf(tier); ++shape)
        {
            uint32_t const prefixes = ShapeAt(shape, tier).prefixes, suffixes = ShapeAt(shape, tier).suffixes;
            uint32_t const suffixSets = Choose(SUFFIX_COUNT, suffixes), sets = Choose(options.count, prefixes) * suffixSets;
            if (code >= sets)
            {
                code -= sets;
                continue;
            }

            Taken taken;
            uint8_t chosen[4] = { };
            SetAt(code / suffixSets, prefixes, options.count, chosen);
            for (uint32_t i = 0; i < prefixes; ++i)
            {
                uint8_t const row = options.row[chosen[i]];
                if (taken.prefix[row])
                    return Rolled();                        // the same one twice, plain and at 300%
                taken.prefix[row] = true;
                taken.triple[row] = options.triple[chosen[i]];
            }
            SetAt(code % suffixSets, suffixes, SUFFIX_COUNT, chosen);
            for (uint32_t i = 0; i < suffixes; ++i)
                taken.suffix[chosen[i]] = true;
            return InOrder(taken);
        }
        return Rolled();
    }

    inline Rolled Roll(uint32_t entry, int32_t seed)
    {
        if (!IsRolled(entry) || !seed)
            return Rolled();
        if (IsCode(seed))
            return Unpack(entry, seed);

        uint32_t const tier = RarityOf(entry);
        if (tier == WHITE)
            return Rolled();

        Dice dice((uint64_t(entry) << 32) ^ uint64_t(uint32_t(seed)));

        // 30% one more prefix, 30% one more suffix, 40% one more of both
        uint32_t const both = dice.Below(100);
        uint32_t const shape = both < 30 ? 1 : both < 60 ? 2 : 0;

        Taken taken;
        for (uint32_t i = 0; i < ShapeAt(shape, tier).prefixes; ++i)
            DrawPrefix(dice, KindAt(KindOf(entry)).hold, taken);
        for (uint32_t i = 0; i < ShapeAt(shape, tier).suffixes; ++i)
            DrawSuffix(dice, taken);
        return InOrder(taken);
    }

    inline bool AllHelp(uint32_t entry, Rolled const& rolled)
    {
        for (uint32_t i = 0; i < rolled.prefixCount; ++i)
            if (!PrefixHelps(entry, rolled.prefixes[i]))
                return false;
        for (uint32_t i = 0; i < rolled.suffixCount; ++i)
            if (!SuffixHelps(entry, rolled.suffixes[i]))
                return false;
        return true;
    }

    // The seed of a piece that was just found: one whose modifiers all help. The first draw says how many prefixes and suffixes
    // it has, or a piece with fewer of them, which passes more often, would become more common than Nick's table has it.
    inline int32_t NewSeedFor(uint32_t entry, Dice& dice)
    {
        int32_t const first = int32_t(1 + dice.Below(MAX_SEED));
        Rolled const wanted = Roll(entry, first);
        int32_t seed = first;
        for (uint32_t tries = 0; tries < 20000; ++tries)
        {
            Rolled const rolled = Roll(entry, seed);
            if (rolled.prefixCount == wanted.prefixCount && rolled.suffixCount == wanted.suffixCount && AllHelp(entry, rolled))
                return seed;
            seed = int32_t(1 + dice.Below(MAX_SEED));
        }
        return first;
    }

    // Is this a number such an item can have? What a link says is up to whoever wrote it.
    inline bool IsSeed(uint32_t entry, int32_t seed)
    {
        if (!IsCode(seed))
            return seed >= 0 && seed <= int32_t(MAX_SEED);
        Rolled const rolled = Unpack(entry, seed);
        return rolled.prefixCount || rolled.suffixCount;
    }

    // Takes one modifier away, the prefixes counted first, and draws another in its place by the rules of a new item: a prefix
    // for a prefix and a suffix for a suffix, so their numbers stay what Nick's table allows; one that fits the item and is not
    // on it. It is never the one that was taken away, but on a weapon it may be the same one at another strength.
    inline Rolled Reroll(uint32_t entry, Rolled const& from, uint32_t which, Dice& dice)
    {
        Taken rest;
        for (uint32_t i = 0; i < from.prefixCount; ++i)
            if (i != which)
            {
                rest.prefix[from.prefixes[i]] = true;
                rest.triple[from.prefixes[i]] = from.triple[i];
            }
        for (uint32_t i = 0; i < from.suffixCount; ++i)
            if (from.prefixCount + i != which)
                rest.suffix[from.suffixes[i]] = true;

        bool const prefix = which < from.prefixCount;
        uint8_t const old = prefix ? from.prefixes[which] : from.suffixes[which - from.prefixCount];
        for (;;)
        {
            Taken taken = rest;
            if (prefix)
                DrawPrefix(dice, KindAt(KindOf(entry)).hold, taken, entry);
            else
                DrawSuffix(dice, taken, entry);
            if (prefix ? !taken.prefix[old] || taken.triple[old] != from.triple[which] : !taken.suffix[old])
                return InOrder(taken);
        }
    }

    inline Taken TakenOf(Rolled const& rolled, bool prefixes, bool suffixes)
    {
        Taken taken;
        for (uint32_t i = 0; prefixes && i < rolled.prefixCount; ++i)
        {
            taken.prefix[rolled.prefixes[i]] = true;
            taken.triple[rolled.prefixes[i]] = rolled.triple[i];
        }
        for (uint32_t i = 0; suffixes && i < rolled.suffixCount; ++i)
            taken.suffix[rolled.suffixes[i]] = true;
        return taken;
    }

    inline bool SameModifiers(Rolled const& a, Rolled const& b)
    {
        bool same = a.prefixCount == b.prefixCount && a.suffixCount == b.suffixCount;
        for (uint32_t i = 0; same && i < a.prefixCount; ++i)
            same = a.prefixes[i] == b.prefixes[i] && a.triple[i] == b.triple[i];
        for (uint32_t i = 0; same && i < a.suffixCount; ++i)
            same = a.suffixes[i] == b.suffixes[i];
        return same;
    }

    // As many prefixes, or suffixes, as before, all drawn anew; the other side stays. Never just what it was.
    inline Rolled RerollSide(uint32_t entry, Rolled const& from, bool prefixes, Dice& dice)
    {
        uint32_t const count = prefixes ? from.prefixCount : from.suffixCount;
        for (;;)
        {
            Taken taken = TakenOf(from, !prefixes, prefixes);
            for (uint32_t i = 0; i < count; ++i)
                if (prefixes)
                    DrawPrefix(dice, KindAt(KindOf(entry)).hold, taken, entry);
                else
                    DrawSuffix(dice, taken, entry);
            Rolled const out = InOrder(taken);
            if (!count || !SameModifiers(out, from))
                return out;
        }
    }

    // A side can grow up to the most its rarity allows, and the last modifier of all is never taken away.
    inline bool CanAdd(uint32_t entry, Rolled const& from, bool prefixes) { return (prefixes ? from.prefixCount : from.suffixCount) < RarityOf(entry); }
    inline bool CanRemove(Rolled const& from, bool prefixes) { return (prefixes ? from.prefixCount : from.suffixCount) && from.prefixCount + from.suffixCount > 1; }

    // One more prefix, or suffix, or one less: heads or tails where both can be.
    inline Rolled AddOrRemove(uint32_t entry, Rolled const& from, bool prefixes, Dice& dice)
    {
        bool const add = CanAdd(entry, from, prefixes), remove = CanRemove(from, prefixes);
        if (!add && !remove)
            return from;
        Taken taken = TakenOf(from, true, true);
        if (add && (!remove || dice.Below(2)))
        {
            if (prefixes)
                DrawPrefix(dice, KindAt(KindOf(entry)).hold, taken, entry);
            else
                DrawSuffix(dice, taken, entry);
        }
        else if (prefixes)
        {
            uint8_t const row = from.prefixes[dice.Below(from.prefixCount)];
            taken.prefix[row] = taken.triple[row] = false;
        }
        else
            taken.suffix[from.suffixes[dice.Below(from.suffixCount)]] = false;
        return InOrder(taken);
    }

    // One more modifier, on either side that has room.
    inline Rolled AddOne(uint32_t entry, Rolled const& from, Dice& dice)
    {
        bool const prefix = CanAdd(entry, from, true), suffix = CanAdd(entry, from, false);
        if (!prefix && !suffix)
            return from;
        Taken taken = TakenOf(from, true, true);
        if (prefix && (!suffix || dice.Below(2)))
            DrawPrefix(dice, KindAt(KindOf(entry)).hold, taken, entry);
        else
            DrawSuffix(dice, taken, entry);
        return InOrder(taken);
    }

    // One less, any of them with the same chance; the last one stays.
    inline Rolled RemoveOne(Rolled const& from, Dice& dice)
    {
        uint32_t const count = from.prefixCount + from.suffixCount;
        if (count < 2)
            return from;
        uint32_t const which = dice.Below(count);
        Taken taken = TakenOf(from, true, true);
        if (which < from.prefixCount)
            taken.prefix[from.prefixes[which]] = taken.triple[from.prefixes[which]] = false;
        else
            taken.suffix[from.suffixes[which - from.prefixCount]] = false;
        return InOrder(taken);
    }

    // ---- the orbs ----

    // How often each one drops, against the others. They are Path of Exile's: the shares, in thousandths of a percent of all its
    // currency, of the table players made of their drops in 2014. Annulment came later and has the Exalted Orb's. The six that
    // quests give do not drop.
    inline uint32_t OrbWeight(uint8_t orb)
    {
        switch (orb)
        {
            case TRANSMUTATION: return 20831;
            case AUGMENTATION:  return 10328;
            case ALTERATION:    return 5508;
            case CHANCE:        return 5508;
            case ALCHEMY:       return 2754;
            case CHAOS:         return 1652;
            case SCOURING:      return 1377;
            case VAAL:          return 689;
            case REGAL:         return 207;
            case EXALTED:       return 55;
            case ANNULMENT:     return 55;
            case MIRROR:        return 1;
            default:            return 0;
        }
    }

    inline Orb PickOrb(Dice& dice)
    {
        uint32_t all = 0;
        for (uint8_t orb = 0; orb < ORB_COUNT; ++orb)
            all += OrbWeight(orb);
        uint32_t pick = dice.Below(all);
        for (uint8_t orb = 0; orb < ORB_COUNT; ++orb)
        {
            if (pick < OrbWeight(orb))
                return Orb(orb);
            pick -= OrbWeight(orb);
        }
        return TRANSMUTATION;
    }

    // Why the ember or an orb, by its item, does nothing to such a piece, for the player to read; nullptr when it does.
    inline char const* Refusal(uint32_t orbItem, uint32_t entry, int32_t seed, uint32_t flags)
    {
        if (!IsRolled(entry))
            return "Use it on a Wildforged item.";
        if (flags & CORRUPTED)
            return "That item is corrupted. Nothing can change it any more.";
        if (flags & MIRROR_IMAGE)
            return "That item is a mirror image. Nothing can change it.";

        uint8_t const rarity = RarityOf(entry);
        Rolled const rolled = Roll(entry, seed);
        uint32_t const count = rolled.prefixCount + rolled.suffixCount;
        bool const room = CanAdd(entry, rolled, true) || CanAdd(entry, rolled, false);
        static char const none[] = "That item has no bonuses.";
        static char const full[] = "That item has as many modifiers as its rarity allows.";
        if (orbItem == EMBER)
            return count ? nullptr : none;

        switch (orbItem - FIRST_ORB)
        {
            case ASCENSION:         return rarity == ORANGE ? "That item is of the highest rarity already." : nullptr;
            case ALL_PREFIXES_ANEW: return !count ? none : rolled.prefixCount ? nullptr : "That item has no prefix.";
            case ALL_SUFFIXES_ANEW: return !count ? none : rolled.suffixCount ? nullptr : "That item has no suffix.";
            case ONE_PREFIX:
                return !count ? none : CanAdd(entry, rolled, true) || CanRemove(rolled, true) ? nullptr : "That item can neither gain nor lose a prefix.";
            case ONE_SUFFIX:
                return !count ? none : CanAdd(entry, rolled, false) || CanRemove(rolled, false) ? nullptr : "That item can neither gain nor lose a suffix.";
            case TRANSMUTATION:
            case ALCHEMY:
            case CHANCE:            return rarity == WHITE ? nullptr : "That orb only works on white items.";
            case AUGMENTATION:      return rarity != GREEN ? "That orb only works on green items." : room ? nullptr : full;
            case ALTERATION:
            case REGAL:             return rarity == GREEN ? nullptr : "That orb only works on green items.";
            case CHAOS:             return rarity >= BLUE ? nullptr : "That orb only works on blue items and better.";
            case EXALTED:           return rarity < BLUE ? "That orb only works on blue items and better." : room ? nullptr : full;
            case ANNULMENT:         return !count ? none : count > 1 ? nullptr : "The last modifier cannot be removed.";
            case SCOURING:          return rarity != WHITE ? nullptr : "That item is plain already.";
            case REFORGING:
            case VAAL:
            case MIRROR:            return count ? nullptr : none;
            default:                return "That does nothing to it.";
        }
    }

    // What an orb makes of a piece it works on (see Refusal). The Mirror changes nothing: it makes a second one.
    inline void Change(Orb orb, uint32_t& entry, int32_t& seed, Dice& dice)
    {
        Rolled const old = Roll(entry, seed);
        auto anew = [&] { seed = NewSeedFor(entry, dice); };
        auto other = [&] { do anew(); while (SameModifiers(Roll(entry, seed), old)); };
        auto one = [&] { seed = Pack(entry, Reroll(entry, old, dice.Below(old.prefixCount + old.suffixCount), dice)); };

        switch (orb)
        {
            case REFORGING:
            case ALTERATION:
            case CHAOS:             other(); break;
            case ASCENSION:         ++entry; anew(); break;
            case ALL_PREFIXES_ANEW: seed = Pack(entry, RerollSide(entry, old, true, dice)); break;
            case ALL_SUFFIXES_ANEW: seed = Pack(entry, RerollSide(entry, old, false, dice)); break;
            case ONE_PREFIX:        seed = Pack(entry, AddOrRemove(entry, old, true, dice)); break;
            case ONE_SUFFIX:        seed = Pack(entry, AddOrRemove(entry, old, false, dice)); break;
            case TRANSMUTATION:     entry += GREEN; anew(); break;
            case ALCHEMY:           entry += BLUE; anew(); break;
            case CHANCE:
            {
                // The shares of green, blue, purple and orange among what drops (Centurion.RolledGear.Rarity)
                uint32_t const pick = dice.Below(575);
                entry += pick < 320 ? GREEN : pick < 533 ? BLUE : pick < 573 ? PURPLE : ORANGE;
                anew();
                break;
            }
            case REGAL:             ++entry; seed = Pack(entry, AddOne(entry, old, dice)); break;
            case AUGMENTATION:
            case EXALTED:           seed = Pack(entry, AddOne(entry, old, dice)); break;
            case ANNULMENT:         seed = Pack(entry, RemoveOne(old, dice)); break;
            case SCOURING:          entry -= RarityOf(entry); anew(); break;
            case VAAL:
                // one of four: nothing, everything anew, one modifier anew, a rarity up with one modifier more. It makes nothing
                // legendary: those are meant to be found. A purple piece only gains the modifier.
                switch (dice.Below(4))
                {
                    case 0:  break;
                    case 1:  other(); break;
                    case 2:  one(); break;
                    default:
                        if (RarityOf(entry) < PURPLE)
                            ++entry;
                        else if (!CanAdd(entry, old, true) && !CanAdd(entry, old, false))
                        {
                            one();
                            break;
                        }
                        seed = Pack(entry, AddOne(entry, old, dice));
                        break;
                }
                break;
            default: break;
        }
    }

    // value from table * (100 - (100 - ilvl) / 1.1) / 100, to one decimal place
    inline float Scaled(float value, uint32_t itemLevel)
    {
        double const scaled = double(value) * (100.0 - (100.0 - double(itemLevel)) / 1.1) / 100.0;
        return float(std::floor(scaled * 10.0 + 0.5) / 10.0);
    }

    struct Totals
    {
        float value[STAT_COUNT] = { };
        float operator[](uint32_t stat) const { return value[stat]; }
    };

    inline void AddPrefix(uint32_t entry, uint8_t row, bool triple, Totals& totals)
    {
        Prefix const& prefix = PrefixAt(row);
        float const twoHand = KindAt(KindOf(entry)).hold == MELEE_2H ? 1.8f : 1.0f;
        totals.value[prefix.stat] += prefix.scales ? Scaled(prefix.value * twoHand * (triple ? 3.0f : 1.0f), ItemLevelOf(entry)) : prefix.value;
    }

    inline void AddSuffix(uint32_t entry, uint8_t row, Totals& totals)
    {
        Suffix const& suffix = SuffixAt(row);
        uint8_t const hold = KindAt(KindOf(entry)).hold;
        float const value = Scaled(suffix.value * (hold == MELEE_2H ? 1.8f : 1.0f) * (hold != WORN ? 3.0f : 1.0f), ItemLevelOf(entry));
        for (uint32_t stat = 0; stat < suffix.count; ++stat)
            totals.value[suffix.stats[stat]] += value;
    }

    inline void AddItem(uint32_t entry, int32_t seed, Totals& totals)
    {
        Rolled const rolled = Roll(entry, seed);
        for (uint32_t i = 0; i < rolled.prefixCount; ++i)
            AddPrefix(entry, rolled.prefixes[i], rolled.triple[i], totals);
        for (uint32_t i = 0; i < rolled.suffixCount; ++i)
            AddSuffix(entry, rolled.suffixes[i], totals);
    }

    // One tooltip line, or "" when the item has nothing of that stat.
    inline std::string StatLine(uint8_t stat, float value)
    {
        if (value < 0.05f)
            return std::string();
        char number[32];
        long const tenths = std::lround(double(value) * 10.0);
        if (tenths % 10)
            std::snprintf(number, sizeof(number), "%ld.%ld", tenths / 10, tenths % 10);
        else
            std::snprintf(number, sizeof(number), "%ld", tenths / 10);
        char line[128];
        std::snprintf(line, sizeof(line), StatText(stat), number);
        return line;
    }

    // One modifier in words: "Swift" and "+1.1% run speed", "the Boar" and "+6.5 Strength, +6.5 Spirit". The prefixes are counted first.
    struct ModLine
    {
        bool prefix;
        char const* name;
        std::string text;
    };

    inline ModLine LineOf(uint32_t entry, Rolled const& rolled, uint32_t which)
    {
        Totals totals;
        ModLine line;
        line.prefix = which < rolled.prefixCount;
        if (line.prefix)
        {
            line.name = PrefixAt(rolled.prefixes[which]).name;
            AddPrefix(entry, rolled.prefixes[which], rolled.triple[which], totals);
        }
        else
        {
            line.name = SuffixAt(rolled.suffixes[which - rolled.prefixCount]).name;
            AddSuffix(entry, rolled.suffixes[which - rolled.prefixCount], totals);
        }
        for (uint8_t stat = 0; stat < STAT_COUNT; ++stat)
        {
            std::string const text = StatLine(stat, totals[stat]);
            if (!text.empty())
                line.text += (line.text.empty() ? "" : ", ") + text;
        }
        return line;
    }

    // ---- names ----

    inline std::string OrangeName(uint32_t entry, int32_t seed)
    {
        static char const* const first[] = { "Ash", "Blood", "Bone", "Dawn", "Death", "Dread", "Dusk", "Ember", "Fate", "Frost", "Ghost", "Gloom",
            "Grave", "Hate", "Hell", "Iron", "Light", "Moon", "Night", "Oath", "Rage", "Raven", "Rune", "Shadow", "Skull", "Soul", "Star", "Storm",
            "Sun", "Thorn", "Thunder", "Void" };
        static char const* const second[] = { "bane", "binder", "bite", "born", "breaker", "brand", "caller", "crest", "eater", "fall", "fire", "forge",
            "fury", "guard", "heart", "hunger", "mourn", "reaver", "render", "scorn", "shard", "song", "spite", "strike", "sworn", "vow", "wake",
            "ward", "weaver", "whisper", "woe", "wrath" };
        static char const* const owner[] = { "the Betrayer", "the Broken Crown", "the Burning King", "the Drowned God", "the Empty Throne", "the Fallen",
            "the First Light", "the Forgotten", "the Hollow Queen", "the Last Dawn", "the Lost Legion", "the Old Blood", "the Pale Rider", "the Red Moon",
            "the Silent Order", "the Sleeping Giant", "the Unburied", "the Unforgiven", "the Wandering Star", "the Whispering Dark" };
        Dice dice((uint64_t(entry) << 32) ^ uint64_t(uint32_t(seed)) ^ 0x4F52414E4745ull);
        // One draw a line: in one expression each compiler takes them in its own order, and server and client named a piece differently.
        // The second word is drawn first because the client's compiler did so when the first of these pieces dropped.
        char const* const end = second[dice.Below(32)];
        std::string const word = std::string(first[dice.Below(32)]) + end;
        std::string const noun = KindAt(KindOf(entry)).noun;
        switch (dice.Below(4))
        {
            case 0:  return word;
            case 1:  return word + ", " + noun + " of " + owner[dice.Below(20)];
            case 2:  return word + " " + noun;
            default: return noun + " of " + owner[dice.Below(20)];
        }
    }

    // "Swift Brutal Hexing Chain Girdle of Strength, the Gorilla, and the Boar"
    inline std::string Name(uint32_t entry, int32_t seed, char const* base)
    {
        if (RarityOf(entry) == ORANGE && seed)
            return OrangeName(entry, seed);

        Rolled const rolled = Roll(entry, seed);
        std::string name;
        for (uint32_t i = 0; i < rolled.prefixCount; ++i)
            name += std::string(PrefixAt(rolled.prefixes[i]).name) + " ";
        name += base ? base : "";
        for (uint32_t i = 0; i < rolled.suffixCount; ++i)
        {
            if (i == 0)
                name += " of ";
            else if (rolled.suffixCount == 2)
                name += " and ";
            else
                name += i + 1 == rolled.suffixCount ? ", and " : ", ";
            name += SuffixAt(rolled.suffixes[i]).name;
        }
        return name;
    }

    // Its own shade of each rarity's color, so that it is told from ordinary gear at a glance. 0xAARRGGBB
    inline uint32_t Color(uint8_t rarity)
    {
        static uint32_t const colors[RARITY_COUNT] = { 0xFFE3D5B0, 0xFF7DFFB8, 0xFF52C8FF, 0xFFFF7DE3, 0xFFFF5A36 };
        return colors[rarity < RARITY_COUNT ? rarity : 0];
    }

    // ---- monsters ----
    //
    // A creature's rarity and modifiers are its UNIT_FIELD_PET_NAME_TIMESTAMP, which everybody sees and only named pets use:
    //   0xCE000000 | rarity | four modifiers, each a code of five bits: the low four at bit 4, 8, 12 and 16, the fifth at 20 to 23
    // The clients up to 1.00092 know the first ten modifiers and only read the low four bits. The codes of the others are
    // chosen so that such a client finds nothing it knows there (0 or 11 to 15) and shows no name rather than a wrong one.

    enum MonsterMod : uint8_t
    {
        MOD_NONE, SWIFT, FRENZIED, SAVAGE, STONEHIDE, WARDED, ELUSIVE, VAMPIRIC, GIANT, UNSHAKABLE, HOARDING,
        POUNDING, PURIFYING, EXPLOSIVE, SPLITTING, POPULAR, JITTERY, COPYCAT, MIRRORED, FEAST, COWARDICE, BORROWING, MONSTER_MOD_COUNT
    };

    enum : uint32_t { MONSTER_MARK = 0xCE000000u, MONSTER_MARK_MASK = 0xFF000000u, MONSTER_MODS = 4 };

    // 1 to 16 are their own code, 17 to 21 are 27 to 31. There are no more of these: the next one is one old clients misread.
    static_assert(MONSTER_MOD_COUNT <= 22, "no code left that old clients do not misread");
    inline uint32_t MonsterModCode(uint8_t mod)     { return mod <= 16 ? mod : mod + 10u; }
    inline uint8_t MonsterModOfCode(uint32_t code)  { return code <= 16 ? uint8_t(code) : code >= 27 ? uint8_t(code - 10) : uint8_t(MOD_NONE); }

    struct MonsterModInfo { char const* name; bool suffix; char const* text; };

    inline MonsterModInfo const& MonsterModAbout(uint8_t mod)
    {
        static MonsterModInfo const mods[MONSTER_MOD_COUNT] =
        {
            { "", false, "" },
            { "Swift",       false, "Runs 30% faster" },
            { "Frenzied",    false, "Attacks and casts 30% faster" },
            { "Savage",      false, "Deals 30% more damage" },
            { "Stonehide",   false, "Takes 30% less physical damage" },
            { "Warded",      false, "Takes 30% less spell damage" },
            { "Elusive",     false, "15% more likely to dodge" },
            { "Vampiric",    false, "Heals for 25% of the damage it deals" },
            { "Giant",       false, "Has 50% more health" },
            { "Unshakable",  false, "Stuns, slows and other control last half as long" },
            { "Hoarding",    false, "Drops one more item" },
            { "Pounding",    false, "Its hits send you flying" },
            { "Purifying",   false, "Its hits strip your magic buffs" },
            { "Explosive",   false, "Explodes two seconds after it dies" },
            { "Splitting",   false, "Splits into three at half health" },
            { "Popular",     false, "Calls two friends to help" },
            { "Jittery",     false, "Keeps teleporting around you" },
            { "Copycat",     false, "Casts your spells back at you" },
            { "Mirrored",    false, "30% chance to reflect spells" },
            { "the Feast",   true,  "Killing a player heals it fully and raises its level" },
            { "Cowardice",   true,  "Bubbles at 20% health and hearths home" },
            { "Borrowing",   true,  "Steals your weapon: kill it to get it back" }
        };
        return mods[mod < MONSTER_MOD_COUNT ? mod : uint8_t(MOD_NONE)];
    }

    inline char const* MonsterModText(uint8_t mod) { return MonsterModAbout(mod).text; }

    // As it stands at the start of a line: "The Feast".
    inline std::string MonsterModTitle(uint8_t mod)
    {
        std::string title = MonsterModAbout(mod).name;
        if (!title.empty() && title[0] >= 'a' && title[0] <= 'z')
            title[0] = char(title[0] - 'a' + 'A');
        return title;
    }

    inline uint32_t WithMonsterMod(uint32_t field, uint32_t index, uint8_t mod)
    {
        uint32_t const code = MonsterModCode(mod);
        return field | (code & 15) << (4 + index * 4) | (code >> 4) << (20 + index);
    }

    inline bool IsMonster(uint32_t field)        { return (field & MONSTER_MARK_MASK) == MONSTER_MARK && (field & 15) < RARITY_COUNT; }
    inline uint8_t MonsterRarity(uint32_t field) { return IsMonster(field) ? uint8_t(field & 15) : uint8_t(WHITE); }
    inline uint8_t MonsterModAt(uint32_t field, uint32_t index)
    {
        if (!IsMonster(field) || index >= MONSTER_MODS)
            return MOD_NONE;
        return MonsterModOfCode(((field >> (4 + index * 4)) & 15) | ((field >> (20 + index)) & 1) << 4);
    }
    inline bool HasMonsterMod(uint32_t field, uint8_t mod)
    {
        for (uint32_t i = 0; i < MONSTER_MODS; ++i)
            if (MonsterModAt(field, i) == mod)
                return true;
        return false;
    }

    // "Swift Pounding Murloc of the Feast and Cowardice"
    inline std::string MonsterName(uint32_t field, char const* name)
    {
        std::string before, after;
        uint32_t left = 0;
        for (uint32_t i = 0; i < MONSTER_MODS; ++i)
            left += MonsterModAbout(MonsterModAt(field, i)).suffix;
        for (uint32_t i = 0; i < MONSTER_MODS; ++i)
        {
            uint8_t const mod = MonsterModAt(field, i);
            if (!mod)
                continue;
            MonsterModInfo const& about = MonsterModAbout(mod);
            if (!about.suffix)
                before += std::string(about.name) + " ";
            else
            {
                after += after.empty() ? " of " : left == 1 ? " and " : ", ";
                after += about.name;
                --left;
            }
        }
        return before + (name ? name : "") + after;
    }
}

#endif
