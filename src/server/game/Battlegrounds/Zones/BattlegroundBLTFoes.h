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

#ifndef __BATTLEGROUNDBLTFOES_H
#define __BATTLEGROUNDBLTFOES_H

// What Balin's Tomb's enemies do besides swinging (wow/import/balin/raw,
// war3map.w3a / war3map_lf.j): their WC3 abilities, regeneration and
// immunities, the boss triggers (the Watcher's tendrils, the Malice of Sauron's
// feast, the Balrog's quakes, Ugluk's reinforcements...), the patrols and the
// counter-attack after the Cave Troll. The numbers are WC3's; the hero layer
// (BattlegroundBLTHero.h) deals the damage.
//
// Every combat hook only reads state or queues: a swing never spawns, stuns or
// kills anyone in the middle of the core's own damage code.

#include "Define.h"
#include "ObjectGuid.h"
#include "Position.h"

#include <array>
#include <functional>
#include <map>
#include <string>
#include <vector>

class BattlegroundBLT;
class BltFog;
class BltHeroLayer;
class Creature;
class Map;
class Unit;
struct BltUnit;

class BltFoes
{
public:
    enum PatrolId : uint8
    {
        PATROL_TOMB,            // WC3 Hg: from the troll's death, before the tomb
        PATROL_HALLS,           // HG: from Shuluk's death, the great halls
        PATROL_DEEPS,           // Hj: once the great doors fall
        PATROL_WOLVES_EAST,     // HL: outdoors, until the ambush
        PATROL_WOLVES_WEST,     // Hm
        PATROL_COUNT
    };

    explicit BltFoes(BattlegroundBLT* bg) : _bg(bg) { }

    void Reset();
    void OnEnd() { _ended = true; }
    void Update(uint32 diff);

    void OnSpawn(Creature* creature, bool heldBack = false);    // every unit the run spawns
    void SetArriving(bool on) { _arriving = on; }               // a unit is entering the map: unseen until OnSpawn
    void OnTableUnit(Creature* creature, BltUnit const& unit);  // one the map placed: rooms, burrowed beasts
    void OnDeath(Creature* creature);

    void UpdateSeen(BltFog const& fog);                         // who stands where the party sees
    bool HiddenByFog(ObjectGuid guid) const;

    // combat hooks (BltHeroLayer::CalculateMeleeDamage / DealAbilityDamage)
    void Swing(Unit* attacker, Unit* victim, float& damage, bool& crit);    // the roll, before armor
    void Struck(Unit* attacker, Unit* victim, uint32& dealt, bool attack);  // the final amount
    float DamageTaken(Unit const* victim, bool spell) const;                // immunity, reductions
    float ArmorBonus(Unit const* unit) const;
    float Evasion(Unit const* unit) const;                                  // percent

    // the run's events (BattlegroundBLT)
    void OnTrollDown(Position const& where);
    void OnDenAttacked();                                       // Glarug or Ghol: the wolves
    void OnArashgulFell(Position const& where);                 // his first death: he rises
    void OnBossDown(uint8 var, Position const& where);
    void OnOutside();                                           // out of the mines: wolves, no more patrols
    void OnAmbush();                                            // the raids begin: no more wolves
    void OnArmyReleased();
    void OnTreasureTaken();                                     // the King's Emerald: ghosts
    void OnCrateBroken(Position const& where);                  // rats
    void StartPatrol(PatrolId id);

private:
    static uint32 constexpr MAX_ABILITIES = 4;

    struct Foe
    {
        uint32 entry = 0;
        int16 kit = -1;                                         // into the kit table
        std::array<uint32, MAX_ABILITIES> ready{};              // GameTimeMS an ability is up again
        float regen = 0.0f, regenCarry = 0.0f;                  // health a second
        float bonusDamage = 0.0f, bonusArmor = 0.0f;
        uint8 reduction = 0;                                    // A02L level: attacks hurt less
        uint8 spellReduction = 0;                               // A055 level: spells hurt less
        uint8 power = 0;                                        // Uruks: Damage Multiplier level; Ugluk: calls made
        int8 room = -1;                                         // counted for a side path when the room empties
        uint32 roarUntil = 0;                                   // Roar: triple damage
        uint32 pausedUntil = 0;
        uint32 dieAt = 0;                                       // a summon's timed life
        ObjectGuid hitBy;
        uint32 hitAt = 0;
        uint32 shownUntil = 0;                                  // struck someone from the fog
        bool seen = true;                                       // the party sees it (BltFog)
        bool raised = false;                                    // Animate Dead takes a corpse once
        bool dead = false;
    };

    // A burning spot, or fire that follows its caster.
    struct Burn
    {
        ObjectGuid caster;
        Position pos;
        bool follow = false;
        bool single = false;                                    // one random enemy a tick (WC3 phoenix fire)
        uint32 until = 0, next = 0, period = 250;
        float yards = 0.0f, amount = 0.0f;
        uint32 spell = 0;
    };

    struct Venom                                                // poison: the strongest, refreshed
    {
        ObjectGuid from;
        float amount = 0.0f;
        uint32 until = 0, next = 0;
    };

    struct Howl                                                 // Howl of Terror: weaker attacks
    {
        float factor = 1.0f;
        uint32 until = 0;
    };

    struct Patrol
    {
        bool on = false;
        std::vector<ObjectGuid> units;
        std::vector<uint16> route;                              // rects, round and round
        uint32 readyAt = 0;
        uint8 leg = 0;
    };

    struct Aura                                                 // a foe whose presence helps the others
    {
        ObjectGuid from;
        float yards = 0.0f;
        float damage = 0.0f;                                    // fraction more damage
        float lifeSteal = 0.0f;                                 // fraction of the damage dealt
    };

    struct Later
    {
        uint32 at = 0;
        std::function<void()> run;
    };

    BltHeroLayer* Heroes() const;
    Map* FindMap() const;
    Creature* Find(ObjectGuid guid) const;
    Foe* State(ObjectGuid guid);
    Foe const* State(ObjectGuid guid) const;
    Creature* Boss(uint8 var, Foe*& foe);                       // alive, with its state; else nullptr
    void After(uint32 ms, std::function<void()> run);
    uint8 Level() const;                                        // WC3 AN: 10 - heroes + difficulty
    uint32 Players() const;                                     // WC3 ai
    uint32 Sized(uint32 count) const;                           // a pack written for a full party
    std::vector<Unit*> LivingHeroes() const;                    // players and companions
    Unit* RandomHero(Unit const* from, float yards) const;
    bool HeroNear(uint16 rect, float units) const;              // of the rect's middle
    std::vector<Creature*> Packmates(Creature* creature, float yards) const;    // itself and the foes on its side near it

    void UpdateFoe(Creature* creature, Foe& foe, uint32 now, float regenScale);
    bool UseAbility(Creature* creature, uint8 kind, uint8 level, Unit* victim, uint32& cooldown);
    void UpdateBurns(uint32 now);
    void UpdateVenom(uint32 now);
    void UpdatePatrols(uint32 now);
    void UpdateHunts();

    void UpdateWatcher(uint32 now);
    void UpdateMalice(uint32 now);
    void UpdateFlameCallers(uint32 now);
    void RaiserYells(Creature* raiser);
    void UpdateArashgul();
    void UpdateShuluk();
    void UpdateUkharros(uint32 now);
    void UpdateBalrog(uint32 now);
    void UpdateUgluk(uint32 now);

    void Say(std::string const& text) const;
    void Pause(Creature* creature, uint32 ms, bool untouchable);
    void Resume(Creature* creature) const;                      // back to its victim after a scripted move
    void Stun(Unit* caster, Unit* target, float seconds) const;
    void Slow(Unit* caster, Unit* target, float seconds, int32 movePct, int32 attackPct = 0) const;
    void Hurt(Unit* caster, Unit* victim, uint32 amount, uint32 spell) const;   // exact, past every defence
    void FlameStrike(Creature* caster, Position const& where, uint32 castMs, float yards, float amount);
    void FollowingFire(Creature* caster, uint32 ms, float yards, float amount, bool single, uint32 period, uint32 spell);
    void Quake(Creature* balrog, Foe& foe);
    void UglukCall(Creature* ugluk, Foe& foe);
    void CallSpirits(Creature* malice, Foe& foe);
    void Wake(std::vector<ObjectGuid>& pack);
    void WatcherLashes(bool delayed);
    void EliteWave();
    Creature* Spawn(uint32 entry, Position const& where, uint32 lifeMs, bool hunt, bool summoned);
    void SpawnPack(uint32 entry, uint16 rect, uint32 count);    // hunting, anywhere in the rect
    void SpawnUruks(uint16 rect, uint32 count, uint8 power);
    bool AnimateDead(Creature* caster, uint32 count);
    void SpawnTendril(Unit const* around, float minUnits, float maxUnits);
    uint32 LivingTendrils();
    void SpawnPatrol(PatrolId id, uint32 now);
    static Position Around(Position const& center, float minYards, float maxYards);
    static Position CenterOf(uint16 rect);

    BattlegroundBLT* _bg;
    std::map<ObjectGuid, Foe> _foes;
    std::vector<Burn> _burns;
    std::map<ObjectGuid, Venom> _venom;
    std::map<ObjectGuid, Howl> _howls;
    std::vector<Aura> _auras;
    std::vector<Later> _later;
    std::array<Patrol, PATROL_COUNT> _patrols{};
    std::vector<ObjectGuid> _hunts;                             // keep coming for the party
    uint32 _tick = 0, _slowTick = 0;
    bool _ended = false;
    bool _arriving = false;

    std::vector<ObjectGuid> _angmarBeasts, _maliceBeasts;       // WC3 J[1], J[2]: burrowed until their master is hurt
    std::array<uint32, 2> _roomDead{};                          // of the Hall of Azir and of the ledge
    std::array<bool, 2> _roomDone{};
    std::vector<ObjectGuid> _tendrils;
    uint32 _tendrilAt = 0;
    uint32 _hintAt = 0;                                         // "weapons cannot hurt it"
    uint32 _maliceAdds = 0, _maliceSleep = 0, _maliceCoil = 0, _maliceSpirits = 0;
    std::vector<ObjectGuid> _spirits;                           // the Malice's risen dead
    std::array<uint32, 4> _flameAt{};                           // Shuluk, Glarug, Ghol, the Emissary
    bool _flameSaid = false;
    bool _bloodSaid = false;
    bool _maliceSaid = false;
    bool _arashgulSaid = false;
    uint8 _shulukPhase = 0;
    uint32 _ukharrosStrike = 0, _ukharrosSpirit = 0;
    uint32 _balrogBolt = 0, _balrogRoar = 0, _balrogStomp = 0;
    uint8 _balrogQuakes = 0;
    uint32 _uglukCharge = 0, _uglukStorm = 0;
    uint32 _eliteAt = 0;
    bool _ghostsCalled = false;
};

#endif
