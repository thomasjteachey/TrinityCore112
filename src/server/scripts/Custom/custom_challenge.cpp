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

#include "custom_challenge.h"

#include "Battleground.h"
#include "BattlegroundMgr.h"
#include "BattlegroundQueue.h"
#include "Chat.h"
#include "DBCStores.h"
#include "GameTime.h"
#include "Log.h"
#include "ObjectAccessor.h"
#include "Opcodes.h"
#include "Player.h"
#include "Playerbot/Pvp/PlayerbotObcClone.h"
#include "Random.h"
#include "SharedDefines.h"
#include "WorldPacket.h"
#include "WorldSession.h"

#include <algorithm>
#include <list>

namespace
{
    using playerbot::PlayerbotObcCloneManager;

    // How long a place is kept for somebody who was sent a summons.
    constexpr uint32 kSeatMs = 40 * IN_MILLISECONDS;
    // Nobody has arrived by now, so nobody will.
    constexpr uint32 kArriveMs = 2 * MINUTE * IN_MILLISECONDS;

    struct Seat
    {
        ObjectGuid Person;
        uint32 Until = 0;
        bool Open = true;
    };

    struct Match
    {
        Challenge::Terms What;
        uint32 Instance = 0;
        BattlegroundTypeId Type = BATTLEGROUND_TYPE_NONE;
        uint32 Team = ALLIANCE;             // theirs; the crew has the other
        uint32 Since = 0;
        std::vector<Seat> Seats;
        size_t NextAlly = 0;
        bool Filled = false;
    };
    std::list<Match> g_matches;

    uint32 OtherTeam(uint32 team)
    {
        return team == ALLIANCE ? HORDE : ALLIANCE;
    }

    PvPDifficultyEntry const* BracketFor(BattlegroundTypeId type, Player const* player)
    {
        Battleground const* model = sBattlegroundMgr->GetBattlegroundTemplate(type);
        return model ? GetBattlegroundBracketByLevel(model->GetMapId(), player->GetLevel()) : nullptr;
    }

    void LeaveQueue(Player* player, BattlegroundQueueTypeId queueType)
    {
        uint32 const slot = player->GetBattlegroundQueueIndex(queueType);
        if (slot >= PLAYER_MAX_BATTLEGROUND_QUEUES)
            return;
        player->RemoveBattlegroundQueueId(queueType);
        sBattlegroundMgr->GetBattlegroundQueue(queueType).RemovePlayer(player->GetGUID(), true);
        WorldPacket status;
        sBattlegroundMgr->BuildBattlegroundStatusPacket(&status, nullptr, slot, STATUS_NONE, 0, 0, 0, 0);
        player->SendDirectMessage(&status);
    }

    bool MayGoIn(Player const* player)
    {
        return player && player->IsInWorld() && !player->IsBeingTeleported() && !player->InBattleground() &&
            !player->IsInCustomGameLobby() && !player->IsSpectator();
    }

    bool SendIn(Player* player, Battleground* bg, uint32 team)
    {
        if (!MayGoIn(player))
            return false;

        // Waiting for the same thing already, or for as much as anybody can.
        BattlegroundQueueTypeId const queueType = BattlegroundMgr::BGQueueTypeId(bg->GetTypeID(), bg->GetArenaType());
        LeaveQueue(player, queueType);
        if (!player->HasFreeBattlegroundQueueId())
            LeaveQueue(player, player->GetBattlegroundQueueTypeId(0));
        uint32 const slot = player->AddBattlegroundQueueId(queueType);
        if (slot >= PLAYER_MAX_BATTLEGROUND_QUEUES)
            return false;

        player->SetBattlegroundEntryPoint();
        if (!player->IsAlive())
        {
            player->ResurrectPlayer(1.0f);
            player->SpawnCorpseBones();
        }
        player->FinishTaxiFlight();
        player->CombatStopWithPets(true);

        // The order of an ordinary port: the side's colours before the map.
        player->SetInviteForBattlegroundQueueType(queueType, bg->GetInstanceID());
        player->SetFactionForRace(team == HORDE ? RACE_BLOODELF : RACE_HUMAN);
        player->SetBGTeam(team);
        player->SetBattlegroundId(bg->GetInstanceID(), bg->GetTypeID(), slot, true, false, Battleground::GetTeamIndexByTeamId(team));
        bg->IncreaseInvitedCount(team);

        WorldPacket status;
        sBattlegroundMgr->BuildBattlegroundStatusPacket(&status, bg, slot, STATUS_WAIT_JOIN, 0, 0, bg->GetArenaType(), team);
        player->SendDirectMessage(&status);
        sBattlegroundMgr->SendToBattleground(player, bg->GetInstanceID(), bg->GetTypeID());
        return true;
    }

    void Summon(Player* player, Player const* caller, std::string const& where)
    {
        WorldPacket data(SMSG_SUMMON_REQUEST, 8 + 4 + 4);
        data << uint64(caller->GetGUID());
        data << uint32(caller->GetZoneId());
        data << uint32(kSeatMs);
        player->SendDirectMessage(&data);
        ChatHandler(player->GetSession()).PSendSysMessage(
            "%s has been challenged to a match in %s. Accept the summons to fight beside them.", caller->GetName().c_str(), where.c_str());
    }

    // One place on their side, to whichever bot is next.
    void PlaceAlly(Match& match, Battleground* bg)
    {
        // Counts one place as settled, whether anybody comes of it or not.
        if (match.NextAlly < match.What.Allies.size())
            PlayerbotObcCloneManager::QueueCustomGameClone(match.What.Allies[match.NextAlly++], nullptr, bg, match.Team, "");
        else
            bg->ResolveCustomGamePendingClone();
    }

    // Nobody came. Without anybody invited it goes away by itself.
    void CallOff(Match const& match, Battleground* bg)
    {
        TC_LOG_INFO("scripts.tales", "The match in {} (instance {}) is called off: nobody arrived.", match.What.Where, match.Instance);
        bg->SetCustomGamePendingCloneCount(0);
        for (uint32 team : { ALLIANCE, HORDE })
            while (bg->GetInvitedCount(team))
                bg->DecreaseInvitedCount(team);
    }

    // True once there is nothing left to do for it.
    bool Run(Match& match, uint32 now)
    {
        Battleground* bg = sBattlegroundMgr->GetBattleground(match.Instance, match.Type);
        if (!bg || bg->GetStatus() == STATUS_NONE)
            return true;

        if (bg->GetStatus() == STATUS_WAIT_LEAVE)
        {
            PvPTeamId const ours = match.Team == ALLIANCE ? PVP_TEAM_ALLIANCE : PVP_TEAM_HORDE;
            bool const draw = bg->GetWinner() != PVP_TEAM_ALLIANCE && bg->GetWinner() != PVP_TEAM_HORDE;
            bool const won = !draw && bg->GetWinner() == ours;
            Player* caller = ObjectAccessor::FindConnectedPlayer(match.What.Caller);
            TC_LOG_INFO("scripts.tales", "The match in {} (instance {}) is over: {}.", match.What.Where, match.Instance,
                draw ? "a draw" : won ? "they won it" : "the crew won it");
            if (caller && !draw && match.What.Over)
                match.What.Over(caller, won);
            return true;
        }

        if (!match.Filled && bg->FindBgMap())
        {
            match.Filled = true;
            for (ObjectGuid guid : match.What.Crew)
            {
                // One of them has gone home since: somebody stands in.
                std::vector<ObjectGuid>& spare = match.What.Allies;
                if (!ObjectAccessor::FindConnectedPlayer(guid) && !spare.empty())
                {
                    guid = spare.back();
                    spare.pop_back();
                }
                PlayerbotObcCloneManager::QueueCustomGameClone(guid, nullptr, bg, OtherTeam(match.Team), "");
            }
            size_t const people = 1 + match.What.Beside.size() + match.Seats.size();
            for (size_t taken = people; taken < match.What.Crew.size(); ++taken)
                PlaceAlly(match, bg);
        }

        for (Seat& seat : match.Seats)
            if (match.Filled && seat.Open && now >= seat.Until)
            {
                seat.Open = false;
                PlaceAlly(match, bg);
            }

        if (!match.Filled && now - match.Since > kArriveMs)
        {
            CallOff(match, bg);
            return true;
        }
        return false;
    }
}

namespace Challenge
{
    uint32 PickPlace(Player const* caller, bool arena, std::vector<uint32> const& battlegrounds, uint32 perSide)
    {
        std::vector<uint32> open;
        auto const consider = [&](BattlegroundTypeId type)
        {
            Battleground const* model = sBattlegroundMgr->GetBattlegroundTemplate(type);
            if (!model || model->isArena() != arena || !BracketFor(type, caller))
                return;
            if (!arena && (caller->GetLevel() < model->GetMinLevel() || caller->GetLevel() > model->GetMaxLevel() ||
                perSide > model->GetMaxPlayersPerTeam()))
                return;
            open.push_back(uint32(type));
        };
        if (arena)
            for (BattlegroundTypeId const type : sBattlegroundMgr->GetRandomPoolMembers(BATTLEGROUND_AA))
                consider(type);
        else
            for (uint32 const type : battlegrounds)
                consider(BattlegroundTypeId(type));
        return open.empty() ? 0 : open[urand(0, uint32(open.size()) - 1)];
    }

    std::string NameOf(uint32 type)
    {
        Battleground const* model = sBattlegroundMgr->GetBattlegroundTemplate(BattlegroundTypeId(type));
        std::string name = model ? model->GetName() : "";
        if (size_t const note = name.find(" ("); note != std::string::npos)
            name.resize(note);
        if (name.rfind("The ", 0) == 0)
            name[0] = 't';
        return name;
    }

    bool Start(Terms terms)
    {
        Player* caller = ObjectAccessor::FindConnectedPlayer(terms.Caller);
        BattlegroundTypeId const type = BattlegroundTypeId(terms.Type);
        size_t const perSide = terms.Crew.size();
        if (!MayGoIn(caller) || !perSide)
            return false;
        PvPDifficultyEntry const* bracket = BracketFor(type, caller);
        Battleground const* model = sBattlegroundMgr->GetBattlegroundTemplate(type);
        if (!bracket || !model)
            return false;

        uint8 const arenaType = !model->isArena() ? 0 : perSide <= 2 ? ARENA_TYPE_2v2 : perSide == 3 ? ARENA_TYPE_3v3
            : perSide == 4 ? ARENA_TYPE_4v4 : ARENA_TYPE_5v5;
        Battleground* bg = sBattlegroundMgr->CreateNewBattleground(type, bracket, arenaType, false, true);
        if (!bg)
            return false;

        Match& match = g_matches.emplace_back();
        match.What = std::move(terms);
        match.Instance = bg->GetInstanceID();
        match.Type = bg->GetTypeID();
        match.Team = caller->GetTeam() == HORDE ? HORDE : ALLIANCE;
        match.Since = GameTime::GetGameTimeMS();

        BattlegroundCustomRules rules;
        rules.TournamentRules = false;
        bg->ConfigureCustomGame(rules);
        bg->SetStakes(match.What.Stakes);
        bg->SetCustomGameBotOnlyPreparation(false);
        bg->SetMaxPlayersPerTeam(uint32(perSide));
        bg->SetMaxPlayers(uint32(perSide) * 2);
        bg->SetMinPlayersPerTeam(0);
        bg->SetMinPlayers(0);

        // Every place but the caller's own and those of whoever goes in now is
        // still to be filled, and nothing starts before it is.
        std::vector<ObjectGuid>& beside = match.What.Beside;
        beside.erase(std::remove_if(beside.begin(), beside.end(), [](ObjectGuid guid)
        {
            return !MayGoIn(ObjectAccessor::FindConnectedPlayer(guid));
        }), beside.end());
        if (beside.size() > perSide - 1)
            beside.resize(perSide - 1);
        for (ObjectGuid const guid : match.What.Called)
            if (Player* player = ObjectAccessor::FindConnectedPlayer(guid); MayGoIn(player) && 1 + beside.size() + match.Seats.size() < perSide)
            {
                Seat seat;
                seat.Person = guid;
                seat.Until = match.Since + kSeatMs;
                match.Seats.push_back(seat);
                Summon(player, caller, match.What.Where);
            }
        bg->SetCustomGamePendingCloneCount(uint32(perSide * 2 - 1 - beside.size()));
        bg->StartBattleground();

        TC_LOG_INFO("scripts.tales", "{} is off to a match in {} (instance {}): {} against {}, {} of their party beside them, {} sent for, {} bots.",
            caller->GetName(), match.What.Where, match.Instance, perSide, perSide, beside.size(), match.Seats.size(), match.What.Allies.size());

        if (!SendIn(caller, bg, match.Team))
        {
            CallOff(match, bg);
            g_matches.pop_back();
            return false;
        }
        for (ObjectGuid const guid : beside)
            if (!SendIn(ObjectAccessor::FindConnectedPlayer(guid), bg, match.Team))
            {
                // Their place goes to a bot like anybody's who did not come.
                bg->SetCustomGamePendingCloneCount(bg->GetCustomGamePendingCloneCount() + 1);
                Seat seat;
                seat.Person = guid;
                match.Seats.push_back(seat);
            }
        beside.erase(std::remove_if(beside.begin(), beside.end(), [&match](ObjectGuid guid)
        {
            return std::any_of(match.Seats.begin(), match.Seats.end(), [guid](Seat const& seat) { return seat.Person == guid; });
        }), beside.end());
        return true;
    }

    void Update()
    {
        uint32 const now = GameTime::GetGameTimeMS();
        g_matches.remove_if([now](Match& match) { return Run(match, now); });
    }

    bool IsIn(Player const* player)
    {
        Battleground const* bg = player && player->InBattleground() ? player->GetBattleground() : nullptr;
        return bg && bg->HasStakes();
    }

    bool OnSummonAnswer(Player* invited, ObjectGuid summoner, bool agree)
    {
        if (!invited)
            return false;
        for (Match& match : g_matches)
            if (summoner.IsEmpty() || match.What.Caller == summoner)
                for (Seat& seat : match.Seats)
                    if (seat.Person == invited->GetGUID())
                    {
                        // Too late, or answered before: still no summons of anybody else's.
                        if (!seat.Open)
                            return true;
                        Battleground* bg = sBattlegroundMgr->GetBattleground(match.Instance, match.Type);
                        if (agree && bg && bg->GetStatus() == STATUS_WAIT_JOIN && SendIn(invited, bg, match.Team))
                        {
                            seat.Open = false;
                            bg->ResolveCustomGamePendingClone();
                        }
                        else
                            seat.Until = 0;
                        return true;
                    }
        return false;
    }
}
