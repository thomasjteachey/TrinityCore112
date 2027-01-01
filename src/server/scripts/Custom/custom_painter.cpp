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

// The painter. Somebody sets up an easel near a player who fights out there, waits for the next fight and draws it. A while
// later the picture hangs in an inn, framed, with the player's name under it, for everybody who comes in.
//
// The picture is what the realm saw at that moment: who it was, what they wore, how they stood, where, and what they were in
// the middle of (ArenaLive::Draw). The Mados client sets that up once more on a stage of its own and paints it over
// (WorldClient/InnPictures.cpp, OilPaint.cpp). To a client that cannot, the wall is bare. On the addon channel:
//   CCGAME     PICTURE:WALL:<count>                             what hangs near by; as many of these follow
//              PICTURE:HANG:<n, from 1>:<id>:<x>:<y>:<z>:<facing>:<width>:<name>:<title>
//              PICTURE:SKETCH:<id>:MAP:<map>:<ms>               the ms into the moment, when the picture is taken
//              PICTURE:SKETCH:<id>:LOOK|STAND|DEEDS|MOMENT:...  as in custom_arena_live.cpp, a LOOK for each
//              PICTURE:SKETCH:<id>:END
//   CCGAMEREQ  PICTURE:GET:<id>
//
// It gives nobody away: a picture hangs a quarter of an hour after the fight at the earliest. It hangs for good until the wall
// is full, and then the oldest makes room, and nobody sees that happen.
//
// Everything runs on the world thread. Off unless Centurion.Painter.Enable = 1; read on .reload config.

#include "custom_arena_live.h"
#include "custom_gossip.h"
#include "custom_troupe.h"
#include "../Playerbot/Pve/PlayerbotPveManager.h"
#include "Chat.h"
#include "ChatCommand.h"
#include "Configuration/Config.h"
#include "Creature.h"
#include "DatabaseEnv.h"
#include "DBCStores.h"
#include "GameObject.h"
#include "GameTime.h"
#include "Log.h"
#include "Map.h"
#include "MapManager.h"
#include "Miscellaneous/AddonRequestRoutes.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "Random.h"
#include "RBAC.h"
#include "ScriptMgr.h"
#include "StringConvert.h"
#include "StringFormat.h"
#include "Timer.h"
#include "VMapFactory.h"
#include "VMapManager2.h"
#include "WorldPacket.h"
#include "WorldSession.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <deque>
#include <list>
#include <unordered_map>

using namespace Trinity::ChatCommands;

namespace
{
    using playerbot::PveManager;

    // ---------------------------------------------------------------- the walls

    struct Spot
    {
        float X, Y, Z;                  // the middle of the canvas
        float Facing;                   // away from the wall
        float Width;
    };

    struct Inn
    {
        char const* Name;               // "the inn at ..."
        uint32 MapId;
        float X, Y, Z;                  // the innkeeper
        std::vector<Spot> Spots;
    };

    // Found with .painter walls and looked at in the client, one by one.
    std::vector<Inn> const INNS =
    {
#include "custom_painter_walls.inl"
    };

    constexpr float SEEN_YARDS = 90.0f;             // from the innkeeper: who is told what hangs there
    constexpr uint32 EASEL = 177287;                // Unfinished Painting
    constexpr uint32 HAT = 7720;                    // Whitemane's Chapeau
    constexpr float REACH_YARDS = 36.0f;            // he still makes out what goes on

    struct Config
    {
        bool Enabled = false;
        uint32 FirstMinutes = 12;
        uint32 MinMinutes = 45;
        uint32 MaxMinutes = 100;
        uint32 MaxAtOnce = 2;
        uint32 DriesMinutes = 15;
        uint32 PerPerson = 3;
    } _config;
    bool _ready = false;

    void LoadConfig()
    {
        auto const number = [](char const* name, int32 standard, int32 least) { return uint32(std::max(sConfigMgr->GetIntDefault(name, standard), least)); };
        _config.Enabled = sConfigMgr->GetBoolDefault("Centurion.Painter.Enable", false);
        _config.FirstMinutes = number("Centurion.Painter.FirstMinutes", 12, 0);
        _config.MinMinutes = number("Centurion.Painter.MinMinutes", 45, 1);
        _config.MaxMinutes = std::max(number("Centurion.Painter.MaxMinutes", 100, 1), _config.MinMinutes);
        _config.MaxAtOnce = number("Centurion.Painter.MaxAtOnce", 2, 0);
        _config.DriesMinutes = number("Centurion.Painter.DriesMinutes", 15, 15);
        _config.PerPerson = number("Centurion.Painter.PerPerson", 3, 1);
    }

    // ---------------------------------------------------------------- the words

    enum class Part : uint8
    {
        Arrive, Again, Bored, Begin, BeginPvp, GotBeast, GotPlayer, GotCast, GotDead, Farewell, Nothing, Struck
    };

    struct Words
    {
        Part What;
        char const* Text;
    };

    constexpr Words WORDS[] =
    {
        { Part::Arrive, "Don't mind me. Go on with what you were doing." },
        { Part::Arrive, "Good light. Good mud. Now all I need is somebody in trouble." },
        { Part::Arrive, "You've got the kind of face things happen to. I'll wait." },
        { Part::Arrive, "I'm looking for a {class} in the middle of something. Any something." },
        { Part::Arrive, "No, no, don't pose. Everybody always poses. Just go and get bitten." },
        { Part::Again, "{name}! I've still got some of your green left." },
        { Part::Again, "You again. I had your ears wrong last time. Turn round?" },
        { Part::Again, "They liked the last one. Somebody threw a mug at it, but they'd thrown mugs at all of them." },
        { Part::Bored, "I've done the sky. I could do with somebody under it." },
        { Part::Bored, "Could you be angry at something? It needn't be large." },
        { Part::Bored, "That's the third bush I've drawn. They're getting better. I'm not." },
        { Part::Bored, "I once waited two days for a duel. They made friends." },
        { Part::Begin, "Yes! Hold that!\nNo, don't hold it, you'll be eaten!" },
        { Part::Begin, "There! That's it! Left a bit, both of you!" },
        { Part::Begin, "Chin up! Not yours, the {foe}'s!" },
        { Part::Begin, "Oh, that's good. Slower! I've only got the one hand!" },
        { Part::BeginPvp, "Two of them! Oh, that's twice the boots. Keep going!" },
        { Part::BeginPvp, "Don't stop on my account! Turn to the light, whoever's winning!" },
        { Part::BeginPvp, "Nobody die until I've done the hands!" },
        { Part::GotBeast, "Got you. The {foe} blinked, but I can see to that." },
        { Part::GotBeast, "Done! I've given the {foe} your eyes. It seemed fair." },
        { Part::GotBeast, "That's you. That's the {foe}. That's a fly, it was there when I started." },
        { Part::GotPlayer, "Got you both! I won't say which one came out better." },
        { Part::GotPlayer, "There. I've made you taller, {name}. I've made the other one further away." },
        { Part::GotCast, "Done! I've run out of yellow. You might have warned me about the lights." },
        { Part::GotCast, "Got it. What was that? No, don't tell me, I'll paint it as I saw it." },
        { Part::GotDead, "Perfect. Stay like that.\nYes. Very still. You're a natural." },
        { Part::GotDead, "Oh. Well, it's much easier to get the hands right now." },
        { Part::Farewell, "It wants a day to dry, and it won't get one. Look for it in the inn at {inn}." },
        { Part::Farewell, "I'll hang it at {inn}, where they've got a nail. Don't touch it, it smears." },
        { Part::Farewell, "You'll be in the inn at {inn}, near the draught. It's the best wall I could get." },
        { Part::Nothing, "Well. I've drawn a tree. Nobody ever hits a tree." },
        { Part::Nothing, "You're a very peaceful person, {name}. It's ruining me." },
        { Part::Nothing, "The light's gone. So is my sandwich. Another day." },
        { Part::Struck, "Yes! That face! Hold that face!" },
        { Part::Struck, "Ow! Wait! Do that again, but from the left!" },
    };

    char const* Pick(Part part)
    {
        static char const* last = "";
        uint32 count = 0;
        for (Words const& one : WORDS)
            count += one.What == part && one.Text != last;
        uint32 chosen = count ? urand(0, count - 1) : 0;
        for (Words const& one : WORDS)
            if (one.What == part && one.Text != last && !chosen--)
                return last = one.Text;
        return "";
    }

    enum class Scene : uint8 { Beast, Player, Cast, Dead, Painter };

    struct Title
    {
        Scene What;
        uint8 Class;                    // 0: any
        char const* Text;
    };

    constexpr Title TITLES[] =
    {
        { Scene::Beast, 0, "The {foe} Is on the Left" },
        { Scene::Beast, 0, "{Race} with {foe}" },
        { Scene::Beast, 0, "A Difference of Opinion" },
        { Scene::Beast, 0, "{name} Explains Something to a {foe}" },
        { Scene::Beast, 0, "Before Lunch" },
        { Scene::Beast, 0, "The {foe} Moved" },
        { Scene::Beast, 0, "Study of a Boot, with {foe}" },
        { Scene::Beast, 0, "It Started It" },
        { Scene::Beast, CLASS_HUNTER, "Please Do Not Feed the {foe}" },
        { Scene::Beast, CLASS_ROGUE, "Somebody Behind You" },
        { Scene::Beast, CLASS_DRUID, "Two Animals" },
        { Scene::Beast, CLASS_WARRIOR, "Argument, Large" },
        { Scene::Player, 0, "Old Friends" },
        { Scene::Player, 0, "Two People Who Should Talk" },
        { Scene::Player, 0, "Dance Lesson, Third Week" },
        { Scene::Player, 0, "{Race} and {foe}, Discussing the Bill" },
        { Scene::Player, 0, "One of Them Owes the Other Money" },
        { Scene::Player, 0, "The Other One Is Further Away" },
        { Scene::Cast, 0, "I Ran Out of Yellow" },
        { Scene::Cast, 0, "{Class} with Sleeves on Fire, Possibly" },
        { Scene::Cast, 0, "Hands, Mostly" },
        { Scene::Cast, CLASS_MAGE, "Unseasonal Weather" },
        { Scene::Cast, CLASS_WARLOCK, "Somebody's Nephew" },
        { Scene::Cast, CLASS_PRIEST, "A Strongly Worded Prayer" },
        { Scene::Cast, CLASS_SHAMAN, "Weather, Made by Hand" },
        { Scene::Cast, CLASS_DRUID, "The Garden Has Had Enough" },
        { Scene::Dead, 0, "Still Life with {foe}" },
        { Scene::Dead, 0, "{Race}, Resting" },
        { Scene::Dead, 0, "The Model Was Very Patient" },
        { Scene::Painter, 0, "The Critic" },
        { Scene::Painter, 0, "Self-Portrait, from Below" },
    };

    std::string Lower(std::string text)
    {
        std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        return text;
    }

    void Put(std::string& text, char const* token, std::string const& value)
    {
        for (size_t at = text.find(token); at != std::string::npos; at = text.find(token, at + value.size()))
        {
            text.replace(at, std::strlen(token), value);
            if (!value.empty() && std::strchr("aeiouAEIOU", value[0]) && at >= 2 && text[at - 1] == ' ' && (text[at - 2] == 'a' || text[at - 2] == 'A')
                && (at == 2 || !std::isalpha(static_cast<unsigned char>(text[at - 3]))))
                text.insert(at++ - 1, 1, 'n');
        }
    }

    std::string FoeName(Unit const* foe)
    {
        if (Player const* player = foe->ToPlayer())
        {
            char const* race = GetRaceName(player->GetRace(), LOCALE_enUS);
            return Lower(race ? race : "stranger");
        }
        return foe->GetName();
    }

    std::string Fill(std::string text, Player const* person, std::string const& foe, std::string const& inn)
    {
        char const* race = GetRaceName(person->GetRace(), LOCALE_enUS);
        char const* kind = GetClassName(person->GetClass(), LOCALE_enUS);
        Put(text, "{name}", person->GetName());
        Put(text, "{Race}", race ? race : "Stranger");
        Put(text, "{class}", Lower(kind ? kind : "stranger"));
        Put(text, "{Class}", kind ? kind : "Stranger");
        Put(text, "{foe}", foe);
        Put(text, "{inn}", inn);
        return text;
    }

    // ---------------------------------------------------------------- the pictures

    struct Picture
    {
        uint32 Id = 0;
        uint32 Person = 0;
        std::string Name;
        std::string Title;
        uint32 Painter = 0;
        time_t Made = 0;
        time_t Dry = 0;
        int32 Inn = -1;                 // into INNS
        int32 Spot = -1;                // -1: it does not hang yet
        uint32 MapId = 0;
        ArenaLive::Still What;
    };

    std::deque<Picture> _pictures;      // by age
    uint32 _nextPicture = 1;
    std::vector<uint32> _versions(INNS.size(), 1);

    struct Visitor
    {
        int32 Inn = -1;
        uint32 Version = 0;
        uint32 Asked = 0;
    };
    std::unordered_map<uint64, Visitor> _visitors;

    int32 InnCalled(std::string const& name)
    {
        for (size_t i = 0; i < INNS.size(); ++i)
            if (name == INNS[i].Name)
                return int32(i);
        return -1;
    }

    std::string Joined(std::vector<std::string> const& lines)
    {
        std::string all;
        for (std::string const& line : lines)
            all += (all.empty() ? "" : "\n") + line;
        return all;
    }

    void Save(Picture const& picture)
    {
        std::string name = picture.Name, title = picture.Title, looks = Joined(picture.What.Looks), stand = picture.What.Stand, deeds = picture.What.Deeds, moment = picture.What.Moment;
        std::string inn = picture.Inn >= 0 ? INNS[picture.Inn].Name : "";
        for (std::string* text : { &name, &title, &looks, &stand, &deeds, &moment, &inn })
            CharacterDatabase.EscapeString(*text);
        CharacterDatabase.PExecute("REPLACE INTO painter_picture (id, person, name, title, painter, made, dry, inn, spot, map, after_ms, looks, stand, deeds, moment) "
            "VALUES ({}, {}, '{}', '{}', {}, {}, {}, '{}', {}, {}, {}, '{}', '{}', '{}', '{}')", picture.Id, picture.Person, name, title, picture.Painter, uint32(picture.Made),
            uint32(picture.Dry), inn, picture.Spot, picture.MapId, picture.What.After, looks, stand, deeds, moment);
    }

    void Load()
    {
        if (_ready || !_config.Enabled)
            return;

        CharacterDatabase.DirectExecute("CREATE TABLE IF NOT EXISTS painter_picture ("
            "id INT UNSIGNED NOT NULL,"
            "person INT UNSIGNED NOT NULL,"
            "name VARCHAR(100) NOT NULL,"
            "title VARCHAR(100) NOT NULL,"
            "painter INT UNSIGNED NOT NULL,"
            "made INT UNSIGNED NOT NULL,"
            "dry INT UNSIGNED NOT NULL,"
            "inn VARCHAR(100) NOT NULL,"
            "spot INT NOT NULL DEFAULT -1,"
            "map INT UNSIGNED NOT NULL,"
            "after_ms INT UNSIGNED NOT NULL,"
            "looks TEXT NOT NULL,"
            "stand VARCHAR(255) NOT NULL,"
            "deeds TEXT NOT NULL,"
            "moment VARCHAR(255) NOT NULL,"
            "PRIMARY KEY (id)"
            ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4");
        QueryResult const table = CharacterDatabase.Query("SELECT COUNT(*) FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'painter_picture'");
        _ready = table && table->Fetch()[0].GetUInt64() == 1;
        if (!_ready)
        {
            TC_LOG_ERROR("scripts.troupe", "Painter: painter_picture is missing and could not be created; he stays at home.");
            return;
        }

        if (QueryResult result = CharacterDatabase.Query("SELECT id, person, name, title, painter, made, dry, inn, spot, map, after_ms, looks, stand, deeds, moment FROM painter_picture ORDER BY made, id"))
            do
            {
                Field* fields = result->Fetch();
                Picture picture;
                picture.Id = fields[0].GetUInt32();
                picture.Person = fields[1].GetUInt32();
                picture.Name = fields[2].GetString();
                picture.Title = fields[3].GetString();
                picture.Painter = fields[4].GetUInt32();
                picture.Made = time_t(fields[5].GetUInt32());
                picture.Dry = time_t(fields[6].GetUInt32());
                picture.Inn = InnCalled(fields[7].GetString());
                picture.Spot = fields[8].GetInt32();
                picture.MapId = fields[9].GetUInt32();
                picture.What.After = fields[10].GetUInt32();
                std::string const looks = fields[11].GetString();
                for (std::string_view one : Trinity::Tokenize(looks, '\n', false))
                    picture.What.Looks.emplace_back(one);
                picture.What.Stand = fields[12].GetString();
                picture.What.Deeds = fields[13].GetString();
                picture.What.Moment = fields[14].GetString();
                _nextPicture = std::max(_nextPicture, picture.Id + 1);
                // That inn has fewer nails than it had.
                if (picture.Inn >= 0 && picture.Spot < int32(INNS[picture.Inn].Spots.size()))
                    _pictures.push_back(std::move(picture));
            } while (result->NextRow());
        TC_LOG_INFO("scripts.troupe", "Painter: on, {} pictures, {} inns.", _pictures.size(), INNS.size());
    }

    void TakeDown(uint32 id)
    {
        auto const itr = std::find_if(_pictures.begin(), _pictures.end(), [id](Picture const& one) { return one.Id == id; });
        if (itr == _pictures.end())
            return;
        if (itr->Spot >= 0)
            ++_versions[itr->Inn];
        CharacterDatabase.PExecute("DELETE FROM painter_picture WHERE id = {}", id);
        _pictures.erase(itr);
    }

    // The nearest inn with a nail in its wall where this person would be let in.
    int32 InnFor(Player const* person)
    {
        int32 best = -1;
        float nearest = 0.0f;
        for (size_t i = 0; i < INNS.size(); ++i)
        {
            Inn const& inn = INNS[i];
            if (inn.Spots.empty() || inn.MapId != person->GetMapId())
                continue;
            // Whose it is the realm knows by its keeper.
            static std::vector<uint32> const factions = []
            {
                std::vector<uint32> found(INNS.size(), 0);
                for (auto const& [spawn, data] : sObjectMgr->GetAllCreatureData())
                    for (size_t n = 0; n < INNS.size(); ++n)
                        if (data.mapId == INNS[n].MapId && data.spawnPoint.GetExactDist(INNS[n].X, INNS[n].Y, INNS[n].Z) < 1.5f)
                            if (CreatureTemplate const* keeper = sObjectMgr->GetCreatureTemplate(data.id); keeper && (keeper->npcflag & UNIT_NPC_FLAG_INNKEEPER))
                                found[n] = keeper->faction;
                return found;
            }();
            FactionTemplateEntry const* keeper = sFactionTemplateStore.LookupEntry(factions[i]);
            if (!keeper || !person->GetFactionTemplateEntry() || keeper->IsHostileTo(*person->GetFactionTemplateEntry()))
                continue;
            float const away = person->GetExactDist2d(inn.X, inn.Y);
            if (best < 0 || away < nearest)
            {
                best = int32(i);
                nearest = away;
            }
        }
        return best;
    }

    Picture const& Keep(Player const* person, Unit const* foe, ArenaLive::Still&& still, Scene scene, ObjectGuid painter, int32 inn)
    {
        std::vector<Title const*> fit;
        for (Title const& title : TITLES)
            if (title.What == scene && (!title.Class || title.Class == person->GetClass()))
                // His own class says more than any.
                fit.insert(fit.end(), title.Class ? 3 : 1, &title);
        // Not one that hangs there.
        std::string const foeName = FoeName(foe);
        std::string title;
        for (uint32 tries = 0; tries < 8; ++tries)
        {
            title = Fill(fit[urand(0, uint32(fit.size()) - 1)]->Text, person, foeName, "");
            if (std::none_of(_pictures.begin(), _pictures.end(), [&title](Picture const& one) { return one.Title == title; }))
                break;
        }
        std::erase_if(title, [](char c) { return c == '|' || c == '\n'; });
        if (title.size() > 90)
            title.resize(90);

        Picture picture;
        picture.Id = _nextPicture++;
        picture.Person = person->GetGUID().GetCounter();
        picture.Name = person->GetName();
        picture.Title = title;
        picture.Painter = painter.GetCounter();
        picture.Made = GameTime::GetGameTime();
        picture.Dry = picture.Made + time_t(_config.DriesMinutes + urand(0, 10)) * MINUTE;
        picture.Inn = inn;
        picture.MapId = person->GetMapId();
        picture.What = std::move(still);
        Save(picture);
        TC_LOG_INFO("scripts.troupe", "Painter: picture {}, \"{}\", of {} for the inn at {}.", picture.Id, picture.Title, picture.Name, INNS[inn].Name);
        _pictures.push_back(std::move(picture));
        return _pictures.back();
    }

    bool AnybodyNear(Inn const& inn, float yards)
    {
        for (auto const& [guid, person] : ObjectAccessor::GetPlayers())
            if (person && person->IsInWorld() && person->GetMapId() == inn.MapId && person->GetExactDist(inn.X, inn.Y, inn.Z) < yards && (Troupe::IsPerson(person) || person->IsGameMaster()))
                return true;
        return false;
    }

    // What is dry goes on the wall, when nobody is there to see it come.
    void HangUp(bool now = false)
    {
        for (size_t n = 0; n < _pictures.size(); ++n)
        {
            Picture& picture = _pictures[n];
            if (picture.Spot >= 0 || (!now && GameTime::GetGameTime() < picture.Dry))
                continue;
            Inn const& inn = INNS[picture.Inn];
            if (inn.Spots.empty() || (!now && AnybodyNear(inn, SEEN_YARDS + 25.0f)))
                continue;

            std::vector<int32> free;
            for (int32 i = 0; i < int32(inn.Spots.size()); ++i)
                if (std::none_of(_pictures.begin(), _pictures.end(), [&](Picture const& one) { return one.Inn == picture.Inn && one.Spot == i; }))
                    free.push_back(i);
            uint32 oldest = 0;
            uint32 own = 0;
            uint32 ownOldest = 0;
            for (Picture const& one : _pictures)
                if (one.Spot >= 0)
                {
                    if (one.Inn == picture.Inn && !oldest)
                        oldest = one.Id;
                    if (one.Person == picture.Person && !own++)
                        ownOldest = one.Id;
                }
            int32 spot = free.empty() ? -1 : free[urand(0, uint32(free.size()) - 1)];
            uint32 const id = picture.Id;
            auto const spotOf = [&](uint32 which) { return std::find_if(_pictures.begin(), _pictures.end(), [which](Picture const& one) { return one.Id == which; })->Spot; };
            if (spot < 0)
            {
                spot = spotOf(oldest);
                TakeDown(oldest);
            }
            if (own >= _config.PerPerson && !(free.empty() && ownOldest == oldest))     // that one is down already
                TakeDown(ownOldest);
            auto const itr = std::find_if(_pictures.begin(), _pictures.end(), [id](Picture const& one) { return one.Id == id; });
            itr->Spot = spot;
            Save(*itr);
            ++_versions[itr->Inn];
            Gossip::Hung(itr->Person, INNS[itr->Inn].Name);
            TC_LOG_INFO("scripts.troupe", "Painter: picture {} hangs in the inn at {} now.", id, INNS[itr->Inn].Name);
            return;                     // one at a time; the deque is another one now
        }
    }

    // ---------------------------------------------------------------- what the client is told

    void SendLine(Player* player, std::string const& line)
    {
        WorldPacket data;
        ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER, LANG_ADDON, player->GetGUID(), player->GetGUID(), "CCGAME\tPICTURE:" + line, 0, player->GetName(), player->GetName());
        player->SendDirectMessage(&data);
    }

    void ShowWalls()
    {
        for (auto const& [guid, person] : ObjectAccessor::GetPlayers())
        {
            WorldSession const* session = person ? person->GetSession() : nullptr;
            if (!session || session->IsVirtualSession() || !person->IsInWorld())
                continue;

            int32 inn = -1;
            auto const visitor = _visitors.find(guid.GetRawValue());
            for (size_t i = 0; _config.Enabled && i < INNS.size(); ++i)
                if (INNS[i].MapId == person->GetMapId() && person->GetExactDist(INNS[i].X, INNS[i].Y, INNS[i].Z) < SEEN_YARDS + (visitor != _visitors.end() && visitor->second.Inn == int32(i) ? 20.0f : 0.0f))
                {
                    inn = int32(i);
                    break;
                }
            if (inn < 0 && visitor == _visitors.end())
                continue;

            Visitor& state = _visitors[guid.GetRawValue()];
            uint32 const version = inn >= 0 ? _versions[inn] : 0;
            if (state.Inn == inn && state.Version == version)
                continue;
            state.Inn = inn;
            state.Version = version;
            std::vector<Picture const*> here;
            for (Picture const& picture : _pictures)
                if (inn >= 0 && picture.Inn == inn && picture.Spot >= 0)
                    here.push_back(&picture);
            SendLine(person, Trinity::StringFormat("WALL:{}", here.size()));
            for (size_t i = 0; i < here.size(); ++i)
            {
                Spot const& spot = INNS[inn].Spots[here[i]->Spot];
                SendLine(person, Trinity::StringFormat("HANG:{}:{}:{:.3f}:{:.3f}:{:.3f}:{:.4f}:{:.2f}:{}:{}", i + 1, here[i]->Id, spot.X, spot.Y, spot.Z, spot.Facing, spot.Width,
                    here[i]->Name, here[i]->Title));
            }
            if (inn < 0)
                _visitors.erase(guid.GetRawValue());
        }
    }

    void HandleRequest(Player* sender, std::string_view argument)
    {
        auto const visitor = _visitors.find(sender->GetGUID().GetRawValue());
        if (!_config.Enabled || argument.substr(0, 4) != "GET:" || visitor == _visitors.end() || visitor->second.Inn < 0)
            return;
        uint32 const now = getMSTime();
        if (visitor->second.Asked && now - visitor->second.Asked < 300)
            return;
        visitor->second.Asked = std::max<uint32>(now, 1);
        Optional<uint32> const id = Trinity::StringTo<uint32>(argument.substr(4));
        for (Picture const& picture : _pictures)
        {
            if (!id || picture.Id != *id || picture.Spot < 0 || picture.Inn != visitor->second.Inn)
                continue;
            std::string const head = Trinity::StringFormat("SKETCH:{}:", picture.Id);
            SendLine(sender, Trinity::StringFormat("{}MAP:{}:{}", head, picture.MapId, picture.What.After));
            for (std::string const& looks : picture.What.Looks)
                SendLine(sender, head + "LOOK:" + looks);
            SendLine(sender, head + "STAND:" + picture.What.Stand);
            if (!picture.What.Deeds.empty())
                SendLine(sender, head + "DEEDS:" + picture.What.Deeds);
            if (!picture.What.Moment.empty())
                SendLine(sender, head + "MOMENT:" + picture.What.Moment);
            SendLine(sender, head + "END");
        }
    }

    // ---------------------------------------------------------------- at work

    enum class Stage : uint8 { Landing, Coming, Waiting, Drawing, Leaving, Done };

    struct Sitting
    {
        Stage Now = Stage::Landing;
        uint32 Since = 0;
        uint32 Came = 0;
        ObjectGuid Person;
        ObjectGuid Painter;
        std::string Name;
        int32 Inn = -1;
        ObjectGuid Easel;
        float X = 0.0f, Y = 0.0f, Z = 0.0f;
        uint32 Moved = 0;               // times he had to pack up and follow
        uint32 BoredAt = 0;
        uint32 FightSince = 0;
        bool Called = false;
        bool SawDeath = false;
        ObjectGuid Foe;
        std::deque<std::pair<uint32, std::string>> Says;        // at, what
    };

    struct PersonState
    {
        uint32 NextAt = 0;
        uint32 Fought = 0;
    };

    std::list<Sitting> _sittings;
    std::unordered_map<uint64, PersonState> _people;
    ObjectGuid _usual[2];               // the one who paints for either side

    void Enter(Sitting& sitting, Stage stage)
    {
        sitting.Now = stage;
        sitting.Since = getMSTime();
    }

    void Speak(Sitting& sitting, Part part, Player const* person, std::string const& foe = "", uint32 in = 0)
    {
        std::string const all = Fill(Pick(part), person, foe, INNS[sitting.Inn].Name);
        uint32 at = getMSTime() + in;
        if (!sitting.Says.empty())
            at = std::max(at, sitting.Says.back().first + 2500);
        for (std::string_view one : Trinity::Tokenize(all, '\n', false))
        {
            sitting.Says.emplace_back(at, std::string(one));
            at += 1400 + uint32(one.size()) * 40;
        }
    }

    void Dress(Player* bot, bool apply)
    {
        bot->SetUInt32Value(PLAYER_VISIBLE_ITEM_1_ENTRYID + EQUIPMENT_SLOT_HEAD * 2, HAT);
        if (apply)
            bot->RemoveFlag(PLAYER_FLAGS, PLAYER_FLAGS_HIDE_HELM);
        else
            bot->SetVisibleItemSlot(EQUIPMENT_SLOT_HEAD, bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_HEAD));
    }

    void PackUp(Sitting& sitting, Player* bot)
    {
        if (!bot)
            return;
        bot->SetUInt32Value(UNIT_NPC_EMOTESTATE, 0);
        if (GameObject* easel = sitting.Easel.IsEmpty() ? nullptr : ObjectAccessor::GetGameObject(*bot, sitting.Easel))
            easel->Delete();
        sitting.Easel.Clear();
    }

    void SetUp(Sitting& sitting, Player* bot, Player* person)
    {
        bot->SetStandState(UNIT_STAND_STATE_STAND);
        bot->SetFacingToObject(person);
        float const angle = bot->GetAbsoluteAngle(person);
        float const x = bot->GetPositionX() + std::cos(angle) * 1.25f;
        float const y = bot->GetPositionY() + std::sin(angle) * 1.25f;
        float const z = bot->GetMap()->GetHeight(bot->GetPhaseMask(), x, y, bot->GetPositionZ() + 1.0f);
        float const faces = Position::NormalizeOrientation(angle + float(M_PI));
        if (GameObject* easel = bot->SummonGameObject(EASEL, x, y, z > INVALID_HEIGHT && std::fabs(z - bot->GetPositionZ()) < 1.5f ? z : bot->GetPositionZ(), faces,
            QuaternionData::fromEulerAnglesZYX(faces, 0.0f, 0.0f), 12min))
        {
            easel->SetFlag(GO_FLAG_NOT_SELECTABLE);
            sitting.Easel = easel->GetGUID();
        }
        bot->SetUInt32Value(UNIT_NPC_EMOTESTATE, EMOTE_STATE_USE_STANDING);
    }

    void EndSitting(Sitting& sitting, char const* why, bool fights = false)
    {
        if (sitting.Now == Stage::Done)
            return;
        if (Player* bot = Troupe::Find(sitting.Painter))
        {
            PackUp(sitting, bot);
            Dress(bot, false);
        }
        Troupe::Return(sitting.Painter, fights);
        Enter(sitting, Stage::Done);
        TC_LOG_INFO("scripts.troupe", "Painter: {} goes on with their life: {}.", sitting.Name, why);
    }

    // Away from where everybody is.
    void WalkOff(Sitting& sitting, Player* bot, Player const* person)
    {
        PackUp(sitting, bot);
        float const angle = person && person->IsInMap(bot) ? person->GetAbsoluteAngle(bot) : bot->GetOrientation();
        float x = bot->GetPositionX() + std::cos(angle) * 60.0f;
        float y = bot->GetPositionY() + std::sin(angle) * 60.0f;
        float z = bot->GetPositionZ();
        bot->UpdateAllowedPositionZ(x, y, z);
        Troupe::Send(sitting.Painter, x, y, z, angle, true, 3.0f);
        Enter(sitting, Stage::Leaving);
    }

    // Whom somebody is fighting right here, or nullptr.
    Unit* FoeOf(Player* person)
    {
        if (!person->IsInCombat() || person->IsMounted())
            return nullptr;
        auto const good = [person](Unit const* one)
        {
            return one && one != person && one->IsAlive() && one->IsInMap(person) && one->IsWithinDist(person, 32.0f) && one->IsVisible() && !one->IsTotem()
                && !(one->GetTypeId() == TYPEID_PLAYER && !Troupe::IsSeen(one->ToPlayer()));
        };
        if (Unit* victim = person->GetVictim(); good(victim))
            return victim;
        for (Unit* attacker : person->getAttackers())
            if (good(attacker))
                return attacker;
        return nullptr;
    }

    bool IsCasting(Player const* person)
    {
        return person->GetCurrentSpell(CURRENT_GENERIC_SPELL) || person->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
    }

    Picture const* TryToDraw(Sitting& sitting, Player* bot, Player* person, Unit* foe, Scene scene)
    {
        ArenaLive::Still still;
        if (!ArenaLive::Draw(person, foe, bot->GetPosition(), still))
            return nullptr;
        Picture const& picture = Keep(person, foe, std::move(still), scene, sitting.Painter, sitting.Inn);
        _usual[bot->GetTeamId() == TEAM_HORDE ? 1 : 0] = sitting.Painter;
        return &picture;
    }

    // False: nothing to see, he goes on waiting.
    bool Watch(Sitting& sitting, Player* bot, Player* person)
    {
        uint32 const now = getMSTime();
        if (!person->IsInMap(bot) || !bot->IsWithinDist(person, REACH_YARDS) || !Troupe::IsSeen(person) || !bot->IsWithinLOSInMap(person))
            return false;

        Unit* foe = FoeOf(person);
        if (!foe && !person->IsAlive() && sitting.FightSince && !sitting.SawDeath)
        {
            sitting.SawDeath = true;
            if (Unit* killer = ObjectAccessor::GetUnit(*person, sitting.Foe); killer && killer->IsAlive() && killer->IsWithinDist(person, 30.0f)
                && TryToDraw(sitting, bot, person, killer, Scene::Dead))
            {
                sitting.Says.clear();
                Speak(sitting, Part::GotDead, person, FoeName(killer), 1500);
                Speak(sitting, Part::Farewell, person, "", 6000);
                Enter(sitting, Stage::Drawing);
                return true;
            }
        }
        if (!foe || !person->IsAlive())
            return false;

        if (!sitting.FightSince)
            sitting.FightSince = now;
        sitting.Foe = foe->GetGUID();
        bool const against = foe->GetTypeId() == TYPEID_PLAYER;
        if (!sitting.Called && now - sitting.FightSince > 700)
        {
            sitting.Called = true;
            sitting.Says.clear();
            Speak(sitting, against ? Part::BeginPvp : Part::Begin, person, FoeName(foe));
        }
        // He takes his time, unless it will be over sooner.
        bool const late = person->GetHealthPct() < 45.0f || foe->GetHealthPct() < 45.0f;
        bool const casts = IsCasting(person);
        if (now - sitting.FightSince < (late ? 1200u : 3200u) || (!casts && !person->IsWithinMeleeRange(foe)))
            return true;
        if (!TryToDraw(sitting, bot, person, foe, casts ? Scene::Cast : against ? Scene::Player : Scene::Beast))
            return true;

        Speak(sitting, casts ? Part::GotCast : against ? Part::GotPlayer : Part::GotBeast, person, FoeName(foe), 3500);
        Speak(sitting, Part::Farewell, person, "", 9000);
        Enter(sitting, Stage::Drawing);
        return true;
    }

    void Run(Sitting& sitting)
    {
        uint32 const now = getMSTime();
        uint32 const passed = now - sitting.Since;
        Player* bot = Troupe::Find(sitting.Painter);
        Player* person = Troupe::Find(sitting.Person);

        // Everybody is a critic.
        if (bot && bot->IsAlive() && bot->IsInCombat() && sitting.Now != Stage::Leaving)
        {
            Player* critic = nullptr;
            for (Unit* attacker : bot->getAttackers())
                if (Player* player = attacker->GetCharmerOrOwnerPlayerOrPlayerItself(); player && Troupe::IsPerson(player) && player->IsInMap(bot) && Troupe::IsSeen(player))
                    critic = player;
            if (critic && sitting.Now != Stage::Drawing && sitting.Inn >= 0)
            {
                Troupe::Say(bot, Pick(Part::Struck));
                TryToDraw(sitting, bot, critic, bot, Scene::Painter);
            }
            EndSitting(sitting, "somebody struck them", true);
            return;
        }
        if (!Troupe::IsWell(sitting.Painter))
        {
            EndSitting(sitting, "they are gone or in a fight", true);
            return;
        }
        if (!bot || !person)
        {
            if (passed > 60 * IN_MILLISECONDS || (bot && sitting.Now != Stage::Landing))
                EndSitting(sitting, "nobody is there any more");
            return;
        }

        while (!sitting.Says.empty() && int32(now - sitting.Says.front().first) >= 0)
        {
            Troupe::Say(bot, sitting.Says.front().second);
            sitting.Says.pop_front();
        }

        switch (sitting.Now)
        {
            case Stage::Landing:
            {
                PveManager::SceneLanding const landing = PveManager::LandSceneCast({ bot }, person);
                if (landing == PveManager::SceneLanding::Done)
                {
                    Dress(bot, true);
                    Enter(sitting, Stage::Coming);
                    sitting.X = 0.0f;
                }
                else if (landing != PveManager::SceneLanding::Retry && passed > 12 * IN_MILLISECONDS)
                    EndSitting(sitting, "no way there");
                break;
            }
            case Stage::Coming:
            {
                if (passed > 2 * MINUTE * IN_MILLISECONDS || !person->IsInMap(bot) || bot->GetExactDist2d(person) > 320.0f)
                {
                    EndSitting(sitting, "they never caught up");
                    break;
                }
                // A place at the edge of it all, and another when that one is far from it by now.
                if (sitting.X == 0.0f || person->GetExactDist2d(sitting.X, sitting.Y) > 30.0f)
                {
                    float x, y, z;
                    if (PveManager::FindSceneSpot(person, 15.0f, person->GetAbsoluteAngle(bot), x, y, z) == PveManager::SceneLanding::Done)
                    {
                        sitting.X = x;
                        sitting.Y = y;
                        sitting.Z = z;
                        Troupe::Send(sitting.Painter, x, y, z, person->GetAbsoluteAngle(x, y) + float(M_PI), false, 1.5f);
                    }
                }
                bool const there = sitting.X != 0.0f && bot->GetExactDist2d(sitting.X, sitting.Y) < 2.5f && !bot->isMoving();
                // It is going on already: from here, then.
                bool const now_ = FoeOf(person) && bot->IsWithinDist(person, 26.0f) && bot->IsWithinLOSInMap(person);
                if (!there && !now_)
                    break;
                if (!there)
                    Troupe::Send(sitting.Painter, bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), bot->GetAbsoluteAngle(person), false, 2.0f);
                sitting.X = bot->GetPositionX();
                sitting.Y = bot->GetPositionY();
                sitting.Z = bot->GetPositionZ();
                SetUp(sitting, bot, person);
                if (!sitting.Came)
                {
                    sitting.Came = now;
                    bool const knows = std::any_of(_pictures.begin(), _pictures.end(), [&](Picture const& one) { return one.Person == person->GetGUID().GetCounter() && one.Painter == sitting.Painter.GetCounter(); });
                    if (!now_)
                        Speak(sitting, knows ? Part::Again : Part::Arrive, person, "", 1500);
                }
                sitting.BoredAt = now + urand(55, 80) * IN_MILLISECONDS;
                Enter(sitting, Stage::Waiting);
                break;
            }
            case Stage::Waiting:
            {
                if (Watch(sitting, bot, person))
                    break;
                if (!person->IsInCombat() && person->IsAlive())
                {
                    sitting.FightSince = 0;
                    sitting.Called = false;
                }
                if (now - sitting.Came > 6 * MINUTE * IN_MILLISECONDS)
                {
                    if (bot->IsWithinDist(person, 40.0f))
                        Speak(sitting, Part::Nothing, person);
                    WalkOff(sitting, bot, person);
                    break;
                }
                // They have gone on: after them, a few times.
                if (!person->IsInMap(bot) || bot->GetExactDist2d(person) > 200.0f || (bot->GetExactDist2d(person) > REACH_YARDS && sitting.Moved >= 4))
                {
                    WalkOff(sitting, bot, person);
                    break;
                }
                if (bot->GetExactDist2d(person) > REACH_YARDS || (passed > 8000 && !bot->IsWithinLOSInMap(person)))
                {
                    if (person->isMoving())
                        break;
                    ++sitting.Moved;
                    PackUp(sitting, bot);
                    sitting.X = 0.0f;
                    Enter(sitting, Stage::Coming);
                    break;
                }
                if (!bot->HasInArc(0.6f, person))
                    bot->SetFacingToObject(person);
                if (int32(now - sitting.BoredAt) >= 0 && !person->IsInCombat())
                {
                    Speak(sitting, Part::Bored, person);
                    sitting.BoredAt = now + urand(70, 110) * IN_MILLISECONDS;
                }
                break;
            }
            case Stage::Drawing:
                // The last strokes, and what there is to say about it.
                if (sitting.Says.empty() && passed > 6 * IN_MILLISECONDS)
                    WalkOff(sitting, bot, person);
                else if (passed > 40 * IN_MILLISECONDS)
                    WalkOff(sitting, bot, person);
                break;
            case Stage::Leaving:
                if (sitting.Says.empty() && (passed > 25 * IN_MILLISECONDS || !PveManager::AnyPersonWithin(bot, 60.0f)))
                    EndSitting(sitting, "the picture is done, or there is none");
                break;
            default:
                break;
        }
    }

    bool Arrange(Player* person, std::string* why = nullptr)
    {
        auto const no = [why](char const* reason)
        {
            if (why)
                *why = reason;
            return false;
        };
        int32 const inn = InnFor(person);
        if (inn < 0)
            return no("no inn there has a wall for it");
        std::vector<ObjectGuid> const cast = Troupe::Borrow(person, 1, 1, _usual[person->GetTeamId() == TEAM_HORDE ? 1 : 0]);
        if (cast.empty())
            return no("there is no bot to be had");
        Sitting sitting;
        sitting.Person = person->GetGUID();
        sitting.Painter = cast[0];
        sitting.Name = Troupe::Find(cast[0])->GetName();
        sitting.Inn = inn;
        sitting.Since = getMSTime();
        _sittings.push_back(std::move(sitting));
        TC_LOG_INFO("scripts.troupe", "Painter: {} is sent to paint {}.", _sittings.back().Name, person->GetName());
        return true;
    }

    void Direct()
    {
        uint32 const now = getMSTime();
        for (auto const& [guid, person] : ObjectAccessor::GetPlayers())
        {
            if (!Troupe::IsAtEase(person))
                continue;
            PersonState& state = _people[guid.GetRawValue()];
            if (person->IsInCombat() && !person->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_RESTING))
                state.Fought = std::max<uint32>(now, 1);
            if (!state.NextAt)
                state.NextAt = now + _config.FirstMinutes * MINUTE * IN_MILLISECONDS + urand(1, 90) * IN_MILLISECONDS;
            if (int32(now - state.NextAt) < 0 || _sittings.size() >= _config.MaxAtOnce)
                continue;
            // Somebody who is at it out there, and will be again in a minute.
            if (!state.Fought || now - state.Fought > 75 * IN_MILLISECONDS || person->IsMounted() || !person->IsOutdoors() || person->IsInWater() || !Troupe::IsSeen(person)
                || person->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_RESTING) || Troupe::TaleNear(person, 120.0f))
                continue;
            if (std::any_of(_sittings.begin(), _sittings.end(), [me = person](Sitting const& one) { Player const* other = Troupe::Find(one.Person); return other && other->IsInMap(me) && other->GetExactDist2d(me) < 250.0f; }))
                continue;
            state.NextAt = now + (Arrange(person) ? urand(_config.MinMinutes, _config.MaxMinutes) : 5) * MINUTE * IN_MILLISECONDS;
        }
    }

    void EndEverything(char const* why)
    {
        for (Sitting& sitting : _sittings)
            EndSitting(sitting, why);
        _sittings.clear();
    }

    // ---------------------------------------------------------------- where a picture could hang

    bool Hit(uint32 map, float x, float y, float z, float angle, float yards, float& away)
    {
        float hx, hy, hz;
        if (!VMAP::VMapFactory::createOrGetVMapManager()->getObjectHitPos(map, x, y, z, x + std::cos(angle) * yards, y + std::sin(angle) * yards, z, hx, hy, hz, 0.0f))
            return false;
        away = std::hypot(hx - x, hy - y);
        return true;
    }

    // Flat, bare as far as the realm knows, and with the room in front of it that one needs to look at it.
    std::vector<Spot> WallsOf(Map* map, Position const& keeper)
    {
        struct Found
        {
            Spot Where;
            float Rank;
        };
        std::vector<Found> found;
        uint32 const id = map->GetId();
        map->LoadGrid(keeper.GetPositionX(), keeper.GetPositionY());
        for (int32 i = -5; i <= 5; ++i)
            for (int32 j = -5; j <= 5; ++j)
            {
                float const ox = keeper.GetPositionX() + i * 2.0f;
                float const oy = keeper.GetPositionY() + j * 2.0f;
                float const floor = map->GetHeight(PHASEMASK_NORMAL, ox, oy, keeper.GetPositionZ() + 1.5f, true, 4.0f);
                if (floor <= INVALID_HEIGHT || std::fabs(floor - keeper.GetPositionZ()) > 0.8f || !map->isInLineOfSight(keeper.GetPositionX(), keeper.GetPositionY(), keeper.GetPositionZ() + 1.7f,
                    ox, oy, floor + 1.7f, PHASEMASK_NORMAL, LINEOFSIGHT_ALL_CHECKS, VMAP::ModelIgnoreFlags::Nothing))
                    continue;
                float const z = floor + 2.1f;
                for (int32 step = 0; step < 72; ++step)
                {
                    float const angle = step * float(M_PI) / 36.0f;
                    float const sx = -std::sin(angle), sy = std::cos(angle);
                    float left = 0.0f, middle = 0.0f, right = 0.0f;
                    if (!Hit(id, ox, oy, z, angle, 9.0f, middle) || middle < 2.2f || !Hit(id, ox - sx * 0.6f, oy - sy * 0.6f, z, angle, 9.0f, left)
                        || !Hit(id, ox + sx * 0.6f, oy + sy * 0.6f, z, angle, 9.0f, right))
                        continue;
                    float const slope = (right - left) / 1.2f;
                    if (std::fabs(slope) > 0.06f)
                        continue;
                    // Straight at the wall, from two yards in front of it.
                    float const into = angle - std::atan(slope);
                    float const wx = ox + std::cos(angle) * middle, wy = oy + std::sin(angle) * middle;
                    float const fx = wx - std::cos(into) * 2.0f, fy = wy - std::sin(into) * 2.0f;
                    float const nx = -std::sin(into), ny = std::cos(into);
                    bool flat = true;
                    for (float across = -1.05f; flat && across <= 1.06f; across += 0.35f)
                        for (float up = -1.2f; flat && up <= 0.86f; up += 0.34f)
                        {
                            float away = 0.0f;
                            flat = Hit(id, fx + nx * across, fy + ny * across, z + up, into, 3.0f, away) && std::fabs(away - 2.0f) < 0.05f;
                        }
                    if (!flat)
                        continue;
                    Spot const spot = { wx, wy, z, Position::NormalizeOrientation(into + float(M_PI)), 1.6f };
                    float const rank = keeper.GetExactDist2d(wx, wy);
                    auto const same = std::find_if(found.begin(), found.end(), [&](Found const& one) { return std::hypot(one.Where.X - wx, one.Where.Y - wy) < 2.6f && std::fabs(one.Where.Z - z) < 2.0f; });
                    if (same == found.end())
                        found.push_back({ spot, rank });
                }
            }
        std::sort(found.begin(), found.end(), [](Found const& a, Found const& b) { return a.Rank < b.Rank; });
        std::vector<Spot> spots;
        for (Found const& one : found)
            if (spots.size() < 12)
                spots.push_back(one.Where);
        return spots;
    }
}

class custom_painter_world : public WorldScript
{
public:
    custom_painter_world() : WorldScript("custom_painter_world") { }

    void OnConfigLoad(bool reload) override
    {
        LoadConfig();
        if (reload)
            Load();
    }

    void OnStartup() override
    {
        Load();
    }

    void OnUpdate(uint32 diff) override
    {
        if (!_ready)
            return;
        _tick += diff;
        _slow += diff;
        if (_tick < 250)
            return;
        _tick = 0;

        if (!_config.Enabled)
            EndEverything("switched off");
        for (Sitting& sitting : _sittings)
            Run(sitting);
        _sittings.remove_if([](Sitting const& one) { return one.Now == Stage::Done; });

        if (_slow >= 1000)
        {
            _slow = 0;
            ShowWalls();
            if (_config.Enabled && ++_seconds % 5 == 0)
            {
                Direct();
                HangUp();
            }
        }
    }

private:
    uint32 _tick = 0;
    uint32 _slow = 0;
    uint32 _seconds = 0;
};

class custom_painter_player : public PlayerScript
{
public:
    custom_painter_player() : PlayerScript("custom_painter_player") { }

    // The client has forgotten what hangs where.
    void OnLogin(Player* player, bool /*firstLogin*/) override
    {
        _visitors.erase(player->GetGUID().GetRawValue());
    }

    void OnLogout(Player* player) override
    {
        _visitors.erase(player->GetGUID().GetRawValue());
    }

    void OnMapChanged(Player* player) override
    {
        if (!player->GetSession()->IsVirtualSession())
            _visitors.erase(player->GetGUID().GetRawValue());
    }
};

class custom_painter_commands : public CommandScript
{
public:
    custom_painter_commands() : CommandScript("custom_painter_commands") { }

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable painter =
        {
            { "status", HandleStatus, rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "now",    HandleNow,    rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "draw",   HandleDraw,   rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "hang",   HandleHang,   rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "remove", HandleRemove, rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "walls",  HandleWalls,  rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
        };
        static ChatCommandTable commands = { { "painter", painter } };
        return commands;
    }

    static bool HandleStatus(ChatHandler* handler)
    {
        handler->PSendSysMessage("The painter is %s; %zu pictures, %zu inns.", _config.Enabled && _ready ? "on" : "off", _pictures.size(), INNS.size());
        static char const* const STAGES[] = { "landing", "coming", "waiting", "drawing", "leaving", "done" };
        for (Sitting const& sitting : _sittings)
        {
            handler->PSendSysMessage("  %s: %s for %u s", sitting.Name.c_str(), STAGES[size_t(sitting.Now)], (getMSTime() - sitting.Since) / IN_MILLISECONDS);
            if (Player const* bot = Troupe::Find(sitting.Painter))
                handler->PSendSysMessage("    at %.1f %.1f %.1f %u %.2f", bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), bot->GetMapId(), bot->GetOrientation());
        }
        for (auto itr = _pictures.rbegin(); itr != _pictures.rend() && itr - _pictures.rbegin() < 15; ++itr)
            handler->PSendSysMessage("  %u: %s, \"%s\", %s, %s", itr->Id, itr->Name.c_str(), itr->Title.c_str(), INNS[itr->Inn].Name, itr->Spot >= 0 ? "hangs" : "not dry");
        return true;
    }

    // .painter now <player> - he comes, whatever they are doing.
    static bool HandleNow(ChatHandler* handler, std::string who)
    {
        Player* person = ObjectAccessor::FindConnectedPlayerByName(who);
        std::string why = "Nobody of that name is online, or the painter is off.";
        bool const begun = _ready && person && person->IsInWorld() && Arrange(person, &why);
        handler->PSendSysMessage("%s", begun ? "He is on his way." : why.c_str());
        return true;
    }

    // .painter draw <player> - a picture of what they fight now, with nobody there to paint it.
    static bool HandleDraw(ChatHandler* handler, std::string who)
    {
        Player* person = ObjectAccessor::FindConnectedPlayerByName(who);
        Unit* foe = person && person->IsInWorld() ? FoeOf(person) : nullptr;
        int32 const inn = person ? InnFor(person) : -1;
        ArenaLive::Still still;
        if (!_ready || !foe || inn < 0 || !ArenaLive::Draw(person, foe, Position(person->GetPositionX() + 10.0f, person->GetPositionY(), person->GetPositionZ()), still))
        {
            handler->SendSysMessage("They are not fighting, there is no inn for it, or nothing to be seen.");
            return true;
        }
        Scene const scene = IsCasting(person) ? Scene::Cast : foe->GetTypeId() == TYPEID_PLAYER ? Scene::Player : Scene::Beast;
        Picture const& picture = Keep(person, foe, std::move(still), scene, ObjectGuid::Empty, inn);
        handler->PSendSysMessage("Picture %u, \"%s\", for %s.", picture.Id, picture.Title.c_str(), INNS[inn].Name);
        return true;
    }

    // .painter hang - one that waits goes on the wall now, whoever sees it.
    static bool HandleHang(ChatHandler* handler)
    {
        HangUp(true);
        handler->SendSysMessage("Done.");
        return true;
    }

    static bool HandleRemove(ChatHandler* handler, uint32 id)
    {
        TakeDown(id);
        handler->SendSysMessage("Done.");
        return true;
    }

    // .painter walls <part of the innkeeper's name> - lines for custom_painter_walls.inl. An inn takes a while: on a test realm only.
    static bool HandleWalls(ChatHandler* handler, std::string part)
    {
        for (auto const& [spawn, data] : sObjectMgr->GetAllCreatureData())
        {
            CreatureTemplate const* keeper = data.mapId <= 1 ? sObjectMgr->GetCreatureTemplate(data.id) : nullptr;
            if (!keeper || !(keeper->npcflag & UNIT_NPC_FLAG_INNKEEPER) || keeper->Name.find(part) == std::string::npos)
                continue;
            Map* map = sMapMgr->CreateBaseMap(data.mapId);
            std::vector<Spot> const spots = WallsOf(map, data.spawnPoint);
            AreaTableEntry const* area = sAreaTableStore.LookupEntry(map->GetAreaId(PHASEMASK_NORMAL, data.spawnPoint));
            handler->PSendSysMessage("inn|%s|%s|%u|%.1f|%.1f|%.1f|%zu", area ? area->AreaName[LOCALE_enUS] : "?", keeper->Name.c_str(), data.mapId, data.spawnPoint.GetPositionX(),
                data.spawnPoint.GetPositionY(), data.spawnPoint.GetPositionZ(), spots.size());
            for (Spot const& spot : spots)
                handler->PSendSysMessage("  { %.2ff, %.2ff, %.2ff, %.4ff, %.1ff },", spot.X, spot.Y, spot.Z, spot.Facing, spot.Width);
        }
        return true;
    }
};

void AddSC_custom_painter()
{
    AddonRequestRoutes::Register("PICTURE", &HandleRequest);
    new custom_painter_world();
    new custom_painter_player();
    new custom_painter_commands();
}
