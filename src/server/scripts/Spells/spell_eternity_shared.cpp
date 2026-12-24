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
 * Eternity (the realm that runs WoW: Forever's classes): behaviour that is
 * not one spell's script. The per-class spell scripts are in
 * spell_eternity_<class>.cpp and are bound in eternityworld only; what is here
 * runs only where Eternity.Rules.ForeverClasses is set (EternityClassRules.h).
 */

#include "ScriptMgr.h"
#include "EternityClassRules.h"
#include "Creature.h"
#include "Player.h"
#include "SpellInfo.h"
#include "SpellMgr.h"

enum EternityPoised
{
    SPELL_ETY_ROGUE_POISED        = 1328825,
    SPELL_ETY_ROGUE_POISED_BUFF   = 1328826,
    SPELL_ETY_DRUID_POISED        = 1328829,
    SPELL_ETY_DRUID_POISED_BUFF   = 1328827
};

// 1328825 (rogue), 1328829 (druid) - Poised
// "While at maximum Energy, and out of combat, reduce the Energy cost of your
// next ability by X." Forever drives it from a proc on entering combat, which
// 3.3.5 does not have; here the buff is simply held for as long as the
// tooltip's two conditions are true, and the next ability takes its charge.
class eternity_poised_player : public PlayerScript
{
public:
    eternity_poised_player() : PlayerScript("eternity_poised_player") { }

    void OnUpdate(Player* player, uint32 /*diff*/) override
    {
        if (!EternityRules::ForeverClasses())
            return;

        uint32 talent;
        uint32 buff;
        switch (player->GetClass())
        {
            case CLASS_ROGUE:
                talent = SPELL_ETY_ROGUE_POISED;
                buff = SPELL_ETY_ROGUE_POISED_BUFF;
                break;
            case CLASS_DRUID:
                talent = SPELL_ETY_DRUID_POISED;
                buff = SPELL_ETY_DRUID_POISED_BUFF;
                break;
            default:
                return;
        }

        static bool const present = sSpellMgr->GetSpellInfo(SPELL_ETY_ROGUE_POISED_BUFF) && sSpellMgr->GetSpellInfo(SPELL_ETY_DRUID_POISED_BUFF);
        if (!present)
            return;

        bool const poised = player->IsAlive() && !player->IsInCombat() && player->GetPowerType() == POWER_ENERGY
            && player->GetPower(POWER_ENERGY) >= player->GetMaxPower(POWER_ENERGY) && player->HasAura(talent);
        if (poised == player->HasAura(buff))
            return;

        if (poised)
            player->CastSpell(player, buff, true);
        else
            player->RemoveAurasDueToSpell(buff);
    }
};

enum EternityVictorious
{
    SPELL_ETY_WARR_VICTORY_RUSH   = 402927,
    SPELL_ETY_WARR_VICTORIOUS     = 402975
};

// 402975 - Victorious
// Victory Rush (402927): "Only useable within $402975d after you kill a non-trivial enemy." Forever's data has no
// spell that applies Victorious, so the kill itself does, for a warrior who knows Victory Rush.
class eternity_victorious_player : public PlayerScript
{
public:
    eternity_victorious_player() : PlayerScript("eternity_victorious_player") { }

    void OnCreatureKill(Player* killer, Creature* killed) override
    {
        Reward(killer, killed);
    }

    void OnPVPKill(Player* killer, Player* killed) override
    {
        Reward(killer, killed);
    }

private:
    static void Reward(Player* killer, Unit* killed)
    {
        if (!EternityRules::ForeverClasses() || !killer || killer == killed || killer->GetClass() != CLASS_WARRIOR)
            return;

        static bool const present = sSpellMgr->GetSpellInfo(SPELL_ETY_WARR_VICTORY_RUSH) && sSpellMgr->GetSpellInfo(SPELL_ETY_WARR_VICTORIOUS);
        if (!present || !killer->IsAlive() || !killer->HasSpell(SPELL_ETY_WARR_VICTORY_RUSH) || !killer->isHonorOrXPTarget(killed))
            return;

        killer->CastSpell(killer, SPELL_ETY_WARR_VICTORIOUS, true);
    }
};

void AddSC_eternity_shared_spell_scripts()
{
    new eternity_poised_player();
    new eternity_victorious_player();
}
