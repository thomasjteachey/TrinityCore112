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

// Another sky over one person. See custom_atmosphere.h.
//
// Three packets the client has always known do the work: SMSG_OVERRIDE_LIGHT on
// the light of the whole map (Mados lets that one count everywhere), SMSG_PLAY_MUSIC
// and SMSG_WEATHER. The client keeps the first two until it is told otherwise,
// whatever the person does next, so the server remembers who has them and takes
// them off. A person between two maps cannot hear it: theirs waits until they arrive.

#include "custom_atmosphere.h"

#include "Chat.h"
#include "ChatCommand.h"
#include "Configuration/Config.h"
#include "DBCStores.h"
#include "GameTime.h"
#include "Log.h"
#include "Map.h"
#include "MiscPackets.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "RBAC.h"
#include "ScriptMgr.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "Weather.h"

#include <algorithm>
#include <atomic>
#include <unordered_map>
#include <vector>

namespace
{
    using namespace Atmosphere;

    // The client reads "no music of the server's" as this: 0 would be silence.
    constexpr uint32 NO_MUSIC = 0xFFFFFFFF;
    constexpr uint32 MUSIC_AGAIN_MS = 20 * IN_MILLISECONDS;

    struct Worn
    {
        Owner By = 0;
        Mood What;
        uint32 MapId = 0;
        uint32 ZoneId = 0;
        uint32 Light = 0;           // the map's own, which the other one stands in for
        uint32 Until = 0;
        uint32 MusicAt = 0;
        bool Ending = false;        // to come off as soon as they can be told
        uint32 OutMs = 0;
    };

    std::atomic<bool> s_enabled{ true };
    Owner g_nextOwner = 0;
    std::unordered_map<ObjectGuid, Worn> g_worn;

    uint32 Now()
    {
        return GameTime::GetGameTimeMS();
    }

    void SendLight(Player* person, uint32 mapLight, uint32 light, uint32 ms)
    {
        if (!mapLight)
            return;
        WorldPackets::Misc::OverrideLight packet;
        packet.AreaLightID = int32(mapLight);
        packet.OverrideLightID = int32(light);
        packet.TransitionMilliseconds = int32(std::max<uint32>(1, ms));
        person->SendDirectMessage(packet.Write());
    }

    void SendMusic(Player* person, uint32 music)
    {
        person->SendDirectMessage(WorldPackets::Misc::PlayMusic(music).Write());
    }

    // Everything back to what the zone they are in says.
    void TakeBack(Player* person, Worn const& worn, char const* why)
    {
        if (worn.What.Light)
            SendLight(person, worn.Light, 0, worn.OutMs);
        if (worn.What.Music)
            SendMusic(person, NO_MUSIC);
        if (worn.What.Weather && person->GetMapId() == worn.MapId)
            person->GetMap()->SendZoneWeather(person->GetZoneId(), person);
        TC_LOG_INFO("scripts.atmosphere", "{}: light {}, music {}, weather {} taken off again ({}).", person->GetName(),
            worn.What.Light, worn.What.Music, worn.What.Weather, why);
    }

    // Why it cannot stay over them any longer, or null.
    char const* Broken(Player const* person, Worn const& worn, uint32 now)
    {
        if (!s_enabled)
            return "switched off";
        if (worn.Ending)
            return "over";
        if (person->GetMapId() != worn.MapId)
            return "another map";
        if (person->GetZoneId() != worn.ZoneId)
            return "left the zone";
        if (!person->IsAlive())
            return "died";
        if (person->InBattleground() || person->GetMap()->Instanceable())
            return "elsewhere";
        if (int32(now - worn.Until) >= 0)
            return "its time was up";
        return nullptr;
    }

    void Tick()
    {
        uint32 const now = Now();
        for (auto itr = g_worn.begin(); itr != g_worn.end(); )
        {
            Player* person = ObjectAccessor::FindPlayer(itr->first);
            if (!person)
            {
                // Logged out: the client threw it all away. Between maps: wait for them.
                itr = ObjectAccessor::FindConnectedPlayer(itr->first) ? std::next(itr) : g_worn.erase(itr);
                continue;
            }
            Worn& worn = itr->second;
            if (char const* why = Broken(person, worn, now))
            {
                TakeBack(person, worn, why);
                itr = g_worn.erase(itr);
                continue;
            }
            // A track ends before an event does. Asking for the one that is playing changes nothing.
            if (worn.What.Music && now - worn.MusicAt >= MUSIC_AGAIN_MS)
            {
                worn.MusicAt = now;
                SendMusic(person, worn.What.Music);
            }
            ++itr;
        }
    }
}

Atmosphere::Owner Atmosphere::NewOwner()
{
    if (!++g_nextOwner)
        ++g_nextOwner;
    return g_nextOwner;
}

bool Atmosphere::Put(Player* person, Owner owner, Mood const& mood, uint32 seconds, bool insist)
{
    if (!s_enabled || !owner || !seconds || !person || !person->IsInWorld() || !person->IsAlive() ||
        person->InBattleground() || person->GetMap()->Instanceable())
        return false;

    auto const had = g_worn.find(person->GetGUID());
    if (had != g_worn.end() && !had->second.Ending && had->second.By != owner && !insist)
        return false;

    uint32 const now = Now();
    Worn worn;
    worn.By = owner;
    worn.What = mood;
    worn.MapId = person->GetMapId();
    worn.ZoneId = person->GetZoneId();
    worn.Light = GetDefaultMapLight(worn.MapId);
    worn.Until = now + seconds * IN_MILLISECONDS;
    worn.MusicAt = now;
    worn.OutMs = mood.OutMs;

    Mood before;
    if (had != g_worn.end() && had->second.MapId == worn.MapId)
        before = had->second.What;

    if (mood.Light != before.Light)
        SendLight(person, worn.Light, mood.Light, mood.Light ? mood.InMs : mood.OutMs);
    if (mood.Music != before.Music)
        SendMusic(person, mood.Music ? mood.Music : NO_MUSIC);
    if (mood.Weather)
        person->SendDirectMessage(WorldPackets::Misc::Weather(WeatherState(mood.Weather), mood.Grade, false).Write());
    else if (before.Weather)
        person->GetMap()->SendZoneWeather(worn.ZoneId, person);
    if (mood.Sound)
        Play(person, mood.Sound);

    g_worn[person->GetGUID()] = worn;
    TC_LOG_INFO("scripts.atmosphere", "{}: light {}, music {}, weather {} for {} s.", person->GetName(), mood.Light, mood.Music,
        mood.Weather, seconds);
    return true;
}

void Atmosphere::Lift(ObjectGuid guid, Owner owner, int32 outMs)
{
    auto const itr = g_worn.find(guid);
    if (itr == g_worn.end() || itr->second.By != owner)
        return;
    if (outMs >= 0)
        itr->second.OutMs = uint32(outMs);
    if (Player* person = ObjectAccessor::FindPlayer(guid))
    {
        TakeBack(person, itr->second, "lifted");
        g_worn.erase(itr);
    }
    else
        itr->second.Ending = true;
}

void Atmosphere::LiftAll(Owner owner, int32 outMs)
{
    std::vector<ObjectGuid> people;
    for (auto const& [guid, worn] : g_worn)
        if (worn.By == owner)
            people.push_back(guid);
    for (ObjectGuid guid : people)
        Lift(guid, owner, outMs);
}

bool Atmosphere::IsOver(ObjectGuid guid, Owner owner)
{
    auto const itr = g_worn.find(guid);
    return itr != g_worn.end() && itr->second.By == owner && !itr->second.Ending;
}

void Atmosphere::Wear(Unit* who, Look look, uint32 seconds)
{
    if (!s_enabled || !seconds || !who || !who->IsInWorld() || !who->IsAlive() || !sSpellMgr->GetSpellInfo(look))
        return;
    // Never without an end: a bot that logs out in it keeps what is left, not a life sentence.
    if (Aura* aura = who->AddAura(look, who))
    {
        aura->SetMaxDuration(int32(seconds * IN_MILLISECONDS));
        aura->SetDuration(int32(seconds * IN_MILLISECONDS));
    }
}

void Atmosphere::TakeOff(Unit* who, Look look)
{
    if (who)
        who->RemoveAurasDueToSpell(look, who->GetGUID());
}

bool Atmosphere::IsOn()
{
    return s_enabled;
}

void Atmosphere::Play(Player* person, uint32 soundId)
{
    if (s_enabled && person && soundId)
        person->PlayDirectSound(soundId, person);
}

class custom_atmosphere_world : public WorldScript
{
public:
    custom_atmosphere_world() : WorldScript("custom_atmosphere_world") { }

    void OnConfigLoad(bool /*reload*/) override
    {
        s_enabled = sConfigMgr->GetBoolDefault("Centurion.Atmosphere.Enable", true);
    }

    void OnUpdate(uint32 diff) override
    {
        if (g_worn.empty() || (_wait += diff) < 250)
            return;
        _wait = 0;
        Tick();
    }

private:
    uint32 _wait = 0;
};

using namespace Trinity::ChatCommands;

class custom_atmosphere_commands : public CommandScript
{
public:
    custom_atmosphere_commands() : CommandScript("custom_atmosphere_commands") { }

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable moodTable =
        {
            { "show", HandleShow, rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "look", HandleLook, rbac::RBAC_PERM_COMMAND_GM, Console::No },
            { "off",  HandleOff,  rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "list", HandleList, rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
        };
        static ChatCommandTable commandTable =
        {
            { "mood", moodTable },
        };
        return commandTable;
    }

    static Owner Mine()
    {
        static Owner const owner = NewOwner();
        return owner;
    }

    // .mood show <person> <light> [music] [weather] [grade] - ten minutes of it.
    static bool HandleShow(ChatHandler* handler, PlayerIdentifier target, uint32 light, Optional<uint32> music, Optional<uint32> weather,
        Optional<float> grade)
    {
        if (light && !sLightStore.LookupEntry(light))
        {
            handler->PSendSysMessage("There is no light %u.", light);
            return false;
        }
        Mood mood;
        mood.Light = light;
        mood.Music = music.value_or(0);
        mood.Weather = weather.value_or(0);
        mood.Grade = grade.value_or(0.5f);
        mood.InMs = mood.OutMs = 1500;
        bool const done = Put(target.GetConnectedPlayer(), Mine(), mood, 10 * MINUTE, true);
        handler->SendSysMessage(done ? "Done." : "Not there, not now.");
        return done;
    }

    // .mood look <spell> [seconds] - on whoever is targeted.
    static bool HandleLook(ChatHandler* handler, uint32 look, Optional<uint32> seconds)
    {
        Unit* who = handler->getSelectedUnit();
        if (!who)
            return false;
        Wear(who, Atmosphere::Look(look), seconds.value_or(60));
        return true;
    }

    static bool HandleOff(ChatHandler* /*handler*/, PlayerIdentifier target)
    {
        auto const itr = g_worn.find(target.GetGUID());
        if (itr != g_worn.end())
            Lift(target.GetGUID(), itr->second.By);
        return true;
    }

    static bool HandleList(ChatHandler* handler)
    {
        handler->PSendSysMessage("Moods: %s, %u people.", s_enabled ? "on" : "OFF", uint32(g_worn.size()));
        for (auto const& [guid, worn] : g_worn)
            handler->PSendSysMessage("  %s: light %u, music %u, weather %u, %d s left", guid.ToString().c_str(), worn.What.Light,
                worn.What.Music, worn.What.Weather, int32(worn.Until - Now()) / 1000);
        return true;
    }
};

void AddSC_custom_atmosphere()
{
    new custom_atmosphere_world();
    new custom_atmosphere_commands();
}
