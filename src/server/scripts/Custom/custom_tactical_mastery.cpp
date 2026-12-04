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

// Tactical Mastery is a baseline warrior passive (spell 81570): every warrior
// learns it on reaching the spell's own SpellLevel (14), with no trainer visit.
// It keeps 15 rage through a stance change. The old 5-rank talent is now
// Improved Tactical Mastery (12295/12676-12679), +2 rage per rank on top.
//
// Nothing here does the rage math. AuraEffect::HandleAuraModShapeshift caps
// rage on a stance change at the sum of EFFECT_0 of every warrior spell the
// player knows with SpellIconID 139, so the baseline and the talent add up
// on their own (15 + 10 = 25 at 5/5). A retune is a Spell.dbc edit.
//
// Granted at login too, so warriors already past 14 (and every tournament
// character) get it the first time they log in after this went live. A
// borrowed level never fires OnLevelChanged, so it never teaches it early.

#include "Player.h"
#include "ScriptMgr.h"
#include "SharedDefines.h"
#include "SpellInfo.h"
#include "SpellMgr.h"

namespace
{
    constexpr uint32 SPELL_TACTICAL_MASTERY = 81570;

    void GrantTacticalMastery(Player* player)
    {
        if (!player || player->GetClass() != CLASS_WARRIOR || player->HasSpell(SPELL_TACTICAL_MASTERY))
            return;

        SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(SPELL_TACTICAL_MASTERY);
        if (!spellInfo || player->GetLevel() < spellInfo->SpellLevel)
            return;

        player->LearnSpell(SPELL_TACTICAL_MASTERY, false);
    }
}

class custom_tactical_mastery_player : public PlayerScript
{
public:
    custom_tactical_mastery_player() : PlayerScript("custom_tactical_mastery_player") { }

    void OnLogin(Player* player, bool /*firstLogin*/) override
    {
        GrantTacticalMastery(player);
    }

    void OnLevelChanged(Player* player, uint8 /*oldLevel*/) override
    {
        GrantTacticalMastery(player);
    }
};

void AddSC_custom_tactical_mastery()
{
    new custom_tactical_mastery_player();
}
