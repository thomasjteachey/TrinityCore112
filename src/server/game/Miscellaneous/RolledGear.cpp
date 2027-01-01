/*
 * Centurion: rolled gear and monster rarity, see RolledGear.h.
 */

#include "RolledGear.h"
#include "Chat.h"
#include "Config.h"
#include "Creature.h"
#include "DatabaseEnv.h"
#include "DBCStores.h"
#include "Formulas.h"
#include "GameObject.h"
#include "Group.h"
#include "Item.h"
#include "Miscellaneous/Hirelings.h"
#include "Legacy.h"
#include "Log.h"
#include "Loot.h"
#include "Map.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "QuestDef.h"
#include "Random.h"
#include "SpellInfo.h"
#include "StringConvert.h"
#include "TournamentMode.h"
#include "Util.h"
#include "WorldSession.h"
#include <algorithm>
#include <array>

namespace RolledGear
{
namespace
{
    using Chances = std::array<float, 4>;                   // green, blue, purple, orange, in percent

    struct
    {
        bool Enabled = false;
        bool Monsters = false;
        uint32 MonsterMinLevel = 5;
        float DropNormal = 3.0f;
        float DropElite = 8.0f;
        float DropRare = 35.0f;
        float DropBoss = 100.0f;
        float DropChest = 25.0f;
        float Ember = 25.0f;
        float DropOrb = 50.0f;
        float QuestOrb = 25.0f;
        float QuestAscension = 0.3f;
        float HardQuestAscension = 10.0f;
        bool WideSeeds = false;                             // the database can hold what a reroll makes
        Chances Gear{ { 32.0f, 21.3f, 4.0f, 0.2f } };       // what is left is white
        Chances Normal{ { 6.0f, 2.0f, 0.5f, 0.1f } };
        Chances Elite{ { 10.0f, 4.0f, 1.2f, 0.3f } };
        Chances Boss{ { 25.0f, 15.0f, 8.0f, 3.0f } };
    } Config;

    // What a monster's rarity does: its health, its damage, the least chance of a drop, and how many items a drop is.
    struct Tier { float Health, Damage, BossHealth, BossDamage, Chance; uint32 Items; };
    constexpr Tier Tiers[RARITY_COUNT] =
    {
        { 1.0f, 1.0f,  1.0f,  1.0f,    0.0f, 1 },
        { 1.3f, 1.1f,  1.15f, 1.05f,  15.0f, 1 },
        { 1.7f, 1.2f,  1.3f,  1.1f,   50.0f, 1 },
        { 2.4f, 1.35f, 1.5f,  1.15f, 100.0f, 2 },
        { 3.5f, 1.5f,  1.75f, 1.2f,  100.0f, 4 }
    };

    Chances ReadChances(char const* key, char const* defaults)
    {
        Chances out{ { 0.0f, 0.0f, 0.0f, 0.0f } };
        std::string const text = sConfigMgr->GetStringDefault(key, defaults);
        size_t i = 0;
        for (std::string_view token : Trinity::Tokenize(text, ' ', false))
            if (i < out.size())
                out[i++] = std::clamp(Trinity::StringTo<float>(token).value_or(0.0f), 0.0f, 100.0f);
        return out;
    }

    bool IsBoss(Creature const* creature)
    {
        return creature->isWorldBoss() || creature->IsDungeonBoss() || creature->GetCreatureTemplate()->rank == CREATURE_ELITE_WORLDBOSS;
    }

    bool IsRare(Creature const* creature)
    {
        uint32 const rank = creature->GetCreatureTemplate()->rank;
        return rank == CREATURE_ELITE_RARE || rank == CREATURE_ELITE_RAREELITE;
    }

    uint8 PickRarity(Chances const& chances)
    {
        float roll = frand(0.0f, 100.0f);
        for (uint8 rarity = ORANGE; rarity > WHITE; --rarity)
        {
            if (roll < chances[rarity - 1])
                return rarity;
            roll -= chances[rarity - 1];
        }
        return WHITE;
    }

    Chances const& ChancesOf(Creature const* creature)
    {
        return IsBoss(creature) || IsRare(creature) ? Config.Boss : creature->isElite() ? Config.Elite : Config.Normal;
    }

    // A creature a player may fight and that is nobody's: no critter, no guard, no townsfolk, no pet, nothing summoned.
    bool CanBeRare(Creature const* creature)
    {
        CreatureTemplate const* proto = creature->GetCreatureTemplate();
        if (creature->IsPet() || creature->IsSummon() || creature->IsGuardian() || creature->IsTotem() || creature->IsVehicle())
            return false;
        if (creature->IsTrigger() || creature->IsCivilian() || creature->IsGuard() || proto->npcflag)
            return false;
        if (proto->type == CREATURE_TYPE_CRITTER || proto->type == CREATURE_TYPE_NON_COMBAT_PET || proto->type == CREATURE_TYPE_TOTEM || proto->type == CREATURE_TYPE_GAS_CLOUD)
            return false;
        if (proto->unit_flags & (UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_UNINTERACTIBLE | UNIT_FLAG_IMMUNE_TO_PC))
            return false;
        if (proto->flags_extra & CREATURE_FLAG_EXTRA_NO_XP)
            return false;

        FactionTemplateEntry const* faction = sFactionTemplateStore.LookupEntry(proto->faction);
        return faction && !(faction->FriendGroup & (FACTION_MASK_PLAYER | FACTION_MASK_ALLIANCE | FACTION_MASK_HORDE));
    }

    // What a creature may get by chance: nothing that breaks up a boss fight, and only what it has the hands for.
    bool MayRoll(Creature const* creature, uint8 mod)
    {
        switch (mod)
        {
            case POUNDING:
            case SPLITTING:
            case POPULAR:
            case JITTERY:
            case COWARDICE:
                return !IsBoss(creature);
            case BORROWING:
                return !IsBoss(creature) && (creature->GetCreatureType() == CREATURE_TYPE_HUMANOID || creature->GetCreatureType() == CREATURE_TYPE_UNDEAD);
            default:
                return true;
        }
    }

    uint32 MakeField(Creature const* creature, uint8 rarity)
    {
        uint32 field = MONSTER_MARK | rarity;
        std::vector<uint8> mods;
        for (uint8 mod = MOD_NONE + 1; mod < MONSTER_MOD_COUNT; ++mod)
            if (MayRoll(creature, mod))
                mods.push_back(mod);
        for (uint32 i = 0; i < rarity && i < MONSTER_MODS; ++i)    // one modifier for each step above white
        {
            std::swap(mods[i], mods[urand(i, uint32(mods.size()) - 1)]);
            field = WithMonsterMod(field, i, mods[i]);
        }
        return field;
    }

    // Takes on, or puts off, what a modifier changes once rather than whenever it is asked.
    void ApplyOnce(Creature* creature, uint32 field, bool apply)
    {
        if (HasMonsterMod(field, FRENZIED))
        {
            for (uint8 attack = BASE_ATTACK; attack < MAX_ATTACK; ++attack)
                creature->ApplyAttackTimePercentMod(WeaponAttackType(attack), 30.0f, apply);
            creature->ApplyCastTimePercentMod(30.0f, apply);
        }
        if (HasMonsterMod(field, GIANT))
            creature->SetObjectScale(creature->GetObjectScale() * (apply ? 1.3f : 1.0f / 1.3f));
    }

    void SetField(Creature* creature, uint32 field, bool scaleHealth)
    {
        StartMonster(creature, field);
        uint32 const before = MonsterField(creature);
        if (before == field)
            return;

        float const was = HealthFactor(creature);
        ApplyOnce(creature, before, false);
        creature->SetPetNameTimestamp(field);
        ApplyOnce(creature, field, true);

        // A creature in the making gets its health after this (Creature::UpdateLevelDependantStats).
        if (scaleHealth)
        {
            float const factor = HealthFactor(creature) / was;
            float const part = creature->GetMaxHealth() ? float(creature->GetHealth()) / float(creature->GetMaxHealth()) : 1.0f;
            uint32 const health = std::max<uint32>(1, uint32(float(creature->GetMaxHealth()) * factor));
            creature->SetCreateHealth(health);
            creature->SetStatFlatModifier(UNIT_MOD_HEALTH, BASE_VALUE, float(health));
            creature->SetMaxHealth(health);
            if (creature->IsAlive())
                creature->SetHealth(std::max<uint32>(1, uint32(float(health) * part)));
            creature->ResetPlayerDamageReq();
        }
        creature->UpdateSpeed(MOVE_RUN);
    }

    uint32 PickEntry(uint32 level, uint8 rarity)
    {
        uint32 const band = std::clamp<uint32>((level + BAND_STEP / 2) / BAND_STEP, 1, BAND_COUNT) - 1;
        for (uint32 tries = 0; tries < 50; ++tries)
        {
            uint32 const kind = urand(0, KIND_COUNT - 1);
            Kind const& what = KindAt(kind);
            if (what.itemClass == ITEM_CLASS_ARMOR && what.subClass == ITEM_SUBCLASS_ARMOR_PLATE && band < 8)
                continue;                                   // nobody wears plate before level 40
            uint32 const entry = EntryOf(kind, band, rarity);
            if (sObjectMgr->GetItemTemplate(entry))
                return entry;
        }
        return 0;
    }

    // Whoever of the looter's group is here and may have such an item; tournament characters open no loot of it.
    Player* WhoGetsIt(Player* looter, WorldObject const* from)
    {
        if (!looter)
            return nullptr;
        if (MayHave(looter))
            return looter;
        if (Group* group = Hirelings::SharedGroup(looter))
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                if (Player* member = ref->GetSource())
                    if (MayHave(member) && !Hirelings::IsHireling(member->GetGUID()) && member->IsAtGroupRewardDistance(from))
                        return member;
        return nullptr;
    }

    void AddLoot(Loot& loot, Player* looter, Group* group, uint32 entry)
    {
        ItemTemplate const* proto = entry ? sObjectMgr->GetItemTemplate(entry) : nullptr;
        if (!proto || loot.items.size() >= 16)
            return;

        LootItem item;
        item.itemid = entry;
        item.itemIndex = uint32(loot.items.size());
        item.randomPropertyId = NewSeed(entry);
        item.count = 1;
        if (group)
        {
            LootMethod const method = group->GetLootMethod();
            item.is_underthreshold = (method == GROUP_LOOT || method == NEED_BEFORE_GREED || method == MASTER_LOOT) && proto->Quality < uint32(group->GetLootThreshold());
        }
        loot.items.push_back(item);
        ++loot.unlootedCount;
        TC_LOG_DEBUG("loot", "RolledGear: {} ({}) seed {} for {}", IsRolled(entry) ? Name(entry, item.randomPropertyId, proto->Name1.c_str()) : proto->Name1,
            entry, item.randomPropertyId, looter->GetName());
    }

    void AddItems(Loot& loot, Player* looter, Group* group, uint32 items, uint32 rolls, uint32 level)
    {
        for (uint32 i = 0; i < items; ++i)
        {
            uint8 rarity = WHITE;
            for (uint32 roll = 0; roll < rolls; ++roll)
                rarity = std::max<uint8>(rarity, PickRarity(Config.Gear));
            AddLoot(loot, looter, group, PickEntry(level, rarity));
        }
    }

    // Where a piece of gear has this chance to drop, an ember has a part of it, and so has one of Path of Exile's orbs.
    void MaybeAddOrbs(Loot& loot, Player* looter, Group* group, float chance)
    {
        if (Config.WideSeeds && roll_chance_f(chance * Config.Ember / 100.0f))
            AddLoot(loot, looter, group, EMBER);
        if (Config.WideSeeds && roll_chance_f(chance * Config.DropOrb / 100.0f))
        {
            Dice dice((uint64(rand32()) << 32) | rand32());
            AddLoot(loot, looter, group, FIRST_ORB + PickOrb(dice));
        }
    }

    // "Swift (+1.1% run speed)", "the Boar (+6.5 Strength, +6.5 Spirit)"
    std::string Describe(uint32 entry, Rolled const& rolled, uint32 which)
    {
        ModLine const line = LineOf(entry, rolled, which);
        return std::string(line.name) + " (" + line.text + ")";
    }

    // The modifiers of an item that another one does not have, for the player to read.
    std::string OnlyIn(uint32 entry, Rolled const& item, Rolled const& other)
    {
        std::string text;
        auto add = [&](uint32 which) { text += (text.empty() ? "" : ", ") + Describe(entry, item, which); };
        for (uint32 i = 0; i < item.prefixCount; ++i)
        {
            bool has = false;
            for (uint32 j = 0; j < other.prefixCount; ++j)
                has = has || (item.prefixes[i] == other.prefixes[j] && item.triple[i] == other.triple[j]);
            if (!has)
                add(i);
        }
        for (uint32 i = 0; i < item.suffixCount; ++i)
            if (std::find(other.suffixes, other.suffixes + other.suffixCount, item.suffixes[i]) == other.suffixes + other.suffixCount)
                add(item.prefixCount + i);
        return text;
    }

    std::string Link(Item const* item)
    {
        uint32 const entry = item->GetEntry();
        int32 const seed = item->GetItemRandomPropertyId();
        return Trinity::StringFormat("|c{:08x}|Hitem:{}:{}:0:0:0:0:{}:0:0|h[{}]|h|r", Color(RarityOf(entry)), entry, item->GetEnchantmentId(PERM_ENCHANTMENT_SLOT),
            seed, Name(entry, seed, item->GetTemplate()->Name1.c_str()));
    }

    // Into the bags, or by mail when they are full; a bot goes without.
    void GiveOrb(Player* player, Orb orb)
    {
        uint32 const entry = FIRST_ORB + orb;
        if (!sObjectMgr->GetItemTemplate(entry))
            return;

        ItemPosCountVec dest;
        if (player->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, entry, 1) == EQUIP_ERR_OK)
            player->SendNewItem(player->StoreNewItem(dest, entry, true), 1, true, false);
        else if (!player->GetSession()->IsVirtualSession())
        {
            player->SendItemRetrievalMail(entry, 1);
            ChatHandler(player->GetSession()).SendSysMessage("Your bags are full: an orb is on its way to you by mail.");
        }
    }

    // The one modifier of an item that another one, alike but for it, does not have.
    uint32 Difference(Rolled const& item, Rolled const& other)
    {
        for (uint32 i = 0; i < item.prefixCount; ++i)
        {
            bool has = false;
            for (uint32 j = 0; j < other.prefixCount; ++j)
                has = has || (item.prefixes[i] == other.prefixes[j] && item.triple[i] == other.triple[j]);
            if (!has)
                return i;
        }
        for (uint32 i = 0; i < item.suffixCount; ++i)
            if (std::find(other.suffixes, other.suffixes + other.suffixCount, item.suffixes[i]) == other.suffixes + other.suffixCount)
                return item.prefixCount + i;
        return 0;
    }

    uint32 LuckOf(Player const* player) { return uint32(player->GetRolledGear()[LUCK] + 0.5f); }
}

bool IsEnabled()
{
    return Config.Enabled;
}

void LoadConfig()
{
    Config.Enabled = sConfigMgr->GetBoolDefault("Centurion.RolledGear.Enable", false);
    Config.Monsters = Config.Enabled && sConfigMgr->GetBoolDefault("Centurion.MonsterRarity.Enable", false);
    Config.MonsterMinLevel = uint32(std::max(1, sConfigMgr->GetIntDefault("Centurion.MonsterRarity.MinLevel", 5)));
    Config.DropNormal = sConfigMgr->GetFloatDefault("Centurion.RolledGear.Drop.Normal", 3.0f);
    Config.DropElite = sConfigMgr->GetFloatDefault("Centurion.RolledGear.Drop.Elite", 8.0f);
    Config.DropRare = sConfigMgr->GetFloatDefault("Centurion.RolledGear.Drop.Rare", 35.0f);
    Config.DropBoss = sConfigMgr->GetFloatDefault("Centurion.RolledGear.Drop.Boss", 100.0f);
    Config.DropChest = sConfigMgr->GetFloatDefault("Centurion.RolledGear.Drop.Chest", 25.0f);
    Config.Ember = sConfigMgr->GetFloatDefault("Centurion.RolledGear.Ember", 25.0f);
    Config.DropOrb = sConfigMgr->GetFloatDefault("Centurion.RolledGear.Orb.Drop", 50.0f);
    Config.QuestOrb = sConfigMgr->GetFloatDefault("Centurion.RolledGear.Orb.Quest", 25.0f);
    Config.QuestAscension = sConfigMgr->GetFloatDefault("Centurion.RolledGear.Orb.Ascension", 0.3f);
    Config.HardQuestAscension = sConfigMgr->GetFloatDefault("Centurion.RolledGear.Orb.Ascension.Hard", 10.0f);
    // Nick's table was 30 20 8 2; since 12-31 purple is half and orange a tenth of that, and the others share what they gave up
    Config.Gear = ReadChances("Centurion.RolledGear.Rarity", "32 21.3 4 0.2");
    Config.Normal = ReadChances("Centurion.MonsterRarity.Normal", "6 2 0.5 0.1");
    Config.Elite = ReadChances("Centurion.MonsterRarity.Elite", "10 4 1.2 0.3");
    Config.Boss = ReadChances("Centurion.MonsterRarity.Boss", "25 15 8 3");
}

bool MayHave(Player const* player)
{
    WorldSession const* session = player ? player->GetSession() : nullptr;
    return session && !session->IsTransientPlayerSession() && !Tournament::IsTournamentCharacter(player);
}

uint32 PickGift(Player const* player)
{
    if (!Config.Enabled || !MayHave(player))
        return 0;
    uint32 const dice = urand(0, 99);
    return PickEntry(player->GetLevel(), dice < 60 ? GREEN : dice < 90 ? BLUE : dice < 98 ? PURPLE : ORANGE);
}

int32 NewSeed(uint32 entry)
{
    if (!IsRolled(entry))
        return 0;
    Dice dice((uint64(rand32()) << 32) | rand32());
    return NewSeedFor(entry, dice);
}

bool CanReroll(Player const* player, Item const* item)
{
    if (!Config.Enabled || !Config.WideSeeds || !item || !MayHave(player) || item->GetOwnerGUID() != player->GetGUID() || item->IsInTrade())
        return false;
    return !Refusal(EMBER, item->GetEntry(), item->GetItemRandomPropertyId(), item->GetUInt32Value(ITEM_FIELD_FLAGS));
}

std::string RerollOne(Player* player, Item* item)
{
    if (!CanReroll(player, item))
        return std::string();

    uint32 const entry = item->GetEntry();
    char const* const base = item->GetTemplate()->Name1.c_str();
    int32 const before = item->GetItemRandomPropertyId();
    Rolled const old = Roll(entry, before);
    Dice dice((uint64(rand32()) << 32) | rand32());
    uint32 const which = dice.Below(old.prefixCount + old.suffixCount);
    Rolled const now = Reroll(entry, old, which, dice);
    int32 const after = Pack(entry, now);
    if (!after)
        return std::string();

    item->SetItemRandomProperties(after);
    if (item->IsEquipped())
        player->UpdateRolledGear();

    std::string text = Name(entry, before, base) + ": " + Describe(entry, old, which) + " is now " + Describe(entry, now, Difference(now, old)) + ".";
    if (RarityOf(entry) == ORANGE)
        text += " It goes by a new name: " + Name(entry, after, base) + ".";
    TC_LOG_DEBUG("entities.player.items", "RolledGear: {} rerolls {} ({}), {} -> {}. {}", player->GetName(), item->GetGUID().ToString(), entry, before, after, text);
    return text;
}

char const* WhyNot(Player const* player, Item const* item, Orb orb)
{
    if (!Config.Enabled || !Config.WideSeeds || !MayHave(player))
        return "You cannot use that here.";
    if (!item)
        return "Use it on a Wildforged item.";
    uint32 const entry = item->GetEntry();
    if (char const* why = Refusal(FIRST_ORB + orb, entry, item->GetItemRandomPropertyId(), item->GetUInt32Value(ITEM_FIELD_FLAGS)))
        return why;
    if (item->GetOwnerGUID() != player->GetGUID() || item->IsInTrade())
        return "That item is not yours to change now.";
    if (orb == ASCENSION && !sObjectMgr->GetItemTemplate(entry + 1))
        return "That item is of the highest rarity already.";
    if (ItemPosCountVec dest; orb == MIRROR && player->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, entry, 1) != EQUIP_ERR_OK)
        return "You have no room for a second one.";
    return nullptr;
}

std::string UseOrb(Player* player, Item* item, Orb orb)
{
    if (WhyNot(player, item, orb))
        return std::string();

    uint32 const entry = item->GetEntry();
    int32 const before = item->GetItemRandomPropertyId();
    Rolled const old = Roll(entry, before);
    std::string const name = Name(entry, before, item->GetTemplate()->Name1.c_str());
    std::string text;

    if (orb == MIRROR)
    {
        ItemPosCountVec dest;
        if (player->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, entry, 1) != EQUIP_ERR_OK)
            return std::string();
        Item* copy = player->StoreNewItem(dest, entry, true, before);
        copy->SetFlag(ITEM_FIELD_FLAGS, MIRROR_IMAGE);
        copy->SetState(ITEM_CHANGED, player);
        player->SendNewItem(copy, 1, true, false);
        text = "The mirror has made a second " + Link(copy) + ". Nothing can change the copy.";
    }
    else
    {
        Dice dice((uint64(rand32()) << 32) | rand32());
        uint32 next = entry;
        int32 after = before;
        Change(orb, next, after, dice);
        if (!after || !sObjectMgr->GetItemTemplate(next))
            return std::string();

        if (next != entry)
        {
            // The same item with another entry, as wrapping a gift does it: its enchantment, paint and look of another item stay.
            uint8 const slot = item->GetSlot();
            bool const worn = item->IsEquipped();
            if (worn)
                player->_ApplyItemMods(item, slot, false);
            item->SetEntry(next);
            item->SetItemRandomProperties(after);
            item->SetUInt32Value(ITEM_FIELD_MAXDURABILITY, item->GetTemplate()->MaxDurability);
            item->SetUInt32Value(ITEM_FIELD_DURABILITY, item->GetTemplate()->MaxDurability);
            if (worn)
            {
                player->_ApplyItemMods(item, slot, true);
                player->SetVisibleItemSlot(slot, item);
            }
            text = name + " has become " + Link(item) + ".";
        }
        else if (after != before)
        {
            item->SetItemRandomProperties(after);
            if (item->IsEquipped())
                player->UpdateRolledGear();
            text = name + " is now " + Link(item) + ".";
        }
        else
            text = name + " is as it was.";
        if (orb == VAAL)
        {
            item->SetFlag(ITEM_FIELD_FLAGS, CORRUPTED);
            text += " It is corrupted: nothing can change it any more.";
        }
        item->SetState(ITEM_CHANGED, player);

        // Where some of the modifiers stayed: which did not.
        if (orb == ALL_PREFIXES_ANEW || orb == ALL_SUFFIXES_ANEW || orb == ONE_PREFIX || orb == ONE_SUFFIX || orb == REGAL
            || orb == AUGMENTATION || orb == EXALTED || orb == ANNULMENT || orb == VAAL)
        {
            Rolled const now = Roll(next, after);
            if (std::string const lost = OnlyIn(entry, old, now); !lost.empty())
                text += " Lost: " + lost + ".";
            if (std::string const gained = OnlyIn(next, now, old); !gained.empty())
                text += " Gained: " + gained + ".";
        }
    }
    TC_LOG_DEBUG("entities.player.items", "RolledGear: {} uses orb {} on {} ({} seed {}), now {} seed {}. {}", player->GetName(), uint32(orb), item->GetGUID().ToString(),
        entry, before, item->GetEntry(), item->GetItemRandomPropertyId(), text);
    return text;
}

void GiveQuestOrbs(Player* player, Quest const* quest)
{
    if (!Config.Enabled || !Config.WideSeeds || !MayHave(player) || quest->IsRepeatable() || quest->IsDailyOrWeekly() || quest->IsMonthly() || quest->IsSeasonal())
        return;
    // Worth experience, or the same at the highest level: nothing grey.
    int32 const level = quest->GetQuestLevel() == -1 ? player->GetLevel() : quest->GetQuestLevel();
    if (!quest->GetXPReward(player) || level <= int32(Trinity::XP::GetGrayLevel(player->GetLevel())))
        return;

    if (roll_chance_f(Config.QuestOrb))
    {
        static constexpr std::array<float, 5> shares = { 30.0f, 20.0f, 20.0f, 15.0f, 15.0f };     // of 100
        static constexpr std::array<Orb, 5> orbs = { REFORGING, ALL_PREFIXES_ANEW, ALL_SUFFIXES_ANEW, ONE_PREFIX, ONE_SUFFIX };
        float dice = frand(0.0f, 100.0f);
        std::size_t which = 0;
        while (which + 1 < orbs.size() && dice >= shares[which])
            dice -= shares[which++];
        GiveOrb(player, orbs[which]);
    }

    // QuestInfo.dbc: group, raid, dungeon, heroic, raid (10), raid (25)
    uint32 const type = quest->GetType();
    bool const hard = type == 1 || type == 62 || type == 81 || type == 85 || type == 88 || type == 89;
    if (roll_chance_f(hard ? Config.HardQuestAscension : Config.QuestAscension))
        GiveOrb(player, ASCENSION);
}

void WidenSeeds()
{
    auto isWide = []
    {
        QueryResult type = CharacterDatabase.Query("SELECT DATA_TYPE FROM information_schema.COLUMNS WHERE TABLE_SCHEMA = DATABASE() "
            "AND TABLE_NAME = 'item_instance' AND COLUMN_NAME = 'randomPropertyId'");
        return type && (*type)[0].GetString() == "int";
    };
    if (!Config.Enabled)
        return;
    if (!isWide())
        CharacterDatabase.DirectExecute("ALTER TABLE item_instance MODIFY randomPropertyId INT NOT NULL DEFAULT 0");
    Config.WideSeeds = isWide();
    if (!Config.WideSeeds)
        TC_LOG_ERROR("server.loading", "RolledGear: item_instance.randomPropertyId is no INT, so no embers drop and none can be used.");
}

void Change(Player* player, Totals const& now)
{
    Totals const before = player->GetRolledGear();
    player->SetRolledGear(now);

    auto changed = [&](std::initializer_list<uint8> stats)
    {
        return std::any_of(stats.begin(), stats.end(), [&](uint8 stat) { return std::abs(now[stat] - before[stat]) > 0.01f; });
    };

    for (uint8 stat = STAT_STRENGTH; stat < MAX_STATS; ++stat)
        if (changed({ uint8(STR + stat) }))
        {
            player->HandleStatFlatModifier(UnitMods(UNIT_MOD_STAT_START + stat), BASE_VALUE, now[STR + stat] - before[STR + stat], true);
            player->UpdateStatBuffMod(Stats(stat));
        }

    auto haste = [&](uint8 own, auto apply)
    {
        if (!changed({ own, ALL_HASTE }))
            return;
        if (float const old = before[own] + before[ALL_HASTE]; old > 0.01f)
            apply(old, false);
        if (float const next = now[own] + now[ALL_HASTE]; next > 0.01f)
            apply(next, true);
    };
    haste(MELEE_HASTE, [player](float value, bool apply)
    {
        player->ApplyAttackTimePercentMod(BASE_ATTACK, value, apply);
        player->ApplyAttackTimePercentMod(OFF_ATTACK, value, apply);
    });
    haste(RANGED_HASTE, [player](float value, bool apply) { player->ApplyAttackTimePercentMod(RANGED_ATTACK, value, apply); });
    haste(CAST_HASTE, [player](float value, bool apply) { player->ApplyCastTimePercentMod(value, apply); });

    if (changed({ FIRE, HOLY, FROST, SHADOW, NATURE, SPELL_POWER, HEALING }))
        player->UpdateSpellDamageAndHealingBonus();
    if (changed({ MELEE_CRIT, RANGED_CRIT, ALL_CRIT }))
        player->UpdateAllCritPercentages();
    if (changed({ SPELL_CRIT, ALL_CRIT }))
        player->UpdateAllSpellCritChances();
    if (changed({ DODGE }))
        player->UpdateDodgePercentage();
    if (changed({ PARRY }))
        player->UpdateParryPercentage();
    if (changed({ BLOCK }))
        player->UpdateBlockPercentage();
    if (changed({ RUN_SPEED, MOUNT_SPEED }))
        player->UpdateSpeed(MOVE_RUN);
}

uint32 MonsterField(Unit const* unit)
{
    if (!unit || unit->GetTypeId() != TYPEID_UNIT || unit->GetUInt32Value(UNIT_FIELD_PETNUMBER))
        return 0;
    uint32 const field = unit->GetUInt32Value(UNIT_FIELD_PET_NAME_TIMESTAMP);
    return IsMonster(field) ? field : 0;
}

float HealthFactor(Creature const* creature)
{
    if (IsMinion(creature))
        return MinionHealth(creature);
    uint32 const field = MonsterField(creature);
    if (!field)
        return 1.0f;
    Tier const& tier = Tiers[MonsterRarity(field)];
    return (IsBoss(creature) ? tier.BossHealth : tier.Health) * (HasMonsterMod(field, GIANT) ? 1.5f : 1.0f);
}

void RollMonster(Creature* creature, bool again)
{
    if (!Config.Monsters && !MonsterField(creature))
        return;
    if (!again && MonsterField(creature))                   // a creature that turns into another one keeps what it is
        return;

    Map const* map = creature->FindMap();
    uint8 const rarity = Config.Monsters && map && !map->IsBattlegroundOrArena() && creature->GetLevel() >= Config.MonsterMinLevel && CanBeRare(creature)
        ? PickRarity(ChancesOf(creature)) : uint8(WHITE);
    SetField(creature, rarity ? MakeField(creature, rarity) : 0, again);
}

void MakeMonster(Creature* creature, uint8 rarity, std::vector<uint8> const& mods)
{
    if (creature->IsPet() || rarity >= RARITY_COUNT)
        return;
    uint32 field = rarity ? MakeField(creature, rarity) : 0;
    if (field && !mods.empty())
    {
        field = MONSTER_MARK | rarity;
        for (uint32 i = 0; i < mods.size() && i < MONSTER_MODS; ++i)
            field = WithMonsterMod(field, i, mods[i]);
    }
    SetField(creature, field, true);
}

float DamageFactor(Unit const* attacker, Unit const* victim, SpellInfo const* spell, WeaponAttackType attack)
{
    float factor = 1.0f;
    if (Player const* player = attacker ? attacker->ToPlayer() : nullptr)
    {
        Totals const& gear = player->GetRolledGear();
        bool const ranged = spell ? spell->DmgClass == SPELL_DAMAGE_CLASS_RANGED : attack == RANGED_ATTACK;
        bool const melee = !ranged && (!spell || spell->DmgClass == SPELL_DAMAGE_CLASS_MELEE);
        factor *= 1.0f + (gear[ALL_DAMAGE] + gear[melee ? MELEE_DAMAGE : ranged ? RANGED_DAMAGE : SPELL_DAMAGE]) / 100.0f;
    }
    else if (uint32 const field = MonsterField(attacker))
    {
        Tier const& tier = Tiers[MonsterRarity(field)];
        factor *= (IsBoss(attacker->ToCreature()) ? tier.BossDamage : tier.Damage) * (HasMonsterMod(field, SAVAGE) ? 1.3f : 1.0f);
    }

    if (Creature const* creature = attacker ? attacker->ToCreature() : nullptr)
        factor *= StateDamage(creature);

    bool const physical = !spell || (spell->GetSchoolMask() & SPELL_SCHOOL_MASK_NORMAL);
    if (Player const* player = victim ? victim->ToPlayer() : nullptr)
    {
        // Added up as Nick wrote it, without a cap; what is left can only not be less than nothing.
        Totals const& gear = player->GetRolledGear();
        factor *= std::max(0.0f, 1.0f - (gear[ALL_TAKEN] + gear[physical ? PHYSICAL_TAKEN : SPELL_TAKEN]) / 100.0f);
    }
    else if (uint32 const field = MonsterField(victim))
    {
        if (HasMonsterMod(field, physical ? STONEHIDE : WARDED))
            factor *= 0.7f;
    }
    return factor;
}

void OnDamage(Unit* attacker, Unit* victim, uint32 damage, DamageEffectType type, SpellInfo const* spell)
{
    if (!damage || attacker == victim || !attacker || !attacker->IsAlive())
        return;
    if (uint32 const field = MonsterField(attacker); field && HasMonsterMod(field, VAMPIRIC))
        attacker->ModifyHealth(int32(std::min(damage, victim->GetHealth()) / 4));
    OnHit(attacker, victim, type, spell);
}

float DebuffFactor(Unit const* caster, Unit const* target, SpellInfo const* /*spell*/, uint32 mechanicMask)
{
    float factor = 1.0f;
    if (Player const* player = caster ? caster->ToPlayer() : nullptr)
        factor *= 1.0f + player->GetRolledGear()[DEBUFF_DONE] / 100.0f;
    if (Player const* player = target ? target->ToPlayer() : nullptr)
    {
        Totals const& gear = player->GetRolledGear();
        factor *= std::max(0.0f, 1.0f - gear[DEBUFF_TAKEN] / 100.0f);
        if (gear[DISARM] > 0.0f && (mechanicMask & (1 << MECHANIC_DISARM)))
            factor *= 0.5f;
    }
    else if (uint32 const field = MonsterField(target); field && mechanicMask && HasMonsterMod(field, UNSHAKABLE))
        if (!(mechanicMask & (1 << MECHANIC_BLEED)) && !(mechanicMask & (1 << MECHANIC_INFECTED)))
            factor *= 0.5f;
    return factor;
}

void AddCreatureLoot(Creature* creature, Player* looter)
{
    if (!Config.Enabled || !creature->GetLootMode() || creature->IsSummon() || creature->GetMap()->IsBattlegroundOrArena())
        return;

    uint8 const rarity = MonsterRarity(MonsterField(creature));
    Player* who = WhoGetsIt(looter, creature);
    // Worth experience, or the same at the highest level: nothing grey.
    if (!who || !creature->CanGiveExperience() || creature->GetLevel() <= Trinity::XP::GetGrayLevel(who->GetLevel()))
        return;

    // More work, more coin.
    if (rarity)
        creature->loot.gold = uint32(float(creature->loot.gold) * HealthFactor(creature));

    bool const boss = IsBoss(creature);
    Tier const& tier = Tiers[rarity];
    float const chance = std::max(tier.Chance, boss ? Config.DropBoss : IsRare(creature) ? Config.DropRare : creature->isElite() ? Config.DropElite : Config.DropNormal);
    uint32 items = roll_chance_f(chance) ? tier.Items : 0;
    if (HasMonsterMod(MonsterField(creature), HOARDING))
        ++items;

    uint32 const level = creature->GetLevel() + rarity * 2 + (boss ? (creature->GetMap()->IsRaid() ? 14 : 6) : creature->isElite() ? 2 : 0);
    Group* group = Hirelings::SharedGroup(looter);
    AddItems(creature->loot, who, group, items, 1 + rarity + LuckOf(who), level);
    MaybeAddOrbs(creature->loot, who, group, chance);
}

void AddChestLoot(GameObject* chest, Player* looter)
{
    if (!Config.Enabled || chest->GetGoType() != GAMEOBJECT_TYPE_CHEST || Legacy::IsGatheringNode(chest) || chest->GetMap()->IsBattlegroundOrArena())
        return;
    // A quest object, or a chest that only holds something for a quest, is no treasure.
    if (chest->GetGOInfo()->chest.questId || chest->loot.empty() || !MayHave(looter))
        return;

    Group* group = chest->GetGOInfo()->chest.groupLootRules ? Hirelings::SharedGroup(looter) : nullptr;
    MaybeAddOrbs(chest->loot, looter, group, Config.DropChest);
    if (!roll_chance_f(Config.DropChest))
        return;

    uint8 const rarity = PickRarity(Config.Elite);
    AddItems(chest->loot, looter, group, Tiers[rarity].Items, 1 + rarity + LuckOf(looter), looter->GetLevel() + rarity * 2);
}
}
