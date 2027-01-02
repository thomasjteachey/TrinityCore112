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


// The favour, gone on with. Included by custom_tales.cpp.
//
//   the debt      somebody has bought a boat, and has nowhere to put it in
//   the regards   to be given to the other family, out loud
//   the table     a sit-down about kittens, and somebody asks for the salt
//   the chair     and who sits in it now
//
// Hours lie between them. He hears what was done each time, and says so; and
// who it is that gets up when the salt is asked for was settled a chapter ago.

    namespace Family
    {
        enum Role : uint8 { DON, BOY, OTHER_BOY, DEBTOR, SOLLY, GUARD, FAINTER };
        enum Stage : uint8 { DEBT = 1, ASKS, REGARDS, FETCHED, TABLE, LETTERS };
        enum Sitting : uint8 { TALKING = 1, SEATED, FIGHTING, CHOOSING, DONE };
        constexpr uint32 PAID = 1, LET_OFF = 2, LEG = 4, KILLED = 8, SOLD = 16, CHAIR = 32, BURNED = 64, TURNED_DOWN = 128;
        constexpr uint32 LETTER_SHIFT = 16;         // how many have been written since
        constexpr uint32 LETTERS_TO_WRITE = 4;
        constexpr uint32 CAT = 6368;
    }

    // --- the offer ---------------------------------------------------------------

    void FamilyBegins(Scene& scene)
    {
        Site const boat{ scene.Goal.GetPositionX(), scene.Goal.GetPositionY(), scene.Goal.GetPositionZ() };
        Adventure& a = BeginStory(scene, Tale::Family);
        a.Stage = Family::DEBT;
        a.Sites = { boat };
        GiveQuest(a, QUEST_FAMILY_DEBT, a.Sites);
        Tell(scene, Family::DON, "family.debt.job");
        Depart(scene);
    }

    // The cat is married, and there was a speech.
    bool FamilyOffers(Scene& scene)
    {
        Player* person = PersonOf(scene);
        std::vector<Site> sites;
        if (!MayBegin(person, Tale::Family) || !FindSites(person, 1, 240.0f, 520.0f, 0.0f, sites))
            return false;
        scene.Goal = WorldLocation(person->GetMapId(), sites[0].X, sites[0].Y, sites[0].Z);
        Tell(scene, Family::DON, "family.ask");
        Step const no = [](Scene& s)
        {
            Enter(s, Phase::Play);
            Tell(s, Family::DON, "family.ask.no");
            After(s, 300, [](Scene& t) { WalkOff(t); });
        };
        Ask(scene, 45, FamilyBegins, no, no);
        return true;
    }

    uint32 FamilyMinutes()
    {
        return s_cfg.AdventureHours * 60;
    }

    // --- somebody with a boat ------------------------------------------------------

    void FamilyDebtSettled(Scene& scene, uint32 how, char const* key)
    {
        Adventure* a = StoryOf(scene);
        if (!a || scene.Closing)
            return;
        StopAsking(scene);
        scene.Closing = true;
        a->Choices |= how;
        Tell(scene, Family::DEBTOR, key);
        After(scene, 200, [how](Scene& s)
        {
            Adventure* story = StoryOf(s);
            Player* person = PersonOf(s);
            if (!story || !person)
                return;
            if (how == Family::PAID)
                Give(person, PurseFor(person) / 2);
            else if (how == Family::LEG)
                Give(person, PurseFor(person));
            else if (how == Family::LET_OFF)
                person->AddItem(6291, 1);           // it is a very small fish
            Credit(*story, 0);
            FinishQuest(*story);
            NextChapter(*story, Family::ASKS, FamilyMinutes());
        });
        Tell(scene, Family::DEBTOR, "family.debtor.after");
        After(scene, 12000, [](Scene& s) { EndStory(s, "the debt is settled"); });
    }

    void FamilyLeg(Scene& scene)
    {
        StopAsking(scene);
        Tell(scene, Family::DEBTOR, "family.debtor.scared");
        After(scene, 300, [](Scene& s)
        {
            size_t const who = By(s, Family::DEBTOR);
            Gesture(s, who, EMOTE_ONESHOT_ATTACK1H);
            Later(s, 700, [who](Scene& t)
            {
                Pose(t, who, UNIT_STAND_STATE_DEAD);
                Puff(t, who, Kit::Smoke);
            });
        });
        After(scene, 2600, [](Scene& s)
        {
            Pose(s, By(s, Family::DEBTOR), UNIT_STAND_STATE_SIT);
            FamilyDebtSettled(s, Family::LEG, "family.debtor.leg");
        });
    }

    void FamilyDebtPlay(Scene& scene)
    {
        Tell(scene, Family::DEBTOR, "family.debtor.hello");
        Step const pays = [](Scene& s) { FamilyDebtSettled(s, Family::PAID, "family.debtor.pays"); };
        Step const free = [](Scene& s) { FamilyDebtSettled(s, Family::LET_OFF, "family.debtor.free"); };
        Ask(scene, 40, pays, free, [pays, free](Scene& s)
        {
            Enter(s, Phase::Play);
            Tell(s, Family::DEBTOR, "family.debtor.well");
            Ask(s, 35, pays, free, free);
        });
    }

    // --- what he made of that, and the next thing ------------------------------------

    bool FamilyNextSite(Adventure& a, Player* person, size_t slot)
    {
        std::vector<Site> sites;
        if (!FindSites(person, 1, 240.0f, 540.0f, 0.0f, sites))
            return false;
        a.MapId = person->GetMapId();
        if (a.Sites.size() <= slot)
            a.Sites.resize(slot + 1);
        a.Sites[slot] = sites[0];
        return true;
    }

    void FamilyAsksPlay(Scene& scene, Adventure& a)
    {
        Tell(scene, Family::DON, (a.Choices & Family::KILLED) ? "family.heard.killed" : (a.Choices & Family::LEG) ? "family.heard.leg"
            : (a.Choices & Family::LET_OFF) ? "family.heard.free" : "family.heard.paid");
        Tell(scene, Family::DON, "family.regards.ask");
        Step const no = [](Scene& s)
        {
            Adventure* story = StoryOf(s);
            if (!story)
                return;
            Enter(s, Phase::Play);
            bool const before = story->Choices & Family::TURNED_DOWN;
            story->Choices |= Family::TURNED_DOWN;
            Tell(s, Family::DON, before ? "family.regards.never" : "family.regards.no");
            if (before)
                StoryOver(*story);
            else
                NextChapter(*story, Family::ASKS, FamilyMinutes());
            Depart(s);
        };
        Ask(scene, 45, [](Scene& s)
        {
            Adventure* story = StoryOf(s);
            Player* person = PersonOf(s);
            if (!story || !person)
                return;
            Enter(s, Phase::Play);
            if (!FamilyNextSite(*story, person, 1))
            {
                Tell(s, Family::DON, "family.nowhere");
                NextChapter(*story, Family::ASKS, 20);
                return Depart(s);
            }
            Site const& site = story->Sites[1];
            s.Goal = WorldLocation(story->MapId, site.X, site.Y, site.Z);
            story->Stage = Family::REGARDS;
            GiveQuest(*story, QUEST_FAMILY_REGARDS, { site });
            Tell(s, Family::DON, "family.regards.job");
            Tell(s, Family::BOY, "family.regards.boy");
            Depart(s);
        }, no, no);
    }

    // --- the other family ---------------------------------------------------------------

    void FamilyRegardsGiven(Scene& scene, bool sold, char const* key)
    {
        Adventure* a = StoryOf(scene);
        if (!a || scene.Closing)
            return;
        StopAsking(scene);
        scene.Closing = true;
        if (sold)
            a->Choices |= Family::SOLD;
        Tell(scene, Family::SOLLY, key);
        After(scene, 200, [sold](Scene& s)
        {
            Adventure* story = StoryOf(s);
            Player* person = PersonOf(s);
            if (!story || !person)
                return;
            if (sold)
                Give(person, 2 * PurseFor(person));
            Credit(*story, 0);
            FinishQuest(*story);
            NextChapter(*story, Family::FETCHED, FamilyMinutes());
            Pose(s, By(s, Family::FAINTER), UNIT_STAND_STATE_STAND);
        });
        Tell(scene, Family::FAINTER, "family.fainter.up");
        Depart(scene);
    }

    void FamilySaysIt(Scene& scene)
    {
        StopAsking(scene);
        scene.Pass = Family::SEATED;
        size_t const faint = By(scene, Family::FAINTER);
        Gesture(scene, faint, EMOTE_ONESHOT_WOUND);
        Later(scene, 500, [faint](Scene& s) { Pose(s, faint, UNIT_STAND_STATE_DEAD); });
        Tell(scene, Family::GUARD, "family.guard.faint");
        Tell(scene, Family::SOLLY, "family.solly.regards");
        Tell(scene, Family::SOLLY, "family.solly.offer");
        MustBeHeard(scene);
        Ask(scene, 50, [](Scene& s) { FamilyRegardsGiven(s, true, "family.solly.sold"); },
            [](Scene& s) { FamilyRegardsGiven(s, false, "family.solly.loyal"); },
            [](Scene& s) { FamilyRegardsGiven(s, false, "family.solly.quiet"); });
    }

    void FamilyRegardsPlay(Scene& scene)
    {
        scene.Pass = Family::TALKING;
        Tell(scene, Family::SOLLY, "family.solly.hello");
        Ask(scene, 40, FamilySaysIt, FamilySaysIt, [](Scene& s)
        {
            Enter(s, Phase::Play);
            Tell(s, Family::SOLLY, "family.solly.well");
            Ask(s, 40, FamilySaysIt, FamilySaysIt, FamilySaysIt);
        });
    }

    // --- somebody is sent to fetch them -----------------------------------------------------

    void FamilyFetchPlay(Scene& scene, Adventure& a, Player* person)
    {
        if (!FamilyNextSite(a, person, 2))
        {
            Tell(scene, Family::BOY, "family.fetch.lost");
            NextChapter(a, Family::FETCHED, 15);
            return Depart(scene);
        }
        Site const& site = a.Sites[2];
        scene.Goal = WorldLocation(a.MapId, site.X, site.Y, site.Z);
        Tell(scene, Family::BOY, "family.fetch");
        After(scene, 0, [](Scene& s)
        {
            if (Adventure* story = StoryOf(s))
            {
                story->Stage = Family::TABLE;
                GiveQuest(*story, QUEST_FAMILY_TABLE, { story->Sites[2] });
            }
        });
        Tell(scene, Family::BOY, "family.fetch.go");
        Depart(scene);
    }

    // --- the table -----------------------------------------------------------------------------

    void FamilyTableSet(Scene& scene)
    {
        PutProp(scene, Prop::Table, SpotOf(scene, 0.0f, 0.0f), scene.O);
        PutProp(scene, Prop::Chair, SpotOf(scene, 0.0f, 3.2f), scene.O + float(M_PI) / 2.0f);
        PutProp(scene, Prop::Chair, SpotOf(scene, 3.2f, 0.0f), scene.O + float(M_PI));
        PutProp(scene, Prop::BigChair, SpotOf(scene, 0.0f, -4.4f), scene.O - float(M_PI) / 2.0f);
        Player* by = BotBy(scene, Family::DON);
        if (!by)
            by = PersonOf(scene);
        Position const top = SpotOf(scene, 0.3f, 0.4f);
        if (Creature* cat = by ? by->SummonCreature(Family::CAT, top.GetPositionX(), top.GetPositionY(), top.GetPositionZ() + 1.15f, scene.O, TEMPSUMMON_TIMED_DESPAWN, 1800s) : nullptr)
        {
            cat->SetDisableGravity(true);
            cat->SetControlled(true, UNIT_STATE_ROOT);
            cat->SetImmuneToAll(true);
            cat->SetUnitFlag(UNIT_FLAG_UNINTERACTIBLE);
            scene.Props.push_back(cat->GetGUID());
        }
    }

    void FamilySaltIsPassed(Scene& scene)
    {
        Adventure* a = StoryOf(scene);
        Player* person = PersonOf(scene);
        if (!a || !person)
            return;
        bool const sold = a->Choices & Family::SOLD;
        size_t const faint = By(scene, Family::FAINTER), don = By(scene, Family::DON);
        for (size_t i = 0; i < scene.Cast.size(); ++i)
        {
            Actor& actor = scene.Cast[i];
            bool const theirs = actor.Role == Family::SOLLY || actor.Role == Family::GUARD;     // the other family's
            actor.Side = (theirs != sold) ? 1 : 0;
            actor.Fights = actor.Role == Family::BOY || actor.Role == Family::GUARD || actor.Role == (sold ? Family::DON : Family::SOLLY);
        }
        scene.Pass = Family::FIGHTING;
        for (uint8 const role : { Family::DON, Family::BOY, Family::SOLLY, Family::GUARD })
            Pose(scene, By(scene, role), UNIT_STAND_STATE_STAND);
        Battle(scene);
        for (uint8 const role : { Family::DON, Family::BOY, Family::SOLLY, Family::GUARD })
            Strength(scene, role, 60);
        Unkillable(scene, sold ? Family::DON : Family::SOLLY);
        Pose(scene, faint, UNIT_STAND_STATE_DEAD);
        if (!sold)
        {
            HoldHere(scene, don, true, ObjectGuid::Empty);
            Pose(scene, don, UNIT_STAND_STATE_SLEEP);
            Blurt(scene, Family::DON, "family.table.under");
        }
        else
        {
            HoldHere(scene, By(scene, Family::SOLLY), true, ObjectGuid::Empty);
            Pose(scene, By(scene, Family::SOLLY), UNIT_STAND_STATE_SLEEP);
            Blurt(scene, Family::DON, "family.table.betrayed", true);
        }
    }

    void FamilyArgue(Scene& scene)
    {
        scene.Pass = Family::SEATED;
        static constexpr uint8 kTurns[] = { Family::DON, Family::SOLLY, Family::DON, Family::SOLLY, Family::DON, Family::SOLLY };
        for (uint8 i = 0; i < std::size(kTurns); ++i)
            Tell(scene, kTurns[i], Trinity::StringFormat("family.table.{}", i + 1).c_str());
        After(scene, 1200, [](Scene&) { });
        Tell(scene, Family::SOLLY, "family.table.salt");
        After(scene, 300, [](Scene& s)
        {
            size_t const faint = By(s, Family::FAINTER);
            Pose(s, faint, UNIT_STAND_STATE_DEAD);
        });
        After(scene, 1700, FamilySaltIsPassed);
    }

    void FamilyTablePlay(Scene& scene)
    {
        scene.Pass = Family::TALKING;
        for (uint8 const role : { Family::DON, Family::SOLLY })
            Pose(scene, By(scene, role), UNIT_STAND_STATE_SIT);
        Tell(scene, Family::DON, "family.table.hello");
        scene.Mark = scene.Cursor;
        Ask(scene, 40, FamilyArgue, FamilyArgue, [](Scene& s)
        {
            Enter(s, Phase::Play);
            Tell(s, Family::SOLLY, "family.table.stand");
            FamilyArgue(s);
        });
    }

    // --- the chair ------------------------------------------------------------------------------

    void FamilyEnds(Scene& scene, uint32 how)
    {
        Adventure* a = StoryOf(scene);
        Player* person = PersonOf(scene);
        if (!a || !person || scene.Closing)
            return;
        StopAsking(scene);
        scene.Closing = true;
        scene.Pass = Family::DONE;
        a->Choices |= how;
        bool const sold = a->Choices & Family::SOLD;
        uint8 const voice = sold ? Family::SOLLY : Family::DON;
        if (how == Family::CHAIR)
        {
            for (size_t i = 0; i < scene.Cast.size(); ++i)
                Pose(scene, i, UNIT_STAND_STATE_KNEEL);
            Tell(scene, voice, sold ? "family.chair.take.solly" : "family.chair.take");
            After(scene, 300, [](Scene& s)
            {
                if (Player* boss = PersonOf(s))
                    GiveOdd(boss, OddGear::RING, s.Cast[Voice(s)].Guid);
            });
            Tell(scene, IsThere(scene, Family::BOY) ? Family::BOY : Family::FAINTER, "family.chair.boss");
        }
        else if (how == Family::BURNED)
        {
            PutProp(scene, Prop::Bonfire, SpotOf(scene, 5.5f, -4.0f));
            Tell(scene, voice, sold ? "family.chair.burn.solly" : "family.chair.burn");
            Tell(scene, IsThere(scene, Family::BOY) ? Family::BOY : Family::FAINTER, "family.chair.free");
        }
        else
            Tell(scene, voice, "family.chair.cat");
        After(scene, 300, [how](Scene& s)
        {
            Adventure* story = StoryOf(s);
            Player* boss = PersonOf(s);
            if (!story || !boss)
                return;
            Credit(*story, 0);
            FinishQuest(*story);
            ForCompany(*story, [](Player* one) { Give(one, 2 * PurseFor(one)); });
            if (how)
                NextChapter(*story, Family::LETTERS, how == Family::CHAIR ? 7 * 24 * 60 : 12);
            else
                StoryOver(*story);
        });
        Depart(scene);
    }

    void FamilyChair(Scene& scene, size_t beaten)
    {
        Adventure* a = StoryOf(scene);
        if (!a)
            return;
        bool const sold = a->Choices & Family::SOLD;
        Peace(scene);
        scene.Pass = Family::TALKING;
        for (uint8 const role : { Family::DON, Family::SOLLY, Family::BOY, Family::GUARD })
            Pose(scene, By(scene, role), UNIT_STAND_STATE_STAND);
        Tell(scene, scene.Cast[beaten].Role, sold ? "family.don.beaten" : "family.solly.beaten");
        After(scene, 200, [beaten](Scene& s)
        {
            Bolt(s, beaten);
            // Nobody stays behind for that kind of a boss.
            for (size_t i = 0; i < s.Cast.size(); ++i)
                if (i != beaten && s.Cast[i].Side == 1 && s.Cast[i].Role != Family::FAINTER && s.Cast[i].Role != Family::DON)
                    Bolt(s, i);
        });
        Credit(*a, 0);
        FinishQuest(*a);
        After(scene, 1800, [sold](Scene& s)
        {
            Adventure* story = StoryOf(s);
            if (!story)
                return;
            GiveQuest(*story, QUEST_FAMILY_CHAIR, { });
            Tell(s, sold ? Family::SOLLY : Family::DON, sold ? "family.chair.solly" : "family.chair.don");
            MustBeHeard(s);
            s.Pass = Family::CHOOSING;
            Ask(s, 75, [](Scene& t) { FamilyEnds(t, Family::CHAIR); }, [](Scene& t) { FamilyEnds(t, Family::BURNED); },
                [](Scene& t) { FamilyEnds(t, 0); });
        });
    }

    // --- all of it ----------------------------------------------------------------------------------

    Scene* FamilyStage(Adventure& a, Player* person)
    {
        switch (a.Stage)
        {
            case Family::DEBT:
                if (a.Sites.empty() || !NearSite(a, person, a.Sites[0]))
                    return nullptr;
                return StageStory(a, person, { { Family::DEBTOR, 1944, 1.0f, 3.5f, 1.5f, 0, false } }, &a.Sites[0]);
            case Family::ASKS:
                if (!MayBeVisited(person))
                    return nullptr;
                return StageStory(a, person, { { Family::DON, 6572, 1.0f, 5.0f, 0.0f, 0, false }, { Family::BOY, 7102, 1.0f, 8.0f }, { Family::OTHER_BOY, 7102, 1.0f, 9.5f } }, nullptr);
            case Family::REGARDS:
                if (a.Sites.size() < 2 || !NearSite(a, person, a.Sites[1]))
                    return nullptr;
                return StageStory(a, person, { { Family::SOLLY, 4961, 1.15f, 0.0f, 0.0f, 0, false }, { Family::GUARD, 5035, 1.0f, 1.5f, 3.0f, 0, false }, { Family::FAINTER, 5036, 1.0f, 1.5f, -3.0f, 0, false } }, &a.Sites[1]);
            case Family::FETCHED:
                if (!MayBeVisited(person))
                    return nullptr;
                return StageStory(a, person, { { Family::BOY, 7102, 1.0f, 5.0f } }, nullptr);
            case Family::TABLE:
                if (a.Sites.size() < 3 || !NearSite(a, person, a.Sites[2]))
                    return nullptr;
                return StageStory(a, person, {
                    { Family::DON, 6572, 1.0f, 0.2f, -3.0f }, { Family::BOY, 7102, 1.0f, -2.5f, -5.0f },
                    { Family::SOLLY, 4961, 1.15f, 0.2f, 3.0f }, { Family::GUARD, 5035, 1.0f, -2.5f, 5.0f }, { Family::FAINTER, 5036, 1.0f, 2.5f, 5.5f, 0, false } }, &a.Sites[2]);
            case Family::LETTERS:
            {
                uint32 const written = (a.Choices >> Family::LETTER_SHIFT) + 1;
                bool const chair = a.Choices & Family::CHAIR;
                if (chair)
                    Letter(a, Family::BOY, Trinity::StringFormat("family.letter.{}", written).c_str(), 3 * PurseFor(person));
                else
                {
                    Letter(a, Family::DEBTOR, (a.Choices & Family::KILLED) ? "family.letter.widow" : "family.letter.debtor", 0, OddGear::OAR);
                    Letter(a, Family::DON, (a.Choices & Family::SOLD) ? "family.letter.solly" : "family.letter.tomatoes", PurseFor(person));
                }
                a.Choices = (a.Choices & ((1u << Family::LETTER_SHIFT) - 1)) | (written << Family::LETTER_SHIFT);
                if (!chair || written >= Family::LETTERS_TO_WRITE)
                    StoryOver(a);
                else
                    NextChapter(a, Family::LETTERS, 7 * 24 * 60);
                return nullptr;
            }
            default:
                return nullptr;
        }
    }

    void FamilySet(Scene& scene, Adventure const& a)
    {
        switch (a.Stage)
        {
            case Family::DEBT:
                PutProp(scene, Prop::Rowboat, SpotOf(scene, 0.0f, 0.0f), scene.O + 1.2f);
                PutProp(scene, Prop::FishRack, SpotOf(scene, -3.0f, 6.0f), scene.O);
                PutProp(scene, Prop::Barrel, SpotOf(scene, 1.0f, -5.0f));
                return;
            case Family::REGARDS:
                PutProp(scene, Prop::Table, SpotOf(scene, 3.0f, 0.0f), scene.O);
                PutProp(scene, Prop::Barrel, SpotOf(scene, -2.0f, -5.0f));
                PutProp(scene, Prop::Barrel, SpotOf(scene, -3.0f, -4.0f));
                PutProp(scene, Prop::CookFire, SpotOf(scene, -5.0f, 4.0f));
                return;
            case Family::TABLE:
                return FamilyTableSet(scene);
            default:
                return;
        }
    }

    void FamilyPlay(Scene& scene, Player* person, Adventure& a)
    {
        switch (a.Stage)
        {
            case Family::DEBT:    return FamilyDebtPlay(scene);
            case Family::ASKS:    return FamilyAsksPlay(scene, a);
            case Family::REGARDS: return FamilyRegardsPlay(scene);
            case Family::FETCHED: return FamilyFetchPlay(scene, a, person);
            case Family::TABLE:   return FamilyTablePlay(scene);
            default:              return Depart(scene);
        }
    }

    void FamilyTick(Scene& scene, Player* person, Adventure& a)
    {
        if (a.Stage != Family::TABLE || scene.Now != Phase::Ask || Now() < scene.Mark)
            return;
        // Somebody has sat down.
        if (scene.Pass == Family::TALKING && IsDown(person) && person->GetExactDist2d(scene.X, scene.Y) < 9.0f)
            return FamilyArgue(scene);
        Position const chair = SpotOf(scene, 0.0f, -4.4f);
        if (scene.Pass == Family::CHOOSING && scene.Beats.empty() && IsDown(person) && person->GetExactDist2d(chair) < 4.0f)
            FamilyEnds(scene, Family::CHAIR);
    }

    bool FamilyAnswered(Scene& scene, Adventure& a, int8 answer, std::string const& said)
    {
        std::vector<std::string> const words = Words(said);
        auto const says = [&words](std::initializer_list<char const*> wanted)
        {
            return std::any_of(wanted.begin(), wanted.end(), [&words](char const* word) { return std::find(words.begin(), words.end(), word) != words.end(); });
        };
        if (scene.Now != Phase::Ask)
            return false;
        switch (a.Stage)
        {
            case Family::DEBT:
                if (answer != 2)
                    return false;
                FamilyLeg(scene);
                return true;
            case Family::REGARDS:
                if (scene.Pass != Family::TALKING)
                    return answer == 2;
                if (answer || says({ "regards", "regard", "don", "sends" }))
                    FamilySaysIt(scene);
                return true;
            case Family::TABLE:
                if (scene.Pass != Family::CHOOSING)
                    return answer == 2;
                if (says({ "burn", "fire", "torch" }))
                    FamilyEnds(scene, Family::BURNED);
                else if (says({ "sit", "chair", "mine", "take" }))
                    FamilyEnds(scene, Family::CHAIR);
                else
                    return answer == 2;
                return true;
            default:
                return false;
        }
    }

    void FamilyStruck(Scene& scene, size_t who, Adventure& a)
    {
        uint8 const role = scene.Cast[who].Role;
        if (a.Stage == Family::DEBT)
        {
            if (!scene.Cast[who].Here())
            {
                // They did it the other way.
                scene.Closing = true;
                a.Choices |= Family::KILLED;
                Cry(scene, who, "slain");
                Credit(a, 0);
                FinishQuest(a);
                NextChapter(a, Family::ASKS, FamilyMinutes());
                After(scene, 7000, [](Scene& s) { EndStory(s, "the debt is settled, in a way"); });
                return;
            }
            EditCast(scene.Cast[who].Guid, [](CastInfo& info) { info.Foes.clear(); });
            if (scene.Now == Phase::Ask && !scene.Strikes++)
                FamilyLeg(scene);
            return;
        }
        if (Forgiven(scene, who, Trinity::StringFormat("family.{}.struck", uint32(role)).c_str()))
            return;
        // Not in front of the boys.
        ClearBeats(scene);
        Tell(scene, IsThere(scene, role) ? role : scene.Cast[Voice(scene)].Role, "family.struck.enough");
        Depart(scene, true, 300);
    }
