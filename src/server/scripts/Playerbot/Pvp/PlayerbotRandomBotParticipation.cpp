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

#include "PlayerbotRandomBotParticipation.h"

#include "PlayerbotForever.h"
#include "PlayerbotObcClone.h"
#include "PlayerbotPvpCore.h"
#include "PlayerbotPvpClassActions.h"
#include "PlayerbotPvpLifecycleActions.h"
#include "PlayerbotSharedStateGuard.h"
#include "Playerbot/Pve/PlayerbotPveManager.h"

#include "AccountMgr.h"
#include "Battleground.h"
#include "BattlegroundFence.h"
#include "BattlegroundMgr.h"
#include "Configuration/Config.h"
#include "CharacterCache.h"
#include "Chat.h"
#include "DatabaseEnv.h"
#include "DBCStores.h"
#include "GameTime.h"
#include "Globals/ObjectAccessor.h"
#include "Item.h"
#include "Log.h"
#include "Map.h"
#include "Miscellaneous/TournamentMode.h"
#include "MotionMaster.h"
#include "MoveSpline.h"
#include "Opcodes.h"
#include "Pet.h"
#include "Player.h"
#include "Realm.h"
#include "SpellAuras.h"
#include "SpellDefines.h"
#include "SpellHistory.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "StringConvert.h"
#include "Util.h"
#include "World.h"
#include "WorldPacket.h"
#include "WorldSession.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <deque>
#include <limits>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace
{
using ManagedBotAccountIds = std::vector<uint32>;

bool IsManagedRandomBotImpl(Player const* player, ManagedBotAccountIds const& botAccounts);

bool IsCrowdControlledForLifecyclePause(Player const* player)
{
    if (!player)
        return false;

    constexpr uint32 ccMechanicMask =
        (1u << MECHANIC_CHARM) |
        (1u << MECHANIC_DISORIENTED) |
        (1u << MECHANIC_FEAR) |
        (1u << MECHANIC_SLEEP) |
        (1u << MECHANIC_STUN) |
        (1u << MECHANIC_FREEZE) |
        (1u << MECHANIC_POLYMORPH) |
        (1u << MECHANIC_BANISH) |
        (1u << MECHANIC_HORROR) |
        (1u << MECHANIC_SAPPED);

    // UNIT_STATE_LOST_CONTROL also includes CHARGING and JUMPING. Those are
    // legitimate effect-driven movement states, not crowd control; treating
    // them as CC makes the 50 ms lifecycle tick clear charge/leap generators.
    return player->HasUnitState(UNIT_STATE_CONTROLLED | UNIT_STATE_POSSESSED) ||
        player->HasUnitState(UNIT_STATE_CONFUSED) ||
        player->HasUnitState(UNIT_STATE_FLEEING) ||
        player->HasAuraType(SPELL_AURA_MOD_CONFUSE) ||
        player->HasAuraWithMechanic(ccMechanicMask) ||
        player->IsPolymorphed();
}

void ClearActiveMovementForControlLoss(Player* player)
{
    if (!player)
        return;

    // Taunt is a crowd control here like any other, and it SHOULD pause the
    // decision tick. What it must not do is tear down its own effect.
    //
    // Unlike every other CC in the mask, a taunt prescribes an action instead of
    // removing one: Unit::SetTaunted has already cleared UNIT_STATE_FLEEING,
    // removed the fleeing generator, and installed MoveChase(caster) +
    // Attack(caster) (Unit.cpp:12990-12998). The three lines below would undo
    // exactly that - AttackStop() and SetSelection() drop the forced attack,
    // MotionMaster::Clear(MOTION_SLOT_ACTIVE) drops the forced chase - and on the
    // battleground fast tick that repeats every cadence for the whole duration.
    // The bot ends up standing still: the taunt applied, and the bot's own tick
    // erased it a few milliseconds later.
    //
    // Returning early leaves the chase and attack in place. They are server-owned
    // state that survives without the decision tick, so a taunted bot follows and
    // autoattacks the taunter while still being paused for everything else -
    // which is what the CC is supposed to do. Same reasoning as the confused /
    // polymorph exemption below: movement the CC itself installed is not ours to
    // clear.
    if (player->IsTaunted())
        return;

    player->AttackStop();
    player->SetSelection(ObjectGuid::Empty);

    // Preserve server-owned confused movement (e.g. polymorph drift), and the
    // flee a fear installs. Clearing active movement while confused pins the
    // unit in place. Clearing it while FEARED is worse than that, because the
    // fleeing generator is not merely the fear's movement - it IS the fear.
    //
    // MotionMaster::Clear finalizes the top generator with active=true, and
    // FleeingMovementGenerator<Player>::DoFinalize then calls
    // RemoveUnitFlag(UNIT_FLAG_FLEEING); ClearBaseUnitStates follows it by
    // dropping UNIT_STATE_FLEEING as the last holder goes. The AURA survives
    // untouched - the player watches the debuff tick down on its own frame -
    // but every rule that reads the state or the flag now says this bot is not
    // feared. UNIT_STATE_CANNOT_AUTOATTACK stops matching, so white swings land
    // again (Unit.cpp:2650). UNIT_FLAG_FLEEING is gone, so CheckCasterAuras
    // stops returning SPELL_FAILED_FLEEING (Spell.cpp:7077). And nothing ever
    // puts them back: ApplyControlStatesIfNeeded only runs when a control state
    // is RELEASED, which is the one thing that has not happened.
    //
    // What it looked like from the other end: half a second of running away,
    // then the bot turns round and fights you for the rest of the duration.
    // Same reasoning as the taunt exemption above - movement the crowd control
    // itself installed is not ours to clear.
    if (player->HasUnitState(UNIT_STATE_CONFUSED) || player->HasAuraType(SPELL_AURA_MOD_CONFUSE) ||
        player->IsPolymorphed() ||
        player->HasUnitState(UNIT_STATE_FLEEING) || player->HasAuraType(SPELL_AURA_MOD_FEAR))
        return;

    if (MotionMaster* motionMaster = player->GetMotionMaster())
        motionMaster->Clear(MOTION_SLOT_ACTIVE);
}

// A real client resolves interrupted airborne motion by falling under its own
// gravity simulation: when a stun or root lands mid Heroic Leap / Feral Charge
// jump, Unit::SetStunned/SetRooted stop the parabolic spline at an
// interpolated point in the air and the client then drops the character to
// the ground. Socketless bots have no gravity loop, so the same interrupt
// leaves them suspended permanently -- and every later path request starts
// from an off-mesh airborne position, which the server-driven pathing
// resolves into "stay in place". Detect the stranded state (airborne with no
// live spline) and drop the bot to the walkable surface below.
bool RecoverAirborneStrandedBot(Player* player)
{
    if (!player || !player->IsAlive() || player->IsInFlight())
        return false;

    // Animated game objects carry riders without a Transport pointer. The
    // ground query sees the floor below the moving deck and would teleport
    // the bot off as soon as the gap reaches two yards.
    if (player->IsFlying() || player->GetTransport() || player->GetVehicle() || player->IsServerPlacedGameObjectPassenger())
        return false;

    // A pending or in-flight charge/leap/knockback keeps the bot airborne
    // legitimately. The finalized generator is popped by the very next
    // MotionMaster::Update (which runs even while stunned), so this defers
    // recovery by at most one world tick.
    MotionMaster const* motionMaster = player->GetMotionMaster();
    if (motionMaster && motionMaster->GetCurrentMovementGeneratorType() == EFFECT_MOTION_TYPE)
        return false;

    if (player->movespline && player->movespline->Initialized() && !player->movespline->Finalized())
        return false;

    float const x = player->GetPositionX();
    float const y = player->GetPositionY();
    float allowedZ = player->GetPositionZ();
    player->UpdateAllowedPositionZ(x, y, allowedZ);
    float const airborneDelta = player->GetPositionZ() - allowedZ;
    if (airborneDelta < 2.0f)
        return false;

    TC_LOG_DEBUG("playerbots.pvp.lifecycle",
        "Airborne stranded bot recovery: guid={} dropped {:.1f}yd back to walkable surface.",
        player->GetGUID().ToString(), airborneDelta);
    // The lifecycle pre-check teleport finalizer acks this near teleport on
    // the bot's next update, and the teleport broadcast keeps observing
    // clients in sync (a bare position update would leave them rendering the
    // bot mid-air until its next spline).
    player->NearTeleportTo(x, y, allowedZ, player->GetOrientation());
    return true;
}

bool TryMageBlinkOutOfControl(Player* player)
{
    if (!playerbot::PvpCore::CanMageBlinkOutOfControl(player))
        return false;

    playerbot::PvpValues const values = playerbot::PvpCore::CollectValues(player);
    playerbot::PvpClassSpellContext const classContext = playerbot::PvpCore::BuildClassSpellContext(player, values);
    if (!classContext.classSpellsEnabled || !classContext.shouldExecute || classContext.spellId != 1953)
        return false;

    return playerbot::PvpClassActions::Execute(player, classContext);
}

bool TryHunterBestialWrathOutOfControl(Player* player)
{
    if (!playerbot::PvpCore::CanHunterBestialWrathOutOfControl(player))
        return false;

    playerbot::PvpCoreConfig const& config = playerbot::PvpCore::GetConfig();
    if (!config.moduleEnabled || !config.pvpCoreEnabled || !config.pvpClassSpellsEnabled)
        return false;

    playerbot::PvpClassSpellContext context;
    context.classSpellsEnabled = true;
    context.shouldExecute = true;
    context.actionName = "hunter bestial wrath";
    context.reason = "fast-path break any removable crowd-control effect";
    context.spellId = 81300;
    context.selfCast = true;
    context.targetMode = playerbot::PvpClassSpellContext::TargetMode::Self;
    return playerbot::PvpClassActions::Execute(player, context);
}

bool IsLifecycleGateEnabled()
{
    playerbot::PvpCoreConfig const& config = playerbot::PvpCore::GetConfig();
    return config.moduleEnabled && config.pvpCoreEnabled && config.pvpLifecycleEnabled;
}

bool IsPersistentLifecycleEnabled()
{
    return playerbot::PvpCore::GetConfig().pvpPersistentLifecycleEnabled;
}

using LifecycleCadenceClock = std::chrono::steady_clock;
using LifecycleCadenceTimePoint = LifecycleCadenceClock::time_point;

constexpr std::chrono::milliseconds RandomBotLifecycleCadenceInterval(500);
constexpr std::chrono::milliseconds RandomBotBattlegroundFastTickInterval(100);
constexpr std::chrono::milliseconds PlayerbotInsigniaCheckInterval(50);
constexpr uint32 kPriestSpiritOfRedemptionSpellId = 81321;
constexpr uint32 kHolyPriestProfileTalentSpellId = 724;

std::unordered_map<uint64, LifecycleCadenceTimePoint> g_NextRandomBotLifecycleProcessTimeByGuid;
std::unordered_map<uint64, LifecycleCadenceTimePoint> g_NextBattlegroundFastTickTimeByGuid;
std::mutex g_RandomBotLifecycleCadenceLock;
// Player::Update can run concurrently for different maps. Per-bot decision
// state is only ever touched from the owning map's update thread, and the
// shared by-GUID containers serialize their structural operations through
// PlayerbotSharedStateGuard.h, so a decision tick only needs to exclude other
// ticks on the same map instance. Locking per map instance lets concurrent
// custom matches evaluate their bots in parallel instead of serializing every
// battleground through one global mutex.
std::mutex g_PlayerbotDecisionLockRegistryLock;
std::unordered_map<uint64, std::unique_ptr<std::mutex>> g_PlayerbotDecisionLockByMapInstance;
// Diagnostic kill switch (Playerbot.PvpDecision.GlobalLock): serializes every
// decision tick through one mutex again, exactly like the pre-per-map-lock
// build. Flipping this isolates whether a crash comes from cross-map bot
// concurrency or from something unrelated.
std::atomic<bool> g_UseGlobalDecisionLock{ false };
std::mutex g_GlobalDecisionFallbackLock;

std::mutex& GetDecisionTickLockForPlayer(Player const* player)
{
    if (g_UseGlobalDecisionLock.load(std::memory_order_relaxed))
        return g_GlobalDecisionFallbackLock;

    uint64 key = 0;
    if (player)
        if (Map const* map = player->FindMap())
            key = (uint64(map->GetId()) << 32) | uint64(map->GetInstanceId());

    std::lock_guard<std::mutex> registryGuard(g_PlayerbotDecisionLockRegistryLock);
    std::unique_ptr<std::mutex>& lock = g_PlayerbotDecisionLockByMapInstance[key];
    if (!lock)
        lock = std::make_unique<std::mutex>();
    return *lock;
}
std::unordered_map<uint64, LifecycleCadenceTimePoint> g_NextPlayerbotInsigniaCheckTimeByGuid;
std::unordered_map<uint64, LifecycleCadenceTimePoint> g_PlayerbotInsigniaBreakableAuraFirstSeenTimeByGuid;
std::mutex g_PlayerbotInsigniaCheckLock;
std::unordered_set<uint64> g_StartupRevivedManagedBotGuids;
std::mutex g_StartupReviveLock;
bool g_StartupRevivePending = false;
uint32 g_LastForcedScmQueueSweepMs = 0;
constexpr uint32 PLAYERBOT_FORCED_SCM_QUEUE_SWEEP_THROTTLE_MS = 3000;

void EmitLifecycleGmDebug(Player const* player, std::string const& detail, uint32 throttleMs = 5000)
{
    (void)player;
    (void)detail;
    (void)throttleMs;
}

uint32 GetHumanInsigniaRacialSpell(uint8 classId)
{
    // Custom human racials mirror the five class-specific PvP insignia
    // variants granted via character_action - keep this mapping in lockstep
    // with the class-group CASE in that insert (Warrior/Hunter/Shaman = 89149,
    // Rogue/Warlock = 89148, Paladin/Priest = 89150, Mage = 89151, everything
    // else/Druid = 89152).
    switch (classId)
    {
        case CLASS_ROGUE:
        case CLASS_WARLOCK:
            return 89148;
        case CLASS_WARRIOR:
        case CLASS_HUNTER:
        case CLASS_SHAMAN:
            return 89149;
        case CLASS_PALADIN:
        case CLASS_PRIEST:
            return 89150;
        case CLASS_MAGE:
            return 89151;
        default: // Druid and anything else
            return 89152;
    }
}

bool HasClassInsigniaBreakableAura(Player const* player)
{
    if (!player)
        return false;

    bool const rooted = player->HasUnitState(UNIT_STATE_ROOT) ||
        player->HasAuraType(SPELL_AURA_MOD_ROOT) ||
        player->HasAuraWithMechanic(1u << MECHANIC_ROOT);
    bool const snared = player->HasAuraType(SPELL_AURA_MOD_DECREASE_SPEED) ||
        player->HasAuraWithMechanic(1u << MECHANIC_SNARE);
    bool const stunned = player->HasUnitState(UNIT_STATE_STUNNED) ||
        player->HasAuraType(SPELL_AURA_MOD_STUN) ||
        player->HasAuraWithMechanic(1u << MECHANIC_STUN);
    bool const charmed = player->HasAuraType(SPELL_AURA_MOD_CHARM) ||
        player->HasAuraWithMechanic(1u << MECHANIC_CHARM);
    bool const feared = player->HasUnitState(UNIT_STATE_FLEEING) ||
        player->HasAuraType(SPELL_AURA_MOD_FEAR) ||
        player->HasAuraWithMechanic(1u << MECHANIC_FEAR);
    bool const polymorphed = player->IsPolymorphed() ||
        player->HasAuraWithMechanic(1u << MECHANIC_POLYMORPH);

    // Same per-class CC groupings as before, just re-keyed onto the five
    // groups that actually match the character_action spell grant (see
    // GetHumanInsigniaRacialSpell above) instead of a mismatched six-way
    // split with no catch-all default.
    switch (player->GetClass())
    {
        case CLASS_ROGUE:
        case CLASS_WARLOCK:
            return charmed || feared || polymorphed;
        case CLASS_WARRIOR:
        case CLASS_HUNTER:
        case CLASS_SHAMAN:
            return rooted || snared || stunned;
        case CLASS_PALADIN:
        case CLASS_PRIEST:
            return feared || polymorphed || stunned;
        case CLASS_MAGE:
            return feared || polymorphed || snared;
        default: // Druid and anything else
            return charmed || feared || stunned;
    }
}

bool IsPlayerbotInsigniaCheckReady(Player const* player)
{
    if (!player)
        return false;

    uint64 const playerGuid = player->GetGUID().GetRawValue();
    LifecycleCadenceTimePoint const now = LifecycleCadenceClock::now();

    std::lock_guard<std::mutex> lock(g_PlayerbotInsigniaCheckLock);
    LifecycleCadenceTimePoint& nextCheckTime = g_NextPlayerbotInsigniaCheckTimeByGuid[playerGuid];
    if (nextCheckTime > now)
        return false;

    nextCheckTime = now + PlayerbotInsigniaCheckInterval;
    return true;
}

bool HasPlayerbotInsigniaCcDelayElapsed(Player const* player, bool hasBreakableAura)
{
    if (!player)
        return false;

    uint64 const playerGuid = player->GetGUID().GetRawValue();
    LifecycleCadenceTimePoint const now = LifecycleCadenceClock::now();
    constexpr std::chrono::milliseconds insigniaUseDelay(500);

    std::lock_guard<std::mutex> lock(g_PlayerbotInsigniaCheckLock);
    if (!hasBreakableAura)
    {
        g_PlayerbotInsigniaBreakableAuraFirstSeenTimeByGuid.erase(playerGuid);
        return false;
    }

    auto insertResult = g_PlayerbotInsigniaBreakableAuraFirstSeenTimeByGuid.emplace(playerGuid, now);
    return now - insertResult.first->second >= insigniaUseDelay;
}

bool TryCastHumanInsigniaRacial(Player* player)
{
    uint32 const spellId = GetHumanInsigniaRacialSpell(player ? player->GetClass() : 0);
    if (!spellId || !player->HasSpell(spellId))
        return false;

    if (player->HasStealthAura())
        return false;

    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId);
    if (!spellInfo || player->GetSpellHistory()->HasCooldown(spellId))
        return false;

    SpellCastResult const castResult = player->CastSpell(player, spellId, CastSpellExtraArgs(TriggerCastFlags(TRIGGERED_IGNORE_GCD | TRIGGERED_IGNORE_CAST_IN_PROGRESS)));
    TC_LOG_DEBUG("playerbots.pvp.class",
        "Playerbot PvP human insignia racial attempt: guid={} spell={} result={}.",
        player->GetGUID().ToString(), spellId, uint32(castResult));
    return castResult == SPELL_CAST_OK;
}

// Unlike the insignia/Every Man for Himself fast path, Stoneform's trigger
// condition is "has a poison-dispel effect" (Blind included, since it is
// classified as poison-dispel here), not the generic loss-of-control mask -
// it cleanses poison/disease/bleed rather than breaking CC outright. It still
// needs the same triggered cast bypass to reliably go off while the poison
// in question (Blind) is simultaneously confusing the dwarf.
bool PlayerHasPoisonForDwarfStoneform(Player const* player)
{
    if (!player)
        return false;

    for (Unit::AuraApplicationMap::value_type const& appliedAura : player->GetAppliedAuras())
    {
        AuraApplication const* aurApp = appliedAura.second;
        SpellInfo const* spellInfo = aurApp ? aurApp->GetBase()->GetSpellInfo() : nullptr;
        if (spellInfo && (spellInfo->Dispel == DISPEL_POISON || spellInfo->Id == 2094)) // 2094 = Blind
            return true;
    }

    return false;
}

bool TryCastDwarfStoneformRacial(Player* player)
{
    constexpr uint32 stoneformSpellId = 20594;
    if (!player || !player->HasSpell(stoneformSpellId))
        return false;

    if (player->HasStealthAura())
        return false;

    if (player->GetSpellHistory()->HasCooldown(stoneformSpellId))
        return false;

    if (!PlayerHasPoisonForDwarfStoneform(player))
        return false;

    SpellCastResult const castResult = player->CastSpell(player, stoneformSpellId, CastSpellExtraArgs(TriggerCastFlags(TRIGGERED_IGNORE_GCD | TRIGGERED_IGNORE_CAST_IN_PROGRESS)));
    TC_LOG_DEBUG("playerbots.pvp.class",
        "Playerbot PvP dwarf stoneform racial attempt: guid={} spell={} result={}.",
        player->GetGUID().ToString(), stoneformSpellId, uint32(castResult));
    return castResult == SPELL_CAST_OK;
}

uint32 GetFirstOnUseItemSpell(ItemTemplate const* itemTemplate)
{
    if (!itemTemplate)
        return 0;

    for (uint8 i = 0; i < MAX_ITEM_PROTO_SPELLS; ++i)
    {
        _Spell const& spellData = itemTemplate->Spells[i];
        if (spellData.SpellId > 0 && spellData.SpellTrigger == ITEM_SPELLTRIGGER_ON_USE)
            return spellData.SpellId;
    }

    return 0;
}

uint32 ResolveKnownPlayerSpellInChain(Player const* player, uint32 spellId)
{
    if (!player || !spellId)
        return 0;

    if (playerbot::Forever::Active())
        return playerbot::Forever::KnownRank(player, spellId);

    SpellInfo const* baseSpellInfo = sSpellMgr->GetSpellInfo(spellId);
    if (!baseSpellInfo || !baseSpellInfo->GetFirstRankSpell())
        return 0;

    uint32 resolvedSpellId = 0;
    for (uint32 chainSpellId = baseSpellInfo->GetFirstRankSpell()->Id; chainSpellId != 0; chainSpellId = sSpellMgr->GetNextSpellInChain(chainSpellId))
    {
        if (player->HasSpell(chainSpellId))
            resolvedSpellId = chainSpellId;
    }

    return resolvedSpellId;
}

bool TryCastPriestSpiritOfRedemption(Player* player)
{
    if (!player)
        return false;

    playerbot::PvpCoreConfig const& config = playerbot::PvpCore::GetConfig();
    if (!config.moduleEnabled || !config.pvpCoreEnabled || !config.pvpClassSpellsEnabled)
        return false;

    if (!playerbot::IsManagedRandomBot(player) || !player->IsInWorld() || !player->IsAlive())
        return false;

    bool const inActiveBattleground = player->InBattleground() &&
        player->GetBattleground() &&
        player->GetBattleground()->GetStatus() == STATUS_IN_PROGRESS;
    bool const inActiveDuel = player->duel && player->duel->State == DUEL_STATE_IN_PROGRESS;
    if (!inActiveBattleground && !inActiveDuel)
        return false;

    if (player->GetClass() != CLASS_PRIEST || !player->HealthBelowPct(50))
        return false;

    if (player->HasAuraType(SPELL_AURA_SPIRIT_OF_REDEMPTION))
        return false;

    uint8 const activeSpec = player->GetActiveSpec();
    if (!player->HasTalent(kHolyPriestProfileTalentSpellId, activeSpec))
        return false;

    if (player->IsBeingTeleportedFar() || player->IsBeingTeleportedNear())
        return false;

    uint32 const spellId = ResolveKnownPlayerSpellInChain(player, kPriestSpiritOfRedemptionSpellId);
    SpellInfo const* spellInfo = spellId ? sSpellMgr->GetSpellInfo(spellId) : nullptr;
    if (!spellInfo || player->GetSpellHistory()->HasCooldown(spellId))
        return false;

    SpellCastResult const castResult = player->CastSpell(player, spellId, CastSpellExtraArgs(TriggerCastFlags(TRIGGERED_IGNORE_GCD | TRIGGERED_IGNORE_CAST_IN_PROGRESS)));
    TC_LOG_DEBUG("playerbots.pvp.class",
        "Playerbot PvP spirit of redemption fast-path attempt: guid={} spell={} result={}.",
        player->GetGUID().ToString(), spellId, uint32(castResult));
    return castResult == SPELL_CAST_OK;
}

void WhisperInsigniaDiagnostic(Player const* player, std::string const& detail)
{
    if (!player || !player->duel || !player->duel->Opponent)
        return;

    WorldSession const* observerSession = player->duel->Opponent->GetSession();
    if (!observerSession || !observerSession->IsGmDiagnosticEnabled(GmDiagnosticCategory::Playerbot))
        return;

    const_cast<Player*>(player)->Whisper("INSIGNIA DIAG: " + detail, LANG_UNIVERSAL, player->duel->Opponent);
}

bool IsLikelyInsigniaTrinketItem(Item const* item)
{
    if (!item)
        return false;

    // Known Classic PvP insignia IDs. Keep this intentionally broad so custom
    // class variants in either trinket slot can use the same fast path.
    switch (item->GetEntry())
    {
        case 18834: // Insignia of the Horde
        case 18846: // Insignia of the Horde
        case 18849: // Insignia of the Horde
        case 18850: // Insignia of the Horde
        case 18851: // Insignia of the Horde
        case 18852: // Insignia of the Horde
        case 18853: // Insignia of the Horde
        case 18854: // Insignia of the Alliance
        case 18856: // Insignia of the Alliance
        case 18857: // Insignia of the Alliance
        case 18858: // Insignia of the Alliance
        case 18859: // Insignia of the Alliance
        case 18862: // Insignia of the Alliance
        case 18863: // Insignia of the Alliance
            return true;
        default:
            break;
    }

    ItemTemplate const* itemTemplate = item->GetTemplate();
    if (!itemTemplate)
        return false;

    std::string const name = itemTemplate->Name1;
    return name.find("Insignia of the Horde") != std::string::npos ||
        name.find("Insignia of the Alliance") != std::string::npos;
}

bool TryUseEquippedInsigniaTrinketSlot(Player* player, EquipmentSlots slot)
{
    if (!player)
        return false;

    Item* trinket = player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
    if (!trinket)
        return false;

    if (!IsLikelyInsigniaTrinketItem(trinket))
        return false;

    if (player->CanUseItem(trinket) != EQUIP_ERR_OK)
    {
        WhisperInsigniaDiagnostic(player, "slot=" + std::to_string(uint32(slot)) +
            " item=" + std::to_string(trinket->GetEntry()) + " result=item_unusable");
        return false;
    }

    uint32 const spellId = GetFirstOnUseItemSpell(trinket->GetTemplate());
    SpellInfo const* spellInfo = spellId ? sSpellMgr->GetSpellInfo(spellId) : nullptr;
    if (!spellInfo)
    {
        WhisperInsigniaDiagnostic(player, "slot=" + std::to_string(uint32(slot)) +
            " item=" + std::to_string(trinket->GetEntry()) + " result=no_on_use_spell");
        return false;
    }

    if (player->GetSpellHistory()->HasCooldown(spellId) ||
        player->GetSpellHistory()->HasCooldown(spellInfo, trinket->GetEntry()) ||
        player->GetSpellHistory()->HasGlobalCooldown(spellInfo))
        return false;

    SpellCastResult const castResult = player->CastSpell(player, spellId,
        CastSpellExtraArgs(TriggerCastFlags(TRIGGERED_IGNORE_GCD | TRIGGERED_IGNORE_CAST_IN_PROGRESS)).SetCastItem(trinket));

    TC_LOG_DEBUG("playerbots.pvp.class",
        "Playerbot PvP insignia trinket attempt: guid={} item={} spell={} slot={} result={}.",
        player->GetGUID().ToString(), trinket->GetEntry(), spellId, uint32(slot), uint32(castResult));

    WhisperInsigniaDiagnostic(player, "slot=" + std::to_string(uint32(slot)) +
        " item=" + std::to_string(trinket->GetEntry()) + " spell=" + std::to_string(spellId) +
        " result=" + std::to_string(uint32(castResult)));

    return castResult == SPELL_CAST_OK;
}

bool TryUseEquippedInsigniaTrinket(Player* player)
{
    if (!player)
        return false;

    // Check both trinket slots. The previous implementation only checked
    // EQUIPMENT_SLOT_TRINKET2 (slot 13), so a bot wearing item 18834 in the
    // top trinket slot (EQUIPMENT_SLOT_TRINKET1 / slot 12) never attempted it.
    if (TryUseEquippedInsigniaTrinketSlot(player, EQUIPMENT_SLOT_TRINKET1))
        return true;

    return TryUseEquippedInsigniaTrinketSlot(player, EQUIPMENT_SLOT_TRINKET2);
}

bool TryUsePlayerbotInsigniaBreaker(Player* player)
{
    if (!player)
        return false;

    playerbot::PvpCoreConfig const& config = playerbot::PvpCore::GetConfig();
    if (!config.moduleEnabled || !config.pvpCoreEnabled || !config.pvpClassSpellsEnabled)
        return false;

    if ((!playerbot::IsManagedRandomBot(player) && !playerbot::PlayerbotObcCloneManager::IsActiveClone(player)) ||
        !player->IsInWorld() || !player->IsAlive())
        return false;

    bool const inActiveBattleground = player->InBattleground() &&
        player->GetBattleground() &&
        player->GetBattleground()->GetStatus() == STATUS_IN_PROGRESS;
    bool const inActiveDuel = player->duel && player->duel->State == DUEL_STATE_IN_PROGRESS;
    if (!inActiveBattleground && !inActiveDuel)
        return false;

    if (player->IsBeingTeleportedFar() || player->IsBeingTeleportedNear())
        return false;

    if (!IsPlayerbotInsigniaCheckReady(player))
        return false;

    bool const hasBreakableAura = HasClassInsigniaBreakableAura(player);
    if (!HasPlayerbotInsigniaCcDelayElapsed(player, hasBreakableAura))
        return false;

    // Humans use the custom class-specific insignia racial from
    // GetHumanInsigniaRacialSpell() instead of looking for an equipped PvP
    // trinket. This keeps the same 500ms CC delay/cooldown-safe fast path,
    // but does not require a physical Insignia item in either trinket slot.
    if (player->GetRace() == RACE_HUMAN)
        return TryCastHumanInsigniaRacial(player);

    return TryUseEquippedInsigniaTrinket(player);
}

// Stoneform's trigger (poison-dispel presence) does not overlap with the
// generic loss-of-control mask HasClassInsigniaBreakableAura checks, so it
// cannot share TryUsePlayerbotInsigniaBreaker's gate - a plain poison DoT
// with no confuse component would never open that gate, and this needs to
// fire for those too. This mirrors that function's own preamble instead.
bool TryUsePlayerbotStoneformBreaker(Player* player)
{
    if (!player)
        return false;

    playerbot::PvpCoreConfig const& config = playerbot::PvpCore::GetConfig();
    if (!config.moduleEnabled || !config.pvpCoreEnabled || !config.pvpClassSpellsEnabled)
        return false;

    if ((!playerbot::IsManagedRandomBot(player) && !playerbot::PlayerbotObcCloneManager::IsActiveClone(player)) ||
        !player->IsInWorld() || !player->IsAlive())
        return false;

    if (player->GetRace() != RACE_DWARF)
        return false;

    bool const inActiveBattleground = player->InBattleground() &&
        player->GetBattleground() &&
        player->GetBattleground()->GetStatus() == STATUS_IN_PROGRESS;
    bool const inActiveDuel = player->duel && player->duel->State == DUEL_STATE_IN_PROGRESS;
    if (!inActiveBattleground && !inActiveDuel)
        return false;

    if (player->IsBeingTeleportedFar() || player->IsBeingTeleportedNear())
        return false;

    return TryCastDwarfStoneformRacial(player);
}

enum class LifecycleObservationReason : uint8
{
    GateDisabled = 0,
    CadenceThrottled,
    InvalidPlayerState,
    NoLifecycleHooksActive,
    BattlegroundLifecycleExecuted,
    ArenaLifecycleExecuted
};

struct LifecycleObservationCounters
{
    std::atomic<uint64> gateDisabled{ 0 };
    std::atomic<uint64> cadenceThrottled{ 0 };
    std::atomic<uint64> invalidPlayerState{ 0 };
    std::atomic<uint64> noLifecycleHooksActive{ 0 };
    std::atomic<uint64> battlegroundLifecycleExecuted{ 0 };
    std::atomic<uint64> arenaLifecycleExecuted{ 0 };
};

LifecycleObservationCounters g_LifecycleObservationCounters;

struct RandomBotPopulationConfig
{
    bool enabled = false;
    bool dynamicWorldLoadEnabled = false;
    uint32 targetMin = 0;
    uint32 targetMax = 0;
    uint32 rebalanceIntervalMs = 15000;
    uint8 minLevel = 10;
    uint8 maxLevel = 80;
    uint8 allianceRatioPercent = 50;
    uint32 maxOnlineBotsPerAccount = 0;
    uint32 selectionHistorySize = 48;
    ManagedBotAccountIds botAccountIds;
};

struct RandomBotPoolCandidate
{
    uint32 lowGuid = 0;
    uint32 account = 0;
    uint8 level = 1;
    uint8 race = 0;
    uint16 atLoginFlags = 0;
};

struct RandomBotPopulationState
{
    RandomBotPopulationConfig config;
    bool runtimeEnabled = false;
    bool startupBootstrapDone = false;
    bool rebalanceRequested = false;
    bool humanZoneSnapshotInitialized = false;
    uint32 rebalanceTimerMs = 0;
    uint64 rebalanceEpoch = 0;
    uint64 rebalanceTicks = 0;
    uint64 loginAttempts = 0;
    uint64 loginSuccess = 0;
    uint64 logoutAttempts = 0;
    uint64 logoutSuccess = 0;
    uint64 skippedSafetyRealPlayers = 0;
    uint64 skippedNoCandidatePool = 0;
    uint64 skippedIntegrationGap = 0;
    uint64 lastRebalanceUnixTime = 0;
    std::deque<uint32> recentSelectedLowGuids;
    std::unordered_set<uint32> recentSelectedLowGuidSet;
    std::unordered_set<uint32> lastHumanZones;
};

RandomBotPopulationState g_RandomPopulation;
std::mutex g_RandomPopulationLock;

bool IsNoOp(playerbot::BattlegroundLifecycleContext const& context)
{
    return context.queueOperation == playerbot::QueueOperationType::None &&
        context.invitationResponse == playerbot::InvitationResponseType::None &&
        !context.shouldHandleInProgressStatus;
}

bool IsNoOp(playerbot::ArenaLifecycleContext const& context)
{
    return context.queueOperation == playerbot::QueueOperationType::None &&
        context.teamInteraction == playerbot::ArenaTeamInteractionType::None;
}

void ObserveLifecycleReason(LifecycleObservationReason reason, ObjectGuid const& guid)
{
    char const* reasonLabel = "unknown";
    uint64 total = 0;

    switch (reason)
    {
        case LifecycleObservationReason::GateDisabled:
            total = ++g_LifecycleObservationCounters.gateDisabled;
            reasonLabel = "gate-disabled";
            break;
        case LifecycleObservationReason::CadenceThrottled:
            total = ++g_LifecycleObservationCounters.cadenceThrottled;
            reasonLabel = "cadence-throttled";
            break;
        case LifecycleObservationReason::InvalidPlayerState:
            total = ++g_LifecycleObservationCounters.invalidPlayerState;
            reasonLabel = "invalid-player-state";
            break;
        case LifecycleObservationReason::NoLifecycleHooksActive:
            total = ++g_LifecycleObservationCounters.noLifecycleHooksActive;
            reasonLabel = "no-lifecycle-hooks-active";
            break;
        case LifecycleObservationReason::BattlegroundLifecycleExecuted:
            total = ++g_LifecycleObservationCounters.battlegroundLifecycleExecuted;
            reasonLabel = "battleground-lifecycle-executed";
            break;
        case LifecycleObservationReason::ArenaLifecycleExecuted:
            total = ++g_LifecycleObservationCounters.arenaLifecycleExecuted;
            reasonLabel = "arena-lifecycle-executed";
            break;
        default:
            break;
    }

    (void)reasonLabel;
    (void)guid;
    (void)total;
}

void LogLifecycleBranchSummary(ObjectGuid const& guid, char const* branchLabel)
{
    (void)guid;
    (void)branchLabel;
}

bool CanProcessPlayerLifecycle(Player const* player)
{
    if (!player)
    {
        ObserveLifecycleReason(LifecycleObservationReason::InvalidPlayerState, ObjectGuid::Empty);
        return false;
    }

    ObjectGuid const guid = player->GetGUID();

    if (!IsLifecycleGateEnabled())
    {
        ObserveLifecycleReason(LifecycleObservationReason::GateDisabled, guid);
        TC_LOG_DEBUG("playerbots.pvp.lifecycle",
            "Lifecycle blocked: guid={} reason=gate-disabled",
            guid.ToString());
        EmitLifecycleGmDebug(player, "can-process=no gate-disabled");
        return false;
    }

    if (!playerbot::IsManagedRandomBot(player))
    {
        ObserveLifecycleReason(LifecycleObservationReason::GateDisabled, guid);
        TC_LOG_DEBUG("playerbots.pvp.lifecycle",
            "Lifecycle blocked: guid={} reason=unmanaged-bot",
            guid.ToString());
        EmitLifecycleGmDebug(player, "can-process=no unmanaged-bot");
        return false;
    }

    // A duel is the one PvP fight the persistent lifecycle does not own the
    // queueing side of, and nothing else fights it: the PvE tick hands the bot
    // over the moment player->duel exists. Without this pass the bot accepted
    // the duel and kept walking wherever it was going. ProcessLifecycleEntryPoint
    // stops after the duel and class-spell passes for these bots, so letting
    // them through does not start any queueing.
    if (!IsPersistentLifecycleEnabled() && !player->duel)
    {
        ObserveLifecycleReason(LifecycleObservationReason::GateDisabled, guid);
        TC_LOG_DEBUG("playerbots.pvp.lifecycle",
            "Lifecycle blocked: guid={} reason=persistent-bot-gate-disabled",
            guid.ToString());
        EmitLifecycleGmDebug(player, "can-process=no persistent-bot-gate-disabled");
        return false;
    }

    if (!player->IsInWorld())
    {
        ObserveLifecycleReason(LifecycleObservationReason::InvalidPlayerState, guid);
        TC_LOG_DEBUG("playerbots.pvp.lifecycle",
            "Lifecycle blocked: guid={} reason=not-in-world",
            guid.ToString());
        EmitLifecycleGmDebug(player, "can-process=no not-in-world");
        return false;
    }

    if (player->IsBeingTeleported())
    {
        bool const hasPendingTeleportAck = player->IsBeingTeleportedFar() || player->IsBeingTeleportedNear();
        if (hasPendingTeleportAck)
        {
            ObserveLifecycleReason(LifecycleObservationReason::InvalidPlayerState, guid);
            TC_LOG_DEBUG("playerbots.pvp.lifecycle",
                "Lifecycle blocked: guid={} reason=pending-teleport far={} near={} bgId={} inBg={}",
                guid.ToString(),
                player->IsBeingTeleportedFar() ? 1 : 0,
                player->IsBeingTeleportedNear() ? 1 : 0,
                player->GetBattlegroundId(),
                player->InBattleground() ? 1 : 0);
            return false;
        }

        TC_LOG_DEBUG("playerbots.pvp.lifecycle",
            "Lifecycle tolerated stale teleport flag: guid={} battlegroundId={} inBattleground={}",
            guid.ToString(), player->GetBattlegroundId(), player->InBattleground() ? 1 : 0);
    }

    uint64 const playerGuid = guid.GetRawValue();
    LifecycleCadenceTimePoint const now = LifecycleCadenceClock::now();
    std::lock_guard<std::mutex> cadenceLock(g_RandomBotLifecycleCadenceLock);
    LifecycleCadenceTimePoint& nextProcessTime = g_NextRandomBotLifecycleProcessTimeByGuid[playerGuid];

    bool const inActiveBattleground = player->InBattleground() &&
        player->GetBattleground() &&
        player->GetBattleground()->GetStatus() == STATUS_IN_PROGRESS;
    std::chrono::milliseconds const cadenceInterval = RandomBotLifecycleCadenceInterval;

    if (nextProcessTime > now)
    {
        ObserveLifecycleReason(LifecycleObservationReason::CadenceThrottled, guid);
        TC_LOG_DEBUG("playerbots.pvp.lifecycle",
            "Lifecycle blocked: guid={} reason=cadence-throttled waitMs={} cadenceMs={} bgActive={}",
            guid.ToString(), std::chrono::duration_cast<std::chrono::milliseconds>(nextProcessTime - now).count(),
            cadenceInterval.count(), inActiveBattleground ? 1 : 0);
        return false;
    }

    nextProcessTime = now + cadenceInterval;

    TC_LOG_DEBUG("playerbots.pvp.lifecycle",
        "Lifecycle allowed: guid={} inBg={} bgId={} inQueue={} teleport={} far={} near={}",
        guid.ToString(),
        player->InBattleground() ? 1 : 0,
        player->GetBattlegroundId(),
        player->InBattlegroundQueue() ? 1 : 0,
        player->IsBeingTeleported() ? 1 : 0,
        player->IsBeingTeleportedFar() ? 1 : 0,
        player->IsBeingTeleportedNear() ? 1 : 0);

    return true;
}

bool ConsumeCloneClassDecisionCadence(Player const* player)
{
    if (!player)
        return false;

    LifecycleCadenceTimePoint const now = LifecycleCadenceClock::now();
    std::lock_guard<std::mutex> cadenceLock(g_RandomBotLifecycleCadenceLock);
    LifecycleCadenceTimePoint& nextProcessTime = g_NextRandomBotLifecycleProcessTimeByGuid[player->GetGUID().GetRawValue()];
    if (nextProcessTime > now)
        return false;

    nextProcessTime = now + RandomBotLifecycleCadenceInterval;
    return true;
}

// The in-progress battleground decision tick runs from every Player::Update.
// Its values/tactical/class evaluation walks the map player list several
// times (some checks with line-of-sight raycasts), so at 40v40 that is an
// O(bots x players) cost on every world tick. 100ms keeps combat and
// movement decisions visually indistinguishable from per-tick evaluation
// while dividing that work by the tick-rate multiple. The first evaluation
// is staggered by GUID so the bots do not all decide on the same world tick.
bool ConsumeBattlegroundFastTickCadence(Player const* player)
{
    if (!player)
        return false;

    uint64 const rawGuid = player->GetGUID().GetRawValue();
    LifecycleCadenceTimePoint const now = LifecycleCadenceClock::now();
    std::lock_guard<std::mutex> cadenceLock(g_RandomBotLifecycleCadenceLock);
    auto const [itr, inserted] = g_NextBattlegroundFastTickTimeByGuid.try_emplace(rawGuid, now);
    if (inserted)
    {
        itr->second = now + std::chrono::milliseconds(rawGuid % uint64(RandomBotBattlegroundFastTickInterval.count()));
        return false;
    }

    if (itr->second > now)
        return false;

    itr->second = now + RandomBotBattlegroundFastTickInterval;
    return true;
}

// TEMPORARY (2026-10-16), remove once answered: where a clone's tick goes while
// a Buffle Shuffle has its gates shut between rounds. A warlock clone summoned its
// demon before round 1 and never between rounds; each line names the step that
// ended the tick, or what the bot decided and what came of it. Clones only,
// between rounds only, one line per bot and step every two seconds.
void LogShuffleBetweenRounds(Player* player, char const* stage, std::string const& detail = std::string())
{
    if (!player || !playerbot::PlayerbotObcCloneManager::IsActiveClone(player) || !player->InBattleground())
        return;

    Battleground const* battleground = player->GetBattleground();
    if (!battleground || !battleground->IsSoloShuffle() || !battleground->IsBetweenRounds())
        return;

    {
        static std::mutex throttleLock;
        static std::unordered_map<std::string, uint32> lastLoggedMs;
        uint32 const nowMs = GameTime::GetGameTimeMS();
        std::lock_guard<std::mutex> guard(throttleLock);
        if (lastLoggedMs.size() > 4096)
            lastLoggedMs.clear();

        uint32& last = lastLoggedMs[std::to_string(player->GetGUID().GetCounter()) + stage];
        if (last && nowMs - last < 2000)
            return;
        last = nowMs;
    }

    Pet const* pet = player->GetPet();
    std::string const petState = !pet ? std::string("none") :
        (std::to_string(pet->GetEntry()) + (pet->IsAlive() ? "" : " dead"));
    TC_LOG_INFO("playerbots.pvp.lifecycle",
        "Shuffle between rounds: {} ({}) class {} instance {} stage={} alive={} prep={} pet={} combat={} rooted={} casting={} mana={}/{}{}{}",
        Battleground::GetPlayerDisplayName(player), player->GetGUID().GetCounter(), uint32(player->GetClass()),
        battleground->GetInstanceID(), stage, player->IsAlive() ? 1 : 0, player->HasAura(SPELL_ARENA_PREPARATION) ? 1 : 0,
        petState, player->IsInCombat() ? 1 : 0, player->HasUnitState(UNIT_STATE_ROOT) ? 1 : 0,
        player->IsNonMeleeSpellCast(false, false, true) ? 1 : 0, player->GetPower(POWER_MANA), player->GetMaxPower(POWER_MANA),
        detail.empty() ? "" : " ", detail);
}

void ProcessBattlegroundPlayerbotTick(Player* player)
{
    if (!player || !IsLifecycleGateEnabled())
        return;

    bool const activeClone = playerbot::PlayerbotObcCloneManager::IsActiveClone(player);
    if (!activeClone && !IsPersistentLifecycleEnabled())
        return;

    if (!playerbot::IsManagedRandomBot(player) && !activeClone)
        return;

    if (!player->IsInWorld() || !player->InBattleground())
        return;

    Battleground* battleground = player->GetBattleground();
    if (!battleground)
        return;

    if (player->IsBeingTeleportedFar() || player->IsBeingTeleportedNear())
    {
        LogShuffleBetweenRounds(player, "teleporting");
        return;
    }

    if (battleground->GetStatus() == STATUS_WAIT_JOIN)
    {
        // The preparation aura prevents player damage, but an aggressive pet
        // can still acquire an enemy or retain a command issued by a stale
        // combat context. Enforce the closed-gates invariant on every bot tick.
        if (Pet* pet = player->GetPet(); pet && pet->IsAlive() &&
            (pet->GetVictim() || pet->IsInCombat() || pet->HasUnitState(UNIT_STATE_CHASE | UNIT_STATE_CHASE_MOVE)))
        {
            if (CharmInfo* charmInfo = pet->GetCharmInfo())
            {
                charmInfo->SetIsCommandAttack(false);
                charmInfo->SetIsAtStay(false);
                charmInfo->SetIsCommandFollow(true);
                charmInfo->SetCommandState(COMMAND_FOLLOW);
            }
            pet->AttackStop();
            pet->CombatStop(true);
            if (MotionMaster* motionMaster = pet->GetMotionMaster())
                motionMaster->Clear(MOTION_SLOT_ACTIVE);
        }
    }

    // Persistent bots reach preparation through the normal lifecycle below.
    // Transient custom-game copies return before that lifecycle ownership, so
    // explicitly run their ordinary preparation decision graph while arena or
    // battleground gates are closed. Do not run tactical/movement actions here.
    if (battleground->GetStatus() == STATUS_WAIT_JOIN)
    {
        if (!activeClone || !ConsumeCloneClassDecisionCadence(player))
            return;

        playerbot::PvpValues const prepValues = playerbot::PvpCore::CollectValues(player);
        playerbot::PvpClassSpellContext const prepContext = playerbot::PvpCore::BuildClassSpellContext(player, prepValues);
        playerbot::PvpClassActions::Execute(player, prepContext);
        return;
    }

    if (battleground->GetStatus() != STATUS_IN_PROGRESS)
        return;

    LogShuffleBetweenRounds(player, "tick");

    if (!ConsumeBattlegroundFastTickCadence(player))
        return;

    // Run before the crowd-control pause below: a stun that interrupted a
    // leap/knockback arc is exactly when a bot is left hanging mid-air. When
    // recovery fires it issues a near teleport; end this tick so no movement
    // launches from the stale mid-air position before the teleport is acked.
    if (RecoverAirborneStrandedBot(player))
    {
        LogShuffleBetweenRounds(player, "airborne-recovery");
        return;
    }

    // Release the preparation-room movement root before selecting the first
    // live tactical order. Previously the gate-opening tick could install a
    // PointMovementGenerator while the persistent bot was still rooted, then
    // unroot it only after tactical and class movement had already run.
    playerbot::BattlegroundLifecycleContext inProgressContext;
    inProgressContext.lifecycleEnabled = true;
    inProgressContext.queueOperation = playerbot::QueueOperationType::None;
    inProgressContext.invitationResponse = playerbot::InvitationResponseType::None;
    inProgressContext.shouldHandleInProgressStatus = true;
    playerbot::BattlegroundLifecycleActions::Execute(player, inProgressContext);

    // The normal class decision graph is deliberately skipped while crowd
    // controlled. Run the BM hunter's universal control break before that gate,
    // including roots/snares that do not pause the lifecycle tick.
    if (TryHunterBestialWrathOutOfControl(player))
    {
        EmitLifecycleGmDebug(player, "bg-fasttick escaped crowd-control with Bestial Wrath", 1000);
        return;
    }

    if (IsCrowdControlledForLifecyclePause(player))
    {
        LogShuffleBetweenRounds(player, "cc-pause");
        ClearActiveMovementForControlLoss(player);
        bool const didBlink = TryMageBlinkOutOfControl(player);
        EmitLifecycleGmDebug(player, didBlink ? "bg-fasttick escaped crowd-control with Blink" : "bg-fasttick paused crowd-controlled", 1000);
        return;
    }

    playerbot::PvpValues const values = playerbot::PvpCore::CollectValues(player);
    playerbot::BattlegroundTacticalContext const tacticalContext = playerbot::PvpCore::BuildBattlegroundTacticalContext(player, values);
    playerbot::BattlegroundTacticalActions::Execute(player, tacticalContext);
    playerbot::PvpClassSpellContext const classContext = playerbot::PvpCore::BuildClassSpellContext(player, values);
    MotionMaster* motionMaster = player->GetMotionMaster();
    bool const movementIdle = !motionMaster || motionMaster->GetCurrentMovementGeneratorType() == IDLE_MOTION_TYPE;
    bool const shouldForceClassMovementTick = classContext.classSpellsEnabled &&
        classContext.shouldExecute &&
        classContext.movementDirective != playerbot::PvpClassSpellContext::MovementDirective::None &&
        movementIdle;
    bool const shouldForcePetSpellTick = classContext.classSpellsEnabled &&
        classContext.shouldExecute &&
        playerbot::PvpClassActions::IsPetSpellAction(player, classContext);
    // An interrupt the reaction model just released goes out now. Left to the
    // class decision cadence it would land anywhere up to half a second late -
    // more noise than a bot's whole reaction jitter, so players could never
    // learn a bot's timing to fake it out.
    bool const shouldForceInterruptPress = classContext.classSpellsEnabled &&
        playerbot::PvpCore::IsInterruptPressDecision(player, classContext);
    // Combat has dropped on a bot that ran off to drink: it sits down now, not
    // half a second later when somebody may have caught up.
    bool const shouldForceDrink = classContext.classSpellsEnabled && classContext.shouldExecute && classContext.spellId &&
        !player->IsInCombat() && !player->IsInWater() && playerbot::PvpCore::IsRetreatingToDrink(player);

    // Persistent bots reach the full lifecycle below on its normal cadence.
    // Transient custom-game copies deliberately return before queue/lifecycle
    // ownership, so give only those copies an equivalent class-decision cadence
    // here instead of limiting them to autoattacks and movement/pet actions.
    bool const runCloneClassDecision = activeClone && ConsumeCloneClassDecisionCadence(player);

    if (runCloneClassDecision || shouldForceClassMovementTick || shouldForcePetSpellTick || shouldForceInterruptPress || shouldForceDrink)
    {
        bool const executed = playerbot::PvpClassActions::Execute(player, classContext);
        LogShuffleBetweenRounds(player, "decision", Trinity::StringFormat(
            "gate={} exec={} action={} spell={} reason={} returned={} status={}",
            classContext.classSpellsEnabled ? 1 : 0, classContext.shouldExecute ? 1 : 0,
            classContext.actionName ? classContext.actionName : "none", classContext.spellId,
            classContext.reason ? classContext.reason : "none", executed ? 1 : 0,
            playerbot::PvpClassActions::GetLastExecutionStatus(player)));
    }
}

bool TryFinalizePendingVirtualPlayerTeleport(Player* player)
{
    if (!player || (!playerbot::IsManagedRandomBot(player) &&
        !playerbot::PlayerbotObcCloneManager::IsActiveClone(player)))
        return false;

    WorldSession* session = player->GetSession();
    if (!session || (!session->IsVirtualSession() && !session->IsTransientPlayerSession()))
        return false;

    bool finalizedTeleport = false;

    if (player->IsBeingTeleportedFar())
    {
        TC_LOG_DEBUG("playerbots.pvp.lifecycle",
            "Playerbot lifecycle pre-check teleport finalization: guid={} type=far.",
            player->GetGUID().ToString());
        session->HandleMoveWorldportAck();
        finalizedTeleport = true;
    }

    if (player->IsBeingTeleportedNear())
    {
        TC_LOG_DEBUG("playerbots.pvp.lifecycle",
            "Playerbot lifecycle pre-check teleport finalization: guid={} type=near.",
            player->GetGUID().ToString());

        player->StopMoving();
        if (MotionMaster* motionMaster = player->GetMotionMaster())
            motionMaster->Clear();

        WorldPacket teleportAck(MSG_MOVE_TELEPORT_ACK, 20);
        teleportAck << player->GetPackGUID();
        teleportAck << uint32(0);
        teleportAck << uint32(0);
        session->HandleMoveTeleportAck(teleportAck);

        if (player->IsBeingTeleportedNear())
        {
            uint32 const oldZone = player->GetZoneId();
            WorldLocation dest = player->GetTeleportDest();
            float safeDestZ = dest.GetPositionZ();
            player->UpdateAllowedPositionZ(dest.GetPositionX(), dest.GetPositionY(), safeDestZ);
            dest.Relocate(dest.GetPositionX(), dest.GetPositionY(), safeDestZ, dest.GetOrientation());
            player->SetSemaphoreTeleportNear(false);
            player->UpdatePosition(dest, true);

            uint32 newZone = 0;
            uint32 newArea = 0;
            player->GetZoneAndAreaId(newZone, newArea);
            player->UpdateZone(newZone, newArea);

            if (oldZone != newZone)
            {
                if (player->pvpInfo.IsHostile)
                    player->CastSpell(player, 2479, true);
                else if (player->IsPvP() && !player->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_IN_PVP))
                    player->UpdatePvP(false, false);
            }

            player->ResummonPetTemporaryUnSummonedIfAny();
            player->ProcessDelayedOperations();
        }

        finalizedTeleport = true;
    }

    return finalizedTeleport;
}

void RecoverManagedVirtualBotTeleports(ManagedBotAccountIds const& botAccounts)
{
    std::vector<ObjectGuid> managedTeleportGuids;
    {
        std::shared_lock<std::shared_mutex> lock(*HashMapHolder<Player>::GetLock());
        for (auto const& [guid, player] : ObjectAccessor::GetPlayers())
        {
            if (!player || !IsManagedRandomBotImpl(player, botAccounts))
                continue;

            WorldSession const* session = player->GetSession();
            if (!session || !session->IsVirtualSession())
                continue;

            // Near teleports are completed by ProcessPlayerLifecycle on the
            // player's map-update thread so no world-thread recovery can race
            // the following combat/movement tick. Far transfers may remove the
            // player from normal map updates and still require world recovery.
            if (!player->IsBeingTeleportedFar())
                continue;

            managedTeleportGuids.push_back(guid);
        }
    }

    for (ObjectGuid const& guid : managedTeleportGuids)
        if (Player* player = ObjectAccessor::FindConnectedPlayer(guid))
            TryFinalizePendingVirtualPlayerTeleport(player);
}

void TryReviveManagedBotAfterStartup(Player* player)
{
    if (!player || !playerbot::IsManagedRandomBot(player))
        return;

    bool shouldAttemptRevive = false;
    {
        std::lock_guard<std::mutex> startupReviveLock(g_StartupReviveLock);
        if (!g_StartupRevivePending)
            return;

        auto const [_, inserted] = g_StartupRevivedManagedBotGuids.emplace(player->GetGUID().GetRawValue());
        shouldAttemptRevive = inserted;
    }

    if (!shouldAttemptRevive || player->IsAlive())
        return;

    player->ResurrectPlayer(1.0f);
    TC_LOG_INFO("playerbots.population", "Startup managed bot revive applied: guid={}", player->GetGUID().ToString());
}

bool IsChromieWhisperFacade(Player const* player)
{
    if (!player)
        return false;

    std::string const& name = player->GetName();
    return name == "Chromie" || name == "Chromi";
}

uint32 ResolvePlayerAccountId(Player const* player)
{
    if (!player)
        return 0;

    if (WorldSession const* session = player->GetSession())
        return session->GetAccountId();

    return sCharacterCache->GetCharacterAccountIdByGuid(player->GetGUID());
}

bool IsManagedRandomBotImpl(Player const* player, ManagedBotAccountIds const& botAccounts)
{
    if (!player)
        return false;

    if (IsChromieWhisperFacade(player))
        return false;

    if (WorldSession const* session = player->GetSession())
    {
        // In-memory clone players and temporary database-only clone sources
        // deliberately use socketless sessions, but they are not managed
        // playerbots.  Sending them through login/teleport recovery assumes
        // account, social, and other runtime state that transient players do
        // not own.
        if (session->IsTransientPlayerSession())
            return false;

        if (session->IsVirtualSession())
            return true;
    }

    if (botAccounts.empty())
        return false;

    uint32 const accountId = ResolvePlayerAccountId(player);
    if (!accountId || !std::binary_search(botAccounts.begin(), botAccounts.end(), accountId))
        return false;

    // BotAccountIds remains an explicit allow-list for non-virtual sessions.
    return true;
}

ManagedBotAccountIds GetManagedBotAccountIdsSnapshot()
{
    std::lock_guard<std::mutex> lock(g_RandomPopulationLock);
    return g_RandomPopulation.config.botAccountIds;
}

bool IsRandomBotCandidate(Player const* player, ManagedBotAccountIds const& botAccounts)
{
    if (playerbot::PlayerbotObcCloneManager::IsActiveClone(player))
        return false;

    return IsManagedRandomBotImpl(player, botAccounts);
}

bool ShouldEmitRebalanceErrorDiagnostics(RandomBotPopulationState const& state)
{
    return state.rebalanceTicks <= 10 || (state.rebalanceTicks % 50) == 0;
}

struct OnlineRandomBotMetrics
{
    uint32 total = 0;
    uint32 alliance = 0;
    uint32 horde = 0;
    std::vector<ObjectGuid> guids;
};

struct HumanPopulationMetrics
{
    uint32 total = 0;
    std::unordered_set<uint32> zones;
};

bool IsRealHumanForPopulation(Player const* player, ManagedBotAccountIds const& botAccounts)
{
    if (!player || !player->IsInWorld())
        return false;

    WorldSession const* session = player->GetSession();
    if (!session || session->IsVirtualSession() || session->IsTransientPlayerSession())
        return false;

    return !IsManagedRandomBotImpl(player, botAccounts);
}

HumanPopulationMetrics CollectHumanPopulationMetrics(ManagedBotAccountIds const& botAccounts)
{
    HumanPopulationMetrics metrics;
    std::shared_lock<std::shared_mutex> lock(*HashMapHolder<Player>::GetLock());
    for (auto const& [guid, player] : ObjectAccessor::GetPlayers())
    {
        (void)guid;
        if (!IsRealHumanForPopulation(player, botAccounts))
            continue;

        // A tournament character still takes its share of the world budget -
        // it is a login like any other - but draws no bots to its zone: they
        // ignore it.
        ++metrics.total;
        if (Tournament::IsTournamentCharacter(player))
            continue;

        if (uint32 const zoneId = player->GetZoneId())
            metrics.zones.insert(zoneId);
    }

    return metrics;
}

bool HasAnyRealHumanInterestInBattleground(BattlegroundTypeId targetBgType, ManagedBotAccountIds const& botAccounts)
{
    if (targetBgType == BATTLEGROUND_TYPE_NONE)
        return false;

    BattlegroundQueueTypeId const targetQueueType = BattlegroundMgr::BGQueueTypeId(targetBgType, 0);
    TC_LOG_ERROR("playerbots.population",
        "DIAG startup-hang: Begin HasAnyRealHumanInterestInBattleground bgTypeId={} botAccounts={}.",
        uint32(targetBgType), botAccounts.size());

    std::shared_lock<std::shared_mutex> lock(*HashMapHolder<Player>::GetLock());
    uint32 scannedParticipants = 0;
    for (auto const& [guid, participant] : ObjectAccessor::GetPlayers())
    {
        ++scannedParticipants;
        if (!participant)
            continue;

        WorldSession const* session = participant->GetSession();
        bool const isVirtualSession = session && session->IsVirtualSession();
        if (isVirtualSession || IsManagedRandomBotImpl(participant, botAccounts))
            continue;

        // The fleet follows the same pool rule everybody else does - forced into
        // the tournament pool at the tournament level, in the world pool below
        // it - so only somebody it can never be matched with is skipped here.
        if (!Tournament::IsReachableByWorldBots(participant))
            continue;

        if (participant->InBattleground() && participant->GetBattlegroundTypeId() == targetBgType &&
            participant->GetBattleground() && !participant->GetBattleground()->IsCustomGame())
        {
            TC_LOG_ERROR("playerbots.population",
                "DIAG startup-hang: Human battleground interest found from active participant guid={} bgTypeId={} scanned={}.",
                participant->GetGUID().ToString(), uint32(targetBgType), scannedParticipants);
            return true;
        }

        for (uint8 i = 0; i < PLAYER_MAX_BATTLEGROUND_QUEUES; ++i)
        {
            if (participant->GetBattlegroundQueueTypeId(i) == targetQueueType)
            {
                TC_LOG_ERROR("playerbots.population",
                    "DIAG startup-hang: Human battleground interest found from queue participant guid={} bgTypeId={} scanned={}.",
                    participant->GetGUID().ToString(), uint32(targetBgType), scannedParticipants);
                return true;
            }
        }
    }

    TC_LOG_ERROR("playerbots.population",
        "DIAG startup-hang: End HasAnyRealHumanInterestInBattleground bgTypeId={} scanned={} no-interest.",
        uint32(targetBgType), scannedParticipants);
    return false;
}

void ForceManagedScmQueueSweep(ManagedBotAccountIds const& botAccounts)
{
    // This sweep is the one place that reached the queue lifecycle without
    // going through CanProcessRandomBotLifecycle, so it was the one place that
    // never asked whether persistent bots take part in instanced PvP at all. It
    // calls BattlegroundLifecycleActions::Execute directly, twice, for every
    // managed bot online - which is why the fleet kept queueing for Scarlet
    // Chapel long after the realm had handed battlegrounds to transient clones.
    if (!IsPersistentLifecycleEnabled())
        return;

    constexpr BattlegroundTypeId kManagedBattleground = BATTLEGROUND_SCM;
    if (!HasAnyRealHumanInterestInBattleground(kManagedBattleground, botAccounts))
        return;

    uint32 const nowMs = GameTime::GetGameTimeMS();
    if (nowMs < g_LastForcedScmQueueSweepMs + PLAYERBOT_FORCED_SCM_QUEUE_SWEEP_THROTTLE_MS)
        return;

    g_LastForcedScmQueueSweepMs = nowMs;

    playerbot::BattlegroundLifecycleContext joinContext;
    joinContext.lifecycleEnabled = true;
    joinContext.queueOperation = playerbot::QueueOperationType::Join;
    joinContext.invitationResponse = playerbot::InvitationResponseType::None;
    joinContext.shouldHandleInProgressStatus = false;

    playerbot::BattlegroundLifecycleContext acceptContext;
    acceptContext.lifecycleEnabled = true;
    acceptContext.queueOperation = playerbot::QueueOperationType::None;
    acceptContext.invitationResponse = playerbot::InvitationResponseType::Accept;
    acceptContext.shouldHandleInProgressStatus = false;

    std::vector<ObjectGuid> managedGuids;
    {
        std::shared_lock<std::shared_mutex> lock(*HashMapHolder<Player>::GetLock());
        for (auto const& [guid, player] : ObjectAccessor::GetPlayers())
        {
            if (!player || !player->IsInWorld())
                continue;

            if (!IsManagedRandomBotImpl(player, botAccounts))
                continue;

            // The reactive SCM sweep must follow the same level-band policy
            // as the normal queue filler: pre-60 players use ordinary random
            // bots, and at 60 only the dedicated PvP-only pool may take part.
            if ((player->GetLevel() < 60) == playerbot::PveManager::IsPvpOnlyBot(player))
                continue;

            managedGuids.push_back(guid);
        }
    }

    for (ObjectGuid const& guid : managedGuids)
        if (Player* player = ObjectAccessor::FindConnectedPlayer(guid))
        {
            // A companion leveling with a human must not be yanked into the
            // battleground queue by the reactive sweep.
            if (playerbot::PveManager::IsExemptFromBattlegroundOrchestration(player))
                continue;

            playerbot::BattlegroundLifecycleActions::Execute(player, joinContext);
            playerbot::BattlegroundLifecycleActions::Execute(player, acceptContext);
        }
}

OnlineRandomBotMetrics CollectOnlineRandomBotMetrics(ManagedBotAccountIds const& botAccounts)
{
    OnlineRandomBotMetrics metrics;

    std::shared_lock<std::shared_mutex> lock(*HashMapHolder<Player>::GetLock());
    for (auto const& [guid, player] : ObjectAccessor::GetPlayers())
    {
        if (!IsRandomBotCandidate(player, botAccounts))
            continue;

        ++metrics.total;
        if (player->GetTeamId() == TEAM_ALLIANCE)
            ++metrics.alliance;
        else if (player->GetTeamId() == TEAM_HORDE)
            ++metrics.horde;

        metrics.guids.push_back(guid);
    }

    return metrics;
}

std::vector<RandomBotPoolCandidate> QueryOfflinePool(RandomBotPopulationConfig const& config)
{
    std::vector<RandomBotPoolCandidate> candidates;

    if (config.botAccountIds.empty())
        return candidates;

    std::string accountList;
    accountList.reserve(config.botAccountIds.size() * 6);
    for (uint32 accountId : config.botAccountIds)
    {
        if (!accountList.empty())
            accountList += ',';
        accountList += std::to_string(accountId);
    }

    QueryResult result = CharacterDatabase.PQuery(
        "SELECT guid, account, level, race, at_login FROM characters "
        "WHERE online = 0 AND account IN ({}) AND name NOT LIKE 'Obcc%' AND level >= {} AND level <= {}",
        accountList, config.minLevel, config.maxLevel);

    if (!result)
        return candidates;

    do
    {
        Field* fields = result->Fetch();
        RandomBotPoolCandidate candidate;
        candidate.lowGuid = fields[0].GetUInt32();
        candidate.account = fields[1].GetUInt32();
        candidate.level = fields[2].GetUInt8();
        candidate.race = fields[3].GetUInt8();
        candidate.atLoginFlags = fields[4].GetUInt16();

        // Player::LoadFromDB refuses a character that is waiting to be renamed,
        // so dispatching one only repeats a login that cannot succeed. Under the
        // dynamic world budget it would also count as a bot able to come online
        // and hold a real player's slot open for good (Lordros on Barracks+).
        if (config.dynamicWorldLoadEnabled && (candidate.atLoginFlags & AT_LOGIN_RENAME))
            continue;

        // `online = 0` is not proof a bot is offline. Every bot account holds
        // hundreds of characters online at once, and any writer that clears the
        // flag account-wide (stock LogoutPlayer did, for every bot logout) leaves
        // live siblings looking offline until their next save. Logging one of
        // those in again built a second Player for a live character - the
        // 2026-09-10 Barracks+ abort in Aura::UpdateTargetMap. The in-memory
        // player list is the truth.
        if (ObjectAccessor::FindConnectedPlayer(ObjectGuid::Create<HighGuid::Player>(candidate.lowGuid)))
            continue;

        candidates.push_back(candidate);
    }
    while (result->NextRow());

    return candidates;
}

std::unordered_map<uint32, uint32> QueryOnlineBotCountsByAccount(RandomBotPopulationConfig const& config)
{
    std::unordered_map<uint32, uint32> onlineByAccount;
    if (config.botAccountIds.empty())
        return onlineByAccount;

    std::string accountList;
    accountList.reserve(config.botAccountIds.size() * 6);
    for (uint32 accountId : config.botAccountIds)
    {
        if (!accountList.empty())
            accountList += ',';
        accountList += std::to_string(accountId);
    }

    QueryResult result = CharacterDatabase.PQuery(
        "SELECT account, COUNT(*) FROM characters WHERE online = 1 AND account IN ({}) GROUP BY account",
        accountList);
    if (!result)
        return onlineByAccount;

    do
    {
        Field* fields = result->Fetch();
        onlineByAccount[fields[0].GetUInt32()] = fields[1].GetUInt32();
    } while (result->NextRow());

    return onlineByAccount;
}

void TrackRecentSelection(RandomBotPopulationState& state, uint32 lowGuid)
{
    if (!lowGuid)
        return;

    uint32 const historyLimit = std::max<uint32>(state.config.selectionHistorySize, 1);

    if (state.recentSelectedLowGuidSet.find(lowGuid) == state.recentSelectedLowGuidSet.end())
    {
        state.recentSelectedLowGuids.push_back(lowGuid);
        state.recentSelectedLowGuidSet.insert(lowGuid);
    }

    while (state.recentSelectedLowGuids.size() > historyLimit)
    {
        uint32 const dropped = state.recentSelectedLowGuids.front();
        state.recentSelectedLowGuids.pop_front();
        state.recentSelectedLowGuidSet.erase(dropped);
    }
}

uint64 ComputeDeterministicCandidateScore(RandomBotPoolCandidate const& candidate, uint64 epoch, bool wasRecent)
{
    uint64 score = (static_cast<uint64>(candidate.lowGuid) * 2654435761ULL) ^ (epoch * 11400714819323198485ULL);
    score ^= static_cast<uint64>(candidate.account) << 17;
    score ^= static_cast<uint64>(candidate.level) << 9;
    if (wasRecent)
        score = std::numeric_limits<uint64>::max() - score;

    return score;
}

std::vector<RandomBotPoolCandidate> PickLoginCandidates(RandomBotPopulationState const& state,
    std::vector<RandomBotPoolCandidate> pool, uint32 requiredCount, uint32 currentAllianceOnline, uint32 currentHordeOnline,
    std::unordered_map<uint32, uint32> onlineByAccount, std::unordered_set<uint32> const& humanZones)
{
    if (!requiredCount || pool.empty())
        return {};

    std::unordered_map<uint32, uint8> priorityByGuid;
    priorityByGuid.reserve(pool.size());
    for (RandomBotPoolCandidate const& candidate : pool)
    {
        uint8 priority = 1;
        if (state.config.dynamicWorldLoadEnabled)
        {
            // Starter bots come back as 0 and are dropped below. Where the
            // character was last saved is deliberately not consulted: a
            // traveller logged out on a road through a starter zone is not one.
            uint32 const homeZone = playerbot::PveManager::GetWorldPopulationHomeZone(candidate.lowGuid);
            bool const homeZoneHasHuman = homeZone && humanZones.find(homeZone) != humanZones.end();
            priority = playerbot::PveManager::GetWorldPopulationLoginPriority(candidate.lowGuid, candidate.level,
                homeZoneHasHuman);
        }
        priorityByGuid[candidate.lowGuid] = priority;
    }

    pool.erase(std::remove_if(pool.begin(), pool.end(), [&](RandomBotPoolCandidate const& candidate)
    {
        return priorityByGuid[candidate.lowGuid] == 0;
    }), pool.end());

    std::stable_sort(pool.begin(), pool.end(), [&](RandomBotPoolCandidate const& left, RandomBotPoolCandidate const& right)
    {
        uint8 const leftPriority = priorityByGuid[left.lowGuid];
        uint8 const rightPriority = priorityByGuid[right.lowGuid];
        if (leftPriority != rightPriority)
            return leftPriority > rightPriority;

        bool const leftRecent = state.recentSelectedLowGuidSet.find(left.lowGuid) != state.recentSelectedLowGuidSet.end();
        bool const rightRecent = state.recentSelectedLowGuidSet.find(right.lowGuid) != state.recentSelectedLowGuidSet.end();
        uint64 const leftScore = ComputeDeterministicCandidateScore(left, state.rebalanceEpoch + 1, leftRecent);
        uint64 const rightScore = ComputeDeterministicCandidateScore(right, state.rebalanceEpoch + 1, rightRecent);
        return leftScore < rightScore;
    });

    std::vector<RandomBotPoolCandidate> selected;
    selected.reserve(std::min<uint32>(requiredCount, static_cast<uint32>(pool.size())));

    uint32 projectedAlliance = currentAllianceOnline;
    uint32 projectedHorde = currentHordeOnline;

    for (RandomBotPoolCandidate const& candidate : pool)
    {
        if (selected.size() >= requiredCount)
            break;

        TeamId const candidateTeam = Player::TeamForRace(candidate.race) == ALLIANCE ? TEAM_ALLIANCE : TEAM_HORDE;
        uint32 const totalProjected = projectedAlliance + projectedHorde;
        uint32 const alliancePercent = totalProjected ? static_cast<uint32>((projectedAlliance * 100) / totalProjected) : 50;

        bool shouldTake = true;
        if (candidateTeam == TEAM_ALLIANCE && alliancePercent > state.config.allianceRatioPercent + 10)
            shouldTake = false;
        if (candidateTeam == TEAM_HORDE && alliancePercent + 10 < state.config.allianceRatioPercent)
            shouldTake = false;

        if (!shouldTake)
            continue;

        if (state.config.maxOnlineBotsPerAccount > 0)
        {
            uint32 const onlineOnAccount = onlineByAccount[candidate.account];
            if (onlineOnAccount >= state.config.maxOnlineBotsPerAccount)
                continue;
            onlineByAccount[candidate.account] = onlineOnAccount + 1;
        }

        selected.push_back(candidate);
        if (candidateTeam == TEAM_ALLIANCE)
            ++projectedAlliance;
        else
            ++projectedHorde;
    }

    for (RandomBotPoolCandidate const& candidate : pool)
    {
        if (selected.size() >= requiredCount)
            break;

        auto const exists = std::find_if(selected.begin(), selected.end(), [&](RandomBotPoolCandidate const& value)
        {
            return value.lowGuid == candidate.lowGuid;
        });

        if (exists != selected.end())
            continue;

        selected.push_back(candidate);
    }

    return selected;
}

bool SupportsLoginOrchestration()
{
    return true;
}

uint32 AcquireVirtualSessionKeyForCandidate(uint32 lowGuid)
{
    // Use a reserved high-bit namespace and probe to avoid rare collisions when
    // multiple character GUIDs map to the same synthesized session key.
    constexpr uint32 kVirtualSessionNamespaceBit = 0x80000000u;
    constexpr uint32 kVirtualSessionProbeLimit = 64u;

    if (!lowGuid)
        return 0;

    uint32 candidateKey = kVirtualSessionNamespaceBit | lowGuid;
    for (uint32 probe = 0; probe < kVirtualSessionProbeLimit; ++probe)
    {
        if (!sWorld->FindSession(candidateKey))
            return candidateKey;

        ++candidateKey;
        if (!(candidateKey & kVirtualSessionNamespaceBit))
            candidateKey = kVirtualSessionNamespaceBit;
    }

    return 0;
}

bool TryLoginBotCharacter(RandomBotPoolCandidate const& candidate)
{
    if (!candidate.lowGuid || !candidate.account)
    {
        TC_LOG_DEBUG("playerbots.population", "Random bot login skipped due to invalid candidate payload (guidLow={}, account={}).",
            candidate.lowGuid, candidate.account);
        return false;
    }

    uint32 const virtualSessionKey = AcquireVirtualSessionKeyForCandidate(candidate.lowGuid);
    if (!virtualSessionKey)
    {
        TC_LOG_WARN("playerbots.population",
            "Random bot login skipped: failed to allocate a virtual session key (candidate guidLow={} account={}).",
            candidate.lowGuid, candidate.account);
        return false;
    }

    std::string accountName;
    if (!sAccountMgr->GetName(candidate.account, accountName))
    {
        TC_LOG_DEBUG("playerbots.population", "Random bot login failed: unable to resolve account name for account {} (candidate guidLow={}).",
            candidate.account, candidate.lowGuid);
        return false;
    }

    ObjectGuid const playerGuid = ObjectGuid::Create<HighGuid::Player>(candidate.lowGuid);
    int32 const realmId = static_cast<int32>(realm.Id.Realm);
    AccountTypes const security = static_cast<AccountTypes>(sAccountMgr->GetSecurity(candidate.account, realmId));
    uint8 const expansion = static_cast<uint8>(sWorld->getIntConfig(CONFIG_EXPANSION));
    WorldSession* session = new WorldSession(candidate.account, std::move(accountName), nullptr, security, expansion, 0, Minutes(0),
        LOCALE_enUS, 0, false);
    session->SetSessionMapKey(virtualSessionKey);
    sWorld->AddSession(session);
    session->AllowCharacterLogin(playerGuid);

    WorldPacket loginPacket(CMSG_PLAYER_LOGIN, 8);
    loginPacket << playerGuid;
    session->HandlePlayerLoginOpcode(loginPacket);

    // HandlePlayerLoginOpcode loads the character through an asynchronous query
    // holder. A null session player here means the login is pending, not that it
    // failed. The session update will materialize the player on a later world
    // tick; do not terminate the virtual session while that work is in flight.
    TC_LOG_INFO("playerbots.population", "Random bot login dispatched: guid={} guidLow={} account={} level={}.",
        playerGuid.ToString(), candidate.lowGuid, candidate.account, candidate.level);
    return true;
}

bool TryLogoutRandomBot(ObjectGuid const& guid)
{
    Player* player = ObjectAccessor::FindConnectedPlayer(guid);
    if (!player)
    {
        TC_LOG_WARN("playerbots.population", "Random bot logout skipped: guid {} is no longer online.", guid.ToString());
        return false;
    }

    if (playerbot::PlayerbotObcCloneManager::IsActiveClone(player))
    {
        TC_LOG_WARN("playerbots.population", "Random bot logout skipped: guid {} is an in-memory OBC clone.", guid.ToString());
        return false;
    }

    if (!playerbot::IsManagedRandomBot(player))
    {
        TC_LOG_WARN("playerbots.population", "Random bot logout safety skip: guid {} account {} is not a managed random bot.",
            guid.ToString(), ResolvePlayerAccountId(player));
        return false;
    }

    WorldSession* session = player->GetSession();
    if (!session)
    {
        TC_LOG_WARN("playerbots.population", "Random bot logout skipped: managed bot guid {} account {} has no world session. TODO: add sessionless bot eviction adapter.",
            guid.ToString(), ResolvePlayerAccountId(player));
        return false;
    }

    TC_LOG_INFO("playerbots.population", "Random bot logout dispatched: guid={} account={}.", guid.ToString(), session->GetAccountId());
    session->LogoutPlayer(true);
    session->KickPlayer("Random bot population manager logout");
    return true;
}

bool RebalanceRandomPopulation(RandomBotPopulationState& state)
{
    constexpr BattlegroundTypeId kManagedBattleground = BATTLEGROUND_SCM;

    state.rebalanceEpoch++;
    state.rebalanceTicks++;
    state.lastRebalanceUnixTime = static_cast<uint64>(GameTime::GetGameTime());
    bool const emitDiag = ShouldEmitRebalanceErrorDiagnostics(state);
    if (emitDiag)
    {
        TC_LOG_ERROR("playerbots.population",
            "DIAG startup-hang: Rebalance start epoch={} tick={} runtimeEnabled={} configEnabled={} accountPool={}.",
            state.rebalanceEpoch, state.rebalanceTicks, state.runtimeEnabled ? 1 : 0, state.config.enabled ? 1 : 0,
            state.config.botAccountIds.size());
    }

    OnlineRandomBotMetrics const online = CollectOnlineRandomBotMetrics(state.config.botAccountIds);
    if (emitDiag)
    {
        TC_LOG_ERROR("playerbots.population",
            "DIAG startup-hang: Rebalance after CollectOnlineRandomBotMetrics total={} alliance={} horde={}.",
            online.total, online.alliance, online.horde);
    }

    HumanPopulationMetrics const humans = CollectHumanPopulationMetrics(state.config.botAccountIds);
    bool const humanZonesChanged = state.humanZoneSnapshotInitialized && humans.zones != state.lastHumanZones;
    state.humanZoneSnapshotInitialized = true;
    state.lastHumanZones = humans.zones;

    uint32 target = state.config.targetMin;
    if (state.config.targetMax > state.config.targetMin)
    {
        uint64 const span = static_cast<uint64>(state.config.targetMax - state.config.targetMin + 1);
        target = state.config.targetMin + static_cast<uint32>(state.rebalanceEpoch % span);
    }

    bool hasHumanInterest = false;
    if (!state.config.dynamicWorldLoadEnabled)
    {
        if (emitDiag)
            TC_LOG_ERROR("playerbots.population", "DIAG startup-hang: Rebalance before human-interest check bgTypeId={}.", uint32(kManagedBattleground));
        hasHumanInterest = HasAnyRealHumanInterestInBattleground(kManagedBattleground, state.config.botAccountIds);
        if (hasHumanInterest)
        {
            if (Battleground* battlegroundTemplate = sBattlegroundMgr->GetBattlegroundTemplate(kManagedBattleground))
            {
                uint32 const fillTarget = battlegroundTemplate->GetMaxPlayersPerTeam() * 2u;
                if (fillTarget > target)
                    target = fillTarget;
            }
        }
    }

    if (emitDiag)
        TC_LOG_ERROR("playerbots.population", "DIAG startup-hang: Rebalance after human-interest check target={}.", target);

    uint32 effectiveOnlineCount = online.total;

    struct PruneCandidate
    {
        ObjectGuid guid;
        uint8 priority = 0;
    };

    std::vector<PruneCandidate> pruneCandidates;
    pruneCandidates.reserve(online.guids.size());
    for (ObjectGuid const& guid : online.guids)
    {
        Player* player = ObjectAccessor::FindConnectedPlayer(guid);
        if (!player || !IsManagedRandomBotImpl(player, state.config.botAccountIds))
            continue;

        bool const currentZoneHasHuman = humans.zones.find(player->GetZoneId()) != humans.zones.end();
        uint8 const priority = state.config.dynamicWorldLoadEnabled
            ? playerbot::PveManager::GetWorldPopulationPrunePriority(player, currentZoneHasHuman)
            : (playerbot::PveManager::IsExemptFromBattlegroundOrchestration(player) ? 0 : 1);
        if (priority)
            pruneCandidates.push_back({ guid, priority });
    }

    std::sort(pruneCandidates.begin(), pruneCandidates.end(), [](PruneCandidate const& left, PruneCandidate const& right)
    {
        if (left.priority != right.priority)
            return left.priority > right.priority;
        return left.guid.GetRawValue() < right.guid.GetRawValue();
    });

    std::unordered_set<uint64> prunedGuids;
    bool changed = false;

    // Starter bots are forbidden independently of the configured population
    // target. A successful logout immediately returns the character to the
    // same offline pool used as transient BG/arena clone sources.
    if (state.config.dynamicWorldLoadEnabled)
        for (PruneCandidate const& candidate : pruneCandidates)
        {
            if (candidate.priority < 100)
                break;

            state.logoutAttempts++;
            if (TryLogoutRandomBot(candidate.guid))
            {
                state.logoutSuccess++;
                prunedGuids.insert(candidate.guid.GetRawValue());
                if (effectiveOnlineCount)
                    --effectiveOnlineCount;
                changed = true;
            }
            else
                state.skippedIntegrationGap++;
        }

    // Barracks+ keeps a fixed combined human+persistent-bot world budget: each
    // real player online takes one persistent bot's slot, and transient PvP
    // clones come from the offline roster, so they need no parked bots.
    //
    // The configured target is only a ceiling. On Barracks+ it sits above the
    // whole bot roster, and starter bots are held offline on top of that, so
    // subtracting players from it removed nobody. Cap it first at the bots that
    // can really be online: those online now plus the offline characters that
    // are allowed to log in.
    std::vector<RandomBotPoolCandidate> eligibleOffline;
    uint32 eligibleRoster = 0;
    if (state.config.dynamicWorldLoadEnabled)
    {
        // Band homes are built by PveManager's world update, which runs after
        // this one, so they do not exist yet on the first tick after startup.
        // Without them no starter bot can be recognised, and a login burst now
        // would bring every starter bot in only to throw it back out. Wait for
        // them; that normally takes one world update.
        if (!playerbot::PveManager::AreWorldPopulationHomesReady())
        {
            TC_LOG_INFO("playerbots.population",
                "Random bot population rebalance tick={} deferred until band homes are built: online={} humans={}.",
                state.rebalanceTicks, online.total, humans.total);
            // Retry in about a second instead of a whole interval.
            state.rebalanceTimerMs = state.config.rebalanceIntervalMs > 1000u
                ? state.config.rebalanceIntervalMs - 1000u : 0u;
            return changed;
        }

        eligibleOffline = QueryOfflinePool(state.config);
        eligibleOffline.erase(std::remove_if(eligibleOffline.begin(), eligibleOffline.end(),
            [](RandomBotPoolCandidate const& candidate)
            {
                return playerbot::PveManager::IsWorldPopulationStarterBot(candidate.lowGuid, candidate.level);
            }), eligibleOffline.end());

        eligibleRoster = effectiveOnlineCount + static_cast<uint32>(eligibleOffline.size());
        target = std::min(target, eligibleRoster);
        target = target > humans.total ? target - humans.total : 0;
    }

    TC_LOG_INFO("playerbots.population", "Random bot population rebalance tick={} online={} humans={} target={} range=[{}, {}] enabled={} dynamic={} runtime={} eligible={}",
        state.rebalanceTicks, online.total, humans.total, target, state.config.targetMin, state.config.targetMax,
        state.config.enabled ? 1 : 0, state.config.dynamicWorldLoadEnabled ? 1 : 0, state.runtimeEnabled ? 1 : 0,
        eligibleRoster);

    if (effectiveOnlineCount < target)
    {
        uint32 const needed = target - effectiveOnlineCount;
        if (!SupportsLoginOrchestration())
        {
            state.skippedIntegrationGap += needed;
            TC_LOG_WARN("playerbots.population",
                "Random bot login orchestration is not supported in this build/runtime path; skipping {} planned login attempts.",
                needed);
            return changed;
        }

        // The dynamic budget above has already read and filtered the roster.
        std::vector<RandomBotPoolCandidate> pool = state.config.dynamicWorldLoadEnabled
            ? std::move(eligibleOffline) : QueryOfflinePool(state.config);
        std::unordered_map<uint32, uint32> const onlineByAccount = QueryOnlineBotCountsByAccount(state.config);
        if (pool.empty())
        {
            state.skippedNoCandidatePool++;
            return changed;
        }

        std::vector<RandomBotPoolCandidate> const selection = PickLoginCandidates(state, pool, needed,
            online.alliance, online.horde, onlineByAccount, humans.zones);
        for (RandomBotPoolCandidate const& candidate : selection)
        {
            state.loginAttempts++;
            TrackRecentSelection(state, candidate.lowGuid);
            if (TryLoginBotCharacter(candidate))
                state.loginSuccess++;
            else
                state.skippedIntegrationGap++;
        }

        return changed || !selection.empty();
    }

    if ((state.config.dynamicWorldLoadEnabled || !hasHumanInterest) && effectiveOnlineCount > target)
    {
        uint32 const excess = effectiveOnlineCount - target;
        uint32 processed = 0;
        for (PruneCandidate const& candidate : pruneCandidates)
        {
            if (processed >= excess)
                break;

            if (prunedGuids.find(candidate.guid.GetRawValue()) != prunedGuids.end())
                continue;

            state.logoutAttempts++;
            if (TryLogoutRandomBot(candidate.guid))
            {
                state.logoutSuccess++;
                changed = true;
            }
            else
                state.skippedIntegrationGap++;

            ++processed;
        }

        return changed;
    }

    // A zone transition does not alter the combined population target, but it
    // can make a different local bot useful. Swap at most one quiet-zone local
    // for an offline local whose assigned home now contains a real player.
    if (state.config.dynamicWorldLoadEnabled && !changed && humanZonesChanged &&
        effectiveOnlineCount == target && !humans.zones.empty())
    {
        auto victim = std::find_if(pruneCandidates.begin(), pruneCandidates.end(), [&](PruneCandidate const& candidate)
        {
            return candidate.priority >= 80 && prunedGuids.find(candidate.guid.GetRawValue()) == prunedGuids.end();
        });

        if (victim != pruneCandidates.end())
        {
            std::vector<RandomBotPoolCandidate> pool = std::move(eligibleOffline);
            pool.erase(std::remove_if(pool.begin(), pool.end(), [&](RandomBotPoolCandidate const& candidate)
            {
                uint32 const homeZone = playerbot::PveManager::GetWorldPopulationHomeZone(candidate.lowGuid);
                return !homeZone || humans.zones.find(homeZone) == humans.zones.end() ||
                    playerbot::PveManager::GetWorldPopulationLoginPriority(candidate.lowGuid, candidate.level, true) != 2;
            }), pool.end());

            std::unordered_map<uint32, uint32> const onlineByAccount = QueryOnlineBotCountsByAccount(state.config);
            std::vector<RandomBotPoolCandidate> const selection = PickLoginCandidates(state, pool, 1,
                online.alliance, online.horde, onlineByAccount, humans.zones);
            if (!selection.empty())
            {
                state.logoutAttempts++;
                if (TryLogoutRandomBot(victim->guid))
                {
                    state.logoutSuccess++;
                    state.loginAttempts++;
                    TrackRecentSelection(state, selection.front().lowGuid);
                    if (TryLoginBotCharacter(selection.front()))
                        state.loginSuccess++;
                    else
                        state.skippedIntegrationGap++;
                    return true;
                }
                state.skippedIntegrationGap++;
            }
        }
    }

    return changed;
}

void LoadPopulationConfigLocked(RandomBotPopulationState& state)
{
    RandomBotPopulationConfig config;
    config.enabled = sConfigMgr->GetBoolDefault("Playerbot.RandomPopulation.Enable", false);
    config.dynamicWorldLoadEnabled = sConfigMgr->GetBoolDefault("Playerbot.RandomPopulation.DynamicWorldLoad.Enable", false);
    config.targetMin = std::max<int32>(0, sConfigMgr->GetIntDefault("Playerbot.RandomPopulation.TargetMin", 0));
    config.targetMax = std::max<int32>(0, sConfigMgr->GetIntDefault("Playerbot.RandomPopulation.TargetMax", 0));
    config.rebalanceIntervalMs = std::max<int32>(1000, sConfigMgr->GetIntDefault("Playerbot.RandomPopulation.RebalanceIntervalMs", 15000));
    config.minLevel = static_cast<uint8>(std::clamp<int32>(sConfigMgr->GetIntDefault("Playerbot.RandomPopulation.MinLevel", 10), 1, 80));
    config.maxLevel = static_cast<uint8>(std::clamp<int32>(sConfigMgr->GetIntDefault("Playerbot.RandomPopulation.MaxLevel", 80), 1, 80));
    config.allianceRatioPercent = static_cast<uint8>(std::clamp<int32>(sConfigMgr->GetIntDefault("Playerbot.RandomPopulation.AllianceRatioPercent", 50), 0, 100));
    config.maxOnlineBotsPerAccount = std::max<int32>(0, sConfigMgr->GetIntDefault("Playerbot.RandomPopulation.MaxOnlineBotsPerAccount", 0));
    config.selectionHistorySize = std::max<int32>(1, sConfigMgr->GetIntDefault("Playerbot.RandomPopulation.SelectionHistorySize", 48));

    if (config.targetMax < config.targetMin)
        std::swap(config.targetMin, config.targetMax);
    if (config.maxLevel < config.minLevel)
        std::swap(config.maxLevel, config.minLevel);

    std::string const rawBotAccounts = sConfigMgr->GetStringDefault("Playerbot.RandomPopulation.BotAccountIds", "");
    for (std::string_view token : Trinity::Tokenize(rawBotAccounts, ',', false))
        if (Optional<uint32> accountId = Trinity::StringTo<uint32>(token))
            if (*accountId > 0)
                config.botAccountIds.push_back(*accountId);

    std::sort(config.botAccountIds.begin(), config.botAccountIds.end());
    config.botAccountIds.erase(std::unique(config.botAccountIds.begin(), config.botAccountIds.end()), config.botAccountIds.end());

    state.config = std::move(config);
    state.runtimeEnabled = state.config.enabled;
    state.rebalanceTimerMs = 0;
    state.rebalanceRequested = false;
    state.humanZoneSnapshotInitialized = false;
    state.lastHumanZones.clear();

    while (state.recentSelectedLowGuids.size() > state.config.selectionHistorySize)
    {
        uint32 const guid = state.recentSelectedLowGuids.front();
        state.recentSelectedLowGuids.pop_front();
        state.recentSelectedLowGuidSet.erase(guid);
    }

    TC_LOG_INFO("playerbots.population", "Random bot population config loaded: enabled={}, dynamicWorldLoad={}, targetMin={}, targetMax={}, intervalMs={}, levelRange=[{}, {}], allianceRatio={}, maxPerAccount={}, accountPoolSize={}.",
        state.config.enabled ? 1 : 0, state.config.dynamicWorldLoadEnabled ? 1 : 0,
        state.config.targetMin, state.config.targetMax, state.config.rebalanceIntervalMs,
        state.config.minLevel, state.config.maxLevel, state.config.allianceRatioPercent, state.config.maxOnlineBotsPerAccount, state.config.botAccountIds.size());
}
}

namespace playerbot
{
bool IsManagedRandomBot(Player const* player)
{
    if (!player)
        return false;

    if (IsChromieWhisperFacade(player))
        return false;

    // Hot path: this runs several times per bot update and once per map player
    // inside team scans. Managed bots always use virtual sessions and clones
    // use transient sessions, so answer from session flags alone whenever
    // possible instead of copying the account allow-list under its mutex.
    if (WorldSession const* session = player->GetSession())
    {
        if (session->IsTransientPlayerSession())
            return false;

        if (session->IsVirtualSession())
            return true;
    }

    return IsManagedRandomBotImpl(player, GetManagedBotAccountIdsSnapshot());
}

void RandomBotParticipationManager::ResetCadence()
{
    std::lock_guard<std::mutex> cadenceLock(g_RandomBotLifecycleCadenceLock);
    g_NextRandomBotLifecycleProcessTimeByGuid.clear();
    g_NextBattlegroundFastTickTimeByGuid.clear();

    std::lock_guard<std::mutex> startupReviveLock(g_StartupReviveLock);
    g_StartupRevivePending = false;
    g_StartupRevivedManagedBotGuids.clear();
}

void RandomBotParticipationManager::LoadPopulationConfig()
{
    g_UseGlobalDecisionLock.store(sConfigMgr->GetBoolDefault("Playerbot.PvpDecision.GlobalLock", false),
        std::memory_order_relaxed);

    std::lock_guard<std::mutex> lock(g_RandomPopulationLock);
    LoadPopulationConfigLocked(g_RandomPopulation);
}

void RandomBotParticipationManager::OnStartupBootstrap()
{
    std::lock_guard<std::mutex> lock(g_RandomPopulationLock);
    if (!g_RandomPopulation.startupBootstrapDone)
    {
        g_RandomPopulation.startupBootstrapDone = true;
        g_RandomPopulation.rebalanceRequested = true;

        std::lock_guard<std::mutex> startupReviveLock(g_StartupReviveLock);
        g_StartupRevivePending = true;
        g_StartupRevivedManagedBotGuids.clear();
    }
}

void RandomBotParticipationManager::OnWorldUpdate(uint32 diffMs)
{
    ManagedBotAccountIds botAccountsForSweep;
    bool shouldRunScmSweep = false;

    {
        std::lock_guard<std::mutex> lock(g_RandomPopulationLock);

        if (!g_RandomPopulation.config.enabled || !g_RandomPopulation.runtimeEnabled)
            return;

        if (g_RandomPopulation.config.botAccountIds.empty())
        {
            g_RandomPopulation.skippedNoCandidatePool++;
            return;
        }

        botAccountsForSweep = g_RandomPopulation.config.botAccountIds;

        if (g_RandomPopulation.rebalanceTimerMs < g_RandomPopulation.config.rebalanceIntervalMs)
            g_RandomPopulation.rebalanceTimerMs += diffMs;

        if (g_RandomPopulation.rebalanceTimerMs < g_RandomPopulation.config.rebalanceIntervalMs && !g_RandomPopulation.rebalanceRequested)
        {
            // Still run teleport recovery below even when no rebalance/sweep is due.
        }
        else
        {
            g_RandomPopulation.rebalanceTimerMs = 0;
            g_RandomPopulation.rebalanceRequested = false;
            RebalanceRandomPopulation(g_RandomPopulation);
            shouldRunScmSweep = true;
        }
    }

    RecoverManagedVirtualBotTeleports(botAccountsForSweep);

    // Avoid running the SCM sweep while holding g_RandomPopulationLock:
    // lifecycle queue operations can call TriggerImmediateRebalance(), which
    // re-enters this mutex and can deadlock the world update thread.
    if (!shouldRunScmSweep)
        return;

    ForceManagedScmQueueSweep(botAccountsForSweep);
}

// Per-bot time at which the bot was first seen outside its battleground fence,
// or 0 while it is inside. Cross-map shared, so it goes through the structure
// lock like every other by-GUID container in this module. Read by
// TryRecoverPlayerbotOutsideFence below; declared here so the logout sweep can
// drop the entry.
std::unordered_map<uint64, uint32> g_PlayerbotFenceBreachStartMsByGuid;

void RandomBotParticipationManager::OnPlayerLogout(Player const* player)
{
    if (!player)
        return;

    uint64 const rawGuid = player->GetGUID().GetRawValue();

    playerbot::LockedErase(g_PlayerbotFenceBreachStartMsByGuid, rawGuid);

    {
        std::lock_guard<std::mutex> cadenceLock(g_RandomBotLifecycleCadenceLock);
        g_NextRandomBotLifecycleProcessTimeByGuid.erase(rawGuid);
        g_NextBattlegroundFastTickTimeByGuid.erase(rawGuid);
    }

    {
        std::lock_guard<std::mutex> insigniaLock(g_PlayerbotInsigniaCheckLock);
        g_NextPlayerbotInsigniaCheckTimeByGuid.erase(rawGuid);
        g_PlayerbotInsigniaBreakableAuraFirstSeenTimeByGuid.erase(rawGuid);
    }
}

void RandomBotParticipationManager::NotifyHumanPopulationChanged(Player const* player)
{
    if (!player)
        return;

    // The population manager itself synchronously logs virtual sessions out
    // while holding its state mutex. Reject those before taking the mutex so a
    // PlayerScript logout callback cannot re-enter and deadlock it.
    WorldSession const* session = player->GetSession();
    if (!session || session->IsVirtualSession() || session->IsTransientPlayerSession())
        return;

    std::lock_guard<std::mutex> lock(g_RandomPopulationLock);
    if (!g_RandomPopulation.config.dynamicWorldLoadEnabled ||
        IsManagedRandomBotImpl(player, g_RandomPopulation.config.botAccountIds))
        return;

    g_RandomPopulation.rebalanceRequested = true;
    g_RandomPopulation.rebalanceTimerMs = g_RandomPopulation.config.rebalanceIntervalMs;
}

// Real players get an under-map recovery for free: MovementHandler.cpp's
// CMSG_MOVE_* handler checks GetPositionZ() against GetMinHeight() on every
// incoming movement packet and calls Battleground::HandlePlayerUnderMap()
// (see e.g. BattlegroundBRT::HandlePlayerUnderMap, which teleports the
// player back to their team's starting graveyard). Playerbots move via
// server-side motion generators, never send real CMSG_MOVE_* packets, and so
// never reach that check - nothing in this module calls HandlePlayerUnderMap
// at all. A bot that clips through geometry (most likely on custom maps
// whose navmesh has gaps a client's own collision would have caught) just
// keeps falling forever with no recovery. Mirror the same check here on the
// bot lifecycle tick so bots get the same safety net real players get.
bool TryRecoverPlayerbotFromUnderMap(Player* player)
{
    if (!player || !player->IsInWorld() || !player->FindMap())
        return false;

    if (player->GetPositionZ() >= player->GetMap()->GetMinHeight(player->GetPositionX(), player->GetPositionY()))
        return false;

    if (Battleground* bg = player->GetBattleground())
        if (bg->HandlePlayerUnderMap(player))
            return true;

    if (player->IsAlive())
    {
        player->SetFlag(PLAYER_FLAGS, PLAYER_FLAGS_IS_OUT_OF_BOUNDS);
        player->EnvironmentalDamage(DAMAGE_FALL_TO_VOID, player->GetMaxHealth());
        if (player->IsAlive())
            player->KillPlayer();
    }

    return true;
}

// How far past the measured wall a bot may be before this considers it out.
// The fence is measured from static collision, not surveyed, so a bot standing
// flush against a wall can read a yard or two beyond it.
// Measured from real collision, so a bot past the wall on its own bearing is
// genuinely outside; this only absorbs sector interpolation, which is under a
// tenth of a yard at 5 degree steps. It was 8, then 2, and both were larger
// than the escapes they were meant to catch: bots found sitting outside the
// Imperial Arena were 0.8 and 1.8 yd past the fence, so every tolerance tried
// so far swallowed the breach whole.
constexpr float PLAYERBOT_FENCE_MARGIN = 0.5f;

// Walk the bot back first; only teleport if it is still out after this long.
// A bot that was knocked over a rail can usually run back in on its own, and a
// teleport mid-match is far more visible to the humans watching than a bot
// jogging back through the doorway it left by.
constexpr uint32 PLAYERBOT_FENCE_WALKBACK_MS = 4000;

// The companion to the under-map recovery above, for the other direction a bot
// can leave a map it should not be able to leave.
//
// A player is held inside an arena by their own client's collision. A bot moves
// by server-side splines, which collide with nothing, so its only confinement
// is PathGenerator returning a navmesh route - and PathGenerator degrades to a
// straight line through solid geometry whenever a start or end position has no
// loaded mmap tile, reporting that line as PATHFIND_NORMAL |
// PATHFIND_NOT_USING_PATH. ChaseMovementGenerator only rejects PATHFIND_NOPATH,
// so it accepts and flies it. Separately, the ported arenas are whole ADT
// worlds whose navmesh covers all the open ground outside the arena, and gates
// are gameobjects that no navmesh contains, so a gate doorway is an open
// corridor out. Both routes end with a bot fighting somewhere it cannot be
// reached, and neither is something the pathfinder can be asked to prevent.
//
// BattlegroundFence measures where the walls actually are and this brings back
// anything found beyond them, whatever put it there - pathing, a knockback, a
// bug not yet found. Returns true when it owns the tick.
bool TryRecoverPlayerbotOutsideFence(Player* player)
{
    if (!player || !player->IsInWorld() || player->IsGameMaster() || player->IsSpectator())
        return false;

    // A teleport in flight has not moved the bot yet, so its position is still
    // the one that triggered the teleport. Judging it again here would start a
    // second recovery on top of the one already in progress.
    if (player->IsBeingTeleportedNear() || player->IsBeingTeleportedFar())
        return false;

    Battleground* bg = player->GetBattleground();
    if (!bg)
        return false;

    // Before the gates open, confinement to the starting pen is
    // Battleground::_CheckSafePositions' job and it uses a different (much
    // tighter) shape. Do not fight it for ownership of the same bot.
    if (bg->GetStatus() != STATUS_IN_PROGRESS)
        return false;

    BattlegroundFence::Fence const* fence = BattlegroundFence::GetForBattleground(bg);
    if (!fence)
        return false;

    uint64 const rawGuid = player->GetGUID().GetRawValue();
    uint32& breachStartMs = playerbot::LockedGetOrCreate(g_PlayerbotFenceBreachStartMsByGuid, rawGuid);

    // Report the geometry whether or not this crosses the acting threshold.
    // Catching an escape used to mean standing next to it as it happened, and
    // the numbers that matter - how far out, against what the rays measured -
    // were exactly the ones nobody could read afterwards. A bot past the
    // measured wall but inside the tolerance is the interesting case: it is
    // visibly outside the arena while the recovery still calls it in.
    float const centreDx = player->GetPositionX() - fence->CentreX;
    float const centreDy = player->GetPositionY() - fence->CentreY;
    float const centreDistance = std::sqrt(centreDx * centreDx + centreDy * centreDy);
    float const fenceHere = fence->RadiusAt(player->GetPositionX(), player->GetPositionY());
    bool const pastMeasuredWall = centreDistance > fenceHere;

    if (fence->Contains(player->GetPositionX(), player->GetPositionY(), player->GetPositionZ(), PLAYERBOT_FENCE_MARGIN))
    {
        // Its own throttle, not the walk-back timer: this branch resets that
        // timer on the way out, so keying the report off it would repeat the
        // line on every tick the bot spent in the band.
        static std::unordered_map<uint64, uint32> toleranceReportMsByGuid;
        uint32& lastReportMs = playerbot::LockedGetOrCreate(toleranceReportMsByGuid, rawGuid);
        uint32 const nowMsForReport = GameTime::GetGameTimeMS();
        bool const reportDue = !lastReportMs || nowMsForReport - lastReportMs >= 10000;

        if (pastMeasuredWall && reportDue)
        {
            lastReportMs = nowMsForReport;
            MotionMaster const* motionMaster = player->GetMotionMaster();
            TC_LOG_WARN("playerbots.pvp.lifecycle",
                "Playerbot fence: bot={} name={} map={} bg={} is {:.1f} yd from centre, {:.1f} yd past the measured wall ({:.1f}) "
                "but inside the {:.1f} yd tolerance - NOT acting. pos=({:.1f}, {:.1f}, {:.1f}) motion={} moving={}.",
                player->GetGUID().ToString(), player->GetName(), bg->GetMapId(), uint32(bg->GetTypeID()),
                centreDistance, centreDistance - fenceHere, fenceHere, PLAYERBOT_FENCE_MARGIN,
                player->GetPositionX(), player->GetPositionY(), player->GetPositionZ(),
                motionMaster ? uint32(motionMaster->GetCurrentMovementGeneratorType()) : 0u,
                player->isMoving() ? 1 : 0);
        }

        breachStartMs = 0;
        return false;
    }

    // A dead bot is about to be released to a graveyard inside the arena
    // anyway, and dragging a corpse around would fight that.
    if (!player->IsAlive())
        return false;

    uint32 const nowMs = GameTime::GetGameTimeMS();

    if (!breachStartMs)
    {
        breachStartMs = nowMs;

        float insideX = player->GetPositionX();
        float insideY = player->GetPositionY();
        fence->NearestInsidePoint(player->GetPositionX(), player->GetPositionY(), insideX, insideY);

        Position destination(insideX, insideY, fence->CentreZ, player->GetOrientation());
        player->UpdateAllowedPositionZ(insideX, insideY, destination.m_positionZ);

        if (player->isMoving())
            player->StopMoving();

        if (MotionMaster* motionMaster = player->GetMotionMaster())
        {
            motionMaster->Clear(MOTION_SLOT_ACTIVE);
            motionMaster->MovePoint(0, destination, true);
        }

        TC_LOG_DEBUG("playerbots.pvp.lifecycle",
            "Playerbot fence: bot={} map={} bg={} left the arena at ({:.1f}, {:.1f}, {:.1f}); walking back to ({:.1f}, {:.1f}, {:.1f}).",
            player->GetGUID().ToString(), bg->GetMapId(), uint32(bg->GetTypeID()),
            player->GetPositionX(), player->GetPositionY(), player->GetPositionZ(),
            destination.GetPositionX(), destination.GetPositionY(), destination.GetPositionZ());

        return true;
    }

    if (nowMs - breachStartMs < PLAYERBOT_FENCE_WALKBACK_MS)
        return true;

    // The walk back did not land - most likely there is no navmesh route from
    // wherever it ended up, which is exactly the case a straight-line shortcut
    // created. Put it back on its own start position, which is always inside.
    breachStartMs = 0;

    // Its squad's corner, in a squad match.
    Position const* startPosition = bg->GetStartPositionFor(player->GetGUID(), player->GetBGTeam());
    if (!startPosition)
        return true;

    if (player->isMoving())
        player->StopMoving();

    if (MotionMaster* motionMaster = player->GetMotionMaster())
        motionMaster->Clear(MOTION_SLOT_ACTIVE);

    player->TeleportTo(bg->GetMapId(), startPosition->GetPositionX(), startPosition->GetPositionY(),
        startPosition->GetPositionZ(), startPosition->GetOrientation());

    TC_LOG_DEBUG("playerbots.pvp.lifecycle",
        "Playerbot fence: bot={} map={} bg={} could not walk back inside within {} ms; returned to its team start.",
        player->GetGUID().ToString(), bg->GetMapId(), uint32(bg->GetTypeID()), PLAYERBOT_FENCE_WALKBACK_MS);

    return true;
}

void RandomBotParticipationManager::ProcessPlayerLifecycle(Player* player)
{
    if (!player)
        return;

    bool const isTransientClone = PlayerbotObcCloneManager::IsActiveClone(player);
    if (!isTransientClone && !playerbot::IsManagedRandomBot(player))
        return;

    // PlayerScript::OnUpdate is invoked from Map::Update. With more than one
    // map-update thread, bots on different maps reach the PvP modules at the
    // same time. Serialize per map instance: same-map ticks stay coherent,
    // while concurrent custom matches on other maps evaluate in parallel.
    // Cross-map container safety is provided by PlayerbotSharedStateGuard.h.
    std::lock_guard<std::mutex> decisionLock(GetDecisionTickLockForPlayer(player));

    TryRecoverPlayerbotFromUnderMap(player);
    TryReviveManagedBotAfterStartup(player);
    // A near teleport such as Blink must finish in its own player-update turn.
    // Issuing combat movement immediately after the synthetic ACK can launch
    // observer-visible movement from both the old and new positions.
    if (TryFinalizePendingVirtualPlayerTeleport(player))
    {
        LogShuffleBetweenRounds(player, "teleport-ack");
        return;
    }
    // After the teleport finalizer, so a bot whose fence teleport is still
    // waiting for its synthetic ACK is judged on where it has arrived rather
    // than on the stale position it is being moved from. Owns the tick while
    // it is bringing the bot back: a bot outside the arena has no business
    // picking targets or casting until it is inside again.
    if (TryRecoverPlayerbotOutsideFence(player))
    {
        LogShuffleBetweenRounds(player, "fence");
        return;
    }
    TryUsePlayerbotInsigniaBreaker(player);
    TryUsePlayerbotStoneformBreaker(player);
    TryCastPriestSpiritOfRedemption(player);

    if (isTransientClone && player && player->InBattleground() &&
        BattlegroundLifecycleActions::HandleDeathPrimitive(player))
    {
        LogShuffleBetweenRounds(player, "death-handler");
        return;
    }

    ProcessBattlegroundPlayerbotTick(player);

    // Dark clones deliberately share the playerbot tactical implementation,
    // but the clone manager alone owns their battleground membership and team.
    // Their death/release/resurrection state is handled above, but do not let
    // the normal persistent-bot lifecycle queue, leave, or rebalance these
    // transient players after their tactical tick has run.
    //
    // A copy outside a battleground may be a transient bounty hunter, which the
    // PvE manager drives (walk to the quarry, fight it); anything else it
    // ignores at the cost of one lookup.
    if (isTransientClone)
    {
        if (!player->InBattleground())
            playerbot::PveManager::OnTransientHunterTick(player);
        return;
    }

    // Open-world PvE behavior (companion follow/assist, grinding, rest,
    // death recovery). Internally cadence-gated and inert inside
    // battlegrounds, so it runs before the shared lifecycle cadence below
    // rather than competing with it for the 500ms slot.
    playerbot::PveManager::OnPlayerLifecycleTick(player);

    if (!CanProcessPlayerLifecycle(player))
        return;

    RandomBotParticipationLifecycle::ProcessLifecycleEntryPoint(player);
}

void RandomBotParticipationManager::FinalizePendingVirtualPlayerTeleport(Player* player)
{
    TryFinalizePendingVirtualPlayerTeleport(player);
}

void RandomBotParticipationManager::SetPopulationRuntimeEnabled(bool enabled)
{
    std::lock_guard<std::mutex> lock(g_RandomPopulationLock);
    g_RandomPopulation.runtimeEnabled = enabled;
    if (enabled)
        g_RandomPopulation.rebalanceRequested = true;
}

bool RandomBotParticipationManager::IsPopulationRuntimeEnabled()
{
    std::lock_guard<std::mutex> lock(g_RandomPopulationLock);
    return g_RandomPopulation.runtimeEnabled;
}

bool RandomBotParticipationManager::TriggerImmediateRebalance()
{
    std::lock_guard<std::mutex> lock(g_RandomPopulationLock);
    g_RandomPopulation.rebalanceRequested = true;
    g_RandomPopulation.rebalanceTimerMs = g_RandomPopulation.config.rebalanceIntervalMs;
    return RebalanceRandomPopulation(g_RandomPopulation);
}

std::vector<uint32> RandomBotParticipationManager::GetConfiguredBotAccountIds()
{
    return GetManagedBotAccountIdsSnapshot();
}

bool RandomBotParticipationManager::RequestBotLoginByGuidLow(uint32 characterLowGuid)
{
    if (!characterLowGuid)
        return false;

    if (ObjectAccessor::FindConnectedPlayer(ObjectGuid::Create<HighGuid::Player>(characterLowGuid)))
        return true;

    QueryResult result = CharacterDatabase.PQuery(
        "SELECT account, level, race FROM characters WHERE guid = {} AND online = 0", characterLowGuid);
    if (!result)
    {
        TC_LOG_WARN("playerbots.population",
            "Requested bot login refused: character guidLow={} not found or already online.", characterLowGuid);
        return false;
    }

    Field* fields = result->Fetch();
    RandomBotPoolCandidate candidate;
    candidate.lowGuid = characterLowGuid;
    candidate.account = fields[0].GetUInt32();
    candidate.level = fields[1].GetUInt8();
    candidate.race = fields[2].GetUInt8();

    ManagedBotAccountIds const botAccounts = GetManagedBotAccountIdsSnapshot();
    if (!std::binary_search(botAccounts.begin(), botAccounts.end(), candidate.account))
    {
        TC_LOG_WARN("playerbots.population",
            "Requested bot login refused: character guidLow={} account={} is not on the managed bot account list.",
            characterLowGuid, candidate.account);
        return false;
    }

    return TryLoginBotCharacter(candidate);
}

bool RandomBotParticipationManager::RequestManagedBotLogout(ObjectGuid const& guid)
{
    return TryLogoutRandomBot(guid);
}

LifecycleObservationSnapshot RandomBotParticipationManager::GetLifecycleObservationSnapshot()
{
    LifecycleObservationSnapshot snapshot;
    snapshot.gateDisabled = g_LifecycleObservationCounters.gateDisabled.load(std::memory_order_relaxed);
    snapshot.cadenceThrottled = g_LifecycleObservationCounters.cadenceThrottled.load(std::memory_order_relaxed);
    snapshot.invalidPlayerState = g_LifecycleObservationCounters.invalidPlayerState.load(std::memory_order_relaxed);
    snapshot.noLifecycleHooksActive = g_LifecycleObservationCounters.noLifecycleHooksActive.load(std::memory_order_relaxed);
    snapshot.battlegroundLifecycleExecuted = g_LifecycleObservationCounters.battlegroundLifecycleExecuted.load(std::memory_order_relaxed);
    snapshot.arenaLifecycleExecuted = g_LifecycleObservationCounters.arenaLifecycleExecuted.load(std::memory_order_relaxed);
    return snapshot;
}

RandomBotPopulationSnapshot RandomBotParticipationManager::GetPopulationSnapshot()
{
    RandomBotPopulationSnapshot snapshot;

    std::lock_guard<std::mutex> lock(g_RandomPopulationLock);
    OnlineRandomBotMetrics const online = CollectOnlineRandomBotMetrics(g_RandomPopulation.config.botAccountIds);

    snapshot.configEnabled = g_RandomPopulation.config.enabled;
    snapshot.runtimeEnabled = g_RandomPopulation.runtimeEnabled;
    snapshot.supportsLoginOrchestration = SupportsLoginOrchestration();
    snapshot.targetMin = g_RandomPopulation.config.targetMin;
    snapshot.targetMax = g_RandomPopulation.config.targetMax;
    snapshot.onlineRandomBots = online.total;
    snapshot.onlineAllianceRandomBots = online.alliance;
    snapshot.onlineHordeRandomBots = online.horde;
    snapshot.offlinePoolSize = static_cast<uint32>(QueryOfflinePool(g_RandomPopulation.config).size());
    snapshot.maxOnlineBotsPerAccount = g_RandomPopulation.config.maxOnlineBotsPerAccount;
    snapshot.rebalanceTicks = g_RandomPopulation.rebalanceTicks;
    snapshot.loginAttempts = g_RandomPopulation.loginAttempts;
    snapshot.loginSuccess = g_RandomPopulation.loginSuccess;
    snapshot.logoutAttempts = g_RandomPopulation.logoutAttempts;
    snapshot.logoutSuccess = g_RandomPopulation.logoutSuccess;
    snapshot.skippedSafetyRealPlayers = g_RandomPopulation.skippedSafetyRealPlayers;
    snapshot.skippedNoCandidatePool = g_RandomPopulation.skippedNoCandidatePool;
    snapshot.skippedIntegrationGap = g_RandomPopulation.skippedIntegrationGap;
    snapshot.lastRebalanceUnixTime = g_RandomPopulation.lastRebalanceUnixTime;

    return snapshot;
}

void RandomBotParticipationLifecycle::ProcessLifecycleEntryPoint(Player* player)
{
    if (!player)
    {
        LogLifecycleBranchSummary(ObjectGuid::Empty, "invalid-player-state");
        ObserveLifecycleReason(LifecycleObservationReason::InvalidPlayerState, ObjectGuid::Empty);
        return;
    }

    ObjectGuid const guid = player->GetGUID();
    uint64 const guidRaw = guid.GetRawValue();

    if (!IsLifecycleGateEnabled())
    {
        LogLifecycleBranchSummary(guid, "gate-disabled");
        ObserveLifecycleReason(LifecycleObservationReason::GateDisabled, guid);
        return;
    }

    if (IsCrowdControlledForLifecyclePause(player))
    {
        ClearActiveMovementForControlLoss(player);
        bool const didBlink = TryMageBlinkOutOfControl(player);
        TC_LOG_DEBUG("playerbots.pvp.lifecycle",
            "Lifecycle paused: guid={} reason=crowd-control blinkExecuted={}",
            guidRaw,
            didBlink ? 1 : 0);
        return;
    }

    // Outside instanced PvP a companion belongs to the PvE manager: no queue
    // joins, no invite handling, no duplicate class-decision execution. Once
    // it actually stands inside a battleground - or still holds a queue slot
    // from before it became a companion - the normal lifecycle resumes, so a
    // pending invite is answered instead of stalling the pop.
    //
    // A duel is the exception: the PvE tick stands down for it, so the duel
    // and class-spell passes below must still run - and nothing after them.
    bool const exemptFromOrchestration = !player->InBattleground() && !player->InBattlegroundQueue() &&
        PveManager::IsExemptFromBattlegroundOrchestration(player);
    if (exemptFromOrchestration && !player->duel)
        return;

    PvpValues const values = PvpCore::CollectValues(player);

    TC_LOG_DEBUG("playerbots.pvp.lifecycle",
        "Lifecycle values: guid={} inBg={} bgState={} inBgQueue={} hasBgQueue={} hasBgInvite={} hasArenaQueue={} hasArenaInvite={} hasArenaTeamInvite={} bgTypeId={} bgId={} queueSlot0={} queueSlot1={} queueSlot2={}",
        guidRaw,
        values.inBattleground ? 1 : 0,
        static_cast<uint32>(values.battlegroundState),
        values.inBattlegroundQueue ? 1 : 0,
        values.hasBattlegroundQueue ? 1 : 0,
        values.hasBattlegroundInvite ? 1 : 0,
        values.hasArenaQueue ? 1 : 0,
        values.hasArenaInvite ? 1 : 0,
        values.hasArenaTeamInvite ? 1 : 0,
        uint32(values.battlegroundTypeId),
        player->GetBattlegroundId(),
        uint32(player->GetBattlegroundQueueTypeId(0)),
        uint32(player->GetBattlegroundQueueTypeId(1)),
        uint32(player->GetBattlegroundQueueTypeId(2)));

    BattlegroundTacticalContext const tacticalContext = PvpCore::BuildBattlegroundTacticalContext(player, values);
    bool const didExecuteTactical = BattlegroundTacticalActions::Execute(player, tacticalContext);
    bool const didExecuteDuelTactical = DuelTacticalActions::Execute(player);
    PvpClassSpellContext const classSpellContext = PvpCore::BuildClassSpellContext(player, values);
    bool const didExecuteClassSpell = PvpClassActions::Execute(player, classSpellContext);
    if (didExecuteClassSpell &&
        (classSpellContext.spellId == 16166 ||
         classSpellContext.spellId == 17116 ||
         // Amplify Curse (18288) precedes Curse of Agony, and Arcane Power
         // (12042) / Presence of Mind (12043) precede the rest of the
         // arcane burst chain (see SelectWarlockSpell / SelectMageSpell) -
         // all four are off the global cooldown and are meant to land back
         // to back with their follow-up cast rather than waiting a full
         // cadence tick.
         classSpellContext.spellId == 18288 ||
         classSpellContext.spellId == 12042 ||
         classSpellContext.spellId == 12043 ||
         Forever::IsOffGlobalCooldown(classSpellContext.spellId) ||
         PvpClassActions::IsPetSpellAction(player, classSpellContext)))
    {
        std::lock_guard<std::mutex> cadenceLock(g_RandomBotLifecycleCadenceLock);
        g_NextRandomBotLifecycleProcessTimeByGuid[guid.GetRawValue()] = LifecycleCadenceClock::now();
        TC_LOG_DEBUG("playerbots.pvp.lifecycle",
            "Playerbot PvP cadence bypass applied: guid={} spell={} reason=off-gcd-or-pet-action.",
            guidRaw, classSpellContext.spellId);
    }

    // Only here for the duel (see CanProcessPlayerLifecycle and the exemption
    // above): fight it, but do not queue, accept invites or leave anything.
    if (exemptFromOrchestration || !IsPersistentLifecycleEnabled())
    {
        LogLifecycleBranchSummary(guid, "duel-only");
        return;
    }

    BattlegroundLifecycleContext const bgContext = PvpCore::BuildBattlegroundLifecycleContext(player, values);
    ArenaLifecycleContext const arenaContext = PvpCore::BuildArenaLifecycleContext(player, values);
    RandomBotParticipationHooks const hooks = PvpCore::BuildRandomBotParticipationHooks(player, values);

    TC_LOG_DEBUG("playerbots.pvp.lifecycle",
        "Lifecycle contexts: guid={} bgQueueOp={} bgInviteResp={} bgInProgress={} arenaQueueOp={} arenaTeamInteraction={} bgHook={} arenaHook={}",
        guidRaw,
        static_cast<uint32>(bgContext.queueOperation),
        static_cast<uint32>(bgContext.invitationResponse),
        bgContext.shouldHandleInProgressStatus ? 1 : 0,
        static_cast<uint32>(arenaContext.queueOperation),
        static_cast<uint32>(arenaContext.teamInteraction),
        hooks.battlegroundParticipationHook ? 1 : 0,
        hooks.arenaParticipationHook ? 1 : 0);

    if (!hooks.lifecycleEnabled)
    {
        LogLifecycleBranchSummary(guid, "hooks-lifecycle-disabled");
        ObserveLifecycleReason(LifecycleObservationReason::GateDisabled, guid);
        TC_LOG_DEBUG("playerbots.pvp.lifecycle",
            "Lifecycle exited: guid={} reason=hooks-lifecycle-disabled",
            guidRaw);
        return;
    }

    if (!hooks.battlegroundParticipationHook && !hooks.arenaParticipationHook)
    {
        LogLifecycleBranchSummary(guid, "no-lifecycle-hooks-active");
        ObserveLifecycleReason(LifecycleObservationReason::NoLifecycleHooksActive, guid);
        TC_LOG_DEBUG("playerbots.pvp.lifecycle",
            "Lifecycle exited: guid={} reason=no-hooks inBg={} inBgQueue={} hasBgQueue={} hasBgInvite={} hasArenaQueue={} hasArenaInvite={} hasArenaTeamInvite={}",
            guidRaw,
            values.inBattleground ? 1 : 0,
            values.inBattlegroundQueue ? 1 : 0,
            values.hasBattlegroundQueue ? 1 : 0,
            values.hasBattlegroundInvite ? 1 : 0,
            values.hasArenaQueue ? 1 : 0,
            values.hasArenaInvite ? 1 : 0,
            values.hasArenaTeamInvite ? 1 : 0);
        return;
    }

    bool didExecuteBattleground = false;
    bool didExecuteArena = false;

    if (hooks.battlegroundParticipationHook)
    {
        if (!IsNoOp(bgContext))
        {
            didExecuteBattleground = BattlegroundLifecycleActions::Execute(player, bgContext);
            TC_LOG_DEBUG("playerbots.pvp.lifecycle",
                "Lifecycle battleground execute: guid={} executed={} queueOp={} inviteResp={} inProgress={}",
                guidRaw,
                didExecuteBattleground ? 1 : 0,
                static_cast<uint32>(bgContext.queueOperation),
                static_cast<uint32>(bgContext.invitationResponse),
                bgContext.shouldHandleInProgressStatus ? 1 : 0);
        }
    }

    PvpValues const postBattlegroundValues = PvpCore::CollectValues(player);
    ArenaLifecycleContext const postArenaContext = PvpCore::BuildArenaLifecycleContext(player, postBattlegroundValues);
    RandomBotParticipationHooks const postBattlegroundHooks = PvpCore::BuildRandomBotParticipationHooks(player, postBattlegroundValues);

    if (postBattlegroundHooks.arenaParticipationHook)
    {
        if (!IsNoOp(postArenaContext))
        {
            didExecuteArena = ArenaLifecycleActions::Execute(player, postArenaContext);
            TC_LOG_DEBUG("playerbots.pvp.lifecycle",
                "Lifecycle arena execute: guid={} executed={} queueOp={} teamInteraction={} hasArenaInvite={} hasArenaTeamInvite={}",
                guidRaw,
                didExecuteArena ? 1 : 0,
                static_cast<uint32>(postArenaContext.queueOperation),
                static_cast<uint32>(postArenaContext.teamInteraction),
                postBattlegroundValues.hasArenaInvite ? 1 : 0,
                postBattlegroundValues.hasArenaTeamInvite ? 1 : 0);
        }
    }

    if (!didExecuteBattleground && !didExecuteArena)
    {
        LogLifecycleBranchSummary(guid, "active-hooks-no-op-context");
        TC_LOG_DEBUG("playerbots.pvp.lifecycle",
            "Lifecycle no-op with active hooks: guid={} bgHook={} arenaHook={}",
            guidRaw, hooks.battlegroundParticipationHook ? 1 : 0, hooks.arenaParticipationHook ? 1 : 0);
    }

    if (didExecuteBattleground)
    {
        LogLifecycleBranchSummary(guid, "battleground-lifecycle-executed");
        ObserveLifecycleReason(LifecycleObservationReason::BattlegroundLifecycleExecuted, guid);
    }

    if (didExecuteArena)
    {
        LogLifecycleBranchSummary(guid, "arena-lifecycle-executed");
        ObserveLifecycleReason(LifecycleObservationReason::ArenaLifecycleExecuted, guid);
    }

    TC_LOG_DEBUG("playerbots.pvp.lifecycle",
        "Lifecycle complete: guid={} didBg={} didArena={} didTactical={} didClassSpell={}",
        guidRaw,
        didExecuteBattleground ? 1 : 0,
        didExecuteArena ? 1 : 0,
        (didExecuteTactical || didExecuteDuelTactical) ? 1 : 0,
        didExecuteClassSpell ? 1 : 0);
}

bool RandomBotParticipationLifecycle::ProcessBattlegroundLifecycleEntryPoint(Player* player, PvpValues const& values,
    RandomBotParticipationHooks const& hooks)
{
    if (!player || !IsLifecycleGateEnabled())
        return false;

    if (!hooks.lifecycleEnabled || !hooks.battlegroundParticipationHook)
        return false;

    BattlegroundLifecycleContext const battlegroundContext = PvpCore::BuildBattlegroundLifecycleContext(player, values);
    return BattlegroundLifecycleActions::Execute(player, battlegroundContext);
}

bool RandomBotParticipationLifecycle::ProcessArenaLifecycleEntryPoint(Player* player, PvpValues const& values,
    RandomBotParticipationHooks const& hooks)
{
    if (!player || !IsLifecycleGateEnabled())
        return false;

    if (!hooks.lifecycleEnabled || !hooks.arenaParticipationHook)
        return false;

    ArenaLifecycleContext const arenaContext = PvpCore::BuildArenaLifecycleContext(player, values);
    return ArenaLifecycleActions::Execute(player, arenaContext);
}
}
