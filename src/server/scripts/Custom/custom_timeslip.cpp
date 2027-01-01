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

// The time slip. See custom_timeslip.h for what it is; this is how it runs. What
// happens in one is in custom_timeslip_scenes.inl.
//
//   Turning   the sky changes over whoever is near, and nothing else does yet
//   Past      they are in a phase of their own, with the cast and the props: the
//             creatures of today are gone from around them, and they from today
//   After     now again, all at once; a scene may leave something behind
//
// Anybody who walks up while it is going on is in it as well, and whoever walks
// away is back in their own time. So is whoever dies, logs out or is teleported:
// the phase and the sky come off them wherever they are. Striking somebody ends it
// for everyone; the past does not put up with that.
//
// Everything here runs on the world thread, maps idle. The cast's AI runs on map
// threads and only leaves notes.

#include "custom_timeslip.h"

#include "custom_atmosphere.h"
#include "custom_barracks_hardcore.h"
#include "custom_hirelings.h"
#include "custom_tales.h"

#include "CharacterCache.h"
#include "Chat.h"
#include "ChatCommand.h"
#include "Configuration/Config.h"
#include "Creature.h"
#include "DatabaseEnv.h"
#include "GameObject.h"
#include "GameTime.h"
#include "Group.h"
#include "Item.h"
#include "Log.h"
#include "Map.h"
#include "MapManager.h"
#include "MotionMaster.h"
#include "MoveSplineInit.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "PassiveAI.h"
#include "Player.h"
#include "Random.h"
#include "RBAC.h"
#include "ScriptedCreature.h"
#include "ScriptedGossip.h"
#include "ScriptMgr.h"
#include "SpellAuraEffects.h"
#include "SpellInfo.h"
#include "TemporarySummon.h"
#include "WorldSession.h"

#include <G3D/Vector3.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <functional>
#include <list>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <unordered_map>
#include <vector>

namespace
{
    // Nobody else's: the world's own phases stay far below it.
    constexpr uint32 PAST_PHASE = 0x08000000;
    constexpr uint32 TURNING_MS = 3800;

    struct Config
    {
        bool Enabled = false;
        uint32 Chance = 20;
        uint32 RepeatDays = 21;
        std::set<std::string> Off;
    };

    Config s_cfg;
    bool s_tablesReady = false;

    uint32 Now()
    {
        return GameTime::GetGameTimeMS();
    }

    // ---------------------------------------------------------------- a scene, written down

    struct Spot
    {
        float X = 0.0f;
        float Y = 0.0f;
    };

    struct Prop
    {
        uint32 Entry;               // gameobject_template
        float X, Y, O;
    };

    struct Role
    {
        uint8 Id;                   // what the scene calls them
        uint32 Entry;               // creature_template
        float X, Y, O;              // where they are as it begins; or, on the road (OnRoad):
                                    // how far along it, and how far beside its middle
        bool OnRoad = false;
        uint32 Mount = 0;
        uint32 Stand = UNIT_STAND_STATE_STAND;
    };

    struct Slip;

    struct Scene
    {
        char const* Key;
        uint32 MapId;
        uint32 ZoneId;
        Spot Middle;                // where it is staged
        float Near;                 // whoever crosses this close may set it off
        float Reach;                // and this far out people are in it with them
        Atmosphere::Mood Sky;
        uint32 SnapSound;
        uint32 Seconds = 0;         // it is over by then, whatever is being said
        std::vector<Spot> Road;
        std::vector<Prop> Props;
        std::vector<Role> Cast;
        void (*Play)(Slip&);
        void (*After)(Slip&);       // null: nothing is left of it
        char const* (*Click)(uint8 role);   // what they say to whoever speaks to them
        uint8 Stays = 0;            // whose place is remembered (Slip::Mark)
    };

    // ---------------------------------------------------------------- one that is running

    enum class Stage : uint8 { Turning, Past, After, Done };

    struct Member
    {
        ObjectGuid Guid;
        std::string Name;
        bool Person = false;        // false: a bot that walks with one
        bool In = false;            // gone over
        bool Seen = false;          // and long enough to have been there
    };

    struct Beat
    {
        uint32 Due;
        uint32 Order;
        std::function<void(Slip&)> Do;
    };

    struct Slip
    {
        uint32 Id = 0;
        Scene const* What = nullptr;
        Stage At = Stage::Turning;
        uint32 Since = 0;
        uint32 Base = 0;            // what the times of the beats count from
        Atmosphere::Owner Sky = 0;
        std::vector<Member> Members;
        std::set<ObjectGuid> Left;  // and do not come back
        std::map<uint8, ObjectGuid> Cast;
        std::vector<ObjectGuid> Props;
        std::vector<Beat> Beats;
        uint32 NextBeat = 0;
        uint32 AskUntil = 0;        // somebody is waiting to hear something
        std::function<void(Slip&, std::string const&)> OnWords;
        std::function<void(Slip&, uint32)> OnEmote;
        std::function<void(Slip&)> OnSilence;
        std::string Struck;         // whom they hit
        float Z = 0.0f;
        Position Mark;              // where the one who stays was standing
        uint8 LeadRace = 0;
        uint8 Flags = 0;            // the scene's own
        uint32 LastClick = 0;
    };

    std::list<Slip> g_slips;
    uint32 g_nextSlip = 0;
    std::atomic<bool> g_any{ false };

    // ---------------------------------------------------------------- notes from the map threads

    enum class NoteKind : uint8 { Struck, Spoken, Emote, Clicked };

    struct Note
    {
        NoteKind Kind;
        ObjectGuid Who;             // the person
        ObjectGuid Whom;            // one of the cast
        std::string Text;
        uint32 Value = 0;
    };

    std::mutex g_notesLock;
    std::vector<Note> g_notes;

    void Leave(Note&& note)
    {
        std::lock_guard<std::mutex> guard(g_notesLock);
        g_notes.push_back(std::move(note));
    }

    // ---------------------------------------------------------------- who

    // Told by .timeslip start to take part, whoever they are.
    std::set<ObjectGuid> g_standIns;

    bool IsPerson(Player const* player)
    {
        if (!player)
            return false;
        if (g_standIns.count(player->GetGUID()))
            return true;
        WorldSession const* session = player->GetSession();
        return session && !session->IsTransientPlayerSession() && !session->IsVirtualSession() && !BarracksHardcore::IsPlayerbot(player);
    }

    // Somebody the sky may change for right now. Nobody is taken out of a fight.
    bool MayGo(Player const* player)
    {
        return player->IsInWorld() && player->IsAlive() && !player->IsInCombat() && !player->IsGameMaster() && !player->IsInFlight() &&
            !player->IsBeingTeleported() && !player->duel && !player->GetVehicle() && !player->GetTransport() && !player->IsCharmed() &&
            !player->HasAuraType(SPELL_AURA_PHASE) && (player->GetPhaseMask() & PHASEMASK_NORMAL) && !player->InBattleground();
    }

    Slip* SlipOf(ObjectGuid guid)
    {
        for (Slip& slip : g_slips)
            if (slip.At < Stage::After)
                for (Member const& member : slip.Members)
                    if (member.Guid == guid)
                        return &slip;
        return nullptr;
    }

    // --- seen before: by the account, in weeks

    std::map<uint32, std::map<std::string, time_t>> g_seen;

    bool SeenLately(Player const* person, Scene const& scene)
    {
        auto const account = g_seen.find(person->GetSession()->GetAccountId());
        if (account == g_seen.end())
            return false;
        auto const when = account->second.find(scene.Key);
        return when != account->second.end() && GameTime::GetGameTime() - when->second < time_t(s_cfg.RepeatDays) * DAY;
    }

    // Whoever rides straight through it has not seen it; but it does not begin again the same evening.
    void MarkTouched(Player const* person, Scene const& scene)
    {
        if (!SeenLately(person, scene))
            g_seen[person->GetSession()->GetAccountId()][scene.Key] = GameTime::GetGameTime() - time_t(s_cfg.RepeatDays) * DAY + 3 * HOUR;
    }

    void MarkSeen(Player const* person, Scene const& scene)
    {
        uint32 const account = person->GetSession()->GetAccountId();
        g_seen[account][scene.Key] = GameTime::GetGameTime();
        if (s_tablesReady && !g_standIns.count(person->GetGUID()))
            CharacterDatabase.PExecute("REPLACE INTO character_timeslip_seen (account, scene, at) VALUES ({}, '{}', {})", account, scene.Key,
                uint64(GameTime::GetGameTime()));
    }

    // ---------------------------------------------------------------- what a scene is written with

    Map* MapOf(Slip const& slip)
    {
        return sMapMgr->FindMap(slip.What->MapId, 0);
    }

    float Ground(Slip const& slip, float x, float y)
    {
        Map* map = MapOf(slip);
        if (!map)
            return slip.Z;
        // From just over the land, or they would walk in the trees.
        float const land = map->GetGridHeight(x, y);
        float const z = map->GetHeight(x, y, (land > INVALID_HEIGHT ? land : slip.Z) + 4.0f, true, 80.0f);
        return z > INVALID_HEIGHT ? z : slip.Z;
    }

    Creature* Actor(Slip const& slip, uint8 role)
    {
        auto const itr = slip.Cast.find(role);
        Map* map = MapOf(slip);
        return map && itr != slip.Cast.end() ? map->GetCreature(itr->second) : nullptr;
    }

    // Whom they talk to: the one it began with, or whoever is still there.
    Player* Lead(Slip const& slip)
    {
        for (Member const& member : slip.Members)
            if (member.Person && (member.In || slip.At != Stage::Past))
                if (Player* person = ObjectAccessor::FindPlayer(member.Guid))
                    if (person->GetMapId() == slip.What->MapId)
                        return person;
        return nullptr;
    }

    void Put(std::string& text, char const* token, std::string const& value)
    {
        for (size_t at = text.find(token); at != std::string::npos; at = text.find(token, at + value.size()))
            text.replace(at, std::strlen(token), value);
    }

    std::string Fill(std::string text, Player const* person)
    {
        if (person && text.find('{') != std::string::npos)
        {
            Item const* weapon = person->GetWeaponForAttack(BASE_ATTACK);
            Put(text, "{name}", person->GetName());
            Put(text, "{weapon}", weapon && weapon->GetTemplate() ? weapon->GetTemplate()->Name1 : std::string("pair of fists"));
        }
        return text;
    }

    // Seconds from the beginning of this part of the scene.
    void At(Slip& slip, float seconds, std::function<void(Slip&)> what)
    {
        slip.Beats.push_back({ slip.Base + uint32(seconds * 1000.0f), ++slip.NextBeat, std::move(what) });
    }

    void Say(Slip& slip, float seconds, uint8 role, std::string text, bool yell = false)
    {
        At(slip, seconds, [role, text = std::move(text), yell](Slip& s)
        {
            Creature* who = Actor(s, role);
            Player* person = Lead(s);
            if (!who || !person)
                return;
            std::string const said = Fill(text, person);
            if (!who->isMoving() && who->IsStandState())
                who->HandleEmoteCommand(said.back() == '?' ? EMOTE_ONESHOT_QUESTION : EMOTE_ONESHOT_TALK);
            if (yell)
                who->Yell(said, LANG_UNIVERSAL, person);
            else
                who->Say(said, LANG_UNIVERSAL, person);
            TC_LOG_INFO("scripts.timeslip", "{}: {}", who->GetName(), said);
        });
    }

    void Gesture(Slip& slip, float seconds, uint8 role, Emote emote)
    {
        At(slip, seconds, [role, emote](Slip& s)
        {
            if (Creature* who = Actor(s, role))
                who->HandleEmoteCommand(emote);
        });
    }

    void Face(Slip& slip, float seconds, uint8 role)
    {
        At(slip, seconds, [role](Slip& s)
        {
            Creature* who = Actor(s, role);
            Player* person = Lead(s);
            if (who && person && !who->isMoving())
                who->SetFacingToObject(person);
        });
    }

    void WalkPath(Slip const& slip, Creature* who, std::vector<Spot> const& way, Optional<float> facing = {}, bool run = false)
    {
        Movement::PointsArray points;
        points.emplace_back(who->GetPositionX(), who->GetPositionY(), who->GetPositionZ());
        for (Spot const& to : way)
        {
            // In short steps, so that they walk on the ground and not through it.
            G3D::Vector3 const from = points.back();
            float const dx = to.X - from.x, dy = to.Y - from.y;
            int const steps = std::max(1, int(std::sqrt(dx * dx + dy * dy) / 3.0f));
            for (int i = 1; i <= steps; ++i)
            {
                float const x = from.x + dx * i / steps, y = from.y + dy * i / steps;
                points.emplace_back(x, y, Ground(slip, x, y));
            }
        }
        if (points.size() < 2)
            return;
        who->SetWalk(!run);
        who->GetMotionMaster()->Clear();
        who->GetMotionMaster()->LaunchMoveSpline([points, facing, run](Movement::MoveSplineInit& init)
        {
            init.MovebyPath(points);
            init.SetWalk(!run);
            if (facing)
                init.SetFacing(*facing);
        });
    }

    // A point so many yards along the scene's road, and beside its middle.
    Position OnRoad(Scene const& scene, float along, float beside)
    {
        for (size_t i = 0; i + 1 < scene.Road.size(); ++i)
        {
            Spot const& a = scene.Road[i];
            Spot const& b = scene.Road[i + 1];
            float const dx = b.X - a.X, dy = b.Y - a.Y, length = std::sqrt(dx * dx + dy * dy);
            if (along > length && i + 2 < scene.Road.size())
            {
                along -= length;
                continue;
            }
            return Position(a.X + dx / length * along - dy / length * beside, a.Y + dy / length * along + dx / length * beside, 0.0f,
                std::atan2(dy, dx));
        }
        return Position(scene.Middle.X, scene.Middle.Y, 0.0f, 0.0f);
    }

    // Down the road, each in their own file.
    void March(Slip& slip, float seconds, uint8 role, float yards)
    {
        At(slip, seconds, [role, yards](Slip& s)
        {
            Creature* who = Actor(s, role);
            auto const part = std::find_if(s.What->Cast.begin(), s.What->Cast.end(), [role](Role const& r) { return r.Id == role; });
            if (!who || part == s.What->Cast.end())
                return;
            // From where they are: some have been walking about.
            float best = 0.0f, nearest = 1000.0f;
            for (float along = 0.0f; along < 300.0f; along += 2.0f)
                if (float const off = OnRoad(*s.What, along, part->Y).GetExactDist2d(who); off < nearest)
                    nearest = off, best = along;
            std::vector<Spot> way;
            for (float along = best + 3.0f; along <= best + yards; along += 6.0f)
            {
                Position const at = OnRoad(*s.What, along, part->Y);
                way.push_back({ at.GetPositionX(), at.GetPositionY() });
            }
            WalkPath(s, who, way);
        });
    }

    // Up to the person, as near as one comes to a stranger; beside: to one side of the straight way.
    void Approach(Slip& slip, float seconds, uint8 role, float yards, float beside = 0.0f)
    {
        At(slip, seconds, [role, yards, beside](Slip& s)
        {
            Creature* who = Actor(s, role);
            Player* person = Lead(s);
            if (!who || !person)
                return;
            float const angle = person->GetAbsoluteAngle(who) + beside;
            float const away = person->GetExactDist2d(who);
            if (away <= yards + 1.0f)
            {
                who->SetFacingToObject(person);
                return;
            }
            // Nobody runs after anybody: if they stand off in the fields, it is said from the road.
            float const upTo = std::max(yards, away - 25.0f);
            float const x = person->GetPositionX() + upTo * std::cos(angle), y = person->GetPositionY() + upTo * std::sin(angle);
            WalkPath(s, who, { { x, y } }, Position(x, y).GetAbsoluteAngle(person));
        });
    }

    // Somebody waits to hear what they have to say: words, a gesture, or nothing at all. What comes then begins a new part.
    void Ask(Slip& slip, float seconds, uint32 wait, std::function<void(Slip&, std::string const&)> words,
        std::function<void(Slip&, uint32)> emote, std::function<void(Slip&)> silence)
    {
        At(slip, seconds, [wait, words = std::move(words), emote = std::move(emote), silence = std::move(silence)](Slip& s)
        {
            s.AskUntil = Now() + wait * IN_MILLISECONDS;
            s.OnWords = words;
            s.OnEmote = emote;
            s.OnSilence = silence;
        });
    }

    void Answered(Slip& slip, std::function<void(Slip&)> const& then)
    {
        slip.AskUntil = 0;
        slip.Base = Now();
        then(slip);
    }

    void End(Slip& slip, char const* why);

    void Over(Slip& slip, float seconds)
    {
        At(slip, seconds, [](Slip& s) { End(s, "played"); });
    }

    // ---------------------------------------------------------------- over and back

    void GoOver(Slip& slip, Member& member)
    {
        Player* player = ObjectAccessor::FindPlayer(member.Guid);
        if (!player || member.In)
            return;
        member.In = true;
        player->SetPhaseMask(PAST_PHASE, true);
        TC_LOG_INFO("scripts.timeslip", "Slip {}: {} has gone over.", slip.Id, member.Name);
    }

    void ComeBack(Slip& slip, Member& member, int32 fadeMs)
    {
        Atmosphere::Lift(member.Guid, slip.Sky, fadeMs);
        if (!member.In)
            return;
        member.In = false;
        // Wherever they are now, and between two maps as well: nobody takes the past along.
        Player* player = ObjectAccessor::FindConnectedPlayer(member.Guid);
        if (!player || player->GetPhaseMask() == uint32(PHASEMASK_ANYWHERE))
            return;
        uint32 phase = 0;
        for (AuraEffect const* effect : player->GetAuraEffectsByType(SPELL_AURA_PHASE))
            phase |= uint32(effect->GetMiscValue());
        player->SetPhaseMask(phase ? phase : uint32(PHASEMASK_NORMAL), true);
        TC_LOG_INFO("scripts.timeslip", "Slip {}: {} is back.", slip.Id, member.Name);
    }

    void Strike(Slip& slip)
    {
        Map* map = MapOf(slip);
        for (auto const& [role, guid] : slip.Cast)
            if (Creature* who = map ? map->GetCreature(guid) : nullptr)
                who->DespawnOrUnsummon();
        for (ObjectGuid guid : slip.Props)
            if (GameObject* prop = map ? map->GetGameObject(guid) : nullptr)
            {
                prop->SetRespawnTime(0);
                prop->Delete();
            }
        slip.Cast.clear();
        slip.Props.clear();
    }

    void AddMember(Slip& slip, Player* player)
    {
        Member member;
        member.Guid = player->GetGUID();
        member.Name = player->GetName();
        member.Person = IsPerson(player);
        if (member.Person)
        {
            Atmosphere::Put(player, slip.Sky, slip.What->Sky, slip.What->Seconds + 60, true);
            MarkTouched(player, *slip.What);
        }
        slip.Members.push_back(std::move(member));
    }

    // Everybody around who is not in it yet. Bots only come along with somebody of their party.
    void Gather(Slip& slip)
    {
        Map* map = MapOf(slip);
        if (!map)
            return;
        for (bool const people : { true, false })
            for (auto const& reference : map->GetPlayers())
            {
                Player* player = reference.GetSource();
                if (!player || IsPerson(player) != people || SlipOf(player->GetGUID()) || slip.Left.count(player->GetGUID()) ||
                    player->GetExactDist2d(slip.What->Middle.X, slip.What->Middle.Y) > slip.What->Reach || !MayGo(player))
                    continue;
                if (!people && std::none_of(slip.Members.begin(), slip.Members.end(), [player](Member const& member)
                    {
                        Player const* person = member.Person ? ObjectAccessor::FindPlayer(member.Guid) : nullptr;
                        return person && player->GetGroup() && player->GetGroup() == person->GetGroup();
                    }))
                    continue;
                AddMember(slip, player);
                if (slip.At == Stage::Past)
                    GoOver(slip, slip.Members.back());
            }
    }

    bool Raise(Slip& slip)      // the past
    {
        for (Member& member : slip.Members)
            GoOver(slip, member);
        Player* lead = Lead(slip);
        if (!lead)
            return false;
        slip.LeadRace = lead->GetRace();

        Creature* first = nullptr;
        for (Role const& role : slip.What->Cast)
        {
            Position at(role.X, role.Y, 0.0f, role.O);
            if (role.OnRoad)
                at = OnRoad(*slip.What, role.X, role.Y);
            at.m_positionZ = Ground(slip, at.GetPositionX(), at.GetPositionY());
            // Summoned by somebody in that phase, so that nobody in this one ever sees them.
            TempSummon* who = lead->SummonCreature(role.Entry, at, TEMPSUMMON_TIMED_DESPAWN, Seconds(slip.What->Seconds + 30));
            if (!who)
            {
                TC_LOG_ERROR("scripts.timeslip", "Slip {}: creature {} of '{}' could not be made. Is tools/timeslip/world.sql loaded?",
                    slip.Id, role.Entry, slip.What->Key);
                return false;
            }
            who->SetPhaseMask(PAST_PHASE, false);
            who->SetLevel(lead->GetLevel());
            who->SetHomePosition(at);
            if (role.Mount)
                who->Mount(role.Mount);
            if (role.Stand != UNIT_STAND_STATE_STAND)
                who->SetStandState(UnitStandStateType(role.Stand));
            slip.Cast[role.Id] = who->GetGUID();
            if (!first)
                first = who;
        }
        for (Prop const& prop : slip.What->Props)
            if (GameObject* thing = first ? first->SummonGameObject(prop.Entry, Position(prop.X, prop.Y, Ground(slip, prop.X, prop.Y), prop.O),
                QuaternionData::fromEulerAnglesZYX(prop.O, 0.0f, 0.0f), Seconds(slip.What->Seconds + 30), GO_SUMMON_TIMED_DESPAWN) : nullptr)
                slip.Props.push_back(thing->GetGUID());
        return true;
    }

    // Now again. All at once, for everybody.
    void End(Slip& slip, char const* why)
    {
        if (slip.At >= Stage::After)
            return;
        bool const was = slip.At == Stage::Past;
        TC_LOG_INFO("scripts.timeslip", "Slip {} ({}) is over: {}.", slip.Id, slip.What->Key, why);
        slip.Beats.clear();
        slip.AskUntil = 0;
        for (Member& member : slip.Members)
        {
            if (was && member.Person)
                if (Player* person = ObjectAccessor::FindPlayer(member.Guid))
                    Atmosphere::Play(person, slip.What->SnapSound);
            ComeBack(slip, member, was ? 350 : 2500);
        }
        if (Creature const* who = Actor(slip, slip.What->Stays))
            slip.Mark = who->GetPosition();
        Strike(slip);
        slip.At = Stage::After;
        slip.Since = slip.Base = Now();
        if (was && slip.What->After && s_cfg.Enabled && Lead(slip))
            slip.What->After(slip);
        if (slip.Beats.empty())
            slip.At = Stage::Done;
    }

    #include "custom_timeslip_scenes.inl"

    bool Begin(Scene const& scene, Player* lead)
    {
        for (Slip const& slip : g_slips)
            if (slip.What == &scene)
                return false;
        Map* map = sMapMgr->FindMap(scene.MapId, 0);
        if (!map || lead->GetMap() != map)
            return false;

        Slip& slip = g_slips.emplace_back();
        slip.Id = ++g_nextSlip;
        slip.What = &scene;
        slip.Since = slip.Base = Now();
        slip.Sky = Atmosphere::NewOwner();
        slip.Z = map->GetGridHeight(scene.Middle.X, scene.Middle.Y);
        g_any.store(true, std::memory_order_relaxed);
        AddMember(slip, lead);
        Gather(slip);
        TC_LOG_INFO("scripts.timeslip", "Slip {} ({}) begins for {} and {} more.", slip.Id, scene.Key, lead->GetName(), slip.Members.size() - 1);
        return true;
    }

    void Clicked(Slip& slip, uint8 role)
    {
        char const* const words = slip.What->Click ? slip.What->Click(role) : nullptr;
        if (!words || Now() - slip.LastClick < 4 * IN_MILLISECONDS)
            return;
        slip.LastClick = Now();
        if (Creature* who = Actor(slip, role))
            who->Say(words, LANG_UNIVERSAL, nullptr);
    }

    // ---------------------------------------------------------------- as time goes by

    void ReadNotes()
    {
        std::vector<Note> notes;
        {
            std::lock_guard<std::mutex> guard(g_notesLock);
            notes.swap(g_notes);
        }
        for (Note const& note : notes)
        {
            Slip* slip = SlipOf(note.Who);
            if (!slip || slip->At != Stage::Past)
                continue;
            uint8 role = 0;
            for (auto const& [id, guid] : slip->Cast)
                if (guid == note.Whom)
                    role = id;
            switch (note.Kind)
            {
                case NoteKind::Struck:
                    if (Creature const* who = Actor(*slip, role))
                        slip->Struck = who->GetName();
                    End(*slip, "somebody was struck");
                    break;
                case NoteKind::Clicked:
                    Clicked(*slip, role);
                    break;
                case NoteKind::Spoken:
                    if (slip->AskUntil && slip->OnWords)
                        Answered(*slip, [words = slip->OnWords, text = note.Text](Slip& s) { words(s, text); });
                    break;
                case NoteKind::Emote:
                    if (slip->AskUntil && slip->OnEmote)
                        Answered(*slip, [emote = slip->OnEmote, value = note.Value](Slip& s) { emote(s, value); });
                    break;
            }
        }
    }

    void TickMembers(Slip& slip)
    {
        for (Member& member : slip.Members)
        {
            if (slip.Left.count(member.Guid))
                continue;
            Player* player = ObjectAccessor::FindPlayer(member.Guid);
            bool const here = player && player->IsAlive() && player->GetMapId() == slip.What->MapId && !player->IsBeingTeleported() &&
                player->GetExactDist2d(slip.What->Middle.X, slip.What->Middle.Y) < slip.What->Reach + 40.0f &&
                (slip.At != Stage::Turning || !player->IsInCombat());      // nobody slips away out of a fight that has just begun
            if (here)
            {
                if (member.Person && member.In && !member.Seen && Now() - slip.Since > 25 * IN_MILLISECONDS)
                {
                    member.Seen = true;
                    MarkSeen(player, *slip.What);
                }
                continue;
            }
            slip.Left.insert(member.Guid);
            ComeBack(slip, member, 1500);
        }
        slip.Members.erase(std::remove_if(slip.Members.begin(), slip.Members.end(), [&slip](Member const& member)
        {
            return slip.Left.count(member.Guid) != 0;
        }), slip.Members.end());
    }

    void Tick()
    {
        ReadNotes();
        uint32 const now = Now();
        for (Slip& slip : g_slips)
        {
            if (!s_cfg.Enabled)
                End(slip, "switched off");
            if (slip.At < Stage::After)
            {
                TickMembers(slip);
                if (std::none_of(slip.Members.begin(), slip.Members.end(), [](Member const& member) { return member.Person; }))
                    End(slip, "nobody is left in it");
            }
            if (slip.At == Stage::Turning && now - slip.Since >= TURNING_MS)
            {
                slip.At = Stage::Past;
                slip.Since = slip.Base = now;
                if (Raise(slip))
                    slip.What->Play(slip);
                else
                    End(slip, "it could not be staged");
            }
            else if (slip.At == Stage::Past)
            {
                Gather(slip);
                if (now - slip.Since > slip.What->Seconds * IN_MILLISECONDS)
                    End(slip, "its time was up");
            }

            if (slip.AskUntil && int32(now - slip.AskUntil) >= 0)
                Answered(slip, slip.OnSilence);

            // A beat may add others, or end it all.
            std::stable_sort(slip.Beats.begin(), slip.Beats.end(), [](Beat const& a, Beat const& b)
            {
                return a.Due != b.Due ? int32(a.Due - b.Due) < 0 : a.Order < b.Order;
            });
            while (!slip.Beats.empty() && int32(now - slip.Beats.front().Due) >= 0)
            {
                Beat const beat = std::move(slip.Beats.front());
                slip.Beats.erase(slip.Beats.begin());
                beat.Do(slip);
            }
            if (slip.At == Stage::After && slip.Beats.empty())
                slip.At = Stage::Done;
        }
        g_slips.remove_if([](Slip const& slip) { return slip.At == Stage::Done; });
        g_any.store(!g_slips.empty(), std::memory_order_relaxed);
        if (g_slips.empty())
            g_standIns.clear();
    }

    // Who is crossing one of the places. Coming near is what counts: whoever stands about there is asked once.
    void Watch()
    {
        static std::map<std::string, std::set<ObjectGuid>> standing;
        for (Scene const& scene : Scenes())
        {
            std::set<ObjectGuid>& before = standing[scene.Key];
            std::set<ObjectGuid> now;
            Map* map = s_cfg.Off.count(scene.Key) ? nullptr : sMapMgr->FindMap(scene.MapId, 0);
            if (map)
                for (auto const& reference : map->GetPlayers())
                {
                    Player* person = reference.GetSource();
                    if (!person || person->GetExactDist2d(scene.Middle.X, scene.Middle.Y) > scene.Near || !IsPerson(person))
                        continue;
                    now.insert(person->GetGUID());
                    if (before.count(person->GetGUID()) || !MayGo(person) || person->isAFK() || SlipOf(person->GetGUID()) ||
                        Tales::IsWith(person->GetGUID()) || SeenLately(person, scene) || !roll_chance_i(int32(s_cfg.Chance)))
                        continue;
                    Begin(scene, person);
                    break;
                }
            before = std::move(now);
        }
    }
}

bool Timeslip::IsIn(ObjectGuid person)
{
    return g_any.load(std::memory_order_relaxed) && SlipOf(person);
}

// Somebody of the past. They fight nobody, and cannot be hurt: whoever tries is not there any more.
struct npc_timeslip : public NullCreatureAI
{
    npc_timeslip(Creature* creature) : NullCreatureAI(creature) { }

    void Note_(NoteKind kind, WorldObject const* who)
    {
        Player const* person = who ? who->GetCharmerOrOwnerPlayerOrPlayerItself() : nullptr;
        if (!person)
            return;
        Note note;
        note.Kind = kind;
        note.Who = person->GetGUID();
        note.Whom = me->GetGUID();
        Leave(std::move(note));
    }

    void DamageTaken(Unit* attacker, uint32& damage, DamageEffectType /*type*/, SpellInfo const* /*spell*/) override
    {
        damage = 0;
        Note_(NoteKind::Struck, attacker);
    }

    void SpellHit(WorldObject* caster, SpellInfo const* spell) override
    {
        if (!spell->IsPositive())
            Note_(NoteKind::Struck, caster);
    }

    bool OnGossipHello(Player* player) override
    {
        Note_(NoteKind::Clicked, player);
        CloseGossipMenuFor(player);
        return true;
    }
};

class custom_timeslip_world : public WorldScript
{
public:
    custom_timeslip_world() : WorldScript("custom_timeslip_world") { }

    void OnConfigLoad(bool /*reload*/) override
    {
        Config c;
        c.Enabled = sConfigMgr->GetBoolDefault("Centurion.Timeslip.Enable", false);
        c.Chance = uint32(std::clamp(sConfigMgr->GetIntDefault("Centurion.Timeslip.Chance", 20), 0, 100));
        c.RepeatDays = uint32(std::clamp(sConfigMgr->GetIntDefault("Centurion.Timeslip.RepeatDays", 21), 0, 3650));
        std::istringstream off(sConfigMgr->GetStringDefault("Centurion.Timeslip.Off", ""));
        for (std::string key; std::getline(off, key, ','); )
        {
            key.erase(std::remove(key.begin(), key.end(), ' '), key.end());
            if (!key.empty())
                c.Off.insert(key);
        }
        s_cfg = c;
    }

    void OnStartup() override
    {
        CharacterDatabase.DirectExecute(
            "CREATE TABLE IF NOT EXISTS character_timeslip_seen ("
            "account INT UNSIGNED NOT NULL,"
            "scene VARCHAR(32) NOT NULL,"
            "at BIGINT UNSIGNED NOT NULL DEFAULT 0,"
            "PRIMARY KEY (account, scene)"
            ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4");
        s_tablesReady = true;
        if (QueryResult result = CharacterDatabase.Query("SELECT account, scene, at FROM character_timeslip_seen"))
            do
            {
                Field* fields = result->Fetch();
                g_seen[fields[0].GetUInt32()][fields[1].GetString()] = time_t(fields[2].GetUInt64());
            } while (result->NextRow());

        // A realm without its people has no past.
        for (Scene const& scene : Scenes())
            for (Role const& role : scene.Cast)
                if (s_cfg.Enabled && !sObjectMgr->GetCreatureTemplate(role.Entry))
                {
                    TC_LOG_ERROR("scripts.timeslip", "'{}' needs creature {}: load tools/timeslip/world.sql. It stays off.", scene.Key, role.Entry);
                    s_cfg.Off.insert(scene.Key);
                    break;
                }
    }

    void OnUpdate(uint32 diff) override
    {
        if (!g_slips.empty() && (_tick += diff) >= 100)
        {
            _tick = 0;
            Tick();
        }
        if (s_cfg.Enabled && (_watch += diff) >= 1500)
        {
            _watch = 0;
            Watch();
        }
    }

private:
    uint32 _tick = 0;
    uint32 _watch = 0;
};

class custom_timeslip_player : public PlayerScript
{
public:
    custom_timeslip_player() : PlayerScript("custom_timeslip_player") { }

    void OnChat(Player* player, uint32 type, uint32 lang, std::string& msg) override
    {
        if (!g_any.load(std::memory_order_relaxed) || lang == uint32(LANG_ADDON) || msg.empty() || msg.size() > 200 ||
            (type != CHAT_MSG_SAY && type != CHAT_MSG_YELL) || msg.find('|') != std::string::npos)
            return;
        Note note;
        note.Kind = NoteKind::Spoken;
        note.Who = player->GetGUID();
        note.Text = msg;
        Leave(std::move(note));
    }

    void OnTextEmote(Player* player, uint32 textEmote, uint32 /*emoteNum*/, ObjectGuid /*guid*/) override
    {
        if (!g_any.load(std::memory_order_relaxed))
            return;
        Note note;
        note.Kind = NoteKind::Emote;
        note.Who = player->GetGUID();
        note.Value = textEmote;
        Leave(std::move(note));
    }
};

using namespace Trinity::ChatCommands;

class custom_timeslip_commands : public CommandScript
{
public:
    custom_timeslip_commands() : CommandScript("custom_timeslip_commands") { }

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable slipTable =
        {
            { "start",  HandleStart,  rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "answer", HandleAnswer, rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "strike", HandleStrike, rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "stop",   HandleStop,   rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "forget", HandleForget, rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "status", HandleStatus, rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
        };
        static ChatCommandTable commandTable =
        {
            { "timeslip", slipTable },
        };
        return commandTable;
    }

    // .timeslip start <scene> <person> - now, if they are near enough. A bot may stand in for somebody.
    static bool HandleStart(ChatHandler* handler, std::string key, PlayerIdentifier target)
    {
        Player* person = target.GetConnectedPlayer();
        for (Scene const& scene : Scenes())
            if (key == scene.Key)
            {
                if (!person || !s_cfg.Enabled || person->GetMapId() != scene.MapId ||
                    person->GetExactDist2d(scene.Middle.X, scene.Middle.Y) > scene.Reach)
                {
                    handler->PSendSysMessage("Be within %.0f yards of %.0f %.0f on map %u, with Centurion.Timeslip.Enable = 1.", scene.Reach,
                        scene.Middle.X, scene.Middle.Y, scene.MapId);
                    return false;
                }
                if (!IsPerson(person))
                    g_standIns.insert(person->GetGUID());
                if (std::any_of(g_slips.begin(), g_slips.end(), [&scene](Slip const& slip) { return slip.What == &scene && slip.At < Stage::After; }))
                {
                    handler->SendSysMessage("One is running there: they are in it as soon as they can be.");
                    return true;
                }
                if (!MayGo(person) || !Begin(scene, person))
                {
                    handler->SendSysMessage("Not now: a fight, a flight, GM mode, or one is running there.");
                    return false;
                }
                return true;
            }
        handler->SendSysMessage("There is no such scene.");
        return false;
    }

    static bool HandleAnswer(ChatHandler* /*handler*/, PlayerIdentifier target, Tail text)
    {
        Note note;
        note.Kind = NoteKind::Spoken;
        note.Who = target.GetGUID();
        note.Text = std::string(text);
        Leave(std::move(note));
        return true;
    }

    static bool HandleStrike(ChatHandler* handler, PlayerIdentifier target)
    {
        Slip* slip = SlipOf(target.GetGUID());
        if (!slip || slip->Cast.empty())
        {
            handler->SendSysMessage("They are in none.");
            return false;
        }
        Note note;
        note.Kind = NoteKind::Struck;
        note.Who = target.GetGUID();
        note.Whom = slip->Cast.begin()->second;
        Leave(std::move(note));
        return true;
    }

    static bool HandleStop(ChatHandler* /*handler*/)
    {
        for (Slip& slip : g_slips)
            End(slip, "stopped");
        return true;
    }

    // .timeslip forget <person> - as if they had never been.
    static bool HandleForget(ChatHandler* /*handler*/, PlayerIdentifier target)
    {
        uint32 const account = sCharacterCache->GetCharacterAccountIdByGuid(target.GetGUID());
        g_seen.erase(account);
        CharacterDatabase.PExecute("DELETE FROM character_timeslip_seen WHERE account = {}", account);
        return true;
    }

    static bool HandleStatus(ChatHandler* handler)
    {
        static char const* const kStages[] = { "the sky is turning", "in the past", "afterwards", "done" };
        handler->PSendSysMessage("Time slips: %s, chance %u%%, again after %u days.", s_cfg.Enabled ? "on" : "OFF", s_cfg.Chance, s_cfg.RepeatDays);
        for (Scene const& scene : Scenes())
            handler->PSendSysMessage("  %s: map %u, %.0f %.0f%s", scene.Key, scene.MapId, scene.Middle.X, scene.Middle.Y,
                s_cfg.Off.count(scene.Key) ? ", off" : "");
        for (Slip const& slip : g_slips)
        {
            std::string names;
            for (Member const& member : slip.Members)
                names += (names.empty() ? "" : ", ") + member.Name + (member.In ? "" : " (not yet)");
            handler->PSendSysMessage("  %u %s, %s, %u s: %u of the cast, %u things; %s", slip.Id, slip.What->Key, kStages[size_t(slip.At)],
                (Now() - slip.Since) / 1000, uint32(slip.Cast.size()), uint32(slip.Props.size()), names.c_str());
        }
        return true;
    }
};

void AddSC_custom_timeslip()
{
    RegisterCreatureAI(npc_timeslip);
    new custom_timeslip_world();
    new custom_timeslip_player();
    new custom_timeslip_commands();
}
