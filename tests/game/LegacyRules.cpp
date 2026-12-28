/*
 * The Legacy system's point and tree rules (game/Miscellaneous/LegacyRules.h),
 * on the Professions and Adventure trees as Forever lays them out.
 *
 * The header has nothing of the server in it, so this file also builds alone:
 *   cl /std:c++20 /EHsc /DLEGACY_RULES_STANDALONE tests/game/LegacyRules.cpp /I src/server/game/Miscellaneous
 */

#ifdef LEGACY_RULES_STANDALONE
#include <cstdio>
#include <cstdlib>
static int g_failed = 0;
#define TEST_CASE(name, tags) static void TEST_FN(__LINE__)(); static Registrar TEST_REG(__LINE__)(&TEST_FN(__LINE__)); static void TEST_FN(__LINE__)()
#define TEST_CAT2(a, b) a##b
#define TEST_CAT(a, b) TEST_CAT2(a, b)
#define TEST_FN(line) TEST_CAT(test_fn_, line)
#define TEST_REG(line) TEST_CAT(test_reg_, line)
#define REQUIRE(expr) do { if (!(expr)) { std::printf("FAILED line %d: %s\n", __LINE__, #expr); ++g_failed; } } while (0)
struct Registrar { static void (*tests[64])(); static int count; explicit Registrar(void (*fn)()) { tests[count++] = fn; } };
void (*Registrar::tests[64])();
int Registrar::count = 0;
#else
#include "../tc_catch2.h"
#endif

#include "LegacyRules.h"

using namespace Legacy::Rules;

namespace
{
    constexpr std::uint32_t PROFESSIONS = 1187;
    constexpr std::uint32_t ADVENTURE = 1188;

    enum : std::uint32_t
    {
        WORKING_OVERTIME = 110290, BOUNTIFUL_HARVEST = 110291, MASTER_CHEF = 110289, BARTERING = 110286,
        PERFORMANCE_BONUS = 110292, LUREMASTER = 110293, DEDICATED_STUDY = 110284, PLACEHOLDER = 113508,
        WELL_RESTED = 110301, THRILL = 110296, TALENTED = 110298, FIELD_GUIDE = 110304, FREQUENT_FLIER = 110300
    };

    Node Make(std::uint32_t id, std::uint32_t tree, std::uint8_t ranks, std::uint8_t gate, bool purchasable = true)
    {
        Node node;
        node.Id = id;
        node.Tree = tree;
        node.MaxRanks = ranks;
        node.Gate = gate;
        node.Purchasable = purchasable;
        return node;
    }

    NodeMap Nodes()
    {
        NodeMap nodes;
        for (Node const& node : {
                Make(WORKING_OVERTIME, PROFESSIONS, 5, 0), Make(BOUNTIFUL_HARVEST, PROFESSIONS, 5, 0),
                Make(MASTER_CHEF, PROFESSIONS, 5, 5), Make(BARTERING, PROFESSIONS, 2, 5),
                Make(PERFORMANCE_BONUS, PROFESSIONS, 3, 5, false), Make(LUREMASTER, PROFESSIONS, 2, 5),
                Make(DEDICATED_STUDY, PROFESSIONS, 1, 10), Make(PLACEHOLDER, PROFESSIONS, 1, 10, false),
                Make(WELL_RESTED, ADVENTURE, 5, 0), Make(THRILL, ADVENTURE, 5, 0), Make(TALENTED, ADVENTURE, 5, 5),
                Make(FIELD_GUIDE, ADVENTURE, 3, 5, false), Make(FREQUENT_FLIER, ADVENTURE, 1, 10) })
            nodes[node.Id] = node;
        return nodes;
    }

    std::vector<Edge> Edges()
    {
        return { { BOUNTIFUL_HARVEST, PERFORMANCE_BONUS }, { BARTERING, DEDICATED_STUDY }, { WELL_RESTED, TALENTED },
                 { FIELD_GUIDE, FREQUENT_FLIER } };
    }

    Result Check(RankMap const& ranks, std::uint32_t earned, std::uint32_t cap = 16)
    {
        return Validate(Nodes(), Edges(), ranks, earned, cap);
    }
}

TEST_CASE("Legacy: a point buys a rank and no more than the account earned", "[legacy][rules]")
{
    REQUIRE(Check({ }, 0) == RESULT_OK);
    REQUIRE(Check({ { WORKING_OVERTIME, 1 } }, 0) == RESULT_NOT_ENOUGH);
    REQUIRE(Check({ { WORKING_OVERTIME, 1 } }, 1) == RESULT_OK);
    REQUIRE(Check({ { WORKING_OVERTIME, 3 }, { THRILL, 2 } }, 4) == RESULT_NOT_ENOUGH);
    REQUIRE(Check({ { WORKING_OVERTIME, 3 }, { THRILL, 2 } }, 5) == RESULT_OK);

    REQUIRE(Spent({ { WORKING_OVERTIME, 3 }, { THRILL, 2 } }) == 5);
    REQUIRE(SpentInTree(Nodes(), { { WORKING_OVERTIME, 3 }, { THRILL, 2 } }, PROFESSIONS) == 3);
    REQUIRE(SpentInTree(Nodes(), { { WORKING_OVERTIME, 3 }, { THRILL, 2 } }, ADVENTURE) == 2);
}

TEST_CASE("Legacy: the cap limits what one character spends, not what the account earns", "[legacy][rules]")
{
    REQUIRE(SpendLimit(3, 16) == 3);
    REQUIRE(SpendLimit(40, 16) == 16);
    REQUIRE(Available(40, 16, 0) == 16);
    REQUIRE(Available(40, 16, 10) == 6);
    REQUIRE(Available(40, 16, 16) == 0);
    REQUIRE(Available(5, 16, 9) == 0);                      // never negative

    // 17 points: two full first rows (10), three second-row nodes (5 + 2), no more
    RankMap const seventeen = { { WORKING_OVERTIME, 5 }, { BOUNTIFUL_HARVEST, 5 }, { MASTER_CHEF, 5 }, { BARTERING, 2 } };
    REQUIRE(Spent(seventeen) == 17);
    REQUIRE(Check(seventeen, 96) == RESULT_NOT_ENOUGH);
    REQUIRE(Check(seventeen, 96, 17) == RESULT_OK);
}

TEST_CASE("Legacy: tournament characters can spend the full cap independently of account progress", "[legacy][rules]")
{
    RankMap build = { { WORKING_OVERTIME, 5 }, { BOUNTIFUL_HARVEST, 5 }, { MASTER_CHEF, 5 }, { BARTERING, 1 } };
    static_assert(Available(0, 16, 0, true) == 16);
    static_assert(Available(2, 16, 5, true) == 11);
    static_assert(Available(2, 16, 5, false) == 0);
    static_assert(Available(0, 16, 16, true) == 0);
    static_assert(Available(30, 12, 0, true) == 12);
    REQUIRE(Available(0, 16, Spent(build), true) == 0);
    REQUIRE(Validate(Nodes(), Edges(), build, 0, 16, true) == RESULT_OK);
    REQUIRE(Validate(Nodes(), Edges(), build, 2, 16, false) == RESULT_NOT_ENOUGH);
    REQUIRE(Validate(Nodes(), Edges(), build, 0, 15, true) == RESULT_NOT_ENOUGH);
    REQUIRE(Validate(Nodes(), Edges(), { { MASTER_CHEF, 1 } }, 0, 16, true) == RESULT_GATE);
}

TEST_CASE("Legacy: ranks stay inside what the node has", "[legacy][rules]")
{
    REQUIRE(Check({ { WORKING_OVERTIME, 5 } }, 16) == RESULT_OK);
    REQUIRE(Check({ { WORKING_OVERTIME, 6 } }, 16) == RESULT_BAD_REQUEST);
    REQUIRE(Check({ { 999999, 1 } }, 16) == RESULT_BAD_REQUEST);
    REQUIRE(Check({ { WORKING_OVERTIME, 0 } }, 0) == RESULT_OK);     // a zero rank is no rank
}

TEST_CASE("Legacy: a gate counts the points in earlier nodes of the same tree", "[legacy][rules]")
{
    // four points in the first row: the 5-point gate stays shut
    REQUIRE(Check({ { WORKING_OVERTIME, 4 }, { MASTER_CHEF, 1 } }, 16) == RESULT_GATE);
    REQUIRE(Check({ { WORKING_OVERTIME, 5 }, { MASTER_CHEF, 1 } }, 16) == RESULT_OK);
    REQUIRE(Check({ { WORKING_OVERTIME, 2 }, { BOUNTIFUL_HARVEST, 3 }, { MASTER_CHEF, 1 } }, 16) == RESULT_OK);

    // points in another tree do not open it
    REQUIRE(Check({ { WELL_RESTED, 5 }, { MASTER_CHEF, 1 } }, 16) == RESULT_GATE);

    // a second-row node does not hold its own gate open: the first row cannot be refunded from under it
    REQUIRE(Check({ { WORKING_OVERTIME, 3 }, { MASTER_CHEF, 5 } }, 16) == RESULT_GATE);

    // the 10-point gate counts the first and the second row
    RankMap ten = { { WORKING_OVERTIME, 5 }, { MASTER_CHEF, 3 }, { BARTERING, 2 }, { DEDICATED_STUDY, 1 } };
    REQUIRE(Check(ten, 16) == RESULT_OK);
    ten[MASTER_CHEF] = 2;
    REQUIRE(Check(ten, 16) == RESULT_GATE);

    REQUIRE(SpentBeforeGate(Nodes(), { { WORKING_OVERTIME, 5 }, { MASTER_CHEF, 3 }, { DEDICATED_STUDY, 1 } }, PROFESSIONS, 5) == 5);
    REQUIRE(SpentBeforeGate(Nodes(), { { WORKING_OVERTIME, 5 }, { MASTER_CHEF, 3 }, { DEDICATED_STUDY, 1 } }, PROFESSIONS, 10) == 8);
}

TEST_CASE("Legacy: an edge needs its source at maximum rank", "[legacy][rules]")
{
    // Dedicated Study hangs under Bartering (2 ranks)
    RankMap build = { { WORKING_OVERTIME, 5 }, { MASTER_CHEF, 5 }, { BARTERING, 1 }, { DEDICATED_STUDY, 1 } };
    REQUIRE(Check(build, 16) == RESULT_EDGE);
    build[BARTERING] = 2;
    REQUIRE(Check(build, 16) == RESULT_OK);

    // Talented hangs under Well Rested (5 ranks)
    REQUIRE(Check({ { WELL_RESTED, 4 }, { THRILL, 1 }, { TALENTED, 1 } }, 16) == RESULT_EDGE);
    REQUIRE(Check({ { WELL_RESTED, 5 }, { TALENTED, 5 } }, 16) == RESULT_OK);

    // refunding the source strands the node
    REQUIRE(Check({ { WELL_RESTED, 4 }, { THRILL, 5 }, { TALENTED, 5 } }, 16) == RESULT_EDGE);
}

TEST_CASE("Legacy: a node that is never sold holds no rank and blocks nothing", "[legacy][rules]")
{
    REQUIRE(Check({ { BOUNTIFUL_HARVEST, 5 }, { PERFORMANCE_BONUS, 1 } }, 16) == RESULT_NOT_PURCHASABLE);
    REQUIRE(Check({ { WORKING_OVERTIME, 5 }, { MASTER_CHEF, 5 }, { PLACEHOLDER, 1 } }, 16) == RESULT_NOT_PURCHASABLE);

    // Frequent Flier's only source is Field Guide, which Centurion never sells: the edge counts as met
    REQUIRE(Check({ { WELL_RESTED, 5 }, { THRILL, 5 }, { FREQUENT_FLIER, 1 } }, 16) == RESULT_OK);
    // ...but its gate still stands
    REQUIRE(Check({ { WELL_RESTED, 5 }, { THRILL, 4 }, { FREQUENT_FLIER, 1 } }, 16) == RESULT_GATE);
}

TEST_CASE("Legacy: a reset is an empty tree and always valid", "[legacy][rules]")
{
    RankMap build = { { WORKING_OVERTIME, 5 }, { MASTER_CHEF, 5 }, { BARTERING, 2 }, { DEDICATED_STUDY, 1 }, { WELL_RESTED, 3 } };
    REQUIRE(Check(build, 16) == RESULT_OK);
    REQUIRE(Spent(build) == 16);

    // refund the Professions tree whole: the Adventure points stay and stay valid
    for (std::uint32_t node : { WORKING_OVERTIME, MASTER_CHEF, BARTERING, DEDICATED_STUDY })
        build.erase(node);
    REQUIRE(Check(build, 16) == RESULT_OK);
    REQUIRE(Spent(build) == 3);
    REQUIRE(Available(16, 16, Spent(build)) == 13);

    // a build made valid by points the account no longer has is refused
    REQUIRE(Check(build, 2) == RESULT_NOT_ENOUGH);
}

TEST_CASE("Legacy: Talented brings talent points sooner, never more of them", "[legacy][rules]")
{
    // stock: level 10 gives the first point, level 60 has 51
    REQUIRE(TalentPointsForLevel(9, 10) == 0);
    REQUIRE(TalentPointsForLevel(10, 10) == 1);
    REQUIRE(TalentPointsForLevel(60, 10) == 51);

    // the five ranks start at level 9, 8, 7, 6, 5
    REQUIRE(TalentPointsForLevel(8, 9) == 0);
    REQUIRE(TalentPointsForLevel(9, 9) == 1);
    REQUIRE(TalentPointsForLevel(5, 5) == 1);
    REQUIRE(TalentPointsForLevel(10, 5) == 6);
    REQUIRE(TalentPointsForLevel(4, 5) == 0);

    // the cap: 51 at 55 with rank 5, and still 51 at 60
    REQUIRE(TalentPointsForLevel(55, 5) == 51);
    REQUIRE(TalentPointsForLevel(60, 5) == 51);
    REQUIRE(TalentPointsForLevel(60, 9) == 51);
}

TEST_CASE("Legacy: the reward track follows the points unless thresholds are set", "[legacy][rules]")
{
    REQUIRE(TrackLevel(0, { }) == 0);
    REQUIRE(TrackLevel(7, { }) == 7);

    std::vector<std::uint32_t> const thresholds = { 10, 50, 200 };
    REQUIRE(TrackLevel(0, thresholds) == 0);
    REQUIRE(TrackLevel(9, thresholds) == 0);
    REQUIRE(TrackLevel(10, thresholds) == 1);
    REQUIRE(TrackLevel(199, thresholds) == 2);
    REQUIRE(TrackLevel(5000, thresholds) == 3);
}

#ifdef LEGACY_RULES_STANDALONE
int main()
{
    for (int i = 0; i < Registrar::count; ++i)
        Registrar::tests[i]();
    std::printf("%d test cases, %d failed checks\n", Registrar::count, g_failed);
    return g_failed ? 1 : 0;
}
#endif
