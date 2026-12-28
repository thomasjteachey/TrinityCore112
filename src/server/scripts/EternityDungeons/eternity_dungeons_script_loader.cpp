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

// This is where scripts' loading functions should be declared:
void AddSC_eternity_city_of_dalaran();
void AddSC_eternity_excavation_site_wetlands();
void AddSC_eternity_hall_of_thanes();
void AddSC_eternity_ruins_of_lordaeron();

// The name of this function should match:
// void Add${NameOfDirectory}Scripts()
void AddEternityDungeonsScripts()
{
    AddSC_eternity_city_of_dalaran();
    AddSC_eternity_excavation_site_wetlands();
    AddSC_eternity_hall_of_thanes();
    AddSC_eternity_ruins_of_lordaeron();
}
