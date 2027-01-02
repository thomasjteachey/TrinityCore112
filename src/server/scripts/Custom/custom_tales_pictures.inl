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

// The pictures: strangers out of somebody else's story. Part of custom_tales.cpp,
// included in the middle of it, where everything a tale is made of is at hand.
//
// A stranger from a western, a gangster, a soldier nobody told that it was over.
// Each is staged like any other tale and can be killed like anybody in one. What
// sets them apart:
//
//   - they come in costume (Costume, Wear): the bot looks like the part until
//     the last person has lost sight of it;
//   - what they ask for is often not a nod, but a word, a gesture at the right
//     moment, or where somebody is standing (PictureAnswered, TickPicture);
//   - two of them are serials (IsSerial): the same bot comes back on another
//     day, and the story goes on from there.

    namespace Kit
    {
        constexpr uint32 Smoke = 404;           // a rogue gone from sight
        constexpr uint32 Change = 721;          // a druid changing shape
        constexpr uint32 Arrive = 420;          // a teleport
        constexpr uint32 Flash = 3394;          // blink
        constexpr uint32 Lightning = 283;
        constexpr uint32 Boom = 467;
        constexpr uint32 Shot = 12895;          // with its sound
    }

    namespace Face
    {
        constexpr uint32 Crate = 20366;
        constexpr uint32 Commando = 4439;       // Kurzen's, green paint and all
        constexpr uint32 Metal = 26154;         // an iron construct
        constexpr uint32 Knight = 28688;        // the Black one
        constexpr uint32 Banshee = 8782;
        constexpr uint32 Hood = 18718;          // Medivh, with the hood up
    }

    constexpr uint32 TRIGGER_CREATURE = 22515;  // World Trigger

    void Puff(Scene const& scene, size_t who, uint32 kit)
    {
        if (Player* bot = BotOf(scene, who))
            bot->SendPlaySpellVisual(kit);
    }

    // What everybody in a picture looks like before they have said a word.
    void DressUp(Scene& scene)
    {
        struct Costume { Tale What; uint8 Who; uint32 Display; float Scale; bool Hidden; };
        static constexpr Costume kCostumes[] =
        {
            { Tale::Crate,      0, Face::Crate,    1.0f,  false },
            { Tale::Kingpin,    0, 7167,           1.0f,  false },  // Baron Revilgaz
            { Tale::Kingpin,    1, 1054,           0.35f, false },  // an ogre, as far as it goes
            { Tale::Standoff,   0, 25118,          1.0f,  false },  // Don Carlos, hat and all
            { Tale::Standoff,   1, 2029,           0.85f, false },  // VanCleef's tailor
            { Tale::Standoff,   2, 17557,          1.0f,  false },  // Nesingwary's
            { Tale::Quickdraw,  0, 25124,          1.0f,  false },
            { Tale::Wiseguys,   0, 8569,           1.0f,  false },
            { Tale::Wiseguys,   1, 7052,           1.0f,  false },
            { Tale::Wiseguys,   2, 7199,           1.0f,  false },
            { Tale::Father,     0, 25444,          0.9f,  false },  // Darion Mograine
            { Tale::Protector,  0, 5528,           1.0f,  true  },
            { Tale::Flesh,      0, Face::Knight,   1.15f, false },
            { Tale::Agents,     0, 16540,          0.6f,  false },  // Moroes, twice
            { Tale::Agents,     1, 16540,          0.6f,  false },
            { Tale::Agents,     2, 19675,          1.0f,  false },  // an ethereal. Marsh gas
            { Tale::Trophy,     0, Face::Commando, 1.0f,  false },
            { Tale::Trophy,     1, 4443,           1.0f,  false },
            { Tale::Trophy,     2, 4444,           1.0f,  false },
            { Tale::Trophy,     3, 11225,          1.15f, true  },  // a shadow hunter
            { Tale::Sisters,    0, 252,            1.0f,  true  },
            { Tale::Sisters,    1, 252,            1.0f,  true  },
            { Tale::Wits,       0, 15557,          1.0f,  false },  // Doctor Weavil
            { Tale::Pills,      0, Face::Hood,     0.8f,  false },
            { Tale::Master,     0, 7111,           0.6f,  false },
            { Tale::Race,       0, 2490,           1.0f,  false },  // a gnome racer
            { Tale::Favour,     0, 6572,           1.0f,  false },  // Lord Ravenholdt
            { Tale::Favour,     1, 7102,           1.0f,  false },
            { Tale::Favour,     2, 7102,           1.0f,  false },
            { Tale::Gentleman,  0, 1562,           1.0f,  false },  // Stalvan Mistmantle
        };
        for (Costume const& costume : kCostumes)
            if (costume.What == scene.What && costume.Who < scene.Cast.size())
                Wear(scene, costume.Who, costume.Display, costume.Scale, costume.Hidden);
    }

    // --- stories that go on another day ---------------------------------------

    struct Chapter
    {
        uint32 Bot = 0;
        uint8 Number = 0;               // what comes next
        time_t At = 0;
    };
    std::unordered_map<uint32, std::map<Tale, Chapter>> g_chapters;    // person -> tale; world thread

    uint8 ChaptersOf(Tale tale)
    {
        return tale == Tale::Gentleman ? 3 : tale == Tale::Favour ? 2 : 0;
    }

    bool IsSerial(Tale tale)
    {
        return ChaptersOf(tale) != 0;
    }

    Chapter const* ChapterOf(Player const* person, Tale tale)
    {
        auto const who = g_chapters.find(person->GetGUID().GetCounter());
        if (who == g_chapters.end())
            return nullptr;
        auto const what = who->second.find(tale);
        return what == who->second.end() ? nullptr : &what->second;
    }

    // Whoever played it may be busy, for good even. Somebody else starts it over.
    bool IsGivenUp(Chapter const& chapter)
    {
        return GameTime::GetGameTime() - chapter.At > 14 * DAY;
    }

    void TurnPage(Scene const& scene)
    {
        Player* person = PersonOf(scene);
        if (!person)
            return;
        Chapter& chapter = g_chapters[person->GetGUID().GetCounter()][scene.What];
        chapter.Bot = scene.Cast[0].Guid.GetCounter();
        chapter.Number = scene.Story + 1;
        chapter.At = GameTime::GetGameTime();
        if (s_tablesReady && !scene.Testing)
            CharacterDatabase.PExecute("REPLACE INTO character_tales_chapter (person, tale, bot, chapter, at) VALUES ({}, '{}', {}, {}, {})",
                person->GetGUID().GetCounter(), Tales::KeyOf(scene.What), chapter.Bot, uint32(chapter.Number), uint32(chapter.At));
    }

    // --- getting about -----------------------------------------------------------

    void RunTo(Scene& scene, size_t who, WorldLocation const& place)
    {
        PveManager::SceneOrder order;
        order.X = place.GetPositionX();
        order.Y = place.GetPositionY();
        order.Z = place.GetPositionZ();
        order.Face = scene.Person;
        PveManager::SetSceneErrand(scene.Cast[who].Guid, order);
    }

    // From one place to another with nothing in between. Only for somebody
    // who cannot be seen at either end.
    void Appear(Scene& scene, size_t who, float x, float y, float z)
    {
        Player* bot = BotOf(scene, who);
        Player* person = PersonOf(scene);
        if (!bot || !person || bot->GetMap() != person->GetMap())
            return;
        bot->GetMotionMaster()->Clear();
        bot->StopMoving();
        bot->NearTeleportTo(x, y, z, Position(x, y, z).GetAbsoluteAngle(person));
        RunTo(scene, who, WorldLocation(person->GetMapId(), x, y, z));
    }

    // Ground beside somebody, this way from where they are looking. False on a
    // ledge, in the water or behind a wall: then nobody is moved.
    bool BesideThem(Player* person, float yards, float turn, float& x, float& y, float& z)
    {
        for (float const more : { 0.0f, 0.5f, -0.5f, 0.9f, -0.9f })
        {
            person->GetNearPoint(person, x, y, z, yards, person->GetOrientation() + turn + more);
            person->UpdateAllowedPositionZ(x, y, z);
            if (std::fabs(z - person->GetPositionZ()) < 3.0f && !person->GetMap()->IsInWater(PHASEMASK_NORMAL, x, y, z) &&
                person->IsWithinLOS(x, y, z + 1.5f))
                return true;
        }
        return false;
    }

    // Waiting for something that is neither a yes nor a no.
    void Wait(Scene& scene, uint32 seconds, Step over)
    {
        Ask(scene, seconds, nullptr, nullptr, std::move(over));
    }

    void StopAsking(Scene& scene)
    {
        ClearBeats(scene);
        scene.OnYes = scene.OnNo = scene.OnQuiet = nullptr;
        Enter(scene, Phase::Play);
    }

    // The last of it: nobody listens for an answer any more.
    void Close(Scene& scene)
    {
        StopAsking(scene);
        scene.Watching = true;
    }

    void GoAway(Scene& scene, uint32 ms = 300)
    {
        After(scene, ms, [](Scene& s) { WalkOff(s); });
    }

    // --- the soldier in the crate ---------------------------------------------

    void CrateAsks(Scene& scene)
    {
        Ask(scene, 45, Finishing(0, Moment::Accept, false, true), [](Scene& s)
        {
            if (s.Flag)
                return Finish(s, 0, Moment::Leave);
            s.Flag = true;
            Enter(s, Phase::Play);
            Say(s, 0, Moment::Refuse);
            CrateAsks(s);
        }, Finishing(0, Moment::Leave));
    }

    void CrateOpens(Scene& scene)
    {
        StopAsking(scene);
        scene.Story = 1;
        Puff(scene, 0, Kit::Smoke);
        Wear(scene, 0, Face::Commando);
        Say(scene, 0, Moment::C);
        After(scene, 300, [](Scene& s) { Pose(s, 0, UNIT_STAND_STATE_KNEEL); });
        Say(scene, 0, Moment::D);
        Ask(scene, 45, Finishing(0, Moment::E, true), Finishing(0, Moment::F), Finishing(0, Moment::F));
    }

    // --- the kingpin and his little friend -------------------------------------

    void KingpinSulks(Scene& scene)
    {
        Player* person = PersonOf(scene);
        if (person && person->IsAlive() && MayAttack(person, BotOf(scene, 1)))
            return StartFight(scene, person, 0, Moment::Attack, 0);
        Finish(scene, 0, Moment::Refuse);
    }

    void KingpinWaits(Scene& scene)
    {
        Ask(scene, 30, [](Scene& s)
        {
            if (s.Flag)
                return KingpinSulks(s);
            s.Flag = true;
            Enter(s, Phase::Play);
            Say(s, 0, Moment::D);
            KingpinWaits(s);
        }, KingpinSulks, KingpinSulks);
    }

    void KingpinGreeted(Scene& scene)
    {
        Close(scene);
        Gesture(scene, 1, EMOTE_ONESHOT_CRY);
        Say(scene, 1, Moment::C);
        Say(scene, 0, Moment::E);
        Pay(scene);
        GoAway(scene);
    }

    // --- three of them, and nobody can blink -----------------------------------

    void StandoffFires(Scene& scene)
    {
        Close(scene);
        After(scene, 400, [](Scene& s)
        {
            for (size_t i = 0; i < s.Cast.size(); ++i)
            {
                Gesture(s, i, EMOTE_ONESHOT_ATTACK_RIFLE);
                Puff(s, i, Kit::Shot);
            }
        });
        After(scene, 700, [](Scene& s)
        {
            for (size_t i = 0; i < s.Cast.size(); ++i)
                Pose(s, i, UNIT_STAND_STATE_DEAD);
        });
        After(scene, 5000, [](Scene& s)
        {
            Say(s, 1, Moment::E);
            Say(s, 0, Moment::F);
            Say(s, 2, Moment::G);
            Pay(s);
            GoAway(s);
        });
    }

    void StandoffLowers(Scene& scene)
    {
        Close(scene);
        Say(scene, 0, Moment::Accept);
        Say(scene, 2, Moment::H);
        Pay(scene);
        GoAway(scene);
    }

    // --- high noon ---------------------------------------------------------------

    enum : uint8 { QUICKDRAW_TALKING, QUICKDRAW_STEADY, QUICKDRAW_DRAWN };

    void QuickdrawBegins(Scene& scene)
    {
        Enter(scene, Phase::Play);
        scene.Story = QUICKDRAW_STEADY;         // from here on, a finger is a shot
        if (Player* person = PersonOf(scene))
            ForAudience(person, [](Player* one) { Atmosphere::Play(one, 6594); });      // noon, by somebody's clock
        Say(scene, 0, Moment::C);
        After(scene, urand(1500, 4500), [](Scene& s)
        {
            // Nobody said that it would play fair.
            if (urand(0, 1))
            {
                Say(s, 0, Moment::D);
                After(s, urand(1000, 3000), nullptr);
            }
            After(s, 0, [](Scene& t)
            {
                Player* person = PersonOf(t);
                char const* line = Tales::PickLine(Tale::Quickdraw, Moment::E);
                if (!person || !line)
                    return WalkOff(t);
                t.Story = QUICKDRAW_DRAWN;
                Speak(BotOf(t, 0), person, line, false, true);
                After(t, 2600, [](Scene& u)
                {
                    Close(u);
                    Gesture(u, 0, EMOTE_ONESHOT_ATTACK_RIFLE);
                    Puff(u, 0, Kit::Shot);
                    Finish(u, 0, Moment::H);
                });
            });
        });
    }

    void QuickdrawFired(Scene& scene, Player* person)
    {
        bool const fair = scene.Story == QUICKDRAW_DRAWN;
        Close(scene);
        person->SendPlaySpellVisual(Kit::Shot);
        if (!fair)
            return Finish(scene, 0, Moment::F);
        Gesture(scene, 0, EMOTE_ONESHOT_WOUND);
        After(scene, 500, [](Scene& s) { Pose(s, 0, UNIT_STAND_STATE_DEAD); });
        After(scene, 3000, [](Scene& s)
        {
            Pose(s, 0, UNIT_STAND_STATE_STAND);
            Finish(s, 0, Moment::G, true);
        });
    }

    // --- a funny story -----------------------------------------------------------

    void WiseguysLaugh(Scene& scene, size_t first)
    {
        for (size_t i = first; i < scene.Cast.size(); ++i)
            Gesture(scene, i, EMOTE_ONESHOT_LAUGH);
    }

    void WiseguysLaughedAt(Scene& scene)
    {
        if (!scene.Story)
        {
            StopAsking(scene);
            scene.Story = 1;
            After(scene, 800, [](Scene& s) { Pose(s, 0, UNIT_STAND_STATE_STAND); });
            Say(scene, 0, Moment::B);
            Say(scene, 0, Moment::C);
            return Ask(scene, 25, Finishing(0, Moment::E), Finishing(0, Moment::E), Finishing(0, Moment::Leave));
        }
        Close(scene);
        After(scene, 1200, [](Scene& s)
        {
            WiseguysLaugh(s, 0);
            Say(s, 0, Moment::D);
            Pay(s);
            GoAway(s);
        });
    }

    // --- somebody's father -------------------------------------------------------

    void FatherWaits(Scene& scene)
    {
        Ask(scene, 40, [](Scene& s)
        {
            Enter(s, Phase::Play);
            Gesture(s, 0, EMOTE_ONESHOT_CRY);
            Say(s, 0, Moment::C);
            Finish(s, 0, Moment::D, true);
        }, [](Scene& s)
        {
            if (s.Flag)
                return Finish(s, 0, Moment::F);
            s.Flag = true;
            Enter(s, Phase::Play);
            Say(s, 0, Moment::E);
            FatherWaits(s);
        }, Finishing(0, Moment::Leave));
    }

    // --- come with it, if you want to live ---------------------------------------

    void ProtectorRuns(Scene& scene)
    {
        Player* person = PersonOf(scene);
        Player* bot = BotOf(scene, 0);
        if (!person || !bot)
            return WalkOff(scene);
        float x = 0.0f, y = 0.0f, z = 0.0f;
        switch (PveManager::FindSceneSpot(person, 42.0f, person->GetAbsoluteAngle(bot), x, y, z))
        {
            case PveManager::SceneLanding::Done:
                break;
            case PveManager::SceneLanding::Retry:
                if (++scene.Tries < 20)
                    return After(scene, 500, ProtectorRuns);
                [[fallthrough]];
            default:
                return Finish(scene, 0, Moment::F);
        }
        scene.Goal = WorldLocation(person->GetMapId(), x, y, z);
        person->GetPosition(scene.X, scene.Y, scene.Z);     // this is where it will be
        scene.Story = 1;
        RunTo(scene, 0, scene.Goal);
        Wait(scene, 35, Finishing(0, Moment::F));
    }

    void ScoutAhead(Scene& scene, float yards); // custom_tales_adventures.inl
    void MachineOffers(Scene& scene);           // custom_tales_adventures_machine.inl

    void ProtectorWasRight(Scene& scene, Player* person)
    {
        Close(scene);
        if (Creature* spot = person->SummonCreature(TRIGGER_CREATURE, scene.X, scene.Y, scene.Z, 0.0f, TEMPSUMMON_TIMED_DESPAWN, 20s))
            scene.Rival = spot->GetGUID();
        scene.Tries = 0;
        ScoutAhead(scene, 185.0f);
        Say(scene, 0, Moment::C);
        After(scene, 200, [](Scene& s)
        {
            if (Player* saved = PersonOf(s))
                if (Creature* spot = ObjectAccessor::GetCreature(*saved, s.Rival))
                    spot->SendPlaySpellVisual(Kit::Boom);
        });
        After(scene, 1800, [](Scene& s)
        {
            Say(s, 0, Moment::D);
            After(s, 500, [](Scene& t)
            {
                Puff(t, 0, Kit::Lightning);
                MachineOffers(t);               // that was only the barrel
            });
        });
    }

    void ProtectorGoesHome(Scene& scene)
    {
        Close(scene);
        Wear(scene, 0, Face::Metal, 0.45f);
        Gesture(scene, 0, EMOTE_ONESHOT_SALUTE);
        Say(scene, 0, Moment::E);
        Pay(scene);
        GoAway(scene);
    }

    // --- it is only a flesh wound --------------------------------------------------

    // A blow that would have killed it. True when it means to go on.
    bool FleshWound(Scene& scene, size_t who)
    {
        static constexpr float kLeft[] = { 0.92f, 0.72f, 0.54f, 0.36f };
        static constexpr Moment kSays[] = { Moment::C, Moment::D, Moment::E };
        Player* bot = BotOf(scene, who);
        Player* person = PersonOf(scene);
        if (scene.What != Tale::Flesh || scene.Story >= std::size(kLeft) || !bot || !person)
            return false;       // it has had its joke: on its knees like anybody

        uint8 const wound = scene.Story++;
        Wear(scene, who, Face::Knight, kLeft[wound]);
        Gesture(scene, who, EMOTE_ONESHOT_WOUND);
        ClearBeats(scene);
        if (wound < std::size(kSays))
        {
            bot->SetHealth(bot->CountPctFromMaxHealth(40));
            EditCast(scene.Cast[who].Guid, [](CastInfo& info) { info.CanYield = true; info.GraceUntil = Now() + 1500; });
            Say(scene, who, kSays[wound]);
            return true;
        }
        // Nothing left to stand on.
        BladesDown(scene, who, bot, person);
        bot->SetHealth(std::max<uint32>(bot->GetHealth(), bot->CountPctFromMaxHealth(30)));
        Remember(scene, who, Last::Spared);
        Finish(scene, who, Moment::F, true);
        return true;
    }

    // --- there was nothing to see ---------------------------------------------------

    void AgentsAsk(Scene& scene)
    {
        Enter(scene, Phase::Play);
        Say(scene, 0, Moment::A);
        Say(scene, 1, scene.Story ? Moment::C : Moment::B);
        Ask(scene, 35, [](Scene& s)
        {
            if (++s.Story > 2)
                return Finish(s, 1, Moment::D, true);
            Enter(s, Phase::Play);
            Say(s, 0, Moment::E);
            After(s, 100, [](Scene& t)
            {
                Puff(t, 0, Kit::Flash);
                if (Player* person = PersonOf(t))
                    person->SendPlaySpellVisual(Kit::Flash);
            });
            After(s, 2500, AgentsAsk);
        }, [](Scene& s)
        {
            Close(s);
            Say(s, 0, Moment::F);
            Pay(s);
            Say(s, 2, Moment::G);
            GoAway(s);
        }, Finishing(0, Moment::Leave));
    }

    void AgentsGasAnswers(Scene& scene)
    {
        Close(scene);
        Gesture(scene, 2, EMOTE_ONESHOT_WAVE);
        Say(scene, 2, Moment::H);
        Say(scene, 1, Moment::Refuse);
        Pay(scene);
        GoAway(scene);
    }

    // --- something in the trees --------------------------------------------------------

    void Taken(Scene& scene, size_t who)
    {
        Say(scene, who, Moment::D);
        After(scene, 0, [who](Scene& s)
        {
            Puff(s, who, Kit::Smoke);
            Hide(s, who, true);
            Release(s, s.Cast[who], true);
        });
    }

    // Nobody was hurt. It hangs them in trees.
    void TrophyOver(Scene& scene, bool seen)
    {
        if (Player* person = PersonOf(scene))
            Post(Tale::Trophy, Moment::Letter, person, scene.Cast[0].Guid, scene.Cast[0].Name, scene.Testing, PurseFor(person));
        if (!seen)
            return;
        After(scene, 300, [](Scene& s)
        {
            Puff(s, 3, Kit::Smoke);
            Hide(s, 3, true);
        });
        After(scene, 1500, [](Scene& s) { End(s, true, "it has gone back up the tree"); });
    }

    void TrophyRespected(Scene& scene)
    {
        Close(scene);
        Gesture(scene, 3, EMOTE_ONESHOT_BOW);
        Say(scene, 3, Moment::H);
        TrophyOver(scene, true);
    }

    void TrophyHunts(Scene& scene)
    {
        Player* person = PersonOf(scene);
        if (person && person->IsAlive() && MayAttack(person, BotOf(scene, 3)))
            return StartFight(scene, person, 0, Moment::Attack, 3);
        Close(scene);
        Say(scene, 3, Moment::Refuse);
        TrophyOver(scene, true);
    }

    void TrophyComes(Scene& scene)
    {
        Player* person = PersonOf(scene);
        if (!person || !scene.Cast[3].Here())
            return End(scene, true, "nothing came");
        float x, y, z;
        if (BesideThem(person, 9.0f, float(M_PI), x, y, z))
            Appear(scene, 3, x, y, z);
        scene.Cast[3].Fights = true;
        After(scene, 700, [](Scene& s)
        {
            Hide(s, 3, false);
            Puff(s, 3, Kit::Arrive);
            Gesture(s, 3, EMOTE_ONESHOT_ROAR);
            Say(s, 3, Moment::G);
            Player* hunted = PersonOf(s);
            // There is no sport in it.
            if (hunted && !hunted->GetWeaponForAttack(BASE_ATTACK))
                return After(s, 500, TrophyRespected);
            Ask(s, 20, TrophyRespected, TrophyHunts, TrophyHunts);
        });
    }

    void HuntOffers(Scene& scene);              // custom_tales_adventures_hunt.inl

    void PlayTrophy(Scene& scene)
    {
        ScoutAhead(scene, 165.0f);
        Say(scene, 0, Moment::A);
        Say(scene, 1, Moment::B);
        Say(scene, 2, Moment::C);
        After(scene, 200, HuntOffers);
    }

    // Nobody walks anywhere: it takes them where they stand.
    void TrophyGoesOn(Scene& scene)
    {
        StopAsking(scene);
        After(scene, 3500, [](Scene& s) { Taken(s, 2); });
        After(scene, 2500, [](Scene& s)
        {
            s.Other = s.Cast[2].Name;
            Say(s, 0, Moment::E);
            After(s, 3500, [](Scene& t) { Taken(t, 1); });
            After(s, 3000, [](Scene& t)
            {
                Say(t, 0, Moment::F);
                After(t, 1500, [](Scene& u) { Taken(u, 0); });
                After(t, 6000, TrophyComes);
            });
        });
    }

    // --- come and play ------------------------------------------------------------------

    void SistersHide(Scene& scene, bool hidden)
    {
        for (size_t i = 0; i < scene.Cast.size(); ++i)
            Hide(scene, i, hidden);
    }

    // Side by side, and hand in hand as far as anybody can tell.
    bool SistersStand(Scene& scene, Player* person, float yards, float turn)
    {
        float x, y, z;
        if (!BesideThem(person, yards, turn, x, y, z))
            return false;
        scene.X = x;
        scene.Y = y;
        scene.Z = z;
        float const across = person->GetAbsoluteAngle(x, y) + float(M_PI) / 2.0f;
        for (size_t i = 0; i < scene.Cast.size(); ++i)
        {
            float const gap = i ? 0.55f : -0.55f;
            Appear(scene, i, x + gap * std::cos(across), y + gap * std::sin(across), z);
        }
        return true;
    }

    void SistersPlay(Scene& scene)
    {
        Close(scene);
        Say(scene, 0, Moment::F);
        After(scene, 200, [](Scene& s) { SistersHide(s, true); });
        After(scene, 9000, [](Scene& s)
        {
            if (Player* person = PersonOf(s))
                SistersStand(s, person, 3.5f, float(M_PI));
        });
        After(scene, 600, [](Scene& s)
        {
            SistersHide(s, false);
            Say(s, 1, Moment::G);
            Pay(s);
            After(s, 1500, [](Scene& t)
            {
                SistersHide(t, true);
                End(t, true, "they have gone in");
            });
        });
    }

    void SistersRefused(Scene& scene)
    {
        Close(scene);
        Say(scene, 0, Moment::Refuse);
        After(scene, 200, [](Scene& s) { SistersHide(s, true); });
        // Only one of them, and only for a moment, and right in front.
        After(scene, 11000, [](Scene& s)
        {
            if (Player* person = PersonOf(s))
                SistersStand(s, person, 4.0f, 0.0f);
        });
        After(scene, 600, [](Scene& s) { Hide(s, 1, false); });
        After(scene, 1600, [](Scene& s)
        {
            Hide(s, 1, true);
            End(s, true, "they have gone in");
        });
    }

    void SistersAsk(Scene& scene)
    {
        Ask(scene, 50, SistersPlay, SistersRefused, SistersRefused);
    }

    // Somebody came too close, and they are not there.
    void SistersMove(Scene& scene, Player* person)
    {
        StopAsking(scene);
        ++scene.Story;
        SistersHide(scene, true);
        bool const moved = SistersStand(scene, person, 14.0f, float(M_PI));
        After(scene, 1800, [moved](Scene& s)
        {
            if (!moved)
                return End(s, true, "they have gone in");
            SistersHide(s, false);
            Say(s, 0, s.Story < 2 ? Moment::C : Moment::D);
            Say(s, 1, s.Story < 2 ? Moment::B : Moment::E);
            SistersAsk(s);
        });
    }

    // --- a battle of wits -------------------------------------------------------------------

    void WitsWaits(Scene& scene)
    {
        Ask(scene, 45, [](Scene& s)
        {
            if (s.Flag)
                return Finish(s, 0, Moment::Leave);
            s.Flag = true;
            Enter(s, Phase::Play);
            Say(s, 0, Moment::H);
            WitsWaits(s);
        }, Finishing(0, Moment::Refuse), Finishing(0, Moment::Leave));
    }

    void WitsChosen(Scene& scene)
    {
        Close(scene);
        Say(scene, 0, Moment::D);
        After(scene, 200, [](Scene& s) { Gesture(s, 0, EMOTE_ONESHOT_LAUGH); });
        Say(scene, 0, Moment::E);
        After(scene, 200, [](Scene& s) { Gesture(s, 0, EMOTE_ONESHOT_LAUGH); });
        After(scene, 1800, [](Scene& s)
        {
            if (roll_chance_i(30))
                return Finish(s, 0, Moment::F);
            // In the middle of a laugh.
            Lose(s, 0);
            After(s, 6000, [](Scene& t)
            {
                if (Player* person = PersonOf(t))
                    WriteTo(t, PurseFor(person));
                End(t, true, "never go in against somebody with two cups");
            });
        });
    }

    // --- red or blue ----------------------------------------------------------------------------

    void PillsWait(Scene& scene)
    {
        Ask(scene, 45, [](Scene& s)
        {
            if (s.Flag)
                return Finish(s, 0, Moment::Leave);
            s.Flag = true;
            Enter(s, Phase::Play);
            Say(s, 0, Moment::D);
            PillsWait(s);
        }, Finishing(0, Moment::Refuse), Finishing(0, Moment::Leave));
    }

    void PillsRed(Scene& scene)
    {
        static constexpr uint32 kFaces[] = { 7167, 1054, 252, 19675, 17557, 384, 11225, 25118, 26154, 2490 };
        Close(scene);
        Say(scene, 0, Moment::E);
        After(scene, 0, PillsSky);
        for (uint32 i = 0; i < std::size(kFaces); ++i)
            After(scene, 420, [i](Scene& s)
            {
                Wear(s, 0, kFaces[i], kFaces[i] == Face::Metal ? 0.5f : 1.0f);
                if (!(i % 3))
                    Puff(s, 0, Kit::Change);
            });
        After(scene, 600, [](Scene& s)
        {
            Wear(s, 0, Face::Hood, 0.8f);
            ClearSky(s);
            Finish(s, 0, Moment::F, true);
        });
    }

    void PillsBlue(Scene& scene)
    {
        Close(scene);
        Say(scene, 0, Moment::G);
        After(scene, 2500, [](Scene& s)
        {
            Say(s, 0, Moment::A);
            Finish(s, 0, Moment::H);
        });
    }

    // --- do as it does -----------------------------------------------------------------------------

    struct Move
    {
        uint32 Wanted;                  // what the person has to do
        Emote Shown;
        char const* Says;
    };
    Move const kMoves[] =
    {
        { TEXT_EMOTE_BOW,    EMOTE_ONESHOT_BOW,     "Bow. So. To the grass, if nobody else there is." },
        { TEXT_EMOTE_SALUTE, EMOTE_ONESHOT_SALUTE,  "Salute. Yes. Long ago dead, the general is. Salute, you still do." },
        { TEXT_EMOTE_KNEEL,  EMOTE_ONESHOT_KNEEL,   "Kneel. Hurts the knees, it does. The point, that is." },
        { TEXT_EMOTE_ROAR,   EMOTE_ONESHOT_ROAR,    "Roar! From the belly. Hmm! Upset the birds, you must." },
        { TEXT_EMOTE_FLEX,   EMOTE_ONESHOT_FLEX,    "Flex. Small, am I? Judge me by my size, do you?" },
        { TEXT_EMOTE_CHEER,  EMOTE_ONESHOT_CHEER,   "Cheer. For nothing. Hardest of all, this is." },
        { TEXT_EMOTE_WAVE,   EMOTE_ONESHOT_WAVE,    "Wave. To whom? Hmm. Know that, you do not." },
    };

    void MasterShows(Scene& scene)
    {
        Enter(scene, Phase::Play);
        After(scene, 500, [](Scene& s)
        {
            Move const& move = kMoves[s.Place];
            Gesture(s, 0, move.Shown);
            if (Player* person = PersonOf(s))
                Speak(BotOf(s, 0), person, move.Says, false, false);
            // Speaking comes with a gesture of its own, and this is the one to see.
            Gesture(s, 0, move.Shown);
            s.Flag = true;
            Wait(s, 25, Finishing(0, Moment::E));
        });
    }

    void MasterPicks(Scene& scene)
    {
        uint32 const last = scene.Place;
        while (scene.Place == last)
            scene.Place = urand(0, uint32(std::size(kMoves)) - 1);
        MasterShows(scene);
    }

    void MasterWatched(Scene& scene, uint32 emote)
    {
        bool const right = emote == kMoves[scene.Place].Wanted;
        StopAsking(scene);
        scene.Flag = false;
        if (right && ++scene.Story >= 3)
            return Finish(scene, 0, Moment::F, true);
        if (!right && ++scene.Tries >= 3)
            return Finish(scene, 0, Moment::E);
        Say(scene, 0, right ? Moment::C : Moment::D);
        right ? MasterPicks(scene) : MasterShows(scene);
    }

    // --- to the fire and no further -------------------------------------------------------------------

    enum : uint8 { RACE_TALKING, RACE_LINED_UP, RACE_RUNNING };

    void RaceBegins(Scene& scene)
    {
        Player* person = PersonOf(scene);
        if (!person)
            return WalkOff(scene);
        Enter(scene, Phase::Play);
        float x = 0.0f, y = 0.0f, z = 0.0f;
        switch (PveManager::FindSceneSpot(person, 65.0f, person->GetOrientation(), x, y, z))
        {
            case PveManager::SceneLanding::Done:
                break;
            case PveManager::SceneLanding::Retry:
                if (++scene.Tries < 20)
                    return After(scene, 500, RaceBegins);
                [[fallthrough]];
            default:
                return Finish(scene, 0, Moment::Leave);
        }
        scene.Goal = WorldLocation(person->GetMapId(), x, y, z);
        if (s_cfg.CampfireObject)
            person->SummonGameObject(s_cfg.CampfireObject, x, y, z, 0.0f, QuaternionData(), 90s, GO_SUMMON_TIMED_DESPAWN);
        HoldHere(scene, 0, false, ObjectGuid::Empty);
        Say(scene, 0, Moment::C);
        After(scene, 0, [](Scene& s)
        {
            if (Player* runner = PersonOf(s))
                runner->GetPosition(s.X, s.Y, s.Z);
            s.Story = RACE_LINED_UP;
        });
        Say(scene, 0, Moment::D);
        After(scene, 0, [](Scene& s)
        {
            Player* runner = PersonOf(s);
            char const* line = Tales::PickLine(Tale::Race, Moment::E);
            if (!runner || !line)
                return WalkOff(s);
            s.Story = RACE_RUNNING;
            Speak(BotOf(s, 0), runner, line, false, true);
            // Little legs.
            After(s, 900, [](Scene& t) { RunTo(t, 0, t.Goal); });
            Wait(s, 45, Finishing(0, Moment::G));
        });
    }

    void TickRace(Scene& scene, Player* person, Player* bot)
    {
        if (scene.Story == RACE_LINED_UP && person->GetExactDist2d(scene.X, scene.Y) > 8.0f)
        {
            Close(scene);
            return Finish(scene, 0, Moment::H);
        }
        if (scene.Story != RACE_RUNNING || scene.Now != Phase::Ask)
            return;
        if (bot->IsMounted())
            bot->RemoveAurasByType(SPELL_AURA_MOUNTED);
        bool const cheated = person->IsMounted();
        bool const won = person->GetExactDist2d(scene.Goal) < 6.0f;
        if (!cheated && !won && bot->GetExactDist2d(scene.Goal) > 4.0f)
            return;
        Close(scene);
        HoldHere(scene, 0, false, scene.Person);
        Finish(scene, 0, cheated ? Moment::Refuse : won ? Moment::F : Moment::G, won && !cheated);
    }

    // --- the favour ---------------------------------------------------------------------------------------

    bool FamilyOffers(Scene& scene);            // custom_tales_adventures_family.inl

    void FavourDone(Scene& scene)
    {
        TurnPage(scene);
        Close(scene);
        Gesture(scene, 1, EMOTE_ONESHOT_APPLAUD);
        Gesture(scene, 2, EMOTE_ONESHOT_CRY);
        scene.Watching = true;
        Say(scene, 0, Moment::G);
        Pay(scene);
        // Somebody who talks like that could be useful.
        After(scene, 1500, [](Scene& s)
        {
            if (!FamilyOffers(s))
                After(s, 300, [](Scene& t) { WalkOff(t); });
        });
    }

    void FavourRefused(Scene& scene)
    {
        TurnPage(scene);
        Player* person = PersonOf(scene);
        if (person && person->IsAlive() && MayAttack(person, BotOf(scene, 1)))
            return StartFight(scene, person, 0, Moment::Attack, 0);
        Finish(scene, 0, Moment::H);
    }

    void PlayFavour(Scene& scene)
    {
        if (!scene.Story)
        {
            Say(scene, 0, Moment::A);
            Say(scene, 0, Moment::B);
            return Ask(scene, 40, [](Scene& s)
            {
                TurnPage(s);
                Finish(s, 0, Moment::C, true);
            }, Finishing(0, Moment::D), Finishing(0, Moment::Leave));
        }
        Say(scene, 0, Moment::E);
        Say(scene, 0, Moment::F);
        // Anything said out loud will do. A nod will too: it is a quiet cat.
        Ask(scene, 60, FavourDone, FavourRefused, FavourRefused);
    }

    // --- the gentleman ----------------------------------------------------------------------------------------

    void PlayGentleman(Scene& scene, Player* person)
    {
        auto const noted = [](Moment moment)
        {
            return [moment](Scene& s)
            {
                TurnPage(s);
                Finish(s, 0, moment);
            };
        };
        switch (scene.Story)
        {
            case 0:
                // Somebody they really killed, if the realm remembers one.
                scene.Other.clear();
                for (Deed const& deed : g_deeds)
                    if (scene.Other.empty() && deed.KillerGuid == person->GetGUID())
                        scene.Other = deed.Victim;
                Say(scene, 0, Moment::A);
                Say(scene, 0, scene.Other.empty() ? Moment::C : Moment::B);
                return Ask(scene, 40, noted(Moment::D), noted(Moment::E), noted(Moment::Leave));
            case 1:
                Say(scene, 0, Moment::F);
                return Ask(scene, 40, noted(Moment::G), noted(Moment::H), noted(Moment::Leave));
            default:
                TurnPage(scene);
                Close(scene);
                Say(scene, 0, Moment::First);
                After(scene, 5000, [](Scene&) { });        // and a pause, queued so that the last line comes before it goes
                Say(scene, 0, Moment::Farewell);
                // No smoke and no noise. It just is not there.
                After(scene, 2500, [](Scene& s)
                {
                    Hide(s, 0, true);
                    if (Player* who = PersonOf(s))
                        WriteTo(s, PurseFor(who));
                    End(s, true, "there is nobody there");
                });
                return;
        }
    }

    // --- all of them ---------------------------------------------------------------------------------------------

    void PlayPicture(Scene& scene)
    {
        Player* person = PersonOf(scene);
        if (!person)
            return WalkOff(scene);
        switch (scene.What)
        {
            case Tale::Crate:
                Say(scene, 0, Moment::A);
                Say(scene, 0, Moment::B);
                return CrateAsks(scene);

            case Tale::Kingpin:
                Say(scene, 0, Moment::A);
                Say(scene, 0, Moment::B);
                After(scene, 0, [](Scene& s)
                {
                    Gesture(s, 0, EMOTE_ONESHOT_POINT);
                    Gesture(s, 1, EMOTE_ONESHOT_ROAR);
                });
                return KingpinWaits(scene);

            case Tale::Standoff:
                Say(scene, 0, Moment::A);
                Say(scene, 1, Moment::B);
                Say(scene, 2, Moment::C);
                Say(scene, 0, Moment::D);
                return Ask(scene, 60, StandoffFires, StandoffLowers, [](Scene& s)
                {
                    Say(s, 2, Moment::Leave);       // it had been coming on for two days
                    After(s, 0, StandoffFires);
                });

            case Tale::Quickdraw:
                Say(scene, 0, Moment::A);
                Say(scene, 0, Moment::B);
                return Ask(scene, 40, QuickdrawBegins, Finishing(0, Moment::Refuse), Finishing(0, Moment::Leave));

            case Tale::Wiseguys:
                for (size_t i = 0; i < scene.Cast.size(); ++i)
                    Pose(scene, i, UNIT_STAND_STATE_SIT);
                Say(scene, 0, Moment::A);
                After(scene, 0, [](Scene& s) { WiseguysLaugh(s, 1); });
                return Ask(scene, 30, Finishing(0, Moment::Refuse), Finishing(0, Moment::Refuse), Finishing(0, Moment::Refuse));

            case Tale::Father:
                Say(scene, 0, Moment::A);
                Say(scene, 0, Moment::B);
                return FatherWaits(scene);

            case Tale::Protector:
                Puff(scene, 0, Kit::Lightning);
                Hide(scene, 0, false);
                Pose(scene, 0, UNIT_STAND_STATE_KNEEL);
                After(scene, 1800, [](Scene& s)
                {
                    Pose(s, 0, UNIT_STAND_STATE_STAND);
                    Say(s, 0, Moment::A);
                    Say(s, 0, Moment::B);
                    After(s, 0, ProtectorRuns);
                });
                return;

            case Tale::Flesh:
                Say(scene, 0, Moment::A);
                Say(scene, 0, Moment::B);
                return Ask(scene, 40, [](Scene& s)
                {
                    Player* foe = PersonOf(s);
                    if (!foe || !foe->IsAlive())
                        return WalkOff(s);
                    StartFight(s, foe, 0, Moment::Accept, 0);
                }, Finishing(0, Moment::Refuse), Finishing(0, Moment::Leave));

            case Tale::Agents:
                return AgentsAsk(scene);

            case Tale::Trophy:
                return PlayTrophy(scene);

            case Tale::Sisters:
                SistersHide(scene, false);
                Say(scene, 0, Moment::A);
                Say(scene, 1, Moment::B);
                return SistersAsk(scene);

            case Tale::Wits:
                Say(scene, 0, Moment::A);
                Say(scene, 0, Moment::B);
                Say(scene, 0, Moment::C);
                return WitsWaits(scene);

            case Tale::Pills:
                Say(scene, 0, Moment::A);
                Say(scene, 0, Moment::B);
                Say(scene, 0, Moment::C);
                return PillsWait(scene);

            case Tale::Master:
                Say(scene, 0, Moment::A);
                Say(scene, 0, Moment::B);
                scene.Tries = 0;
                return Ask(scene, 40, MasterPicks, Finishing(0, Moment::Refuse), Finishing(0, Moment::Leave));

            case Tale::Race:
                Say(scene, 0, Moment::A);
                Say(scene, 0, Moment::B);
                scene.Tries = 0;
                return Ask(scene, 40, RaceBegins, Finishing(0, Moment::Leave), Finishing(0, Moment::Leave));

            case Tale::Favour:
                return PlayFavour(scene);

            case Tale::Gentleman:
                return PlayGentleman(scene, person);

            default:
                return WalkOff(scene);
        }
    }

    // Every quarter of a second while one is being played: who stands where.
    void TickPicture(Scene& scene, Player* person)
    {
        Player* bot = BotOf(scene, 0);
        if (scene.Watching || !bot || !bot->IsAlive() || !person->IsAlive() || bot->GetMap() != person->GetMap())
            return;
        switch (scene.What)
        {
            case Tale::Standoff:
                // Somebody has walked into the middle of it.
                if (scene.Now == Phase::Ask && person->GetExactDist2d(scene.X, scene.Y) < 2.8f)
                    StandoffLowers(scene);
                break;
            case Tale::Protector:
                if (scene.Now == Phase::Ask && scene.Story == 1 && person->GetExactDist2d(scene.Goal) < 12.0f)
                    ProtectorWasRight(scene, person);
                break;
            case Tale::Sisters:
                if (scene.Now == Phase::Ask && scene.Story < 2 && person->GetExactDist2d(scene.X, scene.Y) < 9.0f)
                    SistersMove(scene, person);
                break;
            case Tale::Race:
                TickRace(scene, person, bot);
                break;
            default:
                break;
        }
    }

    // What a yes, a no or a threat does not cover. True when that was the answer.
    bool PictureAnswered(Scene& scene, Player* person, size_t who, bool threat, uint32 emote, std::string const& said)
    {
        if (scene.Watching || threat || person->GetGUID() != scene.Person || (scene.Now != Phase::Play && scene.Now != Phase::Ask))
            return false;

        std::vector<std::string> const words = Words(said);
        auto const says = [&words](std::initializer_list<char const*> wanted)
        {
            return std::any_of(words.begin(), words.end(), [&wanted](std::string const& word)
            {
                return std::any_of(wanted.begin(), wanted.end(), [&word](char const* one) { return word == one; });
            });
        };
        auto const does = [emote](std::initializer_list<uint32> wanted)
        {
            return emote && std::find(wanted.begin(), wanted.end(), emote) != wanted.end();
        };
        bool const greets = does({ TEXT_EMOTE_WAVE, TEXT_EMOTE_HELLO, TEXT_EMOTE_GREET, TEXT_EMOTE_HAIL, TEXT_EMOTE_WELCOME, TEXT_EMOTE_BOW }) ||
            says({ "hello", "hi", "hey", "hiya", "hullo", "greetings", "howdy", "sup" });
        bool const laughs = does({ TEXT_EMOTE_LAUGH, TEXT_EMOTE_CHUCKLE, TEXT_EMOTE_GIGGLE, TEXT_EMOTE_GUFFAW, TEXT_EMOTE_ROFL,
            TEXT_EMOTE_CACKLE, TEXT_EMOTE_SNICKER }) || says({ "lol", "lmao", "rofl", "haha", "hahaha", "ha", "hah", "heh", "funny" });
        bool const asked = scene.Now == Phase::Ask;

        switch (scene.What)
        {
            case Tale::Crate:           // "somebody in charge has to say that it's OVER"
                if (!scene.Story && says({ "over", "ended", "finished" }))
                    return CrateOpens(scene), true;
                break;
            case Tale::Kingpin:         // "Say HELLO to my little friend"
                if (greets)
                    return KingpinGreeted(scene), true;
                break;
            case Tale::Standoff:
                if (asked && (says({ "draw", "bang", "fire", "shoot" }) || does({ TEXT_EMOTE_OPENFIRE, TEXT_EMOTE_READY })))
                    return StandoffFires(scene), true;
                if (asked && says({ "stop", "enough", "peace", "friends", "sit" }))
                    return StandoffLowers(scene), true;
                break;
            case Tale::Quickdraw:
                if (scene.Story == QUICKDRAW_TALKING)
                    break;
                if (does({ TEXT_EMOTE_POINT, TEXT_EMOTE_READY, TEXT_EMOTE_OPENFIRE, TEXT_EMOTE_ATTACKMYTARGET }) || says({ "bang", "draw", "fire" }))
                    QuickdrawFired(scene, person);
                return true;
            case Tale::Wiseguys:
                if (asked && laughs)
                    return WiseguysLaughedAt(scene), true;
                break;
            case Tale::Agents:
                if (asked && greets && (who == 2 || !said.empty()))
                    return AgentsGasAnswers(scene), true;
                break;
            case Tale::Wits:
                if (!asked)
                    break;
                if (says({ "both", "neither", "switch", "swap", "poison", "poisoned" }))
                    return Close(scene), Finish(scene, 0, Moment::G, true), true;
                if (says({ "left", "right", "yours", "mine" }))
                    return WitsChosen(scene), true;
                break;
            case Tale::Pills:
                if (asked && says({ "red" }))
                    return PillsRed(scene), true;
                if (asked && says({ "blue" }))
                    return PillsBlue(scene), true;
                break;
            case Tale::Master:
                if (!scene.Flag || !asked)
                    break;
                if (emote)
                    MasterWatched(scene, emote);
                return true;
            case Tale::Favour:          // something kind about the cat
                if (scene.Story == 1 && asked && (does({ TEXT_EMOTE_KISS, TEXT_EMOTE_CURTSEY, TEXT_EMOTE_CLAP, TEXT_EMOTE_APPLAUD }) ||
                    (!words.empty() && !says({ "no", "nope", "nah", "never" }))))
                    return FavourDone(scene), true;
                break;
            default:
                break;
        }
        // It is waiting for something else.
        return asked && !scene.OnYes && !scene.OnNo;
    }

    // A fight is starting: off with whatever would be in the way of one.
    void PictureFight(Scene& scene)
    {
        switch (scene.What)
        {
            case Tale::Crate:
                if (!scene.Story)
                    Puff(scene, 0, Kit::Smoke);
                Wear(scene, 0, Face::Commando);
                break;
            case Tale::Protector:
                Puff(scene, 0, Kit::Lightning);
                Wear(scene, 0, Face::Metal, 0.45f);
                break;
            case Tale::Sisters:
                // They were never children.
                for (size_t i = 0; i < scene.Cast.size(); ++i)
                    Wear(scene, i, Face::Banshee);
                break;
            case Tale::Flesh:
                scene.Cast[0].SaidMid = scene.Cast[0].SaidLow = true;
                break;
            default:
                break;
        }
    }

    // One of them died of the person.
    void PictureDeath(Scene& scene, size_t who)
    {
        Player* person = PersonOf(scene);
        if (!person)
            return;
        if (scene.What == Tale::Trophy && who == 3)
            TrophyOver(scene, false);
        else if (scene.What == Tale::Gentleman)
        {
            TurnPage(scene);
            Post(scene.What, Moment::YouWon, person, scene.Cast[0].Guid, scene.Cast[0].Name, scene.Testing, 0);
        }
    }

    // How near one comes, 0 for the usual.
    float PictureNear(Scene const& scene, size_t who)
    {
        switch (scene.What)
        {
            case Tale::Quickdraw:   return 13.0f;
            case Tale::Agents:      return who == 2 ? 12.0f : 6.0f + float(who);
            case Tale::Kingpin:     return who ? 5.0f : 6.0f;
            case Tale::Trophy:      return who == 3 ? 18.0f : 7.0f + 1.5f * float(who);
            case Tale::Wits:
            case Tale::Master:      return 5.0f;
            case Tale::Gentleman:   return 10.0f;
            case Tale::Favour:      return who ? 9.0f : 6.0f;
            default:                return 0.0f;
        }
    }

    // False when the picture has no places of its own.
    bool PicturePlaces(Scene& scene, float facing)
    {
        size_t const count = scene.Cast.size();
        switch (scene.What)
        {
            case Tale::Standoff:
            case Tale::Wiseguys:
                for (size_t i = 0; i < count; ++i)
                {
                    float const gap = scene.What == Tale::Standoff ? 5.0f : 1.8f;
                    float const around = facing + 2.0f * float(M_PI) * (float(i) + 0.5f) / float(count);
                    StandAt(scene, i, scene.X + gap * std::cos(around), scene.Y + gap * std::sin(around),
                        scene.What == Tale::Standoff ? scene.Cast[(i + 1) % count].Guid : ObjectGuid::Empty);
                }
                return true;
            case Tale::Sisters:
                for (size_t i = 0; i < count; ++i)
                {
                    float const side = facing + (i ? -1.0f : 1.0f) * float(M_PI) / 2.0f;
                    StandAt(scene, i, scene.X + 0.55f * std::cos(side), scene.Y + 0.55f * std::sin(side), scene.Person);
                }
                return true;
            case Tale::Gentleman:       // at the head of it
                StandAt(scene, 0, scene.X - 1.8f * std::cos(facing), scene.Y - 1.8f * std::sin(facing), scene.Person);
                return true;
            default:
                return false;
        }
    }
