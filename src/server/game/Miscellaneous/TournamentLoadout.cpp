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

// The tournament battleground loadout: what a character fights in once it steps
// into a tournament-pool battleground or arena, and how it gets its own gear
// back afterwards - whichever way it leaves, including the ways it did not choose.
//
// Going in, every equippable item the character has - worn or carried - is
// answered in this order:
//
//   1. it has a tournament twin (`item_tournament_link`)  -> the twin,
//   2. it is a weapon, a shield or a holdable with no twin -> one of the SAME
//      shape off the STARTER VENDORS' shelves (a one-handed axe for a one-handed
//      axe, a bow for a bow), no better than the class template's piece,
//   3. anything else worn with no twin                    -> the same slot from
//      its class's starter template (`tournament_loadout_template`: the gear
//      Startrogue, Startwarrior and the rest are wearing),
//   4. what that offered cannot be equipped - unique, no proficiency, the wrong
//      armour, an off hand behind a two-hander - -> a field kit piece for the
//      slot, and nothing at all when the kit has none for it (neck, rings and
//      trinkets have none),
//
// A spare in the BAGS is answered the same way, measured against the slot it
// would go in: its twin, one of the same shape off the starter vendors, or the
// class template's piece. Somebody who packed a second weapon still has a second
// weapon, a tournament one - and only what none of those can answer is put away
// for the match, so nothing untwinned can be swapped in mid-fight.
//
// An EMPTY equipment slot is dressed from the class template too: somebody who
// walked in without a neck, rings or trinkets fights in the tournament's and
// loses them again on the way out. Shirts and tabards are nobody's business.
//
// And a named few are left exactly where they are, worn or packed
// (Centurion.Tournament.BgKeepItems): the warlock's spellstones and firestones,
// which are conjured out of a soul shard rather than bought. No shop stocks one,
// so no twin exists to answer it with, and a wand is no substitute for it.
//
// The originals are neither destroyed nor rebuilt from a description: the item
// rows are moved aside exactly as an account bank deposit moves them
// (Accounts/AccountBankMgr.cpp) and handed back with their enchants, charges,
// durability and guids intact. Every move is written to
// `character_tournament_loadout` in the same transaction that makes it, so a
// logout, a disconnect, a crash or a restart mid-match all end the same way: the
// next login gives the character its own gear back.
//
// And none of it leaves with a world-mode character: SweepTournamentItems takes
// every tournament item off one that is outside a tournament match, on the way
// out and again at every login. The rows are the bookkeeping; the sweep is the
// guarantee that survives a realm being killed outright, a row nobody wrote, or
// an item handed over inside the match.
//
// One more match rule lives here because it starts and ends at the same moments:
// no consumable works inside except the tournament PvP ones, a meal, a bandage
// and a rogue's poisons - and those last cost nothing while the match lasts.
//
// A world-mode character is lent nothing from the tournament's spellbook. It
// borrowed the eat/drink/bandage a tournament character knows innately, once,
// and the loan did not survive contact with the realm: the un-learn lived in
// memory until the character's next save, while the row that recorded the debt
// was deleted at once, so any crash or hard restart in between left the spell in
// `character_spell` with nothing left to say it was borrowed. A character that
// kept one kept it for good, and silently - every later match found it already
// known, taught nothing and wrote nothing down. It eats, drinks and bandages out
// of its own bags instead, which costs it nothing either (KeepsCastItem) and was
// what the loan was for.
//
// None of it runs unless Centurion.Tournament.Enable is on AND the match came
// from the tournament queue pool (Battleground::IsTournamentPool).

#include "Miscellaneous/TournamentMode.h"
#include "Bag.h"
#include "Battleground.h"
#include "Chat.h"
#include "Config.h"
#include "DBCStores.h"
#include "DatabaseEnv.h"
#include "Item.h"
#include "ItemTemplate.h"
#include "KingsMenagerie.h"
#include "Log.h"
#include "Mail.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "StringConvert.h"
#include "StringFormat.h"
#include "Timer.h"
#include "Util.h"
#include "World.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include <algorithm>
#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Tournament
{
namespace
{
    // Row kinds in `character_tournament_loadout`.
    enum LoadoutRowKind : uint8
    {
        LOADOUT_ROW_STASHED    = 0,   // an original that was taken off or out
        LOADOUT_ROW_SUBSTITUTE = 1,   // an item this system issued in its place
        LOADOUT_ROW_SPELL      = 2    // a spell this system taught for the match.
                                      // Nothing writes these any more; they are
                                      // still read so a character caught inside a
                                      // match by the build that dropped the loan
                                      // is not left holding it.
    };

    struct LoadoutSettings
    {
        bool Enabled = true;
        bool BanConsumables = true;
        std::unordered_set<uint32> AllowedConsumables;
        // Battleground types whose tournament matches ban no consumables at all.
        std::unordered_set<uint32> ConsumablesFreeIn;
        // Equippable items the loadout does not touch at all - the whitelist a
        // character's own gear can be on. A warlock's spellstones and firestones
        // are conjured out of a soul shard rather than bought, so no vendor
        // stocks them and no twin exists to stand in for one.
        std::unordered_set<uint32> KeptItems;
        // The vendors a replacement weapon may come from, matched on
        // creature_template.subname: "Starter 1H Melee Weapons", "Starter
        // Shields", "Starter Wands" and the rest of that shop front.
        std::string StarterVendorSubname;
    };

    LoadoutSettings LoadoutConfig;

    // A comma-separated list of item entries out of the config. A token that is
    // not a number is named in the log rather than quietly dropped, so a typo in
    // a list of numbers is findable.
    void ReadEntryList(char const* key, char const* defaultValue, std::unordered_set<uint32>& out)
    {
        std::string const raw = sConfigMgr->GetStringDefault(key, defaultValue);
        for (std::string_view token : Trinity::Tokenize(raw, ',', false))
        {
            Optional<uint32> const entry = Trinity::StringTo<uint32>(token);
            if (!entry)
            {
                TC_LOG_ERROR("server.loading", "{}: ignoring '{}', not a number.", key, token);
                continue;
            }

            out.insert(*entry);
        }
    }

    // class << 8 | equipment slot -> item entry. Read-only once loaded.
    std::unordered_map<uint16, uint32> TemplateGear;
    // The field kit's pieces by inventory type, highest required level first.
    // Built from the item templates rather than from a table of its own: the
    // kit's entry block is a constant (ItemTemplate.h), so the pool follows the
    // item data instead of a list somebody has to maintain in two places.
    std::unordered_map<uint32 /*InventoryType*/, std::vector<uint32>> KitPieces;

    // The starter vendors' weapon rack, by class and subclass, highest item
    // level first. A hand that held a one-handed axe gets a one-handed axe back:
    // the class template can only offer one shape per slot, and its sword is no
    // answer for somebody who fights with axes.
    //
    // ONLY what the starter vendors sell - "Starter 1H Melee Weapons", "Starter
    // Shields", "Starter Wands" and their neighbours, nothing above item level
    // 63. The tournament also sells Grand Marshal epics, and drawing the shape
    // match from every tournament weapon handed a hunter a Crunched Grand
    // Marshal's Dirk for the dagger in its off hand.
    std::unordered_map<uint32 /*class << 8 | subclass*/, std::vector<uint32>> TournamentWeapons;
    // Whether this realm has the stash table at all. Probed at load: a realm
    // without it never queries it, and every path here does nothing.
    bool StashTablePresent = false;

    // Characters wearing a loadout right now. The database is the record that
    // survives a restart; this is what the hot paths ask.
    std::mutex ActiveLoadoutMutex;
    std::unordered_set<ObjectGuid> ActiveLoadouts;

    // Characters whose gear was handed back while they were on their way out of
    // the battleground map. The field values are right the moment the swap ends,
    // but a client in the middle of a world port can be shown the old weapon
    // until something makes the server say it again - which is why logging out
    // and back in used to be the cure. Refreshed on the first update after the
    // character is back in a world, by the tournament player script.
    std::atomic<size_t> PendingVisualCount{ 0 };
    std::mutex PendingVisualMutex;
    std::unordered_set<ObjectGuid> PendingVisuals;

    // Set while this thread is dressing or undressing a character, so the
    // battleground armour lock (Player.cpp IsBattlegroundEquipChangeAllowed)
    // stands aside for it - inside a battleground only weapons and trinkets may
    // change hands, and this is the one pass that has to change everything. A
    // swap runs start to finish on the map thread that owns the player, so one
    // pointer per thread says all of it.
    thread_local Player const* SwapInProgress = nullptr;

    struct SwapGuard
    {
        explicit SwapGuard(Player const* player) : Previous(SwapInProgress) { SwapInProgress = player; }
        ~SwapGuard() { SwapInProgress = Previous; }

        SwapGuard(SwapGuard const&) = delete;
        SwapGuard& operator=(SwapGuard const&) = delete;

        Player const* Previous;
    };

    uint16 TemplateKey(uint8 playerClass, uint8 slot)
    {
        return uint16((uint16(playerClass) << 8) | slot);
    }

    uint16 PackPosition(uint8 bag, uint8 slot)
    {
        return uint16((uint16(bag) << 8) | slot);
    }

    void MarkActive(ObjectGuid guid, bool active)
    {
        std::lock_guard<std::mutex> lock(ActiveLoadoutMutex);
        if (active)
            ActiveLoadouts.insert(guid);
        else
            ActiveLoadouts.erase(guid);
    }

    void MarkVisualsStale(ObjectGuid guid)
    {
        std::lock_guard<std::mutex> lock(PendingVisualMutex);
        PendingVisuals.insert(guid);
        PendingVisualCount.store(PendingVisuals.size(), std::memory_order_relaxed);
    }

    // Every position a character can keep an item in: what it is wearing, its
    // bags and their contents, the bank and its bags. The keyring holds keys.
    void ForEachHeldItem(Player* player, std::function<void(uint8 /*bag*/, uint8 /*slot*/, Item*)> const& visit)
    {
        auto const visitRange = [&](uint8 bag, uint8 first, uint8 last)
        {
            for (uint8 slot = first; slot < last; ++slot)
                if (Item* item = player->GetItemByPos(bag, slot))
                    visit(bag, slot, item);
        };

        visitRange(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_START, EQUIPMENT_SLOT_END);
        visitRange(INVENTORY_SLOT_BAG_0, INVENTORY_SLOT_ITEM_START, INVENTORY_SLOT_ITEM_END);
        visitRange(INVENTORY_SLOT_BAG_0, BANK_SLOT_ITEM_START, BANK_SLOT_ITEM_END);

        auto const visitBags = [&](uint8 first, uint8 last)
        {
            for (uint8 bag = first; bag < last; ++bag)
                if (Bag const* container = player->GetBagByPos(bag))
                    for (uint32 slot = 0; slot < container->GetBagSize(); ++slot)
                        if (Item* item = player->GetItemByPos(bag, uint8(slot)))
                            visit(bag, uint8(slot), item);
        };

        visitBags(INVENTORY_SLOT_BAG_START, INVENTORY_SLOT_BAG_END);
        visitBags(BANK_SLOT_BAG_START, BANK_SLOT_BAG_END);
    }

    // Shirts and tabards carry no fight in them - a guild's colours and a red
    // shirt - so the loadout leaves them on. Bags, quivers and ammo are not gear
    // either, and taking a bag would take everything inside it along.
    bool IsLoadoutRelevant(ItemTemplate const* proto)
    {
        if (!proto)
            return false;

        switch (proto->InventoryType)
        {
            case INVTYPE_NON_EQUIP:
            case INVTYPE_BODY:
            case INVTYPE_TABARD:
            case INVTYPE_BAG:
            case INVTYPE_AMMO:
            case INVTYPE_QUIVER:
                return false;
            default:
                return true;
        }
    }

    // The whitelist proper: items the loadout leaves exactly where they are,
    // worn or packed, named by entry in Centurion.Tournament.BgKeepItems. What
    // belongs on it is what a class makes for itself - a warlock's spellstone
    // and firestone, conjured out of a soul shard and worn in the relic slot.
    // No vendor sells one, so there is no tournament twin to answer it with, and
    // the swap would otherwise put the stone away and hand back a wand.
    //
    // Either side of a world/tournament pair passes on whichever one the config
    // names, and the pairing is resolved here rather than folded into the list
    // at load time for the reason IsConsumableAllowedInMatch gives: the config
    // is read near the top of SetInitialWorldSettings and the item links near
    // the bottom, so on a cold start there would be nothing to fold in.
    bool IsKeptItem(uint32 entry)
    {
        if (LoadoutConfig.KeptItems.count(entry) != 0)
            return true;

        uint32 const counterpart = GetCounterpartItem(entry);
        return counterpart && LoadoutConfig.KeptItems.count(counterpart) != 0;
    }

    // What the field kit may offer for an equipment slot, in the order it is
    // tried. CanEquipNewItem has the last word on every candidate, so nothing
    // here needs to know about armour proficiency, class or race.
    std::vector<uint32> InventoryTypesForSlot(uint8 slot)
    {
        switch (slot)
        {
            case EQUIPMENT_SLOT_HEAD:      return { INVTYPE_HEAD };
            case EQUIPMENT_SLOT_SHOULDERS: return { INVTYPE_SHOULDERS };
            case EQUIPMENT_SLOT_CHEST:     return { INVTYPE_CHEST, INVTYPE_ROBE };
            case EQUIPMENT_SLOT_WAIST:     return { INVTYPE_WAIST };
            case EQUIPMENT_SLOT_LEGS:      return { INVTYPE_LEGS };
            case EQUIPMENT_SLOT_FEET:      return { INVTYPE_FEET };
            case EQUIPMENT_SLOT_WRISTS:    return { INVTYPE_WRISTS };
            case EQUIPMENT_SLOT_HANDS:     return { INVTYPE_HANDS };
            case EQUIPMENT_SLOT_BACK:      return { INVTYPE_CLOAK };
            case EQUIPMENT_SLOT_MAINHAND:  return { INVTYPE_WEAPON, INVTYPE_WEAPONMAINHAND, INVTYPE_2HWEAPON };
            // No held-in-off-hand: the pool's are vanity (Red Rose, sparklers,
            // Stitches' Femur) with no stats, handed to every caster and to
            // anyone whose weapons were refused. A caster holds nothing.
            case EQUIPMENT_SLOT_OFFHAND:   return { INVTYPE_WEAPON, INVTYPE_WEAPONOFFHAND, INVTYPE_SHIELD };
            case EQUIPMENT_SLOT_RANGED:    return { INVTYPE_RANGED, INVTYPE_RANGEDRIGHT, INVTYPE_THROWN, INVTYPE_RELIC };
            default:                       return { };   // neck, rings, trinkets: the kit has none
        }
    }

    uint32 WeaponKey(uint32 itemClass, uint32 subClass)
    {
        return (itemClass << 8) | subClass;
    }

    bool IsHandSlot(uint8 slot)
    {
        return slot == EQUIPMENT_SLOT_MAINHAND || slot == EQUIPMENT_SLOT_OFFHAND || slot == EQUIPMENT_SLOT_RANGED;
    }

    // A hand's inventory types for a chosen weapon shape (the Rift's armsmaster).
    std::vector<uint32> HandTypes(uint8 slot, RiftWeaponShape shape)
    {
        bool const main = slot == EQUIPMENT_SLOT_MAINHAND;
        switch (shape)
        {
            case RiftWeaponShape::OneHandShield: return main ? std::vector<uint32>{ INVTYPE_WEAPON, INVTYPE_WEAPONMAINHAND } : std::vector<uint32>{ INVTYPE_SHIELD };
            case RiftWeaponShape::DualWield:     return main ? std::vector<uint32>{ INVTYPE_WEAPON, INVTYPE_WEAPONMAINHAND } : std::vector<uint32>{ INVTYPE_WEAPON, INVTYPE_WEAPONOFFHAND };
            case RiftWeaponShape::TwoHand:       return main ? std::vector<uint32>{ INVTYPE_2HWEAPON } : std::vector<uint32>{};
            case RiftWeaponShape::DualTwoHand:   return { INVTYPE_2HWEAPON };
            case RiftWeaponShape::OneHand:       return main ? std::vector<uint32>{ INVTYPE_WEAPON, INVTYPE_WEAPONMAINHAND } : std::vector<uint32>{};
            default:                             return InventoryTypesForSlot(slot);
        }
    }

    // A kit piece the character could hold at `maxLevel`: its class, race and
    // level, and the weapon or shield skill (CanUseItem leaves that to equipping).
    bool CanHoldKitPiece(Player* player, ItemTemplate const* proto, uint32 maxLevel)
    {
        if (!proto || proto->RequiredLevel > maxLevel || player->CanUseItem(proto) != EQUIP_ERR_OK)
            return false;
        uint32 const skill = proto->GetSkill();
        return !skill || player->GetSkillValue(skill) > 0;
    }

    // The first kit piece of these inventory types for this slot the character
    // can actually put on (of `subClass`, a weapon type, unless -1).
    uint32 PickKitPieceOf(Player* player, uint8 slot, uint32 maxLevel, bool swap, std::vector<uint32> const& types, int32 subClass)
    {
        for (uint32 invType : types)
        {
            auto itr = KitPieces.find(invType);
            if (itr == KitPieces.end())
                continue;

            // Highest level first. Within the best piece's 5-level bracket, the
            // heaviest armour the character can wear: a warrior at 45 had been
            // handed whichever of cloth, mail or plate came first by entry.
            uint32 best = 0;
            ItemTemplate const* bestProto = nullptr;
            for (uint32 entry : itr->second)
            {
                ItemTemplate const* proto = sObjectMgr->GetItemTemplate(entry);
                if (!proto || proto->RequiredLevel > maxLevel)
                    continue;
                if (subClass >= 0 && proto->Class == ITEM_CLASS_WEAPON && int32(proto->SubClass) != subClass)
                    continue;
                if (bestProto && proto->RequiredLevel + 5 <= bestProto->RequiredLevel)
                    break;
                if (bestProto && !(proto->Class == ITEM_CLASS_ARMOR && proto->SubClass > bestProto->SubClass))
                    continue;

                uint16 dest = 0;
                if (player->CanEquipNewItem(slot, dest, entry, swap) == EQUIP_ERR_OK)
                {
                    best = entry;
                    bestProto = proto;
                }
            }
            if (best)
                return best;
        }

        return 0;
    }

    // The first kit piece for this slot the character can actually put on, or 0:
    // the best for its level, or for `levelCap` when one is given (the Rift
    // dresses a character for the level its match starts at). `swap`: the slot
    // may be occupied - the piece would replace what is there. `weapons`: the
    // hands as the Rift's armsmaster was asked for - that shape and type, that
    // shape of any type, and for the main hand the kit's own pick after that.
    uint32 PickKitPiece(Player* player, uint8 slot, uint8 levelCap = 0, bool swap = false, RiftWeapons const* weapons = nullptr)
    {
        uint32 const maxLevel = levelCap ? std::min<uint32>(levelCap, player->GetLevel()) : player->GetLevel();
        if (weapons && weapons->Shape != RiftWeaponShape::Any && (slot == EQUIPMENT_SLOT_MAINHAND || slot == EQUIPMENT_SLOT_OFFHAND))
        {
            std::vector<uint32> const types = HandTypes(slot, weapons->Shape);
            if (weapons->SubClass >= 0)
                if (uint32 const piece = PickKitPieceOf(player, slot, maxLevel, swap, types, weapons->SubClass))
                    return piece;
            if (uint32 const piece = PickKitPieceOf(player, slot, maxLevel, swap, types, -1))
                return piece;
            if (slot == EQUIPMENT_SLOT_OFFHAND)
                return 0;
        }
        return PickKitPieceOf(player, slot, maxLevel, swap, InventoryTypesForSlot(slot), -1);
    }

    // An enchant, gem or bonus read off an original before it is put away, to
    // be put on whatever takes its place - the temporary slot with the rest. A
    // rogue who walks in poisoned fights poisoned: poisons carry the
    // arena-preserve flag, so the strip at the door (Battleground::AddPlayer ->
    // RemoveArenaEnchantments) spares them and this swap was the only thing that
    // ever took them off. The original keeps its own copy in the stash and gets
    // it back after the match; what goes onto the twin dies with the twin.
    //
    // A shaman's imbue, a sharpening stone and an oil carry no such flag and are
    // already gone by the time this runs, so there is nothing of theirs left
    // here to carry - which is the rule working, not an omission.
    constexpr std::array<EnchantmentSlot, 7> CarriedEnchantSlots = { {
        PERM_ENCHANTMENT_SLOT, TEMP_ENCHANTMENT_SLOT, SOCK_ENCHANTMENT_SLOT,
        SOCK_ENCHANTMENT_SLOT_2, SOCK_ENCHANTMENT_SLOT_3, BONUS_ENCHANTMENT_SLOT,
        PRISMATIC_ENCHANTMENT_SLOT
    } };

    struct CarriedEnchant
    {
        uint32 Id = 0;
        uint32 Duration = 0;
        uint32 Charges = 0;
    };

    // One item the loadout will touch, and what it will put in its place.
    // Everything read off the original is read HERE, while it is still in the
    // character's hands: by the time a substitute is issued the original has
    // been put away and its Item object is gone.
    struct LoadoutEntry
    {
        Item* Original = nullptr;   // valid only until the item is stashed; null for an empty slot being dressed
        uint8 Bag = 0;
        uint8 Slot = 0;
        uint32 Count = 1;
        uint32 Substitute = 0;      // the twin when there is one, else the class's template piece
        bool Worn = false;
        bool Twinned = false;       // the substitute above is this item's own tournament twin
        uint32 OriginalClass = 0;   // what the hand was holding, for the shape match below
        uint32 OriginalSubClass = 0;
        uint32 OriginalInventoryType = 0;
        std::array<CarriedEnchant, CarriedEnchantSlots.size()> Enchants = { };
    };

    // A hand keeps its shape: a one-handed axe comes back a one-handed axe, a
    // bow a bow, a shield a shield - the class template only has one weapon per
    // slot and its sword is no answer for somebody who fights with axes. Held to
    // the template piece's item level, so matching the shape cannot hand out
    // something better than the loadout is meant to give.
    // `slot` is the equipment slot the answer is measured against: the one the item
    // came off for a worn piece, or the one it WOULD go in for a spare in a bag.
    // `mustEquip` is false for a spare, which is going into a bag and has no
    // business being refused for a hand that is already full.
    uint32 PickTournamentWeapon(Player* player, LoadoutEntry const& entry, uint8 slot, bool mustEquip)
    {
        if (!entry.OriginalInventoryType || !IsHandSlot(slot))
            return 0;

        auto itr = TournamentWeapons.find(WeaponKey(entry.OriginalClass, entry.OriginalSubClass));
        if (itr == TournamentWeapons.end())
            return 0;

        uint32 cap = 0;
        if (ItemTemplate const* templateProto = sObjectMgr->GetItemTemplate(GetLoadoutTemplateItem(player->GetClass(), slot)))
            cap = templateProto->ItemLevel;

        bool const twoHanded = entry.OriginalInventoryType == INVTYPE_2HWEAPON;
        for (uint32 candidate : itr->second)
        {
            ItemTemplate const* proto = sObjectMgr->GetItemTemplate(candidate);
            if (!proto)
                continue;

            // Never turn one hand into two, or two into one: the other hand is
            // being answered by its own rule and the two have to agree.
            if ((proto->InventoryType == INVTYPE_2HWEAPON) != twoHanded)
                continue;

            if (cap && proto->ItemLevel > cap)
                continue;

            if (!mustEquip)
                return candidate;

            uint16 dest = 0;
            if (player->CanEquipNewItem(slot, dest, candidate, false) == EQUIP_ERR_OK)
                return candidate;
        }

        return 0;
    }

    // Which equipment slot a spare would go in, so a weapon in the bags can be
    // measured against the hand it belongs to and a spare chest against the
    // chest. NULL_SLOT for anything with no home - the loadout then has no
    // answer for it and it is put away instead.
    uint8 EquipmentSlotForInventoryType(uint32 inventoryType)
    {
        switch (inventoryType)
        {
            case INVTYPE_HEAD:            return EQUIPMENT_SLOT_HEAD;
            case INVTYPE_NECK:            return EQUIPMENT_SLOT_NECK;
            case INVTYPE_SHOULDERS:       return EQUIPMENT_SLOT_SHOULDERS;
            case INVTYPE_CHEST:
            case INVTYPE_ROBE:            return EQUIPMENT_SLOT_CHEST;
            case INVTYPE_WAIST:           return EQUIPMENT_SLOT_WAIST;
            case INVTYPE_LEGS:            return EQUIPMENT_SLOT_LEGS;
            case INVTYPE_FEET:            return EQUIPMENT_SLOT_FEET;
            case INVTYPE_WRISTS:          return EQUIPMENT_SLOT_WRISTS;
            case INVTYPE_HANDS:           return EQUIPMENT_SLOT_HANDS;
            case INVTYPE_FINGER:          return EQUIPMENT_SLOT_FINGER1;
            case INVTYPE_TRINKET:         return EQUIPMENT_SLOT_TRINKET1;
            case INVTYPE_CLOAK:           return EQUIPMENT_SLOT_BACK;
            case INVTYPE_WEAPON:
            case INVTYPE_2HWEAPON:
            case INVTYPE_WEAPONMAINHAND:  return EQUIPMENT_SLOT_MAINHAND;
            case INVTYPE_SHIELD:
            case INVTYPE_WEAPONOFFHAND:
            case INVTYPE_HOLDABLE:        return EQUIPMENT_SLOT_OFFHAND;
            case INVTYPE_RANGED:
            case INVTYPE_RANGEDRIGHT:
            case INVTYPE_THROWN:
            case INVTYPE_RELIC:           return EQUIPMENT_SLOT_RANGED;
            default:                      return NULL_SLOT;
        }
    }

    // The enchants, gems and bonuses the original was carrying go onto the item
    // that stands in for it - the character keeps what it paid for. A gem only
    // goes on when the substitute has that socket to put it in; a kit piece with
    // no sockets does not quietly gain three gems' worth of stats.
    void CarryEnchants(Player* player, LoadoutEntry const& entry, Item* issued)
    {
        ItemTemplate const* proto = issued->GetTemplate();
        if (!proto)
            return;

        for (size_t index = 0; index < CarriedEnchantSlots.size(); ++index)
        {
            CarriedEnchant const& carried = entry.Enchants[index];
            if (!carried.Id)
                continue;

            EnchantmentSlot const slot = CarriedEnchantSlots[index];
            if (slot >= SOCK_ENCHANTMENT_SLOT && slot <= SOCK_ENCHANTMENT_SLOT_3 &&
                !proto->Socket[slot - SOCK_ENCHANTMENT_SLOT].Color)
                continue;

            issued->SetEnchantment(slot, carried.Id, carried.Duration, carried.Charges);
            if (issued->IsEquipped())
                player->ApplyEnchantment(issued, slot, true);
        }
    }

    void CollectFrom(Player* player, uint8 bag, uint8 slot, bool worn, std::vector<LoadoutEntry>& out)
    {
        Item* item = player->GetItemByPos(bag, slot);
        if (!item)
        {
            // An empty equipment slot is dressed from the class's template: a
            // character that walked in without a neck, rings or trinkets fights
            // in the tournament's, and loses them again on the way out. Shirt and
            // tabard are not the loadout's business, and neither is bag space.
            if (!worn || slot == EQUIPMENT_SLOT_BODY || slot == EQUIPMENT_SLOT_TABARD)
                return;

            uint32 const piece = GetLoadoutTemplateItem(player->GetClass(), slot);
            if (!piece)
                return;

            LoadoutEntry empty;
            empty.Bag = bag;
            empty.Slot = slot;
            empty.Worn = true;
            empty.Substitute = piece;
            out.push_back(empty);
            return;
        }

        ItemTemplate const* proto = item->GetTemplate();
        if (!IsLoadoutRelevant(proto))
            return;

        if (IsKeptItem(proto->ItemId))
            return;                      // on the whitelist by entry: left alone

        // Made for one person, weaker than what the tournament sells, and works
        // in every match (scripts/Custom/kings_menagerie.cpp) but the Rift,
        // where everybody starts over in a level-10 kit.
        if (KingsMenagerie::IsPiece(proto->ItemId) && KingsMenagerie::IsFor(player)
            && !(player->GetBattleground() && player->GetBattleground()->GetTypeID(true) == BATTLEGROUND_SRF))
            return;

        uint32 const twin = GetItemForMode(proto->ItemId, true);
        if (twin == proto->ItemId)
            return;                      // already a tournament item: left alone

        LoadoutEntry entry;
        entry.Original = item;
        entry.Bag = bag;
        entry.Slot = slot;
        entry.Count = item->GetCount();
        entry.Worn = worn;
        entry.OriginalClass = proto->Class;
        entry.OriginalSubClass = proto->SubClass;
        entry.OriginalInventoryType = proto->InventoryType;

        for (size_t index = 0; index < CarriedEnchantSlots.size(); ++index)
        {
            EnchantmentSlot const enchantSlot = CarriedEnchantSlots[index];
            entry.Enchants[index].Id = item->GetEnchantmentId(enchantSlot);
            entry.Enchants[index].Duration = item->GetEnchantmentDuration(enchantSlot);
            entry.Enchants[index].Charges = item->GetEnchantmentCharges(enchantSlot);
        }

        if (twin)
        {
            entry.Substitute = twin;
            entry.Twinned = true;
        }
        else
        {
            // Worn or carried, the answer is the same: the class template's
            // piece for the slot this belongs in. A spare in the bags is
            // replaced rather than simply taken, so somebody who packed a second
            // weapon still has a second weapon - a tournament one.
            uint8 const homeSlot = worn ? slot : EquipmentSlotForInventoryType(proto->InventoryType);
            if (homeSlot != NULL_SLOT)
                entry.Substitute = GetLoadoutTemplateItem(player->GetClass(), homeSlot);
        }

        out.push_back(entry);
    }

    std::vector<LoadoutEntry> BuildLoadout(Player* player)
    {
        std::vector<LoadoutEntry> entries;

        // Worn first and in slot order, which puts the main hand before the off
        // hand: a two-hander has to settle before anything is offered the slot
        // it swallows. Empty slots are collected in the same pass, so they keep
        // their place in that order.
        for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
            CollectFrom(player, INVENTORY_SLOT_BAG_0, slot, true, entries);

        for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
            CollectFrom(player, INVENTORY_SLOT_BAG_0, slot, false, entries);

        for (uint8 bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
        {
            Bag const* container = player->GetBagByPos(bag);
            if (!container)
                continue;

            for (uint32 slot = 0; slot < container->GetBagSize(); ++slot)
                CollectFrom(player, bag, uint8(slot), false, entries);
        }

        return entries;
    }

    // Dynamic statements rather than prepared ones, deliberately: a realm
    // without these tables must still start, and a prepared statement for a
    // table that is not there is fatal at startup.
    void InsertRow(CharacterDatabaseTransaction& trans, ObjectGuid::LowType guid, LoadoutRowKind kind, uint32 id, uint16 position)
    {
        trans->Append(Trinity::StringFormat(
            "INSERT INTO character_tournament_loadout (guid, kind, id, position) VALUES ({}, {}, {}, {}) "
            "ON DUPLICATE KEY UPDATE position = VALUES(position)",
            guid, uint32(kind), id, uint32(position)).c_str());
    }

    // Player::EquipItem gives a dead character an item but not its stats, and
    // taking an item off always takes them away - so a swap on a dead
    // character (logged in as a ghost, restored from the GM command) would
    // leave it short until it relogged. What EquipItem holds back from the
    // dead, given here. Leaving a match resurrects before the swap.
    void ApplyStatsIfDead(Player* player, Item* item)
    {
        if (!item || player->IsAlive() || !item->IsEquipped())
            return;

        if (ItemTemplate const* proto = item->GetTemplate(); proto && proto->ItemSet)
            AddItemsSetItem(player, item);

        player->_ApplyItemMods(item, item->GetSlot(), true);
    }

    // A coat on a kit weapon - a rogue's poison, a shaman's imbue - read off it
    // with the time it has left (RemoveEnchantmentDurations writes that back to
    // the item first), to go onto the weapon that takes its place.
    struct WeaponCoat
    {
        uint32 Id = 0;
        uint32 Left = 0;
        uint32 Charges = 0;
    };

    WeaponCoat TakeCoat(Player* player, Item* weapon)
    {
        WeaponCoat coat;
        if (!weapon || !weapon->GetEnchantmentId(TEMP_ENCHANTMENT_SLOT))
            return coat;
        player->RemoveEnchantmentDurations(weapon);
        coat.Id = weapon->GetEnchantmentId(TEMP_ENCHANTMENT_SLOT);
        coat.Left = weapon->GetEnchantmentDuration(TEMP_ENCHANTMENT_SLOT);
        coat.Charges = weapon->GetEnchantmentCharges(TEMP_ENCHANTMENT_SLOT);
        return coat;
    }

    void PutCoat(Player* player, Item* weapon, WeaponCoat const& coat)
    {
        if (!weapon || !coat.Id || !coat.Left || weapon->GetTemplate()->Class != ITEM_CLASS_WEAPON)
            return;
        weapon->SetEnchantment(TEMP_ENCHANTMENT_SLOT, coat.Id, coat.Left, coat.Charges);
        player->ApplyEnchantment(weapon, TEMP_ENCHANTMENT_SLOT, true);
    }

    // The character keeps the item; the item simply stops being in its bags for
    // the length of the match. The same moves as an account bank deposit: out of
    // the inventory, out of `character_inventory`, and its own row written back,
    // so it stands on its own until it is asked for again.
    void StashOriginal(Player* player, LoadoutEntry const& entry, CharacterDatabaseTransaction& trans)
    {
        Item* item = entry.Original;
        if (!item)
            return;   // an empty slot being dressed has nothing to put away

        ObjectGuid::LowType const itemGuid = item->GetGUID().GetCounter();

        player->MoveItemFromInventory(entry.Bag, entry.Slot, true);
        item->DeleteFromInventoryDB(trans);
        item->SetGuidValue(ITEM_FIELD_CONTAINED, ObjectGuid::Empty);
        item->FSetState(ITEM_NEW);
        item->SaveToDB(trans);

        InsertRow(trans, player->GetGUID().GetCounter(), LOADOUT_ROW_STASHED, itemGuid, PackPosition(entry.Bag, entry.Slot));

        delete item;
    }

    // Returns true when something was actually issued.
    bool IssueSubstitute(Player* player, LoadoutEntry const& entry, CharacterDatabaseTransaction& trans, bool record)
    {
        uint32 wanted = entry.Substitute;
        Item* issued = nullptr;

        if (entry.Worn)
        {
            // In order: this item's own twin, then a tournament weapon of the
            // same shape for a hand, then the class's template piece, then a kit
            // piece - and an empty slot when even that cannot be worn (unique,
            // no proficiency, the wrong armour, an off hand behind a two-hander).
            std::vector<uint32> candidates;
            if (entry.Twinned && entry.Substitute)
                candidates.push_back(entry.Substitute);

            if (!entry.Twinned)
                if (uint32 const shaped = PickTournamentWeapon(player, entry, entry.Slot, true))
                    candidates.push_back(shaped);

            if (!entry.Twinned && entry.Substitute)
                candidates.push_back(entry.Substitute);
            else if (entry.Twinned)
                if (uint32 const fromTemplate = GetLoadoutTemplateItem(player->GetClass(), entry.Slot))
                    candidates.push_back(fromTemplate);

            if (uint32 const kit = PickKitPiece(player, entry.Slot))
                candidates.push_back(kit);

            uint16 dest = 0;
            wanted = 0;
            for (uint32 candidate : candidates)
            {
                if (player->CanEquipNewItem(entry.Slot, dest, candidate, false) != EQUIP_ERR_OK)
                    continue;

                wanted = candidate;
                break;
            }

            if (wanted)
            {
                issued = player->EquipNewItem(dest, wanted, true);
                ApplyStatsIfDead(player, issued);
            }
        }
        else
        {
            // A spare follows the same order as a worn piece: its own twin, then
            // one of the same shape off the starter vendors, then the class
            // template's piece for the slot it belongs in. Only what none of
            // those can answer is simply put away. It goes into a bag, not onto
            // the character, so nothing here is asked whether it can be equipped.
            if (!entry.Twinned)
                if (uint32 const shaped = PickTournamentWeapon(player, entry, EquipmentSlotForInventoryType(entry.OriginalInventoryType), false))
                    wanted = shaped;

            if (!wanted)
                return false;

            ItemPosCountVec dest;
            if (player->CanStoreNewItem(entry.Bag, entry.Slot, dest, wanted, entry.Count) != EQUIP_ERR_OK &&
                player->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, wanted, entry.Count) != EQUIP_ERR_OK)
                return false;

            issued = player->StoreNewItem(dest, wanted, true);
        }

        if (!issued)
            return false;

        CarryEnchants(player, entry, issued);

        if (record)
            InsertRow(trans, player->GetGUID().GetCounter(), LOADOUT_ROW_SUBSTITUTE, issued->GetGUID().GetCounter(),
                PackPosition(issued->GetBagSlot(), issued->GetSlot()));

        return true;
    }

    // A rogue's poisons are its weapon imbue, not a consumable the tournament is
    // trying to keep out of the match: every other melee class puts an imbue on
    // by casting a spell, for nothing, as often as it likes. A rogue buys its
    // own in the world, and a match that both took the coat off at the door and
    // refused to let it be put back on was a rogue fighting every battleground
    // on this realm without poisons at all.
    //
    // Recognised by what the item DOES, the same way Player::CastItemCombatSpell
    // recognises one at the other end: the use spell coats the weapon
    // (SPELL_EFFECT_ENCHANT_ITEM_TEMPORARY) and the enchant it lays down procs a
    // spell that dispels as a poison. A sharpening stone, a weightstone and an
    // oil all coat a weapon too, and none of them answer the second half.
    bool IsPoisonConsumable(ItemTemplate const* proto)
    {
        if (!proto)
            return false;

        for (uint8 i = 0; i < MAX_ITEM_PROTO_SPELLS; ++i)
        {
            SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(proto->Spells[i].SpellId);
            if (!spellInfo)
                continue;

            for (SpellEffectInfo const& spellEffectInfo : spellInfo->GetEffects())
            {
                if (spellEffectInfo.Effect != SPELL_EFFECT_ENCHANT_ITEM_TEMPORARY)
                    continue;

                SpellItemEnchantmentEntry const* enchant = sSpellItemEnchantmentStore.LookupEntry(uint32(spellEffectInfo.MiscValue));
                if (!enchant)
                    continue;

                for (uint8 effect = 0; effect < MAX_ITEM_ENCHANTMENT_EFFECTS; ++effect)
                {
                    if (enchant->Effect[effect] != ITEM_ENCHANTMENT_TYPE_COMBAT_SPELL)
                        continue;

                    SpellInfo const* proc = sSpellMgr->GetSpellInfo(enchant->EffectArg[effect]);
                    if (proc && proc->Dispel == DISPEL_POISON)
                        return true;
                }
            }
        }

        return false;
    }

    // Eat, drink and bandage out of a character's own bags, for free - and a
    // rogue's poisons on the same terms, for the reason above. A
    // tournament character has those as spells and spends nothing on them, so
    // somebody who reaches into their pack instead is not spending anything
    // either - the item is used and stays where it is (Spell::TakeCastItem
    // asks). For a world character this is the whole of it: it is lent no
    // spells, and its own food, drink and bandages are what it fights with.
    //
    // Judged by what the item DOES, never by its subclass. Morning Glory Dew and
    // Roasted Quail are class 0 subclass 0 - the classic ranks sit on the plain
    // consumable subclass, where the later ones use Food & Drink and Bandage -
    // so a subclass test refused a drink at the door with "you can't do that
    // right now" while letting the modern rank through.
    //
    // Food and drink are told apart from an elixir the way the core tells them
    // apart everywhere else (Player.cpp, Unit.cpp): a regeneration aura that
    // ends when you stand up. Mageblood and its like restore mana over time too
    // and are not a meal - nor is a healthstone, and an endless one would be a
    // hole in the no-consumables rule rather than a convenience.
    bool IsFreeMatchConsumable(ItemTemplate const* proto)
    {
        if (!proto || proto->Class != ITEM_CLASS_CONSUMABLE)
            return false;

        if (IsPoisonConsumable(proto))
            return true;

        bool eatOrDrink = false;
        for (uint8 i = 0; i < MAX_ITEM_PROTO_SPELLS; ++i)
        {
            SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(proto->Spells[i].SpellId);
            if (!spellInfo)
                continue;

            // A bandage is let through on its mechanic alone: the classic ranks
            // carry no arena flag, and refusing Heavy Linen in a match a
            // tournament character bandages freely in would be a strange thing
            // to explain.
            if (spellInfo->Mechanic == MECHANIC_BANDAGE)
                return true;

            if ((spellInfo->HasAura(SPELL_AURA_MOD_REGEN) || spellInfo->HasAura(SPELL_AURA_MOD_POWER_REGEN)) &&
                (spellInfo->AuraInterruptFlags & AURA_INTERRUPT_FLAG_NOT_SEATED))
                eatOrDrink = true;
        }

        if (!eatOrDrink)
            return false;

        // Buff food is outlawed, by the realm's own hand: the arena flag has been
        // cleared off everything that grants Well Fed - Grilled Squid, Nightfin
        // Soup, Smoked Desert Dumplings and the rest read 0 - while plain food
        // and drink keep it. So a meal has to carry that flag, or be conjured,
        // which no buff food is. The behaviour test above does the other half:
        // a flagged healthstone is not a meal and never reaches this line.
        return proto->HasFlag(ITEM_FLAG_IGNORE_DEFAULT_ARENA_RESTRICTIONS) || proto->IsConjuredConsumable();
    }

    // Chromie keeps the tournament's clock, so she is the one who explains what
    // just happened to a world-mode character's gear. Tournament characters have
    // always lived by these rules and are told nothing.
    //
    // The same packet the Gurubashi ring sends (scripts/Custom/custom_gurubashi_arena.cpp,
    // WhisperFromChromi): CHAT_MSG_WHISPER_FOREIGN from a PLAYER guid, so the
    // client reads it as an ordinary whisper from somebody called Chromie rather
    // than as a creature's monster-whisper, and it lands in the same place her
    // other lines do. The two cannot share code - game/ cannot call into scripts -
    // so they have to be kept in step by hand.
    char const* const ChromieName = "Chromie";

    void WhisperAsChromie(Player* player, std::string const& message)
    {
        ObjectGuid const chromieGuid = ObjectGuid::Create<HighGuid::Player>(1);
        WorldPacket data;
        ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER_FOREIGN, LANG_UNIVERSAL, chromieGuid, player->GetGUID(), message, 0, ChromieName);
        player->SendDirectMessage(&data);
    }

    // The owner's words, verbatim. Only what somebody could be surprised by is
    // said: the gear swap and, when it is on, the consumable ban. That their own
    // food and their class's conjured items still work, and that everything comes
    // back whole however the match ends, goes without saying - the welcome line
    // already promises the gear back, and a brief nobody reads is worse than a
    // short one. A character below the tournament's level keeps its own gear, so
    // it hears only the consumable rule.
    void BriefWorldCharacter(Player* player, bool dressed)
    {
        WorldSession const* session = player->GetSession();
        if (!session || session->IsVirtualSession() || IsTournamentCharacter(player))
            return;

        if (dressed)
            WhisperAsChromie(player, "Welcome to the tournament. We've made some changes to your gear to keep things competitive. If you were wearing something not on our tournament whitelist, it was replaced and will be given back to you after you leave.");

        // Only when it is true: with the ban off, or in a battleground it does
        // not reach (Centurion.Tournament.BgConsumablesFreeIn), everything out of
        // their bags works and telling them otherwise would be a lie.
        Battleground const* battleground = player->GetBattleground();
        bool const consumablesFree = battleground && LoadoutConfig.ConsumablesFreeIn.count(uint32(battleground->GetTypeID())) != 0;
        if (LoadoutConfig.BanConsumables && !consumablesFree)
            WhisperAsChromie(player, "No potions, flasks, scrolls or grenades out of your bags work in here. Only our special PvP Consumables.");
    }

    // A worn slot the loadout put away can have the hardcore realm's white
    // field kit standing in it by the time the character's own piece comes
    // back: the kit dresses every kit slot it finds empty - at the login after
    // a restart cut a match off (its login hook runs before the tournament's),
    // and on the resurrection a character that leaves a match dead gets first.
    // Kit is free and handed out again on every death, so it makes way, as it
    // does for anyone equipping over it (Player::SwapItem); otherwise the
    // character's own piece went into the bags (Stonedsoul, 2026-10-22, 11
    // pieces). A two-hander also needs the off hand, and an off hand a kit
    // two-hander.
    void MakeWayForStashedItem(Player* player, uint8 slot, ItemTemplate const* proto)
    {
        auto clear = [player](uint8 worn)
        {
            if (Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, worn))
                if (IsFieldKitDuplicateEntry(item->GetEntry()))
                    player->DestroyItem(INVENTORY_SLOT_BAG_0, worn, true);
        };

        clear(slot);
        if (slot == EQUIPMENT_SLOT_MAINHAND && proto->InventoryType == INVTYPE_2HWEAPON)
            clear(EQUIPMENT_SLOT_OFFHAND);
        else if (slot == EQUIPMENT_SLOT_OFFHAND && player->IsTwoHandUsed())
            clear(EQUIPMENT_SLOT_MAINHAND);
    }

    // Puts one stashed item back: where it came from when that is free, anywhere
    // in the bags when it is not, and in the post when the bags are full - the
    // same last resort Player::_LoadInventory uses for gear it cannot place.
    //
    // `fields` is one row of the item_instance columns Item::LoadFromDB reads,
    // read for the whole loadout in one query: a match ends with everyone
    // leaving at once, and a query per piece of gear per player would be paid
    // on the map thread.
    void RestoreStashedItem(Player* player, Field* fields, ObjectGuid::LowType itemGuid, uint16 position, CharacterDatabaseTransaction& trans)
    {
        uint32 const itemEntry = fields[11].GetUInt32();

        ItemTemplate const* proto = sObjectMgr->GetItemTemplate(itemEntry);
        if (!proto)
        {
            TC_LOG_ERROR("entities.player", "Tournament loadout: stashed item {} of {} has unknown template {}, deleted.",
                itemGuid, player->GetName(), itemEntry);
            Item::DeleteFromDB(trans, itemGuid);
            return;
        }

        Item* item = NewItemOrBag(proto);
        if (!item->LoadFromDB(itemGuid, player->GetGUID(), fields, itemEntry))
        {
            TC_LOG_ERROR("entities.player", "Tournament loadout: stashed item {} of {} could not be loaded.", itemGuid, player->GetName());
            delete item;
            return;
        }

        uint8 const bag = uint8(position >> 8);
        uint8 const slot = uint8(position & 0xFF);

        // Back where it was. not_loading is false on purpose: this is the
        // server handing a character its own gear back, not the character
        // changing clothes, so combat, the arena and the battleground armour
        // lock have no say in it.
        if (bag == INVENTORY_SLOT_BAG_0 && slot < EQUIPMENT_SLOT_END)
        {
            MakeWayForStashedItem(player, slot, proto);
            uint16 dest = 0;
            if (player->CanEquipItem(slot, dest, item, false, false) == EQUIP_ERR_OK)
            {
                ApplyStatsIfDead(player, player->EquipItem(dest, item, true));
                return;
            }
        }
        else
        {
            ItemPosCountVec dest;
            if (player->CanStoreItem(bag, slot, dest, item, false) == EQUIP_ERR_OK)
            {
                player->MoveItemToInventory(dest, item, true);
                return;
            }
        }

        ItemPosCountVec anywhere;
        if (player->CanStoreItem(NULL_BAG, NULL_SLOT, anywhere, item, false) == EQUIP_ERR_OK)
        {
            player->MoveItemToInventory(anywhere, item, true);
            return;
        }

        MailDraft draft("Tournament loadout", "Your bags were full when the match ended, so this came back by post.");
        draft.AddItem(item);
        draft.SendMailTo(trans, player, MailSender(player, MAIL_STATIONERY_GM), MAIL_CHECK_MASK_COPIED);
    }
}

// Tournament gear does not leave the arena on a world-mode character. The rows
// in `character_tournament_loadout` are the bookkeeping, and this is the
// guarantee that does not depend on it: whatever the tournament owns is taken
// off a world character the moment it is outside a tournament match - on the way
// out, and again at EVERY login, which is where an ungraceful shutdown, a lost
// row, a trade inside the match and anything else nobody thought of is caught.
//
// A tournament character keeps its gear, of course, and a Game Master is left
// alone: they can conjure anything anyway, and eating a GM's test items would be
// its own bug. So is anything the realm marks ITEM_FLAG_NO_USER_DESTROY - see
// the flag test below for why that is the right claim and not a coincidence.
uint32 SweepTournamentItems(Player* player)
{
    if (!player || !IsEnabled() || IsTournamentCharacter(player) || player->IsGameMaster())
        return 0;

    std::vector<std::pair<uint8, uint8>> confiscate;
    ForEachHeldItem(player, [&confiscate, player](uint8 bag, uint8 slot, Item* item)
    {
        if (!IsTournamentItem(item->GetEntry()))
            return;

        // An item the realm marks indestructible is not the tournament's to
        // take back. The nine class Insignias are tournament copies by birth -
        // the stock ids they were cloned from hold something else here - but
        // every innkeeper in the world hands one out free, so a world character
        // wearing one came by it honestly. This sweep runs at EVERY login, so
        // what an inn gave away at noon was gone by the next log in, and the
        // player saw only that their PvP trinket keeps vanishing.
        //
        // The flag is the right authority and not a convenient one: it already
        // means "nothing destroys this" everywhere else (ItemHandler.cpp
        // refuses the destroy opcode on it), and a tournament item the world is
        // meant to hand out is exactly an item the realm does not want deleted.
        // Any future one only has to carry the flag.
        ItemTemplate const* proto = item->GetTemplate();
        if (proto && proto->HasFlag(ITEM_FLAG_NO_USER_DESTROY))
            return;

        // The tournament sells five containers, and destroying a bag destroys
        // what is inside it. A bag is not power; somebody's packed belongings
        // are. It keeps the bag and gets told about it.
        if (item->IsNotEmptyBag())
        {
            TC_LOG_WARN("entities.player.items", "Tournament loadout: {} holds tournament container {} with items in it; left alone.",
                player->GetName(), item->GetEntry());
            return;
        }

        confiscate.emplace_back(bag, slot);
    });

    if (confiscate.empty())
        return 0;

    // The swap itself reaches every slot, so it takes the same waiver: a
    // character swept while still standing on the battleground map would
    // otherwise keep whatever its armour slots were holding.
    SwapGuard guard(player);

    for (auto const& position : confiscate)
        player->DestroyItem(position.first, position.second, true);

    player->SaveToDB(false);

    TC_LOG_INFO("entities.player.items", "Tournament loadout: took {} tournament item(s) off {} outside a tournament match.",
        confiscate.size(), player->GetName());
    return uint32(confiscate.size());
}

// What a tournament match does to a character, as the Battlegrounds-tab
// tooltip has to describe it: only the rules that are actually switched on.
bool IsBgLoadoutEnabled()
{
    return IsEnabled() && LoadoutConfig.Enabled;
}

bool AreMatchConsumablesBanned()
{
    return IsEnabled() && LoadoutConfig.BanConsumables;
}

void LoadLoadoutConfig()
{
    LoadoutSettings loaded;
    loaded.Enabled = sConfigMgr->GetBoolDefault("Centurion.Tournament.BgLoadout", true);
    loaded.BanConsumables = sConfigMgr->GetBoolDefault("Centurion.Tournament.BgBanConsumables", true);

    // The shops a replacement weapon may come off. Matched against
    // creature_template.subname with LIKE; quotes and backslashes are dropped
    // rather than escaped, because this is a shop sign and not a query.
    loaded.StarterVendorSubname = sConfigMgr->GetStringDefault("Centurion.Tournament.BgStarterVendors", "Starter %");
    loaded.StarterVendorSubname.erase(std::remove_if(loaded.StarterVendorSubname.begin(), loaded.StarterVendorSubname.end(),
        [](char c) { return c == '\'' || c == '"' || c == '\\'; }), loaded.StarterVendorSubname.end());

    // The tournament PvP consumables: what Jazzik (creature 920027) sells, plus
    // the two battle standards the Caverns of Time hub stocks (203640/203641),
    // which are consumables by item class and would otherwise be swept up by
    // the same ban. Either side of a world/tournament pair passes on whichever
    // one is listed - resolved where the rule is asked rather than here, see
    // IsConsumableAllowedInMatch.
    ReadEntryList("Centurion.Tournament.BgConsumables", "200026,200030,200041,200991,200992,203640,203641", loaded.AllowedConsumables);

    // Violet Hold is fought against waves of clones, not against another side:
    // the ban is there to keep one side from out-buying the other, and there is
    // no other side to out-buy. The rest of the tournament's rules still hold.
    ReadEntryList("Centurion.Tournament.BgConsumablesFreeIn", "105", loaded.ConsumablesFreeIn);

    // The gear whitelist: every rank of the warlock's spellstone (5522, 13602,
    // 13603) and firestone (1254, 13699, 13700, 13701). They are armour by item
    // class and worn in the relic slot, so the swap took them like any other
    // piece - but a warlock pays a soul shard for one and no shop sells it, so
    // there is nothing to trade it for and nothing fairer about a wand in its
    // place. The stone stays where it is, in the bags or on the character.
    ReadEntryList("Centurion.Tournament.BgKeepItems", "5522,13602,13603,1254,13699,13700,13701", loaded.KeptItems);

    LoadoutConfig = std::move(loaded);
}

void LoadLoadoutData()
{
    uint32 const oldMSTime = getMSTime();

    TemplateGear.clear();
    KitPieces.clear();
    TournamentWeapons.clear();

    StashTablePresent = CharacterDatabase.Query("SELECT TABLE_NAME FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'character_tournament_loadout'") != nullptr;

    // What the starter vendors are selling. A replacement weapon comes from
    // their shelves and nowhere else, so the shape match cannot reach past them
    // into the Grand Marshal's stock.
    std::unordered_set<uint32> starterStock;
    if (!LoadoutConfig.StarterVendorSubname.empty())
    {
        if (QueryResult result = WorldDatabase.PQuery("SELECT DISTINCT v.item FROM npc_vendor v "
            "JOIN creature_template c ON c.entry = v.entry WHERE c.subname LIKE '{}'", LoadoutConfig.StarterVendorSubname))
        {
            do
                starterStock.insert(result->Fetch()[0].GetUInt32());
            while (result->NextRow());
        }
    }

    if (starterStock.empty())
        TC_LOG_WARN("server.loading", "Centurion.Tournament.BgStarterVendors ('{}') matches no vendor stock: a weapon with no twin will be answered by the class template alone.",
            LoadoutConfig.StarterVendorSubname);

    // The field kit pool and the starter weapon rack, out of the item templates.
    size_t kitPieces = 0;
    size_t weapons = 0;
    for (auto const& itemPair : sObjectMgr->GetItemTemplateStore())
    {
        ItemTemplate const& proto = itemPair.second;
        if (proto.InventoryType == INVTYPE_NON_EQUIP)
            continue;

        if (IsFieldKitDuplicateEntry(itemPair.first))
        {
            KitPieces[proto.InventoryType].push_back(itemPair.first);
            ++kitPieces;
            continue;
        }

        if (!starterStock.count(itemPair.first))
            continue;

        bool const armsAndShields = proto.Class == ITEM_CLASS_WEAPON ||
            (proto.Class == ITEM_CLASS_ARMOR && (proto.InventoryType == INVTYPE_SHIELD || proto.InventoryType == INVTYPE_HOLDABLE));
        if (!armsAndShields)
            continue;

        TournamentWeapons[WeaponKey(proto.Class, proto.SubClass)].push_back(itemPair.first);
        ++weapons;
    }

    for (auto& weaponPair : TournamentWeapons)
    {
        std::sort(weaponPair.second.begin(), weaponPair.second.end(), [](uint32 left, uint32 right)
        {
            ItemTemplate const* leftProto = sObjectMgr->GetItemTemplate(left);
            ItemTemplate const* rightProto = sObjectMgr->GetItemTemplate(right);
            uint32 const leftLevel = leftProto ? leftProto->ItemLevel : 0;
            uint32 const rightLevel = rightProto ? rightProto->ItemLevel : 0;
            if (leftLevel != rightLevel)
                return leftLevel > rightLevel;
            return left < right;
        });
    }

    for (auto& kitPair : KitPieces)
    {
        std::sort(kitPair.second.begin(), kitPair.second.end(), [](uint32 left, uint32 right)
        {
            ItemTemplate const* leftProto = sObjectMgr->GetItemTemplate(left);
            ItemTemplate const* rightProto = sObjectMgr->GetItemTemplate(right);
            uint32 const leftLevel = leftProto ? leftProto->RequiredLevel : 0;
            uint32 const rightLevel = rightProto ? rightProto->RequiredLevel : 0;
            if (leftLevel != rightLevel)
                return leftLevel > rightLevel;
            return left < right;
        });
    }

    // Probe before querying: a missing table aborts the server, and only the
    // Centurion realms have this one.
    if (!WorldDatabase.Query("SELECT TABLE_NAME FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'tournament_loadout_template'"))
    {
        TC_LOG_INFO("server.loading", ">> No tournament loadout templates on this realm (`tournament_loadout_template` absent); {} field kit piece(s) indexed.", kitPieces);
        return;
    }

    uint32 skipped = 0;
    //                                                   0      1     2
    if (QueryResult result = WorldDatabase.Query("SELECT class, slot, item_entry FROM tournament_loadout_template"))
    {
        do
        {
            Field* fields = result->Fetch();
            uint8 const playerClass = fields[0].GetUInt8();
            uint8 const slot = fields[1].GetUInt8();
            uint32 const entry = fields[2].GetUInt32();

            if (playerClass >= MAX_CLASSES || slot >= EQUIPMENT_SLOT_END)
            {
                TC_LOG_ERROR("sql.sql", "`tournament_loadout_template`: class {} slot {} is out of range, ignoring.", uint32(playerClass), uint32(slot));
                ++skipped;
                continue;
            }

            if (!sObjectMgr->GetItemTemplate(entry))
            {
                TC_LOG_ERROR("sql.sql", "`tournament_loadout_template`: item {} (class {} slot {}) does not exist, ignoring.", entry, uint32(playerClass), uint32(slot));
                ++skipped;
                continue;
            }

            TemplateGear[TemplateKey(playerClass, slot)] = entry;
        }
        while (result->NextRow());
    }

    TC_LOG_INFO("server.loading", ">> Loaded {} tournament loadout template piece(s), {} skipped, {} field kit piece(s) and {} starter vendor weapon(s) indexed, in {} ms",
        TemplateGear.size(), skipped, kitPieces, weapons, GetMSTimeDiffToNow(oldMSTime));
}

uint32 GetLoadoutTemplateItem(uint8 playerClass, uint8 slot)
{
    auto itr = TemplateGear.find(TemplateKey(playerClass, slot));
    return itr != TemplateGear.end() ? itr->second : 0;
}

uint32 GetShapedLoadoutWeapon(Player* player, uint32 original, uint8 slot)
{
    ItemTemplate const* proto = player ? sObjectMgr->GetItemTemplate(original) : nullptr;
    if (!proto)
        return 0;

    LoadoutEntry entry;
    entry.OriginalClass = proto->Class;
    entry.OriginalSubClass = proto->SubClass;
    entry.OriginalInventoryType = proto->InventoryType;
    return PickTournamentWeapon(player, entry, slot, false);
}

bool IsLoadoutSwapInProgress(Player const* player)
{
    return player && SwapInProgress == player;
}

bool HasBattlegroundLoadout(Player const* player)
{
    if (!player)
        return false;

    std::lock_guard<std::mutex> lock(ActiveLoadoutMutex);
    return ActiveLoadouts.count(player->GetGUID()) != 0;
}

void ApplyBattlegroundLoadout(Player* player)
{
    if (!IsEnabled() || !LoadoutConfig.Enabled || !player)
        return;

    Battleground const* battleground = player->GetBattleground();
    if (!battleground || !battleground->IsTournamentPool())
        return;

    // Summoner's Rift dresses everyone in its own level-10 field kit
    // (ApplyRiftLoadout, from RiftProgression::Enter). Dressing a tournament
    // character - every PvP bot - in level-60 tournament gear first registered
    // a loadout, and the Rift's kit then stood down: bots fought in full 60s.
    if (battleground->GetTypeID(true) == BATTLEGROUND_SRF)
        return;

    if (player->IsGameMaster() || HasBattlegroundLoadout(player))
        return;

    // A transient copy - a battleground fill clone, a colosseum mirror - owns
    // nothing: every item it holds was minted for it minutes ago and dies with
    // it. It is dressed by the same rules, and nothing is written down or kept.
    WorldSession const* session = player->GetSession();
    bool const transient = !session || session->IsTransientPlayerSession();

    // A custom game can seat anyone, and every piece the loadout hands out is
    // level-60 gear. Below the tournament's level a character fights in what it
    // brought; the match's other rules - the consumable ban, the armour lock,
    // the free meals and reagents - read IsTournamentPool, not this, and still
    // hold.
    if (player->GetLevel() < GetQueueMinLevel())
    {
        if (!transient)
            BriefWorldCharacter(player, false);
        return;
    }

    if (!transient && !StashTablePresent)
        return;

    SwapGuard guard(player);

    std::vector<LoadoutEntry> entries = BuildLoadout(player);

    // A copy writes nothing down, so it needs no transaction either.
    CharacterDatabaseTransaction trans = transient ? CharacterDatabaseTransaction(nullptr) : CharacterDatabase.BeginTransaction();

    // Counted before anything moves: once an original is put away its Item is
    // gone, and the entry's pointer with it.
    uint32 putAway = 0;
    for (LoadoutEntry const& entry : entries)
        if (entry.Original && !entry.Worn)
            ++putAway;

    for (LoadoutEntry const& entry : entries)
    {
        // An entry with nothing in it is an empty slot being dressed: there is
        // nothing to put away, only something to put on.
        if (!entry.Original)
            continue;

        if (transient)
            player->DestroyItem(entry.Bag, entry.Slot, true);
        else
            StashOriginal(player, entry, trans);
    }

    uint32 issued = 0;
    for (LoadoutEntry const& entry : entries)
        if (IssueSubstitute(player, entry, trans, !transient))
            ++issued;

    if (!transient)
    {
        player->SaveInventoryAndGoldToDB(trans);
        CharacterDatabase.CommitTransaction(trans);
        MarkActive(player->GetGUID(), true);

        BriefWorldCharacter(player, true);
    }

    TC_LOG_DEBUG("bg.battleground", "Tournament loadout: dressed {} on map {}: {} issued, {} put away.",
        player->GetName(), battleground->GetMapId(), issued, putAway);
}

// The Rift's temporal gear is the field kit, slot by slot: no twins, no
// template pieces, no weapon of the same shape - the kit, and nothing for a slot
// it has no piece for. The originals go aside exactly as a tournament match puts
// them aside, so the way back is the tournament's own.
void ApplyRiftLoadout(Player* player, uint8 kitLevel, RiftWeapons const& weapons)
{
    if (!player || player->IsGameMaster() || HasBattlegroundLoadout(player))
        return;

    WorldSession const* session = player->GetSession();
    bool const transient = !session || session->IsTransientPlayerSession();
    if (!transient && !StashTablePresent)
        return;

    SwapGuard guard(player);

    std::vector<LoadoutEntry> const entries = BuildLoadout(player);
    CharacterDatabaseTransaction trans = transient ? CharacterDatabaseTransaction(nullptr) : CharacterDatabase.BeginTransaction();

    uint32 putAway = 0;
    for (LoadoutEntry const& entry : entries)
    {
        if (!entry.Original)
            continue;
        if (transient)
            player->DestroyItem(entry.Bag, entry.Slot, true);
        else
            StashOriginal(player, entry, trans);
        ++putAway;
    }

    // And whatever is still worn: BuildLoadout leaves tournament gear and
    // whitelisted items where they are (a tournament match fights in them), but
    // the Rift's field kit replaces everything - a tournament character, every
    // PvP bot among them, otherwise kept its level-60 set on at level 10.
    for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
    {
        if (slot == EQUIPMENT_SLOT_BODY || slot == EQUIPMENT_SLOT_TABARD)
            continue;
        Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
        if (!item)
            continue;
        if (transient)
            player->DestroyItem(INVENTORY_SLOT_BAG_0, slot, true);
        else
        {
            LoadoutEntry worn;
            worn.Original = item;
            worn.Bag = INVENTORY_SLOT_BAG_0;
            worn.Slot = slot;
            worn.Count = item->GetCount();
            worn.Worn = true;
            StashOriginal(player, worn, trans);
        }
        ++putAway;
    }

    uint32 issued = 0;
    for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
    {
        if (slot == EQUIPMENT_SLOT_BODY || slot == EQUIPMENT_SLOT_TABARD || player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
            continue;
        uint32 const kit = PickKitPiece(player, slot, kitLevel, false, &weapons);
        uint16 dest = 0;
        if (!kit || player->CanEquipNewItem(slot, dest, kit, false) != EQUIP_ERR_OK)
            continue;
        Item* item = player->EquipNewItem(dest, kit, true);
        if (!item)
            continue;
        ApplyStatsIfDead(player, item);
        if (!transient)
            InsertRow(trans, player->GetGUID().GetCounter(), LOADOUT_ROW_SUBSTITUTE, item->GetGUID().GetCounter(),
                PackPosition(item->GetBagSlot(), item->GetSlot()));
        ++issued;
    }

    if (!transient)
    {
        player->SaveInventoryAndGoldToDB(trans);
        CharacterDatabase.CommitTransaction(trans);
        MarkActive(player->GetGUID(), true);
    }

    TC_LOG_DEBUG("bg.battleground", "Rift loadout: dressed {} in the field set: {} issued, {} put away.", player->GetName(), issued, putAway);
}

void UpgradeRiftKit(Player* player, uint8 kitLevel, RiftWeapons const& weapons)
{
    if (!player || player->IsGameMaster())
        return;

    WorldSession const* session = player->GetSession();
    bool const transient = !session || session->IsTransientPlayerSession();
    if (!transient && !StashTablePresent)
        return;

    SwapGuard guard(player);
    CharacterDatabaseTransaction trans = transient ? CharacterDatabaseTransaction(nullptr) : CharacterDatabase.BeginTransaction();
    ObjectGuid::LowType const guid = player->GetGUID().GetCounter();

    uint32 swapped = 0;
    for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
    {
        if (slot == EQUIPMENT_SLOT_BODY || slot == EQUIPMENT_SLOT_TABARD)
            continue;
        Item* worn = player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
        if (worn && !IsFieldKitDuplicateEntry(worn->GetEntry()))
            continue;   // not the kit's

        // The new piece is chosen while the old one is still on, and the old one
        // comes off only for a different piece: this used to take it off first,
        // and a slot that then took nothing (a hunter's bow, refused mid-fight)
        // was left empty.
        uint32 const oldEntry = worn ? worn->GetEntry() : 0;
        uint32 kit = PickKitPiece(player, slot, kitLevel, worn != nullptr, &weapons);
        if (kit == oldEntry)
            continue;
        if (!kit && !(worn && worn->GetTemplate()->InventoryType == INVTYPE_HOLDABLE))
            continue;   // nothing for this slot: what is on stays on (a held piece from before the pool lost them comes off)
        // A coat on the old weapon - a rogue's poison - goes onto the new one with
        // the time it had left. Every five match levels took it off before.
        WeaponCoat const coat = TakeCoat(player, worn);
        if (worn)
        {
            if (!transient)
                trans->Append(Trinity::StringFormat("DELETE FROM character_tournament_loadout WHERE guid = {} AND kind = {} AND id = {}",
                    guid, uint32(LOADOUT_ROW_SUBSTITUTE), worn->GetGUID().GetCounter()).c_str());
            player->DestroyItem(INVENTORY_SLOT_BAG_0, slot, true);
        }
        if (!kit)
        {
            ++swapped;
            continue;
        }

        // The new piece, or - should it be refused after all - the old one back.
        uint16 dest = 0;
        if (player->CanEquipNewItem(slot, dest, kit, false) != EQUIP_ERR_OK)
        {
            kit = oldEntry;
            if (!kit || player->CanEquipNewItem(slot, dest, kit, false) != EQUIP_ERR_OK)
                continue;
        }
        Item* item = player->EquipNewItem(dest, kit, true);
        if (!item)
            continue;
        ApplyStatsIfDead(player, item);
        PutCoat(player, item, coat);
        if (!transient)
            InsertRow(trans, guid, LOADOUT_ROW_SUBSTITUTE, item->GetGUID().GetCounter(), PackPosition(item->GetBagSlot(), item->GetSlot()));
        if (kit != oldEntry)
            ++swapped;
    }

    if (!transient)
    {
        player->SaveInventoryAndGoldToDB(trans);
        CharacterDatabase.CommitTransaction(trans);
    }

    TC_LOG_DEBUG("bg.battleground", "Rift loadout: {} moved up to the level-{} field kit, {} piece(s) changed.", player->GetName(), uint32(kitLevel), swapped);
}

// Every kit slot left empty gets its piece: a champion once came back from the
// dead with nothing on. Asked on revive and after an upgrade (RiftProgression).
void FillRiftKit(Player* player, uint8 kitLevel, RiftWeapons const& weapons)
{
    if (!player || player->IsGameMaster() || !player->IsAlive())
        return;

    WorldSession const* session = player->GetSession();
    bool const transient = !session || session->IsTransientPlayerSession();
    if (!transient && !StashTablePresent)
        return;

    std::vector<uint8> empty;
    for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
        if (slot != EQUIPMENT_SLOT_BODY && slot != EQUIPMENT_SLOT_TABARD && !player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
            empty.push_back(slot);
    if (empty.empty())
        return;

    SwapGuard guard(player);
    CharacterDatabaseTransaction trans = transient ? CharacterDatabaseTransaction(nullptr) : CharacterDatabase.BeginTransaction();
    uint32 issued = 0;
    for (uint8 slot : empty)
    {
        uint32 const kit = PickKitPiece(player, slot, kitLevel, false, &weapons);
        uint16 dest = 0;
        if (!kit || player->CanEquipNewItem(slot, dest, kit, false) != EQUIP_ERR_OK)
            continue;
        Item* item = player->EquipNewItem(dest, kit, true);
        if (!item)
            continue;
        if (!transient)
            InsertRow(trans, player->GetGUID().GetCounter(), LOADOUT_ROW_SUBSTITUTE, item->GetGUID().GetCounter(),
                PackPosition(item->GetBagSlot(), item->GetSlot()));
        ++issued;
    }
    if (!transient)
    {
        if (issued)
            player->SaveInventoryAndGoldToDB(trans);
        CharacterDatabase.CommitTransaction(trans);
    }
    if (issued)
        TC_LOG_DEBUG("bg.battleground", "Rift loadout: {} was missing {} level-{} kit piece(s); put on.", player->GetName(), issued, uint32(kitLevel));
}

std::vector<uint32> RiftWeaponTypes(Player* player, RiftWeaponShape shape, uint8 kitLevel)
{
    std::vector<uint32> types;
    if (!player)
        return types;
    uint32 const maxLevel = std::min<uint32>(kitLevel, player->GetLevel());
    for (uint32 invType : HandTypes(EQUIPMENT_SLOT_MAINHAND, shape))
    {
        auto const pieces = KitPieces.find(invType);
        if (pieces == KitPieces.end())
            continue;
        for (uint32 entry : pieces->second)
        {
            ItemTemplate const* proto = sObjectMgr->GetItemTemplate(entry);
            if (!proto || proto->Class != ITEM_CLASS_WEAPON || !CanHoldKitPiece(player, proto, maxLevel))
                continue;
            uint32 const sub = proto->SubClass;
            if (sub == ITEM_SUBCLASS_WEAPON_MISC || sub == ITEM_SUBCLASS_WEAPON_FISHING_POLE)
                continue;
            // Titan's Grip takes two-handed axes, maces and swords, no staff or polearm
            if (shape == RiftWeaponShape::DualTwoHand && sub != ITEM_SUBCLASS_WEAPON_AXE2
                && sub != ITEM_SUBCLASS_WEAPON_MACE2 && sub != ITEM_SUBCLASS_WEAPON_SWORD2)
                continue;
            if (std::find(types.begin(), types.end(), sub) == types.end())
                types.push_back(sub);
        }
    }
    std::sort(types.begin(), types.end());
    return types;
}

std::vector<RiftWeaponShape> RiftWeaponShapes(Player* player, uint8 kitLevel)
{
    std::vector<RiftWeaponShape> shapes;
    if (!player)
        return shapes;
    uint32 const maxLevel = std::min<uint32>(kitLevel, player->GetLevel());
    bool shield = false;
    if (auto const shields = KitPieces.find(INVTYPE_SHIELD); shields != KitPieces.end())
        for (uint32 entry : shields->second)
            if (CanHoldKitPiece(player, sObjectMgr->GetItemTemplate(entry), maxLevel))
            {
                shield = true;
                break;
            }
    bool const oneHand = !RiftWeaponTypes(player, RiftWeaponShape::OneHand, kitLevel).empty();
    bool const dual = oneHand && player->CanDualWield();
    if (oneHand && shield)
        shapes.push_back(RiftWeaponShape::OneHandShield);
    if (dual)
        shapes.push_back(RiftWeaponShape::DualWield);
    if (!RiftWeaponTypes(player, RiftWeaponShape::TwoHand, kitLevel).empty())
        shapes.push_back(RiftWeaponShape::TwoHand);
    if (player->CanTitanGrip() && !RiftWeaponTypes(player, RiftWeaponShape::DualTwoHand, kitLevel).empty())
        shapes.push_back(RiftWeaponShape::DualTwoHand);
    if (oneHand && !shield && !dual)
        shapes.push_back(RiftWeaponShape::OneHand);
    return shapes;
}

void SwapRiftWeapons(Player* player, uint8 kitLevel, RiftWeapons const& weapons)
{
    if (!player || player->IsGameMaster())
        return;

    WorldSession const* session = player->GetSession();
    bool const transient = !session || session->IsTransientPlayerSession();
    if (!transient && !StashTablePresent)
        return;

    SwapGuard guard(player);
    CharacterDatabaseTransaction trans = transient ? CharacterDatabaseTransaction(nullptr) : CharacterDatabase.BeginTransaction();
    ObjectGuid::LowType const guid = player->GetGUID().GetCounter();

    // The kit's own pieces come off, the off-hand first; anything else in a hand
    // stays where it is. Their coats go onto the new weapons, hand for hand
    // (owner, 2026-10-27: "the enchantment should carry over, like windfury or
    // poisons"); an off-hand coat with no off-hand weapon to take it goes onto
    // a main hand that had none.
    WeaponCoat coats[2];   // main hand, off-hand
    for (uint8 slot : { uint8(EQUIPMENT_SLOT_OFFHAND), uint8(EQUIPMENT_SLOT_MAINHAND) })
    {
        Item* worn = player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
        if (!worn || !IsFieldKitDuplicateEntry(worn->GetEntry()))
            continue;
        coats[slot == EQUIPMENT_SLOT_OFFHAND] = TakeCoat(player, worn);
        if (!transient)
            trans->Append(Trinity::StringFormat("DELETE FROM character_tournament_loadout WHERE guid = {} AND kind = {} AND id = {}",
                guid, uint32(LOADOUT_ROW_SUBSTITUTE), worn->GetGUID().GetCounter()).c_str());
        player->DestroyItem(INVENTORY_SLOT_BAG_0, slot, true);
    }

    uint32 issued = 0;
    for (uint8 slot : { uint8(EQUIPMENT_SLOT_MAINHAND), uint8(EQUIPMENT_SLOT_OFFHAND) })
    {
        if (player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
            continue;
        uint32 const kit = PickKitPiece(player, slot, kitLevel, false, &weapons);
        uint16 dest = 0;
        if (!kit || player->CanEquipNewItem(slot, dest, kit, false) != EQUIP_ERR_OK)
            continue;
        Item* item = player->EquipNewItem(dest, kit, true);
        if (!item)
            continue;
        ApplyStatsIfDead(player, item);
        if (!transient)
            InsertRow(trans, guid, LOADOUT_ROW_SUBSTITUTE, item->GetGUID().GetCounter(), PackPosition(item->GetBagSlot(), item->GetSlot()));
        ++issued;
    }

    Item* mainHand = player->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND);
    Item* offHand = player->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND);
    auto const takesCoat = [](Item const* weapon)
    {
        return weapon && IsFieldKitDuplicateEntry(weapon->GetEntry()) && weapon->GetTemplate()->Class == ITEM_CLASS_WEAPON
            && !weapon->GetEnchantmentId(TEMP_ENCHANTMENT_SLOT);
    };
    if (!coats[0].Id && !takesCoat(offHand))
        std::swap(coats[0], coats[1]);
    if (takesCoat(mainHand))
        PutCoat(player, mainHand, coats[0]);
    if (takesCoat(offHand))
        PutCoat(player, offHand, coats[1]);

    if (!transient)
    {
        player->SaveInventoryAndGoldToDB(trans);
        CharacterDatabase.CommitTransaction(trans);
    }
    TC_LOG_DEBUG("bg.battleground", "Rift loadout: {} took weapon shape {} (type {}): {} piece(s).", player->GetName(),
        uint32(weapons.Shape), weapons.SubClass, issued);
}

void RestoreBattlegroundLoadout(Player* player)
{
    if (!player || !StashTablePresent)
        return;

    ObjectGuid::LowType const guid = player->GetGUID().GetCounter();

    QueryResult rows = CharacterDatabase.PQuery("SELECT kind, id, position FROM character_tournament_loadout WHERE guid = {} ORDER BY kind, position", guid);
    if (!rows)
    {
        MarkActive(player->GetGUID(), false);
        return;
    }

    SwapGuard guard(player);

    std::vector<std::pair<uint32 /*item guid*/, uint16 /*position*/>> stashed;
    std::vector<uint32> substitutes;
    std::vector<uint32> spells;

    do
    {
        Field* fields = rows->Fetch();
        switch (fields[0].GetUInt8())
        {
            case LOADOUT_ROW_STASHED:    stashed.emplace_back(fields[1].GetUInt32(), fields[2].GetUInt16()); break;
            case LOADOUT_ROW_SUBSTITUTE: substitutes.push_back(fields[1].GetUInt32()); break;
            case LOADOUT_ROW_SPELL:      spells.push_back(fields[1].GetUInt32()); break;
            default: break;
        }
    }
    while (rows->NextRow());

    CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();

    // The issued gear goes first: it is standing in the slots the character's
    // own gear is about to want back.
    for (uint32 itemGuid : substitutes)
    {
        if (Item* item = player->GetItemByGuid(ObjectGuid::Create<HighGuid::Item>(itemGuid)))
            player->DestroyItem(item->GetBagSlot(), item->GetSlot(), true);
        else
            Item::DeleteFromDB(trans, itemGuid);   // no longer in the bags: destroyed, or left in a match it did not come back from
    }

    if (!stashed.empty())
    {
        std::unordered_map<uint32, uint16> positions;
        for (auto const& stashedItem : stashed)
            positions[stashedItem.first] = stashedItem.second;

        //                                                             0            1                2      3         4        5      6             7                 8           9           10    11         12
        if (QueryResult items = CharacterDatabase.PQuery("SELECT ii.creatorGuid, ii.giftCreatorGuid, ii.count, ii.duration, ii.charges, ii.flags, ii.enchantments, ii.randomPropertyId, "
            "ii.durability, ii.playedTime, ii.text, ii.itemEntry, ii.guid "
            "FROM character_tournament_loadout l JOIN item_instance ii ON ii.guid = l.id WHERE l.guid = {} AND l.kind = {} ORDER BY l.position", guid, uint32(LOADOUT_ROW_STASHED)))
        {
            do
            {
                Field* fields = items->Fetch();
                ObjectGuid::LowType const itemGuid = fields[12].GetUInt32();

                auto positionItr = positions.find(itemGuid);
                RestoreStashedItem(player, fields, itemGuid, positionItr != positions.end() ? positionItr->second : 0, trans);
                positions.erase(itemGuid);
            }
            while (items->NextRow());
        }

        for (auto const& missing : positions)
            TC_LOG_ERROR("entities.player", "Tournament loadout: stashed item {} of {} is no longer in item_instance; it cannot be given back.",
                missing.first, player->GetName());
    }

    // Only ever a row an older build wrote. The un-learn is put in the same
    // transaction as the row that records it, rather than left in memory for the
    // character's next save: that gap is how the loan became permanent in the
    // first place.
    for (uint32 spellId : spells)
    {
        if (!player->HasSpell(spellId))
            continue;

        player->RemoveSpell(spellId, false, false);
        trans->Append(Trinity::StringFormat("DELETE FROM character_spell WHERE guid = {} AND spell = {}", guid, spellId).c_str());
    }

    trans->Append(Trinity::StringFormat("DELETE FROM character_tournament_loadout WHERE guid = {}", guid).c_str());

    player->SaveInventoryAndGoldToDB(trans);
    CharacterDatabase.CommitTransaction(trans);

    MarkActive(player->GetGUID(), false);

    // Anything of the tournament's that the rows did not account for - traded
    // inside the match, left over from an interrupted swap - goes here.
    SweepTournamentItems(player);

    // The character is usually on its way to the entry point as this runs, and a
    // client in the middle of a world port can keep showing the weapon it just
    // put down. Say it again once it has arrived.
    MarkVisualsStale(player->GetGUID());

    TC_LOG_DEBUG("bg.battleground", "Tournament loadout: gave {} back {} item(s).", player->GetName(), stashed.size());
}

void RestoreLoadoutAfterLogin(Player* player)
{
    if (!player)
        return;

    // Logged back into the match it left: it is wearing the loadout for a
    // reason, and leaving will still hand everything back.
    Battleground const* battleground = player->GetBattleground();
    if (battleground && battleground->IsTournamentPool())
    {
        if (StashTablePresent && CharacterDatabase.PQuery("SELECT 1 FROM character_tournament_loadout WHERE guid = {} LIMIT 1", player->GetGUID().GetCounter()))
            MarkActive(player->GetGUID(), true);
        return;
    }

    if (StashTablePresent && CharacterDatabase.PQuery("SELECT 1 FROM character_tournament_loadout WHERE guid = {} LIMIT 1", player->GetGUID().GetCounter()))
        RestoreBattlegroundLoadout(player);

    // Swept whether or not there were rows to restore. A realm that was killed
    // outright - no shutdown, no save, no chance to hand anything back - is the
    // case this catches: the character logs in wearing the tournament's gear and
    // takes it off here, at the door.
    SweepTournamentItems(player);
}

void RefreshLoadoutVisuals(Player* player)
{
    if (!player || PendingVisualCount.load(std::memory_order_relaxed) == 0)
        return;

    {
        std::lock_guard<std::mutex> lock(PendingVisualMutex);
        if (!PendingVisuals.count(player->GetGUID()))
            return;
    }

    // Wait for the world port to finish: told now, the client would drop it
    // again, and this is what the stale weapon was in the first place.
    if (!player->IsInWorld() || player->IsBeingTeleported())
        return;

    for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
    {
        player->SetVisibleItemSlot(slot, player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot));
        player->ForceValuesUpdateAtIndex(PLAYER_VISIBLE_ITEM_1_ENTRYID + (slot * 2));
        player->ForceValuesUpdateAtIndex(PLAYER_VISIBLE_ITEM_1_ENCHANTMENT + (slot * 2));
    }

    std::lock_guard<std::mutex> lock(PendingVisualMutex);
    PendingVisuals.erase(player->GetGUID());
    PendingVisualCount.store(PendingVisuals.size(), std::memory_order_relaxed);
}

void RefreshVisualsAfterPort(Player* player)
{
    if (player)
        MarkVisualsStale(player->GetGUID());
}

bool IsConsumableAllowedInMatch(Player const* player, ItemTemplate const* proto)
{
    if (!proto || !player || !IsEnabled() || !LoadoutConfig.BanConsumables)
        return true;

    Battleground const* battleground = player->GetBattleground();
    if (!battleground || !battleground->PlaysByTournamentRules())
        return true;

    if (LoadoutConfig.ConsumablesFreeIn.count(uint32(battleground->GetTypeID())) != 0)
        return true;

    if (player->IsGameMaster())
        return true;

    // Potions, elixirs, food, bandages, scrolls - and the thrown explosives that
    // are trade goods rather than consumables. Equipment is the loadout's
    // business, not this rule's.
    bool const consumable = proto->Class == ITEM_CLASS_CONSUMABLE ||
        (proto->Class == ITEM_CLASS_TRADE_GOODS && proto->SubClass == ITEM_SUBCLASS_EXPLOSIVES);
    if (!consumable)
        return true;

    // Eating, drinking and bandaging are what the tournament gives everyone for
    // nothing; doing it out of your own bags is the same thing by another route,
    // and costs the item nothing either (KeepsCastItem).
    if (IsFreeMatchConsumable(proto))
        return true;

    // A conjured item was neither bought nor looted nor crafted: a class made it
    // out of nothing, and it belongs to that class as much as the spell that made
    // it does. A warlock's healthstone, a mage's mana gem, a soulstone - what an
    // arena has always allowed, for the reason this rule exists at all. Unlike
    // the meal above it is spent: a healthstone is gone and a gem is a charge
    // down, because KeepsCastItem answers only for food, drink and bandages.
    if (proto->IsConjuredConsumable())
        return true;

    if (LoadoutConfig.AllowedConsumables.count(proto->ItemId) != 0)
        return true;

    // Either side of a world/tournament pair is allowed on whichever one the
    // config names, so the rule does not depend on which of the two a character
    // happens to be holding. The pairing is read here and not folded into the
    // list at load time because the config is read long before the item links
    // are - World::LoadConfigSettings runs near the top of SetInitialWorldSettings
    // and LoadItemLinks near the bottom - so on a cold start there would be
    // nothing to fold in.
    uint32 const counterpart = GetCounterpartItem(proto->ItemId);
    return counterpart && LoadoutConfig.AllowedConsumables.count(counterpart) != 0;
}

bool KeepsCastItem(Player const* player, ItemTemplate const* proto)
{
    return IsInTournamentMatch(player) && IsFreeMatchConsumable(proto);
}
}
