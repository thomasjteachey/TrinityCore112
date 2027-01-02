/*
 * Centurion: the flop key. See Flop.h.
 */

#include "Flop.h"
#include "Config.h"
#include "EventProcessor.h"
#include "Map.h"
#include "Player.h"
#include "SpellAuraDefines.h"
#include <atomic>

namespace
{
    // The mark's high half; the low half counts, so that an old watch does not take a new flop for its own.
    constexpr uint8 MARK = 0xF0;
    constexpr Milliseconds WATCH = 200ms;

    std::atomic<uint8> s_count{0};

    bool IsEnabled()
    {
        return sConfigMgr->GetBoolDefault("Centurion.Flop.Enable", true, true);
    }

    // Plainsrunning is a mount to the game, but there is nothing to get off: whoever flops just stops running.
    bool OnlyPlainsrunning(Player const* player)
    {
        return player->GetMountDisplayId() == 0 && player->HasAura(89153);
    }

    bool MayLie(Player const* player)
    {
        return IsEnabled() && player->IsAlive() && !player->IsInCombat() && !player->duel &&
            !player->InBattleground() && !player->GetMap()->IsBattlegroundOrArena() &&
            (!player->IsMounted() || OnlyPlainsrunning(player)) && !player->GetVehicle() && !player->GetTransport() && !player->IsInFlight() &&
            !player->IsInWater() && !player->IsCharmed() &&
            !player->HasUnitState(UNIT_STATE_LOST_CONTROL | UNIT_STATE_ROOT);
    }

    void Watch(Player* player, uint8 mark)
    {
        player->m_Events.AddEventAtOffset([player, mark]()
        {
            if (!player->IsInWorld() || player->GetByteValue(UNIT_FIELD_BYTES_1, UNIT_BYTES_1_OFFSET_PET_TALENTS) != mark)
                return;                                     // got up, or fell over anew

            if (MayLie(player))
                Watch(player, mark);
            else
                player->SetStandState(UNIT_STAND_STATE_STAND);
        }, WATCH);
    }
}

uint32 Flop::GetWorldState()
{
    return IsEnabled() ? 1 : 0;
}

void Flop::Start(Player* player)
{
    if (!player->IsInWorld() || !MayLie(player) || player->IsNonMeleeSpellCast(false))
        return;

    if (player->IsMounted())
        player->RemoveAurasByType(SPELL_AURA_MOUNTED);

    uint8 const mark = MARK | (++s_count & 0x0F);
    player->SetStandState(UNIT_STAND_STATE_SLEEP);
    player->SetByteValue(UNIT_FIELD_BYTES_1, UNIT_BYTES_1_OFFSET_PET_TALENTS, mark);
    Watch(player, mark);
}
