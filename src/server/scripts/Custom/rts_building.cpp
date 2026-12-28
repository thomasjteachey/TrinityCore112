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
#include "ObjectAccessor.h"
#include "RiftProgression.h"
#include "Player.h"
#include "RBAC.h"
#include "ScriptMgr.h"
#include "SpellInfo.h"
#include "SpellScript.h"
#include "ThreatManager.h"
#include "Vehicle.h"
#include "WorldPacket.h"
#include "WorldSession.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace
{
    constexpr uint32 TANARIS_MAP = 1620;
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
        return TanarisWar::ShellOf(creatureEntry);      // the War for Tanaris' buildings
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

// What places a building of the War for Tanaris (BUILDINGS, TanarisWarTech.h):
// 90216 Summon Goblin Workshop, 95500-95509 the others. In the war it is bought
// with supplies and put up by the battleground; anywhere else it is a plain summon.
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
        std::string const why = bg->War().CannotBuild(*bg, player, TanarisWar::BuildingOf(GetSpellInfo()->Id), *dest);
        if (why.empty())
            return SPELL_CAST_OK;
        player->GetSession()->SendNotification("%s", why.c_str());
        return SPELL_FAILED_DONT_REPORT;
    }

    void HandleSummon(SpellEffIndex effIndex)
    {
        Player* player = GetCaster()->ToPlayer();
        BattlegroundTRT* bg = WarOf(player);
        if (!bg)
            return;
        PreventHitDefaultEffect(effIndex);
        if (WorldLocation const* dest = GetExplTargetDest())
            bg->War().Build(*bg, player, TanarisWar::BuildingOf(GetSpellInfo()->Id), *dest);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_rts_workshop::CheckPlacement);
        OnEffectHit += SpellEffectFn(spell_rts_workshop::HandleSummon, EFFECT_0, SPELL_EFFECT_SUMMON);
    }
};

// 95520-95522 Hire Melee Fighter, Ranged Fighter, Healer on the workshop's own bar,
// 95533-95541 Hire Warrior to Hire Druid on the other buildings': cast by the
// building for the commander in its seat.
class spell_rts_hire : public SpellScript
{
    PrepareSpellScript(spell_rts_hire);

    void HandleHire(SpellEffIndex /*effIndex*/)
    {
        Creature* building = GetCaster()->ToCreature();
        Vehicle* seats = building ? building->GetVehicleKit() : nullptr;
        Unit* rider = seats ? seats->GetPassenger(0) : nullptr;
        Player* player = rider ? rider->ToPlayer() : nullptr;
        if (BattlegroundTRT* bg = WarOf(player))
            bg->War().Hire(*bg, player, building, GetSpellInfo()->Id);
    }

    void Register() override
    {
        OnEffectHit += SpellEffectFn(spell_rts_hire::HandleHire, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// Who is strong against whom among the war's soldiers: 25% more damage, for whoever
// wears the buff that says so (COUNTERS, TanarisWarTech.h).
class rts_counter_unitscript : public UnitScript
{
public:
    rts_counter_unitscript() : UnitScript("rts_counter_unitscript") { }

    template <typename Damage>
    static void Raise(Unit const* target, Unit const* attacker, Damage& damage)
    {
        if (attacker && attacker->GetMapId() == TANARIS_MAP && damage > 0)
            damage = Damage(float(damage) * TanarisWar::CounterDamage(attacker, target));
    }

    void ModifyMeleeDamage(Unit* target, Unit* attacker, uint32& damage) override { Raise(target, attacker, damage); }
    void ModifySpellDamageTaken(Unit* target, Unit* attacker, int32& damage) override { Raise(target, attacker, damage); }
    void ModifyPeriodicDamageAurasTick(Unit* target, Unit* attacker, uint32& damage) override { Raise(target, attacker, damage); }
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
            { "build",    HandleBuild,    rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "train",    HandleTrain,    rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "hurry",    HandleHurry,    rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "clear",    HandleClear,    rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "recruit",  HandleRecruit,  rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "do",       HandleDo,       rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "xp",       HandleXp,       rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "plan",     HandlePlan,     rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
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

    // Against the computer, on the Alliance side, after ten seconds. "tree" plays
    // it with the tech tree, whatever the realm is set to.
    static bool HandleStart(ChatHandler* handler, PlayerIdentifier who, Optional<EXACT_SEQUENCE("tree")> tree)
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
        // Given a bot of the world, the computer plays itself: no client needed.
        // The bot only stands there for the other commands to name.
        if (player->GetSession()->IsVirtualSession())
        {
            static_cast<BattlegroundTRT*>(bg)->War().SetWatched(true);
            player->SetGameMaster(true);
        }
        bg->StartBattleground();
        if (tree)
            static_cast<BattlegroundTRT*>(bg)->War().ForceTechTree();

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
        return HandleBuild(handler, who, BUILDING_WORKSHOP, yards, {});
    }

    // The same for any building: its number is its row in BUILDINGS (TanarisWarTech.h).
    // With a bearing in degrees it goes up there, and the player is turned to it.
    static bool HandleBuild(ChatHandler* handler, PlayerIdentifier who, uint8 type, float yards, Optional<float> degrees)
    {
        Player* player = nullptr;
        BattlegroundTRT* bg = Find(handler, who, player);
        if (!bg || type >= BUILDING_TYPES)
            return true;
        Position pos = player->GetPosition();
        float const angle = degrees ? *degrees * float(M_PI) / 180.0f : player->GetOrientation();
        pos.m_positionX += std::cos(angle) * yards;
        pos.m_positionY += std::sin(angle) * yards;
        std::string const why = bg->War().CannotBuild(*bg, player, TanarisWarBuilding(type), pos);
        if (why.empty())
        {
            bg->War().Build(*bg, player, TanarisWarBuilding(type), pos);
            if (degrees)
                player->NearTeleportTo(player->GetPositionX(), player->GetPositionY(), player->GetPositionZ(), angle);
        }
        handler->SendSysMessage(why.empty() ? "Built." : why);
        return true;
    }

    // A soldier, by its row in SOLDIERS (TanarisWarTech.h), without climbing in.
    static bool HandleTrain(ChatHandler* handler, PlayerIdentifier who, uint8 soldier)
    {
        Player* player = nullptr;
        if (BattlegroundTRT* bg = Find(handler, who, player))
        {
            std::string const why = bg->War().TrainFor(player, soldier);
            handler->SendSysMessage(why.empty() ? "In training." : why);
        }
        return true;
    }

    // Whatever is being built, trained or researched, on both sides, is done now.
    static bool HandleHurry(ChatHandler* handler, PlayerIdentifier who)
    {
        Player* player = nullptr;
        if (BattlegroundTRT* bg = Find(handler, who, player))
        {
            bg->War().Hurry(bg->GetBgMap());
            handler->SendSysMessage("Done.");
        }
        return true;
    }

    // What stands at that mine (0 to 6) falls: the camp that guards it, or else the Core there.
    static bool HandleClear(ChatHandler* handler, PlayerIdentifier who, uint8 mine)
    {
        Player* player = nullptr;
        if (BattlegroundTRT* bg = Find(handler, who, player))
        {
            std::string const why = bg->War().Clear(bg->GetBgMap(), player, mine);
            handler->SendSysMessage(why.empty() ? "Done." : why);
        }
        return true;
    }

    // Soldiers at once and for nothing, so many yards ahead of the player: melee,
    // ranged and healers, for the player or (1) for the other side.
    static bool HandleRecruit(ChatHandler* handler, PlayerIdentifier who, uint8 enemy, uint8 melee, uint8 ranged, uint8 healers, float yards)
    {
        Player* player = nullptr;
        if (BattlegroundTRT* bg = Find(handler, who, player))
        {
            Position pos = player->GetPosition();
            pos.m_positionX += std::cos(player->GetOrientation()) * yards;
            pos.m_positionY += std::sin(player->GetOrientation()) * yards;
            std::array<uint8, TRT_WAR_KINDS> const counts = { { melee, ranged, healers } };
            for (uint8 kind = 0; kind < TRT_WAR_KINDS; ++kind)
                bg->War().Reinforce(player, enemy != 0, kind, std::min<uint8>(counts[kind], 20), pos);
            handler->SendSysMessage("They are on their way.");
        }
        return true;
    }

    // The computer's opening, on the player's side (0) or the other (1): 0 rush, 1 timing attack, 2 turtle.
    static bool HandlePlan(ChatHandler* handler, PlayerIdentifier who, uint8 enemy, uint8 plan)
    {
        Player* player = nullptr;
        if (plan >= TRT_WAR_PLANS)
            return false;
        if (BattlegroundTRT* bg = Find(handler, who, player))
        {
            bg->War().SetPlan(player, enemy != 0, TanarisWarPlan(plan));
            handler->SendSysMessage("So it will be.");
        }
        return true;
    }

    // Hero's experience for the player, or (1) for whoever leads the other side.
    static bool HandleXp(ChatHandler* handler, PlayerIdentifier who, uint8 enemy, uint32 amount)
    {
        Player* player = nullptr;
        if (BattlegroundTRT* bg = Find(handler, who, player))
            handler->SendSysMessage(bg->War().GrantExperience(player, enemy != 0, amount) ? "Granted." : "That player is not commanding.");
        return true;
    }

    // What the war panel would send: "TECH:0", "ORDER:7:A:1", "CANNON".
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
    new rts_counter_unitscript();
    RegisterSpellScript(spell_rts_workshop);
    RegisterSpellScript(spell_rts_hire);
    AddonRequestRoutes::Register("RTS", &HandleWarRequest);
}
