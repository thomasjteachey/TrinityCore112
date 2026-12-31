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

#include "custom_loot_chest_helper.h"

#include "Bag.h"
#include "Item.h"
#include "Log.h"
#include "GameTime.h"
#include "Map.h"
#include "ObjectGuid.h"
#include "PathGenerator.h"
#include "Player.h"
#include <algorithm>
#include <mutex>
#include <vector>

namespace CustomLootChests
{
PlayerChestBuilder::PlayerChestBuilder(Player* player, uint32 chestEntry, Seconds despawnTime)
    : _player(player), _chestEntry(chestEntry), _despawnTime(despawnTime)
{
}

LootItem PlayerChestBuilder::CreateLootItem(uint32 itemId, uint8 count, uint32 randomSuffix, int32 randomPropertyId) const
{
    LootItem lootItem;
    lootItem.itemid = itemId;
    lootItem.itemIndex = static_cast<uint32>(_items.size());
    lootItem.count = count;
    lootItem.randomSuffix = randomSuffix;
    lootItem.randomPropertyId = randomPropertyId;
    lootItem.freeforall = false;
    lootItem.follow_loot_rules = false;
    return lootItem;
}

void PlayerChestBuilder::AddStackableItem(uint32 itemId, uint32 count)
{
    if (!itemId || !count)
        return;

    // First, try to top off any existing stacks of the same item instead of
    // creating additional entries in the loot list. Never a row holding a real
    // item: its count is that item's, and the extra would never be handed out.
    for (ChestItem& entry : _items)
    {
        LootItem& item = entry.Listing;
        if (entry.Instance || item.itemid != itemId || item.count >= 255)
            continue;

        uint32 const room = 255 - item.count;
        uint32 const toAdd = std::min<uint32>(count, room);
        item.count += toAdd;
        count -= toAdd;

        if (!count)
            return;
    }

    while (count && _items.size() < MAX_NR_LOOT_ITEMS)
    {
        uint8 const stack = static_cast<uint8>(std::min<uint32>(count, 255));
        ChestItem entry;
        entry.Listing = CreateLootItem(itemId, stack, 0, 0);
        _items.push_back(std::move(entry));
        count -= stack;
    }
}

namespace
{
    // A copy of one real item that belongs to nobody yet: every per-item field
    // it carries, under a fresh guid.
    //
    // Item::CloneItem is not this. It copies the maker, the flags and the
    // duration and nothing else, so the enchantments, gems, durability, charges
    // and suffix - the whole point - would be lost. The fields are copied raw
    // on purpose: SetEnchantment and SetItemRandomProperties talk to the item's
    // owner and queue it for a save, and this copy must have no owner and sit
    // in no update queue until a looter stores it. A queued item with no slot
    // is deleted by the next _SaveInventory while the chest still points at it.
    Item* CopyItemInstance(Item const* source)
    {
        Item* copy = Item::CreateItem(source->GetEntry(), source->GetCount());
        if (!copy)
            return nullptr;

        // Everything after the owner and container guids, which the looter's
        // store fills in: maker, gift maker, stack count, duration, spell
        // charges, flags, all twelve enchantment slots (gems and socket bonus
        // among them), suffix factor, random property,
        // durability and played time.
        for (uint16 index = ITEM_FIELD_CREATOR; index < ITEM_END; ++index)
            copy->SetUInt32Value(index, source->GetUInt32Value(index));

        // Binding, refund and the BoP trade window belong to the old owner, not
        // to the item. The looter's store binds it again by its template,
        // exactly as it binds a fresh drop.
        copy->RemoveFlag(ITEM_FIELD_FLAGS, ITEM_FIELD_FLAG_SOULBOUND | ITEM_FIELD_FLAG_REFUNDABLE | ITEM_FIELD_FLAG_BOP_TRADEABLE);

        // A poison or shaman imbue was the dead player's own work and dies with
        // them. Nobody owns the copy yet, so this queues no save.
        if (copy->HasPoisonOrShamanImbue())
            copy->ClearEnchantment(TEMP_ENCHANTMENT_SLOT);

        copy->SetText(source->GetText());
        return copy;
    }
}

bool PlayerChestBuilder::AddItem(Item* item)
{
    // MAX_NR_LOOT_ITEMS is a HARD client bound, not a tuning value. Wow.exe
    // 12340 clamps the wire count at 0x006D55E7; its loot array at 0xC9D340 is
    // exactly eighteen 24-byte records; and the per-item slot index is used as
    // an array index with NO bounds check at 0x006D5781, where 18 lands on
    // 0xC9D4F0 - a live neighbouring global with its own accessor. A nineteenth
    // row corrupts unrelated client state rather than erroring. Nothing may
    // raise this; overflow has to go into another chest.
    if (!item || _items.size() >= MAX_NR_LOOT_ITEMS)
        return false;

    ChestItem entry;
    entry.Listing = CreateLootItem(item->GetEntry(), item->GetCount(), item->GetItemSuffixFactor(), item->GetItemRandomPropertyId());

    // A wrapped gift keeps what is inside it in character_gifts under its own
    // guid, which a copy cannot have. It goes in by template, as it always did.
    if (!item->IsWrapped())
    {
        entry.Instance.reset(CopyItemInstance(item));
        if (entry.Instance && _player)
            entry.TransmogEntry = _player->GetTransmogEntry(item->GetGUID());
    }

    _items.push_back(std::move(entry));
    return true;
}

namespace
{
    // How far the chest may be moved from where the player fell to find footing.
    // A few yards downhill still reads as "where they died"; one that has walked
    // to the next valley does not, and a chest left awkwardly on a slope beats a
    // chest nobody can associate with the corpse.
    constexpr float CHEST_GROUND_MAX_DRIFT = 40.0f;

    // A mid-air death can be a very long way up - fall damage kills at terminal
    // velocity, not on impact - so the floor search has to reach much further
    // than DEFAULT_HEIGHT_SEARCH's fifty yards.
    constexpr float CHEST_GROUND_SEARCH = 500.0f;

    // The box around the body searched for somewhere to stand before anything
    // else. Tall enough for a body several yards into the ground - a bot cut
    // off halfway along a straight line under a hill, or set down under a
    // slope - and narrow, so it answers "the ground over this body" and not
    // "somewhere nearby".
    constexpr float CHEST_STAND_SEARCH_SIDE = 3.0f;
    constexpr float CHEST_STAND_SEARCH_HEIGHT = 8.0f;

    // Where the chest should actually land.
    //
    // It used to be summoned at exactly the position the player died at, and
    // death does not wait for good footing: a fall kills you in mid-air, a cliff
    // kills you clinging to a face nothing can stand on. The chest stayed where
    // the body was - hanging in the air, or embedded in a rock wall - and the
    // gold with it.
    //
    // Two steps, because they answer two different questions. GetHeight answers
    // "where is the floor beneath this point", which fixes mid-air and nothing
    // else: a cliff face has a perfectly good floor height at every point of it
    // and none of them can be stood on. The navmesh answers "where is the
    // nearest place something could actually stand", which is what was asked
    // for - and it is the same mesh the fleet walks, so a spot it approves of is
    // a spot a bot can reach and loot.
    void ResolveChestGround(Player* player, Position& spot)
    {
        Map* map = player->GetMap();
        if (!map)
            return;

        // A death on a boat, a zeppelin or an elevator is its own problem: the
        // position travels with the transport, and snapping it to the world
        // floor would drop the chest into the sea the vessel is crossing. Leave
        // those exactly where they are rather than making them worse.
        if (player->GetTransport())
            return;

        float const startX = spot.GetPositionX();
        float const startY = spot.GetPositionY();
        float x = startX;
        float y = startY;
        float z = spot.GetPositionZ();

        // A body under the ground. A bot has no client holding it to the
        // terrain, so it can stand - and die - waist-deep or worse, and the two
        // steps below cannot see up: GetHeight looks only beneath the body, and
        // a path from the body to its own position keeps the body's height, as
        // Detour hands an endpoint inside a polygon back unchanged. Every such
        // cache came up under the ground.
        //
        // So the navmesh is asked first for the nearest place anything can stand,
        // above or below. That is the floor a body lying on a floor is already
        // on, the ground over a buried one, and the cave floor under a body in a
        // cave with the hillside a few yards over it. Nothing in the box - high
        // in the air, or no mmaps here - leaves it to the two steps below.
        {
            PathGenerator mesh(player);
            G3D::Vector3 standable;
            if (mesh.FindNearestNavMeshPoint(G3D::Vector3(x, y, z), CHEST_STAND_SEARCH_SIDE, standable,
                CHEST_STAND_SEARCH_HEIGHT))
            {
                // The mesh is within inches of the real surface; settle onto it.
                float standZ = standable.z;
                player->UpdateAllowedPositionZ(standable.x, standable.y, standZ);
                spot.Relocate(standable.x, standable.y, standZ, spot.GetOrientation());
                return;
            }
        }

        float const floorZ = map->GetHeight(player->GetPhaseMask(), x, y, z, true, CHEST_GROUND_SEARCH);
        if (floorZ > INVALID_HEIGHT && floorZ < z)
            z = floorZ;

        // PathGenerator's nearest-poly search is the part that does the real
        // work: when the destination is off the mesh it hands back the closest
        // point that is on it. When mmaps cannot answer - an unbuilt tile, a map
        // without them - it returns the destination unchanged, which is the
        // floor position from above, so the mid-air fix survives either way.
        PathGenerator path(player);
        path.SetUseStraightPath(true);
        path.CalculatePath(x, y, z, false);

        G3D::Vector3 const& end = path.GetActualEndPosition();
        float const driftX = end.x - startX;
        float const driftY = end.y - startY;
        if ((driftX * driftX + driftY * driftY) <= CHEST_GROUND_MAX_DRIFT * CHEST_GROUND_MAX_DRIFT)
        {
            x = end.x;
            y = end.y;
            z = end.z;
        }

        spot.Relocate(x, y, z, spot.GetOrientation());
    }
}

GameObject* PlayerChestBuilder::Summon(float heightOffset)
{
    if (!_player || !_chestEntry || (_items.empty() && !_money))
        return nullptr;

    Position spot = _player->GetPosition();
    ResolveChestGround(_player, spot);
    spot.m_positionZ += heightOffset;

    GameObject* chest = _player->SummonGameObject(_chestEntry, spot, QuaternionData(), _despawnTime, GO_SUMMON_TIMED_DESPAWN);
    if (!chest)
    {
        TC_LOG_WARN("playerbots.pve", "CustomLootChests: failed to summon chest {} for player {} ({})", _chestEntry, _player->GetName(), _player->GetGUID().ToString());
        return nullptr;
    }

    _player->RemoveGameObject(chest, false);
    chest->SetOwnerGUID(ObjectGuid::Empty);

    // These chests never went away, and GO_SUMMON_TIMED_DESPAWN is why it looked
    // like they did. WorldObject::SummonGameObject takes the AddGameObject arm
    // when the summoner is a Player (Object.cpp:2167) and so never reaches the
    // SetSpawnedByDefault(false) on the line below it; the two lines above then
    // clear the owner. That closes BOTH Delete() arms in GameObject::Update -
    // the "GetOwnerGUID() || GetSpellId()" one and the "!m_spawnedByDefault"
    // one - and for a chest the branch ahead of them returns early with
    // SetLootState(GO_READY) in any case. The registry only FORGETS a record at
    // its deadline; it never despawned anything.
    //
    // So every death this realm has seen has left an immortal cache standing
    // where it happened. Ask for the despawn explicitly rather than inferring it
    // from summon flags.
    chest->DespawnOrUnsummon(_despawnTime);

    // NOTE: an earlier version forced SetSpawnedByDefault(false) here, on the
    // reasoning that a player-summoned GameObject keeps m_spawnedByDefault true
    // and is therefore never isSpawned(). A probe on the live realm disproved
    // it outright - "isSpawned true -> true, spawnedByDefault false -> false" -
    // so the chest was always spawned and always findable, and the block was
    // doing nothing. Removed rather than left in as decoration.
    //
    // Bots ignoring chests was never a visibility problem: it was priority.
    // The chest lookup sat behind an errand scan that fires once every fifteen
    // seconds and only while the bot is idle, so a bot always found a fight or
    // an errand first.

    Loot& loot = chest->loot;
    loot.clear();
    loot.loot_type = LOOT_CORPSE;
    loot.lootOwnerGUID.Clear();

    for (ChestItem& entry : _items)
    {
        LootItem& item = entry.Listing;
        item.itemIndex = static_cast<uint32>(loot.items.size());
        loot.items.push_back(item);
        ++loot.unlootedCount;

        // The row hands over the copy of the real item rather than a fresh one
        // from the template. From here the chest's loot owns it. Should the loot
        // refuse it, the row still pays out by template and the copy dies with
        // this builder.
        if (Item* copy = entry.Instance.release())
            if (!loot.HoldItem(item.itemIndex, copy, entry.TransmogEntry))
                entry.Instance.reset(copy);
    }

    // Coin is not an item and does not count towards unlootedCount; the
    // client draws it as its own row and Loot::NotifyMoneyRemoved clears it.
    loot.gold = _money;

    chest->SetLootRecipient(nullptr);
    chest->SetLootState(GO_READY);
    chest->SetGoState(GO_STATE_READY);
    chest->ForceValuesUpdateAtIndex(GAMEOBJECT_DYNAMIC);
    chest->ForceValuesUpdateAtIndex(GAMEOBJECT_FLAGS);

    // Tell the registry where it is, so nothing ever has to search for it.
    RegisterChest(chest, _despawnTime, _player->GetGUID());
    return chest;
}

namespace
{
    std::mutex g_ChestRegistryLock;
    std::vector<ChestLocation> g_ChestRegistry;
}

void RegisterChest(GameObject* chest, Seconds despawnTime, ObjectGuid owner)
{
    if (!chest)
        return;

    ChestLocation record;
    record.Guid = chest->GetGUID();
    record.Entry = chest->GetEntry();
    record.MapId = chest->GetMapId();
    record.X = chest->GetPositionX();
    record.Y = chest->GetPositionY();
    record.Z = chest->GetPositionZ();
    record.ExpiresAt = GameTime::GetGameTime() + despawnTime.count();
    record.Owner = owner;

    std::lock_guard<std::mutex> guard(g_ChestRegistryLock);
    g_ChestRegistry.push_back(record);
}

ObjectGuid GetChestOwner(ObjectGuid chestGuid)
{
    std::lock_guard<std::mutex> guard(g_ChestRegistryLock);
    for (ChestLocation const& record : g_ChestRegistry)
        if (record.Guid == chestGuid)
            return record.Owner;

    return ObjectGuid::Empty;
}

void ForgetChest(ObjectGuid guid)
{
    std::lock_guard<std::mutex> guard(g_ChestRegistryLock);
    g_ChestRegistry.erase(std::remove_if(g_ChestRegistry.begin(), g_ChestRegistry.end(),
        [guid](ChestLocation const& record) { return record.Guid == guid; }), g_ChestRegistry.end());
}

bool IsPlayerBuiltChest(ObjectGuid guid)
{
    // Deliberately does NOT prune expired records the way FindNearestChest
    // does: the question here is "did we build this", and the object in hand is
    // proof it still exists whatever its despawn deadline says.
    std::lock_guard<std::mutex> guard(g_ChestRegistryLock);
    for (ChestLocation const& record : g_ChestRegistry)
        if (record.Guid == guid)
            return true;

    return false;
}

bool FindNearestChest(uint32 entry, uint32 mapId, float x, float y, float z, float maxDistance, ObjectGuid& outGuid)
{
    time_t const now = GameTime::GetGameTime();
    float const limitSq = maxDistance * maxDistance;
    float bestSq = limitSq;
    bool found = false;

    std::lock_guard<std::mutex> guard(g_ChestRegistryLock);

    // Drop anything past its own despawn deadline while we are here; the list
    // stays a handful of entries, so this never becomes the expensive part.
    g_ChestRegistry.erase(std::remove_if(g_ChestRegistry.begin(), g_ChestRegistry.end(),
        [now](ChestLocation const& record) { return record.ExpiresAt <= now; }), g_ChestRegistry.end());

    for (ChestLocation const& record : g_ChestRegistry)
    {
        if (record.Entry != entry || record.MapId != mapId)
            continue;

        float const dx = record.X - x;
        float const dy = record.Y - y;
        float const dz = record.Z - z;
        float const distSq = dx * dx + dy * dy + dz * dz;
        if (distSq > bestSq)
            continue;

        bestSq = distSq;
        outGuid = record.Guid;
        found = true;
    }

    return found;
}

void CollectItemsWithQuality(Player* player, ItemQualities quality, PlayerChestBuilder& chest, std::vector<ItemLocation>& removedItems,
    std::unordered_set<uint32> const& excludedEntries)
{
    if (!player)
        return;

    auto const tryStoreItem = [&](Item* item, uint8 bag, uint8 slot)
    {
        if (!item)
            return;

        if (ItemTemplate const* proto = item->GetTemplate())
        {
            // The hardcore field kit is never collected by ANY chest, whoever
            // is asking. Its duplicates read artifact quality as a marker that
            // they are loaners, which made every one of them a match for a
            // caller asking for artifacts - so dying in outdoor Dire Maul while
            // carrying beads emptied the wearer's entire issued set into the
            // bead chest. The kit is the floor: it is exempt by entry range in
            // the death rule, and it is exempt here for the same reason.
            if (IsFieldKitDuplicateEntry(item->GetEntry()))
                return;

            if (proto->Quality == quality && !excludedEntries.count(item->GetEntry()))
            {
                // Only record the removal the chest ACCEPTED. This push_back
                // used to sit outside the call, so anything past the cap was
                // stripped from the player by the callers and then existed
                // nowhere at all.
                if (chest.AddItem(item))
                    removedItems.push_back({ bag, slot });
            }
        }
    };

    for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
        tryStoreItem(player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot), INVENTORY_SLOT_BAG_0, slot);

    for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
        tryStoreItem(player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot), INVENTORY_SLOT_BAG_0, slot);

    for (uint8 bagSlot = INVENTORY_SLOT_BAG_START; bagSlot < INVENTORY_SLOT_BAG_END; ++bagSlot)
    {
        if (Bag* bag = player->GetBagByPos(bagSlot))
        {
            for (uint32 slot = 0; slot < bag->GetBagSize(); ++slot)
                tryStoreItem(bag->GetItemByPos(slot), bagSlot, slot);
        }
    }
}
}
