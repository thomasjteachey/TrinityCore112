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


// The prisoner, gone on with. Included by custom_tales.cpp.
//
//   the three     a miller is dead, and everybody says that it was the stairs.
//                 The prisoner saw what it was. Three people were up that
//                 night, and two of them know where the other one was
//   the ropes     somebody is paid to stop all this asking
//   the tree      all three, a rope, and whoever they point at
//
// Two things give it away, and both are in what is said. Nobody was ever told
// what the miller was hit with; and whoever did it was with somebody who says
// that they were somewhere else. Point at the wrong one, and that one hangs.

    namespace Witness
    {
        enum Role : uint8 { PRISONER, FISHER, DIGGER, COOK, ROPE, OTHER_ROPE };
        enum Stage : uint8 { THREE = 1, TREE, LETTERS };
        enum Sitting : uint8 { TALKING = 1, ASKED, CHOOSING, SURE, FIGHTING, RUNNING, DONE };
        constexpr uint32 CULPRIT = 3;           // 1 to 3: whose role it is
        constexpr uint32 ASKED_SHIFT = 4;       // and a bit for each of them
        constexpr uint32 AMBUSHED = 1 << 7;
        constexpr uint32 WRONG = 1 << 8;
        constexpr uint32 GOT_AWAY = 1 << 9;
    }

    constexpr uint8 WitnessAlibi(uint8 culprit, uint8 role)
    {
        // The innocent two were together. The third says that it was with the first of them.
        uint8 const first = culprit == Witness::FISHER ? Witness::DIGGER : Witness::FISHER;
        uint8 const second = culprit == Witness::COOK ? Witness::DIGGER : Witness::COOK;
        return role == first ? second : first;
    }

    char const* WitnessCalled(uint8 role)
    {
        return role == Witness::FISHER ? "the fisher" : role == Witness::DIGGER ? "the gravedigger" : "the cook";
    }

    uint32 WitnessFace(uint8 role)
    {
        return role == Witness::FISHER ? 13099 : role == Witness::DIGGER ? 4328 : 3416;
    }

    bool WasAsked(Adventure const& a, uint8 role)
    {
        return a.Choices & (1u << (Witness::ASKED_SHIFT + role - 1));
    }

    uint32 HowManyAsked(Adventure const& a)
    {
        uint32 count = 0;
        for (uint8 role = Witness::FISHER; role <= Witness::COOK; ++role)
            count += WasAsked(a, role) ? 1 : 0;
        return count;
    }

    // --- what the prisoner saw ------------------------------------------------------

    void RescueThanks(Scene& scene);        // as it always went

    void WitnessBegins(Scene& scene)
    {
        Player* person = PersonOf(scene);
        std::vector<Site> sites;
        // Looked for when it was offered, and again now: they have not gone far.
        if (!person || (!FindSites(person, 4, 230.0f, 600.0f, 130.0f, sites) && (sites.clear(), !FindSites(person, 4, 220.0f, 800.0f, 90.0f, sites))))
            return RescueThanks(scene);
        for (size_t i = 1; i < scene.Cast.size(); ++i)
            Release(scene, scene.Cast[i], false);
        scene.Cast.erase(scene.Cast.begin() + 1, scene.Cast.end());     // they are past telling anybody
        Adventure& a = BeginStory(scene, Tale::Witness);
        a.Stage = Witness::THREE;
        a.Choices = urand(1, 3);
        a.Sites = sites;
        StandNear(scene, 0, 4.0f);
        Tell(scene, Witness::PRISONER, "witness.story");
        After(scene, 0, [](Scene& s)
        {
            if (Adventure* story = StoryOf(s))
                GiveQuest(*story, QUEST_WITNESS_THREE, { story->Sites[0], story->Sites[1], story->Sites[2] });
        });
        Tell(scene, Witness::PRISONER, "witness.story.go");
        Depart(scene);
    }

    void WitnessOffers(Scene& scene)
    {
        Player* person = PersonOf(scene);
        std::vector<Site> sites;
        if (!MayBegin(person, Tale::Witness) || !FindSites(person, 4, 220.0f, 800.0f, 90.0f, sites))
            return RescueThanks(scene);
        After(scene, 2500, [](Scene&) { });
        Tell(scene, Witness::PRISONER, "witness.ask");
        Ask(scene, 50, WitnessBegins, RescueThanks, RescueThanks);
    }

    // --- three people who were up that night ---------------------------------------------

    void WitnessSays(Scene& scene, bool scared)
    {
        Adventure* a = StoryOf(scene);
        if (!a || scene.Pass != Witness::TALKING)
            return;
        StopAsking(scene);
        scene.Pass = Witness::ASKED;
        scene.Closing = true;
        uint8 const role = scene.Cast[Voice(scene)].Role, culprit = a->Choices & Witness::CULPRIT;
        scene.Words["{alibi}"] = WitnessCalled(WitnessAlibi(culprit, role));
        if (scared)
            Tell(scene, role, "witness.scared");
        Tell(scene, role, Trinity::StringFormat("witness.{}.{}", uint32(role), role == culprit ? "lies" : "says").c_str());
        After(scene, 100, [role](Scene& s)
        {
            Adventure* story = StoryOf(s);
            if (!story)
                return;
            story->Choices |= 1u << (Witness::ASKED_SHIFT + role - 1);
            Credit(*story, role - 1);
            if (HowManyAsked(*story) < 3)
                return SaveStory(*story);
            FinishQuest(*story);
            story->Stage = Witness::TREE;
            GiveQuest(*story, QUEST_WITNESS_TREE, { story->Sites[3] });
        });
        After(scene, 15000, [](Scene& s) { EndStory(s, "that is what it had to say", 5); });
    }

    void WitnessHomePlay(Scene& scene)
    {
        scene.Pass = Witness::TALKING;
        uint8 const role = scene.Cast[Voice(scene)].Role;
        Tell(scene, role, Trinity::StringFormat("witness.{}.hello", uint32(role)).c_str());
        Step const tells = [](Scene& s) { WitnessSays(s, false); };
        Ask(scene, 35, tells, [role, tells](Scene& s)
        {
            Enter(s, Phase::Play);
            Tell(s, role, "witness.what.then");
            Ask(s, 30, tells, tells, tells);
        }, tells);
    }

    // --- the ropes ----------------------------------------------------------------------------

    void WitnessAmbush(Scene& scene)
    {
        scene.Pass = Witness::TALKING;
        scene.Hot = true;
        Tell(scene, Witness::ROPE, "witness.ropes");
        Tell(scene, Witness::OTHER_ROPE, "witness.ropes.other");
        After(scene, 1200, [](Scene& s)
        {
            if (Adventure* a = StoryOf(s))
            {
                a->Choices |= Witness::AMBUSHED;
                SaveStory(*a);
            }
            s.Pass = Witness::FIGHTING;
            Battle(s);
            Strength(s, Witness::ROPE, 60);
            Strength(s, Witness::OTHER_ROPE, 60);
        });
    }

    // --- the tree ---------------------------------------------------------------------------------

    void WitnessChooses(Scene& scene);

    void WitnessNames(Scene& scene, uint8 role)
    {
        if (scene.Pass != Witness::CHOOSING || !IsThere(scene, role))
            return;
        StopAsking(scene);
        scene.Pass = Witness::SURE;
        scene.Told = role;
        scene.Words["{accused}"] = WitnessCalled(role);
        size_t const who = By(scene, role);
        HoldHere(scene, who, false, scene.Person);
        Gesture(scene, who, EMOTE_ONESHOT_EXCLAMATION);
        Tell(scene, Witness::PRISONER, "witness.sure");
        Ask(scene, 40, [](Scene& s)
        {
            Adventure* a = StoryOf(s);
            if (!a)
                return;
            StopAsking(s);
            uint8 const accused = s.Told, culprit = a->Choices & Witness::CULPRIT;
            if (accused == culprit)
            {
                Tell(s, accused, Trinity::StringFormat("witness.{}.confesses", uint32(accused)).c_str());
                return After(s, 300, [culprit](Scene& t)
                {
                    size_t const it = By(t, culprit);
                    if (it >= t.Cast.size())
                        return;
                    t.Cast[it].Side = 1;
                    t.Cast[it].Fights = true;
                    t.Pass = Witness::FIGHTING;
                    Battle(t);
                    Strength(t, culprit, 90);
                    Unkillable(t, culprit);
                });
            }
            // And there is only the one rope.
            a->Choices |= Witness::WRONG;
            SaveStory(*a);
            s.Closing = true;
            size_t const hanged = By(s, accused);
            SendTo(s, hanged, SpotOf(s, -1.2f, 0.0f), s.Person, true, 1.0f);
            Tell(s, accused, Trinity::StringFormat("witness.{}.innocent", uint32(accused)).c_str());
            After(s, 1500, [accused](Scene& t)
            {
                TakeProp(t, Prop::Barrel);
                size_t const who = By(t, accused);
                Puff(t, who, Kit::Smoke);
                Lose(t, who);
                TC_LOG_INFO("scripts.tales", "Tale {}: {} hangs for it, and had nothing to do with it.", t.Id, t.Cast[who].Name);
            });
            After(s, 3500, [](Scene&) { });
            Tell(s, culprit, "witness.whistles");
            Tell(s, Witness::PRISONER, "witness.never.said");
            After(s, 300, [culprit](Scene& t)
            {
                size_t const it = By(t, culprit);
                Player* person = PersonOf(t);
                if (it >= t.Cast.size() || !person)
                    return;
                Blurt(t, culprit, "witness.bolts", true);
                t.Closing = false;
                t.Pass = Witness::RUNNING;
                t.Mark = Now();
                t.Cast[it].Side = 1;
                t.Cast[it].Fights = true;
                Hold(t.Cast[it], person, Stance::Feud, true);       // and the first blow is told (WitnessStruck)
                Unkillable(t, culprit);
                float x, y, z;
                Player* bot = BotOf(t, it);
                if (bot && PveManager::FindSceneSpot(bot, 95.0f, person->GetAbsoluteAngle(bot), x, y, z, false) == PveManager::SceneLanding::Done)
                    SendTo(t, it, Position(x, y, z), ObjectGuid::Empty, false, 2.0f, true);
            });
        }, [](Scene& s)
        {
            StopAsking(s);
            Tell(s, Witness::PRISONER, "witness.not.sure");
            WitnessChooses(s);
        }, [](Scene& s)
        {
            StopAsking(s);
            Tell(s, Witness::PRISONER, "witness.not.sure");
            WitnessChooses(s);
        });
    }

    void WitnessChooses(Scene& scene)
    {
        scene.Pass = Witness::CHOOSING;
        Wait(scene, 75, [](Scene& s)
        {
            Enter(s, Phase::Play);
            Tell(s, Witness::PRISONER, "witness.waits");
            if (++s.Count < 3)
                return WitnessChooses(s);
            Depart(s, false, 60);
        });
    }

    void WitnessTreePlay(Scene& scene)
    {
        scene.Pass = Witness::TALKING;
        Tell(scene, Witness::PRISONER, "witness.tree");
        for (uint8 const role : { Witness::FISHER, Witness::DIGGER, Witness::COOK })
            Tell(scene, role, Trinity::StringFormat("witness.{}.tree", uint32(role)).c_str());
        Tell(scene, Witness::PRISONER, "witness.which");
        WitnessChooses(scene);
    }

    // They have whoever did it, one way or the other.
    void WitnessCaught(Scene& scene, size_t who)
    {
        Adventure* a = StoryOf(scene);
        if (!a)
            return;
        uint8 const culprit = scene.Cast[who].Role;
        bool const late = a->Choices & Witness::WRONG;
        Peace(scene);
        scene.Pass = Witness::DONE;
        scene.Closing = true;
        Pose(scene, who, UNIT_STAND_STATE_KNEEL);
        Tell(scene, culprit, "witness.beaten");
        Tell(scene, Witness::PRISONER, late ? "witness.late" : "witness.justice");
        After(scene, 200, [culprit](Scene& s)
        {
            Adventure* story = StoryOf(s);
            if (!story)
                return;
            Credit(*story, 0);
            FinishQuest(*story);
            ForCompany(*story, [&](Player* one)
            {
                if (one->GetGUID() == s.Person)
                    GiveOdd(one, OddGear::CHEESE, s.Cast[By(s, culprit)].Guid);
                else
                    Give(one, 2 * PurseFor(one));
            });
            StoryOver(*story);
        });
        Tell(scene, culprit, "witness.led.away");
        Depart(scene);
    }

    void WitnessLost(Scene& scene, Adventure& a, Player* person)
    {
        uint8 const culprit = a.Choices & Witness::CULPRIT;
        scene.Pass = Witness::DONE;
        scene.Closing = true;
        a.Choices |= Witness::GOT_AWAY;
        if (size_t const it = By(scene, culprit); it < scene.Cast.size())
            Release(scene, scene.Cast[it], true);
        Tell(scene, Witness::PRISONER, "witness.gone");
        // Somebody will want to know about the one who hangs there.
        for (Actor const& actor : scene.Cast)
            if (actor.Dead && actor.Role >= Witness::FISHER && actor.Role <= Witness::COOK)
            {
                Bond& bond = BondOf(person, ObjectGuid::Create<HighGuid::Player>(a.Bots[Witness::PRISONER]));
                bond.Outcome = Last::Bereaved;
                bond.How = actor.Name;
                bond.At = GameTime::GetGameTime();
                bond.Met = std::max<uint32>(bond.Met, 1);
                SaveBond(bond, a.Testing);
            }
        After(scene, 200, [](Scene& s)
        {
            if (Adventure* story = StoryOf(s))
            {
                Credit(*story, 0);
                FinishQuest(*story);
                NextChapter(*story, Witness::LETTERS, s_cfg.AdventureMinutes);
            }
        });
        Depart(scene);
    }

    // --- all of it ------------------------------------------------------------------------------------

    // All three of them are at home at the same time: nobody knows whom they will go to first. And whoever
    // is paid to stop it may be on the way meanwhile.
    bool WaitsSomewhereElse(Scene const& scene)
    {
        return scene.What == Tale::Witness && scene.Story == Witness::THREE && scene.Now <= Phase::Approach;
    }

    bool IsAtHome(Player const* person, uint8 role)
    {
        return std::any_of(g_scenes.begin(), g_scenes.end(), [person, role](Scene const& scene)
        {
            return scene.Person == person->GetGUID() && WaitsSomewhereElse(scene) && !scene.Cast.empty() && scene.Cast[0].Role == role;
        });
    }

    Scene* WitnessStage(Adventure& a, Player* person)
    {
        switch (a.Stage)
        {
            case Witness::THREE:
            {
                if (a.Sites.size() < 4)
                    return nullptr;
                uint8 nearest = 0;
                float best = 9999.0f;
                for (uint8 role = Witness::FISHER; role <= Witness::COOK; ++role)
                    if (Site const& site = a.Sites[role - 1]; !WasAsked(a, role) && !IsAtHome(person, role) && NearSite(a, person, site))
                        if (float const yards = person->GetExactDist2d(site.X, site.Y); yards < best)
                            nearest = role, best = yards;
                if (nearest)
                    return StageStory(a, person, { { nearest, WitnessFace(nearest), 1.0f, 2.5f, 1.0f, 0, false } }, &a.Sites[nearest - 1]);
                // Whoever cannot be found three times is not worth the money.
                if (HowManyAsked(a) < 2 || (a.Choices & Witness::AMBUSHED) || a.Sent >= 3 || IsAtHome(person, Witness::ROPE) || !MayBeVisited(person))
                    return nullptr;
                ++a.Sent;
                return StageStory(a, person, { { Witness::ROPE, 2361, 1.0f, 7.0f, 0.0f, 1 }, { Witness::OTHER_ROPE, 2362, 1.0f, 9.0f, 0.0f, 1 } }, nullptr);
            }
            case Witness::TREE:
                if (a.Sites.size() < 4 || !NearSite(a, person, a.Sites[3]))
                    return nullptr;
                return StageStory(a, person, {
                    { Witness::PRISONER, 0, 1.0f, 5.0f, 5.5f, 0, false }, { Witness::FISHER, WitnessFace(Witness::FISHER), 1.0f, 5.0f, -3.0f, 0, false },
                    { Witness::DIGGER, WitnessFace(Witness::DIGGER), 1.0f, 5.5f, -0.5f, 0, false }, { Witness::COOK, WitnessFace(Witness::COOK), 1.0f, 5.0f, 2.0f, 0, false } }, &a.Sites[3]);
            case Witness::LETTERS:
                Letter(a, a.Choices & Witness::CULPRIT, "witness.letter", 0);
                StoryOver(a);
                return nullptr;
            default:
                return nullptr;
        }
    }

    void WitnessSet(Scene& scene, Adventure const& a)
    {
        if (a.Stage == Witness::TREE)
        {
            PutProp(scene, Prop::Gallows, SpotOf(scene, -2.0f, 0.0f), scene.O);
            PutProp(scene, Prop::Barrel, SpotOf(scene, -1.2f, 0.9f));
            return;
        }
        switch (scene.Cast[0].Role)
        {
            case Witness::FISHER:
                PutProp(scene, Prop::FishRack, SpotOf(scene, -1.5f, 4.0f), scene.O);
                PutProp(scene, Prop::Barrel, SpotOf(scene, 0.0f, -3.0f));
                return;
            case Witness::DIGGER:
                PutProp(scene, Prop::Grave, SpotOf(scene, -1.0f, -2.5f), scene.O);
                PutProp(scene, Prop::Dirt, SpotOf(scene, -2.5f, 2.0f), scene.O);
                return;
            case Witness::COOK:
                PutProp(scene, Prop::CookFire, SpotOf(scene, 0.0f, -2.0f));
                PutProp(scene, Prop::Table, SpotOf(scene, -2.5f, 2.5f), scene.O);
                PutProp(scene, Prop::Barrel, SpotOf(scene, -3.0f, -3.0f));
                return;
            default:
                return;
        }
    }

    void WitnessPlay(Scene& scene, Adventure const& a)
    {
        if (scene.Cast[0].Role == Witness::ROPE)
            return WitnessAmbush(scene);
        if (a.Stage == Witness::TREE)
            return WitnessTreePlay(scene);
        WitnessHomePlay(scene);
    }

    void WitnessTick(Scene& scene, Player* person, Adventure& a)
    {
        if (scene.Pass != Witness::RUNNING)
            return;
        Player* bot = BotBy(scene, a.Choices & Witness::CULPRIT);
        if (Now() - scene.Mark > 30 * IN_MILLISECONDS || !bot || bot->GetDistance(person) > 110.0f)
            WitnessLost(scene, a, person);
    }

    bool WitnessAnswered(Scene& scene, size_t who, bool at, int8 answer, uint32 emote, std::string const& said)
    {
        std::vector<std::string> const words = Words(said);
        auto const says = [&words](std::initializer_list<char const*> wanted)
        {
            return std::any_of(wanted.begin(), wanted.end(), [&words](char const* word) { return std::find(words.begin(), words.end(), word) != words.end(); });
        };
        switch (scene.Pass)
        {
            case Witness::TALKING:
                if (scene.Now != Phase::Ask)
                    return true;
                if (answer == 2)
                    WitnessSays(scene, true);
                else if (says({ "miller", "cheese", "night", "mill", "who", "where" }))
                    WitnessSays(scene, false);
                else
                    return false;
                return true;
            case Witness::CHOOSING:
                if (scene.Now != Phase::Ask)
                    return true;
                if (says({ "fisher", "fisherman", "angler" }))
                    WitnessNames(scene, Witness::FISHER);
                else if (says({ "digger", "gravedigger", "undertaker" }))
                    WitnessNames(scene, Witness::DIGGER);
                else if (says({ "cook", "chef" }))
                    WitnessNames(scene, Witness::COOK);
                // Pointed at, or anything else that is done to one of them by name.
                else if (at && emote && scene.Cast[who].Role >= Witness::FISHER && scene.Cast[who].Role <= Witness::COOK)
                    WitnessNames(scene, scene.Cast[who].Role);
                return true;
            case Witness::SURE:
                // At whoever it is, or at the prisoner: a nod is a nod.
                return answer == 2;
            default:
                return true;
        }
    }

    void WitnessStruck(Scene& scene, size_t who, Player* person)
    {
        uint8 const role = scene.Cast[who].Role;
        if (scene.Pass == Witness::RUNNING && scene.Cast[who].Here() && scene.Cast[who].Side == 1)
        {
            if (Player* bot = BotOf(scene, who); bot && bot->GetDistance(person) < 60.0f)
            {
                Blurt(scene, role, "witness.cornered", true);
                scene.Pass = Witness::FIGHTING;
                Battle(scene);
                Unkillable(scene, role);
            }
            return;
        }
        if (role == Witness::ROPE || role == Witness::OTHER_ROPE)
        {
            if (scene.Pass == Witness::TALKING)
            {
                if (Adventure* a = StoryOf(scene))
                    a->Choices |= Witness::AMBUSHED;
                scene.Pass = Witness::FIGHTING;
                Battle(scene);
            }
            return;
        }
        if (Forgiven(scene, who, "witness.struck"))
            return;
        ClearBeats(scene);
        Tell(scene, IsThere(scene, role) ? role : scene.Cast[Voice(scene)].Role, "witness.struck.enough", true);
        Depart(scene, true, 180);
    }

    // ---------------------------------------------------------------- which of the four it is

    bool NextScene(Adventure& a, Player* person)
    {
        switch (a.What)
        {
            case Tale::Hunt:    return HuntStage(a, person);
            case Tale::Family:  return FamilyStage(a, person);
            case Tale::Machine: return MachineStage(a, person);
            case Tale::Witness: return WitnessStage(a, person);
            default:            return false;
        }
    }

    void StorySet(Scene& scene)
    {
        Adventure const* a = StoryOf(scene);
        if (!a)
            return;
        switch (a->What)
        {
            case Tale::Hunt:    return HuntSet(scene);
            case Tale::Family:  return FamilySet(scene, *a);
            case Tale::Machine: return MachineSet(scene, *a);
            case Tale::Witness: return WitnessSet(scene, *a);
            default:            return;
        }
    }

    void StoryPlay(Scene& scene, Player* person)
    {
        Adventure* a = StoryOf(scene);
        if (!a)
            return;
        switch (a->What)
        {
            case Tale::Hunt:    return HuntClearing(scene, person);
            case Tale::Family:  return FamilyPlay(scene, person, *a);
            case Tale::Machine: return MachinePlay(scene, person, *a);
            case Tale::Witness: return WitnessPlay(scene, *a);
            default:            return;
        }
    }

    void StoryTick(Scene& scene, Player* person)
    {
        Adventure* a = StoryOf(scene);
        if (!a)
            return;
        switch (a->What)
        {
            case Tale::Hunt:    return HuntTick(scene, person, *a);
            case Tale::Family:  return FamilyTick(scene, person, *a);
            case Tale::Machine: return MachineTick(scene, person, *a);
            case Tale::Witness: return WitnessTick(scene, person, *a);
            default:            return;
        }
    }

    // Everybody on the other side is dead, or has been laid out by a friend.
    void StoryWon(Scene& scene, size_t last)
    {
        Player* person = PersonOf(scene);
        if (!person)
            return;
        // Whoever was to yield was killed by something that does not ask.
        switch (scene.What)
        {
            case Tale::Hunt:
                if (Adventure* a = StoryOf(scene))
                {
                    Peace(scene);
                    scene.Found = true;
                    scene.Closing = true;
                    FinishQuest(*a);
                    scene.Pass = Hunt::DONE;
                    After(scene, 2500, HuntCaptainFalls);
                }
                return;
            case Tale::Family:
                return FamilyChair(scene, last);
            case Tale::Witness:
                if (scene.Cast[last].Role >= Witness::ROPE)
                {
                    scene.Closing = true;
                    Peace(scene);
                    ForCompany(*StoryOf(scene), [](Player* one) { Give(one, PurseFor(one)); });
                    After(scene, 3500, [](Scene& s) { EndStory(s, "nobody is paid for that", 10); });
                    return;
                }
                return WitnessCaught(scene, last);
            default:
                // It gets up from that as well.
                return EndStory(scene, "it fell over somewhere else", 60);
        }
    }

    void StoryYielded(Scene& scene, size_t who)
    {
        switch (scene.What)
        {
            case Tale::Hunt:
                return scene.Now == Phase::Fight ? HuntBeaten(scene) : void();
            case Tale::Family:
                return scene.Now == Phase::Fight ? FamilyChair(scene, who) : void();
            case Tale::Machine:
                return MachineYields(scene, who);
            case Tale::Witness:
                return scene.Pass == Witness::FIGHTING || scene.Pass == Witness::RUNNING ? WitnessCaught(scene, who) : void();
            default:
                return;
        }
    }

    void StoryStruck(Scene& scene, size_t who, Player* person)
    {
        Adventure* a = StoryOf(scene);
        if (!a)
            return;
        switch (a->What)
        {
            case Tale::Hunt:    return HuntStruck(scene, who);
            case Tale::Family:  return FamilyStruck(scene, who, *a);
            case Tale::Machine: return MachineStruck(scene, who);
            case Tale::Witness: return WitnessStruck(scene, who, person);
            default:            return;
        }
    }

    void StoryClicked(Scene& scene, Player* person, uint32 entry, ObjectGuid prop)
    {
        if (!prop.IsEmpty() && std::find(scene.Props.begin(), scene.Props.end(), prop) == scene.Props.end())
            return;
        if (scene.What == Tale::Hunt)
            return HuntClicked(scene, entry);
        if (scene.What == Tale::Machine && entry == Prop::Fuse)
            MachineFuse(scene, person);
    }

    // answer: 1 a nod, -1 a shake of the head, 2 a threat, 0 something else.
    // at: they were looking at the one it is about.
    bool StoryAnswered(Scene& scene, Player* person, size_t who, bool at, int8 answer, uint32 emote, std::string const& said)
    {
        Adventure* a = StoryOf(scene);
        if (!a || scene.Closing || !IsCompany(*a, person->GetGUID()))
            return true;
        if (answer && scene.Now == Phase::Ask && Now() < scene.Heard)
            return true;
        bool done = false;
        switch (a->What)
        {
            case Tale::Hunt:
                scene.Flag |= scene.Pass == Hunt::WATCHED && (emote == TEXT_EMOTE_LAYDOWN || emote == TEXT_EMOTE_SIT || emote == TEXT_EMOTE_KNEEL || emote == TEXT_EMOTE_SLEEP);
                break;
            case Tale::Family:
                done = FamilyAnswered(scene, *a, answer, said);
                break;
            case Tale::Witness:
                done = WitnessAnswered(scene, who, at, answer, emote, said);
                break;
            default:
                break;
        }
        if (done || scene.Now != Phase::Ask || !answer)
            return true;
        Step const step = answer == 1 || (answer == 2 && scene.What == Tale::Machine) ? scene.OnYes : scene.OnNo;
        if (!step)
            return true;
        scene.Answerer = person->GetGUID();
        ClearBeats(scene);
        scene.OnYes = scene.OnNo = scene.OnQuiet = nullptr;
        step(scene);
        return true;
    }
