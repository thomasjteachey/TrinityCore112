/*
 * Centurion: gear paint.
 *
 * A player paints their own armor at the transmogrifier. The Mados client has the brush and draws the
 * result; the realm keeps one painting for each character, takes the price and tells the clients near by.
 * To the realm a painting is a piece of text it does not look into.
 *
 * Paint is a part of transmogrification: it costs what one transmogrified piece costs, and it is seen only
 * by those who have transmog on, on those who have it on.
 *
 * It all travels on the addon-message channel, see GearPaint.cpp. A client that never says HI is told nothing.
 * Everything runs on the world thread, except what the transmogrifier calls from its map's (Offer, Open, Wash):
 * those only leave a note.
 *
 * Off unless Centurion.GearPaint.Enable = 1.
 */

#ifndef TRINITY_GEAR_PAINT_H
#define TRINITY_GEAR_PAINT_H

#include "Define.h"
#include "ObjectGuid.h"
#include <string_view>

class Creature;
class Player;

namespace GearPaint
{
    enum class Offer : uint8
    {
        None,           // switched off, or a client that cannot paint
        Paint,
        PaintOrWash     // has paint on already
    };

    // For the transmogrifier, from any thread.
    TC_GAME_API Offer GetOffer(Player const* player);
    TC_GAME_API void Open(Player const* player, Creature const* transmogrifier);
    TC_GAME_API void Wash(ObjectGuid player);

    // CCGAMEREQ "PAINT:<argument>".
    TC_GAME_API void HandleRequest(Player* player, std::string_view argument);
    TC_GAME_API void Update(uint32 diff);
    TC_GAME_API void OnConfigLoad();
    TC_GAME_API void OnLogin(Player* player);
    TC_GAME_API void OnLogout(Player const* player);
    TC_GAME_API void OnDelete(ObjectGuid player);
}

#endif
