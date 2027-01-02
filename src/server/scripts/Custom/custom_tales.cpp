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

// The realm's tales. See custom_tales.h for what they are; this is how. The
// words are in custom_tales_lines.cpp.
//
// --- threads ----------------------------------------------------------------
//
// Everything that decides anything runs on the world thread, maps idle: the
// director, the scenes, the recruits, the memory. Map threads only look a bot
// up in g_cast (is it playing a part, may it die of this blow) and leave a note
// in g_notes about what happened; the next tick reads the notes.
//
// --- one tale ----------------------------------------------------------------
//
//   Gather    the cast is landed 210 yards out, unseen by anybody
//   Approach  and walks in - to the person, or to a spot in front of them
//   Play      speech, in beats
//   Ask       waiting for a nod or a shake of the head
//   Fight     somebody and the person; or Spar, two of the cast
//   Kneel     a beaten character, waiting to hear which it is
//   Flee      a coward on the run
//   Leave     off down the road, and then it is an ordinary bot again
//
// The person can break into any of it by hitting somebody.

#include "custom_tales.h"

#include "custom_atmosphere.h"
#include "custom_barracks_hardcore.h"
#include "custom_bounty_board.h"
#include "custom_challenge.h"
#include "custom_gossip.h"
#include "custom_hirelings.h"
#include "custom_nemesis.h"
#include "custom_odd_gear.h"
#include "custom_timeslip.h"
#include "Playerbot/Pve/PlayerbotPveManager.h"
#include "Playerbot/Pvp/PlayerbotPvpCore.h"
#include "Playerbot/Pvp/PlayerbotResourceGovernor.h"

#include "CharacterCache.h"
#include "Chat.h"
#include "ChatCommand.h"
#include "Containers.h"
#include "Configuration/Config.h"
#include "DatabaseEnv.h"
#include "DBCStores.h"
#include "GameObject.h"
#include "GameObjectAI.h"
#include "GameTime.h"
#include "Group.h"
#include "Item.h"
#include "Log.h"
#include "ItemEnchantmentMgr.h"
#include "Mail.h"
#include "Map.h"
#include "MapManager.h"
#include "Miscellaneous/RolledGear.h"
#include "Miscellaneous/Hirelings.h"
#include "Miscellaneous/PairStance.h"
#include "Miscellaneous/StoryQuests.h"
#include "Miscellaneous/TournamentMode.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "PassiveAI.h"
#include "QuestDef.h"
#include "Pet.h"
#include "Player.h"
#include "Random.h"
#include "RBAC.h"
#include "ScriptMgr.h"
#include "Spell.h"
#include "SpellAuras.h"
#include "SpellHistory.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "StringFormat.h"
#include "Unit.h"
#include "Util.h"
#include "World.h"
#include "WorldSession.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <deque>
#include <functional>
#include <limits>
#include <list>
#include <map>
#include <mutex>
#include <set>
#include <shared_mutex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace
{
    using Tales::Moment;
    using Tales::Tale;
    using PairStance::Stance;
    using playerbot::PveManager;
    using playerbot::PvpCore;

    // ---------------------------------------------------------------- switches

    struct Config
    {
        bool Enabled = false;
        std::set<Tale> Off;
        uint32 FirstMinutes = 3;
        uint32 MinMinutes = 8;
        uint32 MaxMinutes = 18;
        uint32 MaxAtOnce = 6;
        uint32 RivalChance = 50;
        uint32 PeacefulFights = 35;     // % of its usual rate, for somebody whose War Mode is off
        uint32 PeacefulGangs = 2;
        uint32 LevelsBelow = 2;
        uint32 LevelsAbove = 2;
        bool Attack = true;
        bool Keepsakes = true;          // the odd things they leave behind
        uint32 OddGearChance = 10;      // and how often it is something to wear
        bool Adventures = true;         // four of them go on, for whoever nods
        uint32 AdventureHours = 3;      // between the Don's jobs
        uint32 AdventureMinutes = 30;   // between the rest of it
        uint32 AdventureDays = 30;      // before one that is over can begin again
        bool LootNeedsWarMode = true;
        uint32 LastWordsChance = 15;
        uint32 BloodDebtChance = 25;
        uint32 CopperPerLevel = 1500;
        bool Recruits = true;
        uint32 RecruitMinutes = 30;
        uint32 OfferChance = 40;
        uint32 BetrayChance = 12;
        uint32 CampfireObject = 29784;
        uint32 GraveObject = 192256;
        uint32 WagonObject = 186807;
        uint32 WagonTrapChance = 67;
        uint32 SecretCopperPerLevel = 500;  // 0: there are none
        uint32 ErrandMinutes = 20;
        uint32 RivalJoinsChance = 60;
        uint32 RepeatHours = 3;
        std::vector<uint32> Battlegrounds;  // where a crew may call somebody out to
        uint32 ArenaChance = 50;
        float Stakes = 2.0f;
        struct Place { uint32 MapId = 0; float X = 0.0f, Y = 0.0f, Z = 0.0f, Yards = 0.0f; };
        std::vector<Place> QuietPlaces;     // no tale begins for anybody in one
        bool Asides = true;
        std::set<Tales::Aside> AsidesOff;
        uint32 AsideMinMinutes = 3;
        uint32 AsideMaxMinutes = 7;
        uint32 AsidesAtOnce = 5;
        std::set<std::string> ZoneScenesOff;
        uint32 ZoneChance = 75;
        uint32 ZoneRepeatHours = 20;
    };

    Config s_cfg;
    bool s_tablesReady = false;

    void LoadConfig()
    {
        Config c;
        c.Enabled = sConfigMgr->GetBoolDefault("Centurion.Tales.Enable", false);
        std::istringstream off(sConfigMgr->GetStringDefault("Centurion.Tales.Off", ""));
        for (std::string key; std::getline(off, key, ','); )
        {
            key.erase(std::remove_if(key.begin(), key.end(), [](unsigned char ch) { return std::isspace(ch) != 0; }), key.end());
            if (Tale const tale = Tales::FromKey(key); tale != Tale::Any)
                c.Off.insert(tale);
            else if (!key.empty())
                TC_LOG_ERROR("scripts.tales", "Centurion.Tales.Off names '{}', which is no tale.", key);
        }
        auto const number = [](char const* key, int32 def, int32 low, int32 high)
        {
            return uint32(std::clamp(sConfigMgr->GetIntDefault(key, def), low, high));
        };
        c.FirstMinutes = number("Centurion.Tales.FirstMinutes", 3, 0, 1440);
        c.MinMinutes = number("Centurion.Tales.MinMinutes", 8, 1, 1440);
        c.MaxMinutes = std::max(c.MinMinutes, number("Centurion.Tales.MaxMinutes", 18, 1, 1440));
        c.MaxAtOnce = number("Centurion.Tales.MaxAtOnce", 6, 0, 50);
        c.Asides = sConfigMgr->GetBoolDefault("Centurion.Tales.Asides.Enable", true);
        c.AsideMinMinutes = number("Centurion.Tales.Asides.MinMinutes", 3, 1, 600);
        c.AsideMaxMinutes = std::max(c.AsideMinMinutes, number("Centurion.Tales.Asides.MaxMinutes", 7, 1, 600));
        c.AsidesAtOnce = number("Centurion.Tales.Asides.MaxAtOnce", 5, 0, 50);
        std::istringstream asidesOff(sConfigMgr->GetStringDefault("Centurion.Tales.Asides.Off", ""));
        for (std::string key; std::getline(asidesOff, key, ','); )
        {
            key.erase(std::remove_if(key.begin(), key.end(), [](unsigned char ch) { return std::isspace(ch) != 0; }), key.end());
            if (Tales::Aside const aside = Tales::AsideFromKey(key); aside != Tales::Aside::Any)
                c.AsidesOff.insert(aside);
            else if (key.find('.') != std::string::npos)
                c.ZoneScenesOff.insert(key);
            else if (!key.empty())
                TC_LOG_ERROR("scripts.tales", "Centurion.Tales.Asides.Off names '{}', which is no aside.", key);
        }
        c.ZoneChance = number("Centurion.Tales.Asides.ZoneChance", 75, 0, 100);
        c.ZoneRepeatHours = number("Centurion.Tales.Asides.ZoneRepeatHours", 20, 0, 168);
        c.RivalChance = number("Centurion.Tales.RivalChance", 50, 0, 100);
        c.PeacefulFights = number("Centurion.Tales.WarModeOff.FightPercent", 35, 0, 100);
        c.PeacefulGangs = number("Centurion.Tales.WarModeOff.GangPercent", 2, 0, 100);
        c.LevelsBelow = number("Centurion.Tales.LevelsBelow", 2, 0, 80);
        c.LevelsAbove = number("Centurion.Tales.LevelsAbove", 2, 0, 80);
        c.Attack = sConfigMgr->GetBoolDefault("Centurion.Tales.Attack", true);
        c.Keepsakes = sConfigMgr->GetBoolDefault("Centurion.Tales.Keepsakes", true);
        c.OddGearChance = uint32(std::clamp(sConfigMgr->GetIntDefault("Centurion.Tales.OddGearChance", 10), 0, 100));
        c.Adventures = sConfigMgr->GetBoolDefault("Centurion.Tales.Adventures.Enable", true);
        c.AdventureHours = number("Centurion.Tales.Adventures.Hours", 3, 0, 168);
        c.AdventureMinutes = number("Centurion.Tales.Adventures.Minutes", 30, 0, 1440);
        c.AdventureDays = number("Centurion.Tales.Adventures.AgainDays", 30, 1, 3650);
        c.LootNeedsWarMode = sConfigMgr->GetBoolDefault("Centurion.Tales.LootNeedsWarMode", true);
        c.LastWordsChance = number("Centurion.Tales.LastWordsChance", 15, 0, 100);
        c.BloodDebtChance = number("Centurion.Tales.BloodDebtChance", 25, 0, 100);
        c.CopperPerLevel = number("Centurion.Tales.Sellsword.CopperPerLevel", 1500, 0, 1000000);
        c.Recruits = sConfigMgr->GetBoolDefault("Centurion.Tales.Recruits.Enable", true);
        c.RecruitMinutes = number("Centurion.Tales.Recruits.Minutes", 30, 1, 1440);
        c.OfferChance = number("Centurion.Tales.Recruits.OfferChance", 40, 0, 100);
        c.BetrayChance = number("Centurion.Tales.Recruits.BetrayChance", 12, 0, 100);
        c.CampfireObject = number("Centurion.Tales.CampfireObject", 29784, 0, 100000000);
        c.GraveObject = number("Centurion.Tales.GraveObject", 192256, 0, 100000000);
        c.WagonObject = number("Centurion.Tales.WagonObject", 186807, 0, 100000000);
        c.WagonTrapChance = number("Centurion.Tales.Wagon.TrapChance", 67, 0, 100);
        c.ErrandMinutes = number("Centurion.Tales.Errands.Minutes", 20, 5, 120);
        c.RivalJoinsChance = number("Centurion.Tales.Errands.RivalJoinsChance", 60, 0, 100);
        c.RepeatHours = number("Centurion.Tales.RepeatHours", 3, 0, 168);
        std::istringstream places(sConfigMgr->GetStringDefault("Centurion.Tales.Challenge.Battlegrounds", "100,101,102,106"));
        for (std::string type; std::getline(places, type, ','); )
            if (int const id = std::atoi(type.c_str()); id > 0)
                c.Battlegrounds.push_back(uint32(id));
        c.ArenaChance = number("Centurion.Tales.Challenge.ArenaChance", 50, 0, 100);
        c.Stakes = std::clamp(sConfigMgr->GetFloatDefault("Centurion.Tales.Challenge.Reward", 2.0f), 1.0f, 10.0f);
        c.SecretCopperPerLevel = number("Centurion.Tales.Secrets.CopperPerLevel", 500, 0, 1000000);
        std::istringstream quiet(sConfigMgr->GetStringDefault("Centurion.Tales.QuietPlaces", "571 4010 7328 179 60"));
        for (std::string entry; std::getline(quiet, entry, ','); )
        {
            if (entry.find_first_not_of(" \t") == std::string::npos)
                continue;
            Config::Place place;
            std::istringstream fields(entry);
            if (fields >> place.MapId >> place.X >> place.Y >> place.Z >> place.Yards && place.Yards > 0.0f)
                c.QuietPlaces.push_back(place);
            else
                TC_LOG_ERROR("scripts.tales", "Centurion.Tales.QuietPlaces: '{}' is not 'map x y z yards'.", entry);
        }
        s_cfg = c;
    }

    // Peace is a stance, and the notices' kill switch takes every stance away:
    // without it a tale's bots would be plain targets, or untouchable.
    bool On()
    {
        return s_cfg.Enabled && s_tablesReady && PairStance::IsEnabled();
    }

    // ---------------------------------------------------------------- who is who

    // On a test realm a few bots can stand in for people (.tales person), so
    // tales can be watched from the log with nobody logged in. Never saved.
    std::array<std::atomic<uint64>, 24> g_testPeople{};
    std::atomic<bool> g_testPeaceful{ false };  // their War Mode is off
    std::atomic<bool> g_testStrong{ false };    // they barely feel a blow, so they win
    std::atomic<bool> g_testHurry{ false };     // whoever talks to them talks three times as fast

    bool IsTestPerson(Player const* player)
    {
        if (!player || !g_testPeople[0].load(std::memory_order_relaxed))
            return false;
        uint64 const raw = player->GetGUID().GetRawValue();
        return std::any_of(g_testPeople.begin(), g_testPeople.end(), [raw](std::atomic<uint64> const& one)
        {
            return one.load(std::memory_order_relaxed) == raw;
        });
    }

    bool IsPerson(Player const* player)
    {
        if (IsTestPerson(player))
            return true;
        if (!player || player->IsGameMaster() || BarracksHardcore::IsPlayerbot(player))
            return false;
        WorldSession const* session = player->GetSession();
        return session && !session->IsTransientPlayerSession() && !session->IsVirtualSession();
    }

    bool IsWorldBot(Player const* player)
    {
        if (!player || IsTestPerson(player) || !BarracksHardcore::IsPlayerbot(player))
            return false;
        WorldSession const* session = player->GetSession();
        return session && !session->IsTransientPlayerSession();
    }

    bool InOpenWorld(Player const* player)
    {
        Map const* map = player ? player->FindMap() : nullptr;
        return map && !map->Instanceable() && !player->pvpInfo.IsInFFAPvPAreaByMap;
    }

    // Whether a character may be the one to start it.
    bool MayAttack(Player const* person, Player const* bot)
    {
        if (!s_cfg.Attack || !person || !bot || !person->IsAlive() || person->isAFK() || person->duel)
            return false;
        if (IsTestPerson(person))
            return !g_testPeaceful.load();
        if (!BarracksHardcore::IsWarModeOptedIn(person) || BarracksHardcore::IsWarModePaused(person) ||
            !BarracksHardcore::IsOpenWorldPvpZone(person->GetZoneId()))
            return false;
        return bot->GetLevel() <= person->GetLevel() + s_cfg.LevelsAbove + 1u;
    }

    // ---------------------------------------------------------------- the memory

    enum class Last : uint8
    {
        None = 0, ItWon, YouWon, Spared, Mocked, YouFled, ItFled, Helped, Met, Found,
        Bereaved            // you killed somebody of theirs, whose name is in How
    };

    struct Bond
    {
        uint32 Person = 0;
        uint32 Bot = 0;
        Tale Persona = Tale::Any;       // the character it is, if it is one
        uint32 Met = 0;
        uint32 YouKilled = 0;
        uint32 ItKilled = 0;
        uint32 Spared = 0;
        uint32 Helped = 0;
        uint32 Hate = 0;
        Last Outcome = Last::None;
        std::string How;                // how the person last killed it: "with Fireball"
        uint32 ZoneId = 0;
        time_t At = 0;
    };

    // World thread only.
    std::map<uint32, std::map<uint32, Bond>> g_bonds;    // person -> bot
    std::unordered_map<uint32, Tale> g_personas;         // bot -> who it is, for everybody

    Bond& BondOf(Player const* person, ObjectGuid bot)
    {
        Bond& bond = g_bonds[person->GetGUID().GetCounter()][bot.GetCounter()];
        bond.Person = person->GetGUID().GetCounter();
        bond.Bot = bot.GetCounter();
        return bond;
    }

    void SaveBond(Bond const& bond, bool testing)
    {
        if (!s_tablesReady || testing)
            return;
        std::string how = bond.How;
        CharacterDatabase.EscapeString(how);
        CharacterDatabase.PExecute(
            "REPLACE INTO character_tales_bond (person, bot, persona, met, youKilled, itKilled, spared, helped, hate, "
            "outcome, how, zoneId, at) VALUES ({}, {}, {}, {}, {}, {}, {}, {}, {}, {}, '{}', {}, {})",
            bond.Person, bond.Bot, uint32(bond.Persona), bond.Met, bond.YouKilled, bond.ItKilled, bond.Spared,
            bond.Helped, bond.Hate, uint32(bond.Outcome), how, bond.ZoneId, uint32(bond.At));
    }

    // Which tales an account has seen, and when. By the clock on the wall:
    // logging out, another character or a restart make none of them new again.
    std::unordered_map<uint32, std::map<Tale, time_t>> g_seen;

    time_t SeenAgo(uint32 account, Tale tale)
    {
        auto const who = g_seen.find(account);
        if (who == g_seen.end())
            return std::numeric_limits<time_t>::max();
        auto const what = who->second.find(tale);
        return what == who->second.end() ? std::numeric_limits<time_t>::max() : GameTime::GetGameTime() - what->second;
    }

    // Everybody who would be watching: them, and whoever is beside them.
    template<typename Fn>
    void ForAudience(Player* person, Fn&& fn)
    {
        fn(person);
        if (Map* map = person->FindMap())
            for (auto const& reference : map->GetPlayers())
                if (Player* other = reference.GetSource(); other && other != person && IsPerson(other) && other->GetDistance(person) < 80.0f)
                    fn(other);
    }

    bool SeenLately(Player* person, Tale tale)
    {
        bool seen = false;
        ForAudience(person, [&seen, tale](Player* one)
        {
            seen |= SeenAgo(one->GetSession()->GetAccountId(), tale) < time_t(s_cfg.RepeatHours) * HOUR;
        });
        return seen;
    }

    void MarkSeen(Player* person, Tale tale)
    {
        ForAudience(person, [tale](Player* one)
        {
            uint32 const account = one->GetSession()->GetAccountId();
            g_seen[account][tale] = GameTime::GetGameTime();
            if (s_tablesReady && !IsTestPerson(one))
                CharacterDatabase.PExecute("REPLACE INTO character_tales_seen (account, tale, at) VALUES ({}, '{}', {})",
                    account, Tales::KeyOf(tale), uint32(GameTime::GetGameTime()));
        });
    }

    // What the realm has seen lately: camp talk, and who lies in the graves.
    struct Deed
    {
        std::string Killer;
        std::string Victim;
        ObjectGuid KillerGuid;
        ObjectGuid VictimGuid;
        uint32 ZoneId = 0;
    };
    std::deque<Deed> g_deeds;

    // ---------------------------------------------------------------- the cast, as the map threads see it

    struct CastInfo
    {
        uint32 Scene = 0;               // 0 for a recruit, or one on its way out
        bool Recruit = false;
        bool CanYield = false;          // the killing blow puts it on its knees instead
        uint32 GraceUntil = 0;          // blows already in the air when it yielded
        bool Beaten = false;            // by another of the cast; said once
        std::vector<uint64> Foes;       // people it is already fighting
        std::string How;
        uint32 FireAt = 0;              // when a person last burned it
        uint8 Strength = 100;           // per cent of a blow that reaches a person
        uint8 Mends = 100;              // and of what heals it
    };

    std::shared_mutex g_castLock;
    std::unordered_map<uint64, CastInfo> g_cast;
    std::atomic<bool> g_anyCast{ false };

    template <class Fn>
    void EditCast(ObjectGuid bot, Fn&& fn)
    {
        std::unique_lock<std::shared_mutex> guard(g_castLock);
        fn(g_cast[bot.GetRawValue()]);
        g_anyCast.store(true, std::memory_order_relaxed);
    }

    void DropCast(ObjectGuid bot)
    {
        std::unique_lock<std::shared_mutex> guard(g_castLock);
        g_cast.erase(bot.GetRawValue());
        g_anyCast.store(!g_cast.empty(), std::memory_order_relaxed);
    }

    std::string HowOf(ObjectGuid bot)
    {
        std::shared_lock<std::shared_mutex> guard(g_castLock);
        auto const itr = g_cast.find(bot.GetRawValue());
        return itr != g_cast.end() ? itr->second.How : std::string();
    }

    enum class NoteKind : uint8 { Hit, Beaten, Yielded, Death, Healed, Emote, Speech, Fire, Click };

    struct Note
    {
        NoteKind Kind = NoteKind::Hit;
        ObjectGuid Who;                 // the bot, or the one who died; the person for Emote and Speech
        ObjectGuid By;                  // the person; whoever killed; the emote's target
        std::string WhoName;
        std::string ByName;
        std::string Text;
        uint32 Value = 0;               // the emote, or the zone
        bool OfPerson = false;          // a person died
        bool Loud = false;              // yelled
        uint32 MapId = 0;               // where a fire was set
        float X = 0.0f, Y = 0.0f, Z = 0.0f;
    };

    std::mutex g_notesLock;
    std::vector<Note> g_notes;

    void Leave(Note&& note)
    {
        std::lock_guard<std::mutex> guard(g_notesLock);
        g_notes.push_back(std::move(note));
    }

    // ---------------------------------------------------------------- a tale

    enum class Phase : uint8 { Gather, Approach, Play, Ask, Fight, Spar, Kneel, Flee, Leave, Done };

    struct Actor
    {
        ObjectGuid Guid;
        std::string Name;
        uint8 Side = 0;                 // 1: the pack, the captors, the provosts
        bool Fights = true;             // false for a herald, and a captive in ropes
        bool Dead = false;
        bool Gone = false;
        bool SaidMid = false;
        bool SaidLow = false;
        std::set<uint64> Touched;       // people it holds a stance with
        ObjectGuid Target;              // who it is fighting
        // In an adventure (custom_tales_adventures.inl).
        uint8 Role = 0;                 // which of them it is, whoever else is there
        uint32 Display = 0;
        float Scale = 1.0f;
        bool Veiled = false;            // not to be seen yet, or any more
        bool Landed = false;
        float F = 0.0f, R = 0.0f;       // where it stands
        float StillX = 0.0f, StillY = 0.0f;
        uint32 StillSince = 0;          // it has not moved a yard since

        bool Here() const { return !Dead && !Gone; }
    };

    struct Scene;
    using Step = std::function<void(Scene&)>;

    struct Beat
    {
        uint32 Due = 0;
        Step Do;
    };

    struct Scene
    {
        uint32 Id = 0;
        Tale What = Tale::Any;
        ObjectGuid Person;
        std::string PersonName;
        bool Testing = false;
        bool Forced = false;
        bool Near = false;              // a test: landed close, in plain sight
        std::vector<Actor> Cast;
        Phase Now = Phase::Gather;
        uint32 PhaseSince = 0;
        uint32 Until = 0;
        uint32 Ticked = 0;              // when it was last looked at
        uint32 Held = 0;                // how long it has waited for a fight of theirs
        uint8 Tries = 0;
        PveManager::SceneRefusals Refusals;     // why the cast could not be landed so far
        bool AtSpot = false;            // staged on a spot, not at the person's side
        bool SpotFound = false;
        float X = 0.0f, Y = 0.0f, Z = 0.0f, O = 0.0f;
        uint32 NextAim = 0;
        std::deque<Beat> Beats;
        uint32 Cursor = 0;              // when the last thing said so far is over
        Step OnYes, OnNo, OnQuiet;
        ObjectGuid Answerer;            // whose answer that was
        bool ToldOff = false;           // somebody it had not asked has been told so
        std::string Other, Killer;      // {other} and {killer}
        ObjectGuid KillerGuid;
        uint32 FarSince = 0;
        uint32 NextTarget = 0;
        bool Watching = false;          // a debt waiting for its moment
        bool Flag = false;              // the tale's own
        bool Found = false;             // its secret is out
        bool Gifted = false;            // it has left them something, or had nothing to leave
        bool SaidFacing = false;        // they have looked at it since it asked
        uint8 Story = 0;                // which of its stories
        ObjectGuid Rival;               // who a grudge is about; who the hunters are after
        WorldLocation Goal;             // where somebody wants to be walked
        uint32 Place = 0;               // the battleground a crew has booked
        bool Quarry = false;            // waits where it is, however long that takes
        Atmosphere::Owner Sky = 0;      // what is over those who are in it
        bool OwnSky = false;            // a beat put it there, not the phase
        uint32 Looks = 0;               // and on the cast
        // A wagon's (custom_tales_wagon.inl).
        bool Trap = false;              // nobody is hurt, and there are more of them
        bool Accused = false;           // they have said so to somebody honest
        bool Called = false;            // and heard somebody under it
        uint8 Stage = 0;
        uint8 Told = 0;                 // how much it has said on the way
        uint32 WaitSince = 0;           // for them to catch up
        float Yards = 0.0f;             // how far it was
        std::set<std::string> Said;
        // An adventure's (custom_tales_adventures.inl).
        bool AtSite = false;            // it is played at a place, and waits there
        bool Dressed = false;           // and the place looks like it
        bool Hot = false;               // it does not wait for them to finish some other fight
        bool Closing = false;           // the last of this sitting: nothing they do changes it
        uint8 Pass = 0;                 // how far this sitting has got
        uint8 Walker = 0;               // what comes after them is doing
        uint8 Strikes = 0;              // at somebody who meant no harm
        uint8 Landings = 0;             // how often it was brought here again, for not getting there
        uint32 Heard = 0;               // a nod before this was about something else
        uint32 Count = 0;
        uint32 Mark = 0;
        uint32 Next = 0;
        std::vector<Beat> Timers;       // beside the speech, not after it
        std::vector<ObjectGuid> Props;
        std::map<std::string, std::string> Words;
    };

    std::list<Scene> g_scenes;
    uint32 g_nextScene = 0;

    // Bots on their way out: at peace with whoever they met, for a little while.
    struct Lingering
    {
        ObjectGuid Bot;
        std::set<uint64> People;
        uint32 Until = 0;
        bool Fighting = false;
        ObjectGuid Story = ObjectGuid::Empty;   // whose adventure it was in, and may be wanted for again
    };
    std::vector<Lingering> g_lingering;

    struct Recruit
    {
        ObjectGuid Bot;
        ObjectGuid Person;
        std::string Name;
        Tale What = Tale::Any;
        bool Testing = false;
        uint32 Until = 0;
        uint32 NextTalk = 0;
        uint32 BetrayAt = 0;            // 0: it is honest
        uint32 FarSince = 0;
        uint32 AwayUntil = 0;           // they are fighting a match, and coming back
        uint32 NextLanding = 0;
        uint32 KillLineAt = 0;
        std::string NextLine;           // said once the fighting stops
        std::string Other;              // {other}: an errand's
    };
    std::list<Recruit> g_recruits;

    struct PersonState
    {
        uint32 NextAt = 0;
        std::deque<Tale> Recent;
        std::string DebtFor;            // somebody they killed, whose friends are coming
        uint32 DebtDue = 0;
        uint32 LastWordsAt = 0;
    };
    std::unordered_map<uint64, PersonState> g_people;

    uint32 Now()
    {
        return GameTime::GetGameTimeMS();
    }

    Player* Find(ObjectGuid guid)
    {
        Player* player = ObjectAccessor::FindPlayer(guid);
        return player && player->IsInWorld() ? player : nullptr;
    }

    Player* PersonOf(Scene const& scene)
    {
        return Find(scene.Person);
    }

    Player* BotOf(Scene const& scene, size_t i)
    {
        return i < scene.Cast.size() && !scene.Cast[i].Gone ? Find(scene.Cast[i].Guid) : nullptr;
    }

    // The one who speaks for the tale: the first still standing.
    size_t Voice(Scene const& scene, uint8 side = 255)
    {
        for (size_t i = 0; i < scene.Cast.size(); ++i)
            if (scene.Cast[i].Here() && (side == 255 || scene.Cast[i].Side == side))
                return i;
        return 0;
    }

    uint32 Standing(Scene const& scene, uint8 side)
    {
        uint32 count = 0;
        for (Actor const& actor : scene.Cast)
            if (actor.Here() && actor.Side == side && actor.Fights)
                ++count;
        return count;
    }

    // ---------------------------------------------------------------- the words

    std::string Times(uint32 count)
    {
        switch (count)
        {
            case 0: return "never";
            case 1: return "once";
            case 2: return "twice";
            default: return std::to_string(count) + " times";
        }
    }

    std::string Money(uint32 copper)
    {
        uint32 const gold = copper / GOLD, silver = copper % GOLD / SILVER;
        if (gold && silver)
            return Trinity::StringFormat("{} gold and {} silver", gold, silver);
        if (gold)
            return Trinity::StringFormat("{} gold", gold);
        return Trinity::StringFormat("{} silver", std::max<uint32>(1, silver));
    }

    uint32 PriceFor(Player const* person)
    {
        return std::max<uint32>(SILVER, person->GetLevel() * s_cfg.CopperPerLevel);
    }

    std::string WeaponName(Player const* person)
    {
        Item const* weapon = person->GetWeaponForAttack(BASE_ATTACK);
        return weapon && weapon->GetTemplate() ? weapon->GetTemplate()->Name1 : std::string("pair of fists");
    }

    std::string Gossip(uint32 zoneId)
    {
        if (!g_deeds.empty() && urand(0, 3))
        {
            Deed const& deed = g_deeds[urand(0, uint32(g_deeds.size()) - 1)];
            std::string const zone = BountyBoard::ZoneName(deed.ZoneId);
            switch (urand(0, 3))
            {
                case 0: return Trinity::StringFormat("{} put {} in the ground, out in {}. Didn't even stop to go through the pockets.", deed.Killer, deed.Victim, zone);
                case 1: return Trinity::StringFormat("Somebody found {} in {}. What was left. They're saying it was {}.", deed.Victim, zone, deed.Killer);
                case 2: return Trinity::StringFormat("Don't go near {} for a while. {} is out there, and {} already found out.", zone, deed.Killer, deed.Victim);
                default: return Trinity::StringFormat("I knew {}. Good sort. And then {} came along, and that was that.", deed.Victim, deed.Killer);
            }
        }
        return Tales::ZoneLore(zoneId).Deed;
    }

    void Put(std::string& text, char const* token, std::string const& value)
    {
        for (size_t at = text.find(token); at != std::string::npos; at = text.find(token, at + value.size()))
        {
            text.replace(at, std::strlen(token), value);
            // The start of a sentence, though not after a pause ("so... the Defias").
            if (!value.empty() && at >= 2 && text[at - 1] == ' ' && (text[at - 2] == '!' || text[at - 2] == '?' ||
                (text[at - 2] == '.' && (at < 3 || text[at - 3] != '.'))))
                text[at] = char(std::toupper(static_cast<unsigned char>(text[at])));
            // "A orc" is no way to begin a poem.
            if (!value.empty() && std::strchr("aeiouAEIOU", value[0]) && at >= 2 && text[at - 1] == ' ' &&
                (text[at - 2] == 'a' || text[at - 2] == 'A') &&
                (at == 2 || !std::isalpha(static_cast<unsigned char>(text[at - 3]))))
                text.insert(at++ - 1, 1, 'n');
        }
    }

    std::string Fill(std::string text, Player const* person, ObjectGuid botGuid, std::string const& botName,
        std::string const& other, std::string const& killer)
    {
        if (text.find('{') == std::string::npos)
            return text;

        uint32 const zoneId = person->GetZoneId();
        Tales::Zone const& lore = Tales::ZoneLore(zoneId);
        // These two carry tokens of their own kind: they go first.
        if (text.find("{gossip}") != std::string::npos)
            Put(text, "{gossip}", Gossip(zoneId));
        Put(text, "{deed}", lore.Deed);

        Bond bond;
        if (auto const p = g_bonds.find(person->GetGUID().GetCounter()); p != g_bonds.end())
            if (auto const b = p->second.find(botGuid.GetCounter()); b != p->second.end())
                bond = b->second;

        auto const lower = [](char const* word)
        {
            std::string out = word ? word : "stranger";
            std::transform(out.begin(), out.end(), out.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
            return out;
        };
        std::string upper = person->GetName();
        std::transform(upper.begin(), upper.end(), upper.begin(), [](unsigned char ch) { return char(std::toupper(ch)); });

        Put(text, "{name}", person->GetName());
        Put(text, "{NAME}", upper);
        Put(text, "{race}", lower(GetRaceName(person->GetRace(), LOCALE_enUS)));
        Put(text, "{class}", lower(GetClassName(person->GetClass(), LOCALE_enUS)));
        Put(text, "{bot}", botName);
        Put(text, "{other}", other.empty() ? std::string("a friend") : other);
        Put(text, "{killer}", killer);
        Put(text, "{weapon}", WeaponName(person));
        Put(text, "{how}", bond.How.empty() ? std::string("in cold blood") : bond.How);
        Put(text, "{youkilled}", Times(bond.YouKilled));
        Put(text, "{itkilled}", Times(bond.ItKilled));
        Put(text, "{score}", std::to_string(bond.ItKilled));
        Put(text, "{tally}", std::to_string(bond.YouKilled));
        Put(text, "{zone}", BountyBoard::ZoneName(zoneId));
        Put(text, "{foe}", lore.Foe);
        Put(text, "{place}", lore.Place);
        Put(text, "{price}", Money(PriceFor(person)));
        Put(text, "{level}", std::to_string(person->GetLevel()));
        return text;
    }

    std::vector<std::string> Parts(std::string const& text)
    {
        std::vector<std::string> parts;
        std::istringstream stream(text);
        for (std::string part; std::getline(stream, part); )
        {
            if (part.empty())
                continue;
            if (std::islower(static_cast<unsigned char>(part[0])))
                part[0] = char(std::toupper(static_cast<unsigned char>(part[0])));
            if (part.size() > 250)
                part.resize(250);
            parts.push_back(std::move(part));
        }
        return parts;
    }

    // Out loud, at a pitch the person can hear.
    void Speak(Player* bot, Player* person, std::string const& text, bool whisper, bool shout)
    {
        if (!bot || !bot->IsInWorld())
            return;

        if (whisper && person)
            bot->Whisper(text, LANG_UNIVERSAL, person);
        else if (shout || (person && person->GetMap() == bot->GetMap() && bot->GetDistance(person) > 22.0f))
            bot->Yell(text, LANG_UNIVERSAL);
        else
            bot->Say(text, LANG_UNIVERSAL);

        if (bot->IsAlive() && !bot->IsInCombat() && !bot->isMoving() && bot->IsStandState())
            bot->HandleEmoteCommand(text.back() == '?' ? EMOTE_ONESHOT_QUESTION
                : text.back() == '!' ? EMOTE_ONESHOT_EXCLAMATION : EMOTE_ONESHOT_TALK);

        TC_LOG_INFO("scripts.tales", "{}: {}", bot->GetName(), text);
    }

    // ---------------------------------------------------------------- beats

    void After(Scene& scene, uint32 ms, Step step)
    {
        scene.Cursor = std::max(scene.Cursor, Now()) + ms;
        scene.Beats.push_back({ scene.Cursor, std::move(step) });
    }

    // How long somebody takes over saying that.
    uint32 TimeFor(Scene const& scene, std::string const& part)
    {
        uint32 const ms = std::clamp<uint32>(1300 + uint32(part.size()) * 42, 1800, 7000);
        return scene.Testing && g_testHurry.load(std::memory_order_relaxed) ? ms / 3 : ms;
    }

    Moment WagonMoment(Scene const& scene, Moment moment);
    void WagonWords(Scene const& scene, std::string& text);

    // Queue a line. True when there is one.
    bool Say(Scene& scene, size_t who, Moment moment, Tale words = Tale::Any)
    {
        Player* person = PersonOf(scene);
        if (who >= scene.Cast.size() || !person)
            return false;
        Actor const& actor = scene.Cast[who];
        moment = WagonMoment(scene, moment);
        std::string text;
        // Nobody at one fire tells the same story twice.
        for (uint32 tries = 0; tries < 12 && (text.empty() || scene.Said.count(text)); ++tries)
        {
            char const* line = Tales::PickLine(words == Tale::Any ? scene.What : words, moment);
            if (!line)
                return false;
            text = Fill(line, person, actor.Guid, actor.Name, scene.Other, scene.Killer);
            WagonWords(scene, text);
        }
        scene.Said.insert(text);

        // The dead get their last word in; after that they are quiet.
        bool const dying = moment == Moment::Slain || scene.Cast[who].Dead;
        bool const whisper = scene.What == Tale::Whisperer && scene.Now != Phase::Fight && scene.Now != Phase::Kneel &&
            moment != Moment::Secret && moment != Moment::YouFound;
        bool const shout = (scene.What == Tale::Herald && who == 0) || moment == Moment::Chase || moment == Moment::Ditched ||
            moment == Moment::Bereft;
        for (std::string const& part : Parts(text))
        {
            scene.Cursor = std::max(scene.Cursor, Now());
            scene.Beats.push_back({ scene.Cursor, [who, part, whisper, shout, dying](Scene& s)
            {
                if (dying || s.Cast[who].Here())
                    Speak(BotOf(s, who), PersonOf(s), part, whisper, shout);
            } });
            scene.Cursor += TimeFor(scene, part);
        }
        return true;
    }

    void ClearBeats(Scene& scene)
    {
        scene.Beats.clear();
        scene.Cursor = Now();
    }

    void Enter(Scene& scene, Phase phase)
    {
        scene.Now = phase;
        scene.PhaseSince = Now();
        scene.FarSince = 0;
    }

    // ---------------------------------------------------------------- standing about

    void Pose(Scene const& scene, size_t who, UnitStandStateType state)
    {
        if (Player* bot = BotOf(scene, who); bot && bot->IsAlive() && bot->GetStandState() != state)
            bot->SetStandState(state);
    }

    void Gesture(Scene const& scene, size_t who, Emote emote)
    {
        if (Player* bot = BotOf(scene, who); bot && bot->IsAlive())
            bot->HandleEmoteCommand(emote);
    }

    void StandNear(Scene& scene, size_t who, float yards, bool walk = false)
    {
        PveManager::SceneOrder order;
        order.Follow = scene.Person;
        order.Near = yards;
        order.Face = scene.Person;
        order.Walk = walk;
        PveManager::SetSceneErrand(scene.Cast[who].Guid, order);
    }

    void StandAt(Scene& scene, size_t who, float x, float y, ObjectGuid face, bool walk = true, bool pacified = false)
    {
        Player* bot = BotOf(scene, who);
        Player* person = PersonOf(scene);
        if (!bot || !person)
            return;
        PveManager::SceneOrder order;
        order.X = x;
        order.Y = y;
        order.Z = scene.Z;
        person->UpdateAllowedPositionZ(order.X, order.Y, order.Z);
        if (std::fabs(order.Z - scene.Z) > 3.0f)
            order.X = scene.X, order.Y = scene.Y, order.Z = scene.Z;
        order.Face = face;
        order.O = std::atan2(scene.Y - y, scene.X - x);
        order.Walk = walk;
        order.Pacified = pacified;
        PveManager::SetSceneErrand(scene.Cast[who].Guid, order);
    }

    void HoldHere(Scene& scene, size_t who, bool pacified, ObjectGuid face)
    {
        Player* bot = BotOf(scene, who);
        if (!bot)
            return;
        PveManager::SceneOrder order;
        order.X = bot->GetPositionX();
        order.Y = bot->GetPositionY();
        order.Z = bot->GetPositionZ();
        order.O = bot->GetOrientation();
        order.Face = face;
        order.Pacified = pacified;
        PveManager::SetSceneErrand(scene.Cast[who].Guid, order);
    }

    bool Arrived(Scene const& scene, size_t who)
    {
        return PveManager::IsNoticeErrandArrived(scene.Cast[who].Guid);
    }

    // ---------------------------------------------------------------- stances

    void Hold(Actor& actor, Player* person, Stance stance, bool shared)
    {
        if (shared)
            PairStance::SetShared(actor.Guid, person->GetGUID(), stance);
        else
            PairStance::Set(actor.Guid, person->GetGUID(), stance);
        actor.Touched.insert(person->GetGUID().GetRawValue());
    }

    // Everybody near a tale is at peace with its cast until they decide otherwise.
    void KeepThePeace(Scene& scene)
    {
        for (Actor& actor : scene.Cast)
        {
            Player* bot = actor.Here() ? Find(actor.Guid) : nullptr;
            Map* map = bot ? bot->FindMap() : nullptr;
            if (!map)
                continue;
            for (auto const& reference : map->GetPlayers())
            {
                Player* person = reference.GetSource();
                if (!person || !IsPerson(person) || !bot->IsWithinDist(person, 220.0f, false))
                    continue;
                if (PairStance::Get(actor.Guid, person->GetGUID()) == Stance::None)
                    Hold(actor, person, Stance::Peace, false);
            }
        }
    }

    void MakePeace(Scene& scene, Actor& actor)
    {
        for (uint64 raw : actor.Touched)
            PairStance::Set(actor.Guid, ObjectGuid(raw), Stance::Peace);
        for (Actor const& other : scene.Cast)
            if (other.Guid != actor.Guid)
                PairStance::Clear(actor.Guid, other.Guid);
        actor.Target.Clear();
        EditCast(actor.Guid, [](CastInfo& info) { info.Foes.clear(); info.CanYield = false; info.Beaten = false; info.Mends = 100; });
    }

    // Nothing left burning: a poison running its course must not start the
    // fight again, nor finish somebody who has just been spared.
    void Cleanse(Player* bot)
    {
        bot->RemoveAurasByType(SPELL_AURA_PERIODIC_DAMAGE);
        bot->RemoveAurasByType(SPELL_AURA_PERIODIC_DAMAGE_PERCENT);
        bot->RemoveAurasByType(SPELL_AURA_PERIODIC_LEECH);
    }

    // ---------------------------------------------------------------- in costume

    // What a bot looks like while it plays somebody. Only its model and its size:
    // it is itself to everything else. World thread.
    struct Look
    {
        uint32 Display = 0;
        float Scale = 1.0f;
        bool Hidden = false;
        uint32 ShedAt = 0;              // its part is over: off with it once nobody is looking
    };
    std::unordered_map<uint64, Look> g_looks;

    void PutOn(Player* bot, Look const& look)
    {
        if (look.Hidden == bot->IsVisible())
            bot->SetVisible(!look.Hidden);
        // A sheep is a sheep, whatever it came as; and so is a wolf. The field
        // alone: SetDisplayId would change the bot's gender along with it.
        if (look.Display && bot->GetDisplayId() != look.Display && bot->GetAuraEffectsByType(SPELL_AURA_TRANSFORM).empty() &&
            !bot->GetModelForForm(bot->GetShapeshiftForm(), 0))
            bot->SetUInt32Value(UNIT_FIELD_DISPLAYID, look.Display);
        if (look.Display && std::fabs(bot->GetObjectScale() - look.Scale) > 0.01f)
            bot->SetObjectScale(look.Scale);
    }

    void TakeOff(Player* bot)
    {
        bot->RestoreDisplayId();
        bot->RecalculateObjectScale();
        if (!bot->IsVisible())
            bot->SetVisible(true);
    }

    void Wear(Scene const& scene, size_t who, uint32 display, float scale = 1.0f, bool hidden = false)
    {
        if (who >= scene.Cast.size() || scene.Cast[who].Gone)
            return;
        Look& look = g_looks[scene.Cast[who].Guid.GetRawValue()];
        look = Look();
        look.Display = display;
        look.Scale = scale;
        look.Hidden = hidden;
        if (Player* bot = BotOf(scene, who))
            PutOn(bot, look);
    }

    void Hide(Scene const& scene, size_t who, bool hidden)
    {
        if (who >= scene.Cast.size() || scene.Cast[who].Gone)
            return;
        Look& look = g_looks[scene.Cast[who].Guid.GetRawValue()];
        look.Hidden = hidden;
        if (Player* bot = BotOf(scene, who))
            PutOn(bot, look);
    }

    void TickLooks()
    {
        for (auto itr = g_looks.begin(); itr != g_looks.end(); )
        {
            ObjectGuid const guid(itr->first);
            Look const& look = itr->second;
            Player* bot = Find(guid);
            if (!bot)
            {
                // Between maps, or gone; and whoever logs in again is themselves.
                itr = ObjectAccessor::FindConnectedPlayer(guid) ? std::next(itr) : g_looks.erase(itr);
                continue;
            }
            // A body keeps what it died in.
            bool const keeps = !look.ShedAt || !bot->IsAlive() || (On() && InOpenWorld(bot) && !g_testHurry &&
                Now() - look.ShedAt < 4 * MINUTE * IN_MILLISECONDS && PveManager::AnyPersonWithin(bot, look.Hidden ? 60.0f : 110.0f));
            if (keeps)
            {
                if (bot->IsAlive())
                    PutOn(bot, look);
                ++itr;
                continue;
            }
            TakeOff(bot);
            itr = g_looks.erase(itr);
        }
    }

    #include "custom_tales_moods.inl"

    // ---------------------------------------------------------------- letting go

    // Nothing that lives here joins in: a wolf does not wait for the end of a
    // eulogy. People can strike them as they like, and that ends the scene.
    void LeaveAlone(Player* bot, bool apply)
    {
        if (bot->IsImmuneToNPC() != apply)
            bot->SetImmuneToNPC(apply);
        for (Unit* controlled : bot->m_Controlled)
            if (controlled && controlled->IsImmuneToNPC() != apply)
                controlled->SetImmuneToNPC(apply);
    }

    // Done with while they were between two places: told when they are back.
    std::vector<ObjectGuid> g_stillLeftAlone;

    bool IsAdventure(Tale tale);

    void Release(Scene& scene, Actor& actor, bool linger)
    {
        if (actor.Gone)
            return;
        actor.Gone = true;

        for (Actor const& other : scene.Cast)
            if (other.Guid != actor.Guid)
                PairStance::Clear(actor.Guid, other.Guid);

        if (auto const look = g_looks.find(actor.Guid.GetRawValue()); look != g_looks.end())
            look->second.ShedAt = std::max<uint32>(1, Now());

        PveManager::ClearNoticeErrand(actor.Guid);
        PveManager::SetNoticeHeld(actor.Guid, false);

        Player* bot = Find(actor.Guid);
        if (IsAdventure(scene.What))
        {
            if (bot)
                LeaveAlone(bot, false);
            else
                g_stillLeftAlone.push_back(actor.Guid);
        }
        if (bot)
        {
            BarracksHardcore::SetDeathChestSuppressed(bot, false);
            if (bot->IsAlive())
            {
                if (!bot->IsStandState())
                    bot->SetStandState(UNIT_STAND_STATE_STAND);
                if (!bot->IsInCombat())
                    bot->SetFullHealth();
            }
        }

        if (linger && bot && bot->IsAlive() && !actor.Touched.empty())
        {
            for (uint64 raw : actor.Touched)
                PairStance::Set(actor.Guid, ObjectGuid(raw), Stance::Peace);
            EditCast(actor.Guid, [](CastInfo& info) { info = CastInfo(); });
            g_lingering.push_back({ actor.Guid, actor.Touched, Now() + (scene.Testing && g_testHurry ? 8 : 180) * IN_MILLISECONDS, false, IsAdventure(scene.What) ? scene.Person : ObjectGuid::Empty });
            return;
        }

        for (uint64 raw : actor.Touched)
            PairStance::Clear(actor.Guid, ObjectGuid(raw));
        DropCast(actor.Guid);
    }

    // It has said goodbye to them, and is wanted for the next chapter: as itself again, and with nothing left over.
    void CutShort(Player* bot, Player const* person)
    {
        ObjectGuid const guid = bot->GetGUID();
        if (auto const itr = std::find_if(g_lingering.begin(), g_lingering.end(), [&](Lingering const& one)
            { return one.Bot == guid && one.Story == person->GetGUID() && !one.Fighting; }); itr != g_lingering.end())
        {
            for (uint64 raw : itr->People)
                PairStance::Clear(guid, ObjectGuid(raw));
            BarracksHardcore::SetDeathChestSuppressed(bot, false);
            DropCast(guid);
            *itr = g_lingering.back();
            g_lingering.pop_back();
        }
        if (Tales::IsInTale(guid))
            return;
        if (auto const look = g_looks.find(guid.GetRawValue()); look != g_looks.end() && look->second.ShedAt)
        {
            TakeOff(bot);
            g_looks.erase(look);
        }
    }

    // What an adventure has put down goes with it.
    void ClearProps(Scene& scene)
    {
        for (ObjectGuid const guid : scene.Props)
        {
            Map* map = nullptr;
            for (ObjectGuid const one : { scene.Person, scene.Cast.empty() ? ObjectGuid::Empty : scene.Cast[0].Guid, scene.Cast.empty() ? ObjectGuid::Empty : scene.Cast.back().Guid })
                if (Player* player = map ? nullptr : Find(one))
                    if (player->GetMap()->GetGameObject(guid) || player->GetMap()->GetCreature(guid))
                        map = player->GetMap();
            if (!map)
                continue;
            if (GameObject* prop = map->GetGameObject(guid))
                prop->Delete();
            else if (Creature* animal = map->GetCreature(guid))
                animal->DespawnOrUnsummon();
        }
        scene.Props.clear();
        scene.Timers.clear();
    }

    void End(Scene& scene, bool linger, char const* why)
    {
        if (scene.Now == Phase::Done)
            return;
        ClearProps(scene);
        TC_LOG_INFO("scripts.tales", "Tale {} ({}) for {} is over: {}.", scene.Id, Tales::KeyOf(scene.What),
            scene.PersonName, why);
        // Nobody saw it: that was not their tale for the next quarter of an hour.
        if (scene.Now <= Phase::Approach && !scene.Forced)
            if (auto const state = g_people.find(scene.Person.GetRawValue()); state != g_people.end())
            {
                state->second.NextAt = Now() + 45 * IN_MILLISECONDS;
                if (!state->second.Recent.empty())
                    state->second.Recent.pop_front();
            }
        ClearSky(scene);
        for (Actor& actor : scene.Cast)
            Release(scene, actor, linger);
        scene.Beats.clear();
        scene.OnYes = scene.OnNo = scene.OnQuiet = nullptr;
        Enter(scene, Phase::Done);
    }

    // Everybody still standing turns and goes.
    void WalkOff(Scene& scene, bool run = false)
    {
        Player* person = PersonOf(scene);
        for (size_t i = 0; i < scene.Cast.size(); ++i)
        {
            Actor& actor = scene.Cast[i];
            Player* bot = actor.Here() ? BotOf(scene, i) : nullptr;
            if (!bot)
                continue;
            MakePeace(scene, actor);
            Cleanse(bot);
            Pose(scene, i, UNIT_STAND_STATE_STAND);

            float const away = person ? person->GetAbsoluteAngle(bot) : frand(0.0f, 6.28f);
            float x = bot->GetPositionX(), y = bot->GetPositionY(), z = bot->GetPositionZ();
            PveManager::SceneOrder order;
            if (PveManager::FindSceneSpot(bot, 70.0f, away + frand(-0.3f, 0.3f), x, y, z) == PveManager::SceneLanding::Done)
            {
                order.X = x;
                order.Y = y;
                order.Z = z;
            }
            else
            {
                order.X = bot->GetPositionX();
                order.Y = bot->GetPositionY();
                order.Z = bot->GetPositionZ();
            }
            order.O = away;
            order.Walk = !run;
            PveManager::SetSceneErrand(actor.Guid, order);
        }
        Enter(scene, Phase::Leave);
        scene.Until = Now() + 40 * IN_MILLISECONDS;
    }

    // ---------------------------------------------------------------- what it remembers

    void Remember(Scene& scene, size_t who, Last outcome)
    {
        Player* person = PersonOf(scene);
        if (!person || who >= scene.Cast.size())
            return;

        Bond& bond = BondOf(person, scene.Cast[who].Guid);
        if (scene.What <= Tale::Friend && who == 0)
        {
            bond.Persona = scene.What;
            g_personas[bond.Bot] = scene.What;
        }
        ++bond.Met;
        bond.Outcome = outcome;
        bond.ZoneId = person->GetZoneId();
        bond.At = GameTime::GetGameTime();
        switch (outcome)
        {
            case Last::ItWon:   ++bond.ItKilled; bond.Hate += 1; break;
            case Last::YouWon:  ++bond.YouKilled; bond.Hate += 3; break;
            case Last::Spared:  ++bond.Spared; bond.Hate += 1; break;
            case Last::Mocked:  bond.Hate += 4; break;
            case Last::YouFled:
            case Last::ItFled:  bond.Hate += 1; break;
            case Last::Helped:  ++bond.Helped; bond.Hate -= std::min<uint32>(bond.Hate, 3); break;
            case Last::Found:   ++bond.Helped; bond.Hate = 0; break;
            default: break;
        }
        if (outcome == Last::YouWon)
        {
            // A herald remembers how the champion went.
            std::string how = HowOf(scene.Cast[who].Guid);
            for (size_t i = 0; how.empty() && i < scene.Cast.size(); ++i)
                how = HowOf(scene.Cast[i].Guid);
            if (!how.empty())
                bond.How = how.substr(0, 90);
        }
        SaveBond(bond, scene.Testing);
        // Something to talk about in the taverns (custom_gossip.cpp).
        if (outcome == Last::Spared || outcome == Last::Mocked || outcome == Last::YouFled)
            Gossip::TaleEnded(person, scene.Cast[who].Name, outcome == Last::Spared ? Gossip::Kind::Spared : outcome == Last::Mocked ? Gossip::Kind::Mocked : Gossip::Kind::Fled);
    }

    Moment Greeting(Scene const& scene, Player const* person)
    {
        auto const p = g_bonds.find(person->GetGUID().GetCounter());
        if (p == g_bonds.end())
            return Moment::First;
        auto const b = p->second.find(scene.Cast[0].Guid.GetCounter());
        if (b == p->second.end() || !b->second.Met)
            return Moment::First;
        Bond const& bond = b->second;
        if (bond.Outcome == Last::Found && scene.What == bond.Persona)
            return Moment::YouFound;
        if (bond.Hate >= 10 && bond.YouKilled && urand(0, 1))
            return Moment::Hates;
        switch (bond.Outcome)
        {
            case Last::ItWon:   return Moment::ItWon;
            case Last::YouWon:  return Moment::YouWon;
            case Last::Spared:  return Moment::YouSpared;
            case Last::Mocked:  return Moment::YouMocked;
            case Last::YouFled: return Moment::YouFled;
            case Last::ItFled:  return Moment::ItFled;
            case Last::Helped:  return Moment::YouHelped;
            default:            return bond.YouKilled ? Moment::YouWon : bond.ItKilled ? Moment::ItWon : Moment::First;
        }
    }

    // ---------------------------------------------------------------- fighting

    uint32 YieldChance(Tale tale)
    {
        switch (tale)
        {
            case Tale::Duelist:
            case Tale::Blade:
            case Tale::Flesh:       // it does not call it that
                return 100;
            case Tale::Apprentice:
            case Tale::Toll:
            case Tale::Coward:
            case Tale::Sellsword:
            case Tale::BloodDebt:
            case Tale::Friend:
                return 65;
            case Tale::Rhymer:
            case Tale::Scorekeeper:
            case Tale::Preacher:
            case Tale::Collector:
            case Tale::Mimic:
            case Tale::Drunk:
            case Tale::Seer:
            case Tale::Cultist:
            case Tale::Whisperer:
            case Tale::Beastmaster:
                return 50;
            default:
                return 0;   // the deathless, the berserker, the pack, and those with nothing to say
        }
    }

    // The last one standing on a side may kneel instead of dying.
    void OfferTheKnee(Scene& scene, uint8 side)
    {
        if (Standing(scene, side) != 1)
            return;
        bool const kneels = roll_chance_i(int32(YieldChance(scene.What)));
        for (Actor const& actor : scene.Cast)
            if (actor.Here() && actor.Side == side && actor.Fights)
                EditCast(actor.Guid, [kneels](CastInfo& info) { info.CanYield = kneels; });
    }

    void Engage(Scene& scene, size_t who, Player* target)
    {
        Actor& actor = scene.Cast[who];
        if (!actor.Here() || !target)
            return;
        Pose(scene, who, UNIT_STAND_STATE_STAND);
        if (Player* bot = BotOf(scene, who); bot && bot->HasUnitMovementFlag(MOVEMENTFLAG_WALKING))
            bot->SetWalk(false);
        actor.Target = target->GetGUID();
        PveManager::SetNoticeErrand(actor.Guid, PveManager::NoticeErrandKind::Pursue, target->GetGUID(),
            PveManager::NoticeDispatch::Never);
    }

    void HoldLoot(Actor const& actor, Player const* person)
    {
        // Somebody whose War Mode is off stakes nothing in this fight, so the
        // bot does not either.
        if (!s_cfg.LootNeedsWarMode || IsTestPerson(person) || BarracksHardcore::IsWarModeOptedIn(person))
            return;
        if (Player* bot = Find(actor.Guid))
            BarracksHardcore::SetDeathChestSuppressed(bot, true);
    }

    void FeudWith(Actor& actor, Player* person)
    {
        Hold(actor, person, Stance::Feud, true);
        HoldLoot(actor, person);
        uint64 const raw = person->GetGUID().GetRawValue();
        EditCast(actor.Guid, [raw](CastInfo& info)
        {
            if (std::find(info.Foes.begin(), info.Foes.end(), raw) == info.Foes.end())
                info.Foes.push_back(raw);
        });
    }

    void PictureFight(Scene& scene);
    void WagonFight(Scene& scene, Player* person);

    // One side of the cast against the person.
    void StartFight(Scene& scene, Player* person, uint8 side, Moment cry, size_t crier)
    {
        ClearBeats(scene);
        scene.OnYes = scene.OnNo = scene.OnQuiet = nullptr;
        scene.Person = person->GetGUID();
        scene.PersonName = person->GetName();
        // Whatever comes after this, nobody offers them a seat, tells them
        // whose grave it is, or repays them anything.
        if (scene.What == Tale::Camp || scene.What == Tale::Grave)
            scene.Flag = true;
        scene.Watching = scene.What == Tale::Camp;
        PictureFight(scene);
        WagonFight(scene, person);
        Enter(scene, Phase::Fight);
        TC_LOG_INFO("scripts.tales", "Tale {} ({}): {} and {} are fighting.", scene.Id, Tales::KeyOf(scene.What),
            scene.Cast[crier].Name, scene.PersonName);

        Say(scene, crier, cry);
        for (size_t i = 0; i < scene.Cast.size(); ++i)
        {
            Actor& actor = scene.Cast[i];
            if (!actor.Here() || actor.Side != side || !actor.Fights)
                continue;
            FeudWith(actor, person);
            Engage(scene, i, person);
        }
        OfferTheKnee(scene, side);
    }

    void Lose(Scene& scene, size_t who)     // a scripted death, nobody's kill
    {
        Actor& actor = scene.Cast[who];
        Player* bot = actor.Here() ? BotOf(scene, who) : nullptr;
        actor.Dead = true;
        if (!bot || !bot->IsAlive())
            return;
        BarracksHardcore::SetDeathChestSuppressed(bot, true);
        bot->KillSelf(false);
    }

    // Everybody stops where they stand.
    void BladesDown(Scene& scene, size_t who, Player* bot, Player* person)
    {
        for (size_t i = 0; i < scene.Cast.size(); ++i)
            if (scene.Cast[i].Here())
            {
                MakePeace(scene, scene.Cast[i]);
                HoldHere(scene, i, true, person->GetGUID());
            }

        EditCast(scene.Cast[who].Guid, [](CastInfo& info) { info.GraceUntil = std::max(info.GraceUntil, Now() + 2500); });
        bot->CombatStop(true);
        Cleanse(bot);
        person->AttackStop();
        for (Unit* controlled : person->m_Controlled)
            if (controlled->GetVictim() == bot)
                controlled->AttackStop();
        for (Unit* controlled : bot->m_Controlled)
            if (controlled->GetVictim() == person)
                controlled->AttackStop();
    }

    void KneelDown(Scene& scene, size_t who, Player* person)
    {
        ClearBeats(scene);
        Player* bot = BotOf(scene, who);
        if (!bot || !person)
            return;
        // Every blade down: what happens now is a choice.
        BladesDown(scene, who, bot, person);
        bot->SetStandState(UNIT_STAND_STATE_KNEEL);

        Enter(scene, Phase::Kneel);
        Say(scene, who, Moment::Yield);
        scene.Until = scene.Cursor + 20 * IN_MILLISECONDS;
        TC_LOG_INFO("scripts.tales", "Tale {} ({}): {} yields to {}.", scene.Id, Tales::KeyOf(scene.What),
            scene.Cast[who].Name, scene.PersonName);
    }

    // ---------------------------------------------------------------- recruits

    bool HasRoom(Player const* person)
    {
        // One limit for these and for those off a bounty board.
        return s_cfg.Recruits && CustomHirelings::HasRoom(person->GetGUID());
    }

    // As off a bounty board: nobody walks behind somebody below them.
    bool MayFollow(Player const* bot, Player const* person)
    {
        return bot && person && bot->GetLevel() <= person->GetLevel() && HasRoom(person);
    }

    bool IsErrand(Tale tale)
    {
        return tale == Tale::Grudge;
    }

    // The small strange ones.
    bool IsOdd(Tale tale)
    {
        return tale >= Tale::Marked && tale <= Tale::Gentleman;
    }

    // And those of them that come in costume.
    bool IsPicture(Tale tale)
    {
        return tale >= Tale::Crate && tale <= Tale::Gentleman;
    }

    // What four of them go on with, for whoever has nodded.
    bool IsAdventure(Tale tale)
    {
        return tale >= Tale::Hunt && tale <= Tale::Witness;
    }

    // The tales whose first bot is there to walk along.
    bool IsForFollowing(Tale tale)
    {
        return tale == Tale::Friend || tale == Tale::Sellsword || tale == Tale::DebtRepaid || IsErrand(tale);
    }

    // One of the cast stops being part of the tale and falls in beside them.
    void Join(Scene& scene, size_t who, uint32 minutes, bool betrays)
    {
        Player* person = PersonOf(scene);
        Player* bot = BotOf(scene, who);
        Actor& actor = scene.Cast[who];
        if (!person || !bot || !actor.Here() || !MayFollow(bot, person))
            return;

        Remember(scene, who, Last::Helped);
        Release(scene, actor, false);

        Recruit recruit;
        recruit.Bot = actor.Guid;
        recruit.Person = person->GetGUID();
        recruit.Name = actor.Name;
        recruit.What = scene.What;
        recruit.Testing = scene.Testing;
        recruit.Until = Now() + minutes * MINUTE * IN_MILLISECONDS;
        recruit.NextTalk = Now() + urand(60, 120) * IN_MILLISECONDS;
        // How to be rid of them, in their own words.
        static char const* const kTerms[] =
        {
            "When you've had enough of me, just say goodbye.",
            "Say goodbye whenever you like, and I'll go my own way. No hard feelings.",
            "I'll keep up. Say goodbye when you want the road to yourself again.",
        };
        recruit.NextLine = kTerms[urand(0, 2)];
        if (betrays)
            recruit.BetrayAt = Now() + urand(minutes / 6 * MINUTE + 30, minutes * 2 / 3 * MINUTE + 30) * IN_MILLISECONDS;
        g_recruits.push_back(recruit);

        EditCast(actor.Guid, [](CastInfo& info) { info = CastInfo(); info.Recruit = true; });
        // From here it is a hired fighter like one off a bounty board, only
        // without the contract: its fights, its kills and its side are theirs.
        PveManager::StartHireling(bot, person->GetGUID());
        Hirelings::KeepInParty(bot, person);
        TC_LOG_INFO("scripts.tales", "{} joins {} for {} minutes{}.", actor.Name, person->GetName(), minutes,
            betrays ? ", and means to turn on them" : "");
    }

    // Out of the recruit's life, into a tale of one: a farewell, or a fight.
    Scene* PartWays(Recruit& recruit, Player* person)
    {
        PveManager::StopHireling(recruit.Bot);
        if (!person || !Find(recruit.Bot))
        {
            DropCast(recruit.Bot);
            return nullptr;
        }
        PveManager::SetNoticeHeld(recruit.Bot, true);

        Scene& scene = g_scenes.emplace_back();
        scene.Id = ++g_nextScene;
        scene.What = recruit.What;
        scene.Person = recruit.Person;
        scene.PersonName = person->GetName();
        scene.Testing = recruit.Testing;
        scene.Other = recruit.Other;
        scene.Cursor = Now();
        Actor actor;
        actor.Guid = recruit.Bot;
        actor.Name = recruit.Name;
        scene.Cast.push_back(actor);
        uint32 const id = scene.Id;
        EditCast(actor.Guid, [id](CastInfo& info) { info = CastInfo(); info.Scene = id; });
        Hold(scene.Cast[0], person, Stance::Peace, false);
        Enter(scene, Phase::Play);
        return &scene;
    }

    // Asks, and waits for a nod.
    void Ask(Scene& scene, uint32 seconds, Step yes, Step no, Step quiet)
    {
        scene.OnYes = std::move(yes);
        scene.OnNo = std::move(no);
        scene.OnQuiet = std::move(quiet);
        Enter(scene, Phase::Ask);
        if (scene.Testing && g_testHurry && IsAdventure(scene.What))
            seconds = std::max<uint32>(10, seconds / 3);
        scene.Until = std::max(scene.Cursor, Now()) + seconds * IN_MILLISECONDS;
    }

    void SayAndGo(Scene& scene, size_t who, Moment moment)
    {
        Enter(scene, Phase::Play);
        Say(scene, who, moment);
        After(scene, 300, [](Scene& s) { WalkOff(s); });
    }

    void AskToJoin(Scene& scene, size_t who, Moment offer, uint32 minutes, bool betrays)
    {
        Say(scene, who, offer);
        Ask(scene, 25,
            [who, minutes, betrays](Scene& s)
            {
                Enter(s, Phase::Play);
                Say(s, who, Moment::Accept);
                After(s, 200, [who, minutes, betrays](Scene& t) { Join(t, who, minutes, betrays); WalkOff(t); });
            },
            [who](Scene& s) { SayAndGo(s, who, Moment::Refuse); },
            [who](Scene& s) { SayAndGo(s, who, Moment::Refuse); });
    }

    // ---------------------------------------------------------------- mercy

    void LeaveSomething(Scene& scene, size_t who, bool orPurse);        // custom_tales_gifts.inl

    void Spare(Scene& scene, bool mocked)
    {
        size_t const who = Voice(scene);
        Player* person = PersonOf(scene);
        ClearBeats(scene);
        Remember(scene, who, mocked ? Last::Mocked : Last::Spared);
        Pose(scene, who, UNIT_STAND_STATE_STAND);
        if (Player* bot = BotOf(scene, who))
            bot->SetHealth(std::max<uint32>(bot->GetHealth(), bot->CountPctFromMaxHealth(30)));
        HoldHere(scene, who, false, scene.Person);
        Enter(scene, Phase::Play);
        TC_LOG_INFO("scripts.tales", "Tale {} ({}): {} is let go{}.", scene.Id, Tales::KeyOf(scene.What),
            scene.Cast[who].Name, mocked ? ", and laughed at" : "");
        After(scene, 200, [who](Scene& s) { LeaveSomething(s, who, true); });

        // One of the characters may throw in with whoever let it live. The
        // blood debt does not: there is a stool to sit on.
        if (!mocked && MayFollow(BotOf(scene, who), person) && scene.What <= Tale::Friend && scene.What != Tale::Friend &&
            roll_chance_i(int32(s_cfg.OfferChance)))
        {
            AskToJoin(scene, who, Moment::Offer, s_cfg.RecruitMinutes, roll_chance_i(int32(s_cfg.BetrayChance)));
            return;
        }
        SayAndGo(scene, who, mocked ? Moment::Mocked : Moment::Spared);
    }

    // ---------------------------------------------------------------- secrets

    // Nothing hints at these but what the bots say anyway, and nothing should.

    uint32 PurseFor(Player const* person)
    {
        return person->GetLevel() * s_cfg.SecretCopperPerLevel;
    }

    void Give(Player* person, uint32 copper)
    {
        person->ModifyMoney(int32(copper));
        WorldPacket data(SMSG_LOOT_MONEY_NOTIFY, 4 + 1);
        data << uint32(copper);
        data << uint8(1);       // "You loot..."
        person->SendDirectMessage(&data);
    }

#include "custom_tales_gifts.inl"

    // It was taken at its word. The fight is over, if there was one; it says
    // who it is, turns out its pockets and goes.
    void Reveal(Scene& scene, size_t who, Player* person)
    {
        Player* bot = BotOf(scene, who);
        if (!bot || !bot->IsAlive())
            return;
        if (scene.What == Tale::Verdict)
            scene.Other = scene.Cast[who ? 0 : 1].Name;     // it turns to the other one
        TC_LOG_INFO("scripts.tales", "Tale {} ({}): {} found out {}.", scene.Id, Tales::KeyOf(scene.What),
            scene.PersonName, scene.Cast[who].Name);
        scene.Found = true;
        ClearBeats(scene);
        scene.OnYes = scene.OnNo = scene.OnQuiet = nullptr;
        BladesDown(scene, who, bot, person);
        for (size_t i = 0; i < scene.Cast.size(); ++i)
            if (scene.Cast[i].Here())
            {
                if (Player* one = BotOf(scene, i))
                    one->SetHealth(std::max<uint32>(one->GetHealth(), one->CountPctFromMaxHealth(30)));
                HoldHere(scene, i, false, person->GetGUID());
            }
        Pose(scene, who, scene.What == Tale::Drunk ? UNIT_STAND_STATE_SIT : UNIT_STAND_STATE_STAND);
        Remember(scene, who, Last::Found);
        Enter(scene, Phase::Play);
        if (scene.What == Tale::Herald)
            Gesture(scene, 1, EMOTE_ONESHOT_BOW);
        else if (scene.What == Tale::Statue)
            Gesture(scene, 0, EMOTE_ONESHOT_LAUGH);
        else if (scene.What == Tale::Funeral)
            Gesture(scene, 1, EMOTE_ONESHOT_CRY);
        Say(scene, who, Moment::Secret);
        After(scene, 200, [who](Scene& s)
        {
            if (Player* finder = PersonOf(s))
            {
                if (s.What == Tale::Grave)
                    finder->AddItem(2595, 1);       // Jug of Bourbon: "the good stuff"
                else if (s.What == Tale::House)
                    finder->AddItem(23435, 1);      // Elderberry Pie: "Wren's recipe"
                else
                    Give(finder, PurseFor(finder));
                LeaveSomething(s, who, false);
            }
        });
        After(scene, 1500, [](Scene& s) { WalkOff(s); });
    }

    // Somebody dead who asked for something. It outlives the tale it was in.
    struct Body
    {
        enum class Want : uint8 { Fire, Company };
        Want Wants = Want::Fire;
        Tale What = Tale::Any;
        Moment Line = Moment::Letter;
        ObjectGuid Person;
        ObjectGuid Bot;
        std::string Name;
        uint32 MapId = 0;
        float X = 0.0f, Y = 0.0f, Z = 0.0f;
        uint32 Until = 0;
        uint32 Since = 0;               // how long somebody has been sitting with it
        bool Done = false;
        bool Testing = false;
    };
    std::vector<Body> g_bodies;
    std::atomic<bool> g_anyBody{ false };

    Body* LayOut(Player* bot, std::string const& name, Player const* person, Tale tale, Body::Want wants, Moment letter, bool testing)
    {
        if (!bot || !person || !s_cfg.SecretCopperPerLevel)
            return nullptr;
        Body body;
        body.Wants = wants;
        body.What = tale;
        body.Line = letter;
        body.Person = person->GetGUID();
        body.Bot = bot->GetGUID();
        body.Name = name;
        body.MapId = bot->GetMapId();
        bot->GetPosition(body.X, body.Y, body.Z);
        body.Until = Now() + 4 * MINUTE * IN_MILLISECONDS;
        body.Testing = testing;
        g_bodies.push_back(body);
        g_anyBody.store(true, std::memory_order_relaxed);
        return &g_bodies.back();
    }

    // What it could not say any more comes by post, with what it was carrying.
    void Post(Tale tale, Moment letter, Player* person, ObjectGuid bot, std::string const& name, bool testing,
        uint32 copper, std::string const& other = "", bool gear = false)
    {
        char const* line = Tales::PickLine(tale, letter);
        if (!line)
            return;
        // The first line is what it says on the outside.
        std::string const text = Fill(line, person, bot, name, other, "");
        size_t const fold = text.find('\n');
        CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
        MailDraft draft(text.substr(0, fold), fold == std::string::npos ? text : text.substr(fold + 1));
        if (uint32 const entry = gear ? RolledGear::PickGift(person) : 0)
            if (Item* item = Item::CreateItem(entry, 1, person))
            {
                item->SetItemRandomProperties(GenerateItemRandomPropertyId(entry));
                item->SaveToDB(trans);
                draft.AddItem(item);
            }
        if (copper)
            Enclose(draft, trans, person, GiftFor(person, tale), bot);
        draft.AddMoney(copper).SendMailTo(trans, MailReceiver(person), MailSender(MAIL_NORMAL, bot.GetCounter()));
        CharacterDatabase.CommitTransaction(trans);
        TC_LOG_INFO("scripts.tales", "{} ({}) writes to {}.", name, Tales::KeyOf(tale), person->GetName());

        if (tale > Tale::Friend)
            return;
        Bond& bond = BondOf(person, bot);
        bond.Outcome = Last::Found;
        bond.Hate = 0;
        bond.At = GameTime::GetGameTime();
        SaveBond(bond, testing);
    }

    void TickBodies()
    {
        if (g_bodies.empty())
            return;
        uint32 const now = Now();
        for (Body& body : g_bodies)
        {
            Player* person = Find(body.Person);
            if (!person || body.Until <= now)
            {
                body.Until = 0;
                continue;
            }
            if (body.Wants == Body::Want::Company)
            {
                bool const near = person->IsAlive() && person->GetMapId() == body.MapId && person->GetExactDist(body.X, body.Y, body.Z) < 9.0f;
                if (!near)
                    body.Since = 0;
                else if (!body.Since)
                    body.Since = now;
                else if (now - body.Since > 40 * IN_MILLISECONDS)
                    body.Done = true;
            }
            if (!body.Done)
                continue;
            body.Until = 0;
            Player* bot = Find(body.Bot);
            bool const there = bot && !bot->IsAlive() && bot->GetMapId() == body.MapId &&
                bot->GetExactDist(body.X, body.Y, body.Z) < 5.0f;
            // It takes light, whoever set it.
            if (body.What == Tale::Preacher && s_cfg.CampfireObject && person->GetMapId() == body.MapId)
                person->SummonGameObject(s_cfg.CampfireObject, body.X, body.Y, body.Z, 0.0f, QuaternionData(), 60s, GO_SUMMON_TIMED_DESPAWN);
            if (char const* line = there ? Tales::PickLine(body.What, Moment::Secret) : nullptr)
                Speak(bot, person, Fill(line, person, body.Bot, body.Name, "", ""), false, false);
            Post(body.What, body.Line, person, body.Bot, body.Name, body.Testing, PurseFor(person));
        }
        g_bodies.erase(std::remove_if(g_bodies.begin(), g_bodies.end(), [](Body const& body) { return !body.Until; }), g_bodies.end());
        g_anyBody.store(!g_bodies.empty(), std::memory_order_relaxed);
    }

    void OnFire(ObjectGuid person, uint32 mapId, float x, float y, float z)
    {
        for (Body& body : g_bodies)
            if (body.Wants == Body::Want::Fire && body.Person == person && body.MapId == mapId &&
                Position(body.X, body.Y, body.Z).GetExactDist(x, y, z) < 9.0f)
                body.Done = true;
    }

    // One of the characters has just been killed by a person.
    // before: how they killed it the last time.
    void DiedInCharacter(Scene& scene, size_t who, std::string const& before)
    {
        Player* bot = BotOf(scene, who);
        Player* person = PersonOf(scene);
        if (!bot || !person || !s_cfg.SecretCopperPerLevel)
            return;
        ObjectGuid const guid = scene.Cast[who].Guid;
        if (scene.What == Tale::Preacher)
        {
            uint32 fireAt = 0;
            {
                std::shared_lock<std::shared_mutex> guard(g_castLock);
                if (auto const itr = g_cast.find(guid.GetRawValue()); itr != g_cast.end())
                    fireAt = itr->second.FireAt;
            }
            if (Body* body = LayOut(bot, scene.Cast[who].Name, person, scene.What, Body::Want::Fire, Moment::Letter, scene.Testing))
                body->Done = fireAt && Now() - fireAt < 2500;
        }
        else if (scene.What == Tale::Deathless && !before.empty())
            // Nobody had done that one to it yet.
            if (std::string const how = HowOf(guid).substr(0, 90); !how.empty() && how != before)
                Post(scene.What, Moment::Letter, person, guid, scene.Cast[who].Name, scene.Testing, PurseFor(person));
    }

    // The last word somebody says, all in small letters.
    std::vector<std::string> Words(std::string const& said)
    {
        std::vector<std::string> out;
        std::istringstream words(said);
        for (std::string word; words >> word; )
        {
            word.erase(std::remove_if(word.begin(), word.end(), [](unsigned char ch) { return !std::isalpha(ch); }), word.end());
            std::transform(word.begin(), word.end(), word.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
            if (!word.empty())
                out.push_back(word);
        }
        return out;
    }

    // Whether what they just did or said is what this one was asking for.
    // emote 0 and said empty: neither, only how they are standing.
    bool IsItsSecret(Scene const& scene, Player const* person, Player const* bot, uint32 emote, std::string const& said, bool loud, bool atPet)
    {
        bool const kneels = scene.Now == Phase::Kneel;
        bool const fights = scene.Now == Phase::Fight;
        std::vector<std::string> const words = Words(said);
        auto const says = [&words](std::string const& wanted)
        {
            return std::find(words.begin(), words.end(), wanted) != words.end();
        };
        switch (scene.What)
        {
            case Tale::Rhymer:          // "There's no rhyme for I yield"
            {
                if (!kneels || words.empty() || words.back() == "yield")
                    return false;
                std::string const& last = words.back();
                for (std::string const end : { "ield", "ealed", "eeled", "eald" })
                    if (last.size() > end.size() && last.compare(last.size() - end.size(), end.size(), end) == 0)
                        return true;
                return false;
            }
            case Tale::Coward:          // "I've got two dogs"
                return emote == TEXT_EMOTE_BARK || says("woof");
            case Tale::Herald:          // the crowd that is never there
                return (emote == TEXT_EMOTE_APPLAUD || emote == TEXT_EMOTE_CLAP || emote == TEXT_EMOTE_CHEER) &&
                    scene.Cast.size() > 1 && scene.Cast[0].Here() && scene.Cast[1].Here();
            case Tale::Collector:       // nothing to collect
                return scene.Flag && !person->GetWeaponForAttack(BASE_ATTACK);
            case Tale::Mimic:           // "You say 'I yield' too"
                return kneels && says("yield");
            case Tale::Duelist:         // bowed to, on its knees
                return kneels && (emote == TEXT_EMOTE_BOW || emote == TEXT_EMOTE_CURTSEY || emote == TEXT_EMOTE_SALUTE);
            case Tale::Drunk:           // "Sit down a minute"
                return kneels && person->IsSitState() && person->GetDistance(bot) < 12.0f;
            case Tale::Seer:            // "Lie down where I saw you"
                return emote == TEXT_EMOTE_LAYDOWN || emote == TEXT_EMOTE_SLEEP || person->GetStandState() == UNIT_STAND_STATE_SLEEP;
            case Tale::Cultist:         // "Masters, answer me"
                return (kneels || (fights && scene.Cast[0].SaidLow)) && loud;
            case Tale::Whisperer:       // "Why are you being so loud"
                return (kneels || fights) && (loud || emote == TEXT_EMOTE_ROAR);
            case Tale::Beastmaster:     // she has never liked anybody
                return atPet && (emote == TEXT_EMOTE_PAT || emote == TEXT_EMOTE_PET || emote == TEXT_EMOTE_CUDDLE || emote == TEXT_EMOTE_HUG ||
                    emote == TEXT_EMOTE_SOOTHE || emote == TEXT_EMOTE_COMFORT || emote == TEXT_EMOTE_SCRATCH || emote == TEXT_EMOTE_LOVE ||
                    emote == TEXT_EMOTE_KISS);
            case Tale::Berserker:       // the one name it does not know
            {
                std::vector<std::string> const own = Words(bot->GetName());
                return !own.empty() && says(own.front());
            }
            case Tale::Friend:          // "Not after everything"
                return kneels && (emote == TEXT_EMOTE_HUG || emote == TEXT_EMOTE_CUDDLE);
            case Tale::Grave:           // "I brought you the good stuff"
                return emote == TEXT_EMOTE_DRINK && scene.KillerGuid != person->GetGUID();
            case Tale::Statue:          // nine hours of thinking about funerals
                return !fights && scene.Cast[0].Here() && (emote == TEXT_EMOTE_TICKLE || emote == TEXT_EMOTE_CHICKEN ||
                    emote == TEXT_EMOTE_JOKE || emote == TEXT_EMOTE_DANCE || emote == TEXT_EMOTE_POKE);
            case Tale::House:           // "That's the good chair"
                return scene.Flag && !fights && person->IsSitState() && person->GetExactDist2d(scene.X, scene.Y) < 20.0f;
            case Tale::Funeral:         // "Would you say something"
                return scene.Now == Phase::Ask && (!words.empty() || emote == TEXT_EMOTE_CRY || emote == TEXT_EMOTE_MOURN ||
                    emote == TEXT_EMOTE_PRAY || emote == TEXT_EMOTE_SALUTE || emote == TEXT_EMOTE_KNEEL);
            case Tale::Countdown:       // "Get DOWN"
                return !fights && !scene.Flag && Now() - scene.PhaseSince > 5000 && (emote == TEXT_EMOTE_COWER || emote == TEXT_EMOTE_DUCK || emote == TEXT_EMOTE_LAYDOWN ||
                    emote == TEXT_EMOTE_KNEEL || emote == TEXT_EMOTE_FLOP || emote == TEXT_EMOTE_GROVEL || !person->IsStandState());
            case Tale::Unseen:          // whether a hand would go through
                return !fights && (emote == TEXT_EMOTE_HUG || emote == TEXT_EMOTE_POKE || emote == TEXT_EMOTE_PAT ||
                    emote == TEXT_EMOTE_TICKLE || emote == TEXT_EMOTE_COMFORT || emote == TEXT_EMOTE_CUDDLE);
            case Tale::Apprentice:      // "Turn round?"
                return !fights && !kneels && scene.Flag;
            case Tale::Blade:           // "If somebody would only tell me to"
                return kneels && says("drop");
            case Tale::Verdict:         // "It can't be both"
                return !fights && (says("both") || says("neither"));
            default:
                return false;
        }
    }

    bool TrySecret(Scene& scene, Player* person, uint32 emote, std::string const& said, bool loud, bool atPet)
    {
        if (scene.Found || !s_cfg.SecretCopperPerLevel || person->GetGUID() != scene.Person || !person->IsAlive() ||
            (scene.Now != Phase::Play && scene.Now != Phase::Ask && scene.Now != Phase::Fight && scene.Now != Phase::Kneel &&
             scene.Now != Phase::Flee))
            return false;
        size_t const who = Voice(scene);
        Player* bot = BotOf(scene, who);
        // On their way out already.
        if (IsOdd(scene.What) && scene.Now == Phase::Play && scene.Watching)
            return false;
        if (!bot || !bot->IsAlive() || !scene.Cast[who].Here() || !IsItsSecret(scene, person, bot, emote, said, loud, atPet))
            return false;
        Reveal(scene, who, person);
        return true;
    }

    // ---------------------------------------------------------------- errands

    bool IsFree(Player* bot, bool evenHunting = false);
    std::string WhatKeeps(Player* bot, Player* person);
    bool InBand(Player const* bot, Player const* person);
    bool Unwatched(Player const* bot, Player const* person);
    Recruit* RecruitOf(ObjectGuid bot);
    void ForgetRecruit(ObjectGuid bot);
    void RecruitSays(Recruit const& recruit, Player* person, char const* line);
    Scene* SceneOf(ObjectGuid bot, size_t& who);

    // One that somebody said yes to. World thread.
    struct Errand
    {
        Tale What = Tale::Any;
        ObjectGuid Person;
        ObjectGuid Asker;
        std::string AskerName;
        uint8 Story = 0;
        ObjectGuid Rival;
        std::string Other;              // the rival's name
        WorldLocation Goal;             // where the rival is
        uint32 Until = 0;
        uint32 NextHint = 0;
        uint32 WonAt = 0;
        bool AskerDead = false;         // it fell beside them: what it owes comes by post
        bool Warned = false;
        bool Over = false;
        bool Testing = false;
    };
    std::list<Errand> g_errands;

    // Homebinds lent for one hearthstone.
    struct Lodger
    {
        ObjectGuid Bot;
        WorldLocation Home;
        uint32 AreaId = 0;
        WorldLocation Town;
        uint32 At = 0;
    };
    std::vector<Lodger> g_lodgers;

    char const* AreaName(uint32 areaId)
    {
        AreaTableEntry const* area = sAreaTableStore.LookupEntry(areaId);
        return area && area->AreaName[LOCALE_enUS] ? area->AreaName[LOCALE_enUS] : "";
    }

    // The nearest inn of the zone where neither of them would be cut down at the door.
    bool FindTown(Player const* person, Player const* bot, WorldLocation& town, std::string& name)
    {
        static std::vector<CreatureData const*> inns;
        if (inns.empty())
            for (auto const& [spawnId, data] : sObjectMgr->GetAllCreatureData())
                if (CreatureTemplate const* proto = sObjectMgr->GetCreatureTemplate(data.id);
                    proto && (proto->npcflag & UNIT_NPC_FLAG_INNKEEPER) && (data.phaseMask & PHASEMASK_NORMAL))
                    inns.push_back(&data);

        float best = 6000.0f;
        CreatureData const* found = nullptr;
        for (CreatureData const* inn : inns)
        {
            float const yards = inn->mapId == person->GetMapId() ? person->GetExactDist2d(inn->spawnPoint) : best;
            if (yards >= best || sMapMgr->GetZoneId(PHASEMASK_NORMAL, inn->mapId, inn->spawnPoint) != person->GetZoneId())
                continue;
            FactionTemplateEntry const* faction = sFactionTemplateStore.LookupEntry(sObjectMgr->GetCreatureTemplate(inn->id)->faction);
            auto const unwelcome = [faction](Player const* who)
            {
                FactionTemplateEntry const* theirs = who ? who->GetFactionTemplateEntry() : nullptr;
                return theirs && faction->IsHostileTo(*theirs);
            };
            if (!faction || unwelcome(bot) || unwelcome(person))
                continue;
            best = yards;
            found = inn;
        }
        if (!found)
            return false;
        town = WorldLocation(found->mapId, found->spawnPoint);
        name = AreaName(sMapMgr->GetAreaId(PHASEMASK_NORMAL, found->mapId, found->spawnPoint));
        return !name.empty();
    }

    // "north-west"
    char const* Wind(Player const* person, Position const& place)
    {
        static char const* const kWinds[] = { "north", "north-west", "west", "south-west", "south", "south-east", "east", "north-east" };
        // North is +X and west is +Y.
        float const angle = Position::NormalizeOrientation(std::atan2(place.GetPositionY() - person->GetPositionY(),
            place.GetPositionX() - person->GetPositionX()));
        return kWinds[uint32(std::lround(angle / float(M_PI / 4))) % 8];
    }

    // "north-west of here, a good way off, near Ratchet"
    std::string Where(Player const* person, WorldLocation const& place)
    {
        if (place.GetMapId() != person->GetMapId())
            return "a long way from here";
        float const yards = person->GetExactDist2d(place);
        std::string where = Wind(person, place);
        where += " of here, ";
        where += yards < 90.0f ? "and very close" : yards < 300.0f ? "and not far" : "a good way off";
        uint32 const areaId = sMapMgr->GetAreaId(PHASEMASK_NORMAL, place);
        if (areaId != person->GetZoneId() && areaId != person->GetAreaId())
            if (std::string const name = AreaName(areaId); !name.empty())
                where += ", near " + name;
        return where;
    }

    std::string Placed(char const* line, Player const* person, WorldLocation const& place)
    {
        std::string text = line ? line : "";
        if (text.find("{where}") != std::string::npos)
            Put(text, "{where}", Where(person, place));
        return text;
    }

    Moment StoryMoment(uint8 story)
    {
        return Moment(uint8(Moment::A) + story);
    }

    // What is particular about it, before it sets out. False: not here, not now.
    bool PrepareErrand(Scene& scene, Player* person, Player* asker)
    {
        if (scene.What == Tale::Homeward)
        {
            scene.Story = uint8(urand(0, 2));
            return FindTown(person, asker, scene.Goal, scene.Other) && person->GetExactDist2d(scene.Goal) > 250.0f;
        }

        // Somebody who is about anyway, or somebody who is about to be.
        scene.Story = uint8(urand(0, 3));
        Player* rival = nullptr;
        float best = 1500.0f;
        std::vector<Player*> others;
        for (auto const& pair : ObjectAccessor::GetPlayers())
        {
            Player* bot = pair.second;
            if (!bot || bot == asker || bot == person || !IsFree(bot) || !InBand(bot, person) || bot->GetLevel() > person->GetLevel())
                continue;
            float const yards = bot->GetMapId() == person->GetMapId() && bot->GetZoneId() == person->GetZoneId() ? person->GetExactDist2d(bot) : 0.0f;
            if (yards > 150.0f && yards < best)
            {
                best = yards;
                rival = bot;
            }
            else if (!yards && Unwatched(bot, person))
                others.push_back(bot);
        }
        if (!rival && !others.empty())
            rival = others[urand(0, uint32(others.size()) - 1)];
        if (!rival)
            return false;
        scene.Rival = rival->GetGUID();
        scene.Other = rival->GetName();
        return true;
    }

    // Where a creature of the zone lives, somebody can stand.
    bool PlaceRival(Player* rival, Player* person, WorldLocation& place)
    {
        if (rival->GetMapId() == person->GetMapId() && rival->GetZoneId() == person->GetZoneId())
        {
            place = rival->GetWorldLocation();
            return true;
        }
        std::vector<CreatureData const*> spots;
        for (auto const& [spawnId, data] : sObjectMgr->GetAllCreatureData())
        {
            if (data.mapId != person->GetMapId() || !(data.phaseMask & PHASEMASK_NORMAL))
                continue;
            float const yards = person->GetExactDist2d(data.spawnPoint);
            CreatureTemplate const* proto = yards > 230.0f && yards < 700.0f ? sObjectMgr->GetCreatureTemplate(data.id) : nullptr;
            if (proto && !proto->rank && !(proto->npcflag) && proto->maxlevel <= person->GetLevel() + 2)
                spots.push_back(&data);
        }
        Trinity::Containers::RandomShuffle(spots);
        uint32 tries = 0;
        for (CreatureData const* spot : spots)
        {
            if (++tries > 12)
                break;
            Position const& at = spot->spawnPoint;
            if (sMapMgr->GetZoneId(PHASEMASK_NORMAL, spot->mapId, at) != person->GetZoneId() ||
                PveManager::LandAt(rival, person->GetMap(), at.GetPositionX(), at.GetPositionY(), at.GetPositionZ()) != PveManager::SceneLanding::Done)
                continue;
            place = WorldLocation(spot->mapId, at);
            return true;
        }
        return false;
    }

    // The other end of a grudge: it waits where it is until somebody comes.
    bool StageRival(Scene const& from, Player* person, WorldLocation& place)
    {
        Player* rival = Find(from.Rival);
        if (!rival || !IsFree(rival) || !PlaceRival(rival, person, place))
            return false;

        Scene& scene = g_scenes.emplace_back();
        scene.Id = ++g_nextScene;
        scene.What = Tale::Rival;
        scene.Person = person->GetGUID();
        scene.PersonName = person->GetName();
        scene.Testing = from.Testing;
        scene.Other = from.Cast[0].Name;
        scene.Story = from.Story;
        scene.Quarry = true;
        Actor actor;
        actor.Guid = rival->GetGUID();
        actor.Name = rival->GetName();
        scene.Cast.push_back(actor);
        uint32 const id = scene.Id;
        EditCast(actor.Guid, [id](CastInfo& info) { info = CastInfo(); info.Scene = id; });
        PveManager::SetNoticeHeld(actor.Guid, true);
        PveManager::SceneOrder order;
        order.X = place.GetPositionX();
        order.Y = place.GetPositionY();
        order.Z = place.GetPositionZ();
        PveManager::SetSceneErrand(actor.Guid, order);
        Enter(scene, Phase::Play);
        return true;
    }

    void PlayErrand(Scene& scene)
    {
        Say(scene, 0, StoryMoment(scene.Story));
        auto const no = [](Scene& s) { SayAndGo(s, 0, Moment::Refuse); };
        Ask(scene, 30, [no](Scene& s)
        {
            Player* person = PersonOf(s);
            Player* bot = BotOf(s, 0);
            WorldLocation place = s.Goal;
            if (!person || !MayFollow(bot, person) || !StageRival(s, person, place))
                return SayAndGo(s, 0, Moment::Leave);

            Enter(s, Phase::Play);
            Say(s, 0, Moment::Accept);
            After(s, 200, [place](Scene& t)
            {
                Player* who = PersonOf(t);
                ObjectGuid const asker = t.Cast[0].Guid;
                Join(t, 0, s_cfg.ErrandMinutes, false);
                Recruit* recruit = RecruitOf(asker);
                size_t at = 0;
                if (!recruit || !who)
                {
                    if (Scene* rival = t.Rival.IsEmpty() ? nullptr : SceneOf(t.Rival, at))
                        End(*rival, false, "nobody is coming");
                    return WalkOff(t);
                }
                recruit->Other = t.Other;
                Errand errand;
                errand.What = t.What;
                errand.Person = t.Person;
                errand.Asker = asker;
                errand.AskerName = t.Cast[0].Name;
                errand.Story = t.Story;
                errand.Rival = t.Rival;
                errand.Other = t.Other;
                errand.Goal = place;
                errand.Until = recruit->Until + 3 * MINUTE * IN_MILLISECONDS;
                errand.NextHint = Now() + 2 * MINUTE * IN_MILLISECONDS;
                errand.Testing = t.Testing;
                recruit->NextLine = Placed(Tales::PickLine(t.What, Moment::E), who, place);
                g_errands.push_back(errand);
                WalkOff(t);
            });
        }, no, no);
    }

    void GiveGear(Player* person)
    {
        uint32 const entry = RolledGear::PickGift(person);
        ItemPosCountVec dest;
        if (entry && person->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, entry, 1) == EQUIP_ERR_OK)
        {
            if (Item* item = person->StoreNewItem(dest, entry, true, GenerateItemRandomPropertyId(entry)))
                person->SendNewItem(item, 1, true, false);
            return;
        }
        if (Item* item = entry ? Item::CreateItem(entry, 1, person) : nullptr)
        {
            // No room: it is at the mailbox instead.
            item->SetItemRandomProperties(GenerateItemRandomPropertyId(entry));
            CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
            item->SaveToDB(trans);
            MailDraft("You dropped this", "Your bags were full.").AddItem(item).SendMailTo(trans, MailReceiver(person), MailSender(MAIL_NORMAL, 0));
            CharacterDatabase.CommitTransaction(trans);
            return;
        }
        Give(person, std::max<uint32>(SILVER, PurseFor(person) * 2));   // the realm has no such gear
    }

    // Home by the usual way, to the inn of the zone they are standing in.
    void Hearth(Scene& scene)
    {
        Player* bot = BotOf(scene, 0);
        Player* person = PersonOf(scene);
        Lodger lodger;
        std::string name;
        if (!bot || !bot->IsAlive() || !person || !FindTown(person, bot, lodger.Town, name))
            return WalkOff(scene);
        lodger.Bot = bot->GetGUID();
        lodger.Home = WorldLocation(bot->m_homebindMapId, bot->m_homebindX, bot->m_homebindY, bot->m_homebindZ, 0.0f);
        lodger.AreaId = bot->m_homebindAreaId;
        lodger.At = Now() + 11500;
        g_lodgers.push_back(lodger);
        HoldHere(scene, 0, true, ObjectGuid::Empty);
        bot->SetHomebind(lodger.Town, sMapMgr->GetAreaId(PHASEMASK_NORMAL, lodger.Town));
        bot->CastSpell(bot, 8690, false);       // Hearthstone
        After(scene, 14000, [](Scene& s) { End(s, false, "home"); });
    }

    void TickLodgers()
    {
        for (Lodger& lodger : g_lodgers)
        {
            if (Now() < lodger.At)
                continue;
            Player* bot = Find(lodger.Bot);
            if (!bot && ObjectAccessor::FindConnectedPlayer(lodger.Bot))
                continue;       // between maps
            lodger.At = 0;
            if (!bot)
                continue;
            // Somebody interrupted it. It gets there all the same.
            if (bot->GetMapId() != lodger.Town.GetMapId() || bot->GetExactDist2d(lodger.Town) > 60.0f)
                if (bot->IsAlive() && !bot->IsInCombat())
                    bot->TeleportTo(lodger.Town);
            bot->SetHomebind(lodger.Home, lodger.AreaId);
        }
        g_lodgers.erase(std::remove_if(g_lodgers.begin(), g_lodgers.end(), [](Lodger const& lodger) { return !lodger.At; }), g_lodgers.end());
    }

    void Reward(Errand& errand, Player* person)
    {
        errand.Over = true;
        Recruit* recruit = RecruitOf(errand.Asker);
        if (!recruit)
            return;
        Recruit copy = *recruit;
        ForgetRecruit(errand.Asker);
        Scene* scene = PartWays(copy, person);
        if (!scene)
            return;
        TC_LOG_INFO("scripts.tales", "{} has done what {} wanted ({}).", person->GetName(), errand.AskerName, Tales::KeyOf(errand.What));
        Remember(*scene, 0, Last::Helped);
        HoldHere(*scene, 0, false, person->GetGUID());
        Say(*scene, 0, Moment::H);
        After(*scene, 200, [](Scene& s)
        {
            if (Player* who = PersonOf(s))
                GiveGear(who);
        });
        After(*scene, 1500, Hearth);
    }

    // They turned on whoever they were helping, and it is dead.
    void Turned(Errand& errand, Player* person)
    {
        errand.Over = true;
        TC_LOG_INFO("scripts.tales", "{} killed {}, whom they were helping ({}).", person->GetName(), errand.AskerName, Tales::KeyOf(errand.What));
        size_t who = 0;
        Scene* scene = SceneOf(errand.Rival, who);
        Player* rival = scene ? BotOf(*scene, 0) : nullptr;
        if (!rival || !rival->IsAlive() || scene->Now == Phase::Fight)
            return;
        ClearBeats(*scene);
        scene->Quarry = false;
        if (MayFollow(rival, person) && roll_chance_i(int32(s_cfg.RivalJoinsChance)))
        {
            Join(*scene, 0, s_cfg.RecruitMinutes, false);
            if (Recruit* recruit = RecruitOf(errand.Rival))
            {
                recruit->Other = errand.AskerName;
                if (char const* line = Tales::PickLine(Tale::Rival, Moment::Accept))
                    recruit->NextLine = line;
            }
            return End(*scene, false, "it walks with them now");
        }
        if (rival->GetMapId() == person->GetMapId() && rival->GetDistance(person) < 60.0f)
            return SayAndGo(*scene, 0, Moment::Refuse);
        End(*scene, false, "it never knew");
    }

    // Somebody of some errand's died. theirs: by the person, or by those with them.
    void ErrandDeath(Scene& scene, size_t who, bool theirs)
    {
        ObjectGuid const guid = scene.Cast[who].Guid;
        Player* person = PersonOf(scene);
        for (Errand& errand : g_errands)
        {
            if (errand.Over || !person || errand.Person != person->GetGUID())
                continue;
            if (guid == errand.Asker)
            {
                if (theirs)
                    Turned(errand, person);
                errand.Over = true;
            }
            else if (guid == errand.Rival && !errand.WonAt)
            {
                if (theirs)
                    errand.WonAt = Now();
                else if (Recruit* recruit = RecruitOf(errand.Asker))
                    recruit->Until = Now();
            }
        }
    }

    // ---------------------------------------------------------------- the characters

    void CharacterDecides(Scene& scene)
    {
        Player* person = PersonOf(scene);
        Player* lead = BotOf(scene, 0);
        if (!person || !lead)
            return End(scene, true, "somebody left");

        size_t const fighter = scene.What == Tale::Herald ? 1 : 0;
        // Now and then the drunk simply loses the thread.
        bool const forgot = scene.What == Tale::Drunk && roll_chance_i(30);
        if (!forgot && MayAttack(person, BotOf(scene, fighter) ? BotOf(scene, fighter) : lead))
        {
            Say(scene, 0, Moment::Attack);
            if (scene.What == Tale::Twins)
                Say(scene, 1, Moment::H);
            After(scene, 200, [](Scene& s)
            {
                Player* foe = PersonOf(s);
                if (!foe || !foe->IsAlive())
                    return WalkOff(s);
                // Said already, so nobody cries anything as it starts.
                ClearBeats(s);
                Enter(s, Phase::Fight);
                for (size_t i = 0; i < s.Cast.size(); ++i)
                    if (s.Cast[i].Here() && s.Cast[i].Fights)
                    {
                        FeudWith(s.Cast[i], foe);
                        Engage(s, i, foe);
                    }
                OfferTheKnee(s, 0);
                TC_LOG_INFO("scripts.tales", "Tale {} ({}): {} attacks {}.", s.Id, Tales::KeyOf(s.What),
                    s.Cast[0].Name, s.PersonName);
            });
            return;
        }

        Say(scene, 0, Moment::NoWar);
        if (scene.What == Tale::Twins)
            Say(scene, 1, Moment::G);
        Remember(scene, 0, Last::Met);
        After(scene, 300, [](Scene& s) { WalkOff(s); });
    }

    void PlayCharacter(Scene& scene, Player* person)
    {
        Moment const greeting = Greeting(scene, person);
        size_t const fighter = scene.What == Tale::Herald ? 1 : 0;
        bool const war = MayAttack(person, BotOf(scene, fighter));
        if (scene.What == Tale::Collector)
            scene.Flag = person->GetWeaponForAttack(BASE_ATTACK) != nullptr;
        // They know each other now. It only came to say how it went.
        if (greeting == Moment::YouFound && scene.What != Tale::Friend)
        {
            scene.Found = true;
            Gesture(scene, 0, scene.What == Tale::Duelist ? EMOTE_ONESHOT_BOW : EMOTE_ONESHOT_WAVE);
            Remember(scene, 0, Last::Found);
            return SayAndGo(scene, 0, greeting);
        }
        switch (scene.What)
        {
            case Tale::Twins:
                Say(scene, 0, greeting);
                switch (greeting)
                {
                    case Moment::First:  Say(scene, 1, Moment::A); Say(scene, 0, Moment::B); Say(scene, 1, Moment::C); break;
                    case Moment::YouWon: Say(scene, 1, Moment::D); break;
                    case Moment::ItWon:  Say(scene, 1, Moment::E); break;
                    case Moment::Hates:  Say(scene, 1, Moment::F); break;
                    default: break;
                }
                break;
            case Tale::Duelist:
                Gesture(scene, 0, EMOTE_ONESHOT_BOW);
                Say(scene, 0, greeting);
                Ask(scene, 30,
                    [](Scene& s)
                    {
                        // A bow is consent, War Mode or not.
                        Enter(s, Phase::Play);
                        Gesture(s, 0, EMOTE_ONESHOT_BOW);
                        Say(s, 0, Moment::Accept);
                        After(s, 200, [](Scene& t)
                        {
                            if (Player* foe = PersonOf(t); foe && foe->IsAlive())
                                StartFight(t, foe, 0, Moment::Max, 0);
                            else
                                WalkOff(t);
                        });
                    },
                    [](Scene& s) { Remember(s, 0, Last::Met); SayAndGo(s, 0, Moment::Refuse); },
                    [](Scene& s) { Remember(s, 0, Last::Met); SayAndGo(s, 0, Moment::Leave); });
                return;
            case Tale::Sellsword:
            {
                Say(scene, 0, war || greeting != Moment::First ? greeting : Moment::A);
                Step const decline = [](Scene& s)
                {
                    Player* who = PersonOf(s);
                    Player* bot = BotOf(s, 0);
                    Enter(s, Phase::Play);
                    if (who && bot && MayAttack(who, bot))
                        return CharacterDecides(s);
                    Remember(s, 0, Last::Met);
                    SayAndGo(s, 0, Moment::Refuse);
                };
                Ask(scene, 30, [decline](Scene& s)
                {
                    Player* who = PersonOf(s);
                    if (!MayFollow(BotOf(s, 0), who))
                        return SayAndGo(s, 0, Moment::Leave);
                    uint32 const price = PriceFor(who);
                    if (!who->HasEnoughMoney(price))
                    {
                        Say(s, 0, Moment::B);
                        return decline(s);
                    }
                    who->ModifyMoney(-int32(price));
                    Enter(s, Phase::Play);
                    Say(s, 0, Moment::Accept);
                    After(s, 200, [](Scene& t) { Join(t, 0, s_cfg.RecruitMinutes, false); WalkOff(t); });
                }, decline, decline);
                return;
            }
            case Tale::Friend:
                Gesture(scene, 0, EMOTE_ONESHOT_WAVE);
                if (!MayFollow(BotOf(scene, 0), person))
                    return SayAndGo(scene, 0, Moment::Leave);
                AskToJoin(scene, 0, greeting, s_cfg.RecruitMinutes, greeting != Moment::YouFound);
                return;
            default:
                break;
        }

        if (greeting != Moment::Hates && greeting != Moment::First && scene.What == Tale::Herald)
            Gesture(scene, 1, EMOTE_ONESHOT_ROAR);
        if (scene.What != Tale::Twins)
            Say(scene, 0, greeting);
        if (scene.What == Tale::Berserker)
            Gesture(scene, 0, EMOTE_ONESHOT_BATTLE_ROAR);
        After(scene, 400, CharacterDecides);
    }

    // ---------------------------------------------------------------- the scenes

    float FromPerson(Scene const& scene, Player const* person)
    {
        return person->GetAbsoluteAngle(scene.X, scene.Y);
    }

    bool IsRescue(Tale tale)
    {
        return tale == Tale::LastStand || tale == Tale::Captive || tale == Tale::Deserter;
    }

    // Two of the cast at each other's throats.
    void SetAgainst(Scene& scene, size_t a, size_t b)
    {
        Player* left = BotOf(scene, a);
        Player* right = BotOf(scene, b);
        if (!left || !right)
            return;
        PairStance::Set(scene.Cast[a].Guid, scene.Cast[b].Guid, Stance::Feud);
        for (size_t const who : { a, b })
            EditCast(scene.Cast[who].Guid, [](CastInfo& info) { info.Beaten = false; });
        Engage(scene, a, right);
        Engage(scene, b, left);
    }

    // Nobody helped.
    void Doom(Scene& scene)
    {
        ClearBeats(scene);
        Enter(scene, Phase::Play);
        for (size_t i = 0; i < scene.Cast.size(); ++i)
            if (scene.Cast[i].Here())
            {
                MakePeace(scene, scene.Cast[i]);
                HoldHere(scene, i, true, i ? scene.Cast[0].Guid : ObjectGuid::Empty);
            }
        Pose(scene, 0, UNIT_STAND_STATE_KNEEL);
        size_t const pack = Voice(scene, 1);
        if (scene.What == Tale::Captive)
            Say(scene, pack, Moment::D);
        Say(scene, 0, Moment::F);
        After(scene, 200, [pack](Scene& s)
        {
            Gesture(s, pack, EMOTE_ONESHOT_ATTACK1H);
            Lose(s, 0);
        });
        After(scene, 2500, [pack](Scene& s) { Say(s, pack, Moment::G); After(s, 300, [](Scene& t) { WalkOff(t); }); });
    }

    // Somebody stepped in on the side of the one against the many.
    void Rescue(Scene& scene, Player* person)
    {
        ClearBeats(scene);
        scene.OnYes = scene.OnNo = scene.OnQuiet = nullptr;
        scene.Person = person->GetGUID();
        scene.PersonName = person->GetName();
        Enter(scene, Phase::Fight);
        scene.Flag = true;
        size_t const pack = Voice(scene, 1);
        Say(scene, pack, Moment::H);
        TC_LOG_INFO("scripts.tales", "Tale {} ({}): {} steps in.", scene.Id, Tales::KeyOf(scene.What), scene.PersonName);

        Actor& one = scene.Cast[0];
        Player* lead = BotOf(scene, 0);
        if (one.Here())
            Hold(one, person, Stance::Truce, true);
        if (lead && one.Fights)
        {
            Pose(scene, 0, UNIT_STAND_STATE_STAND);
            lead->SetHealth(std::max<uint32>(lead->GetHealth(), lead->CountPctFromMaxHealth(60)));
            EditCast(one.Guid, [](CastInfo& info) { info.Beaten = false; });
        }

        bool onThem = true;
        for (size_t i = 1; i < scene.Cast.size(); ++i)
        {
            if (!scene.Cast[i].Here())
                continue;
            FeudWith(scene.Cast[i], person);
            if (onThem || !lead || !one.Fights)
                Engage(scene, i, person);
            else
                SetAgainst(scene, 0, i);
            onThem = !onThem;
        }
        scene.NextTarget = Now() + 2000;
    }

    void WitnessOffers(Scene& scene);       // custom_tales_adventures_witness.inl
    void RescueThanks(Scene& scene);

    void RescueWon(Scene& scene)
    {
        ClearBeats(scene);
        Player* person = PersonOf(scene);
        if (!person || !scene.Cast[0].Here())
            return End(scene, true, "the rescued did not live to see it");
        MakePeace(scene, scene.Cast[0]);
        StandNear(scene, 0, 5.0f);
        Pose(scene, 0, UNIT_STAND_STATE_STAND);
        scene.Cast[0].Fights = true;
        Enter(scene, Phase::Play);
        After(scene, 1000, [](Scene& s) { LeaveSomething(s, 0, true); });
        if (scene.What == Tale::Captive)
            return WitnessOffers(scene);        // it was not about a horse
        RescueThanks(scene);
    }

    // As it always went.
    void RescueThanks(Scene& scene)
    {
        Player* person = PersonOf(scene);
        if (!person)
            return End(scene, true, "nobody is here");
        Enter(scene, Phase::Play);
        if (!MayFollow(BotOf(scene, 0), person))
        {
            Remember(scene, 0, Last::Helped);
            Say(scene, 0, Moment::Spared, Tale::Traveller);
            After(scene, 300, [](Scene& s) { WalkOff(s); });
            return;
        }
        After(scene, 3500, [](Scene& s) { AskToJoin(s, 0, Moment::E, s_cfg.RecruitMinutes, false); });
    }

    void PlayRescue(Scene& scene)
    {
        Say(scene, 0, scene.What == Tale::Captive ? Moment::Max : Moment::A);
        if (scene.What == Tale::Captive)
        {
            Pose(scene, 0, UNIT_STAND_STATE_KNEEL);
            Say(scene, 1, Moment::A);
            Say(scene, 0, Moment::B);
            Say(scene, 1, Moment::C);
        }
        else
        {
            Say(scene, 1, Moment::B);
            if (scene.What == Tale::Deserter)
                Say(scene, 1, Moment::D);
            Say(scene, scene.Cast.size() > 2 ? 2 : 1, Moment::C);
        }

        // A last look at whoever is watching, and then it happens.
        After(scene, scene.What == Tale::LastStand ? 1500 : 12000, [](Scene& s)
        {
            if (s.What == Tale::Captive)
                return Doom(s);
            Enter(s, Phase::Spar);
            s.Until = Now() + 70 * IN_MILLISECONDS;
            // Two at a time: the third hangs back, as they do.
            for (size_t i = 1; i < s.Cast.size() && i < 3; ++i)
                if (s.Cast[i].Here())
                    SetAgainst(s, 0, i);
        });
    }

    void PlayDuel(Scene& scene)
    {
        scene.Other = scene.Cast[1].Name;
        Say(scene, 0, Moment::A);
        scene.Other = scene.Cast[0].Name;
        Say(scene, 1, Moment::B);
        Say(scene, 0, Moment::C);
        Say(scene, 1, Moment::D);
        After(scene, 800, [](Scene& s)
        {
            Gesture(s, 0, EMOTE_ONESHOT_BOW);
            Gesture(s, 1, EMOTE_ONESHOT_BOW);
        });
        After(scene, 2000, [](Scene& s)
        {
            Enter(s, Phase::Spar);
            s.Until = Now() + 90 * IN_MILLISECONDS;
            SetAgainst(s, 0, 1);
        });
    }

    void DuelDecided(Scene& scene, size_t loser)
    {
        size_t const winner = loser ? 0 : 1;
        ClearBeats(scene);
        for (size_t i = 0; i < 2; ++i)
        {
            MakePeace(scene, scene.Cast[i]);
            HoldHere(scene, i, true, scene.Cast[i ? 0 : 1].Guid);
            if (Player* bot = BotOf(scene, i))
                bot->CombatStop(true);
        }
        Pose(scene, loser, UNIT_STAND_STATE_KNEEL);
        scene.Other = scene.Cast[winner].Name;
        Enter(scene, Phase::Play);
        Say(scene, loser, Moment::E);
        Say(scene, winner, Moment::F);
        auto const stopped = [loser, winner](Scene& s)
        {
            Enter(s, Phase::Play);
            Pose(s, loser, UNIT_STAND_STATE_STAND);
            Remember(s, winner, Last::Helped);
            Remember(s, loser, Last::Helped);
            LeaveSomething(s, winner, true);
            SayAndGo(s, winner, Moment::Spared);
        };
        // A nod, a shake of the head, a word: anything at all is enough.
        Ask(scene, 7, stopped, stopped, [loser, winner](Scene& s)
        {
            Enter(s, Phase::Play);
            if (urand(0, 1))
            {
                Pose(s, loser, UNIT_STAND_STATE_STAND);
                return SayAndGo(s, winner, Moment::G);
            }
            Gesture(s, winner, EMOTE_ONESHOT_ATTACK1H);
            Lose(s, loser);
            SayAndGo(s, winner, Moment::H);
        });
    }

    // ---------------------------------------------------------------- small strange things

    bool Begin(Player* person, Tale tale, Player* lead, bool forced, bool near);

    // Somebody sitting across from a door, for when the person comes by.
    struct Sitter
    {
        ObjectGuid Bot;
        ObjectGuid Person;
        uint8 Story = 0;
        std::string Town;
        WorldLocation Goal;
        uint32 Until = 0;
    };
    std::list<Sitter> g_sitters;

    void Pay(Scene& scene)
    {
        After(scene, 200, [](Scene& s)
        {
            if (Player* person = PersonOf(s); person && s_cfg.SecretCopperPerLevel)
                Give(person, PurseFor(person));
            LeaveSomething(s, 0, false);
        });
    }

    // Its last line, and off. Whatever it had to give away is given.
    void Finish(Scene& scene, size_t who, Moment moment, bool pays = false, bool run = false)
    {
        Enter(scene, Phase::Play);
        scene.Watching = true;
        Say(scene, who, moment);
        if (pays)
            Pay(scene);
        After(scene, 300, [run](Scene& s) { WalkOff(s, run); });
    }

    Step Finishing(size_t who, Moment moment, bool pays = false, bool run = false)
    {
        return [=](Scene& s) { Finish(s, who, moment, pays, run); };
    }

    void WriteTo(Scene& scene, uint32 copper)
    {
        if (Player* person = PersonOf(scene))
            Post(scene.What, Moment::Letter, person, scene.Cast[0].Guid, scene.Cast[0].Name, scene.Testing, copper, scene.Other);
    }

    // Their hand on it: one copper.
    bool TakeCopper(Scene const& scene)
    {
        Player* person = PersonOf(scene);
        if (!person || !person->HasEnoughMoney(uint32(1)))
            return false;
        person->ModifyMoney(-1);
        return true;
    }

    // --- somebody hides, and somebody asks -----------------------------------

    void PlayMarked(Scene& scene)
    {
        scene.Story = uint8(urand(0, 2));
        Say(scene, 0, StoryMoment(scene.Story));
        After(scene, 200, [](Scene& s)
        {
            s.Watching = true;      // down, and out of sight
            StandNear(s, 0, 3.0f);
        });
        After(scene, 15000, [](Scene& s)
        {
            Player* person = PersonOf(s);
            if (!person || !Begin(person, Tale::Hunters, nullptr, true, s.Near))
                return Finish(s, 0, Moment::Farewell);
            Scene& hunters = g_scenes.back();
            hunters.Other = s.Cast[0].Name;
            hunters.Rival = s.Cast[0].Guid;
            hunters.Story = s.Story;
            hunters.Testing = s.Testing;
            After(s, 170000, Finishing(0, Moment::Farewell));
        });
    }

    // The one these are after, as long as it is still down there.
    Scene* HiddenFrom(Scene const& hunters)
    {
        size_t who = 0;
        Scene* scene = SceneOf(hunters.Rival, who);
        return scene && scene->What == Tale::Marked && scene->Cast[0].Here() && scene->Now != Phase::Leave ? scene : nullptr;
    }

    void HuntersAnswered(Scene& scene, bool nodded)
    {
        static constexpr Moment kNod[] = { Moment::D, Moment::E, Moment::F };
        static constexpr Moment kShake[] = { Moment::G, Moment::H, Moment::Refuse };
        static constexpr Moment kHiddenShake[] = { Moment::G, Moment::H, Moment::Betray };
        uint8 const story = std::min<uint8>(scene.Story, 2);
        // The bookkeeper is run after when it is given away, the cousin when it is not one.
        bool const chase = story == (nodded ? 1 : 2);
        bool const theirFace = !story && !nodded;       // the drawing is of whoever is lying about it

        Enter(scene, Phase::Play);
        scene.Watching = true;
        Say(scene, 0, (nodded ? kNod : kShake)[story]);
        if (story == 1 && !nodded)
            Pay(scene);
        if (Scene* hidden = HiddenFrom(scene))
        {
            ClearBeats(*hidden);
            hidden->Cursor = scene.Cursor + 500;
            Finish(*hidden, 0, nodded ? kNod[story] : kHiddenShake[story], false, chase || theirFace);
            if (story == 2 && nodded)
                WriteTo(*hidden, PurseFor(PersonOf(scene)));
        }
        After(scene, 300, [chase, theirFace](Scene& s)
        {
            Player* person = PersonOf(s);
            if (theirFace && person && person->IsAlive() && MayAttack(person, BotOf(s, 0)))
                return StartFight(s, person, 0, Moment::Attack, 0);
            WalkOff(s, chase);
        });
    }

    void PlayHunters(Scene& scene)
    {
        Scene* hidden = HiddenFrom(scene);
        if (!hidden)
        {
            Player* gone = Find(scene.Rival);
            return Finish(scene, 0, gone && gone->IsAlive() ? Moment::Leave : Moment::Offer);
        }
        ClearBeats(*hidden);
        After(*hidden, 120000, Finishing(0, Moment::Farewell));
        Say(scene, 0, StoryMoment(scene.Story));
        Ask(scene, 35, [](Scene& s) { HuntersAnswered(s, true); }, [](Scene& s) { HuntersAnswered(s, false); },
            [](Scene& s)
            {
                Finish(s, 0, Moment::Leave);
                if (Scene* lucky = HiddenFrom(s))
                {
                    ClearBeats(*lucky);
                    lucky->Cursor = s.Cursor + 6000;
                    Finish(*lucky, 0, Moment::Farewell);
                }
            });
    }

    // One of either lot died.
    void HuntDeath(Scene& scene, size_t who, bool theirs)
    {
        Player* person = PersonOf(scene);
        if (!theirs || !person)
            return;
        if (scene.What == Tale::Marked)
        {
            ObjectGuid from;
            for (Scene& other : g_scenes)
                if (other.What == Tale::Hunters && other.Rival == scene.Cast[who].Guid && (other.Now == Phase::Play || other.Now == Phase::Ask))
                {
                    from = other.Cast[Voice(other)].Guid;
                    ClearBeats(other);
                    other.OnYes = other.OnNo = other.OnQuiet = nullptr;
                    Finish(other, Voice(other), Moment::Offer);
                }
            for (auto const& pair : ObjectAccessor::GetPlayers())
                if (from.IsEmpty() && pair.second && IsFree(pair.second))
                    from = pair.second->GetGUID();
            Post(Tale::Hunters, Moment::Letter, person, from, "", scene.Testing, PriceFor(person) / 2, scene.Cast[who].Name);
        }
        else if (scene.What == Tale::Hunters && !Standing(scene, 0))
            if (Scene* hidden = HiddenFrom(scene))
            {
                ClearBeats(*hidden);
                hidden->Cursor = Now() + 3000;
                Finish(*hidden, 0, Moment::Offer);
            }
    }

    // --- somebody does not go home -------------------------------------------

    void PlayHomeward(Scene& scene)
    {
        if (!scene.Flag)
        {
            Say(scene, 0, StoryMoment(scene.Story));
            auto const parted = [](Moment moment)
            {
                return [moment](Scene& s)
                {
                    g_sitters.push_back({ s.Cast[0].Guid, s.Person, s.Story, s.Other, s.Goal, Now() + 90 * MINUTE * IN_MILLISECONDS });
                    Finish(s, 0, moment);
                };
            };
            return Ask(scene, 40, parted(Moment::Accept), parted(Moment::Refuse), parted(Moment::Leave));
        }

        Pose(scene, 0, UNIT_STAND_STATE_SIT);
        Say(scene, 0, Moment::D);
        Ask(scene, 60, [](Scene& s)
        {
            Enter(s, Phase::Play);
            s.Watching = true;
            Pose(s, 0, UNIT_STAND_STATE_STAND);
            Remember(s, 0, Last::Helped);
            Say(s, 0, Moment(uint8(Moment::F) + s.Story));
            if (!s.Story)
                Pay(s);
            After(s, 500, [](Scene& t)
            {
                // In at the door.
                PveManager::SceneOrder order;
                order.X = t.Goal.GetPositionX();
                order.Y = t.Goal.GetPositionY();
                order.Z = t.Goal.GetPositionZ();
                order.Walk = true;
                PveManager::SetSceneErrand(t.Cast[0].Guid, order);
                if (Player* person = PersonOf(t); person && t.Story == 1)
                    WriteTo(t, PurseFor(person));
                Enter(t, Phase::Leave);
                t.Until = Now() + 50 * IN_MILLISECONDS;
            });
        }, Finishing(0, Moment::Refuse), Finishing(0, Moment::Leave));
    }

    // --- the rest of them ----------------------------------------------------

    void SettleVerdict(Scene& scene, size_t loser)
    {
        Enter(scene, Phase::Play);
        scene.Watching = true;
        scene.Other = scene.Cast[1 - loser].Name;
        Say(scene, loser, Moment::Attack);
        After(scene, 300, [](Scene& s)
        {
            Enter(s, Phase::Spar);
            s.Until = Now() + 60 * IN_MILLISECONDS;
            SetAgainst(s, 0, 1);
        });
    }

    // --- a crew with somewhere booked -----------------------------------------

    // Everybody of their party who is not a hired fighter, themselves left out.
    std::vector<Player*> PartyOf(Player* person)
    {
        std::vector<Player*> party;
        if (Group* group = Hirelings::SharedGroup(person))
            for (GroupReference* itr = group->GetFirstMember(); itr; itr = itr->next())
                if (Player* member = itr->GetSource(); member && member != person && IsPerson(member))
                    party.push_back(member);
        return party;
    }

    // Whom a side can be filled up with, nearest their own level first. They
    // are only copied, so it does not matter what they are doing.
    std::vector<ObjectGuid> StandIns(Scene const& scene, Player const* person, int32 levels)
    {
        std::vector<std::pair<int32, ObjectGuid>> found;
        for (auto const& pair : ObjectAccessor::GetPlayers())
        {
            Player* bot = pair.second;
            if (!bot || !IsWorldBot(bot) || !bot->IsInWorld() || Hirelings::IsHireling(bot) ||
                std::any_of(scene.Cast.begin(), scene.Cast.end(), [bot](Actor const& actor) { return actor.Guid == bot->GetGUID(); }))
                continue;
            int32 const gap = std::abs(int32(bot->GetLevel()) - int32(person->GetLevel()));
            if (gap <= levels)
                found.emplace_back(gap, bot->GetGUID());
        }
        Trinity::Containers::RandomShuffle(found);
        std::stable_sort(found.begin(), found.end(), [](auto const& a, auto const& b) { return a.first < b.first; });
        std::vector<ObjectGuid> guids;
        for (auto const& [gap, guid] : found)
            guids.push_back(guid);
        return guids;
    }

    bool BookPlace(Scene& scene, Player* person)
    {
        uint32 const people = 1 + uint32(PartyOf(person).size());
        if (people > 5)
            return false;       // a raid
        scene.Story = uint8(urand(0, 2));
        // Five a side takes more bots than there are at some levels.
        bool const crowd = StandIns(scene, person, 4).size() >= 6;
        bool const arena = !crowd || roll_chance_i(int32(s_cfg.ArenaChance));
        scene.Place = Challenge::PickPlace(person, arena, s_cfg.Battlegrounds, arena ? std::max(3u, people) : 5);
        if (!scene.Place)
            scene.Place = Challenge::PickPlace(person, true, s_cfg.Battlegrounds, std::max(3u, people));
        scene.Flag = scene.Place && std::find(s_cfg.Battlegrounds.begin(), s_cfg.Battlegrounds.end(), scene.Place) != s_cfg.Battlegrounds.end();
        scene.Other = Challenge::NameOf(scene.Place);
        return scene.Place && !scene.Other.empty();
    }

    void OffToTheMatch(Scene& scene)
    {
        Player* person = PersonOf(scene);
        if (!person || !person->IsAlive())
            return Finish(scene, 0, Moment::Farewell);

        Challenge::Terms terms;
        terms.Caller = person->GetGUID();
        terms.Type = scene.Place;
        terms.Where = scene.Other;
        terms.Stakes = s_cfg.Stakes;
        for (Player* member : PartyOf(person))
        {
            // Whoever is standing there goes along; anybody busy is asked.
            bool const beside = InOpenWorld(member) && member->GetMapId() == person->GetMapId() && member->GetDistance(person) < 100.0f &&
                member->IsAlive() && !member->IsInCombat() && !member->IsInFlight() && !member->isAFK() && !member->duel;
            (beside ? terms.Beside : terms.Called).push_back(member->GetGUID());
        }
        for (Actor const& actor : scene.Cast)
            if (actor.Here())
                terms.Crew.push_back(actor.Guid);
        // Whoever walks with them fights at their side there too.
        for (auto const& pair : ObjectAccessor::GetPlayers())
            if (Player* bot = pair.second; bot && Hirelings::EmployerGuid(bot->GetGUID()) == person->GetGUID() && IsWorldBot(bot))
                terms.Allies.push_back(bot->GetGUID());

        size_t const people = 1 + terms.Beside.size() + terms.Called.size();
        size_t side = std::max<size_t>({ scene.Flag ? size_t(5) : size_t(3), people, terms.Crew.size() });
        std::vector<ObjectGuid> const standIns = StandIns(scene, person, 80);
        size_t next = 0;
        // Taken in turns, so that neither side gets all the good ones.
        while (next < standIns.size() && (terms.Crew.size() < side || people + terms.Allies.size() < side))
        {
            if (terms.Crew.size() < side)
                terms.Crew.push_back(standIns[next++]);
            if (next < standIns.size() && people + terms.Allies.size() < side)
                terms.Allies.push_back(standIns[next++]);
        }
        // Somebody of the party may not come, and the places are kept even.
        for (size_t spare = 0; spare < people && next < standIns.size(); ++spare)
            terms.Allies.push_back(standIns[next++]);

        terms.Over = [leader = scene.Cast[0].Guid, name = scene.Cast[0].Name, where = scene.Other, story = scene.Story % 3,
            testing = scene.Testing](Player* caller, bool won)
        {
            static Moment const kBeaten[] = { Moment::YouWon, Moment::YouSpared, Moment::YouMocked };
            static Moment const kBeat[] = { Moment::ItWon, Moment::YouFled, Moment::Hates };
            Post(Tale::Challenge, won ? kBeaten[story] : kBeat[story], caller, leader, name, testing, 0, where);
            if (won)
                HandOver(caller, Tale::Challenge, leader, name);
        };
        if (!Challenge::Start(std::move(terms)))
            return Finish(scene, 0, Moment::Farewell);
        End(scene, true, "off to a match");
    }

#include "custom_tales_pictures.inl"
#include "custom_tales_wagon.inl"
#include "custom_tales_adventures.inl"
#include "custom_tales_adventures_hunt.inl"
#include "custom_tales_adventures_family.inl"
#include "custom_tales_adventures_machine.inl"
#include "custom_tales_adventures_witness.inl"

    void PlayOdd(Scene& scene)
    {
        if (IsPicture(scene.What))
            return PlayPicture(scene);
        switch (scene.What)
        {
            case Tale::Marked:
                return PlayMarked(scene);
            case Tale::Homeward:
                return PlayHomeward(scene);
            case Tale::Wagon:
                return PlayWagon(scene);

            case Tale::Census:
                Say(scene, 0, Moment::A);
                return Ask(scene, 40, Finishing(0, Moment::Accept), [](Scene& s)
                {
                    // It writes down what it is told.
                    if (Player* person = PersonOf(s))
                        WriteTo(s, PurseFor(person));
                    Finish(s, 0, Moment::Refuse);
                }, Finishing(0, Moment::Leave));

            case Tale::Statue:
            {
                Pose(scene, 1, UNIT_STAND_STATE_SIT);
                Say(scene, 1, Moment::A);
                After(scene, 5000, [](Scene&) { });
                Say(scene, 1, Moment::B);
                After(scene, 9000, [](Scene& s) { Say(s, 0, Moment::C); });
                auto const alone = [](Moment moment)
                {
                    return [moment](Scene& s)
                    {
                        Enter(s, Phase::Play);
                        s.Watching = true;
                        Say(s, 1, moment);
                        After(s, 500, [](Scene& t) { Release(t, t.Cast[1], true); });
                        After(s, 12000, Finishing(0, Moment::H));
                    };
                };
                After(scene, 4500, [alone](Scene& s)
                {
                    Pose(s, 1, UNIT_STAND_STATE_STAND);
                    Say(s, 1, Moment::D);
                    Ask(s, 40, [](Scene& t)
                    {
                        Enter(t, Phase::Play);
                        t.Watching = true;
                        Say(t, 1, Moment::E);
                        Pay(t);
                        Say(t, 0, Moment::F);
                        After(t, 500, [](Scene& u) { WalkOff(u); });
                    }, alone(Moment::G), alone(Moment::Leave));
                });
                return;
            }

            case Tale::House:
                Say(scene, 0, Moment::A);
                Say(scene, 0, Moment::B);
                After(scene, 2500, [](Scene& s)
                {
                    Say(s, 0, Moment::C);
                    After(s, 100, [](Scene& t) { t.Flag = true; });
                    After(s, 45000, Finishing(0, Moment::D));
                });
                return;

            case Tale::Double:
                Gesture(scene, 0, EMOTE_ONESHOT_BOW);
                Say(scene, 0, Moment::A);
                After(scene, 3500, [](Scene& s)
                {
                    Say(s, 0, Moment::B);
                    Ask(s, 40, [](Scene& t)
                    {
                        if (Player* person = PersonOf(t))
                            WriteTo(t, PurseFor(person));
                        Finish(t, 0, Moment::Accept);
                    }, Finishing(0, Moment::Refuse), Finishing(0, Moment::Leave));
                });
                return;

            case Tale::Funeral:
                Pose(scene, 0, UNIT_STAND_STATE_KNEEL);
                Say(scene, 0, Moment::A);
                Say(scene, 1, Moment::B);
                After(scene, 2000, [](Scene& s)
                {
                    Say(s, 0, Moment::C);
                    Say(s, 1, Moment::D);
                    Say(s, 0, Moment::E);
                    Ask(s, 60, Finishing(0, Moment::F), Finishing(0, Moment::F), Finishing(0, Moment::F));
                });
                return;

            case Tale::Auction:
                Gesture(scene, 0, EMOTE_ONESHOT_POINT);
                Say(scene, 0, Moment::A);
                Say(scene, 0, Moment::B);
                return Ask(scene, 40, [](Scene& s)
                {
                    if (!TakeCopper(s))
                        return Finish(s, 0, Moment::Leave);
                    Gesture(s, 0, EMOTE_ONESHOT_CHEER);
                    if (Player* person = PersonOf(s))
                        WriteTo(s, PurseFor(person));
                    Finish(s, 0, Moment::Accept);
                }, Finishing(0, Moment::Refuse), Finishing(0, Moment::Leave));

            case Tale::Countdown:
                Say(scene, 0, Moment::A);
                for (Moment const moment : { Moment::B, Moment::C, Moment::D })
                    After(scene, 1800, [moment](Scene& s) { Say(s, 0, moment); });
                After(scene, 5500, [](Scene& s)
                {
                    Say(s, 0, Moment::E);
                    s.Flag = true;
                    After(s, 5000, [](Scene& t)
                    {
                        uint32 const roll = urand(1, 100);
                        if (roll > 25)
                            return Finish(t, 0, roll > 60 ? Moment::F : Moment::H);
                        // What it was counting to.
                        Say(t, 0, Moment::G);
                        After(t, 100, [](Scene& u) { Lose(u, 0); });
                        After(t, 8000, [](Scene& u) { End(u, true, "it was counting to that"); });
                    });
                });
                return;

            case Tale::Tomorrow:
                Gesture(scene, 0, EMOTE_ONESHOT_WAVE);
                Say(scene, 0, Moment::A);
                Say(scene, 0, Moment::B);
                return Ask(scene, 40, Finishing(0, Moment::Accept, true), Finishing(0, Moment::Refuse, false, true),
                    Finishing(0, Moment::Leave));

            case Tale::Egg:
                Pose(scene, 0, UNIT_STAND_STATE_SIT);
                Say(scene, 0, Moment::A);
                Say(scene, 0, Moment::B);
                Say(scene, 0, Moment::C);
                {
                    // Whoever nods has it, from its first word until it gets up.
                    auto const taken = [](Scene& s)
                    {
                        Pose(s, 0, UNIT_STAND_STATE_STAND);
                        if (Player* taker = Find(s.Answerer))
                            if (!taker->AddItem(11110, 1))      // Chicken Egg: there is a companion in it
                                Give(taker, PurseFor(taker));
                        Finish(s, 0, Moment::Accept, false, true);
                    };
                    auto const stays = [taken](Moment moment)
                    {
                        return [taken, moment](Scene& s)
                        {
                            Enter(s, Phase::Play);
                            s.Watching = true;
                            s.OnYes = taken;
                            Say(s, 0, moment);
                            After(s, 45000, [](Scene& t)
                            {
                                t.OnYes = nullptr;
                                Pose(t, 0, UNIT_STAND_STATE_STAND);
                                Say(t, 0, Moment::D);
                                After(t, 300, [](Scene& u) { WalkOff(u); });
                            });
                        };
                    };
                    Ask(scene, 45, taken, stays(Moment::Refuse), stays(Moment::Leave));
                }
                return;

            case Tale::Unseen:
                Say(scene, 0, Moment::A);
                return Ask(scene, 40, Finishing(0, Moment::Accept, true), Finishing(0, Moment::Refuse), Finishing(0, Moment::Leave));

            case Tale::Apprentice:
                Say(scene, 0, Moment::A);
                Say(scene, 0, Moment::B);
                After(scene, 100, [](Scene& s) { s.Story = 1; });       // it has asked
                After(scene, 14000, CharacterDecides);
                return;

            case Tale::Blade:
                Say(scene, 0, Moment::A);
                After(scene, 400, CharacterDecides);
                return;

            case Tale::Toll:
            {
                auto const refused = [](Scene& s)
                {
                    Player* person = PersonOf(s);
                    if (!person || !MayAttack(person, BotOf(s, 0)))
                        return Finish(s, 0, Moment::Refuse);
                    Enter(s, Phase::Play);
                    CharacterDecides(s);
                };
                Say(scene, 0, Moment::A);
                return Ask(scene, 35, [refused](Scene& s)
                {
                    if (!TakeCopper(s))
                        return refused(s);
                    Gesture(s, 0, EMOTE_ONESHOT_SALUTE);
                    Finish(s, 0, Moment::Accept, true);
                }, refused, refused);
            }

            case Tale::Verdict:
                for (uint8 i = 0; i < 4; ++i)
                {
                    scene.Other = scene.Cast[i % 2 ? 0 : 1].Name;
                    Say(scene, i % 2, StoryMoment(i));
                }
                return Ask(scene, 40, [](Scene& s) { SettleVerdict(s, 1); }, [](Scene& s) { SettleVerdict(s, 0); },
                    Finishing(1, Moment::Leave));

            case Tale::Challenge:
            {
                static Moment const kSpeech[3][3] = { { Moment::A, Moment::B, Moment::C }, { Moment::D, Moment::E, Moment::F },
                    { Moment::G, Moment::H, Moment::Offer } };
                for (size_t i = 0; i < 3; ++i)
                    Say(scene, i % 2, kSpeech[scene.Story % 3][i]);
                return Ask(scene, 45, [](Scene& s)
                {
                    Enter(s, Phase::Play);
                    s.Watching = true;
                    Gesture(s, 0, EMOTE_ONESHOT_CHEER);
                    Say(s, 0, Moment::Accept);
                    After(s, 300, OffToTheMatch);
                }, Finishing(0, Moment::Refuse), Finishing(0, Moment::Leave));
            }

            default:
                return WalkOff(scene);
        }
    }

    // Every quarter of a second while one of them is being played.
    void TickOdd(Scene& scene, Player* person)
    {
        Player* bot = BotOf(scene, 0);
        if (!bot || !bot->IsAlive())
            return;
        if (scene.What == Tale::Marked && scene.Watching)
            Pose(scene, 0, person->isMoving() || bot->isMoving() || !Arrived(scene, 0) ? UNIT_STAND_STATE_STAND : UNIT_STAND_STATE_KNEEL);
        else if (scene.What == Tale::Apprentice && scene.Story == 1 && !scene.Flag)
        {
            // They looked at it, and then they turned their back.
            if (person->HasInArc(float(M_PI), bot))
                scene.SaidFacing = true, scene.FarSince = 0;
            else if (scene.SaidFacing && !scene.FarSince)
                scene.FarSince = Now();
            else if (scene.SaidFacing && Now() - scene.FarSince > 2500)
                scene.Flag = true;
        }
    }

    void PlayBloodDebt(Scene& scene)
    {
        // Somebody who lay under a wagon, and was told that help was coming.
        if (scene.Story)
            Say(scene, 0, Moment::Hates, Tale::Wagon);
        else
            Say(scene, 0, Moment::A);
        if (scene.Cast.size() > 1)
            Say(scene, 1, Moment::B);
        Say(scene, scene.Cast.size() > 2 ? 2 : 0, Moment::C);
        After(scene, 400, CharacterDecides);
    }

    void PlayCamp(Scene& scene)
    {
        Say(scene, 0, Moment::A);
        After(scene, 200, [](Scene& s)
        {
            Player* bot = BotOf(s, 0);
            if (bot && s_cfg.CampfireObject)
                bot->SummonGameObject(s_cfg.CampfireObject, s.X, s.Y, s.Z, 0.0f, QuaternionData(), 300s,
                    GO_SUMMON_TIMED_DESPAWN);
            for (size_t i = 0; i < s.Cast.size(); ++i)
                Pose(s, i, UNIT_STAND_STATE_SIT);
        });
        size_t const third = scene.Cast.size() > 2 ? 2 : 0;
        Moment const talk[] = { Moment::B, Moment::C, Moment::D, Moment::E };
        size_t const who[] = { 1, 0, third, 1 };
        for (size_t i = 0; i < 4; ++i)
            After(scene, 6000, [line = talk[i], speaker = who[i]](Scene& s) { Say(s, speaker, line); });
        After(scene, 20000, [](Scene& s)
        {
            for (size_t i = 0; i < s.Cast.size(); ++i)
                Pose(s, i, UNIT_STAND_STATE_STAND);
            Say(s, 0, Moment::H);
            After(s, 500, [](Scene& t) { WalkOff(t); });
        });
    }

    void PlayTavern(Scene& scene)
    {
        Say(scene, 0, Moment::A);
        After(scene, 200, [](Scene& s)
        {
            for (size_t i = 0; i < s.Cast.size(); ++i)
                Pose(s, i, UNIT_STAND_STATE_SIT);
        });
        Moment const talk[] = { Moment::B, Moment::C, Moment::F, Moment::D, Moment::E, Moment::G };
        size_t const who[] = { 1, 0, 1, 1, 0, 0 };
        for (size_t i = 0; i < 6; ++i)
            After(scene, 7000, [line = talk[i], speaker = who[i]](Scene& s) { Say(s, speaker, line); });
        After(scene, 15000, [](Scene& s)
        {
            for (size_t i = 0; i < s.Cast.size(); ++i)
                Pose(s, i, UNIT_STAND_STATE_STAND);
            Say(s, 1, Moment::H);
            After(s, 500, [](Scene& t) { WalkOff(t); });
        });
    }

    void PlayGrave(Scene& scene)
    {
        Pose(scene, 0, UNIT_STAND_STATE_KNEEL);
        Say(scene, 0, Moment::A);
        // It has not seen anybody yet. RunScene notices when they come close.
        After(scene, 60000, [](Scene& s)
        {
            Say(s, 0, Moment::G);
            After(s, 500, [](Scene& t) { WalkOff(t); });
        });
    }

    void GraveNoticed(Scene& scene, Player* person)
    {
        scene.Flag = true;
        ClearBeats(scene);
        if (scene.KillerGuid == person->GetGUID())
        {
            Pose(scene, 0, UNIT_STAND_STATE_STAND);
            Say(scene, 0, Moment::C);
            After(scene, 300, [](Scene& s)
            {
                Player* who = PersonOf(s);
                Player* bot = BotOf(s, 0);
                if (who && bot && MayAttack(who, bot))
                    StartFight(s, who, 0, Moment::D, 0);
                else
                    SayAndGo(s, 0, Moment::E);
            });
            return;
        }
        Say(scene, 0, Moment::B);
        auto const thanks = [](Scene& s)
        {
            Remember(s, 0, Last::Helped);
            LeaveSomething(s, 0, false);
            SayAndGo(s, 0, Moment::F);
        };
        Ask(scene, 40, thanks, [](Scene& s) { SayAndGo(s, 0, Moment::E); }, [](Scene& s) { SayAndGo(s, 0, Moment::G); });
    }

    void PlayStranger(Scene& scene, Player* person)
    {
        Say(scene, 0, Greeting(scene, person));
        auto const answered = [](Moment moment)
        {
            return [moment](Scene& s) { Remember(s, 0, Last::Helped); LeaveSomething(s, 0, false); SayAndGo(s, 0, moment); };
        };
        Ask(scene, 40, answered(Moment::Accept), answered(Moment::Refuse),
            [](Scene& s) { SayAndGo(s, 0, Moment::Leave); });
    }

    void PlayTraveller(Scene& scene, Player* person)
    {
        Pose(scene, 0, UNIT_STAND_STATE_SIT);
        if (Player* bot = BotOf(scene, 0))
            bot->SetHealth(std::max<uint32>(1, bot->CountPctFromMaxHealth(20)));
        Say(scene, 0, Greeting(scene, person));
        Ask(scene, 45,
            [](Scene& s)
            {
                if (Player* bot = BotOf(s, 0))
                    bot->SetHealth(std::max<uint32>(bot->GetHealth(), bot->CountPctFromMaxHealth(80)));
                Remember(s, 0, Last::Helped);
                Pose(s, 0, UNIT_STAND_STATE_STAND);
                LeaveSomething(s, 0, false);
                SayAndGo(s, 0, Moment::Accept);
            },
            [](Scene& s) { Pose(s, 0, UNIT_STAND_STATE_STAND); SayAndGo(s, 0, Moment::Refuse); },
            [](Scene& s) { Pose(s, 0, UNIT_STAND_STATE_STAND); SayAndGo(s, 0, Moment::Leave); });
    }

    // It keeps its distance, and keeps an eye out.
    void PlayDebtRepaid(Scene& scene)
    {
        scene.Watching = true;
        scene.Until = Now() + 150 * IN_MILLISECONDS;
    }

    void PlayWhisperer(Scene& scene, Player* person)
    {
        Say(scene, 0, Greeting(scene, person));
        std::vector<Moment> lines = { Moment::A, Moment::B, Moment::C, Moment::D };
        for (uint32 i = 0; i < 2; ++i)
        {
            size_t const pick = urand(0, uint32(lines.size()) - 1);
            After(scene, 9000, [moment = lines[pick]](Scene& s) { Say(s, 0, moment); });
            lines.erase(lines.begin() + ptrdiff_t(pick));
        }
        After(scene, 9000, [](Scene& s) { StandNear(s, 0, 6.0f); });
        After(scene, 6000, CharacterDecides);
    }

    void Play(Scene& scene, Player* person)
    {
        Enter(scene, Phase::Play);
        scene.Cursor = Now();
        MarkSeen(person, scene.What);
        TC_LOG_INFO("scripts.tales", "Tale {} ({}) begins for {} in {}.", scene.Id, Tales::KeyOf(scene.What),
            scene.PersonName, BountyBoard::ZoneName(person->GetZoneId()));
        switch (scene.What)
        {
            case Tale::Whisperer:   return PlayWhisperer(scene, person);
            case Tale::Duel:        return PlayDuel(scene);
            case Tale::LastStand:
            case Tale::Captive:
            case Tale::Deserter:    return PlayRescue(scene);
            case Tale::BloodDebt:   return PlayBloodDebt(scene);
            case Tale::DebtRepaid:  return PlayDebtRepaid(scene);
            case Tale::Camp:        return PlayCamp(scene);
            case Tale::Grave:       return PlayGrave(scene);
            case Tale::Tavern:      return PlayTavern(scene);
            case Tale::Stranger:    return PlayStranger(scene, person);
            case Tale::Traveller:   return PlayTraveller(scene, person);
            case Tale::Grudge:      return PlayErrand(scene);
            case Tale::Hunters:     return PlayHunters(scene);
            default:                return IsOdd(scene.What) ? PlayOdd(scene) : PlayCharacter(scene, person);
        }
    }

    // ---------------------------------------------------------------- staging

    // How far in front of the person a scene is set, 0 for one that walks up to them.
    float SpotYards(Scene const& scene)
    {
        switch (scene.What)
        {
            case Tale::Homeward:  return scene.Flag ? 16.0f : 0.0f;
            case Tale::Statue:
            case Tale::Funeral:   return 22.0f;
            case Tale::House:
            case Tale::Egg:       return 15.0f;
            case Tale::Duel:
            case Tale::LastStand:
            case Tale::Captive:   return 32.0f;
            case Tale::Camp:
            case Tale::Grave:     return 28.0f;
            case Tale::Traveller: return 20.0f;
            case Tale::Tavern:    return 6.0f;
            case Tale::Crate:     return 11.0f;
            case Tale::Wiseguys:  return 13.0f;
            case Tale::Standoff:
            case Tale::Sisters:   return 26.0f;
            case Tale::Gentleman: return scene.Story >= 2 ? 14.0f : 0.0f;
            default:              return 0.0f;
        }
    }

    void TakePlaces(Scene& scene, Player* person)
    {
        float const facing = FromPerson(scene, person);
        size_t const count = scene.Cast.size();
        if (PicturePlaces(scene, facing))
            return;
        switch (scene.What)
        {
            case Tale::Duel:
            case Tale::Tavern:
            case Tale::Funeral:
                for (size_t i = 0; i < count; ++i)
                {
                    float const side = facing + (i ? -1.0f : 1.0f) * float(M_PI) / 2.0f;
                    float const gap = scene.What == Tale::Tavern ? 1.2f : scene.What == Tale::Funeral ? 1.8f : 3.0f;
                    StandAt(scene, i, scene.X + gap * std::cos(side), scene.Y + gap * std::sin(side),
                        scene.What == Tale::Funeral ? ObjectGuid::Empty : scene.Cast[i ? 0 : 1].Guid);
                }
                break;
            case Tale::Statue:
                StandAt(scene, 0, scene.X, scene.Y, scene.Person);
                StandAt(scene, 1, scene.X + 4.0f * std::cos(facing + 1.4f), scene.Y + 4.0f * std::sin(facing + 1.4f), scene.Cast[0].Guid);
                break;
            case Tale::LastStand:
            case Tale::Captive:
                StandAt(scene, 0, scene.X, scene.Y, scene.What == Tale::Captive ? scene.Person : scene.Cast[1].Guid);
                for (size_t i = 1; i < count; ++i)
                {
                    float const around = facing + (float(i) - float(count) / 2.0f) * 1.1f;
                    float const gap = scene.What == Tale::Captive ? 2.0f : 6.0f;
                    StandAt(scene, i, scene.X + gap * std::cos(around), scene.Y + gap * std::sin(around),
                        scene.Cast[0].Guid);
                }
                break;
            case Tale::Camp:
                for (size_t i = 0; i < count; ++i)
                {
                    float const around = facing + 2.0f * float(M_PI) * float(i) / float(count);
                    StandAt(scene, i, scene.X + 2.3f * std::cos(around), scene.Y + 2.3f * std::sin(around), ObjectGuid::Empty);
                }
                break;
            case Tale::Grave:
                StandAt(scene, 0, scene.X - 1.8f * std::cos(facing), scene.Y - 1.8f * std::sin(facing), ObjectGuid::Empty);
                break;
            default:
                StandAt(scene, 0, scene.X, scene.Y, scene.Person);
                break;
        }
    }

    void WalkIn(Scene& scene, Player* person)
    {
        scene.AtSpot = SpotYards(scene) > 0.0f;
        if (!scene.AtSpot)
        {
            for (size_t i = 0; i < scene.Cast.size(); ++i)
            {
                // The others have a wagon to be at.
                if (scene.What == Tale::Wagon && i)
                    break;
                float near = 7.0f + 1.5f * float(i);
                if (scene.What == Tale::Whisperer || scene.What == Tale::DebtRepaid)
                    near = 38.0f;
                else if (scene.What == Tale::Deserter)
                    near = i ? 14.0f + 2.0f * float(i) : 5.0f;
                else if (float const own = PictureNear(scene, i))
                    near = own;
                StandNear(scene, i, near);
            }
            return;
        }

        if (Now() < scene.NextAim)
            return;
        // All of them through the door first, or somebody gets no place.
        for (size_t i = 0; i < scene.Cast.size(); ++i)
            if (scene.Cast[i].Here() && !BotOf(scene, i))
                return;
        scene.NextAim = Now() + 2000;
        switch (PveManager::FindSceneSpot(person, SpotYards(scene), person->GetOrientation(), scene.X, scene.Y, scene.Z))
        {
            case PveManager::SceneLanding::Done:
                scene.SpotFound = true;
                scene.O = person->GetOrientation();
                TakePlaces(scene, person);
                break;
            case PveManager::SceneLanding::Retry:
                break;
            default:
                if (++scene.Tries > 10)
                    End(scene, true, "no room for it here");
                break;
        }
    }

    // The test landing: in plain sight, no walk to wait for.
    PveManager::SceneLanding LandNear(Scene& scene, Player* person)
    {
        for (Actor const& actor : scene.Cast)
        {
            Player* bot = Find(actor.Guid);
            if (!bot || !bot->IsAlive() || !bot->IsInGrid())
            {
                scene.Refusals.Add(!bot ? std::string("a bot is not in the world") :
                    bot->GetName() + (bot->IsAlive() ? " is not in a grid" : " is dead"));
                return PveManager::SceneLanding::Refused;
            }
            float x = 0.0f, y = 0.0f, z = 0.0f;
            // Somewhere it can walk from.
            if (auto const spot = PveManager::FindSceneSpot(person, 40.0f, frand(0.0f, 6.28f), x, y, z); spot != PveManager::SceneLanding::Done)
            {
                scene.Refusals.Add(spot == PveManager::SceneLanding::Retry ? "no path lookups left this second" :
                    "no spot in view 40 yards away with a route to it");
                return spot;
            }
            if (!bot->TeleportTo(person->GetMapId(), x, y, z, 0.0f))
            {
                scene.Refusals.Add("the teleport of " + bot->GetName() + " was refused");
                return PveManager::SceneLanding::Refused;
            }
        }
        return PveManager::SceneLanding::Done;
    }

    // ---------------------------------------------------------------- one tick of one tale

    void RunBeats(Scene& scene)
    {
        // A step may clear the queue, or end the tale.
        while (!scene.Beats.empty() && scene.Now != Phase::Done && scene.Beats.front().Due <= Now())
        {
            Step const step = std::move(scene.Beats.front().Do);
            scene.Beats.pop_front();
            if (step)
                step(scene);
        }
    }

    void RunFight(Scene& scene, Player* person)
    {
        uint8 const side = IsRescue(scene.What) && scene.Flag ? 1 : 0;
        uint32 const now = Now();
        bool near = false;
        for (size_t i = 0; i < scene.Cast.size(); ++i)
        {
            Actor& actor = scene.Cast[i];
            Player* bot = actor.Here() && actor.Side == side && actor.Fights ? BotOf(scene, i) : nullptr;
            if (!bot)
                continue;
            // The wagon's come running all the way from it.
            // Nor is anybody to be had behind the gates of a town where nobody may be struck.
            near |= bot->GetMapId() == person->GetMapId() && bot->GetDistance(person) < (scene.What == Tale::Wagon ? 180.0f : 90.0f) &&
                !person->IsInSanctuary();

            size_t const voice = scene.What == Tale::Herald ? 0 : i;
            if (!IsRescue(scene.What))
            {
                if (!actor.SaidLow && bot->HealthBelowPct(25))
                {
                    actor.SaidMid = actor.SaidLow = true;
                    Say(scene, voice, Moment::Low);
                    // The coward does what a coward does.
                    if (scene.What == Tale::Coward && !scene.Flag)
                    {
                        scene.Flag = true;
                        MakePeace(scene, actor);
                        float x, y, z;
                        PveManager::SceneOrder order;
                        order.Pacified = true;
                        if (PveManager::FindSceneSpot(bot, 60.0f, person->GetAbsoluteAngle(bot), x, y, z) == PveManager::SceneLanding::Done)
                            order.X = x, order.Y = y, order.Z = z;
                        else
                            order.X = bot->GetPositionX(), order.Y = bot->GetPositionY(), order.Z = bot->GetPositionZ();
                        PveManager::SetSceneErrand(actor.Guid, order);
                        Enter(scene, Phase::Flee);
                        scene.Until = now + 25 * IN_MILLISECONDS;
                        return;
                    }
                }
                else if (!actor.SaidMid && bot->HealthBelowPct(55))
                {
                    actor.SaidMid = true;
                    Say(scene, voice, Moment::Mid);
                }
            }
        }

        // Whoever ran out of somebody to fight finds somebody.
        if (side == 1 && now >= scene.NextTarget)
        {
            scene.NextTarget = now + 2000;
            auto const idle = [](Actor const& actor)
            {
                Player* target = Find(actor.Target);
                return !target || !target->IsAlive();
            };
            for (size_t i = 1; i < scene.Cast.size(); ++i)
                if (scene.Cast[i].Here() && idle(scene.Cast[i]))
                    Engage(scene, i, person);
            Actor& one = scene.Cast[0];
            if (one.Here() && one.Fights && idle(one))
                for (size_t i = 1; i < scene.Cast.size(); ++i)
                    if (scene.Cast[i].Here())
                    {
                        PairStance::Set(one.Guid, scene.Cast[i].Guid, Stance::Feud);
                        Engage(scene, 0, BotOf(scene, i));
                        break;
                    }
        }

        // They got away.
        if (near)
            scene.FarSince = 0;
        else if (!scene.FarSince)
            scene.FarSince = now;
        else if (now - scene.FarSince > 8 * IN_MILLISECONDS)
        {
            size_t const voice = Voice(scene, side);
            if (side == 1)
                return Doom(scene);
            if (scene.Quarry)
            {
                // It is not going anywhere, and they may be back.
                for (Actor& actor : scene.Cast)
                    if (actor.Here())
                        MakePeace(scene, actor);
                HoldHere(scene, voice, false, ObjectGuid::Empty);
                return Enter(scene, Phase::Play);
            }
            Say(scene, voice, Moment::Chase);
            Remember(scene, voice, Last::YouFled);
            return WalkOff(scene);
        }

        if (now - scene.PhaseSince > 6 * MINUTE * IN_MILLISECONDS)
            WalkOff(scene);
    }

    // No way in: where the person was, and what was wrong with every try.
    void LogRefusals(Scene const& scene, Player* person)
    {
        std::string reasons;
        for (auto const& [reason, count] : scene.Refusals.Counts)
            reasons += Trinity::StringFormat("{}{}x {}", reasons.empty() ? "" : ", ", count, reason);
        TC_LOG_INFO("scripts.tales", "Tale {} ({}) could not reach {} at {:.1f} {:.1f} {:.1f}, map {} zone {} area {}, {}: {}. Last spot: {}.",
            scene.Id, Tales::KeyOf(scene.What), scene.PersonName, person->GetPositionX(), person->GetPositionY(),
            person->GetPositionZ(), person->GetMapId(), person->GetZoneId(), person->GetAreaId(),
            person->IsOutdoors() ? "outdoors" : "indoors", reasons.empty() ? "no reason given" : reasons,
            scene.Refusals.LastSpot.empty() ? "none" : scene.Refusals.LastSpot);
    }

    // They are in a fight that has nothing to do with the tale: nobody goes on
    // talking over it. What was to be said is said afterwards.
    bool WaitsForThem(Scene& scene, Player* person, uint32 passed)
    {
        if ((scene.Now != Phase::Play && scene.Now != Phase::Ask) || !person->IsInCombat() || scene.Held > 90 * IN_MILLISECONDS)
            return false;
        // Those that are about a fight.
        if (IsRescue(scene.What) || IsErrand(scene.What) || scene.What == Tale::DebtRepaid || scene.Quarry)
            return false;
        for (size_t i = 0; i < scene.Cast.size(); ++i)
            if (Player* bot = scene.Cast[i].Here() ? BotOf(scene, i) : nullptr)
                if (bot->IsInCombatWith(person))
                    return false;
        if (!scene.Held)
            TC_LOG_INFO("scripts.tales", "Tale {} ({}) waits for {}, who is in a fight.", scene.Id, Tales::KeyOf(scene.What), scene.PersonName);
        scene.Held += std::max<uint32>(1, passed);
        for (Beat& beat : scene.Beats)
            beat.Due += passed;
        scene.Cursor += passed;
        scene.PhaseSince += passed;
        if (scene.Until)
            scene.Until += passed;
        if (scene.WaitSince)
            scene.WaitSince += passed;
        return true;
    }

    void RunScene(Scene& scene)
    {
        if (IsAdventure(scene.What))
            return RunStory(scene);

        uint32 const now = Now();
        uint32 const passed = scene.Ticked ? now - scene.Ticked : 0;
        scene.Ticked = now;
        Player* person = PersonOf(scene);

        for (Actor& actor : scene.Cast)
            if (actor.Here())
            {
                Player* bot = Find(actor.Guid);
                if (!bot || bot->InBattleground())
                {
                    // Between maps for a moment, on its way in.
                    if ((scene.Now <= Phase::Approach || scene.Quarry) && ObjectAccessor::FindConnectedPlayer(actor.Guid))
                        continue;
                    Release(scene, actor, false);
                }
            }

        // Something takes them one by one, the lead as well.
        if (!scene.Cast[0].Here() && !scene.Cast[0].Dead && (scene.What != Tale::Trophy || !scene.Cast[Voice(scene)].Here()))
            return End(scene, true, "its lead is gone");

        // Nobody left to see it. Closing time.
        if (!person || !InOpenWorld(person))
            return End(scene, true, "nobody is here");
        if (scene.Now > Phase::Approach && !scene.Quarry)
            if (Player* lead = BotOf(scene, Voice(scene)))
                if (lead->GetMapId() != person->GetMapId() || lead->GetDistance(person) > 400.0f)
                    return End(scene, true, "they moved on");

        if (scene.Now != Phase::Gather)
            KeepThePeace(scene);

        if (WaitsForThem(scene, person, passed))
            return;
        RunBeats(scene);

        TickSky(scene, person);

        // How they stand, or what they have put away, can be the answer.
        TrySecret(scene, person, 0, "", false, false);
        if (IsPicture(scene.What) && (scene.Now == Phase::Play || scene.Now == Phase::Ask))
            TickPicture(scene, person);
        if (scene.What == Tale::Wagon && (scene.Now == Phase::Play || scene.Now == Phase::Ask))
            TickWagon(scene, person);

        switch (scene.Now)
        {
            case Phase::Gather:
            {
                if (now - scene.PhaseSince < 1000u * scene.Tries)
                    break;
                ++scene.Tries;
                std::vector<Player*> cast;
                for (Actor const& actor : scene.Cast)
                    if (Player* bot = Find(actor.Guid))
                        cast.push_back(bot);
                PveManager::SceneLanding landing = PveManager::SceneLanding::Refused;
                if (cast.size() != scene.Cast.size())
                    scene.Refusals.Add("a bot is not in the world");
                else
                    landing = scene.Near ? LandNear(scene, person) : PveManager::LandSceneCast(cast, person, &scene.Refusals);
                // Nobody has had time to look yet: that says nothing about the place.
                if (landing == PveManager::SceneLanding::Retry && now - scene.PhaseSince < 60 * IN_MILLISECONDS)
                    --scene.Tries;
                if (landing == PveManager::SceneLanding::Done)
                {
                    Enter(scene, Phase::Approach);
                    DressUp(scene);
                    scene.Tries = 0;
                    scene.NextAim = now + 1000;
                    // On their way at once: with nothing to do they would go
                    // back to their own lives.
                    if (scene.What == Tale::Wagon)
                        WagonLands(scene);
                    else
                        for (size_t i = 0; i < scene.Cast.size(); ++i)
                            StandNear(scene, i, 30.0f);
                    if (!SpotYards(scene))
                        WalkIn(scene, person);
                }
                else if (scene.Tries > 12)
                {
                    LogRefusals(scene, person);
                    End(scene, false, "no way in");
                }
                break;
            }
            case Phase::Approach:
            {
                if (scene.AtSpot || SpotYards(scene) > 0.0f)
                {
                    // Set further on if they have walked away from it.
                    bool const stale = scene.SpotFound && person->GetExactDist2d(scene.X, scene.Y) > 75.0f;
                    if (!scene.SpotFound || (stale && now >= scene.NextAim))
                        WalkIn(scene, person);
                    if (scene.Now != Phase::Approach)
                        break;
                }

                if (scene.What == Tale::Wagon)
                {
                    WagonAims(scene, person);
                    if (scene.Now != Phase::Approach)
                        break;
                }

                Player* lead = BotOf(scene, 0);
                if (!lead)
                    break;
                bool const sameMap = lead->GetMapId() == person->GetMapId();
                if (now - scene.PhaseSince > 170 * IN_MILLISECONDS ||
                    (now - scene.PhaseSince > 10 * IN_MILLISECONDS && (!sameMap || lead->GetDistance(person) > 330.0f)))
                {
                    End(scene, true, "they could not be caught up with");
                    break;
                }
                // Nobody makes a speech at somebody who is busy.
                if (person->IsInCombat() || !person->IsAlive())
                    if (scene.What != Tale::DebtRepaid)
                        break;

                bool ready = ((!scene.AtSpot && scene.What != Tale::Wagon) || scene.SpotFound) && Arrived(scene, 0);
                bool all = ready;
                for (size_t i = 1; i < scene.Cast.size() && scene.What != Tale::Wagon; ++i)
                    all = all && (!scene.Cast[i].Here() || Arrived(scene, i));
                if (ready && !scene.Until)
                    scene.Until = now + 15 * IN_MILLISECONDS;
                if (ready && (all || now >= scene.Until))
                {
                    if ((scene.What == Tale::Grave || scene.What == Tale::Funeral || (scene.What == Tale::Gentleman && scene.AtSpot)) && s_cfg.GraveObject)
                        lead->SummonGameObject(s_cfg.GraveObject, scene.X, scene.Y, scene.Z, FromPerson(scene, person) + float(M_PI),
                            QuaternionData::fromEulerAnglesZYX(FromPerson(scene, person) + float(M_PI), 0.0f, 0.0f), 240s, GO_SUMMON_TIMED_DESPAWN);
                    Play(scene, person);
                }
                break;
            }
            case Phase::Play:
                if (IsOdd(scene.What) && !IsPicture(scene.What))
                    TickOdd(scene, person);
                if (scene.Now != Phase::Play)
                    break;
                if (scene.What == Tale::Grave && !scene.Flag)
                    if (Player* lead = BotOf(scene, 0); lead && lead->GetDistance(person) < 13.0f)
                        GraveNoticed(scene, person);
                if (scene.What == Tale::Camp && !person->IsInCombat())
                    if (Player* lead = BotOf(scene, 0); lead && lead->GetDistance(person) < 14.0f)
                    {
                        if (!scene.Flag)
                        {
                            scene.Flag = true;
                            Say(scene, Voice(scene), Moment::F);
                        }
                        else if (person->IsSitState() && !scene.Watching)
                        {
                            scene.Watching = true;
                            for (size_t i = 0; i < scene.Cast.size(); ++i)
                                if (scene.Cast[i].Here())
                                    Remember(scene, i, Last::Helped);
                            Say(scene, Voice(scene), Moment::G);
                        }
                    }
                if (scene.What == Tale::DebtRepaid && scene.Watching)
                {
                    bool inTrouble = person->IsAlive() && person->IsInCombat() && person->HealthBelowPct(65);
                    if (person->IsInCombat())
                        for (Unit* attacker : person->getAttackers())
                            if (Player* owner = attacker ? attacker->GetCharmerOrOwnerPlayerOrPlayerItself() : nullptr)
                                inTrouble |= owner != person;
                    if (inTrouble && MayFollow(BotOf(scene, 0), person))
                    {
                        scene.Watching = false;
                        if (char const* line = Tales::PickLine(Tale::DebtRepaid, Moment::A))
                            Speak(BotOf(scene, 0), person, Fill(line, person, scene.Cast[0].Guid, scene.Cast[0].Name, "", ""), false, true);
                        ObjectGuid const bot = scene.Cast[0].Guid;
                        Join(scene, 0, 8, false);
                        for (Recruit& recruit : g_recruits)
                            if (recruit.Bot == bot)
                                if (char const* line = Tales::PickLine(Tale::DebtRepaid, Moment::B))
                                    recruit.NextLine = line;
                        End(scene, false, "the debt is being repaid");
                    }
                    else if (now >= scene.Until && !person->IsInCombat())
                    {
                        scene.Watching = false;
                        StandNear(scene, 0, 6.0f, true);
                        After(scene, 9000, [](Scene& s)
                        {
                            Player* who = PersonOf(s);
                            if (MayFollow(BotOf(s, 0), who))
                                AskToJoin(s, 0, Moment::C, s_cfg.RecruitMinutes, false);
                            else
                                WalkOff(s);
                        });
                    }
                }
                else if (scene.Quarry)
                {
                    // Its side of it, once, to whoever has come this far.
                    Player* lead = BotOf(scene, 0);
                    if (lead && !scene.Flag && !person->IsInCombat() && lead->GetMapId() == person->GetMapId() &&
                        lead->GetDistance(person) < 26.0f && lead->IsWithinLOSInMap(person))
                    {
                        scene.Flag = true;
                        HoldHere(scene, 0, false, scene.Person);
                        Say(scene, 0, StoryMoment(scene.Story));
                    }
                }
                else if (scene.Beats.empty() && now - scene.PhaseSince > 30 * IN_MILLISECONDS && now > scene.Cursor + 5000)
                    WalkOff(scene);
                break;
            case Phase::Ask:
                if (now >= scene.Until && scene.Beats.empty())
                {
                    Step const quiet = std::move(scene.OnQuiet);
                    scene.OnYes = scene.OnNo = scene.OnQuiet = nullptr;
                    if (quiet)
                        quiet(scene);
                    else
                        WalkOff(scene);
                }
                break;
            case Phase::Fight:
                RunFight(scene, person);
                break;
            case Phase::Spar:
            {
                Player* one = BotOf(scene, 0);
                if (scene.What == Tale::LastStand && one && one->HealthBelowPct(60) && !scene.Cast[0].SaidMid)
                {
                    scene.Cast[0].SaidMid = true;
                    Say(scene, 0, Moment::D);
                }
                if (now >= scene.Until)
                {
                    // Neither of them could finish it. Whoever is worse off has lost.
                    if (scene.What == Tale::Duel || scene.What == Tale::Verdict)
                    {
                        Player* two = BotOf(scene, 1);
                        DuelDecided(scene, one && two && one->GetHealthPct() > two->GetHealthPct() ? 1 : 0);
                    }
                    else
                        Doom(scene);
                }
                break;
            }
            case Phase::Kneel:
            {
                Player* bot = BotOf(scene, Voice(scene));
                if (now >= scene.Until || (bot && bot->GetDistance(person) > 35.0f && now - scene.PhaseSince > 3000))
                    Spare(scene, false);
                break;
            }
            case Phase::Flee:
                if (now >= scene.Until)
                {
                    Remember(scene, 0, Last::ItFled);
                    End(scene, true, "it got away");
                }
                break;
            case Phase::Leave:
            {
                bool gone = scene.Beats.empty();
                for (size_t i = 0; i < scene.Cast.size(); ++i)
                    if (scene.Cast[i].Here())
                        gone = gone && Arrived(scene, i);
                if (gone || now >= scene.Until || (scene.Testing && g_testHurry && now - scene.PhaseSince > 3 * IN_MILLISECONDS))
                    End(scene, true, "told");
                break;
            }
            case Phase::Done:
                break;
        }
    }

    // ---------------------------------------------------------------- what just happened

    Scene* SceneOf(ObjectGuid bot, size_t& who)
    {
        for (Scene& scene : g_scenes)
            if (scene.Now != Phase::Done)
                for (size_t i = 0; i < scene.Cast.size(); ++i)
                    if (scene.Cast[i].Guid == bot && !scene.Cast[i].Gone)
                    {
                        who = i;
                        return &scene;
                    }
        return nullptr;
    }

    void OnHit(ObjectGuid bot, Player* person)
    {
        // The last arrow of somebody who is already dead.
        if (!person->IsAlive())
            return;
        size_t who = 0;
        if (Scene* scene = SceneOf(bot, who))
        {
            Actor& actor = scene->Cast[who];
            if (!actor.Here())
                return;
            if (IsAdventure(scene->What))
                return StoryHit(*scene, who, person);
            switch (scene->Now)
            {
                case Phase::Kneel:      // an execution
                case Phase::Flee:       // a chase
                case Phase::Gather:
                case Phase::Done:
                    return;
                case Phase::Fight:
                    // Somebody else wades in, on whichever side.
                    for (Actor& other : scene->Cast)
                        if (other.Here() && other.Side == actor.Side && other.Fights)
                            FeudWith(other, person);
                    return;
                default:
                    break;
            }

            if (IsRescue(scene->What))
            {
                if (actor.Side == 1)
                    return Rescue(*scene, person);
                // They joined the pack instead. It watches them do its work.
                for (Actor& other : scene->Cast)
                    if (other.Here())
                        MakePeace(*scene, other);
                for (size_t i = 1; i < scene->Cast.size(); ++i)
                    if (scene->Cast[i].Here())
                        HoldHere(*scene, i, false, scene->Cast[0].Guid);
                scene->Flag = false;
                actor.Fights = scene->What != Tale::Captive;
                return StartFight(*scene, person, 0, Moment::Struck, who);
            }

            // Both duellists turn on whoever breaks in; everybody at a fire
            // gets up from it.
            for (Actor& other : scene->Cast)
                if (other.Here())
                    MakePeace(*scene, other);
            // The champion says nothing, and a twin cries out for the other.
            size_t crier = scene->What == Tale::Herald ? 0 : scene->What == Tale::Twins ? 1 - who : who;
            if (!scene->Cast[crier].Here())
                crier = who;
            return StartFight(*scene, person, 0, Moment::Struck, crier);
        }

        // One that had already said goodbye.
        for (Lingering& linger : g_lingering)
            if (linger.Bot == bot)
            {
                linger.Fighting = true;
                linger.Until = Now() + 2 * MINUTE * IN_MILLISECONDS;
                linger.People.insert(person->GetGUID().GetRawValue());
                PairStance::SetShared(bot, person->GetGUID(), Stance::Feud);
                Actor stub;
                stub.Guid = bot;
                HoldLoot(stub, person);
                uint64 const raw = person->GetGUID().GetRawValue();
                EditCast(bot, [raw](CastInfo& info) { info.Foes.push_back(raw); });
            }
    }

    // How they killed it before this.
    std::string LastWay(Scene const& scene, size_t who)
    {
        Player const* person = PersonOf(scene);
        return person ? BondOf(person, scene.Cast[who].Guid).How : std::string();
    }

    // It has just written to them (the deathless).
    bool KnowsThem(Scene const& scene, size_t who)
    {
        Player const* person = PersonOf(scene);
        return person && scene.What == Tale::Deathless && !scene.Found && BondOf(person, scene.Cast[who].Guid).Outcome == Last::Found;
    }

    // One of the cast died by somebody's hand.
    // theirs: a person did it, or somebody walking with them.
    void OnCastDied(Scene& scene, size_t who, bool theirs)
    {
        Actor& actor = scene.Cast[who];
        if (IsAdventure(scene.What))
            return StoryDied(scene, who, theirs);
        if (actor.Dead)
            return;     // the tale did it itself
        actor.Dead = true;
        // A fall, the sea, somebody else's quarrel: nobody's story.
        if (!theirs && scene.Now != Phase::Fight)
            return End(scene, true, Trinity::StringFormat("{} died of something else", actor.Name).c_str());
        uint8 const side = actor.Side;
        TC_LOG_INFO("scripts.tales", "Tale {} ({}): {} dies.", scene.Id, Tales::KeyOf(scene.What), actor.Name);
        ErrandDeath(scene, who, theirs);
        HuntDeath(scene, who, theirs);
        // The last of them to fall, or the one a herald does the talking for.
        if (theirs && scene.Now == Phase::Fight && IsFighter(scene.What) && (!Standing(scene, 0) || (scene.What == Tale::Herald && who == 1)))
            LeaveSomething(scene, who, true);
        if (theirs && IsPicture(scene.What))
            PictureDeath(scene, who);
        if (scene.What == Tale::Wagon)
            return WagonDeath(scene, who, theirs);

        if (IsRescue(scene.What) && scene.Flag)
        {
            if (side == 1 && !Standing(scene, 1))
                return RescueWon(scene);
            if (side == 0)
            {
                // Too late. The rest is between the person and the pack.
                Say(scene, 0, Moment::F);
            }
            return;
        }
        if (IsRescue(scene.What))
        {
            ClearBeats(scene);
            Enter(scene, Phase::Play);
            if (side == 0)
            {
                Say(scene, 0, Moment::F);
                if (theirs)
                    Remember(scene, 0, Last::YouWon);
                Say(scene, Voice(scene, 1), Moment::G);
            }
            After(scene, 300, [](Scene& s) { WalkOff(s); });
            return;
        }

        if (scene.What == Tale::Herald && who == 1)
        {
            ClearBeats(scene);
            if (theirs)
                Remember(scene, 0, Last::YouWon);
            Enter(scene, Phase::Play);
            Say(scene, 0, Moment::Slain);
            After(scene, 300, [](Scene& s) { WalkOff(s); });
            return;
        }

        // A herald who dies announcing takes the memory with them, and the
        // champion fights on in silence.
        if (scene.What == Tale::Twins || scene.What == Tale::BloodDebt || scene.What == Tale::Duel ||
            scene.What == Tale::Camp || scene.What == Tale::Tavern || scene.What == Tale::Hunters ||
            scene.What == Tale::Statue || scene.What == Tale::Funeral || scene.What == Tale::Verdict || IsPicture(scene.What))
        {
            ClearBeats(scene);
            Say(scene, who, Moment::Slain);
            if (Standing(scene, 0))
            {
                if (scene.What == Tale::Twins)
                    Say(scene, Voice(scene), Moment::Fallen);
                OfferTheKnee(scene, 0);
                if (theirs)
                    Remember(scene, who, Last::YouWon);
                return;
            }
        }
        else
        {
            ClearBeats(scene);
            if (scene.What == Tale::Herald && Standing(scene, 0))
            {
                Say(scene, who, Moment::Slain);
                return;
            }
            // Not when it had already told them everything.
            std::string const before = theirs && !scene.Found && who == 0 ? LastWay(scene, who) : std::string();
            if (theirs)
                Remember(scene, who, Last::YouWon);
            if (theirs && !scene.Found && who == 0)
                DiedInCharacter(scene, who, before);
            Say(scene, who, KnowsThem(scene, who) ? Moment::Secret : Moment::Slain);
            Enter(scene, Phase::Leave);
            scene.Until = Now() + 6 * IN_MILLISECONDS;
            return;
        }

        if (theirs)
            Remember(scene, who, Last::YouWon);
        Enter(scene, Phase::Leave);
        scene.Until = Now() + 6 * IN_MILLISECONDS;
    }

    void OnPersonDied(ObjectGuid person)
    {
        for (Scene& scene : g_scenes)
        {
            if (scene.Person != person || scene.Now != Phase::Fight)
                continue;
            if (IsAdventure(scene.What))
            {
                StoryLost(scene, false);
                continue;
            }
            uint8 const side = IsRescue(scene.What) && scene.Flag ? 1 : 0;
            size_t const voice = Voice(scene, side);
            if (!scene.Cast[voice].Here())
                continue;
            ClearBeats(scene);
            for (Actor& actor : scene.Cast)
                if (actor.Here())
                    MakePeace(scene, actor);
            for (size_t i = 0; i < scene.Cast.size(); ++i)
                if (scene.Cast[i].Here())
                {
                    if (Player* bot = BotOf(scene, i))
                        Cleanse(bot);
                    HoldHere(scene, i, false, ObjectGuid::Empty);
                }
            Remember(scene, voice, Last::ItWon);
            Enter(scene, Phase::Play);
            TC_LOG_INFO("scripts.tales", "Tale {} ({}): {} is dead.", scene.Id, Tales::KeyOf(scene.What), scene.PersonName);
            After(scene, 1500, [voice](Scene& s)
            {
                Gesture(s, voice, s.What == Tale::Duelist ? EMOTE_ONESHOT_SALUTE : EMOTE_ONESHOT_LAUGH);
                Say(s, voice, Moment::Kills);
                After(s, 1500, [](Scene& t) { WalkOff(t); });
            });
        }
    }

    Recruit* RecruitOf(ObjectGuid bot)
    {
        for (Recruit& recruit : g_recruits)
            if (recruit.Bot == bot)
                return &recruit;
        return nullptr;
    }

    void ForgetRecruit(ObjectGuid bot)
    {
        g_recruits.remove_if([bot](Recruit const& recruit) { return recruit.Bot == bot; });
    }

    void RecruitSays(Recruit const& recruit, Player* person, char const* line)
    {
        Player* bot = Find(recruit.Bot);
        if (!bot || !person || !line)
            return;
        // On the move there is time for one breath, not a speech.
        std::string whole;
        for (std::string const& part : Parts(Fill(line, person, recruit.Bot, recruit.Name, recruit.Other, "")))
            Speak(bot, person, part, false, false);
    }

    void OnDeath(Note const& note)
    {
        Player* person = note.By.IsEmpty() ? nullptr : Find(note.By);
        bool const byPerson = person && IsPerson(person);
        Recruit* const killerRecruit = note.By.IsEmpty() ? nullptr : RecruitOf(note.By);

        if (!note.By.IsEmpty() && note.By != note.Who && (note.OfPerson || byPerson))
        {
            g_deeds.push_front({ note.ByName, note.WhoName, note.By, note.Who, note.Value });
            if (g_deeds.size() > 40)
                g_deeds.pop_back();
        }

        if (note.OfPerson)
            return OnPersonDied(note.Who);

        // A shared victory is worth a word.
        if (killerRecruit || byPerson)
            for (Recruit& recruit : g_recruits)
                if ((&recruit == killerRecruit || recruit.Person == note.By) && recruit.Bot != note.Who &&
                    !recruit.KillLineAt && roll_chance_i(60))
                    recruit.KillLineAt = Now() + 4000;

        size_t who = 0;
        if (Scene* scene = SceneOf(note.Who, who))
            return OnCastDied(*scene, who, byPerson || killerRecruit);

        if (Recruit* recruit = RecruitOf(note.Who))
        {
            Player* friendly = Find(recruit->Person);
            RecruitSays(*recruit, friendly, Tales::PickLine(recruit->What, Moment::Fallen));
            if (friendly)
            {
                Bond& bond = BondOf(friendly, recruit->Bot);
                ++bond.Helped;
                bond.Outcome = Last::Helped;
                bond.At = GameTime::GetGameTime();
                SaveBond(bond, recruit->Testing);
            }
            for (Errand& errand : g_errands)
                if (errand.Asker == note.Who)
                {
                    errand.AskerDead = true;
                }
            PveManager::StopHireling(recruit->Bot);
            DropCast(recruit->Bot);
            ForgetRecruit(note.Who);
            return;
        }

        if (!byPerson || !On())
            return;

        // An ordinary bot, met on the road. Some have a word left, and some
        // have friends.
        PersonState& state = g_people[note.By.GetRawValue()];
        uint32 const now = Now();
        if (!s_cfg.Off.count(Tale::LastWords) && now >= state.LastWordsAt && !SeenLately(person, Tale::LastWords) &&
            roll_chance_i(int32(s_cfg.LastWordsChance)))
            if (Player* bot = Find(note.Who))
                if (Moment const asks = urand(0, 3) ? Moment::A : urand(0, 1) ? Moment::B : Moment::C;
                    char const* line = Tales::PickLine(Tale::LastWords, asks))
                {
                    // "Would you stay a minute"; "is it getting dark".
                    if (asks != Moment::A)
                        LayOut(bot, note.WhoName, person, Tale::LastWords, asks == Moment::B ? Body::Want::Company : Body::Want::Fire,
                            asks == Moment::B ? Moment::Letter : Moment::D, false);
                    state.LastWordsAt = now + 6 * MINUTE * IN_MILLISECONDS;
                    MarkSeen(person, Tale::LastWords);
                    Speak(bot, person, Parts(Fill(line, person, note.Who, note.WhoName, "", "")).front(), false, false);
                }
        if (state.DebtFor.empty() && !s_cfg.Off.count(Tale::BloodDebt) && roll_chance_i(int32(s_cfg.BloodDebtChance)))
        {
            state.DebtFor = note.WhoName;
            state.DebtDue = now + urand(3, 10) * MINUTE * IN_MILLISECONDS;
        }
    }

    // --- being answered ------------------------------------------------------

    enum class Answer : uint8 { None, Yes, No, Mock, Threat };

    Answer AnswerOf(uint32 textEmote)
    {
        switch (textEmote)
        {
            case TEXT_EMOTE_NOD:
            case TEXT_EMOTE_AGREE:
            case TEXT_EMOTE_BOW:
            case TEXT_EMOTE_SALUTE:
            case TEXT_EMOTE_THANK:
            case TEXT_EMOTE_HUG:
            case TEXT_EMOTE_COMFORT:
            case TEXT_EMOTE_KNEEL:
            case TEXT_EMOTE_CHEER:
            case TEXT_EMOTE_PAT:
            case TEXT_EMOTE_PITY:
            case TEXT_EMOTE_SOOTHE:
            case TEXT_EMOTE_MOURN:
            case TEXT_EMOTE_PRAY:
            case TEXT_EMOTE_CRY:
            case TEXT_EMOTE_HELLO:
            case TEXT_EMOTE_BECKON:
            case TEXT_EMOTE_FOLLOW:
                return Answer::Yes;
            case TEXT_EMOTE_NO:
            case TEXT_EMOTE_WAVE:
            case TEXT_EMOTE_BYE:
            case TEXT_EMOTE_SHOO:
                return Answer::No;
            case TEXT_EMOTE_LAUGH:
            case TEXT_EMOTE_RUDE:
            case TEXT_EMOTE_SPIT:
            case TEXT_EMOTE_INSULT:
            case TEXT_EMOTE_MOCK:
            case TEXT_EMOTE_TAUNT:
            case TEXT_EMOTE_SLAP:
                return Answer::Mock;
            case TEXT_EMOTE_THREATEN:
            case TEXT_EMOTE_CHALLENGE:
            case TEXT_EMOTE_CHARGE:
            case TEXT_EMOTE_GROWL:
                return Answer::Threat;
            default:
                return Answer::None;
        }
    }

    Answer AnswerOf(std::string const& said)
    {
        std::istringstream words(said);
        for (std::string word; words >> word; )
        {
            word.erase(std::remove_if(word.begin(), word.end(), [](unsigned char ch) { return !std::isalpha(ch); }), word.end());
            std::transform(word.begin(), word.end(), word.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
            for (char const* yes : { "yes", "yeah", "yep", "aye", "sure", "ok", "okay", "deal", "mercy", "live", "agreed" })
                if (word == yes)
                    return Answer::Yes;
            for (char const* no : { "no", "nope", "nah", "never" })
                if (word == no)
                    return Answer::No;
            if (word == "lol" || word == "haha")
                return Answer::Mock;
        }
        return Answer::None;
    }

    bool ZoneAnswer(Player* person, ObjectGuid target, Answer answer, uint32 textEmote);      // custom_tales_zones.inl

    void OnAnswer(Player* person, ObjectGuid target, Answer answer, uint32 textEmote, std::string const& said, bool loud = false)
    {
        if (ZoneAnswer(person, target, answer, textEmote))
            return;

        // What is done to somebody's animal is done to them.
        bool atPet = false;
        if (target.IsPet())
            if (Pet* pet = ObjectAccessor::GetPet(*person, target))
            {
                atPet = true;
                target = pet->GetOwnerGUID();
            }

        // Whoever they spoke to; failing that, whoever is playing to them now.
        size_t who = 0;
        Scene* scene = target.IsEmpty() ? nullptr : SceneOf(target, who);
        if (!scene)
        {
            if (Recruit* recruit = target.IsEmpty() ? nullptr : RecruitOf(target); recruit && recruit->Person == person->GetGUID())
            {
                Recruit const gone = *recruit;
                if (answer == Answer::Threat)
                {
                    ForgetRecruit(target);
                    Recruit copy = gone;
                    if (Scene* fight = PartWays(copy, person))
                    {
                        Bond& bond = BondOf(person, copy.Bot);
                        bond.Hate += 5;
                        StartFight(*fight, person, 0, Moment::Turned, 0);
                    }
                }
                else if (textEmote == TEXT_EMOTE_BYE || textEmote == TEXT_EMOTE_WAVE || textEmote == TEXT_EMOTE_SHOO)
                {
                    ForgetRecruit(target);
                    Recruit copy = gone;
                    if (Scene* farewell = PartWays(copy, person))
                        SayAndGo(*farewell, 0, Moment::Farewell);
                }
                return;
            }
            if (!target.IsEmpty())
                return;
            for (Scene& candidate : g_scenes)
                if (candidate.Person == person->GetGUID() && candidate.Now > Phase::Approach && candidate.Now < Phase::Leave)
                {
                    scene = &candidate;
                    who = Voice(candidate);
                }
            if (!scene)
                return;
        }

        Player* bot = BotOf(*scene, who);
        // A rescue is set further off than the rest, and shouted across.
        float const earshot = IsRescue(scene->What) ? 80.0f : 45.0f;
        if (!bot || scene->Now == Phase::Done || bot->GetMap() != person->GetMap() || bot->GetDistance(person) > earshot)
            return;

        if (IsAdventure(scene->What))
        {
            int8 const meant = answer == Answer::Yes ? 1 : answer == Answer::Threat ? 2 : answer == Answer::None ? 0 : -1;
            StoryAnswered(*scene, person, who, !target.IsEmpty(), meant, textEmote, said);
            return;
        }
        if (TrySecret(*scene, person, textEmote, said, loud, atPet))
            return;
        if (IsPicture(scene->What) && PictureAnswered(*scene, person, who, answer == Answer::Threat, textEmote, said))
            return;
        if (scene->What == Tale::Wagon && WagonAnswered(*scene, person, answer == Answer::Threat, answer == Answer::No, textEmote, said))
            return;

        // Looking at the one who hides, but it is the others who asked.
        if (scene->What == Tale::Marked && answer != Answer::Threat)
            for (Scene& asking : g_scenes)
                if (asking.What == Tale::Hunters && asking.Now == Phase::Ask && asking.Rival == bot->GetGUID())
                {
                    scene = &asking;
                    who = Voice(asking);
                    break;
                }

        // "There he is"; "go on, then".
        if (textEmote == TEXT_EMOTE_POINT && (scene->What == Tale::Hunters || scene->What == Tale::Homeward))
            answer = Answer::Yes;
        else if (scene->What == Tale::Homeward && (textEmote == TEXT_EMOTE_GO || textEmote == TEXT_EMOTE_ENCOURAGE))
            answer = Answer::Yes;
        else if (scene->What == Tale::Homeward && !said.empty())
            if (std::vector<std::string> const words = Words(said); std::find(words.begin(), words.end(), "go") != words.end())
                answer = Answer::Yes;

        // The mimic gives back whatever it is given.
        if (scene->What == Tale::Mimic && scene->Now != Phase::Fight && scene->Now != Phase::Kneel && bot->IsAlive())
        {
            if (!said.empty())
                Speak(bot, person, said, false, false);
            else if (EmotesTextEntry const* entry = sEmotesTextStore.LookupEntry(textEmote))
                bot->HandleEmoteCommand(Emote(entry->EmoteID));
        }

        if (answer == Answer::None)
            return;
        // Only the one it is about has a say: a bystander's nod must not spend
        // somebody else's gold. Picking a fight is anybody's business.
        // The egg is anybody's.
        bool const anybodys = scene->What == Tale::Egg && (textEmote == TEXT_EMOTE_NOD || textEmote == TEXT_EMOTE_AGREE);
        if (answer != Answer::Threat && person->GetGUID() != scene->Person && !anybodys)
        {
            // Once, so that nobody is left nodding at a wall.
            Player* asked = PersonOf(*scene);
            if (scene->Now == Phase::Ask && !target.IsEmpty() && !scene->ToldOff && asked && bot->IsAlive())
                if (char const* line = Tales::PickLine(scene->What, Moment::NotYou))
                {
                    scene->ToldOff = true;
                    Speak(bot, person, Fill(line, asked, bot->GetGUID(), bot->GetName(), scene->Other, ""), false, false);
                }
            return;
        }

        switch (scene->Now)
        {
            case Phase::Kneel:
                if (answer != Answer::Threat)
                    Spare(*scene, answer == Answer::Mock);
                return;
            case Phase::Ask:
            {
                if (answer == Answer::Threat && !IsRescue(scene->What))
                    return StartFight(*scene, person, 0, Moment::Attack, who);
                Step const step = answer == Answer::Yes ? scene->OnYes : scene->OnNo;
                scene->Answerer = person->GetGUID();
                ClearBeats(*scene);
                scene->OnYes = scene->OnNo = scene->OnQuiet = nullptr;
                if (step)
                    step(*scene);
                return;
            }
            case Phase::Play:
                // It has given up asking, and would still be glad of a yes.
                if (scene->What == Tale::Egg && answer == Answer::Yes && scene->OnYes)
                {
                    Step const step = scene->OnYes;
                    scene->Answerer = person->GetGUID();
                    ClearBeats(*scene);
                    scene->OnYes = nullptr;
                    step(*scene);
                    return;
                }
                // Picking a fight is consent to one, War Mode or not.
                if (answer == Answer::Threat)
                {
                    if (IsRescue(scene->What) && !scene->Flag)
                        return Rescue(*scene, person);
                    if (scene->What <= Tale::Friend || scene->What == Tale::BloodDebt || scene->What == Tale::Grave ||
                        scene->What == Tale::Rival || scene->What == Tale::Hunters || IsErrand(scene->What) || IsOdd(scene->What))
                        return StartFight(*scene, person, 0, Moment::Attack, Voice(*scene));
                }
                return;
            case Phase::Spar:
                if (answer == Answer::Threat && IsRescue(scene->What))
                    return Rescue(*scene, person);
                return;
            default:
                return;
        }
    }

    bool Mentions(std::string const& said, std::initializer_list<char const*> wanted)
    {
        std::istringstream words(said);
        for (std::string word; words >> word; )
        {
            word.erase(std::remove_if(word.begin(), word.end(), [](unsigned char ch) { return !std::isalpha(ch); }), word.end());
            std::transform(word.begin(), word.end(), word.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
            for (char const* one : wanted)
                if (word == one)
                    return true;
        }
        return false;
    }

    // What a person says out loud does whatever the gesture would.
    void OnSpeech(Player* person, std::string const& said, bool loud)
    {
        if (Mentions(said, { "goodbye", "bye", "farewell" }))
            for (Recruit const& recruit : g_recruits)
                if (recruit.Person == person->GetGUID())
                {
                    ObjectGuid const bot = recruit.Bot;
                    return OnAnswer(person, bot, Answer::None, TEXT_EMOTE_BYE, "");
                }

        Answer answer = AnswerOf(said);
        // "Or say you object, and see where it gets you."
        if (Mentions(said, { "object", "stop", "release", "unhand", "enough" }))
            for (Scene const& scene : g_scenes)
                if (scene.Person == person->GetGUID() && IsRescue(scene.What) &&
                    (scene.Now == Phase::Play || scene.Now == Phase::Spar) && !scene.Flag)
                    answer = Answer::Threat;
        OnAnswer(person, ObjectGuid::Empty, answer, 0, said, loud);
    }

    void ReadNotes()
    {
        std::vector<Note> notes;
        {
            std::lock_guard<std::mutex> guard(g_notesLock);
            notes.swap(g_notes);
        }

        for (Note const& note : notes)
        {
            size_t who = 0;
            switch (note.Kind)
            {
                case NoteKind::Hit:
                    if (Player* person = Find(note.By))
                        OnHit(note.Who, person);
                    break;
                case NoteKind::Beaten:
                    if (Scene* scene = SceneOf(note.Who, who); scene && IsAdventure(scene->What))
                        StoryBeaten(*scene, who);
                    else if (scene)
                    {
                        if (scene->Now == Phase::Spar && (scene->What == Tale::Duel || scene->What == Tale::Verdict))
                            DuelDecided(*scene, who);
                        else if (scene->Now == Phase::Spar && who == 0)
                            Doom(*scene);
                        else if (scene->Now == Phase::Spar)
                        {
                            Say(*scene, who, Moment::Slain);
                            Lose(*scene, who);
                            if (!Standing(*scene, 1))
                                WalkOff(*scene);
                            else
                                for (size_t i = 1; i < scene->Cast.size(); ++i)
                                    if (scene->Cast[i].Here())
                                        SetAgainst(*scene, 0, i);
                        }
                        else if (scene->Now == Phase::Fight && IsRescue(scene->What) && scene->Flag)
                        {
                            if (who == 0)
                            {
                                // Out of it, but alive: the person has the rest.
                                HoldHere(*scene, 0, true, ObjectGuid::Empty);
                                scene->Cast[0].Fights = false;
                                for (size_t i = 1; i < scene->Cast.size(); ++i)
                                    PairStance::Clear(scene->Cast[0].Guid, scene->Cast[i].Guid);
                                Pose(*scene, 0, UNIT_STAND_STATE_KNEEL);
                                if (Player* person = PersonOf(*scene))
                                    for (size_t i = 1; i < scene->Cast.size(); ++i)
                                        if (scene->Cast[i].Here())
                                            Engage(*scene, i, person);
                            }
                            else
                            {
                                Lose(*scene, who);
                                if (!Standing(*scene, 1))
                                    RescueWon(*scene);
                            }
                        }
                    }
                    break;
                case NoteKind::Yielded:
                    if (Scene* scene = SceneOf(note.Who, who); scene && IsAdventure(scene->What))
                        StoryYielded(*scene, who);
                    else if (scene && scene->Now == Phase::Fight)
                        if (!FleshWound(*scene, who))
                            KneelDown(*scene, who, PersonOf(*scene));
                    break;
                case NoteKind::Healed:
                    if (Scene* scene = SceneOf(note.Who, who); scene && scene->What == Tale::Traveller && scene->Now == Phase::Ask)
                        if (Player* person = Find(note.By))
                        {
                            // It is whoever stopped to help that it remembers.
                            scene->Person = person->GetGUID();
                            scene->PersonName = person->GetName();
                            OnAnswer(person, note.Who, Answer::Yes, 0, "");
                        }
                    break;
                case NoteKind::Death:
                    OnDeath(note);
                    break;
                case NoteKind::Emote:
                    if (Player* person = Find(note.Who))
                        OnAnswer(person, note.By, AnswerOf(note.Value), note.Value, "");
                    break;
                case NoteKind::Speech:
                    if (Player* person = Find(note.Who))
                        OnSpeech(person, note.Text, note.Loud);
                    break;
                case NoteKind::Click:
                    if (Player* person = Find(note.Who))
                        for (Scene& scene : g_scenes)
                            if (Adventure const* a = IsAdventure(scene.What) && scene.Now != Phase::Done ? StoryOf(scene) : nullptr; a && IsCompany(*a, note.Who))
                                StoryClicked(scene, person, note.Value, note.By);
                    break;
                case NoteKind::Fire:
                    OnFire(note.Who, note.MapId, note.X, note.Y, note.Z);
                    break;
            }
        }
    }

    // ---------------------------------------------------------------- walking together

    void TickRecruits()
    {
        uint32 const now = Now();
        // By guid: a parting takes its entry out of the list.
        std::vector<ObjectGuid> bots;
        for (Recruit const& recruit : g_recruits)
            bots.push_back(recruit.Bot);

        for (ObjectGuid const guid : bots)
        {
            Recruit* const recruit = RecruitOf(guid);
            if (!recruit)
                continue;
            Player* person = Find(recruit->Person);
            Player* bot = Find(guid);
            bool const travelling = ObjectAccessor::FindConnectedPlayer(guid) && ObjectAccessor::FindConnectedPlayer(recruit->Person);

            // Called out to a match: it waits for them. A copy of it has gone in.
            if (Challenge::IsIn(ObjectAccessor::FindConnectedPlayer(recruit->Person)))
                recruit->AwayUntil = now + 90 * IN_MILLISECONDS;
            if (now < recruit->AwayUntil && travelling && (!person || !InOpenWorld(person)))
            {
                recruit->Until = std::max(recruit->Until, now + 2 * MINUTE * IN_MILLISECONDS);
                recruit->FarSince = 0;
                continue;
            }

            // Somewhere it cannot follow, or gone.
            if (!travelling || (person && !InOpenWorld(person)) || (bot && bot->InBattleground()) || !On() || !s_cfg.Recruits)
            {
                Recruit copy = *recruit;
                ForgetRecruit(guid);
                PartWays(copy, nullptr);
                continue;
            }
            if (!person || !bot || !bot->IsAlive())
                continue;

            // Put out of the party is told to go; and it goes, whatever it had in mind.
            if (Hirelings::IsPutOutByEmployer(guid))
            {
                Recruit copy = *recruit;
                ForgetRecruit(guid);
                if (Scene* scene = PartWays(copy, person))
                    SayAndGo(*scene, 0, Moment::Farewell);
                continue;
            }
            Hirelings::KeepInParty(bot, person);

            bool const fighting = person->IsInCombat() || bot->IsInCombat();

            // Left behind: it catches up, from behind them.
            if (bot->GetMapId() == person->GetMapId() && bot->GetDistance(person) < 100.0f)
                recruit->FarSince = 0;
            else if (!recruit->FarSince)
                recruit->FarSince = now;
            else if (now - recruit->FarSince > 10 * IN_MILLISECONDS && now >= recruit->NextLanding && !bot->IsInCombat())
            {
                recruit->NextLanding = now + 5 * IN_MILLISECONDS;
                if (!person->IsInFlight() && PveManager::BringHireling(bot, person))
                    recruit->FarSince = 0;
                else if (now - recruit->FarSince > 5 * MINUTE * IN_MILLISECONDS)
                {
                    Recruit copy = *recruit;
                    ForgetRecruit(guid);
                    PartWays(copy, nullptr);
                    continue;
                }
            }

            bool const beside = !fighting && bot->GetMapId() == person->GetMapId() && bot->GetDistance(person) < 25.0f;

            // It was always going to end like this.
            if (recruit->BetrayAt && now >= recruit->BetrayAt && beside && person->IsAlive() && !person->IsMounted())
            {
                bool const war = MayAttack(person, bot);
                if (!war || person->HealthBelowPct(80) || now - recruit->BetrayAt > 4 * MINUTE * IN_MILLISECONDS || now >= recruit->Until)
                {
                    Recruit copy = *recruit;
                    ForgetRecruit(guid);
                    if (Scene* scene = PartWays(copy, person))
                    {
                        if (!war)
                        {
                            Say(*scene, 0, copy.What == Tale::Friend ? Moment::A : Moment::Farewell);
                            After(*scene, 300, [](Scene& s) { WalkOff(s); });
                            continue;
                        }
                        HoldHere(*scene, 0, false, person->GetGUID());
                        Say(*scene, 0, Moment::Betray);
                        After(*scene, 300, [](Scene& s)
                        {
                            if (Player* foe = PersonOf(s); foe && foe->IsAlive())
                                StartFight(s, foe, 0, Moment::Max, 0);
                            else
                                WalkOff(s);
                        });
                    }
                    continue;
                }
            }

            if (now >= recruit->Until && beside)
            {
                Recruit copy = *recruit;
                ForgetRecruit(guid);
                if (Scene* scene = PartWays(copy, person))
                    SayAndGo(*scene, 0, Moment::Farewell);
                continue;
            }

            if (beside && !recruit->NextLine.empty())
            {
                std::string const line = std::move(recruit->NextLine);
                recruit->NextLine.clear();
                RecruitSays(*recruit, person, line.c_str());
                recruit->KillLineAt = 0;
            }
            else if (recruit->KillLineAt && now >= recruit->KillLineAt && beside)
            {
                recruit->KillLineAt = 0;
                RecruitSays(*recruit, person, Tales::PickLine(recruit->What, Moment::KillShared));
            }
            else if (beside && now >= recruit->NextTalk)
            {
                recruit->NextTalk = now + urand(150, 270) * IN_MILLISECONDS;
                RecruitSays(*recruit, person, Tales::PickLine(recruit->What, Moment::Road));
            }
        }
    }

    void TickLingering()
    {
        uint32 const now = Now();
        for (size_t i = 0; i < g_lingering.size(); )
        {
            Lingering& linger = g_lingering[i];
            Player* bot = Find(linger.Bot);
            bool const busy = bot && linger.Fighting && bot->IsInCombat() && bot->IsAlive() &&
                now < linger.Until + 5 * MINUTE * IN_MILLISECONDS;
            if (bot && bot->IsAlive() && (now < linger.Until || busy))
            {
                ++i;
                continue;
            }
            for (uint64 raw : linger.People)
                PairStance::Clear(linger.Bot, ObjectGuid(raw));
            if (bot)
                BarracksHardcore::SetDeathChestSuppressed(bot, false);
            DropCast(linger.Bot);
            g_lingering[i] = g_lingering.back();
            g_lingering.pop_back();
        }
    }

    // ---------------------------------------------------------------- the director

    uint32 ClassesFor(Tale tale, size_t who)
    {
        auto const mask = [](std::initializer_list<uint8> classes)
        {
            uint32 bits = 0;
            for (uint8 cls : classes)
                bits |= 1u << cls;
            return bits;
        };
        switch (tale)
        {
            case Tale::Preacher:    return mask({ CLASS_PRIEST, CLASS_PALADIN });
            case Tale::Cultist:     return mask({ CLASS_WARLOCK, CLASS_PRIEST, CLASS_MAGE, CLASS_SHAMAN });
            case Tale::Seer:        return mask({ CLASS_PRIEST, CLASS_SHAMAN, CLASS_DRUID, CLASS_MAGE });
            case Tale::Whisperer:   return mask({ CLASS_ROGUE, CLASS_DRUID });
            case Tale::Beastmaster: return mask({ CLASS_HUNTER });
            case Tale::Berserker:   return mask({ CLASS_WARRIOR });
            case Tale::Duelist:
            case Tale::Blade:       return mask({ CLASS_WARRIOR, CLASS_PALADIN, CLASS_ROGUE });
            case Tale::Herald:      return who == 1 ? mask({ CLASS_WARRIOR, CLASS_PALADIN }) : 0;
            case Tale::Flesh:       return mask({ CLASS_WARRIOR, CLASS_PALADIN, CLASS_DEATH_KNIGHT, CLASS_ROGUE });
            case Tale::Crate:       // no pet beside somebody who is not there
            case Tale::Protector:
            case Tale::Trophy:
            case Tale::Sisters:
            case Tale::Gentleman:   return ~mask({ CLASS_DRUID, CLASS_HUNTER, CLASS_WARLOCK });
            case Tale::Wagon:       // the same for those who lie in wait
                return who >= 2 ? ~mask({ CLASS_HUNTER, CLASS_WARLOCK }) : 0;
            default:                return IsPicture(tale) ? ~mask({ CLASS_DRUID }) : 0;    // who would change out of it
        }
    }

    size_t CastSize(Tale tale, Player const* person)
    {
        switch (tale)
        {
            case Tale::Herald:
            case Tale::Twins:
            case Tale::Duel:
            case Tale::Statue:
            case Tale::Funeral:
            case Tale::Verdict:
            case Tale::Kingpin:
            case Tale::Sisters:
            case Tale::Tavern:    return 2;
            case Tale::Captive:
            case Tale::Challenge:
            case Tale::Standoff:
            case Tale::Wiseguys:
            case Tale::Agents:
            case Tale::Favour:
            case Tale::Deserter:  return 3;
            case Tale::Wagon:       // two when it is honest: Begin knows
            case Tale::Trophy:
            case Tale::LastStand: return 4;
            case Tale::Camp:      return urand(2, 3);
            case Tale::BloodDebt:
            case Tale::Hunters:   return Hirelings::SharedGroup(person) ? 3 : 2;
            default:              return 1;
        }
    }

    // evenHunting: a fight with something that lives there is no reason to stay away.
    bool IsFree(Player* bot, bool evenHunting)
    {
        if (!bot || !IsWorldBot(bot) || !bot->IsInWorld() || !bot->IsAlive() || bot->IsInFlight() ||
            (bot->IsInCombat() && (!evenHunting || bot->GetCombatManager().HasPvPCombat())) ||
            bot->InBattleground() || bot->InBattlegroundQueue() || bot->GetGroup() || bot->duel || bot->IsBeingTeleported() ||
            !InOpenWorld(bot) || bot->GetVehicle())
            return false;
        return !Tales::IsInTale(bot->GetGUID()) && !g_looks.count(bot->GetGUID().GetRawValue()) && !PveManager::IsPvpOnlyBot(bot) && !PveManager::IsSpokenFor(bot, evenHunting) &&
            !Hirelings::IsHireling(bot) && !Nemesis::IsHunting(bot->GetGUID()) && !Nemesis::IsWarchief(bot->GetGUID());
    }

    // And what it is that keeps them, for whoever reads the log.
    std::string WhatKeeps(Player* bot, Player* person)
    {
        std::string const why = Trinity::StringFormat("{}{}{}{}{}{}{}{}{}{}{}", Unwatched(bot, person) ? "" : ", somebody is looking", bot->IsAlive() ? "" : ", dead",
            bot->GetCombatManager().HasPvPCombat() ? ", fighting a person" : bot->IsInCombat() ? ", hunting" : "", bot->GetGroup() ? ", in a group" : "",
            Tales::IsInTale(bot->GetGUID()) ? ", in another" : PveManager::IsSpokenFor(bot, true) ? ", spoken for" : "",
            g_looks.count(bot->GetGUID().GetRawValue()) ? ", in costume" : "", bot->InBattleground() || bot->InBattlegroundQueue() ? ", at a battleground" : "",
            bot->IsInFlight() || bot->IsBeingTeleported() ? ", on the road" : "", InOpenWorld(bot) ? "" : ", not out in the world",
            Hirelings::IsHireling(bot) || Nemesis::IsHunting(bot->GetGUID()) || Nemesis::IsWarchief(bot->GetGUID()) ? ", at work" : "",
            bot->GetMapId() == person->GetMapId() && bot->GetExactDist2d(person) < 250.0f ? Trinity::StringFormat(", {:.0f} yards away", bot->GetExactDist2d(person)) : std::string());
        return Trinity::StringFormat("level {} to {}, {}{}", bot->GetLevel(), person->GetLevel(), IsFree(bot, true) ? "free" : "busy", why);
    }

    bool InBand(Player const* bot, Player const* person)
    {
        int32 const gap = int32(bot->GetLevel()) - int32(person->GetLevel());
        return gap >= -int32(s_cfg.LevelsBelow) && gap <= int32(s_cfg.LevelsAbove);
    }

    // Nobody in these ever starts a fight, so their level hardly matters; and
    // there are levels with three or four bots to be had.
    bool IsHarmless(Tale tale)
    {
        switch (tale)
        {
            case Tale::Camp:
            case Tale::Grave:
            case Tale::Stranger:
            case Tale::Traveller:   return true;
            case Tale::Marked:      // whose hunters may
            case Tale::Apprentice:
            case Tale::Blade:
            case Tale::Toll:
            case Tale::Kingpin:
            case Tale::Flesh:
            case Tale::Trophy:
            case Tale::Favour:
            case Tale::Wagon:
            case Tale::Challenge:   return false;
            default:                return IsOdd(tale);
        }
    }

    // Nobody is taken from under somebody else's nose.
    bool Unwatched(Player const* bot, Player const* person)
    {
        if (bot->GetMapId() == person->GetMapId() && bot->GetExactDist2d(person) < 250.0f)
            return true;
        return !PveManager::AnyPersonWithin(bot, 200.0f);
    }

    // A gathering place that is open world by its map alone, like the mall under
    // the Nexus: nobody walks up to anybody there.
    bool InQuietPlace(Player const* person)
    {
        return std::any_of(s_cfg.QuietPlaces.begin(), s_cfg.QuietPlaces.end(), [person](Config::Place const& place)
        {
            return person->GetMapId() == place.MapId && person->GetExactDist(place.X, place.Y, place.Z) <= place.Yards;
        });
    }

    bool Eligible(Player* person)
    {
        if (!person || !person->IsInWorld() || !person->IsAlive() || !IsPerson(person) || !InOpenWorld(person) ||
            person->IsInCombat() || person->IsInFlight() || person->isAFK() || person->duel || person->IsBeingTeleported() ||
            InQuietPlace(person) || Timeslip::IsIn(person->GetGUID()) || person->IsInSanctuary())
            return false;
        if (IsTestPerson(person))
            return true;
        // Paused War Mode cannot be fought at all, either way; and a tale whose
        // people cannot be touched is not one of these.
        if (person->IsMounted() || person->pvpInfo.IsInNoPvPArea || BarracksHardcore::IsWarModePaused(person) ||
            BarracksHardcore::IsInGurubashiArena(person))
            return false;
        if (Group const* group = Hirelings::SharedGroup(person); group && group->isRaidGroup())
            return false;
        return true;
    }

    // Somebody who has lost one of theirs to this person, and has the time.
    Player* BereavedBy(Player* person)
    {
        auto const known = g_bonds.find(person->GetGUID().GetCounter());
        if (known != g_bonds.end())
            for (auto const& [low, bond] : known->second)
                if (bond.Outcome == Last::Bereaved)
                    if (Player* bot = Find(ObjectGuid::Create<HighGuid::Player>(low)); bot && IsFree(bot) && InBand(bot, person) && Unwatched(bot, person))
                        return bot;
        return nullptr;
    }

    bool Begin(Player* person, Tale tale, Player* lead, bool forced, bool near)
    {
        if (tale == Tale::BloodDebt && !lead)
            lead = BereavedBy(person);
        bool const trap = tale == Tale::Wagon && WagonIsTrap();

        // Nobody sets out to offer what cannot be taken.
        if (IsForFollowing(tale) && !HasRoom(person))
            return false;

        // The rest of a story is told by whoever began it.
        uint8 story = 0;
        if (IsSerial(tale))
            if (Chapter const* chapter = ChapterOf(person, tale); chapter && chapter->Number < ChaptersOf(tale))
            {
                Player* teller = Find(ObjectGuid::Create<HighGuid::Player>(chapter->Bot));
                // Hunting is what they do all day: no reason to be a week late with it.
                if (teller && teller != person && IsFree(teller, true) && Unwatched(teller, person) &&
                    std::abs(int32(teller->GetLevel()) - int32(person->GetLevel())) <= 6 &&
                    (near || teller->GetMapId() != person->GetMapId() || teller->GetExactDist2d(person) > 130.0f))
                {
                    lead = teller;
                    story = chapter->Number;
                }
                else if (!IsGivenUp(*chapter))
                    return false;
            }

        std::vector<Player*> free;
        for (auto const& pair : ObjectAccessor::GetPlayers())
            if (Player* bot = pair.second; bot != lead && bot != person && IsFree(bot) && Unwatched(bot, person) &&
                // Nobody is seen getting into a costume.
                ((!IsPicture(tale) && tale != Tale::Wagon) || near || bot->GetMapId() != person->GetMapId() || bot->GetExactDist2d(person) > 130.0f) &&
                (InBand(bot, person) || (IsHarmless(tale) && std::abs(int32(bot->GetLevel()) - int32(person->GetLevel())) <= 6)))
                free.push_back(bot);
        Trinity::Containers::RandomShuffle(free);
        // Whoever has a part in somebody's adventure is asked last: it may go on any minute.
        std::stable_partition(free.begin(), free.end(), [](Player* bot) { return !IsPromised(bot, nullptr); });

        // Whoever is walking with them on business has their attention.
        if (!forced && IsErrand(tale))
            for (Errand const& errand : g_errands)
                if (errand.Person == person->GetGUID())
                    return false;

        size_t const size = tale == Tale::Wagon && !trap ? 2 : CastSize(tale, person);
        std::vector<Player*> cast;
        if (lead)
            cast.push_back(lead);
        while (cast.size() < size)
        {
            uint32 const classes = ClassesFor(tale, cast.size());
            bool const character = tale <= Tale::Friend && cast.empty();
            auto const itr = std::find_if(free.begin(), free.end(), [&](Player* bot)
            {
                if (classes && !(classes & (1u << bot->GetClass())))
                    return false;
                if (cast.empty() && IsForFollowing(tale) && bot->GetLevel() > person->GetLevel())
                    return false;
                if (tale == Tale::Beastmaster && !bot->GetPet())
                    return false;
                // Somebody they may have to beat, if it goes on (the thing in the trees, the Don).
                if (((tale == Tale::Trophy && cast.size() == 3) || (tale == Tale::Favour && cast.empty())) && PvpCore::IsHealerSpec(bot))
                    return false;
                // A character is that character to everybody.
                auto const persona = g_personas.find(bot->GetGUID().GetCounter());
                return !character || persona == g_personas.end() || persona->second == tale;
            });
            if (itr == free.end())
            {
                // Three will do to rob somebody.
                if (tale == Tale::Wagon && cast.size() >= 3)
                    break;
                return false;
            }
            cast.push_back(*itr);
            free.erase(itr);
        }

        Scene& scene = g_scenes.emplace_back();
        scene.Id = ++g_nextScene;
        scene.What = tale;
        scene.Person = person->GetGUID();
        scene.PersonName = person->GetName();
        scene.Testing = IsTestPerson(person);
        scene.Forced = forced;
        scene.Near = near;
        scene.Story = tale == Tale::Wagon ? uint8(urand(0, 2)) : story;
        scene.Trap = trap;
        uint32 const id = scene.Id;
        for (size_t i = 0; i < cast.size(); ++i)
        {
            Actor actor;
            actor.Guid = cast[i]->GetGUID();
            actor.Name = cast[i]->GetName();
            actor.Side = IsRescue(tale) && i ? 1 : 0;
            actor.Role = uint8(i);
            actor.Fights = !(tale == Tale::Herald && i == 0) && !(tale == Tale::Captive && i == 0) &&
                !(tale == Tale::Trophy && i == 3) && !(tale == Tale::Agents && i == 2) && !(tale == Tale::Favour && i == 0) &&
                !(tale == Tale::Wagon && !trap && i == 1);      // it is under a wagon
            scene.Cast.push_back(actor);
            EditCast(actor.Guid, [id](CastInfo& info) { info = CastInfo(); info.Scene = id; });
            PveManager::SetNoticeHeld(actor.Guid, true);
        }

        if (tale == Tale::Herald)
            scene.Other = scene.Cast[1].Name;
        else if (IsRescue(tale))
            scene.Other = scene.Cast[0].Name;
        else if (Bond const* loss = tale == Tale::BloodDebt && lead ? &BondOf(person, lead->GetGUID()) : nullptr;
            loss && loss->Outcome == Last::Bereaved)
        {
            scene.Other = loss->How;
            scene.Story = 1;
        }
        else if (tale == Tale::BloodDebt)
        {
            PersonState& state = g_people[person->GetGUID().GetRawValue()];
            scene.Other = state.DebtFor.empty() ? "Old Tam" : state.DebtFor;
            state.DebtFor.clear();
        }
        else if (tale == Tale::Grave)
        {
            static char const* const kNames[] = { "Old Tam", "Mirelle", "Sergeant Hobb", "Ansel", "Dorrin Vale", "Little Wren" };
            scene.Other = kNames[urand(0, uint32(std::size(kNames)) - 1)];
            scene.Killer = Tales::ZoneLore(person->GetZoneId()).Foe;
            scene.Killer[0] = char(std::toupper(static_cast<unsigned char>(scene.Killer[0])));
            for (Deed const& deed : g_deeds)
                if (deed.ZoneId == person->GetZoneId() && deed.VictimGuid != person->GetGUID() &&
                    deed.VictimGuid != scene.Cast[0].Guid && urand(0, 1))
                {
                    scene.Other = deed.Victim;
                    scene.Killer = deed.Killer;
                    scene.KillerGuid = deed.KillerGuid;
                    break;
                }
        }

        // Somebody they have met on the way already knows where it is.
        else if (((IsErrand(tale) || (tale == Tale::Homeward && !lead)) && !PrepareErrand(scene, person, cast[0])) ||
            (tale == Tale::Challenge && !BookPlace(scene, person)))
        {
            for (Actor& actor : scene.Cast)
                Release(scene, actor, false);
            g_scenes.pop_back();
            return false;
        }

        Enter(scene, Phase::Gather);
        PersonState& state = g_people[person->GetGUID().GetRawValue()];
        if (tale == Tale::Hunters)
            return true;        // part of another
        state.Recent.push_front(tale);
        if (state.Recent.size() > 6)
            state.Recent.pop_back();
        std::string names;
        for (Actor const& actor : scene.Cast)
            names += (names.empty() ? "" : ", ") + actor.Name;
        TC_LOG_INFO("scripts.tales", "Tale {} ({}) sets out for {}: {}.", id, Tales::KeyOf(tale), scene.PersonName, names);
        return true;
    }

    // ---- who comes looking for somebody whose War Mode is off

    enum class Menace : uint8
    {
        None = 0,
        Fight,      // one of them, spoiling for it
        Gang        // several, and it ends with all of them on one person
    };

    Menace MenaceOf(Tale tale)
    {
        switch (tale)
        {
            case Tale::Twins:
            case Tale::LastStand:
            case Tale::Captive:
            case Tale::Deserter:
            case Tale::BloodDebt:
            case Tale::Marked:      // and whoever is after it
            case Tale::Kingpin:
                return Menace::Gang;
            case Tale::Rhymer:
            case Tale::Scorekeeper:
            case Tale::Coward:
            case Tale::Herald:
            case Tale::Preacher:
            case Tale::Collector:
            case Tale::Mimic:
            case Tale::Deathless:
            case Tale::Duelist:
            case Tale::Drunk:
            case Tale::Seer:
            case Tale::Cultist:
            case Tale::Sellsword:
            case Tale::Whisperer:
            case Tale::Beastmaster:
            case Tale::Berserker:
            case Tale::Apprentice:
            case Tale::Blade:
            case Tale::Toll:
            case Tale::Flesh:
            case Tale::Trophy:
                return Menace::Fight;
            default:
                return Menace::None;
        }
    }

    // What may come this time. Rolled once each time a tale is due, rather than
    // weighed against the others: those with nothing but fights left unseen
    // would otherwise be sent one every time.
    struct Mood
    {
        bool Fights = true;
        bool Gangs = true;

        bool Allows(Tale tale) const
        {
            switch (MenaceOf(tale))
            {
                case Menace::Fight: return Fights;
                case Menace::Gang:  return Gangs;
                default:            return true;
            }
        }
    };

    Mood MoodFor(bool warMode)
    {
        Mood mood;
        if (!warMode)
        {
            mood.Fights = roll_chance_i(int32(s_cfg.PeacefulFights));
            mood.Gangs = roll_chance_i(int32(s_cfg.PeacefulGangs));
        }
        return mood;
    }

    // Somebody they have met before, who is free tonight.
    bool BringBack(Player* person, Mood const& mood)
    {
        auto const known = g_bonds.find(person->GetGUID().GetCounter());
        if (known == g_bonds.end())
            return false;

        std::vector<std::pair<Player*, Tale>> free;
        for (auto const& [low, bond] : known->second)
        {
            if (!bond.Met || GameTime::GetGameTime() - bond.At < 20 * MINUTE)
                continue;
            // They have said what there was to say; not every day, then.
            if (bond.Outcome == Last::Found && GameTime::GetGameTime() - bond.At < 12 * HOUR)
                continue;
            Tale tale = bond.Persona;
            // Not a character of its own, but somebody who owes them.
            if (tale == Tale::Any && (bond.Outcome == Last::Helped || bond.Outcome == Last::Spared))
                tale = Tale::DebtRepaid;
            else if (bond.Outcome == Last::Bereaved)
                tale = Tale::BloodDebt;
            else if (tale != Tale::Any && bond.Outcome == Last::Spared && !urand(0, 4))
                tale = Tale::DebtRepaid;
            if (tale == Tale::Any || s_cfg.Off.count(tale) || SeenLately(person, tale) || !mood.Allows(tale))
                continue;
            Player* bot = Find(ObjectGuid::Create<HighGuid::Player>(low));
            if (IsForFollowing(tale) && !MayFollow(bot, person))
                continue;
            if (bot && IsFree(bot) && InBand(bot, person) && Unwatched(bot, person))
                free.emplace_back(bot, tale);
        }
        if (free.empty())
            return false;
        auto const& [bot, tale] = free[urand(0, uint32(free.size()) - 1)];
        return Begin(person, tale, bot, false, false);
    }

    uint32 Weight(Tale tale, Player* person, PersonState const& state)
    {
        if (s_cfg.Off.count(tale) || tale == Tale::LastWords || tale == Tale::DebtRepaid || tale == Tale::Tavern ||
            tale == Tale::Rival || tale == Tale::Hunters || IsAdventure(tale))
            return 0;       // off; not staged; or it comes about some other way
        if (SeenLately(person, tale))
            return 0;
        if (std::find(state.Recent.begin(), state.Recent.end(), tale) != state.Recent.end())
            return 0;
        if (tale == Tale::BloodDebt)
            return !state.DebtFor.empty() && Now() >= state.DebtDue ? 600 : 0;
        // Which only a recruit can come of.
        if (tale == Tale::Friend || tale == Tale::Sellsword)
            return HasRoom(person) ? 70 : 0;
        if (IsErrand(tale))
            return HasRoom(person) ? 160 : 0;
        // Nobody is called away from an errand, whose twenty minutes run on.
        if (tale == Tale::Challenge && (person->GetLevel() < 10 || Tournament::IsTournamentCharacter(person) ||
            playerbot::ResourceGovernor::GetPressureLevel() == playerbot::ResourcePressureLevel::Hard ||
            std::any_of(g_errands.begin(), g_errands.end(), [person](Errand const& errand) { return errand.Person == person->GetGUID(); })))
            return 0;
        if (Chapter const* chapter = IsSerial(tale) ? ChapterOf(person, tale) : nullptr)
        {
            if (chapter->Number >= ChaptersOf(tale))
                return GameTime::GetGameTime() - chapter->At > 30 * DAY ? 60 : 0;       // told to the end
            // Whoever it is may have something on, or be past all sense of their level.
            Player* teller = Find(ObjectGuid::Create<HighGuid::Player>(chapter->Bot));
            return IsGivenUp(*chapter) ? 60 : teller && IsFree(teller, true) ? 200 : 0;
        }
        switch (tale)
        {
            case Tale::Rhymer:      return 130;
            case Tale::Camp:
            case Tale::Grave:
            case Tale::Stranger:
            case Tale::Traveller:   return 60;
            default:                return 100;
        }
    }

    // What comes next. Any when nothing is left to come: `spared` then says that
    // there was something, and it was trouble they are not to have this time.
    Tale Choose(Player* person, PersonState const& state, Mood const& mood, bool& spared)
    {
        std::array<uint32, size_t(Tale::Max)> weights{};
        uint32 total = 0;
        bool withheld = false;
        for (uint8 i = 1; i < uint8(Tale::Max); ++i)
        {
            uint32 const weight = Weight(Tale(i), person, state);
            if (mood.Allows(Tale(i)))
                total += weights[i] = weight;
            else
                withheld |= weight != 0;
        }

        spared = !total && withheld;
        if (!total)
            return Tale::Any;

        uint32 pick = urand(1, total);
        for (uint8 i = 1; i < uint8(Tale::Max); ++i)
        {
            if (pick <= weights[i])
                return Tale(i);
            pick -= weights[i];
        }
        return Tale::Any;
    }

    void TickErrands()
    {
        uint32 const now = Now();
        for (Errand& errand : g_errands)
        {
            Player* person = Find(errand.Person);
            if (errand.Over || !person || !On())
            {
                errand.Over = true;
                continue;
            }
            Recruit* recruit = RecruitOf(errand.Asker);
            Player* asker = recruit ? Find(errand.Asker) : nullptr;
            bool const beside = asker && asker->IsAlive() && asker->GetMapId() == person->GetMapId() && asker->GetDistance(person) < 40.0f;
            bool const calm = !person->IsInCombat() && person->IsAlive() && (!asker || !asker->IsInCombat());

            if (errand.WonAt)
            {
                if (errand.AskerDead)
                {
                    Post(errand.What, Moment::Letter, person, errand.Asker, errand.AskerName, errand.Testing, PurseFor(person), errand.Other, true);
                    errand.Over = true;
                }
                else if (!recruit)
                    errand.Over = true;
                else if (beside && calm)
                    Reward(errand, person);
                else
                    // It does not leave before it has paid.
                    recruit->Until = std::max(recruit->Until, now + MINUTE * IN_MILLISECONDS);
                continue;
            }
            size_t who = 0;
            if (!recruit && !errand.AskerDead)
            {
                // Sent away; or they are at each other's throats, and that is not over.
                errand.Over = !SceneOf(errand.Asker, who);
                continue;
            }
            if (now >= errand.Until)
            {
                errand.Over = true;
                continue;
            }

            Scene* rival = SceneOf(errand.Rival, who);
            if (!rival)
            {
                // Gone, and nobody can say where.
                if (recruit)
                    recruit->Until = now;
                errand.Over = true;
                continue;
            }
            if (rival->Flag && rival->Beats.empty() && rival->Now == Phase::Play && !errand.Warned && beside)
            {
                errand.Warned = true;
                RecruitSays(*recruit, person, Tales::PickLine(errand.What, Moment::G));
            }

            if (recruit && beside && calm && now >= errand.NextHint)
            {
                errand.NextHint = now + 150 * IN_MILLISECONDS;
                if (person->GetMapId() == errand.Goal.GetMapId() && person->GetExactDist2d(errand.Goal) > 60.0f)
                    RecruitSays(*recruit, person, Placed(Tales::PickLine(errand.What, Moment::F), person, errand.Goal).c_str());
            }
        }

        for (Errand& errand : g_errands)
        {
            size_t who = 0;
            if (Scene* rival = errand.Over && !errand.Rival.IsEmpty() ? SceneOf(errand.Rival, who) : nullptr; rival && rival->Quarry)
            {
                rival->Quarry = false;
                if (rival->Now == Phase::Play)
                    End(*rival, true, "nobody came for it");
            }
        }
        g_errands.remove_if([](Errand const& errand) { return errand.Over; });
        TickLodgers();
    }

    // Somebody they told to go home, or not to, is sitting across from the door.
    void TickSitters()
    {
        for (Sitter& sitter : g_sitters)
        {
            Player* person = Find(sitter.Person);
            if (Now() >= sitter.Until || !On())
                sitter.Until = 0;
            if (!sitter.Until || !person || person->GetMapId() != sitter.Goal.GetMapId() || person->GetExactDist2d(sitter.Goal) > 80.0f ||
                !person->IsAlive() || person->IsInCombat() || person->IsMounted() || person->IsInFlight() || !InOpenWorld(person) ||
                !person->IsOutdoors())
                continue;
            bool busy = false;
            for (Scene const& scene : g_scenes)
                busy |= scene.Person == sitter.Person && scene.Now != Phase::Done;
            Player* bot = Find(sitter.Bot);
            if (busy || !IsFree(bot) || !Begin(person, Tale::Homeward, bot, true, false))
                continue;
            Scene& scene = g_scenes.back();
            scene.Flag = true;
            scene.Story = sitter.Story;
            scene.Other = sitter.Town;
            scene.Goal = sitter.Goal;
            sitter.Until = 0;
        }
        g_sitters.remove_if([](Sitter const& sitter) { return !sitter.Until; });
    }

#include "custom_tales_asides.inl"

    void Direct()
    {
        uint32 const now = Now();
        uint32 running = 0;
        for (Scene const& scene : g_scenes)
            running += scene.Now != Phase::Done ? 1 : 0;

        for (auto const& pair : ObjectAccessor::GetPlayers())
        {
            Player* person = pair.second;
            if (!person || !IsPerson(person) || IsTestPerson(person))
                continue;

            PersonState& state = g_people[person->GetGUID().GetRawValue()];
            if (!state.NextAt)
            {
                state.NextAt = now + s_cfg.FirstMinutes * MINUTE * IN_MILLISECONDS + urand(0, 90) * IN_MILLISECONDS;
                continue;
            }
            if (now < state.NextAt || running >= s_cfg.MaxAtOnce || !Eligible(person))
                continue;
            // One thing at a time, for them and for anybody beside them.
            bool crowded = false;
            for (Scene const& scene : g_scenes)
                if (scene.Now != Phase::Done)
                    if (Player* other = PersonOf(scene))
                        crowded |= other == person || (other->GetMapId() == person->GetMapId() && other->GetDistance(person) < 200.0f);
            if (crowded)
            {
                state.NextAt = now + 60 * IN_MILLISECONDS;
                continue;
            }

            state.NextAt = now + urand(s_cfg.MinMinutes, s_cfg.MaxMinutes) * MINUTE * IN_MILLISECONDS;
            bool begun = false;
            bool spared = false;    // there was only trouble to be had, and not this time
            if (person->HasRestFlag(REST_FLAG_IN_TAVERN))
                begun = !s_cfg.Off.count(Tale::Tavern) && !person->isMoving() && !Gossip::IsTalkingTo(person) && !SeenLately(person, Tale::Tavern) && Begin(person, Tale::Tavern, nullptr, false, false);
            else if (!person->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_RESTING))
            {
                Mood const mood = MoodFor(BarracksHardcore::IsWarModeOptedIn(person));
                begun = roll_chance_i(int32(s_cfg.RivalChance)) && BringBack(person, mood);
                for (uint32 tries = 0; !begun && tries < 4; ++tries)
                {
                    Tale const tale = Choose(person, state, mood, spared);
                    if (tale == Tale::Any)
                        break;
                    begun = Begin(person, tale, nullptr, false, false);
                }
            }
            if (begun)
                ++running;
            else if (!spared)
                state.NextAt = now + 2 * MINUTE * IN_MILLISECONDS;
        }
    }

    void EndEverything(char const* why)
    {
        for (Scene& scene : g_scenes)
            End(scene, false, why);
        g_scenes.clear();
        for (Sketch& s : g_sketches)
            Finish(s, why);
        g_sketches.clear();
        while (!g_recruits.empty())
        {
            Recruit copy = g_recruits.front();
            g_recruits.pop_front();
            PartWays(copy, nullptr);
        }
        for (Lingering& linger : g_lingering)
            linger.Until = 0, linger.Fighting = false;
        TickLingering();
        g_sitters.clear();
        g_adventures.remove_if([](Adventure const& a) { return a.Testing; });
    }

    // ---------------------------------------------------------------- the blow, on a map thread

    // What a hit does to somebody with a part to play.
    void OnBlow(Unit* attacker, Unit* victim, uint32& damage)
    {
        if (!g_anyCast.load(std::memory_order_relaxed) || !damage || !attacker || !victim)
            return;
        Player* struck = victim->ToPlayer();
        Player* striker = attacker->GetCharmerOrOwnerPlayerOrPlayerItself();
        if (!struck || struck == striker)
            return;

        if (striker && !IsPerson(striker) && IsPerson(struck))
        {
            std::shared_lock<std::shared_mutex> guard(g_castLock);
            if (auto const itr = g_cast.find(striker->GetGUID().GetRawValue()); itr != g_cast.end() && itr->second.Strength < 100)
                damage = std::max<uint32>(1, CalculatePct(damage, itr->second.Strength));
        }

        if (g_testStrong.load(std::memory_order_relaxed) && IsTestPerson(struck))
        {
            damage /= 10;
            return;
        }

        uint64 const raw = struck->GetGUID().GetRawValue();
        if (!striker)
        {
            // A wolf does not get to end a story: it can hurt the cast, no more.
            std::shared_lock<std::shared_mutex> guard(g_castLock);
            auto const itr = g_cast.find(raw);
            if (itr == g_cast.end() || !itr->second.Scene)
                return;
            uint32 const health = struck->GetHealth();
            uint32 const floor = struck->CountPctFromMaxHealth(35);
            damage = std::min(damage, health > floor ? health - floor : 0);
            return;
        }

        uint64 const by = striker->GetGUID().GetRawValue();
        bool const person = IsPerson(striker);
        uint32 const now = Now();
        uint32 const health = struck->GetHealth();
        bool spare = false, beaten = false;
        {
            std::shared_lock<std::shared_mutex> guard(g_castLock);
            auto const itr = g_cast.find(raw);
            if (itr == g_cast.end())
                return;
            CastInfo const& info = itr->second;

            if (!person && !Hirelings::IsHireling(striker))
            {
                auto const other = g_cast.find(by);
                if (other == g_cast.end())
                    return;
                if (info.Scene && other->second.Scene == info.Scene)
                {
                    // Two of the cast. Nobody dies of it unless the tale says so.
                    uint32 const floor = std::max<uint32>(1, struck->CountPctFromMaxHealth(8));
                    if (damage + floor < health)
                        return;
                    damage = health > floor ? health - floor : 0;
                    if (info.Beaten)
                        return;
                    beaten = true;
                }
                else
                    return;
            }

            if (!beaten)
            {
                if (now < info.GraceUntil)
                {
                    damage = std::min(damage, health > 1 ? health - 1 : 0);
                    return;
                }
                spare = info.CanYield && damage >= health;
                if (!spare && (!person || std::find(info.Foes.begin(), info.Foes.end(), by) != info.Foes.end()))
                    return;
            }
        }

        Note note;
        note.Who = struck->GetGUID();
        note.By = striker->GetGUID();
        note.Kind = beaten ? NoteKind::Beaten : spare ? NoteKind::Yielded : NoteKind::Hit;
        {
            std::unique_lock<std::shared_mutex> guard(g_castLock);
            auto const itr = g_cast.find(raw);
            if (itr == g_cast.end())
                return;
            if (beaten)
                itr->second.Beaten = true;
            else if (spare)
            {
                itr->second.CanYield = false;
                itr->second.GraceUntil = now + 2500;
                damage = health > 1 ? health - 1 : 0;
            }
            else if (itr->second.Scene || !itr->second.Recruit)
                itr->second.Foes.push_back(by);     // told once
        }
        Leave(std::move(note));
    }

    // Only for a bot with a part to play, and only from a person.
    void NoteHow(Unit* target, Unit* attacker, char const* spell, bool fire = false)
    {
        if (!g_anyCast.load(std::memory_order_relaxed) || !target || !attacker || target->GetTypeId() != TYPEID_PLAYER)
            return;
        Player* person = attacker->GetCharmerOrOwnerPlayerOrPlayerItself();
        if (!person || !IsPerson(person))
            return;
        std::unique_lock<std::shared_mutex> guard(g_castLock);
        auto const itr = g_cast.find(target->GetGUID().GetRawValue());
        if (itr != g_cast.end() && fire)
            itr->second.FireAt = Now();
        if (itr != g_cast.end())
            itr->second.How = spell && *spell ? std::string("with ") + spell
                : attacker != person ? std::string("with that beast of yours") : "with that " + WeaponName(person);
    }
}

namespace Tales
{
    bool IsInTale(ObjectGuid bot)
    {
        if (!g_anyCast.load(std::memory_order_relaxed))
            return false;
        std::shared_lock<std::shared_mutex> guard(g_castLock);
        return g_cast.count(bot.GetRawValue()) != 0;
    }

    bool IsWith(ObjectGuid person)
    {
        return std::any_of(g_scenes.begin(), g_scenes.end(), [person](Scene const& scene)
        {
            return scene.Person == person && scene.Now != Phase::Done;
        });
    }
}

// ---------------------------------------------------------------- the scripts

class custom_tales_world : public WorldScript
{
public:
    custom_tales_world() : WorldScript("custom_tales_world") { }

    void OnConfigLoad(bool reload) override
    {
        LoadConfig();
        if (reload && !On())
            EndEverything("switched off");
    }

    void OnStartup() override
    {
        LoadConfig();
        CharacterDatabase.DirectExecute(
            "CREATE TABLE IF NOT EXISTS character_tales_bond ("
            "person INT UNSIGNED NOT NULL,"
            "bot INT UNSIGNED NOT NULL,"
            "persona TINYINT UNSIGNED NOT NULL DEFAULT 0,"
            "met INT UNSIGNED NOT NULL DEFAULT 0,"
            "youKilled INT UNSIGNED NOT NULL DEFAULT 0,"
            "itKilled INT UNSIGNED NOT NULL DEFAULT 0,"
            "spared INT UNSIGNED NOT NULL DEFAULT 0,"
            "helped INT UNSIGNED NOT NULL DEFAULT 0,"
            "hate INT UNSIGNED NOT NULL DEFAULT 0,"
            "outcome TINYINT UNSIGNED NOT NULL DEFAULT 0,"
            "how VARCHAR(100) NOT NULL DEFAULT '',"
            "zoneId INT UNSIGNED NOT NULL DEFAULT 0,"
            "at INT UNSIGNED NOT NULL DEFAULT 0,"
            "PRIMARY KEY (person, bot)"
            ") ENGINE=InnoDB");
        CharacterDatabase.DirectExecute(
            "CREATE TABLE IF NOT EXISTS character_tales_seen ("
            "account INT UNSIGNED NOT NULL,"
            "tale VARCHAR(20) NOT NULL,"
            "at INT UNSIGNED NOT NULL DEFAULT 0,"
            "PRIMARY KEY (account, tale)"
            ") ENGINE=InnoDB");
        CharacterDatabase.DirectExecute(
            "CREATE TABLE IF NOT EXISTS character_tales_chapter ("
            "person INT UNSIGNED NOT NULL,"
            "tale VARCHAR(20) NOT NULL,"
            "bot INT UNSIGNED NOT NULL,"
            "chapter TINYINT UNSIGNED NOT NULL DEFAULT 0,"
            "at INT UNSIGNED NOT NULL DEFAULT 0,"
            "PRIMARY KEY (person, tale)"
            ") ENGINE=InnoDB");
        CharacterDatabase.DirectExecute(
            "CREATE TABLE IF NOT EXISTS character_tales_adventure ("
            "person INT UNSIGNED NOT NULL,"
            "tale VARCHAR(20) NOT NULL,"
            "stage TINYINT UNSIGNED NOT NULL DEFAULT 0,"
            "quest INT UNSIGNED NOT NULL DEFAULT 0,"
            "map SMALLINT UNSIGNED NOT NULL DEFAULT 0,"
            "choices INT UNSIGNED NOT NULL DEFAULT 0,"
            "bots VARCHAR(160) NOT NULL DEFAULT '',"
            "sites VARCHAR(400) NOT NULL DEFAULT '',"
            "notBefore INT UNSIGNED NOT NULL DEFAULT 0,"
            "at INT UNSIGNED NOT NULL DEFAULT 0,"
            "finished TINYINT UNSIGNED NOT NULL DEFAULT 0,"
            "PRIMARY KEY (person, tale)"
            ") ENGINE=InnoDB");
        QueryResult const tables = CharacterDatabase.Query("SELECT COUNT(*) FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() "
            "AND TABLE_NAME IN ('character_tales_bond', 'character_tales_seen', 'character_tales_chapter', 'character_tales_adventure')");
        s_tablesReady = tables && tables->Fetch()[0].GetUInt64() == 4;
        if (!s_tablesReady)
        {
            TC_LOG_ERROR("scripts.tales", "Tales: character_tales_bond, _seen, _chapter or _adventure is missing and could not be created; the tales are OFF.");
            return;
        }

        LoadZoneScenes();

        // Longer ago than the longest wait there is.
        CharacterDatabase.DirectPExecute("DELETE FROM character_tales_seen WHERE at < {}", uint32(GameTime::GetGameTime() - 8 * DAY));
        if (QueryResult result = CharacterDatabase.Query("SELECT account, tale, at FROM character_tales_seen"))
            do
            {
                Field* fields = result->Fetch();
                if (std::string const key = fields[1].GetString(); key.find('.') != std::string::npos)
                    g_zoneSeen[fields[0].GetUInt32()][key] = time_t(fields[2].GetUInt32());
                else if (Tale const tale = Tales::FromKey(key); tale != Tale::Any)
                    g_seen[fields[0].GetUInt32()][tale] = time_t(fields[2].GetUInt32());
            } while (result->NextRow());

        if (QueryResult result = CharacterDatabase.Query("SELECT person, tale, bot, chapter, at FROM character_tales_chapter"))
            do
            {
                Field* fields = result->Fetch();
                if (Tale const tale = Tales::FromKey(fields[1].GetString()); IsSerial(tale))
                    g_chapters[fields[0].GetUInt32()][tale] = { fields[2].GetUInt32(), fields[3].GetUInt8(), time_t(fields[4].GetUInt32()) };
            } while (result->NextRow());

        LoadStories();
        uint32 const keepsakes = LoadKeepsakes();
        uint32 count = 0;
        if (QueryResult result = CharacterDatabase.Query("SELECT person, bot, persona, met, youKilled, itKilled, spared, helped, "
            "hate, outcome, how, zoneId, at FROM character_tales_bond"))
        {
            do
            {
                Field* fields = result->Fetch();
                Bond bond;
                bond.Person = fields[0].GetUInt32();
                bond.Bot = fields[1].GetUInt32();
                uint8 const persona = fields[2].GetUInt8();
                bond.Persona = persona <= uint8(Tale::Friend) ? Tale(persona) : Tale::Any;
                bond.Met = fields[3].GetUInt32();
                bond.YouKilled = fields[4].GetUInt32();
                bond.ItKilled = fields[5].GetUInt32();
                bond.Spared = fields[6].GetUInt32();
                bond.Helped = fields[7].GetUInt32();
                bond.Hate = fields[8].GetUInt32();
                uint8 const outcome = fields[9].GetUInt8();
                bond.Outcome = outcome <= uint8(Last::Bereaved) ? Last(outcome) : Last::None;
                bond.How = fields[10].GetString();
                bond.ZoneId = fields[11].GetUInt32();
                bond.At = time_t(fields[12].GetUInt32());
                if (bond.Persona != Tale::Any)
                    g_personas[bond.Bot] = bond.Persona;
                g_bonds[bond.Person][bond.Bot] = bond;
                ++count;
            } while (result->NextRow());
        }
        TC_LOG_INFO("scripts.tales", "Tales: {} - {} characters know somebody, {} memories, {} keepsakes.", On() ? "on" : "OFF",
            g_personas.size(), count, keepsakes);
    }

    void OnUpdate(uint32 diff) override
    {
        if (!s_tablesReady)
            return;

        _sinceTick += diff;
        _sinceDirector += diff;
        if (_sinceTick < 250)
            return;
        _sinceTick = 0;

        ReadNotes();
        if (!On() && (!g_scenes.empty() || !g_recruits.empty() || !g_sketches.empty()))
            EndEverything("switched off");

        // Scenes are only ever added at the end, so a parting recruit's new
        // tale is safe to append while this runs.
        for (Scene& scene : g_scenes)
            if (scene.Now != Phase::Done)
                RunScene(scene);
        g_scenes.remove_if([](Scene const& scene) { return scene.Now == Phase::Done; });

        TickAsides(On());
        TickRecruits();
        TickLingering();
        TickLooks();
        TickBodies();
        TickKeepsakes();
        TickErrands();
        TickSitters();
        if (++_ticks % 4 == 0)
            TickStories();
        Challenge::Update();
        PairStance::Update();

        if (_sinceDirector >= 5000)
        {
            _sinceDirector = 0;
            if (On())
            {
                Direct();
                DirectAsides();
            }
        }
    }

private:
    uint32 _ticks = 0;
    uint32 _sinceTick = 0;
    uint32 _sinceDirector = 0;
};

class custom_tales_player : public PlayerScript
{
public:
    custom_tales_player() : PlayerScript("custom_tales_player") { }

    void OnTextEmote(Player* player, uint32 textEmote, uint32 /*emoteNum*/, ObjectGuid guid) override
    {
        if (!g_anyCast.load(std::memory_order_relaxed) || !IsPerson(player))
            return;
        Note note;
        note.Kind = NoteKind::Emote;
        note.Who = player->GetGUID();
        note.By = guid;
        note.Value = textEmote;
        Leave(std::move(note));
    }

    void OnChat(Player* player, uint32 type, uint32 lang, std::string& msg) override
    {
        if (!g_anyCast.load(std::memory_order_relaxed) || lang == uint32(LANG_ADDON) || msg.empty() || msg.size() > 200 ||
            (type != CHAT_MSG_SAY && type != CHAT_MSG_YELL) || !IsPerson(player) || IsTestPerson(player))
            return;
        Note note;
        note.Kind = NoteKind::Speech;
        note.Who = player->GetGUID();
        note.Text = msg;
        note.Loud = type == CHAT_MSG_YELL;
        // Links and colours are a client's business; nobody says them back.
        if (note.Text.find('|') != std::string::npos)
            return;
        Leave(std::move(note));
    }

    bool OnCustomGameSummonResponse(Player* invitee, ObjectGuid summonerGuid, bool agree) override
    {
        return Challenge::OnSummonAnswer(invitee, summonerGuid, agree);
    }

    // Party chat with nobody else in the party is talking to them.
    void OnChat(Player* player, uint32 type, uint32 lang, std::string& msg, Group* /*group*/) override
    {
        if ((type == CHAT_MSG_PARTY || type == CHAT_MSG_PARTY_LEADER || type == CHAT_MSG_RAID || type == CHAT_MSG_RAID_LEADER) &&
            player->GetGroup() && !Hirelings::SharedGroup(player))
            OnChat(player, CHAT_MSG_SAY, lang, msg);
    }

    // A body somebody asked to have burned, or a light set beside one. Map thread.
    void OnSpellCast(Player* player, Spell* spell, bool /*skipCheck*/) override
    {
        if (!g_anyBody.load(std::memory_order_relaxed) || !spell || !IsPerson(player))
            return;
        SpellInfo const* info = spell->GetSpellInfo();
        // Any campfire, and anything of fire that is not a ward or an armour.
        bool const camp = info->HasEffect(SPELL_EFFECT_TRANS_DOOR) && info->SpellName[LOCALE_enUS] &&
            std::strstr(info->SpellName[LOCALE_enUS], "ampfire");
        if (!camp && (!(info->GetSchoolMask() & SPELL_SCHOOL_MASK_FIRE) || (info->IsPositive() && !info->HasEffect(SPELL_EFFECT_SUMMON))))
            return;
        WorldObject const* at = player;
        if (Unit const* target = spell->m_targets.GetUnitTarget())
            at = target;
        Note note;
        note.Kind = NoteKind::Fire;
        note.Who = player->GetGUID();
        note.MapId = player->GetMapId();
        note.X = at->GetPositionX();
        note.Y = at->GetPositionY();
        note.Z = at->GetPositionZ();
        if (spell->m_targets.HasDst())
        {
            WorldLocation const& place = *spell->m_targets.GetDstPos();
            note.X = place.GetPositionX();
            note.Y = place.GetPositionY();
            note.Z = place.GetPositionZ();
        }
        Leave(std::move(note));
    }

    void OnPlayerJustDied(Player* victim, Unit* killer) override
    {
        if (!On() || !victim || !InOpenWorld(victim))
            return;
        bool const person = IsPerson(victim);
        if (!person && !IsWorldBot(victim))
            return;
        Player* by = killer ? killer->GetCharmerOrOwnerPlayerOrPlayerItself() : nullptr;
        // Everybody else's deaths are none of the realm's tales.
        if (!by && !person && !Tales::IsInTale(victim->GetGUID()))
            return;
        Note note;
        note.Kind = NoteKind::Death;
        note.Who = victim->GetGUID();
        note.WhoName = victim->GetName();
        note.OfPerson = person;
        note.Value = victim->GetZoneId();
        if (by)
        {
            note.By = by->GetGUID();
            note.ByName = by->GetName();
        }
        Leave(std::move(note));
    }

    void OnLogin(Player* player, bool /*firstLogin*/) override
    {
        if (!IsPerson(player))
            return;
        g_people[player->GetGUID().GetRawValue()].NextAt = 0;
        // Somebody else's adventure, which went on without them; or one that is no more.
        for (uint32 quest = StoryQuests::FIRST; quest <= QUEST_WITNESS_TREE; ++quest)
            if (player->GetQuestStatus(quest) != QUEST_STATUS_NONE)
            {
                auto const itr = std::find_if(g_adventures.begin(), g_adventures.end(), [&](Adventure const& a)
                {
                    return a.Quest == quest && !a.Over && IsCompany(a, player->GetGUID());
                });
                if (itr == g_adventures.end())
                    TakeQuest(player, quest);
                else
                    StoryQuests::Set(player->GetGUID(), quest, MarksOf(*itr));
            }
    }
};

class custom_tales_unit : public UnitScript
{
public:
    custom_tales_unit() : UnitScript("custom_tales_unit") { }

    void OnDamage(Unit* attacker, Unit* victim, uint32& damage, DamageEffectType /*type*/, CleanDamage const* /*clean*/) override
    {
        OnBlow(attacker, victim, damage);
    }

    void OnHeal(Unit* healer, Unit* receiver, uint32& gain) override
    {
        // It has happened already: what is too much of it is taken back.
        if (gain && receiver && receiver->GetTypeId() == TYPEID_PLAYER && g_anyCast.load(std::memory_order_relaxed))
        {
            std::shared_lock<std::shared_mutex> guard(g_castLock);
            if (auto const itr = g_cast.find(receiver->GetGUID().GetRawValue()); itr != g_cast.end() && itr->second.Mends < 100 && receiver->GetHealth() > gain)
            {
                uint32 const back = gain - CalculatePct(gain, itr->second.Mends);
                receiver->SetHealth(receiver->GetHealth() - back);
                gain -= back;
            }
        }
        if (!g_anyCast.load(std::memory_order_relaxed) || !healer || !receiver || healer == receiver ||
            receiver->GetTypeId() != TYPEID_PLAYER || !Tales::IsInTale(receiver->GetGUID()))
            return;
        Player* person = healer->GetCharmerOrOwnerPlayerOrPlayerItself();
        if (!person || !IsPerson(person))
            return;
        Note note;
        note.Kind = NoteKind::Healed;
        note.Who = receiver->GetGUID();
        note.By = person->GetGUID();
        Leave(std::move(note));
    }

    void ModifyMeleeDamage(Unit* target, Unit* attacker, uint32& /*damage*/) override
    {
        NoteHow(target, attacker, nullptr);
    }

    void ModifySpellDamageTaken(Unit* target, Unit* attacker, int32& /*damage*/, SpellInfo const* spellInfo) override
    {
        NoteHow(target, attacker, spellInfo ? spellInfo->SpellName[LOCALE_enUS] : nullptr,
            spellInfo && (spellInfo->GetSchoolMask() & SPELL_SCHOOL_MASK_FIRE));
    }

    void ModifyPeriodicDamageAurasTick(Unit* target, Unit* attacker, uint32& /*damage*/, SpellInfo const* spellInfo) override
    {
        NoteHow(target, attacker, spellInfo ? spellInfo->SpellName[LOCALE_enUS] : nullptr,
            spellInfo && (spellInfo->GetSchoolMask() & SPELL_SCHOOL_MASK_FIRE));
    }
};

// Something in an adventure that has to be picked up, or lit. Map thread.
struct go_tale_prop : public GameObjectAI
{
    go_tale_prop(GameObject* object) : GameObjectAI(object) { }

    bool OnGossipHello(Player* player) override
    {
        if (!IsPerson(player) || !player->IsAlive())
            return true;
        Note note;
        note.Kind = NoteKind::Click;
        note.Who = player->GetGUID();
        note.By = me->GetGUID();
        note.Value = me->GetEntry();
        Leave(std::move(note));
        return true;
    }
};

// What a tale left behind. The item casts its own spell as well, which is where
// its cooldown comes from.
class item_tale_keepsake : public ItemScript
{
public:
    item_tale_keepsake() : ItemScript("item_tale_keepsake") { }

    bool OnUse(Player* player, Item* item, SpellCastTargets const& /*targets*/) override
    {
        if (!MayPlay(player))
        {
            player->SendEquipError(player->IsInCombat() ? EQUIP_ERR_NOT_IN_COMBAT : EQUIP_ERR_CANT_DO_RIGHT_NOW, item, nullptr);
            return true;
        }
        int32 const own = item->GetTemplate()->Spells[0].SpellId;
        std::lock_guard<std::mutex> guard(g_useLock);
        if (own == int32(SPELL_KEEPSAKE) ? !BeginWait(player, *item->GetTemplate())
            : own > 0 && player->GetSpellHistory()->HasCooldown(uint32(own), item->GetEntry()))
            return false;       // the cast will say so
        g_uses.push_back({ player->GetGUID(), item->GetEntry(), item->GetGuidValue(ITEM_FIELD_CREATOR) });
        return false;
    }
};

class custom_tales_commands : public CommandScript
{
public:
    custom_tales_commands() : CommandScript("custom_tales_commands") { }

    Trinity::ChatCommands::ChatCommandTable GetCommands() const override
    {
        using namespace Trinity::ChatCommands;
        static ChatCommandTable talesTable =
        {
            { "status", HandleStatus, rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "force",  HandleForce,  rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "body",   HandleBody,   rbac::RBAC_PERM_COMMAND_GM, Console::No },
            { "aside",  HandleAside,  rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "zone",   HandleZone,   rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "seen",   HandleSeen,   rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "odds",   HandleOdds,   rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "answer", HandleAnswer, rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "person", HandlePerson, rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "strong", HandleStrong, rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "peaceful", HandlePeaceful, rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "hurry",  HandleHurry,  rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "strike", HandleStrike, rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "step",   HandleStep,   rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "look",   HandleLook,   rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "gift",   HandleGift,   rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "story",  HandleStory,  rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "wear",   HandleWear,   rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "beside", HandleBeside, rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "stop",   HandleStop,   rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
        };
        static ChatCommandTable commandTable =
        {
            { "tales", talesTable },
        };
        return commandTable;
    }

    // .tales status - what is being told right now.
    static bool HandleStatus(ChatHandler* handler)
    {
        static char const* const kPhases[] = { "gathering", "walking in", "playing", "asking", "fighting", "sparring",
            "kneeling", "fleeing", "leaving", "done" };
        handler->PSendSysMessage("Tales: %s. %u running, %u recruits, %u on their way out.", On() ? "on" : "OFF",
            uint32(g_scenes.size()), uint32(g_recruits.size()), uint32(g_lingering.size()));
        for (Scene const& scene : g_scenes)
        {
            Player* person = PersonOf(scene);
            std::string cast;
            for (size_t i = 0; i < scene.Cast.size(); ++i)
            {
                Player* bot = BotOf(scene, i);
                cast += Trinity::StringFormat("{}{} ({})", cast.empty() ? "" : ", ", scene.Cast[i].Name,
                    scene.Cast[i].Dead ? std::string("dead") : scene.Cast[i].Gone ? std::string("gone")
                        : !bot || !person || bot->GetMapId() != person->GetMapId() ? std::string("elsewhere")
                        : Trinity::StringFormat("{:.0f} yd, {:.0f}%", bot->GetDistance(person), bot->GetHealthPct()));
            }
            handler->PSendSysMessage("  %u %s for %s, %s: %s", scene.Id, Tales::KeyOf(scene.What), scene.PersonName.c_str(),
                kPhases[size_t(scene.Now)], cast.c_str());
            if (!IsAdventure(scene.What))
                continue;
            handler->PSendSysMessage("  scene of %s: sitting %u, %u things%s", scene.PersonName.c_str(), uint32(scene.Pass),
                uint32(scene.Props.size()), scene.Closing ? ", closing" : "");
            if (scene.Now != Phase::Approach)
                continue;
            // What it is waiting for.
            auto const busy = [](Player* one) { return !one ? std::string("not here") : !one->IsAlive() ? std::string("dead") : !one->IsInCombat() ? std::string("free")
                : "fighting " + (one->GetVictim() ? one->GetVictim()->GetName() : std::string("something")); };
            std::string waits = busy(person);
            for (size_t i = 0; i < scene.Cast.size(); ++i)
                waits += Trinity::StringFormat("; {} {}{}", scene.Cast[i].Name, busy(BotOf(scene, i)), Arrived(scene, i) ? ", there" : "");
            handler->PSendSysMessage("  %s waits: %s", scene.PersonName.c_str(), waits.c_str());
        }
        for (Adventure const& a : g_adventures)
            if (Player* person = a.Testing ? Find(ObjectGuid::Create<HighGuid::Player>(a.Person)) : nullptr)
                handler->PSendSysMessage("  story of %s: %s, stage %u, quest %u (%u), choices %u, %s", person->GetName().c_str(), Tales::KeyOf(a.What),
                    uint32(a.Stage), a.Quest, a.Quest ? uint32(person->GetQuestStatus(a.Quest)) : 0, a.Choices,
                    a.Over ? "over" : a.NotBefore > GameTime::GetGameTime() ? "later" : "due");
        for (Sketch const& s : g_sketches)
            handler->PSendSysMessage("  aside %u %s for %s: %s, %u to come", s.Id, NameOf(s), s.PersonName.c_str(),
                s.Now == Sketch::Stage::Landing ? "landing" : s.Now == Sketch::Stage::Coming ? "waiting to be come by"
                    : s.AskUntil ? "asking" : s.Now == Sketch::Stage::Playing ? "playing" : "leaving", uint32(s.Beats.size()));
        for (Sitter const& sitter : g_sitters)
        {
            Player* person = Find(sitter.Person);
            Player* bot = Find(sitter.Bot);
            handler->PSendSysMessage("  %s waits outside the inn of %s for %s: %.0f yd from it, %s, %s", bot ? bot->GetName().c_str() : "?",
                sitter.Town.c_str(), person ? person->GetName().c_str() : "?",
                person && person->GetMapId() == sitter.Goal.GetMapId() ? person->GetExactDist2d(sitter.Goal) : -1.0f,
                person && person->IsOutdoors() ? "outdoors" : "indoors", IsFree(bot) ? "free" : "busy");
        }
        for (Recruit const& recruit : g_recruits)
        {
            Player* person = Find(recruit.Person);
            Player* bot = Find(recruit.Bot);
            handler->PSendSysMessage("  %s walks with %s, %u s left%s%s, %.0f yd", recruit.Name.c_str(),
                person ? person->GetName().c_str() : "?", recruit.Until > Now() ? (recruit.Until - Now()) / 1000 : 0,
                bot && bot->GetVictim() ? ", fighting" : "", recruit.BetrayAt ? ", and means to turn" : "",
                bot && person && bot->GetMapId() == person->GetMapId() ? bot->GetDistance(person) : -1.0f);
        }
        return true;
    }

    // .tales gift <tale> <person> - what somebody of that tale leaves, from themselves.
    // .tales gift reload - the tables have changed (the items themselves need .reload item_template).
    static bool HandleGift(ChatHandler* handler, std::string key, Optional<std::string> who)
    {
        if (key == "reload")
        {
            handler->PSendSysMessage("%u keepsakes.", LoadKeepsakes());
            return true;
        }
        Player* person = who && normalizePlayerName(*who) ? ObjectAccessor::FindPlayerByName(*who) : nullptr;
        if (!person)
            person = handler->GetSession() ? handler->GetSession()->GetPlayer() : nullptr;
        if (!person || !HandOver(person, Tales::FromKey(key), person->GetGUID(), person->GetName()))
            handler->SendSysMessage("No such person, no such tale, nothing to give for it, or they have it.");
        else
            handler->PSendSysMessage("%s has it.", person->GetName().c_str());
        return true;
    }

    // .tales force <tale> <person> [near] [trap|honest] - near skips the walk
    // in; the last is about a wagon.
    static bool HandleForce(ChatHandler* handler, std::string key, std::string who, Optional<std::string> how, Optional<std::string> which)
    {
        Tale const tale = Tales::FromKey(key);
        Player* person = normalizePlayerName(who) ? ObjectAccessor::FindPlayerByName(who) : nullptr;
        if (tale == Tale::Any || tale == Tale::LastWords || tale == Tale::Rival || tale == Tale::Hunters || IsAdventure(tale) || !person || !IsPerson(person) || !InOpenWorld(person) || !person->IsAlive())
        {
            handler->SendSysMessage("No such tale, or that is not a living person in the open world (GM mode does not count as one).");
            return true;
        }
        if (!On())
        {
            handler->SendSysMessage("The tales are switched off (Centurion.Tales.Enable, or the notices' stances).");
            return true;
        }
        g_wagonForced = !which ? 0 : *which == "trap" ? 1 : *which == "honest" ? 2 : 0;
        bool const begun = Begin(person, tale, nullptr, true, how && *how == "near");
        g_wagonForced = 0;
        handler->SendSysMessage(begun ? "It has set out."
            : "Nobody free, near enough in level, to play it, or it is one that follows and they have no room.");
        if (Chapter const* chapter = begun || !IsSerial(tale) ? nullptr : ChapterOf(person, tale); chapter && chapter->Number < ChaptersOf(tale))
        {
            Player* teller = Find(ObjectGuid::Create<HighGuid::Player>(chapter->Bot));
            if (!teller)
                handler->PSendSysMessage("Whoever began it (%u) is not here.", chapter->Bot);
            else
                handler->PSendSysMessage("%s began it: %s", teller->GetName().c_str(), WhatKeeps(teller, person).c_str());
        }
        return true;
    }

    // .tales zone <person> - what only happens where they are, and what of it is still to come.
    static bool HandleZone(ChatHandler* handler, std::string who)
    {
        Player* person = normalizePlayerName(who) ? ObjectAccessor::FindPlayerByName(who) : nullptr;
        if (!person)
            return false;
        for (ZoneScene const& scene : g_zoneScenes)
            if (scene.Zone == person->GetZoneId())
                handler->PSendSysMessage("  %s, %u bots%s%s", scene.Key.c_str(), uint32(scene.Size),
                    Fits(scene, person) ? "" : scene.Areas.empty() ? ", for the other side" : ", in another part of it",
                    SeenLately(person->GetSession()->GetAccountId(), scene) ? ", seen lately" : "");
        return true;
    }

    // .tales aside <name> <person> [near] - something small by the road. The
    // zones' own go by "westfall.scarecrow", and play wherever that person is.
    static bool HandleAside(ChatHandler* handler, std::string key, std::string who, Optional<std::string> how)
    {
        Tales::Aside const aside = Tales::AsideFromKey(key);
        ZoneScene const* scene = ZoneSceneNamed(key);
        Player* person = normalizePlayerName(who) ? ObjectAccessor::FindPlayerByName(who) : nullptr;
        if ((aside == Tales::Aside::Any && !scene) || !person || !IsPerson(person) || !InOpenWorld(person) || !On())
        {
            handler->SendSysMessage("No such aside, or that is not a person in the open world, or the tales are off.");
            return true;
        }
        handler->SendSysMessage(BeginAside(person, aside, how && *how == "near", scene) ? "They have set out." : "Nobody is free to play it.");
        return true;
    }

    // .tales seen <person> - what cannot come to them yet, and how much still can.
    static bool HandleSeen(ChatHandler* handler, std::string who)
    {
        Player* person = normalizePlayerName(who) ? ObjectAccessor::FindPlayerByName(who) : nullptr;
        if (!person || !IsPerson(person))
            return false;
        std::string seen;
        for (auto const& [tale, at] : g_seen[person->GetSession()->GetAccountId()])
            if (time_t const left = time_t(s_cfg.RepeatHours) * HOUR - (GameTime::GetGameTime() - at); left > 0)
                seen += Trinity::StringFormat("{}{} ({} min)", seen.empty() ? "" : ", ", Tales::KeyOf(tale), left / MINUTE + 1);
        handler->PSendSysMessage("Seen: %s.", seen.empty() ? "nothing lately" : seen.c_str());

        PersonState const& state = g_people[person->GetGUID().GetRawValue()];
        uint32 open = 0;
        std::string names;
        for (uint8 i = 1; i < uint8(Tale::Max); ++i)
            if (Weight(Tale(i), person, state))
            {
                ++open;
                names += (names.empty() ? "" : ", ") + std::string(Tales::KeyOf(Tale(i)));
            }
        handler->PSendSysMessage("Open: %u - %s.", open, names.c_str());
        return true;
    }

    // .tales odds <person> - what would come to them, and to them with War Mode
    // the other way, in ten thousand goes. Nothing is staged.
    static bool HandleOdds(ChatHandler* handler, std::string who)
    {
        Player* person = normalizePlayerName(who) ? ObjectAccessor::FindPlayerByName(who) : nullptr;
        if (!person || !IsPerson(person))
            return false;
        constexpr uint32 kGoes = 10000;
        PersonState const& state = g_people[person->GetGUID().GetRawValue()];
        for (bool const war : { true, false })
        {
            std::array<uint32, 4> came{};   // by Menace, then nothing at all
            for (uint32 i = 0; i < kGoes; ++i)
            {
                bool spared = false;
                Tale const tale = Choose(person, state, MoodFor(war), spared);
                ++came[tale == Tale::Any ? came.size() - 1 : size_t(MenaceOf(tale))];
            }
            handler->PSendSysMessage("War Mode %s%s: %u harmless, %u a fight, %u a gang, %u nothing, of %u.", war ? "on" : "off",
                war == BarracksHardcore::IsWarModeOptedIn(person) ? " (theirs)" : "", came[0], came[1], came[2], came[3], kGoes);
        }
        return true;
    }

    // .tales body <company|light> - the bot you have selected has just died with that on its lips.
    static bool HandleBody(ChatHandler* handler, std::string wants)
    {
        Player* bot = handler->getSelectedPlayer();
        Player* person = handler->GetSession()->GetPlayer();
        if (!bot || bot == person || !IsWorldBot(bot))
            return false;
        bool const company = wants == "company";
        LayOut(bot, bot->GetName(), person, Tale::LastWords, company ? Body::Want::Company : Body::Want::Fire,
            company ? Moment::Letter : Moment::D, true);
        return true;
    }

    // .tales answer <person> <yes|no|mock|threat|the number of a text emote|a word> - as if they had done or said that.
    static bool HandleAnswer(ChatHandler* handler, std::string who, std::string what, Optional<uint32> whom)
    {
        Player* person = normalizePlayerName(who) ? ObjectAccessor::FindPlayerByName(who) : nullptr;
        if (!person)
            return false;
        if (Challenge::OnSummonAnswer(person, ObjectGuid::Empty, what == "yes"))
        {
            handler->SendSysMessage("They have answered the summons.");
            return true;
        }
        uint32 const emote = what == "yes" ? TEXT_EMOTE_NOD : what == "no" ? TEXT_EMOTE_BYE
            : what == "mock" ? TEXT_EMOTE_LAUGH : what == "threat" ? TEXT_EMOTE_THREATEN : uint32(std::atoi(what.c_str()));
        ObjectGuid target;
        for (Recruit const& recruit : g_recruits)
            if (recruit.Person == person->GetGUID())
                target = recruit.Bot;
        for (Scene const& scene : g_scenes)
            if (scene.Person == person->GetGUID() && scene.Now != Phase::Done && (target.IsEmpty() || scene.Now > Phase::Approach))
                target = scene.Cast[whom && *whom < scene.Cast.size() ? *whom : Voice(scene)].Guid;
        if (emote)
            OnAnswer(person, target, AnswerOf(emote), emote, "");
        else
            OnSpeech(person, what, false);
        handler->SendSysMessage("Done.");
        return true;
    }

    static void KeepThere(Player* person, float x, float y, float z)
    {
        PveManager::SceneOrder order;
        order.X = x;
        order.Y = y;
        order.Z = z;
        order.O = person->GetOrientation();
        PveManager::SetSceneErrand(person->GetGUID(), order);
    }

    // .tales person <bot> - a bot stands in for a person (up to 24 do),
    // until the realm restarts or this is called with nobody.
    static bool HandlePerson(ChatHandler* handler, Optional<std::string> who)
    {
        if (!who)
        {
            EndEverything("the stand-ins go home");
            for (std::atomic<uint64>& one : g_testPeople)
                if (uint64 const raw = one.exchange(0))
                {
                    PveManager::ClearNoticeErrand(ObjectGuid(raw));
                    PveManager::SetNoticeHeld(ObjectGuid(raw), false);
                    if (Player* bot = Find(ObjectGuid(raw)))
                        LeaveAlone(bot, false);
                }
            handler->SendSysMessage("Nobody stands in for a person now.");
            return true;
        }
        Player* bot = normalizePlayerName(*who) ? ObjectAccessor::FindPlayerByName(*who) : nullptr;
        auto const free = std::find_if(g_testPeople.begin(), g_testPeople.end(), [](std::atomic<uint64> const& one) { return !one.load(); });
        if (!bot || !IsWorldBot(bot) || Tales::IsInTale(bot->GetGUID()) || free == g_testPeople.end() || bot->IsInSanctuary())
        {
            handler->SendSysMessage("Not a free world bot, or in a town where nobody may fight, or 24 stand in already.");
            return true;
        }
        free->store(bot->GetGUID().GetRawValue());
        // It has work of its own, and would wander off in the middle of a sentence. It never strikes
        // back either, and whoever is in a fight is not spoken to.
        PveManager::SetNoticeHeld(bot->GetGUID(), true);
        LeaveAlone(bot, true);
        KeepThere(bot, bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
        handler->PSendSysMessage("%s stands in for a person.", bot->GetName().c_str());
        return true;
    }

    // .tales strong - the stand-ins win their fights, or go back to chance.
    static bool HandleStrong(ChatHandler* handler)
    {
        bool const strong = !g_testStrong.load();
        g_testStrong.store(strong);
        handler->SendSysMessage(strong ? "The stand-ins win now." : "The stand-ins fight fair again.");
        return true;
    }

    // .tales hurry - whoever speaks to a stand-in gets it over with.
    static bool HandleHurry(ChatHandler* handler)
    {
        bool const hurry = !g_testHurry.load();
        g_testHurry.store(hurry);
        handler->SendSysMessage(hurry ? "They talk fast now." : "They take their time again.");
        return true;
    }

    // .tales peaceful - the stand-ins' War Mode is off, or on again.
    static bool HandlePeaceful(ChatHandler* handler)
    {
        bool const peaceful = !g_testPeaceful.load();
        g_testPeaceful.store(peaceful);
        handler->SendSysMessage(peaceful ? "The stand-ins are not at war now." : "The stand-ins are at war again.");
        return true;
    }

    // .tales strike <stand-in> <percent> - they hit the one speaking to them,
    // if the rules let them, for this much of its health.
    static bool HandleStrike(ChatHandler* handler, std::string who, uint32 percent)
    {
        Player* person = normalizePlayerName(who) ? ObjectAccessor::FindPlayerByName(who) : nullptr;
        if (!person || !IsTestPerson(person))
        {
            handler->SendSysMessage("Only a stand-in strikes on command.");
            return true;
        }
        auto const strike = [&](Player* bot)
        {
            if (!bot || bot->GetMap() != person->GetMap())
                return false;
            bool const may = person->IsValidAttackTarget(bot);
            if (may)
                Unit::DealDamage(person, bot, bot->CountPctFromMaxHealth(int32(std::min<uint32>(percent, 200))));
            handler->PSendSysMessage("%s %s %s: %.0f%% health left.", person->GetName().c_str(),
                may ? "strikes" : person->IsInSanctuary() || bot->IsInSanctuary() ? "MAY NOT STRIKE (no fighting in this town)" : "MAY NOT STRIKE",
                bot->GetName().c_str(), bot->GetHealthPct());
            return true;
        };
        for (Scene const& scene : g_scenes)
        {
            if (scene.Person != person->GetGUID() || scene.Now == Phase::Done)
                continue;
            // In a fight, somebody who is in it.
            size_t who = Voice(scene);
            for (size_t i = 0; i < scene.Cast.size() && scene.Now == Phase::Fight && !scene.Cast[who].Fights; ++i)
                if (scene.Cast[i].Here() && scene.Cast[i].Fights)
                    who = i;
            // In an adventure or a rescue, whoever is on the other side.
            for (size_t i = 0; i < scene.Cast.size() && (IsAdventure(scene.What) || IsRescue(scene.What)); ++i)
                if (scene.Cast[i].Here() && scene.Cast[i].Fights && scene.Cast[i].Side == 1 && !scene.Cast[i].Veiled)
                    who = i;
            if (strike(BotOf(scene, who)))
                return true;
        }
        for (Sketch const& sketch : g_sketches)
            if (sketch.Person == person->GetGUID() && sketch.Now != Sketch::Stage::Done && strike(On(sketch, 0)))
                return true;
        handler->SendSysMessage("Nobody is playing to them.");
        return true;
    }

    // .tales step <stand-in> <spot|goal|lead|mount> - they are suddenly at
    // the middle of it, where it is going, or beside whoever speaks; or in the saddle.
    static bool HandleStep(ChatHandler* handler, std::string who, std::string where)
    {
        Player* person = normalizePlayerName(who) ? ObjectAccessor::FindPlayerByName(who) : nullptr;
        if (!person || !IsTestPerson(person))
        {
            handler->SendSysMessage("Only a stand-in steps on command.");
            return true;
        }
        for (Scene const& scene : g_scenes)
        {
            if (scene.Person != person->GetGUID() || scene.Now == Phase::Done)
                continue;
            float x = scene.X, y = scene.Y, z = scene.Z;
            if (where == "mount")
                person->Mount(2404);
            else if (where == "goal")
                scene.Goal.GetPosition(x, y, z);
            else if (where == "lead")
            {
                Player* bot = BotOf(scene, 0);
                if (!bot || bot->GetMap() != person->GetMap())
                    break;
                bot->GetPosition(x, y, z);
            }
            if (where != "mount")
            {
                person->NearTeleportTo(x, y, z + 0.3f, person->GetOrientation());
                KeepThere(person, x, y, z);
            }
            handler->PSendSysMessage("%s: %s.", person->GetName().c_str(), where.c_str());
            return true;
        }
        handler->SendSysMessage("Nobody is playing to them.");
        return true;
    }

    // .tales beside <stand-in> <stand-in> - the first goes where the second is, and is in its adventure with it.
    static bool HandleBeside(ChatHandler* handler, std::string who, std::string whom)
    {
        Player* one = normalizePlayerName(who) ? ObjectAccessor::FindPlayerByName(who) : nullptr;
        Player* person = normalizePlayerName(whom) ? ObjectAccessor::FindPlayerByName(whom) : nullptr;
        if (!one || !person || one == person || !IsTestPerson(one) || !IsTestPerson(person))
        {
            handler->SendSysMessage("Two stand-ins are needed.");
            return true;
        }
        float const x = person->GetPositionX() + 2.0f, y = person->GetPositionY() + 2.0f, z = person->GetPositionZ();
        KeepThere(one, x, y, z);
        if (PveManager::LandAt(one, person->GetMap(), x, y, z + 0.3f) != PveManager::SceneLanding::Done)
            handler->SendSysMessage("It cannot be put there.");
        for (Adventure& a : g_adventures)
            if (a.Person == person->GetGUID().GetCounter() && !a.Over && !IsCompany(a, one->GetGUID()))
            {
                a.With.push_back(one->GetGUID());
                if (a.Quest)
                    GiveQuest(a, a.Quest, MarksFor(a, a.Quest));
                handler->PSendSysMessage("%s is in it with %s.", one->GetName().c_str(), person->GetName().c_str());
                return true;
            }
        handler->PSendSysMessage("%s is beside %s.", one->GetName().c_str(), person->GetName().c_str());
        return true;
    }

    // .tales wear <bot> <item>      - a bot puts something on, whatever it had on there
    // .tales wear <bot> health <percent>
    static bool HandleWear(ChatHandler* handler, std::string who, std::string what, Optional<uint32> percent)
    {
        Player* person = normalizePlayerName(who) ? ObjectAccessor::FindPlayerByName(who) : nullptr;
        if (!person || !(IsTestPerson(person) || IsWorldBot(person)))
        {
            handler->SendSysMessage("No such bot.");
            return true;
        }
        if (what == "health")
        {
            person->SetHealth(std::max<uint32>(1, person->CountPctFromMaxHealth(int32(percent.value_or(100)))));
            handler->PSendSysMessage("%s has %u health.", person->GetName().c_str(), person->GetHealth());
            return true;
        }
        uint32 const entry = uint32(std::atoi(what.c_str()));
        uint16 dest = 0;
        InventoryResult const result = person->CanEquipNewItem(NULL_SLOT, dest, entry, true);
        if (result != EQUIP_ERR_OK)
        {
            handler->PSendSysMessage("It cannot: %u.", uint32(result));
            return true;
        }
        if (person->GetItemByPos(dest))
            person->DestroyItem(INVENTORY_SLOT_BAG_0, uint8(dest & 255), true);
        Item const* item = person->EquipNewItem(dest, entry, true);
        handler->PSendSysMessage("%s wears %s in slot %u.", person->GetName().c_str(), item ? item->GetTemplate()->Name1.c_str() : "nothing", uint32(dest & 255));
        return true;
    }

    // .tales story <person>                       - how far they are with the adventures
    // .tales story <person> next                  - whatever comes next comes now
    // .tales story <person> forget                - as if there had never been one
    // .tales story <person> click [object]        - a stand-in uses what is lying about
    // .tales story <person> down                  - a stand-in lies down, or gets up
    // .tales story <person> go [which]            - a stand-in is suddenly 240 yards from where it happens, or there
    // .tales story <person> abandon               - they throw the quest out of their log
    // .tales story <person> choices <bits>        - what they have done so far
    // .tales story <person> <adventure> <stage>   - straight to that chapter
    static bool HandleStory(ChatHandler* handler, std::string who, Optional<std::string> what, Optional<uint32> number)
    {
        Player* person = normalizePlayerName(who) ? ObjectAccessor::FindPlayerByName(who) : nullptr;
        if (!person || !IsPerson(person))
        {
            handler->SendSysMessage("No such person.");
            return true;
        }
        uint32 const low = person->GetGUID().GetCounter();
        Adventure* current = nullptr;
        for (Adventure& a : g_adventures)
            if (a.Person == low && !a.Over)
                current = &a;
        if (!what)
        {
            for (Adventure const& a : g_adventures)
                if (a.Person == low)
                    handler->PSendSysMessage("  %s: stage %u, quest %u (%s), choices %u, %s%s", Tales::KeyOf(a.What), uint32(a.Stage), a.Quest,
                        !a.Quest ? "-" : person->GetQuestStatus(a.Quest) == QUEST_STATUS_COMPLETE ? "complete" : person->GetQuestStatus(a.Quest) == QUEST_STATUS_INCOMPLETE ? "in the log" : "NOT in the log",
                        a.Choices, a.Over ? "over" : a.NotBefore > GameTime::GetGameTime() ? Trinity::StringFormat("goes on in {} min", (a.NotBefore - GameTime::GetGameTime()) / MINUTE + 1).c_str() : "due",
                        a.With.empty() ? "" : ", with company");
            for (Scene const& scene : g_scenes)
                if (scene.Person == person->GetGUID() && IsAdventure(scene.What))
                    handler->PSendSysMessage("  tale %u: phase %u, sitting at %u, %u things lying about%s.", scene.Id, uint32(scene.Now), uint32(scene.Pass), uint32(scene.Props.size()), scene.Closing ? ", nearly over" : "");
            return true;
        }
        if (*what == "forget")
        {
            for (Scene& scene : g_scenes)
                if (scene.Person == person->GetGUID() && IsAdventure(scene.What))
                    End(scene, true, "forgotten");
            for (Adventure& a : g_adventures)
                if (a.Person == low)
                    DropQuest(a);
            g_adventures.remove_if([low](Adventure const& a) { return a.Person == low; });
            if (IsTestPerson(person))
            {
                g_chapters.erase(low);
                // And nothing was given for it, or the next one to be tried would give nothing.
                for (uint32 const piece : { OddGear::FACE, OddGear::RING, OddGear::OAR, OddGear::OAR_FOLDED, OddGear::HAND, OddGear::CHEESE, OddGear::CHEESE_END })
                    person->DestroyItemCount(piece, 10, true);
            }
            else
                CharacterDatabase.PExecute("DELETE FROM character_tales_adventure WHERE person = {}", low);
            handler->SendSysMessage("None of it happened.");
            return true;
        }
        if (Tale const tale = Tales::FromKey(*what); IsAdventure(tale))
        {
            for (Scene& scene : g_scenes)
                if (scene.Person == person->GetGUID() && IsAdventure(scene.What))
                    End(scene, true, "another chapter");
            Adventure* a = AdventureOf(person->GetGUID(), tale);
            if (!a)
            {
                a = &g_adventures.emplace_back();
                a->Person = low;
                a->What = tale;
                a->Testing = IsTestPerson(person);
                if (tale == Tale::Witness)
                    a->Choices = urand(1, 3);
            }
            DropQuest(*a);
            a->Over = false;
            a->MapId = person->GetMapId();
            a->Sites.clear();
            if (!FindSites(person, 4, 230.0f, 600.0f, 120.0f, a->Sites))
                handler->PSendSysMessage("Only %u places here.", uint32(a->Sites.size()));
            if (a->Sites.empty())
                return true;
            if (tale != Tale::Witness)
                a->Sites.resize(4, a->Sites[0]);
            a->Stage = uint8(number.value_or(1));
            a->NotBefore = 0;
            a->NextTry = 0;
            if (uint32 const quest = QuestAt(*a))
                GiveQuest(*a, quest, MarksFor(*a, quest));
            SaveStory(*a);
            handler->PSendSysMessage("%s: stage %u of %s.", person->GetName().c_str(), uint32(a->Stage), Tales::KeyOf(tale));
            return true;
        }
        if (!current)
        {
            handler->SendSysMessage("They are in the middle of none.");
            return true;
        }
        if (*what == "next")
        {
            current->NotBefore = 0;
            current->NextTry = 0;
            handler->SendSysMessage("It is due.");
            return true;
        }
        if (*what == "abandon")
        {
            if (current->Quest)
                TakeQuest(person, current->Quest);
            handler->SendSysMessage("Out of the log with it.");
            return true;
        }
        if (*what == "choices")
        {
            current->Choices = number.value_or(current->Choices);
            handler->PSendSysMessage("Choices: %u.", current->Choices);
            return true;
        }
        if (!IsTestPerson(person))
        {
            handler->SendSysMessage("Only a stand-in does that on command.");
            return true;
        }
        if (*what == "down")
        {
            person->SetStandState(person->IsStandState() ? UNIT_STAND_STATE_SIT : UNIT_STAND_STATE_STAND);
            handler->SendSysMessage(person->IsStandState() ? "Up." : "Down.");
            return true;
        }
        if (*what == "go")
        {
            size_t const which = number ? *number % 10 : 0;
            uint32 const how = number ? *number / 10 : 0;
            bool const near = how == 1;
            if (which >= current->Sites.size())
                return false;
            Site const& site = current->Sites[which];
            float const yards = near ? 11.0f : how == 2 ? 70.0f : 255.0f, now = person->GetExactDist2d(site.X, site.Y);
            // Again: they have been walking about meanwhile, and are somewhere else by now.
            float const from = std::atan2(person->GetPositionY() - site.Y, person->GetPositionX() - site.X) + (!near && std::fabs(now - yards) < 15.0f ? frand(1.0f, 5.0f) : 0.0f);
            // On about the same level: nobody walks there over a mountain top.
            float x = site.X, y = site.Y, z = site.Z, best = 9999.0f;
            for (uint8 i = 0; i < (near ? 1 : 24) && best > 12.0f; ++i)
            {
                float const turn = from + (i % 2 ? 1.0f : -1.0f) * float((i + 1) / 2) * float(M_PI) / 12.0f;
                float const px = site.X + yards * std::cos(turn), py = site.Y + yards * std::sin(turn);
                float const pz = person->GetMap()->GetHeight(PHASEMASK_NORMAL, px, py, site.Z + (near ? 4.0f : 60.0f), true, 200.0f);
                if (float const off = std::fabs(pz - site.Z); pz > INVALID_HEIGHT && off < best && !person->GetMap()->IsInWater(PHASEMASK_NORMAL, px, py, pz))
                    x = px, y = py, z = pz, best = off;
            }
            person->NearTeleportTo(x, y, z + 0.3f, person->GetOrientation());
            KeepThere(person, x, y, z);
            handler->PSendSysMessage("%s is %.0f yards from it.", person->GetName().c_str(), yards);
            return true;
        }
        if (*what == "click")
        {
            for (Scene& scene : g_scenes)
                if (scene.Person == person->GetGUID() && IsAdventure(scene.What) && scene.Now != Phase::Done)
                    for (ObjectGuid const guid : scene.Props)
                        if (guid.GetEntry() < Prop::Rowboat && (!number || guid.GetEntry() == *number))
                        {
                            handler->PSendSysMessage("%s uses %u.", person->GetName().c_str(), guid.GetEntry());
                            StoryClicked(scene, person, guid.GetEntry(), guid);
                            return true;
                        }
            handler->SendSysMessage("Nothing there to use.");
            return true;
        }
        return false;
    }

    // .tales look <bot> - what it looks like, and whether that is its own face.
    static bool HandleLook(ChatHandler* handler, std::string who)
    {
        Player* bot = normalizePlayerName(who) ? ObjectAccessor::FindPlayerByName(who) : nullptr;
        if (!bot)
            return false;
        auto const look = g_looks.find(bot->GetGUID().GetRawValue());
        handler->PSendSysMessage("%s: emote %u, weapon %s, standing %u, stance flags %u; model %u (own %u), size %.2f, %s, %s%s, at %.1f %.1f %.1f, %s", bot->GetName().c_str(),
            bot->GetUInt32Value(UNIT_NPC_EMOTESTATE), !bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND) ||
                bot->GetUInt32Value(PLAYER_VISIBLE_ITEM_1_ENTRYID + EQUIPMENT_SLOT_MAINHAND * 2) ? "shown" : "MISSING",
            uint32(bot->GetStandState()), uint32(bot->GetByteValue(UNIT_FIELD_BYTES_1, 2)), bot->GetDisplayId(),
            bot->GetNativeDisplayId(), bot->GetObjectScale(), bot->IsVisible() ? "seen" : "hidden", bot->IsAlive() ? "alive" : "dead", bot->IsInCombat() ? " fighting" : "", bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(),
            look == g_looks.end() ? "itself" : look->second.ShedAt ? "in costume, its part over" : "in costume");
        handler->PSendSysMessage("  class %u%s, %u of %u health, after %s%s", uint32(bot->GetClass()), PvpCore::IsHealerSpec(bot) ? " (heals)" : "", bot->GetHealth(), bot->GetMaxHealth(),
            bot->GetVictim() ? bot->GetVictim()->GetName().c_str() : "nobody", bot->HasUnitState(UNIT_STATE_CONTROLLED) ? ", cannot move" : "");
        return true;
    }

    static bool HandleStop(ChatHandler* handler)
    {
        EndEverything("stopped by a GM");
        handler->SendSysMessage("Every tale is over.");
        return true;
    }
};

void AddSC_custom_tales()
{
    new custom_tales_world();
    new custom_tales_player();
    new custom_tales_unit();
    new custom_tales_commands();
    new item_tale_keepsake();
    RegisterGameObjectAI(go_tale_prop);
}
