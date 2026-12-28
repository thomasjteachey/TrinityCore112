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

/*
 * Spells of Forever's Skyborne and of their home, Zephras Isle (Eternity realm; see Eternity/EternityRaceRules.h).
 * Every script here is inert until `spell_script_names` names it, and only Eternity's world database does.
 * Scriptnames in this file are prefixed with "spell_ety_sky_".
 */

#include "ScriptMgr.h"
#include "CellImpl.h"
#include "GameObject.h"
#include "GridNotifiersImpl.h"
#include "Player.h"
#include "SpellAuraEffects.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "SpellScript.h"

enum SkyborneSpells
{
    SPELL_ETY_SKY_INNERVATE                 = 29166,
    SPELL_ETY_SKY_ATTUNED                   = 1259691,
    SPELL_ETY_SKY_ENERGIZED                 = 1270842,  // Read Ley Line's buff: +50% health and mana regeneration
    SPELL_ETY_SKY_CHARGED                   = 1270893,
    SPELL_ETY_SKY_LEYLINE_CONVERGENCE       = 1271952,
    SPELL_ETY_SKY_ELEMENTAL_CONVERGENCE     = 1271953
};

enum SkyborneMisc
{
    FOCUS_ETY_SKY_LEY_LINE                  = 2246,
    FOCUS_ETY_SKY_ELEMENTAL_CONVERGENCE     = 2271,

    // "Reading the Ley Lines" (92597) counts a Read Ley Line made next to one
    NPC_ETY_SKY_LEY_LINE_CREDIT             = 1602101
};

// 1259705 - Read Ley Line (High Order), 1259686 - Skysight (Windshapers)
// The two racials that read the land. Each gives its buff for 15 seconds. Made next to a ley line (or a convergence of
// elements) it also leaves a mark that lasts an hour, through death, and while the mark is on the buff is twice as strong.
class spell_ety_sky_racial : public SpellScript
{
    PrepareSpellScript(spell_ety_sky_racial);

public:
    // blockedBy: a stronger buff the racial cannot be used under; credit: the creature a cast at the focus counts as (0: none)
    spell_ety_sky_racial(uint32 focus, uint32 mark, uint32 convergence, uint32 blockedBy, uint32 credit)
        : _focus(focus), _mark(mark), _convergence(convergence), _blockedBy(blockedBy), _credit(credit) { }

private:
    bool Validate(SpellInfo const* spellInfo) override
    {
        return ValidateSpellInfo({ _mark, _convergence, spellInfo->GetEffect(EFFECT_0).TriggerSpell });
    }

    SpellCastResult CheckBlocked()
    {
        return _blockedBy && GetCaster()->HasAura(_blockedBy) ? SPELL_FAILED_AURA_BOUNCED : SPELL_CAST_OK;
    }

    bool IsAtFocus() const
    {
        constexpr float searchRange = 50.0f;        // further than the focus objects' own radius (25)
        Unit* caster = GetCaster();
        GameObject* focus = nullptr;
        Trinity::GameObjectFocusCheck check(caster, _focus);
        Trinity::GameObjectSearcher<Trinity::GameObjectFocusCheck> searcher(caster, focus, check);
        Cell::VisitGridObjects(caster, searcher, searchRange);
        return focus != nullptr;
    }

    // At launch, where the plain buff would be cast: cast later, that one would take the place of the strong one.
    void HandleBuff(SpellEffIndex effIndex)
    {
        Unit* caster = GetCaster();
        if (IsAtFocus())
        {
            caster->CastSpell(caster, _convergence, true);
            caster->CastSpell(caster, _mark, true);
            if (Player* player = caster->ToPlayer())
                if (_credit)
                    player->KilledMonsterCredit(_credit);
        }

        if (!caster->HasAura(_mark))
            return;

        PreventHitDefaultEffect(effIndex);

        SpellInfo const* buff = sSpellMgr->AssertSpellInfo(GetEffectInfo().TriggerSpell);
        CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
        args.AddSpellMod(SPELLVALUE_BASE_POINT0, buff->GetEffect(EFFECT_0).CalcValue() * 2);
        args.AddSpellMod(SPELLVALUE_BASE_POINT1, buff->GetEffect(EFFECT_1).CalcValue() * 2);
        caster->CastSpell(caster, buff->Id, args);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_ety_sky_racial::CheckBlocked);
        OnEffectLaunch += SpellEffectFn(spell_ety_sky_racial::HandleBuff, EFFECT_0, SPELL_EFFECT_TRIGGER_SPELL);
    }

    uint32 _focus;
    uint32 _mark;
    uint32 _convergence;
    uint32 _blockedBy;
    uint32 _credit;
};

// 29166 - Innervate: stronger than Read Ley Line's buff, and the two do not add up
class spell_ety_sky_innervate : public AuraScript
{
    PrepareAuraScript(spell_ety_sky_innervate);

    void HandleApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        GetTarget()->RemoveAurasDueToSpell(SPELL_ETY_SKY_ENERGIZED);
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_ety_sky_innervate::HandleApply, EFFECT_0, SPELL_AURA_ANY, AURA_EFFECT_HANDLE_REAL);
    }
};

// 1301404 - Lightning Cloud (Al'Aketh Spiritcaller): has no duration of its own; it lasts as long as its caster fights the target
class spell_ety_sky_lightning_cloud : public AuraScript
{
    PrepareAuraScript(spell_ety_sky_lightning_cloud);

    void HandlePeriodic(AuraEffect const* /*aurEff*/)
    {
        Unit* caster = GetCaster();
        if (caster && caster->IsAlive() && caster->IsInCombatWith(GetTarget()))
            return;

        PreventDefaultAction();
        Remove();
    }

    void Register() override
    {
        OnEffectPeriodic += AuraEffectPeriodicFn(spell_ety_sky_lightning_cloud::HandlePeriodic, EFFECT_0, SPELL_AURA_PERIODIC_DAMAGE);
    }
};

void AddSC_eternity_skyborne_spell_scripts()
{
    RegisterSpellScriptWithArgs(spell_ety_sky_racial, "spell_ety_sky_read_ley_line", FOCUS_ETY_SKY_LEY_LINE, SPELL_ETY_SKY_ATTUNED,
        SPELL_ETY_SKY_LEYLINE_CONVERGENCE, SPELL_ETY_SKY_INNERVATE, NPC_ETY_SKY_LEY_LINE_CREDIT);
    RegisterSpellScriptWithArgs(spell_ety_sky_racial, "spell_ety_sky_skysight", FOCUS_ETY_SKY_ELEMENTAL_CONVERGENCE, SPELL_ETY_SKY_CHARGED,
        SPELL_ETY_SKY_ELEMENTAL_CONVERGENCE, 0, 0);
    RegisterSpellScript(spell_ety_sky_innervate);
    RegisterSpellScript(spell_ety_sky_lightning_cloud);
}
