// "My wagon's lost a wheel, just north of here!" Included by custom_tales.cpp.
//
// Somebody runs up and asks for help, and runs ahead to show the way. Two times out of
// three there is nobody under that wagon, and there are more of them behind it. The third
// time there is.
//
// Nothing tells the two apart but what it says: the one who is lying forgets what it said
// before. Whoever says so, doubts it or hits it on the road has it alone, with its friends
// a minute's run away. Whoever does that to an honest one has killed somebody who only
// wanted help, and somebody else is still under there. That one writes, and then it comes.
//
//   cast 0  who fetches them, and only does the running
//   cast 1  who is under the wagon
//   cast 2+ who is behind it (nobody, when it is honest)
//
// scene.Goal is the wagon; scene.X, Y and Z are the same, for StandAt.

    enum : uint8
    {
        WAGON_ASKING,                   // and everybody else is on their way to their places
        WAGON_WALKING,
        WAGON_RESTING,                  // a stitch
        WAGON_LIFTING,                  // honest: on three
        WAGON_SPRUNG,                   // or not
        WAGON_OVER,
    };

    uint8 g_wagonForced = 0;            // a test: 1 a trap, 2 honest

    bool WagonIsTrap()
    {
        return g_wagonForced ? g_wagonForced == 1 : roll_chance_i(int32(s_cfg.WagonTrapChance));
    }

    // Somebody honest has other words for the same thing.
    Moment WagonMoment(Scene const& scene, Moment moment)
    {
        if (scene.What != Tale::Wagon || scene.Trap)
            return moment;
        switch (moment)
        {
            case Moment::Struck:
            case Moment::Attack:
            case Moment::Robbed: return Moment::Wounded;
            case Moment::Slain:  return Moment::Wronged;
            case Moment::Kills:  return Moment::Sorrow;
            case Moment::Chase:  return Moment::Ditched;
            default:             return moment;
        }
    }

    uint32 WagonPrice(Player const* person)
    {
        return std::max<uint32>(SILVER, PurseFor(person));
    }

    // Who it says is under there, and which way; and who it says it is the next time.
    void WagonWords(Scene const& scene, std::string& text)
    {
        if (scene.What != Tale::Wagon || text.find('{') == std::string::npos)
            return;
        Player const* kin = BotOf(scene, 1);
        bool const sister = kin && kin->GetGender() == GENDER_FEMALE;
        Put(text, "{kin}", sister ? "sister" : "brother");
        Put(text, "{slip}", sister ? "brother" : "sister");
        Put(text, "{he}", sister ? "she" : "he");
        Put(text, "{him}", sister ? "her" : "him");
        if (Player const* person = PersonOf(scene))
        {
            Put(text, "{wind}", Wind(person, scene.Goal));
            Put(text, "{purse}", Money(WagonPrice(person)));
        }
    }

    // --- where it is -----------------------------------------------------------

    // Level ground in the open, with room for a wagon, and nobody living on it.
    // Within so many yards of a town where nobody may lift a hand. A fight is not to be had there, nor
    // one that is a step away from ending at the gate.
    bool IsByShelter(Map const* map, float x, float y, float z, float yards)
    {
        if (PveManager::IsSheltered(map, x, y, z))
            return true;
        for (uint8 i = 0; i < 8; ++i)
        {
            float const around = float(M_PI) / 4.0f * float(i);
            for (float const out : { yards * 0.5f, yards })
                if (PveManager::IsSheltered(map, x + out * std::cos(around), y + out * std::sin(around), z))
                    return true;
        }
        return false;
    }

    bool IsRoomForWagon(Player* person, float x, float y, float z)
    {
        if (IsByShelter(person->GetMap(), x, y, z, 45.0f))
            return false;

        for (uint8 i = 0; i < 6; ++i)
        {
            float const around = float(M_PI) / 3.0f * float(i);
            float const px = x + 4.5f * std::cos(around), py = y + 4.5f * std::sin(around);
            float pz = z + 1.0f;
            person->UpdateAllowedPositionZ(px, py, pz);
            if (std::fabs(pz - z) > 1.6f || person->GetMap()->IsInWater(PHASEMASK_NORMAL, px, py, pz))
                return false;
        }

        PositionFullTerrainStatus ground;
        person->GetMap()->GetFullTerrainStatusForPosition(PHASEMASK_NORMAL, x, y, z + 1.0f, ground, MAP_ALL_LIQUIDS, DEFAULT_COLLISION_HEIGHT);
        if (!ground.outdoors)
            return false;

        for (auto const& reference : person->GetMap()->GetPlayers())
            if (Player* other = reference.GetSource(); other && IsPerson(other) && other->GetExactDist2d(x, y) < 60.0f)
                return false;

        for (auto const& [spawnId, data] : sObjectMgr->GetAllCreatureData())
        {
            if (data.mapId != person->GetMapId() || !(data.phaseMask & PHASEMASK_NORMAL))
                continue;
            float const yards = data.spawnPoint.GetExactDist2d(x, y);
            if (yards > 45.0f)
                continue;
            CreatureTemplate const* proto = sObjectMgr->GetCreatureTemplate(data.id);
            // Not in the middle of a town, and not in a wolf's den.
            if (proto && proto->type != CREATURE_TYPE_CRITTER && (proto->npcflag || yards < 16.0f))
                return false;
        }
        return true;
    }

    // Everybody but the one who runs for help.
    void WagonPlaces(Scene& scene, Player* person)
    {
        float const facing = scene.Goal.GetAbsoluteAngle(person);
        for (size_t i = 1; i < scene.Cast.size(); ++i)
        {
            float const around = i == 1 ? facing + 0.6f : facing + float(M_PI) + (i == 2 ? 0.35f : -0.35f);
            float const gap = i == 1 ? 4.8f : 11.0f;
            StandAt(scene, i, scene.X + gap * std::cos(around), scene.Y + gap * std::sin(around), ObjectGuid::Empty, false);
        }
    }

    void WagonLands(Scene& scene)
    {
        scene.Other = scene.Cast[0].Name;
        for (size_t i = 1; i < scene.Cast.size(); ++i)
        {
            HoldHere(scene, i, false, ObjectGuid::Empty);
            if (i >= 2)
                Hide(scene, i, true);
        }
    }

    // While the first of them is on the way to the person. Again when they have
    // wandered off, or nearly into it.
    void WagonAims(Scene& scene, Player* person)
    {
        uint32 const now = Now();
        Player* kin = BotOf(scene, 1);
        if (now < scene.NextAim || !kin || kin->GetMap() != person->GetMap())
            return;
        scene.NextAim = now + 1000;
        if (scene.SpotFound)
        {
            float const yards = person->GetExactDist2d(scene.Goal);
            if (yards > 70.0f && yards < 200.0f)
                return;
            scene.SpotFound = false;
        }

        float const yards = 130.0f - 6.0f * float(scene.Tries % 5);
        float const angle = person->GetAbsoluteAngle(kin) + (scene.Tries ? frand(-2.5f, 2.5f) : 0.0f);
        float x = 0.0f, y = 0.0f, z = 0.0f;
        PveManager::SceneLanding const found = PveManager::FindSceneSpot(person, yards, angle, x, y, z, false);
        if (found == PveManager::SceneLanding::Retry)
            return;
        if (found != PveManager::SceneLanding::Done || !IsRoomForWagon(person, x, y, z))
        {
            if (++scene.Tries > 25)
                End(scene, true, "no room for a wagon");
            return;
        }
        scene.SpotFound = true;
        TC_LOG_INFO("scripts.tales", "Tale {} ({}): the wagon is {:.0f} yards away at {:.1f} {:.1f} {:.1f}, {}.", scene.Id, Tales::KeyOf(scene.What),
            person->GetExactDist2d(x, y), x, y, z, scene.Trap ? "a trap" : "and honest");
        scene.Goal = WorldLocation(person->GetMapId(), x, y, z, frand(0.0f, 6.28f));
        scene.X = x, scene.Y = y, scene.Z = z;
        WagonPlaces(scene, person);
    }

    // --- the walk ----------------------------------------------------------------

    void WagonLeads(Scene& scene)
    {
        Player* person = PersonOf(scene);
        if (!person)
            return;
        float const around = scene.Goal.GetAbsoluteAngle(person) - 0.7f;
        StandAt(scene, 0, scene.X + 6.5f * std::cos(around), scene.Y + 6.5f * std::sin(around), scene.Cast[1].Guid, false);
    }

    void WagonSetsOff(Scene& scene)
    {
        Player* person = PersonOf(scene);
        if (!person)
            return WalkOff(scene);
        if (s_cfg.WagonObject)
            person->SummonGameObject(s_cfg.WagonObject, scene.Goal, QuaternionData::fromEulerAnglesZYX(scene.Goal.GetOrientation(), 0.0f, 0.0f),
                360s, GO_SUMMON_TIMED_DESPAWN);
        scene.Yards = std::max(1.0f, person->GetExactDist2d(scene.Goal));
        scene.Stage = WAGON_WALKING;
        Say(scene, 0, Moment::Accept);
        WagonLeads(scene);
        Wait(scene, 240, Finishing(0, Moment::Ditched));
    }

    void PlayWagon(Scene& scene)
    {
        Gesture(scene, 0, EMOTE_ONESHOT_BEG);
        Say(scene, 0, StoryMoment(scene.Story));
        Ask(scene, 40, WagonSetsOff, Finishing(0, Moment::Refuse), Finishing(0, Moment::Leave));
    }

    Moment WagonTold(Scene const& scene, Moment first)
    {
        return Moment(uint8(first) + std::min<uint8>(scene.Story, 2));
    }

    // --- nobody is under it --------------------------------------------------------

    void WagonRuns(Scene& scene, size_t who, Moment moment)
    {
        scene.Stage = WAGON_OVER;
        Finish(scene, who, moment, false, true);
    }

    // What they took off the last one.
    void WagonPurse(Scene& scene)
    {
        if (scene.Found)
            return;             // there was only the one
        scene.Found = true;
        After(scene, 200, [](Scene& s)
        {
            Player* person = PersonOf(s);
            if (!person)
                return;
            Give(person, 2 * WagonPrice(person));
            TC_LOG_INFO("scripts.tales", "Tale {} ({}): {} has the purse, {}.", s.Id, Tales::KeyOf(s.What), person->GetName(), Money(2 * WagonPrice(person)));
        });
    }

    // Caught out on the road. consent: they want this fight, War Mode or not.
    void WagonCaught(Scene& scene, bool consent)
    {
        StopAsking(scene);
        scene.Watching = true;
        HoldHere(scene, 0, false, scene.Person);
        Say(scene, 0, Moment::Accused);
        After(scene, 300, [consent](Scene& s)
        {
            Player* person = PersonOf(s);
            if (person && person->IsAlive() && (consent || MayAttack(person, BotOf(s, 0))))
                return StartFight(s, person, 0, Moment::Attack, 0);
            s.Stage = WAGON_OVER;
            Say(s, 0, Moment::Bolt);
            WagonPurse(s);
            After(s, 200, [](Scene& t) { WalkOff(t, true); });
        });
    }

    void WagonDemands(Scene& scene)
    {
        Say(scene, 1, Moment::Demand);
        auto const nerve = [](Scene& s) { WagonRuns(s, 1, Moment::Nerve); };
        Ask(scene, 35, [](Scene& s)
        {
            Player* person = PersonOf(s);
            if (!person)
                return WalkOff(s);
            uint32 const price = WagonPrice(person);
            if (!person->HasEnoughMoney(price))
            {
                Give(person, std::max<uint32>(1, price / 10));
                return WagonRuns(s, 1, Moment::Broke);
            }
            person->ModifyMoney(-int32(price));
            TC_LOG_INFO("scripts.tales", "Tale {} ({}): {} pays them {}.", s.Id, Tales::KeyOf(s.What), person->GetName(), Money(price));
            WagonRuns(s, 1, Moment::Paid);
        }, nerve, nerve);
    }

    void WagonSprings(Scene& scene, Player* person)
    {
        StopAsking(scene);
        scene.Stage = WAGON_SPRUNG;
        // Behind them, while they are looking at the wagon.
        for (size_t i = 2; i < scene.Cast.size(); ++i)
        {
            float x = 0.0f, y = 0.0f, z = 0.0f;
            if (scene.Cast[i].Here() && BesideThem(person, 20.0f, float(M_PI) + (i == 2 ? 0.45f : -0.45f), x, y, z))
                Appear(scene, i, x, y, z);
        }
        HoldHere(scene, 0, true, scene.Person);
        HoldHere(scene, 1, false, scene.Person);
        After(scene, 700, [](Scene& s)
        {
            Pose(s, 1, UNIT_STAND_STATE_STAND);
            for (size_t i = 2; i < s.Cast.size(); ++i)
                if (s.Cast[i].Here())
                {
                    Hide(s, i, false);
                    StandNear(s, i, 8.0f);
                }
        });
        Say(scene, 1, Moment::Sprung);
        Say(scene, 0, Moment::Sorry);
        After(scene, 100, [](Scene& s)
        {
            Player* them = PersonOf(s);
            if (them && them->IsAlive() && MayAttack(them, BotOf(s, 1)))
                return StartFight(s, them, 0, Moment::Robbed, 1);
            WagonDemands(s);
        });
    }

    // --- somebody is -----------------------------------------------------------------

    void WagonLifted(Scene& scene, bool helped)
    {
        scene.Stage = WAGON_LIFTING;
        Close(scene);
        Say(scene, 0, helped ? Moment::Heave : Moment::Alone);
        After(scene, 900, [](Scene& s)
        {
            s.Stage = WAGON_OVER;
            Pose(s, 1, UNIT_STAND_STATE_STAND);
            HoldHere(s, 1, false, s.Person);
        });
        if (!helped)
        {
            Remember(scene, 0, Last::Met);
            return GoAway(scene, 1500);
        }
        Remember(scene, 0, Last::Helped);
        Remember(scene, 1, Last::Helped);
        After(scene, 600, nullptr);
        Say(scene, 1, Moment::Freed);
        Player const* one = BotOf(scene, 0);
        Player const* other = BotOf(scene, 1);
        if (one && other && one->GetRace() != other->GetRace())
            Say(scene, 0, Moment::Adopted);
        Say(scene, 0, Moment::Spared);
        Pay(scene);
        GoAway(scene);
    }

    // Accused, and it was telling the truth.
    void WagonHurt(Scene& scene)
    {
        if (scene.Accused)
            return WagonRuns(scene, 0, Moment::Ditched);
        scene.Accused = true;
        Say(scene, 0, Moment::Innocent);
    }

    // Somebody is dead who had only asked for help.
    void WagonBereaves(Scene& scene, Player* person)
    {
        Actor const& kin = scene.Cast[1];
        Bond& bond = BondOf(person, kin.Guid);
        ++bond.Met;
        bond.Hate += 8;
        bond.Outcome = Last::Bereaved;
        bond.How = scene.Cast[0].Name;
        bond.ZoneId = person->GetZoneId();
        bond.At = GameTime::GetGameTime();
        SaveBond(bond, scene.Testing);
        TC_LOG_INFO("scripts.tales", "Tale {} ({}): {} will remember {}.", scene.Id, Tales::KeyOf(scene.What), kin.Name, scene.PersonName);

        Player* bot = BotOf(scene, 1);
        if (bot && bot->GetMap() == person->GetMap() && bot->GetDistance(person) < 60.0f)
        {
            Say(scene, 1, Moment::Bereft);
            return GoAway(scene, 1200);
        }
        // Nobody has told it yet.
        Post(Tale::Wagon, Moment::Letter, person, kin.Guid, kin.Name, scene.Testing, 0, scene.Cast[0].Name);
        GoAway(scene, 2500);
    }

    // --- every quarter of a second ------------------------------------------------------

    void WagonReached(Scene& scene, Player* person)
    {
        if (scene.Trap)
            return WagonSprings(scene, person);
        StopAsking(scene);
        scene.Stage = WAGON_LIFTING;
        HoldHere(scene, 0, false, scene.Cast[1].Guid);
        Gesture(scene, 0, EMOTE_ONESHOT_POINT);
        Say(scene, 0, Moment::Lift);
        Ask(scene, 45, [](Scene& s) { WagonLifted(s, true); }, [](Scene& s) { WagonLifted(s, false); }, [](Scene& s) { WagonLifted(s, false); });
    }

    void TickWagon(Scene& scene, Player* person)
    {
        Player* lead = BotOf(scene, 0);
        Player* kin = BotOf(scene, 1);
        if (!lead || !lead->IsAlive() || scene.Stage >= WAGON_SPRUNG)
            return;
        if (!kin || !kin->IsAlive())
            return End(scene, true, "nobody is at the wagon");
        if (!kin->IsInCombat() && !kin->isMoving() && Arrived(scene, 1))
            Pose(scene, 1, UNIT_STAND_STATE_DEAD);
        if (scene.Stage != WAGON_WALKING || scene.Now != Phase::Ask)
            return;

        uint32 const now = Now();
        float const left = lead->GetExactDist2d(scene.Goal);
        float const theirs = person->GetExactDist2d(scene.Goal);
        bool const quiet = scene.Beats.empty() && now >= scene.Cursor;

        if (theirs < 16.0f && left < 14.0f && person->IsAlive() && !person->IsInCombat() && !lead->IsInCombat() && Arrived(scene, 1))
            return WagonReached(scene, person);

        if (!scene.Called && theirs < 42.0f)
        {
            scene.Called = true;
            Say(scene, 1, Moment::Calls);
        }

        // It does not run off without them.
        float const apart = lead->GetDistance(person);
        if (!scene.WaitSince)
        {
            if (apart > 24.0f && theirs > left + 8.0f && !lead->IsInCombat())
            {
                scene.WaitSince = now;
                scene.NextTarget = now;
                HoldHere(scene, 0, false, scene.Person);
            }
        }
        else if (apart < 13.0f || theirs < left)
        {
            scene.WaitSince = 0;
            WagonLeads(scene);
        }
        else if (now - scene.WaitSince > 50 * IN_MILLISECONDS)
            return WagonRuns(scene, 0, Moment::Ditched);
        else if (quiet && now >= scene.NextTarget)
        {
            scene.NextTarget = now + 12 * IN_MILLISECONDS;
            Gesture(scene, 0, EMOTE_ONESHOT_POINT);
            Say(scene, 0, Moment::Hurry);
        }
        if (scene.WaitSince || !quiet)
            return;

        // What it talks about on the way.
        float const done = 1.0f - left / scene.Yards;
        if (!scene.Told && done > 0.2f)
        {
            scene.Told = 1;
            Say(scene, 0, WagonTold(scene, scene.Trap ? Moment::Slip : Moment::True));
        }
        else if (scene.Told == 1 && done > 0.55f && left > 25.0f)
        {
            // Long enough to think about it.
            scene.Told = 2;
            scene.Stage = WAGON_RESTING;
            HoldHere(scene, 0, false, scene.Person);
            Say(scene, 0, WagonTold(scene, scene.Trap ? Moment::Worse : Moment::Stitch));
            After(scene, 3500, [](Scene& s)
            {
                if (s.Stage != WAGON_RESTING)
                    return;
                s.Stage = WAGON_WALKING;
                WagonLeads(s);
            });
        }
    }

    // --- what they say to it ---------------------------------------------------------------

    // True when that was the answer.
    bool WagonAnswered(Scene& scene, Player* person, bool threat, bool no, uint32 emote, std::string const& said)
    {
        if (scene.Watching || person->GetGUID() != scene.Person || (scene.Now != Phase::Play && scene.Now != Phase::Ask) || scene.Stage >= WAGON_SPRUNG)
            return false;

        std::vector<std::string> const words = Words(said);
        auto const says = [&words](std::initializer_list<char const*> wanted)
        {
            return std::any_of(words.begin(), words.end(), [&wanted](std::string const& word)
            {
                return std::any_of(wanted.begin(), wanted.end(), [&word](char const* one) { return word == one; });
            });
        };
        bool const walking = scene.Stage == WAGON_WALKING || scene.Stage == WAGON_RESTING;
        bool accuses = threat || says({ "liar", "lie", "lies", "lying", "lied", "trap", "ambush", "trick", "fake", "bandit", "bandits", "robber", "robbers",
            "thief", "thieves", "scam" });
        switch (emote)
        {
            case TEXT_EMOTE_DOUBT:
            case TEXT_EMOTE_SUSPICIOUS:
            case TEXT_EMOTE_EYEBROW:
            case TEXT_EMOTE_RAISE:
            case TEXT_EMOTE_EYE:
            case TEXT_EMOTE_GLARE:
            case TEXT_EMOTE_STARE:
            case TEXT_EMOTE_SCOFF:
                accuses = true;
                break;
            default:
                break;
        }
        // "You said a WHEEL."
        if (walking && scene.Told)
            accuses |= says({ "wheel", "axle", "brother", "sister", "mule", "horse", "turnips", "turnip", "apples", "leg", "arm" });

        if (accuses)
        {
            if (scene.Trap)
                WagonCaught(scene, threat);
            else
                WagonHurt(scene);
            return true;
        }
        if (scene.Stage == WAGON_LIFTING && (emote == TEXT_EMOTE_WORK || emote == TEXT_EMOTE_READY || emote == TEXT_EMOTE_FLEX ||
            says({ "lift", "ready", "heave", "push", "pull", "three" })))
        {
            WagonLifted(scene, true);
            return true;
        }
        if (!walking)
            return false;
        if (no && emote != TEXT_EMOTE_WAVE)
            WagonRuns(scene, 0, Moment::Ditched);
        return true;            // it is not waiting for an answer
    }

    // --- blades, and what comes of them -------------------------------------------------------

    void WagonFight(Scene& scene, Player* person)
    {
        if (scene.What != Tale::Wagon)
            return;
        if (!scene.Trap)
        {
            // It has nothing clever to say about this.
            for (Actor& actor : scene.Cast)
                actor.SaidMid = actor.SaidLow = true;
            return;
        }
        // At the wagon it has done its part. On the road there is only itself.
        bool const sprung = scene.Stage == WAGON_SPRUNG;
        scene.Cast[0].Fights = !sprung;
        if (sprung)
            HoldHere(scene, 0, true, scene.Person);
        scene.Stage = WAGON_SPRUNG;
        // Three against one is a robbery, not a fight: these have seen better days.
        // All in all a little less than the two who come about a blood debt.
        bool const alone = !Hirelings::SharedGroup(person);
        for (size_t i = 0; i < scene.Cast.size(); ++i)
        {
            if (i >= 2)
                Hide(scene, i, false);
            if (!alone)
                continue;
            // At the wagon three of them start at once. That is over in five seconds, unless they hit like two.
            if (sprung && scene.Cast[i].Here())
                EditCast(scene.Cast[i].Guid, [](CastInfo& info) { info.Strength = 60; });
            if (Player* bot = BotOf(scene, i); bot && bot->IsAlive())
                bot->SetHealth(std::min<uint32>(bot->GetHealth(), bot->CountPctFromMaxHealth(i == 1 ? 60 : i ? 40 : 50)));
        }
    }

    void WagonDeath(Scene& scene, size_t who, bool theirs)
    {
        Player* person = PersonOf(scene);
        ClearBeats(scene);
        scene.OnYes = scene.OnNo = scene.OnQuiet = nullptr;
        Say(scene, who, Moment::Slain);
        if (theirs)
            Remember(scene, who, Last::YouWon);
        if (Standing(scene, 0) && scene.Now == Phase::Fight)
            return;

        scene.Stage = WAGON_OVER;
        Enter(scene, Phase::Play);
        scene.Watching = true;
        if (!scene.Trap)
        {
            if (theirs && person && !who && scene.Cast[1].Here())
                return WagonBereaves(scene, person);
            return GoAway(scene, 2500);
        }
        if (theirs && scene.Cast[0].Here())
        {
            MakePeace(scene, scene.Cast[0]);
            HoldHere(scene, 0, true, scene.Person);
            Say(scene, 0, Moment::Surrender);
        }
        if (theirs)
            WagonPurse(scene);
        After(scene, 1200, [](Scene& s) { WalkOff(s, true); });
    }
