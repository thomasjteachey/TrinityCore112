/*
 * Centurion: the Pet Garden (map 1700).
 *
 * A walled meadow where the companion pets a player has collected run free: they wander, chase each
 * other, swim and nap. The player pets them, picks fruit from five trees and feeds it to them, and
 * enters them in races against other players' pets.
 *
 * The map is a dungeon, so everybody has a garden of their own and a party shares its leader's; the pets
 * of everyone inside are out together. Nothing about a visit is saved in the instance. What lasts is in
 * the characters database, made at the start when it is missing:
 *
 *   pet_garden       per character: the fruit in the basket, when each tree was last picked, the day of the last prize
 *   pet_garden_pet   per character and pet: its five skills, races and wins, whether it is asked out or kept home
 *
 * The five skills are Run, Swim, Fly, Power and Stamina, 0-100. Each fruit raises one. A kind of pet is
 * gifted in two of them (world table pet_garden_species) and gains more from those fruits. A race has a
 * leg for each skill, over ground made by tools/petgarden/garden.py: COURSE here follows COURSE there.
 *
 * All of a garden lives in its InstanceScript and runs on that map's thread.
 *
 * Off unless Centurion.PetGarden.Enable = 1.
 */

#include "CharacterCache.h"
#include "Chat.h"
#include "Config.h"
#include "Containers.h"
#include "Creature.h"
#include "CreatureAI.h"
#include "DBCStores.h"
#include "DatabaseEnv.h"
#include "GameObject.h"
#include "GameObjectAI.h"
#include "GameTime.h"
#include "InstanceScript.h"
#include "Item.h"
#include "Log.h"
#include "Mail.h"
#include "Map.h"
#include "MiscPackets.h"
#include "MotionMaster.h"
#include "MoveSpline.h"
#include "MoveSplineInit.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "QueryCallback.h"
#include "AsyncCallbackProcessor.h"
#include "Random.h"
#include "ScriptMgr.h"
#include "ScriptedCreature.h"
#include "ScriptedGossip.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "StringFormat.h"
#include "TemporarySummon.h"
#include "WorldSession.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <map>
#include <unordered_map>

namespace
{
    enum Ids : uint32
    {
        MAP_GARDEN          = 1700,

        NPC_KEEPER          = 925700,   // on the outside, and the one inside
        GO_FIRST_FRUIT      = 925701,   // ..925705, in the order of Skill

        TEXT_OUTSIDE        = 925700,
        TEXT_INSIDE         = 925701,
        TEXT_HOW            = 925702,
        TEXT_OWN_PET        = 925703,
        TEXT_OTHER_PET      = 925704,
        TEXT_CHOOSE         = 925705,

        SPELL_HEARTS        = 62011,    // Cosmetic - Love
        SPELL_ZZZ           = 55474,    // Cosmetic - Sleep Zzz
        SPELL_FIREWORK      = 62077,

        FACTION_GARDEN      = 35
    };

    enum Skill : uint8 { RUN, SWIM, FLY, POWER, STAMINA, SKILLS };

    constexpr char const* SKILL_NAMES[SKILLS] = { "Run", "Swim", "Fly", "Power", "Stamina" };
    constexpr char const* FRUIT_NAMES[SKILLS] = { "orange", "melon", "pear", "apple", "banana" };
    constexpr char const* FRUITS_NAMES[SKILLS] = { "oranges", "melons", "pears", "apples", "bananas" };

    constexpr uint32 SKILL_MAX = 100;
    constexpr uint32 GAIN = 3;
    constexpr uint32 GAIN_GIFTED = 5;
    constexpr uint32 BASKET_MAX = 50;
    constexpr size_t LANES = 6;

    // Garden coordinates (x north, y west, yards from the middle) as in garden.py.
    constexpr float CENTRE = -800.0f / 3.0f;
    constexpr float WATER = -0.6f;
    constexpr float SWIM_DEPTH = 0.25f;
    Position const ARRIVAL(CENTRE - 46.0f, CENTRE + 17.0f, 1.6f, 5.9f);
    Position const HOME(-13225.6f, 222.3f, 33.24f, 4.26f);    // beside the keeper in front of the Gurubashi Arena
    constexpr uint32 HOME_MAP = 0;

    struct Leg
    {
        Skill skill;
        float pace;                                     // against running on the flat
        std::vector<G3D::Vector2> points;
        char const* leader;                             // what the keeper calls out when the first one starts it
    };

    std::vector<Leg> const COURSE =
    {
        { RUN,   1.00f, { { -38, 6 }, { -30, 30 }, { -10, 42 }, { 12, 42 }, { 24, 36 } }, nullptr },
        { SWIM,  0.90f, { { 24, 36 }, { 28, 30 }, { 28, -14 }, { 23, -22 } },             "{} is the first one into the water!" },
        { POWER, 0.55f, { { 23, -22 }, { 15, -31 }, { 13, -40 } },                        "{} leads to the cliff!" },
        { RUN,   1.00f, { { 13, -40 }, { 0, -44 }, { -12, -44 } },                        "{} is up on the ledge!" },
        { FLY,   1.25f, { { -12, -44 }, { -38, -6 } },                                    "{} jumps first!" }
    };

    using Skills = std::array<uint32, SKILLS>;

    uint32 Total(Skills const& skills)
    {
        uint32 total = 0;
        for (uint32 skill : skills)
            total += skill;
        return total;
    }

    // ------------------------------------------------------------------------------------- what the realm knows

    struct Species
    {
        Skill first = RUN;
        Skill second = STAMINA;
        bool sleeps = false;                            // its model has a sleeping pose
    };

    struct Companion
    {
        uint32 spell = 0;
        uint32 entry = 0;
        std::string name;
    };

    std::unordered_map<uint32 /*entry*/, Species> _species;
    std::unordered_map<uint32 /*spell*/, Companion> _companions;
    std::vector<uint32 /*spell*/> _companionSpells;

    bool Enabled() { return sConfigMgr->GetBoolDefault("Centurion.PetGarden.Enable", false, true); }
    uint32 MaxPets() { return uint32(std::clamp(sConfigMgr->GetIntDefault("Centurion.PetGarden.MaxPets", 12, true), 1, 30)); }
    uint32 FruitSeconds() { return uint32(std::clamp(sConfigMgr->GetIntDefault("Centurion.PetGarden.FruitMinutes", 120, true), 1, 10080)) * MINUTE; }
    uint32 FruitMax() { return uint32(std::clamp(sConfigMgr->GetIntDefault("Centurion.PetGarden.FruitPerTree", 3, true), 1, 20)); }
    uint32 PrizeItem() { return uint32(std::max(sConfigMgr->GetIntDefault("Centurion.PetGarden.PrizeItem", 204200, true), 0)); }

    Species SpeciesOf(uint32 entry)
    {
        auto itr = _species.find(entry);
        return itr != _species.end() ? itr->second : Species();
    }

    uint32 Today() { return uint32(GameTime::GetGameTime() / DAY); }

    // ------------------------------------------------------------------------------------------- the lie of it

    float EllipseOf(float x, float y, float cx, float cy, float rx, float ry)
    {
        return std::hypot((x - cx) / rx, (y - cy) / ry);
    }

    bool OnLawn(float x, float y)
    {
        return EllipseOf(x, y, 0, 0, 57, 65) < 0.84f && EllipseOf(x, y, 30, 10, 17, 27) > 1.3f && y > -28.0f;
    }

    struct Trail
    {
        Movement::PointsArray points;
        bool swim = false;
    };

    // Straight lines along the ground through the given points, cut where they enter or leave the water.
    void LayTrails(Creature const* pet, std::vector<G3D::Vector2> const& through, std::deque<Trail>& out)
    {
        Trail trail;
        bool first = true;
        auto put = [&](float x, float y)
        {
            float const worldX = CENTRE + x, worldY = CENTRE + y;
            float z = pet->GetMap()->GetHeight(pet->GetPhaseMask(), worldX, worldY, 30.0f, true, 60.0f);
            if (z <= INVALID_HEIGHT)
                z = pet->GetPositionZ();
            bool const swim = z < WATER - 0.4f;
            if (swim)
                z = WATER - SWIM_DEPTH;

            G3D::Vector3 const point(worldX, worldY, z);
            if (!first && swim != trail.swim)
            {
                trail.points.push_back(point);
                out.push_back(trail);
                trail.points.clear();
            }
            first = false;
            trail.swim = swim;
            trail.points.push_back(point);
        };

        for (size_t i = 0; i + 1 < through.size(); ++i)
        {
            G3D::Vector2 const step = through[i + 1] - through[i];
            uint32 const pieces = std::max(1, int32(step.length() / 1.8f));
            for (uint32 piece = i ? 1 : 0; piece <= pieces; ++piece)
                put(through[i].x + step.x * piece / pieces, through[i].y + step.y * piece / pieces);
        }

        if (trail.points.size() > 1)
            out.push_back(trail);
    }

    void Follow(Creature* pet, Trail const& trail, float speed, bool fly = false)
    {
        pet->SetSwim(trail.swim);
        Movement::MoveSplineInit init(pet);
        init.MovebyPath(trail.points);
        init.SetVelocity(speed);
        init.SetWalk(!fly && !trail.swim && speed < 3.5f);
        if (fly)
            init.SetFly();
        init.Launch();
    }

    // ---------------------------------------------------------------------------------------------------- pets

    struct PetRecord
    {
        Skills skills = {};
        uint32 races = 0;
        uint32 wins = 0;
        uint8 wish = 0;                                 // 0 no wish, 1 out, 2 at home
    };

    struct Visitor
    {
        bool loaded = false;
        std::map<uint32 /*entry*/, PetRecord> pets;
        std::map<uint32 /*entry*/, uint32 /*spell*/> owned;
        std::map<uint32 /*entry*/, ObjectGuid> out;
        std::array<uint32, SKILLS> basket = {};
        std::array<uint32, SKILLS> picked = {};         // unix time up to which each tree's fruit is taken
        uint32 prizeDay = 0;
    };

    struct instance_pet_garden;

    struct GardenPetAI : public CreatureAI
    {
        GardenPetAI(Creature* creature, instance_pet_garden* garden, ObjectGuid owner, uint32 spell, bool guest)
            : CreatureAI(creature), Garden(garden), Owner(owner), Spell(spell), Guest(guest) { }

        void InitializeAI() override
        {
            me->SetReactState(REACT_PASSIVE);
            me->GetMotionMaster()->Clear();
            me->GetMotionMaster()->MoveIdle();
        }

        void MoveInLineOfSight(Unit* /*who*/) override { }
        void AttackStart(Unit* /*target*/) override { }
        void EnterEvadeMode(EvadeReason /*why*/) override { }
        void OnCharmed(bool /*isNew*/) override { }

        bool OnGossipHello(Player* player) override;
        bool OnGossipSelect(Player* player, uint32 menuId, uint32 gossipListId) override;
        void UpdateAI(uint32 diff) override;

        void Wake()
        {
            if (!Napping)
                return;

            Napping = false;
            me->RemoveAurasDueToSpell(SPELL_ZZZ);
            me->SetStandState(UNIT_STAND_STATE_STAND);
        }

        // Stops what it is doing and looks at them for a moment.
        void Attend(Unit const* who)
        {
            if (Racing)
                return;

            Wake();
            Trails.clear();
            me->StopMoving();
            me->SetFacingToObject(who);
            Next = 12 * IN_MILLISECONDS;
        }

        void Hop(float high = 6.0f)
        {
            if (!me->HasUnitMovementFlag(MOVEMENTFLAG_SWIMMING))
                me->GetMotionMaster()->MoveJump(me->GetPosition(), 0.5f, high);
        }

        void GoTo(float x, float y, float speed)
        {
            Trails.clear();
            LayTrails(me, { { me->GetPositionX() - CENTRE, me->GetPositionY() - CENTRE }, { x, y } }, Trails);
            Speed = speed;
        }

        instance_pet_garden* Garden;
        ObjectGuid Owner;
        uint32 Spell;
        bool Guest;                                     // here for one race only
        bool Racing = false;
        bool Cheered = false;

        std::deque<Trail> Trails;
        float Speed = 2.0f;
        uint32 Next = 0;
        bool Napping = false;
    };

    // --------------------------------------------------------------------------------------------------- races

    struct Racer
    {
        ObjectGuid guid;
        ObjectGuid owner;
        std::string name;                               // "Mojo", or "Mojo (Baku)" when it is somebody's
        Skills skills = {};
        bool cheered = false;
        size_t leg = 0;
        std::deque<Trail> trails;
        float speed = 0.0f;
        uint32 time = 0;                                // when it came in, 0 while it runs
    };

    enum class RaceStage : uint8 { None, Lineup, Countdown, Running, Over };

    struct instance_pet_garden : public InstanceScript
    {
        explicit instance_pet_garden(InstanceMap* map) : InstanceScript(map) { }

        // Nothing to keep: the garden is the same every time.
        std::string GetSaveData() override { return std::string(); }
        void Load(char const* /*data*/) override { }

        void OnCreatureCreate(Creature* creature) override
        {
            if (creature->GetEntry() == NPC_KEEPER)
                _keeper = creature->GetGUID();
        }

        void OnPlayerEnter(Player* player) override
        {
            if (player->GetSession()->IsVirtualSession())
                return;

            // It is always a bright afternoon here. Every change of map sends the real time again.
            WorldPackets::Misc::LoginSetTimeSpeed afternoon;
            afternoon.NewSpeed = 0.00001f;
            afternoon.GameTime = *GameTime::GetWowTime();
            afternoon.GameTime.SetHour(14);
            afternoon.GameTime.SetMinute(0);
            player->SendDirectMessage(afternoon.Write());

            Visitor& visitor = _visitors[player->GetGUID()];
            visitor = Visitor();
            for (auto const& [spell, state] : player->GetSpellMap())
                if (state.state != PLAYERSPELL_REMOVED && state.active && !state.disabled)
                    if (auto itr = _companions.find(spell); itr != _companions.end())
                        visitor.owned.emplace(itr->second.entry, spell);

            // One question for both tables: the character's own row comes as pet 0.
            _queries.AddCallback(CharacterDatabase.AsyncQuery(Trinity::StringFormat(
                "SELECT pet, run, swim, fly, power, stamina, races, wins, wish, 0, 0, 0 FROM pet_garden_pet WHERE guid = {0} "
                "UNION ALL SELECT 0, fruit0, fruit1, fruit2, fruit3, fruit4, picked0, picked1, picked2, picked3, picked4, prize_day FROM pet_garden WHERE guid = {0}",
                player->GetGUID().GetCounter()).c_str()).WithCallback([this, guid = player->GetGUID()](QueryResult result) { Welcome(guid, result); }));
        }

        void OnPlayerLeave(Player* player) override
        {
            auto itr = _visitors.find(player->GetGUID());
            if (itr == _visitors.end())
                return;

            for (auto const& [entry, guid] : itr->second.out)
                if (Creature* pet = instance->GetCreature(guid))
                    pet->DespawnOrUnsummon();
            _visitors.erase(itr);

            _entered.erase(std::remove_if(_entered.begin(), _entered.end(), [&](Racer const& racer) { return racer.owner == player->GetGUID(); }), _entered.end());
            if (_visitors.empty())
                EndRace();
        }

        void Update(uint32 diff) override
        {
            _queries.ProcessReadyCallbacks();
            UpdateRace(diff);
        }

        // ------------------------------------------------------------------------------------------ the visitors

        Visitor* Find(Player const* player)
        {
            auto itr = _visitors.find(player->GetGUID());
            return itr != _visitors.end() && itr->second.loaded ? &itr->second : nullptr;
        }

        void Welcome(ObjectGuid guid, QueryResult result)
        {
            Player* player = instance->GetPlayer(guid);
            auto itr = _visitors.find(guid);
            if (!player || itr == _visitors.end())
                return;

            Visitor& visitor = itr->second;
            // A first visit finds every tree full.
            visitor.picked.fill(uint32(GameTime::GetGameTime()) - FruitMax() * FruitSeconds());
            if (result)
            {
                do
                {
                    Field* fields = result->Fetch();
                    auto number = [&](uint32 field) { return uint32(fields[field].GetInt64()); };
                    if (uint32 const pet = number(0))
                    {
                        PetRecord& record = visitor.pets[pet];
                        for (uint8 skill = 0; skill < SKILLS; ++skill)
                            record.skills[skill] = std::min(number(1 + skill), SKILL_MAX);
                        record.races = number(6);
                        record.wins = number(7);
                        record.wish = uint8(number(8));
                    }
                    else
                    {
                        for (uint8 skill = 0; skill < SKILLS; ++skill)
                        {
                            visitor.basket[skill] = std::min(number(1 + skill), BASKET_MAX);
                            visitor.picked[skill] = number(6 + skill);
                        }
                        visitor.prizeDay = number(11);
                    }
                } while (result->NextRow());
            }
            visitor.loaded = true;

            // Those asked out first, then the ones that were raised, then whoever turns up.
            std::vector<uint32> order;
            for (auto const& [entry, spell] : visitor.owned)
                if (visitor.pets[entry].wish != 2)
                    order.push_back(entry);
            Trinity::Containers::RandomShuffle(order);
            std::stable_sort(order.begin(), order.end(), [&](uint32 left, uint32 right)
            {
                PetRecord const& a = visitor.pets[left];
                PetRecord const& b = visitor.pets[right];
                return std::make_pair(a.wish, Total(a.skills)) > std::make_pair(b.wish, Total(b.skills));
            });
            if (order.size() > MaxPets())
                order.resize(MaxPets());
            for (uint32 entry : order)
                BringOut(player, visitor, entry);

            if (visitor.owned.empty())
                ChatHandler(player->GetSession()).SendSysMessage("You have no companion pets yet. GamBot, in front of the Gurubashi Arena, sells random ones.");
        }

        Creature* Summon(uint32 entry, uint32 spell, ObjectGuid owner, G3D::Vector2 const& at, bool guest)
        {
            float const x = CENTRE + at.x, y = CENTRE + at.y;
            float const z = instance->GetHeight(PHASEMASK_NORMAL, x, y, 30.0f, true, 60.0f);
            TempSummon* pet = instance->SummonCreature(entry, Position(x, y, z, frand(0.0f, 2.0f * float(M_PI))), nullptr, 0, nullptr, spell);
            if (!pet)
                return nullptr;

            // The client reads "<Name>'s Companion" off these two.
            pet->SetCreatorGUID(owner);
            pet->SetCreatedBySpell(spell);
            pet->SetFaction(FACTION_GARDEN);
            pet->SetImmuneToAll(true);
            pet->ReplaceAllNpcFlags(guest ? UNIT_NPC_FLAG_NONE : UNIT_NPC_FLAG_GOSSIP);
            pet->AIM_Initialize(new GardenPetAI(pet, this, owner, spell, guest));
            return pet;
        }

        void BringOut(Player* player, Visitor& visitor, uint32 entry)
        {
            if (visitor.out.count(entry))
                return;

            G3D::Vector2 at;
            do
                at = { frand(-45.0f, 25.0f), frand(-26.0f, 52.0f) };
            while (!OnLawn(at.x, at.y));

            if (Creature* pet = Summon(entry, visitor.owned[entry], player->GetGUID(), at, false))
                visitor.out[entry] = pet->GetGUID();
        }

        bool SendHome(Visitor& visitor, uint32 entry)
        {
            auto itr = visitor.out.find(entry);
            if (itr == visitor.out.end() || IsEntered(itr->second))
                return false;

            if (Creature* pet = instance->GetCreature(itr->second))
                pet->DespawnOrUnsummon();
            visitor.out.erase(itr);
            return true;
        }

        void SavePet(Player const* player, uint32 entry, PetRecord const& record)
        {
            CharacterDatabase.Execute(Trinity::StringFormat(
                "REPLACE INTO pet_garden_pet (guid, pet, run, swim, fly, power, stamina, races, wins, wish) VALUES ({}, {}, {}, {}, {}, {}, {}, {}, {}, {})",
                player->GetGUID().GetCounter(), entry, record.skills[RUN], record.skills[SWIM], record.skills[FLY], record.skills[POWER], record.skills[STAMINA],
                record.races, record.wins, uint32(record.wish)).c_str());
        }

        void SaveVisitor(Player const* player, Visitor const& visitor)
        {
            CharacterDatabase.Execute(Trinity::StringFormat(
                "REPLACE INTO pet_garden (guid, fruit0, fruit1, fruit2, fruit3, fruit4, picked0, picked1, picked2, picked3, picked4, prize_day) "
                "VALUES ({}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {})", player->GetGUID().GetCounter(),
                visitor.basket[0], visitor.basket[1], visitor.basket[2], visitor.basket[3], visitor.basket[4],
                visitor.picked[0], visitor.picked[1], visitor.picked[2], visitor.picked[3], visitor.picked[4], visitor.prizeDay).c_str());
        }

        // ---------------------------------------------------------------------------------------------- the trees

        void Pick(Player* player, Skill skill)
        {
            Visitor* visitor = Find(player);
            if (!visitor)
                return;

            ChatHandler chat(player->GetSession());
            uint32 const now = uint32(GameTime::GetGameTime());
            uint32 const grow = FruitSeconds();
            uint32& picked = visitor->picked[skill];
            // A tree holds no more than its share, however long nobody came.
            picked = std::max(std::min(picked, now), now - std::min(now, FruitMax() * grow));
            uint32 const ripe = std::min((now - picked) / grow, BASKET_MAX - std::min(visitor->basket[skill], BASKET_MAX));
            if (!ripe)
            {
                if (visitor->basket[skill] >= BASKET_MAX)
                    chat.PSendSysMessage("Your basket is full of %s. Feed some to your pets first.", FRUITS_NAMES[skill]);
                else
                {
                    uint32 const minutes = (picked + grow - now + MINUTE - 1) / MINUTE;
                    chat.PSendSysMessage("Nothing is ripe here yet. The next %s takes %u more minute%s.", FRUIT_NAMES[skill], minutes, minutes == 1 ? "" : "s");
                }
                return;
            }

            picked += ripe * grow;
            visitor->basket[skill] += ripe;
            SaveVisitor(player, *visitor);
            player->HandleEmoteCommand(EMOTE_ONESHOT_LOOT);
            chat.PSendSysMessage("You pick %u %s. Talk to one of your pets to feed it: %s raise %s.", ripe, ripe == 1 ? FRUIT_NAMES[skill] : FRUITS_NAMES[skill], FRUITS_NAMES[skill], SKILL_NAMES[skill]);
        }

        void Feed(Player* player, Creature* pet, GardenPetAI& ai, Skill skill)
        {
            Visitor* visitor = Find(player);
            if (!visitor || ai.Owner != player->GetGUID() || !visitor->basket[skill])
                return;

            uint32 const entry = pet->GetEntry();
            PetRecord& record = visitor->pets[entry];
            uint32& value = record.skills[skill];
            if (value >= SKILL_MAX)
                return;

            Species const species = SpeciesOf(entry);
            uint32 const before = value;
            value = std::min(value + (species.first == skill || species.second == skill ? GAIN_GIFTED : GAIN), SKILL_MAX);
            --visitor->basket[skill];
            SavePet(player, entry, record);
            SaveVisitor(player, *visitor);

            ai.Attend(player);
            ai.Hop();
            ChatHandler(player->GetSession()).PSendSysMessage("%s eats the %s: %s %u -> %u.", pet->GetName().c_str(), FRUIT_NAMES[skill], SKILL_NAMES[skill], before, value);
        }

        // ---------------------------------------------------------------------------------------------- the race

        Creature* Keeper() { return instance->GetCreature(_keeper); }

        void Call(std::string const& text)
        {
            if (Creature* keeper = Keeper())
                keeper->Say(text, LANG_UNIVERSAL);
        }

        bool IsEntered(ObjectGuid pet) const
        {
            return std::any_of(_entered.begin(), _entered.end(), [&](Racer const& racer) { return racer.guid == pet; });
        }

        bool CanEnter(ObjectGuid player) const
        {
            if (_stage != RaceStage::None && _stage != RaceStage::Lineup)
                return false;
            return _entered.size() < LANES && std::none_of(_entered.begin(), _entered.end(), [&](Racer const& racer) { return racer.owner == player; });
        }

        void Enter(Player* player, Creature* pet, GardenPetAI& ai)
        {
            Visitor* visitor = Find(player);
            if (!visitor || ai.Owner != player->GetGUID() || !CanEnter(player->GetGUID()))
                return;

            Racer racer;
            racer.guid = pet->GetGUID();
            racer.owner = player->GetGUID();
            racer.name = pet->GetName() + " (" + player->GetName() + ")";
            racer.skills = visitor->pets[pet->GetEntry()].skills;
            racer.cheered = std::exchange(ai.Cheered, false);
            _entered.push_back(racer);

            ai.Wake();
            ai.Racing = true;
            ai.GoTo(LanePoint({ -38, 6 }, _entered.size() - 1).x, LanePoint({ -38, 6 }, _entered.size() - 1).y, 7.0f);

            if (_stage == RaceStage::None)
            {
                _stage = RaceStage::Lineup;
                // Alone there is nobody to wait for.
                _timer = _visitors.size() > 1 ? 15 * IN_MILLISECONDS : 6 * IN_MILLISECONDS;
                Call(_visitors.size() > 1 ? racer.name + " is at the start line! The race begins in 15 seconds, bring your pets!" : racer.name + " is at the start line! Let me find somebody to race.");
                FindRivals(player->GetGUID(), Total(racer.skills));
            }
            else
                Call(racer.name + " joins the race!");
        }

        // Pets other players raised, about as good as this one.
        void FindRivals(ObjectGuid player, uint32 total)
        {
            _rivals.clear();
            _around = total;
            _queries.AddCallback(CharacterDatabase.AsyncQuery(Trinity::StringFormat(
                "SELECT p.guid, p.pet, p.run, p.swim, p.fly, p.power, p.stamina, c.name FROM pet_garden_pet p JOIN characters c ON c.guid = p.guid "
                "WHERE p.guid <> {} AND p.run + p.swim + p.fly + p.power + p.stamina BETWEEN {} AND {} ORDER BY RAND() LIMIT {}",
                player.GetCounter(), std::max<int32>(1, int32(total) - 40), total + 40, LANES).c_str()).WithCallback([this](QueryResult result)
            {
                if (!result)
                    return;

                do
                {
                    Field* fields = result->Fetch();
                    Rival rival;
                    rival.owner = ObjectGuid::Create<HighGuid::Player>(fields[0].GetUInt32());
                    rival.entry = fields[1].GetUInt32();
                    for (uint8 skill = 0; skill < SKILLS; ++skill)
                        rival.skills[skill] = fields[2 + skill].GetUInt32();
                    rival.ownerName = fields[7].GetString();
                    _rivals.push_back(rival);
                } while (result->NextRow());
            }));
        }

        static G3D::Vector2 LanePoint(G3D::Vector2 const& at, size_t lane)
        {
            G3D::Vector2 const inward = -at / std::max(1.0f, at.length());
            return at + inward * ((float(lane) - float(LANES - 1) / 2.0f) * 1.2f);
        }

        void FillLanes()
        {
            for (Rival const& rival : _rivals)
            {
                if (_entered.size() >= LANES)
                    break;

                auto companion = std::find_if(_companions.begin(), _companions.end(), [&](auto const& pair) { return pair.second.entry == rival.entry; });
                if (companion == _companions.end() || _visitors.count(rival.owner))
                    continue;

                AddGuest(companion->second, rival.owner, companion->second.name + " (" + rival.ownerName + ")", rival.skills);
            }

            // Nobody's pets for the lanes that are left, a little worse or better than the one that asked.
            for (uint32 tries = 0; _entered.size() < LANES && !_companionSpells.empty() && tries < 40; ++tries)
            {
                Companion const& companion = _companions[Trinity::Containers::SelectRandomContainerElement(_companionSpells)];
                if (std::any_of(_entered.begin(), _entered.end(), [&](Racer const& racer) { return racer.guid.GetEntry() == companion.entry; }))
                    continue;

                Skills skills;
                for (uint32& skill : skills)
                    skill = uint32(std::clamp(int32(_around / SKILLS) + irand(-12, 8), 0, int32(SKILL_MAX)));
                AddGuest(companion, ObjectGuid::Empty, companion.name, skills);
            }
        }

        void AddGuest(Companion const& companion, ObjectGuid owner, std::string name, Skills const& skills)
        {
            Creature* pet = Summon(companion.entry, companion.spell, owner, LanePoint({ -38, 6 }, _entered.size()), true);
            if (!pet)
                return;

            ENSURE_AI(GardenPetAI, pet->AI())->Racing = true;
            pet->SetFacingTo(float(M_PI) / 2.0f);

            Racer racer;
            racer.guid = pet->GetGUID();
            racer.owner = owner;
            racer.name = std::move(name);
            racer.skills = skills;
            _entered.push_back(racer);
        }

        void StartLeg(Racer& racer, size_t lane, Creature* pet)
        {
            Leg const& leg = COURSE[racer.leg];
            std::vector<G3D::Vector2> points;
            points.emplace_back(pet->GetPositionX() - CENTRE, pet->GetPositionY() - CENTRE);
            for (size_t i = 1; i < leg.points.size(); ++i)
                points.push_back(LanePoint(leg.points[i], lane));

            racer.speed = (4.0f + 0.055f * racer.skills[leg.skill]) * leg.pace * frand(0.93f, 1.07f);
            if (racer.cheered)
                racer.speed *= 1.04f;
            // The second half tires those without stamina.
            if (racer.leg >= 2)
                racer.speed *= 0.8f + 0.002f * racer.skills[STAMINA];

            racer.trails.clear();
            if (leg.skill == FLY)
            {
                G3D::Vector3 const from(pet->GetPositionX(), pet->GetPositionY(), pet->GetPositionZ());
                G3D::Vector2 const to = points.back();
                G3D::Vector3 const down(CENTRE + to.x, CENTRE + to.y, instance->GetHeight(PHASEMASK_NORMAL, CENTRE + to.x, CENTRE + to.y, 30.0f, true, 60.0f));
                Trail glide;
                for (float part : { 0.0f, 0.2f, 0.45f, 0.7f, 1.0f })
                    glide.points.push_back(from.lerp(down, part) + G3D::Vector3(0, 0, 7.0f * part * (1.0f - part) * (1.6f - part)));
                racer.trails.push_back(glide);
            }
            else
                LayTrails(pet, points, racer.trails);

            if (leg.leader && _leaders == racer.leg)
            {
                ++_leaders;
                Call(Trinity::StringFormat(fmt::runtime(leg.leader), racer.name));
            }
        }

        void UpdateRace(uint32 diff)
        {
            if (_stage == RaceStage::None)
                return;

            _timer -= std::min(_timer, diff);
            switch (_stage)
            {
                case RaceStage::Lineup:
                    if (_timer)
                        return;
                    if (_entered.empty())
                    {
                        EndRace();
                        return;
                    }
                    FillLanes();
                    for (Racer const& racer : _entered)
                        if (Creature* pet = instance->GetCreature(racer.guid))
                            pet->SetFacingTo(float(M_PI) / 2.0f);
                    _stage = RaceStage::Countdown;
                    _count = 4;
                    break;
                case RaceStage::Countdown:
                    if (_timer)
                        return;
                    _timer = IN_MILLISECONDS;
                    if (--_count)
                    {
                        Shout(std::to_string(_count) + "...");
                        return;
                    }
                    Shout("Go!");
                    _stage = RaceStage::Running;
                    _clock = 0;
                    _leaders = 1;
                    _places.clear();
                    for (size_t lane = 0; lane < _entered.size(); ++lane)
                        if (Creature* pet = instance->GetCreature(_entered[lane].guid))
                            StartLeg(_entered[lane], lane, pet);
                    break;
                case RaceStage::Running:
                    _clock += diff;
                    UpdateRunning();
                    break;
                case RaceStage::Over:
                    if (!_timer)
                        EndRace();
                    break;
                default:
                    break;
            }
        }

        void UpdateRunning()
        {
            bool allIn = true;
            for (size_t lane = 0; lane < _entered.size(); ++lane)
            {
                Racer& racer = _entered[lane];
                Creature* pet = racer.time ? nullptr : instance->GetCreature(racer.guid);
                if (!pet)
                    continue;

                allIn = false;
                if (!pet->movespline->Finalized())
                    continue;

                if (racer.trails.empty())
                {
                    if (++racer.leg >= COURSE.size())
                    {
                        CrossLine(racer, pet);
                        continue;
                    }
                    StartLeg(racer, lane, pet);
                }

                Follow(pet, racer.trails.front(), racer.speed, COURSE[racer.leg].skill == FLY);
                racer.trails.pop_front();
            }

            // Two minutes is far more than the slowest pet needs.
            if (allIn || _clock > 2 * MINUTE * IN_MILLISECONDS)
                Results();
        }

        void CrossLine(Racer& racer, Creature* pet)
        {
            racer.time = std::max(_clock, 1u);
            _places.push_back(racer);

            // On past the line, out of the others' way.
            GardenPetAI* ai = ENSURE_AI(GardenPetAI, pet->AI());
            ai->GoTo(-40.0f + 2.0f * _places.size(), 9.0f + 1.5f * _places.size(), 4.0f);
            if (_places.size() > 1)
                return;

            pet->CastSpell(pet, SPELL_HEARTS, true);
            if (Creature* keeper = Keeper())
                keeper->CastSpell(keeper, SPELL_FIREWORK, true);
            Shout(racer.name + " wins!");
        }

        void Results()
        {
            std::string board = "The finish:";
            for (size_t place = 0; place < _places.size(); ++place)
                board += Trinity::StringFormat(" {}. {} {:.1f}s{}", place + 1, _places[place].name, _places[place].time / 1000.0f, place + 1 < _places.size() ? "," : ".");
            for (auto const& [guid, visitor] : _visitors)
                if (Player* player = instance->GetPlayer(guid))
                    ChatHandler(player->GetSession()).SendSysMessage(board.c_str());

            for (Racer const& racer : _entered)
            {
                Player* player = racer.owner ? instance->GetPlayer(racer.owner) : nullptr;
                Visitor* visitor = player ? Find(player) : nullptr;
                Creature* pet = visitor ? instance->GetCreature(racer.guid) : nullptr;
                if (!pet)
                    continue;

                PetRecord& record = visitor->pets[pet->GetEntry()];
                ++record.races;
                if (!_places.empty() && _places.front().guid == racer.guid)
                {
                    ++record.wins;
                    Reward(player, *visitor);
                }
                SavePet(player, pet->GetEntry(), record);
            }

            _stage = RaceStage::Over;
            _timer = 8 * IN_MILLISECONDS;
        }

        // The first win of each day is worth a random pet.
        void Reward(Player* player, Visitor& visitor)
        {
            uint32 const item = PrizeItem();
            if (visitor.prizeDay == Today() || !item || !sObjectMgr->GetItemTemplate(item))
                return;

            visitor.prizeDay = Today();
            SaveVisitor(player, visitor);
            ChatHandler(player->GetSession()).SendSysMessage("Your first win of the day: here is a new friend!");

            ItemPosCountVec dest;
            if (player->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, item, 1) == EQUIP_ERR_OK)
            {
                player->AddItem(item, 1);
                return;
            }

            // The bags are full: by mail.
            if (Item* prize = Item::CreateItem(item, 1, player))
            {
                CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
                prize->SaveToDB(trans);
                MailDraft("Your prize", "Your bags were full, so I am sending your new friend this way. See you in the garden!")
                    .AddItem(prize).SendMailTo(trans, player, MailSender(MAIL_CREATURE, NPC_KEEPER));
                CharacterDatabase.CommitTransaction(trans);
                ChatHandler(player->GetSession()).SendSysMessage("Your bags are full: the prize is in your mailbox.");
            }
        }

        void EndRace()
        {
            for (Racer const& racer : _entered)
            {
                Creature* pet = instance->GetCreature(racer.guid);
                if (!pet)
                    continue;

                GardenPetAI* ai = ENSURE_AI(GardenPetAI, pet->AI());
                ai->Racing = false;
                ai->Next = 3 * IN_MILLISECONDS;
                pet->SetSwim(false);
                if (ai->Guest)
                    pet->DespawnOrUnsummon();
            }
            _entered.clear();
            _rivals.clear();
            _places.clear();
            _stage = RaceStage::None;
            _timer = 0;
        }

        void Shout(std::string const& text)
        {
            Call(text);
            for (auto const& [guid, visitor] : _visitors)
                if (Player* player = instance->GetPlayer(guid))
                    player->GetSession()->SendAreaTriggerMessage("%s", text.c_str());
        }

        // Somebody else's pet near this one, to play with.
        Creature* Playmate(Creature const* pet)
        {
            std::vector<Creature*> near;
            for (auto const& [guid, visitor] : _visitors)
                for (auto const& [entry, other] : visitor.out)
                    if (other != pet->GetGUID())
                        if (Creature* mate = instance->GetCreature(other))
                            if (mate->IsWithinDist(pet, 30.0f) && !ENSURE_AI(GardenPetAI, mate->AI())->Racing && !ENSURE_AI(GardenPetAI, mate->AI())->Napping)
                                near.push_back(mate);
            return near.empty() ? nullptr : Trinity::Containers::SelectRandomContainerElement(near);
        }

        struct Rival
        {
            ObjectGuid owner;
            uint32 entry = 0;
            Skills skills = {};
            std::string ownerName;
        };

        std::map<ObjectGuid, Visitor> _visitors;
        QueryCallbackProcessor _queries;
        ObjectGuid _keeper;

        RaceStage _stage = RaceStage::None;
        uint32 _timer = 0;
        uint32 _count = 0;
        uint32 _clock = 0;
        uint32 _around = 0;
        size_t _leaders = 0;
        std::vector<Racer> _entered;
        std::vector<Racer> _places;
        std::vector<Rival> _rivals;
    };

    instance_pet_garden* GardenOf(WorldObject const* object)
    {
        if (object->GetMapId() != MAP_GARDEN)
            return nullptr;
        InstanceMap* map = object->GetMap()->ToInstanceMap();
        return map ? static_cast<instance_pet_garden*>(map->GetInstanceScript()) : nullptr;
    }

    // ------------------------------------------------------------------------------------- what pets do all day

    enum PetActions : uint32 { ACTION_PET = 1, ACTION_RACE, ACTION_BACK, ACTION_FEED = 10 };

    void GardenPetAI::UpdateAI(uint32 diff)
    {
        // A racer on the course is driven by the garden; Trails only take it to the start and away from the finish.
        if (!Trails.empty())
        {
            if (me->movespline->Finalized())
            {
                Follow(me, Trails.front(), Speed);
                Trails.pop_front();
            }
            return;
        }

        if (Racing)
            return;

        if (Next > diff)
        {
            Next -= diff;
            return;
        }

        if (!me->movespline->Finalized())
            return;

        Next = urand(2000, 7000);
        if (Napping)
        {
            Wake();
            return;
        }

        bool const wet = me->GetPositionZ() < WATER;
        Species const species = SpeciesOf(me->GetEntry());
        uint32 const roll = urand(0, 99);

        // Its owner is near: come and look.
        if (!wet && roll < 14)
            if (Player* owner = ObjectAccessor::GetPlayer(*me, Owner))
                if (me->IsWithinDist(owner, 25.0f) && !me->IsWithinDist(owner, 4.0f))
                {
                    Position const beside = owner->GetNearPosition(2.5f, frand(-1.2f, 1.2f));
                    if (OnLawn(beside.GetPositionX() - CENTRE, beside.GetPositionY() - CENTRE))
                    {
                        GoTo(beside.GetPositionX() - CENTRE, beside.GetPositionY() - CENTRE, 5.5f);
                        return;
                    }
                }

        // Chase a friend.
        if (!wet && roll < 34)
            if (Creature* mate = Garden->Playmate(me))
                if (OnLawn(mate->GetPositionX() - CENTRE, mate->GetPositionY() - CENTRE))
                {
                    Position const beside = mate->GetNearPosition(1.5f, frand(0.0f, 6.0f));
                    GoTo(beside.GetPositionX() - CENTRE, beside.GetPositionY() - CENTRE, 7.0f);
                    Next = 1500;
                    return;
                }

        if (!wet && roll < 44)
        {
            Hop();
            return;
        }

        if (!wet && roll < 54 && species.sleeps)
        {
            Napping = true;
            me->SetStandState(UNIT_STAND_STATE_SLEEP);
            me->CastSpell(me, SPELL_ZZZ, true);
            Next = urand(15000, 40000);
            return;
        }

        // A swim, for those who like the water.
        bool const swimmer = species.first == SWIM || species.second == SWIM;
        if (roll > (swimmer ? 70u : 97u))
        {
            float const angle = frand(0.0f, 2.0f * float(M_PI)), part = frand(0.0f, 0.7f);
            GoTo(30.0f + 17.0f * part * std::cos(angle), 10.0f + 27.0f * part * std::sin(angle), 3.0f);
            return;
        }

        // Anywhere, mostly not far.
        float const x = me->GetPositionX() - CENTRE, y = me->GetPositionY() - CENTRE;
        for (uint32 tries = 0; tries < 12; ++tries)
        {
            float const reach = wet ? 40.0f : 18.0f;
            float const toX = x + frand(-reach, reach), toY = y + frand(-reach, reach);
            if (OnLawn(toX, toY))
            {
                GoTo(toX, toY, roll & 1 ? 2.2f : 5.5f);
                return;
            }
        }
    }

    bool GardenPetAI::OnGossipHello(Player* player)
    {
        Visitor* visitor = Garden->Find(player);
        if (!visitor || Racing)
            return true;

        Attend(player);
        ClearGossipMenuFor(player);
        bool const own = Owner == player->GetGUID();
        AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Pet it.", GOSSIP_SENDER_MAIN, ACTION_PET);
        if (own)
        {
            PetRecord const& record = visitor->pets[me->GetEntry()];
            Species const species = SpeciesOf(me->GetEntry());
            for (uint8 skill = 0; skill < SKILLS; ++skill)
            {
                bool const gifted = species.first == skill || species.second == skill;
                std::string line = Trinity::StringFormat("{}: {}{}", SKILL_NAMES[skill], record.skills[skill], gifted ? " |cff1a7a1a(gifted)|r" : "");
                if (record.skills[skill] >= SKILL_MAX)
                    line += " - as good as it gets";
                else if (visitor->basket[skill])
                    line += Trinity::StringFormat(" - feed it {} (+{}, you have {})", FRUIT_NAMES[skill] == std::string("orange") || FRUIT_NAMES[skill] == std::string("apple") ? std::string("an ") + FRUIT_NAMES[skill] : std::string("a ") + FRUIT_NAMES[skill], gifted ? GAIN_GIFTED : GAIN, visitor->basket[skill]);
                else
                    line += Trinity::StringFormat(" - you have no {}", FRUITS_NAMES[skill]);
                AddGossipItemFor(player, GOSSIP_ICON_INTERACT_1, line, GOSSIP_SENDER_MAIN, ACTION_FEED + skill);
            }

            if (Garden->CanEnter(player->GetGUID()))
                AddGossipItemFor(player, GOSSIP_ICON_BATTLE, record.races ? Trinity::StringFormat("Race! ({} of {} won)", record.wins, record.races) : std::string("Race!"), GOSSIP_SENDER_MAIN, ACTION_RACE);
        }
        SendGossipMenuFor(player, own ? TEXT_OWN_PET : TEXT_OTHER_PET, me);
        return true;
    }

    bool GardenPetAI::OnGossipSelect(Player* player, uint32 /*menuId*/, uint32 gossipListId)
    {
        uint32 const action = GetGossipActionFor(player, gossipListId);
        if (Racing || !Garden->Find(player))
        {
            CloseGossipMenuFor(player);
            return true;
        }

        if (action == ACTION_PET)
        {
            CloseGossipMenuFor(player);
            Attend(player);
            me->CastSpell(me, SPELL_HEARTS, true);
            Hop(4.0f);
            if (Owner == player->GetGUID() && !Cheered)
            {
                Cheered = true;
                ChatHandler(player->GetSession()).PSendSysMessage("%s cheers up. It will run a little faster in its next race.", me->GetName().c_str());
            }
            return true;
        }

        if (action == ACTION_RACE)
        {
            CloseGossipMenuFor(player);
            Garden->Enter(player, me, *this);
            return true;
        }

        if (action >= ACTION_FEED && action < uint32(ACTION_FEED) + SKILLS)
        {
            Garden->Feed(player, me, *this, Skill(action - ACTION_FEED));
            return OnGossipHello(player);
        }

        CloseGossipMenuFor(player);
        return true;
    }

    // --------------------------------------------------------------------------------------------- the keeper

    struct npc_pet_garden_keeper : public ScriptedAI
    {
        npc_pet_garden_keeper(Creature* creature) : ScriptedAI(creature) { }

        enum Actions : uint32 { GO_IN = 1, GO_OUT, HOW, CHOOSE, BACK, PAGE = 1000, TOGGLE = 10000 };
        static constexpr size_t PER_PAGE = 12;

        void MoveInLineOfSight(Unit* /*who*/) override { }
        void AttackStart(Unit* /*target*/) override { }

        bool OnGossipHello(Player* player) override
        {
            ClearGossipMenuFor(player);
            if (GardenOf(me))
            {
                AddGossipItemFor(player, GOSSIP_ICON_CHAT, "I want to choose which of my pets are out.", GOSSIP_SENDER_MAIN, CHOOSE);
                AddGossipItemFor(player, GOSSIP_ICON_CHAT, "What is there to do here?", GOSSIP_SENDER_MAIN, HOW);
                AddGossipItemFor(player, GOSSIP_ICON_TAXI, "Take me back.", GOSSIP_SENDER_MAIN, GO_OUT);
                SendGossipMenuFor(player, TEXT_INSIDE, me);
                return true;
            }

            if (!Enabled())
                return true;

            AddGossipItemFor(player, GOSSIP_ICON_TAXI, "Take me to the Pet Garden.", GOSSIP_SENDER_MAIN, GO_IN);
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, "What is there to do?", GOSSIP_SENDER_MAIN, HOW);
            SendGossipMenuFor(player, TEXT_OUTSIDE, me);
            return true;
        }

        bool OnGossipSelect(Player* player, uint32 /*menuId*/, uint32 gossipListId) override
        {
            uint32 const action = GetGossipActionFor(player, gossipListId);
            instance_pet_garden* garden = GardenOf(me);
            if (action == BACK)
                return OnGossipHello(player);

            ClearGossipMenuFor(player);
            if (action == HOW)
            {
                AddGossipItemFor(player, GOSSIP_ICON_CHAT, "I see.", GOSSIP_SENDER_MAIN, BACK);
                SendGossipMenuFor(player, TEXT_HOW, me);
                return true;
            }

            if (garden && action == CHOOSE)
                return ShowPets(player, garden, 0);
            if (garden && action >= TOGGLE)
                return Toggle(player, garden, action - TOGGLE);
            if (garden && action >= PAGE)
                return ShowPets(player, garden, action - PAGE);

            CloseGossipMenuFor(player);
            if (garden && action == GO_OUT)
                player->TeleportTo(HOME_MAP, HOME.GetPositionX(), HOME.GetPositionY(), HOME.GetPositionZ(), HOME.GetOrientation());
            else if (!garden && action == GO_IN && Enabled())
            {
                if (player->IsInCombat() || player->IsInFlight() || !player->IsAlive())
                    player->GetSession()->SendAreaTriggerMessage("Not while you are fighting.");
                else
                    player->TeleportTo(MAP_GARDEN, ARRIVAL.GetPositionX(), ARRIVAL.GetPositionY(), ARRIVAL.GetPositionZ(), ARRIVAL.GetOrientation());
            }
            return true;
        }

        // Every pet of the player by name.
        static std::vector<uint32> Sorted(Visitor const& visitor)
        {
            std::vector<uint32> entries;
            for (auto const& [entry, spell] : visitor.owned)
                entries.push_back(entry);
            std::sort(entries.begin(), entries.end(), [&](uint32 left, uint32 right)
            {
                return std::make_pair(_companions[visitor.owned.at(left)].name, left) < std::make_pair(_companions[visitor.owned.at(right)].name, right);
            });
            return entries;
        }

        bool ShowPets(Player* player, instance_pet_garden* garden, size_t page)
        {
            Visitor* visitor = garden->Find(player);
            if (!visitor)
            {
                CloseGossipMenuFor(player);
                return true;
            }

            ClearGossipMenuFor(player);
            std::vector<uint32> const entries = Sorted(*visitor);
            for (size_t i = page * PER_PAGE; i < std::min(entries.size(), (page + 1) * PER_PAGE); ++i)
            {
                bool const out = visitor->out.count(entries[i]) != 0;
                AddGossipItemFor(player, out ? GOSSIP_ICON_DOT : GOSSIP_ICON_CHAT, _companions[visitor->owned[entries[i]]].name + (out ? " |cff1a7a1a(in the garden)|r" : ""),
                    GOSSIP_SENDER_MAIN, TOGGLE + uint32(i));
            }
            if (page)
                AddGossipItemFor(player, GOSSIP_ICON_INTERACT_1, "Previous page", GOSSIP_SENDER_MAIN, PAGE + uint32(page) - 1);
            if ((page + 1) * PER_PAGE < entries.size())
                AddGossipItemFor(player, GOSSIP_ICON_INTERACT_1, "Next page", GOSSIP_SENDER_MAIN, PAGE + uint32(page) + 1);
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, "That is all.", GOSSIP_SENDER_MAIN, BACK);
            SendGossipMenuFor(player, TEXT_CHOOSE, me);
            return true;
        }

        bool Toggle(Player* player, instance_pet_garden* garden, size_t index)
        {
            Visitor* visitor = garden->Find(player);
            std::vector<uint32> const entries = visitor ? Sorted(*visitor) : std::vector<uint32>();
            if (index >= entries.size())
            {
                CloseGossipMenuFor(player);
                return true;
            }

            uint32 const entry = entries[index];
            PetRecord& record = visitor->pets[entry];
            if (visitor->out.count(entry))
            {
                if (garden->SendHome(*visitor, entry))
                {
                    record.wish = 2;
                    garden->SavePet(player, entry, record);
                }
            }
            else if (visitor->out.size() >= MaxPets())
                player->GetSession()->SendAreaTriggerMessage("No more than %u of your pets fit in the garden. Send one home first.", MaxPets());
            else
            {
                garden->BringOut(player, *visitor, entry);
                record.wish = 1;
                garden->SavePet(player, entry, record);
            }
            return ShowPets(player, garden, index / PER_PAGE);
        }
    };

    struct go_pet_garden_fruit : public GameObjectAI
    {
        go_pet_garden_fruit(GameObject* go) : GameObjectAI(go) { }

        bool OnGossipHello(Player* player) override
        {
            uint32 const skill = me->GetEntry() - GO_FIRST_FRUIT;
            if (instance_pet_garden* garden = GardenOf(me); garden && skill < SKILLS)
                garden->Pick(player, Skill(skill));
            return true;
        }
    };

    class pet_garden_map : public InstanceMapScript
    {
    public:
        pet_garden_map() : InstanceMapScript("instance_pet_garden", MAP_GARDEN) { }

        InstanceScript* GetInstanceScript(InstanceMap* map) const override { return new instance_pet_garden(map); }
    };

    class pet_garden_world : public WorldScript
    {
    public:
        pet_garden_world() : WorldScript("pet_garden_world") { }

        void OnConfigLoad(bool /*reload*/) override
        {
            if (!Enabled())
                return;

            CharacterDatabase.DirectExecute("CREATE TABLE IF NOT EXISTS pet_garden ("
                "guid INT UNSIGNED NOT NULL PRIMARY KEY, "
                "fruit0 INT UNSIGNED NOT NULL, fruit1 INT UNSIGNED NOT NULL, fruit2 INT UNSIGNED NOT NULL, fruit3 INT UNSIGNED NOT NULL, fruit4 INT UNSIGNED NOT NULL, "
                "picked0 INT UNSIGNED NOT NULL, picked1 INT UNSIGNED NOT NULL, picked2 INT UNSIGNED NOT NULL, picked3 INT UNSIGNED NOT NULL, picked4 INT UNSIGNED NOT NULL, "
                "prize_day INT UNSIGNED NOT NULL COMMENT 'unix time / 86400') ENGINE=InnoDB");
            CharacterDatabase.DirectExecute("CREATE TABLE IF NOT EXISTS pet_garden_pet ("
                "guid INT UNSIGNED NOT NULL, pet INT UNSIGNED NOT NULL COMMENT 'creature entry', "
                "run INT UNSIGNED NOT NULL, swim INT UNSIGNED NOT NULL, fly INT UNSIGNED NOT NULL, power INT UNSIGNED NOT NULL, stamina INT UNSIGNED NOT NULL, "
                "races INT UNSIGNED NOT NULL, wins INT UNSIGNED NOT NULL, wish INT UNSIGNED NOT NULL COMMENT '1 out, 2 at home', "
                "PRIMARY KEY (guid, pet)) ENGINE=InnoDB");
        }

        void OnStartup() override
        {
            // Every spell of the companion tab that summons one.
            for (SkillLineAbilityEntry const* ability : sSkillLineAbilityStore)
            {
                if (ability->SkillLine != SKILL_COMPANIONS)
                    continue;

                SpellInfo const* spell = sSpellMgr->GetSpellInfo(ability->Spell);
                if (!spell)
                    continue;

                for (SpellEffectInfo const& effect : spell->GetEffects())
                {
                    CreatureTemplate const* creature = effect.IsEffect(SPELL_EFFECT_SUMMON) ? sObjectMgr->GetCreatureTemplate(uint32(effect.MiscValue)) : nullptr;
                    if (!creature)
                        continue;

                    if (_companions.emplace(spell->Id, Companion{ spell->Id, creature->Entry, creature->Name }).second)
                        _companionSpells.push_back(spell->Id);
                    break;
                }
            }

            // Without the table every kind is as good as the next.
            if (WorldDatabase.Query("SELECT 1 FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'pet_garden_species'"))
                if (QueryResult result = WorldDatabase.Query("SELECT entry, first, second, sleeps FROM pet_garden_species"))
                    do
                    {
                        Field* fields = result->Fetch();
                        Species species;
                        species.first = Skill(std::min<uint8>(fields[1].GetUInt8(), STAMINA));
                        species.second = Skill(std::min<uint8>(fields[2].GetUInt8(), STAMINA));
                        species.sleeps = fields[3].GetUInt8() != 0;
                        _species[fields[0].GetUInt32()] = species;
                    } while (result->NextRow());

            TC_LOG_INFO("server.loading", ">> Pet Garden: {} companions, {} kinds known, {}.", _companions.size(), _species.size(), Enabled() ? "open" : "closed");
        }
    };

    // A deleted character's pets do not race on.
    class pet_garden_player : public PlayerScript
    {
    public:
        pet_garden_player() : PlayerScript("pet_garden_player") { }

        void OnDelete(ObjectGuid guid, uint32 /*accountId*/) override
        {
            if (!Enabled())
                return;

            CharacterDatabase.Execute(Trinity::StringFormat("DELETE FROM pet_garden WHERE guid = {}", guid.GetCounter()).c_str());
            CharacterDatabase.Execute(Trinity::StringFormat("DELETE FROM pet_garden_pet WHERE guid = {}", guid.GetCounter()).c_str());
        }
    };
}

void AddSC_pet_garden()
{
    new pet_garden_map();
    new pet_garden_world();
    new pet_garden_player();
    RegisterCreatureAI(npc_pet_garden_keeper);
    RegisterGameObjectAI(go_pet_garden_fruit);
}
