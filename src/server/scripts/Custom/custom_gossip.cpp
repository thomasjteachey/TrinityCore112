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

// Tavern gossip, see custom_gossip.h; the words are in custom_gossip_lines.cpp.
//
// The map threads only leave notes (Leave). The world thread turns them into stories, and every five seconds looks for
// somebody who has one coming: whoever rides up to an inn finds the two sitting there, and to whoever sits in one already they
// come in by the door. They talk when somebody is near enough to hear it, and go on with their lives a while after.

#include "custom_gossip.h"
#include "custom_bounty_board.h"
#include "custom_troupe.h"
#include "../Playerbot/Pve/PlayerbotPveManager.h"
#include "Battleground.h"
#include "Chat.h"
#include "ChatCommand.h"
#include "Configuration/Config.h"
#include "Creature.h"
#include "DatabaseEnv.h"
#include "DBCStores.h"
#include "GameObject.h"
#include "GameTime.h"
#include "Item.h"
#include "Language.h"
#include "Log.h"
#include "Map.h"
#include "MapManager.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "Random.h"
#include "RBAC.h"
#include "ScriptMgr.h"
#include "StringFormat.h"
#include "Timer.h"
#include "World.h"
#include "WorldSession.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <deque>
#include <list>
#include <map>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace
{
    using Gossip::Kind;
    using Gossip::Part;
    using playerbot::PveManager;

    constexpr float HEARD_YARDS = 14.0f;
    constexpr float GONE_YARDS = 40.0f;
    constexpr time_t KEPT = 14 * DAY;
    constexpr size_t KEPT_EACH = 30;                    // of one character

    struct Config
    {
        std::atomic<bool> Enabled = false;
        uint32 FirstMinutes = 4;
        uint32 MinMinutes = 25;
        uint32 MaxMinutes = 50;
        uint32 OldMinutes = 20;                         // a story has to be
        uint32 MaxAtOnce = 3;
    } _config;
    bool _ready = false;                                // the tables are there and read

    void LoadConfig()
    {
        _config.Enabled = sConfigMgr->GetBoolDefault("Centurion.Gossip.Enable", false);
        _config.FirstMinutes = uint32(std::max(sConfigMgr->GetIntDefault("Centurion.Gossip.FirstMinutes", 4), 0));
        _config.MinMinutes = uint32(std::max(sConfigMgr->GetIntDefault("Centurion.Gossip.MinMinutes", 25), 1));
        _config.MaxMinutes = std::max(uint32(std::max(sConfigMgr->GetIntDefault("Centurion.Gossip.MaxMinutes", 50), 1)), _config.MinMinutes);
        _config.OldMinutes = uint32(std::max(sConfigMgr->GetIntDefault("Centurion.Gossip.OldMinutes", 20), 15));
        _config.MaxAtOnce = uint32(std::max(sConfigMgr->GetIntDefault("Centurion.Gossip.MaxAtOnce", 3), 0));
    }

    // ---------------------------------------------------------------- what happened

    struct Story
    {
        uint32 Id = 0;
        time_t At = 0;
        uint32 Person = 0;
        std::string Name;
        uint8 Race = 0;
        uint8 Class = 0;
        uint8 Gender = 0;
        Kind What = Kind::None;
        uint32 Zone = 0;
        std::string Other;              // as it stands in a sentence: "Gorrak", "a Defias Pillager", "Warsong Gulch"
        std::string Foe;                // what that is: "orc", "Defias Pillager"
        uint32 Number = 1;              // how often, how many, or which level
        std::string Weapon;
    };

    struct Note : Story
    {
        ObjectGuid OtherGuid;           // a player or a bot
        uint32 Entry = 0;               // or a creature
    };

    std::mutex _notesLock;
    std::vector<Note> _notes;

    std::deque<Story> _stories;
    uint32 _nextStory = 1;
    std::unordered_map<uint32, std::unordered_set<uint32>> _heard;      // stories by account

    std::string Lower(std::string text)
    {
        std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        return text;
    }

    std::string RaceOf(uint8 race)
    {
        char const* name = GetRaceName(race, LOCALE_enUS);
        return Lower(name ? name : "stranger");
    }

    std::string Article(std::string const& name)
    {
        return (std::strchr("aeiouAEIOU", name[0]) ? "an " : "a ") + name;
    }

    Note NoteOf(Player const* person, Kind what)
    {
        Note note;
        note.What = what;
        note.At = GameTime::GetGameTime();
        note.Person = person->GetGUID().GetCounter();
        note.Name = person->GetName();
        note.Race = person->GetRace();
        note.Class = person->GetClass();
        note.Gender = person->GetNativeGender();
        note.Zone = person->GetZoneId();
        Item const* weapon = person->GetWeaponForAttack(BASE_ATTACK);
        note.Weapon = weapon && weapon->GetTemplate() ? weapon->GetTemplate()->Name1 : "";
        return note;
    }

    void With(Note& note, Player const* other)
    {
        note.OtherGuid = other->GetGUID();
        note.Other = other->GetName();
        note.Foe = RaceOf(other->GetRace());
    }

    void Leave(Note&& note)
    {
        std::lock_guard<std::mutex> guard(_notesLock);
        if (_notes.size() < 500)
            _notes.push_back(std::move(note));
    }

    // Worth a word at all. Any thread.
    bool Counts(Player const* person)
    {
        return _config.Enabled && Troupe::IsPerson(person) && person->IsVisible();
    }

    bool InOpenWorld(Player const* player)
    {
        Map const* map = player->FindMap();
        return map && !map->IsBattlegroundOrArena() && !player->InBattleground();
    }

    // Whether there is one of it, and everybody knows the name.
    bool IsSomebody(uint32 entry)
    {
        CreatureTemplate const* kind = sObjectMgr->GetCreatureTemplate(entry);
        if (!kind || kind->type == CREATURE_TYPE_CRITTER)
            return false;
        if (kind->rank == CREATURE_ELITE_WORLDBOSS || kind->rank == CREATURE_ELITE_RARE || kind->rank == CREATURE_ELITE_RAREELITE)
            return true;
        uint32 count = 0;
        for (auto const& [spawn, data] : sObjectMgr->GetAllCreatureData())
            if (data.id == entry && ++count > 1)
                return false;
        return true;
    }

    void Save(Story const& story)
    {
        std::string name = story.Name, other = story.Other, foe = story.Foe, weapon = story.Weapon;
        for (std::string* text : { &name, &other, &foe, &weapon })
        {
            if (text->size() > 90)
                text->resize(90);
            CharacterDatabase.EscapeString(*text);
        }
        CharacterDatabase.PExecute("REPLACE INTO character_gossip (id, at, person, name, race, class, gender, kind, zone, other, foe, number, weapon) "
            "VALUES ({}, {}, {}, '{}', {}, {}, {}, {}, {}, '{}', '{}', {}, '{}')", story.Id, uint32(story.At), story.Person, name, uint32(story.Race), uint32(story.Class),
            uint32(story.Gender), uint32(story.What), story.Zone, other, foe, story.Number, weapon);
    }

    void Forget(std::deque<Story>::iterator itr)
    {
        CharacterDatabase.PExecute("DELETE FROM character_gossip WHERE id = {}", itr->Id);
        CharacterDatabase.PExecute("DELETE FROM character_gossip_heard WHERE story = {}", itr->Id);
        for (auto& [account, stories] : _heard)
            stories.erase(itr->Id);
        _stories.erase(itr);
    }

    void Add(Story story)
    {
        // The same again is the same story, and it grows. Somebody who does nothing but fight is not the only thing they talk of.
        size_t own = 0;
        for (Story& old : _stories)
        {
            if (old.Person != story.Person)
                continue;
            ++own;
            if (old.What != story.What || story.At - old.At > 2 * HOUR)
                continue;
            if (old.Other == story.Other && (story.What == Kind::Slew || story.What == Kind::SlainBy || story.What == Kind::Mauled))
            {
                ++old.Number;
                Save(old);
                return;
            }
            if (story.At - old.At < 40 * MINUTE)
                return;
        }

        if (own >= KEPT_EACH)
            Forget(std::find_if(_stories.begin(), _stories.end(), [&story](Story const& one) { return one.Person == story.Person; }));
        story.Id = _nextStory++;
        Save(story);
        _stories.push_back(std::move(story));
    }

    void ReadNotes()
    {
        std::vector<Note> notes;
        {
            std::lock_guard<std::mutex> guard(_notesLock);
            notes.swap(_notes);
        }
        for (Note& note : notes)
        {
            if (!note.OtherGuid.IsEmpty())
                if (Player const* other = ObjectAccessor::FindConnectedPlayer(note.OtherGuid); other && !Troupe::IsPerson(other))
                    note.Other = BountyBoard::NoticeName(other);
            if (note.Entry)
            {
                CreatureTemplate const* kind = sObjectMgr->GetCreatureTemplate(note.Entry);
                if (!kind || kind->Name.empty())
                    continue;
                note.Foe = kind->type == CREATURE_TYPE_CRITTER ? Lower(kind->Name) : kind->Name;
                note.Other = IsSomebody(note.Entry) ? note.Foe : Article(note.Foe);
            }
            if (note.Other.empty() && note.What != Kind::Fell && note.What != Kind::Drowned && note.What != Kind::Burned && note.What != Kind::Grew)
                continue;
            Add(static_cast<Story&>(note));
        }
    }

    void Load()
    {
        if (_ready || !_config.Enabled)
            return;

        CharacterDatabase.DirectExecute("CREATE TABLE IF NOT EXISTS character_gossip ("
            "id INT UNSIGNED NOT NULL,"
            "at INT UNSIGNED NOT NULL,"
            "person INT UNSIGNED NOT NULL,"
            "name VARCHAR(100) NOT NULL,"
            "race TINYINT UNSIGNED NOT NULL,"
            "class TINYINT UNSIGNED NOT NULL,"
            "gender TINYINT UNSIGNED NOT NULL,"
            "kind TINYINT UNSIGNED NOT NULL,"
            "zone INT UNSIGNED NOT NULL,"
            "other VARCHAR(100) NOT NULL DEFAULT '',"
            "foe VARCHAR(100) NOT NULL DEFAULT '',"
            "number INT UNSIGNED NOT NULL DEFAULT 1,"
            "weapon VARCHAR(100) NOT NULL DEFAULT '',"
            "PRIMARY KEY (id)"
            ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4");
        CharacterDatabase.DirectExecute("CREATE TABLE IF NOT EXISTS character_gossip_heard ("
            "account INT UNSIGNED NOT NULL,"
            "story INT UNSIGNED NOT NULL,"
            "PRIMARY KEY (account, story)"
            ") ENGINE=InnoDB");
        QueryResult const tables = CharacterDatabase.Query("SELECT COUNT(*) FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() "
            "AND TABLE_NAME IN ('character_gossip', 'character_gossip_heard')");
        _ready = tables && tables->Fetch()[0].GetUInt64() == 2;
        if (!_ready)
        {
            TC_LOG_ERROR("scripts.troupe", "Gossip: character_gossip or character_gossip_heard is missing and could not be created; the gossip is OFF.");
            return;
        }

        CharacterDatabase.DirectPExecute("DELETE FROM character_gossip WHERE at < {}", uint32(GameTime::GetGameTime() - KEPT));
        CharacterDatabase.DirectExecute("DELETE h FROM character_gossip_heard h LEFT JOIN character_gossip g ON g.id = h.story WHERE g.id IS NULL");
        if (QueryResult result = CharacterDatabase.Query("SELECT id, at, person, name, race, class, gender, kind, zone, other, foe, number, weapon FROM character_gossip ORDER BY at, id"))
            do
            {
                Field* fields = result->Fetch();
                Story story;
                story.Id = fields[0].GetUInt32();
                story.At = time_t(fields[1].GetUInt32());
                story.Person = fields[2].GetUInt32();
                story.Name = fields[3].GetString();
                story.Race = fields[4].GetUInt8();
                story.Class = fields[5].GetUInt8();
                story.Gender = fields[6].GetUInt8();
                story.What = fields[7].GetUInt8() < uint8(Kind::Max) ? Kind(fields[7].GetUInt8()) : Kind::None;
                story.Zone = fields[8].GetUInt32();
                story.Other = fields[9].GetString();
                story.Foe = fields[10].GetString();
                story.Number = fields[11].GetUInt32();
                story.Weapon = fields[12].GetString();
                _nextStory = std::max(_nextStory, story.Id + 1);
                if (story.What != Kind::None)
                    _stories.push_back(std::move(story));
            } while (result->NextRow());
        if (QueryResult result = CharacterDatabase.Query("SELECT account, story FROM character_gossip_heard"))
            do
                _heard[result->Fetch()[0].GetUInt32()].insert(result->Fetch()[1].GetUInt32());
            while (result->NextRow());
        TC_LOG_INFO("scripts.troupe", "Gossip: on, {} stories.", _stories.size());
    }

    // ---------------------------------------------------------------- the words

    std::string Word(uint32 number)
    {
        static char const* const SMALL[] = { "no", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten", "eleven", "twelve", "thirteen",
            "fourteen", "fifteen", "sixteen", "seventeen", "eighteen", "nineteen" };
        static char const* const TENS[] = { "", "", "twenty", "thirty", "forty", "fifty", "sixty", "seventy", "eighty", "ninety" };
        if (number < 20)
            return SMALL[number];
        if (number < 100)
            return std::string(TENS[number / 10]) + (number % 10 ? "-" + std::string(SMALL[number % 10]) : "");
        return "a hundred";
    }

    std::string Times(uint32 number)
    {
        return number <= 1 ? "once" : number == 2 ? "twice" : Word(number) + " times";
    }

    std::string Many(std::string const& one)
    {
        auto const ends = [&one](std::string_view tail) { return one.size() > tail.size() && one.compare(one.size() - tail.size(), tail.size(), tail) == 0; };
        if (one == "undead" || one == "draenei" || one == "tauren" || ends("s") || ends("sheep") || ends("fish"))
            return one;
        if (ends("man"))
            return one.substr(0, one.size() - 3) + "men";
        if (ends("elf") || ends("wolf") || ends("dwarf"))
            return one.substr(0, one.size() - 1) + "ves";
        if (ends("ch") || ends("x") || ends("sh"))
            return one + "es";
        if (ends("y") && !std::strchr("aeiou", one[one.size() - 2]))
            return one.substr(0, one.size() - 1) + "ies";
        return one + "s";
    }

    // As somebody who was not listening would have it.
    std::string Misname(std::string const& name)
    {
        std::string wrong = Lower(name);
        std::vector<size_t> vowels;
        for (size_t i = 0; i < wrong.size(); ++i)
            if (std::strchr("aeiouy", wrong[i]))
                vowels.push_back(i);
        if (!vowels.empty())
        {
            size_t const at = vowels[urand(0, uint32(vowels.size()) - 1)];
            char const was = wrong[at];
            while (wrong[at] == was)
                wrong[at] = "aeiou"[urand(0, 4)];
        }
        static std::pair<char, char> const LIKE[] = { { 'b', 'p' }, { 'd', 't' }, { 'g', 'k' }, { 'p', 'b' }, { 't', 'd' }, { 'k', 'g' }, { 'm', 'n' }, { 'n', 'm' },
            { 'v', 'f' }, { 'f', 'v' }, { 's', 'z' }, { 'z', 's' }, { 'l', 'r' }, { 'r', 'l' } };
        for (auto const& [from, to] : LIKE)
            if (wrong[0] == from)
            {
                wrong[0] = to;
                break;
            }
        if (static_cast<unsigned char>(wrong[0]) < 128)
            wrong[0] = char(std::toupper(wrong[0]));
        return wrong;
    }

    template <size_t Size>
    char const* AnyOf(char const* const (&of)[Size])
    {
        return of[urand(0, Size - 1)];
    }

    void Put(std::string& text, char const* token, std::string const& value)
    {
        for (size_t at = text.find(token); at != std::string::npos; at = text.find(token, at + value.size()))
        {
            text.replace(at, std::strlen(token), value);
            bool const begins = !at || text[at - 1] == '\n'
                || (at >= 2 && text[at - 1] == ' ' && (text[at - 2] == '!' || text[at - 2] == '?' || (text[at - 2] == '.' && (at < 3 || text[at - 3] != '.'))));
            if (begins && at < text.size() && static_cast<unsigned char>(text[at]) < 128)
                text[at] = char(std::toupper(text[at]));
            // "a" before the name of something: "an orc".
            if (!value.empty() && std::strchr("aeiouAEIOU", value[0]) && at >= 2 && text[at - 1] == ' ' && (text[at - 2] == 'a' || text[at - 2] == 'A')
                && (at == 2 || !std::isalpha(static_cast<unsigned char>(text[at - 3]))))
                text.insert(at++ - 1, 1, 'n');
        }
    }

    // One telling: what was made up stays the same from its first line to its last.
    struct Telling
    {
        std::vector<std::pair<char const*, std::string>> Tokens;

        Telling(Story const& story, std::string const& me, std::string const& you)
        {
            static char const* const WRONG_FOES[] = { "gnome", "murloc", "ogre", "goblin", "kobold", "very large boar", "gnoll", "bear in a hat" };
            static char const* const WRONG_WEAPONS[] = { "a ladle", "a soup bone", "the leg of a chair", "a borrowed shovel", "a fish", "a wet rope", "somebody else's sword" };
            static char const* const SOMEWHERE[] = { "out on the road", "a good way from here", "out in the wilds", "not a day's ride from here" };

            // Nobody is told where somebody is.
            Player const* subject = ObjectAccessor::FindConnectedPlayer(ObjectGuid::Create<HighGuid::Player>(story.Person));
            bool const hides = !story.Zone || (subject && (!subject->IsInWorld() || subject->GetZoneId() == story.Zone));
            bool const she = story.Gender == GENDER_FEMALE;
            bool const level = story.What == Kind::Grew;
            uint32 const real = std::max<uint32>(story.Number, 1);
            std::string wrongFoe = AnyOf(WRONG_FOES);
            while (wrongFoe == story.Foe)
                wrongFoe = AnyOf(WRONG_FOES);

            Tokens = {
                { "{where}", hides ? AnyOf(SOMEWHERE) : "in " + BountyBoard::ZoneName(story.Zone) },
                { "{weapon}", (she ? "her " : "his ") + (story.Weapon.empty() ? std::string("bare hands") : story.Weapon) },
                { "{wrongweapon}", AnyOf(WRONG_WEAPONS) },
                { "{name}", story.Name },
                { "{misname}", Misname(story.Name) },
                { "{race}", RaceOf(story.Race) },
                { "{class}", Lower(GetClassName(story.Class, LOCALE_enUS) ? GetClassName(story.Class, LOCALE_enUS) : "traveller") },
                { "{other}", story.Other },
                { "{foe}", story.Foe },
                { "{foes}", Many(story.Foe.empty() ? "stranger" : story.Foe) },
                { "{wrongfoe}", wrongFoe },
                { "{times}", Times(real) },
                { "{n}", Word(real) },
                { "{many}", Word(level ? real + urand(3, 9) : real + urand(3, 10)) },
                { "{level}", Word(real) },
                { "{match}", story.Other },
                { "{blows}", Word(story.Number) + (story.Number == 1 ? " killing blow" : " killing blows") },
                { "{inn}", "the inn at " + story.Other },
                { "{he}", she ? "she" : "he" },
                { "{him}", she ? "her" : "him" },
                { "{his}", she ? "her" : "his" },
                { "{himself}", she ? "herself" : "himself" },
                { "{me}", me },
                { "{you}", you },
            };
        }

        std::string Fill(std::string text) const
        {
            for (auto const& [token, value] : Tokens)
                if (text.find('{') != std::string::npos)
                    Put(text, token, value);
            return text;
        }
    };

    // ---------------------------------------------------------------- one conversation

    enum class Deed : uint8 { None, Rise, Strike, Fall, Up, Sit, Drink, Look, Ask, Laugh, Point };

    struct Beat
    {
        uint8 Who = 0;                  // the one who tells it, or the other one
        Deed What = Deed::None;
        std::string Text;
    };

    struct Script
    {
        std::vector<Beat> Beats;
        std::vector<Beat> Yes, No, Nothing;     // behind Ask, as it is answered
    };

    enum class Shape : uint8 { Dispute, Witness, Bet, Toast, Play, Misheard, Caught, More, Verse, Max };
    constexpr char const* SHAPES[] = { "dispute", "witness", "bet", "toast", "play", "misheard", "caught", "more", "verse" };

    bool IsDeath(Kind kind)
    {
        return kind == Kind::SlainBy || kind == Kind::Mauled || kind == Kind::Fell || kind == Kind::Drowned || kind == Kind::Burned;
    }

    bool Fits(Shape shape, Kind kind, bool present)
    {
        switch (shape)
        {
            case Shape::Toast:      return IsDeath(kind);
            case Shape::Play:       return kind == Kind::Slew || kind == Kind::SlainBy || kind == Kind::Mauled || kind == Kind::DuelWon || kind == Kind::DuelLost
                || kind == Kind::Mokgora || kind == Kind::Giant || kind == Kind::Critter;
            case Shape::Caught:     return present;
            case Shape::More:       return kind == Kind::Slew || kind == Kind::SlainBy || kind == Kind::Mauled || kind == Kind::Critter || kind == Kind::Giant;
            default:                return true;
        }
    }

    Script Compose(Story const& story, Shape shape, bool present, std::string const& a, std::string const& b)
    {
        // {me} is whoever speaks.
        Telling const of[2] = { Telling(story, a, b), [&] { return Telling(story, b, a); }() };
        // What the second makes up has to be what the first made up.
        Telling second = of[0];
        for (auto& [token, value] : second.Tokens)
            if (!std::strcmp(token, "{me}"))
                value = b;
            else if (!std::strcmp(token, "{you}"))
                value = a;

        Script script;
        std::vector<Beat>* to = &script.Beats;
        auto const say = [&](uint8 who, char const* text, Deed deed = Deed::None)
        {
            std::string const all = (who ? second : of[0]).Fill(text);
            size_t from = 0;
            for (size_t at = 0; at != std::string::npos; from = at + 1)
            {
                at = all.find('\n', from);
                std::string part = all.substr(from, at == std::string::npos ? at : at - from);
                if (!part.empty() && static_cast<unsigned char>(part[0]) < 128)
                    part[0] = char(std::toupper(part[0]));
                to->push_back({ who, from ? Deed::None : deed, part.substr(0, 250) });
            }
        };
        auto const act = [&](uint8 who, Deed deed) { to->push_back({ who, deed, "" }); };
        auto const part = [&](uint8 who, Part which, Deed deed = Deed::None) { say(who, Gossip::Pick(which), deed); };

        std::vector<Gossip::Claim const*> claims = Gossip::ClaimsOf(story.What);
        std::erase_if(claims, [&](Gossip::Claim const* one)
        {
            return (shape == Shape::Bet && !one->Plain) || (shape == Shape::More && !std::strstr(one->Wrong, "{many}"))
                || (story.Number < 2 && std::strstr(one->Wrong, "{times}"));
        });
        if (claims.empty())
            claims = Gossip::ClaimsOf(story.What);
        if (claims.empty())
            return script;
        Gossip::Claim const& claim = *claims[urand(0, uint32(claims.size()) - 1)];
        auto const closer = [&] { part(1, present && roll_chance_i(75) ? Part::CloserPresent : Part::Closer, present ? Deed::Look : Deed::None); };

        switch (shape)
        {
            case Shape::Witness:
            {
                char const* const witness = Gossip::Pick(Part::Witness);
                say(0, witness);
                say(0, claim.Wrong);
                if (std::strstr(witness, "horse"))
                    say(1, "You haven't got a horse, you've never held a horse, and horses don't like you.");
                else
                    part(1, Part::Liar);
                say(1, claim.Right);
                say(0, claim.Back);
                if (present)
                    closer();
                break;
            }
            case Shape::Bet:
                say(0, claim.Wrong);
                say(1, claim.Right);
                part(0, Part::BetA);
                part(1, Part::BetB);
                if (present)
                {
                    part(0, Part::AskThem, Deed::Ask);
                    to = &script.Yes;
                    part(0, Part::TheySayYes, Deed::Laugh);
                    to = &script.No;
                    part(0, Part::TheySayNo);
                    part(1, Part::Closer);
                    to = &script.Nothing;
                    part(0, Part::TheySayNothing);
                }
                else
                    part(0, Part::NobodyToAsk);
                break;
            case Shape::Toast:
                part(0, Part::ToastA, Deed::Drink);
                part(1, Part::ToastB, Deed::Drink);
                part(0, Part::ToastC);
                say(0, claim.Wrong);
                say(1, claim.Right);
                say(0, claim.Back);
                if (present)
                    closer();
                break;
            case Shape::Play:
            {
                bool const wins = !IsDeath(story.What) && story.What != Kind::DuelLost;
                part(0, Part::CastA, Deed::Rise);
                part(1, Part::CastB, Deed::Rise);
                say(0, claim.Wrong, Deed::Strike);
                act(1, Deed::Strike);
                say(1, claim.Right);
                if (wins)
                {
                    act(0, Deed::Strike);
                    part(0, Part::CastFall);
                    act(1, Deed::Fall);
                    act(1, Deed::Up);
                    part(1, Part::CastUp);
                }
                else
                {
                    act(1, Deed::Strike);
                    act(0, Deed::Fall);
                    act(0, Deed::Up);
                    say(0, claim.Back);
                }
                act(0, Deed::Sit);
                act(1, Deed::Sit);
                break;
            }
            case Shape::Misheard:
                part(0, Part::MisnameA);
                part(1, Part::MisnameB);
                part(0, Part::MisnameC);
                say(1, "{name}.");
                say(0, "That's what I said.");
                say(0, claim.Wrong);
                say(1, claim.Right);
                say(0, claim.Back);
                if (present)
                    closer();
                break;
            case Shape::Caught:
                part(0, Part::Caught);
                part(1, Part::CaughtB, Deed::Look);
                say(0, "...they say {he}'s a lovely person. I was coming to that.");
                say(1, "You weren't.");
                say(0, claim.Wrong, Deed::Look);
                say(1, claim.Right);
                if (roll_chance_i(50))
                    say(0, claim.Back);
                break;
            case Shape::More:
            {
                say(0, claim.Wrong);
                say(1, claim.Right);
                // What the second says in jest the first takes up.
                Story grown = story;
                grown.Number = urand(21, 39);
                Telling const jest(grown, "", "");
                to->push_back({ 1, Deed::None, jest.Fill(Gossip::Pick(Part::MoreB)) });
                to->push_back({ 0, Deed::None, jest.Fill("{n}. And one of them had wings.") });
                part(1, Part::MoreEnd);
                break;
            }
            case Shape::Verse:
                part(0, IsDeath(story.What) || story.What == Kind::DuelLost ? Part::VerseLost
                    : story.What == Kind::Slew || story.What == Kind::Giant || story.What == Kind::Critter || story.What == Kind::Mokgora ? Part::VerseWon : Part::VerseOther);
                part(1, Part::VerseB);
                part(0, Part::VerseA);
                say(0, claim.Wrong);
                say(1, claim.Right);
                say(0, claim.Back);
                if (present)
                    closer();
                break;
            default:
                if (roll_chance_i(60))
                    part(0, Part::Opener);
                say(0, claim.Wrong);
                say(1, claim.Right);
                say(0, claim.Back);
                closer();
                break;
        }
        return script;
    }

    std::map<uint32, std::deque<Shape>> _told;      // the last shapes an account heard

    Shape ShapeFor(uint32 account, Kind kind, bool present)
    {
        std::deque<Shape>& told = _told[account];
        std::vector<Shape> fit;
        for (uint8 i = 0; i < uint8(Shape::Max); ++i)
            if (Fits(Shape(i), kind, present) && std::find(told.begin(), told.end(), Shape(i)) == told.end())
                fit.push_back(Shape(i));
        Shape const shape = fit.empty() ? Shape::Dispute : fit[urand(0, uint32(fit.size()) - 1)];
        told.push_back(shape);
        if (told.size() > 4)
            told.pop_front();
        return shape;
    }

    // ---------------------------------------------------------------- the inns

    struct Seat
    {
        uint32 Chair = 0;               // its entry; 0: standing
        Position At;
    };

    struct Inn
    {
        uint32 MapId = 0;
        Position Keeper;
        uint32 Faction = 0;
        std::vector<Seat> Chairs;
    };

    std::vector<Inn> const& Inns()
    {
        static std::vector<Inn> const inns = []
        {
            std::vector<Inn> found;
            for (auto const& [spawn, data] : sObjectMgr->GetAllCreatureData())
            {
                CreatureTemplate const* keeper = data.mapId <= 1 ? sObjectMgr->GetCreatureTemplate(data.id) : nullptr;
                if (keeper && (keeper->npcflag & UNIT_NPC_FLAG_INNKEEPER))
                    found.push_back({ data.mapId, data.spawnPoint, keeper->faction, {} });
            }
            for (auto const& [spawn, data] : sObjectMgr->GetAllGameObjectData())
            {
                if (data.mapId > 1)
                    continue;
                for (Inn& inn : found)
                    if (inn.MapId == data.mapId && inn.Keeper.GetExactDist2d(data.spawnPoint) < 18.0f && std::fabs(inn.Keeper.GetPositionZ() - data.spawnPoint.GetPositionZ()) < 6.0f)
                        if (GameObjectTemplate const* chair = sObjectMgr->GetGameObjectTemplate(data.id); chair && chair->type == GAMEOBJECT_TYPE_CHAIR)
                            inn.Chairs.push_back({ data.id, data.spawnPoint });
            }
            return found;
        }();
        return inns;
    }

    bool IsWelcome(Inn const& inn, Player const* person)
    {
        FactionTemplateEntry const* keeper = sFactionTemplateStore.LookupEntry(inn.Faction);
        FactionTemplateEntry const* guest = person->GetFactionTemplateEntry();
        return keeper && guest && !keeper->IsHostileTo(*guest);
    }

    bool Taken(Map const* map, Position const& at)
    {
        for (auto const& reference : map->GetPlayers())
            if (Player const* other = reference.GetSource(); other && other->IsInWorld() && other->GetExactDist(at) < 1.2f)
                return true;
        return false;
    }

    // Two places next to each other: chairs, or where there are none somewhere to stand. `person`, when somebody is in there
    // already, has to see them.
    bool FindSeats(Inn const& inn, Map* map, Player* person, Seat (&seats)[2])
    {
        auto const sees = [&](Position const& at)
        {
            if (Taken(map, at))
                return false;
            if (!person)
                return true;
            float const away = person->GetExactDist(at);
            return away > 2.5f && away < HEARD_YARDS - 1.0f && person->IsWithinLOS(at.GetPositionX(), at.GetPositionY(), at.GetPositionZ() + 1.4f);
        };

        std::vector<std::pair<Seat const*, Seat const*>> pairs;
        for (size_t i = 0; i < inn.Chairs.size(); ++i)
            for (size_t j = 0; j < inn.Chairs.size(); ++j)
                if (float const gap = inn.Chairs[i].At.GetExactDist(inn.Chairs[j].At); i != j && gap > 0.9f && gap < 4.2f
                    && map->isInLineOfSight(inn.Chairs[i].At.GetPositionX(), inn.Chairs[i].At.GetPositionY(), inn.Chairs[i].At.GetPositionZ() + 1.4f,
                        inn.Chairs[j].At.GetPositionX(), inn.Chairs[j].At.GetPositionY(), inn.Chairs[j].At.GetPositionZ() + 1.4f, PHASEMASK_NORMAL, LINEOFSIGHT_ALL_CHECKS, VMAP::ModelIgnoreFlags::Nothing)
                    && sees(inn.Chairs[i].At) && sees(inn.Chairs[j].At))
                    pairs.emplace_back(&inn.Chairs[i], &inn.Chairs[j]);
        if (!pairs.empty())
        {
            auto const& [first, second] = pairs[urand(0, uint32(pairs.size()) - 1)];
            seats[0] = *first;
            seats[1] = *second;
            return true;
        }

        // In front of the innkeeper, or of whoever is there.
        Position const& middle = person ? person->GetPosition() : inn.Keeper;
        for (uint32 tries = 0; tries < 14; ++tries)
        {
            float const angle = middle.GetOrientation() + (tries % 2 ? 1.0f : -1.0f) * float((tries + 1) / 2) * 0.45f;
            float const away = frand(3.5f, 6.0f);
            Position at[2];
            bool good = true;
            for (uint8 i = 0; i < 2 && good; ++i)
            {
                float const x = middle.GetPositionX() + std::cos(angle) * away + std::cos(angle + float(M_PI_2)) * (i ? 0.9f : -0.9f);
                float const y = middle.GetPositionY() + std::sin(angle) * away + std::sin(angle + float(M_PI_2)) * (i ? 0.9f : -0.9f);
                float const z = map->GetHeight(PHASEMASK_NORMAL, x, y, middle.GetPositionZ() + 1.5f, true, 4.0f);
                at[i] = Position(x, y, z, angle + float(M_PI_2) * (i ? -1.0f : 1.0f));
                good = z > INVALID_HEIGHT && std::fabs(z - middle.GetPositionZ()) < 1.0f && map->isInLineOfSight(middle.GetPositionX(), middle.GetPositionY(), middle.GetPositionZ() + 1.5f,
                    x, y, z + 1.0f, PHASEMASK_NORMAL, LINEOFSIGHT_ALL_CHECKS, VMAP::ModelIgnoreFlags::Nothing) && sees(at[i]);
            }
            if (!good)
                continue;
            for (uint8 i = 0; i < 2; ++i)
                seats[i] = { 0, at[i] };
            return true;
        }
        return false;
    }

    // ---------------------------------------------------------------- two of them

    enum class Stage : uint8 { Landing, Coming, Waiting, Talking, Resting, Done };

    struct Talk
    {
        Stage Now = Stage::Landing;
        uint32 Since = 0;
        ObjectGuid Person;              // it was arranged for
        ObjectGuid Cast[2];
        std::string Names[2];
        Seat Seats[2];
        uint32 MapId = 0;
        bool Ahead = false;             // they are there before anybody comes
        bool Sits[2] = {};
        uint32 Rests = 0;               // ms
        uint32 Told = 0;                // stories
        uint32 IdleAt = 0;
        ObjectGuid Subject;
        Script Lines;
        size_t Next = 0;
        uint32 NextAt = 0;
        bool Asks = false;
        uint8 Answer = 0;               // 1 yes, 2 no
        uint32 Forced = 0;              // that story, for a test
    };

    struct PersonState
    {
        uint32 NextAt = 0;
        std::unordered_map<size_t, float> Away;     // to the inns near by, when it was last looked
    };

    std::list<Talk> _talks;
    std::unordered_map<uint64, PersonState> _people;
    std::atomic<bool> _asking = false;

    void Enter(Talk& talk, Stage stage)
    {
        talk.Now = stage;
        talk.Since = getMSTime();
    }

    void EndTalk(Talk& talk, char const* why, bool fights = false)
    {
        if (talk.Now == Stage::Done)
            return;
        for (ObjectGuid const& guid : talk.Cast)
            Troupe::Return(guid, fights);
        Enter(talk, Stage::Done);
        TC_LOG_INFO("scripts.troupe", "Gossip: {} and {} go on with their lives: {}.", talk.Names[0], talk.Names[1], why);
    }

    void SitDown(Talk& talk, uint8 who)
    {
        Player* bot = Troupe::Find(talk.Cast[who]);
        if (!bot || !talk.Seats[who].Chair || bot->isMoving())
            return;
        // Their own chair: the nearest may be the one the other sits on.
        std::list<GameObject*> chairs;
        bot->GetGameObjectListWithEntryInGrid(chairs, talk.Seats[who].Chair, 8.0f);
        for (GameObject* chair : chairs)
            if (chair->GetExactDist(talk.Seats[who].At) < 0.5f)
            {
                chair->Use(bot);
                talk.Sits[who] = bot->IsSitState();
                return;
            }
    }

    // Somebody near enough to hear it, and with nothing better to do.
    Player* Listener(Talk const& talk)
    {
        Player const* bot = Troupe::Find(talk.Cast[0]);
        if (!bot || !bot->FindMap())
            return nullptr;
        Player* nearest = nullptr;
        for (auto const& reference : bot->GetMap()->GetPlayers())
            if (Player* person = reference.GetSource(); person && Troupe::IsPerson(person) && person->IsInWorld() && person->IsAlive() && !person->IsInCombat()
                && bot->IsWithinDist(person, HEARD_YARDS) && bot->IsWithinLOSInMap(person) && (!nearest || bot->GetDistance(person) < bot->GetDistance(nearest)))
                nearest = person;
        return nearest;
    }

    // Who cannot be talked about now: staff at work, and whoever hides.
    bool IsOffLimits(Story const& story)
    {
        Player const* subject = ObjectAccessor::FindConnectedPlayer(ObjectGuid::Create<HighGuid::Player>(story.Person));
        return subject && (subject->IsGameMaster() || !subject->IsVisible());
    }

    Story const* StoryFor(uint32 account, ObjectGuid::LowType person)
    {
        std::unordered_set<uint32> const& heard = _heard[account];
        time_t const now = GameTime::GetGameTime();
        std::vector<std::pair<Story const*, uint32>> known;
        uint32 total = 0;
        for (Story const& story : _stories)
        {
            if (now - story.At < time_t(_config.OldMinutes * MINUTE) || now - story.At > KEPT || heard.count(story.Id) || IsOffLimits(story))
                continue;
            // What others did is news, and so is what was done today.
            uint32 const weight = (story.Person == person ? 2 : 5) * (now - story.At < DAY ? 3 : 1);
            known.emplace_back(&story, weight);
            total += weight;
        }
        if (!total)
            return nullptr;
        uint32 pick = urand(1, total);
        for (auto const& [story, weight] : known)
        {
            if (pick <= weight)
                return story;
            pick -= weight;
        }
        return nullptr;
    }

    // Everybody in the room has heard it now.
    void MarkHeard(Player const* bot, uint32 story)
    {
        for (auto const& reference : bot->GetMap()->GetPlayers())
            if (Player const* person = reference.GetSource(); person && Troupe::IsPerson(person) && bot->IsWithinDist(person, 25.0f))
                if (uint32 const account = person->GetSession()->GetAccountId(); _heard[account].insert(story).second)
                    CharacterDatabase.PExecute("REPLACE INTO character_gossip_heard (account, story) VALUES ({}, {})", account, story);
    }

    bool Begin(Talk& talk, Player* listener)
    {
        Player* bot = Troupe::Find(talk.Cast[0]);
        uint32 const account = listener->GetSession()->GetAccountId();
        Story const* story = nullptr;
        if (talk.Forced)
        {
            auto const itr = std::find_if(_stories.begin(), _stories.end(), [&talk](Story const& one) { return one.Id == talk.Forced; });
            story = itr != _stories.end() ? &*itr : nullptr;
            talk.Forced = 0;
        }
        if (!story)
            story = StoryFor(account, listener->GetGUID().GetCounter());
        if (!bot || !story)
            return false;

        // Somebody in the shadows is not there, as far as they know.
        talk.Subject = ObjectGuid::Create<HighGuid::Player>(story->Person);
        Player const* subject = Troupe::Find(talk.Subject);
        bool const present = subject && Troupe::IsSeen(subject) && bot->IsInMap(subject) && bot->IsWithinDist(subject, 22.0f) && bot->IsWithinLOSInMap(subject);
        Shape const shape = ShapeFor(account, story->What, present);
        // Not always the same one who has it wrong.
        if (roll_chance_i(50))
        {
            std::swap(talk.Cast[0], talk.Cast[1]);
            std::swap(talk.Names[0], talk.Names[1]);
            std::swap(talk.Seats[0], talk.Seats[1]);
            std::swap(talk.Sits[0], talk.Sits[1]);
        }
        talk.Lines = Compose(*story, shape, present, talk.Names[0], talk.Names[1]);
        talk.Next = 0;
        talk.NextAt = getMSTime() + urand(600, 1800);
        talk.Asks = false;
        ++talk.Told;
        TC_LOG_INFO("scripts.troupe", "Gossip: {} and {} talk about {} ({}, {}{}) to {}.", talk.Names[0], talk.Names[1], story->Name, Gossip::KeyOf(story->What),
            SHAPES[size_t(shape)], present ? ", who is there" : "", listener->GetName());
        MarkHeard(bot, story->Id);
        Enter(talk, Stage::Talking);
        return true;
    }

    uint32 Play(Talk& talk, Beat const& beat)
    {
        Player* bot = Troupe::Find(talk.Cast[beat.Who]);
        Player* other = Troupe::Find(talk.Cast[1 - beat.Who]);
        if (!bot)
            return 0;
        uint32 lasts = beat.Text.empty() ? 1400 : std::clamp<uint32>(1300 + uint32(beat.Text.size()) * 45, 1900, 7000);
        switch (beat.What)
        {
            case Deed::Rise:
                bot->SetStandState(UNIT_STAND_STATE_STAND);
                talk.Sits[beat.Who] = false;
                if (other)
                    bot->SetFacingToObject(other);
                break;
            case Deed::Strike:
                if (other)
                    bot->SetFacingToObject(other);
                Troupe::Gesture(bot, EMOTE_ONESHOT_ATTACK_UNARMED);
                break;
            case Deed::Fall:
                bot->SetStandState(UNIT_STAND_STATE_DEAD);
                lasts = 3500;
                break;
            case Deed::Up:
                bot->SetStandState(UNIT_STAND_STATE_STAND);
                break;
            case Deed::Sit:
                SitDown(talk, beat.Who);
                lasts = 500;
                break;
            case Deed::Drink:
                Troupe::Gesture(bot, bot->IsStandState() ? EMOTE_ONESHOT_CHEER : EMOTE_ONESHOT_EAT);
                break;
            case Deed::Laugh:
                Troupe::Gesture(bot, EMOTE_ONESHOT_LAUGH);
                break;
            case Deed::Look:
            case Deed::Ask:
                if (Player* subject = Troupe::Find(talk.Subject); subject && bot->IsStandState() && bot->IsInMap(subject))
                    bot->SetFacingToObject(subject);
                break;
            default:
                break;
        }
        if (!beat.Text.empty())
            Troupe::Say(bot, beat.Text);
        if (beat.What == Deed::Ask)
        {
            talk.Asks = true;
            talk.Answer = 0;
            _asking = true;
            lasts = 14 * IN_MILLISECONDS;
        }
        return lasts;
    }

    void RunTalk(Talk& talk)
    {
        uint32 const now = getMSTime();
        uint32 const passed = now - talk.Since;
        for (ObjectGuid const& guid : talk.Cast)
            if (!Troupe::IsWell(guid))
            {
                EndTalk(talk, "one of them is gone or in a fight", true);
                return;
            }
        Player* bots[2] = { Troupe::Find(talk.Cast[0]), Troupe::Find(talk.Cast[1]) };
        if (!bots[0] || !bots[1])
        {
            if (passed > 60 * IN_MILLISECONDS)
                EndTalk(talk, "one of them never arrived");
            return;
        }

        switch (talk.Now)
        {
            case Stage::Landing:
            {
                Player* person = Troupe::Find(talk.Person);
                if (!person || passed > 30 * IN_MILLISECONDS)
                {
                    EndTalk(talk, "no way in");
                    break;
                }
                if (talk.Ahead)
                {
                    bool landed = true;
                    for (uint8 i = 0; i < 2; ++i)
                        if (bots[i]->GetMapId() != talk.MapId || bots[i]->GetExactDist(talk.Seats[i].At) > 6.0f)
                            landed = landed && PveManager::LandAt(bots[i], sMapMgr->FindMap(talk.MapId, 0), talk.Seats[i].At.GetPositionX(), talk.Seats[i].At.GetPositionY(),
                                talk.Seats[i].At.GetPositionZ() + 0.3f) == PveManager::SceneLanding::Done;
                    if (!landed)
                    {
                        EndTalk(talk, "somebody would have seen them come");
                        break;
                    }
                }
                else
                {
                    PveManager::SceneLanding const landing = PveManager::LandSceneCast({ bots[0], bots[1] }, person);
                    if (landing == PveManager::SceneLanding::Retry)
                        break;
                    if (landing != PveManager::SceneLanding::Done)
                    {
                        if (passed > 8 * IN_MILLISECONDS)
                            EndTalk(talk, "no way in");
                        break;
                    }
                }
                for (uint8 i = 0; i < 2; ++i)
                {
                    Position const& at = talk.Seats[i].At;
                    Troupe::Send(talk.Cast[i], at.GetPositionX(), at.GetPositionY(), at.GetPositionZ(), at.GetOrientation(), false, talk.Seats[i].Chair ? 2.5f : 1.0f);
                }
                Enter(talk, Stage::Coming);
                break;
            }
            case Stage::Coming:
            {
                bool there = true;
                for (uint8 i = 0; i < 2; ++i)
                {
                    Position const& at = talk.Seats[i].At;
                    float const away = bots[i]->GetExactDist(at);
                    bool const arrived = away < (talk.Seats[i].Chair ? 3.0f : 1.6f) && !bots[i]->isMoving();
                    if (arrived && !talk.Sits[i] && talk.Seats[i].Chair)
                        SitDown(talk, i);
                    there = there && arrived;
                    // Through the door at a walk.
                    if (!arrived && away < 22.0f && !talk.Ahead)
                        Troupe::Send(talk.Cast[i], at.GetPositionX(), at.GetPositionY(), at.GetPositionZ(), at.GetOrientation(), true, talk.Seats[i].Chair ? 2.5f : 1.0f);
                }
                if (there)
                    Enter(talk, Stage::Waiting);
                else if (passed > 100 * IN_MILLISECONDS)
                    EndTalk(talk, Trinity::StringFormat("they did not find their seats ({:.1f} and {:.1f} yards)", bots[0]->GetExactDist(talk.Seats[0].At),
                        bots[1]->GetExactDist(talk.Seats[1].At)).c_str());
                break;
            }
            case Stage::Waiting:
            {
                for (uint8 i = 0; i < 2; ++i)
                    if (!talk.Sits[i])
                        SitDown(talk, i);
                if (passed < 2500)
                    break;
                Player* listener = Listener(talk);
                if (listener && !listener->isMoving() && !Troupe::TaleNear(listener, 50.0f))
                {
                    if (!Begin(talk, listener))
                        EndTalk(talk, "nothing new to tell");
                }
                else if (!listener && passed > (talk.Ahead ? 7u : 2u) * uint32(MINUTE) * uint32(IN_MILLISECONDS))
                    EndTalk(talk, "nobody came");
                else if (int32(now - talk.IdleAt) >= 0)
                {
                    if (talk.IdleAt && PveManager::AnyPersonWithin(bots[0], 30.0f))
                        Troupe::Say(bots[urand(0, 1)], Gossip::Pick(Part::Idle));
                    talk.IdleAt = now + urand(50, 110) * IN_MILLISECONDS;
                }
                break;
            }
            case Stage::Talking:
            {
                if (!PveManager::AnyPersonWithin(bots[0], GONE_YARDS))
                {
                    talk.Rests = 20 * IN_MILLISECONDS;
                    Enter(talk, Stage::Resting);
                    break;
                }
                if (talk.Asks && (talk.Answer || int32(now - talk.NextAt) >= 0))
                {
                    talk.Asks = false;
                    talk.Lines.Beats = talk.Answer == 1 ? talk.Lines.Yes : talk.Answer == 2 ? talk.Lines.No : talk.Lines.Nothing;
                    talk.Next = 0;
                    talk.NextAt = now + 900;
                }
                if (talk.Asks || int32(now - talk.NextAt) < 0)
                    break;
                if (talk.Next >= talk.Lines.Beats.size())
                {
                    talk.Rests = urand(60, 150) * IN_MILLISECONDS;
                    Enter(talk, Stage::Resting);
                    break;
                }
                Beat const beat = talk.Lines.Beats[talk.Next++];
                talk.NextAt = now + Play(talk, beat);
                break;
            }
            case Stage::Resting:
                if (passed < talk.Rests)
                    break;
                // For somebody who stays there is now and then another.
                if (Player* listener = talk.Told < 2 && roll_chance_i(40) ? Listener(talk) : nullptr; listener && Begin(talk, listener))
                    break;
                EndTalk(talk, "they have finished their drinks");
                break;
            default:
                break;
        }
    }

    bool Arrange(Player* person, Inn const& inn, bool ahead, uint32 story, std::string* why = nullptr)
    {
        auto const no = [why](char const* reason)
        {
            if (why)
                *why = reason;
            return false;
        };
        Map* map = ahead ? sMapMgr->FindMap(inn.MapId, 0) : person->FindMap();
        Talk talk;
        if (!map || !FindSeats(inn, map, ahead ? nullptr : person, talk.Seats))
            return no("there are no two places in the inn");
        std::vector<ObjectGuid> const cast = Troupe::Borrow(person, 2, 2);
        if (cast.size() != 2)
            return no("there are no two bots to be had");
        for (uint8 i = 0; i < 2; ++i)
        {
            talk.Cast[i] = cast[i];
            talk.Names[i] = Troupe::Find(cast[i])->GetName();
        }
        talk.Person = person->GetGUID();
        talk.MapId = inn.MapId;
        talk.Ahead = ahead;
        talk.Forced = story;
        talk.Since = getMSTime();
        talk.IdleAt = getMSTime() + 25 * IN_MILLISECONDS;
        _talks.push_back(talk);
        TC_LOG_INFO("scripts.troupe", "Gossip: {} and {} are sent to an inn {} {}.", talk.Names[0], talk.Names[1], ahead ? "ahead of" : "to join", person->GetName());
        return true;
    }

    // The inn somebody is in, or nullptr.
    Inn const* InnOf(Player const* person)
    {
        Inn const* nearest = nullptr;
        for (Inn const& inn : Inns())
            if (inn.MapId == person->GetMapId() && person->GetExactDist(inn.Keeper) < 28.0f && (!nearest || person->GetExactDist(inn.Keeper) < person->GetExactDist(nearest->Keeper)))
                nearest = &inn;
        return nearest;
    }

    void Direct()
    {
        uint32 const now = getMSTime();
        for (auto const& [guid, person] : ObjectAccessor::GetPlayers())
        {
            if (!Troupe::IsAtEase(person) || person->IsInCombat())
                continue;

            PersonState& state = _people[guid.GetRawValue()];
            if (!state.NextAt)
                state.NextAt = now + _config.FirstMinutes * MINUTE * IN_MILLISECONDS + urand(1, 60) * IN_MILLISECONDS;
            if (int32(now - state.NextAt) < 0 || _talks.size() >= _config.MaxAtOnce)
                continue;
            if (std::any_of(_talks.begin(), _talks.end(), [&who = guid](Talk const& talk) { return talk.Person == who; }))
                continue;

            bool begun = false;
            bool looked = false;
            if (person->HasRestFlag(REST_FLAG_IN_TAVERN))
            {
                Inn const* inn = person->isMoving() ? nullptr : InnOf(person);
                if (inn && IsWelcome(*inn, person) && !Troupe::TaleNear(person, 60.0f) && !Gossip::IsTalkingTo(person))
                {
                    looked = true;
                    begun = StoryFor(person->GetSession()->GetAccountId(), guid.GetCounter()) && Arrange(person, *inn, false, 0);
                }
            }
            else
            {
                // On the way to one: they sit there when the door opens.
                std::vector<Inn> const& inns = Inns();
                for (size_t i = 0; i < inns.size() && !begun; ++i)
                {
                    if (inns[i].MapId != person->GetMapId())
                        continue;
                    float const away = person->GetExactDist2d(inns[i].Keeper);
                    if (away > 420.0f)
                    {
                        state.Away.erase(i);
                        continue;
                    }
                    auto const last = state.Away.find(i);
                    bool const comes = last != state.Away.end() && away < last->second - 12.0f;
                    state.Away[i] = away;
                    if (!comes || away < 215.0f || !IsWelcome(inns[i], person) || !StoryFor(person->GetSession()->GetAccountId(), guid.GetCounter()))
                        continue;
                    looked = true;
                    begun = Arrange(person, inns[i], true, 0);
                }
            }
            if (begun)
                state.NextAt = now + urand(_config.MinMinutes, _config.MaxMinutes) * MINUTE * IN_MILLISECONDS;
            else if (looked)
                state.NextAt = now + 90 * IN_MILLISECONDS;
        }
    }

    void EndEverything(char const* why)
    {
        for (Talk& talk : _talks)
            EndTalk(talk, why);
        _talks.clear();
    }

    // What somebody who was asked says to it.
    void Answered(Player* person, uint8 answer)
    {
        for (Talk& talk : _talks)
            if (talk.Asks && talk.Subject == person->GetGUID())
                talk.Answer = answer;
    }

    struct Reply
    {
        ObjectGuid Who;
        uint8 What;
    };
    std::vector<Reply> _replies;        // under _notesLock

    std::unordered_map<uint64, uint32> _blows;      // in the match somebody is in; under _notesLock

    uint32 BlowsOf(ObjectGuid person)
    {
        std::lock_guard<std::mutex> guard(_notesLock);
        auto const itr = _blows.find(person.GetRawValue());
        uint32 const blows = itr != _blows.end() ? itr->second : 0;
        if (itr != _blows.end())
            _blows.erase(itr);
        return blows;
    }

    void LeaveReply(Player const* person, uint8 what)
    {
        std::lock_guard<std::mutex> guard(_notesLock);
        _replies.push_back({ person->GetGUID(), what });
    }
}

namespace Gossip
{
    void TaleEnded(Player* person, std::string const& other, Kind how)
    {
        if (!Counts(person))
            return;
        Note note = NoteOf(person, how);
        note.Other = other;
        note.Foe = "stranger";
        Leave(std::move(note));
    }

    void Hung(uint32 person, std::string const& place)
    {
        Player const* player = ObjectAccessor::FindConnectedPlayer(ObjectGuid::Create<HighGuid::Player>(person));
        if (!player || !Counts(player))
            return;
        Note note = NoteOf(player, Kind::Painted);
        note.Other = place;
        note.Zone = 0;
        Leave(std::move(note));
    }

    bool IsTalkingTo(Player const* person)
    {
        for (Talk const& talk : _talks)
            if (talk.Now != Stage::Done && talk.MapId == person->GetMapId())
            {
                if (talk.Person == person->GetGUID())
                    return true;
                if (Player const* bot = Troupe::Find(talk.Cast[0]); bot && bot->IsInMap(person) && bot->IsWithinDist(person, 40.0f))
                    return true;
            }
        return false;
    }
}

class custom_gossip_world : public WorldScript
{
public:
    custom_gossip_world() : WorldScript("custom_gossip_world") { }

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
        Troupe::Tick();
        if (!_ready)
            return;

        _tick += diff;
        _direct += diff;
        if (_tick < 250)
            return;
        _tick = 0;

        if (!_config.Enabled)
        {
            EndEverything("switched off");
            return;
        }

        ReadNotes();
        std::vector<Reply> replies;
        {
            std::lock_guard<std::mutex> guard(_notesLock);
            replies.swap(_replies);
        }
        for (Reply const& reply : replies)
            if (Player* person = Troupe::Find(reply.Who))
                Answered(person, reply.What);

        for (Talk& talk : _talks)
            RunTalk(talk);
        _talks.remove_if([](Talk const& talk) { return talk.Now == Stage::Done; });
        _asking = std::any_of(_talks.begin(), _talks.end(), [](Talk const& talk) { return talk.Asks; });

        if (_direct >= 5000)
        {
            _direct = 0;
            while (!_stories.empty() && GameTime::GetGameTime() - _stories.front().At > KEPT)
                Forget(_stories.begin());
            Direct();
        }
    }

private:
    uint32 _tick = 0;
    uint32 _direct = 0;
};

class custom_gossip_player : public PlayerScript
{
public:
    custom_gossip_player() : PlayerScript("custom_gossip_player") { }

    void OnMapChanged(Player* player) override
    {
        if (player && _config.Enabled && player->InBattleground())
            BlowsOf(player->GetGUID());
    }

    void OnPVPKill(Player* killer, Player* killed) override
    {
        if (!killer || !killed || killer == killed || !Counts(killer) || killer->duel)
            return;
        if (!InOpenWorld(killer))
        {
            std::lock_guard<std::mutex> guard(_notesLock);
            ++_blows[killer->GetGUID().GetRawValue()];
            return;
        }
        Note note = NoteOf(killer, Kind::Slew);
        With(note, killed);
        Leave(std::move(note));
    }

    void OnCreatureKill(Player* killer, Creature* killed) override
    {
        if (!killer || !killed || !Counts(killer) || !InOpenWorld(killer) || killed->IsPet() || killed->IsSummon())
            return;
        CreatureTemplate const* kind = killed->GetCreatureTemplate();
        bool const critter = kind->type == CREATURE_TYPE_CRITTER;
        bool const giant = killed->IsDungeonBoss() || kind->rank == CREATURE_ELITE_WORLDBOSS || kind->rank == CREATURE_ELITE_RAREELITE || kind->rank == CREATURE_ELITE_RARE;
        if ((!critter && !giant) || (giant && killed->GetLevel() + 8 < killer->GetLevel()))
            return;
        Note note = NoteOf(killer, critter ? Kind::Critter : Kind::Giant);
        note.Entry = killed->GetEntry();
        Leave(std::move(note));
    }

    void OnPlayerJustDied(Player* victim, Unit* killer) override
    {
        if (!victim || !Counts(victim) || !InOpenWorld(victim) || victim->duel)
            return;
        Player const* by = killer ? killer->GetCharmerOrOwnerPlayerOrPlayerItself() : nullptr;
        if (by && by != victim)
        {
            Note note = NoteOf(victim, Kind::SlainBy);
            With(note, by);
            Leave(std::move(note));
        }
        else if (Creature const* creature = killer ? killer->ToCreature() : nullptr)
        {
            Note note = NoteOf(victim, Kind::Mauled);
            note.Entry = creature->GetEntry();
            Leave(std::move(note));
        }
        else if (!victim->IsInCombat())
        {
            LiquidData liquid;
            ZLiquidStatus const in = victim->GetMap()->GetLiquidStatus(victim->GetPhaseMask(), victim->GetPositionX(), victim->GetPositionY(), victim->GetPositionZ(),
                MAP_ALL_LIQUIDS, &liquid, victim->GetCollisionHeight());
            bool const wet = in & (LIQUID_MAP_IN_WATER | LIQUID_MAP_UNDER_WATER);
            bool const hot = (in & (LIQUID_MAP_IN_WATER | LIQUID_MAP_UNDER_WATER | LIQUID_MAP_WATER_WALK)) && (liquid.type_flags & (MAP_LIQUID_TYPE_MAGMA | MAP_LIQUID_TYPE_SLIME));
            if (!hot && wet && victim->GetPositionZ() > liquid.level - 1.0f)
                return;                         // in the shallows, of who knows what
            Leave(NoteOf(victim, hot ? Kind::Burned : wet ? Kind::Drowned : Kind::Fell));
        }
    }

    void OnDuelEnd(Player* winner, Player* loser, DuelCompleteType type) override
    {
        if (type != DUEL_WON || !winner || !loser)
            return;
        bool const deadly = winner->duel && winner->duel->Mokgora;
        if (Counts(winner))
        {
            Note note = NoteOf(winner, deadly ? Kind::Mokgora : Kind::DuelWon);
            With(note, loser);
            Leave(std::move(note));
        }
        if (Counts(loser) && !deadly)
        {
            Note note = NoteOf(loser, Kind::DuelLost);
            With(note, winner);
            Leave(std::move(note));
        }
    }

    void OnLevelChanged(Player* player, uint8 oldLevel) override
    {
        if (!player || player->GetLevel() != oldLevel + 1 || player->GetLevel() % 5 || !Counts(player))
            return;
        Note note = NoteOf(player, Kind::Grew);
        note.Number = player->GetLevel();
        Leave(std::move(note));
    }

    void OnTextEmote(Player* player, uint32 textEmote, uint32 /*emoteNum*/, ObjectGuid guid) override
    {
        if (!_config.Enabled || !player)
            return;
        if (_asking && (textEmote == TEXT_EMOTE_NOD || textEmote == TEXT_EMOTE_AGREE || textEmote == TEXT_EMOTE_NO))
            LeaveReply(player, textEmote == TEXT_EMOTE_NO ? 2 : 1);
        if ((textEmote != TEXT_EMOTE_KISS && textEmote != TEXT_EMOTE_HUG) || guid.IsEmpty() || !Counts(player) || !InOpenWorld(player))
            return;
        Unit* target = ObjectAccessor::GetUnit(*player, guid);
        if (!target || !target->IsAlive() || !target->IsHostileTo(player))
            return;
        Note note = NoteOf(player, Kind::Kissed);
        if (Player const* other = target->ToPlayer())
            With(note, other);
        else
            note.Entry = target->GetEntry();
        Leave(std::move(note));
    }

    void OnChat(Player* player, uint32 type, uint32 lang, std::string& msg) override
    {
        if (!_asking || lang == uint32(LANG_ADDON) || (type != CHAT_MSG_SAY && type != CHAT_MSG_YELL) || msg.empty() || msg.size() > 60)
            return;
        std::string const said = Lower(msg);
        auto const begins = [&said](std::initializer_list<char const*> words)
        {
            return std::any_of(words.begin(), words.end(), [&said](char const* word) { return said.rfind(word, 0) == 0; });
        };
        if (begins({ "yes", "yeah", "yep", "aye", "ye", "ya", "true", "sure", "of course", "exactly" }))
            LeaveReply(player, 1);
        else if (begins({ "no", "nah", "false", "wrong", "lies" }))
            LeaveReply(player, 2);
    }
};

class custom_gossip_battleground : public BattlegroundScript
{
public:
    custom_gossip_battleground() : BattlegroundScript("custom_gossip_battleground") { }

    void OnBattlegroundEnd(Battleground* match, uint32 winner) override
    {
        if (!match || !_config.Enabled || (winner != ALLIANCE && winner != HORDE))
            return;
        for (auto const& [guid, member] : match->GetPlayers())
        {
            Player const* player = ObjectAccessor::FindConnectedPlayer(guid);
            if (!player || !Counts(player) || player->IsSpectator())
                continue;
            Note note = NoteOf(player, player->GetBGTeam() == winner ? Kind::MatchWon : Kind::MatchLost);
            note.Other = match->isArena() ? "that arena match" : match->GetName();
            note.Zone = 0;
            note.Number = BlowsOf(guid);
            if (!note.Other.empty())
                Leave(std::move(note));
        }
    }
};

using namespace Trinity::ChatCommands;

class custom_gossip_commands : public CommandScript
{
public:
    custom_gossip_commands() : CommandScript("custom_gossip_commands") { }

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable gossip =
        {
            { "status", HandleStatus, rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "add",    HandleAdd,    rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "now",    HandleNow,    rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "sample", HandleSample, rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
        };
        static ChatCommandTable commands = { { "gossip", gossip } };
        return commands;
    }

    // .gossip status - what there is to tell, and who is telling it.
    static bool HandleStatus(ChatHandler* handler)
    {
        handler->PSendSysMessage("Gossip is %s; %zu stories, %zu inns.", _config.Enabled && _ready ? "on" : "off", _stories.size(), Inns().size());
        static char const* const STAGES[] = { "landing", "coming", "waiting", "talking", "resting", "done" };
        for (Talk const& talk : _talks)
        {
            handler->PSendSysMessage("  %s and %s: %s for %u s", talk.Names[0].c_str(), talk.Names[1].c_str(), STAGES[size_t(talk.Now)], (getMSTime() - talk.Since) / IN_MILLISECONDS);
            for (ObjectGuid const& guid : talk.Cast)
                if (Player const* bot = Troupe::Find(guid))
                    handler->PSendSysMessage("    at %.1f %.1f %.1f %u %.2f, %s", bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), bot->GetMapId(), bot->GetOrientation(),
                        bot->IsSitState() ? "sits" : "stands");
        }
        size_t shown = 0;
        for (auto itr = _stories.rbegin(); itr != _stories.rend() && shown < 12; ++itr, ++shown)
            handler->PSendSysMessage("  %u: %s, %s, %s, %u, %s ago", itr->Id, itr->Name.c_str(), Gossip::KeyOf(itr->What), itr->Other.c_str(), itr->Number,
                secsToTimeString(uint64(GameTime::GetGameTime() - itr->At), TimeFormat::ShortText).c_str());
        return true;
    }

    // .gossip add <online player> <kind> <other> [number] - as if it had happened two hours ago, for a test.
    static bool HandleAdd(ChatHandler* handler, std::string who, std::string kind, std::string other, Optional<uint32> number)
    {
        Player* person = ObjectAccessor::FindConnectedPlayerByName(who);
        Kind const what = Gossip::FromKey(kind);
        if (!_ready || !person || what == Kind::None)
        {
            handler->SendSysMessage("Nobody of that name is online, there is no such kind, or gossip is off.");
            return true;
        }
        Note note = NoteOf(person, what);
        note.At -= 2 * HOUR;
        note.Other = other;
        note.Foe = "orc";
        note.Number = number.value_or(1);
        note.Id = _nextStory++;
        Save(note);
        // In its place, by age.
        _stories.insert(std::find_if(_stories.begin(), _stories.end(), [&note](Story const& one) { return one.At > note.At; }), static_cast<Story&>(note));
        handler->PSendSysMessage("Story %u.", note.Id);
        return true;
    }

    // .gossip now <player> [story] - two of them come to the inn that player is in, or sit in the nearest one if it is far enough.
    static bool HandleNow(ChatHandler* handler, std::string who, Optional<uint32> story)
    {
        Player* person = ObjectAccessor::FindConnectedPlayerByName(who);
        if (!_ready || !person || !person->IsInWorld())
        {
            handler->SendSysMessage("Nobody of that name is online, or gossip is off.");
            return true;
        }
        Inn const* inn = InnOf(person);
        bool const ahead = !inn;
        if (ahead)
            for (Inn const& one : Inns())
                if (one.MapId == person->GetMapId() && IsWelcome(one, person) && person->GetExactDist2d(one.Keeper) > 205.0f
                    && (!inn || person->GetExactDist2d(one.Keeper) < person->GetExactDist2d(inn->Keeper)))
                    inn = &one;
        std::string why = "there is no inn";
        bool const begun = inn && Arrange(person, *inn, ahead, story.value_or(0), &why);
        handler->PSendSysMessage("%s", begun ? "They are on their way." : why.c_str());
        return true;
    }

    // .gossip sample <story> [shape] - how it might be told.
    static bool HandleSample(ChatHandler* handler, uint32 id, Optional<std::string> shape, Optional<std::string> present)
    {
        auto const itr = std::find_if(_stories.begin(), _stories.end(), [id](Story const& one) { return one.Id == id; });
        if (itr == _stories.end())
        {
            handler->SendSysMessage("There is no such story.");
            return true;
        }
        for (uint8 i = 0; i < uint8(Shape::Max); ++i)
        {
            if ((shape && *shape != "all" && *shape != SHAPES[i]) || !Fits(Shape(i), itr->What, present.has_value()))
                continue;
            handler->PSendSysMessage("-- %s, %s", Gossip::KeyOf(itr->What), SHAPES[i]);
            Script const script = Compose(*itr, Shape(i), present.has_value(), "Brandt", "Odwin");
            for (auto const& [name, beats] : { std::pair("", &script.Beats), std::pair("(yes) ", &script.Yes), std::pair("(no) ", &script.No), std::pair("(nothing) ", &script.Nothing) })
                for (Beat const& beat : *beats)
                    handler->PSendSysMessage("%s%s: %s", name, beat.Who ? "Odwin" : "Brandt", beat.Text.empty() ? "..." : beat.Text.c_str());
        }
        return true;
    }
};

void AddSC_custom_gossip()
{
    new custom_gossip_world();
    new custom_gossip_player();
    new custom_gossip_battleground();
    new custom_gossip_commands();
}
