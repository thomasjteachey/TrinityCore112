/*
 * Centurion: live fights on the screen over the Gurubashi Arena, see custom_arena_live.h.
 *
 * One scene at a time, on the addon channel behind CCGAME SCREEN: (custom_arena_screen.cpp sends the lines):
 *   SHOW:<scene>:<kind>:<map>:<zone>:<x>:<y>:<yards a step>:<left side>:<right side>:<title>
 *                                       kind 0 battleground, 1 arena, 2 duel, 3 a fight in the world
 *   CAST:<scene>:<n>,<side>,<class>,<name>;...      side 0 left, 1 right, 2 creature
 *   MOVE:<scene>:<seven letters for each who can be seen>
 *   SCORE:<scene>:<left>:<right>
 *   KILL:<scene>:<n of the killer>:<n of the dead>
 *   SAY:<scene>:<text>
 *   CUT:<scene>                         it is over and nothing follows yet
 *
 * The seven letters are digits to the base of 85, '#' for 0: who, x (two), y (two), which way he faces, and how he is:
 * health 0 to 20, 21 more with a flag in his hands, 42 more in combat. x and y count steps from half the range below
 * SHOW's x and y. That is at most 560 letters twice a second, in Alterac Valley, for each who watches.
 *
 * Nobody is shown who could not be seen there: who sneaks, is invisible or watches the match.
 */

#include "custom_arena_live.h"
#include "Battleground.h"
#include "BattlegroundMgr.h"
#include "CombatManager.h"
#include "Creature.h"
#include "DBCStores.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "Random.h"
#include "ScriptMgr.h"
#include "StringFormat.h"
#include "Timer.h"
#include "WorldSession.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>

namespace
{
    enum Kind : uint8
    {
        KIND_BATTLEGROUND,
        KIND_ARENA,
        KIND_DUEL,
        KIND_FIGHT
    };

    enum Side : uint8
    {
        SIDE_LEFT,
        SIDE_RIGHT,
        SIDE_CREATURE
    };

    constexpr uint32 BASE = 85;
    constexpr size_t MAX_ACTORS = 80;
    constexpr size_t LINE_BYTES = 800;
    constexpr uint32 SCENE_MS = 90 * IN_MILLISECONDS;           // then something else, if there is anything
    constexpr uint32 FIGHT_MS = 45 * IN_MILLISECONDS;
    constexpr uint32 LAST_LOOK_MS = 6 * IN_MILLISECONDS;        // who won, before the next scene
    constexpr uint32 SEARCH_MS = 3 * IN_MILLISECONDS;           // between two looks for something to show
    constexpr uint32 CALM_MS = 6 * IN_MILLISECONDS;             // without combat a fight is over
    constexpr float DUEL_YARDS = 60.0f;
    constexpr float FIGHT_YARDS = 70.0f;

    struct Actor
    {
        ObjectGuid Guid;
        Side Team = SIDE_LEFT;
        uint8 Class = 0;
        std::string Name;
    };

    struct Scene
    {
        uint32 Id = 0;              // 0: nothing is on
        Kind What = KIND_BATTLEGROUND;
        uint32 MapId = 0;
        uint32 Instance = 0;
        uint32 Zone = 0;
        BattlegroundTypeId Type = BATTLEGROUND_TYPE_NONE;
        ObjectGuid First;           // duel: the two; fight: the one in the middle
        ObjectGuid Second;
        float X = 0.0f;
        float Y = 0.0f;
        float Step = 0.5f;
        std::string Names[2];
        std::string Title;
        uint32 Since = 0;
        uint32 Calm = 0;            // since when nobody fights
        uint32 Over = 0;            // since when the result is known
        bool Scored = false;
        uint32 Score[2] = { };
        std::vector<Actor> Actors;
        std::unordered_map<ObjectGuid, uint8> Numbers;
    };

    struct Candidate
    {
        Kind What;
        Battleground* Match = nullptr;
        Player* First = nullptr;
        Player* Second = nullptr;
    };

    struct Event
    {
        bool Duel;
        ObjectGuid First;           // killer or winner
        ObjectGuid Second;
    };

    Scene _scene;
    uint32 _nextId = 1;
    uint32 _searched = 0;
    bool _skip = false;
    uint64 _last = 0;               // what was shown before, so that it does not come twice in a row

    // The map threads say who died. They look at _watched first and take the lock only when it is the scene's map.
    std::atomic<uint64> _watched = 0;
    std::mutex _eventLock;
    std::vector<Event> _events;

    uint64 Place(uint32 map, uint32 instance)
    {
        return uint64(map + 1) << 32 | instance;
    }

    std::string Clean(std::string_view name)
    {
        std::string clean;
        for (char c : name)
            if (uint8(c) >= 32 && c != '|' && c != ':' && c != ';' && c != ',')
                clean += c;

        return clean;
    }

    char Digit(uint32 value)
    {
        return char('#' + std::min(value, BASE - 1));
    }

    bool CanBeSeen(Player const* player)
    {
        return player->IsInWorld() && player->IsVisible() && !player->IsSpectator() && !player->HasStealthAura()
            && !player->HasInvisibilityAura();
    }

    bool HasFlag(Player const* player)
    {
        for (uint32 spell : { 23333u, 23335u, 34976u })
            if (player->HasAura(spell))
                return true;

        return false;
    }

    std::string ZoneName(uint32 zone)
    {
        AreaTableEntry const* area = sAreaTableStore.LookupEntry(zone);
        char const* name = area ? area->AreaName[LOCALE_enUS] : nullptr;
        return name && *name ? name : "the wilds";
    }

    // What somebody in the open world fights with that is worth a look, or nullptr.
    Unit* Opponent(Player const* player)
    {
        for (auto const& [guid, reference] : player->GetCombatManager().GetPvPCombatRefs())
        {
            Unit* other = reference->GetOther(player);
            if (other->IsAlive() && other->GetTypeId() == TYPEID_PLAYER && other->IsWithinDistInMap(player, FIGHT_YARDS) && CanBeSeen(other->ToPlayer()))
                return other;
        }

        for (auto const& [guid, reference] : player->GetCombatManager().GetPvECombatRefs())
        {
            Creature* other = reference->GetOther(player)->ToCreature();
            if (!other || !other->IsAlive() || !other->IsWithinDistInMap(player, FIGHT_YARDS))
                continue;

            uint32 const rank = other->GetCreatureTemplate()->rank;
            if (rank == CREATURE_ELITE_WORLDBOSS || rank == CREATURE_ELITE_RAREELITE || rank == CREATURE_ELITE_RARE)
                return other;
        }

        return nullptr;
    }

    uint64 Key(Candidate const& one)
    {
        return one.Match ? Place(one.Match->GetMapId(), one.Match->GetInstanceID()) : one.First->GetGUID().GetRawValue();
    }

    std::vector<Candidate> Search(uint32 screenMap, Position const& screen, float seenFrom)
    {
        std::vector<Candidate> found[4];
        for (uint32 type = 1; type < MAX_BATTLEGROUND_TYPE_ID; ++type)
        {
            BattlegroundContainer const* matches = sBattlegroundMgr->GetBattlegroundsByType(BattlegroundTypeId(type));
            if (!matches)
                continue;

            for (auto const& [instance, match] : *matches)
                if (match && match->GetStatus() == STATUS_IN_PROGRESS && !match->IsReplay() && match->GetPlayersSize() > 1 && match->FindBgMap())
                    found[match->isArena() ? KIND_ARENA : KIND_BATTLEGROUND].push_back({ match->isArena() ? KIND_ARENA : KIND_BATTLEGROUND, match });
        }

        {
            std::shared_lock<std::shared_mutex> lock(*HashMapHolder<Player>::GetLock());
            for (auto const& [guid, player] : ObjectAccessor::GetPlayers())
            {
                if (!player->IsInWorld() || !player->IsAlive() || player->GetMap()->Instanceable() || !CanBeSeen(player))
                    continue;

                // What happens in the arena itself they see without us.
                if (player->GetMapId() == screenMap && player->GetExactDist2d(screen) < seenFrom + FIGHT_YARDS)
                    continue;

                if (player->duel)
                {
                    if (player->duel->State == DUEL_STATE_IN_PROGRESS && player->duel->Initiator == player)
                        found[KIND_DUEL].push_back({ KIND_DUEL, nullptr, player, player->duel->Opponent });
                }
                else if (Opponent(player))
                    found[KIND_FIGHT].push_back({ KIND_FIGHT, nullptr, player });
            }
        }

        // First what kind, then which: one duel among thirty fights is not lost. Not the last one again if there is another.
        size_t all = 0;
        for (auto const& kind : found)
            all += kind.size();

        std::vector<Candidate> choice;
        std::vector<size_t> kinds;
        for (size_t kind = 0; kind < 4; ++kind)
        {
            if (all > 1)
                found[kind].erase(std::remove_if(found[kind].begin(), found[kind].end(), [](Candidate const& one) { return Key(one) == _last; }), found[kind].end());

            if (!found[kind].empty())
                kinds.push_back(kind);
        }

        if (!kinds.empty())
        {
            auto const& kind = found[kinds[urand(0, kinds.size() - 1)]];
            choice.push_back(kind[urand(0, kind.size() - 1)]);
        }

        return choice;
    }

    Battleground* Match()
    {
        Battleground* match = sBattlegroundMgr->GetBattleground(_scene.Instance, _scene.Type);
        return match && match->FindBgMap() && match->GetMapId() == _scene.MapId ? match : nullptr;
    }

    std::string ShowLine()
    {
        return Trinity::StringFormat("SHOW:{}:{}:{}:{}:{:.1f}:{:.1f}:{:.3f}:{}:{}:{}", _scene.Id, uint32(_scene.What), _scene.MapId, _scene.Zone,
            _scene.X, _scene.Y, _scene.Step, _scene.Names[0], _scene.Names[1], _scene.Title);
    }

    std::string ScoreLine()
    {
        return Trinity::StringFormat("SCORE:{}:{}:{}", _scene.Id, _scene.Score[0], _scene.Score[1]);
    }

    void CastLines(std::vector<std::string>& lines, size_t from)
    {
        std::string line;
        for (size_t i = from; i < _scene.Actors.size(); ++i)
        {
            Actor const& actor = _scene.Actors[i];
            line += Trinity::StringFormat("{},{},{},{};", i, uint32(actor.Team), uint32(actor.Class), actor.Name);
            if (line.size() > LINE_BYTES || i + 1 == _scene.Actors.size())
            {
                lines.push_back(Trinity::StringFormat("CAST:{}:{}", _scene.Id, line));
                line.clear();
            }
        }
    }

    // Everybody on the stage now, with the side he is on.
    std::vector<std::pair<Unit*, Side>> Stage(Battleground* match)
    {
        std::vector<std::pair<Unit*, Side>> units;
        if (match)
        {
            for (auto const& [guid, entry] : match->GetPlayers())
                if (Player* player = ObjectAccessor::FindPlayer(guid))
                    if (player->GetMapId() == _scene.MapId && player->GetInstanceId() == _scene.Instance && CanBeSeen(player))
                        units.emplace_back(player, player->GetBGTeam() == ALLIANCE ? SIDE_LEFT : SIDE_RIGHT);

            return units;
        }

        if (_scene.What == KIND_DUEL)
        {
            for (ObjectGuid guid : { _scene.First, _scene.Second })
                if (Player* player = ObjectAccessor::FindPlayer(guid))
                    if (player->GetMapId() == _scene.MapId && CanBeSeen(player))
                        units.emplace_back(player, guid == _scene.First ? SIDE_LEFT : SIDE_RIGHT);

            return units;
        }

        Player* middle = ObjectAccessor::FindPlayer(_scene.First);
        if (!middle || middle->GetMapId() != _scene.MapId)
            return units;

        units.emplace_back(middle, SIDE_LEFT);
        for (MapReference const& reference : middle->GetMap()->GetPlayers())
            if (Player* player = reference.GetSource())
                if (player != middle && player->IsWithinDist2d(_scene.X, _scene.Y, FIGHT_YARDS * 1.5f) && CanBeSeen(player))
                    units.emplace_back(player, middle->IsValidAttackTarget(player) ? SIDE_RIGHT : SIDE_LEFT);

        // The creatures that fight one of them.
        for (size_t i = units.size(); i--;)
            for (auto const& [guid, reference] : units[i].first->GetCombatManager().GetPvECombatRefs())
                if (Creature* creature = reference->GetOther(units[i].first)->ToCreature())
                    if (!creature->GetCharmerOrOwnerPlayerOrPlayerItself() && creature->IsWithinDist2d(_scene.X, _scene.Y, FIGHT_YARDS * 1.5f)
                        && std::none_of(units.begin(), units.end(), [creature](auto const& one) { return one.first == creature; }))
                        units.emplace_back(creature, SIDE_CREATURE);

        return units;
    }

    void Cut(std::vector<std::string>& lines)
    {
        if (!_scene.Id)
            return;

        lines.push_back(Trinity::StringFormat("CUT:{}", _scene.Id));
        _watched = 0;
        _scene = Scene();
    }

    void Begin(Candidate const& one)
    {
        _last = Key(one);
        _scene = Scene();
        _scene.Id = _nextId++;
        _scene.What = one.What;
        _scene.Since = getMSTime();
        _scene.Calm = _scene.Since;
        if (one.Match)
        {
            _scene.MapId = one.Match->GetMapId();
            _scene.Instance = one.Match->GetInstanceID();
            _scene.Type = one.Match->GetTypeID();
            _scene.Names[0] = one.What == KIND_ARENA ? "Gold" : "Alliance";
            _scene.Names[1] = one.What == KIND_ARENA ? "Green" : "Horde";
            _scene.Title = Clean(one.Match->GetName());
            // The middle of where they are now; the steps reach 1800 yards from it.
            std::vector<std::pair<Unit*, Side>> const units = Stage(one.Match);
            for (auto const& [unit, side] : units)
            {
                _scene.X += unit->GetPositionX() / units.size();
                _scene.Y += unit->GetPositionY() / units.size();
                if (!_scene.Zone)
                    _scene.Zone = unit->GetZoneId();
            }
        }
        else
        {
            _scene.MapId = one.First->GetMapId();
            _scene.Instance = one.First->GetInstanceId();
            _scene.Zone = one.First->GetZoneId();
            _scene.First = one.First->GetGUID();
            _scene.X = one.First->GetPositionX();
            _scene.Y = one.First->GetPositionY();
            _scene.Step = 0.05f;            // 180 yards
            std::string const where = Clean(ZoneName(_scene.Zone));
            if (one.What == KIND_DUEL)
            {
                _scene.Second = one.Second->GetGUID();
                _scene.Names[0] = Clean(one.First->GetName());
                _scene.Names[1] = Clean(one.Second->GetName());
                _scene.Title = (one.First->duel && one.First->duel->Mokgora ? "Mok'gora in " : "Duel in ") + where;
            }
            else
            {
                Unit* other = Opponent(one.First);
                _scene.Title = (other && other->GetTypeId() == TYPEID_UNIT ? Clean(other->GetName()) : std::string("Fight")) + " in " + where;
            }
        }

        {
            std::lock_guard<std::mutex> lock(_eventLock);
            _events.clear();
        }
        _watched = Place(_scene.MapId, _scene.Instance);
    }

    std::string NameOf(ObjectGuid guid)
    {
        auto const number = _scene.Numbers.find(guid);
        return number != _scene.Numbers.end() ? _scene.Actors[number->second].Name : std::string();
    }

    void Say(std::vector<std::string>& lines, std::string const& text)
    {
        lines.push_back(Trinity::StringFormat("SAY:{}:{}", _scene.Id, text));
    }

    void Happened(std::vector<std::string>& lines)
    {
        std::vector<Event> events;
        {
            std::lock_guard<std::mutex> lock(_eventLock);
            events.swap(_events);
        }

        for (Event const& event : events)
        {
            if (event.Duel)
            {
                if (_scene.What == KIND_DUEL && !_scene.Over && (event.First == _scene.First || event.First == _scene.Second)
                    && (event.Second == _scene.First || event.Second == _scene.Second))
                {
                    _scene.Over = std::max<uint32>(getMSTime(), 1);
                    if (std::string const winner = NameOf(event.First); !winner.empty())
                        Say(lines, winner + " wins!");
                }
                continue;
            }

            auto const killer = _scene.Numbers.find(event.First);
            auto const dead = _scene.Numbers.find(event.Second);
            if (killer != _scene.Numbers.end() && dead != _scene.Numbers.end() && killer != dead)
                lines.push_back(Trinity::StringFormat("KILL:{}:{}:{}", _scene.Id, uint32(killer->second), uint32(dead->second)));
        }
    }

    void Count(std::vector<std::string>& lines, Battleground* match)
    {
        uint32 score[2];
        for (uint8 side = 0; side < 2; ++side)
            score[side] = match->isArena() ? match->GetAlivePlayersCountByTeam(side ? HORDE : ALLIANCE) : match->GetTeamScore(side);

        if (_scene.Scored && score[0] == _scene.Score[0] && score[1] == _scene.Score[1])
            return;

        // Only where a point is a flag.
        if (_scene.Scored && (_scene.MapId == 489 || _scene.MapId == 726))
            for (uint8 side = 0; side < 2; ++side)
                if (score[side] == _scene.Score[side] + 1)
                    Say(lines, _scene.Names[side] + " captures the flag!");

        _scene.Scored = true;
        _scene.Score[0] = score[0];
        _scene.Score[1] = score[1];
        lines.push_back(ScoreLine());
    }

    // Who stands where. False: there is nothing to see any more.
    bool Move(std::vector<std::string>& lines, Battleground* match)
    {
        uint32 const now = getMSTime();
        size_t const known = _scene.Actors.size();
        float const low = -float(BASE * BASE / 2) * _scene.Step;
        std::string moves;
        bool fighting = false;
        for (auto const& [unit, side] : Stage(match))
        {
            auto const [number, fresh] = _scene.Numbers.try_emplace(unit->GetGUID(), uint8(_scene.Actors.size()));
            if (fresh)
            {
                if (_scene.Actors.size() >= MAX_ACTORS)
                {
                    _scene.Numbers.erase(number);
                    continue;
                }
                _scene.Actors.push_back({ unit->GetGUID(), side, uint8(unit->GetTypeId() == TYPEID_PLAYER ? unit->GetClass() : 0), Clean(unit->GetName()) });
            }

            int32 const x = int32(std::lround((unit->GetPositionX() - _scene.X - low) / _scene.Step));
            int32 const y = int32(std::lround((unit->GetPositionY() - _scene.Y - low) / _scene.Step));
            if (x < 0 || y < 0 || x >= int32(BASE * BASE) || y >= int32(BASE * BASE))
                continue;

            bool const combat = unit->IsInCombat();
            fighting |= combat && unit->IsAlive();
            uint32 how = unit->IsAlive() ? std::clamp<uint32>(uint32(std::ceil(unit->GetHealthPct() / 5.0f)), 1, 20) : 0;
            if (Player* player = unit->ToPlayer(); player && match && HasFlag(player))
                how += 21;
            if (combat)
                how += 42;

            moves += Digit(number->second);
            moves += Digit(x / BASE);
            moves += Digit(x % BASE);
            moves += Digit(y / BASE);
            moves += Digit(y % BASE);
            moves += Digit(uint32(Position::NormalizeOrientation(unit->GetOrientation()) / (2.0f * float(M_PI)) * BASE));
            moves += Digit(how);
        }

        if (fighting)
            _scene.Calm = now;

        CastLines(lines, known);
        lines.push_back(Trinity::StringFormat("MOVE:{}:{}", _scene.Id, moves));
        return !moves.empty();
    }
}

std::vector<std::string> ArenaLive::Look(bool wanted, uint32 screenMap, Position const& screen, float screenSeenFrom)
{
    std::vector<std::string> lines;
    if (!wanted)
    {
        Cut(lines);
        return lines;
    }

    uint32 const now = getMSTime();
    if (_scene.Id)
    {
        Battleground* match = _scene.What <= KIND_ARENA ? Match() : nullptr;
        bool gone = _skip || (_scene.What <= KIND_ARENA && !match);
        if (!gone)
        {
            gone = !Move(lines, match) && !match;
            Happened(lines);
        }

        if (!gone && match)
        {
            Count(lines, match);
            if (match->GetStatus() != STATUS_IN_PROGRESS && !_scene.Over)
            {
                _scene.Over = std::max<uint32>(now, 1);
                PvPTeamId const winner = match->GetWinner();
                Say(lines, winner == PVP_TEAM_ALLIANCE ? _scene.Names[0] + " wins!" : winner == PVP_TEAM_HORDE ? _scene.Names[1] + " wins!" : std::string("It's a draw!"));
            }
        }

        if (!gone && !_scene.Over)
        {
            // A duel that was broken off has no winner.
            if (_scene.What == KIND_DUEL)
            {
                Player* first = ObjectAccessor::FindPlayer(_scene.First);
                gone = !first || !first->duel;
            }
            else if (_scene.What == KIND_FIGHT)
                gone = now - _scene.Calm > CALM_MS;
        }

        if (_scene.Over && now - _scene.Over > LAST_LOOK_MS)
            gone = true;

        if (!gone && (_scene.Over || _scene.What == KIND_DUEL || now - _scene.Since < (_scene.What == KIND_FIGHT ? FIGHT_MS : SCENE_MS)))
            return lines;

        if (!gone)
        {
            // Long enough, but better than nothing.
            std::vector<Candidate> const next = Search(screenMap, screen, screenSeenFrom);
            if (next.empty() || Key(next.front()) == _last)
            {
                _scene.Since = now;
                return lines;
            }
        }

        _skip = false;
        _searched = 0;
        Cut(lines);
    }

    _skip = false;
    if (_searched && now - _searched < SEARCH_MS)
        return lines;

    _searched = std::max<uint32>(now, 1);
    std::vector<Candidate> const next = Search(screenMap, screen, screenSeenFrom);
    if (next.empty())
        return lines;

    Begin(next.front());
    lines.push_back(ShowLine());
    Move(lines, next.front().Match);
    if (next.front().Match)
        Count(lines, next.front().Match);

    return lines;
}

std::vector<std::string> ArenaLive::Everything()
{
    std::vector<std::string> lines;
    if (!_scene.Id)
        return lines;

    lines.push_back(ShowLine());
    CastLines(lines, 0);
    if (_scene.Scored)
        lines.push_back(ScoreLine());

    return lines;
}

void ArenaLive::Next()
{
    _skip = true;
}

std::string ArenaLive::Title()
{
    return _scene.Title;
}

class custom_arena_live_player : public PlayerScript
{
public:
    custom_arena_live_player() : PlayerScript("custom_arena_live_player") { }

    void OnPVPKill(Player* killer, Player* killed) override
    {
        Note(killed, { false, killer->GetGUID(), killed->GetGUID() });
    }

    void OnDuelEnd(Player* winner, Player* loser, DuelCompleteType type) override
    {
        if (type != DUEL_INTERRUPTED)
            Note(winner, { true, winner->GetGUID(), loser->GetGUID() });
    }

private:
    // On the thread of their map.
    static void Note(Player* where, Event const& event)
    {
        if (_watched.load(std::memory_order_relaxed) != Place(where->GetMapId(), where->GetInstanceId()))
            return;

        std::lock_guard<std::mutex> lock(_eventLock);
        if (_events.size() < 100)
            _events.push_back(event);
    }
};

void ArenaLive::Register()
{
    new custom_arena_live_player();
}
