#include "TanarisWarCamps.h"
#include "TanarisWarField.h"

#include "BattlegroundTRT.h"
#include "Creature.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "TemporarySummon.h"

// ------------------------------------------------------------- neutral camps

// They stand off the roads from the warmup on, and once they are killed they
// stay dead.
void TanarisWar::SpawnCamps(BattlegroundTRT& bg)
{
    BattlegroundMap* map = bg.GetBgMap();
    Building const* core = NearestCore(TEAM_ALLIANCE, Position(SITES[TEAM_ALLIANCE].X, SITES[TEAM_ALLIANCE].Y));
    Creature* spawner = core ? map->GetCreature(core->Guid) : nullptr;
    if (!spawner)
        return;
    for (uint8 index = 0; index < TRT_WAR_CAMPS; ++index)
    {
        Site const& site = SITES[TRT_WAR_OBJECTIVES + index];
        Camp& camp = _camps[index];
        uint8 place = 0;
        for (uint32 entry : CAMPS[index].Creatures)
        {
            if (!entry)
                continue;
            // The leader in the middle, the others round it, all looking outward.
            float const angle = float(place) * 2.0f * float(M_PI) / 4.0f + 0.6f, out = place ? 6.0f : 0.0f;
            float const x = site.X + std::cos(angle) * out, y = site.Y + std::sin(angle) * out;
            Position const pos(x, y, map->GetGridHeight(x, y) + 0.2f, angle);
            ++place;
            if (Creature* creature = spawner->SummonCreature(entry, pos, TEMPSUMMON_CORPSE_TIMED_DESPAWN, 45s))
                camp.Creatures.push_back(creature->GetGUID());
            else
                TC_LOG_ERROR("bg.battleground", "TanarisWar: creature {} of {} could not be spawned.", entry, site.Name);
        }
        // Nothing to kill there: no camp.
        if (camp.Creatures.empty())
            camp.Cleared = camp.KnownCleared[0] = camp.KnownCleared[1] = true;
    }
    OutfitCamps(map);
}

void TanarisWar::OutfitCamps(BattlegroundMap* map) const
{
    for (Camp const& camp : _camps)
        for (ObjectGuid const& guid : camp.Creatures)
            if (Creature* creature = map->GetCreature(guid))
            {
                creature->SetFaction(FACTION_MONSTER);
                if (creature->GetLevel() != _level)
                    creature->SetLevel(_level);
                creature->UpdateLevelDependantStats();
                creature->setActive(true);
            }
}

// What stands there still, counted as the fighters it takes.
float TanarisWar::CampStrength(BattlegroundMap* map, uint8 index) const
{
    Camp const& camp = _camps[index];
    float health = 0.0f;
    for (ObjectGuid const& guid : camp.Creatures)
        if (Creature* creature = map->GetCreature(guid); creature && creature->IsAlive())
            health += creature->GetHealthPct() / 100.0f;
    return camp.Creatures.empty() ? 0.0f : health / float(camp.Creatures.size()) * float(CAMPS[index].Needs) * 0.75f;
}

void TanarisWar::CampCreatureFell(Creature* creature, Player* killer)
{
    if (!_active || !killer)
        return;
    for (Camp& camp : _camps)
        if (std::find(camp.Creatures.begin(), camp.Creatures.end(), creature->GetGUID()) != camp.Creatures.end())
            camp.LastBlow = killer->GetBGTeam() == HORDE ? TEAM_HORDE : TEAM_ALLIANCE;
}

void TanarisWar::UpdateCamps(BattlegroundTRT& bg)
{
    BattlegroundMap* map = bg.GetBgMap();
    for (uint8 index = 0; index < TRT_WAR_CAMPS; ++index)
    {
        Camp& camp = _camps[index];
        Site const& site = SITES[TRT_WAR_OBJECTIVES + index];
        Position const where(site.X, site.Y);
        if (!camp.Cleared && std::none_of(camp.Creatures.begin(), camp.Creatures.end(), [map](ObjectGuid const& guid)
            {
                Creature* creature = map->GetCreature(guid);
                return creature && creature->IsAlive();
            }))
        {
            camp.Cleared = true;
            if (TeamId const team = camp.LastBlow; team != TEAM_NEUTRAL)
            {
                camp.KnownCleared[team] = true;
                float const share = float(CAMPS[index].Supplies) / float(std::max<uint8>(1, PresentCommanders(team)));
                for (Commander& c : _commanders)
                    if (c.Present && c.Team == team)
                        c.Supplies += share;
                GainExperience(bg, team, where, CAMPS[index].Experience);
                Announce(bg, team, Trinity::StringFormat("The {} has killed {}: {} supplies.", team == TEAM_ALLIANCE ? "Alliance" : "Horde",
                    site.Name, CAMPS[index].Supplies), &where);
                TC_LOG_DEBUG("bg.battleground", "TanarisWar: the {} has killed {} after {} s.", team == TEAM_ALLIANCE ? "Alliance" : "Horde",
                    site.Name, bg.GetStartTime() / 1000);
            }
        }
        for (TeamId team : { TEAM_ALLIANCE, TEAM_HORDE })
            if (camp.Cleared && Sees(team, where))
                camp.KnownCleared[team] = true;
    }
}

// Whether the computer has any use for that camp: it is the hero who learns there.
bool TanarisWar::WantsCamp(Commander const& c, uint8 index, uint32 soldiers, bool withHero) const
{
    uint8 const objective = TRT_WAR_OBJECTIVES + index;
    return withHero && c.Hero.Level < HERO_LEVELS && soldiers >= CAMPS[index].Needs && !_camps[index].KnownCleared[c.Team] &&
        WayTo(objective, Position(SITES[c.Team].X, SITES[c.Team].Y)) <= CAMP_FARTHEST &&
        std::none_of(c.Groups.begin(), c.Groups.end(), [objective](Group const& group) { return group.Objective == objective && !group.Retreating; });
}

// A soldier goes for a camp when it was sent there, or when there is a fight
// with one beside it. One that only passes leaves it be.
Unit* TanarisWar::PickCampTarget(BattlegroundMap* map, WarUnit const& unit, Player* bot, float range) const
{
    Unit* best = nullptr;
    float bestDistance = range;
    for (uint8 index = 0; index < TRT_WAR_CAMPS; ++index)
    {
        Camp const& camp = _camps[index];
        Site const& site = SITES[TRT_WAR_OBJECTIVES + index];
        if (camp.Cleared || Dist2d(bot->GetPosition(), site.X, site.Y) > range + CAMP_REACH)
            continue;
        bool const sent = unit.Current.Order != TRT_WAR_ORDER_FOLLOW && Dist2d(unit.Current.Place, site.X, site.Y) <= CAMP_REACH;
        for (ObjectGuid const& guid : camp.Creatures)
            if (Creature* creature = map->GetCreature(guid); creature && creature->IsAlive() && (sent || creature->IsInCombat()) &&
                !creature->IsInEvadeMode() && bot->GetDistance(creature) < bestDistance && bot->IsValidAttackTarget(creature))
            {
                best = creature;
                bestDistance = bot->GetDistance(creature);
            }
    }
    return best;
}
