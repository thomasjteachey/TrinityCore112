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

#include "BattlegroundPlayScore.h"
#include <algorithm>

namespace
{
    // Points of each kind of deed, to say what the play was about.
    struct Shares
    {
        float Kills = 0.f;
        float Capture = 0.f;
        float Save = 0.f;
        float Taken = 0.f;
        float Defended = 0.f;
        float Returned = 0.f;
        float Interrupts = 0.f;
        float Control = 0.f;
        float Vanish = 0.f;
        float Handoff = 0.f;
        float Damage = 0.f;
        float Healing = 0.f;
        float Deaths = 0.f;
        bool Hype = false;                      // enough happened for the objectives to count

        // What a play is called after, when there is any of it.
        float Most() const { return std::max({ Kills, Capture, Save, Taken, Defended, Returned, Interrupts, Control, Vanish, Handoff }); }
        float Sum() const { return Kills + Capture + Save + Taken + Defended + Returned + Interrupts + Control + Vanish + Handoff + Damage + Healing + Deaths; }
    };

    // What counts only when enough else happened.
    bool IsObjective(PlayScore::Moment const& m)
    {
        using PlayScore::Deed;
        return m.What == Deed::Capture || m.What == Deed::BaseTaken || m.What == Deed::BaseDefended || m.What == Deed::FlagReturn
            || m.What == Deed::Handoff || m.What == Deed::HandoffScored;
    }

    Shares Share(PlayScore::Numbers const& n, std::vector<PlayScore::Moment> const& moments)
    {
        using PlayScore::Deed;

        Shares shares;
        uint32_t kills = 0;
        uint32_t vanished = 0;
        float control = 0.f;
        float carriers = 0.f;
        bool scored = false;
        for (PlayScore::Moment const& m : moments)
        {
            switch (m.What)
            {
                case Deed::Kill:
                {
                    float points = n.Kill * (1.f + n.KillStep * float(kills++));
                    if (m.TargetCarried)
                    {
                        carriers += n.CarrierKill;
                        if (m.CarrierToCapture >= 0.f && m.CarrierToCapture <= n.CaptureCloseYards)
                            points += n.CarrierNearCapture;
                    }
                    if (m.StarHealthPct <= n.LowHealthPct)
                        points += n.LowHealth;
                    if (m.EnemiesNear > m.FriendsNear + 1)
                        points += n.Outnumbered * float(std::min(m.EnemiesNear - m.FriendsNear - 1, n.OutnumberedMost));
                    if (m.EndedMatch)
                        points += n.LastBlow;
                    shares.Kills += points;
                    break;
                }
                case Deed::Capture:
                    shares.Capture += n.Capture + n.CaptureContested * float(std::min(m.EnemiesNear, n.CaptureContestedMost))
                        + (m.EndedMatch && m.EnemiesNear ? n.WinningCapture : 0.f);
                    break;
                case Deed::Save:
                    shares.Save += n.Save + (m.TargetHealthPct <= n.SaveCloseCallPct ? n.SaveCloseCall : 0.f);
                    break;
                case Deed::BaseTaken:
                    shares.Taken += n.BaseTaken;
                    break;
                case Deed::BaseDefended:
                    shares.Defended += n.BaseDefended;
                    break;
                case Deed::FlagReturn:
                    shares.Returned += n.FlagReturn;
                    break;
                case Deed::Interrupt:
                {
                    float const points = n.Interrupt + (m.WasHeal ? n.InterruptHeal : 0.f) + (m.TargetCarried ? n.HinderedCarrier : 0.f);
                    shares.Interrupts += m.TargetIsBot ? points * n.BotVictim : points;
                    break;
                }
                case Deed::HardControl:
                {
                    float const length = float(std::clamp(m.HeldMs, n.ControlFromMs, n.ControlLongMs) - n.ControlFromMs) / float(n.ControlLongMs - n.ControlFromMs);
                    float const points = std::min(n.Control + (n.ControlLong - n.Control) * length + (m.TargetCarried ? n.HinderedCarrier : 0.f), n.ControlMost - control);
                    control += points;
                    shares.Control += m.TargetIsBot ? points * n.BotVictim : points;
                    break;
                }
                case Deed::ControlChain:
                {
                    float const points = std::min(n.ControlChain, n.ControlMost - control);
                    control += points;
                    shares.Control += m.TargetIsBot ? points * n.BotVictim : points;
                    break;
                }
                case Deed::Vanish:
                {
                    float const points = (vanished++ ? n.VanishMore : n.Vanish) + (m.Deadly ? n.VanishDeadly : 0.f);
                    shares.Vanish += m.TargetIsBot ? points * n.BotVictim : points;
                    break;
                }
                case Deed::Damage:
                    shares.Damage += n.Damage * m.Bars * (m.TargetIsBot ? n.BotVictim : 1.f);
                    break;
                case Deed::Healing:
                    shares.Healing += n.Healing * m.Bars;
                    break;
                case Deed::Handoff:
                    shares.Handoff = std::max(shares.Handoff, n.Handoff
                        + (m.EnemiesNear ? n.HandoffContested * float(std::min(m.EnemiesNear - 1, n.HandoffContestedMost)) : 0.f)
                        + (m.StarHealthPct <= n.HandoffLowHealthPct ? n.HandoffLowHealth : 0.f));
                    break;
                case Deed::HandoffScored:
                    scored = true;
                    break;
                case Deed::Death:
                    shares.Deaths += n.Death;
                    break;
            }
        }

        if (scored && shares.Handoff > 0.f)
            shares.Handoff += n.HandoffScored;
        shares.Hype = shares.Kills + shares.Save + shares.Interrupts + shares.Control + shares.Vanish + shares.Handoff >= n.Hype;
        if (shares.Hype)
            shares.Kills += carriers;
        else
            shares.Capture = shares.Taken = shares.Defended = shares.Returned = shares.Handoff = 0.f;
        if (shares.Handoff > 0.f)
            shares.Deaths = 0.f;                                        // given away with the last breath: all the better

        shares.Damage = std::min(shares.Damage, n.EffortMost);
        shares.Healing = std::min(shares.Healing, n.EffortMost);
        return shares;
    }
}

float PlayScore::Points(Numbers const& numbers, std::vector<Moment> const& moments)
{
    if (moments.empty())
        return 0.f;

    float const points = Share(numbers, moments).Sum();
    return moments.front().StarIsBot ? points * numbers.BotStar : points;
}

PlayScore::Play PlayScore::Describe(Numbers const& numbers, std::vector<Moment> const& moments)
{
    Play play;
    if (moments.empty())
        return play;

    play.Points = Points(numbers, moments);
    play.Star = moments.front().Star;
    play.StarIsBot = moments.front().StarIsBot;

    // An objective that does not count is not shown either.
    if (!Share(numbers, moments).Hype && std::any_of(moments.begin(), moments.end(), IsObjective))
    {
        std::vector<Moment> others = moments;
        std::erase_if(others, IsObjective);
        return Describe(numbers, others);
    }
    play.Moments = moments;

    uint32_t first = moments.back().Time;
    uint32_t last = moments.front().Time;
    auto const before = [](uint32_t time, uint32_t ms) { return time > ms ? time - ms : 0; };
    for (Moment const& m : moments)
    {
        if (m.What == Deed::Death)
            continue;                                                   // nobody needs to see that
        // How the enemy got into it is part of it, and how the flag was let go.
        first = std::min(first, before(m.Time, m.What == Deed::Handoff ? m.HeldMs : m.HeldMs / 2));
        last = std::max(last, m.Time);
    }
    play.To = last + numbers.TailMs;
    play.From = std::max(std::min(before(first, numbers.LeadMs), before(last, numbers.LeadLastMs)), before(play.To, numbers.LongestMs));

    // What gave the most points is what it is called.
    Shares const s = Share(numbers, moments);
    float const most = s.Most();
    if (most <= 0.f)
    {
        Deed const what = s.Healing > s.Damage ? Deed::Healing : Deed::Damage;
        play.Why = what == Deed::Healing ? Reason::Healing : Reason::Damage;
        float hardest = -1.f;
        for (Moment const& m : moments)
        {
            if (m.What != what)
                continue;
            play.Value += m.Amount;
            if (m.Bars > hardest)
            {
                hardest = m.Bars;
                play.Target = m.Target;
            }
        }
    }
    else if (most == s.Handoff)
    {
        play.Why = Reason::Handoff;
        for (Moment const& m : moments)
        {
            if (m.What == Deed::Handoff || m.What == Deed::HandoffScored)
                play.Target = m.Target;
            if (m.What == Deed::HandoffScored)
                play.Value = 1;
        }
    }
    else if (most == s.Capture)
    {
        play.Why = Reason::Capture;
        for (Moment const& m : moments)
            if (m.What == Deed::Capture)
                play.Value = m.EnemiesNear;
    }
    else if (most == s.Kills)
    {
        play.Why = Reason::Kills;
        Moment const* carrier = nullptr;
        for (Moment const& m : moments)
        {
            if (m.What != Deed::Kill)
                continue;
            ++play.Value;
            play.Target = m.Target;
            if (m.TargetCarried)
                carrier = &m;
        }
        if (play.Value < 3 && carrier)
        {
            play.Why = Reason::StoppedCarrier;
            play.Target = carrier->Target;
        }
        else if (play.Value == 1 && moments.back().What == Deed::Kill && moments.back().EndedMatch)
            play.Why = Reason::LastBlow;
    }
    else if (most == s.Save)
    {
        play.Why = Reason::Save;
        float lowest = 101.f;
        for (Moment const& m : moments)
        {
            if (m.What != Deed::Save)
                continue;
            ++play.Value;
            if (m.TargetHealthPct < lowest)
            {
                lowest = m.TargetHealthPct;
                play.Target = m.Target;
            }
        }
    }
    else if (most == s.Control)
    {
        play.Why = Reason::HardControl;
        uint32_t longest = 0;
        for (std::size_t i = 0; i < moments.size(); ++i)
        {
            Moment const& m = moments[i];
            auto const holds = [](Moment const& deed) { return deed.What == Deed::HardControl || deed.What == Deed::ControlChain; };
            if (!holds(m))
                continue;
            if (std::none_of(moments.begin(), moments.begin() + i, [&](Moment const& other) { return holds(other) && other.Target == m.Target; }))
                ++play.Value;
            if (!play.Target || m.HeldMs > longest)
            {
                longest = m.HeldMs;
                play.Target = m.Target;
            }
        }
    }
    else if (most == s.Vanish)
    {
        play.Why = Reason::Vanish;
        for (Moment const& m : moments)
        {
            if (m.What != Deed::Vanish)
                continue;
            ++play.Value;
            if (!play.Target || m.Deadly)
                play.Target = m.Target;
        }
    }
    else if (most == s.Interrupts)
    {
        play.Why = Reason::Interrupts;
        for (Moment const& m : moments)
        {
            if (m.What != Deed::Interrupt)
                continue;
            ++play.Value;
            play.Target = m.Target;
        }
    }
    else
        play.Why = most == s.Returned ? Reason::FlagReturn : most == s.Taken ? Reason::BaseTaken : Reason::BaseDefended;

    return play;
}

void PlayScore::Chains::Note(uint64_t holder, uint64_t held, uint32_t spell, uint32_t now)
{
    auto captive = std::find_if(_captives.begin(), _captives.end(), [&](Captive const& known) { return known.Held == held; });
    if (captive == _captives.end())
    {
        captive = _captives.insert(_captives.end(), Captive());
        captive->Held = held;
        captive->Began = now;
    }
    captive->Seen = now;

    std::vector<Bond>& bonds = captive->Bonds;
    auto bond = std::find_if(bonds.begin(), bonds.end(), [&](Bond const& known) { return known.Holder == holder && known.Spell == spell; });
    if (bond == bonds.end())
    {
        Bond taken;
        taken.Holder = holder;
        taken.Spell = spell;
        taken.Began = now;
        taken.Chained = !bonds.empty() && now - captive->Began >= _numbers.ControlChainAfterMs
            && std::none_of(bonds.begin(), bonds.end(), [&](Bond const& other) { return _same(other.Spell, spell); });
        bond = bonds.insert(bonds.end(), taken);
    }
    bond->Seen = now;
}

std::vector<PlayScore::Chains::Link> PlayScore::Chains::Take(uint32_t now)
{
    std::vector<Link> links;
    for (Captive& captive : _captives)
    {
        for (Bond& bond : captive.Bonds)
        {
            if (!bond.Chained || bond.Told || bond.Seen - bond.Began < _numbers.ControlChainHeldMs)
                continue;
            bond.Told = true;
            links.push_back({ bond.Holder, captive.Held, bond.Began });
        }
        std::erase_if(captive.Bonds, [&](Bond const& bond) { return now - bond.Seen > _numbers.ControlGapMs; });
    }
    std::erase_if(_captives, [&](Captive const& captive) { return now - captive.Seen > _numbers.ControlGapMs; });
    return links;
}

void PlayScore::Judge::Add(Moment const& moment)
{
    if (!moment.Star)
        return;

    std::vector<Moment>& recent = _recent[moment.Star];
    // Only what a play could still hold: a save is told of once the saved one has lived on for a while, crowd control once it
    // is over or has lasted as long as counts.
    uint32_t const keep = 2 * _numbers.WindowMs + std::max(_numbers.SaveSurviveMs, _numbers.ControlLongMs / 2 + _numbers.ControlGapMs);
    std::erase_if(recent, [&](Moment const& m) { return m.Time + keep < moment.Time; });

    auto const at = recent.insert(std::upper_bound(recent.begin(), recent.end(), moment.Time,
        [](uint32_t time, Moment const& m) { return time < m.Time; }), moment);
    if (moment.What == Deed::Death)
        Lower(recent, moment);
    else
        Weigh(recent, std::size_t(at - recent.begin()));
}

// The star has died: a play that is not over yet has that in it, and another part of the same fight may be the better one
// now.
void PlayScore::Judge::Lower(std::vector<Moment> const& moments, Moment const& death)
{
    auto const itr = _pending.find(death.Star);
    if (itr == _pending.end())
        return;

    uint32_t const from = itr->second.Moments.front().Time;
    if (death.Time < from || death.Time > from + _numbers.WindowMs)
        return;

    _pending.erase(itr);
    for (std::size_t i = 0; i < moments.size(); ++i)
        if (moments[i].Time >= from && moments[i].What != Deed::Death)
            Weigh(moments, i);

    // One that has been handed out before does not come again.
    if (auto const again = _pending.find(death.Star); again != _pending.end() && again->second.Points <= _best)
        _pending.erase(again);
}

// The best row of deeds no longer than a play that holds the one at `index`.
void PlayScore::Judge::Weigh(std::vector<Moment> const& moments, std::size_t index)
{
    std::vector<Moment> best;
    float bestPoints = 0.f;
    for (std::size_t from = 0; from <= index; ++from)
    {
        if (moments[from].Time + _numbers.WindowMs < moments[index].Time)
            continue;

        std::size_t to = index;
        while (to + 1 < moments.size() && moments[to + 1].Time <= moments[from].Time + _numbers.WindowMs)
            ++to;

        std::vector<Moment> row(moments.begin() + from, moments.begin() + to + 1);
        float const points = Points(_numbers, row);
        if (points > bestPoints)
        {
            bestPoints = points;
            best = std::move(row);
        }
    }

    if (best.empty())
        return;

    auto const itr = _pending.find(best.front().Star);
    if (itr == _pending.end() || bestPoints >= itr->second.Points)
        _pending[best.front().Star] = Describe(_numbers, best);
}

std::optional<PlayScore::Play> PlayScore::Judge::Take(uint32_t now)
{
    return TakeBest(now, false);
}

std::optional<PlayScore::Play> PlayScore::Judge::TakeLast(uint32_t now)
{
    return TakeBest(now, true);
}

void PlayScore::Judge::EndMatch(uint32_t now, bool killsWin)
{
    for (auto& [star, moments] : _recent)
    {
        for (std::size_t i = moments.size(); i-- > 0;)
        {
            Moment& m = moments[i];
            if (m.Time + 500 < now)
                break;
            if (m.What != Deed::Capture && !(killsWin && m.What == Deed::Kill))
                continue;

            m.EndedMatch = true;
            Weigh(moments, i);
            break;
        }
    }
}

std::optional<PlayScore::Play> PlayScore::Judge::TakeBest(uint32_t now, bool last)
{
    std::optional<Play> best;
    for (auto itr = _pending.begin(); itr != _pending.end();)
    {
        if (!last && now < itr->second.To)
        {
            ++itr;
            continue;
        }

        // Of two equal plays the later one: it decided more.
        if (itr->second.Points >= _best && (!best || itr->second.Points > best->Points
            || (itr->second.Points == best->Points && itr->second.To > best->To)))
            best = std::move(itr->second);
        itr = _pending.erase(itr);
    }

    if (best)
    {
        _best = best->Points;
        if (last)
            best->To = std::min(best->To, now);
    }
    return best;
}
