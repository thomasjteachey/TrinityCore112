#include "../tc_catch2.h"

#include <fstream>
#include <iterator>
#include <string>

namespace
{
std::string ReadFile(std::string const& path)
{
    std::ifstream in(path);
    REQUIRE(in.good());
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

std::size_t CountOccurrences(std::string const& text, std::string const& needle)
{
    std::size_t count = 0;
    for (std::size_t pos = 0; (pos = text.find(needle, pos)) != std::string::npos; pos += needle.size())
        ++count;
    return count;
}
}

TEST_CASE("Socketless playerbot spline movement keeps MovementInfo synchronized", "[playerbot][movement]")
{
    std::string const source = ReadFile("src/server/game/Entities/Unit/Unit.cpp");
    CHECK(source.find("unit->m_movementInfo.pos.Relocate(x, y, z, orientation);") != std::string::npos);
    CHECK(source.find("unit->m_movementInfo.time = GameTime::GetGameTimeMS();") != std::string::npos);
    CHECK(source.find("SyncSocketlessServerDrivenMovementInfo(this, x, y, z, orientation);") != std::string::npos);
}

TEST_CASE("Socketless playerbot facing preserves active translation", "[playerbot][movement]")
{
    std::string const source = ReadFile("src/server/game/Entities/Unit/Unit.cpp");
    CHECK(source.find("bool HasActiveTranslationalSpline(Unit const* unit)") != std::string::npos);
    CHECK(source.find("unit->movespline->splineflags.parabolic") != std::string::npos);
    // SetInFront / SetFacingTo / SetFacingToObject all route bots through the
    // shared turn helper, which keeps an active translational spline untouched.
    CHECK(CountOccurrences(source, "TurnSocketlessServerDrivenPlayer(this, ") >= 3);
    CHECK(source.find("bool const visibleTurn = !HasActiveTranslationalSpline(unit) &&") != std::string::npos);
}

TEST_CASE("Socketless playerbot turn-in-place is published to observers", "[playerbot][movement]")
{
    std::string const source = ReadFile("src/server/game/Entities/Unit/Unit.cpp");
    // A stopped bot announces a facing change like a client would (MSG_MOVE_SET_FACING
    // from the live position), never while a spline is still playing.
    std::size_t const broadcastPos = source.find("void BroadcastSocketlessServerDrivenFacing(Unit* unit)");
    REQUIRE(broadcastPos != std::string::npos);
    std::string const body = source.substr(broadcastPos, 2000);
    CHECK(body.find("if (unit->movespline && !unit->movespline->Finalized())") != std::string::npos);
    CHECK(body.find("WorldPacket data(MSG_MOVE_SET_FACING, 64);") != std::string::npos);
    CHECK(body.find("movementInfo.pos.Relocate(unit->GetPositionX(), unit->GetPositionY(), unit->GetPositionZ(), unit->GetOrientation());") != std::string::npos);
    CHECK(body.find("movementInfo.RemoveMovementFlag(SOCKETLESS_OBSERVER_STRIPPED_MOVEMENT_FLAGS);") != std::string::npos);
}

TEST_CASE("Socketless playerbot MSG_MOVE broadcasts never carry root", "[playerbot][movement]")
{
    std::string const unitSource = ReadFile("src/server/game/Entities/Unit/Unit.cpp");
    // Observers queue MSG_MOVE_* by packet time but force root/unroot by receive
    // time, so a root flag in a bot's teleport or facing packet can land after the
    // unroot and leave the bot rooted client-side (splines snap to their end point).
    std::size_t const maskPos = unitSource.find("static uint32 constexpr SOCKETLESS_OBSERVER_STRIPPED_MOVEMENT_FLAGS =");
    REQUIRE(maskPos != std::string::npos);
    std::string const mask = unitSource.substr(maskPos, unitSource.find(';', maskPos) - maskPos);
    CHECK(mask.find("MOVEMENTFLAG_ROOT") != std::string::npos);
    CHECK(mask.find("MOVEMENTFLAG_PENDING_ROOT") != std::string::npos);
    CHECK(mask.find("MOVEMENTFLAG_MASK_MOVING") != std::string::npos);
    CHECK(mask.find("MOVEMENTFLAG_SPLINE_ENABLED") != std::string::npos);

    std::size_t const teleportPos = unitSource.find("void Unit::SendTeleportPacket(Position const& pos, bool teleportingTransport");
    REQUIRE(teleportPos != std::string::npos);
    std::string const teleportBody = unitSource.substr(teleportPos, unitSource.find("BuildMovementPacket(pos, transportPos, teleportMovementInfo, &moveUpdateTeleport)", teleportPos) - teleportPos);
    CHECK(teleportBody.find("if (IsSocketlessServerDrivenPlayer(this))") != std::string::npos);
    CHECK(teleportBody.find("teleportMovementInfo.RemoveMovementFlag(SOCKETLESS_OBSERVER_STRIPPED_MOVEMENT_FLAGS);") != std::string::npos);

    // A near teleport must reach observers as MSG_MOVE_TELEPORT: a SMSG_MONSTER_MOVE
    // stop that lands far from the drawn model is walked there by the client.
    std::string const playerSource = ReadFile("src/server/game/Entities/Player/Player.cpp");
    std::size_t const branchPos = playerSource.find("        if (socketlessServerDriven)");
    REQUIRE(branchPos != std::string::npos);
    std::string const branch = playerSource.substr(branchPos, 3000);
    CHECK(branch.find("SendTeleportPacket(m_teleport_dest, (options & TELE_TO_TRANSPORT_TELEPORT) != 0);") != std::string::npos);
    CHECK(playerSource.find("StopAtCurrentPosition") == std::string::npos);
}

TEST_CASE("Socketless pure vertical knock-up uses a closed client-timed spline", "[playerbot][movement]")
{
    std::string const source = ReadFile("src/server/game/Movement/MotionMaster.cpp");
    CHECK(source.find("pureVerticalServerKnockup") != std::string::npos);
    CHECK(source.find("Movement::PointsArray const path = { startPoint, arcPoint, startPoint };") != std::string::npos);
    CHECK(source.find("2.f * VerticalKnockupSplineRadius / airTime") != std::string::npos);
}

TEST_CASE("Socketless vertical knock-up loop survives MONSTER_MOVE packing", "[playerbot][movement]")
{
    // Observers get the loop's middle point as an offset packed in 0.25 yd
    // steps. Every direction needs radius / sqrt(2) >= 0.25, or the client is
    // sent a zero-length path and never draws the arc. Staying under 0.5 yd
    // keeps both legs below the shortest leg the battleground wall guard tests.
    std::string const source = ReadFile("src/server/game/Movement/MotionMaster.cpp");
    std::string const needle = "static constexpr float VerticalKnockupSplineRadius = ";
    std::size_t const radiusPos = source.find(needle);
    REQUIRE(radiusPos != std::string::npos);
    float const radius = std::stof(source.substr(radiusPos + needle.size()));
    CHECK(radius >= 0.3536f);
    CHECK(radius < 0.5f);
}

TEST_CASE("Socketless knockback measures its arc from the launch position", "[playerbot][movement]")
{
    // Launch() pins the first vertex to where the bot is a tick after the hit;
    // a start captured at hit time adds a leg the arc's velocity never paid for.
    std::string const source = ReadFile("src/server/game/Movement/MotionMaster.cpp");
    std::size_t const knockbackPos = source.find("void MotionMaster::MoveKnockbackFrom(");
    REQUIRE(knockbackPos != std::string::npos);
    std::string const body = source.substr(knockbackPos, source.find("void MotionMaster::MoveJumpTo(", knockbackPos) - knockbackPos);
    std::size_t const initializerPos = body.find("initializer = [=](Movement::MoveSplineInit& init)");
    REQUIRE(initializerPos != std::string::npos);
    std::size_t const startPos = body.find("Position const start = owner->GetPosition();");
    REQUIRE(startPos != std::string::npos);
    CHECK(startPos > initializerPos);
}

TEST_CASE("Socketless playerbot equivalent point orders are centrally preserved", "[playerbot][movement]")
{
    std::string const motionMaster = ReadFile("src/server/game/Movement/MotionMaster.cpp");
    std::string const pointGenerator = ReadFile("src/server/game/Movement/MovementGenerators/PointMovementGenerator.h");
    CHECK(motionMaster.find("ShouldPreserveEquivalentPoint") != std::string::npos);
    CHECK(motionMaster.find("PB MotionMaster preserved equivalent Point") != std::string::npos);
    CHECK(pointGenerator.find("GetDestinationX() const") != std::string::npos);
    CHECK(pointGenerator.find("GetFinalOrientation() const") != std::string::npos);
}

TEST_CASE("Socketless playerbot state toggles broadcast spline-family opcodes", "[playerbot][movement]")
{
    std::string const source = ReadFile("src/server/game/Entities/Player/Player.cpp");
    CHECK(source.find("bool IsServerDrivenBotSession(Player const* player)") != std::string::npos);
    // Every player-style movement-state toggle must have a bot branch that
    // publishes the GUID-only spline opcode instead of MSG_MOVE_* + MovementInfo.
    CHECK(source.find("SMSG_SPLINE_MOVE_GRAVITY_DISABLE : SMSG_SPLINE_MOVE_GRAVITY_ENABLE") != std::string::npos);
    CHECK(source.find("SMSG_SPLINE_MOVE_SET_FLYING : SMSG_SPLINE_MOVE_UNSET_FLYING") != std::string::npos);
    CHECK(source.find("SMSG_SPLINE_MOVE_SET_HOVER : SMSG_SPLINE_MOVE_UNSET_HOVER") != std::string::npos);
    CHECK(source.find("SMSG_SPLINE_MOVE_START_SWIM : SMSG_SPLINE_MOVE_STOP_SWIM") != std::string::npos);
    CHECK(source.find("SMSG_SPLINE_MOVE_WATER_WALK : SMSG_SPLINE_MOVE_LAND_WALK") != std::string::npos);
    CHECK(source.find("SMSG_SPLINE_MOVE_FEATHER_FALL : SMSG_SPLINE_MOVE_NORMAL_FALL") != std::string::npos);
    // The bot swim relay must no longer use the MovementInfo-carrying opcodes.
    CHECK(source.find("MSG_MOVE_START_SWIM : MSG_MOVE_STOP_SWIM") == std::string::npos);
    CHECK(CountOccurrences(source, "IsServerDrivenBotSession(this)") >= 6);
}

TEST_CASE("Socketless playerbot movers never broadcast MSG_MOVE_HEARTBEAT", "[playerbot][movement]")
{
    std::string const unitSource = ReadFile("src/server/game/Entities/Unit/Unit.cpp");
    std::size_t const guardPos = unitSource.find("void Unit::SendMovementFlagUpdate(bool self /* = false */)");
    REQUIRE(guardPos != std::string::npos);
    std::string const functionBody = unitSource.substr(guardPos, unitSource.find("BuildHeartBeatMsg", guardPos) - guardPos);
    CHECK(functionBody.find("IsSocketlessServerDrivenPlayer(this)") != std::string::npos);

    std::string const lifecycleSource = ReadFile("src/server/scripts/Playerbot/Pvp/PlayerbotPvpLifecycleActions.cpp");
    CHECK(lifecycleSource.find("player->SendMovementFlagUpdate();") == std::string::npos);
}

TEST_CASE("PvE playerbot movement never treats an unverified path as walkable", "[playerbot][movement][pve]")
{
    std::string const source = ReadFile("src/server/scripts/Playerbot/Pve/PlayerbotPveManager.cpp");

    CHECK(source.find("enum class WalkPathResult") != std::string::npos);
    CHECK(source.find("return WalkPathResult::Deferred;") != std::string::npos);
    CHECK(source.find("PATHFIND_SHORTCUT") != std::string::npos);
    CHECK(source.find("CheckWalkPath(bot, stepX, stepY, stepZ)") != std::string::npos);
    CHECK(source.find("CheckWalkPath(bot, destination) != WalkPathResult::Reachable") != std::string::npos);
    CHECK(source.find("IsInWater(PHASEMASK_NORMAL, candidate.m_positionX") != std::string::npos);
    CHECK(CountOccurrences(source, "WalkPathResult::Deferred") >= 4);
}

TEST_CASE("PvE playerbot long-stall recovery is conservative and same-zone", "[playerbot][movement][pve]")
{
    std::string const source = ReadFile("src/server/scripts/Playerbot/Pve/PlayerbotPveManager.cpp");
    std::string const config = ReadFile("src/server/worldserver/playerbots.conf.dist");

    CHECK(source.find("g_PendingStuckRelocations[bot->GetGUID().GetRawValue()] = zoneId;") != std::string::npos);
    CHECK(source.find("bot->GetZoneId() != stuckZoneId") != std::string::npos);
    CHECK(source.find("spot.zoneId == stuckZoneId") != std::string::npos);
    CHECK(source.find("zoneId != stuckZoneId") != std::string::npos);
    CHECK(source.find("std::chrono::seconds(cfg.stuckRecoverySeconds)") != std::string::npos);
    CHECK(source.find("spot.z + 3.0f, true, 8.0f") != std::string::npos);

    CHECK(config.find("Playerbot.PveGrind.StuckRecovery.Enable = 1") != std::string::npos);
    CHECK(config.find("Playerbot.PveGrind.StuckRecovery.DistanceYards = 15.0") != std::string::npos);
    CHECK(config.find("Playerbot.PveGrind.StuckRecovery.TimeoutSeconds = 120") != std::string::npos);
}

TEST_CASE("Playerbots ride the lifts that only clients animate", "[playerbot][movement]")
{
    std::string const goSource = ReadFile("src/server/game/Entities/GameObject/GameObject.cpp");
    // A lift with a pause boards the bots on its deck when it starts a leg,
    // carries them every update, and lets them go when it stops or leaves.
    CHECK(goSource.find("if (liftLegStarts && IsInWorld())") != std::string::npos);
    CHECK(CountOccurrences(goSource, "CarryLiftRiders();") >= 2);
    CHECK(goSource.find("ReleaseLiftRiders();") != std::string::npos);
    // Only bots: a client carries its own player.
    CHECK(goSource.find("!IsServerDrivenLiftRider(player)") != std::string::npos);
    // The clients are told the bot is on the lift, as a passenger's own
    // heartbeat would, and that it is off again when it stops.
    CHECK(CountOccurrences(goSource, "BroadcastServerPlacedMovement();") >= 2);

    std::string const lifecycleSource = ReadFile("src/server/scripts/Playerbot/Pvp/PlayerbotPvpLifecycleActions.cpp");
    std::size_t const holdPos = lifecycleSource.find("bool IsHeldBehindGate(Battleground const* battleground, Player const* player)");
    REQUIRE(holdPos != std::string::npos);
    CHECK(lifecycleSource.find("if (IsRidingLift(player))", holdPos) != std::string::npos);

    // Airborne recovery runs before the movement lock on every fast tick.
    // A rider's height above the shaft floor must not trigger a fall.
    std::string const tickSource = ReadFile("src/server/scripts/Playerbot/Pvp/PlayerbotRandomBotParticipation.cpp");
    std::size_t const recovery = tickSource.find("bool RecoverAirborneStrandedBot(Player* player)");
    REQUIRE(recovery != std::string::npos);
    std::size_t const ground = tickSource.find("player->UpdateAllowedPositionZ(", recovery);
    REQUIRE(ground != std::string::npos);
    CHECK(tickSource.find("player->IsServerPlacedGameObjectPassenger()", recovery) < ground);
}
