/*
 * Centurion: the flop key.
 *
 * A player goes limp for the fun of it, tumbles down the hill or the stairs they stand on and lies there until they
 * jump. The Mados client draws the limp body and moves the player (UnitFlop.cpp there: small launches, each sent like
 * the answer to a knock back); this server only says whether it may be, and ends it.
 *
 * To the server and to any other client the player sleeps on the ground (UNIT_STAND_STATE_SLEEP), so whoever attacks
 * them can, with the sure hits anybody gets who is caught sitting. What makes a sleeper a limp body is a mark in the
 * byte of UNIT_FIELD_BYTES_1 that holds a pet's talent points and is unused for players. Any change of the stand state
 * takes the mark away (Unit::SetStandState).
 *
 * Never in a fight, a duel, a battleground or an arena: nobody is to take it for a death that matters.
 *
 * On unless Centurion.Flop.Enable = 0.
 */

#ifndef TRINITY_FLOP_H
#define TRINITY_FLOP_H

#include "Define.h"

class Player;

namespace Flop
{
    // Tells the Mados client that this realm has it: 1, else 0. Any other client keeps it unread.
    constexpr uint32 WORLD_STATE = 45125;
    // CMSG_STANDSTATECHANGE with this, which is no stand state, asks for it.
    constexpr uint32 REQUEST = 0xF1;

    TC_GAME_API uint32 GetWorldState();
    // Lays the player down if it may be, and watches over them until they are up again.
    TC_GAME_API void Start(Player* player);
}

#endif
