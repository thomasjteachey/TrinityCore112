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

// Balin's Tomb's WC3 economy: gold, the hero's six inventory slots, shops,
// drops and ground items (wow/import/balin/scripts/blt_items.py reads them from
// the map, gen_blt_items.py writes BattlegroundBLTItemData.h).
//
//  - Gold: the start gold by party size, the killer's bounty, every kill's point
//    value shared by the party (trigger zE, its remainder carried over), the
//    bosses' gold and the gold items. Selling pays half.
//  - Ground items are lockless flag stands (gameobject 925000+): a click picks
//    one up. Power-ups (gold, tomes, runes) are used on the spot.
//  - Shops are flag stands too (925100+): a click opens the addon's shop card.
//    They upgrade at checkpoints 2-4 and when Ugluk's army comes (WC3 aKN).
//  - The inventory belongs to the player, not the hero: it stays through a new
//    hero, a death and a relog. The addon (CENTURION_Balin) draws it.

#include "BattlegroundBLTHero.h"
#include "BattlegroundBLT.h"
#include "BattlegroundBLTData.h"
#include "BattlegroundBLTItemData.h"
#include "Chat.h"
#include "Creature.h"
#include "CreatureAI.h"
#include "GameObject.h"
#include "GameTime.h"
#include "Log.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "Random.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "StringConvert.h"
#include "StringFormat.h"
#include "TemporarySummon.h"

#include <algorithm>
#include <cmath>
#include <iterator>

static_assert(std::size(kBltUnitDrops) == std::size(kBltUnits), "kBltUnitDrops must follow kBltUnits (gen_blt_items.py)");

namespace
{
    float constexpr TREASURE_X = -53.95f, TREASURE_Y = 226.01f;     // WC3 (-6992.5, -3693.8)
    float constexpr Y = kBltWc3ToYards;
    float constexpr SHOP_RANGE = 12.0f;                     // yards
    float constexpr BOSS_GOLD_RANGE = 1000.0f * Y;          // outdoors only the heroes near share
    float constexpr MAX_MOVE_SPEED = 522.0f;                // WC3 units a second
    uint32 constexpr ITEM_TICK = IN_MILLISECONDS;
    uint32 constexpr EXTRA_LIFE_INVULNERABLE = 10;          // seconds: the I01K WC3 gives after a revive
    uint32 constexpr SPELL_ITEM_HEAL = 439;                 // Healing Potion: log names only
    uint32 constexpr SPELL_ITEM_IMMOLATION = 20153;         // Immolation
    uint32 constexpr SPELL_ITEM_DISPEL = 527;               // Dispel Magic: log names only
    uint32 constexpr SPELL_REVEAL_MARK = 1130;              // Hunter's Mark: its arrow marks the Palantír's foes (no stat use here)
    uint32 constexpr REVEAL_TICK = 2 * IN_MILLISECONDS;     // newcomers to a revealed area are marked this often
    size_t constexpr MAX_SUMMONS = 2;                       // Ring of Awakening: "up to 2 formidable constructs"
    float constexpr SUMMON_LEASH = 30.0f;                   // yards: a construct this far from its bearer comes back

    char const* const kHobbits[] = { "HC05", "HC06", "HC07", "HC08" };

    int16 ItemIndex(std::string_view code)
    {
        for (uint32 i = 0; i < kBltItemCount; ++i)
            if (code == kBltItems[i].code)
                return int16(i);
        return -1;
    }

    int8 ShopTypeIndex(std::string_view code)
    {
        for (uint8 i = 0; i < kBltShopTypeCount; ++i)
            if (code == kBltShopTypes[i].code)
                return int8(i);
        return -1;
    }

    bool IsHobbit(char const* code)
    {
        for (char const* hobbit : kHobbits)
            if (std::string_view(code) == hobbit)
                return true;
        return false;
    }

    int16 RollDrop(BltDropRoll const& roll)
    {
        // RandomDistChoose: a pick weighted over the sum of the chances; -1 entries
        // are the "nothing" share.
        uint32 sum = 0;
        for (uint32 i = 0; i < roll.count; ++i)
            sum += kBltDropEntries[roll.first + i].percent;
        if (!sum)
            return -1;
        uint32 pick = urand(1, sum);
        for (uint32 i = 0; i < roll.count; ++i)
        {
            BltDropEntry const& entry = kBltDropEntries[roll.first + i];
            if (pick <= entry.percent)
                return entry.item;
            pick -= entry.percent;
        }
        return -1;
    }
}

// ------------------------------------------------------------------- the purse

BltHeroLayer::Purse* BltHeroLayer::PurseOf(ObjectGuid guid)
{
    auto const itr = _purses.find(guid);
    return itr != _purses.end() ? &itr->second : nullptr;
}

void BltHeroLayer::SendError(Player* player, std::string const& text) const
{
    SendLine(player, "ERR:" + text);
}

void BltHeroLayer::SendInventory(Player* player)
{
    if (!player)
        return;
    Purse& purse = _purses[player->GetGUID()];
    uint32 const now = GameTime::GetGameTimeMS();
    std::string line = Trinity::StringFormat("INV:{}", purse.gold);
    for (ItemSlot const& slot : purse.slots)
    {
        if (slot.item < 0)
        {
            line += ":-";
            continue;
        }
        uint32 const cd = slot.readyAt > now ? (slot.readyAt - now + 999) / 1000 : 0;
        line += Trinity::StringFormat(":{},{},{}", kBltItems[slot.item].code, uint32(slot.charges), cd);
    }
    SendLine(player, line);
}

void BltHeroLayer::AddGold(Player* player, int32 amount)
{
    if (!player || !amount)
        return;
    Purse& purse = _purses[player->GetGUID()];
    purse.gold = uint32(std::max<int64>(0, int64(purse.gold) + amount));
    if (amount > 0)
        purse.earned += uint32(amount);
    SendInventory(player);
}

void BltHeroLayer::RecalcItems(Player* player)
{
    Hero* hero = player ? Find(player->GetGUID()) : nullptr;
    Purse* purse = player ? PurseOf(player->GetGUID()) : nullptr;
    if (!hero)
        return;
    ItemBonus bonus;
    if (purse)
        for (ItemSlot const& slot : purse->slots)
        {
            if (slot.item < 0)
                continue;
            BltItem const& item = kBltItems[slot.item];
            for (uint8 e = 0; e < item.effectCount; ++e)
            {
                BltItemEffect const& eff = item.effects[e];
                switch (eff.kind)
                {
                    case BLT_IE_STATS:
                        bonus.agi += eff.a;
                        bonus.intel += eff.b;
                        bonus.str += eff.c;
                        break;
                    case BLT_IE_DAMAGE:       bonus.damage += eff.a; break;
                    case BLT_IE_ARMOR:        bonus.armor += eff.a; break;
                    case BLT_IE_LIFE:         bonus.life += eff.a; break;
                    case BLT_IE_REGEN:        bonus.regen += eff.a; break;
                    case BLT_IE_ATTACK_SPEED: bonus.attackSpeed += eff.a; break;
                    case BLT_IE_EVASION:      bonus.evasion = std::max(bonus.evasion, eff.a); break;
                    case BLT_IE_LIFE_STEAL:   bonus.lifeSteal = std::max(bonus.lifeSteal, eff.a); break;
                    case BLT_IE_MOVE_SPEED:   bonus.moveSpeed = std::max(bonus.moveSpeed, eff.a); break;
                    case BLT_IE_CRIT:
                        if (eff.a * eff.b > bonus.critChance * bonus.critMult)
                        {
                            bonus.critChance = eff.a;
                            bonus.critMult = eff.b;
                        }
                        break;
                    case BLT_IE_ORB:
                        if (eff.a * eff.b > bonus.orbDamage * bonus.orbChance)
                        {
                            bonus.orbDamage = eff.a;
                            bonus.orbChance = eff.b;
                        }
                        break;
                    case BLT_IE_IMMOLATION:
                        if (eff.a > bonus.immolation)
                        {
                            bonus.immolation = eff.a;
                            bonus.immolationArea = eff.area;
                        }
                        break;
                    case BLT_IE_REGEN_AURA:
                        if (eff.a > bonus.regenAura)
                        {
                            bonus.regenAura = eff.a;
                            bonus.regenAuraArea = eff.area;
                        }
                        break;
                    case BLT_IE_VAMPIRIC_AURA:
                        if (eff.a > bonus.vampiricAura)
                        {
                            bonus.vampiricAura = eff.a;
                            bonus.vampiricArea = eff.area;
                        }
                        break;
                    case BLT_IE_COMMAND_AURA:
                        if (eff.a > bonus.commandAura)
                        {
                            bonus.commandAura = eff.a;
                            bonus.commandArea = eff.area;
                        }
                        break;
                    // A second Orb of Ulmo does not stack (its tooltip).
                    case BLT_IE_SPELL_REDUCTION: bonus.spellReduction = std::max(bonus.spellReduction, eff.a); break;
                    case BLT_IE_SPELL_IMMUNITY:  bonus.spellImmune = true; break;
                    case BLT_IE_SPELL_SHIELD:
                        // The quickest shield carried sets the pace.
                        if (bonus.spellShieldCooldown <= 0.0f || eff.cooldown < bonus.spellShieldCooldown)
                            bonus.spellShieldCooldown = std::max(0.1f, eff.cooldown);
                        break;
                    default:
                        break;
                }
            }
        }
    hero->items = bonus;
}

float BltHeroLayer::HeroAttackSpeed(Hero const& hero) const
{
    // WC3 adds every increased attack speed together and caps it at +400%.
    float const ias = kBltAgiAttackSpeedBonus * hero.Agi() + hero.items.attackSpeed;
    return 1.0f + std::clamp(ias, -0.8f, 4.0f);
}

float BltHeroLayer::HeroSpeed(Hero const& hero) const
{
    float speed = hero.Info().speed + hero.items.moveSpeed;
    if (hero.hasteUntil > GameTime::GetGameTimeMS())
        speed *= 1.0f + hero.haste;
    return std::min(speed, MAX_MOVE_SPEED);
}

bool BltHeroLayer::CanCarry(Player* player, Purse const& purse, int16 item, std::string& why) const
{
    BltItem const& it = kBltItems[item];
    Hero const* hero = Find(player->GetGUID());
    if ((it.flags & BLT_ITEM_HOBBIT) && (!hero || !IsHobbit(hero->Info().code)))
    {
        why = "This sword is too small for you to use.";
        return false;
    }
    if (it.flags & BLT_ITEM_SHIELD)
        for (ItemSlot const& slot : purse.slots)
            if (slot.item >= 0 && (kBltItems[slot.item].flags & BLT_ITEM_SHIELD))
            {
                why = "Cannot carry more than one shield.";
                return false;
            }
    for (ItemSlot const& slot : purse.slots)
        if (slot.item < 0)
            return true;
    why = "Inventory is full.";
    return false;
}

bool BltHeroLayer::GiveItem(Player* player, int16 item, uint8 charges, int8 slot)
{
    Purse& purse = _purses[player->GetGUID()];
    int8 target = -1;
    if (slot >= 0 && slot < 6 && purse.slots[slot].item < 0)
        target = slot;
    for (int8 i = 0; i < 6 && target < 0; ++i)
        if (purse.slots[i].item < 0)
            target = i;
    if (target < 0)
        return false;
    purse.slots[target] = ItemSlot();
    purse.slots[target].item = item;
    purse.slots[target].charges = charges;
    RecalcItems(player);
    if (Hero* hero = Find(player->GetGUID()))
    {
        ApplyStats(player, *hero);
        SendState(player);
    }
    SendInventory(player);
    return true;
}

// ------------------------------------------------------------------- using items

bool BltHeroLayer::UseEffects(Player* player, Hero& hero, int16 item, bool& statsChanged)
{
    BltItem const& it = kBltItems[item];
    bool used = false;
    for (uint8 e = 0; e < it.effectCount; ++e)
    {
        BltItemEffect const& eff = it.effects[e];
        float const area = std::max(eff.area * Y, 10.0f);
        switch (eff.kind)
        {
            case BLT_IE_TOME:
                hero.tomeAgi += eff.a;
                hero.tomeInt += eff.b;
                hero.tomeStr += eff.c;
                statsChanged = true;
                used = true;
                break;
            case BLT_IE_GOLD:
                AddGold(player, int32(eff.a));
                used = true;
                break;
            case BLT_IE_HEAL:
                Heal(player, player, eff.a + eff.b / 100.0f * player->GetMaxHealth(), SPELL_ITEM_HEAL);
                used = true;
                break;
            case BLT_IE_MANA:
                player->ModifyPower(POWER_MANA, int32(eff.a + eff.b / 100.0f * player->GetMaxPower(POWER_MANA)));
                used = true;
                break;
            case BLT_IE_INVULNERABLE:
                Timed(player, player, BLT_SPELL_INVULNERABLE, std::max(1.0f, eff.duration));
                used = true;
                break;
            case BLT_IE_RUNE_HEAL:
                for (Unit* ally : AlliesNear(player, player->GetPosition(), area))
                    Heal(player, ally, eff.a / 100.0f * ally->GetMaxHealth(), SPELL_ITEM_HEAL);
                used = true;
                break;
            case BLT_IE_RUNE_MANA:
                for (Unit* ally : AlliesNear(player, player->GetPosition(), area))
                    if (ally->GetMaxPower(POWER_MANA))
                        ally->ModifyPower(POWER_MANA, int32(eff.a / 100.0f * ally->GetMaxPower(POWER_MANA)));
                used = true;
                break;
            case BLT_IE_RUNE_SPEED:
                for (Unit* ally : AlliesNear(player, player->GetPosition(), area))
                    if (Hero* other = Find(ally->GetGUID()))
                    {
                        other->haste = eff.a;
                        other->hasteUntil = GameTime::GetGameTimeMS() + uint32(std::max(1.0f, eff.duration) * IN_MILLISECONDS);
                        ApplyStats(ally, *other);
                    }
                used = true;
                break;
            case BLT_IE_RETRAIN:
                // Relearn Abilities: every point back; the bar empties and the
                // learn card opens.
                hero.learned.fill(0);
                Dress(player, hero, false);
                SendLine(player, "LEARN");
                used = true;
                break;
            case BLT_IE_REVEAL:
            {
                // Palantír (WC3 Item Area Detection): the area is revealed, hidden
                // foes included. Here every foe in it is marked and shown for the
                // duration (UpdateItems keeps marking the ones that come in).
                hero.revealUntil = GameTime::GetGameTimeMS() + uint32(std::max(1.0f, eff.duration) * IN_MILLISECONDS);
                hero.revealYards = eff.area * Y;
                uint32 const seen = RevealAround(player, hero.revealYards, eff.duration);
                ChatHandler(player->GetSession()).PSendSysMessage("The Palantír reveals %u foes near you.", seen);
                used = true;
                break;
            }
            case BLT_IE_SUMMON:
            {
                // Ring of Awakening (A02A): Wrath of Noldor constructs that fight for
                // the bearer; no more than two at a time (its tooltip).
                Map* map = player->GetMap();
                uint32 const count = uint32(std::max(1.0f, eff.a));
                for (uint32 n = 0; n < count; ++n)
                {
                    while (hero.summons.size() >= MAX_SUMMONS)
                    {
                        if (Creature* old = map->GetCreature(hero.summons.front()))
                            old->DespawnOrUnsummon();
                        hero.summons.erase(hero.summons.begin());
                    }
                    Position at = player->GetPosition();
                    player->MovePositionToFirstCollision(at, 3.0f, frand(-0.8f, 0.8f));
                    TempSummon* golem = map->SummonCreature(uint32(eff.b), at, nullptr,
                        uint32(std::max(1.0f, eff.duration) * IN_MILLISECONDS), player);
                    if (!golem)
                        continue;
                    golem->SetFaction(player->GetFaction());
                    golem->SetOwnerGUID(player->GetGUID());
                    golem->SetReactState(REACT_AGGRESSIVE);
                    ApplyCreatureStats(golem);
                    golem->SetFullHealth();
                    _bg->GetFoes()->OnSpawn(golem);
                    golem->GetMotionMaster()->MoveFollow(player, 2.5f, ChaseAngle(float(M_PI)));
                    hero.summons.push_back(golem->GetGUID());
                }
                used = true;
                break;
            }
            case BLT_IE_DISPEL:
            {
                // Orb of Ulmo: "dispel all nearby magic such as animated dead,
                // bloodlust, frenzy, mirror images, or spirits": the foes' buffs go,
                // the allies' debuffs go, and spirits take WC3 Dispel Magic's damage.
                auto magic = [](AuraApplication const* app, bool positive)
                {
                    Aura const* aura = app->GetBase();
                    return app->IsPositive() == positive && !aura->IsPassive() &&
                        aura->GetSpellInfo()->Dispel == DISPEL_MAGIC;
                };
                for (Unit* enemy : EnemiesNear(player, player->GetPosition(), area))
                {
                    enemy->RemoveAppliedAuras([&](AuraApplication const* app) { return magic(app, true); },
                        AURA_REMOVE_BY_ENEMY_SPELL);
                    if (Creature* creature = enemy->ToCreature())
                    {
                        std::string const& name = creature->GetName();
                        if (name.find("Spirit") != std::string::npos || name.find("Ghost") != std::string::npos)
                            DealAbilityDamage(player, enemy, eff.a, SPELL_ITEM_DISPEL);
                    }
                }
                for (Unit* ally : AlliesNear(player, player->GetPosition(), area))
                    ally->RemoveAppliedAuras([&](AuraApplication const* app) { return magic(app, false); },
                        AURA_REMOVE_BY_ENEMY_SPELL);
                used = true;
                break;
            }
            default:
                break;
        }
    }
    return used;
}

void BltHeroLayer::UseItem(Player* player, uint8 index)
{
    Purse* purse = PurseOf(player->GetGUID());
    Hero* hero = Find(player->GetGUID());
    if (!purse || index >= 6 || purse->slots[index].item < 0)
        return;
    if (!hero || !player->IsAlive())
    {
        SendError(player, "Choose a hero first.");
        return;
    }
    ItemSlot& slot = purse->slots[index];
    BltItem const& it = kBltItems[slot.item];
    if (!(it.flags & BLT_ITEM_USABLE))
    {
        SendError(player, "That item is not usable.");
        return;
    }
    if (it.uses && !slot.charges)
    {
        SendError(player, "That item has no charges left.");
        return;
    }
    uint32 const now = GameTime::GetGameTimeMS();
    if (slot.readyAt > now)
    {
        SendError(player, "That item is not ready yet.");
        return;
    }
    int16 const item = slot.item;
    bool statsChanged = false;
    if (!UseEffects(player, *hero, item, statsChanged))
    {
        SendError(player, "That item's ability is not in Balin's Tomb yet.");
        return;
    }
    // UseEffects can reach Dress (Relearn), which rebuilds nothing of the purse:
    // the slot reference is still good.
    float cooldown = 0.0f;
    for (uint8 e = 0; e < it.effectCount; ++e)
        cooldown = std::max(cooldown, it.effects[e].cooldown);
    slot.readyAt = now + uint32(cooldown * IN_MILLISECONDS);
    if (it.uses)
    {
        --slot.charges;
        if (!slot.charges && (it.flags & BLT_ITEM_PERISHABLE))
        {
            slot = ItemSlot();
            RecalcItems(player);
            statsChanged = true;
        }
    }
    if (statsChanged)
    {
        ApplyStats(player, *hero);
        SendState(player);
    }
    SendInventory(player);
}

// ------------------------------------------------------------------- shops

BltHeroLayer::Shop const* BltHeroLayer::ShopInRange(Player* player) const
{
    auto const purse = _purses.find(player->GetGUID());
    if (purse == _purses.end() || purse->second.shop.IsEmpty())
        return nullptr;
    auto const shop = _shops.find(purse->second.shop);
    Map* map = FindMap();
    GameObject* go = map ? map->GetGameObject(purse->second.shop) : nullptr;
    if (shop == _shops.end() || !go || !player->IsWithinDist(go, SHOP_RANGE))
        return nullptr;
    return &shop->second;
}

void BltHeroLayer::BuyItem(Player* player, std::string_view code)
{
    Shop const* shop = ShopInRange(player);
    if (!shop)
    {
        SendError(player, "No shop in range.");
        return;
    }
    int16 const item = ItemIndex(code);
    BltShopType const& type = kBltShopTypes[shop->type];
    bool sold = false;
    for (uint8 i = 0; i < type.itemCount; ++i)
        if (int16(type.items[i]) == item)
            sold = true;
    if (item < 0 || !sold)
        return;
    BltItem const& it = kBltItems[item];
    Purse& purse = _purses[player->GetGUID()];
    if (purse.gold < it.cost)
    {
        SendError(player, "Not enough gold.");
        return;
    }
    Hero* hero = Find(player->GetGUID());
    if (!hero || !player->IsAlive())
    {
        SendError(player, "Choose a hero first.");
        return;
    }
    if (it.flags & BLT_ITEM_POWERUP)
    {
        purse.gold -= it.cost;
        bool statsChanged = false;
        UseEffects(player, *hero, item, statsChanged);
        if (statsChanged)
        {
            ApplyStats(player, *hero);
            SendState(player);
        }
        SendInventory(player);
        return;
    }
    std::string why;
    if (!CanCarry(player, purse, item, why))
    {
        SendError(player, why);
        return;
    }
    purse.gold -= it.cost;
    GiveItem(player, item, it.uses);
}

void BltHeroLayer::SellItem(Player* player, uint8 index)
{
    Purse* purse = PurseOf(player->GetGUID());
    if (!purse || index >= 6 || purse->slots[index].item < 0)
        return;
    if (!ShopInRange(player))
    {
        SendError(player, "No shop in range.");
        return;
    }
    ItemSlot& slot = purse->slots[index];
    BltItem const& it = kBltItems[slot.item];
    if (!(it.flags & BLT_ITEM_PAWNABLE))
    {
        SendError(player, "That item cannot be sold.");
        return;
    }
    // Half the price, less what is used up of a charged item.
    float price = it.cost * 0.5f;
    if (it.uses)
        price *= float(std::min(slot.charges, it.uses)) / float(it.uses);
    slot = ItemSlot();
    purse->gold += uint32(price);
    RecalcItems(player);
    if (Hero* hero = Find(player->GetGUID()))
    {
        ApplyStats(player, *hero);
        SendState(player);
    }
    SendInventory(player);
}

void BltHeroLayer::DropItem(Player* player, uint8 index)
{
    Purse* purse = PurseOf(player->GetGUID());
    if (!purse || index >= 6 || purse->slots[index].item < 0)
        return;
    ItemSlot& slot = purse->slots[index];
    if (std::string_view(kBltItems[slot.item].code) == "I01N")
    {
        SendError(player, "The mithril vest cannot be dropped.");
        return;
    }
    float const angle = player->GetOrientation();
    SpawnGroundItem(slot.item, slot.charges, player->GetPositionX() + std::cos(angle) * 1.5f,
        player->GetPositionY() + std::sin(angle) * 1.5f, player->GetPositionZ());
    slot = ItemSlot();
    RecalcItems(player);
    if (Hero* hero = Find(player->GetGUID()))
    {
        ApplyStats(player, *hero);
        SendState(player);
    }
    SendInventory(player);
}

void BltHeroLayer::SwapItems(Player* player, uint8 from, uint8 to)
{
    Purse* purse = PurseOf(player->GetGUID());
    if (!purse || from >= 6 || to >= 6 || from == to)
        return;
    std::swap(purse->slots[from], purse->slots[to]);
    SendInventory(player);
}

void BltHeroLayer::HandleItemRequest(Player* player, std::string_view request)
{
    auto slotOf = [](std::string_view text) -> uint8
    {
        Optional<uint8> v = Trinity::StringTo<uint8>(text);
        return v ? *v : uint8(0xFF);
    };
    if (request.substr(0, 4) == "USE:")
        UseItem(player, slotOf(request.substr(4)));
    else if (request.substr(0, 5) == "SELL:")
        SellItem(player, slotOf(request.substr(5)));
    else if (request.substr(0, 5) == "DROP:")
        DropItem(player, slotOf(request.substr(5)));
    else if (request.substr(0, 4) == "BUY:")
        BuyItem(player, request.substr(4));
    else if (request.substr(0, 5) == "SWAP:")
    {
        std::string_view const rest = request.substr(5);
        size_t const colon = rest.find(':');
        if (colon != std::string_view::npos)
            SwapItems(player, slotOf(rest.substr(0, colon)), slotOf(rest.substr(colon + 1)));
    }
    else if (request == "INV")
        SendInventory(player);
}

// ------------------------------------------------------------------- the world

GameObject* BltHeroLayer::SpawnGroundItem(int16 item, uint8 charges, float x, float y, float z)
{
    Map* map = FindMap();
    if (!map || item < 0 || uint32(item) >= kBltItemCount)
        return nullptr;
    float const ground = map->GetHeight(x, y, z + 4.0f, true, 40.0f);
    if (ground > INVALID_HEIGHT)
        z = ground;
    float const o = frand(0.0f, 2.0f * float(M_PI));
    GameObject* go = new GameObject;
    if (!go->Create(map->GenerateLowGuid<HighGuid::GameObject>(), kBltItems[item].goEntry, map, PHASEMASK_NORMAL,
        Position(x, y, z, o), QuaternionData::fromEulerAnglesZYX(o, 0.0f, 0.0f), 255, GO_STATE_READY))
    {
        TC_LOG_ERROR("bg.battleground", "BattlegroundBLT: cannot create item {} (gameobject {}).", kBltItems[item].code, kBltItems[item].goEntry);
        delete go;
        return nullptr;
    }
    if (!map->AddToMap(go))
    {
        delete go;
        return nullptr;
    }
    _groundItems[go->GetGUID()] = GroundItem{ item, charges };
    return go;
}

void BltHeroLayer::SpawnShop(uint8 spot, uint8 type, ObjectGuid replace)
{
    Map* map = FindMap();
    if (!map || spot >= std::size(kBltShopSpots) || type >= kBltShopTypeCount)
        return;
    if (!replace.IsEmpty())
    {
        if (GameObject* old = map->GetGameObject(replace))
        {
            old->SetRespawnTime(0);
            old->Delete();
        }
        _shops.erase(replace);
    }
    BltShopSpot const& at = kBltShopSpots[spot];
    float z = map->GetHeight(at.x, at.y, at.z + 4.0f, true, 40.0f);
    if (z <= INVALID_HEIGHT)
        z = at.z;
    GameObject* go = new GameObject;
    if (!go->Create(map->GenerateLowGuid<HighGuid::GameObject>(), kBltShopTypes[type].goEntry, map, PHASEMASK_NORMAL,
        Position(at.x, at.y, z, at.o), QuaternionData::fromEulerAnglesZYX(at.o, 0.0f, 0.0f), 255, GO_STATE_READY))
    {
        TC_LOG_ERROR("bg.battleground", "BattlegroundBLT: cannot create shop {} (gameobject {}).", kBltShopTypes[type].code, kBltShopTypes[type].goEntry);
        delete go;
        return;
    }
    if (!map->AddToMap(go))
    {
        delete go;
        return;
    }
    _shops[go->GetGUID()] = Shop{ type, spot };
    // Whoever had the old one open keeps shopping at the new one.
    if (!replace.IsEmpty())
        for (auto& [guid, purse] : _purses)
            if (purse.shop == replace)
            {
                purse.shop = go->GetGUID();
                if (Player* player = FindPlayer(guid))
                    SendLine(player, Trinity::StringFormat("SHOP:{}", kBltShopTypes[type].code));
            }
}

void BltHeroLayer::SetShopType(char const* var, uint8 from, uint8 to)
{
    std::vector<std::pair<ObjectGuid, uint8>> change;
    for (auto const& [guid, shop] : _shops)
        if (shop.type == from && (!var || std::string_view(kBltShopSpots[shop.spot].var) == var))
            change.emplace_back(guid, shop.spot);
    for (auto const& [guid, spot] : change)
        SpawnShop(spot, to, guid);
}

void BltHeroLayer::SpawnItemsAndShops()
{
    for (uint8 spot = 0; spot < std::size(kBltShopSpots); ++spot)
        SpawnShop(spot, kBltShopSpots[spot].type, ObjectGuid::Empty);
    for (BltPlacedItem const& placed : kBltPlacedItems)
        SpawnGroundItem(placed.item, kBltItems[placed.item].uses, placed.x, placed.y, placed.z);
    // The King's treasure lies apart from the others: whoever takes it wakes the hall's ghosts.
    int16 const emerald = ItemIndex("I005");
    if (GameObject* treasure = SpawnGroundItem(emerald, emerald >= 0 ? kBltItems[emerald].uses : 0, TREASURE_X, TREASURE_Y, 8.4f))
        _treasure = treasure->GetGUID();
    SpawnWells();
    TC_LOG_DEBUG("bg.battleground", "BattlegroundBLT: {} shops, {} items on the ground.", _shops.size(), _groundItems.size());
}

bool BltHeroLayer::HandleObjectClick(Player* player, GameObject* go)
{
    if (!player || !go)
        return false;

    auto const shop = _shops.find(go->GetGUID());
    if (shop != _shops.end())
    {
        _purses[player->GetGUID()].shop = go->GetGUID();
        SendLine(player, Trinity::StringFormat("SHOP:{}", kBltShopTypes[shop->second.type].code));
        SendInventory(player);
        return true;
    }

    // A Well of Restoration heals whoever stands near; Jb is a waygate from checkpoint 3 on.
    auto const well = std::find(_wells.begin(), _wells.end(), go->GetGUID());
    if (well != _wells.end())
    {
        BltWell const& info = kBltWells[well - _wells.begin()];
        if (_waygateOpen && std::string_view(info.var) == "Jb" && player->IsAlive())
        {
            BltRect const& r = kBltRects[BLT_RECT_eD];
            player->NearTeleportTo((r.minX + r.maxX) * 0.5f, (r.minY + r.maxY) * 0.5f, r.z + 1.0f, player->GetOrientation());
        }
        else if (_farWaygates >= 0 && (std::string_view(info.var) == "jq" || std::string_view(info.var) == "JC") && player->IsAlive())
        {
            BltRect const& r = kBltRects[_farWaygates];
            player->NearTeleportTo((r.minX + r.maxX) * 0.5f, (r.minY + r.maxY) * 0.5f, r.z + 1.0f, player->GetOrientation());
        }
        else
            ChatHandler(player->GetSession()).SendSysMessage("The Well of Restoration heals and refreshes everyone who stands near it.");
        return true;
    }

    auto const ground = _groundItems.find(go->GetGUID());
    if (ground == _groundItems.end())
        return false;
    Hero* hero = Find(player->GetGUID());
    if (!hero || !player->IsAlive())
    {
        SendError(player, "Choose a hero first.");
        return true;
    }
    GroundItem const lying = ground->second;
    BltItem const& it = kBltItems[lying.item];
    Purse& purse = _purses[player->GetGUID()];
    if (it.flags & BLT_ITEM_POWERUP)
    {
        bool statsChanged = false;
        UseEffects(player, *hero, lying.item, statsChanged);
        if (statsChanged)
        {
            ApplyStats(player, *hero);
            SendState(player);
        }
        SendInventory(player);
        ChatHandler(player->GetSession()).PSendSysMessage("%s", it.name);
    }
    else
    {
        std::string why;
        if (!CanCarry(player, purse, lying.item, why))
        {
            SendError(player, why);
            return true;
        }
        GiveItem(player, lying.item, lying.charges);
    }
    _groundItems.erase(go->GetGUID());
    if (go->GetGUID() == _treasure)
    {
        _treasure.Clear();
        _bg->GetFoes()->OnTreasureTaken();
    }
    go->SetRespawnTime(0);
    go->Delete();
    return true;
}

// ------------------------------------------------------------------- the run

void BltHeroLayer::RegisterUnitDrop(ObjectGuid creature, uint32 unitIndex)
{
    if (unitIndex < std::size(kBltUnitDrops) && kBltUnitDrops[unitIndex] >= 0)
        _unitDrops[creature] = kBltUnitDrops[unitIndex];
}

void BltHeroLayer::MarkSiegeUnit(ObjectGuid creature)
{
    _siegeUnits.insert(creature);
}

void BltHeroLayer::OnItemKill(Unit* killer, Creature* victim)
{
    uint32 const party = uint32(std::max<size_t>(1, _picks.size()));
    float const x = victim->GetPositionX(), y = victim->GetPositionY(), z = victim->GetPositionZ();
    auto scatter = [](float v) { return v + frand(-1.5f, 1.5f); };

    // The killer's bounty (the unit's own gold: base + dice).
    Player* owner = killer ? killer->GetCharmerOrOwnerPlayerOrPlayerItself() : nullptr;
    if (owner && Find(owner->GetGUID()))
        ++_purses[owner->GetGUID()].kills;
    int32 points = 0;
    for (BltBounty const& bounty : kBltBounties)
        if (bounty.entry == victim->GetEntry())
        {
            points = bounty.points;
            if (owner && Find(owner->GetGUID()))
            {
                int32 gold = bounty.base;
                for (uint32 d = 0; d < bounty.dice; ++d)
                    gold += int32(urand(1, std::max<uint32>(1, bounty.sides)));
                if (gold > 0)
                    AddGold(owner, gold);
            }
            break;
        }

    // Trigger zE: the point value is shared by the whole party, the remainder carried.
    if (points > 0)
    {
        uint32 const pot = uint32(points) + _goldCarry;
        for (auto const& [guid, state] : _picks)
            if (Player* player = FindPlayer(guid))
                AddGold(player, int32(pot / party));
        _goldCarry = pot % party;
    }

    // The runes the kill trigger drops (non-heroes only).
    if (!IsWc3HeroUnit(victim))
    {
        auto roll = [&](float percent, char const* code)
        {
            if (frand(0.0f, 100.0f) <= percent)
                SpawnGroundItem(ItemIndex(code), 1, scatter(x), scatter(y), z);
        };
        if (_siegeUnits.count(victim->GetGUID()))
        {
            roll(1.25f, "I01P");
            roll(0.1f * party, "I01T");
            roll(0.62f, "I01R");
        }
        else
        {
            roll(0.5f * party, "I01T");
            roll(1.25f, "I01R");
            roll(1.25f, "I01S");
            BltRect const& bd = kBltRects[BLT_RECT_Bd];
            bool const inBd = x >= bd.minX && x <= bd.maxX && y >= bd.minY && y <= bd.maxY;
            roll(2.5f, inBd ? "I01Q" : "I01P");
        }
    }
    _siegeUnits.erase(victim->GetGUID());

    // The unit's own drop table.
    auto const drop = _unitDrops.find(victim->GetGUID());
    if (drop != _unitDrops.end())
    {
        BltDropTable const& table = kBltDropTables[drop->second];
        for (uint32 r = 0; r < table.count; ++r)
        {
            int16 const item = RollDrop(kBltDropRolls[table.first + r]);
            if (item >= 0)
                SpawnGroundItem(item, kBltItems[item].uses, scatter(x), scatter(y), z);
        }
        _unitDrops.erase(drop);
    }
}

void BltHeroLayer::DropTable(int16 table, float x, float y, float z)
{
    if (table < 0 || size_t(table) >= std::size(kBltDropTables))
        return;
    BltDropTable const& drops = kBltDropTables[table];
    for (uint32 r = 0; r < drops.count; ++r)
    {
        int16 const item = RollDrop(kBltDropRolls[drops.first + r]);
        if (item >= 0)
            SpawnGroundItem(item, kBltItems[item].uses, x + frand(-1.0f, 1.0f), y + frand(-1.0f, 1.0f), z);
    }
}

void BltHeroLayer::DropAt(char const* code, Position const& where)
{
    int16 const item = ItemIndex(code);
    if (item >= 0)
        SpawnGroundItem(item, kBltItems[item].uses, where.GetPositionX() + frand(-2.0f, 2.0f), where.GetPositionY() + frand(-2.0f, 2.0f), where.GetPositionZ());
}

void BltHeroLayer::BossGold(uint32 amount, Position const& where, bool outdoors)
{
    // Every player gets amount / party; outdoors twice that, and only the heroes near.
    uint32 const party = uint32(std::max<size_t>(1, _picks.size()));
    uint32 const share = amount * (outdoors ? 2 : 1) / party;
    for (auto const& [guid, state] : _picks)
        if (Player* player = FindPlayer(guid))
        {
            if (outdoors && !player->IsWithinDist2d(&where, BOSS_GOLD_RANGE))
                continue;
            AddGold(player, int32(share));
            ChatHandler(player->GetSession()).PSendSysMessage("|cffffcc00+%u gold|r", share);
        }
}

void BltHeroLayer::OnCheckpoint(uint32 wc3Checkpoint)
{
    _wc3Checkpoint = std::max(_wc3Checkpoint, wc3Checkpoint);
    auto type = [](char const* code) { return uint8(std::max<int8>(0, ShopTypeIndex(code))); };
    switch (wc3Checkpoint)
    {
        case 2: // YC: the start chamber's first pile becomes a Pile of Armor
            SetShopType("jO", type("nC45"), type("n01Q"));
            break;
        case 3: // YF: and the well Jb becomes a waygate to the checkpoint (YW)
            _waygateOpen = true;
            SetShopType(nullptr, type("nC45"), type("n01R"));
            SetShopType(nullptr, type("n01Q"), type("nC46"));
            break;
        case 4: // YI
            SetShopType(nullptr, type("nC45"), type("nC15"));
            SetShopType(nullptr, type("n01R"), type("nC15"));
            SetShopType(nullptr, type("n01Q"), type("nC43"));
            SetShopType(nullptr, type("nC46"), type("nC43"));
            break;
        case 5: // the wells jq and JC become waygates to the far side of the bridge (YX), later to the camp (YY)
            _farWaygates = BLT_RECT_Cg;
            break;
        case 6:
            _farWaygates = BLT_RECT_ef;
            break;
        default:
            break;
    }
}

void BltHeroLayer::OnArmyReleased()
{
    // aKN: the Pile of Weapons by the road sells the best of the armoury.
    SetShopType("Jj", uint8(ShopTypeIndex("n01P")), uint8(ShopTypeIndex("n01N")));
}

void BltHeroLayer::OnOutdoors()
{
    _outdoors = true;
}

void BltHeroLayer::SettleStartGold()
{
    // WC3 pays the start gold by the party's size; who picked early got it by
    // the party so far, so it is put right once everyone is in.
    uint32 const party = uint32(std::clamp<size_t>(_picks.size(), 1, std::size(kBltStartGold)));
    uint32 const amount = kBltStartGold[party - 1];
    for (auto& [guid, purse] : _purses)
    {
        if (!purse.started || purse.startGold == amount)
            continue;
        purse.gold = uint32(std::max<int64>(0, int64(purse.gold) + int64(amount) - int64(purse.startGold)));
        purse.startGold = amount;
        if (Player* player = FindPlayer(guid))
            SendInventory(player);
    }
}

void BltHeroLayer::GiveStartingItems(Player* player, Hero const& hero)
{
    // The hero-creation trigger (war3map.j around aX's creation): the per-hero
    // items, an Extra Life, and food or rings by the checkpoints reached.
    Purse& purse = _purses[player->GetGUID()];
    if (!purse.started)
    {
        purse.started = true;
        uint32 const party = uint32(std::clamp<size_t>(_picks.size(), 1, std::size(kBltStartGold)));
        purse.startGold = kBltStartGold[party - 1];
        purse.gold += purse.startGold;
    }
    uint32 const party = uint32(std::max<size_t>(1, _picks.size()));

    auto has = [&purse](char const* code) -> ItemSlot*
    {
        int16 const item = ItemIndex(code);
        for (ItemSlot& slot : purse.slots)
            if (slot.item == item && item >= 0)
                return &slot;
        return nullptr;
    };
    auto remove = [&](char const* code)
    {
        if (ItemSlot* slot = has(code))
            *slot = ItemSlot();
    };
    auto give = [&](char const* code, int8 at = -1, int32 charges = -1)
    {
        int16 const item = ItemIndex(code);
        if (item < 0)
            return;
        uint8 const count = uint8(charges >= 0 ? charges : kBltItems[item].uses);
        int8 target = -1;
        if (at >= 0 && purse.slots[at].item < 0)
            target = at;
        for (int8 i = 0; i < 6 && target < 0; ++i)
            if (purse.slots[i].item < 0)
                target = i;
        if (target < 0)
        {
            // Full: WC3 drops it at the hero's feet.
            SpawnGroundItem(item, count, player->GetPositionX(), player->GetPositionY(), player->GetPositionZ());
            return;
        }
        purse.slots[target] = ItemSlot();
        purse.slots[target].item = item;
        purse.slots[target].charges = count;
    };

    std::string_view const name = hero.Info().properName;
    if (name == "Frodo")
    {
        if (!has("IC25"))
            give("IC25", 5);
        if (!has("I01N"))
            give("I01N", 3);
        if (ItemSlot* vest = has("I01N"))
            vest->charges = party == 1 ? 1 : 4;
    }
    if ((name == "Meriadoc" || name == "Peregrin" || name == "Samwise") && !has("IC28"))
        give("IC28", 5);

    remove("I00K");
    remove("I00K");
    remove("I00J");
    if (!has("I00I") || _outdoors)
        give("I00I", 2);
    if (_wc3Checkpoint <= 1)
    {
        give("I00K");
        give("I00J");
    }
    else if (_wc3Checkpoint == 2)
    {
        give("I00Q");
        give("I00R");
    }
    else if (!_outdoors)
    {
        give("I001");
        give("I01F");
    }
    else
        give("I01E");
}

bool BltHeroLayer::ItemReincarnation(Unit* victim, Hero& hero, uint32& damage)
{
    Player* player = victim->ToPlayer();
    Purse* purse = player ? PurseOf(player->GetGUID()) : nullptr;
    if (!purse || !hero.isPlayer)
        return false;
    // Extra Lives first, then the vest, then the Orb of Mandos.
    ItemSlot* use = nullptr;
    for (char const* code : { "I00I", "I020", "I01N", "I00Y" })
    {
        int16 const item = ItemIndex(code);
        for (ItemSlot& slot : purse->slots)
            if (slot.item == item && slot.charges)
            {
                use = &slot;
                break;
            }
        if (use)
            break;
    }
    if (!use)
        return false;

    BltItem const& it = kBltItems[use->item];
    float delay = 5.0f;
    for (uint8 e = 0; e < it.effectCount; ++e)
        if (it.effects[e].kind == BLT_IE_REINCARNATION)
            delay = std::max(1.0f, it.effects[e].a);
    bool const vest = std::string_view(it.code) == "I01N";
    --use->charges;
    if (!use->charges && (it.flags & BLT_ITEM_PERISHABLE))
        *use = ItemSlot();

    // The hero falls but stands up whole after the WC3 delay, untouchable
    // meanwhile and for the Invulnerability WC3 hands out after.
    damage = victim->GetHealth() > 1 ? uint32(victim->GetHealth() - 1) : 0;
    Timed(victim, victim, BLT_SPELL_INVULNERABLE, delay + EXTRA_LIFE_INVULNERABLE);
    _pendingHeals.push_back({ victim->GetGUID(), -1.0f, SPELL_ITEM_HEAL, GameTime::GetGameTimeMS() + uint32(delay * IN_MILLISECONDS) });

    std::string const text = vest
        ? Trinity::StringFormat("{} has taken a lethal blow, but his mithril vest saves him from death!", hero.Info().properName)
        : Trinity::StringFormat("{} has used an {}!", hero.Info().properName, it.name);
    for (auto const& [guid, state] : _picks)
        if (Player* member = FindPlayer(guid))
            ChatHandler(member->GetSession()).PSendSysMessage("|cff00cdf9%s|r", text.c_str());

    RecalcItems(player);
    SendInventory(player);
    return true;
}

void BltHeroLayer::UpdateItems(uint32 diff)
{
    uint32 const now = GameTime::GetGameTimeMS();
    for (size_t i = 0; i < _pendingHeals.size();)
    {
        PendingHeal const heal = _pendingHeals[i];
        if (heal.at > now)
        {
            ++i;
            continue;
        }
        _pendingHeals.erase(_pendingHeals.begin() + i);
        if (Unit* unit = FindUnit(heal.guid))
            if (unit->IsAlive())
            {
                if (heal.amount < 0.0f)
                {
                    unit->SetFullHealth();
                    if (unit->GetMaxPower(POWER_MANA))
                        unit->SetPower(POWER_MANA, unit->GetMaxPower(POWER_MANA));
                }
                else
                    Heal(unit, unit, heal.amount, heal.spell);
            }
    }

    // The Palantír keeps marking the foes that come into its area.
    _revealTimer += diff;
    if (_revealTimer >= REVEAL_TICK)
    {
        _revealTimer = 0;
        for (auto& [guid, hero] : _heroes)
            if (hero.isPlayer && hero.revealUntil > now)
                if (Player* player = FindPlayer(guid))
                    if (player->IsAlive())
                        RevealAround(player, hero.revealYards, float(hero.revealUntil - now) / IN_MILLISECONDS);
    }

    _itemTimer += diff;
    if (_itemTimer < ITEM_TICK)
        return;
    _itemTimer = 0;
    UpdateWells();
    for (auto& [guid, hero] : _heroes)
    {
        if (hero.isPlayer && !hero.summons.empty())
            UpdateSummons(hero, FindPlayer(guid));
        if (!hero.isPlayer || (hero.items.immolation <= 0.0f && hero.items.regenAura <= 0.0f))
            continue;
        Unit* unit = FindUnit(guid);
        if (!unit || !unit->IsAlive())
            continue;
        // Orb of Fëanor's immolation burns everything near, every second.
        if (hero.items.immolation > 0.0f)
            for (Unit* enemy : EnemiesNear(unit, unit->GetPosition(), std::max(hero.items.immolationArea * Y, 3.0f)))
                DealAbilityDamage(unit, enemy, hero.items.immolation, SPELL_ITEM_IMMOLATION);
        // Kementári's Blessing: a share of everyone's health a second.
        if (hero.items.regenAura > 0.0f)
            for (Unit* ally : AlliesNear(unit, unit->GetPosition(), std::max(hero.items.regenAuraArea * Y, 3.0f)))
                if (ally->GetHealth() < ally->GetMaxHealth())
                    Heal(unit, ally, hero.items.regenAura * ally->GetMaxHealth(), SPELL_ITEM_HEAL);
    }
}

// ------------------------------------------------------------------- item auras and actives

uint32 BltHeroLayer::RevealAround(Player* player, float yards, float seconds)
{
    // WC3 reveals the area and the hidden units in it: the fog lifts, stealth comes
    // off, and the foes are marked (Hunter's Mark's arrow) to be found behind walls.
    // The light moves with the player: this comes again every REVEAL_TICK.
    _bg->GetFog()->RevealCircle(player->GetPosition(), yards, std::min(uint32(seconds * IN_MILLISECONDS), REVEAL_TICK + 500));
    uint32 seen = 0;
    bool const mark = sSpellMgr->GetSpellInfo(SPELL_REVEAL_MARK) != nullptr;
    for (Unit* enemy : EnemiesNear(player, player->GetPosition(), std::max(yards, 10.0f)))
    {
        enemy->RemoveAurasByType(SPELL_AURA_MOD_STEALTH);
        enemy->RemoveAurasByType(SPELL_AURA_MOD_INVISIBILITY);
        if (mark && !enemy->HasAura(SPELL_REVEAL_MARK, player->GetGUID()))
            Timed(player, enemy, SPELL_REVEAL_MARK, std::max(1.0f, seconds));
        ++seen;
    }
    return seen;
}

float BltHeroLayer::ItemAura(Unit const* unit, float ItemBonus::*value, float ItemBonus::*area) const
{
    // The best one a living allied player hero carries within its area (the
    // carrier included), like WC3's item auras.
    float best = 0.0f;
    for (auto const& [guid, hero] : _heroes)
    {
        float const amount = hero.items.*value;
        if (!hero.isPlayer || amount <= best)
            continue;
        Unit const* carrier = FindUnit(guid);
        if (carrier && carrier->IsAlive() && !carrier->IsHostileTo(unit) &&
            carrier->IsWithinDist(unit, std::max(hero.items.*area * Y, 3.0f)))
            best = amount;
    }
    return best;
}

bool BltHeroLayer::ItemSpellDefense(Unit* victim, float& damage)
{
    // Hostile spell damage against a hero: immunity (Ring of Awakening), then a
    // spell shield blocking one spell per cooldown (Ring of Fortitude, Spear of
    // Eregion, Narya, Kementári's Blessing), then the Orb of Ulmo's reduction.
    // True: nothing gets through.
    Hero* hero = Find(victim->GetGUID());
    if (!hero || !hero->isPlayer)
        return false;
    if (hero->items.spellImmune)
    {
        damage = 0.0f;
        return true;
    }
    uint32 const now = GameTime::GetGameTimeMS();
    if (hero->items.spellShieldCooldown > 0.0f && hero->spellShieldReady <= now)
    {
        hero->spellShieldReady = now + uint32(hero->items.spellShieldCooldown * IN_MILLISECONDS);
        damage = 0.0f;
        return true;
    }
    if (hero->items.spellReduction > 0.0f)
        damage *= std::max(0.0f, 1.0f - hero->items.spellReduction);
    return damage <= 0.0f;
}

bool BltHeroLayer::IsItemSummon(Unit const* unit) const
{
    if (!unit || unit->GetTypeId() != TYPEID_UNIT)
        return false;
    for (auto const& [guid, hero] : _heroes)
        if (std::find(hero.summons.begin(), hero.summons.end(), unit->GetGUID()) != hero.summons.end())
            return true;
    return false;
}

void BltHeroLayer::UpdateSummons(Hero& hero, Player* owner)
{
    // The constructs fight what their bearer fights, else the nearest foe, and
    // come back to the bearer when there is nothing (WC3 summons' guard AI). They
    // outlive a dead bearer, as in WC3, but not one who left.
    Map* map = FindMap();
    for (auto itr = hero.summons.begin(); itr != hero.summons.end();)
    {
        Creature* golem = map ? map->GetCreature(*itr) : nullptr;
        if (!golem || !golem->IsAlive() || !owner || !owner->IsInWorld() || owner->GetMap() != golem->GetMap())
        {
            if (golem && golem->IsAlive())
                golem->DespawnOrUnsummon();
            itr = hero.summons.erase(itr);
            continue;
        }
        ++itr;
        if (!golem->IsWithinDist(owner, SUMMON_LEASH))
        {
            golem->CombatStop(true);
            golem->NearTeleportTo(owner->GetPosition());
            golem->GetMotionMaster()->MoveFollow(owner, 2.5f, ChaseAngle(float(M_PI)));
            continue;
        }
        if (golem->GetVictim() && golem->GetVictim()->IsAlive())
            continue;
        Unit* target = owner->GetVictim();
        if (!target || !target->IsAlive() || !golem->IsValidAttackTarget(target))
        {
            target = nullptr;
            float nearest = 0.0f;
            for (Unit* enemy : EnemiesNear(golem, golem->GetPosition(), 15.0f))
            {
                float const dist = golem->GetExactDist2d(enemy);
                if (!target || dist < nearest)
                {
                    target = enemy;
                    nearest = dist;
                }
            }
        }
        if (target && golem->AI())
            golem->AI()->AttackStart(target);
        else if (golem->GetMotionMaster()->GetCurrentMovementGeneratorType() != FOLLOW_MOTION_TYPE)
            golem->GetMotionMaster()->MoveFollow(owner, 2.5f, ChaseAngle(float(M_PI)));
    }
}

// ------------------------------------------------------------------- Wells of Restoration

void BltHeroLayer::SpawnWells()
{
    Map* map = FindMap();
    if (!map)
        return;
    _wells.assign(std::size(kBltWells), ObjectGuid::Empty);
    for (size_t i = 0; i < std::size(kBltWells); ++i)
    {
        BltWell const& well = kBltWells[i];
        float z = well.z;
        float const ground = map->GetHeight(well.x, well.y, z + 4.0f, true, 40.0f);
        if (ground > INVALID_HEIGHT)
            z = ground;
        GameObject* go = new GameObject;
        if (!go->Create(map->GenerateLowGuid<HighGuid::GameObject>(), BLT_GO_WELL, map, PHASEMASK_NORMAL,
            Position(well.x, well.y, z, 0.0f), QuaternionData::fromEulerAnglesZYX(0.0f, 0.0f, 0.0f), 255, GO_STATE_READY))
        {
            TC_LOG_ERROR("bg.battleground", "BattlegroundBLT: cannot create a well (gameobject {}).", BLT_GO_WELL);
            delete go;
            continue;
        }
        if (!map->AddToMap(go))
        {
            delete go;
            continue;
        }
        _wells[i] = go->GetGUID();
    }
}

void BltHeroLayer::UpdateWells()
{
    // Every second each well gives the heroes in its aura a share of their health
    // and mana (WC3 nwgt/nfoh's regeneration aura).
    Map* map = FindMap();
    if (!map)
        return;
    for (size_t i = 0; i < _wells.size(); ++i)
    {
        GameObject const* go = _wells[i].IsEmpty() ? nullptr : map->GetGameObject(_wells[i]);
        if (!go)
            continue;
        BltWell const& well = kBltWells[i];
        for (auto const& [guid, hero] : _heroes)
        {
            Unit* unit = FindUnit(guid);
            if (!unit || !unit->IsAlive() || !unit->IsWithinDist(go, well.area * Y))
                continue;
            if (unit->GetHealth() < unit->GetMaxHealth())
                Heal(unit, unit, well.health * unit->GetMaxHealth(), SPELL_ITEM_HEAL);
            if (uint32 const maxMana = unit->GetMaxPower(POWER_MANA))
                unit->ModifyPower(POWER_MANA, int32(std::ceil(well.mana * maxMana)));
        }
    }
}

// ------------------------------------------------------------------- the run's death rules and board

bool BltHeroLayer::IsRingbearer(ObjectGuid guid)
{
    Hero const* hero = Find(guid);
    return hero && hero->isPlayer && std::string_view(hero->Info().code) == "HC05";
}

void BltHeroLayer::Eliminate(Player* player)
{
    // WC3: "You have used your extra tries"; the player's gold and the hero's XP
    // are split among the others, and the player may stay and watch.
    if (!player)
        return;
    ObjectGuid const guid = player->GetGUID();
    _picks[guid].dialogSent = true;         // no "Your hero has fallen!" dialog: there is no coming back

    std::vector<Player*> others;
    for (auto const& [otherGuid, state] : _picks)
        if (otherGuid != guid)
            if (Player* other = FindPlayer(otherGuid))
                others.push_back(other);

    Purse& purse = _purses[guid];
    uint32 const gold = purse.gold;
    purse.gold = 0;
    SendInventory(player);
    Hero* hero = Find(guid);
    uint32 const xp = hero ? hero->xp : 0;
    if (others.empty())
        return;
    for (Player* other : others)
    {
        AddGold(other, int32(gold / others.size()));
        if (Hero* otherHero = Find(other->GetGUID()))
            AddXp(other, *otherHero, xp / uint32(others.size()));
    }
}

void BltHeroLayer::OnRunRevive(Player* player, float invulnerable)
{
    // After the siege (WC3 BU) a revived hero is invulnerable for a while, then
    // carries an Invulnerability potion (I01T) for later.
    if (!player || !player->IsAlive())
        return;
    Timed(player, player, BLT_SPELL_INVULNERABLE, invulnerable);
    ChatHandler(player->GetSession()).PSendSysMessage("You will be invulnerable for %u seconds.", uint32(invulnerable));
    int16 const potion = ItemIndex("I01T");
    if (potion >= 0 && !GiveItem(player, potion, kBltItems[potion].uses))
        SpawnGroundItem(potion, kBltItems[potion].uses, player->GetPositionX(), player->GetPositionY(), player->GetPositionZ());
}

std::string BltHeroLayer::BoardRow(ObjectGuid guid)
{
    Purse const* purse = PurseOf(guid);
    Hero const* hero = Find(guid);
    return Trinity::StringFormat("{},{},{},{}", hero ? hero->Info().code : "-", hero ? uint32(hero->level) : 0u,
        purse ? purse->kills : 0u, purse ? purse->earned : 0u);
}

void BltHeroLayer::SendToAll(std::string const& line)
{
    for (auto const& [guid, state] : _picks)
        if (Player* player = FindPlayer(guid))
            SendLine(player, line);
}
