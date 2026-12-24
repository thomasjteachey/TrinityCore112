/*
 * RTS building AI: stationary attackable structures (building "cores" and
 * same-model creature twins of building gameobjects).
 *
 * A building never fights back, so nothing ever ends the fight: once attacked,
 * the creature holds every attacker in its combat set indefinitely, and a
 * player who poked it once stays flagged in combat until they physically leave
 * the area. That is wrong for an RTS, where you disengage from a structure the
 * moment you stop hitting it.
 *
 * This AI makes structure combat behave like player combat: five seconds after
 * the last damage taken, the building clears its own threat and combat state,
 * which releases everyone it was holding. Damage-over-time effects keep the
 * timer fresh, so a dotted building correctly keeps its attacker in combat
 * until the dots fall off.
 *
 * Deliberately NOT an evade (EnterEvadeMode): evading is a full creature reset
 * and restores health, and a building must keep its damage when the fight
 * pauses. Health only comes back if someone repairs (heals) it.
 *
 * Deliberately NO client-control tricks for the garrison (vehicle) layer.
 * Earlier revisions revoked SetClientControl on boarding and near-teleported
 * the rider on exit; both fought the client's own control handback and locked
 * the camera to the vehicle. The final architecture makes the rider a
 * PASSENGER, never the mover: vehicle kit 1000's only seat (90000) has
 * CAN_CAST without CAN_CONTROL, so the client physically cannot steer, turn
 * or jump the building - exact zero, by construction - while Vehicle.cpp
 * still hands the rider the building's action bar (the stock gunner
 * arrangement). Every possess-seat immobilizer failed before this: stun
 * dead-buttons Leave Vehicle, facing limits accumulate per input, TurnSpeed
 * is ignored for non-turret kits, and FIXED_POSITION breaks exits. The
 * permanent root (aura 42716, re-asserted below) and the zero turn rate are
 * kept as server-side belts.
 */

#include "AddonRequestRoutes.h"
#include "BattlegroundMgr.h"
#include "Battlegrounds/Zones/BattlegroundTRT.h"
#include "Chat.h"
#include "ChatCommand.h"
#include "Creature.h"
#include "CreatureAI.h"
#include "DBCStores.h"
#include "GameObject.h"
#include "Log.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "RiftProgression.h"
#include "Player.h"
#include "RBAC.h"
#include "ScriptMgr.h"
#include "SpellInfo.h"
#include "SpellScript.h"
#include "ThreatManager.h"
#include "WorldPacket.h"
#include "WorldSession.h"

#include <cmath>

namespace
{
    constexpr uint32 RTS_BUILDING_COMBAT_DROP_MS = 5 * IN_MILLISECONDS;

    // Summoner's Rift structures (922100-922105: Order even, Chaos odd) and the
    // lane minions (Order 922110/1/4/5, Chaos 922112/3/6/7).
    constexpr uint32 RIFT_STRUCTURE_FIRST = 922100;
    constexpr uint32 RIFT_STRUCTURE_LAST = 922105;

    // Building creature -> its invisible collision-shell gameobject (the
    // --collision-only conversion of the same model). The AI summons the
    // shell itself, co-located and co-oriented, so placing a building is ONE
    // spawn: the creature. No separate .gobject add, no DB gameobject row.
    struct RtsBuildingShell
    {
        uint32 creatureEntry;
        uint32 shellEntry;
    };
    constexpr RtsBuildingShell RTS_BUILDING_SHELLS[] =
    {
        { 900116, 900001 }, // Goblin Workshop
        { 922100, 300600 }, // Summoner's Rift: Order Turret
        { 922101, 300601 }, // Summoner's Rift: Chaos Turret
        { 922102, 300602 }, // Summoner's Rift: Order Inhibitor
        { 922103, 300603 }, // Summoner's Rift: Chaos Inhibitor
        { 922104, 300604 }, // Summoner's Rift: Order Nexus
        { 922105, 300605 }, // Summoner's Rift: Chaos Nexus
    };

    uint32 ShellEntryFor(uint32 creatureEntry)
    {
        for (RtsBuildingShell const& pair : RTS_BUILDING_SHELLS)
            if (pair.creatureEntry == creatureEntry)
                return pair.shellEntry;
        return 0;
    }

    // The War for Tanaris (BattlegroundTRTWar) the player is fighting in, or null.
    BattlegroundTRT* WarOf(Player* player)
    {
        Battleground* bg = player ? player->GetBattleground() : nullptr;
        if (!bg || bg->GetTypeID(true) != BATTLEGROUND_TRT || player->FindMap() != bg->FindBgMap())
            return nullptr;
        BattlegroundTRT* tanaris = static_cast<BattlegroundTRT*>(bg);
        return tanaris->War().IsActive() ? tanaris : nullptr;
    }

    bool IsWarStructure(uint32 entry)
    {
        return entry == TRT_WAR_ENTRY_WORKSHOP || entry == TRT_WAR_ENTRY_CANNON || entry == TRT_WAR_ENTRY_CORE_ALLIANCE || entry == TRT_WAR_ENTRY_CORE_HORDE;
    }

    // Structures are what armies are for: a commander's own blows count for less.
    constexpr float WAR_PLAYER_VS_STRUCTURE = 0.4f;
}

struct RtsBuildingAI : public CreatureAI
{
    explicit RtsBuildingAI(Creature* creature)
        : CreatureAI(creature), _sinceLastHit(0)
    {
        creature->SetReactState(REACT_PASSIVE);
        // Belt: the non-control seat already makes rider-driven movement
        // impossible, but the rule is EXACT zero with no code path exempt,
        // so the unit's own turn rate is pinned too (SetSpeedRate has no
        // floor clamp - a true 0 survives).
        creature->SetSpeed(MOVE_TURN_RATE, 0.0f);
    }

    // Structures never act on their own: no target selection, no chasing, no
    // retaliation. Combat exists only as a record of who is hitting them.
    void AttackStart(Unit* /*victim*/) override { }
    void JustEngagedWith(Unit* /*attacker*/) override { _sinceLastHit = 0; }

    void JustAppeared() override
    {
        uint32 const shellEntry = ShellEntryFor(me->GetEntry());
        if (!shellEntry)
            return;

        // Adopt a shell that already exists at this spot (a DB-spawned one,
        // or one left standing from this creature's previous life) rather
        // than stacking a second collision mesh inside it.
        if (GameObject* existing = me->FindNearestGameObject(shellEntry, 1.0f))
        {
            _shellGuid = existing->GetGUID();
            return;
        }

        if (GameObject* shell = me->SummonGameObject(shellEntry, me->GetPosition(),
                QuaternionData::fromEulerAnglesZYX(me->GetOrientation(), 0.0f, 0.0f), 0s))
            _shellGuid = shell->GetGUID();
    }

    // A dead building is rubble: the kill target is gone, so the collision
    // shell goes with it and the footprint becomes walkable.
    void JustDied(Unit* /*killer*/) override
    {
        if (GameObject* shell = ObjectAccessor::GetGameObject(*me, _shellGuid))
            shell->Delete();
        _shellGuid.Clear();
    }

    void DamageTaken(Unit* attacker, uint32& damage,
                     DamageEffectType damageType, SpellInfo const* spellInfo) override
    {
        _sinceLastHit = 0;

        // Summoner's Rift: League's structures take only basic attacks from
        // champions (a swing, Auto Shot, a wand, Shoot, Throw - not an ability,
        // a damage over time or an item's passive); minions and pets hit them
        // as ever. League's backdoor plating is armour BattlegroundSRF puts on.
        uint32 const entry = me->GetEntry();
        if (entry >= RIFT_STRUCTURE_FIRST && entry <= RIFT_STRUCTURE_LAST && attacker && attacker->GetTypeId() == TYPEID_PLAYER)
            if (damageType == DOT || (spellInfo && !RiftProgression::IsRangedBasicAttack(spellInfo)))
                damage = 0;

        if (attacker && IsWarStructure(entry) && me->GetMap()->IsBattleground() && attacker->GetCharmerOrOwnerPlayerOrPlayerItself())
            damage = uint32(float(damage) * WAR_PLAYER_VS_STRUCTURE);
    }

    // Summoner's Rift: League's structures can never be healed. Chain Heal and
    // the other area heals jump to the most hurt friendly unit in reach - a
    // turret its lane had nearly brought down - so a Chaos healer near the mid
    // turret kept lifting it from 1 health back to half, again and again.
    void HealReceived(Unit* healer, uint32& heal) override
    {
        uint32 const entry = me->GetEntry();
        if (entry >= RIFT_STRUCTURE_FIRST && entry <= RIFT_STRUCTURE_LAST && heal)
        {
            TC_LOG_INFO("bg.battleground", "Summoner's Rift: {} ({}) at {}/{} refused {} healing from {}.", me->GetName(),
                me->GetGUID().ToString(), me->GetHealth(), me->GetMaxHealth(), heal, healer ? healer->GetName() : "nobody");
            heal = 0;
        }

        // A Core that can be healed is a match that does not end.
        if (entry == TRT_WAR_ENTRY_CORE_ALLIANCE || entry == TRT_WAR_ENTRY_CORE_HORDE)
            heal = 0;
    }

    void UpdateAI(uint32 diff) override
    {
        // A building is architecture: keep it pinned even if the addon aura
        // is ever dispelled or a future building template forgets the aura.
        if (!me->HasUnitState(UNIT_STATE_ROOT))
            me->SetControlled(true, UNIT_STATE_ROOT);

        if (!me->IsInCombat())
            return;

        _sinceLastHit += diff;
        if (_sinceLastHit < RTS_BUILDING_COMBAT_DROP_MS)
            return;

        // Dropping the threat list and combat state releases every player the
        // building was holding in combat; their own client-side combat state
        // clears moments later, exactly like disengaging from a player.
        me->GetThreatManager().ClearAllThreat();
        me->CombatStop(true);
        _sinceLastHit = 0;
    }

private:
    uint32 _sinceLastHit;
    ObjectGuid _shellGuid;
};

class npc_rts_building : public CreatureScript
{
public:
    npc_rts_building() : CreatureScript("npc_rts_building") { }

    CreatureAI* GetAI(Creature* creature) const override
    {
        return new RtsBuildingAI(creature);
    }
};

// A bruiser, shredder or demolisher of the War for Tanaris. The battleground
// picks its target and moves it (TanarisWar::UpdateUnits); this only swings at
// what SetGUID names, and chases it. An empty guid ends the fight.
struct npc_rts_unit : public CreatureAI
{
    explicit npc_rts_unit(Creature* creature) : CreatureAI(creature) { }

    void AttackStart(Unit* /*who*/) override { }
    void MoveInLineOfSight(Unit* /*who*/) override { }

    void SetGUID(ObjectGuid const& guid, int32 /*id*/) override
    {
        _target = guid;
        Unit* victim = guid.IsEmpty() ? nullptr : ObjectAccessor::GetUnit(*me, guid);
        if (!victim)
        {
            _target.Clear();
            me->AttackStop();
            return;
        }
        me->Attack(victim, true);
        me->GetMotionMaster()->Clear();
        me->GetMotionMaster()->MoveChase(victim);
    }

    void UpdateAI(uint32 /*diff*/) override
    {
        if (_target.IsEmpty())
            return;
        Unit* victim = ObjectAccessor::GetUnit(*me, _target);
        if (!victim || !victim->IsAlive() || !me->IsValidAttackTarget(victim))
        {
            _target.Clear();
            me->AttackStop();
            return;
        }
        if (me->GetVictim() != victim)
            me->Attack(victim, true);
        DoMeleeAttackIfReady();
    }

    // What each is for: bruisers fight, shredders cut buildings down as well
    // as they fight, demolishers are for buildings.
    void DamageDealt(Unit* victim, uint32& damage, DamageEffectType /*damageType*/) override
    {
        bool const structure = victim->GetTypeId() == TYPEID_UNIT && IsWarStructure(victim->GetEntry());
        float share = 1.0f;
        switch (me->GetEntry())
        {
            case TRT_WAR_ENTRY_BRUISER:    share = structure ? 0.5f : 1.0f; break;
            case TRT_WAR_ENTRY_DEMOLISHER: share = structure ? 2.5f : 1.0f; break;
            default: break;
        }
        damage = uint32(float(damage) * share);
    }

    void EnterEvadeMode(EvadeReason /*why*/) override
    {
        _target.Clear();
        me->CombatStop(true);
    }

private:
    ObjectGuid _target;
};

// 90216 Summon Goblin Workshop. In the War for Tanaris it is bought with
// supplies and put up by the battleground; anywhere else it is a plain summon.
class spell_rts_workshop : public SpellScript
{
    PrepareSpellScript(spell_rts_workshop);

    SpellCastResult CheckPlacement()
    {
        Player* player = GetCaster()->ToPlayer();
        BattlegroundTRT* bg = WarOf(player);
        WorldLocation const* dest = GetExplTargetDest();
        if (!bg || !dest)
            return SPELL_CAST_OK;
        if (char const* why = bg->War().CannotBuildWorkshop(*bg, player, *dest))
        {
            player->GetSession()->SendNotification("%s", why);
            return SPELL_FAILED_DONT_REPORT;
        }
        return SPELL_CAST_OK;
    }

    void HandleSummon(SpellEffIndex effIndex)
    {
        Player* player = GetCaster()->ToPlayer();
        BattlegroundTRT* bg = WarOf(player);
        if (!bg)
            return;
        PreventHitDefaultEffect(effIndex);
        if (WorldLocation const* dest = GetExplTargetDest())
            bg->War().BuildWorkshop(*bg, player, *dest);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_rts_workshop::CheckPlacement);
        OnEffectHit += SpellEffectFn(spell_rts_workshop::HandleSummon, EFFECT_0, SPELL_EFFECT_SUMMON);
    }
};

// CCGAMEREQ "RTS:<request>": the war panel.
void HandleWarRequest(Player* sender, std::string_view argument)
{
    if (BattlegroundTRT* bg = WarOf(sender))
        bg->War().HandleRequest(*bg, sender, argument);
}

// .rts: start a War for Tanaris without a lobby, and look into one that is
// running. Every one takes the player it is about, so it works from the console.
class rts_commandscript : public CommandScript
{
public:
    using PlayerIdentifier = Trinity::ChatCommands::PlayerIdentifier;

    rts_commandscript() : CommandScript("rts_commandscript") { }

    Trinity::ChatCommands::ChatCommandTable GetCommands() const override
    {
        using namespace Trinity::ChatCommands;
        static ChatCommandTable rtsTable =
        {
            { "start",    HandleStart,    rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "state",    HandleState,    rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "watch",    HandleWatch,    rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "supplies", HandleSupplies, rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "workshop", HandleWorkshop, rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "do",       HandleDo,       rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
        };
        static ChatCommandTable commandTable =
        {
            { "rts", rtsTable },
        };
        return commandTable;
    }

    static BattlegroundTRT* Find(ChatHandler* handler, PlayerIdentifier const& who, Player*& player)
    {
        player = who.GetConnectedPlayer();
        BattlegroundTRT* bg = WarOf(player);
        if (!bg)
            handler->SendSysMessage(player ? "That player is not in a War for Tanaris." : "That player is not online.");
        return bg;
    }

    // Against the computer, on the Alliance side, after ten seconds.
    static bool HandleStart(ChatHandler* handler, PlayerIdentifier who)
    {
        Player* player = who.GetConnectedPlayer();
        if (!TanarisWar::IsEnabled() || !player || player->InBattleground() || player->InBattlegroundQueue() || player->IsBeingTeleported() || !player->IsAlive())
        {
            handler->SendSysMessage("The war is off on this realm, or that player cannot join one now.");
            return true;
        }
        Battleground* bgTemplate = sBattlegroundMgr->GetBattlegroundTemplate(BATTLEGROUND_TRT);
        PvPDifficultyEntry const* bracket = bgTemplate ? GetBattlegroundBracketByLevel(bgTemplate->GetMapId(), player->GetLevel()) : nullptr;
        Battleground* bg = bracket ? sBattlegroundMgr->CreateNewBattleground(BATTLEGROUND_TRT, bracket, 0, false, true) : nullptr;
        if (!bg)
        {
            handler->SendSysMessage("The battleground could not be created.");
            return true;
        }
        bg->ConfigureCustomGame(BattlegroundCustomRules());
        bg->SetCustomGameBotOnlyPreparation(true);
        bg->SetMinPlayersPerTeam(0);
        bg->SetMinPlayers(0);
        bg->StartBattleground();

        BattlegroundQueueTypeId const queueType = BattlegroundMgr::BGQueueTypeId(bg->GetTypeID(), bg->GetArenaType());
        uint32 const queueSlot = player->AddBattlegroundQueueId(queueType);
        if (queueSlot >= PLAYER_MAX_BATTLEGROUND_QUEUES)
        {
            handler->SendSysMessage("That player has no free battleground slot.");
            return true;
        }
        player->SetBattlegroundEntryPoint();
        player->SetInviteForBattlegroundQueueType(queueType, bg->GetInstanceID());
        player->SetFactionForRace(RACE_HUMAN);
        player->SetBGTeam(ALLIANCE);
        player->SetBattlegroundId(bg->GetInstanceID(), bg->GetTypeID(), queueSlot, true, false, TEAM_ALLIANCE);
        bg->IncreaseInvitedCount(ALLIANCE);
        WorldPacket status;
        sBattlegroundMgr->BuildBattlegroundStatusPacket(&status, bg, queueSlot, STATUS_WAIT_JOIN, 0, 0, bg->GetArenaType(), ALLIANCE);
        player->SendDirectMessage(&status);
        sBattlegroundMgr->SendToBattleground(player, bg->GetInstanceID(), bg->GetTypeID());
        handler->PSendSysMessage("War for Tanaris %u started for %s.", bg->GetInstanceID(), player->GetName().c_str());
        return true;
    }

    static bool HandleState(ChatHandler* handler, PlayerIdentifier who)
    {
        Player* player = nullptr;
        if (BattlegroundTRT* bg = Find(handler, who, player))
            for (std::string const& line : bg->War().Describe(*bg))
                handler->SendSysMessage(line);
        return true;
    }

    static bool HandleWatch(ChatHandler* handler, PlayerIdentifier who)
    {
        Player* player = nullptr;
        if (BattlegroundTRT* bg = Find(handler, who, player))
        {
            bg->War().SetWatched(!bg->War().IsWatched());
            handler->SendSysMessage(bg->War().IsWatched() ? "The computer now runs both sides." : "The players command again.");
        }
        return true;
    }

    static bool HandleSupplies(ChatHandler* handler, PlayerIdentifier who, int32 amount)
    {
        Player* player = nullptr;
        if (BattlegroundTRT* bg = Find(handler, who, player))
            handler->SendSysMessage(bg->War().GrantSupplies(player, float(amount)) ? "Granted." : "That player is not commanding.");
        return true;
    }

    // So many yards ahead of the player, its gate toward them.
    static bool HandleWorkshop(ChatHandler* handler, PlayerIdentifier who, float yards)
    {
        Player* player = nullptr;
        if (BattlegroundTRT* bg = Find(handler, who, player))
        {
            Position pos = player->GetPosition();
            pos.m_positionX += std::cos(player->GetOrientation()) * yards;
            pos.m_positionY += std::sin(player->GetOrientation()) * yards;
            char const* why = bg->War().CannotBuildWorkshop(*bg, player, pos);
            if (!why)
                bg->War().BuildWorkshop(*bg, player, pos);
            handler->SendSysMessage(why ? why : "Built.");
        }
        return true;
    }

    // What the war panel would send: "TRAIN:0", "ORDER:7:A:1", "CANNON".
    static bool HandleDo(ChatHandler* handler, PlayerIdentifier who, std::string_view request)
    {
        Player* player = nullptr;
        if (BattlegroundTRT* bg = Find(handler, who, player))
        {
            bg->War().HandleRequest(*bg, player, request);
            handler->SendSysMessage("Sent.");
        }
        return true;
    }
};

void AddSC_rts_building()
{
    new rts_commandscript();
    new npc_rts_building();
    RegisterCreatureAI(npc_rts_unit);
    RegisterSpellScript(spell_rts_workshop);
    AddonRequestRoutes::Register("RTS", &HandleWarRequest);
}
