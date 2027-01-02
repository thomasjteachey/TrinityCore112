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


// Come with it if you want to live, gone on with. Included by custom_tales.cpp.
//
//   the run       something is walking after them. It never runs, and it never
//                 stops, and it says good afternoon
//   it does not   twice more, on other days, as somebody who stands by the road
//   stop          and is not quite right
//   somewhere hot it has to be brought into the fire, not beside it; and then
//                 there is one more of them left
//
// It can be taken apart at any time, and gets up again. Nothing about it is a
// fight until the last of it: it only walks, and when it arrives it shakes hands.

    namespace Machine
    {
        enum Role : uint8 { PROTECTOR, IT };
        enum Stage : uint8 { RUN = 1, FIRST, SECOND, FORGE };
        enum Sitting : uint8 { TALKING = 1, RUNNING, POWDER, GUISE, CHASED, FIGHTING, LAST, DONE };
        enum Walker : uint8 { HIDDEN, WALKING, PIECES };
        constexpr float FIRE = 7.5f;
    }

    // --- the thing itself ------------------------------------------------------------

    void MachineWalks(Scene& scene)
    {
        size_t const it = By(scene, Machine::IT);
        Player* person = PersonOf(scene);
        if (it >= scene.Cast.size() || !person)
            return;
        scene.Walker = Machine::WALKING;
        EditCast(scene.Cast[it].Guid, [](CastInfo& info) { info.GraceUntil = 0; });
        for (Player* one : Fighters(scene))
            FeudWith(scene.Cast[it], one);
        Unkillable(scene, Machine::IT);
        Follow(scene, it, person->GetGUID(), 1.5f, true, true);
    }

    void MachineShows(Scene& scene, float yards, float turn, char const* key)
    {
        size_t const it = By(scene, Machine::IT);
        Player* person = PersonOf(scene);
        Player* bot = BotOf(scene, it);
        float x, y, z;
        if (!bot || !person)
            return;
        // On a hillside there may be no such place, nor any nearer: then from where it is.
        bool found = false;
        for (float const part : { 1.0f, 0.75f, 0.5f })
            for (float const more : { 0.0f, 1.7f, -1.7f, float(M_PI) })
                found = found || BesideThem(person, yards * part, turn + more, x, y, z);
        if (!found && (bot->GetMap() != person->GetMap() || bot->GetDistance(person) > 60.0f))
            return;
        if (!found)
            bot->GetPosition(x, y, z);
        Hide(scene, it, true);
        Appear(scene, it, x, y, z);
        std::string const line = key;
        Later(scene, 600, [line](Scene& s)
        {
            size_t const who = By(s, Machine::IT);
            if (who >= s.Cast.size() || s.Closing)
                return;
            s.Cast[who].Veiled = false;
            Hide(s, who, false);
            Puff(s, who, Kit::Lightning);
            Blurt(s, Machine::IT, line.c_str());
            MachineWalks(s);
        });
    }

    // Every tick, as long as it is after them.
    void MachineChases(Scene& scene, Player* person)
    {
        size_t const it = By(scene, Machine::IT);
        Player* bot = BotOf(scene, it);
        uint32 const now = Now();
        if (!bot || !bot->IsAlive() || scene.Walker == Machine::HIDDEN)
            return;
        if (scene.Walker == Machine::PIECES)
        {
            if (now < scene.Until)
                return;
            bot->SetFullHealth();
            Pose(scene, it, UNIT_STAND_STATE_STAND);
            Puff(scene, it, Kit::Lightning);
            Blurt(scene, Machine::IT, "machine.it.rises");
            return MachineWalks(scene);
        }
        float const apart = bot->GetMap() == person->GetMap() ? bot->GetDistance(person) : 999.0f;
        if ((apart > 46.0f || (apart > 6.0f && IsStuck(scene, it, 7))) && now > scene.NextAim && person->IsAlive())
        {
            // It did not run. It is just there already.
            scene.NextAim = now + 9 * IN_MILLISECONDS;
            return MachineShows(scene, 25.0f, frand(-0.7f, 0.7f), "machine.it.ahead");
        }
        if (apart < 3.8f && now > scene.NextTarget && person->IsAlive() && bot->IsVisible())
        {
            scene.NextTarget = now + 6 * IN_MILLISECONDS;
            Gesture(scene, it, EMOTE_ONESHOT_ATTACK_UNARMED);
            Singe(person, 12);
            Fling(person, bot->GetPositionX(), bot->GetPositionY(), 13.0f, 8.0f);
            Blurt(scene, Machine::IT, "machine.it.hand");
            return;
        }
        if (now > scene.Next)
        {
            scene.Next = now + urand(13, 18) * IN_MILLISECONDS;
            Blurt(scene, Machine::IT, "machine.it.walks");
        }
    }

    void MachineFallsApart(Scene& scene, uint32 ms, char const* key)
    {
        size_t const it = By(scene, Machine::IT);
        Player* bot = BotOf(scene, it);
        if (!bot)
            return;
        MakePeace(scene, scene.Cast[it]);
        // Nobody can do more to it than that, as long as it lies there.
        EditCast(scene.Cast[it].Guid, [ms](CastInfo& info) { info.GraceUntil = Now() + std::max<uint32>(ms, 5500); });
        bot->CombatStop(true);
        Cleanse(bot);
        HoldHere(scene, it, true, ObjectGuid::Empty);
        Puff(scene, it, Kit::Boom);
        Pose(scene, it, UNIT_STAND_STATE_DEAD);
        scene.Walker = Machine::PIECES;
        scene.Until = Now() + ms;
        Blurt(scene, Machine::IT, key);
    }

    // --- the run -------------------------------------------------------------------------

    // Whoever plays the other one: a good way off yet, and nobody sees it get ready.
    bool MachineFindsIt(Scene& scene, Adventure& a, Player* person)
    {
        Part const part{ Machine::IT, 0, 1.0f, 0.0f, 0.0f, 1, true, true, (1u << CLASS_WARRIOR) | (1u << CLASS_PALADIN) | (1u << CLASS_ROGUE) | (1u << CLASS_DEATH_KNIGHT) };
        std::set<ObjectGuid> const taken{ scene.Cast[0].Guid };
        Player* bot = person ? CastFor(a, person, part, taken, scene.Near, false) : nullptr;
        if (!bot)
            return false;
        AddActor(scene, bot, part);
        Wear(scene, scene.Cast.size() - 1, 0, 1.0f, true);
        return true;
    }

    void MachineLeads(Scene& scene)
    {
        scene.Pass = Machine::RUNNING;
        scene.WaitSince = 0;
        SendTo(scene, By(scene, Machine::PROTECTOR), scene.Goal, ObjectGuid::Empty, false, 3.0f);
    }

    void MachineBegins(Scene& scene)
    {
        Player* person = PersonOf(scene);
        Site const safe{ scene.Goal.GetPositionX(), scene.Goal.GetPositionY(), scene.Goal.GetPositionZ() };
        Adventure& a = BeginStory(scene, Tale::Machine);
        a.Stage = Machine::RUN;
        a.Sites = { safe };
        scene.Story = a.Stage;
        scene.Pass = Machine::TALKING;
        scene.Hot = true;
        scene.Yards = std::max(1.0f, person ? person->GetExactDist2d(scene.Goal) : 1.0f);
        MachineFindsIt(scene, a, person);
        Tell(scene, Machine::PROTECTOR, "machine.yes");
        After(scene, 0, [](Scene& s)
        {
            if (Adventure* story = StoryOf(s))
                GiveQuest(*story, QUEST_MACHINE_COME, story->Sites);
            MachineLeads(s);
        });
    }

    void ProtectorGoesHome(Scene& scene);       // custom_tales_pictures.inl: as it always went

    void MachineOffers(Scene& scene)
    {
        Player* person = PersonOf(scene);
        if (!person || !MayBegin(person, Tale::Machine) || (scene.Yards <= 0.0f && scene.Tries > 24))
            return ProtectorGoesHome(scene);
        if (scene.Yards <= 0.0f)
            return After(scene, 300, MachineOffers);    // still being looked for (ScoutAhead)
        scene.Tries = 0;
        scene.Watching = false;
        Tell(scene, Machine::PROTECTOR, "machine.ask");
        Ask(scene, 45, MachineBegins, ProtectorGoesHome, ProtectorGoesHome);
    }

    // Until it has been brought: from 210 yards out, behind them.
    void MachineFetchesIt(Scene& scene, Player* person, Adventure& a)
    {
        size_t const it = By(scene, Machine::IT);
        if (Now() < scene.NextAim || (it < scene.Cast.size() && scene.Cast[it].Landed))
            return;
        scene.NextAim = Now() + 1500;
        // Everybody had something on when it began.
        if (it >= scene.Cast.size())
        {
            MachineFindsIt(scene, a, person);
            return;
        }
        Player* bot = BotOf(scene, it);
        if (bot && PveManager::LandSceneCast({ bot }, person, &scene.Refusals) == PveManager::SceneLanding::Done)
        {
            scene.Cast[it].Landed = true;
            Follow(scene, it, scene.Person, 34.0f);
        }
    }

    void MachineAtPowder(Scene& scene, Player* person, Adventure& a)
    {
        scene.Pass = Machine::POWDER;
        scene.AtSite = true;
        scene.X = a.Sites[0].X, scene.Y = a.Sites[0].Y, scene.Z = a.Sites[0].Z;
        scene.O = std::atan2(person->GetPositionY() - scene.Y, person->GetPositionX() - scene.X);
        scene.Mark = Now();
        StorySet(scene);
        SendTo(scene, By(scene, Machine::PROTECTOR), SpotOf(scene, -14.0f, 3.0f), scene.Person);
        Blurt(scene, Machine::PROTECTOR, "machine.powder", true);
        scene.NextAim = Now() + 5000;
    }

    void MachineRuns(Scene& scene, Player* person, Adventure& a)
    {
        size_t const lead = By(scene, Machine::PROTECTOR);
        Player* bot = BotOf(scene, lead);
        if (!bot)
            return EndStory(scene, "the protector is gone", 60);
        uint32 const now = Now();
        float const apart = bot->GetMap() == person->GetMap() ? bot->GetDistance(person) : 999.0f;
        if (!scene.WaitSince && apart > 28.0f)
        {
            HoldHere(scene, lead, true, scene.Person);
            scene.WaitSince = now;
            Blurt(scene, Machine::PROTECTOR, "machine.hurry", true);
        }
        else if (scene.WaitSince)
        {
            if (apart < 14.0f)
                return MachineLeads(scene);
            if (now - scene.WaitSince > 55 * IN_MILLISECONDS)
            {
                Tell(scene, Machine::PROTECTOR, "machine.ahead", true);
                return Depart(scene, true, 40);
            }
            return;
        }
        float const done = 1.0f - bot->GetExactDist2d(scene.Goal) / scene.Yards;
        if (scene.Told == 0 && done > 0.18f && By(scene, Machine::IT) < scene.Cast.size() && scene.Cast[By(scene, Machine::IT)].Landed)
        {
            ++scene.Told;
            MachineShows(scene, 27.0f, float(M_PI), "machine.it.hello");
            Later(scene, 4200, [](Scene& s) { Blurt(s, Machine::PROTECTOR, "machine.there", true); });
        }
        else if (scene.Told == 1 && done > 0.55f)
        {
            ++scene.Told;
            Blurt(scene, Machine::PROTECTOR, "machine.road");
        }
        else if (bot->GetExactDist2d(scene.Goal) < 7.0f && apart < 26.0f)
            MachineAtPowder(scene, person, a);
    }

    // Lit. Was it beside it?
    void MachineFuse(Scene& scene, Player* person)
    {
        size_t const it = By(scene, Machine::IT);
        Player* bot = BotOf(scene, it);
        Adventure* a = StoryOf(scene);
        if (scene.Pass != Machine::POWDER || scene.Closing || !a || !person)
            return;
        if (!bot || scene.Walker == Machine::HIDDEN || bot->GetExactDist2d(scene.X, scene.Y) > 7.0f)
        {
            if (Now() > scene.Mark)
            {
                scene.Mark = Now() + 4 * IN_MILLISECONDS;
                Blurt(scene, Machine::PROTECTOR, "machine.notyet", true);
            }
            return;
        }
        scene.Pass = Machine::DONE;
        scene.Closing = true;
        scene.Walker = Machine::HIDDEN;
        MakePeace(scene, scene.Cast[it]);
        bot->CombatStop(true);
        TakeProp(scene, Prop::Fuse);
        TakeProp(scene, Prop::Kegs);
        for (float const off : { 0.0f, 2.5f, -2.5f })
            Burst(scene, SpotOf(scene, off, off * 0.6f), Kit::Boom);
        float const away = person->GetAbsoluteAngle(bot);
        Position at(bot->GetPositionX() + 14.0f * std::cos(away), bot->GetPositionY() + 14.0f * std::sin(away), bot->GetPositionZ());
        person->UpdateAllowedPositionZ(at.m_positionX, at.m_positionY, at.m_positionZ);
        uint32 const airborne = Hurl(scene, it, at, 14.0f);
        Blurt(scene, Machine::IT, "machine.it.boom", true);
        Later(scene, airborne / 2, [](Scene& s)
        {
            size_t const gone = By(s, Machine::IT);
            if (gone >= s.Cast.size())
                return;
            Puff(s, gone, Kit::Boom);
            Hide(s, gone, true);
            Release(s, s.Cast[gone], true);
        });
        ClearBeats(scene);
        SendTo(scene, By(scene, Machine::PROTECTOR), SpotOf(scene, 4.0f, 3.0f), scene.Person);
        After(scene, 4500, [](Scene& s)
        {
            Adventure* story = StoryOf(s);
            if (!story)
                return;
            FinishQuest(*story);
            ForCompany(*story, [](Player* one) { Give(one, PurseFor(one)); });
            Tell(s, Machine::PROTECTOR, "machine.after");
            After(s, 100, [](Scene& t)
            {
                if (Adventure* next = StoryOf(t))
                {
                    GiveQuest(*next, QUEST_MACHINE_STOP, { });
                    NextChapter(*next, Machine::FIRST, s_cfg.AdventureMinutes);
                }
            });
            Tell(s, Machine::PROTECTOR, "machine.after.go");
            Depart(s);
        });
    }

    // --- it does not stop ---------------------------------------------------------------------

    // By the road, in somebody else's clothes.
    uint32 MachineGuise(uint32 which)
    {
        static constexpr uint32 kFaces[] = { 1291, 19542, 1943, 3416 };     // an innkeeper, an angler, a farmer, a cook
        return kFaces[which % std::size(kFaces)];
    }

    void MachineFound(Scene& scene)
    {
        if (scene.Pass != Machine::GUISE)
            return;
        ClearBeats(scene);
        scene.OnYes = scene.OnNo = scene.OnQuiet = nullptr;
        Enter(scene, Phase::Play);
        scene.Pass = Machine::CHASED;
        scene.Hot = true;
        scene.Mark = Now();
        Blurt(scene, Machine::IT, "machine.guise.out");
        Later(scene, 2600, [](Scene& s)
        {
            size_t const it = By(s, Machine::IT);
            Puff(s, it, Kit::Change);
            Wear(s, it, Face::Metal, 0.45f);
            MachineWalks(s);
        });
    }

    void MachineGuisePlay(Scene& scene, Adventure const& a)
    {
        scene.Pass = Machine::GUISE;
        scene.Next = Now() + 25 * IN_MILLISECONDS;
        uint32 const which = a.Choices & 3;
        HoldHere(scene, By(scene, Machine::IT), true, scene.Person);
        Gesture(scene, By(scene, Machine::IT), EMOTE_ONESHOT_WAVE);
        Tell(scene, Machine::IT, Trinity::StringFormat("machine.guise.{}", which).c_str());
        Ask(scene, 30, MachineFound, MachineFound, MachineFound);
    }

    void MachineTakenApart(Scene& scene)
    {
        Adventure* a = StoryOf(scene);
        if (!a)
            return;
        scene.Pass = Machine::DONE;
        scene.Closing = true;
        bool const second = a->Stage == Machine::SECOND;
        MachineFallsApart(scene, 60 * IN_MILLISECONDS, "machine.it.apart");
        Credit(*a, 0);
        ForCompany(*a, [](Player* one) { Give(one, PurseFor(one)); });
        a->Choices = (a->Choices & ~3u) | ((a->Choices + 1) & 3u);
        After(scene, 5500, [](Scene& s)
        {
            size_t const it = By(s, Machine::IT);
            Puff(s, it, Kit::Smoke);
            Hide(s, it, true);
            if (it < s.Cast.size())
                Release(s, s.Cast[it], true);
        });
        if (!second)
        {
            NextChapter(*a, Machine::SECOND, s_cfg.AdventureMinutes);
            return After(scene, 1500, [](Scene& s) { EndStory(s, "it rolls away, a piece at a time"); });
        }
        FinishQuest(*a);
        // And somebody has been running to catch up.
        After(scene, 500, [](Scene& s)
        {
            Adventure* story = StoryOf(s);
            Player* person = PersonOf(s);
            std::vector<Site> sites;
            if (!story || !person)
                return;
            size_t const who = By(s, Machine::PROTECTOR);
            float x, y, z;
            if (who < s.Cast.size() && BesideThem(person, 14.0f, float(M_PI) * 0.8f, x, y, z))
                Appear(s, who, x, y, z);
            bool const found = FindSites(person, 1, 240.0f, 520.0f, 0.0f, sites) || FindSites(person, 1, 170.0f, 900.0f, 0.0f, sites);
            if (found)
            {
                story->MapId = person->GetMapId();
                story->Sites = sites;
                s.Goal = WorldLocation(story->MapId, sites[0].X, sites[0].Y, sites[0].Z);
                story->Stage = Machine::FORGE;
                story->NotBefore = 0;
            }
            else
                NextChapter(*story, Machine::SECOND, 10);
            After(s, 700, [found](Scene& t)
            {
                size_t const come = By(t, Machine::PROTECTOR);
                if (come < t.Cast.size())
                    t.Cast[come].Veiled = false;
                Hide(t, come, false);
                StandNear(t, std::min(come, t.Cast.size() - 1), 5.0f);
                After(t, 1500, [](Scene&) { });
                Tell(t, Machine::PROTECTOR, found ? "machine.heat" : "machine.heat.nowhere");
                After(t, 0, [found](Scene& u)
                {
                    if (Adventure* next = StoryOf(u); next && found)
                        GiveQuest(*next, QUEST_MACHINE_HOT, next->Sites);
                });
                Depart(t);
            });
        });
    }

    // --- somewhere hot ----------------------------------------------------------------------------

    void MachineForgePlay(Scene& scene)
    {
        scene.Pass = Machine::TALKING;
        scene.Hot = true;
        Tell(scene, Machine::PROTECTOR, "machine.forge");
        After(scene, 300, [](Scene& s)
        {
            size_t const it = By(s, Machine::IT);
            if (it >= s.Cast.size())
                return EndStory(s, "it did not come", 60);
            s.Cast[it].Veiled = false;
            Hide(s, it, false);
            Puff(s, it, Kit::Lightning);
            Tell(s, Machine::IT, "machine.it.forge", true);
            After(s, 300, [](Scene& t)
            {
                t.Pass = Machine::FIGHTING;
                Battle(t);
                Strength(t, Machine::IT, 80);
                Unkillable(t, Machine::IT);
                t.Next = Now() + 12 * IN_MILLISECONDS;
            });
        });
    }

    void MachineMelts(Scene& scene, uint8 role, Step then)
    {
        static constexpr float kLeft[] = { 0.40f, 0.34f, 0.27f, 0.20f, 0.13f, 0.07f };
        for (uint32 i = 0; i < std::size(kLeft); ++i)
            Later(scene, 1500 + 1100 * i, [role, i](Scene& s) { Wear(s, By(s, role), Face::Metal, kLeft[i]); });
        Later(scene, 1500 + 1100 * 4, [role](Scene& s) { Gesture(s, By(s, role), EMOTE_ONESHOT_YES); });
        Later(scene, 1500 + 1100 * uint32(std::size(kLeft)), [role, then](Scene& s)
        {
            size_t const gone = By(s, role);
            Puff(s, gone, Kit::Smoke);
            Hide(s, gone, true);
            if (gone < s.Cast.size())
                Release(s, s.Cast[gone], true);
            if (then)
                then(s);
        });
    }

    void MachineEnds(Scene& scene)
    {
        Adventure* a = StoryOf(scene);
        Player* person = PersonOf(scene);
        if (!a || !person)
            return;
        ForCompany(*a, [&](Player* one)
        {
            if (one == person)
                GiveOdd(one, OddGear::HAND, ObjectGuid::Create<HighGuid::Player>(a->Bots[Machine::PROTECTOR]));
            else
                Give(one, 2 * PurseFor(one));
        });
        StoryOver(*a);
    }

    void MachineLastOne(Scene& scene)
    {
        scene.Pass = Machine::LAST;
        Tell(scene, Machine::PROTECTOR, "machine.last");
        MustBeHeard(scene);
        Ask(scene, 50, [](Scene& s)
        {
            StopAsking(s);
            s.Closing = true;
            Tell(s, Machine::PROTECTOR, "machine.last.yes");
            After(s, 100, [](Scene& t)
            {
                size_t const who = By(t, Machine::PROTECTOR);
                Wear(t, who, Face::Metal, 0.45f);
                SendTo(t, who, Position(t.X, t.Y, t.Z), t.Person, true, 1.5f);
                MachineMelts(t, Machine::PROTECTOR, nullptr);
            });
            After(s, 9500, [](Scene& t)
            {
                MachineEnds(t);
                if (Adventure* a = StoryOf(t))
                    Letter(*a, Machine::PROTECTOR, "machine.letter", PurseFor(PersonOf(t)));
                EndStory(t, "there were two of them, and then there were none");
            });
        }, [](Scene& s)
        {
            StopAsking(s);
            s.Closing = true;
            bool const comes = MayFollow(BotBy(s, Machine::PROTECTOR), PersonOf(s));
            Tell(s, Machine::PROTECTOR, comes ? "machine.last.no" : "machine.last.alone");
            After(s, 300, [comes](Scene& t)
            {
                MachineEnds(t);
                if (comes)
                    Join(t, By(t, Machine::PROTECTOR), 60, false);
                if (t.Now != Phase::Done)
                    WalkOff(t);
            });
        }, [](Scene& s)
        {
            StopAsking(s);
            s.Closing = true;
            Tell(s, Machine::PROTECTOR, "machine.last.goes");
            After(s, 300, [](Scene& t) { MachineEnds(t); WalkOff(t); });
        });
    }

    void MachineForgeYields(Scene& scene, size_t who)
    {
        Player* bot = BotOf(scene, who);
        Player* person = PersonOf(scene);
        Adventure* a = StoryOf(scene);
        if (!bot || !person || !a)
            return;
        bool const inFire = bot->GetExactDist2d(scene.X, scene.Y) < Machine::FIRE;
        TC_LOG_INFO("scripts.tales", "Tale {}: it falls apart {:.0f} yards from the fire.", scene.Id, bot->GetExactDist2d(scene.X, scene.Y));
        if (!inFire)
        {
            MachineFallsApart(scene, 0, "machine.it.falls");
            scene.Cast[who].Fights = false;
            Blurt(scene, Machine::PROTECTOR, "machine.beside", true);
            Later(scene, 5000, [](Scene& s)
            {
                size_t const it = By(s, Machine::IT);
                if (s.Now != Phase::Fight || it >= s.Cast.size())
                    return;
                Pose(s, it, UNIT_STAND_STATE_STAND);
                Puff(s, it, Kit::Lightning);
                Blurt(s, Machine::IT, "machine.it.rises");
                s.Cast[it].Fights = true;
                Battle(s);
                Strength(s, Machine::IT, 80);
                Unkillable(s, Machine::IT);
                if (Player* risen = BotOf(s, it))
                    risen->SetHealth(risen->CountPctFromMaxHealth(50));
            });
            return;
        }
        Peace(scene);
        scene.Pass = Machine::TALKING;
        Appear(scene, who, scene.X, scene.Y, scene.Z);
        Blurt(scene, Machine::IT, "machine.it.melts", true);
        MachineMelts(scene, Machine::IT, nullptr);
        After(scene, 9500, [](Scene& s)
        {
            if (Adventure* story = StoryOf(s))
            {
                Credit(*story, 0);
                FinishQuest(*story);
            }
            MachineLastOne(s);
        });
    }

    // --- all of it ------------------------------------------------------------------------------------

    Scene* MachineStage(Adventure& a, Player* person)
    {
        uint32 const blades = (1u << CLASS_WARRIOR) | (1u << CLASS_PALADIN) | (1u << CLASS_ROGUE) | (1u << CLASS_DEATH_KNIGHT);
        switch (a.Stage)
        {
            case Machine::RUN:
                if (a.Sites.empty() || !NearSite(a, person, a.Sites[0]))
                    return nullptr;
                return StageStory(a, person, { { Machine::PROTECTOR, 5528, 1.0f, -12.0f, 3.0f, 0, false }, { Machine::IT, 0, 1.0f, 18.0f, 6.0f, 1, true, true, blades } }, &a.Sites[0]);
            case Machine::FIRST:
            case Machine::SECOND:
            {
                if (!MayBeVisited(person))
                    return nullptr;
                std::vector<Part> parts{ { Machine::IT, MachineGuise(a.Choices & 3), 1.0f, 15.0f, 0.0f, 1, true, false, blades } };
                if (a.Stage == Machine::SECOND)
                    parts.push_back({ Machine::PROTECTOR, 5528, 1.0f, 30.0f, 0.0f, 0, false, true, 0, true });
                return StageStory(a, person, parts, nullptr);
            }
            case Machine::FORGE:
                if (a.Sites.empty() || !NearSite(a, person, a.Sites[0]))
                    return nullptr;
                return StageStory(a, person, { { Machine::PROTECTOR, 5528, 1.0f, 4.0f, 6.0f, 0, true, false, 0, true }, { Machine::IT, Face::Metal, 0.45f, 20.0f, -10.0f, 1, true, true, blades } }, &a.Sites[0]);
            default:
                return nullptr;
        }
    }

    void MachineSet(Scene& scene, Adventure const& a)
    {
        if (a.Stage == Machine::RUN)
        {
            PutProp(scene, Prop::Kegs, SpotOf(scene, 0.0f, 0.0f));
            PutProp(scene, Prop::Kegs, SpotOf(scene, 0.9f, 0.8f));
            PutProp(scene, Prop::Fuse, SpotOf(scene, -11.0f, 0.0f));
        }
        else if (a.Stage == Machine::FORGE)
        {
            PutProp(scene, Prop::Bonfire, SpotOf(scene, 0.0f, 0.0f));
            PutProp(scene, Prop::Forge, SpotOf(scene, -5.0f, 0.0f), scene.O);
            PutProp(scene, Prop::Barrel, SpotOf(scene, -4.0f, 4.5f));
        }
    }

    void MachinePlay(Scene& scene, Player* person, Adventure& a)
    {
        switch (a.Stage)
        {
            case Machine::RUN:
                scene.Hot = true;
                MachineAtPowder(scene, person, a);
                return;
            case Machine::FIRST:
            case Machine::SECOND:
                return MachineGuisePlay(scene, a);
            default:
                return MachineForgePlay(scene);
        }
    }

    void MachineTick(Scene& scene, Player* person, Adventure& a)
    {
        switch (scene.Pass)
        {
            case Machine::RUNNING:
                MachineFetchesIt(scene, person, a);
                MachineRuns(scene, person, a);
                if (scene.Pass == Machine::RUNNING)
                    MachineChases(scene, person);
                return;
            case Machine::POWDER:
                MachineChases(scene, person);
                // It may be later than they are, and there may be no room for it just there.
                MachineFetchesIt(scene, person, a);
                if (scene.Walker == Machine::HIDDEN && Now() > scene.NextAim)
                {
                    scene.NextAim = Now() + 3000;
                    MachineShows(scene, 27.0f, float(M_PI), "machine.it.hello");
                }
                return;
            case Machine::GUISE:
            {
                // They have walked up to it.
                Player* bot = BotBy(scene, Machine::IT);
                if (bot && scene.Beats.empty() && bot->GetDistance(person) < 7.0f)
                    MachineFound(scene);
                return;
            }
            case Machine::CHASED:
                MachineChases(scene, person);
                if (Now() - scene.Mark > 4 * MINUTE * IN_MILLISECONDS)
                {
                    Blurt(scene, Machine::IT, "machine.it.later");
                    Depart(scene, false, 10 * MINUTE);
                }
                return;
            case Machine::FIGHTING:
                if (scene.Now == Phase::Fight && Now() > scene.Next)
                {
                    scene.Next = Now() + 16 * IN_MILLISECONDS;
                    Blurt(scene, Machine::PROTECTOR, "machine.hint", true);
                }
                return;
            default:
                return;
        }
    }

    void MachineYields(Scene& scene, size_t who)
    {
        if (scene.Cast[who].Role != Machine::IT)
            return;
        switch (scene.Pass)
        {
            case Machine::CHASED:
                return MachineTakenApart(scene);
            case Machine::FIGHTING:
                return MachineForgeYields(scene, who);
            default:
                return MachineFallsApart(scene, 9 * IN_MILLISECONDS, "machine.it.falls");
        }
    }

    void MachineStruck(Scene& scene, size_t who)
    {
        if (scene.Cast[who].Role == Machine::IT)
        {
            // It does not mind. It only walks.
            if (scene.Pass == Machine::GUISE)
                MachineFound(scene);
            return;
        }
        if (Forgiven(scene, who, "machine.struck"))
            return;
        ClearBeats(scene);
        Tell(scene, Machine::PROTECTOR, "machine.struck.enough");
        Depart(scene, true, 180);
    }
