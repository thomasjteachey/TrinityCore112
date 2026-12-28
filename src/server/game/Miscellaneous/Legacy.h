/*
 * Legacy system (Forever's account progression, ported to Centurion).
 *
 *  - CHALLENGES are ordinary achievements (Forever's ids, in Achievement.dbc)
 *    listed in `legacy_challenge`. The first character of an account to earn one
 *    gives the ACCOUNT a Legacy Point; `account_legacy_challenge` remembers which
 *    character that was.
 *  - Each character spends the account's points (never more than the cap) in
 *    three small TREES of perks. The trees, their gates and their edges are data
 *    (`legacy_tree*`); the rules that judge a build are in LegacyRules.h.
 *  - A PERK is a rank spell whose effect values are the perk's numbers. A few
 *    are real auras the core already understands; the rest are read by the
 *    one-line hooks declared at the bottom of this file.
 *  - The REWARD TRACK is a level with rewards to claim. Forever's four rewards
 *    (15, 25, 40, 55 points) are quests of Innkeeper Wiley in Ratchet. And,
 *    as in Forever, its level is the number of Legacy Points earned.
 *
 * The client talks to this through the addon request route `LEGACY`; the wire
 * format is the Mados client's protocol/legacy.md.
 *
 * Nothing here runs for a playerbot account or a virtual session. Tournament
 * characters get the full perk budget without adding to account earnings.
 * If a table, a spell or an achievement row is
 * missing the affected part switches itself off and says so in the log; no query
 * is ever sent to a table that was not found at startup.
 */

#ifndef TRINITY_LEGACY_H
#define TRINITY_LEGACY_H

#include "Define.h"
#include <string>
#include <string_view>
#include <vector>

class GameObject;
class Player;
class SpellInfo;
class Unit;
class WorldObject;
struct AchievementEntry;
struct Loot;

namespace Legacy
{
    // `legacy_tree_node.perk`. The numbers are also in the protocol file.
    enum Perk : uint8
    {
        PERK_NONE               = 0,
        PERK_WORKING_OVERTIME   = 1,    // profession skill-up chance
        PERK_BOUNTIFUL_HARVEST  = 2,    // scarce gathering loot
        PERK_MASTER_CHEF        = 3,    // extra cooking result
        PERK_BARTERING          = 4,    // vendor prices
        PERK_LUREMASTER         = 5,    // extra fish with a lure
        PERK_DEDICATED_STUDY    = 6,    // teaches the daily study spell
        PERK_WELL_RESTED        = 7,    // rest gain and cap
        PERK_THRILL             = 8,    // heal over time on a kill
        PERK_HIGH_ALERT         = 9,    // stealth detection (a real aura)
        PERK_TALENTED           = 10,   // talent points start earlier
        PERK_FIELD_MEDICINE     = 11,   // shorter Recently Bandaged
        PERK_FREQUENT_FLIER     = 12,   // cheaper, faster flights
        PERK_GOURMAND           = 13,   // longer food buffs
        PERK_QUICK_AND_DEAD     = 14,   // ghost speed, free helpful spells after a resurrection
        PERK_REINFORCE          = 15,   // less durability lost on death
        PERK_GREAT_HONOR        = 16,   // honor gain (a real aura)
        PERK_PERMANENCE         = 17,   // longer group buffs
        PERK_DIPLOMAT           = 18,   // reputation gain (a real aura)
        PERK_REAGENT_ECONOMY    = 19,   // no vendor reagents
        PERK_MAX
    };

    struct PlayerState;                 // Legacy.cpp; a Player owns one (Player::LegacyState)

    // ---- startup ---------------------------------------------------------------------------
    TC_GAME_API void LoadConfig();      // worldserver.conf, also on `.reload config`
    TC_GAME_API void Load();            // tables, spells, achievements; once, at startup
    TC_GAME_API bool IsEnabled();

    // Who is a playerbot is known to the scripts, not to the core.
    using PlayerProbe = bool (*)(Player const*);
    TC_GAME_API void SetBotProbe(PlayerProbe probe);

    // ---- a character's life ----------------------------------------------------------------
    void LoadPlayer(Player* player);                        // Player::LoadFromDB, before rest and talents
    TC_GAME_API void OnLogin(Player* player);               // in the world: auras, then the sync
    TC_GAME_API bool OnTournamentModeChanged(Player* player); // restore the previous flag on failure
    TC_GAME_API void RefreshAuras(Player* player);          // after a map change, a death, a resurrection
    TC_GAME_API void OnKill(Player* killer, Unit* victim);  // Thrill of Adventure
    TC_GAME_API void OnResurrect(Player* player);           // The Quick and the Dead
    void OnEnterCombat(Player* player);

    // ---- challenges ------------------------------------------------------------------------
    // False for a challenge this character may not work on (wrong class, wrong
    // ruleset, a bot, a tournament character), and for every
    // challenge while the system is off. True for every other achievement.
    bool CanProgressCriteria(Player const* player, AchievementEntry const* achievement);
    void OnAchievementCompleted(Player* player, AchievementEntry const* achievement);

    // ---- reward track ----------------------------------------------------------------------
    // May this character take the quest that hands out a track reward? False when the
    // level is not reached, the quest is no reward, or the system is off.
    TC_GAME_API bool IsRewardQuestOpen(Player const* player, uint32 questId);
    TC_GAME_API void OnQuestStatusChange(Player* player, uint32 questId);

    // ---- perks -----------------------------------------------------------------------------
    TC_GAME_API uint8 GetPerkRank(Player const* player, Perk perk);
    // The rank spell's effect value, 0 when the perk is not held.
    TC_GAME_API int32 GetPerkValue(Player const* player, Perk perk, uint8 effect = 0);
    TC_GAME_API int32 GetPerkParam(Perk perk, uint8 slot);  // `legacy_perk_param`

    // Dedicated Study, for its spell script.
    enum StudyOutcome : uint8 { STUDY_NOTHING, STUDY_SKILL, STUDY_ESSENCE };
    TC_GAME_API StudyOutcome DedicatedStudyPreview(Player const* player);
    TC_GAME_API void DedicatedStudy(Player* player, int32 essenceCount);

    // ---- one-line hooks in the core --------------------------------------------------------
    int32 ModSkillUpChance(Player const* player, int32 chance);                     // Player::UpdateSkillPro
    uint32 ExtraCookingResults(Player const* player, SpellInfo const* recipe);      // Spell::DoCreateItem
    uint32 ModVendorPrice(Player const* player, uint32 price);                      // vendor list and purchase
    void OnFishLoot(Player* player, Loot* loot);                                    // Player::SendLoot
    float RestGainMultiplier(Player const* player);                                 // rest tick, offline rest
    float RestCapMultiplier(Player const* player);                                  // Player::SetRestBonus
    bool TalentPointsForLevel(Player const* player, uint8 level, uint32& points);   // false: no perk, use stock
    uint32 ModTaxiCost(Player const* player, uint32 cost);                          // Player::ActivateTaxiPathTo
    float TaxiSpeedMultiplier(Player const* player);                                // FlightPathMovementGenerator
    void ModAuraDuration(SpellInfo const* spellInfo, WorldObject const* caster, int32& duration);  // Aura::CalcMaxDuration
    float HarmfulCostCorrection(Unit const* caster, SpellInfo const* spellInfo);    // SpellInfo::CalcPowerCost
    double ModDeathDurabilityLoss(Player const* player, double percent);            // Player::DurabilityLossAll
    bool IsReagentWaived(Player const* player, SpellInfo const* spellInfo);         // Player::CanNoReagentCast

    // Bountiful Harvest: while one of these lives on the stack of the thread that
    // fills a gathering loot, scarce entries roll with a better chance.
    class ScarceLootScope
    {
    public:
        ScarceLootScope(Player const* player, bool gathering);
        ~ScarceLootScope();
        ScarceLootScope(ScarceLootScope const&) = delete;
        ScarceLootScope& operator=(ScarceLootScope const&) = delete;
    private:
        float _previous;
    };
    float ScarceLootChance(float chance);                                           // LootStoreItem / LootGroup rolls
    bool IsGatheringNode(GameObject const* go);                                     // a herb or a mineral vein

    // ---- testing (LegacyMeasure.cpp, `.legacy measure`) --------------------------------------
    // What every hook above answers for this character where it stands now, the
    // chances rolled many times. `gatherLoot` is a gameobject_loot_template entry
    // of a vein or herb (0: skip that perk). Changes nothing.
    TC_GAME_API std::vector<std::string> Measure(Player* player, uint32 gatherLoot);
}

#endif // TRINITY_LEGACY_H
