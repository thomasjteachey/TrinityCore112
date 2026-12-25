/*
 * This file is part of the TrinityCore Project. See AUTHORS file for Copyright information
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation; either version 2 of the License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program. If not, see <http://www.gnu.org/licenses/>.
 */

// The rules of the account collections (AccountCollectionRules.h): who is
// taught a collected mount, which item gives a look and to whom, what a toy
// casts, and the wire codec.
//
// The header has no game dependencies, so this file also builds on its own,
// without Catch2 and without the game library:
//
//   clang++ -std=c++20 -DACCOUNT_COLLECTIONS_STANDALONE_TEST \
//       -I src/server/game/Miscellaneous tests/game/AccountCollections.cpp -o collections_tests

#ifdef ACCOUNT_COLLECTIONS_STANDALONE_TEST
#include <cstdio>
#include <vector>

namespace StandaloneTest
{
    struct Case { char const* name; void (*run)(); };
    inline std::vector<Case>& Cases() { static std::vector<Case> cases; return cases; }
    inline int& Failures() { static int failures = 0; return failures; }
    inline int& Checks() { static int checks = 0; return checks; }
    struct Register { Register(char const* name, void (*run)()) { Cases().push_back({ name, run }); } };

    inline void Check(bool passed, char const* text, char const* file, int line)
    {
        ++Checks();
        if (!passed)
        {
            ++Failures();
            std::printf("FAILED %s:%d: %s\n", file, line, text);
        }
    }
}

#define ST_CAT2(a, b) a##b
#define ST_CAT(a, b) ST_CAT2(a, b)
#define TEST_CASE(name, tags) \
    static void ST_CAT(StandaloneCase, __LINE__)(); \
    static StandaloneTest::Register ST_CAT(StandaloneRegister, __LINE__)(name, &ST_CAT(StandaloneCase, __LINE__)); \
    static void ST_CAT(StandaloneCase, __LINE__)()
#define SECTION(name) if (true)
#define REQUIRE(expression) StandaloneTest::Check(static_cast<bool>(expression), #expression, __FILE__, __LINE__)
#define REQUIRE_FALSE(expression) StandaloneTest::Check(!static_cast<bool>(expression), "!(" #expression ")", __FILE__, __LINE__)

int main()
{
    for (StandaloneTest::Case const& testCase : StandaloneTest::Cases())
        testCase.run();

    std::printf("%zu test cases, %d checks, %d failed\n", StandaloneTest::Cases().size(), StandaloneTest::Checks(), StandaloneTest::Failures());
    return StandaloneTest::Failures() ? 1 : 0;
}
#else
#include "tc_catch2.h"
#endif

#include "AccountCollectionRules.h"

#include <map>
#include <set>

using namespace AccountCollections::Rules;

namespace
{
    constexpr uint32_t ClassWarrior = 1 << 0;
    constexpr uint32_t ClassPaladin = 1 << 1;
    constexpr uint32_t ClassMage = 1 << 7;
    constexpr uint32_t RaceHuman = 1 << 0;
    constexpr uint32_t RaceOrc = 1 << 1;
    constexpr uint32_t SkillRiding = 762;
    constexpr uint32_t SkillPlate = 293;
    constexpr uint32_t SkillSwords = 43;

    struct Character
    {
        CharacterFacts facts;
        std::map<uint32_t, uint32_t> skills;
        std::set<uint32_t> spells;
        std::map<uint32_t, uint32_t> reputation;

        Character(uint32_t classMask, uint32_t raceMask, uint32_t level, bool horde)
        {
            facts.classMask = classMask;
            facts.raceMask = raceMask;
            facts.level = level;
            facts.horde = horde;
        }

        // The lookups point at this object's own tables, so the facts must be
        // taken from where the object finally lives.
        CharacterFacts Facts() const
        {
            CharacterFacts result = facts;
            result.skillValue = [this](uint32_t skill) { auto itr = skills.find(skill); return itr == skills.end() ? 0u : itr->second; };
            result.hasSpell = [this](uint32_t spell) { return spells.count(spell) != 0; };
            result.reputationRank = [this](uint32_t faction) { auto itr = reputation.find(faction); return itr == reputation.end() ? 0u : itr->second; };
            return result;
        }
    };

    TeachItem RidingItem(uint32_t level, uint32_t rank)
    {
        TeachItem item;
        item.requiredLevel = level;
        item.requiredSkill = SkillRiding;
        item.requiredSkillRank = rank;
        return item;
    }

    WearItem PlateChest()
    {
        WearItem item;
        item.itemClass = ItemClassArmor;
        item.inventoryType = 5;         // chest
        item.displayId = 1234;
        item.proficiencySkill = SkillPlate;
        return item;
    }
}

TEST_CASE("A teaching item's requirements decide who is taught a collected mount", "[AccountCollections]")
{
    Character orc(ClassWarrior, RaceOrc, 40, true);
    orc.skills[SkillRiding] = 75;

    SECTION("level and riding")
    {
        REQUIRE(MeetsTeachItem(RidingItem(40, 75), orc.Facts()));
        REQUIRE_FALSE(MeetsTeachItem(RidingItem(60, 75), orc.Facts()));     // too low
        REQUIRE_FALSE(MeetsTeachItem(RidingItem(40, 150), orc.Facts()));    // riding rank too low

        Character walker(ClassWarrior, RaceOrc, 60, true);                  // never bought riding
        REQUIRE_FALSE(MeetsTeachItem(RidingItem(40, 75), walker.Facts()));
        REQUIRE(MeetsTeachItem(TeachItem(), walker.Facts()));               // an item that asks nothing
    }

    SECTION("faction, class and race")
    {
        TeachItem hordeOnly;
        hordeOnly.hordeOnly = true;
        TeachItem allianceOnly;
        allianceOnly.allianceOnly = true;
        REQUIRE(MeetsTeachItem(hordeOnly, orc.Facts()));
        REQUIRE_FALSE(MeetsTeachItem(allianceOnly, orc.Facts()));

        TeachItem paladins;
        paladins.allowableClass = int32_t(ClassPaladin);
        REQUIRE_FALSE(MeetsTeachItem(paladins, orc.Facts()));

        TeachItem humans;
        humans.allowableRace = int32_t(RaceHuman);
        REQUIRE_FALSE(MeetsTeachItem(humans, orc.Facts()));
        humans.allowableRace = int32_t(RaceHuman | RaceOrc);
        REQUIRE(MeetsTeachItem(humans, orc.Facts()));
    }

    SECTION("required spell and reputation")
    {
        TeachItem item;
        item.requiredSpell = 33388;
        REQUIRE_FALSE(MeetsTeachItem(item, orc.Facts()));
        orc.spells.insert(33388);
        REQUIRE(MeetsTeachItem(item, orc.Facts()));

        item.requiredReputationFaction = 76;    // Orgrimmar
        item.requiredReputationRank = 7;        // exalted
        REQUIRE_FALSE(MeetsTeachItem(item, orc.Facts()));
        orc.reputation[76] = 6;
        REQUIRE_FALSE(MeetsTeachItem(item, orc.Facts()));
        orc.reputation[76] = 7;
        REQUIRE(MeetsTeachItem(item, orc.Facts()));
    }
}

TEST_CASE("A collected mount is taught only to a character that could have learned it", "[AccountCollections]")
{
    Character orc(ClassWarrior, RaceOrc, 40, true);
    orc.skills[SkillRiding] = 75;
    Character human(ClassPaladin, RaceHuman, 40, false);
    human.skills[SkillRiding] = 75;

    SECTION("one usable teaching item is enough")
    {
        SpellGate gate;
        TeachItem hordeCopy = RidingItem(40, 75);
        hordeCopy.hordeOnly = true;
        gate.teachers.push_back(hordeCopy);
        REQUIRE(CanTeachCollectedSpell(gate, orc.Facts()));
        REQUIRE_FALSE(CanTeachCollectedSpell(gate, human.Facts()));

        TeachItem hubCopy;                      // a copy that asks nothing
        gate.teachers.push_back(hubCopy);
        REQUIRE(CanTeachCollectedSpell(gate, human.Facts()));
    }

    SECTION("an epic mount waits for the riding rank")
    {
        Character rider(ClassWarrior, RaceOrc, 40, true);
        rider.skills[SkillRiding] = 75;

        SpellGate gate;
        gate.teachers.push_back(RidingItem(60, 150));
        REQUIRE_FALSE(CanTeachCollectedSpell(gate, rider.Facts()));
        rider.facts.level = 60;
        REQUIRE_FALSE(CanTeachCollectedSpell(gate, rider.Facts()));
        rider.skills[SkillRiding] = 150;
        REQUIRE(CanTeachCollectedSpell(gate, rider.Facts()));
    }

    SECTION("the spell's own class and race rows")
    {
        SpellGate warhorse;                     // a paladin's, whoever's account it sits on
        warhorse.abilities.push_back({ 0, ClassPaladin });
        warhorse.spellLevel = 40;
        REQUIRE(CanTeachCollectedSpell(warhorse, human.Facts()));
        REQUIRE_FALSE(CanTeachCollectedSpell(warhorse, orc.Facts()));

        SpellGate racial;
        racial.abilities.push_back({ RaceOrc, 0 });
        REQUIRE(CanTeachCollectedSpell(racial, orc.Facts()));
        REQUIRE_FALSE(CanTeachCollectedSpell(racial, human.Facts()));

        racial.abilities.push_back({ RaceHuman, ClassMage });   // a second row that fits nobody here
        REQUIRE_FALSE(CanTeachCollectedSpell(racial, human.Facts()));
    }

    SECTION("a spell nothing teaches asks for its level")
    {
        SpellGate gate;
        gate.spellLevel = 60;
        REQUIRE_FALSE(CanTeachCollectedSpell(gate, orc.Facts()));
        gate.spellLevel = 40;
        REQUIRE(CanTeachCollectedSpell(gate, orc.Facts()));
        gate.spellLevel = 0;                    // a companion
        REQUIRE(CanTeachCollectedSpell(gate, orc.Facts()));
    }
}

TEST_CASE("Only items with a look are appearances", "[AccountCollections]")
{
    REQUIRE(IsAppearanceInventoryType(1));      // head
    REQUIRE(IsAppearanceInventoryType(4));      // shirt
    REQUIRE(IsAppearanceInventoryType(16));     // cloak
    REQUIRE(IsAppearanceInventoryType(19));     // tabard
    REQUIRE(IsAppearanceInventoryType(26));     // ranged right (wand, gun)
    for (uint32_t type : { 0u, 2u, 11u, 12u, 18u, 24u, 27u, 28u, 29u, 200u })
        REQUIRE_FALSE(IsAppearanceInventoryType(type));

    WearItem chest = PlateChest();
    REQUIRE(IsAppearanceItem(chest));

    WearItem noModel = chest;
    noModel.displayId = 0;
    REQUIRE_FALSE(IsAppearanceItem(noModel));

    WearItem ring = chest;
    ring.inventoryType = 11;
    REQUIRE_FALSE(IsAppearanceItem(ring));

    WearItem consumable = chest;
    consumable.itemClass = 0;
    REQUIRE_FALSE(IsAppearanceItem(consumable));
}

TEST_CASE("A look is collected by a character that can wear the item", "[AccountCollections]")
{
    Character warrior(ClassWarrior, RaceOrc, 10, true);
    warrior.skills[SkillPlate] = 1;
    Character mage(ClassMage, RaceHuman, 60, false);

    WearItem chest = PlateChest();
    REQUIRE(CanCollectAppearance(chest, warrior.Facts()));      // level is not asked
    REQUIRE_FALSE(CanCollectAppearance(chest, mage.Facts()));   // no plate proficiency

    SECTION("worn, an item counts when it is bound or can never bind")
    {
        REQUIRE(IsCollectedWhenWorn(true, false));
        REQUIRE(IsCollectedWhenWorn(false, true));
        REQUIRE_FALSE(IsCollectedWhenWorn(false, false));
    }

    SECTION("a cloak needs no proficiency")
    {
        WearItem cloak = chest;
        cloak.inventoryType = 16;
        cloak.proficiencySkill = 0;
        REQUIRE(CanCollectAppearance(cloak, mage.Facts()));
    }

    SECTION("class, race and faction of the item")
    {
        WearItem tier = chest;
        tier.allowableClass = int32_t(ClassPaladin);
        REQUIRE_FALSE(CanCollectAppearance(tier, warrior.Facts()));

        WearItem racial = chest;
        racial.allowableRace = int32_t(RaceHuman);
        REQUIRE_FALSE(CanCollectAppearance(racial, warrior.Facts()));

        WearItem alliance = chest;
        alliance.allianceOnly = true;
        REQUIRE_FALSE(CanCollectAppearance(alliance, warrior.Facts()));
        alliance.allianceOnly = false;
        alliance.hordeOnly = true;
        REQUIRE(CanCollectAppearance(alliance, warrior.Facts()));
    }

    SECTION("a weapon needs its skill")
    {
        WearItem sword;
        sword.itemClass = ItemClassWeapon;
        sword.inventoryType = 13;
        sword.displayId = 99;
        sword.proficiencySkill = SkillSwords;
        REQUIRE_FALSE(CanCollectAppearance(sword, warrior.Facts()));
        warrior.skills[SkillSwords] = 1;
        REQUIRE(CanCollectAppearance(sword, warrior.Facts()));
    }

    SECTION("an item without a look is never collected")
    {
        WearItem trinket = chest;
        trinket.inventoryType = 12;
        REQUIRE_FALSE(CanCollectAppearance(trinket, warrior.Facts()));
    }
}

TEST_CASE("A toy casts the first on-use spell of its item", "[AccountCollections]")
{
    ToySpell spells[5];
    REQUIRE(FindToySpell(spells, 5) == nullptr);        // Pocket Lint: no spell at all

    spells[0].spellId = 100;
    spells[0].trigger = 1;                              // on equip: not a use effect
    spells[1].spellId = 16739;
    spells[1].trigger = 0;
    spells[1].cooldown = 1800000;
    spells[2].spellId = 200;
    spells[2].trigger = 0;

    ToySpell const* use = FindToySpell(spells, 5);
    REQUIRE(use != nullptr);
    REQUIRE(use->spellId == 16739);
    REQUIRE(use->cooldown == 1800000);
}

TEST_CASE("Base 36", "[AccountCollections]")
{
    REQUIRE(ToBase36(0) == "0");
    REQUIRE(ToBase36(35) == "z");
    REQUIRE(ToBase36(36) == "10");
    REQUIRE(ToBase36(8747) == "6qz");
    REQUIRE(ToBase36(0xFFFFFFFFu) == "1z141z3");

    uint32_t value = 0;
    REQUIRE(FromBase36("6qz", value));
    REQUIRE(value == 8747);
    REQUIRE(FromBase36("6QZ", value));
    REQUIRE(value == 8747);
    REQUIRE(FromBase36("1z141z3", value));
    REQUIRE(value == 0xFFFFFFFFu);
    REQUIRE_FALSE(FromBase36("", value));
    REQUIRE_FALSE(FromBase36("1z141z4", value));        // one past 32 bits
    REQUIRE_FALSE(FromBase36("zzzzzzzz", value));       // too long
    REQUIRE_FALSE(FromBase36("12-4", value));
}

TEST_CASE("Id lists survive the wire", "[AccountCollections]")
{
    SECTION("the example of the protocol file")
    {
        std::vector<uint32_t> ids = { 8771, 8747, 8751, 8748, 8748 };
        std::vector<std::string> chunks = EncodeIdChunks(ids);
        REQUIRE(chunks.size() == 1);
        REQUIRE(chunks[0] == "6qz,1,3,k");
        REQUIRE(ids == std::vector<uint32_t>({ 8747, 8748, 8751, 8771 }));    // sorted, without the duplicate
    }

    SECTION("nothing to send")
    {
        std::vector<uint32_t> ids;
        REQUIRE(EncodeIdChunks(ids).empty());
    }

    SECTION("a wardrobe: every chunk fits and stands on its own")
    {
        std::vector<uint32_t> ids;
        uint32_t id = 17;
        for (uint32_t i = 0; i < 5000; ++i)
        {
            id += 1 + (i * 7919u) % 97u + (i % 250 == 0 ? 40000u : 0u);
            ids.push_back(id);
        }

        size_t const headSize = 3;      // "3|" and the like
        std::vector<std::string> chunks = EncodeIdChunks(ids, headSize);
        REQUIRE(chunks.size() > 10);

        std::vector<uint32_t> decoded;
        bool fits = true;
        bool readable = true;
        // out of order on purpose: no chunk leans on the one before it
        for (size_t i = chunks.size(); i-- > 0;)
        {
            fits = fits && chunks[i].size() + headSize <= MaxPayload;
            readable = readable && DecodeIdChunk(chunks[i], decoded);
        }
        REQUIRE(fits);
        REQUIRE(readable);

        std::sort(decoded.begin(), decoded.end());
        REQUIRE(decoded == ids);
    }

    SECTION("ids at the top of the range")
    {
        std::vector<uint32_t> ids = { 0xFFFFFFFFu, 0xFFFFFFF0u, 1u };
        std::vector<std::string> chunks = EncodeIdChunks(ids);
        std::vector<uint32_t> decoded;
        for (std::string const& chunk : chunks)
            REQUIRE(DecodeIdChunk(chunk, decoded));
        REQUIRE(decoded == ids);
    }

    SECTION("what the writer could not have written is refused")
    {
        std::vector<uint32_t> out;
        REQUIRE_FALSE(DecodeIdChunk("", out));
        REQUIRE_FALSE(DecodeIdChunk("a,,b", out));
        REQUIRE_FALSE(DecodeIdChunk("a,0", out));               // a distance of nothing
        REQUIRE_FALSE(DecodeIdChunk("a,!", out));
        REQUIRE_FALSE(DecodeIdChunk("1z141z3,1", out));         // runs past 32 bits
    }
}

TEST_CASE("A transmogrify request names each slot once", "[AccountCollections]")
{
    std::vector<SlotChoice> choices;
    REQUIRE(ParseSlotChoices("0=16963;4=0", choices));
    REQUIRE(choices.size() == 2);
    REQUIRE(choices[0].slot == 0);
    REQUIRE(choices[0].item == 16963);
    REQUIRE(choices[1].slot == 4);
    REQUIRE(choices[1].item == 0);                      // restore the slot's own look

    choices.clear();
    REQUIRE(ParseSlotChoices("18=5976;", choices));     // a trailing separator is fine
    REQUIRE(choices.size() == 1);

    for (char const* bad : { "", ";", "0", "0=", "=5", "19=5", "0=5;0=6", "a=5", "0=5x", "0=1234567890", "-1=5" })
    {
        choices.clear();
        REQUIRE_FALSE(ParseSlotChoices(bad, choices));
    }
}
