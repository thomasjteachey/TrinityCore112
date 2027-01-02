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

#include "custom_troupe.h"
#include "custom_barracks_hardcore.h"
#include "custom_nemesis.h"
#include "custom_tales.h"
#include "../Playerbot/Pve/PlayerbotPveManager.h"
#include "CellImpl.h"
#include "Log.h"
#include "Map.h"
#include "Miscellaneous/Hirelings.h"
#include "MapReference.h"
#include "ObjectAccessor.h"
#include "Miscellaneous/PairStance.h"
#include "Player.h"
#include "Random.h"
#include "Timer.h"
#include "WorldSession.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <unordered_map>

namespace
{
    using playerbot::PveManager;
    using PairStance::Stance;

    constexpr float PEACE_YARDS = 220.0f;
    constexpr uint32 PEACE_AFTER_MS = 2 * MINUTE * IN_MILLISECONDS;

    struct Borrowed
    {
        std::set<uint64> People;        // it is at peace with
        uint32 Until = 0;               // given back, and at peace until then; 0: still borrowed
    };

    std::unordered_map<uint64, Borrowed> _borrowed;
    uint32 _ticked = 0;

    void LeaveAlone(Player* bot, bool apply)
    {
        if (bot->IsImmuneToNPC() != apply)
            bot->SetImmuneToNPC(apply);
        for (Unit* controlled : bot->m_Controlled)
            if (controlled && controlled->IsImmuneToNPC() != apply)
                controlled->SetImmuneToNPC(apply);
    }

    void EndPeace(uint64 bot, Borrowed& one)
    {
        for (uint64 person : one.People)
            PairStance::Clear(ObjectGuid(bot), ObjectGuid(person));
        one.People.clear();
    }

    void KeepPeace(Player* bot, Borrowed& one)
    {
        Map* map = bot->FindMap();
        if (!map)
            return;

        for (auto const& reference : map->GetPlayers())
            if (Player* person = reference.GetSource(); person && Troupe::IsPerson(person) && bot->IsWithinDist(person, PEACE_YARDS, false)
                && one.People.insert(person->GetGUID().GetRawValue()).second)
                PairStance::Set(bot->GetGUID(), person->GetGUID(), Stance::Peace);
    }

    bool InOpenWorld(Player const* player)
    {
        Map const* map = player->FindMap();
        return map && !map->Instanceable() && !player->pvpInfo.IsInFFAPvPAreaByMap;
    }

    bool IsFree(Player* bot)
    {
        if (!bot || !bot->IsInWorld() || !BarracksHardcore::IsPlayerbot(bot) || !bot->IsAlive() || bot->IsInCombat() || bot->IsInFlight() || bot->InBattleground()
            || bot->InBattlegroundQueue() || bot->GetGroup() || bot->duel || bot->IsBeingTeleported() || bot->GetVehicle() || !InOpenWorld(bot))
            return false;

        WorldSession const* session = bot->GetSession();
        ObjectGuid const guid = bot->GetGUID();
        return session && !session->IsTransientPlayerSession() && !_borrowed.count(guid.GetRawValue()) && !Tales::IsInTale(guid) && !PveManager::IsPvpOnlyBot(bot)
            && !PveManager::IsSpokenFor(bot) && !Hirelings::IsHireling(bot) && !Nemesis::IsHunting(guid) && !Nemesis::IsWarchief(guid)
            // In a shape of its own already, a tale's costume it may be.
            && bot->GetDisplayId() == bot->GetNativeDisplayId();
    }
}

namespace Troupe
{
    bool IsPerson(Player const* player)
    {
        if (!player || player->IsGameMaster() || BarracksHardcore::IsPlayerbot(player))
            return false;

        WorldSession const* session = player->GetSession();
        return session && !session->IsTransientPlayerSession() && !session->IsVirtualSession();
    }

    bool IsSeen(Player const* person)
    {
        return person->IsInWorld() && person->IsVisible() && !person->IsSpectator() && !person->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_GHOST) && !person->HasStealthAura()
            && !person->HasInvisibilityAura();
    }

    bool IsAtEase(Player* person)
    {
        return person && person->IsInWorld() && IsPerson(person) && person->IsAlive() && !person->IsInFlight() && !person->IsBeingTeleported() && !person->duel
            && !person->InBattleground() && !person->isAFK() && !person->GetVehicle() && InOpenWorld(person) && !BarracksHardcore::IsInGurubashiArena(person);
    }

    bool TaleNear(Player const* person, float yards)
    {
        if (Map const* map = person->FindMap())
            for (auto const& reference : map->GetPlayers())
                if (Player const* other = reference.GetSource(); other && Tales::IsInTale(other->GetGUID()) && other->IsWithinDist(person, yards, false))
                    return true;

        return false;
    }

    std::vector<ObjectGuid> Borrow(Player* person, size_t least, size_t most, ObjectGuid first)
    {
        struct Candidate
        {
            Player* Bot;
            float Rank;
        };
        std::vector<Candidate> found;
        if (PairStance::IsEnabled())
            for (auto const& [guid, bot] : ObjectAccessor::GetPlayers())
            {
                if (!IsFree(bot) || bot->GetTeam() != person->GetTeam())
                    continue;

                float const away = bot->GetMapId() == person->GetMapId() ? bot->GetExactDist2d(person) : 100000.0f;
                // Nobody vanishes from under somebody's nose, and nobody who is in sight walks off to become somebody else.
                if (away < 90.0f || (away >= 250.0f && PveManager::AnyPersonWithin(bot, 200.0f)))
                    continue;

                found.push_back({ bot, std::abs(float(bot->GetLevel()) - float(person->GetLevel())) + frand(0.0f, 12.0f) - (guid == first ? 1000.0f : 0.0f) });
            }

        std::vector<ObjectGuid> cast;
        if (found.size() < least)
            return cast;

        std::sort(found.begin(), found.end(), [](Candidate const& a, Candidate const& b) { return a.Rank < b.Rank; });
        for (size_t i = 0; i < std::min(most, found.size()); ++i)
        {
            Player* bot = found[i].Bot;
            _borrowed[bot->GetGUID().GetRawValue()] = Borrowed();
            PveManager::SetNoticeHeld(bot->GetGUID(), true);
            LeaveAlone(bot, true);
            cast.push_back(bot->GetGUID());
        }
        return cast;
    }

    bool IsBorrowed(ObjectGuid bot)
    {
        auto const itr = _borrowed.find(bot.GetRawValue());
        return itr != _borrowed.end() && !itr->second.Until;
    }

    void Return(ObjectGuid guid, bool fights)
    {
        auto const itr = _borrowed.find(guid.GetRawValue());
        if (itr == _borrowed.end() || itr->second.Until)
            return;

        PveManager::ClearNoticeErrand(guid);
        PveManager::SetNoticeHeld(guid, false);
        if (Player* bot = Find(guid))
        {
            LeaveAlone(bot, false);
            bot->SetUInt32Value(UNIT_NPC_EMOTESTATE, 0);
            if (bot->IsAlive() && !bot->IsStandState())
                bot->SetStandState(UNIT_STAND_STATE_STAND);
        }
        if (fights)
            EndPeace(guid.GetRawValue(), itr->second);
        itr->second.Until = std::max<uint32>(getMSTime() + (fights ? 0 : PEACE_AFTER_MS), 1);
    }

    Player* Find(ObjectGuid guid)
    {
        Player* player = ObjectAccessor::FindConnectedPlayer(guid);
        return player && player->IsInWorld() && !player->IsBeingTeleportedFar() ? player : nullptr;
    }

    bool IsWell(ObjectGuid guid)
    {
        Player* bot = ObjectAccessor::FindConnectedPlayer(guid);
        return bot && (bot->IsBeingTeleported() || (bot->IsInWorld() && bot->IsAlive() && !bot->IsInCombat()));
    }

    void Say(Player* bot, std::string const& text)
    {
        if (!bot || !bot->IsInWorld() || !bot->IsAlive() || text.empty())
            return;

        bot->Say(text, LANG_UNIVERSAL);
        if (!bot->isMoving() && bot->IsStandState() && !bot->GetUInt32Value(UNIT_NPC_EMOTESTATE))
            bot->HandleEmoteCommand(text.back() == '?' ? EMOTE_ONESHOT_QUESTION : text.back() == '!' ? EMOTE_ONESHOT_EXCLAMATION : EMOTE_ONESHOT_TALK);
        TC_LOG_INFO("scripts.troupe", "{}: {}", bot->GetName(), text);
    }

    void Gesture(Player* bot, uint32 emote)
    {
        if (bot && bot->IsInWorld() && bot->IsAlive())
            bot->HandleEmoteCommand(Emote(emote));
    }

    void Send(ObjectGuid bot, float x, float y, float z, float o, bool walk, float reach)
    {
        PveManager::SceneOrder order;
        order.X = x;
        order.Y = y;
        order.Z = z;
        order.O = Position::NormalizeOrientation(o);
        order.Walk = walk;
        order.Reach = reach;
        PveManager::SetSceneErrand(bot, order);
    }

    bool IsThere(ObjectGuid bot)
    {
        return PveManager::IsNoticeErrandArrived(bot);
    }

    void ReturnAll()
    {
        std::vector<uint64> all;
        for (auto const& [guid, one] : _borrowed)
            all.push_back(guid);
        for (uint64 guid : all)
            Return(ObjectGuid(guid));
    }

    void Tick()
    {
        uint32 const now = getMSTime();
        if (_borrowed.empty() || now - _ticked < IN_MILLISECONDS)
            return;

        _ticked = now;
        for (auto itr = _borrowed.begin(); itr != _borrowed.end();)
        {
            auto& [guid, one] = *itr;
            Player* bot = Find(ObjectGuid(guid));
            if (one.Until && (int32(now - one.Until) >= 0 || !bot || !bot->IsAlive()))
            {
                EndPeace(guid, one);
                itr = _borrowed.erase(itr);
                continue;
            }
            if (bot && bot->IsAlive())
            {
                if (!one.Until)
                    LeaveAlone(bot, true);      // its pet may have come back
                if (!bot->IsInCombat())
                    KeepPeace(bot, one);
            }
            ++itr;
        }
        PairStance::Update();
    }
}
