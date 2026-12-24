/*
 * DoubleJump - Survival hunter alternate capstone: server enforcement.
 * See DoubleJump.h for the rules and DoubleJumpSurface.h for the terrain data.
 */

#include "DoubleJump.h"
#include "DoubleJumpSurface.h"
#include "GameTime.h"
#include "GenericMovementGenerator.h"
#include "Log.h"
#include "Map.h"
#include "MotionMaster.h"
#include "MoveSpline.h"
#include "MoveSplineInitArgs.h"
#include "MovementInfo.h"
#include "MovementPacketBuilder.h"
#include "Opcodes.h"
#include "Player.h"
#include "Timer.h"
#include "World.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <mutex>
#include <unordered_map>

namespace
{
    // Per talented player. Touched from that player's map thread; the container
    // lock only guards insert/erase (unordered_map keeps element references
    // stable across rehashes).
    struct State
    {
        uint32 mapId = 0;
        bool forced = false;        // server launched us this airborne phase
        bool airJumped = false;     // the extra jump is spent
        bool hasGround = false;
        Position ground;            // last position the player stood on (correction target)
        Position launch;            // where the air jump started
        uint32 launchClientMs = 0;
        uint32 launchServerMs = 0;
        float launchXY = 0.0f;
        bool splinePending = false; // accepted air jump: show it to others once relayed
        MovementInfo airJump;       // that jump packet
        uint32 hideUntilMs = 0;     // others follow the air-jump spline until then
        uint32 lastBotJumpMs = 0;
    };

    std::mutex sStateLock;
    std::unordered_map<ObjectGuid::LowType, State> sStates;

    // One per map with a data file. A DJS2 (tiled) surface inflates tiles as
    // lookups need them, so every lookup takes the map's own lock (battleground
    // instances of one map run on different threads).
    struct MapSurface
    {
        std::mutex lock;
        DoubleJump::Surface surface;
    };

    std::mutex sSurfaceLock;
    std::unordered_map<uint32, std::unique_ptr<MapSurface>> sSurfaces; // null = no file

    // Tiles a DJS2 surface keeps inflated (about 1 MB each on a continent).
    constexpr uint32 SERVER_MAX_TILES = 36;

    class FileReader : public DoubleJump::Reader
    {
    public:
        explicit FileReader(FILE* f) : _f(f) { }
        ~FileReader() override { fclose(_f); }
        bool Read(uint32_t offset, void* dst, uint32_t size) override
        {
            return fseek(_f, long(offset), SEEK_SET) == 0 && fread(dst, 1, size, _f) == size;
        }
    private:
        FILE* _f;
    };

    State* FindState(Player const* player)
    {
        std::lock_guard<std::mutex> guard(sStateLock);
        auto itr = sStates.find(player->GetGUID().GetCounter());
        return itr != sStates.end() ? &itr->second : nullptr;
    }

    State& AddState(Player const* player)
    {
        std::lock_guard<std::mutex> guard(sStateLock);
        return sStates[player->GetGUID().GetCounter()];
    }

    void DropState(Player const* player)
    {
        std::lock_guard<std::mutex> guard(sStateLock);
        sStates.erase(player->GetGUID().GetCounter());
    }

    MapSurface* GetSurface(uint32 mapId)
    {
        std::lock_guard<std::mutex> guard(sSurfaceLock);
        auto itr = sSurfaces.find(mapId);
        if (itr != sSurfaces.end())
            return itr->second.get();

        std::unique_ptr<MapSurface> surface;
        char name[32];
        snprintf(name, sizeof(name), "doublejump/%03u.djs", mapId);
        std::string path = sWorld->GetDataPath() + name;
        if (FILE* f = fopen(path.c_str(), "rb"))
        {
            fseek(f, 0, SEEK_END);
            long size = ftell(f);
            surface.reset(new MapSurface());
            // Open() owns the reader (and so the FILE) from here on, also on failure.
            if (!surface->surface.Open(new FileReader(f), size > 0 ? uint32_t(size) : 0, SERVER_MAX_TILES) ||
                surface->surface.MapId() != mapId)
            {
                TC_LOG_ERROR("server.loading", "DoubleJump: {} is not a valid surface file for map {}", path, mapId);
                surface.reset();
            }
            else
                TC_LOG_INFO("server.loading", "DoubleJump: loaded {} ({}, data version {})", path,
                    surface->surface.Tiled() ? "tiled" : "flat", surface->surface.DataVersion());
        }
        MapSurface* result = surface.get();
        sSurfaces[mapId] = std::move(surface);
        return result;
    }

    bool LegitGround(Player const* player, float x, float y, float groundZ)
    {
        MapSurface* surface = GetSurface(player->GetMapId());
        if (!surface)
            return false;
        std::lock_guard<std::mutex> guard(surface->lock);
        return surface->surface.IsLegitGround(x, y, groundZ);
    }

    float MaxGroundSpeed(Player const* player)
    {
        return std::max({ player->GetSpeed(MOVE_RUN), player->GetSpeed(MOVE_WALK), player->GetSpeed(MOVE_RUN_BACK) });
    }

    bool Refuse(Player* player, State& st, MovementInfo const& mi, char const* why)
    {
        TC_LOG_ERROR("entities.player", "DoubleJump: refused ({}) for {} ({}) on map {} at {:.2f} {:.2f} {:.2f}",
            why, player->GetName(), player->GetGUID().ToString(), player->GetMapId(),
            mi.pos.GetPositionX(), mi.pos.GetPositionY(), mi.pos.GetPositionZ());
        Position dest = st.hasGround ? st.ground : player->GetPosition();
        st.airJumped = false;
        st.forced = false;
        st.splinePending = false;
        st.hideUntilMs = 0;
        player->NearTeleportTo(dest);
        return false;
    }

    constexpr uint32 BLOCKING_FLAGS = MOVEMENTFLAG_ROOT | MOVEMENTFLAG_SWIMMING | MOVEMENTFLAG_FLYING |
        MOVEMENTFLAG_DISABLE_GRAVITY | MOVEMENTFLAG_ONTRANSPORT;

    bool CanBotJump(Player const* player)
    {
        return player->IsAlive() && player->IsInWorld() && player->HasAura(DoubleJump::SPELL_TALENT) &&
            !player->IsMounted() && !player->GetVehicle() && !player->GetTransport() && !player->IsCharmed() &&
            !player->IsInWater() && !player->HasUnitMovementFlag(BLOCKING_FLAGS) &&
            !player->HasUnitState(UNIT_STATE_ROOT | UNIT_STATE_STUNNED | UNIT_STATE_CONFUSED | UNIT_STATE_FLEEING) &&
            !player->IsNonMeleeSpellCast(false, false, true);
    }

    bool FindBotJumpLanding(Player* player, float distance, float angle, Position& landing)
    {
        landing = player->GetFirstCollisionPosition(distance, angle);
        if (player->GetExactDist2d(landing) < 2.0f || std::abs(player->GetPositionZ() - landing.GetPositionZ()) > 3.0f ||
            !LegitGround(player, landing.GetPositionX(), landing.GetPositionY(), landing.GetPositionZ()))
            return false;

        // Test the same arc the spline will travel, including walls and low ceilings.
        Position const start = player->GetPosition();
        Position previous = start;
        for (int step = 1; step <= 8; ++step)
        {
            float const t = step / 8.0f;
            Position const next(start.GetPositionX() + (landing.GetPositionX() - start.GetPositionX()) * t,
                start.GetPositionY() + (landing.GetPositionY() - start.GetPositionY()) * t,
                start.GetPositionZ() + (landing.GetPositionZ() - start.GetPositionZ()) * t + 4.0f * DoubleJump::kJumpApex * t * (1.0f - t));
            if (next.GetPositionZ() > start.GetPositionZ() + DoubleJump::kJumpApex + 0.75f ||
                !player->GetMap()->isInLineOfSight(previous.GetPositionX(), previous.GetPositionY(), previous.GetPositionZ() + 1.0f,
                next.GetPositionX(), next.GetPositionY(), next.GetPositionZ() + 1.0f, player->GetPhaseMask(), LINEOFSIGHT_ALL_CHECKS,
                VMAP::ModelIgnoreFlags::Nothing))
                return false;

            // Keep the bot over legal ground throughout the jump as well as at the landing.
            float const ground = player->GetMap()->GetHeight(player->GetPhaseMask(), next.GetPositionX(), next.GetPositionY(),
                next.GetPositionZ() + 0.25f, true, 50.0f);
            if (ground <= INVALID_HEIGHT || !LegitGround(player, next.GetPositionX(), next.GetPositionY(), ground))
                return false;
            previous = next;
        }

        return true;
    }

    void QueueBotJump(Player* player, Position const& landing, float speed, bool firstJump)
    {
        auto* movement = new GenericMovementGenerator([player, landing, speed, firstJump](Movement::MoveSplineInit& init)
        {
            init.MoveTo(landing.GetPositionX(), landing.GetPositionY(), landing.GetPositionZ(), false);
            init.SetParabolic(DoubleJump::kJumpApex, 0.0f);
            init.SetVelocity(speed);
            init.SetFacing(player->GetOrientation());
            if (!firstJump)
                return;

            MovementGenerator const* firstArc = player->GetMotionMaster()->GetCurrentMovementGenerator();
            uint32 const mapId = player->GetMapId();
            float const direction = player->GetAbsoluteAngle(landing);
            auto const untilApex = Milliseconds(uint32(500.0f * player->GetExactDist(landing) / speed));
            player->m_Events.AddEventAtOffset([player, firstArc, mapId, direction]()
            {
                if (!CanBotJump(player) || player->GetMapId() != mapId ||
                    player->GetMotionMaster()->GetCurrentMovementGenerator() != firstArc ||
                    !player->IsSplineEnabled() || !player->movespline->isParabolic())
                    return;

                float const runSpeed = player->GetSpeed(MOVE_RUN);
                Position nextLanding;
                if (FindBotJumpLanding(player, runSpeed * (2.0f * DoubleJump::kJumpSpeed / DoubleJump::kGravity),
                    player->ToRelativeAngle(direction), nextLanding))
                    QueueBotJump(player, nextLanding, runSpeed, false);
            }, untilApex);
        }, EFFECT_MOTION_TYPE, EVENT_JUMP);
        movement->Priority = MOTION_PRIORITY_HIGHEST;
        movement->BaseUnitState = UNIT_STATE_JUMPING;
        player->GetMotionMaster()->Add(movement);
    }
}

bool DoubleJump::OnMovement(Player* player, uint16 opcode, MovementInfo const& mi)
{
    bool const talented = player->HasAura(SPELL_TALENT);
    State* st = FindState(player);
    if (!st)
    {
        if (!talented)
            return true;                                   // the common case: not our business
        st = &AddState(player);
    }
    if (st->mapId != player->GetMapId())
    {
        *st = State();
        st->mapId = player->GetMapId();
    }

    bool const wasFalling = player->m_movementInfo.HasMovementFlag(MOVEMENTFLAG_FALLING);
    bool const falling = mi.HasMovementFlag(MOVEMENTFLAG_FALLING);

    // A jump packet is an air jump when we already knew the player was falling,
    // or - for talented players - when it starts well above the ground: walking
    // off a ledge and jumping before any falling packet arrived must not pass as
    // an ordinary jump (that would allow a second air jump after it).
    bool airJump = opcode == MSG_MOVE_JUMP && wasFalling;
    if (opcode == MSG_MOVE_JUMP && !wasFalling && talented && player->IsInWorld())
    {
        float const ground = player->GetMap()->GetHeight(player->GetPhaseMask(), mi.pos.GetPositionX(),
            mi.pos.GetPositionY(), mi.pos.GetPositionZ() + 0.5f, true, 50.0f);
        // Both: dropped since the last packet AND above the ground now. Either alone
        // misfires (jumping from a cliff edge, running down a slope).
        airJump = ground > INVALID_HEIGHT && mi.pos.GetPositionZ() - ground > 1.0f &&
            player->GetPositionZ() - mi.pos.GetPositionZ() > 1.0f &&
            !mi.HasMovementFlag(MOVEMENTFLAG_SWIMMING);
    }

    if (!wasFalling && !airJump)
    {
        st->ground = player->GetPosition();                // last accepted standing position
        st->hasGround = true;
    }

    if (airJump)
    {
        // A jump while already airborne: the air jump. Everything the client
        // checked before predicting it, checked again.
        char const* why = nullptr;
        if (!talented)
            why = "no talent";
        else if (st->airJumped)
            why = "more than one air jump";
        else if (st->forced)
            why = "airborne from a forced launch";
        else if (!player->IsAlive())
            why = "dead";
        else if (player->IsMounted() || player->GetVehicle() || player->GetTransport() || player->IsCharmed())
            why = "mounted, in a vehicle, on a transport or charmed";
        else if (mi.HasMovementFlag(BLOCKING_FLAGS))
            why = "rooted, swimming, flying or on a transport";
        else if (!GetSurface(player->GetMapId()))
            why = "no surface data for this map";
        else if (std::fabs(std::fabs(mi.jump.zspeed) - kJumpSpeed) > 0.05f)
            why = "launch is not an ordinary jump";
        else if (mi.jump.xyspeed > MaxGroundSpeed(player) * 1.02f + 0.1f)
            why = "faster than the current run speed";
        if (why)
            return Refuse(player, *st, mi, why);

        st->airJumped = true;
        st->launch = mi.pos;
        st->launchClientMs = mi.time;                      // raw client clock (before clock-delta mapping)
        st->launchServerMs = GameTime::GetGameTimeMS();
        st->launchXY = mi.jump.xyspeed;
        st->splinePending = true;
        st->airJump = mi;
        return true;
    }

    if (st->airJumped)
    {
        if (falling)
        {
            // Still in the air after the air jump: an ordinary jump's trajectory.
            uint32 const serverMs = GameTime::GetGameTimeMS() - st->launchServerMs;
            uint32 const clientMs = mi.time - st->launchClientMs;
            float const t = float(std::min(clientMs, serverMs + 500u)) / 1000.0f;
            if (mi.pos.GetPositionZ() > st->launch.GetPositionZ() + kJumpApex + 0.75f)
                return Refuse(player, *st, mi, "higher than one jump");
            if (mi.pos.GetExactDist2d(&st->launch) > st->launchXY * t + 1.5f)
                return Refuse(player, *st, mi, "farther than the launch speed allows");
        }
        else
        {
            st->airJumped = false;
            st->forced = false;
            if (!mi.HasMovementFlag(MOVEMENTFLAG_SWIMMING) &&
                !LegitGround(player, mi.pos.GetPositionX(), mi.pos.GetPositionY(), mi.pos.GetPositionZ()))
                return Refuse(player, *st, mi, "landing on ground the double jump may not reach");
        }
    }

    if (wasFalling && !falling)
    {
        st->forced = false;                                // landed: a fresh phase
        st->airJumped = false;
    }

    if (!talented && !st->airJumped)
        DropState(player);                                 // talent gone: stop tracking
    return true;
}

void DoubleJump::OnForcedLaunch(Player* player)
{
    if (!player->HasAura(SPELL_TALENT))
        return;
    State* st = FindState(player);
    if (!st)
        st = &AddState(player);
    st->forced = true;
}

void DoubleJump::Reset(Player* player)
{
    if (State* st = FindState(player))
    {
        st->airJumped = false;
        st->forced = false;
        st->splinePending = false;
        st->hideUntilMs = 0;
        st->hasGround = false;
    }
}

bool DoubleJump::TryBotRetreat(Player* player, Unit const* threat)
{
    if (!player || !threat || !player->GetSession() || !player->GetSession()->IsVirtualSession() ||
        !CanBotJump(player) || player->HasUnitState(UNIT_STATE_JUMPING | UNIT_STATE_CHARGING) ||
        player->IsInFlight() || player->HasUnitMovementFlag(MOVEMENTFLAG_FALLING | MOVEMENTFLAG_FALLING_FAR) ||
        player->GetMotionMaster()->GetCurrentMovementGeneratorType() == EFFECT_MOTION_TYPE ||
        !GetSurface(player->GetMapId()))
        return false;

    State* state = FindState(player);
    if (!state)
        state = &AddState(player);
    uint32 const now = GameTime::GetGameTimeMS();
    if (state->lastBotJumpMs && getMSTimeDiff(state->lastBotJumpMs, now) < 8000)
        return false;

    state->lastBotJumpMs = now;
    float const speed = player->GetSpeed(MOVE_RUN);
    Position landing;
    if (!FindBotJumpLanding(player, speed * (2.0f * kJumpSpeed / kGravity),
        player->GetRelativeAngle(*threat) + float(M_PI), landing))
        return false;

    QueueBotJump(player, landing, speed, true);
    return true;
}

uint32 DoubleJump::GetDamageBonusPct(Unit const* attacker, Unit const* victim)
{
    if (!attacker || attacker == victim || attacker->GetTypeId() != TYPEID_PLAYER || !attacker->HasAura(SPELL_TALENT))
        return 0;

    // A completed falling spline retains its falling flag.
    WorldSession const* session = attacker->ToPlayer()->GetSession();
    bool const airborne = attacker->HasUnitMovementFlag(MOVEMENTFLAG_FALLING | MOVEMENTFLAG_FALLING_FAR) ||
        (attacker->IsSplineEnabled() && (attacker->movespline->isFalling() ||
            (session && session->IsVirtualSession() && attacker->HasUnitState(UNIT_STATE_JUMPING) && attacker->movespline->isParabolic())));
    if (airborne)
        return 10;

    return 0;
}

DoubleJump::GroundReach DoubleJump::CheckGround(uint32 mapId, float x, float y, float groundZ)
{
    MapSurface* surface = GetSurface(mapId);
    if (!surface)
        return GroundReach::NoData;
    std::lock_guard<std::mutex> guard(surface->lock);
    return surface->surface.IsLegitGround(x, y, groundZ) ? GroundReach::Reachable : GroundReach::Unreachable;
}

bool DoubleJump::InForbiddenAirspace(Player const* player)
{
    State const* st = FindState(player);
    if (!st || !st->airJumped || !player->IsInWorld())
        return false;
    float const x = player->GetPositionX(), y = player->GetPositionY(), z = player->GetPositionZ();
    float const ground = player->GetMap()->GetHeight(player->GetPhaseMask(), x, y, z + 0.25f, true, 250.0f);
    if (ground <= INVALID_HEIGHT)
        return true;                                       // over the void
    return !LegitGround(player, x, y, ground);
}

namespace
{
    // Other clients cannot follow a fall whose direction changes mid-air: their
    // remote-movement code keeps extrapolating the first arc and snaps to every
    // update (worst when the air jump turns), and no client-side replay fixed it.
    // So they are shown the air jump as a server spline - the way they see a
    // Charge - computed from the jumper's own launch: start, direction, speed,
    // the stock jump speed and gravity, ending where the arc meets the ground or
    // a wall. The jumper's client never gets it and moves itself as before.
    uint32 SendAirJumpSpline(Player* player, MovementInfo const& mi)
    {
        Map const* map = player->GetMap();
        uint32 const phase = player->GetPhaseMask();
        float const x0 = mi.pos.GetPositionX(), y0 = mi.pos.GetPositionY(), z0 = mi.pos.GetPositionZ();
        // MovementInfo's jump names are swapped: the client writes the launch
        // direction as (x, y) = (cos, sin) (Wow.exe 0x4F4E82 reads +0x44 then
        // +0x48; 0x988990 stores them as the fall's x and y), and TC reads that
        // pair into sinAngle, cosAngle. Using the names as written mirrored the
        // observers' arc across the x = y line.
        float const vx = mi.jump.sinAngle * mi.jump.xyspeed;
        float const vy = mi.jump.cosAngle * mi.jump.xyspeed;
        float const vz = std::fabs(mi.jump.zspeed);
        float const g = DoubleJump::kGravity;

        constexpr float STEP = 0.025f;
        constexpr float MAX_T = 4.0f;
        float px = x0, py = y0, pz = z0;
        float endT = 0.0f;
        G3D::Vector3 end(x0, y0, z0);
        for (float t = STEP; t <= MAX_T + 0.001f; t += STEP)
        {
            float const x = x0 + vx * t, y = y0 + vy * t, z = z0 + vz * t - 0.5f * g * t * t;
            // A wall: the spline ends where it is met; the jumper's own packets
            // show the slide down it.
            if (!map->isInLineOfSight(px, py, pz + 1.0f, x, y, z + 1.0f, phase, LINEOFSIGHT_ALL_CHECKS,
                    VMAP::ModelIgnoreFlags::Nothing))
                break;
            endT = t;
            end = G3D::Vector3(x, y, z);
            float const ground = map->GetHeight(phase, x, y, z + 0.5f, true, 50.0f);
            if (t > 0.1f && ground > INVALID_HEIGHT && z <= ground)
            {
                end.z = ground;
                break;
            }
            px = x; py = y; pz = z;
        }
        if (endT < 0.1f)
            return 0;

        G3D::Vector3 const start(x0, y0, z0);
        if ((end - start).length() < 0.3f)                 // straight up and down: give the path a length
        {
            end.x += 0.3f * std::cos(mi.pos.GetOrientation());
            end.y += 0.3f * std::sin(mi.pos.GetOrientation());
        }

        static uint32 sSplineId = 0x40000000;
        Movement::MoveSplineInitArgs args;
        args.path.push_back(start);
        args.path.push_back(end);
        args.path_Idx_offset = 0;
        args.splineId = ++sSplineId;
        args.flags.EnableParabolic();
        args.flags.EnableFacingAngle();                    // keep his facing: a strafing jump stays sideways
        args.facing.angle = mi.pos.GetOrientation();
        args.HasVelocity = true;
        args.velocity = (end - start).length() / endT;     // so the spline lasts exactly endT
        args.parabolic_amplitude = g * endT * endT / 8.0f; // the real arc's height above the chord at mid-time
        args.time_perc = 0.0f;
        if (!args.Validate(player))
            return 0;

        Movement::MoveSpline spline;
        spline.Initialize(args);
        WorldPacket data(SMSG_MONSTER_MOVE, 64);
        data << player->GetPackGUID();
        Movement::PacketBuilder::WriteMonsterMove(spline, data);
        player->SendMessageToSet(&data, false);
        return uint32(spline.Duration());
    }
}

void DoubleJump::Relay(Player* player, uint16 /*opcode*/, MovementInfo const& mi, WorldPacket const& data)
{
    State* st = FindState(player);
    if (st && st->hideUntilMs)
    {
        // Others are following the air-jump spline: the jumper's in-air packets
        // would fight it. Landing, a wall, or the spline's end gives him back.
        if (mi.HasMovementFlag(MOVEMENTFLAG_FALLING) && getMSTimeDiff(GameTime::GetGameTimeMS(), st->hideUntilMs) < 60000)
            return;
        st->hideUntilMs = 0;
    }

    if (st && st->splinePending)
    {
        // The air-jump packet itself is not relayed: other clients either drop
        // it or apply it late, and a late one cancels the spline - the snapping
        // the spline was meant to end. They get the spline alone.
        st->splinePending = false;
        if (uint32 duration = SendAirJumpSpline(player, st->airJump))
        {
            st->hideUntilMs = GameTime::GetGameTimeMS() + duration;
            TC_LOG_INFO("server.doublejump", "DoubleJump: {} air jump shown as a {} ms spline from ({:.1f}, {:.1f}, {:.1f}) facing {:.2f} hspeed {:.2f}",
                player->GetName(), duration, mi.pos.GetPositionX(), mi.pos.GetPositionY(), mi.pos.GetPositionZ(),
                mi.pos.GetOrientation(), mi.jump.xyspeed);
            return;
        }
        TC_LOG_INFO("server.doublejump", "DoubleJump: {} air jump at ({:.1f}, {:.1f}, {:.1f}) got no spline (wall or ground at once), relayed as is",
            player->GetName(), mi.pos.GetPositionX(), mi.pos.GetPositionY(), mi.pos.GetPositionZ());
    }

    player->SendMessageToSet(&data, player);
}
