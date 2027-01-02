/*
 * Centurion: the King's Menagerie, a cloth set (item set 1080, items 305920-305927) whose bonuses are its wearer's companion pets.
 *
 *   2 pieces   in combat one companion pet fights at their side; the best trained one
 *   4 pieces   their ten best pets lend them Stamina, Intellect, Spirit and spell power, by the Stamina, Fly, Swim and Power they have in the
 *              Pet Garden
 *   6 pieces   a gang instead of one pet: the square root of how many they own, ten at most
 *   8 pieces   once a minute of fighting the pets they own stampede through the target
 *
 * It works everywhere, battlegrounds and arenas too, and with everything collected and trained it stays a little below the realm's own PvP
 * sets (Lucifer's Fall, Gabriel's Ascent, Trapper's Rig and so on). Counted as items are, eight of their pieces are worth about 550 and a
 * bonus that changes how a class plays; these eight are worth about 305 without any pets and 470 with the best ones, and have the pets
 * instead of that bonus. So everything here has a ceiling (the constants below; about 32 damage a second with everything, before armor), and
 * the bites do not scale with the wearer: they cannot crit, take no spell power, set off nothing and push back no cast.
 *
 * It was made for one person: only the characters of one account (Miscellaneous/KingsMenagerie.h) can earn and wear it. Each of the eight
 * pieces comes from another part of the Pet Garden (PIECE): whoever it is for is looked at every few seconds in there, and the keeper
 * tells them how far they are. Where a match dresses everybody in the tournament's gear, these pieces stay on (TournamentLoadout.cpp).
 *
 * The pets themselves cannot be hurt, clicked or targeted, so they are in nobody's way, and they bite only what their owner is already
 * fighting. Nothing happens to the pets a player owns: those who fight are copies, gone after the fight.
 *
 * kings_menagerie, in the characters database: which pieces a character was given.
 *
 * The rows of items, set and spells: tools/kingsmenagerie/make_set.py. All of a wearer's state is in the aura of the first bonus and runs on
 * their map's thread; what the database says about their pets comes in by the session and is read through a lock.
 */

#include "PetGarden.h"
#include "CellImpl.h"
#include "Chat.h"
#include "CombatManager.h"
#include "Containers.h"
#include "Creature.h"
#include "CreatureAI.h"
#include "DatabaseEnv.h"
#include "GameTime.h"
#include "Item.h"
#include "Log.h"
#include "Mail.h"
#include "Map.h"
#include "Miscellaneous/KingsMenagerie.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "Playerbot/Pvp/PlayerbotResourceGovernor.h"
#include "QueryCallback.h"
#include "Random.h"
#include "ScriptMgr.h"
#include "ScriptedGossip.h"
#include "SpellAuraEffects.h"
#include "SpellScript.h"
#include "StringFormat.h"
#include "TemporarySummon.h"
#include "WorldSession.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <unordered_map>

namespace
{
    enum MenagerieSpells : uint32
    {
        SPELL_ONE_PET       = 94720,    // the set's bonuses
        SPELL_LESSONS       = 94721,
        SPELL_GANG          = 94722,
        SPELL_STAMPEDE      = 94723,
        SPELL_LENT_STATS    = 94724,    // hidden; Stamina, Intellect, Spirit
        SPELL_NIBBLE        = 94725,    // damage
        SPELL_TRAMPLE       = 94726,
        SPELL_LENT_POWER    = 94727     // hidden; damage and healing of spells
    };

    enum Skill : uint8 { RUN, SWIM, FLY, POWER, STAMINA, SKILLS };      // as in pet_garden.cpp, 0-100 each
    constexpr float SKILL_MAX = 100.0f;

    constexpr uint32 MAP_GARDEN = 1700;
    constexpr uint32 SHRINE_PET = 0x80000000;           // the addon shrine's pets, see pet_garden.cpp

    // The ceilings. A bite does 5 to 9 with Power, every 4 to 3.2 seconds with Run: ten perfect pets do 28 damage a second.
    constexpr size_t GANG_MAX = 10;
    constexpr float BITE = 5.0f;
    constexpr float BITE_POWER = 4.0f;
    constexpr float BITE_EVERY = 4000.0f;
    constexpr float BITE_RUN = 800.0f;
    constexpr size_t LENDERS = 10;                      // the best ten lend their skills, those who are missing count as 0
    constexpr std::array<Skill, 4> LENT_BY = { STAMINA, FLY, SWIM, POWER };
    constexpr std::array<float, 4> LENT_MAX = { 40.0f, 20.0f, 20.0f, 100.0f };     // Stamina, Intellect, Spirit, spell power
    constexpr size_t HERD_MAX = 25;                     // a stampede: 25 times 6 to 10, another 4 a second
    constexpr float TRAMPLE = 6.0f;
    constexpr float TRAMPLE_SKILL = 4.0f;
    constexpr uint32 HERD_EVERY = 60;                   // seconds
    constexpr uint32 HERD_AFTER = 5;                    // of fighting

    constexpr float REACH = 3.0f;                       // from hull to hull
    constexpr float HERD_REACH = 7.0f;                  // somebody who fights does not stand still for them
    constexpr float LEASH = 45.0f;                      // how far from their owner they go for somebody
    constexpr float HERD_RUN = 14.0f;                   // yards before and behind the target
    constexpr uint32 IDLE_LEAVES = 6 * IN_MILLISECONDS;
    constexpr uint32 HERD_LEAVES = 4500;

    struct Pet
    {
        uint32 key = 0;
        uint32 entry = 0;
        std::array<uint32, SKILLS> skills = {};
        float scale = 1.0f;
        uint8 glow = 0;
        uint8 stage = 0;                                // how far it has grown
        std::string name;

        uint32 Total() const
        {
            uint32 total = 0;
            for (uint32 skill : skills)
                total += skill;
            return total;
        }
    };

    // What somebody has, the best trained first.
    struct Roster
    {
        std::vector<Pet> pets;                          // without those on an expedition
        size_t owned = 0;                               // with them
    };

    class Rosters
    {
    public:
        std::shared_ptr<Roster const> Of(ObjectGuid owner)
        {
            std::lock_guard<std::mutex> guard(_lock);
            auto itr = _rosters.find(owner);
            return itr != _rosters.end() ? itr->second : nullptr;
        }

        void Forget(ObjectGuid owner)
        {
            std::lock_guard<std::mutex> guard(_lock);
            _rosters.erase(owner);
            _told.erase(owner);
        }

        // Whether this is news to them.
        bool Tell(ObjectGuid owner, std::string const& line)
        {
            std::lock_guard<std::mutex> guard(_lock);
            std::string& last = _told[owner];
            if (last == line)
                return false;
            last = line;
            return true;
        }

        void Ask(Player* player)
        {
            std::map<uint32 /*key*/, Pet> pets;
            for (auto const& [spell, state] : player->GetSpellMap())
                if (state.state != PLAYERSPELL_REMOVED && state.active && !state.disabled)
                    if (uint32 const entry = PetGarden::CompanionOf(spell))
                        if (CreatureTemplate const* kind = sObjectMgr->GetCreatureTemplate(entry))
                        {
                            Pet& pet = pets[entry];
                            pet.key = pet.entry = entry;
                            pet.name = kind->Name;
                        }

            if (!PetGarden::IsOpen())
            {
                Store(player->GetGUID(), pets, {});
                return;
            }

            player->GetSession()->GetQueryProcessor().AddCallback(CharacterDatabase.AsyncQuery(Trinity::StringFormat(
                "SELECT p.pet, p.run, p.swim, p.fly, p.power, p.stamina, p.place, p.nick, s.entry, s.name, s.scale, s.glow, p.stage "
                "FROM pet_garden_pet p LEFT JOIN pet_garden_shrine s ON s.pet = p.pet WHERE p.guid = {}", player->GetGUID().GetCounter()).c_str())
                .WithCallback([this, guid = player->GetGUID(), pets = std::move(pets)](QueryResult result) mutable
            {
                std::set<uint32> away;
                if (result)
                    do
                    {
                        Field* fields = result->Fetch();
                        uint32 const key = fields[0].GetUInt32();
                        auto itr = pets.find(key);
                        if (itr == pets.end() && PetGarden::KindOf(key) != key)
                            // One more of a kind they know.
                            if (auto kind = pets.find(PetGarden::KindOf(key)); kind != pets.end())
                            {
                                Pet another;
                                another.key = key;
                                another.entry = kind->second.entry;
                                another.name = sObjectMgr->GetCreatureTemplate(another.entry)->Name;
                                itr = pets.emplace(key, std::move(another)).first;
                            }
                        if (itr == pets.end())
                        {
                            // A kind they no longer know keeps its row. One of the shrine's is theirs by the row alone.
                            if (!(key & SHRINE_PET) || fields[8].IsNull() || !sObjectMgr->GetCreatureTemplate(fields[8].GetUInt32()))
                                continue;
                            itr = pets.emplace(key, Pet()).first;
                            itr->second.key = key;
                            itr->second.entry = fields[8].GetUInt32();
                            itr->second.name = fields[9].GetString();
                            itr->second.scale = fields[10].GetUInt32() / 100.0f;
                            itr->second.glow = fields[11].GetUInt8();
                        }

                        for (uint8 skill = 0; skill < SKILLS; ++skill)
                            itr->second.skills[skill] = std::min<uint32>(fields[1 + skill].GetUInt32(), uint32(SKILL_MAX));
                        itr->second.stage = uint8(std::min<uint32>(fields[12].GetUInt32(), 255));
                        if (fields[6].GetUInt32())
                            away.insert(key);
                        if (std::string const nick = fields[7].GetString(); !nick.empty())
                            itr->second.name = nick;
                    } while (result->NextRow());

                Store(guid, pets, away);
            }));
        }

    private:
        void Store(ObjectGuid owner, std::map<uint32, Pet> const& pets, std::set<uint32> const& away)
        {
            auto roster = std::make_shared<Roster>();
            roster->owned = pets.size();
            for (auto const& [key, pet] : pets)
                if (!away.count(key))
                    roster->pets.push_back(pet);
            // Of those who know equally much, others come every time.
            Trinity::Containers::RandomShuffle(roster->pets);
            std::stable_sort(roster->pets.begin(), roster->pets.end(), [](Pet const& left, Pet const& right) { return left.Total() > right.Total(); });

            std::lock_guard<std::mutex> guard(_lock);
            _rosters[owner] = std::move(roster);
        }

        std::mutex _lock;
        std::unordered_map<ObjectGuid, std::shared_ptr<Roster const>> _rosters;
        std::unordered_map<ObjectGuid, std::string> _told;
    };

    Rosters _rosters;

    // What a wearer and their fighting pets share.
    struct Gang
    {
        ObjectGuid target;                              // empty when there is nobody to bite
        bool over = false;                              // the set is off
        std::set<uint32 /*key*/> out;
    };

    bool IsFoe(Player* owner, Unit* target)
    {
        return target && target->IsAlive() && owner->GetCombatManager().IsInCombatWith(target) && owner->IsWithinDistInMap(target, LEASH)
            && owner->IsValidAttackTarget(target) && owner->CanSeeOrDetect(target) && !target->HasBreakableByDamageCrowdControlAura();
    }

    void Hit(Player* owner, Unit* target, uint32 spell, float damage)
    {
        owner->CastSpell(target, spell, CastSpellExtraArgs(TRIGGERED_FULL_MASK).AddSpellBP0(int32(std::lround(damage))));
    }

    struct MenageriePetAI : public CreatureAI
    {
        MenageriePetAI(Creature* creature, ObjectGuid owner) : CreatureAI(creature), _owner(owner) { }

        void MoveInLineOfSight(Unit* /*who*/) override { }
        void AttackStart(Unit* /*target*/) override { }
        void EnterEvadeMode(EvadeReason /*why*/) override { }
        void OnCharmed(bool /*isNew*/) override { }

    protected:
        ObjectGuid const _owner;
    };

    struct FighterAI : public MenageriePetAI
    {
        FighterAI(Creature* creature, ObjectGuid owner, std::shared_ptr<Gang> gang, Pet const& pet, float angle)
            : MenageriePetAI(creature, owner), _gang(std::move(gang)), _key(pet.key), _angle(angle), _damage(BITE + BITE_POWER * pet.skills[POWER] / SKILL_MAX),
            _every(uint32(BITE_EVERY - BITE_RUN * pet.skills[RUN] / SKILL_MAX)), _next(urand(300, 1500)) { }

        void UpdateAI(uint32 diff) override
        {
            if (_gone)
                return;

            Player* owner = ObjectAccessor::GetPlayer(*me, _owner);
            if (_gang->over || !owner || !owner->IsAlive() || !me->IsWithinDist(owner, LEASH * 2))
                return Leave();

            _next -= std::min(_next, diff);
            Unit* target = _gang->target ? ObjectAccessor::GetUnit(*me, _gang->target) : nullptr;
            _idle = target ? 0 : _idle + diff;
            if (_idle > IDLE_LEAVES)
                return Leave();

            Unit* to = target ? target : owner;
            if (_to != to->GetGUID())
            {
                _to = to->GetGUID();
                me->GetMotionMaster()->MoveFollow(to, target ? 0.3f : 2.0f, ChaseAngle(_angle));
            }

            if (!target || _next || !me->IsWithinDist(target, REACH) || !IsFoe(owner, target) || !me->IsWithinLOSInMap(target))
                return;

            _next = _every;
            me->SetFacingToObject(target);
            me->HandleEmoteCommand(EMOTE_ONESHOT_ATTACK_UNARMED);
            Hit(owner, target, SPELL_NIBBLE, _damage);
        }

    private:
        void Leave()
        {
            _gone = true;
            _gang->out.erase(_key);
            me->DespawnOrUnsummon();
        }

        std::shared_ptr<Gang> const _gang;
        uint32 const _key;
        float const _angle;
        float const _damage;
        uint32 const _every;
        uint32 _next;
        uint32 _idle = 0;
        ObjectGuid _to;
        bool _gone = false;
    };

    // Runs straight on, through the target, and tramples it once.
    struct HerdAI : public MenageriePetAI
    {
        HerdAI(Creature* creature, ObjectGuid owner, ObjectGuid target, Pet const& pet)
            : MenageriePetAI(creature, owner), _target(target), _damage(TRAMPLE + TRAMPLE_SKILL * pet.Total() / (SKILL_MAX * float(SKILLS))) { }

        void UpdateAI(uint32 /*diff*/) override
        {
            if (_done)
                return;

            Player* owner = ObjectAccessor::GetPlayer(*me, _owner);
            Unit* target = ObjectAccessor::GetUnit(*me, _target);
            if (!owner || !owner->IsAlive() || !target || !me->IsWithinDist(target, HERD_REACH))
                return;

            _done = true;
            if (IsFoe(owner, target))
                Hit(owner, target, SPELL_TRAMPLE, _damage);
        }

    private:
        ObjectGuid const _target;
        float const _damage;
        bool _done = false;
    };

    TempSummon* Call(Player* owner, Pet const& pet, Position const& at, uint32 duration)
    {
        TempSummon* creature = owner->GetMap()->SummonCreature(pet.entry, at, nullptr, duration, owner);
        if (!creature)
            return nullptr;

        creature->SetPhaseMask(owner->GetPhaseMask(), true);
        creature->SetFaction(owner->GetFaction());
        creature->ReplaceAllNpcFlags(UNIT_NPC_FLAG_NONE);
        creature->SetImmuneToAll(true);
        creature->SetUnitFlag(UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_UNINTERACTIBLE);
        creature->SetReactState(REACT_PASSIVE);
        creature->SetWalk(false);
        if (pet.key & SHRINE_PET)
        {
            creature->SetObjectScale(creature->GetObjectScale() * pet.scale);
            PetGarden::Glow(creature, pet.glow);
        }
        PetGarden::Grown(creature, pet.stage);
        return creature;
    }

    // 94720 - the first bonus, and the clock of the other three
    class spell_kings_menagerie : public AuraScript
    {
        PrepareAuraScript(spell_kings_menagerie);

        bool Validate(SpellInfo const* /*spell*/) override
        {
            return ValidateSpellInfo({ SPELL_LESSONS, SPELL_GANG, SPELL_STAMPEDE, SPELL_LENT_STATS, SPELL_NIBBLE, SPELL_TRAMPLE, SPELL_LENT_POWER });
        }

        // Copies of players in battlegrounds wear what their original wears, but have no pets.
        bool Load() override
        {
            return GetUnitOwner() && GetUnitOwner()->GetTypeId() == TYPEID_PLAYER && !GetUnitOwner()->ToPlayer()->GetSession()->IsVirtualSession()
                && KingsMenagerie::IsFor(GetUnitOwner()->ToPlayer());
        }

        // Every second.
        void OnTick(AuraEffect const* /*effect*/)
        {
            PreventDefaultAction();
            Player* owner = GetUnitOwner()->ToPlayer();
            if (!owner->IsInWorld() || owner->IsBeingTeleported())
                return;

            // What a pet has learned is known once its owner has left the garden, a new pet at once.
            if (_map != owner->GetMapId() || _spells != owner->GetSpellMap().size())
            {
                _map = owner->GetMapId();
                _spells = owner->GetSpellMap().size();
                _rosters.Ask(owner);
            }

            std::shared_ptr<Roster const> const roster = _rosters.Of(owner->GetGUID());
            if (!roster)
                return;

            size_t const size = GangSize(owner, *roster);
            Lend(owner, *roster);
            Report(owner, *roster, size);

            if (_herd < HERD_EVERY)
                ++_herd;
            Unit* target = owner->IsAlive() && _map != MAP_GARDEN ? FindTarget(owner) : nullptr;
            _gang->target = target ? target->GetGUID() : ObjectGuid::Empty;
            _fighting = target ? _fighting + 1 : 0;
            if (!target)
                return;

            // Two a second, so that they come running one after the other.
            uint32 called = 0;
            for (size_t i = 0; i < size && called < 2; ++i)
                if (!_gang->out.count(roster->pets[i].key))
                    called += Send(owner, roster->pets[i], float(i) * 2.0f * float(M_PI) / float(size)) ? 1 : 0;

            if (_fighting >= HERD_AFTER && _herd >= HERD_EVERY && owner->HasAura(SPELL_STAMPEDE) && playerbot::ResourceGovernor::GetPressureLevel() == playerbot::ResourcePressureLevel::Normal)
            {
                _herd = 0;
                Stampede(owner, target, *roster);
            }
        }

        void OnRemove(AuraEffect const* /*effect*/, AuraEffectHandleModes /*mode*/)
        {
            _gang->over = true;
            GetUnitOwner()->RemoveAurasDueToSpell(SPELL_LENT_STATS);
            GetUnitOwner()->RemoveAurasDueToSpell(SPELL_LENT_POWER);
        }

        static size_t GangSize(Player const* owner, Roster const& roster)
        {
            size_t const size = owner->HasAura(SPELL_GANG) ? std::clamp<size_t>(size_t(std::sqrt(float(roster.owned))), 1, GANG_MAX) : 1;
            return std::min(size, roster.pets.size());
        }

        // Whoever they look at, whoever they hit, whoever it was so far, whoever fights them: a healer looks at friends.
        Unit* FindTarget(Player* owner) const
        {
            if (!owner->IsInCombat())
                return nullptr;

            for (ObjectGuid const& guid : { owner->GetTarget(), owner->GetVictim() ? owner->GetVictim()->GetGUID() : ObjectGuid::Empty, _gang->target })
                if (guid)
                    if (Unit* unit = ObjectAccessor::GetUnit(*owner, guid); unit && IsFoe(owner, unit))
                        return unit;
            for (auto const& [guid, combat] : owner->GetCombatManager().GetPvPCombatRefs())
                if (Unit* unit = combat->GetOther(owner); IsFoe(owner, unit))
                    return unit;
            for (auto const& [guid, combat] : owner->GetCombatManager().GetPvECombatRefs())
                if (Unit* unit = combat->GetOther(owner); IsFoe(owner, unit))
                    return unit;
            return nullptr;
        }

        bool Send(Player* owner, Pet const& pet, float angle)
        {
            Position at = owner->GetPosition();
            owner->MovePositionToFirstCollision(at, frand(1.5f, 3.0f), angle);
            TempSummon* creature = Call(owner, pet, at, 0);
            if (!creature)
                return false;

            _gang->out.insert(pet.key);
            creature->SetSpeedRate(MOVE_RUN, 1.6f);
            creature->SetSpeedRate(MOVE_SWIM, 2.0f);
            creature->SetSpeedRate(MOVE_FLIGHT, 1.6f);
            creature->AIM_Initialize(new FighterAI(creature, owner->GetGUID(), _gang, pet, angle));
            return true;
        }

        static void Stampede(Player* owner, Unit* target, Roster const& roster)
        {
            std::vector<Pet const*> herd;
            for (Pet const& pet : roster.pets)
                herd.push_back(&pet);
            if (herd.size() > HERD_MAX)
                Trinity::Containers::RandomResize(herd, HERD_MAX);

            float const along = owner->GetAbsoluteAngle(target);
            for (Pet const* pet : herd)
            {
                // A loose crowd, a few yards deep and wide, that comes from behind the owner's side of the target.
                float const deep = frand(0.0f, 7.0f), wide = frand(-2.5f, 2.5f);
                Position from = target->GetPosition();
                auto go = [&](Position& at, float far, float angle) { target->MovePositionToFirstCollision(at, far, Position::NormalizeOrientation(angle - target->GetOrientation())); };
                go(from, std::fabs(wide), along + (wide < 0.0f ? -1.0f : 1.0f) * float(M_PI) / 2.0f);
                Position to = from;
                go(from, HERD_RUN + deep, along + float(M_PI));
                go(to, HERD_RUN + deep, along);
                from.SetOrientation(along);

                TempSummon* creature = Call(owner, *pet, from, HERD_LEAVES);
                if (!creature)
                    continue;

                creature->SetSpeedRate(MOVE_RUN, 1.5f);
                creature->AIM_Initialize(new HerdAI(creature, owner->GetGUID(), target->GetGUID(), *pet));
                creature->GetMotionMaster()->MovePoint(1, to, false);
            }
        }

        using Loan = std::array<int32, LENT_BY.size()>;

        static Loan Lent(Roster const& roster)
        {
            Loan lent = {};
            for (size_t i = 0; i < lent.size(); ++i)
            {
                float sum = 0.0f;
                for (size_t pet = 0; pet < std::min(roster.pets.size(), LENDERS); ++pet)
                    sum += float(roster.pets[pet].skills[LENT_BY[i]]);
                lent[i] = int32(std::lround(sum * LENT_MAX[i] / (SKILL_MAX * float(LENDERS))));
            }
            return lent;
        }

        void Lend(Player* owner, Roster const& roster)
        {
            Loan const lent = owner->HasAura(SPELL_LESSONS) ? Lent(roster) : Loan();
            bool const stats = lent[0] || lent[1] || lent[2], power = lent[3] != 0;
            if (lent == _lent && stats == owner->HasAura(SPELL_LENT_STATS) && power == owner->HasAura(SPELL_LENT_POWER))
                return;

            _lent = lent;
            owner->RemoveAurasDueToSpell(SPELL_LENT_STATS);
            owner->RemoveAurasDueToSpell(SPELL_LENT_POWER);
            if (stats)
                owner->CastSpell(owner, SPELL_LENT_STATS, CastSpellExtraArgs(TRIGGERED_FULL_MASK).AddSpellBP0(lent[0]).AddSpellBP1(lent[1]).AddSpellBP2(lent[2]));
            if (power)
                owner->CastSpell(owner, SPELL_LENT_POWER, CastSpellExtraArgs(TRIGGERED_FULL_MASK).AddSpellBP0(lent[3]).AddSpellBP1(lent[3]));
        }

        // The tooltip cannot know how far they are, so they are told when something changes.
        void Report(Player* owner, Roster const& roster, size_t size) const
        {
            std::string line;
            if (roster.pets.empty())
                line = roster.owned ? "The King's Menagerie: all your pets are on expeditions." : "The King's Menagerie: you have no companion pets yet.";
            else
            {
                line = Trinity::StringFormat("The King's Menagerie: you own {} companion {}. ", roster.owned, roster.owned == 1 ? "pet" : "pets");
                if (size == 1)
                    line += roster.pets.front().name + " fights at your side.";
                else
                    line += Trinity::StringFormat("{} fight at your side, {} first.", size, roster.pets.front().name);
                if (owner->HasAura(SPELL_LESSONS))
                    line += Trinity::StringFormat(" They lend you {} Stamina, {} Intellect, {} Spirit and {} spell power.", _lent[0], _lent[1], _lent[2], _lent[3]);
            }

            // Pieces go on one by one: only what is still true two seconds later is said.
            if (line != _line)
            {
                _line = line;
                _steady = 0;
            }
            else if (++_steady == 2 && _rosters.Tell(owner->GetGUID(), line))
                ChatHandler(owner->GetSession()).SendSysMessage(line.c_str());
        }

        void Register() override
        {
            OnEffectPeriodic += AuraEffectPeriodicFn(spell_kings_menagerie::OnTick, EFFECT_0, SPELL_AURA_PERIODIC_DUMMY);
            AfterEffectRemove += AuraEffectRemoveFn(spell_kings_menagerie::OnRemove, EFFECT_0, SPELL_AURA_PERIODIC_DUMMY, AURA_EFFECT_HANDLE_REAL);
        }

        std::shared_ptr<Gang> const _gang = std::make_shared<Gang>();
        uint32 _map = std::numeric_limits<uint32>::max();
        size_t _spells = 0;
        uint32 _fighting = 0;
        uint32 _herd = HERD_EVERY;
        Loan _lent = {};
        mutable std::string _line;
        mutable uint32 _steady = 0;
    };

    // ------------------------------------------------------------------------------------------------ how the pieces are earned

    struct Piece
    {
        uint32 item;
        char const* name;                               // as the keeper lists it
        char const* task;
        uint32 need;
        char const* given;                              // what the keeper says with it
    };

    // Each from another part of the garden. What counts is what somebody has by now, so what was done before the set was there counts too.
    enum Part : uint32 { COLLECTING, GROWING, FARMING, PLAYING, EXPLORING, RACING, FIGHTING, CHAMPION, PARTS };
    static_assert(PARTS == KingsMenagerie::PIECES);

    constexpr std::array<Piece, PARTS> PIECE =
    {{
        { 305927, "Slippers",       "Own 25 companion pets",                                    25, "So many little feet! These are for yours." },
        { 305924, "Petting Gloves", "Let a pet grow big",                                       1,  "Look how big it is! You will need both hands now." },
        { 305925, "Treat Belt",     "Have something growing on all 12 tiles of your field",     12, "Not one weed left! Somewhere to keep all those treats." },
        { 305923, "Cuffs",          "Score in all six of my games",                             6,  "You have tried them all! You have earned something up your sleeve." },
        { 305921, "Mantle",         "Have 3 ornaments brought home from expeditions",           3,  "They have seen the world for you. Wear some of it." },
        { 305926, "Leggings",       "Race one pet up to the cup of rank C, and win it",         3,  "What a race! These are made for running." },
        { 305922, "Robe",           "Fight with one pet up to the cup of rank C, and win it",   3,  "What a fight! Nobody will take you for a beginner in this." },
        { 305920, "Crown",          "Win the cup of rank S with a pet, in races or in battles", 6,  "There is nothing above this one. Long live the King!" }
    }};

    constexpr uint32 NPC_KEEPER = 925700;
    constexpr uint32 TEXT_KEEPER = 947200;
    constexpr uint32 LOOK_EVERY = 8 * IN_MILLISECONDS;

    struct Progress
    {
        std::array<uint32, PARTS> have = {};
        uint32 given = 0;                               // a bit for each
        uint32 next = 0;                                // until they are looked at again
        bool known = false;
    };

    std::mutex _progressLock;
    std::unordered_map<ObjectGuid, Progress> _progress;

    // Into the bags, or by mail when they are full.
    void HandOver(Player* player, uint32 number)
    {
        Piece const& piece = PIECE[number];
        ItemPosCountVec dest;
        InventoryResult const room = player->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, piece.item, 1);
        ChatHandler chat(player->GetSession());
        CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
        if (room == EQUIP_ERR_OK)
        {
            player->AddItem(piece.item, 1);
            player->SaveInventoryAndGoldToDB(trans);
        }
        else if (Item* item = Item::CreateItem(piece.item, 1, player))
        {
            item->SaveToDB(trans);
            MailDraft("The King's Menagerie", std::string(piece.given) + " Your bags were full, so I am sending it this way.").AddItem(item)
                .SendMailTo(trans, player, MailSender(MAIL_CREATURE, NPC_KEEPER));
            chat.SendSysMessage("Your bags are full: it is in your mailbox.");
        }
        // With the item or not at all.
        trans->Append(Trinity::StringFormat("INSERT INTO kings_menagerie (guid, pieces) VALUES ({0}, {1}) ON DUPLICATE KEY UPDATE pieces = pieces | {1}",
            player->GetGUID().GetCounter(), 1u << number).c_str());
        CharacterDatabase.CommitTransaction(trans);
    }

    void Look(Player* player, QueryResult const& result)
    {
        if (!result || !player->IsInWorld() || player->GetMapId() != MAP_GARDEN)
            return;

        Progress progress;
        progress.known = true;
        for (auto const& [spell, state] : player->GetSpellMap())
            if (state.state != PLAYERSPELL_REMOVED && state.active && !state.disabled && PetGarden::CompanionOf(spell))
                ++progress.have[COLLECTING];
        Field* fields = result->Fetch();
        auto number = [&](size_t i) { return uint32(fields[i].GetUInt64()); };
        progress.have[COLLECTING] += number(0);
        progress.have[GROWING] = number(1);
        progress.have[RACING] = number(2);
        progress.have[FIGHTING] = number(3);
        progress.have[CHAMPION] = std::max(number(2), number(3));
        progress.have[FARMING] = number(4);
        progress.have[PLAYING] = number(5);
        progress.have[EXPLORING] = number(6);
        progress.given = number(7);

        // One at a time.
        uint32 give = PARTS;
        {
            std::lock_guard<std::mutex> guard(_progressLock);
            Progress& known = _progress[player->GetGUID()];
            progress.given |= known.given;
            progress.next = known.next;
            for (uint32 i = 0; i < PARTS && give == PARTS; ++i)
                if (progress.have[i] >= PIECE[i].need && !(progress.given >> i & 1) && sObjectMgr->GetItemTemplate(PIECE[i].item))
                    give = i;
            if (give != PARTS)
                progress.given |= 1u << give;
            known = progress;
        }
        if (give == PARTS)
            return;

        uint32 count = 0;
        for (uint32 i = 0; i < PARTS; ++i)
            count += progress.given >> i & 1;
        HandOver(player, give);
        ChatHandler(player->GetSession()).SendSysMessage(Trinity::StringFormat("Poppy has something for you, a part of the King's Menagerie ({} of {}): \"{}\"", count, uint32(PARTS), PIECE[give].given).c_str());
        player->GetSession()->SendAreaTriggerMessage("The King's Menagerie: %s (%u of %u)", PIECE[give].name, count, uint32(PARTS));
        TC_LOG_INFO("scripts", "King's Menagerie: {} gets item {}, {} of {}.", player->GetGUID().ToString(), PIECE[give].item, count, uint32(PARTS));
    }

    class kings_menagerie_player : public PlayerScript
    {
    public:
        kings_menagerie_player() : PlayerScript("kings_menagerie_player") { }

        void OnUpdate(Player* player, uint32 diff) override
        {
            if (player->GetMapId() != MAP_GARDEN || !KingsMenagerie::IsFor(player) || player->GetSession()->IsVirtualSession() || !PetGarden::IsOpen())
                return;

            {
                std::lock_guard<std::mutex> guard(_progressLock);
                uint32& next = _progress[player->GetGUID()].next;
                if (next > diff)
                {
                    next -= diff;
                    return;
                }
                next = LOOK_EVERY;
            }

            // 1048576: one more of a kind, or one of the shrine's (pet_garden.cpp, COPY and SHRINE_PET); the first of each kind are spells
            player->GetSession()->GetQueryProcessor().AddCallback(CharacterDatabase.AsyncQuery(Trinity::StringFormat(
                "SELECT CAST(COALESCE(SUM(pet >= 1048576), 0) AS UNSIGNED), CAST(COALESCE(MAX(stage), 0) AS UNSIGNED), CAST(COALESCE(MAX(race_rank), 0) AS UNSIGNED), "
                "CAST(COALESCE(MAX(battle_rank), 0) AS UNSIGNED), CAST((SELECT COUNT(*) FROM pet_garden_farm WHERE guid = {0} AND crop > 0) AS UNSIGNED), "
                "CAST((SELECT COUNT(*) FROM pet_garden_game WHERE guid = {0} AND best > 0) AS UNSIGNED), CAST(COALESCE((SELECT BIT_COUNT(ornaments) FROM pet_garden WHERE guid = {0}), 0) AS UNSIGNED), "
                "CAST(COALESCE((SELECT pieces FROM kings_menagerie WHERE guid = {0}), 0) AS UNSIGNED) FROM pet_garden_pet WHERE guid = {0}", player->GetGUID().GetCounter()).c_str())
                .WithCallback([session = player->GetSession(), guid = player->GetGUID()](QueryResult result)
            {
                if (Player* owner = session->GetPlayer(); owner && owner->GetGUID() == guid)
                    Look(owner, result);
            }));
        }

        void OnLogout(Player* player) override
        {
            _rosters.Forget(player->GetGUID());
            std::lock_guard<std::mutex> guard(_progressLock);
            _progress.erase(player->GetGUID());
        }

        void OnDelete(ObjectGuid guid, uint32 accountId) override
        {
            if (accountId == KingsMenagerie::Account())
                CharacterDatabase.Execute(Trinity::StringFormat("DELETE FROM kings_menagerie WHERE guid = {}", guid.GetCounter()).c_str());
        }
    };

    class kings_menagerie_world : public WorldScript
    {
    public:
        kings_menagerie_world() : WorldScript("kings_menagerie_world") { }

        void OnConfigLoad(bool /*reload*/) override
        {
            CharacterDatabase.DirectExecute("CREATE TABLE IF NOT EXISTS kings_menagerie (guid INT UNSIGNED NOT NULL PRIMARY KEY, "
                "pieces INT UNSIGNED NOT NULL COMMENT 'a bit for each piece of the set that was given: slippers, gloves, belt, cuffs, mantle, leggings, robe, crown') ENGINE=InnoDB");
        }
    };
}

void KingsMenagerie::ShowTo(Player* player, Creature* keeper, uint32 lost, uint32 back)
{
    Progress progress;
    {
        std::lock_guard<std::mutex> guard(_progressLock);
        if (auto itr = _progress.find(player->GetGUID()); itr != _progress.end())
            progress = itr->second;
    }

    ClearGossipMenuFor(player);
    if (progress.known)
        for (uint32 i = 0; i < PARTS; ++i)
        {
            Piece const& piece = PIECE[i];
            if (!(progress.given >> i & 1))
                AddGossipItemFor(player, GOSSIP_ICON_INTERACT_1, Trinity::StringFormat("{}: {}. ({} of {})", piece.name, piece.task, std::min(progress.have[i], piece.need), piece.need), GOSSIP_SENDER_MAIN, back);
            else if (player->HasItemCount(piece.item, 1, true))
                AddGossipItemFor(player, GOSSIP_ICON_CHAT, Trinity::StringFormat("{}: yours!", piece.name), GOSSIP_SENDER_MAIN, back);
            else
                AddGossipItemFor(player, GOSSIP_ICON_CHAT, Trinity::StringFormat("{}: lost. May I have another?", piece.name), GOSSIP_SENDER_MAIN, lost + i);
        }
    AddGossipItemFor(player, GOSSIP_ICON_CHAT, progress.known ? "Thank you, Poppy." : "I will ask again in a moment.", GOSSIP_SENDER_MAIN, back);
    SendGossipMenuFor(player, TEXT_KEEPER, keeper);
}

void KingsMenagerie::Replace(Player* player, uint32 piece)
{
    bool given = false;
    {
        std::lock_guard<std::mutex> guard(_progressLock);
        if (auto itr = _progress.find(player->GetGUID()); itr != _progress.end())
            given = piece < PARTS && itr->second.given >> piece & 1;
    }
    if (given && !player->HasItemCount(PIECE[piece].item, 1, true))
        HandOver(player, piece);
}

void AddSC_kings_menagerie()
{
    RegisterSpellScript(spell_kings_menagerie);
    new kings_menagerie_player();
    new kings_menagerie_world();
}
