/*
 * Legacy system: the point and tree rules, with nothing of the server in them.
 *
 * Everything here is arithmetic on plain data so it can be tested on its own
 * (tests/game/LegacyRules.cpp). Legacy.cpp feeds it the trees it loaded from the
 * world database and the ranks a character holds.
 *
 * The rules are Forever's, read from its client data:
 *  - A rank costs one Legacy Point in every tree.
 *  - A character can spend what the account has earned, but never more than the
 *    cap (Forever's TraitCurrency.SourcedMax, 16). Tournament characters
 *    can always spend up to the cap, independently of the account.
 *  - A node behind a gate needs that many points already spent in the same tree
 *    in nodes with a LOWER gate. Forever's data names all the real nodes of the
 *    tree as the counted group; at the moment of buying the first node behind a
 *    gate that is the same thing, and counting only the earlier nodes is what
 *    keeps a refund from hollowing out the rows a gate stands on.
 *  - An edge is "sufficient for availability": a node with incoming edges needs
 *    ONE of its sources at maximum rank. A source that is never sold does not
 *    block (its edge is drawn, and counts as met).
 *  - A node flagged never purchasable cannot hold a rank.
 */

#ifndef TRINITY_LEGACY_RULES_H
#define TRINITY_LEGACY_RULES_H

#include <algorithm>
#include <cstdint>
#include <map>
#include <vector>

namespace Legacy::Rules
{
    // The codes of protocol/legacy.md, section 3.
    enum Result : std::uint8_t
    {
        RESULT_OK               = 0,
        RESULT_OFF              = 1,
        RESULT_BAD_REQUEST      = 2,
        RESULT_NOT_ENOUGH       = 3,
        RESULT_GATE             = 4,
        RESULT_EDGE             = 5,
        RESULT_NOT_PURCHASABLE  = 6,
        RESULT_TALENT_DEFICIT   = 7,
        RESULT_IN_COMBAT        = 8,
        RESULT_NO_REWARD        = 9,
        RESULT_NO_ROOM          = 10,
        RESULT_AT_NPC           = 11    // this reward is a quest, handed out by its quest giver
    };

    struct Node
    {
        std::uint32_t Id = 0;
        std::uint32_t Tree = 0;
        std::uint8_t MaxRanks = 0;
        std::uint8_t Gate = 0;          // points needed in earlier nodes of the tree
        bool Purchasable = true;
    };

    struct Edge
    {
        std::uint32_t From = 0;
        std::uint32_t To = 0;
    };

    using NodeMap = std::map<std::uint32_t, Node>;
    using RankMap = std::map<std::uint32_t, std::uint8_t>;      // node -> rank held (absent = 0)

    inline std::uint8_t RankOf(RankMap const& ranks, std::uint32_t node)
    {
        auto itr = ranks.find(node);
        return itr != ranks.end() ? itr->second : 0;
    }

    // Points spent over every tree.
    inline std::uint32_t Spent(RankMap const& ranks)
    {
        std::uint32_t total = 0;
        for (auto const& [node, rank] : ranks)
            total += rank;
        return total;
    }

    // Points spent in one tree.
    inline std::uint32_t SpentInTree(NodeMap const& nodes, RankMap const& ranks, std::uint32_t tree)
    {
        std::uint32_t total = 0;
        for (auto const& [node, rank] : ranks)
        {
            auto itr = nodes.find(node);
            if (itr != nodes.end() && itr->second.Tree == tree)
                total += rank;
        }
        return total;
    }

    // Points spent in a tree in nodes standing before the given gate.
    inline std::uint32_t SpentBeforeGate(NodeMap const& nodes, RankMap const& ranks, std::uint32_t tree, std::uint8_t gate)
    {
        std::uint32_t total = 0;
        for (auto const& [node, rank] : ranks)
        {
            auto itr = nodes.find(node);
            if (itr != nodes.end() && itr->second.Tree == tree && itr->second.Gate < gate)
                total += rank;
        }
        return total;
    }

    // The most a character may have spent.
    constexpr std::uint32_t SpendLimit(std::uint32_t earned, std::uint32_t cap, bool tournament = false)
    {
        return tournament ? cap : std::min(earned, cap);
    }

    // What a character can still spend.
    constexpr std::uint32_t Available(std::uint32_t earned, std::uint32_t cap, std::uint32_t spent, bool tournament = false)
    {
        std::uint32_t const limit = SpendLimit(earned, cap, tournament);
        return spent < limit ? limit - spent : 0;
    }

    // Is this whole build allowed? The check is on the result, not on the steps
    // that led to it, so a commit that buys and refunds in one go is judged once.
    inline Result Validate(NodeMap const& nodes, std::vector<Edge> const& edges, RankMap const& ranks,
        std::uint32_t earned, std::uint32_t cap, bool tournament = false)
    {
        for (auto const& [nodeId, rank] : ranks)
        {
            if (!rank)
                continue;

            auto itr = nodes.find(nodeId);
            if (itr == nodes.end())
                return RESULT_BAD_REQUEST;

            Node const& node = itr->second;
            if (rank > node.MaxRanks)
                return RESULT_BAD_REQUEST;
            if (!node.Purchasable)
                return RESULT_NOT_PURCHASABLE;
        }

        if (Spent(ranks) > SpendLimit(earned, cap, tournament))
            return RESULT_NOT_ENOUGH;

        for (auto const& [nodeId, rank] : ranks)
        {
            if (!rank)
                continue;

            Node const& node = nodes.find(nodeId)->second;
            if (node.Gate && SpentBeforeGate(nodes, ranks, node.Tree, node.Gate) < node.Gate)
                return RESULT_GATE;

            bool needsSource = false;
            bool hasSource = false;
            for (Edge const& edge : edges)
            {
                if (edge.To != nodeId)
                    continue;

                auto source = nodes.find(edge.From);
                if (source == nodes.end() || !source->second.Purchasable)
                    continue;                               // drawn, but never blocks

                needsSource = true;
                if (RankOf(ranks, edge.From) >= source->second.MaxRanks)
                    hasSource = true;
            }

            if (needsSource && !hasSource)
                return RESULT_EDGE;
        }

        return RESULT_OK;
    }

    // Talent points at a level when they start at `startLevel` (10 is stock, the
    // "Talented" perk lowers it to 9..5). Never more than `maxPoints`: a level 60
    // has 51 with or without the perk, the perk only brings them sooner.
    inline std::uint32_t TalentPointsForLevel(std::uint32_t level, std::uint32_t startLevel, std::uint32_t maxPoints = 51)
    {
        if (startLevel < 1)
            startLevel = 1;
        if (level < startLevel)
            return 0;
        return std::min<std::uint32_t>(level - startLevel + 1, maxPoints);
    }

    // The reward track's level from a progress value and the progress each level
    // asks for (ascending). With no thresholds the level IS the progress value,
    // which is Forever's own rule: the track level is the Legacy Points earned.
    inline std::uint32_t TrackLevel(std::uint32_t progress, std::vector<std::uint32_t> const& thresholds)
    {
        if (thresholds.empty())
            return progress;

        std::uint32_t level = 0;
        for (std::uint32_t threshold : thresholds)
        {
            if (progress < threshold)
                break;
            ++level;
        }
        return level;
    }
}

#endif // TRINITY_LEGACY_RULES_H
