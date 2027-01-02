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

// Something in the trees, gone on with. Included by custom_tales.cpp.
//
//   the walk      through the wood with what is left of the squad, which is
//                 fewer of them every hundred yards; once, flat in the mud
//   the clearing  rope, powder and a log; bait; and then it comes
//   the run       it has lost, and it is laughing, and something is beeping
//
// Whoever meets it with nothing in their hands is bowed to, as the cook was.

    namespace Hunt
    {
        enum Role : uint8 { CAPTAIN, GUNNER, SCOUT, HUNTER };
        enum Stage : uint8 { WALK = 1, CLEARING };
        enum Sitting : uint8 { WALKING = 1, TALKING, MUD, WATCHED, GATHERING, BAITING, WAITING, COMING, FIGHTING, COUNTING, DONE };
        constexpr uint32 LOG_FELL = 1;
        constexpr float BLAST = 30.0f;
    }

    constexpr uint32 FACE_MURLOC = 757;

    // --- the walk ------------------------------------------------------------------

    void HuntMarch(Scene& scene)
    {
        scene.Pass = Hunt::WALKING;
        scene.WaitSince = 0;
        ObjectGuid const captain = scene.Cast[By(scene, Hunt::CAPTAIN)].Guid;
        SendTo(scene, By(scene, Hunt::CAPTAIN), scene.Goal, ObjectGuid::Empty, false, 3.0f);
        Follow(scene, By(scene, Hunt::GUNNER), captain, 4.0f);
        Follow(scene, By(scene, Hunt::SCOUT), captain, 6.5f);
        Follow(scene, By(scene, Hunt::HUNTER), scene.Person, 24.0f);
    }

    void HuntBegins(Scene& scene)
    {
        Player* person = PersonOf(scene);
        Site const clearing{ scene.Goal.GetPositionX(), scene.Goal.GetPositionY(), scene.Goal.GetPositionZ() };
        Adventure& a = BeginStory(scene, Tale::Hunt);
        a.Stage = Hunt::WALK;
        a.Sites = { clearing };
        scene.Story = a.Stage;
        scene.Pass = Hunt::TALKING;
        // What they have been walking with from the start. None of the three fights it: they are taken first.
        for (Actor& actor : scene.Cast)
        {
            actor.Fights = actor.Veiled = actor.Role == Hunt::HUNTER;
            actor.Side = actor.Role == Hunt::HUNTER ? 1 : 0;
        }
        scene.Yards = std::max(1.0f, person ? person->GetExactDist2d(scene.Goal) : 1.0f);
        Tell(scene, Hunt::CAPTAIN, "hunt.yes");
        After(scene, 100, [](Scene& s)
        {
            if (Adventure* story = StoryOf(s))
                GiveQuest(*story, QUEST_HUNT_TREES, story->Sites);
            HuntMarch(s);
        });
    }

    void TrophyGoesOn(Scene& scene);        // custom_tales_pictures.inl: as it always went

    // The three of them have said what there is to say. Is there anywhere to go?
    void HuntOffers(Scene& scene)
    {
        Player* person = PersonOf(scene);
        Site clearing;
        if (!person || !MayBegin(person, Tale::Hunt))
            return TrophyGoesOn(scene);
        switch (FindClearing(person, 165.0f, clearing))
        {
            case PveManager::SceneLanding::Done:
                break;
            case PveManager::SceneLanding::Retry:
                if (++scene.Tries < 24)
                    return After(scene, 300, HuntOffers);
                [[fallthrough]];
            default:
                return TrophyGoesOn(scene);
        }
        scene.Tries = 0;
        scene.Goal = WorldLocation(person->GetMapId(), clearing.X, clearing.Y, clearing.Z);
        Tell(scene, Hunt::CAPTAIN, "hunt.ask");
        Ask(scene, 40, HuntBegins, TrophyGoesOn, TrophyGoesOn);
    }

    // Everything they have, at a tree.
    void HuntFire(Scene& scene)
    {
        for (size_t i = 0; i < scene.Cast.size(); ++i)
            if (scene.Cast[i].Here() && scene.Cast[i].Role != Hunt::HUNTER && !scene.Cast[i].Veiled)
                for (uint32 shot = 0; shot < 5; ++shot)
                    Later(scene, 260 * shot + 90 * uint32(i), [i](Scene& s)
                    {
                        Puff(s, i, Kit::Shot);
                        Gesture(s, i, EMOTE_ONESHOT_ATTACK_RIFLE);
                    });
    }

    // Straight up, by the boots.
    void HuntSnatch(Scene& scene, uint8 role, bool gone)
    {
        size_t const who = By(scene, role);
        Player* bot = BotOf(scene, who);
        if (!bot)
            return;
        Blurt(scene, role, Trinity::StringFormat("hunt.{}.snatched", uint32(role)).c_str(), true);
        uint32 const airborne = Hurl(scene, who, Position(bot->GetPositionX() + 1.0f, bot->GetPositionY(), bot->GetPositionZ()), 12.0f);
        Later(scene, airborne / 2, [role, gone](Scene& s)
        {
            size_t const up = By(s, role);
            if (up >= s.Cast.size())
                return;
            Puff(s, up, Kit::Smoke);
            s.Cast[up].Veiled = true;
            Hide(s, up, true);
            if (gone)
                Release(s, s.Cast[up], true);
        });
    }

    void HuntTakes(Scene& scene, uint8 role)
    {
        scene.Pass = Hunt::TALKING;
        HoldAll(scene);
        if (size_t const who = By(scene, role); who < scene.Cast.size())
            scene.Words["{taken}"] = scene.Cast[who].Name;
        Tell(scene, role, role == Hunt::SCOUT ? "hunt.scout.hears" : "hunt.gunner.hears");
        After(scene, 500, [role](Scene& s) { HuntSnatch(s, role, true); });
        After(scene, 1900, HuntFire);
        After(scene, 1900, [](Scene&) { });
        Tell(scene, Hunt::CAPTAIN, role == Hunt::SCOUT ? "hunt.missed" : "hunt.alone");
        After(scene, 300, HuntMarch);
    }

    void HuntHides(Scene& scene)
    {
        if (size_t const it = By(scene, Hunt::HUNTER); it < scene.Cast.size())
        {
            Puff(scene, it, Kit::Smoke);
            Hide(scene, it, true);
            if (Player* bot = BotOf(scene, it))
                Atmosphere::TakeOff(bot, Atmosphere::LOOK_HALF_GONE);
            Follow(scene, it, scene.Person, 24.0f);
        }
    }

    // It sees what is warm. Mud is not.
    void HuntMud(Scene& scene)
    {
        scene.Pass = Hunt::TALKING;
        scene.Flag = false;
        HoldAll(scene);
        Tell(scene, Hunt::CAPTAIN, "hunt.mud");
        After(scene, 0, [](Scene& s)
        {
            s.Pass = Hunt::MUD;
            for (uint8 const role : { Hunt::CAPTAIN, Hunt::GUNNER })
                if (size_t const who = By(s, role); who < s.Cast.size())
                    Pose(s, who, UNIT_STAND_STATE_SLEEP);
        });
        After(scene, 4500, [](Scene& s)
        {
            Player* person = PersonOf(s);
            size_t const it = By(s, Hunt::HUNTER);
            float x, y, z;
            if (!person || it >= s.Cast.size() || !BesideThem(person, 15.0f, 1.1f, x, y, z))
                return;
            Appear(s, it, x, y, z);
            float tx, ty, tz;
            if (BesideThem(person, 14.0f, -1.1f, tx, ty, tz))
                SendTo(s, it, Position(tx, ty, tz), ObjectGuid::Empty, true);
            Later(s, 600, [](Scene& t)
            {
                size_t const walker = By(t, Hunt::HUNTER);
                Hide(t, walker, false);
                if (Player* bot = BotOf(t, walker))
                    Atmosphere::Wear(bot, Atmosphere::LOOK_HALF_GONE, 20);
                Blurt(t, Hunt::HUNTER, "hunt.hunter.looks");
            });
        });
        After(scene, 4200, [](Scene& s) { s.Pass = Hunt::WATCHED; });
        // And what it made of that.
        After(scene, 3200, [](Scene& s)
        {
            Player* person = PersonOf(s);
            size_t const it = By(s, Hunt::HUNTER);
            Player* bot = BotOf(s, it);
            bool const lay = s.Flag || (person && IsDown(person));
            s.Flag = lay;
            s.Pass = Hunt::TALKING;
            if (!person || !bot)
                return;
            if (lay)
                Tell(s, Hunt::HUNTER, "hunt.hunter.mud");
            else
            {
                HoldHere(s, it, true, s.Person);
                Blurt(s, Hunt::HUNTER, "hunt.hunter.sees");
                Puff(s, it, Kit::Shot);
                Later(s, 500, [](Scene& t)
                {
                    Player* shooter = BotBy(t, Hunt::HUNTER);
                    if (Player* hit = PersonOf(t); hit && shooter)
                    {
                        hit->SendPlaySpellVisual(Kit::Boom);
                        Singe(hit, 18);
                        Fling(hit, shooter->GetPositionX(), shooter->GetPositionY(), 13.0f, 9.0f);
                    }
                });
            }
            After(s, 2800, HuntHides);
            After(s, 1200, [lay](Scene& t)
            {
                for (size_t i = 0; i < t.Cast.size(); ++i)
                    Pose(t, i, UNIT_STAND_STATE_STAND);
                Tell(t, Hunt::CAPTAIN, lay ? "hunt.mud.good" : "hunt.mud.bad");
                After(t, 300, HuntMarch);
            });
        });
    }

    void HuntWalks(Scene& scene, Player* person)
    {
        size_t const lead = By(scene, Hunt::CAPTAIN);
        Player* captain = BotOf(scene, lead);
        if (!captain)
            return EndStory(scene, "the captain is gone", 60);
        uint32 const now = Now();
        float const apart = captain->GetMap() == person->GetMap() ? captain->GetDistance(person) : 999.0f;
        if (!scene.WaitSince && apart > 26.0f)
        {
            HoldHere(scene, lead, false, scene.Person);
            scene.WaitSince = now;
            scene.Next = now + 12 * IN_MILLISECONDS;
            Blurt(scene, Hunt::CAPTAIN, "hunt.hurry", true);
        }
        else if (scene.WaitSince)
        {
            if (apart < 13.0f)
                return HuntMarch(scene);
            if (now >= scene.Next)
            {
                scene.Next = now + 12 * IN_MILLISECONDS;
                Blurt(scene, Hunt::CAPTAIN, "hunt.hurry", true);
            }
            if (now - scene.WaitSince > 50 * IN_MILLISECONDS)
            {
                // It waits where it said it would be.
                if (Adventure* a = StoryOf(scene))
                    NextChapter(*a, Hunt::CLEARING, 0);
                Tell(scene, Hunt::CAPTAIN, "hunt.ahead", true);
                Depart(scene, true, 45);
            }
            return;
        }
        float const done = 1.0f - captain->GetExactDist2d(scene.Goal) / scene.Yards;
        if (scene.Told == 0 && done > 0.10f)
        {
            ++scene.Told;
            Tell(scene, Hunt::GUNNER, "hunt.walk.gunner");
            Tell(scene, Hunt::CAPTAIN, "hunt.walk.captain");
        }
        else if (scene.Told == 1 && done > 0.33f && scene.Beats.empty())
        {
            ++scene.Told;
            HuntTakes(scene, Hunt::SCOUT);
        }
        else if (scene.Told == 2 && done > 0.55f && scene.Beats.empty())
        {
            ++scene.Told;
            HuntMud(scene);
        }
        else if (scene.Told == 3 && done > 0.80f && scene.Beats.empty())
        {
            ++scene.Told;
            HuntTakes(scene, Hunt::GUNNER);
        }
        else if (scene.Told >= 4 && captain->GetExactDist2d(scene.Goal) < 6.0f && apart < 24.0f && scene.Beats.empty())
        {
            if (Adventure* a = StoryOf(scene))
            {
                FinishQuest(*a);
                a->Stage = Hunt::CLEARING;
                SaveStory(*a);
                scene.AtSite = true;
                scene.X = a->Sites[0].X, scene.Y = a->Sites[0].Y, scene.Z = a->Sites[0].Z;
                scene.O = std::atan2(person->GetPositionY() - scene.Y, person->GetPositionX() - scene.X);
            }
            StorySet(scene);
            StoryPlay(scene, person);
        }
    }

    // --- the clearing ---------------------------------------------------------------

    void HuntSet(Scene& scene)
    {
        if (PropOf(scene, Prop::Rope) || scene.Count)
            return;
        PutProp(scene, Prop::Rope, SpotOf(scene, 5.0f, 9.0f));
        PutProp(scene, Prop::Powder, SpotOf(scene, -9.0f, 4.0f));
        PutProp(scene, Prop::Log, SpotOf(scene, -1.0f, -10.0f), 0.7f);
    }

    void HuntClearing(Scene& scene, Player* person)
    {
        Adventure* a = StoryOf(scene);
        if (!a)
            return;
        bool const again = a->Quest == QUEST_HUNT_TRAP;
        if (!again)
            GiveQuest(*a, QUEST_HUNT_TRAP, { a->Sites[0], a->Sites[0] });
        scene.Pass = Hunt::GATHERING;
        scene.Count = 0;
        a->Choices &= ~Hunt::LOG_FELL;
        SendTo(scene, By(scene, Hunt::CAPTAIN), SpotOf(scene, 1.0f, 1.0f), person->GetGUID());
        // They have been here before, and it is all tied up already.
        if (again && person->GetReqKillOrCastCurrentCount(QUEST_HUNT_TRAP, int32(CreditOf(QUEST_HUNT_TRAP, 0))) >= 3)
        {
            for (uint32 const entry : { Prop::Rope, Prop::Powder, Prop::Log })
                TakeProp(scene, entry);
            scene.Count = 3;
            Tell(scene, Hunt::CAPTAIN, "hunt.again");
            return After(scene, 200, [](Scene& s) { StoryClicked(s, PersonOf(s), 0, ObjectGuid::Empty); });
        }
        Tell(scene, Hunt::CAPTAIN, "hunt.clearing");
        scene.Next = Now() + 45 * IN_MILLISECONDS;
    }

    void HuntBait(Scene& scene)
    {
        scene.Pass = Hunt::BAITING;
        ClearBeats(scene);
        Position const middle(scene.X, scene.Y, scene.Z);
        PutProp(scene, Prop::HangLog, Position(scene.X, scene.Y, scene.Z + 7.5f), 0.4f);
        SendTo(scene, By(scene, Hunt::CAPTAIN), middle, scene.Person, true);
        Tell(scene, Hunt::CAPTAIN, "hunt.bait");
        After(scene, 700, [](Scene& s) { HuntSnatch(s, Hunt::CAPTAIN, false); });
        After(scene, 4200, [](Scene&) { });
        Tell(scene, Hunt::CAPTAIN, "hunt.above", true);
        After(scene, 0, [](Scene& s)
        {
            s.Pass = Hunt::WAITING;
            s.Mark = Now();
        });
    }

    void HuntRespected(Scene& scene)
    {
        Adventure* a = StoryOf(scene);
        Player* person = PersonOf(scene);
        if (!a || !person)
            return;
        scene.Closing = true;
        size_t const it = By(scene, Hunt::HUNTER);
        Gesture(scene, it, EMOTE_ONESHOT_BOW);
        Tell(scene, Hunt::HUNTER, "hunt.respect");
        After(scene, 400, [](Scene& s)
        {
            if (Adventure* story = StoryOf(s))
            {
                FinishQuest(*story);
                if (Player* hero = PersonOf(s))
                    GiveOdd(hero, OddGear::FACE, s.Cast[By(s, Hunt::HUNTER)].Guid);
                StoryOver(*story);
            }
            HuntHides(s);
        });
        After(scene, 1500, [](Scene& s)
        {
            size_t const up = By(s, Hunt::CAPTAIN);
            if (up < s.Cast.size())
                s.Cast[up].Veiled = false;
            Hide(s, up, false);
            Tell(s, Hunt::CAPTAIN, "hunt.respect.captain");
            Depart(s);
        });
    }

    void HuntComes(Scene& scene)
    {
        scene.Pass = Hunt::COMING;
        size_t const it = By(scene, Hunt::HUNTER);
        Player* person = PersonOf(scene);
        if (!person || it >= scene.Cast.size())
            return EndStory(scene, "nothing came", 60);
        Position const edge = SpotOf(scene, -13.0f, frand(-5.0f, 5.0f));
        Appear(scene, it, edge.GetPositionX(), edge.GetPositionY(), edge.GetPositionZ());
        After(scene, 700, [](Scene& s)
        {
            size_t const who = By(s, Hunt::HUNTER);
            Player* hunted = PersonOf(s);
            if (who >= s.Cast.size() || !hunted)
                return;
            s.Cast[who].Veiled = false;
            Hide(s, who, false);
            Puff(s, who, Kit::Arrive);
            Gesture(s, who, EMOTE_ONESHOT_ROAR);
            if (!hunted->GetWeaponForAttack(BASE_ATTACK) && !IsTestPerson(hunted))
                return HuntRespected(s);
            Tell(s, Hunt::HUNTER, s.Flag ? "hunt.comes.mud" : "hunt.comes");
            After(s, 200, [](Scene& t)
            {
                t.Pass = Hunt::FIGHTING;
                t.Next = Now() + 14 * IN_MILLISECONDS;
                Battle(t);
                Strength(t, Hunt::HUNTER, 85);
                Unkillable(t, Hunt::HUNTER);
                Blurt(t, Hunt::CAPTAIN, "hunt.hint", true);
            });
        });
    }

    // What it has been standing under.
    void HuntLogFalls(Scene& scene, Adventure& a, Player* person)
    {
        a.Choices |= Hunt::LOG_FELL;
        size_t const it = By(scene, Hunt::HUNTER);
        Player* bot = BotOf(scene, it);
        if (!bot)
            return;
        TakeProp(scene, Prop::HangLog);
        PutProp(scene, Prop::Log, Position(scene.X, scene.Y, scene.Z), 0.4f);
        Burst(scene, Position(scene.X, scene.Y, scene.Z + 0.5f), Kit::Boom);
        float const away = person->GetAbsoluteAngle(bot);
        float x = scene.X + 13.0f * std::cos(away), y = scene.Y + 13.0f * std::sin(away), z = scene.Z;
        person->UpdateAllowedPositionZ(x, y, z);
        uint32 const floor = bot->CountPctFromMaxHealth(12), hurt = bot->CountPctFromMaxHealth(30);
        bot->SetHealth(std::max(floor, bot->GetHealth() > hurt ? bot->GetHealth() - hurt : floor));
        uint32 const airborne = Hurl(scene, it, Position(x, y, z), 7.0f);
        TC_LOG_INFO("scripts.tales", "Tale {}: the log comes down on {}.", scene.Id, bot->GetName());
        Blurt(scene, Hunt::CAPTAIN, "hunt.log", true);
        Later(scene, airborne, [](Scene& s)
        {
            if (s.Now != Phase::Fight)
                return;
            Blurt(s, Hunt::HUNTER, "hunt.hunter.log");
            if (Player* hunted = PersonOf(s))
                Engage(s, By(s, Hunt::HUNTER), hunted);
        });
    }

    // It is beaten, and it thinks that this is very funny.
    void HuntBeaten(Scene& scene)
    {
        Adventure* a = StoryOf(scene);
        size_t const it = By(scene, Hunt::HUNTER);
        Peace(scene);
        scene.Pass = Hunt::TALKING;
        scene.Hot = true;
        if (!a || it >= scene.Cast.size())
            return;
        Pose(scene, it, UNIT_STAND_STATE_KNEEL);
        Credit(*a, 1);
        FinishQuest(*a);
        Tell(scene, Hunt::HUNTER, "hunt.beaten");
        After(scene, 500, [](Scene& s)
        {
            size_t const who = By(s, Hunt::HUNTER);
            Puff(s, who, Kit::Change);
            Wear(s, who, FACE_MURLOC, 1.5f);
        });
        Tell(scene, Hunt::CAPTAIN, "hunt.ugly", true);
        Tell(scene, Hunt::HUNTER, "hunt.same");
        After(scene, 100, [](Scene& s) { Gesture(s, By(s, Hunt::HUNTER), EMOTE_ONESHOT_LAUGH); });
        Tell(scene, Hunt::HUNTER, "hunt.laugh");
        Tell(scene, Hunt::CAPTAIN, "hunt.run", true);
        After(scene, 0, [](Scene& s)
        {
            Adventure* story = StoryOf(s);
            if (!story)
                return;
            GiveQuest(*story, QUEST_HUNT_RUN, { });
            s.Pass = Hunt::COUNTING;
            s.Mark = Now();
            s.Count = 0;
        });
    }

    void HuntCaptainFalls(Scene& scene)
    {
        size_t const who = By(scene, Hunt::CAPTAIN);
        Player* captain = BotOf(scene, who);
        Player* person = PersonOf(scene);
        if (!captain || !person)
            return EndStory(scene, "nobody came down");
        float x, y, z;
        if (!BesideThem(person, 5.0f, 0.4f, x, y, z))
            person->GetPosition(x, y, z);
        // Down, from a good way up, and then rather more of it.
        captain->GetMotionMaster()->Clear();
        captain->StopMoving();
        captain->NearTeleportTo(x, y, z, Position(x, y, z).GetAbsoluteAngle(person));
        SendTo(scene, who, Position(x, y, z), scene.Person, false, 20.0f);
        After(scene, 500, [x, y, z](Scene& s)
        {
            size_t const up = By(s, Hunt::CAPTAIN);
            if (up >= s.Cast.size())
                return;
            s.Cast[up].Veiled = false;
            Hide(s, up, false);
            uint32 const down = Hurl(s, up, Position(x, y, z), 9.0f);
            Blurt(s, Hunt::CAPTAIN, "hunt.falls", true);
            Later(s, down, [x, y, z](Scene& t)
            {
                size_t const landed = By(t, Hunt::CAPTAIN);
                SendTo(t, landed, Position(x, y, z), t.Person, false, 4.0f);
                Pose(t, landed, UNIT_STAND_STATE_SIT);
            });
        });
        After(scene, 3200, [](Scene&) { });
        Tell(scene, Hunt::CAPTAIN, scene.Found ? "hunt.end" : "hunt.end.singed");
        After(scene, 100, [](Scene& s)
        {
            Adventure* story = StoryOf(s);
            if (!story)
                return;
            ForCompany(*story, [&](Player* one)
            {
                if (one->GetGUID() == s.Person)
                    GiveOdd(one, OddGear::FACE, s.Cast[By(s, Hunt::CAPTAIN)].Guid);
                else
                    Give(one, 2 * PurseFor(one));
            });
            Letter(*story, Hunt::GUNNER, "hunt.letter", PurseFor(PersonOf(s)));
            StoryOver(*story);
        });
        Tell(scene, Hunt::CAPTAIN, "hunt.goodbye");
        Depart(scene);
    }

    void HuntBlast(Scene& scene, Adventure& a)
    {
        scene.Pass = Hunt::DONE;
        scene.Closing = true;           // however far they have run
        Position const middle = [&]()
        {
            Player* bot = BotBy(scene, Hunt::HUNTER);
            return bot ? Position(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ()) : Position(scene.X, scene.Y, scene.Z);
        }();
        Burst(scene, middle, Kit::Boom);
        for (uint8 i = 0; i < 12; ++i)
        {
            float const around = float(M_PI) / 3.0f * float(i), far = i < 6 ? 8.0f : 17.0f;
            Position at(middle.GetPositionX() + far * std::cos(around), middle.GetPositionY() + far * std::sin(around), middle.GetPositionZ());
            Later(scene, 120 * i, [at](Scene& s)
            {
                Position ground = at;
                if (Player* person = PersonOf(s))
                    person->UpdateAllowedPositionZ(ground.m_positionX, ground.m_positionY, ground.m_positionZ);
                Burst(s, ground, Kit::Boom);
            });
        }
        bool clear = true;
        ForCompany(a, [&](Player* one)
        {
            if (one->GetMapId() != a.MapId || one->GetExactDist2d(middle) > Hunt::BLAST)
                return;
            clear &= one->GetGUID() != scene.Person;
            Singe(one, 45);
            Fling(one, middle.GetPositionX(), middle.GetPositionY(), 17.0f, 13.0f);
        });
        TC_LOG_INFO("scripts.tales", "Tale {}: it goes up, and {} is {}.", scene.Id, scene.PersonName, clear ? "well away from it" : "not");
        scene.Found = clear;
        if (size_t const it = By(scene, Hunt::HUNTER); it < scene.Cast.size())
        {
            Hide(scene, it, true);
            Release(scene, scene.Cast[it], true);
        }
        if (clear)
            FinishQuest(a);
        else
            DropQuest(a);
        After(scene, 3500, HuntCaptainFalls);
    }

    void HuntCounts(Scene& scene, Adventure& a)
    {
        // Its own numbers, and not evenly.
        static constexpr uint32 kAt[] = { 1500, 4500, 7500, 10500, 13500, 16000 };
        uint32 const since = Now() - scene.Mark;
        if (scene.Count < std::size(kAt) && since >= kAt[scene.Count])
        {
            ++scene.Count;
            Blurt(scene, Hunt::HUNTER, Trinity::StringFormat("hunt.count.{}", scene.Count).c_str(), true);
            if (size_t const it = By(scene, Hunt::HUNTER); it < scene.Cast.size())
                Puff(scene, it, Kit::Flash);
            if (scene.Count == 3)
                Blurt(scene, Hunt::CAPTAIN, "hunt.run.more", true);
        }
        if (since >= 18000)
            HuntBlast(scene, a);
    }

    // --- all of it ----------------------------------------------------------------------

    Scene* HuntStage(Adventure& a, Player* person)
    {
        // The walk is only ever walked once: after that it is straight to the clearing.
        if (a.Sites.empty() || !NearSite(a, person, a.Sites[0]))
            return nullptr;
        a.Stage = Hunt::CLEARING;
        return StageStory(a, person, {
            { Hunt::CAPTAIN, Face::Commando, 1.0f, 2.0f, 1.0f, 0, false },
            { Hunt::HUNTER, 11225, 1.15f, -14.0f, 0.0f, 1, true, true } }, &a.Sites[0]);
    }

    void HuntTick(Scene& scene, Player* person, Adventure& a)
    {
        switch (scene.Pass)
        {
            case Hunt::WALKING:
                return HuntWalks(scene, person);
            case Hunt::MUD:
            case Hunt::WATCHED:
                scene.Flag |= IsDown(person);
                return;
            case Hunt::GATHERING:
                if (scene.Next && Now() > scene.Next && scene.Beats.empty())
                {
                    scene.Next = Now() + 45 * IN_MILLISECONDS;
                    Tell(scene, Hunt::CAPTAIN, "hunt.gather");
                }
                return;
            case Hunt::WAITING:
                if (person->IsAlive() && !person->IsInCombat() && (person->GetExactDist2d(scene.X, scene.Y) < 5.0f || Now() - scene.Mark > 30 * IN_MILLISECONDS))
                    HuntComes(scene);
                return;
            case Hunt::FIGHTING:
            {
                Player* bot = BotBy(scene, Hunt::HUNTER);
                if (scene.Now != Phase::Fight || !bot || (a.Choices & Hunt::LOG_FELL))
                    return;
                if (bot->HealthBelowPct(80) && bot->GetExactDist2d(scene.X, scene.Y) < 5.0f)
                    return HuntLogFalls(scene, a, person);
                if (Now() > scene.Next)
                {
                    scene.Next = Now() + 15 * IN_MILLISECONDS;
                    Blurt(scene, Hunt::CAPTAIN, "hunt.hint", true);
                }
                return;
            }
            case Hunt::COUNTING:
                return HuntCounts(scene, a);
            default:
                return;
        }
    }

    void HuntClicked(Scene& scene, uint32 entry)
    {
        Adventure* a = StoryOf(scene);
        if (!a || scene.Pass != Hunt::GATHERING)
            return;
        if (entry)
        {
            TakeProp(scene, entry);
            ++scene.Count;
            Credit(*a, 0);
            scene.Next = Now() + 30 * IN_MILLISECONDS;
            Blurt(scene, Hunt::CAPTAIN, entry == Prop::Rope ? "hunt.got.rope" : entry == Prop::Powder ? "hunt.got.powder" : "hunt.got.log");
        }
        if (scene.Count >= 3)
        {
            scene.Pass = Hunt::TALKING;
            ClearBeats(scene);
            After(scene, entry ? 5500 : 300, HuntBait);
        }
    }

    // One of them was struck. They have had a long day as it is.
    void HuntStruck(Scene& scene, size_t who)
    {
        if (scene.Cast[who].Role == Hunt::HUNTER && scene.Cast[who].Here())
        {
            if (scene.Pass == Hunt::COMING)
                return;
            return HuntHides(scene);
        }
        if (Forgiven(scene, who, "hunt.struck"))
            return;
        ClearBeats(scene);
        Tell(scene, scene.Cast[who].Role, "hunt.struck.enough", true);
        Depart(scene, true, 120);
    }
