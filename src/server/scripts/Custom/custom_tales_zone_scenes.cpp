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

// Gathers the scenes of every zone. They are written in the files
// custom_tales_zone_scenes_*.cpp, ten to a zone.

#include "custom_tales.h"

namespace Tales
{
std::vector<ZoneText> const& ZoneTextsEast1();
std::vector<ZoneText> const& ZoneTextsEast2();
std::vector<ZoneText> const& ZoneTextsNorth1();
std::vector<ZoneText> const& ZoneTextsNorth2();
std::vector<ZoneText> const& ZoneTextsKalimdor1();
std::vector<ZoneText> const& ZoneTextsKalimdor2();
std::vector<ZoneText> const& ZoneTextsKalimdor3();

std::vector<ZoneText> ZoneTexts()
{
    std::vector<ZoneText> all;
    for (std::vector<ZoneText> const* part : { &ZoneTextsEast1(), &ZoneTextsEast2(), &ZoneTextsNorth1(), &ZoneTextsNorth2(),
        &ZoneTextsKalimdor1(), &ZoneTextsKalimdor2(), &ZoneTextsKalimdor3() })
        all.insert(all.end(), part->begin(), part->end());
    return all;
}
}
