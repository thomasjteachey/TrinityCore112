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

#ifndef TRINITY_PLAYERBOT_PVP_CORE_H
#define TRINITY_PLAYERBOT_PVP_CORE_H

#include "Common.h"
#include "ObjectGuid.h"
#include "SharedDefines.h"
#include <vector>

class Player;
class GameObject;
class SpellInfo;
class Unit;

namespace playerbot
{
constexpr float PLAYERBOT_MOUNT_ENEMY_AWARENESS_RANGE = 100.0f;
constexpr float PLAYERBOT_HUNTER_AUTOSHOT_MIN_SAFETY_MARGIN = 0.50f;

struct PvpCoreConfig
{
    bool moduleEnabled = false;
    bool pvpCoreEnabled = false;
    bool pvpTacticsEnabled = false;
    bool pvpLifecycleEnabled = false;
    // Keep transient OBC/arena clones fighting while allowing persistent
    // open-world bots to remain out of the PvP queue lifecycle.
    bool pvpPersistentLifecycleEnabled = true;
    bool pvpClassSpellsEnabled = false;
    // Bots reaching for a healing or mana potion when a fight turns. Gated
    // because it changes how a bot fights, and a realm should be able to say no
    // without giving up the rest of the class engine.
    bool usePotions = true;
    float spellRange = 30.0f;
    float healRange = 40.0f;
    float meleeRange = 5.0f;
    float closeRange = 15.0f;
    float longRange = 35.0f;
    uint32 interruptReactionMinMs = 200;
    uint32 interruptReactionMaxMs = 1000;
    uint32 interruptJitterMs = 100;
    uint32 interruptCommitWindowMs = 350;
    uint32 interruptOffTargetExtraMs = 500;
    uint32 interruptOffTargetNoticePct = 50;
    // How often a running bot jumps and turns in the air to fire an instant at
    // something behind it (PlayerbotJumpTurn.cpp). 0 never.
    uint32 jumpTurnPct = 100;
};

enum class BattlegroundState : uint8
{
    None = 0,
    Queueing,
    WaitingToStart,
    Active
};

struct HunterAutoShotRangeInfo
{
    float exactDistance = 0.0f;
    float dbcMinRange = 0.0f;
    float meleeRange = 0.0f;
    float minRange = 0.0f;
    float maxRange = 0.0f;
    // The part of maxRange that is only there while both are running. It is
    // gone the moment the hunter stops, and it has to stop to shoot.
    float movingAllowance = 0.0f;
};

struct PvpValues
{
    BattlegroundState battlegroundState = BattlegroundState::None;
    BattlegroundTypeId battlegroundTypeId = BATTLEGROUND_TYPE_NONE;
    bool inBattleground = false;
    bool inBattlegroundQueue = false;
    bool hasBattlegroundQueue = false;
    bool hasArenaQueue = false;
    bool hasBattlegroundInvite = false;
    bool hasArenaInvite = false;
    bool hasArenaTeamInvite = false;
    bool playerHasFlag = false;
    bool flagPickupAvailable = false;
    bool flagPickupNearby = false;
    bool nearbyEnemyActive = false;
    bool enemyFlagCarrierActive = false;
    bool enemyFlagCarrierNear = false;
    bool teamFlagCarrierNear = false;
    bool nodeAssaultAvailable = false;
    bool nodeDefenseAvailable = false;
    uint32 nodeObjectiveId = 0;
    // Base-capture team play (NodeCoordinator, Arathi Basin and The Battle for
    // Gilneas). nodeRole is a NodeRole; it is set whenever the coordinator
    // planned for this bot, and nodeUrgent means the base it was sent to is
    // one of ours that the enemy is taking right now.
    uint8 nodeRole = 0;
    bool nodeUrgent = false;
    // An ObjectiveDuty from ObjectiveCoordinator: a gate to bring down or
    // guard, a commander to kill, the neutral flag to take or hunt. 0 = none.
    uint8 objectiveDuty = 0;
    uint32 battlegroundTeamHumanCount = 0;
    bool battlegroundTeamHasHumans = false;

    // Two-flag capture the flag (Warsong Gulch, Twin Peaks) team play, filled
    // from CtfCoordinator orders. ctfRole is a CtfRole; 0 means the match is
    // not one the coordinator runs, and every flag value above then keeps its
    // plain meaning. When it is set, flagPickupAvailable/flagPickupNearby
    // describe the flag THIS bot was told to take, not merely any usable flag.
    uint8 ctfRole = 0;
    bool ctfDesignatedRunner = false;
    bool ctfEnemyFlagPickable = false;
    bool ctfPickupIsReturn = false;
    bool ctfOpportunisticPickup = false;
    bool ctfTeamCarrierActive = false;
    float ctfTeamCarrierDistance = 0.0f;
    bool ctfCarrierHolding = false;
    bool ctfPowerUp = false;
    bool ctfHandoffGive = false;
    bool ctfHandoffReceive = false;
};

enum class PvpTrigger : uint8
{
    InBattleground = 0,
    BgQueueing,
    BgWaiting,
    BgActive,
    BgInviteActive,
    InBattlegroundWithoutFlag,
    PlayerHasFlag,
    FlagPickupAvailable,
    EnemyFlagCarrierActive,
    EnemyFlagCarrierNear,
    TeamFlagCarrierNear,
    NodeAssaultAvailable,
    NodeDefenseAvailable
};

enum class BattlegroundObjectiveType : uint8
{
    None = 0,
    AssaultNode,
    DefendNode,
    CaptureFlag,
    AttackFlagCarrier,
    ProtectFlagCarrier
};

enum class BattlegroundMovementPrimitive : uint8
{
    None = 0,
    MoveToObjectivePosition,
    MoveToObjectiveUnit,
    FollowFlagCarrier
};

enum class FlagCarrierDirective : uint8
{
    None = 0,
    AttackEnemyCarrier,
    ProtectTeamCarrier
};

struct BattlegroundObjectiveSelection
{
    BattlegroundObjectiveType type = BattlegroundObjectiveType::None;
    uint32 objectiveId = 0;
};

struct BattlegroundTacticalContext
{
    bool tacticsEnabled = false;
    bool shouldEvaluate = false;
    char const* triggerName = nullptr;
    char const* actionName = nullptr;
    float actionPriority = 0.0f;
    BattlegroundObjectiveSelection objective;
    BattlegroundMovementPrimitive movement = BattlegroundMovementPrimitive::None;
    FlagCarrierDirective flagCarrierDirective = FlagCarrierDirective::None;
    bool nearbyEnemyActive = false;
    uint8 ctfRole = 0;
    // Out of mana: the bot breaks off to drink (PvpCore::UpdateDrinkRetreat).
    bool drinkRetreat = false;
};

enum class QueueOperationType : uint8
{
    None = 0,
    Join,
    Leave
};

enum class InvitationResponseType : uint8
{
    None = 0,
    Accept,
    Decline
};

enum class ArenaTeamInteractionType : uint8
{
    None = 0,
    AcceptInvite,
    DeclineInvite
};

struct PvpClassSpellContext
{
    enum class MovementDirective : uint8
    {
        None = 0,
        ReachMeleeRange,
        ReachSpellRange,
        FleeTooCloseForSpell,
        FaceSpellTarget,
        DropInvalidTarget,
        CheckMountState,
        LeaveShapeshiftForm,
        ResetCombatState
    };

    bool classSpellsEnabled = false;
    bool shouldExecute = false;
    char const* actionName = nullptr;
    char const* reason = nullptr;
    uint32 spellId = 0;
    bool selfCast = false;
    enum class TargetMode : uint8
    {
        None = 0,
        Enemy,
        Self,
        Ally,
        Pet
    };
    TargetMode targetMode = TargetMode::None;
    ObjectGuid targetGuid = ObjectGuid::Empty;
    ObjectGuid allyTargetGuid = ObjectGuid::Empty;
    MovementDirective movementDirective = MovementDirective::None;
    ObjectGuid movementTargetGuid = ObjectGuid::Empty;
    float movementFollowRange = 0.0f;
    float movementPriority = 0.0f;
    bool preserveFlagObjectiveMovement = false;
    bool preserveFlagCarrierMovement = false;
    // A flag runner's escape or speed move (Blink, a form shift, Concussive
    // Shot at a chaser). It is chosen for the run, so the executor lets it
    // through the flag-route movement guard, turns to fire at a chaser behind
    // the bot, and allows the Blink leap.
    bool flagManeuver = false;
    // Carrying, with our own flag away, and already waiting in our flag room.
    // Still no movement orders, but any spell usable from where it stands may
    // be cast, cast times included.
    bool flagCarrierHolding = false;
    uint32 itemEntry = 0;
    // -1 allows a normal cast. A proc-dependent pick can require an instant
    // (0) or a shortened cast, even if the proc expires before execution.
    int32 maxCastTimeMs = -1;
};

struct BattlegroundLifecycleContext
{
    bool lifecycleEnabled = false;
    QueueOperationType queueOperation = QueueOperationType::None;
    InvitationResponseType invitationResponse = InvitationResponseType::None;
    bool shouldHandleInProgressStatus = false;
};

struct ArenaLifecycleContext
{
    bool lifecycleEnabled = false;
    QueueOperationType queueOperation = QueueOperationType::None;
    ArenaTeamInteractionType teamInteraction = ArenaTeamInteractionType::None;
};

struct RandomBotParticipationHooks
{
    bool lifecycleEnabled = false;
    bool battlegroundParticipationHook = false;
    bool arenaParticipationHook = false;
};

class PvpCore
{
public:
    static void LoadConfig();
    static PvpCoreConfig const& GetConfig();
    static bool GetHunterAutoShotRange(Player const* player, Unit const* target, HunterAutoShotRangeInfo& rangeInfo);
    // A spell's hostile maximum range for `caster`, with its (or its owner's)
    // SPELLMOD_RANGE modifiers - Hawk Eye, the Rift's Summoner's Focus - as
    // Spell::GetMinMaxRange takes them, before combat reach.
    static float SpellMaxRange(Unit const* caster, SpellInfo const* spellInfo);
    // The same against one target: its friendly or hostile range, as
    // WorldObject::GetSpellMaxRangeForTarget picks.
    static float SpellMaxRange(Unit const* caster, SpellInfo const* spellInfo, Unit const* target);
    // What the bot's SPELLMOD_RANGE modifiers leave of its own class spells'
    // reach, never above 1: the median over the class spells it knows that are
    // cast at a range, worked out again every two seconds. The configured cast
    // and heal distances and the ranged positioning bands are multiplied by it,
    // so a match that shortens ranges (Summoner's Rift's Summoner's Focus)
    // brings bots in with it, and a talent that lengthens them (Hawk Eye)
    // leaves them standing where they always did.
    static float SpellRangeFactor(Player const* player);

    static PvpValues CollectValues(Player const* player);
    // PvE combat engagement: the PvE manager marks a bot as fighting creatures
    // in the open world, which opens the class-spell gate outside battlegrounds
    // and duels. While engaged, player-scan target acquisition and battleground
    // raid buffing are suppressed; the PvE manager owns target selection via
    // the bot's own selected target.
    static void SetPveCombatEngagement(ObjectGuid const& botGuid, bool engaged);
    static bool IsPveCombatEngaged(Player const* player);
    // Open-world buff upkeep for PvE bots: casts at most ONE missing
    // self-buff (highest known rank) per call, at real mana cost, mana-gated
    // so it never fights the eat/drink loop. Returns true when a cast was
    // issued. The battleground preparation selectors are NOT reusable here:
    // their druid/priest/shaman content lives behind a hard InBattleground()
    // gate plus the zero-mana-cost window that only exists under the
    // Preparation aura.
    static bool TryCastOpenWorldBuff(Player* player);
    static bool CanMageBlinkOutOfControl(Player const* player);
    static bool CanHunterBestialWrathOutOfControl(Player const* player);
    // The mechanics an on-use PvP trinket or a racial takes off its user, read
    // from the spell itself; 0 for any other spell.
    static uint32 GetControlBreakMechanics(SpellInfo const* spellInfo);
    // Will of the Forsaken or this class's Every Man for Himself, 0 if the bot
    // has neither.
    static uint32 GetControlBreakingRacial(Player const* player);
    // Something on the bot that this spell would end, and worth its cooldown.
    static bool ShouldBreakControl(Player const* player, SpellInfo const* breakerInfo);
    static bool IsEffectivelyImmuneTarget(Player const* player, Unit const* target);
    // Whether damage from THIS bot would break crowd control on the target:
    // the core's take-damage CCs, plus - under
    // Centurion.BreakableCC.FearOthersBreakInstantly - any fear somebody else cast.
    static bool HasBreakableCrowdControlFor(Player const* observer, Unit const* target);
    // Dispels on human allies and enhancement Purge neither wait on nor start the shared bot cooldown.
    static bool IsDispelThrottleExempt(Player const* player, uint32 spellId, PvpClassSpellContext::TargetMode mode, Unit const* target);
    // The bot's own curse, sting, mark or buff was dispelled off this target a
    // moment ago: putting it straight back only trades global cooldowns with
    // the dispeller. Never true of a spell that does something besides the
    // aura, of crowd control, or of healing, absorbs and seals.
    static bool IsRecastHeldAfterDispel(Player const* player, uint32 spellId, Unit const* target);
    // True when this decision is the interrupt (or stun/silence/incapacitate)
    // the reaction model released this tick, at the caster it released it for.
    // The battleground fast tick delivers it at once instead of waiting for the
    // class decision cadence, so a bot's kick lands at its own steady time.
    static bool IsInterruptPressDecision(Player const* player, PvpClassSpellContext const& context);
    // Whether the class selector fights this bot from melee range (its
    // spec's melee spacing profile). One answer for the selector and the
    // lifecycle's positioning profile, so the two can never disagree about
    // where an enhancement shaman stands.
    static bool UsesMeleeSpacing(Player const* player);
    // Whether this bot heals for its team, by the class selector's own read of
    // its talents: a priest outside Shadow, a holy paladin, a restoration
    // shaman, a restoration druid out of cat and bear form.
    static bool IsHealerSpec(Player const* player);
    // A restoration shaman running as a Ghost Wolf or a restoration druid
    // taking a beating as a bear, and the melee attacker it is about (nullptr
    // when nobody free to hit it is left). See PlayerbotDefensiveForm.h.
    static bool IsInDefensiveHealerForm(Player const* player);
    static Unit* GetDefensiveFormThreat(Player const* player);
    // The teammate a healing bot in a battleground or arena keeps inside its
    // heals' reach - the most hurt one, else the nearest one in a fight - or
    // nullptr when it has nobody to look after, or a battleground job (a flag,
    // an escort, a leashed base) that already says where it stands.
    static Player* GetHealerWard(Player const* healer);
    // The teammate a healing bot has to walk to before its heals can land on
    // them - too far away, or out of sight round a pillar or a start ramp - or
    // nullptr. One answer for the lifecycle, which walks the healer there, and
    // the class executor, which keeps its spells' own movement out of the way.
    static Player* GetHealerWardToApproach(Player const* healer);
    // A caster or healer out of mana in a battleground or arena leaves the
    // fight to drink: away from everybody while it is in combat, and down on
    // the spot the moment combat drops. While this is true the lifecycle owns
    // the bot's movement (TryRetreatToDrink) and the class layer picks nothing
    // but the drink. Starts, renews and ends the retreat, so it is asked with
    // the values of the tick.
    static bool UpdateDrinkRetreat(Player const* player, PvpValues const& values);
    // What UpdateDrinkRetreat last answered.
    static bool IsRetreatingToDrink(Player const* player);
    // Nowhere to run to: fight on, and do not try again for this long.
    static void AbandonDrinkRetreat(Player const* player, uint32 retryMs);
    // Everybody the retreat keeps away from: enemy players it can see, and
    // whatever is in combat with it.
    static std::vector<Unit const*> CollectDrinkRetreatThreats(Player const* player);
    static bool IsMovementPreventedByRoot(Player const* player);
    // The spell a stealthed rogue opens with (Ambush, Garrote or Cheap Shot),
    // or 0 when it knows neither. One answer for the class selector and the
    // lifecycle's move-behind, so the two can never disagree about the opener.
    static uint32 GetRogueStealthOpenerSpellId(Player const* player);
    static bool IsTriggerActive(PvpTrigger trigger, PvpValues const& values);
    static BattlegroundTacticalContext BuildBattlegroundTacticalContext(Player const* player, PvpValues const& values);
    static BattlegroundLifecycleContext BuildBattlegroundLifecycleContext(Player const* player, PvpValues const& values);
    static ArenaLifecycleContext BuildArenaLifecycleContext(Player const* player, PvpValues const& values);
    static PvpClassSpellContext BuildClassSpellContext(Player const* player, PvpValues const& values);
    static RandomBotParticipationHooks BuildRandomBotParticipationHooks(Player const* player, PvpValues const& values);
    static uint32 CountHumanPlayersOnBattlegroundTeam(Player const* player);
    static GameObject* FindUsableLightwell(Player const* player, float maxDistance);
    static bool ShouldSeekLightwell(Player const* player);
    static GameObject* FindUsableSoulwell(Player const* player, float maxDistance);
    static bool HasHealthstone(Player const* player);
    static bool IsBattlegroundFlagCarrier(Player const* player);
    static bool SpellWouldBreakFlagCarry(uint32 spellId);
    // How well this bot runs a flag: 4 druid, 3 protection warrior, 2 mage,
    // 1 hunter, 0 anyone else. The team's designated runner is the highest.
    static uint8 GetFlagRunnerPriority(Player const* player);
    static bool TeamHasHumanPlayers(Player const* player);
    // Records why a warrior did or did not pick a gap closer on its last
    // decision pass. Every gate can fail silently and look identical from
    // outside - the bot simply runs - so the values have to be captured where
    // they are computed. Read back through ".playerbot pvp movediag".
    static std::string GetLastWarriorGapCloserDiagnostic(Player const* player);
    // What last freed the bot from control, and what was on it then. Persists,
    // unlike the gap-closer slot, which is rewritten every decision tick.
    static void NoteControlBreak(Player const* player, uint32 spellId);
    static std::string GetLastControlBreak(Player const* player);

private:
    static bool IsLifecycleEnabled();
    static bool IsInBattlegroundQueue(Player const* player);
    static BattlegroundState DetectBattlegroundState(Player const* player, bool inQueue);
    static BattlegroundObjectiveSelection SelectObjectiveSkeleton(PvpValues const& values);
    static BattlegroundMovementPrimitive SelectMovementPrimitiveSkeleton(PvpValues const& values,
        BattlegroundObjectiveSelection const& objective);
    static FlagCarrierDirective SelectFlagCarrierDirectiveSkeleton(PvpValues const& values);
    static QueueOperationType SelectBattlegroundQueueOperationSkeleton(PvpValues const& values);
    static InvitationResponseType SelectBattlegroundInvitationResponseSkeleton(PvpValues const& values);
    static bool ShouldHandleBattlegroundInProgressStatusSkeleton(PvpValues const& values);
    static QueueOperationType SelectArenaQueueOperationSkeleton(PvpValues const& values);
    static ArenaTeamInteractionType SelectArenaTeamInteractionSkeleton(PvpValues const& values);
};
}

#endif
