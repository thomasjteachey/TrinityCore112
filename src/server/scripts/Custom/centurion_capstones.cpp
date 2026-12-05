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

#include "ScriptMgr.h"
#include "Config.h"
#include "Creature.h"
#include "GameObject.h"
#include "MotionMaster.h"
#include "Opcodes.h"
#include "Player.h"
#include "ScriptedCreature.h"
#include "SpellAuraEffects.h"
#include "SpellScript.h"
#include "TemporarySummon.h"
#include "WorldPacket.h"

#include <algorithm>
#include <cmath>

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
}
