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

// The adventures: four of the small events, gone on with. Part of custom_tales.cpp,
// included in the middle of it, after the pictures they begin as.
//
// Each begins as the small event it always was. Near the end of that somebody
// asks for more, and only a nod makes it a quest: no window, it is just in the
// log from then on, with a mark on the map. Whoever shakes their head gets the
// event as it used to be.
//
//   Adventure   how far one person is with one of them. Saved, and it outlives
//               the scenes: chapters are hours apart, and a lost fight or a
//               logout only means that the same chapter is staged again.
//   Stage       (HuntStage...) what the next scene of it needs: who, in what
//               costume, standing where. A scene is at a site, where it waits
//               for them, or it is a visit, and comes to them like any tale.
//   Play, Tick, Answered, Clicked, Yielded, Won, Struck
//               what happens in it. RunStory calls them.
//
// None of it goes through RunScene, whose rules are for events that are over in
// two minutes. Everybody in a scene has a role, and the words go by name
// ("hunt.bait", custom_tales_adventures_lines.cpp) instead of by moment.
//
// Nobody starts a fight with somebody who is not at war: every one of these
// says that there will be fighting before it asks for the nod.

    constexpr uint32 QUEST_HUNT_TREES     = 306500;     // tools/tales/adventures.py writes them
    constexpr uint32 QUEST_HUNT_TRAP      = 306501;
    constexpr uint32 QUEST_HUNT_RUN       = 306502;
    constexpr uint32 QUEST_FAMILY_DEBT    = 306503;
    constexpr uint32 QUEST_FAMILY_REGARDS = 306504;
    constexpr uint32 QUEST_FAMILY_TABLE   = 306505;
    constexpr uint32 QUEST_FAMILY_CHAIR   = 306506;
    constexpr uint32 QUEST_MACHINE_COME   = 306507;
    constexpr uint32 QUEST_MACHINE_STOP   = 306508;
    constexpr uint32 QUEST_MACHINE_HOT    = 306509;
    constexpr uint32 QUEST_WITNESS_THREE  = 306510;
    constexpr uint32 QUEST_WITNESS_TREE   = 306511;

    // The invisible creatures whose deaths the objectives count.
    constexpr uint32 CreditOf(uint32 quest, uint8 objective)
    {
        return StoryQuests::FIRST + (quest - StoryQuests::FIRST) * 4 + objective;
    }

    namespace Prop
    {
        constexpr uint32 Rope      = 306500;            // these four can be clicked
        constexpr uint32 Powder    = 306501;
        constexpr uint32 Log       = 306502;
        constexpr uint32 Fuse      = 306503;
        constexpr uint32 Rowboat   = 306510;            // and these are only there
        constexpr uint32 FishRack  = 306511;
        constexpr uint32 Barrel    = 306512;
        constexpr uint32 Table     = 306513;
        constexpr uint32 Chair     = 306514;
        constexpr uint32 BigChair  = 306515;
        constexpr uint32 Cheese    = 306516;
        constexpr uint32 Grave     = 306517;
        constexpr uint32 Dirt      = 306518;
        constexpr uint32 Gallows   = 306519;
        constexpr uint32 Forge     = 306520;
        constexpr uint32 Bonfire   = 306521;
        constexpr uint32 Kegs      = 306522;
        constexpr uint32 HangLog   = 306523;
        constexpr uint32 CookFire  = 306524;
    }

    struct Site
    {
        float X = 0.0f, Y = 0.0f, Z = 0.0f;
    };

    struct Adventure
    {
        uint32 Person = 0;
        Tale What = Tale::Any;
        uint8 Stage = 0;
        uint32 Quest = 0;               // in their log now
        uint32 MapId = 0;
        uint32 Choices = 0;             // what they did, for later
        std::vector<uint32> Bots;       // who plays whom, by the tale's own roles
        std::vector<Site> Sites;
        time_t NotBefore = 0;
        time_t At = 0;
        bool Over = false;              // told. Kept, so that it does not begin again next week
        bool Testing = false;
        // And this is not saved.
        std::vector<ObjectGuid> With;   // whoever was there when it began, and has it in the log too
        uint32 NextTry = 0;
        uint32 Refused = 0;             // the nods it did not get
        uint32 Sent = 0;                // how often somebody was sent after them
        uint32 Short = 0;               // how often there was nobody of the right kind
        uint32 Since = 0;               // waiting that long for somebody who is in it already
    };
    std::list<Adventure> g_adventures;  // world thread

    // Whether somebody else's adventure has a part for it, and is not over.
    bool IsPromised(Player const* bot, Adventure const* but)
    {
        uint32 const low = bot->GetGUID().GetCounter();
        return std::any_of(g_adventures.begin(), g_adventures.end(), [&](Adventure const& a)
            { return &a != but && !a.Over && std::find(a.Bots.begin(), a.Bots.end(), low) != a.Bots.end(); });
    }

    Adventure* AdventureOf(ObjectGuid person, Tale tale)
    {
        for (Adventure& a : g_adventures)
            if (a.Person == person.GetCounter() && a.What == tale)
                return &a;
        return nullptr;
    }

    Adventure* StoryOf(Scene const& scene)
    {
        return AdventureOf(scene.Person, scene.What);
    }

    void SaveStory(Adventure& a)
    {
        a.At = GameTime::GetGameTime();
        if (!s_tablesReady || a.Testing)
            return;
        std::string bots, sites;
        for (uint32 const bot : a.Bots)
            bots += (bots.empty() ? "" : " ") + std::to_string(bot);
        for (Site const& site : a.Sites)
            sites += Trinity::StringFormat("{}{:.2f} {:.2f} {:.2f}", sites.empty() ? "" : " ", site.X, site.Y, site.Z);
        CharacterDatabase.PExecute("REPLACE INTO character_tales_adventure (person, tale, stage, quest, map, choices, bots, sites, notBefore, at, finished) "
            "VALUES ({}, '{}', {}, {}, {}, {}, '{}', '{}', {}, {}, {})", a.Person, Tales::KeyOf(a.What), uint32(a.Stage), a.Quest, a.MapId,
            a.Choices, bots, sites, uint32(a.NotBefore), uint32(a.At), a.Over ? 1 : 0);
    }

    Scene* SceneOf(ObjectGuid bot, size_t& who);
    bool Eligible(Player* person);
    bool InQuietPlace(Player const* person);
    void RunBeats(Scene& scene);
    void LogRefusals(Scene const& scene, Player* person);
    PveManager::SceneLanding LandNear(Scene& scene, Player* person);

    // --- who it is for ----------------------------------------------------------

    template<typename Fn>
    void ForCompany(Adventure const& a, Fn&& fn)
    {
        if (Player* person = Find(ObjectGuid::Create<HighGuid::Player>(a.Person)))
            fn(person);
        for (ObjectGuid const guid : a.With)
            if (Player* one = Find(guid))
                fn(one);
    }

    bool IsCompany(Adventure const& a, ObjectGuid person)
    {
        return person.GetCounter() == a.Person || std::find(a.With.begin(), a.With.end(), person) != a.With.end();
    }

    // --- the quest in their log --------------------------------------------------

    void TakeQuest(Player* one, uint32 quest)
    {
        StoryQuests::Clear(one->GetGUID(), quest);
        if (one->GetQuestStatus(quest) == QUEST_STATUS_NONE)
            return;
        uint16 const slot = one->FindQuestSlot(quest);
        one->RemoveTimedQuest(quest);
        one->AbandonQuest(quest);
        one->RemoveActiveQuest(quest);
        if (slot < MAX_QUEST_LOG_SIZE)
            one->SetQuestSlot(slot, 0);
        sScriptMgr->OnQuestStatusChange(one, quest);
    }

    void DropQuest(Adventure& a)
    {
        if (!a.Quest)
            return;
        ForCompany(a, [&a](Player* one) { TakeQuest(one, a.Quest); });
        a.Quest = 0;
    }

    // The flag on the small map, until they have been there.
    void FlagOnMap(Player* one, Quest const* quest, float x, float y)
    {
        WorldPacket data(SMSG_GOSSIP_POI, 4 + 4 + 4 + 4 + 4 + 30);
        data << uint32(99);
        data << float(x) << float(y);
        data << uint32(7);
        data << uint32(0);
        data << quest->GetTitle();
        one->SendDirectMessage(&data);
    }

    void GiveQuest(Adventure& a, uint32 quest, std::vector<Site> const& marks)
    {
        DropQuest(a);
        a.Quest = quest;
        Quest const* proto = sObjectMgr->GetQuestTemplate(quest);
        std::vector<StoryQuests::Place> places;
        for (size_t i = 0; i < marks.size(); ++i)
            places.push_back({ uint8(i), a.MapId, marks[i].X, marks[i].Y });
        if (proto)
            ForCompany(a, [&](Player* one)
            {
                StoryQuests::Set(one->GetGUID(), quest, places);
                if (one->GetQuestStatus(quest) != QUEST_STATUS_NONE || one->FindQuestSlot(0) >= MAX_QUEST_LOG_SIZE)
                    return;
                one->AddQuest(proto, nullptr);
                if (!marks.empty() && one->GetMapId() == a.MapId)
                    FlagOnMap(one, proto, marks[0].X, marks[0].Y);
            });
        SaveStory(a);
        TC_LOG_INFO("scripts.tales", "{} has the quest {} \"{}\".", a.Person, quest, proto ? proto->GetTitle() : "MISSING");
    }

    // Which places a quest is about, and the quest that goes with a stage.
    std::vector<Site> MarksFor(Adventure const& a, uint32 quest)
    {
        auto const at = [&a](size_t i) { return i < a.Sites.size() ? std::vector<Site>{ a.Sites[i] } : std::vector<Site>(); };
        switch (quest)
        {
            case QUEST_HUNT_TREES:
            case QUEST_FAMILY_DEBT:
            case QUEST_MACHINE_COME:
            case QUEST_MACHINE_HOT:     return at(0);
            case QUEST_HUNT_TRAP:       return a.Sites.empty() ? std::vector<Site>() : std::vector<Site>{ a.Sites[0], a.Sites[0] };
            case QUEST_FAMILY_REGARDS:  return at(1);
            case QUEST_FAMILY_TABLE:    return at(2);
            case QUEST_WITNESS_THREE:   return a.Sites.size() < 3 ? std::vector<Site>() : std::vector<Site>(a.Sites.begin(), a.Sites.begin() + 3);
            case QUEST_WITNESS_TREE:    return at(3);
            default:                    return {};
        }
    }

    std::vector<StoryQuests::Place> MarksOf(Adventure const& a)
    {
        std::vector<StoryQuests::Place> places;
        for (Site const& site : MarksFor(a, a.Quest))
            places.push_back({ uint8(places.size()), a.MapId, site.X, site.Y });
        return places;
    }

    uint32 QuestAt(Adventure const& a)
    {
        static constexpr uint32 kHunt[] = { 0, QUEST_HUNT_TREES, QUEST_HUNT_TRAP };
        static constexpr uint32 kFamily[] = { 0, QUEST_FAMILY_DEBT, 0, QUEST_FAMILY_REGARDS, 0, QUEST_FAMILY_TABLE, 0 };
        static constexpr uint32 kMachine[] = { 0, QUEST_MACHINE_COME, QUEST_MACHINE_STOP, QUEST_MACHINE_STOP, QUEST_MACHINE_HOT };
        static constexpr uint32 kWitness[] = { 0, QUEST_WITNESS_THREE, QUEST_WITNESS_TREE, 0 };
        auto const at = [&a](auto const& quests) { return a.Stage < std::size(quests) ? quests[a.Stage] : 0u; };
        switch (a.What)
        {
            case Tale::Hunt:    return at(kHunt);
            case Tale::Family:  return at(kFamily);
            case Tale::Machine: return at(kMachine);
            default:            return at(kWitness);
        }
    }

    void Credit(Adventure const& a, uint8 objective)
    {
        if (!a.Quest)
            return;
        ForCompany(a, [&](Player* one)
        {
            if (one->GetQuestStatus(a.Quest) == QUEST_STATUS_INCOMPLETE)
                one->KilledMonsterCredit(CreditOf(a.Quest, objective));
        });
    }

    // Done, and paid for, wherever they stand.
    void FinishQuest(Adventure& a)
    {
        uint32 const quest = a.Quest;
        Quest const* proto = quest ? sObjectMgr->GetQuestTemplate(quest) : nullptr;
        a.Quest = 0;
        if (!proto)
            return;
        ForCompany(a, [&](Player* one)
        {
            StoryQuests::Clear(one->GetGUID(), quest);
            if (one->GetQuestStatus(quest) == QUEST_STATUS_INCOMPLETE)
                one->CompleteQuest(quest);
            if (one->GetQuestStatus(quest) == QUEST_STATUS_COMPLETE)
                one->RewardQuest(proto, 0, one, true);
            else
                TakeQuest(one, quest);
        });
        TC_LOG_INFO("scripts.tales", "{} has finished the quest {} \"{}\".", a.Person, quest, proto->GetTitle());
    }

    // --- beginning, and being over ------------------------------------------------

    uint32 FirstQuestOf(Tale tale)
    {
        switch (tale)
        {
            case Tale::Hunt:    return QUEST_HUNT_TREES;
            case Tale::Family:  return QUEST_FAMILY_DEBT;
            case Tale::Machine: return QUEST_MACHINE_COME;
            case Tale::Witness: return QUEST_WITNESS_THREE;
            default:            return 0;
        }
    }

    bool MayBegin(Player* person, Tale tale)
    {
        if (!s_cfg.Adventures || s_cfg.Off.count(tale) || !person || !person->IsAlive() || person->InBattleground() ||
            !sObjectMgr->GetQuestTemplate(FirstQuestOf(tale)) || person->FindQuestSlot(0) >= MAX_QUEST_LOG_SIZE)
            return false;
        for (Adventure const& a : g_adventures)
            if (a.Person == person->GetGUID().GetCounter() && (a.What == tale || (a.Quest && !a.Over)))
                return false;       // it is in the middle of that, or of another
        return true;
    }

    // The small event they are in becomes this.
    Adventure& BeginStory(Scene& scene, Tale tale)
    {
        Player* person = PersonOf(scene);
        scene.What = tale;
        scene.Gifted = true;
        Adventure& a = g_adventures.emplace_back();
        a.Person = scene.Person.GetCounter();
        a.What = tale;
        a.Testing = scene.Testing;
        a.MapId = person ? person->GetMapId() : 0;
        for (Actor const& actor : scene.Cast)
            a.Bots.push_back(actor.Guid.GetCounter());
        if (person)
            for (Player* one : PartyOf(person))
                if (one->IsInWorld() && one->GetMap() == person->GetMap() && one->GetDistance(person) < 80.0f)
                    a.With.push_back(one->GetGUID());
        ClearBeats(scene);
        scene.OnYes = scene.OnNo = scene.OnQuiet = nullptr;
        Enter(scene, Phase::Play);
        TC_LOG_INFO("scripts.tales", "Tale {} goes on: the adventure {} begins for {}{}.", scene.Id, Tales::KeyOf(tale), scene.PersonName,
            a.With.empty() ? "" : ", and company");
        return a;
    }

    void StoryOver(Adventure& a)
    {
        DropQuest(a);
        a.Over = true;
        SaveStory(a);
        TC_LOG_INFO("scripts.tales", "The adventure {} is over for {} ({} at stage {}).", Tales::KeyOf(a.What), a.Person, a.Choices, uint32(a.Stage));
    }

    void NextChapter(Adventure& a, uint8 stage, uint32 minutes)
    {
        a.Stage = stage;
        a.NextTry = Now() + 5 * IN_MILLISECONDS;
        // Half as long again, or half as long.
        a.NotBefore = minutes ? GameTime::GetGameTime() + time_t(minutes * MINUTE * frand(0.6f, 1.4f)) : 0;
        SaveStory(a);
    }

    // --- somewhere for it to happen --------------------------------------------------

    // Places a walk away: dry, flat and under the sky, in the same zone, beside
    // where something small lives and with nobody at home. Not where they are
    // standing, so that nobody is seen arriving.
    bool FindSites(Player* person, size_t count, float nearest, float furthest, float apart, std::vector<Site>& sites)
    {
        Map* map = person->GetMap();
        struct Spot { Position At; bool Busy; bool Strong; bool Calm; };
        std::vector<Spot> around;
        std::vector<size_t> bases;
        for (auto const& [spawnId, data] : sObjectMgr->GetAllCreatureData())
        {
            if (data.mapId != person->GetMapId() || !(data.phaseMask & PHASEMASK_NORMAL))
                continue;
            float const yards = person->GetExactDist2d(data.spawnPoint);
            CreatureTemplate const* proto = yards < furthest + 90.0f ? sObjectMgr->GetCreatureTemplate(data.id) : nullptr;
            if (!proto || proto->type == CREATURE_TYPE_CRITTER)
                continue;
            Spot const spot{ data.spawnPoint, proto->npcflag != 0, proto->rank != 0 || proto->maxlevel > person->GetLevel() + 4, false };
            if (!spot.Busy && !spot.Strong && yards > nearest - 15.0f && yards < furthest + 15.0f)
                bases.push_back(around.size());
            around.push_back(spot);
        }
        Trinity::Containers::RandomShuffle(bases);

        // Around each of them in turn, and then again on another side of it: in the hills most of it is too steep.
        size_t const most = std::min<size_t>(bases.size() * 6, 600);
        for (size_t tries = 0; tries < most && sites.size() < count; ++tries)
        {
            Position const& from = around[bases[tries % bases.size()]].At;
            float const turn = frand(0.0f, 2.0f * float(M_PI)), step = frand(17.0f, 27.0f);
            float const x = from.GetPositionX() + step * std::cos(turn), y = from.GetPositionY() + step * std::sin(turn);
            float const away = person->GetExactDist2d(x, y);
            if (away < nearest || away > furthest ||
                std::any_of(sites.begin(), sites.end(), [&](Site const& other) { return std::hypot(other.X - x, other.Y - y) < apart; }))
                continue;
            if (std::any_of(around.begin(), around.end(), [&](Spot const& spot)
                {
                    float const yards = spot.At.GetExactDist2d(x, y);
                    return yards < (spot.Busy ? 60.0f : spot.Strong ? 45.0f : 16.0f);
                }))
                continue;
            float const z = map->GetHeight(PHASEMASK_NORMAL, x, y, from.GetPositionZ() + 6.0f, true, 20.0f);
            if (z <= INVALID_HEIGHT || std::fabs(z - from.GetPositionZ()) > 5.0f || std::fabs(z - person->GetPositionZ()) > 20.0f + away * 0.3f ||
                map->IsInWater(PHASEMASK_NORMAL, x, y, z))
                continue;
            if (sMapMgr->GetZoneId(PHASEMASK_NORMAL, WorldLocation(person->GetMapId(), x, y, z)) != person->GetZoneId())
                continue;
            bool flat = true;
            for (uint8 i = 0; i < 12 && flat; ++i)
            {
                float const ring = i < 6 ? 4.5f : 10.0f, angle = float(M_PI) / 3.0f * float(i) + (i < 6 ? 0.0f : 0.5f);
                float const px = x + ring * std::cos(angle), py = y + ring * std::sin(angle);
                float const pz = map->GetHeight(PHASEMASK_NORMAL, px, py, z + 5.0f, true, 20.0f);
                flat = pz > INVALID_HEIGHT && std::fabs(pz - z) < (i < 6 ? 1.6f : 3.5f) && !map->IsInWater(PHASEMASK_NORMAL, px, py, pz);
            }
            if (!flat || !map->isInLineOfSight(from.GetPositionX(), from.GetPositionY(), from.GetPositionZ() + 2.0f, x, y, z + 2.0f,
                PHASEMASK_NORMAL, LINEOFSIGHT_ALL_CHECKS, VMAP::ModelIgnoreFlags::Nothing))
                continue;
            PositionFullTerrainStatus ground;
            map->GetFullTerrainStatusForPosition(PHASEMASK_NORMAL, x, y, z + 1.0f, ground, MAP_ALL_LIQUIDS, DEFAULT_COLLISION_HEIGHT);
            if (!ground.outdoors || InQuietPlace(person) || IsByShelter(map, x, y, z, 60.0f))
                continue;
            sites.push_back({ x, y, z });
        }
        if (sites.size() < count)
            TC_LOG_INFO("scripts.tales", "No {} places for {} within {:.0f} yards: {} of them, out of {} to begin from.", count, person->GetName(), furthest, sites.size(), bases.size());
        return sites.size() >= count;
    }

    // And one that somebody can be walked to from here. Retry: ask again in a moment.
    PveManager::SceneLanding FindClearing(Player* person, float yards, Site& site)
    {
        PveManager::SceneLanding const found = PveManager::FindSceneSpot(person, yards, person->GetOrientation() + frand(-1.5f, 1.5f), site.X, site.Y, site.Z, false);
        if (found != PveManager::SceneLanding::Done)
            return found;
        return IsRoomForWagon(person, site.X, site.Y, site.Z) ? found : PveManager::SceneLanding::Retry;
    }

    // Looked for while they are still talking, so that nobody stands about waiting for the answer: scene.Yards
    // is how far it is, once there is one.
    void ScoutAhead(Scene& scene, float yards)
    {
        Player* person = PersonOf(scene);
        Site site;
        if (!person || scene.Yards > 0.0f || ++scene.Tries > 24)
            return;
        switch (FindClearing(person, yards, site))
        {
            case PveManager::SceneLanding::Done:
                scene.Goal = WorldLocation(person->GetMapId(), site.X, site.Y, site.Z);
                scene.Yards = std::max(1.0f, person->GetExactDist2d(scene.Goal));
                return;
            case PveManager::SceneLanding::Retry:
                scene.Beats.push_front({ Now() + 250, [yards](Scene& s) { ScoutAhead(s, yards); } });
                return;
            default:
                scene.Tries = 25;
                return;
        }
    }

    // --- who is in it ------------------------------------------------------------------

    size_t By(Scene const& scene, uint8 role)
    {
        for (size_t i = 0; i < scene.Cast.size(); ++i)
            if (scene.Cast[i].Role == role && !scene.Cast[i].Gone)
                return i;
        return scene.Cast.size();
    }

    Player* BotBy(Scene const& scene, uint8 role)
    {
        return BotOf(scene, By(scene, role));
    }

    bool IsThere(Scene const& scene, uint8 role)
    {
        size_t const who = By(scene, role);
        return who < scene.Cast.size() && scene.Cast[who].Here();
    }

    struct Part
    {
        uint8 Role = 0;
        uint32 Display = 0;             // 0: itself
        float Scale = 1.0f;
        float F = 0.0f, R = 0.0f;       // from the middle: towards where they come from, and to the right of that
        uint8 Side = 0;                 // 1: against them
        bool Fights = true;
        bool Hidden = false;
        uint32 Classes = 0;             // 0: anybody but those with an animal, or another shape
        bool Follows = false;           // may walk along with them afterwards, so no higher than they are
    };

    // Visits: they come to wherever the person is, and not to a place.
    Player* CastFor(Adventure& a, Player* person, Part const& part, std::set<ObjectGuid> const& taken, bool near, bool visits)
    {
        uint32 const no = (1u << CLASS_DRUID) | (1u << CLASS_HUNTER) | (1u << CLASS_WARLOCK);
        auto const isOff = [&](Player* bot) { return near || bot->GetMapId() != person->GetMapId() || bot->GetExactDist2d(person) > 130.0f; };
        auto const fits = [&](Player* bot, int32 above, int32 below, bool anywhere)
        {
            return bot && bot != person && !taken.count(bot->GetGUID()) && IsFree(bot, true) && Unwatched(bot, person) && (anywhere || isOff(bot)) &&
                int32(bot->GetLevel()) - int32(person->GetLevel()) <= above && int32(person->GetLevel()) - int32(bot->GetLevel()) <= below;
        };
        if (Player* own = part.Role < a.Bots.size() && a.Bots[part.Role] ? Find(ObjectGuid::Create<HighGuid::Player>(a.Bots[part.Role])) : nullptr)
        {
            // Out of the last scene and into the next, as soon as they have gone on far enough not to see it. Somebody
            // who is to come to them only has to turn round.
            bool const off = visits || isOff(own);
            if (off)
                CutShort(own, person);
            if (fits(own, part.Fights && part.Side == 1 ? 2 : 14, 10, visits))
                return own;
            if (!a.Since)
                a.Since = std::max<uint32>(1, Now());
            // Longer, if it is only that nobody has left yet.
            if (Now() - a.Since < (a.Testing && g_testHurry ? 30u : 90u) * (!off && own->IsAlive() ? 4u : 1u) * IN_MILLISECONDS)
                return nullptr;
            TC_LOG_INFO("scripts.tales", "The adventure {} goes on for {} without {}, who has something on: {}.", Tales::KeyOf(a.What), person->GetName(), own->GetName(), WhatKeeps(own, person));
        }
        // Everybody is somebody from then on. And somebody who heals for a living neither beats anybody nor is ever
        // beaten: not for whoever they fight, nor for one of three who may have done it.
        bool const foe = (part.Fights && part.Side == 1) || (a.What == Tale::Witness && part.Role != 0);
        // No higher than they are, as far as that can be had: somebody who only talks today may have to be beaten next week.
        for (int32 const levels : { 2, 5, 9, 14 })
        {
            bool const last = levels == 14;
            if (last && part.Fights)
                break;
            std::vector<Player*> free;
            for (auto const& pair : ObjectAccessor::GetPlayers())
                if (Player* bot = pair.second; fits(bot, last ? levels : 1, levels, false) && (last || !IsPromised(bot, &a)) && !(foe && PvpCore::IsHealerSpec(bot)) && (!part.Follows || bot->GetLevel() <= person->GetLevel()) &&
                    (part.Classes && a.Short < 4 ? (part.Classes & (1u << bot->GetClass())) != 0 : !(no & (1u << bot->GetClass()))) &&
                    std::find(a.Bots.begin(), a.Bots.end(), bot->GetGUID().GetCounter()) == a.Bots.end())
                    free.push_back(bot);
            if (free.empty())
                continue;
            Player* bot = free[urand(0, uint32(free.size()) - 1)];
            if (a.Bots.size() <= part.Role)
                a.Bots.resize(part.Role + 1);
            a.Bots[part.Role] = bot->GetGUID().GetCounter();
            if (part.Classes)
                a.Short = 0;
            return bot;
        }
        // Somebody will have to do.
        if (part.Classes)
            ++a.Short;
        return nullptr;
    }

    void AddActor(Scene& scene, Player* bot, Part const& part)
    {
        Actor actor;
        actor.Guid = bot->GetGUID();
        actor.Name = bot->GetName();
        actor.Role = part.Role;
        actor.Side = part.Side;
        actor.Fights = part.Fights;
        actor.Display = part.Display;
        actor.Scale = part.Scale;
        actor.Veiled = part.Hidden;
        actor.F = part.F;
        actor.R = part.R;
        scene.Cast.push_back(actor);
        uint32 const id = scene.Id;
        EditCast(actor.Guid, [id](CastInfo& info) { info = CastInfo(); info.Scene = id; });
        PveManager::SetNoticeHeld(actor.Guid, true);
        LeaveAlone(bot, true);
    }

    // The next scene of it. At a site, or with nullptr coming to them.
    Scene* StageStory(Adventure& a, Player* person, std::vector<Part> const& parts, Site const* site)
    {
        std::vector<Player*> cast;
        std::set<ObjectGuid> taken;
        for (Part const& part : parts)
        {
            Player* bot = CastFor(a, person, part, taken, false, !site);
            if (!bot)
            {
                if (!a.Since)
                    TC_LOG_INFO("scripts.tales", "The adventure {} has nobody to play its part {} for {}.", Tales::KeyOf(a.What), uint32(part.Role), person->GetName());
                return nullptr;
            }
            taken.insert(bot->GetGUID());
            cast.push_back(bot);
        }
        a.Since = 0;
        Scene& scene = g_scenes.emplace_back();
        scene.Id = ++g_nextScene;
        scene.What = a.What;
        scene.Person = person->GetGUID();
        scene.PersonName = person->GetName();
        scene.Testing = a.Testing;
        scene.Near = a.Testing && g_testHurry;
        scene.Story = a.Stage;
        scene.AtSite = site != nullptr;
        scene.Gifted = true;
        if (site)
        {
            scene.X = site->X, scene.Y = site->Y, scene.Z = site->Z;
            scene.O = std::atan2(person->GetPositionY() - site->Y, person->GetPositionX() - site->X);
        }
        for (size_t i = 0; i < parts.size(); ++i)
            AddActor(scene, cast[i], parts[i]);
        Enter(scene, Phase::Gather);
        std::string names;
        for (Actor const& actor : scene.Cast)
            names += (names.empty() ? "" : ", ") + actor.Name;
        TC_LOG_INFO("scripts.tales", "Tale {} ({}, stage {}) sets out for {}{}: {}.", scene.Id, Tales::KeyOf(a.What), uint32(a.Stage),
            scene.PersonName, site ? Trinity::StringFormat(", {:.0f} yards away at {:.1f} {:.1f} {:.1f}", person->GetExactDist2d(site->X, site->Y), site->X, site->Y, site->Z) : "", names);
        return &scene;
    }

    // Whether what waits for them at a place should be there by now.
    bool NearSite(Adventure const& a, Player* person, Site const& site)
    {
        return person->GetMapId() == a.MapId && person->IsAlive() && !person->IsInFlight() && person->GetExactDist2d(site.X, site.Y) < 460.0f;
    }

    bool MayBeVisited(Player* person)
    {
        return Eligible(person) && !person->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_RESTING);
    }

    // --- getting people where they belong ----------------------------------------------

    Position SpotOf(Scene const& scene, float f, float r)
    {
        float const x = scene.X + f * std::cos(scene.O) + r * std::sin(scene.O), y = scene.Y + f * std::sin(scene.O) - r * std::cos(scene.O);
        Player* person = PersonOf(scene);
        Map* map = person ? person->GetMap() : nullptr;
        float const z = map ? map->GetHeight(PHASEMASK_NORMAL, x, y, scene.Z + 4.0f, true, 20.0f) : INVALID_HEIGHT;
        if (z <= INVALID_HEIGHT || std::fabs(z - scene.Z) > 5.0f)
            return Position(scene.X, scene.Y, scene.Z, scene.O);
        return Position(x, y, z, scene.O);
    }

    // By guid, as somebody on their way through a door is nobody's Player.
    void SendTo(Scene& scene, size_t who, Position const& at, ObjectGuid face, bool walk = false, float reach = 2.0f, bool pacified = false)
    {
        if (who >= scene.Cast.size() || !scene.Cast[who].Here())
            return;
        PveManager::SceneOrder order;
        order.X = at.GetPositionX();
        order.Y = at.GetPositionY();
        order.Z = at.GetPositionZ();
        order.O = scene.O;
        order.Face = face;
        order.Walk = walk;
        order.Reach = reach;
        order.Pacified = pacified;
        PveManager::SetSceneErrand(scene.Cast[who].Guid, order);
    }

    void Follow(Scene& scene, size_t who, ObjectGuid whom, float yards, bool walk = false, bool pacified = false)
    {
        if (who >= scene.Cast.size() || !scene.Cast[who].Here())
            return;
        PveManager::SceneOrder order;
        order.Follow = whom;
        order.Near = yards;
        order.Face = whom;
        order.Walk = walk;
        order.Pacified = pacified;
        PveManager::SetSceneErrand(scene.Cast[who].Guid, order);
    }

    void HoldAll(Scene& scene, ObjectGuid face = ObjectGuid::Empty)
    {
        for (size_t i = 0; i < scene.Cast.size(); ++i)
            if (scene.Cast[i].Here())
                HoldHere(scene, i, false, face.IsEmpty() ? scene.Person : face);
    }

    // Beside the speech instead of after it.
    void Later(Scene& scene, uint32 ms, Step step)
    {
        scene.Timers.push_back({ Now() + ms, std::move(step) });
    }

    // Through the air, and down on its feet over there. How long that takes, in ms.
    uint32 Hurl(Scene& scene, size_t who, Position const& at, float height)
    {
        Player* bot = BotOf(scene, who);
        if (!bot || !bot->IsAlive())
            return 0;
        float const far = std::max(1.0f, bot->GetExactDist2d(at));
        constexpr float gravity = 19.29f;       // the client's own
        float const speedZ = std::sqrt(2.0f * gravity * height);
        float const seconds = 2.0f * speedZ / gravity;
        // Where it is will do, as far as its orders go, until it has come down.
        PveManager::SceneOrder order;
        bot->GetPosition(order.X, order.Y, order.Z);
        order.O = bot->GetOrientation();
        order.Reach = far + 12.0f;
        order.Pacified = true;
        PveManager::SetSceneErrand(scene.Cast[who].Guid, order);
        bot->GetMotionMaster()->MoveJump(at, far / seconds, speedZ);
        return uint32(seconds * 1000.0f) + 150;
    }

    // A person, who has a client of their own to fly with. A stand-in has none.
    void Fling(Player* who, float fromX, float fromY, float speedXY, float speedZ)
    {
        if (!IsTestPerson(who))
            return who->KnockbackFrom(fromX, fromY, speedXY, speedZ);
        float const away = std::atan2(who->GetPositionY() - fromY, who->GetPositionX() - fromX), yards = speedXY * 2.0f * speedZ / 19.29f;
        float x = who->GetPositionX() + yards * std::cos(away), y = who->GetPositionY() + yards * std::sin(away), z = who->GetPositionZ();
        who->UpdateAllowedPositionZ(x, y, z);
        who->GetMotionMaster()->MoveJump(Position(x, y, z), speedXY, speedZ);
        TC_LOG_INFO("scripts.tales", "{} is flung {:.0f} yards.", who->GetName(), yards);
    }

    // Never the last of it, and no fight comes of it.
    void Singe(Player* who, int32 percent)
    {
        uint32 const hurt = who->CountPctFromMaxHealth(percent);
        if (who->IsAlive())
            who->SetHealth(who->GetHealth() > hurt + 1 ? who->GetHealth() - hurt : 1);
    }

    bool IsDown(Player const* person)
    {
        uint8 const state = person->GetStandState();
        return person->IsAlive() && (person->IsSitState() || state == UNIT_STAND_STATE_SLEEP || state == UNIT_STAND_STATE_DEAD || state == UNIT_STAND_STATE_KNEEL);
    }

    // --- the words ----------------------------------------------------------------------

    std::string Worded(Scene const& scene, size_t who, char const* key)
    {
        Player* person = PersonOf(scene);
        char const* line = person ? Tales::StoryLine(key) : nullptr;
        if (!line)
            return "";
        std::string text = Fill(line, person, scene.Cast[who].Guid, scene.Cast[who].Name, scene.Other, scene.Killer);
        for (auto const& [token, value] : scene.Words)
            Put(text, token.c_str(), value);
        if (text.find("{where}") != std::string::npos)
            Put(text, "{where}", Where(person, scene.Goal));
        return text;
    }

    // In its turn.
    bool Tell(Scene& scene, uint8 role, char const* key, bool shout = false)
    {
        size_t const who = By(scene, role);
        if (who >= scene.Cast.size())
            return false;
        std::string const text = Worded(scene, who, key);
        if (text.empty())
            return false;
        for (std::string const& part : Parts(text))
        {
            scene.Cursor = std::max(scene.Cursor, Now());
            scene.Beats.push_back({ scene.Cursor, [role, part, shout](Scene& s)
            {
                if (Player* bot = BotBy(s, role))
                    Speak(bot, PersonOf(s), part, false, shout);
            } });
            scene.Cursor += TimeFor(scene, part);
        }
        return true;
    }

    // Too much hangs on the next question for a nod that came before it: most of what was just told has to have
    // been said.
    void MustBeHeard(Scene& scene)
    {
        uint32 const now = Now();
        scene.Heard = scene.Cursor > now ? now + (scene.Cursor - now) * 6 / 10 : 0;
    }

    // And now, over whoever else is talking.
    bool Blurt(Scene& scene, uint8 role, char const* key, bool shout = false)
    {
        size_t const who = By(scene, role);
        if (who >= scene.Cast.size())
            return false;
        uint32 at = 0;
        for (std::string const& part : Parts(Worded(scene, who, key)))
        {
            Later(scene, at, [role, part, shout](Scene& s)
            {
                if (Player* bot = BotBy(s, role))
                    Speak(bot, PersonOf(s), part, false, shout);
            });
            at += TimeFor(scene, part);
        }
        return at != 0;
    }

    // "hunt.3.mid", if there is such a line.
    bool Cry(Scene& scene, size_t who, char const* when)
    {
        return who < scene.Cast.size() &&
            Blurt(scene, scene.Cast[who].Role, Trinity::StringFormat("{}.{}.{}", Tales::KeyOf(scene.What), uint32(scene.Cast[who].Role), when).c_str());
    }

    void Letter(Adventure const& a, uint8 role, char const* key, uint32 copper, uint32 entry = 0)
    {
        Player* person = Find(ObjectGuid::Create<HighGuid::Player>(a.Person));
        char const* line = Tales::StoryLine(key);
        uint32 const low = role < a.Bots.size() ? a.Bots[role] : 0;
        if (!person || !line)
            return;
        std::string name = "somebody";
        sCharacterCache->GetCharacterNameByGuid(ObjectGuid::Create<HighGuid::Player>(low), name);
        // The first line is what it says on the outside.
        std::string const text = Fill(line, person, ObjectGuid::Create<HighGuid::Player>(low), name, "", "");
        size_t const fold = text.find('\n');
        CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
        MailDraft draft(text.substr(0, fold), fold == std::string::npos ? text : text.substr(fold + 1));
        uint32 const wanted = entry;
        entry = OddGear::Fitting(entry, person);
        if (entry && person->HasItemCount(entry, 1, true))
            entry = 0;
        if (wanted && !entry)
            copper += 2 * PurseFor(person);
        Enclose(draft, trans, person, entry, ObjectGuid::Create<HighGuid::Player>(low));
        draft.AddMoney(copper).SendMailTo(trans, MailReceiver(person), MailSender(MAIL_NORMAL, low));
        CharacterDatabase.CommitTransaction(trans);
        TC_LOG_INFO("scripts.tales", "{} writes to {} about the adventure {}{}.", name, person->GetName(), Tales::KeyOf(a.What), entry ? Trinity::StringFormat(", with the item {}", entry) : "");
    }

    // Something to wear that nobody sells. The purse, for those who have it.
    void GiveOdd(Player* person, uint32 entry, ObjectGuid from)
    {
        entry = OddGear::Fitting(entry, person);
        if (!entry || person->HasItemCount(entry, 1, true))
            return Give(person, 2 * PurseFor(person));
        ItemPosCountVec dest;
        if (person->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, entry, 1) == EQUIP_ERR_OK)
        {
            if (Item* item = Signed(person->StoreNewItem(dest, entry, true), person, from))
                person->SendNewItem(item, 1, true, false);
        }
        else if (Item* item = Item::CreateItem(entry, 1, person))
        {
            CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
            item->SaveToDB(trans);
            MailDraft draft("You left this", "Your bags were full, so I have sent it after you.");
            draft.AddItem(item).SendMailTo(trans, MailReceiver(person), MailSender(MAIL_NORMAL, from.GetCounter()));
            CharacterDatabase.CommitTransaction(trans);
        }
        TC_LOG_INFO("scripts.tales", "{} has the item {}.", person->GetName(), entry);
    }

    // --- what stands about -----------------------------------------------------------------

    GameObject* PutProp(Scene& scene, uint32 entry, Position const& at, float turn = 0.0f)
    {
        Player* by = PersonOf(scene);
        for (size_t i = 0; i < scene.Cast.size(); ++i)
            if (Player* bot = BotOf(scene, i); bot && by && bot->GetMap() == by->GetMap() && bot->GetExactDist2d(at) < by->GetExactDist2d(at))
                by = bot;
        if (!by)
            return nullptr;
        GameObject* prop = by->SummonGameObject(entry, at.GetPositionX(), at.GetPositionY(), at.GetPositionZ(), turn,
            QuaternionData::fromEulerAnglesZYX(turn, 0.0f, 0.0f), 1800s, GO_SUMMON_TIMED_DESPAWN);
        if (prop)
            scene.Props.push_back(prop->GetGUID());
        else
            TC_LOG_ERROR("scripts.tales", "The prop {} could not be put down.", entry);
        return prop;
    }

    GameObject* PropOf(Scene const& scene, uint32 entry)
    {
        Player* person = PersonOf(scene);
        for (ObjectGuid const guid : scene.Props)
            if (guid.GetEntry() == entry)
                if (GameObject* prop = person ? person->GetMap()->GetGameObject(guid) : nullptr)
                    return prop;
        return nullptr;
    }

    void TakeProp(Scene& scene, uint32 entry)
    {
        GameObject* prop = PropOf(scene, entry);
        if (!prop)
            return;
        scene.Props.erase(std::remove(scene.Props.begin(), scene.Props.end(), prop->GetGUID()), scene.Props.end());
        prop->Delete();
    }

    // Noise and smoke where nobody is standing.
    void Burst(Scene const& scene, Position const& at, uint32 kit)
    {
        Player* person = PersonOf(scene);
        Creature* spot = person ? person->SummonCreature(TRIGGER_CREATURE, at, TEMPSUMMON_TIMED_DESPAWN, 6s) : nullptr;
        if (spot)
            spot->m_Events.AddEventAtOffset([spot, kit]() { spot->SendPlaySpellVisual(kit); }, 300ms);
    }

    // --- blades -------------------------------------------------------------------------------

    std::vector<Player*> Fighters(Scene const& scene)
    {
        std::vector<Player*> people;
        if (Adventure const* a = StoryOf(scene))
            ForCompany(*a, [&](Player* one)
            {
                size_t const lead = Voice(scene);
                if (Player* bot = BotOf(scene, lead); bot && one->IsAlive() && one->GetMap() == bot->GetMap() && one->GetDistance(bot) < 90.0f)
                    people.push_back(one);
            });
        return people;
    }

    void Strength(Scene const& scene, uint8 role, uint8 percent)
    {
        if (size_t const who = By(scene, role); who < scene.Cast.size())
            EditCast(scene.Cast[who].Guid, [percent](CastInfo& info) { info.Strength = percent; });
    }

    // The killing blow puts it on its knees instead, every time.
    void Unkillable(Scene const& scene, uint8 role)
    {
        if (size_t const who = By(scene, role); who < scene.Cast.size())
            EditCast(scene.Cast[who].Guid, [](CastInfo& info) { info.CanYield = true; });
    }

    // Everybody on the other side against them, and whoever is on theirs.
    void Battle(Scene& scene)
    {
        Player* person = PersonOf(scene);
        if (!person)
            return;
        ClearBeats(scene);
        scene.OnYes = scene.OnNo = scene.OnQuiet = nullptr;
        Enter(scene, Phase::Fight);
        scene.NextTarget = Now() + 2500;
        std::vector<Player*> const people = Fighters(scene);
        std::vector<size_t> sides[2];
        for (size_t i = 0; i < scene.Cast.size(); ++i)
        {
            Actor& actor = scene.Cast[i];
            Player* bot = actor.Here() && actor.Fights ? BotOf(scene, i) : nullptr;
            if (!bot)
                continue;
            bot->SetFullHealth();
            bot->SetPower(POWER_MANA, bot->GetMaxPower(POWER_MANA));
            // Somebody who heals all day would stand there until tomorrow.
            EditCast(actor.Guid, [mends = uint8(actor.Side == 1 ? 25 : 100)](CastInfo& info) { info.Beaten = false; info.GraceUntil = 0; info.Mends = mends; });
            actor.SaidMid = actor.SaidLow = false;
            sides[actor.Side == 1].push_back(i);
            for (Player* one : people)
                actor.Side == 1 ? FeudWith(actor, one) : Hold(actor, one, Stance::Truce, true);
        }
        for (size_t const ours : sides[0])
            for (size_t const theirs : sides[1])
                PairStance::Set(scene.Cast[ours].Guid, scene.Cast[theirs].Guid, Stance::Feud);
        for (size_t i = 0; i < sides[1].size(); ++i)
        {
            bool const onThem = i % 2 == 0 || sides[0].empty();
            Engage(scene, sides[1][i], onThem ? person : BotOf(scene, sides[0][(i / 2) % sides[0].size()]));
        }
        for (size_t i = 0; i < sides[0].size() && !sides[1].empty(); ++i)
            Engage(scene, sides[0][i], BotOf(scene, sides[1][(i + 1) % sides[1].size()]));
        TC_LOG_INFO("scripts.tales", "Tale {} ({}): {} against {}, and {} beside them.", scene.Id, Tales::KeyOf(scene.What), sides[1].size(), scene.PersonName, sides[0].size());
    }

    // Kept up to date every tick (RunStory).
    void WatchSteps(Scene& scene)
    {
        for (Actor& actor : scene.Cast)
        {
            Player* bot = actor.Here() ? Find(actor.Guid) : nullptr;
            if (!bot || (actor.StillSince && bot->GetExactDist2d(actor.StillX, actor.StillY) < 1.0f))
                continue;
            actor.StillX = bot ? bot->GetPositionX() : 0.0f;
            actor.StillY = bot ? bot->GetPositionY() : 0.0f;
            actor.StillSince = Now();
        }
    }

    // It has somewhere to be, and has stood there all this time: in a hole that no path leads out of.
    bool IsStuck(Scene const& scene, size_t who, uint32 seconds)
    {
        Player* bot = BotOf(scene, who);
        return bot && scene.Cast[who].StillSince && Now() - scene.Cast[who].StillSince > seconds * IN_MILLISECONDS &&
            bot->GetStandState() == UNIT_STAND_STATE_STAND && !bot->HasUnitState(UNIT_STATE_CONTROLLED) && !bot->IsNonMeleeSpellCast(false);
    }

    // Out of it, to somewhere this far from whoever it wants to get to.
    bool PullOut(Scene& scene, size_t who, Player* to, float yards, float turn)
    {
        Player* bot = BotOf(scene, who);
        float x, y, z;
        if (!bot || !to || bot->GetMap() != to->GetMap() || !BesideThem(to, yards, turn, x, y, z))
            return false;
        TC_LOG_INFO("scripts.tales", "Tale {} ({}): {} could not get away from {:.1f} {:.1f} {:.1f}, and is put down {:.0f} yards from {}.", scene.Id, Tales::KeyOf(scene.What),
            bot->GetName(), bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), yards, to->GetName());
        bot->GetMotionMaster()->Clear();
        bot->StopMoving();
        bot->NearTeleportTo(x, y, z, Position(x, y, z).GetAbsoluteAngle(to));
        scene.Cast[who].StillSince = 0;
        return true;
    }

    // No more of it, for everybody, and the blades already in the air count for nothing.
    void Peace(Scene& scene)
    {
        Player* person = PersonOf(scene);
        for (size_t i = 0; i < scene.Cast.size(); ++i)
        {
            Player* bot = scene.Cast[i].Here() ? BotOf(scene, i) : nullptr;
            if (!bot)
                continue;
            MakePeace(scene, scene.Cast[i]);
            EditCast(scene.Cast[i].Guid, [](CastInfo& info) { info.GraceUntil = Now() + 2500; });
            bot->CombatStop(true);
            Cleanse(bot);
            HoldHere(scene, i, true, scene.Person);
        }
        if (person)
        {
            person->AttackStop();
            for (Unit* controlled : person->m_Controlled)
                controlled->AttackStop();
        }
        ClearBeats(scene);
        scene.OnYes = scene.OnNo = scene.OnQuiet = nullptr;
        Enter(scene, Phase::Play);
    }

    // This sitting of it. What comes after that, TickStories sees to.
    void EndStory(Scene& scene, char const* why, uint32 seconds = 20)
    {
        if (Adventure* a = StoryOf(scene))
            a->NextTry = Now() + seconds * IN_MILLISECONDS;
        End(scene, true, why);
    }

    // The last words have been said: everybody goes, and the chapter is done.
    void Depart(Scene& scene, bool run = false, uint32 seconds = 20)
    {
        scene.Closing = true;
        After(scene, 400, [run, seconds](Scene& s)
        {
            if (Adventure* a = StoryOf(s))
                a->NextTry = Now() + seconds * IN_MILLISECONDS;
            WalkOff(s, run);
        });
    }

    // Somebody who meant them no harm was struck. Twice is an accident.
    bool Forgiven(Scene& scene, size_t who, char const* key)
    {
        EditCast(scene.Cast[who].Guid, [](CastInfo& info) { info.Foes.clear(); });
        if (!scene.Cast[who].Here() || ++scene.Strikes > 2)
            return false;
        Blurt(scene, scene.Cast[who].Role, key);
        return true;
    }

    // One of them runs for it, and is not in it any more.
    void Bolt(Scene& scene, size_t who)
    {
        Player* bot = BotOf(scene, who);
        Player* person = PersonOf(scene);
        if (!bot || !person || !scene.Cast[who].Here())
            return;
        MakePeace(scene, scene.Cast[who]);
        Cleanse(bot);
        Pose(scene, who, UNIT_STAND_STATE_STAND);
        float x, y, z;
        if (PveManager::FindSceneSpot(bot, 75.0f, person->GetAbsoluteAngle(bot), x, y, z, false) != PveManager::SceneLanding::Done)
            bot->GetPosition(x, y, z);
        SendTo(scene, who, Position(x, y, z), ObjectGuid::Empty, false, 2.0f, true);
        scene.Cast[who].Fights = false;
        uint8 const role = scene.Cast[who].Role;
        Later(scene, 11000, [role](Scene& s)
        {
            if (size_t const gone = By(s, role); gone < s.Cast.size())
                Release(s, s.Cast[gone], true);
        });
    }

    // They lost, or they ran. It is staged again when they are on their feet.
    void StoryLost(Scene& scene, bool fled)
    {
        size_t voice = Voice(scene, 1);
        Peace(scene);
        scene.Closing = true;
        TC_LOG_INFO("scripts.tales", "Tale {} ({}): {} {}.", scene.Id, Tales::KeyOf(scene.What), scene.PersonName, fled ? "got away" : "is dead");
        After(scene, 1200, [voice, fled](Scene& s)
        {
            Gesture(s, voice, EMOTE_ONESHOT_LAUGH);
            Cry(s, voice, fled ? "chase" : "kills");
        });
        After(scene, 4500, [fled](Scene& s)
        {
            if (Adventure* a = StoryOf(s))
                a->NextTry = Now() + (fled ? 60 : 120) * IN_MILLISECONDS;
            WalkOff(s);
        });
    }

    void StoryPlay(Scene& scene, Player* person);
    void StorySet(Scene& scene);
    void StoryTick(Scene& scene, Player* person);
    void StoryWon(Scene& scene, size_t last);
    void StoryYielded(Scene& scene, size_t who);
    void StoryStruck(Scene& scene, size_t who, Player* person);
    bool StoryAnswered(Scene& scene, Player* person, size_t who, bool at, int8 answer, uint32 emote, std::string const& said);
    void StoryClicked(Scene& scene, Player* person, uint32 entry, ObjectGuid prop);

    void TickBattle(Scene& scene, Player* person)
    {
        uint32 const now = Now();
        bool near = false;
        for (size_t i = 0; i < scene.Cast.size(); ++i)
        {
            Actor& actor = scene.Cast[i];
            Player* bot = actor.Here() && actor.Fights && actor.Side == 1 ? BotOf(scene, i) : nullptr;
            if (!bot)
                continue;
            // Behind the gates of a town nobody can be struck: got away, as far as that goes.
            near |= bot->GetMapId() == person->GetMapId() && bot->GetDistance(person) < 90.0f && !person->IsInSanctuary() && !bot->IsInSanctuary();
            if (!actor.SaidLow && bot->HealthBelowPct(25))
            {
                actor.SaidMid = actor.SaidLow = true;
                Cry(scene, i, "low");
            }
            else if (!actor.SaidMid && bot->HealthBelowPct(55))
            {
                actor.SaidMid = true;
                Cry(scene, i, "mid");
            }
        }
        if (now >= scene.NextTarget)
        {
            scene.NextTarget = now + 2000;
            for (size_t i = 0; i < scene.Cast.size(); ++i)
            {
                Actor& actor = scene.Cast[i];
                if (!actor.Here() || !actor.Fights || actor.Side > 1)
                    continue;
                size_t whoElse = 0;
                Player* target = Find(actor.Target);
                // Busy, as long as whoever it is after is still in it.
                if (target && target->IsAlive() && (IsPerson(target) || (SceneOf(actor.Target, whoElse) == &scene && scene.Cast[whoElse].Here() && scene.Cast[whoElse].Fights)))
                {
                    if (Player* bot = BotOf(scene, i); bot && !bot->GetVictim() && bot->GetDistance(target) > 7.0f && IsStuck(scene, i, 9))
                        PullOut(scene, i, target, 7.0f, frand(-0.6f, 0.6f));
                    continue;
                }
                target = nullptr;
                for (size_t j = 0; j < scene.Cast.size() && !target; ++j)
                    if (scene.Cast[j].Here() && scene.Cast[j].Fights && scene.Cast[j].Side == 1 - actor.Side)
                        target = BotOf(scene, j);
                if (actor.Side == 1 && person->IsAlive())
                    target = person;
                if (target)
                    Engage(scene, i, target);
            }
        }
        if (near)
            scene.FarSince = 0;
        else if (!scene.FarSince)
            scene.FarSince = now;
        else if (now - scene.FarSince > 9 * IN_MILLISECONDS)
            return StoryLost(scene, true);
        if (now - scene.PhaseSince > 8 * MINUTE * IN_MILLISECONDS)
            StoryLost(scene, true);
    }

    // --- one tick ------------------------------------------------------------------------------

    bool StoryWaits(Scene& scene, Player* person, uint32 passed)
    {
        if ((scene.Now != Phase::Play && scene.Now != Phase::Ask) || scene.Hot || !person->IsInCombat() || scene.Held > 90 * IN_MILLISECONDS)
            return false;
        scene.Held += std::max<uint32>(1, passed);
        for (Beat& beat : scene.Beats)
            beat.Due += passed;
        for (Beat& beat : scene.Timers)
            beat.Due += passed;
        scene.Cursor += passed;
        scene.PhaseSince += passed;
        for (uint32* clock : { &scene.Until, &scene.WaitSince, &scene.Mark, &scene.Next, &scene.Heard })
            if (*clock)
                *clock += passed;
        return true;
    }

    void LandStory(Scene& scene, Player* person)
    {
        uint32 const now = Now();
        if (now - scene.PhaseSince < 1000u * scene.Tries)
            return;
        ++scene.Tries;
        PveManager::SceneLanding landing = PveManager::SceneLanding::Done;
        // Straight to the place, as long as nobody is near enough to see that.
        bool const straight = scene.AtSite && person->GetExactDist2d(scene.X, scene.Y) > 215.0f && scene.Tries < 7;
        if (straight)
        {
            for (Actor& actor : scene.Cast)
            {
                if (actor.Landed)
                    continue;
                Player* bot = Find(actor.Guid);
                Position const at = SpotOf(scene, actor.F, actor.R);
                if (bot && PveManager::LandAt(bot, person->GetMap(), at.GetPositionX(), at.GetPositionY(), at.GetPositionZ()) == PveManager::SceneLanding::Done)
                    actor.Landed = true;
                else
                {
                    scene.Refusals.Add(bot ? bot->GetName() + " cannot be put there" : std::string("a bot is not in the world"));
                    landing = PveManager::SceneLanding::Refused;
                }
            }
        }
        else
        {
            std::vector<Player*> cast;
            bool all = true;
            for (Actor const& actor : scene.Cast)
                if (!actor.Landed)
                {
                    Player* bot = Find(actor.Guid);
                    all &= bot != nullptr;
                    if (bot)
                        cast.push_back(bot);
                }
            float const towards = person->GetAbsoluteAngle(scene.X, scene.Y);
            landing = !all ? PveManager::SceneLanding::Refused : scene.Near ? LandNear(scene, person)
                : PveManager::LandSceneCast(cast, person, &scene.Refusals, scene.AtSite ? &towards : nullptr);
            if (landing == PveManager::SceneLanding::Retry && now - scene.PhaseSince < 60 * IN_MILLISECONDS)
                --scene.Tries;
        }
        if (landing == PveManager::SceneLanding::Done)
        {
            Enter(scene, Phase::Approach);
            scene.Tries = 0;
            for (size_t i = 0; i < scene.Cast.size(); ++i)
            {
                Actor& actor = scene.Cast[i];
                actor.Landed = true;
                Wear(scene, i, actor.Display, actor.Scale, actor.Veiled);
                if (scene.AtSite)
                    SendTo(scene, i, SpotOf(scene, actor.F, actor.R), ObjectGuid::Empty);
                else
                    StandNear(scene, i, actor.F > 0.0f ? actor.F : 5.0f + 1.6f * float(i));
            }
        }
        else if (scene.Tries > 14)
        {
            LogRefusals(scene, person);
            EndStory(scene, "no way in", 40);
        }
    }

    void RunStory(Scene& scene)
    {
        uint32 const now = Now();
        uint32 const passed = scene.Ticked ? now - scene.Ticked : 0;
        scene.Ticked = now;
        Player* person = PersonOf(scene);
        Adventure* a = StoryOf(scene);

        for (Actor& actor : scene.Cast)
            if (actor.Here())
            {
                Player* bot = Find(actor.Guid);
                if (bot && !bot->InBattleground())
                {
                    // A wolf on the way is no reason to be late.
                    LeaveAlone(bot, true);
                    continue;
                }
                if (ObjectAccessor::FindConnectedPlayer(actor.Guid) && !(bot && bot->InBattleground()))
                    continue;       // through a door
                Release(scene, actor, false);
            }
        if (!a || (a->Over && !scene.Closing))
            return End(scene, true, "it is over");
        if (!person || !InOpenWorld(person))
            return EndStory(scene, "nobody is here");
        if (std::none_of(scene.Cast.begin(), scene.Cast.end(), [](Actor const& actor) { return actor.Here(); }) && scene.Beats.empty() && scene.Timers.empty())
            return EndStory(scene, "nobody is left");

        if (scene.Now != Phase::Gather)
            KeepThePeace(scene);
        WatchSteps(scene);
        if (StoryWaits(scene, person, passed))
            return;
        RunBeats(scene);
        for (size_t i = 0; i < scene.Timers.size() && scene.Now != Phase::Done; )
        {
            if (scene.Timers[i].Due > now)
            {
                ++i;
                continue;
            }
            Step const step = std::move(scene.Timers[i].Do);
            scene.Timers.erase(scene.Timers.begin() + i);
            step(scene);
        }
        if (scene.Now == Phase::Done)
            return;
        TickSky(scene, person);

        // Gone off somewhere else. What they have begun will still be there.
        float const yards = person->GetMapId() != a->MapId && scene.AtSite ? 9999.0f : scene.AtSite ? person->GetExactDist2d(scene.X, scene.Y)
            : [&]() { Player* bot = BotOf(scene, Voice(scene)); return bot && bot->GetMap() == person->GetMap() ? bot->GetDistance(person) : 9999.0f; }();
        if (scene.Now > Phase::Approach && scene.Now < Phase::Leave && scene.Now != Phase::Fight && !scene.Closing)
        {
            if (yards < (scene.AtSite ? 130.0f : 170.0f))
                scene.FarSince = 0;
            else if (!scene.FarSince)
                scene.FarSince = now;
            else if (now - scene.FarSince > 20 * IN_MILLISECONDS)
                return EndStory(scene, "they have gone", 30);
        }

        switch (scene.Now)
        {
            case Phase::Gather:
                LandStory(scene, person);
                break;
            case Phase::Approach:
            {
                bool all = true;
                for (size_t i = 0; i < scene.Cast.size(); ++i)
                    all = all && (!scene.Cast[i].Here() || Arrived(scene, i));
                if (scene.AtSite)
                {
                    if (yards > 620.0f)
                        return EndStory(scene, "they are not coming", 20);
                    if (!scene.Dressed && std::any_of(scene.Cast.begin(), scene.Cast.end(), [&](Actor const& actor)
                        {
                            Player* bot = Find(actor.Guid);
                            return bot && bot->GetMap() == person->GetMap() && bot->GetExactDist2d(scene.X, scene.Y) < 60.0f;
                        }))
                    {
                        scene.Dressed = true;
                        StorySet(scene);
                    }
                    // They are standing there, and nobody has come.
                    if (!scene.Dressed && yards < 130.0f && now - scene.PhaseSince > 45 * IN_MILLISECONDS)
                    {
                        if (++scene.Landings > 3)
                            return EndStory(scene, "they could not get there", 30);
                        for (Actor& actor : scene.Cast)
                            actor.Landed = false;
                        Enter(scene, Phase::Gather);
                        scene.Tries = 0;
                        break;
                    }
                    if (!scene.Dressed || yards > 27.0f || person->IsInCombat() || !person->IsAlive() || person->IsInFlight() ||
                        std::fabs(person->GetPositionZ() - scene.Z) > 14.0f || (!all && now - scene.PhaseSince < 25 * IN_MILLISECONDS))
                        break;
                }
                else
                {
                    if (now - scene.PhaseSince > 170 * IN_MILLISECONDS || (now - scene.PhaseSince > 10 * IN_MILLISECONDS && yards > 340.0f))
                        return EndStory(scene, "they could not be caught up with", 90);
                    // Left behind, or put down where no path leads on. Too far off for anybody to see them go.
                    if (yards > 110.0f && scene.Landings < 3 && !person->IsInCombat() && !person->IsInFlight() &&
                        now - scene.PhaseSince > (scene.Near ? 15000u : 45000u))
                    {
                        ++scene.Landings;
                        for (Actor& actor : scene.Cast)
                            actor.Landed = false;
                        Enter(scene, Phase::Gather);
                        scene.Tries = 0;
                        break;
                    }
                    for (size_t i = 0; i < scene.Cast.size(); ++i)
                        if (Player* bot = BotOf(scene, i); bot && !Arrived(scene, i) && !bot->IsInCombat() && bot->GetDistance(person) < 110.0f && IsStuck(scene, i, 9))
                            PullOut(scene, i, person, 24.0f, float(M_PI) + frand(-1.0f, 1.0f));
                    if (person->IsInCombat() || !person->IsAlive() || (!Arrived(scene, 0) && (yards > 30.0f || now - scene.PhaseSince < 60 * IN_MILLISECONDS)) ||
                        (!all && now - scene.PhaseSince < 60 * IN_MILLISECONDS))
                        break;
                }
                Enter(scene, Phase::Play);
                scene.Cursor = now;
                TC_LOG_INFO("scripts.tales", "Tale {} ({}, stage {}) begins for {}.", scene.Id, Tales::KeyOf(scene.What), uint32(a->Stage), scene.PersonName);
                StoryPlay(scene, person);
                break;
            }
            case Phase::Ask:
                if (now >= scene.Until && scene.Beats.empty())
                {
                    Step const quiet = std::move(scene.OnQuiet);
                    scene.OnYes = scene.OnNo = scene.OnQuiet = nullptr;
                    if (quiet)
                        quiet(scene);
                    else
                        Depart(scene);
                    break;
                }
                [[fallthrough]];
            case Phase::Play:
                if (!scene.Closing)
                    StoryTick(scene, person);
                break;
            case Phase::Fight:
                if (!scene.Closing)
                    StoryTick(scene, person);
                if (scene.Now == Phase::Fight)
                    TickBattle(scene, person);
                break;
            case Phase::Leave:
            {
                bool gone = scene.Beats.empty() && scene.Timers.empty();
                for (size_t i = 0; i < scene.Cast.size(); ++i)
                    if (scene.Cast[i].Here())
                        gone = gone && Arrived(scene, i);
                if (gone || now >= scene.Until || (scene.Testing && g_testHurry && now - scene.PhaseSince > 3 * IN_MILLISECONDS))
                    End(scene, true, "told, as far as it goes");
                break;
            }
            default:
                break;
        }
    }

    // --- what just happened -------------------------------------------------------------------------

    void StoryHit(Scene& scene, size_t who, Player* person)
    {
        Actor& actor = scene.Cast[who];
        switch (scene.Now)
        {
            case Phase::Gather:
            case Phase::Leave:
            case Phase::Done:
                return;
            case Phase::Fight:
                if (actor.Side == 1)
                    for (Actor& other : scene.Cast)
                        if (other.Here() && other.Side == 1 && other.Fights)
                            FeudWith(other, person);
                return;
            default:
                if (!scene.Closing)
                    StoryStruck(scene, who, person);
                return;
        }
    }

    void StoryBeaten(Scene& scene, size_t who)
    {
        // By somebody else in it. Whoever it is about is left for the person.
        bool kneels = false;
        {
            std::shared_lock<std::shared_mutex> guard(g_castLock);
            if (auto const itr = g_cast.find(scene.Cast[who].Guid.GetRawValue()); itr != g_cast.end())
                kneels = itr->second.CanYield;
        }
        if (scene.Now != Phase::Fight || kneels)
            return;
        Actor& actor = scene.Cast[who];
        if (actor.Side == 1)
        {
            Lose(scene, who);
            if (!Standing(scene, 1))
                StoryWon(scene, who);
            return;
        }
        actor.Fights = false;
        for (Actor const& other : scene.Cast)
            if (other.Guid != actor.Guid)
                PairStance::Clear(actor.Guid, other.Guid);
        HoldHere(scene, who, true, ObjectGuid::Empty);
        Pose(scene, who, UNIT_STAND_STATE_KNEEL);
        Cry(scene, who, "out");
    }

    void StoryDied(Scene& scene, size_t who, bool theirs)
    {
        Actor& actor = scene.Cast[who];
        if (actor.Dead)
            return;
        actor.Dead = true;
        TC_LOG_INFO("scripts.tales", "Tale {} ({}): {} dies.", scene.Id, Tales::KeyOf(scene.What), actor.Name);
        if (scene.Now == Phase::Fight)
        {
            Cry(scene, who, "slain");
            if (actor.Side == 1 && !Standing(scene, 1))
                StoryWon(scene, who);
            return;
        }
        if (!scene.Closing && scene.Now < Phase::Leave)
        {
            if (theirs)
                if (Player* person = PersonOf(scene))
                    return StoryStruck(scene, who, person);
            EndStory(scene, "one of them is dead", 60);
        }
    }

    // --- every second: who is due for the next of it ---------------------------------------------------

    bool NextScene(Adventure& a, Player* person);

    bool WaitsSomewhereElse(Scene const& scene);

    void TickStories()
    {
        time_t const clock = GameTime::GetGameTime();
        for (auto itr = g_adventures.begin(); itr != g_adventures.end(); )
        {
            Adventure& a = *itr;
            if (a.Over && clock - a.At > time_t(s_cfg.AdventureDays) * DAY)
            {
                if (!a.Testing)
                    CharacterDatabase.PExecute("DELETE FROM character_tales_adventure WHERE person = {} AND tale = '{}'", a.Person, Tales::KeyOf(a.What));
                itr = g_adventures.erase(itr);
                continue;
            }
            ++itr;
            Player* person = a.Over ? nullptr : Find(ObjectGuid::Create<HighGuid::Player>(a.Person));
            if (!person || !InOpenWorld(person) || !On() || !s_cfg.Adventures)
                continue;
            // Thrown out of the log: they have had enough of it.
            if (a.Quest && person->GetQuestStatus(a.Quest) == QUEST_STATUS_NONE)
            {
                TC_LOG_INFO("scripts.tales", "{} has given up the adventure {}.", person->GetName(), Tales::KeyOf(a.What));
                StoryOver(a);
                continue;
            }
            if (clock < a.NotBefore || Now() < a.NextTry)
                continue;
            if (std::any_of(g_scenes.begin(), g_scenes.end(), [person](Scene const& scene)
                { return scene.Person == person->GetGUID() && scene.Now != Phase::Done && !WaitsSomewhereElse(scene); }))
                continue;
            a.NextTry = Now() + (a.What == Tale::Witness ? 1 : 4) * IN_MILLISECONDS;
            if (!NextScene(a, person))
                a.NextTry = Now() + (a.Since ? 3 : 9) * IN_MILLISECONDS;
        }
    }

    void LoadStories()
    {
        uint32 count = 0;
        if (QueryResult result = CharacterDatabase.Query("SELECT person, tale, stage, quest, map, choices, bots, sites, notBefore, at, finished FROM character_tales_adventure"))
            do
            {
                Field* fields = result->Fetch();
                Adventure a;
                a.Person = fields[0].GetUInt32();
                a.What = Tales::FromKey(fields[1].GetString());
                if (!IsAdventure(a.What))
                    continue;
                a.Stage = fields[2].GetUInt8();
                a.Quest = fields[3].GetUInt32();
                a.MapId = fields[4].GetUInt32();
                a.Choices = fields[5].GetUInt32();
                std::istringstream bots(fields[6].GetString());
                for (uint32 bot; bots >> bot; )
                    a.Bots.push_back(bot);
                std::istringstream sites(fields[7].GetString());
                for (Site site; sites >> site.X >> site.Y >> site.Z; )
                    a.Sites.push_back(site);
                a.NotBefore = time_t(fields[8].GetUInt32());
                a.At = time_t(fields[9].GetUInt32());
                a.Over = fields[10].GetUInt8() != 0;
                g_adventures.push_back(a);
                if (a.Quest && !a.Over)
                    StoryQuests::Set(ObjectGuid::Create<HighGuid::Player>(a.Person), a.Quest, MarksOf(a));
                ++count;
            } while (result->NextRow());
        TC_LOG_INFO("scripts.tales", "Tales: {} adventures begun, {}.", count, !s_cfg.Adventures ? "but they are OFF"
            : sObjectMgr->GetQuestTemplate(QUEST_HUNT_TREES) ? "on" : "and OFF, as their quests are not in the world database (tools/tales/adventures.py)");
    }
