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

// What only happens in one zone: ten scenes for each, written down in
// custom_tales_zone_scenes_*.cpp in a language of their own. Part of
// custom_tales_asides.inl, which lands the cast, waits for the person, plays and
// tidies up; this reads the scenes and knows what their words do.
//
// The language is described in tools/tales/ZONES.md, and checked against the
// realm's data by tools/tales/zones.py before it is ever compiled.

    constexpr uint8 BEAST = 10;             // a to f: the zone's own creatures
    constexpr uint8 BEASTS = 6;
    constexpr uint8 EVERYBODY = 254;        // '*', all of the bots
    constexpr uint8 THE_PERSON = 253;       // 'you'
    constexpr uint8 NOBODY = 255;

    enum class Verb : uint8
    {
        Say, As, Size, Off, Hide, Show, Prop, Clear, Beast, Go, Run, Look, Turn, Pose, Do, Keep, Wait, Brawl, Hit,
        Kill, Fling, Draw, Sheathe, Fx, Sky, Ghost, Give, Coins, Ask, Yes, No, Then, Gone
    };

    struct Cue
    {
        Verb What = Verb::Wait;
        uint8 Who = NOBODY;
        uint8 To = NOBODY;
        float F = 0.0f, R = 0.0f, T = 0.0f, Scale = 1.0f;
        uint32 N = 0;
        uint32 M = 0;
        bool Shout = false;
        bool AtYou = false;
        bool Turned = false;
        std::string Text;
    };

    struct ZoneScene
    {
        uint32 Zone = 0;
        std::string Key;                    // "westfall.scarecrow"
        uint8 Size = 1;
        char Side = 0;                      // 'a', 'h', or either
        std::vector<uint32> Areas;          // only there; empty: anywhere in the zone
        std::vector<Cue> Cues;
        bool Costumed = false;
    };

    std::list<ZoneScene> g_zoneScenes;
    std::unordered_map<uint32, std::map<std::string, time_t>> g_zoneSeen;      // account -> scene -> when

    // --- the words it knows -------------------------------------------------

    uint32 EmoteNamed(std::string const& name)
    {
        static std::unordered_map<std::string, uint32> const names =
        {
            { "talk", EMOTE_ONESHOT_TALK }, { "bow", EMOTE_ONESHOT_BOW }, { "wave", EMOTE_ONESHOT_WAVE }, { "cheer", EMOTE_ONESHOT_CHEER },
            { "laugh", EMOTE_ONESHOT_LAUGH }, { "rude", EMOTE_ONESHOT_RUDE }, { "roar", EMOTE_ONESHOT_ROAR }, { "kiss", EMOTE_ONESHOT_KISS },
            { "cry", EMOTE_ONESHOT_CRY }, { "chicken", EMOTE_ONESHOT_CHICKEN }, { "beg", EMOTE_ONESHOT_BEG }, { "clap", EMOTE_ONESHOT_APPLAUD },
            { "flex", EMOTE_ONESHOT_FLEX }, { "shy", EMOTE_ONESHOT_SHY }, { "point", EMOTE_ONESHOT_POINT }, { "wound", EMOTE_ONESHOT_WOUND },
            { "punch", EMOTE_ONESHOT_ATTACK_UNARMED }, { "attack", EMOTE_ONESHOT_ATTACK1H }, { "cast", EMOTE_ONESHOT_SPELL_CAST },
            { "battle", EMOTE_ONESHOT_BATTLE_ROAR }, { "kick", EMOTE_ONESHOT_KICK }, { "throw", EMOTE_ONESHOT_ATTACK_THROWN },
            { "salute", EMOTE_ONESHOT_SALUTE }, { "yes", EMOTE_ONESHOT_YES }, { "no", EMOTE_ONESHOT_NO }, { "eat", EMOTE_ONESHOT_EAT },
            { "loot", EMOTE_ONESHOT_LOOT }, { "cower", EMOTE_ONESHOT_COWER }, { "stomp", EMOTE_ONESHOT_STOMP }, { "train", EMOTE_ONESHOT_TRAIN },
            { "kneel", EMOTE_ONESHOT_KNEEL }, { "dodge", EMOTE_ONESHOT_DODGE }, { "chop", EMOTE_ONESHOT_WORK_CHOPWOOD }, { "mine", EMOTE_ONESHOT_WORK_MINING },
            { "special", EMOTE_ONESHOT_MOUNT_SPECIAL }, { "fish", EMOTE_ONESHOT_FISHING }, { "ready", EMOTE_ONESHOT_READY1H }
        };
        auto const itr = names.find(name);
        return itr == names.end() ? 0 : itr->second;
    }

    bool StateNamed(std::string const& name, uint32& state)
    {
        static std::unordered_map<std::string, uint32> const names =
        {
            { "none", 0 }, { "dance", EMOTE_STATE_DANCE }, { "work", EMOTE_STATE_WORK }, { "mine", EMOTE_STATE_WORK_MINING }, { "chop", EMOTE_STATE_WORK_CHOPWOOD },
            { "fish", EMOTE_STATE_FISHING }, { "stun", EMOTE_STATE_STUN }, { "talk", EMOTE_STATE_TALK }, { "laugh", EMOTE_STATE_LAUGH },
            { "roar", EMOTE_STATE_ROAR }, { "cower", EMOTE_STATE_COWER }, { "ready", EMOTE_STATE_READY1H }, { "fists", EMOTE_STATE_READY_UNARMED },
            { "eat", EMOTE_STATE_EAT }, { "cast", EMOTE_STATE_SPELL_PRECAST }, { "channel", EMOTE_STATE_SPELL_CHANNEL_OMNI }, { "use", EMOTE_STATE_USE_STANDING },
            { "clap", EMOTE_STATE_APPLAUD }, { "feed", EMOTE_STATE_CANNIBALIZE }, { "point", EMOTE_STATE_POINT }, { "swim", EMOTE_STATE_SWIM_IDLE }
        };
        auto const itr = names.find(name);
        if (itr == names.end())
            return false;
        state = itr->second;
        return true;
    }

    // What somebody has to do, when it is not just a nod.
    uint32 AnswerNamed(std::string const& name)
    {
        static std::unordered_map<std::string, uint32> const names =
        {
            { "dance", TEXT_EMOTE_DANCE }, { "cheer", TEXT_EMOTE_CHEER }, { "bow", TEXT_EMOTE_BOW }, { "salute", TEXT_EMOTE_SALUTE },
            { "wave", TEXT_EMOTE_WAVE }, { "roar", TEXT_EMOTE_ROAR }, { "clap", TEXT_EMOTE_CLAP }, { "laugh", TEXT_EMOTE_LAUGH },
            { "point", TEXT_EMOTE_POINT }, { "kneel", TEXT_EMOTE_KNEEL }, { "cry", TEXT_EMOTE_CRY }, { "hug", TEXT_EMOTE_HUG },
            { "sit", TEXT_EMOTE_SIT }, { "flex", TEXT_EMOTE_FLEX }, { "chicken", TEXT_EMOTE_CHICKEN }, { "moo", TEXT_EMOTE_MOO },
            { "bark", TEXT_EMOTE_BARK }, { "cower", TEXT_EMOTE_COWER }, { "sing", TEXT_EMOTE_SING }, { "pat", TEXT_EMOTE_PAT },
            { "sleep", TEXT_EMOTE_SLEEP }, { "whistle", TEXT_EMOTE_WHISTLE }, { "pray", TEXT_EMOTE_PRAY }, { "growl", TEXT_EMOTE_GROWL }
        };
        auto const itr = names.find(name);
        return itr == names.end() ? 0 : itr->second;
    }

    uint32 PropNamed(std::string const& name)
    {
        static std::unordered_map<std::string, uint32> const names =
        {
            { "barrel", 179967 }, { "crate", 179969 }, { "crates", 179970 }, { "bigcrate", 201752 }, { "haystack", 179968 }, { "haybale", 180037 },
            { "bones", 177604 }, { "banner", 180777 }, { "candle", 180338 }, { "skullcandle", 180425 }, { "table", 181305 }, { "lantern", 180765 },
            { "cauldron", 186451 }, { "keg", 186709 }, { "grave", 192256 }, { "earth", 181104 }, { "rock", 191132 }, { "tree", 185491 },
            { "map", 181081 }, { "bread", 180051 }, { "book", 202889 }, { "drum", 202882 }, { "pumpkin", 180405 }, { "flower", 185492 },
            { "mushrooms", 173174 }, { "bucket", 186614 }, { "shovel", 180651 }, { "bell", 176573 }, { "fireworks", 180878 }, { "anvil", 51702 },
            { "meat", 92427 }, { "sign", 180026 }, { "grain", 195197 }, { "crystal", 188048 }, { "skull", 2371 }, { "wagon", 180045 },
            { "bed", 178226 }, { "chair", 180047 }, { "altar", 180875 }, { "bobber", 187376 }, { "xmastree", 178667 }, { "bonfire", 31408 },
            { "stove", 160411 }, { "orctent", 193219 }, { "raretent", 180032 }, { "weapons", 202892 }, { "cage", 175246 }
        };
        auto const itr = names.find(name);
        return itr == names.end() ? 0 : itr->second;
    }

    uint32 EffectNamed(std::string const& name)
    {
        return name == "smoke" ? Kit::Smoke : name == "change" ? Kit::Change : name == "arrive" ? Kit::Arrive : name == "flash" ? Kit::Flash
            : name == "lightning" ? Kit::Lightning : name == "boom" ? Kit::Boom : name == "shot" ? Kit::Shot : 0;
    }

    uint32 SkyNamed(std::string const& name)
    {
        return name == "dim" ? 584 : name == "doom" ? 643 : name == "dusk" ? 455 : name == "strange" ? 519 : 0;
    }

    bool TurnNamed(std::string const& name, float& turn)
    {
        if (name == "left")
            turn = LEFT;
        else if (name == "right")
            turn = RIGHT;
        else if (name == "away")
            turn = ABOUT;
        else if (name == "front")
            turn = 0.0f;
        else
            return false;
        return true;
    }

    uint8 WhoNamed(std::string const& name)
    {
        if (name == "you")
            return THE_PERSON;
        if (name == "*")
            return EVERYBODY;
        if (name.size() != 1)
            return NOBODY;
        if (name[0] >= '0' && name[0] <= '3')
            return uint8(name[0] - '0');
        if (name[0] >= 'a' && name[0] < char('a' + BEASTS))
            return uint8(BEAST + name[0] - 'a');
        return NOBODY;
    }

    uint32 DisplayOf(uint32 entry)
    {
        CreatureTemplate const* info = sObjectMgr->GetCreatureTemplate(entry);
        return info ? info->GetFirstValidModelId() : 0;
    }

    // --- reading ------------------------------------------------------------

    // One line of a scene, or what is wrong with it.
    std::string ReadCue(std::string const& line, ZoneScene const& scene, Cue& cue)
    {
        // "0 you point: That way." and "a! roar: GRAAH."
        size_t const colon = line.find(':');
        if (colon != std::string::npos && colon < 24 && line.size() > 1 && (line[1] == ':' || line[1] == '!' || line[1] == ' ') &&
            WhoNamed(line.substr(0, 1)) != NOBODY)
        {
            cue.What = Verb::Say;
            cue.Who = WhoNamed(line.substr(0, 1));
            std::istringstream head(line.substr(1, colon - 1));
            for (std::string word; head >> word; )
            {
                if (word[0] == '!')
                {
                    cue.Shout = true;
                    word.erase(0, 1);
                    if (word.empty())
                        continue;
                }
                if (word == "you")
                    cue.AtYou = true;
                else if (uint32 const emote = EmoteNamed(word))
                    cue.N = emote;
                else
                    return "no gesture '" + word + "'";
            }
            size_t const text = line.find_first_not_of(' ', colon + 1);
            cue.Text = text == std::string::npos ? "" : line.substr(text);
            if (cue.Text.empty())
                return "nothing said";
            if (cue.Who < 4 && cue.Who >= scene.Size)
                return "nobody has that number";
            return "";
        }

        std::istringstream words(line);
        std::string verb, word;
        words >> verb;
        auto const who = [&](uint8& out)
        {
            out = words >> word ? WhoNamed(word) : NOBODY;
            return out != NOBODY && (out >= 4 || out < scene.Size);
        };
        auto const place = [&]() { return bool(words >> cue.F >> cue.R); };

        static std::unordered_map<std::string, Verb> const verbs =
        {
            { "as", Verb::As }, { "size", Verb::Size }, { "off", Verb::Off }, { "hide", Verb::Hide }, { "show", Verb::Show }, { "prop", Verb::Prop },
            { "clear", Verb::Clear }, { "beast", Verb::Beast }, { "go", Verb::Go }, { "run", Verb::Run }, { "look", Verb::Look }, { "pose", Verb::Pose },
            { "do", Verb::Do }, { "keep", Verb::Keep }, { "wait", Verb::Wait }, { "brawl", Verb::Brawl }, { "hit", Verb::Hit }, { "kill", Verb::Kill },
            { "fling", Verb::Fling }, { "draw", Verb::Draw }, { "sheathe", Verb::Sheathe }, { "fx", Verb::Fx }, { "sky", Verb::Sky },
            { "ghost", Verb::Ghost }, { "give", Verb::Give }, { "coins", Verb::Coins }, { "ask", Verb::Ask }, { "yes", Verb::Yes },
            { "no", Verb::No }, { "then", Verb::Then }, { "gone", Verb::Gone }
        };
        auto const itr = verbs.find(verb);
        if (itr == verbs.end())
            return "no such word";
        cue.What = itr->second;
        switch (cue.What)
        {
            case Verb::As:
                if (!who(cue.Who) || cue.Who >= BEAST || !(words >> cue.M))
                    return "as <who> <creature> [scale]";
                if (!(words >> cue.Scale))
                    cue.Scale = 1.0f;
                cue.N = DisplayOf(cue.M);
                return cue.N ? "" : "no creature " + std::to_string(cue.M);
            case Verb::Size:
                return who(cue.Who) && words >> cue.Scale ? "" : "size <who> <scale>";
            case Verb::Off: case Verb::Hide: case Verb::Show: case Verb::Draw: case Verb::Sheathe: case Verb::Ghost: case Verb::Kill: case Verb::Gone:
                return who(cue.Who) ? "" : verb + " <who>";
            case Verb::Prop:
                if (!(words >> word) || !place())
                    return "prop <name> <forward> <right>";
                cue.N = word == "campfire" ? s_cfg.CampfireObject : std::isdigit(static_cast<unsigned char>(word[0])) ? uint32(std::atoi(word.c_str())) : PropNamed(word);
                return cue.N && sObjectMgr->GetGameObjectTemplate(cue.N) ? "" : "no object '" + word + "'";
            case Verb::Beast:
                if (!who(cue.Who) || cue.Who < BEAST || cue.Who >= BEAST + BEASTS || !(words >> cue.N) || !place())
                    return "beast <a-f> <creature> <forward> <right> [turn] [scale]";
                while (words >> word)
                    if (!TurnNamed(word, cue.T))
                        cue.Scale = float(std::atof(word.c_str()));
                return DisplayOf(cue.N) && cue.Scale > 0.0f ? "" : "no creature " + std::to_string(cue.N);
            case Verb::Go: case Verb::Run:
                if (!who(cue.Who) || !place())
                    return verb + " <who> <forward> <right> [turn]";
                if (words >> word)
                {
                    cue.Turned = TurnNamed(word, cue.T);
                    return cue.Turned ? "" : "no turn '" + word + "'";
                }
                return "";
            case Verb::Look:
                if (!who(cue.Who) || !(words >> word))
                    return "look <who> <whom or where>";
                cue.Turned = TurnNamed(word, cue.T);
                cue.To = cue.Turned ? NOBODY : WhoNamed(word);
                return cue.Turned || cue.To != NOBODY ? "" : "nobody is '" + word + "'";
            case Verb::Pose:
                if (!who(cue.Who) || !(words >> word))
                    return "pose <who> <how>";
                cue.N = word == "stand" ? UNIT_STAND_STATE_STAND : word == "sit" ? UNIT_STAND_STATE_SIT : word == "kneel" ? UNIT_STAND_STATE_KNEEL
                    : word == "sleep" ? UNIT_STAND_STATE_SLEEP : word == "dead" ? UNIT_STAND_STATE_DEAD : 255;
                return cue.N != 255 ? "" : "no pose '" + word + "'";
            case Verb::Do:
                if (!who(cue.Who) || !(words >> word) || !(cue.N = EmoteNamed(word)))
                    return "do <who> <gesture>";
                return "";
            case Verb::Keep:
                return who(cue.Who) && words >> word && StateNamed(word, cue.N) ? "" : "keep <who> <doing>";
            case Verb::Wait:
                return words >> cue.N && cue.N <= 15000 ? "" : "wait <ms>";
            case Verb::Brawl:
                return who(cue.Who) && who(cue.To) && words >> cue.N && cue.N <= 15 ? "" : "brawl <who> <whom> <seconds>";
            case Verb::Hit:
                return who(cue.Who) && who(cue.To) ? "" : "hit <who> <whom>";
            case Verb::Fling:
                if (!who(cue.Who) || !place())
                    return "fling <who> <forward> <right> [height]";
                if (!(words >> cue.Scale))
                    cue.Scale = 4.0f;
                return "";
            case Verb::Fx:
                return who(cue.Who) && words >> word && (cue.N = EffectNamed(word)) ? "" : "fx <who> <effect>";
            case Verb::Sky:
                if (!(words >> word >> cue.M) || !(cue.N = SkyNamed(word)))
                    return "sky <which> <seconds>";
                return "";
            case Verb::Give:
                return words >> cue.N && sObjectMgr->GetItemTemplate(cue.N) ? "" : "no such item";
            case Verb::Coins:
                return words >> cue.N && cue.N <= 500 ? "" : "coins <copper for each level>";
            case Verb::Ask:
                if (!(words >> cue.N) || cue.N < 5 || cue.N > 40)
                    return "ask <seconds> [gesture]";
                if (words >> word && !(cue.M = AnswerNamed(word)))
                    return "no gesture '" + word + "' to ask for";
                return "";
            default:
                return "";
        }
    }

    // On startup, when the realm knows its creatures. A scene with a mistake in
    // it is left out, and the log says which and why.
    void LoadZoneScenes()
    {
        g_zoneScenes.clear();
        uint32 bad = 0;
        std::set<uint32> zones;
        for (Tales::ZoneText const& zone : Tales::ZoneTexts())
        {
            std::istringstream text(zone.Text);
            ZoneScene* scene = nullptr;
            bool broken = false;
            auto const finish = [&]()
            {
                if (scene && (broken || scene->Cues.empty()))
                {
                    ++bad;
                    g_zoneScenes.pop_back();
                }
                scene = nullptr;
                broken = false;
            };
            for (std::string line; std::getline(text, line); )
            {
                while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
                    line.pop_back();
                size_t const first = line.find_first_not_of(' ');
                if (first == std::string::npos || line[first] == '#')
                    continue;
                line.erase(0, first);
                if (line[0] == '@')
                {
                    finish();
                    scene = &g_zoneScenes.emplace_back();
                    scene->Zone = zone.Zone;
                    std::istringstream head(line.substr(1));
                    std::string word;
                    uint32 size = 0;
                    head >> word >> size;
                    scene->Key = std::string(zone.Key) + "." + word;
                    scene->Size = uint8(size);
                    broken = !size || size > 4;
                    while (head >> word)
                    {
                        if (word == "a" || word == "h")
                            scene->Side = word[0];
                        else if (word.rfind("at=", 0) == 0)
                        {
                            std::istringstream areas(word.substr(3));
                            for (std::string area; std::getline(areas, area, ','); )
                                scene->Areas.push_back(uint32(std::atoi(area.c_str())));
                        }
                        else
                            broken = true;
                    }
                    if (broken)
                        TC_LOG_ERROR("scripts.tales", "Zone scene {}: cannot read '{}'.", scene->Key, line);
                    continue;
                }
                if (!scene)
                    continue;
                Cue cue;
                std::string const wrong = ReadCue(line, *scene, cue);
                if (!wrong.empty())
                {
                    TC_LOG_ERROR("scripts.tales", "Zone scene {} is left out: '{}': {}.", scene->Key, line, wrong);
                    broken = true;
                    continue;
                }
                scene->Costumed |= cue.What == Verb::As;
                scene->Cues.push_back(std::move(cue));
            }
            finish();
        }
        for (ZoneScene const& scene : g_zoneScenes)
            zones.insert(scene.Zone);
        TC_LOG_INFO("scripts.tales", "Tales: {} scenes that only happen in one zone, in {} zones{}.", g_zoneScenes.size(), zones.size(),
            bad ? Trinity::StringFormat("; {} LEFT OUT", bad) : std::string());
    }

    ZoneScene const* ZoneSceneNamed(std::string const& key)
    {
        for (ZoneScene const& scene : g_zoneScenes)
            if (scene.Key == key)
                return &scene;
        return nullptr;
    }

    char const* NameOf(Sketch const& s)
    {
        return s.Script ? s.Script->Key.c_str() : Tales::KeyOf(s.What);
    }

    // --- who has seen what --------------------------------------------------

    void MarkSeen(Player* person, ZoneScene const& scene)
    {
        ForAudience(person, [&scene](Player* one)
        {
            uint32 const account = one->GetSession()->GetAccountId();
            g_zoneSeen[account][scene.Key] = GameTime::GetGameTime();
            if (s_tablesReady && !IsTestPerson(one))
                CharacterDatabase.PExecute("REPLACE INTO character_tales_seen (account, tale, at) VALUES ({}, '{}', {})",
                    account, scene.Key, uint32(GameTime::GetGameTime()));
        });
    }

    bool SeenLately(uint32 account, ZoneScene const& scene)
    {
        auto const who = g_zoneSeen.find(account);
        if (who == g_zoneSeen.end())
            return false;
        auto const what = who->second.find(scene.Key);
        return what != who->second.end() && GameTime::GetGameTime() - what->second < time_t(s_cfg.ZoneRepeatHours) * HOUR;
    }

    bool Fits(ZoneScene const& scene, Player* person)
    {
        if (scene.Zone != person->GetZoneId() || (scene.Side && (scene.Side == 'a') != (person->GetTeam() == ALLIANCE)))
            return false;
        return scene.Areas.empty() || std::find(scene.Areas.begin(), scene.Areas.end(), person->GetAreaId()) != scene.Areas.end();
    }

    // Something this place has for them that they have not seen in a while. What
    // belongs to the very spot they are on goes before what could be anywhere.
    ZoneScene const* PickZoneScene(Player* person)
    {
        std::vector<ZoneScene const*> open;
        for (ZoneScene const& scene : g_zoneScenes)
            if (Fits(scene, person) && !s_cfg.ZoneScenesOff.count(scene.Key) && !SeenLately(person->GetSession()->GetAccountId(), scene))
                open.insert(open.end(), scene.Areas.empty() ? 1 : 4, &scene);
        return open.empty() ? nullptr : Trinity::Containers::SelectRandomContainerElement(open);
    }

    // --- playing ------------------------------------------------------------

    Unit* UnitOf(Sketch const& s, uint8 who)
    {
        if (who == THE_PERSON)
            return Find(s.Person);
        if (who < s.Cast.size())
            return On(s, who);
        if (who >= BEAST && who < BEAST + BEASTS)
            if (Player* bot = On(s, 0))
                return ObjectAccessor::GetCreature(*bot, s.Beasts[who - BEAST]);
        return nullptr;
    }

    template <class Fn>
    void Each(Sketch& s, uint8 who, Fn&& fn)
    {
        if (who != EVERYBODY)
        {
            if (Unit* unit = UnitOf(s, who); unit && unit->IsAlive())
                fn(who, unit);
            return;
        }
        for (uint8 i = 0; i < s.Cast.size(); ++i)
            if (Player* bot = On(s, i); bot && bot->IsAlive())
                fn(i, bot);
    }

    void Blow(Sketch& s, uint8 who, uint8 whom)
    {
        Unit* one = UnitOf(s, who);
        Unit* other = UnitOf(s, whom);
        if (!one || !other || !one->IsAlive())
            return;
        one->HandleEmoteCommand(who < BEAST ? EMOTE_ONESHOT_ATTACK1H : EMOTE_ONESHOT_ATTACK_UNARMED);
        // It lands a moment after it is struck. In front of whatever is queued.
        ObjectGuid const guid = other->GetGUID();
        auto const at = std::find_if(s.Beats.begin(), s.Beats.end(), [](std::pair<uint32, Turn> const& beat) { return beat.first > Now() + 350; });
        s.Beats.insert(at, { Now() + 350, [guid](Sketch& t)
        {
            if (Player* bot = On(t, 0))
                if (Unit* unit = ObjectAccessor::GetUnit(*bot, guid); unit && unit->IsAlive())
                    unit->HandleEmoteCommand(EMOTE_ONESHOT_WOUND);
        } });
    }

    void SetUp(Sketch& s, Cue const& cue)
    {
        Player* bot = On(s, 0);
        if (!bot || cue.Who < BEAST || cue.Who >= BEAST + BEASTS)
            return;
        Position at = Spot(s, cue.F, cue.R);
        at.SetOrientation(Position::NormalizeOrientation(s.O + cue.T));
        Creature* beast = bot->SummonCreature(cue.N, at, TEMPSUMMON_TIMED_DESPAWN, 240s);
        if (!beast)
            return;
        // What it looks like, and nothing of what it would do.
        beast->AIM_Initialize(new NullCreatureAI(beast));
        beast->SetFaction(FACTION_FRIENDLY);
        beast->SetReactState(REACT_PASSIVE);
        beast->SetUnitFlag(UNIT_FLAG_NON_ATTACKABLE);
        beast->SetImmuneToAll(true);
        beast->ReplaceAllNpcFlags(UNIT_NPC_FLAG_NONE);
        beast->RemoveAurasByType(SPELL_AURA_MOD_STEALTH);
        beast->RemoveAurasByType(SPELL_AURA_MOD_INVISIBILITY);
        beast->GetMotionMaster()->Clear();
        beast->GetMotionMaster()->MoveIdle();
        if (cue.Scale != 1.0f)
            beast->SetObjectScale(beast->GetObjectScale() * cue.Scale);
        ObjectGuid& slot = s.Beasts[cue.Who - BEAST];
        if (Creature* old = ObjectAccessor::GetCreature(*bot, slot))
            old->DespawnOrUnsummon();
        slot = beast->GetGUID();
    }

    void Travel(Sketch& s, Cue const& cue, bool walk)
    {
        Each(s, cue.Who, [&](uint8 who, Unit* unit)
        {
            if (who < BEAST)
            {
                s.Led[who] = true;
                Go(s, who, cue.F, cue.R, cue.T, walk);
                return;
            }
            Position const at = Spot(s, cue.F, cue.R);
            Creature* beast = unit->ToCreature();
            beast->SetWalk(walk);
            beast->GetMotionMaster()->Clear();
            if (cue.Turned)
                beast->GetMotionMaster()->MovePoint(1, at, true, Position::NormalizeOrientation(s.O + cue.T));
            else
                beast->GetMotionMaster()->MovePoint(1, at);
        });
    }

    void Throw(Sketch& s, Cue const& cue)
    {
        Each(s, cue.Who, [&](uint8 who, Unit* unit)
        {
            Position const at = Spot(s, cue.F, cue.R);
            float const far = std::max(1.0f, unit->GetExactDist2d(at));
            constexpr float gravity = 19.29f;       // the client's own
            float const speedZ = std::sqrt(2.0f * gravity * std::clamp(cue.Scale, 1.0f, 25.0f));
            float const seconds = 2.0f * speedZ / gravity;
            if (who < BEAST)
            {
                // It stays where it is as far as its orders go, until it has come down.
                PveManager::SceneOrder& order = s.Orders[who];
                order.Face.Clear();
                order.Reach = far + 12.0f;
                Order(s, who);
                s.Led[who] = true;
                float const facing = unit->GetOrientation();
                uint32 const down = Now() + uint32(seconds * 1000.0f) + 150;
                auto const place = std::find_if(s.Beats.begin(), s.Beats.end(), [down](std::pair<uint32, Turn> const& beat) { return beat.first > down; });
                s.Beats.insert(place, { down, [who, at, facing](Sketch& t)
                {
                    PveManager::SceneOrder& landed = t.Orders[who];
                    landed = PveManager::SceneOrder();
                    landed.X = at.GetPositionX();
                    landed.Y = at.GetPositionY();
                    landed.Z = at.GetPositionZ();
                    landed.O = facing;
                    landed.Reach = 4.0f;
                    Order(t, who);
                } });
            }
            unit->GetMotionMaster()->MoveJump(at, far / seconds, speedZ);
        });
    }

    void Speech(Sketch& s, uint8 who, std::string const& text, uint32 gesture, bool shout, bool atYou)
    {
        Unit* unit = UnitOf(s, who);
        if (!unit || !unit->IsAlive())
            return;
        // Whoever has nothing better to look at looks at whoever is talking.
        for (uint8 i = 0; i < s.Cast.size(); ++i)
            if (Player* bot = On(s, i); bot && bot->IsAlive() && !s.Led[i] && bot->IsStandState())
            {
                if (i != who)
                    Gaze(s, i, unit->GetGUID());
                else if (atYou)
                    Gaze(s, i, s.Person);
            }
        if (who < BEAST)
        {
            Utter(s, who, text, Emote(gesture), shout);
            return;
        }
        if (atYou)
            if (Player* person = Find(s.Person))
                unit->SetFacingToObject(person);
        if (shout)
            unit->Yell(text, LANG_UNIVERSAL);
        else
            unit->Say(text, LANG_UNIVERSAL);
        if (gesture)
            unit->HandleEmoteCommand(Emote(gesture));
        TC_LOG_INFO("scripts.tales", "{}: {}", unit->GetName(), text);
    }

    std::string FillIn(Sketch const& s, std::string const& text)
    {
        std::string out = text;
        static char const* const tokens[] = { "{0}", "{1}", "{2}", "{3}" };
        for (size_t i = 0; i < s.Names.size() && i < std::size(tokens); ++i)
            for (size_t at = out.find(tokens[i]); at != std::string::npos; at = out.find(tokens[i], at))
                out.replace(at, 3, s.Names[i]);
        Player* person = Find(s.Person);
        return person ? Fill(out, person, s.Cast[0], s.Names[0], s.Other, "") : out;
    }

    void PerformCue(Sketch& s, Cue const& cue)
    {
        switch (cue.What)
        {
            case Verb::As:
                Each(s, cue.Who, [&](uint8 who, Unit* unit)
                {
                    Look& look = g_looks[s.Cast[who].GetRawValue()];
                    look = Look();
                    look.Display = cue.N;
                    look.Scale = cue.Scale;
                    PutOn(unit->ToPlayer(), look);
                });
                return;
            case Verb::Size:
                Each(s, cue.Who, [&](uint8 who, Unit* unit)
                {
                    if (who < BEAST)
                    {
                        Look& look = g_looks[s.Cast[who].GetRawValue()];
                        if (!look.Display)
                            look.Display = unit->GetDisplayId();
                        look.Scale = cue.Scale;
                    }
                    unit->SetObjectScale(cue.Scale);
                });
                return;
            case Verb::Off:
                Each(s, cue.Who, [&](uint8 who, Unit* unit)
                {
                    if (who >= BEAST)
                        return;
                    g_looks.erase(s.Cast[who].GetRawValue());
                    TakeOff(unit->ToPlayer());
                });
                return;
            case Verb::Hide:
            case Verb::Show:
                Each(s, cue.Who, [&](uint8 who, Unit* unit)
                {
                    bool const hidden = cue.What == Verb::Hide;
                    if (who >= BEAST)
                        return unit->SetVisible(!hidden);
                    Look& look = g_looks[s.Cast[who].GetRawValue()];
                    look.Hidden = hidden;
                    PutOn(unit->ToPlayer(), look);
                });
                return;
            case Verb::Prop:
                return PutDown(s, cue.N, cue.F, cue.R);
            case Verb::Clear:
                if (Player* bot = On(s, 0))
                    for (ObjectGuid const& guid : s.Things)
                        if (GameObject* thing = bot->GetMap()->GetGameObject(guid))
                            thing->DespawnOrUnsummon();
                s.Things.clear();
                return;
            case Verb::Beast:
                return SetUp(s, cue);
            case Verb::Gone:
                if (Unit* unit = UnitOf(s, cue.Who); unit && unit->ToCreature())
                {
                    unit->ToCreature()->DespawnOrUnsummon();
                    s.Beasts[cue.Who - BEAST].Clear();
                }
                return;
            case Verb::Go:
            case Verb::Run:
                return Travel(s, cue, cue.What == Verb::Go);
            case Verb::Look:
                Each(s, cue.Who, [&](uint8 who, Unit* unit)
                {
                    Unit* at = cue.Turned ? nullptr : UnitOf(s, cue.To);
                    if (who < BEAST)
                    {
                        s.Led[who] = true;
                        if (cue.Turned)
                            Glance(s, who, cue.T);
                        else if (at)
                            Gaze(s, who, at->GetGUID());
                    }
                    else if (cue.Turned)
                        unit->SetFacingTo(Position::NormalizeOrientation(s.O + cue.T));
                    else if (at)
                        unit->SetFacingToObject(at);
                });
                return;
            case Verb::Pose:
                Each(s, cue.Who, [&](uint8, Unit* unit) { unit->SetStandState(UnitStandStateType(cue.N)); });
                return;
            case Verb::Do:
                Each(s, cue.Who, [&](uint8, Unit* unit) { unit->HandleEmoteCommand(Emote(cue.N)); });
                return;
            case Verb::Keep:
                Each(s, cue.Who, [&](uint8, Unit* unit) { unit->SetUInt32Value(UNIT_NPC_EMOTESTATE, cue.N); });
                return;
            case Verb::Hit:
                return Blow(s, cue.Who, cue.To);
            case Verb::Kill:
                Each(s, cue.Who, [&](uint8 who, Unit* unit)
                {
                    // Nobody's kill, and nothing on it. A bot only lies down.
                    if (who < BEAST)
                        unit->SetStandState(UNIT_STAND_STATE_DEAD);
                    else
                        unit->KillSelf(false);
                });
                return;
            case Verb::Fling:
                return Throw(s, cue);
            case Verb::Draw:
            case Verb::Sheathe:
                Each(s, cue.Who, [&](uint8, Unit* unit) { unit->SetSheath(cue.What == Verb::Draw ? SHEATH_STATE_MELEE : SHEATH_STATE_UNARMED); });
                return;
            case Verb::Fx:
                Each(s, cue.Who, [&](uint8, Unit* unit) { unit->SendPlaySpellVisual(cue.N); });
                return;
            case Verb::Sky:
                if (Player* person = Find(s.Person))
                {
                    if (!s.Sky)
                        s.Sky = Atmosphere::NewOwner();
                    Atmosphere::Mood mood;
                    mood.Light = cue.N;
                    mood.InMs = 2500;
                    ForAudience(person, [&](Player* one) { Atmosphere::Put(one, s.Sky, mood, cue.M); });
                }
                return;
            case Verb::Ghost:
                Each(s, cue.Who, [&](uint8, Unit* unit) { Atmosphere::Wear(unit, Atmosphere::LOOK_GHOST, 4 * MINUTE); });
                s.Ghosts = true;
                return;
            case Verb::Give:
            case Verb::Coins:
                if (Player* person = Find(s.Answerer.IsEmpty() ? s.Person : s.Answerer))
                {
                    if (cue.What == Verb::Give)
                        person->AddItem(cue.N, 1);
                    else if (uint32 const copper = cue.N * person->GetLevel())
                        Give(person, copper);
                }
                return;
            default:
                return;
        }
    }

    size_t CueFrom(ZoneScene const& scene, size_t from, Verb what)
    {
        while (from < scene.Cues.size() && scene.Cues[from].What != what && scene.Cues[from].What != Verb::Then)
            ++from;
        return from;
    }

    // Lays out everything from one cue to another. A question ends it: what
    // comes after that is laid out when it has been answered.
    void QueueCues(Sketch& s, size_t from, size_t to)
    {
        ZoneScene const& scene = *s.Script;
        for (size_t i = from; i < to && i < scene.Cues.size(); ++i)
        {
            Cue const& cue = scene.Cues[i];
            switch (cue.What)
            {
                case Verb::Say:
                {
                    ++s.Unsaid;
                    std::string const text = FillIn(s, cue.Text);
                    Then(s, 0, [&cue, text](Sketch& t)
                    {
                        if (t.Unsaid)
                            --t.Unsaid;
                        Speech(t, cue.Who, text, cue.N, cue.Shout, cue.AtYou);
                    });
                    // A question can be answered as soon as it has been asked; the time to read it comes on top. Whoever asks
                    // may still nod off or sit down after it, which must not keep the answer waiting either.
                    size_t ask = i + 1;
                    while (ask < scene.Cues.size() && scene.Cues[ask].What == Verb::Pose)
                        ++ask;
                    if (ask < scene.Cues.size() && scene.Cues[ask].What == Verb::Ask)
                        s.Cursor += ask == i + 1 ? 400 : 1500;
                    else
                        s.Cursor += std::clamp<uint32>(1300 + uint32(text.size()) * 42, 1800, 7000);
                    break;
                }
                case Verb::Wait:
                    Then(s, cue.N, nullptr);
                    break;
                case Verb::Brawl:
                    Then(s, 0, [&cue](Sketch& t)
                    {
                        for (uint8 who : { cue.Who, cue.To })
                            if (who < BEAST)
                            {
                                t.Led[who] = true;
                                if (Player* bot = On(t, who))
                                    bot->SetSheath(SHEATH_STATE_MELEE);
                                if (Unit* other = UnitOf(t, who == cue.Who ? cue.To : cue.Who))
                                    Gaze(t, who, other->GetGUID());
                            }
                            else if (Unit* beast = UnitOf(t, who))
                                if (Unit* other = UnitOf(t, who == cue.Who ? cue.To : cue.Who))
                                    beast->SetFacingToObject(other);
                    });
                    for (uint32 blow = 0; blow < cue.N; ++blow)
                        Then(s, 1000, [&cue, blow](Sketch& t) { Blow(t, blow % 2 ? cue.To : cue.Who, blow % 2 ? cue.Who : cue.To); });
                    Then(s, 900, nullptr);
                    break;
                case Verb::Ask:
                    Then(s, 0, [i](Sketch& t)
                    {
                        Cue const& asked = t.Script->Cues[i];
                        t.AskedAt = i;
                        t.AskWants = asked.M;
                        t.AskUntil = Now() + (asked.N + 4) * IN_MILLISECONDS;
                        for (uint8 who = 0; who < t.Cast.size(); ++who)
                            if (!t.Led[who])
                                Gaze(t, who, t.Person);
                    });
                    return;
                case Verb::Yes:
                case Verb::No:
                case Verb::Then:
                    break;
                default:
                    Then(s, 0, [&cue](Sketch& t) { PerformCue(t, cue); });
                    break;
            }
        }
    }

    // The question is over, one way or the other.
    void Answered(Sketch& s, bool yes)
    {
        size_t const asked = s.AskedAt;
        s.AskUntil = 0;
        s.Cursor = Now() + 900;
        ZoneScene const& scene = *s.Script;
        size_t const onYes = CueFrom(scene, asked, Verb::Yes);
        size_t const onNo = CueFrom(scene, asked, Verb::No);
        size_t tail = asked;
        while (tail < scene.Cues.size() && scene.Cues[tail].What != Verb::Then)
            ++tail;
        if (yes)
            QueueCues(s, onYes, std::min(onNo, tail));
        else
            QueueCues(s, onNo, tail);
        QueueCues(s, tail, scene.Cues.size());
    }

    void PlayZoneScene(Sketch& s)
    {
        ZoneScene const& scene = *s.Script;
        if (Player* person = Find(s.Person))
            MarkSeen(person, scene);
        if (s.Names.size() > 1)
            s.Other = s.Names[1];
        // Whoever is not told where to begin takes the place that goes with the number of them.
        static constexpr float kPlaces[4][4][2] =
        {
            { { 0.0f, 0.0f } },
            { { 0.0f, -2.0f }, { 0.0f, 2.0f } },
            { { -1.8f, 0.0f }, { 0.5f, -2.4f }, { 0.5f, 2.4f } },
            { { -2.0f, -1.6f }, { -2.0f, 1.6f }, { 0.6f, -3.0f }, { 0.6f, 3.0f } },
        };
        size_t opening = 0;
        std::set<uint8> placed;
        while (opening < scene.Cues.size() && (scene.Cues[opening].What == Verb::Go || scene.Cues[opening].What == Verb::Run ||
            scene.Cues[opening].What == Verb::Prop || scene.Cues[opening].What == Verb::Beast || scene.Cues[opening].What == Verb::As ||
            scene.Cues[opening].What == Verb::Hide || scene.Cues[opening].What == Verb::Ghost || scene.Cues[opening].What == Verb::Sky))
        {
            if (scene.Cues[opening].What == Verb::Go || scene.Cues[opening].What == Verb::Run)
                placed.insert(scene.Cues[opening].Who);
            ++opening;
        }
        for (uint8 i = 0; i < s.Cast.size(); ++i)
            if (!placed.count(i) && !placed.count(EVERYBODY))
                Go(s, i, kPlaces[s.Cast.size() - 1][i][0], kPlaces[s.Cast.size() - 1][i][1]);
        QueueCues(s, 0, opening);
        Then(s, 2300, [](Sketch& t)
        {
            for (uint8 i = 0; i < t.Cast.size(); ++i)
                if (t.Cast.size() > 1 && !t.Led[i])
                    Gaze(t, i, t.Cast[i ? 0 : 1]);
        });
        QueueCues(s, opening, scene.Cues.size());
    }

    // What they wear before anybody has seen them.
    void DressForZone(Sketch& s)
    {
        for (Cue const& cue : s.Script->Cues)
        {
            if (cue.What == Verb::As || cue.What == Verb::Hide)
                PerformCue(s, cue);
            else if (cue.What != Verb::Go && cue.What != Verb::Run && cue.What != Verb::Prop && cue.What != Verb::Beast)
                break;
        }
    }

    // Somebody near a question has made a gesture. True when it was for this.
    bool ZoneAnswer(Player* person, ObjectGuid target, Answer answer, uint32 textEmote)
    {
        // Two may be asking side by side: the one that is there for them comes first.
        std::vector<Sketch*> asking;
        for (Sketch& s : g_sketches)
            if (s.AskUntil && s.Now == Sketch::Stage::Playing)
                asking.insert(s.Person == person->GetGUID() ? asking.begin() : asking.end(), &s);
        for (Sketch* asked : asking)
        {
            Sketch& s = *asked;
            Player* lead = On(s, 0);
            if (!lead || lead->GetMap() != person->GetMap() || lead->GetExactDist2d(person) > 40.0f)
                continue;
            if (!target.IsEmpty() && target != person->GetGUID() && std::find(s.Cast.begin(), s.Cast.end(), target) == s.Cast.end() &&
                std::find(s.Beasts.begin(), s.Beasts.end(), target) == s.Beasts.end())
                continue;
            bool const clapped = s.AskWants == TEXT_EMOTE_CLAP && textEmote == TEXT_EMOTE_APPLAUD;
            bool const yes = s.AskWants ? textEmote == s.AskWants || clapped : answer == Answer::Yes;
            if (!yes && answer != Answer::No && answer != Answer::Mock)
                continue;
            // A wrong gesture is no answer, a plain no is one.
            if (!yes && s.AskWants && textEmote != TEXT_EMOTE_NO && textEmote != 0)
                continue;
            s.Answerer = person->GetGUID();
            TC_LOG_INFO("scripts.tales", "Aside {} ({}): {} says {}.", s.Id, NameOf(s), person->GetName(), yes ? "yes" : "no");
            Answered(s, yes);
            return true;
        }
        return false;
    }

    void TidyUp(Sketch& s)
    {
        if (s.Sky)
            Atmosphere::LiftAll(s.Sky);
        if (s.Ghosts)
            for (ObjectGuid const& guid : s.Cast)
                if (Player* bot = Find(guid))
                    Atmosphere::TakeOff(bot, Atmosphere::LOOK_GHOST);
        for (ObjectGuid const& guid : s.Cast)
            if (Player* bot = Find(guid); bot && bot->IsAlive() && !bot->IsInCombat())
                bot->SetSheath(SHEATH_STATE_UNARMED);
        if (Player* bot = On(s, 0))
            for (ObjectGuid const& guid : s.Beasts)
                if (Creature* beast = bot->GetMap()->GetCreature(guid))
                    beast->DespawnOrUnsummon();
    }
