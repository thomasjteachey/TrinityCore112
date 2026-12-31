/*
 * Centurion: the monster modifiers that do something of their own (Nick's list), see RolledGear.h.
 *
 * What happens in the middle of a hit or a death only leaves a note in the creature's MonsterState; the deed itself is
 * done from Creature::Update, where it can teleport, summon or despawn without pulling the rug from under the hit.
 */

#include "RolledGear.h"
#include "CombatAI.h"
#include "Creature.h"
#include "Item.h"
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
#include "WorldPacket.h"
#include <algorithm>
#include <list>

namespace RolledGear
{
struct MonsterState
{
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

    // A small one or a friend, made by another monster.
    bool Minion = false;
    float Health = 1.0f, Damage = 1.0f;
    uint32 Idle = 0;
};

namespace
{
    constexpr uint32 SpellDispel = 527, SpellDisarm = 676, SpellBubble = 642, SpellHearth = 8690, SpellExplode = 47496;
    constexpr uint32 KitExplosion = 1424, KitDispelled = 226, KitGrow = 270, KitBlink = 267, KitArrive = 3394, KitHome = 365;

    constexpr uint32 SlamEvery = 8000, PurifyEvery = 4000, CopyEvery = 8000, BorrowEvery = 25000;
    constexpr uint32 FuseTime = 2000, HearthTime = 10000, BubbleTime = 8000, MinionIdle = 10000;
    constexpr uint32 MostLevels = 5;
    constexpr float ExplosionRange = 8.0f, ExplosionPart = 0.30f, SmallScale = 0.6f, WeaponDamage = 1.25f;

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

    // The weapon goes back to its owner, whose hands are free again.
    void GiveBack(Creature* creature, MonsterState& state)
    {
        if (!state.Lender)
            return;
        if (Player* lender = ObjectAccessor::GetPlayer(*creature, state.Lender))
            lender->RemoveAurasDueToSpell(SpellDisarm, creature->GetGUID());
        creature->SetVirtualItem(0, state.OwnWeapon);
        state.Lender.Clear();
    }

    void Borrow(Creature* creature, MonsterState& state)
    {
        Player* player = creature->GetVictim() ? creature->GetVictim()->ToPlayer() : nullptr;
        if (!player || !Victim(creature, player->GetGUID(), 8.0f) || player->IsInFeralForm() || !player->GetWeaponForAttack(BASE_ATTACK, true))
            return;
        uint32 const weapon = player->GetUInt32Value(PLAYER_VISIBLE_ITEM_16_ENTRYID);
        state.BorrowWait = BorrowEvery;
        creature->CastSpell(player, SpellDisarm, true);
        if (!weapon || !player->HasAura(SpellDisarm, creature->GetGUID()))
            return;                                         // it missed, or the player cannot be disarmed

        static char const* const lines[] = { "Yoink!", "Ooh, is this for me?", "Mine now!", "I'll give it back. Probably." };
        state.Lender = player->GetGUID();
        state.OwnWeapon = creature->GetUInt32Value(UNIT_VIRTUAL_ITEM_SLOT_ID);
        creature->SetVirtualItem(0, weapon);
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

    if (!creature->IsInCombat() || creature->IsInEvadeMode())
    {
        StopHearth(creature, state);
        GiveBack(creature, state);
        state.Slam.Clear();
        state.Purify.Clear();
        state.CopySpell = 0;
        if ((state.Called || state.Split || state.Fled) && creature->IsFullHealth())
            Regroup(creature, state);
        return;
    }

    if (state.Lender)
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

std::shared_ptr<MonsterState> NewMonsterState()
{
    return std::make_shared<MonsterState>();
}
}
