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

// Balin's Tomb heroes (Battlegrounds/Zones/BattlegroundBLTHero.h): the hero
// units of the start chamber and AI companions (npc_blt_hero, creatures
// 924200-924220), every hero ability spell (spell_blt_hero_ability, 95000+),
// "-repick" and the CENTURION_Balin addon's requests (CCGAMEREQ BLT:...).

#include "AddonRequestRoutes.h"
#include "BattlegroundBLTHero.h"
#include "Player.h"
#include "ScriptMgr.h"
#include "ScriptedCreature.h"
#include "ScriptedGossip.h"
#include "SpellInfo.h"
#include "SpellScript.h"

// A hero unit: clicked in the start chamber (once for its info board, twice to
// pick it), or a companion fighting beside the party (the layer drives its
// abilities and movement; the AI swings).
struct npc_blt_hero : public ScriptedAI
{
    npc_blt_hero(Creature* creature) : ScriptedAI(creature) { }

    bool OnGossipHello(Player* player) override
    {
        if (BltHeroLayer* layer = BltHero::GetLayer(me))
            layer->HandleUnitClick(player, me);
        CloseGossipMenuFor(player);
        return true;
    }

    void UpdateAI(uint32 /*diff*/) override
    {
        if (!UpdateVictim())
            return;
        DoMeleeAttackIfReady();
    }
};

// Every hero ability level, Learn Hero Skill and Attack: the layer does what
// the WC3 ability does, at that level's numbers.
class spell_blt_hero_ability : public SpellScript
{
    PrepareSpellScript(spell_blt_hero_ability);

    void HandleAfterCast()
    {
        Unit* caster = GetCaster();
        BltHeroLayer* layer = caster ? BltHero::GetLayer(caster) : nullptr;
        if (!layer)
            return;
        Position dest;
        Position const* destPtr = nullptr;
        if (WorldLocation const* loc = GetExplTargetDest())
        {
            dest = *loc;
            destPtr = &dest;
        }
        layer->OnAbilityCast(caster, GetSpellInfo()->Id, GetExplTargetUnit(), destPtr);
    }

    void Register() override
    {
        AfterCast += SpellCastFn(spell_blt_hero_ability::HandleAfterCast);
    }
};

class balin_heroes_chat : public PlayerScript
{
public:
    balin_heroes_chat() : PlayerScript("balin_heroes_chat") { }

    void OnChat(Player* player, uint32 /*type*/, uint32 /*lang*/, std::string& msg) override
    {
        if (msg != "-repick")
            return;
        if (BltHeroLayer* layer = BltHero::GetLayer(player))
            layer->Repick(player);
    }
};

namespace
{
    void HandleBalinRequest(Player* sender, std::string_view argument)
    {
        if (BltHeroLayer* layer = BltHero::GetLayer(sender))
            layer->HandleRequest(sender, argument);
    }
}

void AddSC_balin_heroes()
{
    RegisterCreatureAI(npc_blt_hero);
    RegisterSpellScript(spell_blt_hero_ability);
    new balin_heroes_chat();
    AddonRequestRoutes::Register("BLT", HandleBalinRequest);
}
