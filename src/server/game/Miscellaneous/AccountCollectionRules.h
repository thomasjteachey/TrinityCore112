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

#ifndef TRINITYCORE_ACCOUNT_COLLECTION_RULES_H
#define TRINITYCORE_ACCOUNT_COLLECTION_RULES_H

// The rules of the account collections (Forever's Collections window on
// Eternity), kept free of every game header so the unit tests can state them
// against plain numbers: tests/game/AccountCollections.cpp.
//
// AccountCollections.cpp fills these structs from the live Player, the item
// templates and the DBC stores, and the startup backfill fills them from
// database rows of characters that are offline. Both therefore answer the same
// question the same way.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace AccountCollections::Rules
{
    // The four lists an account keeps, and the sets it has starred. The
    // numbers travel on the wire and sit in GM commands, so they never change.
    enum class Kind : uint8_t
    {
        Mount      = 0,     // spell id, SkillLine 777
        Companion  = 1,     // spell id, SkillLine 778
        Toy        = 2,     // item id, world.collection_toys
        Appearance = 3,     // item id of the source item
        Set        = 4,     // set id, world.collection_sets: never collected, only favourited
        Count
    };

    constexpr uint32_t SkillLineMounts = 777;
    constexpr uint32_t SkillLineCompanions = 778;

    // Row flags, stored with each collected entry.
    constexpr uint8_t FlagFavorite = 0x1;
    constexpr uint8_t FlagNew      = 0x2;   // collected, not yet looked at in the window

    // ---------------------------------------------------------------- who asks

    // What a rule may know about a character. The live code backs the three
    // lookups with the Player; the backfill backs them with database rows.
    struct CharacterFacts
    {
        uint32_t classMask = 0;     // 1 << (class - 1)
        uint32_t raceMask = 0;      // 1 << (race - 1)
        uint32_t level = 0;
        bool horde = false;

        std::function<uint32_t(uint32_t skill)> skillValue;         // 0 when the skill is not known
        std::function<bool(uint32_t spell)> hasSpell;
        std::function<uint32_t(uint32_t faction)> reputationRank;   // ReputationRank, 0 hated .. 7 exalted

        uint32_t SkillValue(uint32_t skill) const { return skillValue ? skillValue(skill) : 0; }
        bool HasSpell(uint32_t spell) const { return hasSpell && hasSpell(spell); }
        uint32_t ReputationRank(uint32_t faction) const { return reputationRank ? reputationRank(faction) : 0; }
    };

    // ---------------------------------------------------- mounts and companions

    // The requirements printed on an item that teaches a mount or a companion:
    // exactly the columns Player::CanUseItem reads before it lets a character
    // learn from the item.
    struct TeachItem
    {
        int32_t allowableClass = -1;
        int32_t allowableRace = -1;
        bool hordeOnly = false;         // ITEM_FLAG2_FACTION_HORDE
        bool allianceOnly = false;      // ITEM_FLAG2_FACTION_ALLIANCE
        uint32_t requiredLevel = 0;
        uint32_t requiredSkill = 0;     // Riding (762) on a mount
        uint32_t requiredSkillRank = 0;
        uint32_t requiredSpell = 0;
        uint32_t requiredReputationFaction = 0;
        uint32_t requiredReputationRank = 0;
    };

    inline bool MeetsTeachItem(TeachItem const& item, CharacterFacts const& who)
    {
        if ((item.hordeOnly && !who.horde) || (item.allianceOnly && who.horde))
            return false;

        if ((uint32_t(item.allowableClass) & who.classMask) == 0 || (uint32_t(item.allowableRace) & who.raceMask) == 0)
            return false;

        if (who.level < item.requiredLevel)
            return false;

        if (item.requiredSkill)
        {
            uint32_t const value = who.SkillValue(item.requiredSkill);
            if (!value || value < item.requiredSkillRank)
                return false;
        }

        if (item.requiredSpell && !who.HasSpell(item.requiredSpell))
            return false;

        if (item.requiredReputationFaction && who.ReputationRank(item.requiredReputationFaction) < item.requiredReputationRank)
            return false;

        return true;
    }

    // One SkillLineAbility row of the spell: who the client itself would let
    // have it (a Warhorse is a paladin's, whoever's account it sits on).
    struct AbilityMask
    {
        uint32_t raceMask = 0;      // 0 = every race
        uint32_t classMask = 0;     // 0 = every class
    };

    // Everything that decides whether a character may be handed a mount or a
    // companion its account already owns.
    struct SpellGate
    {
        std::vector<AbilityMask> abilities;     // empty = no restriction
        std::vector<TeachItem> teachers;        // the items that teach it; empty = trainer or quest taught
        uint32_t spellLevel = 0;                // only read when nothing teaches it
    };

    // An account-wide mount or companion is taught to a character only when
    // that character could have learned it itself: the race, faction, level,
    // riding and reputation rules stay exactly where they were. With several
    // teaching items (a Horde and an Alliance copy, a hub copy) one that the
    // character could use is enough.
    inline bool CanTeachCollectedSpell(SpellGate const& gate, CharacterFacts const& who)
    {
        if (!gate.abilities.empty())
        {
            bool const fits = std::any_of(gate.abilities.begin(), gate.abilities.end(), [&](AbilityMask const& ability)
            {
                return (!ability.raceMask || (ability.raceMask & who.raceMask)) &&
                    (!ability.classMask || (ability.classMask & who.classMask));
            });
            if (!fits)
                return false;
        }

        if (gate.teachers.empty())
            return who.level >= gate.spellLevel;

        return std::any_of(gate.teachers.begin(), gate.teachers.end(), [&](TeachItem const& item)
        {
            return MeetsTeachItem(item, who);
        });
    }

    // ------------------------------------------------------------- appearances

    // ItemClass / InventoryType values, as in ItemTemplate.h.
    constexpr uint32_t ItemClassWeapon = 2;
    constexpr uint32_t ItemClassArmor = 4;

    // Inventory types that never carry an appearance: the same list the
    // transmogrifier refuses on either side of a transmogrification.
    constexpr bool IsAppearanceInventoryType(uint32_t inventoryType)
    {
        switch (inventoryType)
        {
            case 0:     // INVTYPE_NON_EQUIP
            case 2:     // INVTYPE_NECK
            case 11:    // INVTYPE_FINGER
            case 12:    // INVTYPE_TRINKET
            case 18:    // INVTYPE_BAG
            case 24:    // INVTYPE_AMMO
            case 27:    // INVTYPE_QUIVER
            case 28:    // INVTYPE_RELIC
                return false;
            default:
                return inventoryType < 29;
        }
    }

    struct WearItem
    {
        uint32_t itemClass = 0;
        uint32_t inventoryType = 0;
        uint32_t displayId = 0;
        int32_t allowableClass = -1;
        int32_t allowableRace = -1;
        bool hordeOnly = false;
        bool allianceOnly = false;
        uint32_t proficiencySkill = 0;  // ItemTemplate::GetSkill(): 0 for a cloak, a shirt, a tabard, a held item
    };

    // Whether the item has a look at all: armour or a weapon, worn in a slot
    // other players see, with a model behind it.
    inline bool IsAppearanceItem(WearItem const& item)
    {
        return (item.itemClass == ItemClassWeapon || item.itemClass == ItemClassArmor) &&
            item.displayId != 0 && IsAppearanceInventoryType(item.inventoryType);
    }

    // "An item the character can wear": its faction, class and race allow it
    // and the character has the armour or weapon proficiency. Level,
    // profession and reputation requirements are left to the transmogrifier,
    // which checks them when the appearance is applied; a look is collected
    // by whoever the item bound to, whatever level they were.
    inline bool CanCollectAppearance(WearItem const& item, CharacterFacts const& who)
    {
        if (!IsAppearanceItem(item))
            return false;

        if ((item.hordeOnly && !who.horde) || (item.allianceOnly && who.horde))
            return false;

        if ((uint32_t(item.allowableClass) & who.classMask) == 0 || (uint32_t(item.allowableRace) & who.raceMask) == 0)
            return false;

        if (item.proficiencySkill && !who.SkillValue(item.proficiencySkill))
            return false;

        return true;
    }

    // Putting an item on collects its look when the item is bound by then, or
    // when it is one that never binds. Most gear on a realm that unbound its
    // items is of that second kind: wearing it is all there is to go by.
    inline bool IsCollectedWhenWorn(bool neverBinds, bool isBound)
    {
        return neverBinds || isBound;
    }

    // -------------------------------------------------------------------- toys

    // What the item row says about the spell a toy casts.
    struct ToySpell
    {
        uint32_t spellId = 0;
        uint32_t trigger = 0;               // ITEM_SPELLTRIGGER_*, 0 = on use
        int32_t cooldown = -1;              // ms; -1 = the spell's own
        uint32_t category = 0;
        int32_t categoryCooldown = -1;      // ms
    };

    // A toy is an item with a use effect: the first on-use spell of the row is
    // what the toy box casts. Charges are ignored - a toy in the box is never
    // used up, which is the whole point of putting it there.
    inline ToySpell const* FindToySpell(ToySpell const* spells, size_t count)
    {
        for (size_t i = 0; i < count; ++i)
            if (spells[i].spellId && spells[i].trigger == 0)
                return &spells[i];

        return nullptr;
    }

    // ---------------------------------------------------------------- the wire

    // An addon message is 255 bytes with its prefix. "CCGAME\t" and a four
    // letter tag with its colon take twelve of them; the rest, less some
    // slack, is the payload.
    constexpr size_t MaxPayload = 236;

    inline std::string ToBase36(uint32_t value)
    {
        static constexpr char Digits[] = "0123456789abcdefghijklmnopqrstuvwxyz";
        if (!value)
            return "0";

        std::string text;
        while (value)
        {
            text.insert(text.begin(), Digits[value % 36]);
            value /= 36;
        }
        return text;
    }

    inline bool FromBase36(std::string_view text, uint32_t& value)
    {
        if (text.empty() || text.size() > 7)
            return false;

        uint64_t result = 0;
        for (char c : text)
        {
            uint32_t digit;
            if (c >= '0' && c <= '9')
                digit = uint32_t(c - '0');
            else if (c >= 'a' && c <= 'z')
                digit = uint32_t(c - 'a') + 10;
            else if (c >= 'A' && c <= 'Z')
                digit = uint32_t(c - 'A') + 10;
            else
                return false;
            result = result * 36 + digit;
        }

        if (result > 0xFFFFFFFFull)
            return false;

        value = uint32_t(result);
        return true;
    }

    // A list of ids packed for the wire: ascending, comma separated, base 36,
    // the first of each chunk written whole and every later one as the
    // distance from the one before it. A chunk stands on its own - losing one
    // or reading them out of order costs that chunk's ids and nothing else -
    // and a collection of neighbouring ids costs two or three bytes an entry
    // instead of seven.
    //
    // `ids` is sorted and stripped of duplicates in place. No chunk is longer
    // than `maxPayload` less `headSize` (what the caller writes in front of it).
    inline std::vector<std::string> EncodeIdChunks(std::vector<uint32_t>& ids, size_t headSize = 0, size_t maxPayload = MaxPayload)
    {
        std::sort(ids.begin(), ids.end());
        ids.erase(std::unique(ids.begin(), ids.end()), ids.end());

        size_t const room = maxPayload > headSize + 8 ? maxPayload - headSize : 8;

        std::vector<std::string> chunks;
        std::string chunk;
        uint32_t previous = 0;
        for (uint32_t id : ids)
        {
            std::string next = ToBase36(chunk.empty() ? id : id - previous);
            if (!chunk.empty() && chunk.size() + 1 + next.size() > room)
            {
                chunks.push_back(std::move(chunk));
                chunk.clear();
                next = ToBase36(id);
            }

            if (!chunk.empty())
                chunk += ',';
            chunk += next;
            previous = id;
        }

        if (!chunk.empty())
            chunks.push_back(std::move(chunk));

        return chunks;
    }

    // The reader's half, as the client implements it. False on anything that
    // EncodeIdChunks could not have written.
    inline bool DecodeIdChunk(std::string_view chunk, std::vector<uint32_t>& out)
    {
        uint64_t previous = 0;
        bool first = true;
        while (!chunk.empty())
        {
            size_t const comma = chunk.find(',');
            std::string_view const token = chunk.substr(0, comma);
            chunk = comma == std::string_view::npos ? std::string_view() : chunk.substr(comma + 1);

            uint32_t value;
            if (!FromBase36(token, value))
                return false;

            uint64_t const id = first ? value : previous + value;
            if (id > 0xFFFFFFFFull || (!first && !value))
                return false;

            out.push_back(uint32_t(id));
            previous = id;
            first = false;
        }

        return !first;
    }

    // "<slot>=<item>" pairs of a transmogrify request: "0=16963;4=0". Slots
    // are equipment slots (0 head .. 18 tabard), an item of 0 restores the
    // slot's own look. False when the text is not such a list or names a slot
    // twice.
    struct SlotChoice
    {
        uint8_t slot = 0;
        uint32_t item = 0;
    };

    inline bool ParseSlotChoices(std::string_view text, std::vector<SlotChoice>& out)
    {
        auto parseNumber = [](std::string_view token, uint32_t& value)
        {
            if (token.empty() || token.size() > 9)
                return false;

            value = 0;
            for (char c : token)
            {
                if (c < '0' || c > '9')
                    return false;
                value = value * 10 + uint32_t(c - '0');
            }
            return true;
        };

        uint32_t seen = 0;
        while (!text.empty())
        {
            size_t const end = text.find(';');
            std::string_view const pair = text.substr(0, end);
            text = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
            if (pair.empty())
                continue;

            size_t const equals = pair.find('=');
            if (equals == std::string_view::npos)
                return false;

            uint32_t slot, item;
            if (!parseNumber(pair.substr(0, equals), slot) || !parseNumber(pair.substr(equals + 1), item))
                return false;

            if (slot >= 19 || (seen & (1u << slot)))
                return false;

            seen |= 1u << slot;
            out.push_back({ uint8_t(slot), item });
        }

        return !out.empty();
    }
}

#endif // TRINITYCORE_ACCOUNT_COLLECTION_RULES_H
