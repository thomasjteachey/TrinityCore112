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

#include "BattlegroundBLTFoes.h"
#include "BattlegroundBLT.h"
#include "BattlegroundBLTData.h"
#include "BattlegroundBLTHero.h"
#include "Containers.h"
#include "Creature.h"
#include "GameTime.h"
#include "Map.h"
#include "MotionMaster.h"
#include "MoveSpline.h"
#include "Player.h"
#include "Random.h"
#include "SpellAuras.h"
#include "StringFormat.h"
#include "TemporarySummon.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace
{
    float constexpr Y = kBltWc3ToYards;                     // WC3 units -> yards
    uint32 constexpr TICK = 250;
    uint32 constexpr SLOW_TICK = 2000;                      // patrols and hunts
    uint32 constexpr WC3_DIFFICULTY = 1;                    // aT: Normal
    uint32 constexpr HIT_MEMORY = 3000;                     // a boss trigger fires while the boss is being hit
    uint32 constexpr FOG_ATTACK_SHOWN = 2000;               // who strikes from the fog of war is seen this long

    enum FoeEntries : uint32
    {
        FOE_URUK        = 924000,   // N00M
        FOE_UGLUK       = 924001,   // O001
        FOE_MALICE      = 924004,   // U004
        FOE_WATCHER     = 924006,   // U009
        FOE_BEAST       = 924011,   // n004
        FOE_SPIDER      = 924015,   // n00D
        FOE_FLAME       = 924018,   // n00I Spirit of Flame
        FOE_STUNBOW     = 924021,   // n00L
        FOE_SPITTER     = 924022,   // n00N
        FOE_TENDRIL     = 924023,   // n00P
        FOE_DWELLER     = 924027,   // n00V
        FOE_LACKEY      = 924028,   // n00X
        FOE_FROST_WOLF  = 924031,   // n01O
        FOE_RIPPER      = 924036,   // n02C
        FOE_HARADRIM    = 924037,   // n02G
        FOE_SPEARS      = 924039,   // nC16
        FOE_REAVER      = 924040,   // nC17
        FOE_SLAVEDRIVER = 924041,   // nC19
        FOE_MORIA_WOLF  = 924045,   // nC39
        FOE_RAT         = 924047,   // n00A
        FOE_RAT_DEEP    = 924048,   // n00E
        FOE_RAT_HALL    = 924049,   // n00H
        FOE_PATROL_ORC  = 924050,   // n01A
        FOE_PATROL_BOSS = 924051,   // n01B
        FOE_PATROL_BOW  = 924052,   // n01C
        FOE_SPAWN       = 924053,   // n01D Balrog's Spawn
        FOE_CAVE_TROLL  = 924054,   // n01E
        FOE_GHOST       = 924055,   // n02I
        FOE_WRAITH      = 924056,   // n02J
        FOE_RISEN_BEAST = 924057,   // n02K
        FOE_CARRION     = 924059,   // u000
        FOE_SKELETAL    = 924060,   // u001
        NPC_MARKER      = 22515     // World Trigger: the spot a flame strike will hit
    };

    // Stock spells: the combat log's name and icon, and the auras that only show.
    enum FoeSpells : uint32
    {
        SPELL_LOG_SLAM      = 6343,
        SPELL_LOG_STOMP     = 20549,
        SPELL_LOG_FIRE      = 20153,
        SPELL_LOG_STRIKE    = 44190,
        SPELL_LOG_COIL      = 6789,
        SPELL_LOG_BOULDER   = 23392,
        SPELL_LOG_BOLT      = 9672,
        SPELL_LOG_BREATH    = 9573,
        SPELL_LOG_NOVA      = 122,
        SPELL_LOG_LIGHTNING = 421,
        SPELL_LOG_POISON    = 744,
        SPELL_LOG_QUAKE     = 19798,
        SPELL_LOG_PULVERIZE = 2676,
        SPELL_LOG_STORM     = 50622,
        SPELL_LIFE_STEAL    = 34914,
        SPELL_BLOODLUST     = 24185,    // melee haste, bp0
        SPELL_DAZED         = 15571,    // slower, bp0
        SPELL_HOWLED        = 1160,     // the mark only: Howl's cut is ours
        SPELL_POISONED      = 25809,
        SPELL_SLEEP         = 700,
        SPELL_STRIKE_RUNE   = 44191     // the rune under a coming flame strike
    };

    enum FoeKits : uint32               // SpellVisualKit
    {
        KIT_STOMP       = 5089,
        KIT_CLAP        = 356,
        KIT_NOVA        = 160,
        KIT_FIRE_CAST   = 60,
        KIT_FIRE_FALL   = 61,
        KIT_LIGHTNING   = 321,
        KIT_STRUCK      = 282,
        KIT_COIL        = 118,
        KIT_COIL_HIT    = 7775,
        KIT_BLOODLUST   = 6746,
        KIT_ROAR        = 388,
        KIT_HOWL        = 389,
        KIT_BREATH      = 6774,
        KIT_QUAKE       = 2229,
        KIT_KNOCK       = 437,
        KIT_BURNT       = 728,
        KIT_STORM       = 9858
    };

    enum AbilityKind : uint8
    {
        FA_NONE,
        FA_SLAM,            // A04S
        FA_STOMP,           // A03I
        FA_FIRE,            // A011 / Apig: burns everyone near
        FA_SPLASH,          // A04B: one enemy beside it, twice a second
        FA_LASH,            // A03C: the Watcher's, one enemy within 600
        FA_STRIKE,          // A026
        FA_BLOODLUST,       // A06T
        FA_RAISE,           // A06U
        FA_BOULDER,         // A03F
        FA_BOLT,            // A04J
        FA_BREATH,          // A00Z
        FA_NOVA,            // A03H
        FA_ROAR,            // ACro
        FA_FRENZY,          // A040
        FA_HOWL,            // A03U
        FA_VALINOR,         // A01S: the Wrath of the Noldor's fire
        FA_VALINOR_SLAM     // A03S
    };

    uint8 constexpr LV_AN = 0;          // the run's own level (10 - heroes + difficulty)
    uint8 constexpr LV_MILD = 255;      // FA_FIRE: Apig's 10 a second

    struct KitAbility { uint8 kind = FA_NONE; uint8 level = LV_AN; };

    struct FoeKit
    {
        uint32 entry;
        std::array<KitAbility, 4> ability{};
        float poison = 0.0f;            // a second, 10 s
        bool cripple = false;           // attacks slow
        float bash = 0.0f;              // percent: +25 damage and 2 s stunned
        float critChance = 0.0f, critMult = 1.0f;
        float evasion = 0.0f;           // percent
        bool noWeapons = false;         // physical immunity
        float spellTaken = 1.0f;
        float auraUnits = 0.0f, auraDamage = 0.0f, auraLifeSteal = 0.0f;
        uint8 brood = 0;                // spiders it leaves behind
    };

    // clang-format off
    std::vector<FoeKit> const& Kits()
    {
        static std::vector<FoeKit> const kits = []
        {
            std::vector<FoeKit> k;
            auto add = [&k](uint32 entry, std::array<KitAbility, 4> ability = {}) -> FoeKit&
            {
                FoeKit kit{};
                kit.entry = entry;
                kit.ability = ability;
                k.push_back(kit);
                return k.back();
            };
            add(FOE_URUK,     {{ { FA_HOWL, 3 } }});
            { FoeKit& u = add(FOE_UGLUK); u.spellTaken = 0.33f; u.auraUnits = 900.0f; u.auraDamage = 0.2f; u.auraLifeSteal = 1.0f; }
            add(924002,       {{ { FA_SLAM, 4 } }}).cripple = true;                                     // Arashgul
            add(924003);                                                                                // the Balrog: UpdateBalrog
            add(FOE_MALICE).spellTaken = 0.33f;
            add(924005,       {{ { FA_BLOODLUST, 3 }, { FA_RAISE, 3 } }}).spellTaken = 0.75f;           // Ghol
            add(924009,       {{ { FA_BLOODLUST, 3 }, { FA_RAISE, 3 } }}).spellTaken = 0.75f;           // Glarug
            add(924008,       {{ { FA_BLOODLUST, 3 }, { FA_RAISE, 3 } }}).spellTaken = 0.75f;           // Shuluk
            { FoeKit& u = add(FOE_WATCHER, {{ { FA_LASH, 1 } }}); u.noWeapons = true; u.spellTaken = 0.75f; }
            { FoeKit& u = add(924007, {{ { FA_SLAM, 2 } }}); u.bash = 15.0f; u.cripple = true; }        // the Cave Troll
            add(924010,       {{ { FA_FIRE, LV_MILD }, { FA_SPLASH, LV_AN } }}).spellTaken = 0.75f;     // Ukharros
            { FoeKit& u = add(FOE_BEAST); u.poison = 75.0f; u.spellTaken = 0.5f; }
            { FoeKit& u = add(FOE_RISEN_BEAST); u.poison = 75.0f; u.spellTaken = 0.5f; }
            add(924012,       {{ { FA_FIRE, LV_AN }, { FA_BREATH, 1 } }}).noWeapons = true;             // Spirit of Udun
            add(924013,       {{ { FA_STOMP, 1 } }}).bash = 15.0f;                                      // Olog-Hai
            add(924016,       {{ { FA_SLAM, LV_AN }, { FA_BOULDER, 1 } }}).cripple = true;
            add(924017,       {{ { FA_SLAM, LV_AN }, { FA_BOULDER, 1 } }}).cripple = true;
            add(FOE_CAVE_TROLL, {{ { FA_SLAM, 4 }, { FA_BOULDER, 1 } }}).cripple = true;
            add(FOE_FLAME,    {{ { FA_FIRE, LV_MILD }, { FA_SPLASH, LV_AN } }}).spellTaken = 0.75f;
            add(924020,       {{ { FA_ROAR, 1 } }});                                                    // Wolf Rider
            add(924030,       {{ { FA_ROAR, 1 } }});                                                    // dire wolves
            add(924033,       {{ { FA_ROAR, 1 } }});
            add(FOE_STUNBOW,  {{ { FA_BOLT, 1 } }});
            add(FOE_SPITTER).poison = 5.0f;
            add(FOE_DWELLER).poison = 5.0f;
            add(FOE_TENDRIL).spellTaken = 0.75f;
            add(924025).brood = 3;                                                                      // Crawler
            { FoeKit& u = add(924026); u.poison = 5.0f; u.brood = 3; }                                  // Brood Mother
            { FoeKit& u = add(924029); u.auraUnits = 900.0f; u.auraLifeSteal = 20.0f; }                 // Goblin Lord
            { FoeKit& u = add(924034); u.poison = 15.0f; u.brood = 9; u.auraUnits = 900.0f; u.auraLifeSteal = 20.0f; }  // Breeder
            add(FOE_HARADRIM, {{ { FA_FRENZY, 1 }, { FA_RAISE, 4 }, { FA_STRIKE, LV_AN } }});
            add(924044,       {{ { FA_BLOODLUST, 2 }, { FA_RAISE, 2 } }}).evasion = 20.0f;              // Emissary
            add(924046,       {{ { FA_NOVA, 1 } }}).noWeapons = true;                                   // the spirits of Angmar
            add(FOE_WRAITH,   {{ { FA_NOVA, 1 } }}).noWeapons = true;
            add(FOE_RAT).poison = 30.0f;                                                                // rabies
            add(FOE_RAT_HALL).poison = 60.0f;
            add(FOE_RAT_DEEP).poison = 120.0f;
            { FoeKit& u = add(FOE_SPAWN); u.critChance = 20.0f; u.critMult = 2.0f; }
            add(FOE_GHOST).noWeapons = true;
            add(FOE_CARRION).spellTaken = 0.5f;
            add(FOE_SKELETAL).spellTaken = 0.5f;
            add(924063,       {{ { FA_VALINOR, 1 }, { FA_VALINOR_SLAM, 1 } }}).evasion = 20.0f;         // Wrath of the Noldor (a hero's)
            return k;
        }();
        return kits;
    }

    // By level, 1 to 10.
    float constexpr kSlam[]   = { 300, 344, 401, 477, 583, 742, 1000, 1539, 3132, 6372 };
    float constexpr kFire[]   = { 100, 112.5f, 128.57f, 150, 180, 225, 300, 450, 900, 1800 };
    float constexpr kStrike[] = { 1000, 1147, 1337, 1590, 1944, 2475, 3360, 5130, 10440, 21240 };   // A026, a quarter second
    float constexpr kUdun[]   = { 250, 286, 334, 397, 486, 618, 840, 1282, 2610, 5310 };            // A04A, Ukharros'
    float constexpr kCommand[] = { 0.15f, 0.34f, 0.59f, 0.94f, 1.48f, 2.36f, 4.13f, 9.44f, 19.88f };    // A058
    float constexpr kReduced[] = { 1.0f, 0.67f, 0.5f, 0.4f, 0.33f, 0.29f };                         // A02L / A055
    // clang-format on

    template <size_t N>
    float ByLevel(float const (&table)[N], uint8 level)
    {
        return table[std::clamp<size_t>(level, 1, N) - 1];
    }

    BltCreatureStats const* StatsOf(uint32 entry)
    {
        for (BltCreatureStats const& stats : kBltCreatureStats)
            if (stats.entry == entry)
                return &stats;
        return nullptr;
    }

    int16 KitOf(uint32 entry)
    {
        static std::unordered_map<uint32, int16> const index = []
        {
            std::unordered_map<uint32, int16> out;
            for (size_t i = 0; i < Kits().size(); ++i)
                out[Kits()[i].entry] = int16(i);
            return out;
        }();
        auto const itr = index.find(entry);
        return itr != index.end() ? itr->second : int16(-1);
    }

    bool InBox(uint16 rect, float x, float y)
    {
        BltRect const& r = kBltRects[rect];
        return x >= r.minX && x <= r.maxX && y >= r.minY && y <= r.maxY;
    }

    // The rooms whose clearing counts as a side path (WC3 BG[0], BG[3]).
    uint16 constexpr kRooms[] = { BLT_RECT_D9, BLT_RECT_dj };
    char const* const kRoomText[] = { "The Hall of Azir has been cleansed!", "The ledge of Khunbizal has been retaken!" };
    uint32 constexpr ROOM_LEFT = 10;

    uint32 RoomSize(uint8 room)
    {
        static std::array<uint32, 2> const sizes = []
        {
            std::array<uint32, 2> out{};
            for (BltUnit const& unit : kBltUnits)
                for (uint8 r = 0; r < out.size(); ++r)
                    if (InBox(kRooms[r], unit.x, unit.y))
                        ++out[r];
            return out;
        }();
        return sizes[room];
    }
}

// ------------------------------------------------------------------- basics

BltHeroLayer* BltFoes::Heroes() const
{
    return _bg->GetHeroLayer();
}

Map* BltFoes::FindMap() const
{
    return _bg->FindBgMap();
}

Creature* BltFoes::Find(ObjectGuid guid) const
{
    Map* map = FindMap();
    return map && !guid.IsEmpty() ? map->GetCreature(guid) : nullptr;
}

BltFoes::Foe* BltFoes::State(ObjectGuid guid)
{
    auto const itr = _foes.find(guid);
    return itr != _foes.end() ? &itr->second : nullptr;
}

BltFoes::Foe const* BltFoes::State(ObjectGuid guid) const
{
    auto const itr = _foes.find(guid);
    return itr != _foes.end() ? &itr->second : nullptr;
}

Creature* BltFoes::Boss(uint8 var, Foe*& foe)
{
    Creature* boss = _bg->GetNamed(var);
    foe = boss ? State(boss->GetGUID()) : nullptr;
    return boss && foe && boss->IsAlive() ? boss : nullptr;
}

void BltFoes::After(uint32 ms, std::function<void()> run)
{
    _later.push_back({ GameTime::GetGameTimeMS() + ms, std::move(run) });
}

uint8 BltFoes::Level() const
{
    return uint8(std::clamp<int32>(10 - int32(Heroes()->PowerHeroes()) + int32(WC3_DIFFICULTY), 1, 10));
}

uint32 BltFoes::Players() const
{
    return std::max<uint32>(1, _bg->_partySize);
}

uint32 BltFoes::Sized(uint32 count) const
{
    return std::max<uint32>(1, (count * _bg->SquadSize() + 4) / 5);
}

std::vector<Unit*> BltFoes::LivingHeroes() const
{
    std::vector<Unit*> out;
    BltHeroLayer* layer = Heroes();
    for (auto const& [guid, hero] : layer->_heroes)
        if (Unit* unit = layer->FindUnit(guid))
            if (unit->IsAlive() && unit->IsInWorld())
                out.push_back(unit);
    return out;
}

Unit* BltFoes::RandomHero(Unit const* from, float yards) const
{
    std::vector<Unit*> near;
    for (Unit* hero : LivingHeroes())
        if (from->GetExactDist2d(hero) <= yards && from->IsValidAttackTarget(hero))
            near.push_back(hero);
    return near.empty() ? nullptr : Trinity::Containers::SelectRandomContainerElement(near);
}

bool BltFoes::HeroNear(uint16 rect, float units) const
{
    Position const center = CenterOf(rect);
    for (Unit* hero : LivingHeroes())
        if (hero->GetExactDist2d(center) <= units * Y)
            return true;
    return false;
}

// Faction 14 calls nobody a friend, so the foes' side is the faction itself.
std::vector<Creature*> BltFoes::Packmates(Creature* creature, float yards) const
{
    std::vector<Creature*> out;
    for (auto const& [guid, foe] : _foes)
        if (!foe.dead)
            if (Creature* other = Find(guid))
                if (other->IsAlive() && other->GetFaction() == creature->GetFaction() && other->GetExactDist2d(creature) <= yards)
                    out.push_back(other);
    return out;
}

Position BltFoes::CenterOf(uint16 rect)
{
    BltRect const& r = kBltRects[rect];
    return Position((r.minX + r.maxX) * 0.5f, (r.minY + r.maxY) * 0.5f, r.z, 0.0f);
}

Position BltFoes::Around(Position const& center, float minYards, float maxYards)
{
    float const angle = frand(0.0f, 2.0f * float(M_PI)), dist = frand(minYards, maxYards);
    return Position(center.GetPositionX() + std::cos(angle) * dist, center.GetPositionY() + std::sin(angle) * dist,
        center.GetPositionZ(), Position::NormalizeOrientation(angle + float(M_PI)));
}

void BltFoes::Say(std::string const& text) const
{
    _bg->SendTextToAll(text);
}

void BltFoes::Reset()
{
    BattlegroundBLT* const bg = _bg;
    *this = BltFoes(bg);
}

// ------------------------------------------------------------------- units

void BltFoes::OnSpawn(Creature* creature, bool heldBack)
{
    if (!creature)
        return;
    Foe foe;
    foe.entry = creature->GetEntry();
    foe.kit = KitOf(foe.entry);
    if (BltCreatureStats const* stats = StatsOf(foe.entry))
    {
        foe.regen = stats->regenHP;
        // Health comes back by WC3's rules only: no refill for walking home.
        creature->SetRegenerateHealth(false);
    }
    if (foe.entry == FOE_URUK)
        foe.power = Level() >= 2 ? 2 : 1;
    if (foe.kit >= 0)
    {
        FoeKit const& kit = Kits()[foe.kit];
        if (kit.auraUnits > 0.0f)
            _auras.push_back({ creature->GetGUID(), kit.auraUnits * Y, kit.auraDamage, kit.auraLifeSteal });
        // An ability is not thrown the moment it wakes.
        uint32 const now = GameTime::GetGameTimeMS();
        for (uint32& ready : foe.ready)
            ready = now + urand(500, 3000);
    }
    foe.seen = _bg->GetFog()->Sees(creature->GetPosition());
    _foes[creature->GetGUID()] = foe;
    // Held back as it entered the map, or shown to everyone near: now it goes by the fog.
    if (foe.seen == heldBack)
        creature->UpdateObjectVisibility();
}

void BltFoes::UpdateSeen(BltFog const& fog)
{
    Map* map = FindMap();
    if (!map)
        return;
    uint32 const now = GameTime::GetGameTimeMS();
    std::vector<Creature*> changed;
    for (auto& [guid, foe] : _foes)
        if (Creature* creature = map->GetCreature(guid))
        {
            bool const seen = foe.shownUntil > now || fog.Sees(creature->GetPosition());
            if (seen == foe.seen)
                continue;
            foe.seen = seen;
            changed.push_back(creature);
        }
    for (Creature* creature : changed)
        creature->UpdateObjectVisibility();
}

bool BltFoes::HiddenByFog(ObjectGuid guid) const
{
    Foe const* foe = State(guid);
    return foe ? !foe->seen : _arriving;
}

void BltFoes::OnTableUnit(Creature* creature, BltUnit const& unit)
{
    Foe* foe = creature ? State(creature->GetGUID()) : nullptr;
    if (!foe)
        return;
    for (uint8 room = 0; room < std::size(kRooms); ++room)
        if (InBox(kRooms[room], unit.x, unit.y))
            foe->room = int8(room);

    // A Burrowed Cave Beast lies in wait, unseen, until its master is hurt.
    if (unit.flags & BLT_UNIT_BURROWED)
    {
        creature->SetReactState(REACT_PASSIVE);
        creature->SetUnitFlag(UnitFlags(UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_UNINTERACTIBLE));
        creature->SetVisible(false);
        ((unit.flags & BLT_UNIT_L3) ? _maliceBeasts : _angmarBeasts).push_back(creature->GetGUID());
    }
}

void BltFoes::OnDeath(Creature* creature)
{
    Foe* foe = creature ? State(creature->GetGUID()) : nullptr;
    if (!foe || foe->dead || _ended)
        return;
    foe->dead = true;
    foe->pausedUntil = 0;
    Position const where = creature->GetPosition();

    if (foe->room >= 0 && !_roomDone[foe->room] && ++_roomDead[foe->room] + ROOM_LEFT >= RoomSize(uint8(foe->room)))
    {
        uint8 const room = uint8(foe->room);
        _roomDone[room] = true;
        After(urand(10000, 20000), [this, room] { _bg->ClearSidePath(kRoomText[room]); });
    }

    if (foe->kit >= 0)
        if (uint8 const brood = Kits()[foe->kit].brood)
            After(0, [this, where, brood]
            {
                for (uint8 n = 0; n < brood; ++n)
                    Spawn(FOE_SPIDER, Around(where, 0.5f, 2.5f), 0, true, true);
            });

    // Each severed tendril costs the Watcher half that tendril's strength; more rise.
    if (foe->entry == FOE_TENDRIL)
        After(0, [this]
        {
            Foe* state = nullptr;
            if (Creature* watcher = Boss(BLT_VAR_JI, state))
            {
                if (Unit* hero = watcher->SelectNearestTarget(200.0f, false))
                    Hurt(hero, watcher, 2000, SPELL_LOG_SLAM);
                else
                    watcher->SetHealth(watcher->GetHealth() > 2000 ? watcher->GetHealth() - 2000 : 1);
                WatcherLashes(true);
            }
        });
}

Creature* BltFoes::Spawn(uint32 entry, Position const& where, uint32 lifeMs, bool hunt, bool summoned)
{
    Creature* creature = _bg->SpawnUnit(entry, where.GetPositionX(), where.GetPositionY(), where.GetPositionZ(), where.GetOrientation(), false);
    if (!creature)
        return nullptr;
    if (summoned)
        Heroes()->MarkSummon(creature->GetGUID());
    if (lifeMs)
        if (Foe* foe = State(creature->GetGUID()))
            foe->dieAt = GameTime::GetGameTimeMS() + lifeMs;
    if (hunt)
    {
        _hunts.push_back(creature->GetGUID());
        _bg->Hunt(creature);
    }
    return creature;
}

void BltFoes::SpawnPack(uint32 entry, uint16 rect, uint32 count)
{
    for (uint32 n = 0; n < count; ++n)
        Spawn(entry, _bg->RandomPointIn(rect), 0, true, false);
}

void BltFoes::SpawnUruks(uint16 rect, uint32 count, uint8 power)
{
    for (uint32 n = 0; n < count; ++n)
        if (Creature* uruk = Spawn(FOE_URUK, _bg->RandomPointIn(rect), 0, true, false))
            if (Foe* foe = State(uruk->GetGUID()))
                foe->power = power;
}

void BltFoes::Wake(std::vector<ObjectGuid>& pack)
{
    std::vector<ObjectGuid> beasts;
    beasts.swap(pack);
    for (ObjectGuid guid : beasts)
        if (Creature* beast = Find(guid))
        {
            beast->SetVisible(true);
            beast->RemoveUnitFlag(UnitFlags(UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_UNINTERACTIBLE));
            beast->SendPlaySpellVisual(KIT_QUAKE);
            _hunts.push_back(guid);
            _bg->Hunt(beast);
        }
}

// ------------------------------------------------------------------- combat hooks

void BltFoes::Swing(Unit* attacker, Unit* victim, float& damage, bool& crit)
{
    uint32 const now = GameTime::GetGameTimeMS();
    auto const howl = _howls.find(attacker->GetGUID());
    if (howl != _howls.end() && howl->second.until > now)
        damage *= howl->second.factor;

    Foe* foe = State(attacker->GetGUID());
    if (!foe)
        return;
    FoeKit const* kit = foe->kit >= 0 ? &Kits()[foe->kit] : nullptr;
    damage += foe->bonusDamage;
    if (kit && kit->bash > 0.0f && roll_chance_f(kit->bash))
    {
        damage += 25.0f;
        After(0, [this, from = attacker->GetGUID(), to = victim->GetGUID()]
        {
            Unit* target = Heroes()->FindUnit(to);
            if (Creature* basher = Find(from))
                if (target)
                    Stun(basher, target, 2.0f);
        });
    }
    if (foe->roarUntil > now)
        damage *= 3.0f;

    float critChance = kit ? kit->critChance : 0.0f, critMult = kit ? kit->critMult : 1.0f;
    if (foe->entry == FOE_UGLUK && foe->power)
    {
        critChance = 10.0f;
        critMult = 1.0f + 5.0f * std::min<uint8>(foe->power, 3);        // x6, x11, x16
    }
    if (foe->entry == FOE_URUK && foe->power)                           // A06L
    {
        static constexpr float kChance[] = { 50.0f, 60.0f, 70.0f, 80.0f }, kTimes[] = { 2.0f, 3.08f, 4.39f, 6.08f };
        uint8 const lv = std::min<uint8>(foe->power, 4) - 1;
        if (roll_chance_f(kChance[lv]))
            damage *= kTimes[lv];
    }
    if (critChance > 0.0f && roll_chance_f(critChance))
    {
        damage *= critMult;
        crit = true;
    }

    float command = 0.0f;
    for (Aura const& aura : _auras)
        if (aura.damage > command)
            if (Creature* from = Find(aura.from))
                if (from->IsAlive() && from->GetExactDist2d(attacker) <= aura.yards && !from->IsHostileTo(attacker))
                    command = aura.damage;
    damage *= 1.0f + command;
}

void BltFoes::Struck(Unit* attacker, Unit* victim, uint32& dealt, bool attack)
{
    uint32 const now = GameTime::GetGameTimeMS();
    // Who strikes out of the fog shows for a moment.
    if (Foe* foe = State(attacker->GetGUID()))
        foe->shownUntil = now + FOG_ATTACK_SHOWN;
    if (Foe* foe = State(victim->GetGUID()))
    {
        foe->hitBy = attacker->GetGUID();
        foe->hitAt = now;

        // Ugluk calls for help at 75, 50 and 25 percent before anything more can hurt him.
        if (foe->entry == FOE_UGLUK && foe->power < 3)
        {
            uint32 const floor = uint32(victim->GetMaxHealth() * (0.75f - 0.25f * foe->power));
            uint32 const health = victim->GetHealth();
            if (dealt >= health || health - dealt < floor)
                dealt = health > floor ? health - floor : 0;
        }

        // The Malice of Sauron puts whoever strikes him to sleep.
        if (foe->entry == FOE_MALICE && attack && now >= _maliceSleep && roll_chance_i(10))
        {
            _maliceSleep = now + urand(28000, 32000) / std::max<uint32>(1, _bg->ActiveHeroes());
            After(0, [this, from = victim->GetGUID(), to = attacker->GetGUID()]
            {
                Unit* target = Heroes()->FindUnit(to);
                if (Creature* malice = Find(from))
                    if (target && target->IsAlive() && !target->HasAura(BLT_SPELL_INVULNERABLE))
                        Heroes()->Timed(malice, target, SPELL_SLEEP, 10.0f);
            });
        }

        if (attack && !dealt && foe->kit >= 0 && Kits()[foe->kit].noWeapons && now >= _hintAt)
        {
            _hintAt = now + 45000;
            bool const watcher = foe->entry == FOE_WATCHER;
            After(0, [this, watcher]
            {
                Say(watcher ? "Weapons glance off the Watcher in the Water. Sever his tendrils!"
                            : "Weapons pass through the spirit. Only the powers of the Fellowship can harm it!");
            });
        }
    }

    Foe* foe = State(attacker->GetGUID());
    if (!foe || !attack || !dealt)
        return;
    FoeKit const* kit = foe->kit >= 0 ? &Kits()[foe->kit] : nullptr;
    if (kit && kit->poison > 0.0f)
    {
        Venom& venom = _venom[victim->GetGUID()];
        if (venom.until <= now || kit->poison >= venom.amount)
        {
            if (venom.until <= now)
                venom.next = now + 1000;
            venom.amount = kit->poison;
            venom.from = attacker->GetGUID();
        }
        venom.until = now + 10000;
    }
    if (kit && kit->cripple)
        After(0, [this, from = attacker->GetGUID(), to = victim->GetGUID()]
        {
            Unit* target = Heroes()->FindUnit(to);
            if (Creature* crippler = Find(from))
                if (target)
                    Slow(crippler, target, 2.0f, -50);
        });

    // The Balrog pulverizes: every blow may shake the ground around him (A04G).
    if (foe->entry == 924003 && roll_chance_i(15))
        After(0, [this, from = attacker->GetGUID()]
        {
            if (Creature* balrog = Find(from))
            {
                balrog->SendPlaySpellVisual(KIT_STOMP);
                for (Unit* enemy : Heroes()->EnemiesNear(balrog, balrog->GetPosition(), 650.0f * Y))
                    if (!_ended)
                        Heroes()->DealAbilityDamage(balrog, enemy, balrog->GetExactDist2d(enemy) <= 450.0f * Y ? 100.0f : 50.0f, SPELL_LOG_PULVERIZE);
            }
        });

    // Life Steal, and the vampiric auras (WC3's Goblin Lord gives twenty times the blow back).
    float steal = 0.0f;
    for (Aura const& aura : _auras)
        if (aura.lifeSteal > steal)
            if (Creature* from = Find(aura.from))
                if (from->IsAlive() && from->GetExactDist2d(attacker) <= aura.yards && !from->IsHostileTo(attacker))
                    steal = aura.lifeSteal;
    if (foe->entry == FOE_UGLUK)
        steal += 0.25f;
    if (steal > 0.0f)
        Heroes()->_pendingHeals.push_back({ attacker->GetGUID(), dealt * steal, SPELL_LIFE_STEAL, 0 });
}

float BltFoes::DamageTaken(Unit const* victim, bool spell) const
{
    Foe const* foe = State(victim->GetGUID());
    if (!foe)
        return 1.0f;
    FoeKit const* kit = foe->kit >= 0 ? &Kits()[foe->kit] : nullptr;
    if (!spell)
        return kit && kit->noWeapons ? 0.0f : kReduced[std::min<uint8>(foe->reduction, 5)];
    return std::min(kit ? kit->spellTaken : 1.0f, kReduced[std::min<uint8>(foe->spellReduction, 5)]);
}

float BltFoes::ArmorBonus(Unit const* unit) const
{
    Foe const* foe = State(unit->GetGUID());
    return foe ? foe->bonusArmor : 0.0f;
}

float BltFoes::Evasion(Unit const* unit) const
{
    Foe const* foe = State(unit->GetGUID());
    if (!foe)
        return 0.0f;
    if (foe->entry == FOE_UGLUK && foe->power)
        return 7.0f + 3.0f * std::min<uint8>(foe->power, 3);            // 10, 13, 16
    return foe->kit >= 0 ? Kits()[foe->kit].evasion : 0.0f;
}

// ------------------------------------------------------------------- effects

void BltFoes::Stun(Unit* caster, Unit* target, float seconds) const
{
    if (target->IsAlive() && !target->HasAura(BLT_SPELL_INVULNERABLE))
        Heroes()->Timed(caster, target, BLT_SPELL_STUN, seconds);
}

void BltFoes::Slow(Unit* caster, Unit* target, float seconds, int32 movePct, int32 attackPct) const
{
    if (!target->IsAlive() || target->HasAura(BLT_SPELL_INVULNERABLE))
        return;
    if (attackPct)
        Heroes()->Timed(caster, target, BLT_SPELL_A01N_DEBUFF, seconds, movePct, attackPct);
    else
        Heroes()->Timed(caster, target, SPELL_DAZED, seconds, movePct);
}

void BltFoes::Hurt(Unit* caster, Unit* victim, uint32 amount, uint32 spell) const
{
    SpellNonMeleeDamage log(caster, victim, spell, SPELL_SCHOOL_MASK_NORMAL);
    log.damage = amount;
    caster->DealSpellDamage(&log, false);
    caster->SendSpellNonMeleeDamageLog(&log);
}

void BltFoes::Pause(Creature* creature, uint32 ms, bool untouchable)
{
    Foe* foe = State(creature->GetGUID());
    if (!foe)
        return;
    foe->pausedUntil = std::max(foe->pausedUntil, GameTime::GetGameTimeMS() + ms);
    creature->SetControlled(true, UNIT_STATE_ROOT);
    creature->setAttackTimer(BASE_ATTACK, std::max(creature->getAttackTimer(BASE_ATTACK), ms));
    if (untouchable)
        Heroes()->Timed(creature, creature, BLT_SPELL_INVULNERABLE, float(ms) / IN_MILLISECONDS);
}

void BltFoes::Resume(Creature* creature) const
{
    if (Unit* victim = creature->GetVictim())
        creature->GetMotionMaster()->MoveChase(victim);
}

// A rune marks the spot while the caster draws the fire down; stunning or killing
// the caster in time stops it. Then it burns for two seconds, four times a second.
void BltFoes::FlameStrike(Creature* caster, Position const& where, uint32 castMs, float yards, float amount)
{
    Map* map = FindMap();
    if (!map)
        return;
    Position spot = where;
    float const ground = map->GetHeight(spot.GetPositionX(), spot.GetPositionY(), spot.GetPositionZ() + 4.0f, true, 40.0f);
    if (ground > INVALID_HEIGHT)
        spot.m_positionZ = ground;
    Pause(caster, castMs, false);
    caster->SendPlaySpellVisual(KIT_FIRE_CAST);
    ObjectGuid marker;
    if (TempSummon* mark = map->SummonCreature(NPC_MARKER, spot, nullptr, castMs + 2500))
    {
        mark->AddAura(SPELL_STRIKE_RUNE, mark);
        marker = mark->GetGUID();
    }
    After(castMs, [this, from = caster->GetGUID(), marker, spot, yards, amount]
    {
        Creature* mark = Find(marker);
        Creature* burner = Find(from);
        if (!burner || !burner->IsAlive() || burner->HasUnitState(UNIT_STATE_STUNNED))
        {
            if (mark)
                mark->DespawnOrUnsummon();
            return;
        }
        if (mark)
            mark->SendPlaySpellVisual(KIT_FIRE_FALL);
        Burn burn;
        burn.caster = from;
        burn.pos = spot;
        burn.next = GameTime::GetGameTimeMS();
        burn.until = burn.next + 2000;
        burn.yards = yards;
        burn.amount = amount;
        burn.spell = SPELL_LOG_STRIKE;
        _burns.push_back(burn);
    });
}

void BltFoes::FollowingFire(Creature* caster, uint32 ms, float yards, float amount, bool single, uint32 period, uint32 spell)
{
    Burn burn;
    burn.caster = caster->GetGUID();
    burn.follow = true;
    burn.single = single;
    burn.next = GameTime::GetGameTimeMS();
    burn.until = burn.next + ms;
    burn.period = period;
    burn.yards = yards;
    burn.amount = amount;
    burn.spell = spell;
    _burns.push_back(burn);
}

bool BltFoes::AnimateDead(Creature* caster, uint32 count)
{
    struct Corpse { ObjectGuid guid; uint32 entry; Position where; };
    std::vector<Corpse> corpses;
    for (auto& [guid, foe] : _foes)
    {
        if (!foe.dead || foe.raised || corpses.size() >= count)
            continue;
        BltCreatureStats const* stats = StatsOf(foe.entry);
        Creature* body = stats && stats->armorType != BLT_ARMOR_HERO ? Find(guid) : nullptr;
        if (!body || body->GetExactDist2d(caster) > 1100.0f * Y || foe.entry == FOE_FLAME)
            continue;
        foe.raised = true;
        corpses.push_back({ guid, foe.entry, body->GetPosition() });
    }
    for (Corpse const& corpse : corpses)
    {
        if (Creature* body = Find(corpse.guid))
            body->DespawnOrUnsummon();
        if (Creature* risen = Spawn(corpse.entry, corpse.where, 140000, true, true))
            if (Foe* foe = State(risen->GetGUID()))
                foe->raised = true;     // leaves no corpse to raise again
    }
    return !corpses.empty();
}

// ------------------------------------------------------------------- unit abilities

bool BltFoes::UseAbility(Creature* creature, uint8 kind, uint8 level, Unit* victim, uint32& cooldown)
{
    BltHeroLayer* layer = Heroes();
    uint8 const lv = level == LV_AN ? Level() : level;
    Position const here = creature->GetPosition();
    auto enemies = [&](Position const& at, float units) { return layer->EnemiesNear(creature, at, units * Y); };
    auto inRange = [&](float units) { return creature->GetExactDist2d(victim) <= units * Y + victim->GetCombatReach() && creature->IsWithinLOSInMap(victim); };
    auto hit = [&](Unit* target, float amount, uint32 spell) { if (!_ended) layer->DealAbilityDamage(creature, target, amount, spell); };
    ObjectGuid const self = creature->GetGUID(), to = victim->GetGUID();

    switch (kind)
    {
        case FA_SLAM:
        {
            std::vector<Unit*> const near = enemies(here, 350.0f);
            if (near.empty())
                return false;
            cooldown = 6000;
            creature->SendPlaySpellVisual(KIT_CLAP);
            for (Unit* enemy : near)
            {
                Slow(creature, enemy, 4.0f, -25, -25);
                hit(enemy, ByLevel(kSlam, lv), SPELL_LOG_SLAM);
            }
            return true;
        }
        case FA_STOMP:
        case FA_VALINOR_SLAM:
        {
            bool const valinor = kind == FA_VALINOR_SLAM;
            std::vector<Unit*> const near = enemies(here, valinor ? 520.0f : 350.0f);
            if (near.empty())
                return false;
            cooldown = valinor ? 15000 : 6000;
            creature->SendPlaySpellVisual(KIT_STOMP);
            for (Unit* enemy : near)
            {
                Stun(creature, enemy, valinor ? 5.0f : 2.0f);
                hit(enemy, valinor ? 1000.0f : 100.0f, SPELL_LOG_STOMP);
            }
            return true;
        }
        case FA_FIRE:
        case FA_VALINOR:
            cooldown = 1000;
            for (Unit* enemy : enemies(here, 220.0f))
                hit(enemy, kind == FA_VALINOR ? 250.0f : level == LV_MILD ? 10.0f : ByLevel(kFire, lv), SPELL_LOG_FIRE);
            return true;
        case FA_SPLASH:
        case FA_LASH:
        {
            cooldown = 500;
            std::vector<Unit*> near = enemies(here, kind == FA_LASH ? 600.0f : 100.0f);
            if (near.empty())
                return true;
            hit(Trinity::Containers::SelectRandomContainerElement(near), kind == FA_LASH ? 200.0f : 1.5f * ByLevel(kFire, lv), SPELL_LOG_FIRE);
            return true;
        }
        case FA_STRIKE:
            if (!inRange(500.0f))
                return false;
            cooldown = 7000;        // 2 s to cast, 5 s after
            FlameStrike(creature, victim->GetPosition(), 2000, 250.0f * Y, ByLevel(kStrike, lv));
            return true;
        case FA_BLOODLUST:
        case FA_FRENZY:
        {
            // Whoever fights beside it and has none yet; itself included.
            float const reach = (kind == FA_FRENZY ? 500.0f : 600.0f) * Y;
            std::vector<Creature*> friends;
            for (Creature* ally : Packmates(creature, reach))
                if (ally->IsInCombat() && !ally->HasAura(SPELL_BLOODLUST))
                    friends.push_back(ally);
            if (friends.empty())
                return false;
            Creature* ally = Trinity::Containers::SelectRandomContainerElement(friends);
            cooldown = kind == FA_FRENZY ? 6000 : 10000;
            ally->SendPlaySpellVisual(KIT_BLOODLUST);
            if (kind == FA_FRENZY)
                layer->Timed(creature, ally, SPELL_BLOODLUST, 20.0f, 100);
            else
            {
                layer->Timed(creature, ally, SPELL_BLOODLUST, 40.0f, 40);
                layer->Timed(creature, ally, BLT_SPELL_SPEED, 40.0f, 25);
            }
            return true;
        }
        case FA_RAISE:
        {
            static constexpr uint32 kCooldown[] = { 30000, 15000, 5000, 5000 };
            if (!AnimateDead(creature, lv >= 4 ? 5 : 10))
                return false;
            cooldown = kCooldown[std::clamp<uint8>(lv, 1, 4) - 1];
            creature->SendPlaySpellVisual(KIT_COIL);
            RaiserYells(creature);
            return true;
        }
        case FA_BOULDER:
        case FA_BOLT:
        {
            bool const bolt = kind == FA_BOLT;
            if (!inRange(bolt ? 1200.0f : 800.0f))
                return false;
            cooldown = bolt ? 10000 : 8000;
            uint32 const flight = 300 + uint32(creature->GetExactDist2d(victim) * 40.0f);
            After(flight, [this, self, to, bolt]
            {
                Creature* thrower = Find(self);
                Unit* target = Heroes()->FindUnit(to);
                if (!thrower || !target || !target->IsAlive())
                    return;
                target->SendPlaySpellVisual(KIT_KNOCK);
                Stun(thrower, target, bolt ? 2.0f : 3.0f);
                Heroes()->DealAbilityDamage(thrower, target, bolt ? 1000.0f : 200.0f, bolt ? SPELL_LOG_BOLT : SPELL_LOG_BOULDER);
            });
            return true;
        }
        case FA_BREATH:
            if (!inRange(700.0f))
                return false;
            cooldown = 10000;
            creature->SetFacingToObject(victim);
            creature->SendPlaySpellVisual(KIT_BREATH);
            for (Unit* enemy : enemies(here, 800.0f))
                if (enemy == victim || std::abs(Position::NormalizeOrientation(here.GetAbsoluteAngle(enemy) - here.GetAbsoluteAngle(victim) + float(M_PI)) - float(M_PI)) < 0.35f)
                    hit(enemy, 200.0f, SPELL_LOG_BREATH);
            return true;
        case FA_NOVA:
            if (!inRange(800.0f))
                return false;
            cooldown = 8000;
            victim->SendPlaySpellVisual(KIT_NOVA);
            for (Unit* enemy : enemies(victim->GetPosition(), 300.0f))
            {
                Slow(creature, enemy, 2.0f, -50, -25);
                hit(enemy, enemy == victim ? 350.0f : 100.0f, SPELL_LOG_NOVA);
            }
            return true;
        case FA_ROAR:
        {
            if (!inRange(500.0f))
                return false;
            cooldown = 12000;
            creature->SendPlaySpellVisual(KIT_ROAR);
            uint32 const until = GameTime::GetGameTimeMS() + 3000;
            for (Creature* ally : Packmates(creature, 500.0f * Y))
                if (Foe* foe = State(ally->GetGUID()))
                    foe->roarUntil = until;
            return true;
        }
        case FA_HOWL:
        {
            std::vector<Unit*> const near = enemies(here, 500.0f);
            if (near.empty())
                return false;
            cooldown = 30000;
            creature->SendPlaySpellVisual(KIT_HOWL);
            for (Unit* enemy : near)
            {
                _howls[enemy->GetGUID()] = { 1.0f - 0.05f * std::min<uint8>(lv, 3), GameTime::GetGameTimeMS() + 30000 };
                layer->Timed(creature, enemy, SPELL_HOWLED, 30.0f);
            }
            return true;
        }
        default:
            return false;
    }
}

void BltFoes::UpdateFoe(Creature* creature, Foe& foe, uint32 now, float regenScale)
{
    if (foe.dieAt && now >= foe.dieAt)
    {
        foe.dead = foe.raised = true;
        creature->DespawnOrUnsummon();
        return;
    }
    if (foe.pausedUntil && now >= foe.pausedUntil)
    {
        foe.pausedUntil = 0;
        if (foe.entry != FOE_TENDRIL)
            creature->SetControlled(false, UNIT_STATE_ROOT);
    }
    if (foe.regen > 0.0f && creature->GetHealth() < creature->GetMaxHealth())
    {
        foe.regenCarry += foe.regen * regenScale * TICK / IN_MILLISECONDS;
        if (foe.regenCarry >= 1.0f)
        {
            uint32 const gain = uint32(foe.regenCarry);
            foe.regenCarry -= gain;
            creature->SetHealth(std::min(creature->GetMaxHealth(), creature->GetHealth() + gain));
        }
    }

    if (foe.kit < 0 || foe.pausedUntil || !creature->IsInCombat() || creature->HasUnitState(UNIT_STATE_CONTROLLED & ~UNIT_STATE_ROOT))
        return;
    Unit* victim = creature->GetVictim();
    if (!victim || !victim->IsAlive())
        return;
    FoeKit const& kit = Kits()[foe.kit];
    for (uint32 i = 0; i < MAX_ABILITIES; ++i)
    {
        if (kit.ability[i].kind == FA_NONE)
            break;
        if (now < foe.ready[i])
            continue;
        uint32 cooldown = 500;
        UseAbility(creature, kit.ability[i].kind, kit.ability[i].level, victim, cooldown);
        foe.ready[i] = now + cooldown;
        if (_ended || foe.pausedUntil || !victim->IsAlive() || !creature->IsAlive())
            return;
    }
}

void BltFoes::UpdateBurns(uint32 now)
{
    for (size_t i = 0; i < _burns.size() && !_ended;)
    {
        Burn& burn = _burns[i];
        Creature* caster = Find(burn.caster);
        if (!caster || now >= burn.until || (burn.follow && !caster->IsAlive()))
        {
            _burns.erase(_burns.begin() + i);
            continue;
        }
        ++i;
        if (now < burn.next || !caster->IsAlive())
            continue;
        burn.next += burn.period;
        Burn const fire = burn;
        Position const center = fire.follow ? caster->GetPosition() : fire.pos;
        if (fire.spell == SPELL_LOG_STORM)
            caster->SendPlaySpellVisual(KIT_STORM);
        std::vector<Unit*> burnt = Heroes()->EnemiesNear(caster, center, fire.yards);
        if (burnt.empty())
            continue;
        if (fire.single)
            burnt = { Trinity::Containers::SelectRandomContainerElement(burnt) };
        for (Unit* enemy : burnt)
        {
            if (_ended)
                return;
            if (fire.single)
                enemy->SendPlaySpellVisual(KIT_BURNT);
            Heroes()->DealAbilityDamage(caster, enemy, fire.amount, fire.spell);
        }
    }
}

void BltFoes::UpdateVenom(uint32 now)
{
    for (auto itr = _venom.begin(); itr != _venom.end() && !_ended;)
    {
        Venom& venom = itr->second;
        Unit* victim = Heroes()->FindUnit(itr->first);
        if (now >= venom.until || !victim || !victim->IsAlive())
        {
            itr = _venom.erase(itr);
            continue;
        }
        ++itr;
        if (now < venom.next)
            continue;
        venom.next += 1000;
        // Poison wears a unit down to its last breath, never past it.
        Creature* from = Find(venom.from);
        if (from && float(victim->GetHealth()) > venom.amount + 1.0f)
            Heroes()->DealAbilityDamage(from, victim, venom.amount, SPELL_LOG_POISON);
    }
}

// ------------------------------------------------------------------- the update

void BltFoes::Update(uint32 diff)
{
    if (_ended)
        return;
    _tick += diff;
    if (_tick < TICK)
        return;
    _tick = _tick % TICK;
    uint32 const now = GameTime::GetGameTimeMS();

    // What the swings and timers queued. One may queue more: the list is worked off beside the member.
    std::vector<Later> due;
    for (size_t i = 0; i < _later.size();)
    {
        if (_later[i].at <= now)
        {
            due.push_back(std::move(_later[i]));
            _later.erase(_later.begin() + i);
        }
        else
            ++i;
    }
    for (Later& later : due)
    {
        if (_ended)
            return;
        later.run();
    }

    // WC3 tuned the bosses' regeneration for four heroes and more.
    float const regenScale = std::min(1.0f, LivingHeroes().size() / 4.0f);
    for (auto itr = _foes.begin(); itr != _foes.end();)
    {
        if (_ended)
            return;
        Creature* creature = Find(itr->first);
        if (!creature)
        {
            itr = _foes.erase(itr);
            continue;
        }
        if (creature->IsAlive() && !itr->second.dead)
            UpdateFoe(creature, itr->second, now, regenScale);
        ++itr;
    }
    _auras.erase(std::remove_if(_auras.begin(), _auras.end(), [this](Aura const& aura) { return !State(aura.from) || State(aura.from)->dead; }), _auras.end());

    UpdateBurns(now);
    UpdateVenom(now);
    for (auto run : { &BltFoes::UpdateWatcher, &BltFoes::UpdateMalice, &BltFoes::UpdateFlameCallers, &BltFoes::UpdateUkharros,
        &BltFoes::UpdateBalrog, &BltFoes::UpdateUgluk })
    {
        if (_ended)
            return;
        (this->*run)(now);
    }
    if (_ended)
        return;
    UpdateShuluk();
    UpdateArashgul();

    // Angmar's burrowed beasts rise when he is hurt.
    if (!_angmarBeasts.empty())
    {
        Foe* foe = nullptr;
        if ((Boss(BLT_VAR_j5, foe) && foe->hitAt) || _bg->_namedDead[BLT_VAR_j5])
            Wake(_angmarBeasts);
    }

    if (_eliteAt && now >= _eliteAt)
    {
        _eliteAt = now + urand(200000, 240000);
        EliteWave();
    }

    _slowTick += TICK;
    if (_slowTick >= SLOW_TICK)
    {
        _slowTick = 0;
        UpdatePatrols(now);
        UpdateHunts();
        for (auto itr = _howls.begin(); itr != _howls.end();)
            itr = itr->second.until <= now ? _howls.erase(itr) : std::next(itr);
    }
}

void BltFoes::UpdateHunts()
{
    for (size_t i = 0; i < _hunts.size();)
    {
        Creature* hunter = Find(_hunts[i]);
        if (!hunter || !hunter->IsAlive())
        {
            _hunts.erase(_hunts.begin() + i);
            continue;
        }
        if (!hunter->IsInCombat())
            _bg->Hunt(hunter);
        ++i;
    }
}

// ------------------------------------------------------------------- bosses

uint32 BltFoes::LivingTendrils()
{
    _tendrils.erase(std::remove_if(_tendrils.begin(), _tendrils.end(), [this](ObjectGuid guid)
    {
        Creature* tendril = Find(guid);
        return !tendril || !tendril->IsAlive();
    }), _tendrils.end());
    return uint32(_tendrils.size());
}

void BltFoes::SpawnTendril(Unit const* around, float minUnits, float maxUnits)
{
    Creature* tendril = Spawn(FOE_TENDRIL, Around(around->GetPosition(), minUnits * Y, maxUnits * Y), 0, false, true);
    if (!tendril)
        return;
    tendril->SetControlled(true, UNIT_STATE_ROOT);
    tendril->SendPlaySpellVisual(KIT_QUAKE);
    _tendrils.push_back(tendril->GetGUID());
    _bg->Hunt(tendril);
}

// A severed tendril calls the next: at once while a hero is close, and one more later.
void BltFoes::WatcherLashes(bool delayed)
{
    Foe* foe = nullptr;
    Creature* watcher = Boss(BLT_VAR_JI, foe);
    if (!watcher)
        return;
    if (LivingTendrils() < urand(4, 6))
        if (Unit* hero = RandomHero(watcher, 400.0f * Y))
        {
            SpawnTendril(hero, 124.0f, 124.0f);
            if (roll_chance_i(50))
                SpawnTendril(watcher, 130.0f, 400.0f);
        }
    if (delayed)
        After(15000, [this]
        {
            Foe* state = nullptr;
            if (Creature* boss = Boss(BLT_VAR_JI, state))
                if (LivingTendrils() < 2)
                    if (Unit* hero = RandomHero(boss, 512.0f * Y))
                        SpawnTendril(hero, 124.0f, 124.0f);
        });
}

void BltFoes::UpdateWatcher(uint32 now)
{
    if (now < _tendrilAt)
        return;
    _tendrilAt = now + 1000;
    Foe* foe = nullptr;
    Creature* watcher = Boss(BLT_VAR_JI, foe);
    if (!watcher)
        return;
    bool inWater = false;
    for (Unit* hero : LivingHeroes())
        inWater = inWater || _bg->InRect(BLT_RECT_eq, hero);
    if (!inWater || LivingTendrils() >= urand(4, 8))
        return;
    if (Unit* hero = RandomHero(watcher, 512.0f * Y))
        SpawnTendril(hero, 124.0f, 124.0f);
    for (uint8 n = 0; n < 2; ++n)
        if (roll_chance_i(50))
            SpawnTendril(watcher, 130.0f, 400.0f);
}

// The Malice of Sauron draws back among his dead, and eats those still standing.
void BltFoes::CallSpirits(Creature* malice, Foe& foe)
{
    foe.reduction = 2 + WC3_DIFFICULTY;
    if (!_maliceSaid)
    {
        _maliceSaid = true;
        _bg->Yell(malice, "Ash nazg gimbatul...");
    }
    malice->SendPlaySpellVisual(KIT_COIL);
    malice->GetMotionMaster()->MovePoint(0, CenterOf(BLT_RECT_ct));
    _spirits.clear();
    for (uint8 n = 0; n < 5; ++n)
        if (Creature* spirit = Spawn(n < 3 ? FOE_SKELETAL : FOE_CARRION, Around(malice->GetPosition(), 2.0f, 6.0f), 40000, true, true))
            _spirits.push_back(spirit->GetGUID());
    After(8000, [this]
    {
        Foe* state = nullptr;
        Creature* boss = Boss(BLT_VAR_j7, state);
        if (!boss)
            return;
        state->reduction = 0;
        Resume(boss);
        uint32 eaten = 0;
        for (ObjectGuid guid : _spirits)
            if (Creature* spirit = Find(guid))
                if (spirit->IsAlive())
                {
                    ++eaten;
                    spirit->SendPlaySpellVisual(KIT_COIL_HIT);
                    if (Foe* dead = State(guid))
                        dead->dead = dead->raised = true;
                    spirit->DespawnOrUnsummon(500ms);
                }
        _spirits.clear();
        if (!eaten)
            return;
        Heroes()->Heal(boss, boss, 1500.0f * eaten, SPELL_LIFE_STEAL);
        Say(eaten == 1 ? std::string("The Malice of Sauron consumes the health from 1 spirit of the dead...")
                       : Trinity::StringFormat("The Malice of Sauron consumes the health from {} spirits of the dead...", eaten));
    });
}

void BltFoes::UpdateMalice(uint32 now)
{
    Foe* foe = nullptr;
    Creature* malice = Boss(BLT_VAR_j7, foe);
    if (!malice)
        return;
    float const health = malice->GetHealthPct();
    if (health <= 95.0f && !_maliceBeasts.empty())
        Wake(_maliceBeasts);
    if (!malice->IsInCombat())
        return;
    if (now >= _maliceCoil)
        if (Unit* hero = RandomHero(malice, 900.0f * Y))
        {
            _maliceCoil = now + 4000;
            malice->SendPlaySpellVisual(KIT_COIL);
            hero->SendPlaySpellVisual(KIT_COIL_HIT);
            Heroes()->DealAbilityDamage(malice, hero, 5.0f * ByLevel(kFire, Level()), SPELL_LOG_COIL);
            if (_ended)
                return;
        }
    if (health <= 95.0f && now >= _maliceAdds)
    {
        _maliceAdds = now + urand(20000, 30000);
        Position const den = CenterOf(BLT_RECT_dA);
        for (uint32 n = Sized(urand(3, 5)); n; --n)
            Spawn(FOE_RISEN_BEAST, Around(den, 0.0f, 2.5f), 60000, true, true);
        for (uint32 n = urand(0, 2); n; --n)
            Spawn(FOE_WRAITH, Around(den, 0.0f, 2.5f), 60000, true, true);
    }
    if (health <= 90.0f && now >= _maliceSpirits)
    {
        _maliceSpirits = now + 20000;
        CallSpirits(malice, *foe);
    }
}

// Shuluk, Glarug, Ghol and the Emissary set the air around them on fire.
void BltFoes::UpdateFlameCallers(uint32 now)
{
    static constexpr struct { uint8 var; float amount; } kCallers[] =
        { { BLT_VAR_j9, 150.0f }, { BLT_VAR_j6, 200.0f }, { BLT_VAR_j8, 200.0f }, { BLT_VAR_JH, 400.0f } };
    for (uint8 i = 0; i < std::size(kCallers); ++i)
    {
        Foe* foe = nullptr;
        Creature* caller = Boss(kCallers[i].var, foe);
        if (!caller || now < _flameAt[i] || !foe->hitAt || now - foe->hitAt > HIT_MEMORY || foe->pausedUntil)
            continue;
        float const health = caller->GetHealthPct();
        if (health <= 10.0f || (!i && health >= 95.0f))
            continue;
        _flameAt[i] = now + 1500 + urand(10050, 13400);
        Pause(caller, 1500, false);
        caller->SendPlaySpellVisual(KIT_FIRE_CAST);
        if (!i && !_flameSaid)
        {
            _flameSaid = true;
            _bg->Yell(caller, "For the master!");
        }
        if (!i)
            Say("|cffff0000Shuluk calls upon spirits of flame!|r");
        After(1500, [this, guid = caller->GetGUID(), amount = kCallers[i].amount]
        {
            Creature* burner = Find(guid);
            if (burner && burner->IsAlive() && !burner->HasUnitState(UNIT_STATE_STUNNED))
                FollowingFire(burner, 10000, 256.0f * Y, amount, true, 250, SPELL_LOG_FIRE);
        });
    }
}

// Shuluk jeers at some of his raisings (ahr); Glarug or Ghol says his line once (aHX).
void BltFoes::RaiserYells(Creature* raiser)
{
    if (raiser->GetGUID() == _bg->_namedGuids[BLT_VAR_j9])
    {
        uint32 const roll = urand(1, 5);
        if (roll <= 2)
            _bg->Yell(raiser, roll == 1 ? "Now what?" : "Is that all?");
        return;
    }
    if (!_bloodSaid && (raiser->GetGUID() == _bg->_namedGuids[BLT_VAR_j6] || raiser->GetGUID() == _bg->_namedGuids[BLT_VAR_j8]))
    {
        _bloodSaid = true;
        _bg->Yell(raiser, "Let blood drown the weak...");
    }
}

void BltFoes::UpdateArashgul()
{
    Foe* foe = nullptr;
    if (_arashgulSaid)
        return;
    if (Creature* arashgul = Boss(BLT_VAR_Jh, foe))
        if (arashgul->GetHealthPct() < 95.0f)
        {
            _arashgulSaid = true;
            _bg->Yell(arashgul, "Die!");
        }
}

void BltFoes::UpdateShuluk()
{
    Foe* foe = nullptr;
    Creature* shuluk = Boss(BLT_VAR_j9, foe);
    if (!shuluk || _shulukPhase >= 3)
        return;
    static constexpr float kAt[] = { 90.0f, 66.67f, 33.33f };
    if (shuluk->GetHealthPct() > kAt[_shulukPhase])
        return;
    if (!_shulukPhase++)
    {
        _bg->Yell(shuluk, "Your time has come!");
        return;
    }
    _bg->Yell(shuluk, "Cunning plan...");
    foe->reduction = foe->spellReduction = 4 + WC3_DIFFICULTY;
    shuluk->SendPlaySpellVisual(KIT_ROAR);
    After(15000, [this]
    {
        Foe* state = nullptr;
        if (Boss(BLT_VAR_j9, state))
            state->reduction = state->spellReduction = 0;
    });
}

void BltFoes::UpdateUkharros(uint32 now)
{
    Foe* foe = nullptr;
    Creature* ukharros = Boss(BLT_VAR_Jc, foe);
    if (!ukharros || !foe->hitAt || now - foe->hitAt > HIT_MEMORY || foe->pausedUntil)
        return;
    Unit* attacker = Heroes()->FindUnit(foe->hitBy);
    if (!attacker || !attacker->IsAlive())
        return;
    if (now >= _ukharrosSpirit)
    {
        _ukharrosSpirit = now + 1000 + 500 * urand(0, 2);
        uint32 alive = 0;
        for (auto const& [guid, other] : _foes)
            if (other.entry == FOE_FLAME && !other.dead)
                ++alive;
        if (alive < 8)
            Spawn(FOE_FLAME, Around(attacker->GetPosition(), 0.5f, 2.0f), 20000, true, true);
    }
    if (now >= _ukharrosStrike)
    {
        _ukharrosStrike = now + 3000 + 500 * urand(8, 12);
        Say("|cffff0000Ukharros begins casting flame strike . . .|r");
        FlameStrike(ukharros, attacker->GetPosition(), 3000, 225.0f * Y, ByLevel(kUdun, Level()));
    }
}

void BltFoes::Quake(Creature* balrog, Foe& foe)
{
    ++_balrogQuakes;
    foe.reduction = std::min<uint8>(foe.reduction + 1, 5);
    Pause(balrog, 11000, false);
    Say("|cffff0000The Balrog splits the earth beneath your feet! Get away from him!|r");
    for (uint32 n = 1; n <= 9; ++n)
        After(n * 1100, [this, guid = balrog->GetGUID()]
        {
            Creature* boss = Find(guid);
            if (!boss || !boss->IsAlive())
                return;
            boss->SendPlaySpellVisual(KIT_QUAKE);
            for (Unit* enemy : Heroes()->EnemiesNear(boss, boss->GetPosition(), 500.0f * Y))
                if (!_ended)
                    Heroes()->DealAbilityDamage(boss, enemy, enemy->GetHealth() * 0.4f + 150.0f, SPELL_LOG_QUAKE);
        });
    // +25 speed of 250 with every quake.
    Heroes()->Timed(balrog, balrog, BLT_SPELL_SPEED, 0.0f, 10 * _balrogQuakes);
}

void BltFoes::UpdateBalrog(uint32 now)
{
    Foe* foe = nullptr;
    Creature* balrog = Boss(BLT_VAR_Jg, foe);
    if (!balrog || !balrog->IsInCombat() || foe->pausedUntil)
        return;
    float const health = balrog->GetHealthPct();
    if (_balrogQuakes < 4 && health <= 80.0f - 20.0f * _balrogQuakes)
    {
        Quake(balrog, *foe);
        return;
    }

    auto lightning = [&]
    {
        if (Unit* hero = RandomHero(balrog, 1024.0f * Y))
        {
            balrog->SendPlaySpellVisual(KIT_LIGHTNING);
            hero->SendPlaySpellVisual(KIT_STRUCK);
            Heroes()->DealAbilityDamage(balrog, hero, 1500.0f, SPELL_LOG_LIGHTNING);
        }
    };
    if (health <= 95.0f && now >= _balrogBolt)
    {
        _balrogBolt = now + 1000 + 500 * urand(2, 6);
        lightning();
        if (_ended)
            return;
    }
    if (health <= 97.0f && now >= _balrogStomp)
    {
        std::vector<Unit*> const near = Heroes()->EnemiesNear(balrog, balrog->GetPosition(), 1100.0f * Y);
        if (!near.empty())
        {
            _balrogStomp = now + 2000 + 670 * urand(20, 30);
            balrog->SendPlaySpellVisual(KIT_STOMP);
            for (Unit* enemy : near)
            {
                Stun(balrog, enemy, 4.0f);
                Heroes()->DealAbilityDamage(balrog, enemy, 100.0f, SPELL_LOG_STOMP);
                if (_ended)
                    return;
            }
        }
    }
    if (health <= 91.0f && now >= _balrogRoar)
    {
        _balrogRoar = now + 6000 + 670 * urand(10, 20);
        balrog->SendPlaySpellVisual(KIT_HOWL);
        for (Unit* enemy : Heroes()->EnemiesNear(balrog, balrog->GetPosition(), 2000.0f * Y))
        {
            Heroes()->Timed(balrog, enemy, BLT_SPELL_A01J_DEBUFF, 10.0f, 50);
            Slow(balrog, enemy, 10.0f, -20, -50);
        }
        lightning();
    }
}

void BltFoes::UglukCall(Creature* ugluk, Foe& foe)
{
    static constexpr uint32 kPause[] = { 5000, 7500, 10000 };
    uint32 const pause = kPause[std::min<uint8>(foe.power, 2)];
    ++foe.power;
    Pause(ugluk, pause, true);
    ugluk->SendPlaySpellVisual(KIT_ROAR);
    if (foe.power == 1)
        _bg->Yell(ugluk, "Vanquish the weak.");
    else if (foe.power == 3)
        _bg->Yell(ugluk, "None can oppose me!");
    Say("|cffff0000Ugluk calls for reinforcements!|r");

    uint8 const power = Level() >= 6 ? 4 : 3;
    for (uint32 n = Sized(3); n; --n)
        Spawn(FOE_STUNBOW, Around(ugluk->GetPosition(), 3.0f, 7.0f), 0, true, false);
    for (uint32 n = Sized(2); n; --n)
        if (Creature* uruk = Spawn(FOE_URUK, Around(ugluk->GetPosition(), 3.0f, 7.0f), 0, true, false))
            if (Foe* state = State(uruk->GetGUID()))
                state->power = power;
    for (uint16 rect : { BLT_RECT_Dh, BLT_RECT_DH, BLT_RECT_Di, BLT_RECT_DI })
    {
        uint32 const roll = urand(1, 100);
        SpawnUruks(rect, roll <= 25 ? Sized(2) : roll <= 75 ? 1 : 0, power);
    }
    After(pause, [this]
    {
        Foe* state = nullptr;
        if (Creature* boss = Boss(BLT_VAR_JJ, state))
        {
            boss->SetObjectScale(boss->GetObjectScale() * 1.17f);
            boss->SendPlaySpellVisual(KIT_BLOODLUST);
            Say("|cffff0000Ugluk grows in power!|r");
        }
    });
}

void BltFoes::UpdateUgluk(uint32 now)
{
    Foe* foe = nullptr;
    Creature* ugluk = Boss(BLT_VAR_JJ, foe);
    if (!ugluk || foe->pausedUntil)
        return;
    if (foe->power < 3 && ugluk->GetHealth() <= uint32(ugluk->GetMaxHealth() * (0.75f - 0.25f * foe->power)))
    {
        UglukCall(ugluk, *foe);
        return;
    }
    if (!ugluk->IsInCombat() || ugluk->HasUnitState(UNIT_STATE_STUNNED))
        return;

    // Bladestorm (A049), once he has grown: nothing hurts him and nothing near him lives.
    if (foe->power && now >= _uglukStorm && !Heroes()->EnemiesNear(ugluk, ugluk->GetPosition(), 250.0f * Y).empty())
    {
        static constexpr uint32 kCooldown[] = { 45000, 30000, 15000 };
        static constexpr float kDamage[] = { 15000.0f, 25000.0f, 35000.0f };
        uint8 const lv = std::min<uint8>(foe->power, 3) - 1;
        _uglukStorm = now + kCooldown[lv] + 1500;
        _uglukCharge = std::max(_uglukCharge, now + 9000);
        Say("|cffff0000Ugluk swings his blade in a storm of steel! Run!|r");
        Pause(ugluk, 1500, false);
        ugluk->SendPlaySpellVisual(KIT_ROAR);
        After(1500, [this, damage = kDamage[lv]]
        {
            Foe* state = nullptr;
            Creature* boss = Boss(BLT_VAR_JJ, state);
            if (!boss)
                return;
            Heroes()->Timed(boss, boss, BLT_SPELL_INVULNERABLE, 6.0f);
            Heroes()->Timed(boss, boss, SPELL_DAZED, 6.0f, -50);
            FollowingFire(boss, 5000, 250.0f * Y, damage, false, 1000, SPELL_LOG_STORM);
        });
        return;
    }

    if (now >= _uglukCharge && foe->hitAt && now - foe->hitAt <= HIT_MEMORY)
    {
        Unit* attacker = Heroes()->FindUnit(foe->hitBy);
        if (!attacker || !attacker->IsAlive() || ugluk->GetExactDist2d(attacker) > 60.0f)
            return;
        _uglukCharge = now + urand(13000, 17000);
        float const speed = 550.0f * Y;
        Position const spot = attacker->GetPosition();
        ugluk->GetMotionMaster()->MoveCharge(spot.GetPositionX(), spot.GetPositionY(), spot.GetPositionZ(), speed);
        After(uint32(ugluk->GetExactDist2d(spot) / speed * IN_MILLISECONDS), [this]
        {
            Foe* state = nullptr;
            if (Creature* boss = Boss(BLT_VAR_JJ, state))
            {
                boss->SendPlaySpellVisual(KIT_STOMP);
                for (Unit* enemy : Heroes()->EnemiesNear(boss, boss->GetPosition(), 100.0f * Y))
                    Stun(boss, enemy, 3.0f);
            }
        });
    }
}

// ------------------------------------------------------------------- the run's events

void BltFoes::OnTrollDown(Position const& where)
{
    BltHeroLayer* layer = Heroes();
    auto drop = [&](char const* code) { layer->DropAt(code, where); };
    drop("I01P");
    drop("I01R");
    drop("I005");
    for (uint32 n = (Players() * 5 + 1) / 2; n; --n)
        drop("I00A");

    // The halls answer: reavers and lackeys from the east, spiders above, and two
    // packs at the far gate.
    auto gate = [this]
    {
        SpawnPack(roll_chance_i(50) ? FOE_REAVER : FOE_RIPPER, BLT_RECT_CW, Sized(5));
        SpawnPack(FOE_SPEARS, BLT_RECT_CW, Sized(5));
    };
    After(3000, [this, gate]
    {
        SpawnPack(FOE_REAVER, BLT_RECT_c4, Sized(urand(4, 6)));
        SpawnPack(FOE_LACKEY, BLT_RECT_c4, Sized(urand(3, 5)));
        SpawnPack(FOE_REAVER, BLT_RECT_cv, Sized(urand(4, 6)));
        static constexpr uint32 kSpiders[] = { FOE_SPIDER, FOE_DWELLER, FOE_SPITTER };
        for (uint32 n = Sized(3); n; --n)
            if (Creature* spider = Spawn(kSpiders[urand(0, 2)], _bg->RandomPointIn(BLT_RECT_Dv), 0, true, false))
                spider->SetHealth(spider->GetMaxHealth() / 2);
        gate();
    });
    After(39000, gate);
    StartPatrol(PATROL_TOMB);
}

void BltFoes::OnDenAttacked()
{
    uint32 const wolves = Sized(8);
    for (uint32 n = 0; n < wolves; ++n)
        After(n * 3000, [this]
        {
            Spawn(FOE_MORIA_WOLF, CenterOf(BLT_RECT_ew), 0, true, false);
            Spawn(FOE_MORIA_WOLF, CenterOf(BLT_RECT_eV), 0, true, false);
        });
}

// Arashgul's Reincarnation: he lies ten seconds, then stands up far stronger.
void BltFoes::OnArashgulFell(Position const& where)
{
    After(10000, [this, where]
    {
        Creature* risen = _bg->SpawnNamed(BLT_VAR_Jh, where.GetPositionX(), where.GetPositionY(), where.GetPositionZ(), where.GetOrientation());
        Foe* foe = risen ? State(risen->GetGUID()) : nullptr;
        if (!foe)
            return;
        _bg->Yell(risen, "Slaughter them all!");
        // +1300 strength and +60 agility, and a Command Aura for his guards.
        foe->bonusDamage = 1300.0f * kBltStrAttackBonus;
        foe->bonusArmor = 60.0f * kBltAgiDefenseBonus;
        risen->SetStatFlatModifier(UNIT_MOD_HEALTH, BASE_VALUE, float(risen->GetMaxHealth()) + 1300.0f * kBltStrHitPointBonus);
        risen->UpdateMaxHealth();
        risen->SetFullHealth();
        risen->SetAttackTime(BASE_ATTACK, uint32(risen->GetAttackTime(BASE_ATTACK) / (1.0f + 60.0f * kBltAgiAttackSpeedBonus)));
        risen->SetObjectScale(risen->GetObjectScale() * 1.3f);
        if (uint8 const level = Level() - 1)
            _auras.push_back({ risen->GetGUID(), 1500.0f * Y, ByLevel(kCommand, level), 0.0f });
        risen->SendPlaySpellVisual(KIT_ROAR);
        Say("|cffff0000Arashgul becomes enraged!|r");
        _hunts.push_back(risen->GetGUID());
        _bg->Hunt(risen);
    });
}

void BltFoes::OnBossDown(uint8 var, Position const& where)
{
    BltHeroLayer* layer = Heroes();
    switch (var)
    {
        case BLT_VAR_JI:        // the tendrils go down with the Watcher
            for (ObjectGuid guid : _tendrils)
                if (Creature* tendril = Find(guid))
                {
                    if (Foe* foe = State(guid))
                        foe->dead = foe->raised = true;
                    tendril->DespawnOrUnsummon(1s);
                }
            _tendrils.clear();
            break;
        case BLT_VAR_j9:
            layer->DropAt("I01P", where);
            layer->DropAt("I01S", where);
            if (roll_chance_i(50))
                layer->DropAt("I01R", where);
            StartPatrol(PATROL_HALLS);
            break;
        case BLT_VAR_j7:        // the slavedrivers come for their master's killers
            SpawnPack(FOE_SLAVEDRIVER, BLT_RECT_cS, Sized(10));
            break;
        case BLT_VAR_Jg:
            for (uint32 n = Players(); n; --n)
                layer->DropAt("I003", where);
            layer->DropAt("I00B", where);
            layer->DropAt("I01D", where);
            break;
        default:
            break;
    }
}

void BltFoes::OnOutside()
{
    for (uint8 id : { PATROL_TOMB, PATROL_HALLS, PATROL_DEEPS })
        _patrols[id].on = false;
    StartPatrol(PATROL_WOLVES_EAST);
    StartPatrol(PATROL_WOLVES_WEST);
}

void BltFoes::OnAmbush()
{
    _patrols[PATROL_WOLVES_EAST].on = false;
    _patrols[PATROL_WOLVES_WEST].on = false;
}

void BltFoes::OnArmyReleased()
{
    _eliteAt = GameTime::GetGameTimeMS() + urand(200000, 240000);
    // Whoever stands where the army comes through is taken to the last checkpoint.
    Position const camp = CenterOf(BLT_RECT_ef);
    for (Unit* hero : LivingHeroes())
        if (_bg->InRect(BLT_RECT_Db, hero) || _bg->InRect(BLT_RECT_C8, hero))
        {
            Position const spot = Around(camp, 0.0f, 4.0f);
            hero->NearTeleportTo(spot.GetPositionX(), spot.GetPositionY(), camp.GetPositionZ() + 1.0f, hero->GetOrientation());
            if (Player* player = hero->ToPlayer())
                Heroes()->OnRunRevive(player, 10.0f);
        }
}

void BltFoes::EliteWave()
{
    uint16 const rect = HeroNear(BLT_RECT_DI, 900.0f) ? BLT_RECT_DA : BLT_RECT_DI;
    uint32 const uruks = std::max<uint32>(1, Players() / 2);
    uint8 const power = Level() >= 2 ? 2 : 1;
    Say("|cffff0000Dol Guldur sends its best against the Fellowship!|r");
    SpawnUruks(rect, uruks, power);
    After(2000, [this, rect]
    {
        SpawnPack(FOE_STUNBOW, rect, Sized(4));
        SpawnPack(FOE_HARADRIM, rect, 1);
    });
    After(5000, [this, rect, uruks, power] { SpawnUruks(rect, uruks, power); });
}

void BltFoes::OnTreasureTaken()
{
    if (_ghostsCalled)
        return;
    _ghostsCalled = true;
    Say("|cffb95c00Spirits try to avenge the King's treasure!|r");
    Position const hall = CenterOf(BLT_RECT_D8);
    bool said = false;
    for (uint32 n = Sized(urand(6, 8)); n; --n)
        if (Creature* ghost = Spawn(FOE_GHOST, Around(hall, 240.0f * Y, 260.0f * Y), 0, true, false))
            if (!said)
            {
                said = true;
                _bg->Yell(ghost, "Kill'em all twice, that's what I say!");
            }
}

void BltFoes::OnCrateBroken(Position const& where)
{
    uint32 rat = 0, count = 0;
    if (InBox(BLT_RECT_C1, where.GetPositionX(), where.GetPositionY()))
        rat = FOE_RAT, count = urand(0, 2);
    else if (InBox(BLT_RECT_Cz, where.GetPositionX(), where.GetPositionY()))
        rat = FOE_RAT_HALL, count = roll_chance_i(50) ? urand(1, 3) : 0;
    else if (InBox(BLT_RECT_dQ, where.GetPositionX(), where.GetPositionY()))
        rat = FOE_RAT_DEEP, count = urand(0, 3);
    for (; count; --count)
        Spawn(rat, Around(where, 0.3f, 1.2f), 0, true, false);
}

// ------------------------------------------------------------------- patrols

void BltFoes::StartPatrol(PatrolId id)
{
    Patrol& patrol = _patrols[id];
    if (patrol.on)
        return;
    patrol.on = true;
    patrol.readyAt = GameTime::GetGameTimeMS() + urand(5000, 30000);
}

void BltFoes::SpawnPatrol(PatrolId id, uint32 now)
{
    Patrol& patrol = _patrols[id];
    // From checkpoint 3 on the halls' patrols set out from the lower camp.
    uint16 const camp = _bg->_checkpointsSeen.count(2) ? uint16(BLT_RECT_Dq) : uint16(BLT_RECT_DP);
    uint32 const players = Players();
    uint32 orcs = 0, bows = 0, drivers = 0, spawns = 0, trolls = 0, wolves = 0;
    std::vector<uint16> route;
    switch (id)
    {
        case PATROL_TOMB:
            if (!HeroNear(BLT_RECT_DP, 2100.0f))
                route = { BLT_RECT_DP, BLT_RECT_eG };
            else if (!HeroNear(BLT_RECT_eG, 1100.0f))
                route = { BLT_RECT_eG, BLT_RECT_DP };
            orcs = urand(2, std::max<uint32>(2, players));
            bows = urand(1, std::max<uint32>(1, players / 2));
            drivers = urand(0, 2);
            break;
        case PATROL_HALLS:
            if (!HeroNear(camp, 900.0f))
                route = { camp, BLT_RECT_DR, BLT_RECT_DQ, BLT_RECT_Dr };
            else
                route = { BLT_RECT_DQ, BLT_RECT_Dr, camp, BLT_RECT_DR };
            orcs = urand(4, std::max<uint32>(4, players + 2));
            bows = urand(2, std::max<uint32>(2, players / 2));
            drivers = urand(1, std::max<uint32>(1, players / 2));
            break;
        case PATROL_DEEPS:
            if (!HeroNear(BLT_RECT_Ds, 2240.0f))
                route = { BLT_RECT_Ds, BLT_RECT_DR };
            else
                route = { camp, BLT_RECT_Dr };
            orcs = urand(4, std::max<uint32>(4, players + 2));
            drivers = urand(1, std::max<uint32>(3, players / 2 + 1));
            spawns = urand(1, std::max<uint32>(2, players / 2));
            trolls = urand(0, 1);
            break;
        case PATROL_WOLVES_EAST:
        case PATROL_WOLVES_WEST:
        {
            uint16 const other = id == PATROL_WOLVES_EAST ? BLT_RECT_Dg : BLT_RECT_DG;
            if (!HeroNear(BLT_RECT_DI, 1100.0f))
                route = { BLT_RECT_DI, other };
            else if (!HeroNear(other, 1100.0f))
                route = { other, BLT_RECT_DI };
            wolves = urand(4, std::max<uint32>(4, players / 2 + 2));
            break;
        }
        default:
            return;
    }
    if (route.empty())
    {
        patrol.readyAt = now + 5000;        // the party stands in the way: later
        return;
    }
    patrol.route = route;
    patrol.leg = 1;
    patrol.units.clear();
    patrol.readyAt = 0;
    auto add = [&](uint32 entry, uint32 count)
    {
        for (; count; --count)
            if (Creature* unit = Spawn(entry, _bg->RandomPointIn(route.front()), 0, false, false))
                patrol.units.push_back(unit->GetGUID());
    };
    add(FOE_PATROL_ORC, orcs);
    add(FOE_PATROL_BOW, bows);
    add(FOE_PATROL_BOSS, drivers);
    add(FOE_SPAWN, spawns);
    add(FOE_CAVE_TROLL, trolls);
    add(FOE_FROST_WOLF, wolves);
}

void BltFoes::UpdatePatrols(uint32 now)
{
    for (uint8 id = 0; id < PATROL_COUNT; ++id)
    {
        Patrol& patrol = _patrols[id];
        std::vector<Creature*> units;
        for (ObjectGuid guid : patrol.units)
            if (Creature* unit = Find(guid))
                if (unit->IsAlive())
                    units.push_back(unit);
        if (units.empty())
        {
            if (!patrol.on)
                continue;
            if (!patrol.readyAt)
                patrol.readyAt = now + (id >= PATROL_WOLVES_EAST ? urand(0, 5000) : id == PATROL_DEEPS ? urand(0, 45000) : urand(0, 30000));
            else if (now >= patrol.readyAt)
                SpawnPatrol(PatrolId(id), now);
            continue;
        }

        // On the march: together from place to place; a fight leaves them where it ends.
        Position const goal = CenterOf(patrol.route[patrol.leg % patrol.route.size()]);
        uint32 marching = 0, there = 0;
        for (Creature* unit : units)
        {
            if (unit->IsInCombat())
                continue;
            ++marching;
            unit->SetHomePosition(unit->GetPosition());
            if (unit->GetExactDist2d(goal) <= 7.0f)
                ++there;
            else if (unit->movespline->Finalized())
                unit->GetMotionMaster()->MovePoint(0, Around(goal, 0.0f, 3.0f));
        }
        if (marching && there * 2 >= marching)
            patrol.leg = uint8((patrol.leg + 1) % patrol.route.size());
    }
}
