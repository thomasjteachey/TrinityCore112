#include "CenturionGroundForce.h"
#include "Chat.h"
#include "MotionMaster.h"
#include "MoveSplineInit.h"
#include "Player.h"
#include "WorldPacket.h"
#include "WorldSession.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace
{
void ApplyForce(Unit& target, Position const& point, bool radial, float angle, float speed,
    uint32 serverDurationMs, uint32 clientDurationMs)
{
    if (!target.IsAlive() || !target.IsInWorld() || !std::isfinite(speed) || speed <= 0.0f ||
        !serverDurationMs || !clientDurationMs || target.GetTransport() || target.GetVehicle() || target.GetVehicleKit() ||
        target.IsInFlight() || target.IsFlying() || target.IsFalling() ||
        target.HasUnitState(UNIT_STATE_ROOT | UNIT_STATE_STUNNED | UNIT_STATE_JUMPING))
        return;

    if (Player* player = target.ToPlayer())
    {
        WorldSession const* session = player->GetSession();
        if (target.IsMovedByClient() && session && !session->IsVirtualSession() && !session->IsTransientPlayerSession())
        {
            // Empty sender and receiver GUIDs identify a server-originated addon message.
            char message[160];
            std::snprintf(message, sizeof(message), "CCGROUND\t%u %llx %c %.4f %.4f %.4f %.4f %u",
                target.GetMapId(), static_cast<unsigned long long>(target.GetGUID().GetRawValue()),
                radial ? 'R' : 'D', point.GetPositionX(), point.GetPositionY(), point.GetPositionZ(), speed, clientDurationMs);
            WorldPacket packet;
            ChatHandler::BuildChatPacket(packet, CHAT_MSG_WHISPER, LANG_ADDON, ObjectGuid::Empty, ObjectGuid::Empty, message, 0);
            player->SendDirectMessage(&packet);
            return;
        }
    }

    float step = speed * (serverDurationMs * 0.001f);
    if (radial)
        step = std::min(step, target.GetExactDist2d(point) - 0.5f);
    if (step <= 0.05f)
        return;

    Position const end = target.GetFirstCollisionPosition(step, target.ToRelativeAngle(angle));
    float const travel = target.GetExactDist2d(end);
    if (travel <= 0.05f || travel > step + 0.01f ||
        std::abs(end.GetPositionZ() - target.GetPositionZ()) > 1.5f ||
        (radial && end.GetExactDist2d(point) >= target.GetExactDist2d(point)))
        return;

    // Creatures and socketless players have no client to apply the force.
    target.GetMotionMaster()->LaunchMoveSpline([end, speed](Movement::MoveSplineInit& init)
    {
        init.MoveTo(end.GetPositionX(), end.GetPositionY(), end.GetPositionZ(), false);
        init.SetVelocity(speed);
        init.SetOrientationFixed(true);
    }, 0, MOTION_PRIORITY_HIGHEST, EFFECT_MOTION_TYPE);
}
}

void CenturionGroundForce::PullToward(Unit& target, Position const& center, float runSpeedPct,
    uint32 refreshMs, uint32 clientDurationMs)
{
    ApplyForce(target, center, true, target.GetAbsoluteAngle(center), target.GetSpeed(MOVE_RUN) * (runSpeedPct * 0.01f),
        refreshMs, clientDurationMs);
}

void CenturionGroundForce::PushAlong(Unit& target, float angle, float runSpeedPct, uint32 durationMs)
{
    Position const direction(std::cos(angle), std::sin(angle), 0.0f);
    ApplyForce(target, direction, false, angle, target.GetSpeed(MOVE_RUN) * (runSpeedPct * 0.01f), durationMs, durationMs);
}
