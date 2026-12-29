#include "TanarisWarField.h"

#include "BattlegroundTRT.h"

// ------------------------------------------------------------------- scouting

// Whether a side can see that spot. Everything a console is told about the
// enemy asks this first.
bool TanarisWar::Sees(TeamId team, Position const& pos) const
{
    std::vector<uint8> const& sight = _sight[team];
    return !sight.empty() && sight[FlowFields::CellAt(pos.GetPositionX(), pos.GetPositionY())];
}

// A side sees around its soldiers and commanders, its buildings and the wells
// it holds. The whole field in cells of 20 yards, made anew every time: some
// forty circles.
void TanarisWar::UpdateSight(BattlegroundTRT& bg)
{
    for (TeamId team : { TEAM_ALLIANCE, TEAM_HORDE })
    {
        std::vector<uint8>& sight = _sight[team];
        sight.assign(FlowFields::NX * FlowFields::NY, 0);
        auto light = [&sight](Position const& at, float yards)
        {
            uint16 const cell = FlowFields::CellAt(at.GetPositionX(), at.GetPositionY());
            int32 const ci = cell / FlowFields::NY, cj = cell % FlowFields::NY, reach = int32(yards / FlowFields::CELL);
            for (int32 i = std::max(0, ci - reach); i <= std::min(FlowFields::NX - 1, ci + reach); ++i)
                for (int32 j = std::max(0, cj - reach); j <= std::min(FlowFields::NY - 1, cj + reach); ++j)
                    if ((i - ci) * (i - ci) + (j - cj) * (j - cj) <= reach * reach + 1)
                        sight[i * FlowFields::NY + j] = 1;
        };
        for (Player* player : Fighters(bg, team))
            light(player->GetPosition(), SIGHT_SOLDIER);
        for (Building const& building : _buildings)
            if (building.Team == team)
                light(building.Pos, SIGHT_BUILDING);
        for (uint8 well = 0; well < TRT_WAR_WELLS; ++well)
        {
            Position const at = _techTree ? _mines[2 + well].Pos : Position(SITES[2 + well].X, SITES[2 + well].Y);
            if (_wells[well].Owner == team)
                light(at, SIGHT_WELL);
            // Whose it was when the side last looked is what it goes by.
            if (Sees(team, at))
                _knownOwner[team][well] = _wells[well].Owner;
        }
    }
}
