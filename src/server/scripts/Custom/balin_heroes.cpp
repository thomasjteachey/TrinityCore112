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
// "-repick" and the CENTURION_Balin addon's requests (CCGAMEREQ BLT:...), and
// .balin to start a run without a lobby and look into it.

#include "AddonRequestRoutes.h"
#include "BattlegroundBLT.h"
#include "BattlegroundBLTHero.h"
#include "BattlegroundMgr.h"
#include "Chat.h"
#include "ChatCommand.h"
#include "DBCStores.h"
#include "Map.h"
#include "Player.h"
#include "RBAC.h"
#include "ScriptMgr.h"
#include "ScriptedCreature.h"
#include "ScriptedGossip.h"
#include "SpellInfo.h"
#include "SpellScript.h"
#include "WorldPacket.h"
#include "WorldSession.h"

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

// .balin: every one takes the player it is about, so it works from the console.
class balin_commandscript : public CommandScript
{
public:
    using PlayerIdentifier = Trinity::ChatCommands::PlayerIdentifier;

    balin_commandscript() : CommandScript("balin_commandscript") { }

    Trinity::ChatCommands::ChatCommandTable GetCommands() const override
    {
        using namespace Trinity::ChatCommands;
        static ChatCommandTable balinTable =
        {
            { "start", HandleStart, rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "state", HandleState, rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "fog",   HandleFog,   rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "hurry", HandleHurry, rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "ask",   HandleAsk,   rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "level", HandleLevel, rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "go",    HandleGo,    rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "kill",  HandleKill,  rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "safe",  HandleSafe,  rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "deathless", HandleDeathless, rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "open",  HandleOpen,  rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
        };
        static ChatCommandTable commandTable =
        {
            { "balin", balinTable },
        };
        return commandTable;
    }

    static BattlegroundBLT* Find(ChatHandler* handler, PlayerIdentifier const& who, Player*& player)
    {
        player = who.GetConnectedPlayer();
        Battleground* bg = player && player->IsInWorld() ? player->GetBattleground() : nullptr;
        if (bg && bg->GetTypeID() == BATTLEGROUND_BLT)
            return static_cast<BattlegroundBLT*>(bg);
        handler->SendSysMessage(player ? "That player is not in Balin's Tomb." : "That player is not online.");
        return nullptr;
    }

    // One player and the companions, the way the custom game lobby starts it.
    static bool HandleStart(ChatHandler* handler, PlayerIdentifier who)
    {
        Player* player = who.GetConnectedPlayer();
        if (!player || player->InBattleground() || player->InBattlegroundQueue() || player->IsBeingTeleported() || !player->IsAlive())
        {
            handler->SendSysMessage("That player cannot join a run now.");
            return true;
        }
        Battleground* bgTemplate = sBattlegroundMgr->GetBattlegroundTemplate(BATTLEGROUND_BLT);
        PvPDifficultyEntry const* bracket = bgTemplate ? GetBattlegroundBracketByLevel(bgTemplate->GetMapId(), player->GetLevel()) : nullptr;
        if (bgTemplate && !bracket)
            bracket = GetBattlegroundBracketById(bgTemplate->GetMapId(), BG_BRACKET_ID_FIRST);
        Battleground* bg = bracket ? sBattlegroundMgr->CreateNewBattleground(BATTLEGROUND_BLT, bracket, 0, false, true) : nullptr;
        if (!bg)
        {
            handler->SendSysMessage("The battleground could not be created.");
            return true;
        }
        BattlegroundQueueTypeId const queueType = BattlegroundMgr::BGQueueTypeId(bg->GetTypeID(), bg->GetArenaType());
        uint32 const queueSlot = player->AddBattlegroundQueueId(queueType);
        if (queueSlot >= PLAYER_MAX_BATTLEGROUND_QUEUES)
        {
            handler->SendSysMessage("That player has no free battleground slot.");
            return true;
        }
        bg->ConfigureCustomGame(BattlegroundCustomRules());
        bg->SetMinPlayersPerTeam(0);
        bg->SetMinPlayers(0);
        bg->StartBattleground();
        player->SetBattlegroundEntryPoint();
        player->SetInviteForBattlegroundQueueType(queueType, bg->GetInstanceID());
        player->SetFactionForRace(RACE_HUMAN);
        player->SetBGTeam(ALLIANCE);
        player->SetBattlegroundId(bg->GetInstanceID(), bg->GetTypeID(), queueSlot, true, false, TEAM_ALLIANCE);
        bg->IncreaseInvitedCount(ALLIANCE);
        WorldPacket status;
        sBattlegroundMgr->BuildBattlegroundStatusPacket(&status, bg, queueSlot, STATUS_WAIT_JOIN, 0, 0, bg->GetArenaType(), ALLIANCE);
        player->SendDirectMessage(&status);
        sBattlegroundMgr->SendToBattleground(player, bg->GetInstanceID(), bg->GetTypeID());
        handler->PSendSysMessage("Balin's Tomb %u started for %s.", bg->GetInstanceID(), player->GetName().c_str());
        return true;
    }

    static bool HandleState(ChatHandler* handler, PlayerIdentifier who)
    {
        Player* player = nullptr;
        if (BattlegroundBLT* bg = Find(handler, who, player))
            for (std::string const& line : bg->Describe(player))
                handler->SendSysMessage(line);
        return true;
    }

    // What the party sees and knows around the player, a letter a cell.
    static bool HandleFog(ChatHandler* handler, PlayerIdentifier who)
    {
        Player* player = nullptr;
        if (BattlegroundBLT* bg = Find(handler, who, player))
            for (std::string const& line : bg->GetFog()->Draw(player->GetPosition()))
                handler->SendSysMessage(line);
        return true;
    }

    // The run's own clock (or the wait for the doors) jumps so many seconds.
    static bool HandleHurry(ChatHandler* handler, PlayerIdentifier who, uint32 seconds)
    {
        Player* player = nullptr;
        if (BattlegroundBLT* bg = Find(handler, who, player))
        {
            bg->Hurry(seconds);
            handler->SendSysMessage("Hurried.");
        }
        return true;
    }

    // What the player's window would ask: PICK:<code>, LEARN:<slot>, BUY:<item>...
    static bool HandleAsk(ChatHandler* handler, PlayerIdentifier who, Trinity::ChatCommands::Tail request)
    {
        Player* player = nullptr;
        if (BattlegroundBLT* bg = Find(handler, who, player))
        {
            bg->GetHeroLayer()->HandleRequest(player, request);
            handler->SendSysMessage("Asked.");
        }
        return true;
    }

    static bool HandleLevel(ChatHandler* handler, PlayerIdentifier who, uint8 level)
    {
        Player* player = nullptr;
        if (BattlegroundBLT* bg = Find(handler, who, player))
            handler->SendSysMessage(bg->GetHeroLayer()->RaiseTo(player, level) ? "Raised." : "That player has no hero.");
        return true;
    }

    static bool HandleGo(ChatHandler* handler, PlayerIdentifier who, float x, float y, Optional<float> o)
    {
        Player* player = nullptr;
        if (Find(handler, who, player))
        {
            float const z = player->GetMap()->GetHeight(player->GetPhaseMask(), x, y, MAX_HEIGHT);
            if (z <= INVALID_HEIGHT)
                handler->SendSysMessage("There is no ground there.");
            else
            {
                player->NearTeleportTo(x, y, z + 0.5f, o.value_or(player->GetOrientation()));
                handler->PSendSysMessage("There, at height %.1f.", z);
            }
        }
        return true;
    }

    static bool HandleKill(ChatHandler* handler, PlayerIdentifier who, float yards)
    {
        Player* player = nullptr;
        if (BattlegroundBLT* bg = Find(handler, who, player))
            handler->PSendSysMessage("%u killed.", bg->KillNear(player, yards));
        return true;
    }

    // One of the BLT_BARRIER_ gates, with everything its opening sets off.
    static bool HandleOpen(ChatHandler* handler, PlayerIdentifier who, uint8 gate)
    {
        Player* player = nullptr;
        if (BattlegroundBLT* bg = Find(handler, who, player))
            handler->SendSysMessage(bg->OpenGate(gate) ? "Opened." : "It is open already, or there is no such gate.");
        return true;
    }

    // A blow that would kill the player heals them instead, or no longer.
    static bool HandleDeathless(ChatHandler* handler, PlayerIdentifier who)
    {
        Player* player = nullptr;
        if (BattlegroundBLT* bg = Find(handler, who, player))
            handler->SendSysMessage(bg->GetHeroLayer()->ToggleDeathless(player) ? "Cannot die." : "Mortal again.");
        return true;
    }

    // The enemies leave the player alone, or no longer.
    static bool HandleSafe(ChatHandler* handler, PlayerIdentifier who)
    {
        Player* player = nullptr;
        if (Find(handler, who, player))
        {
            bool const safe = !player->HasUnitFlag(UNIT_FLAG_IMMUNE_TO_NPC);
            player->SetImmuneToNPC(safe);
            handler->SendSysMessage(safe ? "Left alone." : "Hunted again.");
        }
        return true;
    }
};

void AddSC_balin_heroes()
{
    RegisterCreatureAI(npc_blt_hero);
    RegisterSpellScript(spell_blt_hero_ability);
    new balin_heroes_chat();
    new balin_commandscript();
    AddonRequestRoutes::Register("BLT", HandleBalinRequest);
}
