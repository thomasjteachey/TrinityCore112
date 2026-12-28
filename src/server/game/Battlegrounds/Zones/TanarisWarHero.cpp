#include "TanarisWarCamps.h"
#include "TanarisWarField.h"

#include "BattlegroundTRT.h"
#include "Creature.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "Random.h"
#include "SpellAuras.h"
#include "SpellDefines.h"
#include "SpellHistory.h"
#include "TemporarySummon.h"
#include "WorldPacket.h"

// Every commander is a hero, as in Warcraft 3: what falls near them teaches
// them, and each level brings a point for a power. The computer's side is led
// by one of its warriors, under the same rules.

namespace
{
    constexpr uint32 SPELL_LEVEL_UP_VISUAL = 47292;
}

// -------------------------------------------------------------- who they are

Player* TanarisWar::HeroOf(uint8 commander) const
{
    Commander const& c = _commanders[commander];
    ObjectGuid const guid = c.Guid.IsEmpty() ? c.Hero.Guid : c.Guid;
    return guid.IsEmpty() ? nullptr : ObjectAccessor::FindPlayer(guid);
}

// One a level but the last, whose gift is Recall.
uint8 TanarisWar::Points(Hero const& hero)
{
    uint8 spent = 0;
    for (uint8 power = 0; power < TRT_WAR_POWER_RECALL; ++power)
        spent += hero.Ranks[power];
    uint8 const earned = std::min<uint8>(hero.Level, HERO_LEVELS - 1);
    return earned > spent ? earned - spent : 0;
}

uint8 TanarisWar::PowerRank(ObjectGuid guid, TanarisWarPower power) const
{
    if (_active && !_over && !guid.IsEmpty())
        for (Commander const& c : _commanders)
            if (c.Present && (c.Guid.IsEmpty() ? c.Hero.Guid : c.Guid) == guid)
                return c.Hero.Ranks[power];
    return 0;
}

// ---------------------------------------------------------------- experience

// Shared by the side's heroes who are near and on their feet.
void TanarisWar::GainExperience(BattlegroundTRT& bg, TeamId team, Position const& where, uint32 amount)
{
    std::vector<uint8> near;
    for (size_t i = 0; i < _commanders.size(); ++i)
        if (_commanders[i].Present && _commanders[i].Team == team)
            if (Player* hero = HeroOf(uint8(i)); hero && hero->IsAlive() && hero->FindMap() == bg.FindBgMap() && hero->GetExactDist2d(&where) <= HERO_NEAR)
                near.push_back(uint8(i));
    for (uint8 commander : near)
        GiveExperience(commander, (amount + uint32(near.size()) - 1) / uint32(near.size()));
}

void TanarisWar::GiveExperience(uint8 commander, uint32 amount)
{
    Hero& hero = _commanders[commander].Hero;
    if (hero.Level >= HERO_LEVELS)
        return;
    uint8 const before = hero.Level;
    hero.Experience += amount;
    while (hero.Level < HERO_LEVELS && hero.Experience >= HERO_NEEDS[hero.Level - 1])
    {
        hero.Experience -= HERO_NEEDS[hero.Level - 1];
        ++hero.Level;
        TC_LOG_DEBUG("bg.battleground", "TanarisWar: commander {}'s hero is level {}.", commander, uint32(hero.Level));
    }
    if (hero.Level > before)
        if (Player* player = HeroOf(commander))
            player->CastSpell(player, SPELL_LEVEL_UP_VISUAL, true);
    if (hero.Level < HERO_LEVELS)
        return;
    hero.Experience = 0;
    hero.Ranks[TRT_WAR_POWER_RECALL] = 1;
}

bool TanarisWar::GrantExperience(Player* player, bool enemy, uint32 amount)
{
    TeamId const own = player->GetBGTeam() == HORDE ? TEAM_HORDE : TEAM_ALLIANCE;
    int32 const index = enemy ? int32(Enemy(own)) : _watched ? int32(own) : CommanderOf(player->GetGUID());
    if (index < 0)
        return false;
    GiveExperience(uint8(index), amount);
    return true;
}

void TanarisWar::FighterFell(BattlegroundTRT& bg, Player* victim)
{
    if (!_active || _over)
        return;
    bool const hero = std::any_of(_commanders.begin(), _commanders.end(), [victim](Commander const& c)
    {
        return c.Present && (c.Guid.IsEmpty() ? c.Hero.Guid : c.Guid) == victim->GetGUID();
    });
    GainExperience(bg, victim->GetBGTeam() == HORDE ? TEAM_ALLIANCE : TEAM_HORDE, victim->GetPosition(), hero ? HERO_EXPERIENCE : SOLDIER_EXPERIENCE);
}

// ------------------------------------------------------------------- learning

char const* TanarisWar::Learn(uint8 commander, uint8 power)
{
    Hero& hero = _commanders[commander].Hero;
    if (power >= TRT_WAR_POWER_RECALL)
        return nullptr;
    if (hero.Ranks[power] >= POWER_RANKS)
        return "You have mastered that already.";
    if (!Points(hero))
        return "You have nothing to learn it with: a new level brings a point.";
    ++hero.Ranks[power];
    if (Player* player = HeroOf(commander))
        GivePowers(player, hero);
    return nullptr;
}

void TanarisWar::GivePowers(Player* player, Hero const& hero) const
{
    for (uint8 power = 0; power < TRT_WAR_POWERS; ++power)
        if (hero.Ranks[power])
            Teach(player, TRT_WAR_SPELL_POWER + power);
}

// ------------------------------------------------------------------ the powers

void TanarisWar::PlantWarBanner(Player* hero)
{
    TeamId const team = hero->GetBGTeam() == HORDE ? TEAM_HORDE : TEAM_ALLIANCE;
    Position pos = hero->GetPosition();
    if (Creature* banner = hero->SummonCreature(team == TEAM_HORDE ? WAR_BANNER_HORDE : WAR_BANNER_ALLIANCE, pos, TEMPSUMMON_TIMED_DESPAWN, Seconds(BANNER_SECONDS)))
        banner->SetFaction(FACTION_OF[team]);
}

void TanarisWar::Bombard(Player* hero, Position const& where)
{
    uint8 const rank = PowerRank(hero->GetGUID(), TRT_WAR_POWER_BOMBARD);
    if (!rank)
        return;
    Strike strike;
    strike.Hero = hero->GetGUID();
    strike.Where = where;
    strike.Rank = rank;
    strike.Shells = BOMBARD_SHELLS;
    strike.Ms = BOMBARD_WARNING_MS;
    _strikes.push_back(strike);
}

// The first shell lands in the middle, the others around it.
void TanarisWar::UpdateStrikes(BattlegroundTRT& bg, uint32 diff)
{
    for (size_t i = 0; i < _strikes.size();)
    {
        Strike& strike = _strikes[i];
        Player* hero = ObjectAccessor::FindPlayer(strike.Hero);
        if (!hero || hero->FindMap() != bg.FindBgMap())
            strike.Shells = 0;
        for (uint32 left = diff; strike.Shells && strike.Ms <= left;)
        {
            left -= strike.Ms;
            strike.Ms = BOMBARD_SHELL_MS + left;
            float const out = strike.Shells == BOMBARD_SHELLS ? 0.0f : frand(3.0f, 7.0f), angle = frand(0.0f, 2.0f * float(M_PI));
            --strike.Shells;
            Position spot = strike.Where;
            spot.m_positionX += std::cos(angle) * out;
            spot.m_positionY += std::sin(angle) * out;
            float const ground = hero->GetMap()->GetHeight(hero->GetPhaseMask(), spot.GetPositionX(), spot.GetPositionY(), strike.Where.GetPositionZ() + 5.0f);
            if (ground > INVALID_HEIGHT)
                spot.m_positionZ = ground;
            int32 const damage = int32(std::lround(SHELL_PER_LEVEL[strike.Rank] * float(_level) * frand(0.9f, 1.1f)));
            hero->CastSpell(spot, TRT_WAR_SPELL_SHELL, CastSpellExtraArgs(TRIGGERED_FULL_MASK).AddSpellBP0(std::max<int32>(1, damage) - 1));
        }
        if (!strike.Shells)
        {
            _strikes.erase(_strikes.begin() + i);
            continue;
        }
        strike.Ms -= std::min(strike.Ms, diff);
        ++i;
    }
}

// The hero and every fighter of the side within reach, back beside their Core.
void TanarisWar::RecallHome(BattlegroundTRT& bg, Player* hero)
{
    if (!PowerRank(hero->GetGUID(), TRT_WAR_POWER_RECALL))
        return;
    TeamId const team = hero->GetBGTeam() == HORDE ? TEAM_HORDE : TEAM_ALLIANCE;
    Position const from = hero->GetPosition();
    Position const start = BesideCore(bg, team, from);
    uint8 place = 0;
    for (Player* player : Fighters(bg, team))
    {
        if (player != hero && player->GetExactDist2d(&from) > POWER_REACH)
            continue;
        float const angle = float(place) * 2.4f, out = player == hero ? 0.0f : 3.0f + std::sqrt(float(place)) * 2.0f;
        ++place;
        Position to(start.GetPositionX() + std::cos(angle) * out, start.GetPositionY() + std::sin(angle) * out, 0.0f, start.GetOrientation());
        to.m_positionZ = hero->GetMap()->GetGridHeight(to.GetPositionX(), to.GetPositionY()) + 0.5f;
        player->NearTeleportTo(to);
        for (WarUnit& unit : _units)
            if (unit.Guid == player->GetGUID())
            {
                unit.LastPos = unit.Post = to;
                unit.OnLeg = false;
                unit.Target.Clear();
                // What it was sent to is behind it now: it stays by you.
                unit.Queue.clear();
                if (unit.Current.Order != TRT_WAR_ORDER_FOLLOW)
                {
                    unit.Current = UnitOrder();
                    unit.Current.Place = to;
                }
            }
    }
    TC_LOG_DEBUG("bg.battleground", "TanarisWar: {} recalled {} fighters.", hero->GetName(), uint32(place));
}

// ------------------------------------------------------------------- the fallen

// Where whoever comes home from there stands: at the nearest Core's door. The
// side's first Core has the starting place.
Position TanarisWar::BesideCore(BattlegroundTRT& bg, TeamId team, Position const& from) const
{
    Building const* core = NearestCore(team, from);
    if (!core || core->Pos.GetExactDist2d(SITES[team].X, SITES[team].Y) < 5.0f)
        if (Position const* start = bg.GetTeamStartPosition(team))
            return *start;
    if (!core)
        return from;
    return DoorSpot(bg.GetBgMap(), *core, BUILDINGS[BUILDING_CORE].Front);
}

uint32 TanarisWar::MsUntilBack(Player const* player) const
{
    auto const dead = _deadFor.find(player->GetGUID());
    if (dead == _deadFor.end())
        return 0;
    uint32 wait = OTHERS_BACK_MS;
    for (Commander const& c : _commanders)
        if (c.Present && (c.Guid.IsEmpty() ? c.Hero.Guid : c.Guid) == player->GetGUID())
            wait = HERO_BACK_MS + HERO_BACK_PER_LEVEL_MS * uint32(c.Hero.Level);
    return wait > dead->second ? wait - dead->second : 0;
}

// Everyone but the hired is back beside their Core after a while, released or
// not. The spirit guides call no waves here (BattlegroundTRT::GetResurrectionInterval).
void TanarisWar::RaiseFallen(BattlegroundTRT& bg, uint32 diff)
{
    for (auto const& entry : bg.GetPlayers())
    {
        Player* player = ObjectAccessor::FindPlayer(entry.first);
        if (!player || player->FindMap() != bg.FindBgMap() || player->IsAlive() || player->IsBeingTeleported())
        {
            if (player && player->IsAlive())
                _deadFor.erase(entry.first);
            continue;
        }
        if (std::any_of(_units.begin(), _units.end(), [&entry](WarUnit const& unit) { return unit.Guid == entry.first && unit.Hired; }))
            continue;
        _deadFor[entry.first] += diff;
        if (MsUntilBack(player))
            continue;
        _deadFor.erase(entry.first);
        bg.RemovePlayerFromResurrectQueue(entry.first);
        player->ResurrectPlayer(1.0f);
        player->SpawnCorpseBones(false);
        player->NearTeleportTo(BesideCore(bg, player->GetBGTeam() == HORDE ? TEAM_HORDE : TEAM_ALLIANCE, player->GetPosition()));
        player->ResurrectPetAtSpiritGuide();
    }
}

// ---------------------------------------------------------------- every moment

void TanarisWar::UpdateHeroes(BattlegroundTRT& bg, uint32 diff)
{
    RaiseFallen(bg, diff);
    UpdateStrikes(bg, diff);

    for (size_t i = 0; i < _commanders.size(); ++i)
    {
        Commander& c = _commanders[i];
        bool const computer = c.Guid.IsEmpty();
        if (computer)
        {
            auto const led = std::find_if(_units.begin(), _units.end(), [&](WarUnit const& unit) { return unit.Guid == c.Hero.Guid; });
            if (led != _units.end() && !c.Present)
                led->Hired = true;      // a soldier like the others for whoever has taken over
            if (led == _units.end() || !c.Present)
                c.Hero.Guid.Clear();
            if (!c.Present)
                continue;
            // A warrior leads. With none about by the third soldier, any who fights up close.
            if (c.Hero.Guid.IsEmpty())
            {
                WarUnit* pick = nullptr;
                size_t soldiers = 0;
                for (WarUnit& unit : _units)
                {
                    Player* bot = unit.Commander == i && !unit.DeadMs ? ObjectAccessor::FindPlayer(unit.Guid) : nullptr;
                    if (!bot)
                        continue;
                    ++soldiers;
                    if (unit.Kind == TRT_WAR_MELEE && (!pick || bot->GetClass() == CLASS_WARRIOR))
                        pick = &unit;
                }
                if (pick)
                    if (Player* bot = ObjectAccessor::FindPlayer(pick->Guid); bot && (bot->GetClass() == CLASS_WARRIOR || soldiers >= 3))
                    {
                        c.Hero.Guid = pick->Guid;
                        pick->Hired = false;
                        TC_LOG_DEBUG("bg.battleground", "TanarisWar: {} leads the {}.", bot->GetName(), c.Team == TEAM_ALLIANCE ? "Alliance" : "Horde");
                    }
            }
            while (Points(c.Hero))
                if (uint8& rank = c.Hero.Ranks[urand(0, TRT_WAR_POWER_RECALL - 1)]; rank < POWER_RANKS)
                    ++rank;
        }

        Player* hero = c.Present ? HeroOf(uint8(i)) : nullptr;
        if (!hero || !hero->IsAlive() || hero->FindMap() != bg.FindBgMap())
            continue;
        Aura* strength = hero->GetAura(TRT_WAR_SPELL_HERO);
        if (!strength)
            strength = hero->AddAura(TRT_WAR_SPELL_HERO, hero);
        if (strength && strength->GetStackAmount() != c.Hero.Level)
            strength->SetStackAmount(c.Hero.Level);
        if (computer)
            UseComputerPowers(bg, uint8(i), hero);
        else
            GivePowers(hero, c.Hero);
    }
}

// When the computer's hero uses what it has learned.
void TanarisWar::UseComputerPowers(BattlegroundTRT& bg, uint8 commander, Player* hero)
{
    Commander& c = _commanders[commander];
    BattlegroundMap* map = bg.GetBgMap();
    auto ready = [&](TanarisWarPower power)
    {
        return c.Hero.Ranks[power] && !hero->GetSpellHistory()->HasCooldown(TRT_WAR_SPELL_POWER + power);
    };
    // Between two blows, whatever else it is about: a player needs no pause for one either.
    CastSpellExtraArgs const now(TriggerCastFlags(TRIGGERED_IGNORE_GCD | TRIGGERED_IGNORE_POWER_AND_REAGENT_COST | TRIGGERED_IGNORE_CAST_IN_PROGRESS |
        TRIGGERED_IGNORE_SHAPESHIFT | TRIGGERED_IGNORE_CASTER_MOUNTED_OR_ON_VEHICLE | TRIGGERED_DONT_REPORT_CAST_ERROR));

    c.Hero.Recalls = false;
    if (hero->HasUnitState(UNIT_STATE_CONTROLLED) || hero->HasUnitState(UNIT_STATE_CASTING))
    {
        c.Hero.Recalls = ready(TRT_WAR_POWER_RECALL) && hero->HasUnitState(UNIT_STATE_CASTING);
        return;
    }

    uint32 fighting = 0, near = 0;
    float health = 0.0f;
    for (WarUnit const& unit : _units)
    {
        Player* bot = unit.Team == c.Team && !unit.DeadMs ? ObjectAccessor::GetPlayer(map, unit.Guid) : nullptr;
        if (!bot || hero->GetExactDist2d(bot) > POWER_REACH)
            continue;
        fighting += unit.Target.IsEmpty() ? 0 : 1;
        if (hero->GetExactDist2d(bot) <= BANNER_RADIUS)
        {
            ++near;
            health += bot->GetHealthPct();
        }
    }

    // Beaten far from home, it takes the rest of them back.
    auto const unit = std::find_if(_units.begin(), _units.end(), [&](WarUnit const& own) { return own.Guid == hero->GetGUID(); });
    if (unit != _units.end() && ready(TRT_WAR_POWER_RECALL) && WayTo(uint8(c.Team), hero->GetPosition()) > 600.0f &&
        std::any_of(c.Groups.begin(), c.Groups.end(), [&](Group const& group) { return group.Id == unit->Group && group.Retreating; }))
    {
        c.Hero.Recalls = true;
        return;
    }

    if (fighting >= 3 && ready(TRT_WAR_POWER_CRY))
        hero->CastSpell(hero, TRT_WAR_SPELL_POWER + TRT_WAR_POWER_CRY, now);
    if (near >= 3 && health / float(near) < 65.0f && !hero->IsMounted() && ready(TRT_WAR_POWER_BANNER))
        hero->CastSpell(hero, TRT_WAR_SPELL_POWER + TRT_WAR_POWER_BANNER, now);
    if (!fighting || !ready(TRT_WAR_POWER_BOMBARD))
        return;

    // Three or more of them close together, or a building once they fight at one.
    std::vector<Player*> enemies;
    for (Player* enemy : Fighters(bg, Enemy(c.Team)))
        if (hero->GetExactDist2d(enemy) <= BOMBARD_RANGE + BOMBARD_RADIUS && hero->CanSeeOrDetect(enemy))
            enemies.push_back(enemy);
    Position spot;
    size_t most = 0;
    for (Player* enemy : enemies)
    {
        if (hero->GetExactDist2d(enemy) > BOMBARD_RANGE)
            continue;
        size_t const around = size_t(std::count_if(enemies.begin(), enemies.end(), [enemy](Player* other) { return enemy->GetExactDist2d(other) <= BOMBARD_RADIUS * 0.75f; }));
        if (around > most)
        {
            most = around;
            spot = enemy->GetPosition();
        }
    }
    if (most < 3)
    {
        Creature* wall = unit != _units.end() ? map->GetCreature(unit->Target) : nullptr;
        if (!wall || !IsBuilding(wall->GetGUID()) || hero->GetExactDist2d(wall) > BOMBARD_RANGE)
            return;
        spot = wall->GetPosition();
    }
    hero->CastSpell(spot, TRT_WAR_SPELL_POWER + TRT_WAR_POWER_BOMBARD, now);
}

bool TanarisWar::IsBuilding(ObjectGuid guid) const
{
    return std::any_of(_buildings.begin(), _buildings.end(), [guid](Building const& building) { return building.Guid == guid; });
}

// -------------------------------------------------------- what the console says

// X:<level>:<experience>:<needed, 0 at the last>:<points>:<a rank for each power>:<seconds until back, 0 alive>
// N:<size>,<x>,<y>,<1 it stands, as far as the side knows>;... the camps
void TanarisWar::SendHero(Player* player, uint8 commander)
{
    Commander& c = _commanders[commander];
    Hero const& hero = c.Hero;
    std::string line = Trinity::StringFormat("X:{}:{}:{}:{}:", uint32(hero.Level), hero.Experience, HERO_NEEDS[hero.Level - 1], uint32(Points(hero)));
    for (uint8 rank : hero.Ranks)
        line += char('0' + rank);
    line += Trinity::StringFormat(":{}", player->IsAlive() ? 0 : (MsUntilBack(player) + 999) / 1000);
    if (line != c.LastHero)
    {
        SendLine(player, line);
        c.LastHero = line;
    }

    std::string camps = "N:";
    for (uint8 index = 0; index < TRT_WAR_CAMPS; ++index)
    {
        Site const& site = SITES[TRT_WAR_OBJECTIVES + index];
        camps += Trinity::StringFormat("{}{},{},{},{}", index ? ";" : "", uint32(CAMPS[index].Size), int32(site.X), int32(site.Y),
            _camps[index].KnownCleared[c.Team] ? 0 : 1);
    }
    if (camps != c.LastCamps)
    {
        SendLine(player, camps);
        c.LastCamps = camps;
    }
}
