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

#include "PlayerbotJumpTurn.h"
#include "PlayerbotJumpTurnMath.h"
#include "PlayerbotPvpClassActions.h"
#include "PlayerbotPvpCore.h"

#include "EventProcessor.h"
#include "GameTime.h"
#include "Log.h"
#include "Map.h"
#include "ModelIgnoreFlags.h"
#include "MotionMaster.h"
#include "MoveSpline.h"
#include "MoveSplineInit.h"
#include "MovementDefines.h"
#include "MovementGenerator.h"
#include "ObjectAccessor.h"
#include "Opcodes.h"
#include "Player.h"
#include "Random.h"
#include "Spell.h"
#include "SpellInfo.h"
#include "WorldPacket.h"
#include "WorldSession.h"

#include <chrono>
#include <cmath>
#include <vector>

// Why this is one generator and not a jump plus a few timers.
//
// The first version (April 2026) jumped with Unit::JumpTo and turned the bot
// back from a 250 ms event. A jump lasts about 825 ms, so SetFacingTo and
// MovePoint landed in the middle of it, replaced the jump's spline and left the
// bot hanging in the air or sliding down a straight line. Its hop also went
// straight away from the target, not where the bot was running.
//
// So here the flight is a single spline that nothing touches once it is
// launched, on the route the bot was already running, and the turns are facing
// packets on top of it:
//
//  - The jump spline is OrientationFixed. The client then leaves the model's
//    facing alone for the whole flight, so whatever a MSG_MOVE_SET_FACING gives
//    it stays (CMovementShared::PlotUnitSplineMovement, Wow.exe 0x98CA00).
//  - That packet must carry MOVEMENTFLAG_SPLINE_ENABLED, or the client deletes
//    the spline and the model stops where it is, in the air (UpdateFacingStatus),
//    and MOVEMENTFLAG_FORWARD, or the spline stops being played. This is the
//    opposite of what every other bot packet needs, which is why Unit.cpp's
//    BroadcastSocketlessServerDrivenFacing strips both and cannot be used here.
//  - The cast happens inside the generator's own update. If the jump goes away
//    (stun, death, a teleport) the cast and the turns go with it.
//  - A bot has no gravity of its own. Stopped in the air it would stay there
//    for as long as the root lasts, and RecoverAirborneStrandedBot ignores
//    anything under two yards, which is higher than a jump. The generator drops
//    it to the ground itself.

namespace
{
using namespace playerbot::JumpTurnMath;

constexpr uint32 TurnStartMs = 90;          // a player leaves the ground first
constexpr uint32 HoldFacingMs = 130;        // stay on the target this long after the cast
constexpr float TurnRadiansPerMs = 0.024f;  // half a turn in about 130 ms
constexpr float MinDropHeight = 0.2f;       // the client does not play a spline under 0.167 yards
constexpr float MaxDropHeight = 20.0f;      // further than a jump explains: leave it to the stranded recovery

// The client's "this parabolic spline has left the ground" bit
// (MOVEMENTFLAG2_JUMP_SPLINE_IN_AIR). A facing packet overwrites the whole
// field; without it the client starts the jump animation over at every turn.
constexpr uint16 ClientJumpSplineInAir = MOVEMENTFLAG2_UNK8;

constexpr uint32 NoJumpMovementFlags = MOVEMENTFLAG_ROOT | MOVEMENTFLAG_PENDING_ROOT | MOVEMENTFLAG_SWIMMING | MOVEMENTFLAG_FLYING |
    MOVEMENTFLAG_DISABLE_GRAVITY | MOVEMENTFLAG_HOVER | MOVEMENTFLAG_ONTRANSPORT | MOVEMENTFLAG_FALLING | MOVEMENTFLAG_FALLING_FAR |
    MOVEMENTFLAG_WALKING;

constexpr uint32 NoJumpUnitStates = UNIT_STATE_ROOT | UNIT_STATE_STUNNED | UNIT_STATE_CONFUSED | UNIT_STATE_FLEEING |
    UNIT_STATE_JUMPING | UNIT_STATE_CHARGING;

G3D::Vector3 ToVector(Point const& point)
{
    return { point.x, point.y, point.z };
}

Point PositionOf(Player const* player)
{
    return { player->GetPositionX(), player->GetPositionY(), player->GetPositionZ() };
}

bool IsBotSession(Player const* player)
{
    WorldSession const* session = player->GetSession();
    return session && (session->IsVirtualSession() || session->IsTransientPlayerSession());
}

// Where the bot is and what is left of the path it is running.
std::vector<Point> RemainingRoute(Player const* player)
{
    std::vector<Point> route;
    Movement::MoveSpline const& spline = *player->movespline;
    if (!spline.Initialized() || spline.Finalized() || spline.isParabolic() || spline.isFalling() || spline.isCyclic() || spline.onTransport)
        return route;

    route.push_back(PositionOf(player));
    for (int32 i = spline._currentSplineIdx() + 1; i <= spline._Spline().last(); ++i)
    {
        G3D::Vector3 const& point = spline._Spline().getPoint(i);
        Point const next{ point.x, point.y, point.z };
        if (Distance2d(route.back(), next) > 0.01f)
            route.push_back(next);
    }
    return route;
}

bool IsFlightClear(Player const* player, Flight const& flight)
{
    Map const* map = player->GetMap();
    uint32 const phase = player->GetPhaseMask();
    auto const sees = [&](Point const& a, Point const& b, float height, VMAP::ModelIgnoreFlags ignore)
    {
        return map->isInLineOfSight(a.x, a.y, a.z + height, b.x, b.y, b.z + height, phase, LINEOFSIGHT_ALL_CHECKS, ignore);
    };

    if (map->IsInWater(phase, flight.landing.x, flight.landing.y, flight.landing.z))
        return false;

    // What MoveSplineInit::Launch asks of a bot's leg. It would hold the bot in
    // place instead of refusing, so ask first.
    if (!sees(flight.from, flight.landing, 1.5f, VMAP::ModelIgnoreFlags::M2))
        return false;

    constexpr int Steps = 4;
    Point previous = flight.from;
    for (int step = 1; step <= Steps; ++step)
    {
        float const u = float(step) / Steps;
        Point next{ flight.from.x + (flight.landing.x - flight.from.x) * u, flight.from.y + (flight.landing.y - flight.from.y) * u, 0.0f };
        next.z = ArcHeight(flight.from, flight.landing, flight.duration, flight.duration * u);

        // Body, then head: a doorway lets the first through and not the second.
        if (!sees(previous, next, 1.0f, VMAP::ModelIgnoreFlags::Nothing) || !sees(previous, next, 2.1f, VMAP::ModelIgnoreFlags::Nothing))
            return false;

        // Ground under all of it, so that a bot stopped halfway has somewhere
        // to come down.
        if (step < Steps)
        {
            float const line = flight.from.z + (flight.landing.z - flight.from.z) * u;
            float const ground = map->GetHeight(phase, next.x, next.y, next.z + 0.5f, true, 10.0f);
            if (ground <= INVALID_HEIGHT || ground > next.z + 0.25f || ground < line - 3.0f)
                return false;
        }
        previous = next;
    }
    return true;
}

bool PlanJump(Player const* player, Flight& flight, float minLength = MinJumpLength)
{
    return PlanFlight(RemainingRoute(player), player->movespline->Velocity(), flight, minLength) && IsFlightClear(player, flight);
}

// The Starfire this bot is casting while it walks, if it is.
Spell const* GetMovingCast(Player const* player)
{
    Spell const* spell = player->GetCurrentSpell(CURRENT_GENERIC_SPELL);
    return spell && spell->getState() == SPELL_STATE_PREPARING && spell->GetRemainingCastTime() > 0 &&
        spell->GetSpellInfo()->IsStarfire() && player->GetStarfireSnareSpeedRate() > 0.0f ? spell : nullptr;
}

// Height above the ground when the bot is hanging in the air, 0 otherwise.
float HangingHeight(Player const* player, float& ground)
{
    if (player->GetTransport() || player->GetVehicle() || player->IsServerPlacedGameObjectPassenger() || player->IsFlying() ||
        player->IsInFlight() || player->IsInWater() || player->HasUnitMovementFlag(MOVEMENTFLAG_HOVER | MOVEMENTFLAG_DISABLE_GRAVITY))
        return 0.0f;

    ground = player->GetMap()->GetHeight(player->GetPhaseMask(), player->GetPositionX(), player->GetPositionY(),
        player->GetPositionZ() + 0.5f, true, MaxDropHeight + 1.0f);
    if (ground <= INVALID_HEIGHT)
        return 0.0f;

    float const height = player->GetPositionZ() - ground;
    return height >= MinDropHeight && height <= MaxDropHeight ? height : 0.0f;
}

void ShowFacing(Player* player, float facing)
{
    player->UpdateOrientation(Position::NormalizeOrientation(facing));

    MovementInfo info = player->m_movementInfo;
    info.RemoveMovementFlag(MOVEMENTFLAG_MASK_MOVING | MOVEMENTFLAG_MASK_TURNING | MOVEMENTFLAG_ROOT | MOVEMENTFLAG_PENDING_ROOT |
        MOVEMENTFLAG_PENDING_STOP | MOVEMENTFLAG_PENDING_STRAFE_STOP | MOVEMENTFLAG_PENDING_FORWARD | MOVEMENTFLAG_PENDING_BACKWARD |
        MOVEMENTFLAG_PENDING_STRAFE_LEFT | MOVEMENTFLAG_PENDING_STRAFE_RIGHT | MOVEMENTFLAG_SWIMMING | MOVEMENTFLAG_FLYING |
        MOVEMENTFLAG_ONTRANSPORT);
    info.AddMovementFlag(MOVEMENTFLAG_FORWARD | MOVEMENTFLAG_SPLINE_ENABLED);
    info.SetExtraMovementFlags(ClientJumpSplineInAir);
    info.pos.Relocate(player->GetPositionX(), player->GetPositionY(), player->GetPositionZ(), player->GetOrientation());
    info.SetFallTime(0);

    WorldPacket data(MSG_MOVE_SET_FACING, 64);
    data << player->GetPackGUID();
    Unit::BuildMovementPacket(info.pos, info.transport.pos, info, &data);
    player->SendMessageToSet(&data, false);
}

class JumpTurnMovementGenerator : public MovementGenerator
{
public:
    enum class Phase : uint8
    {
        NotStarted,
        CastOnly,       // the room to jump went away before the first update
        Flying,
        Dropping,
        Done
    };

    explicit JumpTurnMovementGenerator(playerbot::PvpClassSpellContext const& context) : _context(context)
    {
        Setup();
    }

    // For a cast that is nearly done: turn to the target and let it finish.
    explicit JumpTurnMovementGenerator(ObjectGuid const& finishAt) : _finishing(true)
    {
        _context.targetGuid = finishAt;
        Setup();
    }

    // Only the drop: for a bot left in the air by whatever removed its jump.
    JumpTurnMovementGenerator() : _castDone(true), _dropOnly(true)
    {
        Setup();
    }

    bool IsCastPending() const { return !_castDone && _phase != Phase::Done; }

    MovementGeneratorType GetMovementGeneratorType() const override { return EFFECT_MOTION_TYPE; }

    void Initialize(Unit* owner) override
    {
        RemoveFlag(MOVEMENTGENERATOR_FLAG_INITIALIZATION_PENDING | MOVEMENTGENERATOR_FLAG_DEACTIVATED);
        AddFlag(MOVEMENTGENERATOR_FLAG_INITIALIZED);

        Player* player = owner->ToPlayer();
        if (!player)
            _phase = Phase::Done;
        else if (_dropOnly)
            StartDrop(player);
        else
            StartFlight(player);
    }

    void Reset(Unit*) override
    {
        // A jump cannot be picked up again halfway.
        RemoveFlag(MOVEMENTGENERATOR_FLAG_DEACTIVATED);
        _phase = Phase::Done;
    }

    bool Update(Unit* owner, uint32 diff) override
    {
        Player* player = owner->ToPlayer();
        if (!player || HasFlag(MOVEMENTGENERATOR_FLAG_FINALIZED))
            return false;

        // The spline was launched after this tick's spline update, so this
        // tick's time is not part of the flight.
        if (_justLaunched)
            _justLaunched = false;
        else
            _elapsedMs += diff;

        switch (_phase)
        {
            case Phase::CastOnly:
                Cast(player);
                return false;
            case Phase::Flying:
                return UpdateFlight(player, diff);
            case Phase::Dropping:
                if (!player->movespline->Finalized())
                    return true;
                // Stopped again on the way down (a stun on top of a root).
                return StartDrop(player);
            default:
                return false;
        }
    }

    void Deactivate(Unit*) override
    {
        AddFlag(MOVEMENTGENERATOR_FLAG_DEACTIVATED);
    }

    void Finalize(Unit* owner, bool /*active*/, bool movementInform) override
    {
        AddFlag(MOVEMENTGENERATOR_FLAG_FINALIZED);
        Player* player = owner->ToPlayer();
        // movementInform: it ended by itself, on the ground.
        if (movementInform || !player || !player->IsInWorld() || (_phase != Phase::Flying && _phase != Phase::Dropping))
            return;

        if (_phase == Phase::Flying && IsOwnSplineFlying(player))
        {
            if (std::fabs(TurnDelta(_shownFacing, _travelFacing)) > 0.05f)
                ShowFacing(player, _travelFacing);
        }
        else if (player->movespline->Finalized())
            player->UpdateOrientation(Position::NormalizeOrientation(_shownFacing));

        // Removed from outside, usually with a stop right before or after it.
        // Look again once whoever did it is finished.
        player->m_Events.AddEventAtOffset([player]()
        {
            float ground = 0.0f;
            MotionMaster* motionMaster = player->GetMotionMaster();
            if (player->IsInWorld() && !player->IsBeingTeleported() && player->movespline->Finalized() &&
                motionMaster->GetCurrentMovementGeneratorType() != EFFECT_MOTION_TYPE && HangingHeight(player, ground) > 0.0f)
                motionMaster->Add(new JumpTurnMovementGenerator());
        }, std::chrono::milliseconds(1));
    }

private:
    void Setup()
    {
        Mode = MOTION_MODE_DEFAULT;
        Priority = MOTION_PRIORITY_HIGHEST;
        // Killed in the air, the body finishes the arc.
        Flags = MOVEMENTGENERATOR_FLAG_INITIALIZATION_PENDING | MOVEMENTGENERATOR_FLAG_PERSIST_ON_DEATH;
        BaseUnitState = UNIT_STATE_JUMPING;
    }

    bool IsOwnSplineFlying(Player const* player) const
    {
        return !player->movespline->Finalized() && player->movespline->GetId() == _splineId;
    }

    void StartFlight(Player* player)
    {
        // Again, from here: the bot ran on for a tick since TryStart looked.
        if (!player->IsAlive() || player->HasUnitState(NoJumpUnitStates & ~UNIT_STATE_JUMPING) ||
            player->HasUnitMovementFlag(NoJumpMovementFlags) || !PlanJump(player, _flight, _finishing ? MinSlowedJumpLength : MinJumpLength))
        {
            _phase = Phase::CastOnly;
            return;
        }

        _travelFacing = std::atan2(_flight.landing.y - _flight.from.y, _flight.landing.x - _flight.from.x);
        _shownFacing = player->GetOrientation();
        if (LaunchArc(player, _flight.landing, _flight.duration, Amplitude(_flight.duration)))
            _phase = Phase::Flying;
        else
            _phase = Phase::CastOnly;
    }

    bool LaunchArc(Player* player, Point const& to, float duration, float amplitude)
    {
        Point const from = PositionOf(player);
        Movement::PointsArray path{ ToVector(from), ToVector(to) };

        Movement::MoveSplineInit init(player);
        init.MovebyPath(path);
        init.SetParabolic(amplitude, 0.0f);
        init.SetVelocity(Distance3d(from, to) / duration);
        init.SetOrientationFixed(true);
        int32 const durationMs = init.Launch();

        // Launch drops the arc when its wall guard holds the bot.
        if (durationMs <= 0 || !player->movespline->isParabolic())
            return false;

        _splineId = player->movespline->GetId();
        _durationMs = uint32(durationMs);
        _elapsedMs = 0;
        _justLaunched = true;
        return true;
    }

    bool UpdateFlight(Player* player, uint32 diff)
    {
        if (player->movespline->Finalized())
        {
            bool const landed = player->movespline->GetId() == _splineId && Distance3d(PositionOf(player), _flight.landing) < 0.5f;
            if (!landed)
            {
                _castDone = true;
                return StartDrop(player);
            }

            // Only after a long server hitch is there still a cast to make.
            Cast(player);
            RunOn(player);
            return false;
        }

        // Something else launched a spline and owns the bot now.
        if (!IsOwnSplineFlying(player))
            return false;

        // Done, or interrupted.
        if (_finishing && !_castDone && !GetMovingCast(player))
        {
            _castDone = true;
            _castAtMs = _elapsedMs;
        }

        float wanted = _travelFacing;
        bool const turnBack = _castDone && (_elapsedMs >= _castAtMs + HoldFacingMs || _elapsedMs * 10 >= _durationMs * 7);
        if (_elapsedMs < TurnStartMs)
            return true;
        if (!turnBack && player->IsAlive())
        {
            Unit const* target = ObjectAccessor::GetUnit(*player, _context.targetGuid);
            if (target && target->IsAlive())
                wanted = player->GetAbsoluteAngle(target);
            else
                _castDone = true;
        }
        else
            _castDone = true;

        if (std::fabs(TurnDelta(_shownFacing, wanted)) > 0.02f)
        {
            _shownFacing = StepTurn(_shownFacing, wanted, TurnRadiansPerMs * float(diff));
            ShowFacing(player, _shownFacing);
        }

        if (!_castDone && !_finishing && std::fabs(TurnDelta(_shownFacing, wanted)) <= 0.05f)
            Cast(player);
        return true;
    }

    void Cast(Player* player)
    {
        if (_castDone)
            return;

        _castDone = true;
        _castAtMs = _elapsedMs;
        if (!_finishing && player->IsAlive() && player->IsInWorld())
            playerbot::PvpClassActions::Execute(player, _context);
    }

    // Straight on down the path it jumped from. Whatever was steering the bot
    // takes over again a tick or two later; without this it stands still for
    // that long after every landing.
    void RunOn(Player* player)
    {
        if (!player->IsAlive() || !player->IsInWorld() || !player->movespline->Finalized() || player->HasUnitState(NoJumpUnitStates & ~UNIT_STATE_JUMPING) ||
            player->IsMovementPreventedByCasting())
            return;

        Movement::PointsArray path{ ToVector(PositionOf(player)) };
        for (Point const& point : _flight.rest)
            if ((ToVector(point) - path.back()).squaredLength() > 0.25f)
                path.push_back(ToVector(point));
        if (path.size() < 2)
            return;

        Movement::MoveSplineInit init(player);
        init.MovebyPath(path);
        init.Launch();
    }

    // A parabola from rest is a free fall. Not MoveSplineInit::SetFall: a
    // falling flag on a rooted unit freezes clients, while they do play a
    // parabolic spline for one and put the root back when it ends.
    bool StartDrop(Player* player)
    {
        float ground = 0.0f;
        float const height = _drops < 3 ? HangingHeight(player, ground) : 0.0f;
        if (height <= 0.0f)
        {
            _phase = Phase::Done;
            return false;
        }

        ++_drops;
        // Launch takes the facing it holds from here; the flight left the
        // server on the travel direction while clients see the last turn.
        if (_phase == Phase::Flying)
            player->UpdateOrientation(Position::NormalizeOrientation(_shownFacing));
        else
            _shownFacing = player->GetOrientation();

        if (!LaunchArc(player, { player->GetPositionX(), player->GetPositionY(), ground }, DropTime(height), height / 4.0f))
        {
            _phase = Phase::Done;
            return false;
        }

        _phase = Phase::Dropping;
        return true;
    }

    playerbot::PvpClassSpellContext _context;
    Flight _flight;
    Phase _phase = Phase::NotStarted;
    float _travelFacing = 0.0f;
    float _shownFacing = 0.0f;              // what observers see; the spline resets the server's every tick
    uint32 _splineId = 0;
    uint32 _durationMs = 0;
    uint32 _elapsedMs = 0;
    uint32 _castAtMs = 0;
    uint32 _drops = 0;
    bool _justLaunched = false;
    bool _castDone = false;
    bool _dropOnly = false;
    bool _finishing = false;                // the cast runs by itself, the jump only turns the bot for the end of it
};

JumpTurnMovementGenerator const* CurrentJump(Player const* player)
{
    MotionMaster const* motionMaster = player ? player->GetMotionMaster() : nullptr;
    if (!motionMaster || motionMaster->GetCurrentMovementGeneratorType() != EFFECT_MOTION_TYPE)
        return nullptr;

    return dynamic_cast<JumpTurnMovementGenerator const*>(motionMaster->GetCurrentMovementGenerator());
}

// How far a cone in front of the caster reaches, 0 for any other spell. The
// shortest one: Wyrm's Shadow does damage at 13 yards and interrupts at 10.
float ConeReach(SpellInfo const* spellInfo)
{
    if (!spellInfo || spellInfo->HasAttribute(SPELL_ATTR0_CU_CONE_BACK))
        return 0.0f;

    float reach = 0.0f;
    for (SpellEffectInfo const& effect : spellInfo->GetEffects())
        if (effect.IsEffect() && (effect.TargetA.GetSelectionCategory() == TARGET_SELECT_CATEGORY_CONE ||
            effect.TargetB.GetSelectionCategory() == TARGET_SELECT_CATEGORY_CONE))
            if (float const radius = effect.CalcRadius(); radius > 0.0f && (reach <= 0.0f || radius < reach))
                reach = radius;
    return reach;
}

// Hunter's Mark, curses and most dots go out whichever way the caster looks, so
// nobody turns round for them.
bool NeedsTargetInFront(SpellInfo const* spellInfo)
{
    // A cone's data asks for no facing either: it just misses.
    if ((spellInfo->FacingCasterFlags & SPELL_FACING_FLAG_INFRONT) || ConeReach(spellInfo) > 0.0f)
        return true;

    // Holy Shock heals too, so its data asks for no facing and its script does
    // when the target is an enemy (spell_pal_holy_shock).
    return spellInfo->SpellFamilyName == SPELLFAMILY_PALADIN &&
        ((spellInfo->SpellFamilyFlags[0] & 0x00200000) || (spellInfo->SpellFamilyFlags[1] & 0x00010000));
}

bool IsJumpTurnSpell(Player const* player, playerbot::PvpClassSpellContext const& context, SpellInfo const* spellInfo, float maxRange)
{
    if (!NeedsTargetInFront(spellInfo))
        return false;

    // Melee range is gone before the bot has turned round. A cone is short too,
    // but it is for whoever is right behind.
    bool const cone = ConeReach(spellInfo) > 0.0f;
    if ((maxRange <= 10.0f && !cone) || spellInfo->IsChanneled() || spellInfo->IsAutoRepeatRangedSpell() || spellInfo->IsNextMeleeSwingSpell())
        return false;

    // A quarter of a second is the whole point of a kick. A cone has no choice:
    // cast without turning, it stops nothing.
    if (!cone && (spellInfo->HasEffect(SPELL_EFFECT_INTERRUPT_CAST) || playerbot::PvpCore::IsInterruptPressDecision(player, context)))
        return false;

    for (SpellEffectInfo const& effect : spellInfo->GetEffects())
        switch (effect.Effect)
        {
            case SPELL_EFFECT_TELEPORT_UNITS:
            case SPELL_EFFECT_TELEPORT_UNITS_FACE_CASTER:
            case SPELL_EFFECT_LEAP:
            case SPELL_EFFECT_JUMP:
            case SPELL_EFFECT_JUMP_DEST:
            case SPELL_EFFECT_LEAP_BACK:
            case SPELL_EFFECT_CHARGE:
            case SPELL_EFFECT_CHARGE_DEST:
                return false;
            default:
                break;
        }
    return true;
}

// Running on its own feet, with nothing wrong with it.
bool IsFreeToJump(Player const* player)
{
    // Ordinary running only, so that there is a generator underneath that
    // knows where the bot was going and takes it there after the landing.
    switch (player->GetMotionMaster()->GetCurrentMovementGeneratorType())
    {
        case POINT_MOTION_TYPE:
        case CHASE_MOTION_TYPE:
        case FOLLOW_MOTION_TYPE:
            break;
        default:
            return false;
    }

    return !player->HasUnitMovementFlag(NoJumpMovementFlags) && !player->HasUnitState(NoJumpUnitStates) && !player->IsMounted() &&
        !player->GetVehicle() && !player->GetTransport() && !player->IsServerPlacedGameObjectPassenger() && !player->IsInFlight() &&
        !player->IsInWater() && !player->IsCharmed() && !const_cast<Player*>(player)->IsTaunted() && !player->IsBeingTeleported();
}

// Everything but the chance. Started: there is a jump, and this is its flight.
playerbot::JumpTurn::Outcome CheckJump(Player const* player, Unit const* target, playerbot::PvpClassSpellContext const& context,
    SpellInfo const* spellInfo, Flight& flight)
{
    using playerbot::JumpTurn::Outcome;

    if (!playerbot::PvpCore::GetConfig().jumpTurnPct || !player || !target || !spellInfo || !player->IsInWorld() || !player->IsAlive() ||
        !IsBotSession(player))
        return Outcome::NotApplicable;

    if (!player->GetMotionMaster())
        return Outcome::NotApplicable;

    float const minRange = spellInfo->GetMinRange(false);
    // A cone reaches as far as its radius and the target's own size.
    float const coneReach = ConeReach(spellInfo);
    float const maxRange = coneReach > 0.0f ? coneReach + target->GetCombatReach() : playerbot::PvpCore::SpellMaxRange(player, spellInfo);
    if (!IsJumpTurnSpell(player, context, spellInfo, maxRange))
        return Outcome::NotApplicable;

    // Still in the last one.
    if (CurrentJump(player))
        return Outcome::NoRoom;

    if (!IsFreeToJump(player))
        return Outcome::NotApplicable;

    if (!PlanJump(player, flight))
        return Outcome::NoRoom;

    // The cast goes out about a third of the way through. Leave room for the
    // target running the other way in the meantime.
    float const castX = flight.from.x + (flight.landing.x - flight.from.x) * 0.35f;
    float const castY = flight.from.y + (flight.landing.y - flight.from.y) * 0.35f;
    float const distance = target->GetExactDist2d(castX, castY);
    if (distance > maxRange - 1.5f || (minRange > 0.0f && distance < minRange + 1.0f))
        return Outcome::NoRoom;

    return Outcome::Started;
}

// Jump now, if the cast would otherwise end behind the bot's back.
void TryFinishJump(Player* player, Spell const* spell)
{
    Unit const* target = spell->m_targets.GetUnitTarget();
    if (!target || target == player || !target->IsAlive() || !player->IsAlive() || !IsFreeToJump(player) ||
        playerbot::JumpTurn::IsSeenInFront(player, target, spell->GetSpellInfo()))
        return;

    Flight flight;
    if (!PlanJump(player, flight, MinSlowedJumpLength))
        return;

    player->GetMotionMaster()->Add(new JumpTurnMovementGenerator(target->GetGUID()));
    TC_LOG_DEBUG("playerbots.pvp.jumpturn", "Jump turn: bot={} target={} finishes spell={} with {} ms left, length={:.1f} flight={:.2f}s",
        player->GetGUID().ToString(), target->GetGUID().ToString(), spell->GetSpellInfo()->Id, spell->GetRemainingCastTime(),
        Distance2d(flight.from, flight.landing), flight.duration);
}

// Looks at the cast again when its end is near, later if it was set back by a
// hit, and every tick from there on while there is no room to jump.
void ScheduleFinishCheck(Player* player, uint32 begunMs)
{
    Spell const* spell = GetMovingCast(player);
    if (!spell)
        return;

    int32 const wait = std::max(spell->GetRemainingCastTime() - FinishLeadMs, 1);
    player->m_Events.AddEventAtOffset([player, begunMs]()
    {
        // Another cast than the one this was for has its own check. Two hits
        // at most set a cast back, by half a second each.
        constexpr uint32 MostSetBackMs = 1200;
        Spell const* spell = player->IsInWorld() ? GetMovingCast(player) : nullptr;
        if (!spell || GameTime::GetGameTimeMS() - begunMs > uint32(spell->GetCastTimeElapsed()) + MostSetBackMs)
            return;

        int32 const left = spell->GetRemainingCastTime();
        if (left <= FinishLeadMs && left >= FinishLatestMs && !CurrentJump(player))
            TryFinishJump(player, spell);
        ScheduleFinishCheck(player, begunMs);
    }, std::chrono::milliseconds(wait));
}
}

namespace playerbot::JumpTurn
{
void WatchMovingCast(Player* player)
{
    if (player && player->GetMotionMaster() && IsBotSession(player) && GetMovingCast(player) &&
        roll_chance_i(int32(PvpCore::GetConfig().jumpTurnPct)))
        ScheduleFinishCheck(player, GameTime::GetGameTimeMS());
}

bool IsActive(Player const* player)
{
    return CurrentJump(player) != nullptr;
}

bool IsCastPending(Player const* player)
{
    JumpTurnMovementGenerator const* jump = CurrentJump(player);
    return jump && jump->IsCastPending();
}

float FacingArc(SpellInfo const* spellInfo)
{
    // The server's cone is 90 degrees wide. Ten less, for a target on the move.
    return ConeReach(spellInfo) > 0.0f ? 80.0f * float(M_PI) / 180.0f : float(M_PI);
}

bool IsSeenInFront(Player const* player, Unit const* target, SpellInfo const* spellInfo)
{
    Position seen = player->GetPosition();
    Movement::MoveSpline const& spline = *player->movespline;
    // In a jump the generator keeps the two in step itself.
    if (!IsActive(player) && spline.Initialized() && !spline.Finalized())
    {
        G3D::Vector3 const destination = spline.FinalDestination();
        Movement::Location const now = spline.ComputePosition();
        if (std::hypot(destination.x - now.x, destination.y - now.y) > 0.05f)
            seen.SetOrientation(now.orientation);
    }
    return seen.HasInArc(FacingArc(spellInfo), target);
}

bool HasRoom(Player const* player, Unit const* target, PvpClassSpellContext const& context, SpellInfo const* spellInfo)
{
    Flight flight;
    return CheckJump(player, target, context, spellInfo, flight) == Outcome::Started;
}

bool MustWaitToTurn(Player const* player, Unit const* target, PvpClassSpellContext const& context, SpellInfo const* spellInfo)
{
    Flight flight;
    return !player->movespline->Finalized() && !IsSeenInFront(player, target, spellInfo) &&
        CheckJump(player, target, context, spellInfo, flight) == Outcome::NoRoom;
}

Outcome TryStart(Player* player, Unit* target, PvpClassSpellContext const& context, SpellInfo const* spellInfo)
{
    Flight flight;
    Outcome const outcome = CheckJump(player, target, context, spellInfo, flight);
    if (outcome != Outcome::Started)
        return outcome;

    // Last, so a refusal above does not use up the roll.
    if (!roll_chance_i(int32(PvpCore::GetConfig().jumpTurnPct)))
        return Outcome::NotApplicable;

    PvpClassSpellContext cast = context;
    cast.targetGuid = target->GetGUID();
    cast.movementDirective = PvpClassSpellContext::MovementDirective::None;
    player->GetMotionMaster()->Add(new JumpTurnMovementGenerator(cast));

    TC_LOG_DEBUG("playerbots.pvp.jumpturn", "Jump turn: bot={} target={} spell={} length={:.1f} flight={:.2f}s",
        player->GetGUID().ToString(), target->GetGUID().ToString(), spellInfo->Id, Distance2d(flight.from, flight.landing), flight.duration);
    return Outcome::Started;
}
}
