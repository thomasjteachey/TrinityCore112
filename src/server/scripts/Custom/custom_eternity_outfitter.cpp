// Eternity only. One click issues the current spec's level 60 PvP kit.
#include "ScriptMgr.h"
#include "Bag.h"
#include "Creature.h"
#include "DBCStores.h"
#include "EternityClassRules.h"
#include "Item.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "ScriptedCreature.h"
#include "ScriptedGossip.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "TournamentMode.h"
#include "WorldSession.h"
#include <algorithm>
#include <array>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace
{
struct Armor
{
    std::array<uint32, 6> Alliance;
    std::array<uint32, 6> Horde;
};

// Forever spell IDs. Resolve the actual permanent enchant from the realm DBC.
struct Enchants
{
    uint32 Arcanum;
    uint32 Neck;
    uint32 Wrists;
    uint32 Hands;
    uint32 Cloak;
    uint32 OneHand;
    uint32 TwoHand;
};

constexpr Enchants Strength = { 15397, 1249019, 20010, 1248640, 1219587, 20034, 20034 };
constexpr Enchants Defense  = { 15389, 1249019, 20011, 1248640, 20014, 20034, 20034 };
constexpr Enchants Agility  = { 15402, 1249059, 1248599, 25080, 1219587, 23800, 27837 };
constexpr Enchants Healing  = { 22844, 1249058, 23802, 25079, 20014, 22750, 1248636 };
constexpr Enchants Arcane   = { 22844, 1249057, 1220624, 1213626, 20014, 22749, 1248607 };
constexpr Enchants Fire     = { 22844, 1249057, 1220624, 25078, 20014, 22749, 1248607 };
constexpr Enchants Frost    = { 22844, 1249057, 1220624, 25074, 20014, 22749, 1248607 };
constexpr Enchants Shadow   = { 22844, 1249057, 1220624, 25073, 20014, 22749, 1248607 };
constexpr Enchants Nature   = { 22844, 1249057, 1220624, 1248645, 20014, 22749, 1248607 };

struct Profile
{
    uint8 Class;
    uint8 Tree;
    char const* Name;
    Enchants const& Enchant;
    Armor const& Set;
    // Neck, waist, wrists, rings, second trinket, cloak, main, off, ranged.
    std::array<uint32, 10> Gear;
};

// Premier armor in head, shoulders, chest, legs, feet, hands order.
// Each row keeps the Alliance and Horde appearances of the same bonus family.
constexpr Armor Set384 = { { 272787, 272789, 272786, 272788, 272792, 272793 }, { 272507, 272509, 272506, 272508, 272510, 272513 } };
constexpr Armor Set402 = { { 273332, 273334, 273331, 273333, 273330, 273329 }, { 274253, 274255, 274252, 274254, 274251, 274250 } };
constexpr Armor Set2087 = { { 272783, 272785, 272782, 272784, 272781, 272780 }, { 274239, 274241, 274238, 274240, 274237, 274236 } };
constexpr Armor Set395 = { { 272774, 272777, 272775, 272776, 272771, 272772 }, { 272531, 272533, 272530, 272532, 272534, 272536 } };
constexpr Armor Set394 = { { 272764, 272766, 272762, 272765, 272755, 272763 }, { 272526, 272527, 272528, 272529, 272523, 272525 } };
constexpr Armor Set2074 = { { 273421, 273423, 273424, 273422, 273426, 273427 }, { 273434, 273433, 273435, 273436, 273429, 273431 } };
constexpr Armor Set389 = { { 272818, 272820, 272821, 272819, 272823, 272824 }, { 272575, 272574, 272576, 272577, 272570, 272572 } };
constexpr Armor Set2097 = { { 274203, 274205, 274202, 274204, 274198, 274199 }, { 273341, 273343, 273340, 273342, 273336, 273337 } };
constexpr Armor Set2089 = { { 274188, 274190, 274187, 274189, 274183, 274184 }, { 272543, 272545, 272542, 272544, 272538, 272539 } };
constexpr Armor Set2093 = { { 274211, 274213, 274210, 274212, 274206, 274207 }, { 273349, 273351, 273348, 273350, 273344, 273345 } };
constexpr Armor Set388 = { { 272750, 272753, 272752, 272751, 272746, 272749 }, { 272498, 272501, 272500, 272499, 272504, 272505 } };
constexpr Armor Set392 = { { 272802, 272804, 272805, 272803, 272807, 272808 }, { 272559, 272558, 272560, 272561, 272554, 272556 } };
constexpr Armor Set2078 = { { 273394, 273392, 273395, 273393, 273396, 273391 }, { 273406, 273407, 273405, 273408, 273410, 273411 } };
constexpr Armor Set397 = { { 272760, 272758, 272761, 272759, 272768, 272757 }, { 272515, 272516, 272514, 272517, 272519, 272520 } };
constexpr Armor Set2077 = { { 273402, 273400, 273403, 273401, 273404, 273399 }, { 273414, 273415, 273413, 273416, 273418, 273419 } };

// Active talent tab, set and world entries. The other trinket is the faction insignia.
constexpr Profile Profiles[] =
{
    { CLASS_WARRIOR, 0, "Arms", Strength, Set384, { 18205, 278944, 278948, 278311, 275981, 278939, 18204, 278478, 0, 278260 } },
    { CLASS_WARRIOR, 1, "Fury", Strength, Set384, { 18205, 278944, 278948, 278311, 275981, 278939, 18204, 278555, 278447, 278260 } },
    { CLASS_WARRIOR, 2, "Protection", Defense, Set384, { 278980, 278944, 278549, 278269, 275981, 278208, 278550, 278555, 278992, 278260 } },
    { CLASS_PALADIN, 0, "Holy", Healing, Set402, { 278913, 278268, 278978, 278498, 280213, 19024, 280205, 278985, 279262, 272436 } },
    { CLASS_PALADIN, 1, "Protection", Defense, Set2087, { 278980, 278944, 278507, 278269, 275981, 278208, 278550, 278555, 278658, 272434 } },
    { CLASS_PALADIN, 2, "Retribution", Strength, Set2087, { 278980, 278944, 278685, 278311, 280212, 278939, 18204, 278478, 0, 272435 } },
    { CLASS_HUNTER,  0, "Beast Mastery", Agility, Set395, { 279498, 278951, 278499, 278433, 278426, 278939, 278215, 278669, 0, 278666 } },
    { CLASS_HUNTER,  1, "Marksmanship", Agility, Set395, { 279498, 278951, 278499, 278433, 278426, 278939, 278962, 278669, 0, 278957 } },
    { CLASS_HUNTER,  2, "Survival", Agility, Set395, { 278980, 278951, 278499, 278433, 278945, 278939, 278215, 278669, 0, 278666 } },
    { CLASS_ROGUE,   0, "Assassination", Agility, Set394, { 278980, 272767, 278948, 278945, 278433, 278939, 18204, 278670, 278461, 228165 } },
    { CLASS_ROGUE,   1, "Combat", Agility, Set394, { 278980, 278965, 278948, 278945, 278433, 278939, 278215, 278555, 278447, 278260 } },
    { CLASS_ROGUE,   2, "Subtlety", Agility, Set394, { 278980, 272767, 278948, 278945, 278433, 278939, 18204, 278670, 278461, 228165 } },
    { CLASS_PRIEST,  0, "Discipline", Healing, Set2074, { 278913, 278272, 278505, 278498, 275983, 19024, 280205, 278223, 19312, 278305 } },
    { CLASS_PRIEST,  1, "Holy", Healing, Set2074, { 278913, 278272, 278505, 278498, 275983, 19024, 280205, 278223, 19312, 278305 } },
    { CLASS_PRIEST,  2, "Shadow", Shadow, Set389, { 278495, 18405, 278210, 275982, 278981, 272438, 278539, 278229, 0, 278226 } },
    { CLASS_SHAMAN,  0, "Elemental", Nature, Set2097, { 278546, 278320, 279494, 275982, 278981, 272438, 278539, 278668, 278658, 23199 } },
    { CLASS_SHAMAN,  1, "Enhancement", Strength, Set2089, { 278980, 279497, 278948, 278433, 278311, 278939, 18204, 278427, 0, 22395 } },
    { CLASS_SHAMAN,  2, "Restoration", Healing, Set2093, { 278913, 278392, 278978, 278498, 280213, 19024, 280205, 278223, 279262, 272431 } },
    { CLASS_MAGE,    0, "Arcane", Arcane, Set388, { 278495, 18405, 280208, 279499, 278981, 272438, 278539, 22383, 17067, 278226 } },
    { CLASS_MAGE,    1, "Fire", Fire, Set388, { 278546, 18405, 279047, 275982, 278981, 272438, 278539, 22383, 19311, 278226 } },
    { CLASS_MAGE,    2, "Frost", Frost, Set388, { 278495, 18405, 278928, 275982, 278981, 272438, 278539, 22383, 17067, 278226 } },
    { CLASS_WARLOCK, 0, "Affliction", Shadow, Set392, { 278546, 278659, 280208, 275982, 278981, 272438, 278539, 22383, 19309, 278226 } },
    { CLASS_WARLOCK, 1, "Demonology", Shadow, Set392, { 278546, 272809, 278210, 275982, 278981, 272438, 278539, 22383, 17067, 278226 } },
    { CLASS_WARLOCK, 2, "Destruction", Fire, Set392, { 278495, 18405, 280208, 275982, 278981, 272438, 278539, 22383, 17067, 278226 } },
    { CLASS_DRUID,   0, "Balance", Arcane, Set2078, { 278546, 278204, 278542, 275982, 278981, 272438, 278539, 278671, 0, 278460 } },
    { CLASS_DRUID,   1, "Feral", Agility, Set397, { 18205, 278965, 278948, 278311, 275981, 278939, 18204, 278477, 0, 278969 } },
    { CLASS_DRUID,   2, "Restoration", Healing, Set2077, { 278913, 14553, 278505, 278498, 275983, 19024, 280205, 278223, 19312, 272429 } },
};

Profile const* ActiveProfile(Player const* player)
{
    std::array<uint32, 3> points = {};
    for (TalentEntry const* talent : sTalentStore)
    {
        TalentTabEntry const* tab = talent ? sTalentTabStore.LookupEntry(talent->TabID) : nullptr;
        if (!tab || tab->PetTalentMask || !(tab->ClassMask & player->GetClassMask()) || tab->OrderIndex >= points.size())
            continue;

        for (int rank = MAX_TALENT_RANK - 1; rank >= 0; --rank)
            if (talent->SpellRank[rank] && player->HasTalent(talent->SpellRank[rank], player->GetActiveSpec()))
            {
                points[tab->OrderIndex] += rank + 1;
                break;
            }
    }

    // Same first-tab tie break as the Forever talent selector.
    auto best = std::max_element(points.begin(), points.end());
    if (*best)
        for (Profile const& profile : Profiles)
            if (profile.Class == player->GetClass() && profile.Tree == best - points.begin())
                return &profile;
    return nullptr;
}

using Outfit = std::array<uint32, EQUIPMENT_SLOT_END>;

bool Trained(Player const* player, uint32 entry)
{
    ItemTemplate const* proto = sObjectMgr->GetItemTemplate(entry);
    return proto && (!proto->GetSkill() || player->GetSkillValue(proto->GetSkill()));
}

// Keep one-click gearing useful before a world character has visited all
// weapon masters. Never grant skills or bypass the core's equip checks.
void ChooseWeapons(Player const* player, Outfit& gear)
{
    uint32& main = gear[EQUIPMENT_SLOT_MAINHAND];
    uint32& off = gear[EQUIPMENT_SLOT_OFFHAND];
    uint32& ranged = gear[EQUIPMENT_SLOT_RANGED];
    switch (player->GetClass())
    {
        case CLASS_WARRIOR:
            if (off == 278447 && !player->CanDualWield())
                off = 278992;
            else if (off == 278447 && !Trained(player, off))
                off = 280207;
            break;
        case CLASS_HUNTER:
            if (!Trained(player, main))
                main = 278477;
            break;
        case CLASS_ROGUE:
            if (!Trained(player, main) || !Trained(player, off))
            {
                main = 278670;
                off = 278461;
            }
            break;
        case CLASS_SHAMAN:
            if (!Trained(player, main))
                main = !off ? 278477 : (main == 278223 ? 278551 : 2243);
            break;
        case CLASS_PRIEST:
        case CLASS_DRUID:
            if (!Trained(player, main))
                main = 278551;
            break;
        case CLASS_MAGE:
        case CLASS_WARLOCK:
            if (!Trained(player, main))
            {
                main = 278229;
                off = 0;
            }
            break;
        default:
            break;
    }

    if (!Trained(player, ranged) && (player->GetClass() == CLASS_WARRIOR || player->GetClass() == CLASS_HUNTER))
        for (uint32 entry : { 278666u, 279273u, 278957u })
            if (Trained(player, entry))
            {
                ranged = entry;
                break;
            }
}

bool MakeOutfit(Player const* player, Profile const& profile, Outfit& gear)
{
    bool const horde = player->GetTeam() == HORDE;
    auto const& a = horde ? profile.Set.Horde : profile.Set.Alliance;
    auto const& g = profile.Gear;
    gear = { a[0], g[0], a[1], 0, a[2], g[1], a[3], a[4], g[2], a[5],
        g[3], g[4], horde ? 274444u : 274445u, g[5], g[6], g[7], g[8], g[9], 0 };
    ChooseWeapons(player, gear);

    // The greater insignias are the same physical entries in both shops.
    if (Tournament::IsTournamentCharacter(player))
        for (uint32& entry : gear)
            if (entry && entry != 274444 && entry != 274445)
            {
                entry = Tournament::GetTournamentItem(entry);
                if (!entry)
                    return false;
            }
    // Item::CreateItem aborts the server for an unknown template.
    return std::all_of(gear.begin(), gear.end(), [](uint32 entry)
    {
        return !entry || sObjectMgr->GetItemTemplate(entry);
    });
}

struct Change
{
    uint16 Position;
    Item* Old;
    Item* Next;
    std::unique_ptr<Item> Created;
    ItemPosCountVec Storage;
};

// Reserve distinct destinations, including bag slots vacated by reused gear.
// Validate each exact position so specialty bags cannot count as empty space.
bool ReserveStorage(Player* player, std::vector<Change>& changes)
{
    std::vector<uint16> space;
    for (Change const& change : changes)
        if (change.Next && !change.Created && !change.Next->IsEquipped())
            space.push_back(change.Next->GetPos());

    auto addEmpty = [&](uint8 bag, uint8 first, uint32 end)
    {
        for (uint32 i = first; i < end; ++i)
            if (!player->GetItemByPos(bag, i))
                space.push_back((uint16(bag) << 8) | i);
    };
    addEmpty(INVENTORY_SLOT_BAG_0, INVENTORY_SLOT_ITEM_START, INVENTORY_SLOT_ITEM_END);
    for (uint8 index = INVENTORY_SLOT_BAG_START; index < INVENTORY_SLOT_BAG_END; ++index)
        if (Bag* bag = player->GetBagByPos(index))
            addEmpty(index, 0, bag->GetBagSize());

    for (Change& change : changes)
    {
        if (!change.Old)
            continue;
        // A ring, trinket or weapon moving across slots needs no bag space.
        if (std::any_of(changes.begin(), changes.end(), [&](Change const& c) { return c.Next == change.Old; }))
            continue;

        auto it = std::find_if(space.begin(), space.end(), [&](uint16 pos)
        {
            change.Storage.clear();
            return player->CanStoreItem(pos >> 8, pos & 255, change.Storage, change.Old, true) == EQUIP_ERR_OK &&
                change.Storage.size() == 1 && change.Storage.front().pos == pos;
        });
        if (it == space.end())
            return false;
        space.erase(it);
    }
    return true;
}

uint32 EnchantSpell(Profile const& profile, uint8 slot, ItemTemplate const& item)
{
    Enchants const& ench = profile.Enchant;
    switch (slot)
    {
        case EQUIPMENT_SLOT_HEAD:
        case EQUIPMENT_SLOT_LEGS:      return ench.Arcanum;
        case EQUIPMENT_SLOT_NECK:      return ench.Neck;
        case EQUIPMENT_SLOT_SHOULDERS: return 22599;   // Chromatic Mantle of the Dawn
        case EQUIPMENT_SLOT_CHEST:     return 20025;   // Greater Stats
        case EQUIPMENT_SLOT_FEET:      return 1328948; // Speed
        case EQUIPMENT_SLOT_WRISTS:    return ench.Wrists;
        case EQUIPMENT_SLOT_HANDS:     return ench.Hands;
        case EQUIPMENT_SLOT_BACK:      return ench.Cloak;
        case EQUIPMENT_SLOT_MAINHAND:  return item.InventoryType == INVTYPE_2HWEAPON ? ench.TwoHand : ench.OneHand;
        case EQUIPMENT_SLOT_OFFHAND:
            if (item.InventoryType == INVTYPE_SHIELD)
                return 1219581; // Excellent Stamina
            if (item.InventoryType == INVTYPE_HOLDABLE)
                return 1219577; // Superior Intellect
            return ench.OneHand;
        case EQUIPMENT_SLOT_RANGED:
            return profile.Class == CLASS_HUNTER ? 1307050 : 0; // SAF-T Ultra Precision Scope
        default:
            return 0;
    }
}

struct PendingEnchant
{
    Item* Target;
    uint32 Id;
};

// Check the final loadout before moving anything. Repeated visits fill empty
// slots on existing items, preserving player choices and temporary imbues.
bool PlanEnchant(Profile const& profile, uint8 slot, Item* item, std::vector<PendingEnchant>& pending)
{
    if (!item || item->GetEnchantmentId(PERM_ENCHANTMENT_SLOT))
        return true;
    ItemTemplate const& proto = *item->GetTemplate();
    uint32 spellId = EnchantSpell(profile, slot, proto);
    if (!spellId)
        return true;

    SpellInfo const* spell = sSpellMgr->GetSpellInfo(spellId);
    if (!spell || spell->GetEffect(EFFECT_0).Effect != SPELL_EFFECT_ENCHANT_ITEM ||
        !item->IsFitToSpellRequirements(spell) || proto.ItemLevel < spell->BaseLevel ||
        (proto.RequiredLevel && proto.RequiredLevel < spell->BaseLevel))
        return false;

    uint32 id = spell->GetEffect(EFFECT_0).MiscValue;
    SpellItemEnchantmentEntry const* enchant = sSpellItemEnchantmentStore.LookupEntry(id);
    if (!enchant || enchant->MinLevel > 60 || enchant->RequiredSkillID)
        return false;

    pending.push_back({ item, id });
    return true;
}

std::string EquipOutfit(Player* player, Profile const& profile, Outfit const& gear)
{
    std::vector<Change> changes;
    std::vector<PendingEnchant> pending;
    constexpr char const* invalidEnchant = "A set enchant is unavailable. No gear was changed.";
    for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
    {
        if (slot == EQUIPMENT_SLOT_BODY || slot == EQUIPMENT_SLOT_TABARD)
            continue;

        uint32 entry = gear[slot];
        uint16 pos = (uint16(INVENTORY_SLOT_BAG_0) << 8) | slot;
        Item* old = player->GetItemByPos(pos);
        if ((old ? old->GetEntry() : 0) == entry)
        {
            if (!PlanEnchant(profile, slot, old, pending))
                return invalidEnchant;
            continue;
        }
        if (old && (old->IsInTrade() || player->CanUnequipItem(pos, false) != EQUIP_ERR_OK))
            return "Finish trading or unlock your equipment first.";

        Change change{ pos, old, nullptr, {}, {} };
        if (entry)
        {
            change.Next = player->GetItemByEntry(entry);
            if (!change.Next)
            {
                if (player->GetItemCount(entry, true))
                    return "Move " + sObjectMgr->GetItemTemplate(entry)->Name1 + " from your bank into your bags first.";
                change.Created.reset(Item::CreateItem(entry, 1, player));
                change.Next = change.Created.get();
            }
            if (!change.Next || change.Next->IsInTrade() || player->CanUseItem(change.Next) != EQUIP_ERR_OK)
                return "Cannot use " + sObjectMgr->GetItemTemplate(entry)->Name1 + ". Check your weapon and armor training.";
        }
        if (!PlanEnchant(profile, slot, change.Next, pending))
            return invalidEnchant;
        changes.push_back(std::move(change));
    }

    if (changes.empty() && pending.empty())
        return "You are already wearing this set.";
    if (!ReserveStorage(player, changes))
        return "Make room in your bags for your current gear.";

    // Check the final hand layout without a stale two-hander or conflicting
    // unique ring. Nothing is issued or moved out of bags until all slots pass.
    for (Change const& change : changes)
        if (change.Old)
            player->RemoveItem(INVENTORY_SLOT_BAG_0, change.Position & 255, true);

    for (Change const& change : changes)
    {
        uint16 dest = 0;
        if (change.Next && (player->CanEquipItem(change.Position & 255, dest, change.Next, false) != EQUIP_ERR_OK ||
            dest != change.Position))
        {
            for (Change const& restore : changes)
                if (restore.Old)
                    player->EquipItem(restore.Position, restore.Old, true);
            return "You cannot equip this set right now.";
        }
    }

    for (Change const& change : changes)
        if (change.Next && !change.Created && change.Next->GetSlot() != NULL_SLOT)
            player->RemoveItem(change.Next->GetBagSlot(), change.Next->GetSlot(), true);
    for (Change& change : changes)
    {
        if (!change.Storage.empty())
            player->StoreItem(change.Storage, change.Old, true);
        if (change.Next)
        {
            if (change.Created)
                change.Created->SetBinding(true);
            player->EquipItem(change.Position, change.Created ? change.Created.release() : change.Next, true);
        }
    }
    for (PendingEnchant const& enchant : pending)
    {
        enchant.Target->SetEnchantment(PERM_ENCHANTMENT_SLOT, enchant.Id, 0, 0, player->GetGUID());
        player->ApplyEnchantment(enchant.Target, PERM_ENCHANTMENT_SLOT, true);
        player->RemoveTradeableItem(enchant.Target);
        enchant.Target->ClearSoulboundTradeable(player);
    }
    return "Your enchanted PvP set is equipped.";
}

// The complete inventory exceeds the 150 items Mados can display at once.
struct npc_ety_landers : ScriptedAI
{
    enum Page : uint32
    {
        ArmorScrolls = GOSSIP_ACTION_INFO_DEF,
        WeaponScrolls,
        Supplies
    };

    explicit npc_ety_landers(Creature* creature) : ScriptedAI(creature) { }

    static Page PageFor(ItemTemplate const& item)
    {
        SpellInfo const* spell = sSpellMgr->GetSpellInfo(item.Spells[0].SpellId);
        if (!spell || !spell->IsAbilityOfSkillType(SKILL_ENCHANTING) || !spell->HasEffect(SPELL_EFFECT_ENCHANT_ITEM))
            return Supplies;
        if (spell->EquippedItemClass == ITEM_CLASS_WEAPON ||
            (spell->EquippedItemSubClassMask & (1 << ITEM_SUBCLASS_ARMOR_SHIELD)) ||
            (spell->EquippedItemInventoryTypeMask & ((1 << INVTYPE_SHIELD) | (1 << INVTYPE_HOLDABLE))))
            return WeaponScrolls;
        return ArmorScrolls;
    }

    bool OnGossipHello(Player* player) override
    {
        if (!EternityRules::ForeverClasses())
            return false;
        ClearGossipMenuFor(player);
        AddGossipItemFor(player, GOSSIP_ICON_VENDOR, "Armor and necklace enchants", GOSSIP_SENDER_MAIN, ArmorScrolls);
        AddGossipItemFor(player, GOSSIP_ICON_VENDOR, "Weapon, shield and off-hand enchants", GOSSIP_SENDER_MAIN, WeaponScrolls);
        AddGossipItemFor(player, GOSSIP_ICON_VENDOR, "Arcanums, scopes, kits and other supplies", GOSSIP_SENDER_MAIN, Supplies);
        SendGossipMenuFor(player, 1, me->GetGUID());
        return true;
    }

    bool OnGossipSelect(Player* player, uint32, uint32 index) override
    {
        uint32 page = GetGossipActionFor(player, index);
        CloseGossipMenuFor(player);
        if (EternityRules::ForeverClasses() && page >= ArmorScrolls && page <= Supplies)
            player->GetSession()->SendListInventory(me->GetGUID(), [page](ItemTemplate const& item)
            {
                return PageFor(item) == page;
            });
        return true;
    }
};

struct npc_ety_outfitter : ScriptedAI
{
    static constexpr uint32 KeepGear = GOSSIP_ACTION_INFO_DEF + 3;

    explicit npc_ety_outfitter(Creature* creature) : ScriptedAI(creature) { }

    bool OnGossipHello(Player* player) override
    {
        if (!EternityRules::ForeverClasses())
            return false;
        ClearGossipMenuFor(player);
        Profile const* profile = ActiveProfile(player);
        if (player->GetLevel() != 60 || !profile)
        {
            player->GetSession()->SendNotification("Reach level 60 and spend talent points to choose your PvP set.");
            return true;
        }
        // Clients can auto-select a lone vendor option. Always offer a
        // conversation with an explicit way to leave the outfit unchanged.
        AddGossipItemFor(player, GOSSIP_ICON_CHAT, std::string("Equip my enchanted ") + profile->Name + " PvP BiS (free)",
            GOSSIP_SENDER_MAIN, uint32(GOSSIP_ACTION_INFO_DEF) + profile->Tree);
        AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Keep my current gear.", GOSSIP_SENDER_MAIN, KeepGear);
        SendGossipMenuFor(player, 1, me->GetGUID());
        return true;
    }

    bool OnGossipSelect(Player* player, uint32, uint32 index) override
    {
        uint32 action = GetGossipActionFor(player, index);
        CloseGossipMenuFor(player);
        if (action == KeepGear)
            return true;

        Profile const* profile = ActiveProfile(player);
        if (!EternityRules::ForeverClasses() || !profile || action != uint32(GOSSIP_ACTION_INFO_DEF) + profile->Tree ||
            player->GetLevel() != 60 || !player->IsAlive() || player->IsInCombat() || player->GetTradeData() ||
            player->IsNonMeleeSpellCast(false) || player->InBattleground())
        {
            player->GetSession()->SendNotification("Talk to me again when you are ready and out of combat.");
            return true;
        }

        Outfit gear;
        std::string result = MakeOutfit(player, *profile, gear) ?
            EquipOutfit(player, *profile, gear) : "An outfit item is missing. No gear was changed.";
        player->GetSession()->SendNotification("%s", result.c_str());
        return true;
    }
};
}

void AddSC_custom_eternity_outfitter()
{
    RegisterCreatureAI(npc_ety_outfitter);
    RegisterCreatureAI(npc_ety_landers);
}
