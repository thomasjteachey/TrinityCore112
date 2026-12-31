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
    };

    Shares Share(PlayScore::Numbers const& n, std::vector<PlayScore::Moment> const& moments)
    {
        using PlayScore::Deed;

        Shares shares;
        uint32_t kills = 0;
        for (PlayScore::Moment const& m : moments)
        {
            switch (m.What)
            {
                case Deed::Kill:
                {
                    float points = n.Kill * (1.f + n.KillStep * float(kills++));
                    if (m.TargetCarried)
                    {
                        points += n.CarrierKill;
                        if (m.CarrierToCapture >= 0.f && m.CarrierToCapture <= n.CaptureCloseYards)
                            points += n.CarrierNearCapture;
                    }
                    if (m.StarHealthPct <= n.LowHealthPct)
                        points += n.LowHealth;
                    if (m.EnemiesNear > m.FriendsNear + 1)
                        points += n.Outnumbered * float(std::min(m.EnemiesNear - m.FriendsNear - 1, n.OutnumberedMost));
                    if (m.EndedMatch)
                        points += n.LastBlow;
                    shares.Kills += m.TargetIsBot ? points * n.BotVictim : points;
                    break;
                }
                case Deed::Capture:
                    shares.Capture += n.Capture + n.CaptureContested * float(std::min(m.EnemiesNear, n.CaptureContestedMost))
                        + (m.EndedMatch ? n.WinningCapture : 0.f);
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
            }
        }
        return shares;
    }
}

float PlayScore::Points(Numbers const& numbers, std::vector<Moment> const& moments)
{
    if (moments.empty())
        return 0.f;

    Shares const s = Share(numbers, moments);
    float const points = s.Kills + s.Capture + s.Save + s.Taken + s.Defended + s.Returned;
    return moments.front().StarIsBot ? points * numbers.BotStar : points;
}

PlayScore::Play PlayScore::Describe(Numbers const& numbers, std::vector<Moment> const& moments)
{
    Play play;
    if (moments.empty())
        return play;

    play.Moments = moments;
    play.Points = Points(numbers, moments);
    play.Star = moments.front().Star;
    play.StarIsBot = moments.front().StarIsBot;

    uint32_t const first = moments.front().Time;
    uint32_t const last = moments.back().Time;
    auto const before = [](uint32_t time, uint32_t ms) { return time > ms ? time - ms : 0; };
    play.To = last + numbers.TailMs;
    play.From = std::max(std::min(before(first, numbers.LeadMs), before(last, numbers.LeadLastMs)), before(play.To, numbers.LongestMs));

    // What gave the most points is what it is called.
    Shares const s = Share(numbers, moments);
    float const most = std::max({ s.Kills, s.Capture, s.Save, s.Taken, s.Defended, s.Returned });
    if (most == s.Capture)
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
    else
        play.Why = most == s.Returned ? Reason::FlagReturn : most == s.Taken ? Reason::BaseTaken : Reason::BaseDefended;

    return play;
}

void PlayScore::Judge::Add(Moment const& moment)
{
    if (!moment.Star)
        return;

    std::vector<Moment>& recent = _recent[moment.Star];
    // Only what a play could still hold: a save is told of once the saved one has lived on for a while.
    uint32_t const keep = 2 * _numbers.WindowMs + _numbers.SaveSurviveMs;
    std::erase_if(recent, [&](Moment const& m) { return m.Time + keep < moment.Time; });

    auto const at = recent.insert(std::upper_bound(recent.begin(), recent.end(), moment.Time,
        [](uint32_t time, Moment const& m) { return time < m.Time; }), moment);
    Weigh(recent, std::size_t(at - recent.begin()));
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
