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

#include "RandomMovementGenerator.h"
#include "Creature.h"
#include "GridDefines.h"
#include "Map.h"
#include "MovementDefines.h"
#include "MoveSpline.h"
#include "MoveSplineInit.h"
#include "PathGenerator.h"
#include "Random.h"
#include <algorithm>
#include <cmath>

namespace
{
    // Keeps a fish off the bottom.
    constexpr float FISH_FLOOR_DISTANCE = 1.0f;
    // How often the sea floor is looked up along the way.
    constexpr float FISH_FLOOR_STEP = 4.0f;

    // A creature that cannot walk and lives below the surface of open water. One
    // that is under the terrain is in a cave or a dungeon's pool, whose floor the
    // terrain knows nothing about: it goes on wandering by the navmesh.
    bool SwimsBelowSurface(Creature const* owner, Position const& home)
    {
        return !owner->CanWalk() && !owner->CanFly() && owner->CanSwim()
            && home.GetPositionZ() >= owner->GetMap()->GetGridHeight(home.GetPositionX(), home.GetPositionY())
            && (owner->GetMap()->GetLiquidStatus(owner->GetPhaseMask(), home.GetPositionX(), home.GetPositionY(), home.GetPositionZ(),
                MAP_ALL_LIQUIDS, nullptr, owner->GetCollisionHeight()) & MAP_LIQUID_STATUS_SWIMMING);
    }

    // The next spot of such a creature, at the depth it was placed at.
    //
    // The navmesh knows water by its surface alone, and PathGenerator uses it for
    // everything within seven yards of it. A shark placed five yards deep was
    // therefore sent along the surface, and because a model stands on its
    // position, all of it was above the water.
    bool GetSpotBelowSurface(Creature const* owner, Position const& home, float distance, float angle, Position& spot)
    {
        float const x = home.GetPositionX() + distance * std::cos(angle);
        float const y = home.GetPositionY() + distance * std::sin(angle);
        if (!Trinity::IsValidMapCoord(x, y))
            return false;

        // Up over rising ground, as long as the water covers all of the creature there.
        Map const* map = owner->GetMap();
        float const z = std::max(home.GetPositionZ(), map->GetGridHeight(x, y) + FISH_FLOOR_DISTANCE);
        LiquidData liquid;
        ZLiquidStatus const status = map->GetLiquidStatus(owner->GetPhaseMask(), x, y, z, MAP_ALL_LIQUIDS, &liquid, owner->GetCollisionHeight());
        if (!(status & MAP_LIQUID_STATUS_SWIMMING) || (z > home.GetPositionZ() && z + owner->GetCollisionHeight() > liquid.level))
            return false;

        // The way there is a straight line: no ground may stand in it.
        float const top = std::max(owner->GetPositionZ(), z);
        float const length = owner->GetExactDist2d(x, y);
        for (float done = FISH_FLOOR_STEP; done < length; done += FISH_FLOOR_STEP)
        {
            float const part = done / length;
            if (map->GetGridHeight(owner->GetPositionX() + (x - owner->GetPositionX()) * part, owner->GetPositionY() + (y - owner->GetPositionY()) * part) >= top)
                return false;
        }

        spot.Relocate(x, y, z);
        return true;
    }
}

template<class T>
RandomMovementGenerator<T>::RandomMovementGenerator(float distance) : _timer(0), _reference(), _wanderDistance(distance), _wanderSteps(0)
{
    this->Mode = MOTION_MODE_DEFAULT;
    this->Priority = MOTION_PRIORITY_NORMAL;
    this->Flags = MOVEMENTGENERATOR_FLAG_INITIALIZATION_PENDING;
    this->BaseUnitState = UNIT_STATE_ROAMING;
}

template RandomMovementGenerator<Creature>::RandomMovementGenerator(float/* distance*/);

template<class T>
MovementGeneratorType RandomMovementGenerator<T>::GetMovementGeneratorType() const
{
    return RANDOM_MOTION_TYPE;
}

template<class T>
void RandomMovementGenerator<T>::Pause(uint32 timer /*= 0*/)
{
    if (timer)
    {
        this->AddFlag(MOVEMENTGENERATOR_FLAG_TIMED_PAUSED);
        _timer.Reset(timer);
        this->RemoveFlag(MOVEMENTGENERATOR_FLAG_PAUSED);
    }
    else
    {
        this->AddFlag(MOVEMENTGENERATOR_FLAG_PAUSED);
        this->RemoveFlag(MOVEMENTGENERATOR_FLAG_TIMED_PAUSED);
    }
}

template<class T>
void RandomMovementGenerator<T>::Resume(uint32 overrideTimer /*= 0*/)
{
    if (overrideTimer)
        _timer.Reset(overrideTimer);

    this->RemoveFlag(MOVEMENTGENERATOR_FLAG_PAUSED);
}

template MovementGeneratorType RandomMovementGenerator<Creature>::GetMovementGeneratorType() const;

template<class T>
void RandomMovementGenerator<T>::DoInitialize(T*) { }

template<>
void RandomMovementGenerator<Creature>::DoInitialize(Creature* owner)
{
    RemoveFlag(MOVEMENTGENERATOR_FLAG_INITIALIZATION_PENDING | MOVEMENTGENERATOR_FLAG_TRANSITORY | MOVEMENTGENERATOR_FLAG_DEACTIVATED | MOVEMENTGENERATOR_FLAG_TIMED_PAUSED);
    AddFlag(MOVEMENTGENERATOR_FLAG_INITIALIZED);

    if (!owner || !owner->IsAlive())
        return;

    _reference = owner->GetPosition();
    owner->StopMoving();

    if (_wanderDistance == 0.f)
        _wanderDistance = owner->GetWanderDistance();

    // Retail seems to let a creature walk 2 up to 10 splines before triggering a pause
    _wanderSteps = urand(2, 10);

    _timer.Reset(0);
    _path = nullptr;
}

template<class T>
void RandomMovementGenerator<T>::DoReset(T*) { }

template<>
void RandomMovementGenerator<Creature>::DoReset(Creature* owner)
{
    RemoveFlag(MOVEMENTGENERATOR_FLAG_TRANSITORY | MOVEMENTGENERATOR_FLAG_DEACTIVATED);

    DoInitialize(owner);
}

template<class T>
void RandomMovementGenerator<T>::SetRandomLocation(T*) { }

template<>
void RandomMovementGenerator<Creature>::SetRandomLocation(Creature* owner)
{
    if (!owner)
        return;

    if (owner->HasUnitState(UNIT_STATE_NOT_MOVE | UNIT_STATE_LOST_CONTROL) || owner->IsMovementPreventedByCasting())
    {
        AddFlag(MOVEMENTGENERATOR_FLAG_INTERRUPTED);
        owner->StopMoving();
        _path = nullptr;
        return;
    }

    Position position(_reference);
    float distance = frand(0.f, _wanderDistance);
    float angle = frand(0.f, float(M_PI * 2));
    bool const belowSurface = SwimsBelowSurface(owner, _reference);
    if (!belowSurface)
        owner->MovePositionToFirstCollision(position, distance, angle);
    else if (!GetSpotBelowSurface(owner, _reference, distance, angle, position))
    {
        // Retry later on
        _timer.Reset(200);
        return;
    }

    // Check if the destination is in LOS
    if (!owner->IsWithinLOS(position.GetPositionX(), position.GetPositionY(), position.GetPositionZ()))
    {
        // Retry later on
        _timer.Reset(200);
        return;
    }

    if (!belowSurface)
    {
        if (!_path)
        {
            _path = std::make_unique<PathGenerator>(owner);
            _path->SetPathLengthLimit(30.0f);
        }

        bool result = _path->CalculatePath(position.GetPositionX(), position.GetPositionY(), position.GetPositionZ());
        // PATHFIND_FARFROMPOLY shouldn't be checked as creatures in water are most likely far from poly
        if (!result || (_path->GetPathType() & PATHFIND_NOPATH)
                    || (_path->GetPathType() & PATHFIND_SHORTCUT)
                    /*|| (_path->GetPathType() & PATHFIND_FARFROMPOLY)*/)
        {
            _timer.Reset(100);
            return;
        }
    }

    RemoveFlag(MOVEMENTGENERATOR_FLAG_TRANSITORY | MOVEMENTGENERATOR_FLAG_TIMED_PAUSED);

    owner->AddUnitState(UNIT_STATE_ROAMING_MOVE);

    bool walk = true;
    switch (owner->GetMovementTemplate().GetRandom())
    {
        case CreatureRandomMovementType::CanRun:
            walk = owner->IsWalking();
            break;
        case CreatureRandomMovementType::AlwaysRun:
            walk = false;
            break;
        default:
            break;
    }

    Movement::MoveSplineInit init(owner);
    if (belowSurface)
        init.MoveTo(position.GetPositionX(), position.GetPositionY(), position.GetPositionZ(), false);
    else
        init.MovebyPath(_path->GetPath());
    init.SetWalk(walk);
    int32 splineDuration = init.Launch();

    --_wanderSteps;
    if (_wanderSteps) // Creature has yet to do steps before pausing
        _timer.Reset(splineDuration);
    else
    {
        // Creature has made all its steps, time for a little break
        _timer.Reset(splineDuration + urand(4, 10) * IN_MILLISECONDS); // Retails seems to use rounded numbers so we do as well
        _wanderSteps = urand(2, 10);
    }

    // Call for creature group update
    owner->SignalFormationMovement();
}

template<class T>
bool RandomMovementGenerator<T>::DoUpdate(T*, uint32)
{
    return false;
}

template<>
bool RandomMovementGenerator<Creature>::DoUpdate(Creature* owner, uint32 diff)
{
    if (!owner || !owner->IsAlive())
        return true;

    if (HasFlag(MOVEMENTGENERATOR_FLAG_FINALIZED | MOVEMENTGENERATOR_FLAG_PAUSED))
        return true;

    if (owner->HasUnitState(UNIT_STATE_NOT_MOVE) || owner->IsMovementPreventedByCasting())
    {
        AddFlag(MOVEMENTGENERATOR_FLAG_INTERRUPTED);
        owner->StopMoving();
        _path = nullptr;
        return true;
    }
    else
        RemoveFlag(MOVEMENTGENERATOR_FLAG_INTERRUPTED);

    _timer.Update(diff);
    if ((HasFlag(MOVEMENTGENERATOR_FLAG_SPEED_UPDATE_PENDING) && !owner->movespline->Finalized()) || (_timer.Passed() && owner->movespline->Finalized()))
        SetRandomLocation(owner);

    return true;
}

template<class T>
void RandomMovementGenerator<T>::DoDeactivate(T*) { }

template<>
void RandomMovementGenerator<Creature>::DoDeactivate(Creature* owner)
{
    AddFlag(MOVEMENTGENERATOR_FLAG_DEACTIVATED);
    owner->ClearUnitState(UNIT_STATE_ROAMING_MOVE);
}

template<class T>
void RandomMovementGenerator<T>::DoFinalize(T*, bool, bool) { }

template<>
void RandomMovementGenerator<Creature>::DoFinalize(Creature* owner, bool active, bool/* movementInform*/)
{
    AddFlag(MOVEMENTGENERATOR_FLAG_FINALIZED);
    if (active)
    {
        owner->ClearUnitState(UNIT_STATE_ROAMING_MOVE);
        owner->StopMoving();

        // TODO: Research if this modification is needed, which most likely isnt
        owner->SetWalk(false);
    }
}
