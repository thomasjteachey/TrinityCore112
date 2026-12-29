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

struct Profile
{
    uint8 Class;
    uint8 Tree;
    char const* Name;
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
    { CLASS_WARRIOR, 0, "Arms", Set384, { 18205, 278944, 278948, 278311, 275981, 278939, 18204, 278478, 0, 278260 } },
    { CLASS_WARRIOR, 1, "Fury", Set384, { 18205, 278944, 278948, 278311, 275981, 278939, 18204, 278555, 278447, 278260 } },
    { CLASS_WARRIOR, 2, "Protection", Set384, { 278980, 278944, 278549, 278269, 275981, 278208, 278550, 278555, 278992, 278260 } },
    { CLASS_PALADIN, 0, "Holy", Set402, { 278913, 278268, 278978, 278498, 280213, 19024, 280205, 278985, 279262, 272436 } },
    { CLASS_PALADIN, 1, "Protection", Set2087, { 278980, 278944, 278507, 278269, 275981, 278208, 278550, 278555, 278658, 272434 } },
    { CLASS_PALADIN, 2, "Retribution", Set2087, { 278980, 278944, 278685, 278311, 280212, 278939, 18204, 278478, 0, 272435 } },
    { CLASS_HUNTER,  0, "Beast Mastery", Set395, { 279498, 278951, 278499, 278433, 278426, 278939, 278215, 278669, 0, 278666 } },
    { CLASS_HUNTER,  1, "Marksmanship", Set395, { 279498, 278951, 278499, 278433, 278426, 278939, 278962, 278669, 0, 278957 } },
    { CLASS_HUNTER,  2, "Survival", Set395, { 278980, 278951, 278499, 278433, 278945, 278939, 278215, 278669, 0, 278666 } },
    { CLASS_ROGUE,   0, "Assassination", Set394, { 278980, 272767, 278948, 278945, 278433, 278939, 18204, 278670, 278461, 228165 } },
    { CLASS_ROGUE,   1, "Combat", Set394, { 278980, 278965, 278948, 278945, 278433, 278939, 278215, 278555, 278447, 278260 } },
    { CLASS_ROGUE,   2, "Subtlety", Set394, { 278980, 272767, 278948, 278945, 278433, 278939, 18204, 278670, 278461, 228165 } },
    { CLASS_PRIEST,  0, "Discipline", Set2074, { 278913, 278272, 278505, 278498, 275983, 19024, 280205, 278223, 19312, 278305 } },
    { CLASS_PRIEST,  1, "Holy", Set2074, { 278913, 278272, 278505, 278498, 275983, 19024, 280205, 278223, 19312, 278305 } },
    { CLASS_PRIEST,  2, "Shadow", Set389, { 278495, 18405, 278210, 275982, 278981, 272438, 278539, 278229, 0, 278226 } },
    { CLASS_SHAMAN,  0, "Elemental", Set2097, { 278546, 278320, 279494, 275982, 278981, 272438, 278539, 278668, 278658, 23199 } },
    { CLASS_SHAMAN,  1, "Enhancement", Set2089, { 278980, 279497, 278948, 278433, 278311, 278939, 18204, 278427, 0, 22395 } },
    { CLASS_SHAMAN,  2, "Restoration", Set2093, { 278913, 278392, 278978, 278498, 280213, 19024, 280205, 278223, 279262, 272431 } },
    { CLASS_MAGE,    0, "Arcane", Set388, { 278495, 18405, 280208, 279499, 278981, 272438, 278539, 22383, 17067, 278226 } },
    { CLASS_MAGE,    1, "Fire", Set388, { 278546, 18405, 279047, 275982, 278981, 272438, 278539, 22383, 19311, 278226 } },
    { CLASS_MAGE,    2, "Frost", Set388, { 278495, 18405, 278928, 275982, 278981, 272438, 278539, 22383, 17067, 278226 } },
    { CLASS_WARLOCK, 0, "Affliction", Set392, { 278546, 278659, 280208, 275982, 278981, 272438, 278539, 22383, 19309, 278226 } },
    { CLASS_WARLOCK, 1, "Demonology", Set392, { 278546, 272809, 278210, 275982, 278981, 272438, 278539, 22383, 17067, 278226 } },
    { CLASS_WARLOCK, 2, "Destruction", Set392, { 278495, 18405, 280208, 275982, 278981, 272438, 278539, 22383, 17067, 278226 } },
    { CLASS_DRUID,   0, "Balance", Set2078, { 278546, 278204, 278542, 275982, 278981, 272438, 278539, 278671, 0, 278460 } },
    { CLASS_DRUID,   1, "Feral", Set397, { 18205, 278965, 278948, 278311, 275981, 278939, 18204, 278477, 0, 278969 } },
    { CLASS_DRUID,   2, "Restoration", Set2077, { 278913, 14553, 278505, 278498, 275983, 19024, 280205, 278223, 19312, 272429 } },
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

std::string EquipOutfit(Player* player, Outfit const& gear)
{
    std::vector<Change> changes;
    for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
    {
        if (slot == EQUIPMENT_SLOT_BODY || slot == EQUIPMENT_SLOT_TABARD)
            continue;

        uint32 entry = gear[slot];
        uint16 pos = (uint16(INVENTORY_SLOT_BAG_0) << 8) | slot;
        Item* old = player->GetItemByPos(pos);
        if ((old ? old->GetEntry() : 0) == entry)
            continue;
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
        changes.push_back(std::move(change));
    }

    if (changes.empty())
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
    return "Your PvP set is equipped.";
}

struct npc_ety_outfitter : ScriptedAI
{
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
        AddGossipItemFor(player, GOSSIP_ICON_VENDOR, std::string("Equip my ") + profile->Name + " PvP BiS (free)",
            GOSSIP_SENDER_MAIN, uint32(GOSSIP_ACTION_INFO_DEF) + profile->Tree);
        SendGossipMenuFor(player, 1, me->GetGUID());
        return true;
    }

    bool OnGossipSelect(Player* player, uint32, uint32 index) override
    {
        uint32 action = GetGossipActionFor(player, index);
        CloseGossipMenuFor(player);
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
            EquipOutfit(player, gear) : "An outfit item is missing. No gear was changed.";
        player->GetSession()->SendNotification("%s", result.c_str());
        return true;
    }
};
}

void AddSC_custom_eternity_outfitter()
{
    RegisterCreatureAI(npc_ety_outfitter);
}
