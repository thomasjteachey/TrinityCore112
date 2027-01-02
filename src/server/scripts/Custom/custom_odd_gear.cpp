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


// What the odd gear does (custom_odd_gear.h says what it is).
//
// All of it runs on the wearer's own map thread, on the wearer's own state: one
// beat a second, and whenever somebody is hit or killed. Whoever wears nothing
// of the kind costs a look at their nineteen slots a second, and nothing else.
//
// Nothing of it works in battlegrounds, arenas, duels or tournaments, and none
// of it takes hold of another person: only of creatures and bots.

#include "custom_odd_gear.h"
#include "custom_barracks_hardcore.h"
#include "custom_tales.h"

#include "CellImpl.h"
#include "Chat.h"
#include "Creature.h"
#include "GridNotifiersImpl.h"
#include "Item.h"
#include "Log.h"
#include "Map.h"
#include "Miscellaneous/TournamentMode.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "Random.h"
#include "ScriptMgr.h"
#include "SpellAuras.h"
#include "TemporarySummon.h"
#include "Timer.h"
#include "WorldSession.h"

#include <array>
#include <atomic>
#include <list>
#include <memory>
#include <mutex>
#include <unordered_map>

using namespace OddGear;

namespace
{
    enum Kind : uint8
    {
        IS_FACE, IS_RING, IS_OAR, IS_HAND, IS_CHEESE, IS_GLASSES, IS_GAUNTLET, IS_SWORD, IS_CLOAK, IS_BELT, IS_LAUNCHER, IS_HEN, IS_TANKARD, IS_BOOK,
        IS_BOOTS, IS_BOW, KINDS
    };

    enum OddSpell : uint32
    {
        SPELL_MUD       = 58984,    // out of sight (Shadowmeld)
        SPELL_DIZZY     = 9992,
        SPELL_FLAT      = 5164,     // knocked down
        SPELL_DANCE     = 74735,
        SPELL_FLOAT     = 12438,    // a soft landing
        SPELL_ROCKET    = 60859
    };

    enum OddKit : uint32
    {
        KIT_BOOM        = 467,
        KIT_SPARKS      = 283,
        KIT_DRINK       = 438,
        KIT_TUMBLE      = 348
    };

    constexpr uint32 CREATURE_BIRD = 9600;
    constexpr uint32 CREATURE_HEN = 621;

    struct State
    {
        uint32 Wears = 0;                       // by Kind
        bool Works = false;                     // here and now
        std::array<uint32, KINDS> Next{};       // when it may do it again
        Position At;
        uint32 Still = 0;                       // seconds
        bool Mud = false;
        bool Rows = false;
        bool Small = false;
        uint32 Look = 0;
        uint32 LookUntil = 0;
        uint32 ApartUntil = 0;
        ObjectGuid Bird;
        uint32 Talk = 0;
        uint32 Envelope = 0;
        std::unordered_map<ObjectGuid, uint32> Knelt;

        bool Has(Kind kind) const { return Works && (Wears & (1u << kind)); }
    };

    // By person. Only its own map thread touches what is in one.
    std::mutex g_lock;
    std::unordered_map<ObjectGuid, std::unique_ptr<State>> g_states;
    std::atomic<uint32> g_wearers{ 0 };

    State* StateOf(Player const* person)
    {
        if (!g_wearers.load(std::memory_order_relaxed))
            return nullptr;
        std::lock_guard<std::mutex> guard(g_lock);
        auto const itr = g_states.find(person->GetGUID());
        return itr == g_states.end() ? nullptr : itr->second.get();
    }

    State& MakeState(Player const* person)
    {
        std::lock_guard<std::mutex> guard(g_lock);
        std::unique_ptr<State>& state = g_states[person->GetGUID()];
        if (!state)
        {
            state = std::make_unique<State>();
            g_wearers.fetch_add(1);
        }
        return *state;
    }

    void DropState(ObjectGuid person)
    {
        std::lock_guard<std::mutex> guard(g_lock);
        if (g_states.erase(person))
            g_wearers.fetch_sub(1);
    }

    int32 KindOf(uint32 entry)
    {
        switch (entry)
        {
            case FACE:          return IS_FACE;
            case RING:          return IS_RING;
            case OAR:
            case OAR_FOLDED:    return IS_OAR;
            case HAND:          return IS_HAND;
            case CHEESE:
            case CHEESE_END:    return IS_CHEESE;
            case GLASSES:       return IS_GLASSES;
            case GAUNTLET:      return IS_GAUNTLET;
            case SWORD:         return IS_SWORD;
            case CLOAK:         return IS_CLOAK;
            case BELT:          return IS_BELT;
            case LAUNCHER:      return IS_LAUNCHER;
            case HEN:           return IS_HEN;
            case TANKARD:       return IS_TANKARD;
            case BOOK:          return IS_BOOK;
            case BOOTS:         return IS_BOOTS;
            case BOW:           return IS_BOW;
            default:            return -1;
        }
    }

    uint32 Worn(Player const* person)
    {
        uint32 wears = 0;
        for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
            if (Item const* item = person->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
                if (int32 const kind = KindOf(item->GetEntry()); kind >= 0 && !item->IsBroken())
                    wears |= 1u << kind;
        return wears;
    }

    bool IsBot(Unit const* unit)
    {
        Player const* player = unit->ToPlayer();
        return player && BarracksHardcore::IsPlayerbot(player);
    }

    // Out in the world, and not in the middle of somebody else's rules.
    bool MayWork(Player const* person)
    {
        return person->IsAlive() && person->IsInWorld() && !person->GetMap()->IsBattlegroundOrArena() && !person->duel && !person->IsInFlight() &&
            !person->GetVehicle() && !Tournament::IsTournamentCharacter(person);
    }

    bool Ready(State& state, Kind kind, uint32 ms)
    {
        uint32 const now = getMSTime();
        if (state.Next[kind] && int32(state.Next[kind] - now) > 0)
            return false;
        state.Next[kind] = now + ms;
        return true;
    }

    void Log(Player const* person, char const* what)
    {
        TC_LOG_DEBUG("scripts.oddgear", "{}: {}", person->GetName(), what);
    }

    // On the next update of whoever it is about, out of the middle of a blow.
    template<class Then>
    void Soon(Unit* unit, uint32 ms, Then&& then)
    {
        unit->m_Events.AddEventAtOffset([unit, then]() { if (unit->IsInWorld()) then(unit); }, Milliseconds(ms));
    }

    // Whether it can be taken hold of: not another person, and nothing that a
    // whole raid is there for.
    bool MayTrouble(Unit const* target)
    {
        if (Creature const* creature = target->ToCreature())
            return creature->IsAlive() && !creature->isWorldBoss() && !creature->IsDungeonBoss() && !creature->IsTotem() && !creature->IsVehicle() &&
                creature->GetCreatureTemplate()->rank != CREATURE_ELITE_RAREELITE && !creature->IsControlledByPlayer();
        return target->IsAlive() && IsBot(target);
    }

    bool Afflict(Player* person, Unit* target, uint32 spell, uint32 ms)
    {
        Aura* aura = person->AddAura(spell, target);
        if (!aura)
            return false;
        aura->SetMaxDuration(int32(ms));
        aura->SetDuration(int32(ms));
        return true;
    }

    template<size_t Count>
    char const* OneOf(char const* const (&lines)[Count])
    {
        return lines[urand(0, uint32(Count) - 1)];
    }

    bool Talks(Unit const* unit)
    {
        Creature const* creature = unit->ToCreature();
        return !creature || creature->GetCreatureType() == CREATURE_TYPE_HUMANOID;
    }

    // ------------------------------------------------------------------- the words

    char const* const kKneel[] =
    {
        "Boss.",
        "Boss. I didn't see anything.",
        "You didn't have to come yourself, boss.",
        "My cousin says hello, boss. He's walking again.",
        "It's an honour, boss. Is it about the boat?",
        "I named the goat after you, boss.",
        "Anything you need, boss. Only not on a Thursday.",
        "How's the cat, boss?",
        "I was just saying nice things about you, boss. To this wall.",
    };

    char const* const kEnvelope[] =
    {
        "Here's this week's, boss. It's a bit short. So am I.",
        "For you, boss. I don't know what it's for. I was told it's better not to ask.",
        "Take it, boss. Please take it. My hand's shaking.",
    };

    char const* const kSwordIdle[] =
    {
        "Is it time?",
        "I spy, with my little eye, something beginning with N.",
        "You could hold me up a bit. I can only see grass.",
        "The last one who carried me used to sing.",
        "I'm not cold. I'm just metal.",
        "We haven't stabbed anybody for ages. I'm only saying.",
        "What about that one over there? No? All right. What about now?",
        "Do you ever think about sheaths? I do. It's very dark in there.",
        "I was nearly a plough, you know. My brother's a plough. He's very happy.",
        "You're dragging me. That's a stone. That's another stone.",
    };

    char const* const kSwordKill[] =
    {
        "Oh, that was LOVELY.",
        "Was that somebody? Did we know them?",
        "That tickled.",
        "You didn't wipe me after the LAST one.",
        "Again! Again!",
        "Ew. What had it been eating?",
    };

    char const* const kSwordSwing[] =
    {
        "MY turn!",
        "You were too slow!",
        "I've got this one!",
        "Sorry! Sorry! I couldn't wait!",
    };

    char const* const kSwordHurt[] =
    {
        "You're leaking. Is that normal?",
        "If you die, can that one over there have me?",
        "I'm FINE. Thank you for not asking. How are you?",
    };

    char const* const kLastWords[] =
    {
        "Tell my wife... that I left the door open.",
        "I should have been... a baker.",
        "Is it... is it Tuesday?",
        "The treasure... is under the... no. No, it isn't. I spent it.",
        "I was only... here for the week...",
        "Not the face... oh. Well.",
        "I owed Martin... two silver. Don't... tell Martin.",
        "And I'd just... had these boots mended...",
        "It was the butler. I don't... know what. But it was.",
        "Somebody... feed the fish...",
        "That's not... how it went in rehearsal...",
        "Avenge me! Not you. Somebody... else.",
        "I can see my house from... no, that's a tree.",
        "Wait... how do you spell... \"aargh\"?",
        "I had a better one. Hold on. It was...",
        "My whole life went by. There was... a lot of standing.",
        "I forgive you. No... no, I don't.",
        "Who's going to... stand here now?",
    };

    char const* const kLastNoises[] =
    {
        "I was somebody's dog, once.",
        "I only came to see what the noise was.",
        "I wasn't going to bite. I was going to ASK.",
        "Moo. ...That's not even my noise.",
        "I've got pups. They're horrible. Good luck.",
        "You could have just walked round.",
        "It was going to rain. I was going to tell you.",
        "I understood every word, you know. All this time.",
        "My coat's no good. Ask anybody. It's the wrong season.",
        "I had nearly caught it, too.",
    };

    char const* const kLastHums[] =
    {
        "At last. Somebody turned it off.",
        "I've done this before. It's the getting up again that I mind.",
        "Hm. So that's what it's like.",
        "I was eight hundred years old. I was going to have a cake.",
        "Tell them that I flickered.",
        "Oh, I'm IN here. I did wonder.",
    };

    char const* const kDance[] =
    {
        "I don't even LIKE this one!",
        "My legs! Whose legs are these?",
        "Stop! I've got a bad hip!",
        "Is this what you call MUSIC?",
        "I'm going to kill you! After this bit!",
    };

    char const* const kCircles[] =
    {
        "Where did the front go?",
        "Hold still! Which one of you is it?",
        "I've been past this tree.",
        "Left. Left. Left. Left.",
    };

    // ------------------------------------------------------------- what each one does

    // The sword, which is heard by everybody near.
    void Speak(Player* person, char const* line)
    {
        WorldPacket data;
        ChatHandler::BuildChatPacket(data, CHAT_MSG_MONSTER_SAY, LANG_UNIVERSAL, person->GetGUID(), person->GetGUID(), line, 0, "The Sword");
        person->SendMessageToSetInRange(&data, 22.0f, true);
        Log(person, line);
    }

    // It stays for as long as whoever it sits on does.
    void Perch(Creature* bird, ObjectGuid owner)
    {
        bird->m_Events.AddEventAtOffset([bird, owner]()
        {
            Player const* person = ObjectAccessor::GetPlayer(*bird, owner);
            if (!person || !person->IsAlive() || person->GetExactDist2d(bird) > 1.2f)
                return bird->DespawnOrUnsummon();
            Perch(bird, owner);
        }, 400ms);
    }

    void Landing(State& state, Player* person)
    {
        Position const top(person->GetPositionX(), person->GetPositionY(), person->GetPositionZ() + person->GetCollisionHeight() * 1.02f, person->GetOrientation());
        Creature* bird = person->SummonCreature(CREATURE_BIRD, top, TEMPSUMMON_TIMED_DESPAWN, 30min);
        if (!bird)
            return;
        bird->SetDisableGravity(true);
        bird->SetControlled(true, UNIT_STATE_ROOT);
        bird->SetImmuneToAll(true);
        bird->SetUnitFlag(UNIT_FLAG_UNINTERACTIBLE);
        state.Bird = bird->GetGUID();
        Perch(bird, person->GetGUID());
        if (Ready(state, IS_BELT, 3 * MINUTE * IN_MILLISECONDS))
            person->TextEmote("has not moved for so long that something has landed.");
        Log(person, "a bird lands");
    }

    void Refill(Player* person, uint32 percent)
    {
        person->ModifyHealth(int32(person->CountPctFromMaxHealth(int32(percent))));
        if (person->GetPowerType() == POWER_MANA)
            person->ModifyPower(POWER_MANA, int32(CalculatePct(person->GetMaxPower(POWER_MANA), percent)));
    }

    bool LooksLikeItself(Player const* person)
    {
        return !person->IsMounted() && person->GetShapeshiftForm() == FORM_NONE && !person->HasAuraType(SPELL_AURA_TRANSFORM) && person->GetDisplayId() == person->GetNativeDisplayId();
    }

    void LookAgain(State& state, Player* person)
    {
        if (!state.Look)
            return;
        bool const still = person->GetDisplayId() == state.Look;
        state.Look = state.LookUntil = 0;
        if (still)
            person->RestoreDisplayId();
    }

    void TakeLook(Player* person, ObjectGuid from)
    {
        State* state = StateOf(person);
        Creature* creature = ObjectAccessor::GetCreature(*person, from);
        if (!state || !creature || !person->IsAlive() || !LooksLikeItself(person))
            return;
        state->Look = creature->GetDisplayId();
        state->LookUntil = getMSTime() + 20 * IN_MILLISECONDS;
        person->SetUInt32Value(UNIT_FIELD_DISPLAYID, state->Look);
        person->SendPlaySpellVisual(KIT_SPARKS);
        person->TextEmote("is one of those now.");
        if (MayTrouble(creature))
            Afflict(person, creature, SPELL_DIZZY, 3000);
        Log(person, "takes the look of what hit it");
    }

    // In pieces, and nobody can hurt a piece. Then back again.
    void FallApart(Player* person)
    {
        person->SendPlaySpellVisual(KIT_BOOM);
        person->SetControlled(true, UNIT_STATE_STUNNED);
        person->SetStandState(UNIT_STAND_STATE_DEAD);
        person->TextEmote("comes apart.");
        Log(person, "comes apart");
        Soon(person, 4000, [](Unit* unit)
        {
            unit->SetControlled(false, UNIT_STATE_STUNNED);
            if (!unit->IsAlive())
                return;
            unit->SetStandState(UNIT_STAND_STATE_STAND);
            unit->SetHealth(std::max<uint32>(unit->GetHealth(), uint32(unit->CountPctFromMaxHealth(35))));
            unit->SendPlaySpellVisual(KIT_SPARKS);
            unit->ToPlayer()->TextEmote("puts most of it back.");
            Log(unit->ToPlayer(), "is back together");
        });
    }

    void Bolt(Player* person, float x, float y)
    {
        if (!person->IsAlive() || person->HasUnitState(UNIT_STATE_ROOT | UNIT_STATE_STUNNED) || person->IsMounted())
            return;
        person->CastSpell(person, SPELL_FLOAT, TRIGGERED_FULL_MASK);
        person->KnockbackFrom(x, y, 19.0f, 9.5f);
        person->TextEmote("is taken away by the boots.");
        Log(person, "is taken away by the boots");
    }

    struct Critters
    {
        Player const* Person;
        float Range;
        bool operator()(Creature const* creature) const
        {
            return creature->IsAlive() && creature->GetCreatureType() == CREATURE_TYPE_CRITTER && !creature->IsControlledByPlayer() && !creature->HasUnitFlag(UNIT_FLAG_UNINTERACTIBLE) &&
                Person->IsWithinDistInMap(creature, Range);
        }
    };

    struct Folk
    {
        Player const* Person;
        float Range;
        bool operator()(Creature const* creature) const
        {
            return creature->IsAlive() && creature->GetCreatureType() == CREATURE_TYPE_HUMANOID && !creature->IsInCombat() && !creature->IsControlledByPlayer() &&
                !creature->HasUnitFlag(UNIT_FLAG_UNINTERACTIBLE) && creature->IsStandState() && Person->IsWithinDistInMap(creature, Range) && creature->IsFriendlyTo(Person) &&
                creature->IsWithinLOSInMap(Person);
        }
    };

    template<class Check>
    Creature* Pick(Player* person, float range)
    {
        std::list<Creature*> found;
        Check check{ person, range };
        Trinity::CreatureListSearcher<Check> searcher(person, found, check);
        Cell::VisitGridObjects(person, searcher, range);
        if (found.empty())
            return nullptr;
        auto itr = found.begin();
        std::advance(itr, urand(0, uint32(found.size()) - 1));
        return *itr;
    }

    void Fire(Player* person, Unit* victim)
    {
        // It has its own ideas, now and then, about who is asking for it.
        Unit* target = victim;
        if (roll_chance_i(20))
            if (Creature* critter = Pick<Critters>(person, 25.0f))
                target = critter;
        if (!person->IsWithinLOSInMap(target) || !person->IsValidAttackTarget(target))
            return;
        int32 const harm = int32(8 + person->GetLevel() * 2.4f);
        person->CastSpell(target, SPELL_ROCKET, CastSpellExtraArgs(TRIGGERED_FULL_MASK).AddSpellBP0(harm));
        if (target != victim)
            person->TextEmote("looks at what it has just done to a small animal.");
        else if (roll_chance_i(25))
            person->TextEmote("says hello with something on one shoulder.");
        Log(person, target == victim ? "the launcher fires" : "the launcher fires at a critter");
    }

    void Homage(State& state, Player* person)
    {
        uint32 const now = getMSTime();
        auto const knelt = [&](ObjectGuid guid)
        {
            uint32& until = state.Knelt[guid];
            if (until && int32(until - now) > 0)
                return true;
            until = now + 10 * MINUTE * IN_MILLISECONDS;
            return false;
        };
        if (state.Knelt.size() > 200)
            state.Knelt.clear();

        std::list<Player*> near;
        person->GetPlayerListInGrid(near, 9.0f);
        for (Player* bot : near)
        {
            if (bot == person || !IsBot(bot) || bot->IsInCombat() || bot->IsMounted() || !bot->IsStandState() || !bot->IsFriendlyTo(person) || knelt(bot->GetGUID()))
                continue;
            if (!bot->isMoving())
                bot->SetFacingToObject(person);
            bot->HandleEmoteCommand(EMOTE_ONESHOT_KNEEL);
            if (!state.Envelope || int32(state.Envelope - now) <= 0)
            {
                state.Envelope = now + 45 * MINUTE * IN_MILLISECONDS;
                uint32 const copper = 40 * person->GetLevel();
                bot->Say(OneOf(kEnvelope), LANG_UNIVERSAL);
                person->ModifyMoney(int32(copper));
                WorldPacket data(SMSG_LOOT_MONEY_NOTIFY, 4 + 1);
                data << uint32(copper);
                data << uint8(1);
                person->SendDirectMessage(&data);
            }
            else if (roll_chance_i(60))
                bot->Say(OneOf(kKneel), LANG_UNIVERSAL);
            return Log(person, "somebody kneels");
        }
        if (Creature* one = Pick<Folk>(person, 8.0f); one && !knelt(one->GetGUID()))
        {
            one->HandleEmoteCommand(EMOTE_ONESHOT_KNEEL);
            if (roll_chance_i(40))
                one->Say(OneOf(kKneel), LANG_UNIVERSAL);
            Log(person, "somebody who lives here kneels");
        }
    }

    // Everything that was done to them, undone.
    void TakeOff(State& state, Player* person, uint32 kinds)
    {
        if ((kinds & (1u << IS_CLOAK)) && state.Look)
            LookAgain(state, person);
        if ((kinds & (1u << IS_GAUNTLET)) && state.Small)
        {
            state.Small = false;
            person->RecalculateObjectScale();
        }
        if ((kinds & (1u << IS_FACE)) && state.Mud)
        {
            state.Mud = false;
            person->RemoveAurasDueToSpell(SPELL_MUD);
        }
        if ((kinds & (1u << IS_OAR)) && state.Rows)
        {
            state.Rows = false;
            person->UpdateSpeed(MOVE_SWIM);
        }
        if ((kinds & (1u << IS_BELT)) && state.Bird)
        {
            if (Creature* bird = ObjectAccessor::GetCreature(*person, state.Bird))
                bird->DespawnOrUnsummon();
            state.Bird.Clear();
        }
    }

    void Beat(State& state, Player* person)
    {
        uint32 const now = getMSTime();
        bool const fights = person->IsInCombat();
        bool const moved = person->isMoving() || person->GetExactDist(state.At) > 0.4f || person->IsMounted() || person->IsInWater();
        state.At = person->GetPosition();
        state.Still = moved ? 0 : state.Still + 1;

        if (state.Look && (int32(state.LookUntil - now) <= 0 || person->IsMounted() || person->GetDisplayId() != state.Look))
            LookAgain(state, person);

        if (state.Has(IS_FACE))
        {
            bool const down = person->IsSitState() || person->GetStandState() == UNIT_STAND_STATE_SLEEP || person->GetStandState() == UNIT_STAND_STATE_KNEEL;
            if (down && !state.Mud && !fights && state.Still >= 2 && !person->HasAuraType(SPELL_AURA_MOD_STEALTH))
            {
                state.Mud = person->AddAura(SPELL_MUD, person) != nullptr;
                Log(person, state.Mud ? "is only mud" : "could not be mud");
            }
            else if (state.Mud && (!down || fights || !person->HasAura(SPELL_MUD)))
            {
                state.Mud = false;
                person->RemoveAurasDueToSpell(SPELL_MUD);
                Log(person, "is not mud any more");
            }
        }

        if (state.Has(IS_GAUNTLET))
        {
            // Half the size, with next to nothing left.
            float const scale = person->GetNativeObjectScale() * (0.5f + 0.5f * person->GetHealthPct() / 100.0f);
            if (!person->HasAuraType(SPELL_AURA_MOD_SCALE) && !person->HasAuraType(SPELL_AURA_MOD_SCALE_2) && std::abs(person->GetObjectScale() - scale) > 0.03f)
            {
                person->SetObjectScale(scale);
                state.Small = true;
                if (person->GetHealthPct() < 30.0f && Ready(state, IS_GAUNTLET, 2 * MINUTE * IN_MILLISECONDS))
                    person->TextEmote("has had worse.");
            }
        }

        if (state.Has(IS_OAR))
        {
            bool const rows = person->IsInWater() && !person->IsMounted();
            if (rows && person->GetSpeedRate(MOVE_SWIM) < 1.6f)
            {
                person->SetSpeedRate(MOVE_SWIM, 1.7f);
                state.Rows = true;
                Log(person, "rows");
            }
            else if (!rows && state.Rows)
            {
                state.Rows = false;
                person->UpdateSpeed(MOVE_SWIM);
            }
        }

        if (state.Has(IS_BELT))
        {
            if (state.Bird && !ObjectAccessor::GetCreature(*person, state.Bird))
                state.Bird.Clear();
            if (!state.Bird && state.Still >= 6 && person->IsOutdoors())
                Landing(state, person);
            else if (state.Bird && !fights && !moved)
                Refill(person, 3);
        }

        if (state.Has(IS_TANKARD) && person->GetHealthPct() < 80.0f && !person->IsMounted() && Ready(state, IS_TANKARD, 25 * IN_MILLISECONDS))
        {
            person->SendPlaySpellVisual(KIT_DRINK);
            Refill(person, 9);
            person->SetDrunkValue(uint8(std::min(100, person->GetDrunkValue() + 22)));
            if (roll_chance_i(35))
                person->TextEmote(roll_chance_i(50) ? "drinks to that." : "takes a swig, and misses a bit.");
            Log(person, "has a drink");
        }

        if (state.Has(IS_RING) && !fights && Ready(state, IS_RING, 3 * IN_MILLISECONDS))
            Homage(state, person);

        Unit* victim = person->GetVictim();
        if (state.Has(IS_LAUNCHER) && fights && victim && victim->IsAlive() && Ready(state, IS_LAUNCHER, urand(9, 16) * IN_MILLISECONDS))
            Fire(person, victim);

        if (state.Has(IS_SWORD))
        {
            if (fights && victim && person->IsWithinMeleeRange(victim) && Ready(state, IS_SWORD, urand(11, 18) * IN_MILLISECONDS))
            {
                if (roll_chance_i(45))
                    Speak(person, OneOf(kSwordSwing));
                Log(person, "the sword goes first");
                person->AttackerStateUpdate(victim, BASE_ATTACK, true);
            }
            else if (!state.Talk || int32(state.Talk - now) <= 0)
            {
                bool const first = !state.Talk;
                state.Talk = now + urand(4 * MINUTE, 9 * MINUTE) * IN_MILLISECONDS;
                if (!fights)
                    Speak(person, first ? "Oh! Hello! Is it you now? You've got nicer hands than the last one." : OneOf(kSwordIdle));
                else if (person->GetHealthPct() < 40.0f)
                    Speak(person, OneOf(kSwordHurt));
            }
        }
    }

    // Once a second, for everybody.
    void Look(Player* person)
    {
        uint32 const wears = Worn(person);
        State* state = StateOf(person);
        if (!wears && !state)
            return;
        if (!state)
            state = &MakeState(person);
        uint32 const was = state->Works ? state->Wears : 0;
        state->Wears = wears;
        state->Works = MayWork(person);
        uint32 const is = state->Works ? wears : 0;
        if (was & ~is)
            TakeOff(*state, person, was & ~is);
        if (!wears)
            return DropState(person->GetGUID());
        if (state->Works)
            Beat(*state, person);
    }

    // ------------------------------------------------------------------- blows

    // A person, or something a person brought along.
    bool IsPersons(Unit const* unit)
    {
        Player const* whose = unit ? unit->GetCharmerOrOwnerPlayerOrPlayerItself() : nullptr;
        return whose && !IsBot(whose);
    }

    // They were hit. What of it they feel.
    void IsHit(State& state, Player* person, Unit* attacker, uint32& damage, bool blow)
    {
        uint32 const now = getMSTime();
        if (state.ApartUntil && int32(state.ApartUntil - now) > 0)
        {
            damage = 0;
            return;
        }
        // None of it is for people to beat other people with.
        if (!damage || (attacker != person && IsPersons(attacker)))
            return;

        if (blow && state.Has(IS_TANKARD) && person->GetDrunkValue() >= 45 && roll_chance_i(13))
        {
            damage = 0;
            person->TextEmote("sways, at exactly the right moment.");
            return Log(person, "sways");
        }
        if (damage >= person->GetHealth())
        {
            if (!state.Has(IS_HAND) || !Ready(state, IS_HAND, 30 * MINUTE * IN_MILLISECONDS))
                return;
            damage = person->GetHealth() - 1;
            state.ApartUntil = now + 4500;
            Soon(person, 1, [](Unit* unit) { FallApart(unit->ToPlayer()); });
            return;
        }
        if (!blow || !attacker || attacker == person)
            return;
        if (state.Has(IS_BOOTS) && person->GetHealth() - damage < person->CountPctFromMaxHealth(35) && Ready(state, IS_BOOTS, MINUTE * IN_MILLISECONDS))
        {
            float const x = attacker->GetPositionX(), y = attacker->GetPositionY();
            Soon(person, 1, [x, y](Unit* unit) { Bolt(unit->ToPlayer(), x, y); });
        }
        if (state.Has(IS_CLOAK) && attacker->ToCreature() && !state.Look && roll_chance_i(15) && Ready(state, IS_CLOAK, 45 * IN_MILLISECONDS))
        {
            ObjectGuid const from = attacker->GetGUID();
            Soon(person, 1, [from](Unit* unit) { TakeLook(unit->ToPlayer(), from); });
        }
    }

    // And they have hit somebody.
    void Hits(State& state, Player* person, Unit* target)
    {
        if (!MayTrouble(target))
            return;
        ObjectGuid const guid = target->GetGUID();
        auto const then = [&](void (*what)(Player*, Unit*))
        {
            Soon(person, 1, [guid, what](Unit* unit)
            {
                if (Unit* hit = ObjectAccessor::GetUnit(*unit, guid); hit && hit->IsAlive())
                    what(unit->ToPlayer(), hit);
            });
        };
        if (state.Has(IS_CHEESE) && roll_chance_i(8) && Ready(state, IS_CHEESE, 12 * IN_MILLISECONDS))
        {
            if (roll_chance_i(25))
                then([](Player* one, Unit*)
                {
                    one->HandleEmoteCommand(EMOTE_ONESHOT_EAT);
                    Refill(one, 12);
                    one->TextEmote("has a bite of the cheese.");
                    Log(one, "has a bite of the cheese");
                });
            else
                then([](Player* one, Unit* hit)
                {
                    if (!Afflict(one, hit, SPELL_FLAT, 2500))
                        return;
                    hit->SendPlaySpellVisual(KIT_TUMBLE);
                    hit->SendPlaySpellVisual(KIT_BOOM);
                    Log(one, "somebody is flat");
                });
        }
        if (state.Has(IS_OAR) && roll_chance_i(8) && Ready(state, IS_OAR, 14 * IN_MILLISECONDS))
            then([](Player* one, Unit* hit)
            {
                if (!Afflict(one, hit, SPELL_DIZZY, 3000))
                    return;
                if (Talks(hit) && roll_chance_i(50))
                    hit->Say(OneOf(kCircles), LANG_UNIVERSAL);
                Log(one, "somebody goes in circles");
            });
        if (state.Has(IS_BOW) && person->GetDistance(target) > 6.0f && roll_chance_i(12) && Ready(state, IS_BOW, 12 * IN_MILLISECONDS))
            then([](Player* one, Unit* hit)
            {
                if (!Afflict(one, hit, SPELL_DANCE, 3500))
                    return;
                if (Talks(hit) && roll_chance_i(60))
                    hit->Say(OneOf(kDance), LANG_UNIVERSAL);
                Log(one, "somebody dances");
            });
    }

    // The less there is of them, the harder it is.
    float Temper(Unit const* attacker, Unit const* target)
    {
        Player const* person = attacker && !IsPersons(target) ? attacker->ToPlayer() : nullptr;
        State const* state = person ? StateOf(person) : nullptr;
        return state && state->Has(IS_GAUNTLET) ? 1.0f + 0.25f * (1.0f - person->GetHealthPct() / 100.0f) : 1.0f;
    }

    void HasKilled(State& state, Player* person, Creature* killed)
    {
        bool const worth = killed->GetLevel() + 8 >= person->GetLevel() && killed->GetCreatureType() != CREATURE_TYPE_CRITTER && !killed->IsSummon();
        if (!worth)
            return;
        ObjectGuid const guid = killed->GetGUID();

        if (state.Has(IS_BOOK) && roll_chance_i(45) && Ready(state, IS_BOOK, 7 * IN_MILLISECONDS))
        {
            uint32 const type = killed->GetCreatureType();
            killed->Say(type == CREATURE_TYPE_HUMANOID ? OneOf(kLastWords) : type == CREATURE_TYPE_BEAST || type == CREATURE_TYPE_DRAGONKIN ? OneOf(kLastNoises) : OneOf(kLastHums), LANG_UNIVERSAL);
            Refill(person, 5);
            Log(person, "takes down some last words");
        }
        if (state.Has(IS_SWORD) && roll_chance_i(20))
            Soon(person, 900, [](Unit* unit) { Speak(unit->ToPlayer(), OneOf(kSwordKill)); });
        if (state.Has(IS_GLASSES) && Ready(state, IS_GLASSES, 20 * IN_MILLISECONDS))
            Soon(person, 1300, [guid](Unit* unit)
            {
                Creature* body = ObjectAccessor::GetCreature(*unit, guid);
                if (!body)
                    return;
                body->SendPlaySpellVisual(KIT_BOOM);
                // Whoever stood next to it, and was coming for them anyway.
                std::vector<Unit*> const attackers(unit->getAttackers().begin(), unit->getAttackers().end());
                for (Unit* one : attackers)
                    if (one->IsAlive() && one->GetDistance(body) < 9.0f && MayTrouble(one))
                        Unit::DealDamage(unit, one, 6 + unit->GetLevel() * 2, nullptr, SPELL_DIRECT_DAMAGE, SPELL_SCHOOL_MASK_FIRE);
                unit->ToPlayer()->TextEmote("does not look round.");
                Log(unit->ToPlayer(), "does not look round");
            });
        if (state.Has(IS_HEN) && roll_chance_i(18) && Ready(state, IS_HEN, 50 * IN_MILLISECONDS))
            Soon(person, 700, [guid](Unit* unit)
            {
                Creature* body = ObjectAccessor::GetCreature(*unit, guid);
                Player* one = unit->ToPlayer();
                Creature* hen = body ? body->SummonCreature(CREATURE_HEN, body->GetPosition(), TEMPSUMMON_TIMED_DESPAWN, 90s) : nullptr;
                if (!hen)
                    return;
                hen->SetImmuneToAll(true);
                hen->TextEmote(roll_chance_i(50) ? "looks as surprised as anybody." : "was in there the whole time.");
                hen->GetMotionMaster()->MoveRandom(6.0f);
                if (roll_chance_i(25))
                {
                    uint32 const copper = 35 * one->GetLevel();
                    one->ModifyMoney(int32(copper));
                    WorldPacket data(SMSG_LOOT_MONEY_NOTIFY, 4 + 1);
                    data << uint32(copper);
                    data << uint8(1);
                    one->SendDirectMessage(&data);
                    one->TextEmote("finds an egg. It is very heavy.");
                }
                Log(one, "there was a chicken in it");
            });
    }
}

uint32 OddGear::Fitting(uint32 piece, Player const* person)
{
    ItemTemplate const* proto = piece ? sObjectMgr->GetItemTemplate(piece) : nullptr;
    if (!proto)
        return 0;
    if (person->CanUseItem(proto) == EQUIP_ERR_OK)
        return piece;
    return piece == OAR ? Fitting(OAR_FOLDED, person) : piece == CHEESE ? Fitting(CHEESE_END, person) : 0;
}

uint32 OddGear::For(Tales::Tale tale, Player const* person)
{
    uint32 piece = 0;
    switch (tale)
    {
        case Tales::Tale::Agents:       piece = GLASSES;    break;
        case Tales::Tale::Flesh:        piece = GAUNTLET;   break;
        case Tales::Tale::Blade:        piece = SWORD;      break;
        case Tales::Tale::Double:       piece = CLOAK;      break;
        case Tales::Tale::Statue:       piece = BELT;       break;
        case Tales::Tale::Kingpin:      piece = LAUNCHER;   break;
        case Tales::Tale::Beastmaster:  piece = HEN;        break;
        case Tales::Tale::Drunk:        piece = TANKARD;    break;
        case Tales::Tale::LastWords:    piece = BOOK;       break;
        case Tales::Tale::Coward:       piece = BOOTS;      break;
        case Tales::Tale::Sisters:      piece = BOW;        break;
        default:                        return 0;
    }
    piece = Fitting(piece, person);
    return piece && !person->HasItemCount(piece, 1, true) ? piece : 0;
}

class custom_odd_gear_player : public PlayerScript
{
public:
    custom_odd_gear_player() : PlayerScript("custom_odd_gear_player") { }

    void OnUpdate(Player* player, uint32 diff) override
    {
        // One beat a second, and not everybody's at once.
        uint32 const now = getMSTime() + player->GetGUID().GetCounter() * 37;
        if (now / IN_MILLISECONDS != (now - diff) / IN_MILLISECONDS && player->IsInWorld())
            Look(player);
    }

    void OnCreatureKill(Player* killer, Creature* killed) override
    {
        if (State* state = StateOf(killer))
            HasKilled(*state, killer, killed);
    }

    void OnLogout(Player* player) override
    {
        if (State* state = StateOf(player))
            TakeOff(*state, player, ~0u);
        DropState(player->GetGUID());
    }
};

class custom_odd_gear_unit : public UnitScript
{
public:
    custom_odd_gear_unit() : UnitScript("custom_odd_gear_unit") { }

    void OnDamage(Unit* attacker, Unit* victim, uint32& damage, DamageEffectType type, CleanDamage const* /*clean*/) override
    {
        if (!g_wearers.load(std::memory_order_relaxed) || type == NODAMAGE)
            return;
        bool const blow = type == DIRECT_DAMAGE || type == SPELL_DIRECT_DAMAGE;
        if (Player* person = victim->ToPlayer())
            if (State* state = StateOf(person); state && state->Works)
                IsHit(*state, person, attacker, damage, blow);
        if (blow && damage && attacker && attacker != victim)
            if (Player* person = attacker->ToPlayer())
                if (State* state = StateOf(person); state && state->Works)
                    Hits(*state, person, victim);
    }

    void ModifyMeleeDamage(Unit* target, Unit* attacker, uint32& damage) override
    {
        if (g_wearers.load(std::memory_order_relaxed))
            damage = uint32(float(damage) * Temper(attacker, target) * Shelter(target, attacker));
    }

    void ModifySpellDamageTaken(Unit* target, Unit* attacker, int32& damage) override
    {
        if (g_wearers.load(std::memory_order_relaxed) && damage > 0)
            damage = int32(float(damage) * Temper(attacker, target) * Shelter(target, attacker));
    }

private:
    // With something sitting on them, they hardly notice.
    static float Shelter(Unit const* target, Unit const* attacker)
    {
        Player const* person = target && !IsPersons(attacker) ? target->ToPlayer() : nullptr;
        State const* state = person ? StateOf(person) : nullptr;
        return state && state->Has(IS_BELT) && state->Bird ? 0.85f : 1.0f;
    }
};

void AddSC_custom_odd_gear()
{
    new custom_odd_gear_player();
    new custom_odd_gear_unit();
}
