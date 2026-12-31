/*
 * Centurion: the monster modifiers that do something of their own (Nick's list), see RolledGear.h.
 *
 * What happens in the middle of a hit or a death only leaves a note in the creature's MonsterState; the deed itself is
 * done from Creature::Update, where it can teleport, summon or despawn without pulling the rug from under the hit.
 */

#include "RolledGear.h"
#include "CharacterCache.h"
#include "Chat.h"
#include "CombatAI.h"
#include "Creature.h"
#include "DatabaseEnv.h"
#include "GameTime.h"
#include "Item.h"
#include "Log.h"
#include "Mail.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Opcodes.h"
#include "Player.h"
#include "Random.h"
#include "Spell.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "SpellPackets.h"
#include "TemporarySummon.h"
#include "TournamentMode.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include <algorithm>
#include <list>
#include <mutex>

namespace RolledGear
{
namespace
{
    // A stolen weapon whose monster is no more without having been killed, on its way home by mail.
    struct LostWeapon
    {
        Item* Weapon;
        ObjectGuid Owner;
    };

    std::mutex LostLock;                                    // monsters go in the threads of their maps
    std::vector<LostWeapon> LostWeapons;

    void Lose(Item* weapon, ObjectGuid owner)
    {
        std::lock_guard<std::mutex> lock(LostLock);
        LostWeapons.push_back({ weapon, owner });
    }
}

struct MonsterState
{
    MonsterState() = default;
    MonsterState(MonsterState const&) = delete;
    MonsterState& operator=(MonsterState const&) = delete;
    // Despawned, or its dungeon closed: whatever becomes of the monster, the weapon is never lost with it.
    ~MonsterState() { if (Stolen) Lose(Stolen, Lender); }

    // Notes left by hits and deaths, done at the next update.
    ObjectGuid Slam, Purify, CopyFrom;
    uint32 CopySpell = 0;
    uint32 Meals = 0;
    uint32 Fuse = 0;                                        // until a dead one explodes

    // Waits.
    uint32 SlamWait = 0, PurifyWait = 0, CopyWait = 0, BorrowWait = 3000, JumpWait = 4000;

    // What it did in this fight.
    bool Called = false, Split = false, Fled = false;

    uint32 Levels = 0;                                      // of the Feast
    uint32 Hearth = 0;                                      // of Cowardice: until it is home
    ReactStates React = REACT_AGGRESSIVE;
    ObjectGuid Lender;                                      // of Borrowing: whose weapon it holds
    uint32 OwnWeapon = 0;
    Item* Stolen = nullptr;                                 // the weapon itself; none if the lender is only disarmed (bots)
    uint32 Picture = 0;                                     // what it looks like in the monster's hand
    bool WasActive = false;

    // A small one or a friend, made by another monster.
    bool Minion = false;
    float Health = 1.0f, Damage = 1.0f;
    uint32 Idle = 0;
};

namespace
{
    constexpr uint32 SpellDispel = 527, SpellDisarm = 676, SpellBubble = 642, SpellHearth = 8690, SpellExplode = 47496;
    constexpr uint32 KitExplosion = 1424, KitDispelled = 226, KitGrow = 270, KitBlink = 267, KitArrive = 3394, KitHome = 365;

    constexpr uint32 SlamEvery = 8000, PurifyEvery = 4000, CopyEvery = 8000, BorrowEvery = 25000, BorrowAgain = 5000;
    constexpr uint32 FuseTime = 2000, HearthTime = 10000, BubbleTime = 8000, MinionIdle = 10000;
    constexpr uint32 MostLevels = 5;
    constexpr float ExplosionRange = 8.0f, ExplosionPart = 0.30f, SmallScale = 0.6f, WeaponDamage = 1.25f;

    // From the innkeeper of Goldshire, who finds everything.
    constexpr uint32 WeaponMailSender = 295;
    char const* const WeaponMailSubject = "Your stolen weapon";
    char const* const WeaponMailText = "The thief is gone, but it left this behind. I believe it is yours.";

    bool Tick(uint32& wait, uint32 diff)
    {
        wait = wait > diff ? wait - diff : 0;
        return !wait;
    }

    template<size_t N>
    char const* OneOf(char const* const (&lines)[N]) { return lines[urand(0, uint32(N) - 1)]; }

    // A living player a hit can still do something to.
    Player* Victim(Creature* creature, ObjectGuid guid, float range)
    {
        Player* player = guid ? ObjectAccessor::GetPlayer(*creature, guid) : nullptr;
        return player && player->IsAlive() && !player->IsGameMaster() && creature->IsWithinDistInMap(player, range) ? player : nullptr;
    }

    // One of the player's own attacks that anybody could use: hits one enemy, needs no script, no combo points, no channel.
    bool CanCopy(Player const* player, SpellInfo const* spell)
    {
        if (!spell || spell->IsPassive() || spell->IsChanneled() || spell->NeedsComboPoints() || spell->IsNextMeleeSwingSpell() || !player->HasSpell(spell->Id))
            return false;
        SpellScriptsBounds const scripts = sObjectMgr->GetSpellScriptsBounds(spell->Id);
        if (scripts.first != scripts.second)
            return false;

        bool hurts = false;
        for (SpellEffectInfo const& effect : spell->GetEffects())
        {
            switch (effect.Effect)
            {
                case 0:
                    continue;
                case SPELL_EFFECT_SCHOOL_DAMAGE:
                case SPELL_EFFECT_WEAPON_DAMAGE:
                case SPELL_EFFECT_WEAPON_DAMAGE_NOSCHOOL:
                case SPELL_EFFECT_WEAPON_PERCENT_DAMAGE:
                case SPELL_EFFECT_NORMALIZED_WEAPON_DMG:
                    hurts = true;
                    break;
                case SPELL_EFFECT_APPLY_AURA:
                    break;
                default:
                    return false;
            }
            if (effect.TargetA.GetTarget() != TARGET_UNIT_TARGET_ENEMY || effect.TargetB.GetTarget())
                return false;
        }
        return hurts;
    }

    void Strip(Creature* creature, Player* player)
    {
        DispelChargesList buffs;
        player->GetDispellableAuraList(creature, SpellInfo::GetDispelMask(DISPEL_MAGIC), buffs);
        if (buffs.empty())
            return;
        Aura const* aura = buffs[urand(0, uint32(buffs.size()) - 1)].GetAura();
        uint32 const id = aura->GetId();
        ObjectGuid const from = aura->GetCasterGUID();

        WorldPacket log(SMSG_SPELLDISPELLOG, 8 + 8 + 4 + 1 + 4 + 5);
        log << player->GetPackGUID();
        log << creature->GetPackGUID();
        log << uint32(SpellDispel);
        log << uint8(0);
        log << uint32(1);
        log << uint32(id);
        log << uint8(0);
        creature->SendMessageToSet(&log, true);

        player->SendPlaySpellVisual(KitDispelled);
        player->RemoveAurasDueToSpellByDispel(id, SpellDispel, from, creature);
    }

    void Explode(Creature* corpse)
    {
        corpse->SendPlaySpellVisual(KitExplosion);
        SpellInfo const* spell = sSpellMgr->GetSpellInfo(SpellExplode);
        if (!spell)
            return;

        std::list<Player*> players;
        corpse->GetPlayerListInGrid(players, ExplosionRange);
        for (Player* player : players)
        {
            if (player->IsGameMaster() || corpse->IsFriendlyTo(player) || !corpse->InSamePhase(player) || player->IsImmunedToDamage(spell))
                continue;
            float const factor = DamageFactor(nullptr, player, spell, BASE_ATTACK);
            SpellNonMeleeDamage hit(corpse, player, SpellExplode, spell->GetSchoolMask());
            hit.damage = uint32(float(player->GetMaxHealth()) * ExplosionPart * factor);
            DamageInfo info(hit, SPELL_DIRECT_DAMAGE, BASE_ATTACK, PROC_HIT_NORMAL);
            Unit::CalcAbsorbResist(info);
            hit.damage = info.GetDamage();
            hit.absorb = info.GetAbsorb();
            hit.resist = info.GetResist();
            Unit::DealDamageMods(player, hit.damage, &hit.absorb);
            corpse->SendSpellNonMeleeDamageLog(&hit);
            corpse->DealSpellDamage(&hit, false);
        }
    }

    // Another one like it, without its modifiers, loot, experience or scripts.
    void Summon(Creature* creature, Unit* enemy, float health, float damage, float scale)
    {
        Position const pos = creature->GetFirstCollisionPosition(frand(2.0f, 4.0f), frand(0.0f, 2.0f * float(M_PI)));
        TempSummon* minion = creature->SummonCreature(creature->GetEntry(), pos, TEMPSUMMON_CORPSE_TIMED_DESPAWN, 20s);
        if (!minion)
            return;

        minion->AIM_Initialize(new AggressorAI(minion));
        MonsterState& state = minion->MakeMonsterState();
        state.Minion = true;
        state.Health = health;
        state.Damage = damage;

        minion->SetLootMode(0);
        minion->SetFaction(creature->GetFaction());
        minion->SetDisplayId(creature->GetDisplayId());
        for (uint32 slot = 0; slot < MAX_EQUIPMENT_ITEMS; ++slot)
            minion->SetVirtualItem(slot, creature->GetUInt32Value(UNIT_VIRTUAL_ITEM_SLOT_ID + slot));
        minion->SetLevel(creature->GetLevel());
        minion->UpdateLevelDependantStats();                // its health by HealthFactor
        minion->SetObjectScale(creature->GetObjectScale() * scale);
        minion->SendPlaySpellVisual(KitArrive);
        if (enemy)
        {
            minion->EngageWithTarget(enemy);
            if (minion->IsAIEnabled())
                minion->AI()->AttackStart(enemy);
        }
    }

    // A person's weapon is really taken. Bots cannot chase a thief, or read the mail: they are disarmed for a while. So is
    // everybody whose gear is not their own just now, or whose weapon is a free one of the field kit: those may not lie in
    // bags or mail (ItemTemplate.h).
    bool CanSteal(Player const* player, Item const* weapon)
    {
        return !player->GetSession()->IsVirtualSession() && MayHave(player) && !player->HasAllStarPersona() && !Tournament::HasBattlegroundLoadout(player)
            && !IsFieldKitDuplicateEntry(weapon->GetEntry()) && !weapon->IsInTrade() && !weapon->GetUInt32Value(ITEM_FIELD_DURATION) && weapon->GetTemplate()->Class != ITEM_CLASS_QUEST;
    }

    std::string WeaponName(Item const* weapon)
    {
        char const* const name = weapon->GetTemplate()->Name1.c_str();
        return IsRolled(weapon->GetEntry()) ? Name(weapon->GetEntry(), weapon->GetItemRandomPropertyId(), name) : std::string(name);
    }

    // Out of the inventory and into character_stolen_weapon in one go: from here on a crash cannot lose it (MailLeftWeapons).
    void Steal(Creature* creature, MonsterState& state, Player* player, Item* weapon)
    {
        player->MoveItemFromInventory(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND, true);
        CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
        weapon->DeleteFromInventoryDB(trans);
        weapon->SaveToDB(trans);
        trans->PAppend("REPLACE INTO character_stolen_weapon (item, owner, stolen) VALUES ({}, {}, UNIX_TIMESTAMP())",
            weapon->GetGUID().GetCounter(), player->GetGUID().GetCounter());
        CharacterDatabase.CommitTransaction(trans);

        state.Stolen = weapon;
        state.WasActive = creature->isActiveObject();
        creature->setActive(true);                          // it has to be there still when its victim comes back for it
        ChatHandler(player->GetSession()).PSendSysMessage("%s has stolen your %s! Kill it to get it back.", creature->GetName().c_str(), WeaponName(weapon).c_str());
        TC_LOG_INFO("entities.player.items", "Borrowing: {} took {} (item {}) from {}", creature->GetGUID().ToString(), WeaponName(weapon),
            weapon->GetGUID().GetCounter(), player->GetGUID().ToString());
    }

    // Into the hand it came from, or into the bags if there is another weapon in it by now.
    bool HandBack(Player* player, Item* weapon)
    {
        if (!MayHave(player) || player->HasAllStarPersona() || Tournament::HasBattlegroundLoadout(player))
            return false;

        ObjectGuid::LowType const item = weapon->GetGUID().GetCounter();
        std::string const name = WeaponName(weapon);
        uint16 hand = 0;
        if (player->IsAlive() && !player->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND)
            && player->CanEquipItem(EQUIPMENT_SLOT_MAINHAND, hand, weapon, false) == EQUIP_ERR_OK && (hand & 255) == EQUIPMENT_SLOT_MAINHAND)
        {
            player->EquipItem(hand, weapon, true);
            weapon->SetState(ITEM_NEW, player);             // its row in character_inventory is to be made again
            player->AutoUnequipOffhandIfNeed();
        }
        else
        {
            ItemPosCountVec bag;
            if (player->CanStoreItem(NULL_BAG, NULL_SLOT, bag, weapon, false) != EQUIP_ERR_OK)
                return false;
            player->MoveItemToInventory(bag, weapon, true, false);
        }

        CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
        player->SaveInventoryAndGoldToDB(trans);
        trans->PAppend("DELETE FROM character_stolen_weapon WHERE item = {}", item);
        CharacterDatabase.CommitTransaction(trans);
        ChatHandler(player->GetSession()).PSendSysMessage("You take back your %s.", name.c_str());
        return true;
    }

    // The weapon goes back to its owner, by mail if there is no other way.
    void GiveBack(Creature* creature, MonsterState& state)
    {
        if (!state.Lender)
            return;
        Player* lender = ObjectAccessor::GetPlayer(*creature, state.Lender);
        if (Item* weapon = std::exchange(state.Stolen, nullptr))
        {
            if (!lender || !HandBack(lender, weapon))
                Lose(weapon, state.Lender);
            creature->setActive(state.WasActive);
        }
        else if (lender)
            lender->RemoveAurasDueToSpell(SpellDisarm, creature->GetGUID());
        creature->SetVirtualItem(0, state.OwnWeapon);
        state.Lender.Clear();
    }

    void Borrow(Creature* creature, MonsterState& state)
    {
        Player* player = creature->GetVictim() ? creature->GetVictim()->ToPlayer() : nullptr;
        if (!player || !Victim(creature, player->GetGUID(), 8.0f) || player->IsInFeralForm())
            return;
        Item* weapon = player->GetWeaponForAttack(BASE_ATTACK, true);
        uint32 const picture = player->GetUInt32Value(PLAYER_VISIBLE_ITEM_16_ENTRYID);
        if (!weapon || !picture)
            return;
        state.BorrowWait = BorrowAgain;
        creature->CastSpell(player, SpellDisarm, true);
        if (!player->HasAura(SpellDisarm, creature->GetGUID()))
            return;                                         // it missed, or the player cannot be disarmed

        state.BorrowWait = BorrowEvery;
        static char const* const lines[] = { "Yoink!", "Ooh, is this for me?", "Mine now!", "Finders keepers!" };
        state.Lender = player->GetGUID();
        state.OwnWeapon = creature->GetUInt32Value(UNIT_VIRTUAL_ITEM_SLOT_ID);
        state.Picture = picture;
        if (CanSteal(player, weapon))
        {
            player->RemoveAurasDueToSpell(SpellDisarm, creature->GetGUID());    // free to draw another one
            Steal(creature, state, player, weapon);
        }
        creature->SetVirtualItem(0, picture);
        creature->SetSheath(SHEATH_STATE_MELEE);
        creature->Say(OneOf(lines), LANG_UNIVERSAL);
    }

    void StartHearth(Creature* creature, MonsterState& state)
    {
        static char const* const lines[] = { "Nope. Nope, nope, nope!", "I left the stove on!", "This isn't worth it!", "I don't get paid enough for this!", "I'm telling my mom!" };
        state.Fled = true;
        state.Hearth = HearthTime;
        state.React = creature->GetReactState();
        GiveBack(creature, state);

        creature->InterruptNonMeleeSpells(false);
        creature->AttackStop();
        creature->SetReactState(REACT_PASSIVE);
        creature->StopMoving();
        creature->SetControlled(true, UNIT_STATE_ROOT);
        creature->AddUnitState(UNIT_STATE_CASTING);
        if (Aura* bubble = creature->AddAura(SpellBubble, creature))
        {
            bubble->SetMaxDuration(int32(BubbleTime));
            bubble->SetDuration(int32(BubbleTime));
        }
        creature->Say(OneOf(lines), LANG_UNIVERSAL);

        // The bar of a hearthstone. The spell itself only knows where players live.
        WorldPackets::Spells::SpellStart packet;
        packet.Cast.CasterGUID = creature->GetGUID();
        packet.Cast.CasterUnit = creature->GetGUID();
        packet.Cast.SpellID = SpellHearth;
        packet.Cast.CastFlags = CAST_FLAG_UNKNOWN_2;
        packet.Cast.CastTime = HearthTime;
        creature->SendMessageToSet(packet.Write(), true);
    }

    void StopHearth(Creature* creature, MonsterState& state)
    {
        if (!state.Hearth)
            return;
        state.Hearth = 0;
        for (OpcodeServer opcode : { SMSG_SPELL_FAILURE, SMSG_SPELL_FAILED_OTHER })
        {
            WorldPacket data(opcode, 8 + 1 + 4 + 1);
            data << creature->GetPackGUID();
            data << uint8(0);
            data << uint32(SpellHearth);
            data << uint8(SPELL_FAILED_INTERRUPTED);
            creature->SendMessageToSet(&data, true);
        }
        creature->RemoveAurasDueToSpell(SpellBubble, creature->GetGUID());
        creature->ClearUnitState(UNIT_STATE_CASTING);
        creature->SetControlled(false, UNIT_STATE_ROOT);
        creature->SetReactState(state.React);
    }

    void Regroup(Creature* creature, MonsterState& state)
    {
        if (state.Split)
            creature->SetObjectScale(creature->GetObjectScale() / SmallScale);
        state.Called = state.Split = state.Fled = false;
        state.BorrowWait = 3000;
        state.JumpWait = 4000;
    }

    void Jump(Creature* creature, Unit* enemy)
    {
        Position const pos = enemy->GetFirstCollisionPosition(frand(4.0f, 10.0f), frand(0.0f, 2.0f * float(M_PI)));
        if (std::fabs(pos.GetPositionZ() - enemy->GetPositionZ()) > 5.0f || !enemy->IsWithinLOS(pos.GetPositionX(), pos.GetPositionY(), pos.GetPositionZ() + 1.0f))
            return;
        creature->SendPlaySpellVisual(KitBlink);
        creature->NearTeleportTo(pos.GetPositionX(), pos.GetPositionY(), pos.GetPositionZ(), pos.GetAbsoluteAngle(enemy));
        creature->SendPlaySpellVisual(KitArrive);
    }
}

void StartMonster(Creature* creature, uint32 field)
{
    if (MonsterState* state = creature->GetMonsterState())
    {
        StopHearth(creature, *state);
        GiveBack(creature, *state);
        Regroup(creature, *state);
        creature->ClearMonsterState();
    }
    for (uint32 i = 0; i < MONSTER_MODS; ++i)
        if (uint8 const mod = MonsterModAt(field, i); mod >= POUNDING && mod != MIRRORED)
        {
            creature->MakeMonsterState();
            return;
        }
}

bool IsMinion(Unit const* unit)
{
    Creature const* creature = unit ? unit->ToCreature() : nullptr;
    MonsterState const* state = creature ? creature->GetMonsterState() : nullptr;
    return state && state->Minion;
}

float MinionHealth(Creature const* creature)
{
    return creature->GetMonsterState()->Health;
}

float StateDamage(Creature const* creature)
{
    MonsterState const* state = creature->GetMonsterState();
    return !state ? 1.0f : state->Damage * (state->Lender ? WeaponDamage : 1.0f);
}

void OnHit(Unit* attacker, Unit* victim, DamageEffectType type, SpellInfo const* spell)
{
    if (type != DIRECT_DAMAGE && type != SPELL_DIRECT_DAMAGE)
        return;

    if (Creature* creature = attacker->ToCreature())
        if (MonsterState* state = creature->GetMonsterState(); state && !state->Minion && victim->GetTypeId() == TYPEID_PLAYER)
        {
            uint32 const field = MonsterField(creature);
            if (!state->SlamWait && HasMonsterMod(field, POUNDING))
                state->Slam = victim->GetGUID();
            if (!state->PurifyWait && HasMonsterMod(field, PURIFYING))
                state->Purify = victim->GetGUID();
        }

    if (Creature* creature = victim->ToCreature())
        if (MonsterState* state = creature->GetMonsterState(); state && !state->Minion && !state->CopyWait && !state->CopySpell)
            if (Player* player = attacker->ToPlayer(); player && HasMonsterMod(MonsterField(creature), COPYCAT) && CanCopy(player, spell))
            {
                state->CopyFrom = player->GetGUID();
                state->CopySpell = spell->Id;
            }
}

void OnKill(Unit* attacker, Unit* victim)
{
    if (Creature* creature = victim->ToCreature())
        if (MonsterState* state = creature->GetMonsterState(); state && !state->Minion)
        {
            StopHearth(creature, *state);
            if (!state->Stolen)
                GiveBack(creature, *state);
            if (HasMonsterMod(MonsterField(creature), EXPLOSIVE))
            {
                state->Fuse = FuseTime;
                creature->TextEmote("%s is about to explode!");
            }
        }

    if (Creature* creature = attacker ? attacker->ToCreature() : nullptr)
        if (MonsterState* state = creature->GetMonsterState(); state && !state->Minion && creature->IsAlive() && victim->GetTypeId() == TYPEID_PLAYER)
            if (HasMonsterMod(MonsterField(creature), FEAST))
                ++state->Meals;
}

void UpdateMonster(Creature* creature, uint32 diff)
{
    MonsterState& state = *creature->GetMonsterState();

    if (!creature->IsAlive())
    {
        GiveBack(creature, state);
        if (state.Fuse && Tick(state.Fuse, diff))
            Explode(creature);
        return;
    }

    if (state.Minion)
    {
        state.Idle = creature->IsInCombat() ? 0 : state.Idle + diff;
        if (state.Idle >= MinionIdle)
        {
            state.Idle = 0;
            creature->DespawnOrUnsummon(1ms);
        }
        return;
    }

    uint32 const field = MonsterField(creature);

    // of the Feast: also after the fight, which the last kill ends
    if (state.Meals)
    {
        for (; state.Meals; --state.Meals)
            if (state.Levels < MostLevels && creature->GetLevel() < STRONG_MAX_LEVEL)
            {
                ++state.Levels;
                creature->SetLevel(creature->GetLevel() + 1);
            }
        creature->UpdateLevelDependantStats();
        creature->SetFullHealth();
        creature->SendPlaySpellVisual(KitGrow);
        creature->Say("Delicious!", LANG_UNIVERSAL);
    }

    Tick(state.SlamWait, diff);
    Tick(state.PurifyWait, diff);
    Tick(state.CopyWait, diff);

    // A stolen weapon it keeps, also after the fight: only its death gives it back.
    if (state.Stolen && creature->GetUInt32Value(UNIT_VIRTUAL_ITEM_SLOT_ID) != state.Picture)
        creature->SetVirtualItem(0, state.Picture);

    if (!creature->IsInCombat() || creature->IsInEvadeMode())
    {
        StopHearth(creature, state);
        if (!state.Stolen)
            GiveBack(creature, state);
        state.Slam.Clear();
        state.Purify.Clear();
        state.CopySpell = 0;
        if ((state.Called || state.Split || state.Fled) && creature->IsFullHealth())
            Regroup(creature, state);
        return;
    }

    if (state.Lender && !state.Stolen)
    {
        Player* lender = ObjectAccessor::GetPlayer(*creature, state.Lender);
        if (!lender || !lender->IsAlive() || !lender->HasAura(SpellDisarm, creature->GetGUID()))
            GiveBack(creature, state);
    }

    if (state.Hearth)
    {
        if (creature->HasUnitState(UNIT_STATE_CONTROLLED))
            StopHearth(creature, state);                    // stunned or scared out of it, once the bubble is gone
        else if (Tick(state.Hearth, diff))
        {
            creature->SendPlaySpellVisual(KitHome);
            creature->DespawnOrUnsummon(500ms);
        }
        return;
    }
    if (state.Fled && creature->HasReactState(REACT_PASSIVE) && creature->HasUnitState(UNIT_STATE_CASTING))
        return;                                             // home, the picture of it is still playing

    if (Player* player = Victim(creature, state.Slam, 8.0f))
        if (!player->HasUnitState(UNIT_STATE_ROOT | UNIT_STATE_STUNNED) && !player->GetVehicle() && !player->IsInFlight())
        {
            player->KnockbackFrom(creature->GetPositionX(), creature->GetPositionY(), 12.0f, 9.0f);
            state.SlamWait = SlamEvery;
        }
    state.Slam.Clear();

    if (Player* player = Victim(creature, state.Purify, 40.0f))
    {
        Strip(creature, player);
        state.PurifyWait = PurifyEvery;
    }
    state.Purify.Clear();

    if (creature->HasUnitState(UNIT_STATE_CONTROLLED))
        return;

    if (HasMonsterMod(field, COWARDICE) && !state.Fled && creature->HealthBelowPct(20))
    {
        StartHearth(creature, state);
        return;
    }

    Unit* enemy = creature->GetVictim();
    if (enemy && HasMonsterMod(field, POPULAR) && !state.Called && creature->HealthBelowPct(75))
    {
        static char const* const lines[] = { "Guys! A little help?", "You're in trouble now, my friends are here!", "Get over here, it's three against one!" };
        state.Called = true;
        creature->Say(OneOf(lines), LANG_UNIVERSAL);
        for (int i = 0; i < 2; ++i)
            Summon(creature, enemy, 0.6f, 1.0f, 1.0f);
    }
    if (enemy && HasMonsterMod(field, SPLITTING) && !state.Split && creature->HealthBelowPct(50))
    {
        state.Split = true;
        creature->SetObjectScale(creature->GetObjectScale() * SmallScale);
        for (int i = 0; i < 2; ++i)
            Summon(creature, enemy, 0.25f * HealthFactor(creature), 0.5f, 1.0f);    // of the size it has now
    }

    if (state.CopySpell)
    {
        if (Player* player = Victim(creature, state.CopyFrom, 40.0f))
            if (!creature->HasUnitState(UNIT_STATE_CASTING))
            {
                creature->CastSpell(player, state.CopySpell, true);
                state.CopyWait = CopyEvery;
            }
        state.CopySpell = 0;
    }

    if (HasMonsterMod(field, BORROWING) && Tick(state.BorrowWait, diff) && !state.Lender)
        Borrow(creature, state);

    if (enemy && HasMonsterMod(field, JITTERY) && Tick(state.JumpWait, diff) && !creature->HasUnitState(UNIT_STATE_ROOT | UNIT_STATE_CASTING))
    {
        Jump(creature, enemy);
        state.JumpWait = urand(5000, 8000);
    }
}

// From the world's own thread, when no map is being updated: the owner may be anywhere, or not online.
void MailLostWeapons()
{
    std::vector<LostWeapon> lost;
    {
        std::lock_guard<std::mutex> lock(LostLock);
        lost.swap(LostWeapons);
    }
    for (LostWeapon const& one : lost)
    {
        ObjectGuid::LowType const item = one.Weapon->GetGUID().GetCounter(), owner = one.Owner.GetCounter();
        CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
        trans->PAppend("DELETE FROM character_stolen_weapon WHERE item = {}", item);
        if (sCharacterCache->HasCharacterCacheEntry(one.Owner))
            MailDraft(WeaponMailSubject, WeaponMailText).AddItem(one.Weapon)
                .SendMailTo(trans, MailReceiver(ObjectAccessor::FindConnectedPlayer(one.Owner), owner), MailSender(MAIL_CREATURE, WeaponMailSender), MAIL_CHECK_MASK_COPIED);
        else
        {
            Item::DeleteFromDB(trans, item);                // the character is no more
            delete one.Weapon;
        }
        CharacterDatabase.CommitTransaction(trans);
    }
}

// The monsters of before the restart are gone, and what they held goes home. Before anybody is online: rows are enough.
void MailLeftWeapons()
{
    CharacterDatabase.DirectExecute("CREATE TABLE IF NOT EXISTS character_stolen_weapon ("
        "item INT UNSIGNED NOT NULL COMMENT 'item_instance.guid', owner INT UNSIGNED NOT NULL COMMENT 'characters.guid', "
        "stolen INT UNSIGNED NOT NULL COMMENT 'unix time', PRIMARY KEY (item)) ENGINE=InnoDB "
        "COMMENT='Weapons monsters of Borrowing hold (MonsterMods.cpp)'");

    QueryResult left = CharacterDatabase.Query("SELECT s.item, s.owner FROM character_stolen_weapon s JOIN item_instance i ON i.guid = s.item");
    if (!left)
        return;
    CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
    time_t const now = GameTime::GetGameTime();
    do
    {
        uint32 const item = (*left)[0].GetUInt32(), owner = (*left)[1].GetUInt32(), mail = sObjectMgr->GenerateMailID();
        CharacterDatabasePreparedStatement* stmt = CharacterDatabase.GetPreparedStatement(CHAR_INS_MAIL);
        stmt->setUInt32(0, mail);
        stmt->setUInt8(1, uint8(MAIL_CREATURE));
        stmt->setInt8(2, int8(MAIL_STATIONERY_DEFAULT));
        stmt->setUInt16(3, 0);
        stmt->setUInt32(4, WeaponMailSender);
        stmt->setUInt32(5, owner);
        stmt->setString(6, WeaponMailSubject);
        stmt->setString(7, WeaponMailText);
        stmt->setBool(8, true);
        stmt->setUInt64(9, uint64(now + 30 * DAY));
        stmt->setUInt64(10, uint64(now));
        stmt->setUInt32(11, 0);
        stmt->setUInt32(12, 0);
        stmt->setUInt8(13, uint8(MAIL_CHECK_MASK_COPIED));
        trans->Append(stmt);
        stmt = CharacterDatabase.GetPreparedStatement(CHAR_INS_MAIL_ITEM);
        stmt->setUInt32(0, mail);
        stmt->setUInt32(1, item);
        stmt->setUInt32(2, owner);
        trans->Append(stmt);
        trans->PAppend("DELETE FROM character_stolen_weapon WHERE item = {}", item);
    } while (left->NextRow());
    CharacterDatabase.CommitTransaction(trans);             // the two statements only exist on the async connections
    TC_LOG_INFO("server.loading", ">> Mailed {} stolen weapons home", left->GetRowCount());
}

std::shared_ptr<MonsterState> NewMonsterState()
{
    return std::make_shared<MonsterState>();
}
}
