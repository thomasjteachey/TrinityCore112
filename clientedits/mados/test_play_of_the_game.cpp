// Claude POTG: the choice of the play and the clip, server and client side, without either. See the .py next to it.

#include "BattlegroundPlayClip.h"
#include "BattlegroundPlayScore.h"
#include "PlayOfTheGameClip.h"

#include <zlib.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <random>
#include <set>
#include <string>
#include <vector>

static int s_checks = 0, s_failures = 0;
#define CHECK(what) do { ++s_checks; if (!(what)) { ++s_failures; std::printf("FAILED line %d: %s\n", __LINE__, #what); } } while (0)

using namespace PlayScore;

static Moment Kill(uint32_t time, uint64_t star, uint64_t target)
{
    Moment m;
    m.Time = time;
    m.Star = star;
    m.Target = target;
    return m;
}

static Moment Did(Deed what, uint32_t time, uint64_t star, uint64_t target = 0)
{
    Moment m = Kill(time, star, target);
    m.What = what;
    return m;
}

static void TestChoice()
{
    Numbers const n;

    {   // One kill is nothing much, two in a row are, and the clip waits until the play is over.
        Judge judge(n, 200.f);
        judge.Add(Kill(10000, 1, 9));
        CHECK(!judge.Take(20000));
        judge.Add(Kill(30000, 1, 9));
        judge.Add(Kill(33000, 1, 8));
        CHECK(!judge.Take(33100));
        CHECK(!judge.Take(34400));
        auto const play = judge.Take(34500);
        CHECK(play && play->Star == 1 && play->Why == Reason::Kills && play->Value == 2);
        CHECK(play && play->Points == 250.f && play->From == 28000 && play->To == 34500);
        CHECK(!judge.Take(40000));

        // Worse or the same earlier: no. Three kills: yes.
        judge.Add(Kill(50000, 2, 9));
        CHECK(!judge.Take(60000));
        judge.Add(Kill(70000, 3, 9));
        judge.Add(Kill(71000, 3, 8));
        judge.Add(Kill(75900, 3, 7));
        auto const triple = judge.Take(77500);
        CHECK(triple && triple->Star == 3 && triple->Value == 3 && triple->Points == 450.f && triple->Target == 7);
        CHECK(triple && triple->To - triple->From <= n.LongestMs && triple->From <= 70000);
        // As good as the best: the later one.
        judge.Add(Kill(80000, 4, 9));
        judge.Add(Kill(81000, 4, 8));
        judge.Add(Kill(82000, 4, 7));
        auto const later = judge.Take(90000);
        CHECK(later && later->Star == 4);
    }

    {   // Kills further apart than a play are not one.
        Judge judge(n, 200.f);
        judge.Add(Kill(10000, 1, 9));
        judge.Add(Kill(16001, 1, 8));
        CHECK(!judge.Take(30000));
        // But the second and a third are, and the first stays out.
        judge.Add(Kill(31000, 1, 9));
        judge.Add(Kill(36000, 1, 8));
        judge.Add(Kill(38000, 1, 7));
        auto const play = judge.Take(39500);
CHECK(play && play->Value == 2 && play->Moments.size() == 2 && play->Moments.back().Time == 38000);
        CHECK(play && play->Points == 250.f);
    }

    {   // The flag carrier, about to score.
        Judge judge(n, 200.f);
        Moment m = Kill(10000, 1, 9);
        m.TargetCarried = true;
        judge.Add(m);
        CHECK(!judge.Take(20000));
        m.Time = 30000;
        m.CarrierToCapture = 25.f;
        judge.Add(m);
        auto const play = judge.Take(31500);
        CHECK(play && play->Why == Reason::StoppedCarrier && play->Target == 9 && play->Points == 300.f && play->Value == 1);
        CHECK(play && play->To - play->From == n.LeadLastMs + n.TailMs);
    }

    {   // A save is only known three seconds later, and joins the kill it was in between of.
        Judge judge(n, 200.f);
        judge.Add(Kill(10000, 1, 9));
        judge.Add(Kill(12000, 1, 8));
        auto const kills = judge.Take(13500);
        CHECK(kills && kills->Points == 250.f);
        Moment m = Did(Deed::Save, 11500, 1, 5);
        m.TargetHealthPct = 8.f;
        judge.Add(m);
        auto const play = judge.Take(14500);
        CHECK(play && play->Points == 410.f && play->Moments.size() == 3 && play->Moments[1].What == Deed::Save && play->Why == Reason::Kills);
    }

    {   // A healer with two saves.
        Judge judge(n, 200.f);
        Moment m = Did(Deed::Save, 10000, 1, 5);
        m.TargetHealthPct = 15.f;
        judge.Add(m);
        m.Time = 12000;
        m.Target = 6;
        m.TargetHealthPct = 4.f;
        judge.Add(m);
        auto const play = judge.Take(16000);
        CHECK(play && play->Why == Reason::Save && play->Target == 6 && play->Value == 2 && play->Points == 280.f);
    }

    {   // Interrupts: one alone is never a play, not even in an arena; it lifts a kill; a few in a row are one.
        Moment m = Did(Deed::Interrupt, 10000, 1, 5);
        CHECK(Points(n, { m }) == 40.f);
        m.WasHeal = true;
        CHECK(Points(n, { m }) == 70.f);
        m.TargetCarried = true;
        CHECK(Points(n, { m }) == 100.f && Points(n, { m }) < 200.f * n.ArenaMinScore);
        m.TargetIsBot = true;
        CHECK(Points(n, { m }) == 75.f);
        m.TargetCarried = m.TargetIsBot = false;

        Judge arena(n, 200.f * n.ArenaMinScore);
        arena.Add(m);
        CHECK(!arena.Take(20000));
        arena.Add(Kill(12000, 1, 6));
        auto const play = arena.Take(20000);
        CHECK(play && play->Points == 170.f && play->Why == Reason::Kills && play->Value == 1 && play->Moments.size() == 2);

        Judge judge(n, 200.f);
        for (uint32_t i = 0; i < 3; ++i)
        {
            m.Time = 30000 + i * 2500;
            m.Target = 5 + i;
            judge.Add(m);
        }
        auto const several = judge.Take(40000);
        CHECK(several && several->Why == Reason::Interrupts && several->Value == 3 && several->Points == 210.f && several->Target == 7);
    }

    {   // Hard crowd control: the longer the more, up to a cap, and one alone is never a play.
        auto const held = [](uint32_t began, uint32_t ms, uint64_t star, uint64_t target)
        {
            Moment m = Did(Deed::HardControl, began + ms / 2, star, target);
            m.HeldMs = ms;
            return m;
        };
        CHECK(Points(n, { held(10000, 4000, 1, 5) }) == 30.f);
        CHECK(Points(n, { held(10000, 6000, 1, 5) }) == 50.f);
        CHECK(Points(n, { held(10000, 8000, 1, 5) }) == 70.f);
        CHECK(Points(n, { held(10000, 30000, 1, 5) }) == 70.f);
        Moment carrier = held(10000, 8000, 1, 5);
        carrier.TargetCarried = true;
        CHECK(Points(n, { carrier }) == 100.f && Points(n, { carrier }) < 200.f * n.ArenaMinScore);

        // Three for as long as counts are a play in a battleground, and a whole team no better: two kills beat it. Of
        // bots alone it is none.
        for (uint32_t const enemies : { 2u, 3u, 5u })
        {
            for (bool const bots : { false, true })
            {
                Judge judge(n, 200.f);
                for (uint32_t i = 0; i < enemies; ++i)
                {
                    Moment m = held(10000, 8000, 1, 5 + i);
                    m.TargetIsBot = bots;
                    judge.Add(m);
                }
                auto const play = judge.Take(18000);
                CHECK(play.has_value() == (enemies > 2 && !bots));
                CHECK(!play || (play->Why == Reason::HardControl && play->Value == enemies && play->Points == 200.f && play->Points < Points(n, { Kill(1, 1, 2), Kill(2, 1, 3) })));
                // From before they got into it.
                CHECK(!play || (play->From == 8000 && play->To == 15500));
            }
        }

        // Two in an arena are one. The same enemy twice is one enemy.
        Judge arena(n, 200.f * n.ArenaMinScore);
        arena.Add(held(10000, 8000, 1, 5));
        CHECK(!arena.Take(30000));
        arena.Add(held(40000, 8000, 1, 5));
        arena.Add(held(40500, 8000, 1, 6));
        auto const two = arena.Take(48600);
        CHECK(two && two->Why == Reason::HardControl && two->Value == 2 && two->Points == 140.f);
        CHECK(Describe(n, { held(10000, 4000, 1, 5), held(14600, 5000, 1, 5) }).Value == 1);
        CHECK(Describe(n, { held(10000, 4000, 1, 5), held(14600, 5000, 1, 6) }).Target == 6);

        // It is told of when it is over and joins what was done meanwhile, first to last; what is shown is still recorded.
        for (uint32_t const kill : { 20100u, 24000u, 27900u })
        {
            Judge judge(n, 200.f);
            judge.Add(Kill(kill, 1, 9));
            Moment save = Did(Deed::Save, kill + 100, 1, 6);
            save.TargetHealthPct = 15.f;
            judge.Add(save);
            auto const first = judge.Take(kill + 1600);
            CHECK(first && first->Points == 220.f && first->Why == Reason::Save);
            judge.Add(held(20000, 8000, 1, 5));
            auto const play = judge.Take(std::max(28000u, kill + 1600));
            CHECK(play && play->Points == 290.f && play->Moments.size() == 3 && play->Why == Reason::Save);
            CHECK(play && play->To - play->From <= n.LongestMs && play->From + 12000 >= std::max(28000u, kill + 1600));
        }

        // At the start of a match nothing goes below zero.
        CHECK(Describe(n, { held(0, 4000, 1, 5) }).From == 0);
    }

    {   // Crowd control that takes over from a different one: on top of its length, within the cap, and called the same.
        Moment const chain = Did(Deed::ControlChain, 10000, 1, 5);
        Moment hold = Did(Deed::HardControl, 14000, 1, 5);
        hold.HeldMs = 8000;
        CHECK(Points(n, { chain }) == 60.f && Points(n, { chain, hold }) == 130.f && Points(n, { chain, hold }) > Points(n, { Kill(1, 1, 2) }));
        Play const play = Describe(n, { chain, hold });
        CHECK(play.Why == Reason::HardControl && play.Value == 1 && play.Target == 5 && play.From == 8000 && play.To == 15500);
        Play const alone = Describe(n, { chain });
        CHECK(alone.Why == Reason::HardControl && alone.Value == 1 && alone.Target == 5 && alone.To - alone.From == n.LeadLastMs + n.TailMs);
        Moment const other = Did(Deed::ControlChain, 10100, 1, 6);
        CHECK(Points(n, { chain, other, hold }) == 190.f && Points(n, { chain, other, hold, hold }) == 200.f && Describe(n, { chain, other, hold }).Value == 2);
        Moment ofBot = chain;
        ofBot.TargetIsBot = true;
        CHECK(Points(n, { ofBot }) == 45.f);

        // Told of two seconds after it began, while that is still recorded.
        Judge judge(n, 0.f);
        judge.Add(Kill(11900, 1, 9));
        judge.Add(chain);
        auto const both = judge.Take(13400);
        CHECK(both && both->Points == 160.f && both->Why == Reason::Kills && both->Moments.size() == 2);
    }

    {   // A Vanish that makes a big hit miss.
        Moment m = Did(Deed::Vanish, 10000, 1, 5);
        CHECK(Points(n, { m }) == 120.f);
        Moment deadly = Did(Deed::Vanish, 10200, 1, 6);
        deadly.Deadly = true;
        CHECK(Points(n, { deadly }) == 160.f && Points(n, { m, deadly }) == 190.f);
        Play const play = Describe(n, { m, deadly });
        CHECK(play.Why == Reason::Vanish && uint8_t(play.Why) == 13 && play.Value == 2 && play.Target == 6);
        CHECK(Describe(n, { m }).Target == 5 && Describe(n, { m }).Value == 1);
        m.TargetIsBot = true;
        CHECK(Points(n, { m }) == 90.f);
        m.StarIsBot = true;
        CHECK(Points(n, { m }) == 45.f);
        // With the kill that came of it, it is the vanish that is spoken of; two kills are more.
        CHECK(Describe(n, { Did(Deed::Vanish, 10000, 1, 5), Kill(13000, 1, 5) }).Why == Reason::Vanish);
        CHECK(Describe(n, { Did(Deed::Vanish, 10000, 1, 5), Kill(13000, 1, 5), Kill(14000, 1, 6) }).Why == Reason::Kills);
    }

    {   // Outnumbered and nearly dead.
        Moment m = Kill(10000, 1, 9);
        m.StarHealthPct = 12.f;
        m.EnemiesNear = 3;
        m.FriendsNear = 0;
        CHECK(Points(n, { m }) == 100.f + 30.f + 40.f);
        m.EnemiesNear = 9;
        CHECK(Points(n, { m }) == 100.f + 30.f + 60.f);
        m.FriendsNear = 12;
        CHECK(Points(n, { m }) == 130.f);
    }

    {   // Bots: a kill of one is a whole kill, and all a bot does is worth less. The human's play wins.
        Moment m = Kill(10000, 1, 9);
        m.TargetIsBot = true;
        CHECK(Points(n, { m }) == 100.f);
        Moment second = Kill(12000, 1, 8);
        second.TargetIsBot = true;
        CHECK(Points(n, { m, second }) == 250.f);
        m.StarIsBot = true;
        CHECK(Points(n, { m }) == 50.f);

        Judge judge(n, 200.f);
        for (uint32_t i = 0; i < 3; ++i)
        {
            Moment bot = Kill(10000 + i * 1000, 1, 9 - i);
            bot.StarIsBot = true;
            judge.Add(bot);
            Moment human = Kill(10000 + i * 1000, 2, 19 - i);
            human.TargetIsBot = true;
            judge.Add(human);
        }
        auto const play = judge.Take(14000);
        CHECK(play && play->Star == 2 && !play->StarIsBot);

        Judge bots(n, 200.f);
        for (uint32_t i = 0; i < 3; ++i)
        {
            Moment bot = Kill(10000 + i * 1000, 1, 9 - i);
            bot.StarIsBot = true;
            bots.Add(bot);
        }
        auto const best = bots.Take(14000);
        CHECK(best && best->StarIsBot && best->Points == 225.f);
    }

    {   // The capture that wins the match, out of a fight and cut at once; an equal one earlier has to give way.
        Judge judge(n, 200.f);
        Moment kill = Kill(9000, 1, 9);
        kill.EnemiesNear = 2;                                   // one more than there are of them: 120
        Moment m = Did(Deed::Capture, 10000, 1);
        m.EnemiesNear = 4;
        judge.Add(kill);
        judge.Add(m);
        auto const first = judge.Take(12000);
        CHECK(first && first->Why == Reason::Capture && first->Points == 320.f && first->Value == 4 && first->Moments.size() == 2);
        kill.Time = 49000;
        m.Time = 50000;
        m.EnemiesNear = 1;
        kill.Star = m.Star = 2;
        judge.Add(kill);
        judge.Add(m);
        judge.EndMatch(50010, false);
        auto const last = judge.TakeLast(50010);
        CHECK(last && last->Star == 2 && last->Points == 340.f && last->To == 50010 && last->From == 46000);
    }

    {   // Never just an objective, whatever it is, however many enemies are around and even if it wins the match.
        for (Deed const what : { Deed::Capture, Deed::FlagReturn, Deed::BaseTaken, Deed::BaseDefended })
        {
            Moment m = Did(what, 50000, 1);
            m.EnemiesNear = 5;
            CHECK(Points(n, { m }) == 0.f && Points(n, { m, m, m }) == 0.f && Describe(n, { m }).Moments.empty());
            Judge judge(n, 0.f);
            judge.Add(m);
            CHECK(!judge.Take(60000));
            m.Time = 70000;
            judge.Add(m);
            judge.EndMatch(70010, false);
            CHECK(!judge.TakeLast(70010));

            // One plain kill, one cast cut off or some damage next to it: that is all there is to the play then.
            Moment hit = Did(Deed::Damage, 49000, 1, 9);
            hit.Bars = 2.f;
            hit.Amount = 9000;
            for (Moment const& other : { Kill(49000, 1, 9), Did(Deed::Interrupt, 49000, 1, 9), hit })
            {
                m.Time = 52000;
                Play const play = Describe(n, { other, m });
                CHECK(play.Points == Points(n, { other }) && play.Star == 1 && play.Target == 9 && play.Moments.size() == 1);
                CHECK(play.Why == Describe(n, { other }).Why && play.To == 49000 + n.TailMs);
            }

            // With two kills it counts.
            CHECK(Points(n, { Kill(48000, 1, 9), Kill(49000, 1, 8), m }) > 250.f);
            CHECK(Describe(n, { Kill(48000, 1, 9), Kill(49000, 1, 8), m }).Moments.size() == 3);
        }
    }

    {   // A carrier killed somewhere on the way, and the flag brought back: a kill like any other, and two are better. Right
        // before scoring it is a play by itself, and the return is part of it.
        Moment carrier = Kill(10000, 1, 9);
        carrier.TargetCarried = true;
        Moment const back = Did(Deed::FlagReturn, 11500, 1);
        for (float const yards : { -1.f, 41.f, 200.f })
        {
            carrier.CarrierToCapture = yards;
            CHECK(Points(n, { carrier }) == 100.f && Points(n, { carrier, back }) == 100.f);
        }
        carrier.CarrierToCapture = 40.f;
        CHECK(Points(n, { carrier }) == 300.f && Points(n, { carrier, back }) == 360.f);
        CHECK(Describe(n, { carrier }).Why == Reason::StoppedCarrier && Describe(n, { carrier, back }).Why == Reason::StoppedCarrier);
    }

    {   // A flag handed over: nothing much with one enemy near and in good health, a play under pressure or at death's door,
        // and the best of it when the other one scores.
        auto const pass = [](uint32_t time, uint32_t enemies, float health, uint64_t to = 5)
        {
            Moment m = Did(Deed::Handoff, time, 1, to);
            m.EnemiesNear = enemies;
            m.StarHealthPct = health;
            m.HeldMs = 1500;
            return m;
        };
        Moment const scored = Did(Deed::HandoffScored, 53500, 1, 5);
        Moment const death = Did(Deed::Death, 50200, 1);
        CHECK(Points(n, { pass(50000, 1, 90.f) }) == 0.f && Points(n, { pass(50000, 2, 36.f) }) == 0.f);
        CHECK(Points(n, { pass(50000, 3, 90.f) }) == 120.f && Points(n, { pass(50000, 9, 90.f) }) == 140.f);
        CHECK(Points(n, { pass(50000, 1, 35.f) }) == 140.f && Points(n, { pass(50000, 4, 10.f) }) == 200.f);
        CHECK(Points(n, { pass(50000, 1, 90.f), scored }) == 200.f && Points(n, { pass(50000, 4, 10.f), scored }) == 320.f);
        CHECK(Points(n, { scored }) == 0.f);
        // One counts, the best; with a kill the plain one counts as well; dying of it costs nothing, dying of a plain one does.
        CHECK(Points(n, { pass(50000, 3, 90.f), pass(52000, 4, 90.f) }) == 140.f);
        CHECK(Points(n, { Kill(49000, 1, 9), pass(50000, 1, 90.f) }) == 180.f);
        CHECK(Points(n, { pass(50000, 1, 20.f), death }) == 140.f && Points(n, { pass(50000, 1, 90.f), death }) == -100.f);

        Play const alone = Describe(n, { pass(50000, 3, 90.f) });
        CHECK(alone.Why == Reason::Handoff && uint8_t(alone.Why) == 14 && alone.Value == 0 && alone.Target == 5);
        CHECK(alone.From <= 50000 - 1500 - n.LeadMs && alone.To == 50000 + n.TailMs);

        // Told of as it is caught and again as it scores, which may end the match: all of it is seen, from before the drop.
        Judge judge(n, 0.f);
        judge.Add(pass(50000, 2, 30.f));
        judge.Add(death);
        judge.Add(Did(Deed::Capture, 53500, 5));
        judge.Add(scored);
        judge.EndMatch(53500, false);
        auto const play = judge.TakeLast(53500);
        CHECK(play && play->Star == 1 && play->Why == Reason::Handoff && play->Value == 1 && play->Target == 5 && play->Points == 280.f);
        CHECK(play && play->From <= 50000 - 1500 && play->To == 53500);
        CHECK(n.HandoffMs + n.HandoffScoredMs + n.TailMs <= n.LongestMs + 500);

        // Of the objectives' rule: one that is not worth much is not seen with a plain kill's worth of damage either.
        Moment hit = Did(Deed::Damage, 49000, 1, 9);
        hit.Bars = 2.f;
        CHECK(Describe(n, { hit, pass(50000, 1, 90.f) }).Moments.size() == 1);
    }

    {   // Two bots killed earlier stay the play when a walk home wins the match. Without them there is none.
        for (bool const fought : { true, false })
        {
            Judge judge(n, 0.f);
            for (uint32_t i = 0; fought && i < 2; ++i)
            {
                Moment kill = Kill(10000 + i * 2000, 1, 9 - i);
                kill.TargetIsBot = true;
                judge.Add(kill);
            }
            auto const fight = judge.Take(20000);
            CHECK(fight.has_value() == fought && (!fight || fight->Points == 250.f));
            judge.Add(Did(Deed::Capture, 50000, 1));
            judge.EndMatch(50010, false);
            auto const last = judge.TakeLast(50010);
            CHECK(!last);
        }
    }

    {   // An arena: the last kill counts for more there, not in a battleground that ran out of time.
        for (bool const arena : { true, false })
        {
            Judge judge(n, 200.f * n.ArenaMinScore);
            judge.Add(Kill(9000, 5, 6));
            judge.Add(Kill(90000, 1, 2));
            judge.EndMatch(90001, arena);
            auto const play = judge.TakeLast(90001);
            CHECK(play.has_value() == arena);
            CHECK(!play || (play->Why == Reason::LastBlow && play->Star == 1 && play->Points == 140.f));
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------

struct Out
{
    PlayClip::Bytes data;
    template<typename T> Out& operator<<(T value)
    {
        uint8_t raw[sizeof(T)];
        std::memcpy(raw, &value, sizeof(T));
        data.insert(data.end(), raw, raw + sizeof(T));
        return *this;
    }
    Out& Packed(uint64_t guid)
    {
        size_t const at = data.size();
        data.push_back(0);
        for (int i = 0; i < 8; ++i)
            if (uint8_t const byte = uint8_t(guid >> (8 * i)))
            {
                data[at] |= uint8_t(1 << i);
                data.push_back(byte);
            }
        return *this;
    }
};

struct In
{
    uint8_t const* at;
    uint8_t const* end;
    template<typename T> T Get()
    {
        T value{};
        if (end - at < ptrdiff_t(sizeof(T)))
        {
            CHECK(!"read past the end");
            at = end;
            return value;
        }
        std::memcpy(&value, at, sizeof(T));
        at += sizeof(T);
        return value;
    }
    uint64_t Packed()
    {
        uint8_t const mask = Get<uint8_t>();
        uint64_t guid = 0;
        for (int i = 0; i < 8; ++i)
            if (mask & (1 << i))
                guid |= uint64_t(Get<uint8_t>()) << (8 * i);
        return guid;
    }
    std::string Text()
    {
        std::string text;
        while (char const c = Get<char>())
            text += c;
        return text;
    }
    bool Done() const { return at == end; }
};

static constexpr uint64_t Star = 0x1234, Victim = 0x2345, Far = 0x3456, Stranger = 0x4567;
static constexpr uint64_t Pet = 0xF140000777000123ull, Totem = 0xF130000BBB000456ull, Area = 0xF100000CCC000789ull;

static PlayClip::Bytes Movement(uint32_t flags, float x, float y, float z, bool speeds = true)
{
    Out out;
    out << flags << uint16_t(0) << uint32_t(777000) << x << y << z << 1.5f << uint32_t(0);
    if (speeds)
        for (int i = 0; i < 9; ++i)
            out << float(i);
    return out.data;
}

static PlayClip::Actor Stand(uint64_t guid, uint8_t type, uint32_t time, float x)
{
    PlayClip::Actor actor;
    actor.Guid = guid;
    actor.Time = time;
    actor.Type = type;
    actor.Movement = Movement(0, x, 100.f, 50.f);
    actor.Fields = { { uint16_t(0), uint32_t(guid) }, { uint16_t(1), uint32_t(guid >> 32) }, { uint16_t(2), type == 4 ? 25u : 9u },
        { uint16_t(0x18), 5000u } };
    return actor;
}

static std::unordered_map<uint64_t, PlayClip::Person> const People = {
    { Star, { "Aldwin", 1, 0, 1, false } }, { Victim, { "Berta", 5, 1, 9, true } }, { Far, { "Corvin", 3, 0, 5, false } } };

static std::deque<PlayClip::Page> Recording()
{
    using namespace PlayClip;

    std::deque<Page> pages;
    for (uint32_t second = 0; second < 12; ++second)
    {
        Page page;
        page.Time = 100000 + second * 1000;
        page.Actors = { Stand(Star, 4, page.Time, 10.f + float(second)), Stand(Victim, 4, page.Time, 20.f), Stand(Far, 4, page.Time, 900.f) };
        page.Actors[1].Fields.insert(page.Actors[1].Fields.begin() + 3, { { uint16_t(0x12), uint32_t(Star) }, { uint16_t(0x13), 0u } });
        Out auras;
        auras << uint8_t(0) << uint32_t(1126) << uint8_t(0x08) << uint8_t(60) << uint8_t(0);
        auras << uint8_t(1) << uint32_t(589) << uint8_t(0x20) << uint8_t(60) << uint8_t(0);
        auras.Packed(Star) << uint32_t(18000) << uint32_t(9000);
        page.Actors[1].Auras = auras.data;
        Out step;
        step.Packed(Star);
        step.data.insert(step.data.end(), 0, 0);
        Bytes const move = Movement(1, 10.f + float(second), 100.f, 50.f, false);
        step.data.insert(step.data.end(), move.begin(), move.end());
        page.Add(page.Time + 500, 0x0EE, Star, step.data.data(), step.data.size());
        pages.push_back(std::move(page));
    }
    return pages;
}

static PlayClip::Request Wanted()
{
    PlayClip::Request request;
    request.From = 104500;
    request.To = 110000;
    request.Star = Star;
    request.Target = Victim;
    request.Reason = 1;
    request.Value = 2;
    request.Keys = { { 108000, Victim } };
    return request;
}

static bool Holds(std::vector<uint8_t> const& data, uint64_t guid)
{
    // The lower half of a GUID as it would stand in a field, packed or raw.
    uint8_t raw[4];
    std::memcpy(raw, &guid, 4);
    for (size_t i = 0; i + 4 <= data.size(); ++i)
        if (!std::memcmp(data.data() + i, raw, 4))
            return true;
    return false;
}


// Reads a create block's unit movement and returns its flags.
static uint32_t ReadMovement(In& in, float& x)
{
    uint32_t const flags = in.Get<uint32_t>();
    in.Get<uint16_t>();
    in.Get<uint32_t>();
    x = in.Get<float>();
    in.at += 3 * 4;
    in.Get<uint32_t>();
    return flags;
}

static std::vector<std::pair<uint16_t, uint32_t>> ReadFields(In& in)
{
    std::vector<uint32_t> mask(in.Get<uint8_t>());
    for (uint32_t& bits : mask)
        bits = in.Get<uint32_t>();
    std::vector<std::pair<uint16_t, uint32_t>> fields;
    for (size_t i = 0; i < mask.size() * 32; ++i)
        if (mask[i / 32] & (1u << (i % 32)))
            fields.emplace_back(uint16_t(i), in.Get<uint32_t>());
    return fields;
}

static uint32_t FieldOf(std::vector<std::pair<uint16_t, uint32_t>> const& fields, uint16_t index)
{
    for (auto const& field : fields)
        if (field.first == index)
            return field.second;
    return 0xDEADBEEF;
}

static In Body(PlayOfTheGameClip const& clip, PlayOfTheGameClip::Packet const& packet)
{
    return { clip.m_data.data() + packet.m_offset, clip.m_data.data() + packet.m_offset + packet.m_size };
}

// A match as busy as it gets: so many a side, each with a pet or totem for every other of them, all around one flag. The
// amounts are what the packets of a battleground come to: twelve things a second from each of them, a dozen auras.
static std::deque<PlayClip::Page> Match(uint32_t aSide)
{
    using namespace PlayClip;

    std::mt19937 random(4711);
    uint32_t const players = aSide * 2, everybody = players * 3 / 2;
    auto const guidOf = [&](uint32_t i) { return i < players ? 0x10000ull + i * 7 : 0xF130000ABC000000ull + i; };
    std::deque<Page> pages;
    for (uint32_t second = 0; second < 13; ++second)
    {
        Page page;
        page.Time = 500000 + second * 1000;
        for (uint32_t i = 0; i < everybody; ++i)
        {
            Actor actor = Stand(guidOf(i), i < players ? 4 : 3, page.Time, float(i % 40));
            for (uint16_t field = 0x19; field < (i < players ? 0x115 : 0x60); field += 3)
                actor.Fields.emplace_back(field, random());
            Out auras;
            for (uint8_t slot = 0; slot < 12; ++slot)
                auras << slot << uint32_t(random() % 50000) << uint8_t(0x28) << uint8_t(60) << uint8_t(1) << uint32_t(30000) << uint32_t(random() % 30000);
            actor.Auras = auras.data;
            page.Actors.push_back(std::move(actor));
        }
        for (uint32_t n = 0; n < everybody * 12; ++n)
        {
            uint64_t const who = guidOf(random() % everybody), whom = guidOf(random() % everybody);
            uint32_t const time = page.Time + n * 1000 / (everybody * 12);
            Out body;
            uint16_t opcode = 0x0EE;
            switch (n % 12)
            {
                case 0: case 1: case 2: case 3:
                {
                    body.Packed(who);
                    Bytes const move = Movement(1, float(random() % 4000) / 100.f, float(random() % 4000) / 100.f, 50.f, false);
                    body.data.insert(body.data.end(), move.begin(), move.end());
                    break;
                }
                case 4: case 5:
                    opcode = n % 12 == 4 ? OP_SPELL_START : OP_SPELL_GO;
                    body.Packed(who).Packed(who) << uint8_t(0) << uint32_t(random() % 50000) << uint32_t(0x100) << time;
                    if (opcode == OP_SPELL_GO)
                        body << uint8_t(1) << whom << uint8_t(0);
                    body << uint32_t(2);
                    body.Packed(whom);
                    break;
                case 6:
                    opcode = OP_ATTACKER_STATE_UPDATE;
                    body << uint32_t(2);
                    body.Packed(who).Packed(whom);
                    for (int i = 0; i < 9; ++i)
                        body << uint32_t(random() % 900);
                    break;
                case 7: case 8:
                    opcode = OP_AURA_UPDATE;
                    body.Packed(who) << uint8_t(random() % 12) << uint32_t(random() % 50000) << uint8_t(0x28) << uint8_t(60) << uint8_t(1) << uint32_t(30000) << uint32_t(30000);
                    break;
                default:
                    opcode = OP_VALUES;
                    body << uint16_t(0x12) << uint32_t(whom) << uint16_t(0x13) << uint32_t(whom >> 32) << uint16_t(0x18) << uint32_t(random() % 9000);
                    break;
            }
            page.Add(time, opcode, who, body.data.data(), body.data.size());
        }
        pages.push_back(std::move(page));
    }
    return pages;
}

static PlayClip::Request MatchPlay()
{
    PlayClip::Request request;
    request.From = 504200;
    request.To = 512200;
    request.Star = 0x10000;
    request.Target = 0x10007;
    request.Reason = 1;
    request.Value = 3;
    request.Keys = { { 507000, 0x10007 }, { 509000, 0x1000E }, { 511000, 0x10015 } };
    return request;
}

// How long the server's own code takes, in an optimised build: for the numbers only, nothing here fails. The middle one of
// many tries, as this PC has other things to do.
// Who takes over from whom, as the recorder sees it: ten times a second.
static void TestChains()
{
    Numbers const n;
    struct Aura { uint64_t Holder; uint32_t Spell; uint32_t From; uint32_t To; };
    // Spells of the same ten are the same one.
    auto const same = [](uint32_t spell, uint32_t other) { return spell / 10 == other / 10; };
    auto const links = [&](std::vector<Aura> const& auras, std::vector<uint32_t>* told = nullptr)
    {
        Chains chains(n, same);
        std::vector<Chains::Link> all;
        for (uint32_t now = 0; now <= 40000; now += 100)
        {
            for (Aura const& aura : auras)
                if (now >= aura.From && now < aura.To)
                    chains.Note(aura.Holder, 9, aura.Spell, now);
            for (Chains::Link const& link : chains.Take(now))
            {
                all.push_back(link);
                if (told)
                    told->push_back(now);
            }
        }
        return all;
    };

    // Somebody else's stun in the last seconds of a sheep, told of once, when it has held for two seconds.
    std::vector<uint32_t> told;
    auto const stun = links({ { 1, 10, 1000, 9000 }, { 2, 20, 8000, 14000 } }, &told);
    CHECK(stun.size() == 1 && stun[0].Holder == 2 && stun[0].Held == 9 && stun[0].Time == 8000 && told[0] == 10000);
    // One's own is as good, and so is one just after the other is over, or from the very moment of five seconds on.
    CHECK(links({ { 1, 10, 1000, 9000 }, { 1, 20, 8000, 14000 } }).size() == 1);
    CHECK(links({ { 1, 10, 1000, 9000 }, { 2, 20, 9300, 14000 } }).size() == 1);
    CHECK(links({ { 1, 10, 1000, 9000 }, { 2, 20, 6000, 14000 } }).size() == 1);
    // Not before that, not when they were free for a while, not by itself, not when it is gone at once.
    CHECK(links({ { 1, 10, 1000, 9000 }, { 2, 20, 5900, 14000 } }).empty());
    CHECK(links({ { 1, 10, 1000, 9000 }, { 2, 20, 9700, 15000 } }).empty());
    CHECK(links({ { 1, 10, 1000, 30000 } }).empty());
    CHECK(links({ { 1, 10, 1000, 9000 }, { 2, 20, 8000, 9500 } }).empty());
    // The same again, in another rank or by somebody else, is no different one.
    CHECK(links({ { 1, 10, 1000, 9000 }, { 1, 10, 9200, 15000 } }).empty());
    CHECK(links({ { 1, 10, 1000, 9000 }, { 2, 11, 8000, 15000 } }).empty());
    // Three in a row: the five seconds are of all before it; both take over when both come late enough.
    CHECK(links({ { 1, 10, 1000, 4000 }, { 2, 20, 3900, 8000 }, { 3, 30, 7900, 12000 } }).size() == 1);
    CHECK(links({ { 1, 10, 1000, 8000 }, { 2, 20, 7900, 12000 }, { 3, 30, 11900, 16000 } }).size() == 2);

    // Somebody else's captivity is their own, and nothing is left after Clear.
    Chains chains(n, same);
    for (uint32_t now = 0; now <= 8000; now += 100)
    {
        chains.Note(1, 9, 10, now);
        if (now >= 5500)
            chains.Note(2, 8, 20, now);
        CHECK(chains.Take(now).empty());
    }
    chains.Clear();
    for (uint32_t now = 8100; now <= 12000; now += 100)
    {
        chains.Note(2, 9, 20, now);
        CHECK(chains.Take(now).empty());
    }
}

static void Cost()
{
    using Clock = std::chrono::steady_clock;
    auto const ms = [](Clock::time_point since) { return std::chrono::duration<double, std::milli>(Clock::now() - since).count(); };
    auto const middle = [](std::vector<double> times)
    {
        std::sort(times.begin(), times.end());
        return times[times.size() / 2];
    };

    for (uint32_t const aSide : { 3u, 15u, 40u })
    {
        std::deque<PlayClip::Page> pages = Match(aSide);
        size_t memory = 0, events = 0, bytes = 0;
        for (PlayClip::Page const& page : pages)
        {
            events += page.Events.size();
            bytes += page.Data.size();
            memory += page.Data.capacity() + page.Events.capacity() * sizeof(PlayClip::Event);
            for (PlayClip::Actor const& actor : page.Actors)
                memory += sizeof(actor) + actor.Movement.capacity() + actor.Fields.capacity() * 8 + actor.Auras.capacity();
        }

        std::vector<double> write, cut, pack, packMost;
        PlayClip::Bytes clip;
        size_t sent = 0, pieces = 0;
        for (int round = 0; round < 40; ++round)
        {
            // Written down again into pages that have been used before, as the recorder does it.
            PlayClip::Page page = pages[size_t(round) % pages.size()];
            PlayClip::Page const from = page;
            page.Events.clear();
            page.Data.clear();
            auto began = Clock::now();
            for (PlayClip::Event const& event : from.Events)
                page.Add(event.Time, event.Opcode, event.Source, from.Data.data() + event.Offset, event.Size);
            write.push_back(ms(began));

            began = Clock::now();
            clip = PlayClip::Cut(pages, {}, MatchPlay(), 5);
            cut.push_back(ms(began));

            PlayClip::Packer packer(clip, 5);
            double all = 0, most = 0;
            while (!packer.Done())
            {
                began = Clock::now();
                packer.Next(64 * 1024);
                double const took = ms(began);
                all += took;
                most = std::max(most, took);
            }
            pack.push_back(all);
            packMost.push_back(most);
            sent = packer.Sent();
            pieces = packer.Count();
        }

        PlayOfTheGameClip read;
        read.Read(clip);
        std::printf("%u against %u: %zu packets and %zu KB a second, %zu KB for %zu pages; writing down a second %.3f ms; cutting %.2f ms; "
            "clip of %zu stand-ins %zu KB, sent as %zu KB in %zu pieces; packing %.2f ms, %.2f at once\n", aSide, aSide, events / pages.size(),
            bytes / pages.size() / 1024, memory / 1024, pages.size(), middle(write), middle(cut), read.m_actors.size(), clip.size() / 1024, sent / 1024,
            pieces, middle(pack), middle(packMost));
    }
}

static Moment Effort(Deed what, uint32_t time, uint64_t star, uint64_t target, float bars)
{
    Moment m = Did(what, time, star, target);
    m.Bars = bars;
    m.Amount = uint32_t(bars * 4000.f);
    return m;
}

static bool Near(float a, float b) { return std::fabs(a - b) < 0.01f; }

// Damage, healing and deaths, and that there is always a play.
static void TestEffort()
{
    Numbers const n;

    {   // Nothing but a scratch: it is the play, and says how much it was.
        Judge judge(n, 0.f);
        CHECK(!judge.TakeLast(5000));
        judge.Add(Effort(Deed::Damage, 10000, 1, 9, 0.1f));
        judge.Add(Effort(Deed::Damage, 11000, 1, 8, 0.3f));
        CHECK(!judge.Take(12000));
        auto const play = judge.Take(12500);
        CHECK(play && play->Star == 1 && play->Why == Reason::Damage && play->Value == 1600 && play->Target == 8 && Near(play->Points, 10.f));
        CHECK(play && play->From == 7000 && play->To == 12500);
        judge.Add(Effort(Deed::Damage, 20000, 2, 9, 0.2f));
        CHECK(!judge.Take(30000));                      // less than that
        judge.Add(Effort(Deed::Healing, 40000, 3, 4, 0.7f));
        auto const heal = judge.Take(41500);
        CHECK(heal && heal->Star == 3 && heal->Why == Reason::Healing && heal->Value == 2800 && heal->Target == 4);
        judge.Add(Kill(50000, 2, 9));
        auto const kill = judge.Take(51500);
        CHECK(kill && kill->Why == Reason::Kills && kill->Points == 100.f);
        CHECK(!judge.TakeLast(60000));
    }

    {   // A bot's is one as well when nobody else did anything, and any person's as good is better.
        Judge judge(n, 0.f);
        Moment m = Effort(Deed::Damage, 10000, 1, 9, 1.f);
        m.StarIsBot = m.TargetIsBot = true;
        judge.Add(m);
        auto const play = judge.TakeLast(10500);
        CHECK(play && play->StarIsBot && Near(play->Points, n.Damage * n.BotVictim * n.BotStar) && play->To == 10500);
    }

    {   // It lifts a kill and does not name it, however much it is, and has its limit.
        std::vector<Moment> row = { Effort(Deed::Damage, 10000, 1, 9, 2.f), Kill(10500, 1, 9) };
        CHECK(Near(Points(n, row), 150.f) && Describe(n, row).Why == Reason::Kills && Describe(n, row).Target == 9);
        row.insert(row.begin(), Effort(Deed::Damage, 9000, 1, 8, 20.f));
        row.insert(row.begin(), Effort(Deed::Healing, 8900, 1, 1, 20.f));
        CHECK(Near(Points(n, row), 100.f + 2.f * n.EffortMost) && Describe(n, row).Why == Reason::Kills && Describe(n, row).Value == 1);
        Moment const base = Did(Deed::BaseTaken, 9500, 2);
        std::vector<Moment> const taken = { Effort(Deed::Damage, 9000, 2, 8, 20.f), base };
        CHECK(Describe(n, taken).Why == Reason::Damage && Describe(n, taken).Moments.size() == 1);
    }

    {   // Dying in it costs as much as a kill gives, and nobody sees it.
        Judge judge(n, 0.f);
        judge.Add(Kill(10000, 1, 9));
        judge.Add(Kill(12000, 1, 8));
        judge.Add(Did(Deed::Death, 13000, 1));
        judge.Add(Kill(12000, 2, 7));
        judge.Add(Effort(Deed::Damage, 12500, 2, 6, 3.f));
        auto const play = judge.Take(14500);
        CHECK(play && play->Star == 2 && Near(play->Points, 175.f));    // 250 - 100 = 150 is less
        CHECK(!judge.TakeLast(20000));
        auto const died = Describe(n, { Kill(10000, 1, 9), Kill(12000, 1, 8), Did(Deed::Death, 13000, 1) });
        CHECK(Near(died.Points, 150.f) && died.To == 12000 + n.TailMs && died.Value == 2);
    }

    {   // One for one is nothing. What came before is still what it was, and dying after a play is no part of it.
        Judge judge(n, 0.f);
        judge.Add(Effort(Deed::Damage, 2000, 1, 9, 1.f));
        judge.Add(Kill(10000, 1, 9));
        judge.Add(Did(Deed::Death, 10200, 1));
        CHECK(!judge.TakeLast(30000));
        judge.Add(Kill(40000, 1, 9));
        CHECK(judge.Take(41500));
        judge.Add(Did(Deed::Death, 41600, 1));
        CHECK(!judge.TakeLast(60000));
        judge.Add(Did(Deed::Death, 70000, 5));          // somebody who never did a thing
        CHECK(!judge.TakeLast(80000));
    }

    {   // A better part of the same fight counts once the death has spoilt the rest: the first kill is out of its reach.
        Judge judge(n, 0.f);
        judge.Add(Kill(10000, 1, 9));
        judge.Add(Kill(15500, 1, 8));
        judge.Add(Kill(18000, 1, 7));
        judge.Add(Did(Deed::Death, 18500, 1));
        auto const play = judge.Take(19500);
        CHECK(play && Near(play->Points, 250.f) && play->Moments.front().Time == 10000 && play->Moments.size() == 2);
        CHECK(!judge.TakeLast(40000));
    }

    {   // Forty players at it for ten minutes: always one play, and the best there was.
        std::mt19937 random(7);
        Judge judge(n, 0.f);
        float most = 0.f;
        uint32_t taken = 0;
        for (uint32_t now = 1000; now < 600000; now += 1000)
        {
            for (uint64_t star = 1; star <= 40; ++star)
            {
                if (random() % 3)
                    judge.Add(Effort(random() % 4 ? Deed::Damage : Deed::Healing, now, star, 100 + random() % 9, float(random() % 100) / 150.f));
                if (!(random() % 90))
                    judge.Add(Kill(now, star, 100 + random() % 9));
                if (!(random() % 90))
                    judge.Add(Did(Deed::Death, now, star));
            }
            if (auto const play = judge.Take(now))
            {
                CHECK(play->Points >= most && play->To <= now && play->To - play->From <= n.LongestMs);
                most = play->Points;
                ++taken;
            }
        }
        CHECK(taken && taken < 40 && most > 200.f && judge.Best() == most);
        std::printf("a crowded match: %u plays cut, the best with %.0f points\n", taken, double(most));
    }
}

static void TestClip()
{
    auto pages = Recording();

    // What else happens in the page that begins at 107 s: a pet comes, swings, is gone; a spell's area; values.
    PlayClip::Page& page = pages[7];
    page.Events.clear();
    page.Data.clear();
    PlayClip::Actor pet = Stand(Pet, 3, 107200, 15.f);
    PlayClip::Actor area;
    area.Guid = Area;
    area.Time = 107300;
    area.Type = 6;
    Out where;
    where << 12.f << 100.f << 50.f << 0.f;
    area.Movement = where.data;
    area.Fields = { { uint16_t(0), uint32_t(Area & 0xFFFFFFFF) }, { uint16_t(1), uint32_t(Area >> 32) }, { uint16_t(2), 65u }, { uint16_t(6), uint32_t(Star) },
        { uint16_t(7), 0u }, { uint16_t(9), 42208u } };
    // Walking somewhere, to face the victim there.
    PlayClip::Actor totem = Stand(Totem, 3, 107300, 14.f);
    totem.Movement = Movement(0x08000000, 14.f, 100.f, 50.f);
    Out way;
    way << uint32_t(0x00020000);
    totem.FacingTarget = uint32_t(totem.Movement.size() + way.data.size());
    way << Victim << uint32_t(1) << uint32_t(2);
    totem.Movement.insert(totem.Movement.end(), way.data.begin(), way.data.end());
    page.Actors.push_back(pet);
    page.Actors.push_back(area);
    page.Actors.push_back(totem);

    auto const add = [&](uint32_t time, uint16_t opcode, uint64_t source, Out const& out) { page.Add(time, opcode, source, out.data.data(), out.data.size()); };
    Out swing;
    swing << uint32_t(2);
    swing.Packed(Pet).Packed(Victim) << uint32_t(100) << uint32_t(7) << uint8_t(1);
    add(107100, 0x14A, Pet, swing);                                     // before the pet is known: left out
    add(107250, 0x14A, Pet, swing);
    Out go;
    go.Packed(Star).Packed(Star) << uint8_t(3) << uint32_t(133) << uint32_t(0x100) << uint32_t(107300);
    go << uint8_t(3) << Victim << Stranger << Pet << uint8_t(2) << Stranger << uint8_t(11) << uint8_t(2) << Victim << uint8_t(3);
    go << uint32_t(0x2 | 0x40);
    go.Packed(Victim).Packed(0) << 1.f << 2.f << 3.f << uint8_t(77);
    add(107300, 0x132, Star, go);
    Out strange;
    strange.Packed(Stranger).Packed(Stranger) << uint8_t(3) << uint32_t(133) << uint32_t(0) << uint32_t(0) << uint32_t(0);
    add(107310, 0x131, Stranger, strange);
    Out values;
    values << uint16_t(0x12) << uint32_t(Stranger) << uint16_t(0x13) << uint32_t(0) << uint16_t(0x18) << uint32_t(0);
    add(107400, 0, Victim, values);
    Out ride;                                                           // on a vehicle, falling: the vehicle goes, the rest stays
    ride.Packed(Star) << uint32_t(0x200 | 0x1000) << uint16_t(0x400) << uint32_t(107450) << 11.f << 101.f << 51.f << 2.f;
    ride.Packed(Stranger) << 1.f << 2.f << 3.f << 4.f << uint32_t(5) << int8_t(1) << uint32_t(6);
    ride << uint32_t(99) << 7.f << 8.f << 9.f << 10.f;
    add(107450, 0x0C9, Star, ride);
    Out walk;
    walk.Packed(Totem) << uint8_t(0) << 1.f << 2.f << 3.f << uint32_t(12) << uint8_t(3) << Star << uint32_t(0) << uint32_t(500) << uint32_t(1) << 4.f << 5.f << 6.f;
    add(107500, 0x0DD, Totem, walk);
    Out start;
    start << Star << Victim;
    add(107510, 0x143, Star, start);
    Out aura;
    aura.Packed(Victim) << uint8_t(2) << uint32_t(118) << uint8_t(0) << uint8_t(60) << uint8_t(1);
    aura.Packed(Stranger) << uint8_t(3) << uint32_t(0);
    add(107520, 0x496, Victim, aura);
    Out shorter = go;
    shorter.data.resize(20);
    add(107530, 0x132, Star, shorter);
    add(107600, 1, Pet, Out());
    add(107700, 0x14A, Pet, swing);
    add(107750, 1, Area, Out());

    PlayClip::Bytes const raw = PlayClip::Cut(pages, People, Wanted(), 0x12345);
    CHECK(!raw.empty());
    PlayOfTheGameClip clip;
    CHECK(clip.Read(raw));
    CHECK((std::set<uint64_t>(clip.m_creatures.begin(), clip.m_creatures.end()) == std::set<uint64_t>{ Pet, Totem }));
    // Apart from that list, nobody goes by their real GUID.
    for (uint64_t const guid : { Star, Victim, Far, Stranger, Pet, Totem, Area })
        CHECK(!Holds({ clip.m_data.begin() + clip.m_packets.front().m_offset, clip.m_data.end() }, guid));
    CHECK(clip.m_starName == "Aldwin" && clip.m_targetName == "Berta" && clip.m_class == 1 && clip.m_race == 1 && !clip.m_bot);
    CHECK(clip.m_reason == 1 && clip.m_value == 2 && clip.m_from == 500 && clip.m_to == 6000);
    CHECK(clip.m_place[0] == 14.f && clip.m_place[1] == 100.f && clip.m_place[2] == 50.f);
    CHECK(clip.m_actors.size() == 5);                                   // the far one stays out
    CHECK(std::set<uint64_t>(clip.m_actors.begin(), clip.m_actors.end()).size() == clip.m_actors.size());

    uint64_t const star = clip.m_star;
    CHECK((star >> 32) == 0 && (star >> 28) == 0xF);
    CHECK(clip.m_keys.size() == 1 && clip.m_keys[0].first == 4000);
    uint64_t const victim = clip.m_keys[0].second;
    uint64_t const petAlias = [&] { for (uint64_t const a : clip.m_actors) if ((a >> 48) == 0xF140) return a; return uint64_t(0); }();
    uint64_t const areaAlias = [&] { for (uint64_t const a : clip.m_actors) if ((a >> 48) == 0xF100) return a; return uint64_t(0); }();
    uint64_t const totemAlias = [&] { for (uint64_t const a : clip.m_actors) if ((a >> 24) == 0xF130000BBBull) return a; return uint64_t(0); }();
    CHECK(petAlias && areaAlias && totemAlias && victim && victim != star);

    std::set<uint64_t> created;
    std::map<uint16_t, int> seen;
    int beats = 0;
    for (PlayOfTheGameClip::Packet const& packet : clip.m_packets)
    {
        In in = Body(clip, packet);
        ++seen[packet.m_opcode];
        switch (packet.m_opcode)
        {
            case 0x051:
            {
                uint64_t const who = in.Packed();
                CHECK(!created.count(who));
                CHECK(in.Get<uint8_t>() == 0);
                CHECK(in.Text() == (who == star ? "Aldwin" : "Berta"));
                CHECK(in.Text().empty());
                CHECK(in.Get<uint8_t>() == (who == star ? 1 : 5));
                CHECK(in.Get<uint8_t>() == (who == star ? 0 : 1));
                CHECK(in.Get<uint8_t>() == (who == star ? 1 : 9));
                CHECK(in.Get<uint8_t>() == 0);
                CHECK(in.Done());
                break;
            }
            case 0x0A9:
            {
                CHECK(in.Get<uint32_t>() == 1);
                uint8_t const kind = in.Get<uint8_t>();
                uint64_t const who = in.Packed();
                if (kind == 2)
                {
                    CHECK(created.insert(who).second);
                    uint8_t const type = in.Get<uint8_t>();
                    uint16_t const flags = in.Get<uint16_t>();
                    if (type == 6)
                    {
                        CHECK(who == areaAlias && flags == 0x40 && packet.m_time == 3300);
                        CHECK(in.Get<float>() == 12.f);
                        in.at += 12;
                    }
                    else
                    {
                        CHECK(flags == 0x20);
                        float x = 0.f;
                        uint32_t const move = ReadMovement(in, x);
                        in.at += 9 * 4;
                        if (who == star)
                            CHECK(x == 14.f && packet.m_time == 0 && type == 4);
                        if (move & 0x08000000)
                        {
                            CHECK(who == totemAlias);
                            CHECK(in.Get<uint32_t>() == 0x00020000);
                            CHECK(in.Get<uint64_t>() == victim);
                            in.at += 8;
                        }
                    }
                    auto const fields = ReadFields(in);
                    CHECK(FieldOf(fields, 0) == uint32_t(who) && FieldOf(fields, 1) == uint32_t(who >> 32));
                    if (who == victim)
                        CHECK(FieldOf(fields, 0x12) == uint32_t(star) && FieldOf(fields, 0x18) == 5000);
                    if (who == areaAlias)
                        CHECK(FieldOf(fields, 6) == uint32_t(star) && FieldOf(fields, 9) == 42208);
                }
                else
                {
                    CHECK(kind == 0 && who == victim && created.count(who) && packet.m_time == 3400);
                    auto const fields = ReadFields(in);
                    CHECK(fields.size() == 3 && FieldOf(fields, 0x12) == 0 && FieldOf(fields, 0x18) == 0);
                }
                CHECK(in.Done());
                break;
            }
            case 0x495:
                CHECK(in.Packed() == victim);
                in.at += 1 + 4 + 3;
                CHECK(in.Get<uint8_t>() == 1 && in.Get<uint32_t>() == 589);
                in.at += 3;
                CHECK(in.Packed() == star && in.Get<uint32_t>() == 18000 && in.Get<uint32_t>() == 9000 && in.Done());
                break;
            case 0x496:
                CHECK(in.Packed() == victim && in.Get<uint8_t>() == 2 && in.Get<uint32_t>() == 118);
                in.at += 3;
                CHECK(in.Packed() == 0 && in.Get<uint8_t>() == 3 && in.Get<uint32_t>() == 0 && in.Done());
                break;
            case 0x14A:
                CHECK(packet.m_time == 3250 && in.Get<uint32_t>() == 2 && in.Packed() == petAlias && in.Packed() == victim);
                CHECK(in.Get<uint32_t>() == 100 && in.Get<uint32_t>() == 7 && in.Get<uint8_t>() == 1 && in.Done());
                break;
            case 0x132:
                CHECK(in.Packed() == star && in.Packed() == star && in.Get<uint8_t>() == 3 && in.Get<uint32_t>() == 133);
                in.at += 8;
                CHECK(in.Get<uint8_t>() == 2 && in.Get<uint64_t>() == victim && in.Get<uint64_t>() == petAlias);
                CHECK(in.Get<uint8_t>() == 1 && in.Get<uint64_t>() == victim && in.Get<uint8_t>() == 3);
                CHECK(in.Get<uint32_t>() == 0x42 && in.Packed() == victim && in.Packed() == 0);
                CHECK(in.Get<float>() == 1.f && in.Get<float>() == 2.f && in.Get<float>() == 3.f && in.Get<uint8_t>() == 77 && in.Done());
                break;
            case 0x0C9:
                CHECK(in.Packed() == star && in.Get<uint32_t>() == 0x1000 && in.Get<uint16_t>() == 0x400 && in.Get<uint32_t>() == 107450);
                CHECK(in.Get<float>() == 11.f && in.Get<float>() == 101.f && in.Get<float>() == 51.f && in.Get<float>() == 2.f);
                CHECK(in.Get<uint32_t>() == 99 && in.Get<float>() == 7.f && in.Get<float>() == 8.f && in.Get<float>() == 9.f && in.Get<float>() == 10.f && in.Done());
                break;
            case 0x0DD:
                CHECK(in.Packed() == totemAlias);
                in.at += 1 + 12 + 4;
                CHECK(in.Get<uint8_t>() == 3 && in.Get<uint64_t>() == star);
                CHECK(in.end - in.at == 24);
                break;
            case 0x143:
                CHECK(in.Get<uint64_t>() == star && in.Get<uint64_t>() == victim && in.Done());
                break;
            case 0x0AA:
            {
                uint64_t const who = in.Get<uint64_t>();
                CHECK((who == petAlias && packet.m_time == 3600) || (who == areaAlias && packet.m_time == 3750));
                CHECK(in.Get<uint8_t>() == 0 && in.Done());
                break;
            }
            case 0x0EE:
                ++beats;
                CHECK(in.Packed() == star);
                break;
            default:
                CHECK(!"a packet nobody recorded");
        }
    }
    CHECK(created.size() == 5 && beats == 5);
    CHECK(seen[0x051] == 2 && seen[0x0AA] == 2 && seen[0x14A] == 1 && seen[0x132] == 1 && seen[0x131] == 0 && seen[0x0A9] == 6 && seen[0x495] == 1);

    // Another clip of the same seconds has other stand-ins.
    PlayOfTheGameClip again;
    CHECK(again.Read(PlayClip::Cut(pages, People, Wanted(), 0x12346)));
    for (uint64_t const actor : again.m_actors)
        CHECK(std::find(clip.m_actors.begin(), clip.m_actors.end(), actor) == clip.m_actors.end());

    // Someone else's star, seconds that are not there, a star who is not.
    PlayClip::Request request = Wanted();
    request.Star = Stranger;
    CHECK(PlayClip::Cut(pages, People, request, 1).empty());
    request = Wanted();
    request.From = 50000;
    request.To = 90000;
    CHECK(PlayClip::Cut(pages, People, request, 1).empty());
    CHECK(PlayClip::Cut({}, People, Wanted(), 1).empty());

    // From before the oldest page: from there on.
    request = Wanted();
    request.From = 90000;
    request.To = 103000;
    CHECK(clip.Read(PlayClip::Cut(pages, People, request, 1)) && clip.m_from == 0 && clip.m_to == 3000);

    // Too large: the star and those it is about stay.
    request = Wanted();
    request.Yards = 2000.f;
    request.BytesMost = 1;
    CHECK(clip.Read(PlayClip::Cut(pages, People, request, 1)) && clip.m_actors.size() == 2);
    CHECK(clip.m_starName == "Aldwin" && clip.m_keys[0].second != 0);

    // The client handles what the server writes down and the three packets it makes, and nothing else, whatever a clip says.
    for (uint32_t opcode = 0; opcode < 0x10000; ++opcode)
        if (PlayOfTheGameClip::Allowed(uint16_t(opcode)) != (PlayClip::Records(uint16_t(opcode)) || opcode == PlayClip::OP_NAME_QUERY_RESPONSE
            || opcode == PlayClip::OP_UPDATE_OBJECT || opcode == PlayClip::OP_DESTROY_OBJECT))
            CHECK(!"the two sides disagree about an opcode");
    // Chat, a cooldown, an error, a sound, the player's own bars, the match's result, the combat log, another clip.
    for (int const number : { 0x096, 0x134, 0x130, 0x2D2, 0x129, 0x2E0, 0x250, 0x24E, 0x4CA })
    {
        uint16_t const opcode = uint16_t(number);
        CHECK(!PlayOfTheGameClip::Allowed(opcode));
        CHECK(clip.Read(raw));
        PlayClip::Bytes smuggled = raw;
        std::memcpy(smuggled.data() + clip.m_packets[clip.m_packets.size() / 2].m_offset - 6, &opcode, 2);
        CHECK(!clip.Read(smuggled));
    }

    // Any more or any less makes it no card.
    PlayOfTheGameClip card;
    uint16_t serial = 0;
    PlayClip::Bytes const cardMessage = PlayClip::Card(raw, 0xABCD);
    CHECK(card.ReadCard(cardMessage, serial) && serial == 0xABCD && cardMessage.size() < 100);
    CHECK(clip.Read(raw));
    CHECK(card.m_star == clip.m_star && card.m_starName == "Aldwin" && card.m_targetName == "Berta" && card.m_reason == 1 && card.m_value == 2);
    CHECK(card.m_class == 1 && !card.m_bot && card.m_race == 1 && card.m_actors.empty() && card.m_packets.empty() && card.m_data.empty());
    for (size_t size = 0; size < cardMessage.size(); ++size)
        CHECK(!card.ReadCard({ cardMessage.begin(), cardMessage.begin() + ptrdiff_t(size) }, serial));
    PlayClip::Bytes longer = cardMessage;
    longer.push_back(0);
    CHECK(!card.ReadCard(longer, serial));
    CHECK(PlayClip::Card({}, 1).empty() && PlayClip::Card({ raw.begin(), raw.begin() + 24 }, 1).empty());

    // In pieces and back.
    PlayClip::Bytes const large = PlayClip::Cut(Match(15), {}, MatchPlay(), 0x1234);
    for (PlayClip::Bytes const& sent : { raw, large })
    {
        PlayClip::Packer packer(sent, 7);
        std::vector<PlayClip::Bytes> pieces;
        for (int calls = 0; !packer.Done() && calls < 10000; ++calls)
            if (packer.Next(1000 + calls))
                pieces.push_back(packer.Piece());
        CHECK(packer.Done() && !packer.Next(1000) && pieces.size() == packer.Count() && (&sent != &large || pieces.size() > 3));

        PlayOfTheGamePieces whole(7);
        size_t bytes = 0;
        for (size_t i = 0; i < pieces.size(); ++i)
        {
            CHECK(pieces[i].size() <= PlayClip::Packer::PieceMost + PlayOfTheGamePieces::s_header);
            CHECK(!card.ReadCard(pieces[i], serial));
            CHECK(whole.Add(pieces[i]) == (i + 1 == pieces.size()));
            bytes += pieces[i].size();
        }
        CHECK(bytes == packer.Sent() && whole.m_size == sent.size());
        PlayClip::Bytes unpacked(whole.m_size);
        uLongf size = uLongf(unpacked.size());
        CHECK(uncompress(unpacked.data(), &size, whole.m_packed.data(), uLong(whole.m_packed.size())) == Z_OK && size == sent.size() && unpacked == sent);
        CHECK(clip.Read(unpacked));
        CHECK(!whole.Add(pieces.back()));                               // nothing comes after the last one

        PlayOfTheGamePieces another(8);
        for (PlayClip::Bytes const& piece : pieces)
            CHECK(!another.Add(piece));
        CHECK(another.m_packed.empty() && !another.m_broken);           // the late rest of another match's clip
        if (pieces.size() > 2)
        {
            PlayOfTheGamePieces torn(7);
            for (size_t i = 0; i < pieces.size(); ++i)
                if (i != 1)
                    CHECK(!torn.Add(pieces[i]));                        // one is missing: never whole
            PlayOfTheGamePieces twice(7);
            CHECK(!twice.Add(pieces[0]) && !twice.Add(pieces[0]) && twice.m_broken);
        }
        PlayOfTheGamePieces odd(7);
        CHECK(!odd.Add({}) && !odd.Add(cardMessage) && !odd.Add({ pieces[0].begin(), pieces[0].begin() + 12 }) && !odd.m_broken);
    }
    CHECK(PlayClip::Packer({}, 1).Done());

    // Whatever is cut short or garbled is refused or read within its bounds, on both sides.
    std::mt19937 random(12345);
    for (size_t size = 0; size < raw.size(); size += 1 + size / 64)
        CHECK(!clip.Read(PlayClip::Bytes(raw.begin(), raw.begin() + ptrdiff_t(size))));
    for (int i = 0; i < 3000; ++i)
    {
        PlayClip::Bytes broken = raw;
        for (int n = 0; n < 8; ++n)
            broken[random() % broken.size()] = uint8_t(random());
        clip.Read(broken);

        PlayClip::Bytes noise(random() % 60);
        for (uint8_t& byte : noise)
            byte = uint8_t(random() % 3 ? random() % 4 : random());
        PlayClip::Bytes out;
        for (int const opcode : { 0x131, 0x132, 0x496, 0x0DD, 0x14A, 0x0EE, 0x0C9, 0x2FE, 0x143, 0x144, 0x103, 0x139, 0x2A6 })
            PlayClip::Rewrite(uint16_t(opcode), noise.data(), noise.size(), { { 1, 2 }, { 0, 0 } }, out);
    }

    std::printf("clip of %.1f s with %zu stand-ins and %zu packets: %zu bytes\n", (again.m_to - again.m_from) / 1000.0,
        again.m_actors.size(), again.m_packets.size(), again.m_data.size());
}

int main(int count, char**)
{
    if (count > 1)
    {
        Cost();
        return 0;
    }

    TestChoice();
    TestChains();
    TestEffort();
    TestClip();
    std::printf("%d checks, %d failed\n", s_checks, s_failures);
    return s_failures ? 1 : 0;
}
