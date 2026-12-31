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

#ifndef TRINITY_PLAYERBOT_DEFENSIVE_FORM_H
#define TRINITY_PLAYERBOT_DEFENSIVE_FORM_H

#include <algorithm>
#include <cstdint>
#include <limits>

// When a healing bot takes a form it cannot heal in, and when it gives it up:
// a restoration shaman outrunning melee as a Ghost Wolf, a restoration druid
// taking a beating as a bear.
//
// Both used to be ordinary picks. The shift won a tick, every heal was then
// refused for the form, the next pick took the form off to cast one, and the
// shift won again. A form is a decision for several seconds, so it is made
// once: a reason to go in, a different reason to come out, and a wait before
// the next one.
//
// No server headers, so it can be compiled and checked on its own
// (tests/game/PlayerbotDefensiveFormTest.cpp).
namespace playerbot::DefensiveForm
{
// Melee attackers this close count as being on the bot.
constexpr float AttackerRange = 8.0f;
// How far off a melee attacker is still coming for it.
constexpr float ChaserRange = 30.0f;
// A teammate below this needs the heal more than the healer needs the form.
constexpr float CriticalAllyHealthPct = 35.0f;

constexpr uint32_t WolfMinMs = 2000;
constexpr uint32_t WolfMaxMs = 8000;
constexpr uint32_t WolfAgainMs = 10000;
constexpr float WolfClearDistance = 22.0f;

constexpr uint32_t BearMinMs = 3000;
constexpr uint32_t BearMaxMs = 15000;
constexpr uint32_t BearAgainMs = 15000;
// Nobody able to hit it for this long: stunned by Bash, rooted off it, dead or
// gone. Long enough that one step out of range does not waste the shift.
constexpr uint32_t BearClearMs = 1000;

struct View
{
    bool inForm = false;
    // Known, off cooldown, instant, paid for with mana left to heal after it,
    // and allowed where the bot stands.
    bool ready = false;
    float healthPct = 100.0f;
    uint32_t attackers = 0;     // on the bot and able to hit it
    float chaserDistance = std::numeric_limits<float>::max();
    bool slowed = false;        // rooted or snared
    bool allyCritical = false;
    bool ownHeal = false;       // a heal over time is running on the bot
    bool burstHeal = false;     // Nature's Swiftness or Swiftmend is up
    bool regenerating = false;  // Frenzied Regeneration is running
};

// Charging an enemy is the one leap either form has, so getting away means
// charging somebody who stands well clear of whoever is hitting the bot.
constexpr float ChargeClearDistance = 12.0f;
constexpr float ChargeGainDistance = 8.0f;
constexpr float ChargeCompanyRange = 10.0f;

struct ChargeSpot
{
    float clearanceNow = 0.0f;      // nearest melee enemy to the bot
    float clearanceThere = 0.0f;    // and to the enemy it would land beside
    uint32_t company = 0;           // other enemies around that one
};

inline bool ChargeGetsAway(ChargeSpot const& spot)
{
    return !spot.company && spot.clearanceThere >= ChargeClearDistance &&
        spot.clearanceThere >= spot.clearanceNow + ChargeGainDistance;
}

struct Memory
{
    uint32_t sinceMs = 0;       // 0: not in the form
    uint32_t clearSinceMs = 0;  // 0: somebody is on it
    uint32_t againMs = 0;       // no new shift before this
};

// Every tick, before asking anything else. Notices the form coming and going
// however that happened: indoors, dispelled and killed count as leaving too.
inline void Observe(Memory& memory, View const& view, uint32_t nowMs, uint32_t againDelayMs)
{
    nowMs = std::max<uint32_t>(nowMs, 1);
    if (!view.inForm)
    {
        if (memory.sinceMs)
            memory.againMs = nowMs + againDelayMs;
        memory.sinceMs = 0;
        memory.clearSinceMs = 0;
        return;
    }

    if (!memory.sinceMs)
        memory.sinceMs = nowMs;
    if (view.attackers)
        memory.clearSinceMs = 0;
    else if (!memory.clearSinceMs)
        memory.clearSinceMs = nowMs;
}

inline bool MayShift(Memory const& memory, View const& view, uint32_t nowMs)
{
    return !view.inForm && view.ready && !view.allyCritical && view.attackers && nowMs >= memory.againMs;
}

// Running only helps a bot that can outrun them.
inline bool WantsWolf(Memory const& memory, View const& view, uint32_t nowMs)
{
    return MayShift(memory, view, nowMs) && !view.slowed &&
        view.healthPct < (view.attackers >= 2 ? 75.0f : 55.0f);
}

inline bool KeepsWolf(Memory const& memory, View const& view, uint32_t nowMs)
{
    uint32_t const elapsedMs = nowMs - std::min(memory.sinceMs, nowMs);
    if (elapsedMs < WolfMinMs)
        return true;
    if (elapsedMs >= WolfMaxMs || view.chaserDistance > WolfClearDistance)
        return false;
    // Caught anyway, so heal through it.
    if (view.slowed && view.attackers)
        return false;
    return !(view.allyCritical && view.healthPct >= 50.0f);
}

// A bear only lasts as long as something heals it, so it goes in with a heal
// over time running and with no better answer left.
inline bool WantsBear(Memory const& memory, View const& view, uint32_t nowMs)
{
    return MayShift(memory, view, nowMs) && view.ownHeal && !view.burstHeal &&
        view.healthPct < (view.attackers >= 2 ? 65.0f : 45.0f);
}

inline bool KeepsBear(Memory const& memory, View const& view, uint32_t nowMs)
{
    if (memory.clearSinceMs && nowMs - std::min(memory.clearSinceMs, nowMs) >= BearClearMs)
        return false;

    uint32_t const elapsedMs = nowMs - std::min(memory.sinceMs, nowMs);
    if (elapsedMs < BearMinMs)
        return true;
    if (elapsedMs >= BearMaxMs || view.healthPct >= 80.0f)
        return false;
    if (view.allyCritical && view.healthPct >= 40.0f)
        return false;
    if (view.burstHeal && view.healthPct < 30.0f)
        return false;
    return view.ownHeal || view.regenerating;
}
}

#endif
