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

// The asides: small things bots do by the road, for somebody to walk past. Part
// of custom_tales.cpp, included in the middle of it.
//
// Nobody is asked anything and nothing comes of one. A few bots come down ahead
// of a person, out of sight, play half a minute of something and go on with their
// lives. They are neutral all the while and can be attacked: then it is over, and
// they are fighters like any other bot.
//
// What belongs to one zone alone is in custom_tales_zones.inl, and plays by the
// same rules, except that it may ask something.
//
// An aside is a function that queues what happens (Line, Go, Then) from the spot
// it is played on. Forward is towards the person it was staged for. What is said,
// and by whom, is in custom_tales_lines.cpp: Line(s, 3) is the aside's line 3.

    using Tales::Aside;

    struct Sketch;
    struct ZoneScene;
    using Turn = std::function<void(Sketch&)>;

    struct Sketch
    {
        enum class Stage : uint8 { Landing, Coming, Playing, Leaving, Done };

        uint32 Id = 0;
        Aside What = Aside::Any;
        Stage Now = Stage::Landing;
        uint32 Since = 0;
        uint32 Cursor = 0;
        uint32 OrderAt = 0;
        uint32 AloneSince = 0;
        uint32 Ticked = 0;                      // when it was last looked at
        uint32 Held = 0;                        // how long it has waited for the person
        uint32 Unsaid = 0;                      // lines still to come
        bool Near = false;
        bool Landed = false;
        ObjectGuid Person;
        std::string PersonName;
        std::vector<ObjectGuid> Cast;
        std::vector<std::string> Names;
        std::vector<PveManager::SceneOrder> Orders;
        std::string Other;
        float X = 0.0f, Y = 0.0f, Z = 0.0f, O = 0.0f;
        std::list<std::pair<uint32, Turn>> Beats;
        Turn Hook;                              // four times a second while it is set
        uint8 Step = 0;                         // the hook's own
        uint32 StepAt = 0;
        std::vector<ObjectGuid> Things;
        ObjectGuid Animal;

        // One that belongs to the zone (custom_tales_zones.inl).
        ZoneScene const* Script = nullptr;
        std::array<ObjectGuid, 6> Beasts;
        std::array<bool, 4> Led{};              // told where to look: it is left alone
        uint32 Sky = 0;                         // an Atmosphere::Owner
        bool Ghosts = false;
        size_t AskedAt = 0;
        uint32 AskUntil = 0;                    // waiting for somebody's answer
        uint32 AskWants = 0;                    // a TEXT_EMOTE; 0: a nod will do
        ObjectGuid Answerer;
    };

    std::list<Sketch> g_sketches;
    uint32 g_nextSketch = 0;
    struct AsideState { uint32 NextAt = 0; std::deque<Aside> Recent; };
    std::unordered_map<uint64, AsideState> g_asideStates;     // by person

    Player* On(Sketch const& s, size_t who)
    {
        return who < s.Cast.size() ? Find(s.Cast[who]) : nullptr;
    }

    // --- what one is made of ------------------------------------------------

    void Then(Sketch& s, uint32 ms, Turn what)
    {
        s.Cursor = std::max(s.Cursor, Now()) + ms;
        s.Beats.push_back({ s.Cursor, std::move(what) });
    }

    void Act(Sketch& s, size_t who, Emote emote)
    {
        if (Player* bot = On(s, who); bot && bot->IsAlive())
            bot->HandleEmoteCommand(emote);
    }

    // Goes on until another one, or until it is let go.
    void Keep(Sketch& s, size_t who, Emote state)
    {
        if (Player* bot = On(s, who); bot && bot->IsAlive())
            bot->SetUInt32Value(UNIT_NPC_EMOTESTATE, state);
    }

    void Pose(Sketch& s, size_t who, UnitStandStateType state)
    {
        if (Player* bot = On(s, who); bot && bot->IsAlive() && bot->GetStandState() != state)
            bot->SetStandState(state);
    }

    void Utter(Sketch& s, size_t who, std::string const& text, Emote gesture, bool shout)
    {
        Player* bot = On(s, who);
        if (!bot || !bot->IsAlive())
            return;
        Speak(bot, nullptr, text, false, shout);
        // It may have walked out of earshot: whoever it is for has the line all the same.
        if (Player* listener = Find(s.Person); listener && !shout && listener->GetMap() == bot->GetMap() &&
            bot->GetExactDist(listener) > sWorld->getFloatConfig(CONFIG_LISTEN_RANGE_SAY))
        {
            WorldPacket data;
            ChatHandler::BuildChatPacket(data, CHAT_MSG_SAY, LANG_UNIVERSAL, bot, bot, text);
            listener->SendDirectMessage(&data);
        }
        if (gesture != EMOTE_ONESHOT_NONE)
            bot->HandleEmoteCommand(gesture);
    }

    // The aside's line of this number, with a gesture that goes with it.
    void Line(Sketch& s, uint8 number, Emote with = EMOTE_ONESHOT_NONE, bool shout = false)
    {
        Tales::AsideLine const* line = Tales::PickAsideLine(s.What, number);
        Player* person = Find(s.Person);
        if (!line || !person || line->Who >= s.Cast.size())
            return;
        size_t const who = line->Who;
        bool first = true;
        for (std::string const& part : Parts(Fill(line->Text, person, s.Cast[who], s.Names[who], s.Other, "")))
        {
            Emote const gesture = first ? with : EMOTE_ONESHOT_NONE;
            first = false;
            ++s.Unsaid;
            Then(s, 0, [who, part, shout, gesture](Sketch& t)
            {
                if (t.Unsaid)
                    --t.Unsaid;
                Utter(t, who, part, gesture, shout);
            });
            s.Cursor += std::clamp<uint32>(1200 + uint32(part.size()) * 40, 1700, 6000);
        }
    }

    Position Spot(Sketch const& s, float forward, float right)
    {
        Position at(s.X + forward * std::cos(s.O) + right * std::sin(s.O), s.Y + forward * std::sin(s.O) - right * std::cos(s.O), s.Z, s.O);
        if (Player* bot = On(s, 0))
            if (float const z = bot->GetMap()->GetHeight(bot->GetPhaseMask(), at.GetPositionX(), at.GetPositionY(), s.Z + 6.0f, true, 30.0f); z > INVALID_HEIGHT)
                at.m_positionZ = z;
        return at;
    }

    void Order(Sketch& s, size_t who)
    {
        PveManager::SetSceneErrand(s.Cast[who], s.Orders[who]);
    }

    // To a place, at a stroll unless told otherwise, and then to stand facing that
    // way: 0 is towards the person, a quarter turn is to its left.
    void Go(Sketch& s, size_t who, float forward, float right, float turn = 0.0f, bool walk = true)
    {
        if (who >= s.Cast.size())
            return;
        Position const at = Spot(s, forward, right);
        PveManager::SceneOrder& order = s.Orders[who];
        order = PveManager::SceneOrder();
        order.X = at.GetPositionX();
        order.Y = at.GetPositionY();
        order.Z = at.GetPositionZ();
        order.O = Position::NormalizeOrientation(s.O + turn);
        order.Walk = walk;
        order.Reach = 0.8f;
        Order(s, who);
    }

    void Halt(Sketch& s, size_t who)
    {
        Player* bot = On(s, who);
        if (!bot)
            return;
        PveManager::SceneOrder& order = s.Orders[who];
        order = PveManager::SceneOrder();
        order.X = bot->GetPositionX();
        order.Y = bot->GetPositionY();
        order.Z = bot->GetPositionZ();
        order.O = bot->GetOrientation();
        Order(s, who);
        bot->GetMotionMaster()->Clear();
        bot->StopMoving();
    }

    void Gaze(Sketch& s, size_t who, ObjectGuid at)
    {
        s.Orders[who].Face = at;
        Order(s, who);
        if (Player* bot = On(s, who); bot && bot->IsAlive() && !bot->isMoving())
            if (Unit* unit = ObjectAccessor::GetUnit(*bot, at))
                bot->SetFacingToObject(unit);
    }

    void Gaze(Sketch& s, size_t who, size_t at)
    {
        if (who < s.Cast.size() && at < s.Cast.size())
            Gaze(s, who, s.Cast[at]);
    }

    void Glance(Sketch& s, size_t who, float turn)
    {
        PveManager::SceneOrder& order = s.Orders[who];
        order.Face.Clear();
        order.O = Position::NormalizeOrientation(s.O + turn);
        Order(s, who);
        if (Player* bot = On(s, who); bot && bot->IsAlive() && !bot->isMoving())
            bot->SetFacingTo(order.O);
    }

    void PutDown(Sketch& s, uint32 entry, float forward, float right)
    {
        Player* bot = On(s, 0);
        if (!bot || !entry)
            return;
        Position const at = Spot(s, forward, right);
        if (GameObject* thing = bot->SummonGameObject(entry, at.GetPositionX(), at.GetPositionY(), at.GetPositionZ(), s.O, QuaternionData(), 240s, GO_SUMMON_TIMED_DESPAWN))
            s.Things.push_back(thing->GetGUID());
    }

    Creature* Bring(Sketch& s, uint32 entry, float forward, float right, float turn)
    {
        Player* bot = On(s, 0);
        if (!bot)
            return nullptr;
        Position at = Spot(s, forward, right);
        at.SetOrientation(s.O + turn);
        Creature* animal = bot->SummonCreature(entry, at, TEMPSUMMON_TIMED_DESPAWN, 240s);
        if (!animal)
            return nullptr;
        animal->SetReactState(REACT_PASSIVE);
        animal->SetUnitFlag(UNIT_FLAG_NON_ATTACKABLE);
        animal->GetMotionMaster()->Clear();
        animal->GetMotionMaster()->MoveIdle();
        s.Animal = animal->GetGUID();
        return animal;
    }

    Creature* AnimalOf(Sketch const& s)
    {
        Player* bot = On(s, 0);
        return bot ? ObjectAccessor::GetCreature(*bot, s.Animal) : nullptr;
    }

    // The sword in its hand, or not. Only what is seen of it.
    void ShowBlade(Player* bot, bool shown)
    {
        bot->SetVisibleItemSlot(EQUIPMENT_SLOT_MAINHAND, shown ? bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND) : nullptr);
    }

    constexpr float ABOUT = float(M_PI);            // its back to the person
    constexpr float LEFT = float(M_PI) / 2.0f;
    constexpr float RIGHT = -float(M_PI) / 2.0f;

    namespace Prop
    {
        constexpr uint32 Bobber = 187376;
        constexpr uint32 Tree = 185491;
        constexpr uint32 Rock = 191132;
        constexpr uint32 Earth = 181104;
        constexpr uint32 Map = 181081;
        constexpr uint32 Horse = 8883;
        constexpr uint32 Rabbit = 721;
    }

    // --- one bot, alone -----------------------------------------------------

    void PlayBlade(Sketch& s)
    {
        auto const draw = [](Sketch& t)
        {
            if (Player* bot = On(t, 0))
                bot->SetSheath(SHEATH_STATE_MELEE);
            Act(t, 0, EMOTE_ONESHOT_ATTACK1H);
        };
        auto const sheathe = [](Sketch& t)
        {
            if (Player* bot = On(t, 0))
                bot->SetSheath(SHEATH_STATE_UNARMED);
        };
        Go(s, 0, 0.0f, 0.0f, LEFT);
        Then(s, 1500, sheathe);
        Then(s, 1200, draw);
        Then(s, 1200, nullptr);
        Line(s, 0);
        Then(s, 300, sheathe);
        Then(s, 1200, draw);
        Then(s, 900, nullptr);
        Line(s, 1, EMOTE_ONESHOT_FLEX);
        Then(s, 300, sheathe);
        Then(s, 1200, [draw](Sketch& t)
        {
            draw(t);
            if (Player* bot = On(t, 0))
                ShowBlade(bot, false);
        });
        Then(s, 1500, [](Sketch& t) { Glance(t, 0, ABOUT); });
        Then(s, 1100, [](Sketch& t) { Glance(t, 0, RIGHT); });
        Then(s, 1100, [](Sketch& t) { Gaze(t, 0, t.Person); });
        Then(s, 1400, nullptr);
        Line(s, 2);
        Then(s, 200, [](Sketch& t) { Pose(t, 0, UNIT_STAND_STATE_KNEEL); });
        Then(s, 1500, [](Sketch& t)
        {
            Pose(t, 0, UNIT_STAND_STATE_STAND);
            if (Player* bot = On(t, 0))
                ShowBlade(bot, true);
        });
        Line(s, 3);
    }

    void PlayHorse(Sketch& s)
    {
        Go(s, 0, 0.0f, -2.0f, LEFT);
        Bring(s, Prop::Horse, 0.0f, 2.0f, LEFT + ABOUT);
        Then(s, 1800, [](Sketch& t) { Gaze(t, 0, t.Animal); });
        Line(s, 0, EMOTE_ONESHOT_NO);
        Then(s, 1500, nullptr);
        Line(s, 1, EMOTE_ONESHOT_POINT);
        Then(s, 1500, nullptr);
        Line(s, 2, EMOTE_ONESHOT_NO);
        Then(s, 300, [](Sketch& t)
        {
            // It has heard enough.
            if (Creature* horse = AnimalOf(t))
            {
                Position const to = Spot(t, -4.0f, 34.0f);
                horse->SetWalk(true);
                horse->GetMotionMaster()->MovePoint(1, to);
            }
        });
        Then(s, 3500, nullptr);
        Line(s, 3, EMOTE_ONESHOT_QUESTION);
        Then(s, 1000, [](Sketch& t) { Go(t, 0, -4.0f, 31.0f); });
        Then(s, 1500, nullptr);
        Line(s, 4);
        Then(s, 7000, nullptr);
    }

    void PlaySneak(Sketch& s)
    {
        Go(s, 0, 0.0f, -14.0f, RIGHT, false);
        Then(s, 3500, [](Sketch& t)
        {
            if (Player* bot = On(t, 0))
                bot->SetVisFlag(UNIT_VIS_FLAGS_CREEP);
        });
        Line(s, 0);
        Then(s, 0, [](Sketch& t)
        {
            t.Step = 0;
            t.StepAt = Now();
            Go(t, 0, 0.0f, 14.0f);
            t.Hook = [](Sketch& u)
            {
                Player* bot = On(u, 0);
                Player* person = Find(u.Person);
                if (!bot || !person)
                    return;
                Position const end = Spot(u, 0.0f, 14.0f);
                if (bot->GetExactDist2d(end) < 2.5f || Now() - u.Since > 70 * IN_MILLISECONDS)
                {
                    u.Hook = nullptr;
                    bot->RemoveVisFlag(UNIT_VIS_FLAGS_CREEP);
                    return Line(u, 3);
                }
                // Odd steps: stock still, because somebody is looking.
                bool const still = u.Step % 2;
                bool const watched = person->HasInArc(float(M_PI) / 2.5f, bot);
                if (!still && watched && Now() - u.StepAt > 2500)
                {
                    Halt(u, 0);
                    ++u.Step;
                    u.StepAt = Now();
                    if (u.Step == 1 || u.Step == 3)
                        Line(u, u.Step == 1 ? 1 : 2);
                }
                // Somebody who will not look away gets to see it move, all the same.
                else if (still && Now() - u.StepAt > (watched ? 6500u : 900u))
                {
                    Go(u, 0, 0.0f, 14.0f);
                    ++u.Step;
                    u.StepAt = Now();
                }
            };
        });
    }

    void PlaySteps(Sketch& s)
    {
        Go(s, 0, 0.0f, -10.0f, RIGHT, false);
        Then(s, 2800, [](Sketch& t) { Go(t, 0, 0.0f, 8.0f); });
        Line(s, 0);
        Then(s, 800, nullptr);
        Line(s, 1);
        Then(s, 0, [](Sketch& t) { Halt(t, 0); });
        Then(s, 1200, nullptr);
        Line(s, 2, EMOTE_ONESHOT_CRY);
        Then(s, 800, [](Sketch& t) { Go(t, 0, 0.0f, -30.0f); });       // all the way back
        Then(s, 600, nullptr);
        Line(s, 3);
        Then(s, 7000, nullptr);
    }

    void PlayBury(Sketch& s)
    {
        Go(s, 0, 0.0f, 0.0f, 0.0f);
        PutDown(s, Prop::Earth, 1.4f, 0.0f);
        Then(s, 1500, [](Sketch& t) { Pose(t, 0, UNIT_STAND_STATE_KNEEL); });
        Then(s, 3000, [](Sketch& t) { Pose(t, 0, UNIT_STAND_STATE_STAND); });
        Line(s, 0);
        for (uint8 round = 0; round < 2; ++round)
        {
            Then(s, 300, [](Sketch& t) { Go(t, 0, 0.0f, 10.0f); });
            Then(s, 3600, [](Sketch& t) { Halt(t, 0); });
            Line(s, round ? 3 : 1);
            Then(s, 200, [](Sketch& t) { Go(t, 0, 0.0f, 0.0f, 0.0f, false); });
            Then(s, 2200, [](Sketch& t) { Pose(t, 0, UNIT_STAND_STATE_KNEEL); });
            Then(s, 2200, [](Sketch& t) { Pose(t, 0, UNIT_STAND_STATE_STAND); });
            Line(s, round ? 4 : 2);
        }
        Then(s, 300, [](Sketch& t) { Pose(t, 0, UNIT_STAND_STATE_SIT); });
        Then(s, 8000, nullptr);
    }

    void PlayDance(Sketch& s)
    {
        PutDown(s, s_cfg.CampfireObject, 2.5f, 0.0f);
        Go(s, 0, 0.0f, 0.0f);
        Then(s, 1200, [](Sketch& t) { Keep(t, 0, EMOTE_STATE_DANCE); });
        Then(s, 9000, [](Sketch& t)
        {
            Keep(t, 0, EMOTE_ONESHOT_NONE);
            Gaze(t, 0, t.Person);
        });
        Then(s, 1600, [](Sketch& t)
        {
            Glance(t, 0, LEFT);
            Pose(t, 0, UNIT_STAND_STATE_KNEEL);
        });
        Line(s, 0);
        Then(s, 1500, [](Sketch& t) { Pose(t, 0, UNIT_STAND_STATE_STAND); });
        Line(s, 1, EMOTE_ONESHOT_KICK);
        Then(s, 3000, nullptr);
    }

    void PlayRabbit(Sketch& s)
    {
        Go(s, 0, 0.0f, -1.5f, RIGHT);
        Bring(s, Prop::Rabbit, 0.0f, 1.5f, LEFT);
        Then(s, 1800, [](Sketch& t) { Gaze(t, 0, t.Animal); });
        Line(s, 0, EMOTE_ONESHOT_SALUTE);
        Then(s, 800, nullptr);
        Line(s, 1);
        Then(s, 2200, nullptr);
        Line(s, 2);
        Then(s, 1200, nullptr);
        Line(s, 3, EMOTE_ONESHOT_SALUTE);
        Then(s, 1200, nullptr);
    }

    void PlayPuddle(Sketch& s)
    {
        Go(s, 0, 0.0f, 0.0f, LEFT);
        PutDown(s, Prop::Bobber, 0.0f, -5.0f);
        Then(s, 1500, [](Sketch& t) { Keep(t, 0, EMOTE_STATE_FISHING); });
        Then(s, 2500, nullptr);
        Line(s, 0);
        Then(s, 2000, nullptr);
        Line(s, 1);
        Then(s, 3000, [](Sketch& t)
        {
            Keep(t, 0, EMOTE_ONESHOT_NONE);
            Act(t, 0, EMOTE_ONESHOT_LOOT);
        });
        Line(s, 2, EMOTE_ONESHOT_CHEER);
        Then(s, 1000, nullptr);
        Line(s, 3);
    }

    void PlaySpeech(Sketch& s)
    {
        PutDown(s, Prop::Tree, -4.5f, 0.0f);
        Go(s, 0, 0.0f, 0.0f, ABOUT);
        Then(s, 1800, nullptr);
        Line(s, 0, EMOTE_ONESHOT_ROAR);
        Line(s, 1, EMOTE_ONESHOT_POINT);
        Then(s, 1200, nullptr);
        Line(s, 2);
        Then(s, 800, nullptr);
        Line(s, 3, EMOTE_ONESHOT_ROAR);
        Then(s, 200, [](Sketch& t) { Gaze(t, 0, t.Person); });
        Then(s, 1800, nullptr);
        Line(s, 4);
        Then(s, 1500, nullptr);
        Line(s, 5, EMOTE_ONESHOT_SHY);
    }

    // --- two ----------------------------------------------------------------

    // Face to face across the line of sight, so that both are seen.
    void Opposite(Sketch& s, float yards)
    {
        Go(s, 0, 0.0f, -yards / 2.0f, RIGHT);
        Go(s, 1, 0.0f, yards / 2.0f, LEFT);
        Then(s, 2200, [](Sketch& t)
        {
            Gaze(t, 0, size_t(1));
            Gaze(t, 1, size_t(0));
        });
    }

    void PlayBows(Sketch& s)
    {
        // Swords out, so that it is seen to be a duel, and away again when it is off.
        auto const arms = [](SheathState state)
        {
            return [state](Sketch& t)
            {
                for (size_t i = 0; i < t.Cast.size(); ++i)
                    if (Player* bot = On(t, i))
                        bot->SetSheath(state);
            };
        };
        Opposite(s, 6.0f);
        Then(s, 300, arms(SHEATH_STATE_MELEE));
        Then(s, 900, nullptr);
        for (uint8 i = 0; i < 7; ++i)
        {
            Line(s, i, i == 4 ? EMOTE_ONESHOT_NONE : EMOTE_ONESHOT_BOW);
            Then(s, 500, nullptr);
        }
        Then(s, 500, [](Sketch& t)
        {
            Act(t, 0, EMOTE_ONESHOT_BOW);
            Act(t, 1, EMOTE_ONESHOT_BOW);
        });
        Then(s, 2200, arms(SHEATH_STATE_UNARMED));
        Then(s, 600, nullptr);
        Line(s, 7);
        Line(s, 8, EMOTE_ONESHOT_BOW);
        Then(s, 1200, nullptr);
    }

    void PlayEulogy(Sketch& s)
    {
        s.Other = s.Names[1];
        Go(s, 0, -1.8f, 0.0f);
        Go(s, 1, 0.0f, 0.0f, LEFT);
        Then(s, 2400, [](Sketch& t) { Pose(t, 1, UNIT_STAND_STATE_DEAD); });
        Then(s, 800, nullptr);
        for (uint8 i = 0; i < 8; ++i)
            Line(s, i);
        Line(s, 8, EMOTE_ONESHOT_POINT);
        Then(s, 300, [](Sketch& t)
        {
            Pose(t, 1, UNIT_STAND_STATE_STAND);
            Gaze(t, 1, size_t(0));
        });
        Then(s, 800, nullptr);
        Line(s, 9, EMOTE_ONESHOT_RUDE);
        Then(s, 1200, nullptr);
    }

    void PlayScary(Sketch& s)
    {
        Opposite(s, 4.0f);
        Line(s, 0);
        Line(s, 1);
        Line(s, 2, EMOTE_ONESHOT_NO);
        Line(s, 3);
        Line(s, 4);
        Then(s, 1200, nullptr);
        Line(s, 5);
        Line(s, 6, EMOTE_ONESHOT_YES);
        Then(s, 1000, nullptr);
        Line(s, 7, EMOTE_ONESHOT_BATTLE_ROAR, true);
        Then(s, 200, [](Sketch& t) { Act(t, 0, EMOTE_ONESHOT_COWER); });
        Then(s, 2200, [](Sketch& t) { Pose(t, 0, UNIT_STAND_STATE_SIT); });
        Line(s, 8);
        Line(s, 9);
        Then(s, 1500, nullptr);
    }

    void PlayProposal(Sketch& s)
    {
        Opposite(s, 4.0f);
        Line(s, 0);
        Then(s, 300, [](Sketch& t) { Pose(t, 0, UNIT_STAND_STATE_KNEEL); });
        for (uint8 i = 1; i < 6; ++i)
            Line(s, i);
        Line(s, 6, EMOTE_ONESHOT_BOW);
        Then(s, 300, [](Sketch& t) { Go(t, 1, 6.0f, 26.0f); });
        Then(s, 3000, [](Sketch& t) { Pose(t, 0, UNIT_STAND_STATE_STAND); });
        Line(s, 7, EMOTE_ONESHOT_CHEER);
        Then(s, 2500, nullptr);
    }

    void PlayWaving(Sketch& s)
    {
        Opposite(s, 18.0f);
        Then(s, 1000, nullptr);
        Line(s, 0, EMOTE_ONESHOT_WAVE);
        Line(s, 1, EMOTE_ONESHOT_WAVE);
        Then(s, 100, [](Sketch& t)
        {
            Go(t, 0, 0.0f, -2.0f, RIGHT);
            Go(t, 1, 0.0f, 2.0f, LEFT);
        });
        Then(s, 2600, nullptr);
        for (uint8 i = 2; i < 5; ++i)
            Line(s, i);
        Then(s, 2200, nullptr);
        for (uint8 i = 5; i < 8; ++i)
            Line(s, i);
        Line(s, 8, EMOTE_ONESHOT_WAVE);
        Then(s, 300, [](Sketch& t)
        {
            Go(t, 0, 0.0f, 24.0f);
            Go(t, 1, 0.0f, -24.0f);
        });
        Then(s, 7000, nullptr);
    }

    void PlayMap(Sketch& s)
    {
        PutDown(s, Prop::Map, 0.0f, 0.0f);
        Opposite(s, 3.5f);
        Line(s, 0);
        Line(s, 1, EMOTE_ONESHOT_POINT);
        Line(s, 2);
        Line(s, 3, EMOTE_ONESHOT_POINT);
        Line(s, 4);
        Then(s, 1200, nullptr);
        Line(s, 5, EMOTE_ONESHOT_CHEER);
        Line(s, 6);
        Line(s, 7, EMOTE_ONESHOT_CHEER);
        Then(s, 300, [](Sketch& t)
        {
            Go(t, 0, -6.0f, -26.0f, 0.0f, false);
            Pose(t, 1, UNIT_STAND_STATE_KNEEL);
        });
        Then(s, 6000, nullptr);
    }

    void PlayRock(Sketch& s)
    {
        PutDown(s, Prop::Rock, 0.0f, 0.0f);
        Go(s, 0, 1.0f, -3.5f);
        Go(s, 1, 1.0f, 3.5f);
        Then(s, 2500, nullptr);
        for (uint8 i = 0; i < 9; ++i)
        {
            Line(s, i);
            if (i == 1 || i == 4)
                Then(s, 1800, nullptr);
        }
        Then(s, 400, [](Sketch& t)
        {
            Glance(t, 0, RIGHT);
            Glance(t, 1, LEFT);
        });
        Then(s, 1500, [](Sketch& t)
        {
            Go(t, 0, 3.5f, -5.5f);
            Go(t, 1, 3.5f, 5.5f);
        });
        Then(s, 4000, nullptr);
    }

    void PlayFollowed(Sketch& s)
    {
        Go(s, 0, 0.0f, -12.0f, RIGHT, false);
        Go(s, 1, 0.0f, -15.0f, RIGHT, false);
        Then(s, 3000, [](Sketch& t)
        {
            Go(t, 0, 0.0f, 13.0f);
            Go(t, 1, 0.0f, 10.0f);
        });
        for (uint8 i = 0; i < 4; ++i)
            Line(s, i);
        Then(s, 0, [](Sketch& t)
        {
            Halt(t, 0);
            Halt(t, 1);
        });
        Then(s, 400, [](Sketch& t) { Gaze(t, 0, size_t(1)); });
        for (uint8 i = 4; i < 8; ++i)
            Line(s, i);
        Then(s, 300, [](Sketch& t)
        {
            Go(t, 0, 0.0f, 30.0f);
            Go(t, 1, 0.0f, 27.0f);
        });
        Then(s, 7000, nullptr);
    }

    void PlayMapUp(Sketch& s)
    {
        PutDown(s, Prop::Map, 0.0f, 0.0f);
        Opposite(s, 3.5f);
        for (uint8 i = 0; i < 8; ++i)
            Line(s, i, i == 1 || i == 3 ? EMOTE_ONESHOT_POINT : EMOTE_ONESHOT_NONE);
        Then(s, 300, [](Sketch& t)
        {
            Go(t, 0, 0.0f, -22.0f);
            Go(t, 1, 0.0f, 22.0f);
        });
        Then(s, 3500, nullptr);
        Line(s, 8, EMOTE_ONESHOT_NONE, true);
        Then(s, 3000, nullptr);
    }

    // --- three and more -----------------------------------------------------

    // One behind the other, from left to right past the person.
    void File(Sketch& s, float from, float to, float gap, bool walk = true)
    {
        float const way = to > from ? -1.0f : 1.0f;
        for (size_t i = 0; i < s.Cast.size(); ++i)
            Go(s, i, 0.0f, to + way * gap * float(i), to > from ? RIGHT : LEFT, walk);
    }

    void PlayBand(Sketch& s)
    {
        File(s, -30.0f, -12.0f, 2.2f, false);
        Then(s, 3500, nullptr);
        Line(s, 0);
        Then(s, 0, [](Sketch& t) { File(t, -12.0f, 30.0f, 2.2f); });
        for (uint8 i = 1; i < 9; ++i)
            Line(s, i);
        Then(s, 2500, nullptr);
    }

    void PlaySearch(Sketch& s)
    {
        s.Other = s.Names[2];
        Go(s, 0, 0.0f, -4.0f, LEFT);
        Go(s, 1, -2.0f, 1.0f, ABOUT);
        Go(s, 2, 1.0f, 5.0f, RIGHT);
        Then(s, 2500, nullptr);
        Line(s, 0, EMOTE_ONESHOT_NONE, true);
        Then(s, 300, [](Sketch& t)
        {
            for (size_t i = 0; i < t.Cast.size(); ++i)
                Gaze(t, i, size_t(i ? 0 : 2));
        });
        for (uint8 i = 1; i < 8; ++i)
            Line(s, i);
        Then(s, 300, [](Sketch& t)
        {
            Go(t, 0, -4.0f, 24.0f);
            Go(t, 1, -7.0f, 21.0f);
            Go(t, 2, -2.0f, 20.0f);
        });
        Line(s, 8, EMOTE_ONESHOT_NONE, true);
        Then(s, 5000, nullptr);
    }

    void PlayCult(Sketch& s)
    {
        Go(s, 0, -3.0f, 0.0f);
        for (size_t i = 1; i < s.Cast.size(); ++i)
            Go(s, i, 1.0f, -3.5f + 3.5f * float(i - 1), ABOUT);
        Then(s, 2600, [](Sketch& t)
        {
            for (size_t i = 1; i < t.Cast.size(); ++i)
                Pose(t, i, UNIT_STAND_STATE_KNEEL);
        });
        Line(s, 0, EMOTE_ONESHOT_ROAR, true);
        Then(s, 3000, nullptr);
        for (uint8 i = 1; i < 7; ++i)
            Line(s, i);
        Line(s, 7, EMOTE_ONESHOT_NO);
        Then(s, 300, [](Sketch& t)
        {
            for (size_t i = 1; i < t.Cast.size(); ++i)
                Pose(t, i, UNIT_STAND_STATE_STAND);
        });
        Line(s, 8);
        Then(s, 1500, nullptr);
    }

    void PlayAmbush(Sketch& s)
    {
        Go(s, 0, -2.0f, 0.0f);
        Go(s, 1, 1.0f, -2.5f, ABOUT);
        Go(s, 2, 1.0f, 2.5f, ABOUT);
        Then(s, 2400, [](Sketch& t)
        {
            Gaze(t, 1, size_t(0));
            Gaze(t, 2, size_t(0));
        });
        for (uint8 i = 0; i < 6; ++i)
            Line(s, i);
        Then(s, 200, [](Sketch& t)
        {
            for (size_t i = 0; i < t.Cast.size(); ++i)
                Act(t, i, EMOTE_ONESHOT_READY1H);
        });
        Line(s, 6, EMOTE_ONESHOT_NONE, true);
        Line(s, 7, EMOTE_ONESHOT_NONE, true);
        Then(s, 1600, nullptr);
        Line(s, 8);
        Line(s, 9);
        Then(s, 1500, nullptr);
    }

    void PlayProcession(Sketch& s)
    {
        File(s, -30.0f, -14.0f, 2.5f, false);
        Then(s, 3500, [](Sketch& t) { File(t, -14.0f, 14.0f, 2.5f); });
        Line(s, 0);
        Then(s, 5500, nullptr);
        Line(s, 1);
        Then(s, 1200, nullptr);
        Line(s, 2);
        Then(s, 0, [](Sketch& t) { File(t, 14.0f, -20.0f, 2.5f); });
        Then(s, 2500, nullptr);
        for (uint8 i = 3; i < 7; ++i)
            Line(s, i);
        Then(s, 0, [](Sketch& t) { File(t, 0.0f, -40.0f, 2.5f, false); });
        Then(s, 4500, nullptr);
    }

    // --- in costume ---------------------------------------------------------

    void PlayDroids(Sketch& s)
    {
        File(s, -30.0f, -13.0f, 2.2f, false);
        Then(s, 3500, [](Sketch& t) { File(t, -13.0f, 24.0f, 2.2f); });
        for (uint8 i = 0; i < 4; ++i)
            Line(s, i);
        Line(s, 4, EMOTE_ONESHOT_WAVE);
        for (uint8 i = 5; i < 8; ++i)
            Line(s, i);
        Then(s, 2500, nullptr);
    }

    void PlayBoulder(Sketch& s)
    {
        Go(s, 0, 0.0f, -20.0f, RIGHT, false);
        Go(s, 1, 0.0f, -34.0f, RIGHT, false);
        Then(s, 3500, [](Sketch& t) { Go(t, 0, 0.0f, 48.0f, 0.0f, false); });
        Line(s, 0, EMOTE_ONESHOT_NONE, true);
        Then(s, 2500, [](Sketch& t) { Go(t, 1, 0.0f, 20.0f); });
        Then(s, 8500, nullptr);
        Line(s, 1, EMOTE_ONESHOT_NONE, true);
        Then(s, 1800, nullptr);
        Line(s, 2);
        Then(s, 4000, nullptr);
    }

    void PlayCoconuts(Sketch& s)
    {
        File(s, -30.0f, -13.0f, 2.4f, false);
        Then(s, 3200, [](Sketch& t)
        {
            File(t, -13.0f, 0.0f, 2.4f);
            t.Hook = [](Sketch& u)
            {
                if (Now() - u.StepAt < 1100)
                    return;
                u.StepAt = Now();
                if (Player* knight = On(u, 0); knight && knight->isMoving())
                    Act(u, 1, EMOTE_ONESHOT_APPLAUD);
            };
        });
        Line(s, 0);
        Then(s, 1500, nullptr);
        Line(s, 1);
        Line(s, 2);
        Then(s, 400, [](Sketch& t) { Gaze(t, 0, t.Person); });
        for (uint8 i = 3; i < 7; ++i)
            Line(s, i, i == 3 ? EMOTE_ONESHOT_SALUTE : EMOTE_ONESHOT_NONE);
        Line(s, 7, EMOTE_ONESHOT_POINT);
        Then(s, 0, [](Sketch& t) { File(t, 0.0f, 26.0f, 2.4f); });
        Line(s, 8);
        Then(s, 6000, [](Sketch& t) { t.Hook = nullptr; });
    }

    void PlayRing(Sketch& s)
    {
        File(s, -30.0f, -14.0f, 2.0f, false);
        Then(s, 3200, [](Sketch& t) { File(t, -14.0f, 24.0f, 2.0f); });
        for (uint8 i = 0; i < 10; ++i)
        {
            Line(s, i);
            if (i == 1)
                Then(s, 1800, nullptr);
        }
        Then(s, 2000, nullptr);
    }

    struct AsideInfo { Aside What; uint8 Size; void (*Play)(Sketch&); };
    AsideInfo const kAsides[] =
    {
        { Aside::Blade,      1, PlayBlade },
        { Aside::Horse,      1, PlayHorse },
        { Aside::Sneak,      1, PlaySneak },
        { Aside::Steps,      1, PlaySteps },
        { Aside::Bury,       1, PlayBury },
        { Aside::Dance,      1, PlayDance },
        { Aside::Rabbit,     1, PlayRabbit },
        { Aside::Puddle,     1, PlayPuddle },
        { Aside::Speech,     1, PlaySpeech },
        { Aside::Bows,       2, PlayBows },
        { Aside::Eulogy,     2, PlayEulogy },
        { Aside::Scary,      2, PlayScary },
        { Aside::Proposal,   2, PlayProposal },
        { Aside::Waving,     2, PlayWaving },
        { Aside::Map,        2, PlayMap },
        { Aside::Rock,       2, PlayRock },
        { Aside::Followed,   2, PlayFollowed },
        { Aside::MapUp,      2, PlayMapUp },
        { Aside::Band,       4, PlayBand },
        { Aside::Search,     3, PlaySearch },
        { Aside::Cult,       4, PlayCult },
        { Aside::Ambush,     3, PlayAmbush },
        { Aside::Procession, 4, PlayProcession },
        { Aside::Droids,     4, PlayDroids },
        { Aside::Boulder,    2, PlayBoulder },
        { Aside::Coconuts,   2, PlayCoconuts },
        { Aside::Ring,       2, PlayRing },
    };
    static_assert(std::size(kAsides) == size_t(Aside::Max) - 1);

    AsideInfo const* InfoOf(Aside what)
    {
        auto const itr = std::find_if(std::begin(kAsides), std::end(kAsides), [what](AsideInfo const& info) { return info.What == what; });
        return itr == std::end(kAsides) ? nullptr : itr;
    }

    struct AsideCostume { Aside What; uint8 Who; uint32 Display; float Scale; };
    AsideCostume const kAsideCostumes[] =
    {
        { Aside::Droids,   0, Face::Hood, 0.8f },
        { Aside::Droids,   1, Face::Hood, 0.75f },
        { Aside::Droids,   2, 5435,  1.0f },        // a gnome of the pit crew
        { Aside::Droids,   3, 6921,  0.8f },        // and a greener one
        { Aside::Boulder,  1, 1052,  1.7f },        // an ogre, the size of a boulder
        { Aside::Coconuts, 0, 3167,  1.0f },        // a knight of the royal guard
        { Aside::Coconuts, 1, 11035, 0.9f },        // and somebody off a farm
        { Aside::Ring,     0, Face::Hood, 0.5f },
        { Aside::Ring,     1, 11035, 0.6f },
    };

    bool IsCostumed(Aside what)
    {
        return std::any_of(std::begin(kAsideCostumes), std::end(kAsideCostumes), [what](AsideCostume const& costume) { return costume.What == what; });
    }

#include "custom_tales_zones.inl"

    // --- running one --------------------------------------------------------

    void Enter(Sketch& s, Sketch::Stage stage)
    {
        s.Now = stage;
        s.Since = Now();
    }

    // At peace with everybody near, and a blow from any of them settles it: the
    // same as one of a tale's cast that has said goodbye (g_lingering).
    void KeepPeace(Sketch& s)
    {
        for (ObjectGuid const& guid : s.Cast)
        {
            Player* bot = Find(guid);
            if (!bot || !bot->FindMap())
                continue;
            auto itr = std::find_if(g_lingering.begin(), g_lingering.end(), [&guid](Lingering const& one) { return one.Bot == guid; });
            if (itr == g_lingering.end())
            {
                EditCast(guid, [](CastInfo& info) { info = CastInfo(); });
                g_lingering.push_back({ guid, {}, 0, false });
                itr = std::prev(g_lingering.end());
            }
            if (itr->Fighting)
                continue;
            itr->Until = Now() + 2 * MINUTE * IN_MILLISECONDS;
            for (auto const& reference : bot->GetMap()->GetPlayers())
                if (Player* person = reference.GetSource(); person && IsPerson(person) && bot->IsWithinDist(person, 220.0f, false) &&
                    itr->People.insert(person->GetGUID().GetRawValue()).second)
                    PairStance::Set(guid, person->GetGUID(), Stance::Peace);
        }
    }

    // Nothing that lives here joins in: a wolf does not wait for the end of a
    // eulogy. People can strike them as they like, and that ends the scene.
    void LeaveAlone(Player* bot, bool apply)
    {
        if (bot->IsImmuneToNPC() != apply)
            bot->SetImmuneToNPC(apply);
        for (Unit* controlled : bot->m_Controlled)
            if (controlled && controlled->IsImmuneToNPC() != apply)
                controlled->SetImmuneToNPC(apply);
    }

    // Done with while they were between two places: told when they are back.
    std::vector<ObjectGuid> g_stillLeftAlone;

    void TickLeftAlone()
    {
        for (size_t i = 0; i < g_stillLeftAlone.size(); )
        {
            ObjectGuid const guid = g_stillLeftAlone[i];
            Player* bot = Find(guid);
            if (!bot && ObjectAccessor::FindConnectedPlayer(guid))
            {
                ++i;
                continue;
            }
            bool const again = std::any_of(g_sketches.begin(), g_sketches.end(), [&guid](Sketch const& s)
            {
                return s.Now != Sketch::Stage::Done && std::find(s.Cast.begin(), s.Cast.end(), guid) != s.Cast.end();
            });
            if (bot && !again)
                LeaveAlone(bot, false);
            g_stillLeftAlone[i] = g_stillLeftAlone.back();
            g_stillLeftAlone.pop_back();
        }
    }

    void Finish(Sketch& s, char const* why)
    {
        if (s.Now == Sketch::Stage::Done)
            return;
        TC_LOG_INFO("scripts.tales", "Aside {} ({}) for {} is over: {}.", s.Id, NameOf(s), s.PersonName, why);
        for (ObjectGuid const& guid : s.Cast)
        {
            PveManager::ClearNoticeErrand(guid);
            PveManager::SetNoticeHeld(guid, false);
            if (auto const look = g_looks.find(guid.GetRawValue()); look != g_looks.end())
                look->second.ShedAt = std::max<uint32>(1, Now());
            Player* bot = Find(guid);
            if (!bot)
            {
                g_stillLeftAlone.push_back(guid);
                continue;
            }
            LeaveAlone(bot, false);
            bot->SetUInt32Value(UNIT_NPC_EMOTESTATE, 0);
            if (s.What == Aside::Sneak)
                bot->RemoveVisFlag(UNIT_VIS_FLAGS_CREEP);
            if (s.What == Aside::Blade)
                ShowBlade(bot, true);
            if (bot->IsAlive() && !bot->IsStandState())
                bot->SetStandState(UNIT_STAND_STATE_STAND);
        }
        TidyUp(s);
        if (Player* bot = On(s, 0))
        {
            for (ObjectGuid const& guid : s.Things)
                if (GameObject* thing = bot->GetMap()->GetGameObject(guid))
                    thing->DespawnOrUnsummon();
            if (Creature* animal = bot->GetMap()->GetCreature(s.Animal))
                animal->DespawnOrUnsummon();
        }
        s.Beats.clear();
        s.Hook = nullptr;
        s.AskUntil = 0;
        Enter(s, Sketch::Stage::Done);
    }

    bool BeginAside(Player* person, Aside what, bool near, ZoneScene const* script = nullptr)
    {
        AsideInfo const* info = InfoOf(what);
        if (!info && !script)
            return false;
        size_t const size = script ? script->Size : info->Size;
        bool const costumed = script ? script->Costumed : IsCostumed(what);
        std::vector<Player*> free;
        for (auto const& pair : ObjectAccessor::GetPlayers())
            if (Player* bot = pair.second; bot != person && IsFree(bot) && Unwatched(bot, person) && bot->GetTeam() == person->GetTeam() &&
                (near || bot->GetMapId() != person->GetMapId() || bot->GetExactDist2d(person) > 260.0f) &&
                // Whatever lives here is not going to eat them in the middle of it.
                int32(bot->GetLevel()) >= int32(person->GetLevel()) - 3 && bot->GetLevel() <= person->GetLevel() + 15 &&
                !(costumed && bot->GetClass() == CLASS_DRUID) && !(what == Aside::Blade && !bot->GetWeaponForAttack(BASE_ATTACK)))
                free.push_back(bot);
        if (free.size() < size)
            return false;
        Trinity::Containers::RandomShuffle(free);
        free.resize(size);

        Sketch& s = g_sketches.emplace_back();
        s.Id = ++g_nextSketch;
        s.What = what;
        s.Script = script;
        s.Since = Now();
        s.Near = near;
        s.Person = person->GetGUID();
        s.PersonName = person->GetName();
        s.Orders.resize(free.size());
        std::string names;
        for (Player* bot : free)
        {
            s.Cast.push_back(bot->GetGUID());
            s.Names.push_back(bot->GetName());
            names += (names.empty() ? "" : ", ") + bot->GetName();
            PveManager::SetNoticeHeld(bot->GetGUID(), true);
            Halt(s, s.Cast.size() - 1);
            LeaveAlone(bot, true);
        }
        KeepPeace(s);
        TC_LOG_INFO("scripts.tales", "Aside {} ({}) sets out for {}: {}.", s.Id, NameOf(s), s.PersonName, names);
        return true;
    }

    // Close enough to start, and with nothing else on their mind. Somebody riding
    // by would have the first two lines of it, and wonder.
    bool IsListening(Player* person, float away)
    {
        return away < 24.0f && person->IsAlive() && !person->IsInCombat() && !person->IsInFlight() &&
            !(person->IsMounted() && person->isMoving());
    }

    // The person it is for is fighting, or has gone out of earshot, and there is
    // more to say: everything waits, and goes on from the same line.
    bool WaitsForThem(Sketch& s, Player* person, uint32 passed)
    {
        if (!s.Unsaid || (person->IsAlive() && !person->IsInCombat() && person->GetExactDist2d(s.X, s.Y) < 32.0f))
            return false;
        if (!s.Held)
            TC_LOG_INFO("scripts.tales", "Aside {} ({}) waits for {}, {}.", s.Id, NameOf(s), s.PersonName,
                person->IsInCombat() ? "who is in a fight" : "who has gone out of earshot");
        s.Held += std::max<uint32>(1, passed);
        for (auto& beat : s.Beats)
            beat.first += passed;
        s.Cursor += passed;
        s.Since += passed;
        s.StepAt += passed;
        return true;
    }

    void RunSketch(Sketch& s)
    {
        uint32 const now = Now();
        uint32 const passed = s.Ticked ? now - s.Ticked : 0;
        s.Ticked = now;
        Player* person = Find(s.Person);
        if (!person || !person->IsInWorld())
            return Finish(s, "nobody is there any more");

        bool present = true;
        for (ObjectGuid const& guid : s.Cast)
        {
            // Somebody struck one of them: nobody goes on bowing after that, in combat yet or not.
            if (std::any_of(g_lingering.begin(), g_lingering.end(), [&guid](Lingering const& one) { return one.Bot == guid && one.Fighting; }))
                return Finish(s, "it has come to blows");
            Player* bot = Find(guid);
            if (!bot || bot->IsBeingTeleported() || bot->GetMapId() != person->GetMapId())
            {
                // On its way in; later than that, somebody else has use for it.
                if (s.Now != Sketch::Stage::Landing)
                    return Finish(s, "one of them was called away");
                present = false;
                continue;
            }
            if (!bot->IsAlive() || (bot->IsInCombat() && s.Now != Sketch::Stage::Landing))
            {
                if (Unit* other = bot->GetCombatManager().GetAnyTarget())
                    TC_LOG_INFO("scripts.tales", "Aside {}: {} is in a fight with {}.", s.Id, bot->GetName(), other->GetName());
                return Finish(s, bot->IsAlive() ? "it has come to blows" : "one of them died");
            }
        }

        switch (s.Now)
        {
            case Sketch::Stage::Landing:
            {
                if (!s.Landed)
                {
                    if (now < s.OrderAt)
                        return;
                    s.OrderAt = now + 1500;
                    std::vector<Player*> cast;
                    for (ObjectGuid const& guid : s.Cast)
                        cast.push_back(Find(guid));
                    PveManager::SceneLanding landing = PveManager::SceneLanding::Refused;
                    if (std::find(cast.begin(), cast.end(), nullptr) != cast.end())
                        landing = PveManager::SceneLanding::Refused;
                    else if (!s.Near)
                    {
                        // Where they are headed, so that they come by it.
                        float const ahead = person->GetOrientation();
                        landing = PveManager::LandSceneCast(cast, person, nullptr, &ahead);
                    }
                    else
                    {
                        float x = 0.0f, y = 0.0f, z = 0.0f;
                        landing = PveManager::FindSceneSpot(person, 45.0f, person->GetOrientation(), x, y, z);
                        if (landing == PveManager::SceneLanding::Done)
                            for (Player* bot : cast)
                                bot->TeleportTo(person->GetMapId(), x, y, z, 0.0f);
                    }
                    s.Landed = landing == PveManager::SceneLanding::Done;
                    if (!s.Landed && now - s.Since > 40 * IN_MILLISECONDS)
                        return Finish(s, "no way in");
                    return;
                }
                if (!present)
                {
                    if (now - s.Since > 90 * IN_MILLISECONDS)
                        Finish(s, "they never arrived");
                    return;
                }
                for (AsideCostume const& costume : kAsideCostumes)
                    if (costume.What == s.What && costume.Who < s.Cast.size())
                    {
                        Look& look = g_looks[s.Cast[costume.Who].GetRawValue()];
                        look = Look();
                        look.Display = costume.Display;
                        look.Scale = costume.Scale;
                        if (Player* bot = On(s, costume.Who))
                            PutOn(bot, look);
                    }
                if (s.Script)
                    DressForZone(s);
                for (size_t i = 0; i < s.Cast.size(); ++i)
                    Halt(s, i);
                s.OrderAt = 0;
                return Enter(s, Sketch::Stage::Coming);
            }
            case Sketch::Stage::Coming:
            {
                Player* lead = On(s, 0);
                float const away = lead->GetExactDist2d(person);
                // They have come upon it, or it has come to them.
                if (IsListening(person, away) && lead->IsWithinLOSInMap(person))
                {
                    bool together = true;
                    for (size_t i = 1; i < s.Cast.size(); ++i)
                        together &= On(s, i)->GetExactDist2d(lead) < 14.0f;
                    if (together)
                    {
                        lead->GetPosition(s.X, s.Y, s.Z);
                        s.O = lead->GetAbsoluteAngle(person);
                        s.Cursor = now;
                        TC_LOG_INFO("scripts.tales", "Aside {} ({}) begins for {}, {:.0f} yards off.", s.Id, NameOf(s), s.PersonName, away);
                        Enter(s, Sketch::Stage::Playing);
                        return s.Script ? PlayZoneScene(s) : InfoOf(s.What)->Play(s);
                    }
                }
                if (now - s.Since > 150 * IN_MILLISECONDS || away > 400.0f)
                    return Finish(s, "nobody came by");
                if (now < s.OrderAt)
                    return;
                s.OrderAt = now + 6000;
                float x = 0.0f, y = 0.0f, z = 0.0f;
                if (PveManager::FindSceneSpot(person, 18.0f, person->GetAbsoluteAngle(lead), x, y, z) != PveManager::SceneLanding::Done)
                    return;
                for (size_t i = 0; i < s.Cast.size(); ++i)
                {
                    PveManager::SceneOrder& order = s.Orders[i];
                    order = PveManager::SceneOrder();
                    float const around = 2.1f * float(i);
                    order.X = x + (i ? 2.5f * std::cos(around) : 0.0f);
                    order.Y = y + (i ? 2.5f * std::sin(around) : 0.0f);
                    order.Z = z;
                    order.Face = s.Person;
                    order.Walk = away < 60.0f;
                    Order(s, i);
                }
                return;
            }
            case Sketch::Stage::Playing:
            {
                // Nobody is left to see it.
                Player* lead = On(s, 0);
                bool const watched = person->GetExactDist2d(lead) < 90.0f || PveManager::AnyPersonWithin(lead, 90.0f);
                s.AloneSince = watched ? 0 : s.AloneSince ? s.AloneSince : now;
                if (s.AloneSince && now - s.AloneSince > 8 * IN_MILLISECONDS)
                    return Finish(s, "nobody is watching");
                if (WaitsForThem(s, person, passed))
                {
                    if (s.Held > MINUTE * IN_MILLISECONDS)
                        Finish(s, "they did not stay for it");
                    return;
                }
                if (s.AskUntil)
                {
                    s.Since += passed;
                    if (now < s.AskUntil)
                        return;
                    Answered(s, false);
                }
                if (now - s.Since > 120 * IN_MILLISECONDS)
                    return Finish(s, "it went on too long");
                while (!s.Beats.empty() && s.Beats.front().first <= now)
                {
                    Turn const turn = std::move(s.Beats.front().second);
                    s.Beats.pop_front();
                    if (turn)
                        turn(s);
                }
                if (s.Hook)
                {
                    Turn const hook = s.Hook;       // it may put another in its place
                    hook(s);
                }
                if (!s.Beats.empty() || s.Hook || s.AskUntil)
                    return;
                // And on with the day, away from whoever was looking.
                for (size_t i = 0; i < s.Cast.size(); ++i)
                {
                    Pose(s, i, UNIT_STAND_STATE_STAND);
                    Keep(s, i, EMOTE_ONESHOT_NONE);
                    Go(s, i, -38.0f - 2.0f * float(i), i % 2 ? 9.0f : -9.0f);
                }
                return Enter(s, Sketch::Stage::Leaving);
            }
            case Sketch::Stage::Leaving:
                if (now - s.Since > 13 * IN_MILLISECONDS)
                    Finish(s, "played out");
                return;
            default:
                return;
        }
    }

    bool IsAsideFor(Player const* person)
    {
        return std::any_of(g_sketches.begin(), g_sketches.end(), [person](Sketch const& s)
        {
            if (s.Person == person->GetGUID())
                return true;
            Player* other = Find(s.Person);
            return other && other->GetMapId() == person->GetMapId() && other->GetExactDist2d(person) < 250.0f;
        });
    }

    // Every five seconds: who has had a quiet few minutes.
    void DirectAsides()
    {
        if (!s_cfg.Asides)
            return;
        uint32 const now = Now();
        for (auto const& pair : ObjectAccessor::GetPlayers())
        {
            Player* person = pair.second;
            if (!person || !IsPerson(person) || IsTestPerson(person))
                continue;
            AsideState& state = g_asideStates[person->GetGUID().GetRawValue()];
            auto const later = [&state, now](uint32 from, uint32 to) { state.NextAt = now + urand(from, to) * IN_MILLISECONDS; };
            if (!state.NextAt)
            {
                later(60, 60 + s_cfg.AsideMinMinutes * MINUTE);
                continue;
            }
            if (now < state.NextAt || g_sketches.size() >= s_cfg.AsidesAtOnce)
                continue;
            if (!person->IsAlive() || !InOpenWorld(person) || person->IsInCombat() || person->IsInFlight() || person->isAFK() || person->duel ||
                person->IsBeingTeleported() || person->IsInSanctuary() || person->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_RESTING) ||
                !person->IsOutdoors() || InQuietPlace(person))
            {
                later(15, 30);
                continue;
            }
            // Not on top of a tale, and not two of them side by side.
            bool const busy = IsAsideFor(person) || std::any_of(g_scenes.begin(), g_scenes.end(), [person](Scene const& scene)
            {
                Player* other = scene.Now == Phase::Done ? nullptr : PersonOf(scene);
                return other && other->GetMapId() == person->GetMapId() && other->GetExactDist2d(person) < 250.0f;
            });
            if (busy)
            {
                later(45, 90);
                continue;
            }

            // What this zone has and no other, more often than not.
            if (urand(1, 100) <= s_cfg.ZoneChance)
                if (ZoneScene const* scene = PickZoneScene(person))
                {
                    if (BeginAside(person, Aside::Any, false, scene))
                        later(s_cfg.AsideMinMinutes * MINUTE, s_cfg.AsideMaxMinutes * MINUTE);
                    else
                        later(45, 90);
                    continue;
                }

            std::vector<Aside> open;
            for (AsideInfo const& info : kAsides)
                if (!s_cfg.AsidesOff.count(info.What) && std::find(state.Recent.begin(), state.Recent.end(), info.What) == state.Recent.end())
                    open.push_back(info.What);
            if (open.empty())
            {
                state.Recent.clear();
                continue;
            }
            Aside const what = Trinity::Containers::SelectRandomContainerElement(open);
            if (!BeginAside(person, what, false))
            {
                later(45, 90);
                continue;
            }
            state.Recent.push_back(what);
            if (state.Recent.size() > 18)
                state.Recent.pop_front();
            later(s_cfg.AsideMinMinutes * MINUTE, s_cfg.AsideMaxMinutes * MINUTE);
        }
    }

    void TickAsides(bool on)
    {
        static uint32 peaceAt = 0;
        bool const peace = Now() - peaceAt >= 1000;
        if (peace)
            peaceAt = Now();
        for (Sketch& s : g_sketches)
        {
            if (!on)
                Finish(s, "switched off");
            else
                RunSketch(s);
            if (peace && s.Now != Sketch::Stage::Done)
            {
                KeepPeace(s);
                for (ObjectGuid const& guid : s.Cast)
                    if (Player* bot = Find(guid))
                        LeaveAlone(bot, true);      // and a pet called in the meantime
            }
        }
        TickLeftAlone();
        g_sketches.remove_if([](Sketch const& s) { return s.Now == Sketch::Stage::Done; });
    }
