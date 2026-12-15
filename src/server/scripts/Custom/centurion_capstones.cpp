/*
 * This file is part of the TrinityCore Project. See AUTHORS file for Copyright information.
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

#include "Miscellaneous/AddonRequestRoutes.h"
#include "Chat.h"
#include "ScriptMgr.h"
#include "Config.h"
#include "Creature.h"
#include "DatabaseEnv.h"
#include "GameObject.h"
#include "Log.h"
#include "MotionMaster.h"
#include "Opcodes.h"
#include "Player.h"
#include "ScriptedCreature.h"
#include "SpellAuraEffects.h"
#include "SpellAuras.h"
#include "SpellHistory.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "SpellScript.h"
#include "StringFormat.h"
#include "TemporarySummon.h"
#include "WorldPacket.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace
{
constexpr uint32 GO_WALL_OF_FAITH = 900030;
constexpr uint32 NPC_VOID_PULL_RIFT = 922201;
constexpr uint32 SPELL_VOID_PULL_PULSE = 81807;
constexpr uint32 VOID_PULL_PULSE_INTERVAL_MS = 500;
constexpr uint32 SPELL_BURROW = 81804;
constexpr uint32 SPELL_EMERGE = 81809;
constexpr uint32 SPELL_EMERGE_KNOCKUP = 81811;
constexpr uint32 BURROW_SUBMERGE_VISUAL_KIT = 13015;
constexpr uint32 BURROW_EMERGE_VISUAL_KIT = 13016;

class spell_pal_rewind : public SpellScript
{
    PrepareSpellScript(spell_pal_rewind);

    SpellCastResult CheckTarget()
    {
        Unit* target = GetExplTargetUnit();
        return target && target->ToPlayer() ? SPELL_CAST_OK : SPELL_FAILED_BAD_TARGETS;
    }

    void RestoreHealth(SpellEffIndex /*effIndex*/)
    {
        Player* target = GetHitPlayer();
        if (!target || !target->IsAlive())
            return;

        uint32 const health = std::min(target->GetHealthFiveSecondsAgo(), target->GetMaxHealth());
        if (health > target->GetHealth())
            target->SetHealth(health);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_pal_rewind::CheckTarget);
        OnEffectHitTarget += SpellEffectFn(spell_pal_rewind::RestoreHealth, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

class spell_pal_wall_of_faith : public SpellScript
{
    PrepareSpellScript(spell_pal_wall_of_faith);

    void RaiseWall(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        if (WorldLocation const* dest = GetExplTargetDest())
        {
            Position pos = *dest;
            // The forcefield's long axis is local Y. Face it toward the reticle
            // so the wall runs across the caster's line of sight.
            float const facing = caster->GetExactDist2d(pos) > 0.1f ? caster->GetAbsoluteAngle(pos) : caster->GetOrientation();
            pos.SetOrientation(facing);
            caster->SummonGameObject(GO_WALL_OF_FAITH, pos, QuaternionData::fromEulerAnglesZYX(facing, 0.0f, 0.0f), 6s);
        }
    }

    void Register() override
    {
        OnEffectHit += SpellEffectFn(spell_pal_wall_of_faith::RaiseWall, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

struct npc_centurion_void_pull : public ScriptedAI
{
    npc_centurion_void_pull(Creature* creature) : ScriptedAI(creature) { }

    void IsSummonedBy(WorldObject* summoner) override
    {
        me->SetReactState(REACT_PASSIVE);
        if (summoner)
            me->SetFaction(summoner->GetFaction());
    }

    void UpdateAI(uint32 diff) override
    {
        if (_untilPulse > diff)
        {
            _untilPulse -= diff;
            return;
        }
        _untilPulse = VOID_PULL_PULSE_INTERVAL_MS;

        TempSummon* summon = me->ToTempSummon();
        Unit* owner = summon ? summon->GetSummonerUnit() : nullptr;
        if (!owner || !owner->IsAlive() || !me->IsInMap(owner) || !me->InSamePhase(owner))
        {
            me->DespawnOrUnsummon();
            return;
        }
        if (summon->GetTimer() <= diff)
            return;

        owner->CastSpell(me->GetPosition(), SPELL_VOID_PULL_PULSE, true);
    }

private:
    uint32 _untilPulse = 0;
};

class spell_pri_void_pull : public SpellScript
{
    PrepareSpellScript(spell_pri_void_pull);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_VOID_PULL_PULSE });
    }

    void OpenRift(SpellEffIndex /*effIndex*/)
    {
        if (WorldLocation const* dest = GetExplTargetDest())
            GetCaster()->SummonCreature(NPC_VOID_PULL_RIFT, *dest, TEMPSUMMON_TIMED_DESPAWN, 4s);
    }

    void Register() override
    {
        OnEffectHit += SpellEffectFn(spell_pri_void_pull::OpenRift, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

class spell_pri_void_pull_pulse : public SpellScript
{
    PrepareSpellScript(spell_pri_void_pull_pulse);

    void Pull(SpellEffIndex effIndex)
    {
        PreventHitDefaultEffect(effIndex);
        Unit* target = GetHitUnit();
        WorldLocation const* center = GetExplTargetDest();
        if (!target || !center || !target->IsAlive() || target->GetTransport() ||
            target->GetVehicle() || target->GetVehicleKit() || target->IsInFlight() ||
            target->IsFlying() || target->IsFalling() || target->HasUnitState(UNIT_STATE_ROOT | UNIT_STATE_STUNNED))
            return;
        if (Creature* creature = target->ToCreature())
            if (creature->IsTotem() || creature->isWorldBoss() || creature->IsDungeonBoss())
                return;

        float const distance = target->GetExactDist2d(center);
        if (target->GetExactDist(center) > 12.0f || distance <= 0.5f ||
            !target->IsWithinLOS(center->GetPositionX(), center->GetPositionY(), center->GetPositionZ() + 1.0f))
            return;

        float const knockback = sConfigMgr->GetFloatDefault("Centurion.VoidPull.KnockbackDistance", 2.0f, true);
        if (!std::isfinite(knockback) || knockback <= 0.0f)
            return;

        float const step = std::min({ knockback, 6.0f, distance - 0.5f });
        Position const landing = target->GetFirstCollisionPosition(step, target->GetRelativeAngle(*center));
        float const travel = target->GetExactDist2d(landing);
        if (travel > 0.1f && std::abs(landing.GetPositionZ() - target->GetPositionZ()) <= 1.0f)
            target->GetMotionMaster()->MoveJump(landing, travel / 0.35f, 4.0f);
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_pri_void_pull_pulse::Pull, EFFECT_0, SPELL_EFFECT_PULL_TOWARDS_DEST);
    }
};

// As with Manhandle, only the client-side action buttons are replaced. The
// actual saved bars and any macros using Burrow stay as they were.
class spell_dru_burrow : public AuraScript
{
    PrepareAuraScript(spell_dru_burrow);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_EMERGE, SPELL_EMERGE_KNOCKUP });
    }

    void Submerge(AuraEffect const* /*effect*/, AuraEffectHandleModes /*mode*/)
    {
        Player* player = GetTarget()->ToPlayer();
        if (!player)
            return;
        player->SendPlaySpellVisual(BURROW_SUBMERGE_VISUAL_KIT);
        _changedSelectability = !player->HasUnitFlag(UNIT_FLAG_UNINTERACTIBLE);
        if (_changedSelectability)
            player->SetUnitFlag(UNIT_FLAG_UNINTERACTIBLE);

        if (!player->HasSpell(SPELL_EMERGE))
            return;

        WorldPacket data(SMSG_ACTION_BUTTONS, 1 + MAX_ACTION_BUTTONS * 4);
        data << uint8(1);
        for (uint8 button = 0; button < MAX_ACTION_BUTTONS; ++button)
        {
            ActionButton const* action = player->GetActionButton(button);
            uint32 packed = action ? action->packedData : 0;
            if (action && action->GetType() == ACTION_BUTTON_SPELL && action->GetAction() == SPELL_BURROW)
                packed = SPELL_EMERGE | (uint32(ACTION_BUTTON_SPELL) << 24);
            data << packed;
        }
        player->SendDirectMessage(&data);
    }

    void Emerge(AuraEffect const* /*effect*/, AuraEffectHandleModes /*mode*/)
    {
        Unit* target = GetTarget();
        if (_changedSelectability)
            target->RemoveUnitFlag(UNIT_FLAG_UNINTERACTIBLE);
        if (_hidBody)
            target->RemoveUnitFlag2(UNIT_FLAG2_HIDE_BODY);
        if (_hidden)
            target->SetVisible(true);
        if (!target->IsInWorld())
            return;

        if (Player* player = target->ToPlayer())
            player->SendActionButtons(1);

        AuraRemoveMode const mode = GetTargetApplication()->GetRemoveMode();
        if (!target->IsAlive() || (mode != AURA_REMOVE_BY_EXPIRE && mode != AURA_REMOVE_BY_CANCEL))
            return;

        target->SendPlaySpellVisual(BURROW_EMERGE_VISUAL_KIT);
        target->CastSpell(target, SPELL_EMERGE_KNOCKUP, true);
    }

    void CalcSubmergeDelay(AuraEffect const* /*effect*/, bool& isPeriodic, int32& amplitude)
    {
        isPeriodic = true;
        amplitude = 400;
    }

    void HideUnderground(AuraEffect const* effect)
    {
        if (effect->GetTickNumber() != 1)
            return;

        Unit* target = GetTarget();
        // Server visibility hides the druid from observers. The caster's
        // client keeps its own unit, so hide the bear model there too.
        _hidBody = !target->HasUnitFlag2(UNIT_FLAG2_HIDE_BODY);
        if (_hidBody)
            target->SetUnitFlag2(UNIT_FLAG2_HIDE_BODY);

        _hidden = target->IsVisible();
        if (_hidden)
            target->SetVisible(false);
    }

    void Register() override
    {
        DoEffectCalcPeriodic += AuraEffectCalcPeriodicFn(spell_dru_burrow::CalcSubmergeDelay, EFFECT_2, SPELL_AURA_MOD_UNATTACKABLE);
        OnEffectPeriodic += AuraEffectPeriodicFn(spell_dru_burrow::HideUnderground, EFFECT_2, SPELL_AURA_MOD_UNATTACKABLE);
        AfterEffectApply += AuraEffectApplyFn(spell_dru_burrow::Submerge, EFFECT_2, SPELL_AURA_MOD_UNATTACKABLE, AURA_EFFECT_HANDLE_REAL);
        AfterEffectRemove += AuraEffectRemoveFn(spell_dru_burrow::Emerge, EFFECT_2, SPELL_AURA_MOD_UNATTACKABLE, AURA_EFFECT_HANDLE_REAL);
    }

    bool _changedSelectability = false;
    bool _hidBody = false;
    bool _hidden = false;
};

class spell_dru_emerge : public SpellScript
{
    PrepareSpellScript(spell_dru_emerge);

    SpellCastResult CheckBurrowed()
    {
        return GetCaster()->HasAura(SPELL_BURROW) ? SPELL_CAST_OK : SPELL_FAILED_CANT_DO_THAT_RIGHT_NOW;
    }

    void EndBurrow(SpellEffIndex /*effIndex*/)
    {
        GetCaster()->RemoveAurasDueToSpell(SPELL_BURROW, ObjectGuid::Empty, 0, AURA_REMOVE_BY_CANCEL);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_dru_emerge::CheckBurrowed);
        OnEffectHitTarget += SpellEffectFn(spell_dru_emerge::EndBurrow, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// ---------------------------------------------------------------------------
// Arbitration (Retribution, alternate to Repentance), 2026-12-11.
// Judgement holds up to two charges. 3.3.5 has no spell charges, so:
//   81881 - visible buff, 1-2 stacks = Judgements ready. No buff and no
//           recharge running reads as full (a fresh talent, or a lost buff).
//   81882 - hidden recharge timer. Its duration is Judgement's cooldown as
//           this cast started it (talents and boons included), and its
//           effect amount keeps that value for the next charge.
// A Judgement cast with a charge left clears its own cooldown; the last
// charge leaves the cooldown running only until the recharge timer ends.
// ---------------------------------------------------------------------------
constexpr uint32 SPELL_PALADIN_JUDGEMENT = 20271;
constexpr uint32 SPELL_ARBITRATION = 81880;
constexpr uint32 SPELL_ARBITRATION_CHARGES = 81881;
constexpr uint32 SPELL_ARBITRATION_RECHARGE = 81882;
constexpr uint8 ARBITRATION_MAX_CHARGES = 2;

uint8 GetArbitrationCharges(Unit const* unit)
{
    if (Aura const* charges = unit->GetAura(SPELL_ARBITRATION_CHARGES))
        return std::min<uint8>(charges->GetStackAmount(), ARBITRATION_MAX_CHARGES);
    return unit->HasAura(SPELL_ARBITRATION_RECHARGE) ? 0 : ARBITRATION_MAX_CHARGES;
}

// The action-bar addon receives ready charges and the recharge duration and
// time remaining (milliseconds). -1 means the talent is inactive.
void SendArbitrationState(Unit* unit)
{
    Player* player = unit->ToPlayer();
    if (!player || !player->IsInWorld())
        return;

    bool const active = player->HasAura(SPELL_ARBITRATION);
    Aura const* recharge = active ? player->GetAura(SPELL_ARBITRATION_RECHARGE) : nullptr;
    std::string const message = Trinity::StringFormat("CCGAME\tARB:{}:{}:{}",
        active ? int32(GetArbitrationCharges(player)) : -1,
        recharge ? recharge->GetMaxDuration() : 0, recharge ? std::max(0, recharge->GetDuration()) : 0);
    WorldPacket packet;
    ChatHandler::BuildChatPacket(packet, CHAT_MSG_WHISPER, LANG_ADDON, ObjectGuid::Empty,
        ObjectGuid::Empty, message, 0);
    player->SendDirectMessage(&packet);
}

void HandleArbitrationRequest(Player* player, std::string_view argument)
{
    if (argument == "STATE" && player->GetClass() == CLASS_PALADIN)
        SendArbitrationState(player);
}

void SetArbitrationCharges(Unit* unit, uint8 count)
{
    if (!count)
    {
        unit->RemoveAurasDueToSpell(SPELL_ARBITRATION_CHARGES);
        return;
    }

    Aura* charges = unit->GetAura(SPELL_ARBITRATION_CHARGES);
    if (!charges)
        charges = unit->AddAura(SPELL_ARBITRATION_CHARGES, unit);
    if (charges && charges->GetStackAmount() != count)
        charges->SetStackAmount(count);
}

Aura* StartArbitrationRecharge(Unit* unit, int32 durationMs)
{
    if (durationMs <= 0)
        return nullptr;

    unit->RemoveAurasDueToSpell(SPELL_ARBITRATION_RECHARGE);
    Aura* recharge = unit->AddAura(SPELL_ARBITRATION_RECHARGE, unit);
    if (!recharge)
        return nullptr;

    recharge->SetMaxDuration(durationMs);
    recharge->SetDuration(durationMs);
    if (AuraEffect* effect = recharge->GetEffect(EFFECT_0))
        effect->SetAmount(durationMs);
    return recharge;
}

// 81880 - the talent. Learning it (or logging in with it) starts full.
class spell_pal_arbitration : public AuraScript
{
    PrepareAuraScript(spell_pal_arbitration);

    void OnApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        Unit* target = GetTarget();
        target->RemoveAurasDueToSpell(SPELL_ARBITRATION_RECHARGE);
        SetArbitrationCharges(target, ARBITRATION_MAX_CHARGES);
        SendArbitrationState(target);
    }

    void OnRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        Unit* target = GetTarget();
        target->RemoveAurasDueToSpell(SPELL_ARBITRATION_CHARGES);
        target->RemoveAurasDueToSpell(SPELL_ARBITRATION_RECHARGE);
        SendArbitrationState(target);
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_pal_arbitration::OnApply, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
        AfterEffectRemove += AuraEffectRemoveFn(spell_pal_arbitration::OnRemove, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
    }
};

// 81882 - award a charge on expiry. Defer re-adding the timer until its
// removal finishes.
class spell_pal_arbitration_recharge : public AuraScript
{
    PrepareAuraScript(spell_pal_arbitration_recharge);

    void OnRemove(AuraEffect const* aurEff, AuraEffectHandleModes /*mode*/)
    {
        if (GetTargetApplication()->GetRemoveMode() != AURA_REMOVE_BY_EXPIRE)
            return;

        Unit* target = GetTarget();
        if (!target->HasAura(SPELL_ARBITRATION))
            return;

        // The expired timer is already gone. If the charge aura is absent,
        // we drained both charges and should restore exactly one.
        uint8 const charges = target->HasAura(SPELL_ARBITRATION_CHARGES) ? ARBITRATION_MAX_CHARGES : 1;
        SetArbitrationCharges(target, charges);
        target->GetSpellHistory()->ResetCooldown(SPELL_PALADIN_JUDGEMENT, true);
        if (charges == ARBITRATION_MAX_CHARGES)
        {
            SendArbitrationState(target);
            return;
        }

        int32 const fullRecharge = aurEff->GetAmount();
        target->m_Events.AddEventAtOffset([target, fullRecharge]()
        {
            if (!target->IsInWorld() || !target->IsAlive() || !target->HasAura(SPELL_ARBITRATION) ||
                target->HasAura(SPELL_ARBITRATION_RECHARGE) || GetArbitrationCharges(target) == ARBITRATION_MAX_CHARGES)
                return;

            StartArbitrationRecharge(target, fullRecharge);
            SendArbitrationState(target);
        }, 1ms);
    }

    void Register() override
    {
        AfterEffectRemove += AuraEffectRemoveFn(spell_pal_arbitration_recharge::OnRemove, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
    }
};

// 20271 - Judgement, second script beside spell_pal_judgement_of_light.
// AfterCast runs after Spell::_cast has started (and sent) the cooldown.
class spell_pal_judgement_arbitration : public SpellScript
{
    PrepareSpellScript(spell_pal_judgement_arbitration);

    SpellCastResult CheckCharge()
    {
        Unit* caster = GetCaster();
        if (caster->HasAura(SPELL_ARBITRATION) && !GetArbitrationCharges(caster))
            return SPELL_FAILED_NOT_READY;
        return SPELL_CAST_OK;
    }

    void SpendCharge()
    {
        Unit* caster = GetCaster();
        if (!caster->HasAura(SPELL_ARBITRATION))
            return;

        SpellHistory* history = caster->GetSpellHistory();
        int32 const cooldown = int32(history->GetRemainingCooldown(GetSpellInfo()));

        uint8 charges = GetArbitrationCharges(caster);
        if (charges)
            --charges;
        SetArbitrationCharges(caster, charges);

        Aura* recharge = caster->GetAura(SPELL_ARBITRATION_RECHARGE);
        if (!recharge)
            recharge = StartArbitrationRecharge(caster, cooldown);

        if (charges)
            history->ResetCooldown(SPELL_PALADIN_JUDGEMENT, true);
        else if (recharge)
            history->ModifyCooldown(SPELL_PALADIN_JUDGEMENT, recharge->GetDuration() - cooldown);

        SendArbitrationState(caster);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_pal_judgement_arbitration::CheckCharge);
        AfterCast += SpellCastFn(spell_pal_judgement_arbitration::SpendCharge);
    }
};

// ---------------------------------------------------------------------------
// Enhancement capstones, 2026-12-11 (redesigned the same day). Stormstrike
// 17364 is gone from the tree; each talent IS its own Stormstrike-like strike
// (same weapon hit, Nature debuff, cooldown and family flags) with its rider
// built in:
//   81887 Thunderstrike  -> 81884 Thundercharge: next Chain Lightning casts
//                           80% faster (instant with Blurry's 20%) and deals
//                           +20% damage; no charges, gone once a cast used it
//   81888 Tempest Strike -> recasts Lightning Shield (highest known rank, full
//                           orbs, free) and gives 81886 Tempest Shield for
//                           6 sec: while Lightning Shield is up, every direct
//                           hit taken has up to 100 absorbed
// ---------------------------------------------------------------------------
constexpr uint32 SPELL_SHAMAN_STORMSTRIKE = 17364;
constexpr uint32 SPELL_THUNDERSTRIKE = 81887;
constexpr uint32 SPELL_THUNDERCHARGE = 81884;
constexpr uint32 SPELL_TEMPEST_STRIKE = 81888;
constexpr uint32 SPELL_TEMPEST_SHIELD = 81886;
constexpr uint32 SPELL_SHAMAN_LIGHTNING_SHIELD_R1 = 324;
// The first version's talents (they taught Stormstrike); migrated below.
constexpr uint32 SPELL_OLD_MASTER_OF_STORMS = 81883;
constexpr uint32 SPELL_OLD_STORM_SHIELD = 81885;

// 81887 - Thunderstrike, 81888 - Tempest Strike
class spell_sha_capstone_strike : public SpellScript
{
    PrepareSpellScript(spell_sha_capstone_strike);

    void HandleAfterHit()
    {
        Unit* caster = GetCaster();
        if (!GetHitUnit())
            return;

        if (GetSpellInfo()->Id == SPELL_THUNDERSTRIKE)
        {
            caster->CastSpell(caster, SPELL_THUNDERCHARGE, true);
            return;
        }

        // Tempest Strike: a fresh Lightning Shield (the highest rank the
        // shaman knows, triggered so it costs nothing).
        Player* player = caster->ToPlayer();
        if (!player)
            return;
        for (SpellInfo const* rank = sSpellMgr->AssertSpellInfo(SPELL_SHAMAN_LIGHTNING_SHIELD_R1)->GetLastRankSpell(); rank; rank = rank->GetPrevRankSpell())
        {
            if (!player->HasSpell(rank->Id))
                continue;
            caster->CastSpell(caster, rank->Id, true);
            caster->CastSpell(caster, SPELL_TEMPEST_SHIELD, true);
            return;
        }
    }

    void Register() override
    {
        AfterHit += SpellHitFn(spell_sha_capstone_strike::HandleAfterHit);
    }
};

// 81884 - Thundercharge. Not charge-based: only one charged spellmod applies
// per cast (the highest SpellPriority), so a charged Thundercharge could not
// stack with Blurry's 20%. Its spell_proc entry (REQ_SPELLMOD, cast phase)
// fires only for the Chain Lightning that used it, and this removes it then.
class spell_sha_thundercharge : public AuraScript
{
    PrepareAuraScript(spell_sha_thundercharge);

    void HandleAfterProc(ProcEventInfo& /*eventInfo*/)
    {
        Remove();
    }

    void Register() override
    {
        AfterProc += AuraProcFn(spell_sha_thundercharge::HandleAfterProc);
    }
};

static Aura* GetLightningShield(Unit* owner)
{
    // Lightning Shield, any rank: shaman family flag 0x400.
    for (AuraEffect* aurEff : owner->GetAuraEffectsByType(SPELL_AURA_PROC_TRIGGER_SPELL))
        if (aurEff->GetCasterGUID() == owner->GetGUID()
            && aurEff->GetSpellInfo()->SpellFamilyName == SPELLFAMILY_SHAMAN && (aurEff->GetSpellInfo()->SpellFamilyFlags[0] & 0x400))
            return aurEff->GetBase();
    return nullptr;
}

// 81886 - Tempest Shield (6 sec, from Tempest Strike): every direct hit
// (melee or a direct spell, not a DoT) has up to the data value (100)
// absorbed while Lightning Shield is up.
class spell_sha_tempest_shield : public AuraScript
{
    PrepareAuraScript(spell_sha_tempest_shield);

    void CalculateAmount(AuraEffect const* /*aurEff*/, int32& amount, bool& canBeRecalculated)
    {
        canBeRecalculated = false;
        _perHit = std::max(amount, 1);
        amount = -1;   // no pool: every hit gets its own share
    }

    void Absorb(AuraEffect* /*aurEff*/, DamageInfo& dmgInfo, uint32& absorbAmount)
    {
        absorbAmount = 0;
        if (dmgInfo.GetDamageType() != DIRECT_DAMAGE && dmgInfo.GetDamageType() != SPELL_DIRECT_DAMAGE)
            return;
        if (!GetLightningShield(GetTarget()))
            return;
        absorbAmount = std::min<uint32>(dmgInfo.GetDamage(), uint32(_perHit));
    }

    void Register() override
    {
        DoEffectCalcAmount += AuraEffectCalcAmountFn(spell_sha_tempest_shield::CalculateAmount, EFFECT_0, SPELL_AURA_SCHOOL_ABSORB);
        OnEffectAbsorb += AuraEffectAbsorbFn(spell_sha_tempest_shield::Absorb, EFFECT_0);
    }

    int32 _perHit = 1;
};

// Replace active, enabled Storm Shield with Tempest Strike, and active,
// enabled Stormstrike or Master of Storms with Thunderstrike for everyone else.
// Migrate talents separately so inactive specs retain their purchased talents.
// Runs at every startup (before anyone is logged in) and does nothing once
// no old row is left; the login hook below catches a re-teach.
class custom_stormstrike_capstone_migration : public WorldScript
{
public:
    custom_stormstrike_capstone_migration() : WorldScript("custom_stormstrike_capstone_migration") { }

    static uint64 Count(std::string const& sql)
    {
        QueryResult result = CharacterDatabase.Query(sql.c_str());
        return result ? (*result)[0].GetUInt64() : 0;
    }

    void OnStartup() override
    {
        std::string const old = Trinity::StringFormat("{}, {}, {}", SPELL_SHAMAN_STORMSTRIKE, SPELL_OLD_MASTER_OF_STORMS, SPELL_OLD_STORM_SHIELD);
        uint64 const talents = Count(Trinity::StringFormat("SELECT COUNT(*) FROM character_talent WHERE spell IN ({})", old));
        uint64 const spells = Count(Trinity::StringFormat("SELECT COUNT(*) FROM character_spell WHERE spell IN ({})", old));
        uint64 const actions = Count(Trinity::StringFormat("SELECT COUNT(*) FROM character_action WHERE type = 0 AND action IN ({})", old));
        bool const recipe = Count("SELECT COUNT(*) FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'playerbot_talent_recipe'") != 0;
        uint64 const recipes = recipe ? Count(Trinity::StringFormat("SELECT COUNT(*) FROM playerbot_talent_recipe WHERE spell IN ({})", old)) : 0;
        if (!talents && !spells && !actions && !recipes)
            return;

        CharacterDatabaseTransaction transaction = CharacterDatabase.BeginTransaction();

        // Talents: Storm Shield -> Tempest Strike, the rest -> Thunderstrike.
        transaction->PAppend("UPDATE IGNORE character_talent SET spell = {} WHERE spell = {}", SPELL_TEMPEST_STRIKE, SPELL_OLD_STORM_SHIELD);
        transaction->PAppend("UPDATE IGNORE character_talent SET spell = {} WHERE spell IN ({}, {})", SPELL_THUNDERSTRIKE, SPELL_SHAMAN_STORMSTRIKE, SPELL_OLD_MASTER_OF_STORMS);
        transaction->PAppend("DELETE FROM character_talent WHERE spell IN ({})", old);

        transaction->PAppend("INSERT IGNORE INTO character_spell (guid, spell, active, disabled) "
            "SELECT guid, {}, 1, 0 FROM character_spell WHERE spell = {} AND active = 1 AND disabled = 0",
            SPELL_TEMPEST_STRIKE, SPELL_OLD_STORM_SHIELD);
        transaction->PAppend("INSERT IGNORE INTO character_spell (guid, spell, active, disabled) "
            "SELECT DISTINCT s.guid, {}, 1, 0 FROM character_spell s "
            "LEFT JOIN character_spell shield ON shield.guid = s.guid AND shield.spell = {} AND shield.active = 1 AND shield.disabled = 0 "
            "WHERE s.spell IN ({}, {}) AND s.active = 1 AND s.disabled = 0 AND shield.guid IS NULL",
            SPELL_THUNDERSTRIKE, SPELL_OLD_STORM_SHIELD, SPELL_SHAMAN_STORMSTRIKE, SPELL_OLD_MASTER_OF_STORMS);

        // Use the bar's own talent group first, then fall back to the active spellbook.
        transaction->PAppend("UPDATE character_action a "
            "LEFT JOIN character_talent tempest ON tempest.guid = a.guid AND tempest.talentGroup = a.spec AND tempest.spell = {} "
            "LEFT JOIN character_talent thunder ON thunder.guid = a.guid AND thunder.talentGroup = a.spec AND thunder.spell = {} "
            "LEFT JOIN character_spell tempestSpell ON tempestSpell.guid = a.guid AND tempestSpell.spell = {} AND tempestSpell.active = 1 AND tempestSpell.disabled = 0 "
            "LEFT JOIN character_spell thunderSpell ON thunderSpell.guid = a.guid AND thunderSpell.spell = {} AND thunderSpell.active = 1 AND thunderSpell.disabled = 0 "
            "SET a.action = COALESCE(tempest.spell, thunder.spell, tempestSpell.spell, thunderSpell.spell, a.action) "
            "WHERE a.type = 0 AND a.action IN ({})",
            SPELL_TEMPEST_STRIKE, SPELL_THUNDERSTRIKE, SPELL_TEMPEST_STRIKE, SPELL_THUNDERSTRIKE, old);
        transaction->PAppend("DELETE FROM character_action WHERE type = 0 AND action IN ({})", old);
        transaction->PAppend("DELETE FROM character_spell WHERE spell IN ({})", old);
        transaction->PAppend("DELETE FROM character_spell_cooldown WHERE spell IN ({})", old);

        if (recipe)
        {
            transaction->PAppend("UPDATE IGNORE playerbot_talent_recipe SET spell = {} WHERE spell = {}", SPELL_TEMPEST_STRIKE, SPELL_OLD_STORM_SHIELD);
            transaction->PAppend("UPDATE IGNORE playerbot_talent_recipe SET spell = {} WHERE spell IN ({}, {})", SPELL_THUNDERSTRIKE, SPELL_SHAMAN_STORMSTRIKE, SPELL_OLD_MASTER_OF_STORMS);
            transaction->PAppend("DELETE FROM playerbot_talent_recipe WHERE spell IN ({})", old);
        }

        CharacterDatabase.DirectCommitTransaction(transaction);

        TC_LOG_INFO("server.loading", ">> Stormstrike capstone: processed {} legacy talent, {} spell, {} action bar and {} bot recipe rows",
            talents, spells, actions, recipes);
    }
};

// Anything that still teaches Stormstrike (a GM .learn, an old kit) gets
// Thunderstrike instead, the same trade the startup migration made.
class custom_stormstrike_capstone_login : public PlayerScript
{
public:
    custom_stormstrike_capstone_login() : PlayerScript("custom_stormstrike_capstone_login") { }

    void OnLogin(Player* player, bool /*firstLogin*/) override
    {
        if (!player->HasActiveSpell(SPELL_SHAMAN_STORMSTRIKE))
            return;

        player->RemoveSpell(SPELL_SHAMAN_STORMSTRIKE, false, false);
        if (!player->HasSpell(SPELL_THUNDERSTRIKE) && !player->HasSpell(SPELL_TEMPEST_STRIKE))
            player->LearnSpell(SPELL_THUNDERSTRIKE, false);
    }
};
}

void AddSC_centurion_capstones()
{
    RegisterSpellScript(spell_pal_rewind);
    RegisterSpellScript(spell_pal_wall_of_faith);
    RegisterCreatureAI(npc_centurion_void_pull);
    RegisterSpellScript(spell_pri_void_pull);
    RegisterSpellScript(spell_pri_void_pull_pulse);
    RegisterSpellScript(spell_dru_burrow);
    RegisterSpellScript(spell_dru_emerge);
    RegisterSpellScript(spell_pal_arbitration);
    AddonRequestRoutes::Register("ARBITRATION", HandleArbitrationRequest);
    RegisterSpellScript(spell_pal_arbitration_recharge);
    RegisterSpellScript(spell_pal_judgement_arbitration);
    RegisterSpellScript(spell_sha_capstone_strike);
    RegisterSpellScript(spell_sha_tempest_shield);
    RegisterSpellScript(spell_sha_thundercharge);
    new custom_stormstrike_capstone_migration();
    new custom_stormstrike_capstone_login();
}
