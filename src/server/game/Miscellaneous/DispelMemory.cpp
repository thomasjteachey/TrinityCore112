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

#include "DispelMemory.h"

#include "GameTime.h"
#include "Unit.h"

#include <mutex>

namespace
{
    std::mutex g_Lock;
    DispelMemory::Ledger g_Ledger;

    uint64 NowMs()
    {
        return uint64(std::chrono::duration_cast<Milliseconds>(GameTime::Now().time_since_epoch()).count());
    }
}

namespace DispelMemory
{
    void Note(Unit const* recipient, ObjectGuid caster, uint32 spellId)
    {
        if (!recipient || recipient->GetTypeId() != TYPEID_PLAYER || !caster.IsPlayer())
            return;

        std::lock_guard<std::mutex> guard(g_Lock);
        g_Ledger.Note(recipient->GetGUID().GetRawValue(), caster.GetRawValue(), spellId, NowMs());
    }

    std::vector<Removal> Recent(Unit const* recipient, Milliseconds window)
    {
        if (!recipient || recipient->GetTypeId() != TYPEID_PLAYER)
            return {};

        std::lock_guard<std::mutex> guard(g_Lock);
        return g_Ledger.Recent(recipient->GetGUID().GetRawValue(), uint64(window.count()), NowMs());
    }
}
