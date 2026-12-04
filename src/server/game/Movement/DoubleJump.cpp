/*
 * DoubleJump - Survival hunter alternate capstone: server enforcement.
 * See DoubleJump.h for the rules and DoubleJumpSurface.h for the terrain data.
 */

#include "DoubleJump.h"
#include "DoubleJumpSurface.h"
#include "GameTime.h"
#include "Log.h"
#include "Map.h"
#include "MovementInfo.h"
#include "Opcodes.h"
#include "Player.h"
#include "World.h"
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
        player->NearTeleportTo(dest);
        return false;
    }

    constexpr uint32 BLOCKING_FLAGS = MOVEMENTFLAG_ROOT | MOVEMENTFLAG_SWIMMING | MOVEMENTFLAG_FLYING |
        MOVEMENTFLAG_DISABLE_GRAVITY | MOVEMENTFLAG_ONTRANSPORT;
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
        st->hasGround = false;
    }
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
