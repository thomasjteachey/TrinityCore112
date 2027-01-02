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

#ifndef CUSTOM_TIMESLIP_H
#define CUSTOM_TIMESLIP_H

#include "Define.h"
#include "ObjectGuid.h"

// The time slip. Somebody is crossing a stretch of road when the sky changes
// colour, and for two minutes it is decades earlier there: other banners, other
// people, none of whom have heard of anything since. Then it is now again.
//
// Nothing announces it, it asks for nothing and it pays nothing. Everybody near
// is in it together. It is rare, and nobody gets the same one again for weeks.
//
// The people of the past are creatures, so it needs no bots and works the same on
// every realm. A scene is a table and a page of lines (custom_timeslip_scenes.inl).
//
// Centurion.Timeslip.*, applied on .reload config.
namespace Timeslip
{
    // Somewhen else right now, or on the way: other features leave them to it. World thread.
    bool IsIn(ObjectGuid person);
}

#endif // CUSTOM_TIMESLIP_H
