/*
 * DoubleJump - Survival hunter alternate capstone: server enforcement.
 *
 * The client (client-tweaks doublejump.cpp) predicts and performs the jump
 * itself; nothing here moves the player in the normal case. The server only
 * checks what the client reports and corrects a player who breaks a rule:
 *   - one air jump per airborne phase, only with the talent, never while
 *     mounted / swimming / flying / rooted / on a transport / in a vehicle,
 *     never after a knockback or other forced launch until landing;
 *   - the air jump's launch must be an ordinary jump (vertical speed) at no more
 *     than the player's current run speed (horizontal);
 *   - after an air jump: no higher than one jump apex above its launch point, no
 *     farther sideways than that speed allows, and the landing must be legit
 *     ground (DoubleJumpSurface.h, the same rule the client applies);
 *   - after an air jump and until landing, no spell casts or object use while
 *     over ground that is not legit.
 * Maps without a <DataDir>/doublejump/<map>.djs file allow no air jump.
 */

#ifndef TRINITY_DOUBLE_JUMP_H
#define TRINITY_DOUBLE_JUMP_H

#include "Define.h"

class Player;
struct MovementInfo;
class Unit;
class WorldPacket;

namespace DoubleJump
{
    // Talent rank spell (passive, dummy) and the hidden marker aura it links to
    // (spell_linked_spell type 2). Clients see only non-passive auras, so the
    // client-tweaks DLL keys on the marker.
    static constexpr uint32 SPELL_TALENT = 81540;
    static constexpr uint32 SPELL_MARKER = 81541;

    // Every player movement packet, before it is applied or relayed.
    // false = refused (the player has been sent back; drop the packet).
    TC_GAME_API bool OnMovement(Player* player, uint16 opcode, MovementInfo const& movementInfo);

    // The server launched the player (knockback, JumpTo): no air jump until landing.
    TC_GAME_API void OnForcedLaunch(Player* player);

    // Teleport finished / map changed: forget the airborne phase.
    TC_GAME_API void Reset(Player* player);

    // Virtual sessions use server splines for a short retreat and one air jump.
    TC_GAME_API bool TryBotRetreat(Player* player, Unit const* threat);

    // Outgoing damage bonus while the hunter is airborne, including the first jump.
    uint32 GetDamageBonusPct(Unit const* attacker, Unit const* victim);

    // Air-jumped and currently over ground that is not legit (casts, object use).
    TC_GAME_API bool InForbiddenAirspace(Player const* player);

    // Whether a player can get to this ground on foot (or with an ordinary jump or
    // drop): the landing rule above, for anything else that must not end up on a
    // roof, a wall top or out of bounds.
    enum class GroundReach { NoData, Reachable, Unreachable };
    TC_GAME_API GroundReach CheckGround(uint32 mapId, float x, float y, float groundZ);

    // Relays an accepted movement packet to other players (instead of
    // SendMessageToSet). After an air jump it sends them the jump as a spline
    // and holds back the jumper's in-air packets until he lands.
    TC_GAME_API void Relay(Player* player, uint16 opcode, MovementInfo const& movementInfo, WorldPacket const& data);
}

#endif
