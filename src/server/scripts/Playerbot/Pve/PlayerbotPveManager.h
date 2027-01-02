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

#ifndef TRINITY_PLAYERBOT_PVE_MANAGER_H
#define TRINITY_PLAYERBOT_PVE_MANAGER_H

#include "Define.h"
#include "ObjectGuid.h"

#include <map>
#include <string>
#include <vector>

class Map;
class Player;
class Unit;
class WorldObject;
struct Position;

namespace playerbot
{
struct PveConfig
{
    bool enabled = false;
    float companionFollowDistance = 2.5f;
    float companionAssistRadius = 45.0f;
    uint32 autoReviveSeconds = 30;
    float restHealthPct = 60.0f;
    float restManaPct = 50.0f;
    // Seconds a bot must hold an item taken from a PLAYER's death chest before it
    // may list it. Long enough to corpse-run back and take it off the bot.
    uint32 deathChestAuctionHoldSeconds = 300;    // 5 minutes to run back for it
    uint32 deathChestAuctionReleaseSeconds = 60;  // ...then one of that owner's things a minute
    bool chestTauntEnabled = true;
    // And the follow-up, sent when the hold lapses and the gear is actually
    // listed. Separate from the taunt because it is a different message doing a
    // different job: the taunt gloats at the moment of theft, this one tells
    // somebody where their sword went and what it costs to get it back.
    bool chestAuctionNoticeEnabled = true;
    // Bots drinking for fun. Nothing here touches recovery - a bot only opens a
    // bottle when it needs nothing, and never instead of water.
    bool tavernEnabled = true;
    uint32 tavernMinMinutes = 25;
    uint32 tavernMaxMinutes = 90;
    uint32 tavernMaxDrunk = 100;
    // Fitness to START a fight with a person. The rest thresholds above only
    // decide when to sit down; these decide when a bot is fit to open on
    // somebody, and are deliberately higher.
    float playerEngageMinHealthPct = 85.0f;
    float playerEngageMinManaPct = 80.0f;
    bool autoLearnSpellsOnLevelUp = true;
    bool grindEnabled = false;
    float grindSearchRadius = 60.0f;
    // Navmesh A* queries the whole bot fleet may issue per second. These run
    // on the map-update thread that also resolves human combat, so this is
    // really a cap on how much player-visible latency the bots may cause.
    uint32 pathBudgetPerSecond = 150;
    // Multiplies the anchor price a bot asks for an item. Bots undercut each
    // other by 5% a pass, so an unmultiplied anchor walks the whole market
    // down to the vendor floor; this is the headroom that race runs in.
    float auctionPriceMultiplier = 10.0f;
    // Common materials are listed in respectable lots rather than dribbled
    // out one at a time. Capped by the item's own max stack size.
    uint32 auctionMinTradeGoodStack = 10;
    // Per-unit sell value at or above which a material is worth listing on
    // its own, however few the bot has.
    uint32 auctionValuableUnitCopper = 1000;
    // Multiple of an item's vendor price that the auction ask never goes
    // below - and, being the same number, the market price at which listing
    // stops being worth doing at all.
    float auctionVendorFloorFactor = 1.5f;
    // How far a seller undercuts the standing lot, in copper PER UNIT. A flat
    // step rather than a percentage, so the market drifts down instead of
    // collapsing geometrically.
    uint32 auctionUndercutCopper = 1;
    // How many SLOTS one item id may occupy in a bot's bags before the
    // surplus is thrown away. By slot, not by quantity: one stack of twenty
    // potions is harmless, twenty stacks of one potion is twenty slots.
    uint32 maxSlotsPerItemEntry = 3;
    // And the other axis: how many UNITS of one consumable a bot may hold at
    // all. The slot cap above cannot see a bot carrying one each of forty
    // different consumables, which is the shape the live fleet actually takes.
    // 0 disables.
    //
    // Five, to match the items that stack lowest - most potions cap at five, so
    // this is "one stack of the tightest thing you can carry". The ration
    // restock gate and purchase size are DERIVED from this rather than fixed:
    // at the old default of twenty nothing collided, but a smaller cap trimmed
    // a food entry below the hardcoded "buy more when under ten" line and the
    // bot shuttled between the merchant and the bin forever. See
    // RationRestockTarget / RationPurchaseUnits.
    uint32 maxUnitsPerConsumable = 5;
    // What a bot pays for food and water, as a percentage of the counter price.
    // Rations were the fleet's largest gold sink (~2,200g a day, most of a level
    // 60's income), and a bot that cannot afford them eats for free at the same
    // level-scaled rate anyway. 0 makes them free.
    uint32 rationPricePct = 50;
    // The rogue energy consumable, and the energy level below which it is
    // worth drinking mid-fight. 0 disables.
    uint32 thistleTeaItemId = 7676;
    uint32 thistleTeaEnergyBelow = 25;
    // Stat scrolls (Agility, Strength, Stamina, Intellect, Spirit, Protection).
    // A bot reads one onto itself or a nearby bot every IntervalSeconds, but only
    // a scroll the auction house already has up; one that is not on the house is
    // listed instead, so people can always buy one. ShareYards 0 = itself only.
    bool buffScrollsEnabled = true;
    uint32 buffScrollIntervalSeconds = 60;
    float buffScrollShareYards = 20.0f;
    // How often a world bot thinks. The fast tick picks targets, fights and
    // moves; the slow tick starts rest and runs the housekeeping, each piece of
    // which keeps its own longer timer on top. Both in milliseconds.
    uint32 fastTickMs = 100;
    uint32 slowTickMs = 500;
    // How often a bot with nothing in hand looks for a creature to fight.
    uint32 grindScanMs = 1000;
    // With nothing worth fighting in range, how long a bot waits between strolls.
    uint32 grindWanderMinSeconds = 4;
    uint32 grindWanderMaxSeconds = 8;
    float grindWanderRadius = 40.0f;
    uint32 grindMaxLevelAbove = 3;
    uint32 grindMaxLevelBelow = 5;
    // Yards of detour a bot will accept per level of mismatch when choosing
    // something to grind. Nearest-wins alone had bots farming whatever was
    // underfoot; this makes a same-level mob worth walking for.
    float grindLevelMatchYards = 15.0f;
    bool grindAllowElites = false;
    // Devilsaur hunting (Playerbot.Pve.DevilsaurHunt.*), separate from
    // grindAllowElites: a bot that SKINS, with the skill to skin the dinosaur in
    // front of it, may seek out and fight the listed elites. The fight is
    // rescaled in Unit::DealDamage while BuffSpell - the hunter's marker - is
    // worn; DamageDonePct and DamageTakenPct are read there, not here.
    bool devilsaurHuntEnabled = false;
    std::vector<uint32> devilsaurHuntEntries;
    uint32 devilsaurHuntBuffSpell = 0;
    float devilsaurHuntSeekYards = 150.0f;
    uint32 devilsaurHuntMaxLevelsAbove = 3;
    // How often a qualifying skinner's relocation picks the hunting ground
    // instead of an ordinary cluster. Without this the hunt had no routing at
    // all: the seek below only ever found what the bot happened to be standing
    // next to, and nothing ever put it there.
    uint32 devilsaurHuntRouteChancePct = 50;
    bool lootEnabled = true;
    bool vendorEnabled = true;
    bool questsEnabled = true;
    bool equipUpgradesEnabled = true;
    bool buffsEnabled = true;
    bool talentsEnabled = true;
    bool relocateEnabled = true;
    // Counted in strolls, so it scales with the wander pause above: 12 at 4-8 s
    // is the minute and a half that 5 was at the old 12-25 s.
    uint32 relocateDryWanders = 12;
    std::vector<uint32> relocateMaps = { 0, 1 };
    // Open-world safety net: an autonomous PvE bot that never gets this far
    // from one anchor during the timeout is moved to a validated grind spot
    // in the zone it is already in.
    bool stuckRecoveryEnabled = true;
    float stuckRecoveryDistanceYards = 15.0f;
    uint32 stuckRecoverySeconds = 120;
    bool combatDiagnostics = false;
    // Temporary, and off by default: one line per gathering node a bot looks at
    // and could or could not take. Answers the only question the database cannot -
    // whether a given node type is actually out there being seen.
    bool gatherDiagnostics = false;
    // Journeys: destinations within this range are WALKED (segmented mmap
    // pathing) instead of teleported; 0 restores teleport-only travel.
    float travelWalkMaxDistance = 900.0f;
    // Real flight-master routes for longer travel (BFS over taxi edges,
    // bot pays the fare); teleport remains the last fallback.
    bool travelUseFlightPaths = true;
    // Bots browse their faction auction house and buy affordable gear
    // upgrades (delivered by mail, which bots now collect).
    bool auctionBuyEnabled = false;
    uint32 auctionBuyBudgetPct = 30;
    // How far BELOW the bot's own level an auction's ITEM LEVEL may sit before
    // the bot stops considering it at all. A hard floor under
    // auctionLevelsBehindPenalty, which only made stale gear score worse and
    // still let it win an empty or nearly worthless slot. Nothing is capped on
    // the way up: gear above the bot's level is a fine thing to buy.
    // 0 disables the floor.
    uint32 auctionMaxItemLevelsBehind = 12;
    uint32 auctionBuyMaxOverpayPct = 1200;
    // How many item levels a bot considers its whole auction budget worth.
    // Higher means more willing to pay for an upgrade.
    uint32 auctionBudgetWorthLevels = 15;
    // Hand bots riding skill and a mount at 40 and 60. They cannot visit a
    // riding trainer or a mount vendor - the trainer catch-up only walks class
    // trainers - so without this they run the entire climb on foot.
    bool grantMounts = true;

    // How many bots may PROACTIVELY start a fight with one person at a time,
    // sized by how much of their party is actually standing with them.
    //
    // Bots stay flagged and stay hostile: hostility cannot be made per-observer
    // on this core, so the budget decides only whether a bot CHOOSES to pull.
    // Retaliation is never gated - attacking a bot always gets you a fight.
    // How close an ORDINARY bot must be before it will pick a fight with a
    // person. Guardians keep their own, longer reach - they hold a zone and
    // noticing a visitor is the job - and the teleport-approach logic keeps
    // using the guardian value, because it has to stay above the 210 yard
    // landing distance to stop a just-dropped guardian re-approaching.
    float proactiveHuntYards = 125.0f;

    // How close a person has to be for a bot to count as having had its
    // contact. Being near somebody resets the aggression clock the same way
    // a fight does, so a bot that has been standing beside a player is not
    // instantly overdue the moment they leave.
    float aggressionResetYards = 200.0f;

    bool aggroBudgetEnabled = false;
    uint32 aggroBudgetSolo = 2;
    uint32 aggroBudgetPerExtraMember = 2;
    uint32 aggroBudgetMaxPerPlayer = 10;
    float aggroBudgetPartyRadius = 80.0f;
    // Item levels of value knocked off a purchase for each character level the
    // item sits below the buyer. Without it the scorer weighs item level gained
    // against price and nothing else, so a cheap scrap wins any slot that is
    // empty or nearly worthless - which is how level 40 bots ended up wearing
    // level 10 gear. 0 restores that behaviour.
    float auctionLevelsBehindPenalty = 0.35f;
    // Bots list the gear they cannot use, undercutting the standing price.
    bool auctionSellEnabled = false;
    // Gathering professions: two of herbalism/mining/skinning per bot,
    // auto-learned and ranked, nodes gathered mid-grind, corpses skinned.
    bool professionsEnabled = false;
    // What share of a miner's haul goes to the forge instead of to the house as
    // raw ore. The same share is applied a second time to the bars that come
    // back, which is what puts bronze and steel on the house alongside the
    // copper, tin and iron they are made from. 0 switches smelting off and the
    // fleet sells ore only.
    uint32 smeltSharePercent = 50;
    // Realm economy switch: off = the free eat/drink spells (L+ style);
    // on = bots buy real food/water/ammo from vendors and consume them (B+).
    bool restUseConsumables = false;
    // Accounts whose bots are PvP-only: no PvE behavior of any kind, they
    // idle at their sanctuary between battleground queues.
    std::vector<uint32> pvpOnlyAccountIds;
    // This percent of the fleet (guid-keyed, deterministic) is reborn at
    // the level cap: full level-1 reset and sent home. 0 disables.
    uint32 rebirthAtMaxLevelPercent = 0;
    // Rebirth into the bot's own zone band instead of all the way to level 1.
    bool rebirthZoneBanded = true;
    // Guild every managed bot is put into. Empty disables it.
    std::string guildName = "AI Uprising";
    // Veterans: how many bots skip the zone cycle, climb to the cap and stay.
    uint32 veteranBotCount = 20;
    // The configured fleet size, so veteranBotCount can be a real count.
    uint32 populationTarget = 256;
    // Characters sitting on the PvP-only accounts, counted at config load.
    uint32 pvpOnlyBotCount = 0;
    // At the bounty's PvP-bot rung, send transient copies of the PvP-only
    // characters instead of logged-in bots (PveManager::OnTransientHunterTick).
    bool transientBountyHunters = false;
    // How many of those copies may exist at once, realm-wide.
    uint32 transientBountyHunterMax = 12;
    // Hardcore realms: bots never join groups - invites are declined and
    // companion summons refused.
    bool declineGroupInvites = false;
    // The hardcore death-chest gameobject: bots loot these like any prize.
    uint32 hardcoreLootChestEntry = 0;
    // How long such a chest stands before despawning - a corpse run is only
    // worth starting while it could still be there.
    uint32 hardcoreChestDespawnSeconds = 600;
    // Zone guardians: this many bots per classic zone are pinned there at
    // the zone's classic level cap with XP gain frozen. 0 disables.
    uint32 zoneGuardiansPerZone = 0;
    // Drifters: bots drawn evenly out of the banded population that drift toward the
    // real people online, so the leveling world looks lived in wherever somebody
    // actually is. Split evenly across everyone online; zero disables it.
    uint32 drifterCount = 0;
    // How long a person must hold a zone before their drifters follow them
    // into it, that being just long enough to ignore somebody running across a
    // border and straight back. A flight path is handled separately and needs no
    // help from this: a person in the air is not counted as being in the zones
    // they pass over at all.
    // Ceiling on drifters in any ONE zone, counted across everyone standing
    // in it. The share is per person and the total is global, so without this
    // five people in one zone draw five shares into it. 0 disables the cap.
    uint32 drifterMaxPerZone = 10;
    // Added to drifterMaxPerZone for every person in the zone beyond the
    // first, so a busier zone holds a bigger crowd rather than a thinner
    // share of the same one.
    uint32 drifterPerExtraPerson = 2;
    // Nobody is left alone for long: a person who has not fought a bot for
    // this many minutes has one dropped at idleProdDropYards and walked in.
    // 0 disables the prod entirely.
    uint32 idleProdAfterMinutes = 15;
    float idleProdDropYards = 210.0f;
    // How long before an unanswered prod is tried again. A prod that never
    // arrives leaves the person just as alone as before.
    uint32 idleProdRetrySeconds = 120;
    uint32 drifterZoneDwellSeconds = 10;
    // Gold handed to a drifter each time it lands somewhere new, paid before
    // the auction sweep is queued. A bot that arrives broke sweeps the auction
    // house and buys nothing, so the purse and the shopping trip have to happen
    // in that order. Counted in GOLD, not copper.
    //
    // Scaled by the level band of the zone it lands in: drifterTeleportGold is
    // what the lowest band on the realm pays, drifterTeleportGoldMax what the
    // highest pays, and every band in between sits on the straight line through
    // those two by its midpoint. Max at or below the floor pays the floor flat;
    // both zero pays nothing.
    uint32 drifterTeleportGold = 1;
    uint32 drifterTeleportGoldMax = 1;
    // How far above its own level a bot will pick a fight with a person.
    // Four is the orange/red boundary the client draws: a target five or more
    // levels up is painted RED, the standard "you will lose this" signal, and a
    // bot that walks into one is donating a corpse. Everything up to and
    // including orange is fair game. Self-defence ignores this entirely.
    uint32 proactiveMaxLevelsAbove = 4;
    // And the floor under it: how far BELOW a bot a person may be and still be
    // picked on unprompted. Symmetric with the ceiling above by default.
    uint32 proactiveMaxLevelsBelow = 4;
    // How much bounty it takes to waive that floor. A single stack is one kill,
    // which is not yet somebody the realm should be sending a guardian after -
    // the waiver is meant for a person who has made a habit of it. 0 means no
    // amount of bounty ever waives the floor.
    uint32 proactiveBountyStacks = 5;
    // Seconds after a person resurrects in which no bot may start a fight with
    // them. 0 disables it.
    uint32 resurrectGraceSeconds = 60;
    // Seconds after a person kills a world bot in which no other bot may start
    // on them. Shortened by their bounty, down to nothing at the cap. 0
    // disables it.
    uint32 killBreatherSeconds = 120;
    // Minutes between two hunters that come for one person on their own idea:
    // the aggression clock and the zone guardian's approach. The bounty's
    // dispatch has its own clock. 0 disables it.
    uint32 hunterSpacingMinutes = 6;
    // How close a guardian tries to get to a real player. Guardians go to the
    // people rather than waiting to be found: the server already knows where
    // every player is, so this needs no searching. 0 disables the approach and
    // leaves guardians standing their post.
    // Must stay clear of PvePlayerTeleportMinimumDistance (210y): a bot that
    // teleports to a person lands at that range, so a smaller radius than the
    // drop puts it outside its own engage check the instant it arrives and it
    // just stands there.
    float guardianPlayerApproachYards = 225.0f;
    // Minutes without a fight against a real player before a guardian starts
    // landing closer and closer, until it is arriving on top of them.
    uint32 guardianEscalateAfterMinutes = 30;
    // Every bot carries an aggression score of 1-100, normally distributed and
    // stable for the life of the character, biased by class. It decides how
    // long the bot will go without fighting a person before it travels to one
    // and starts a fight: the most aggressive wait AggressionMinMinutes, the
    // most passive wait AggressionMaxMinutes. 0 for both disables the hunt for
    // ordinary bots and leaves it to the zone guardians.
    uint32 aggressionMinMinutes = 5;
    uint32 aggressionMaxMinutes = 90;
    // Losing a fight to a person makes a bot timid: for this long it will not
    // go looking for another one, and it relocates to a grind spot with nobody
    // around rather than staying where it just died. Scaled by the bot's own
    // aggression, so the brave shrug it off and the meek stay away.
    uint32 timidMinutes = 20;
    // How far a fleeing bot's new grind spot must be from the nearest person.
    float timidFleeYards = 500.0f;
};

// Open-world PvE behavior for managed random bots, layered on the existing
// PvP decision engine: companion mode (grouped with a human: follow, assist,
// rest, revive) and grind mode (idle bots fight nearby creatures to level).
// Combat itself reuses PvpCore::BuildClassSpellContext through the PvE
// engagement flag; this manager only owns target selection and the
// out-of-combat life around it.
class PveManager
{
public:
    static void LoadConfig();
    static PveConfig const& GetConfig();

    // Called from the world-update hook on the world thread: finalizes pending
    // companion summons/teleports and drains queued group-invite acceptances,
    // so all group mutations happen on the world thread.
    static void OnWorldUpdate(uint32 diffMs);

    // Called from RandomBotParticipationManager::ProcessPlayerLifecycle on the
    // bot's map-update thread (under the per-map decision lock). Internally
    // cadence-gated; inert inside battlegrounds and duels.
    static void OnPlayerLifecycleTick(Player* player);

    // The transient bounty hunters: copies of the PvP-only characters sent at a
    // player carrying a bounty at the PvP-bot rung (Centurion.Bounty.PvpBotStacks),
    // instead of logging those characters in. Each walks to its quarry and
    // fights it, is left alone by creatures and leaves them alone, and is gone
    // once the hunt is over. Spawned and retired on the world thread by
    // OnWorldUpdate.
    //
    // The tick: called from RandomBotParticipationManager::ProcessPlayerLifecycle
    // for every transient copy outside a battleground, on its map thread. A copy
    // that is not a hunter returns at once.
    static void OnTransientHunterTick(Player* player);

    // Whether this player is one of those hunters. Cheap for everyone else: a
    // session flag answers before any lock is taken. The hardcore ruleset asks it
    // to arm the FFA byte, which is the only way a copy with no War Mode setting
    // can fight the person it was sent after.
    static bool IsTransientBountyHunter(Player const* player);

    static void OnBotLogout(Player const* player);

    // --- bounty-board notices (scripts/Custom/custom_bounty_notices.cpp) ----
    //
    // A notice can put one bot on a scripted errand while it lasts. The notice
    // script decides who and when, and must clear the errand when the notice
    // ends; the manager owns the walking, the dispatch and the fighting.
    enum class NoticeErrandKind : uint8
    {
        Approach = 1,   // walk up to a person and stand facing them (a Mok'gora challenger)
        Escort   = 2,   // stay beside another bot and join its fights (a hunted bot's friends)
        Pursue   = 3,   // go after a person it is in a feud with and fight them
        Scene    = 4,   // stand where a tale puts it (SetSceneErrand, never SetNoticeErrand)
    };
    // Whether this errand's bot may be landed near its person (the 210 yard
    // dispatch) when it is far away: as the notices' switch says, or always or
    // never whatever it says - for a feature with a switch of its own.
    enum class NoticeDispatch : uint8
    {
        AsSwitched = 0,
        Always     = 1,
        Never      = 2,
    };
    static void SetNoticeErrand(ObjectGuid bot, NoticeErrandKind kind, ObjectGuid target,
        NoticeDispatch dispatch = NoticeDispatch::AsSwitched);
    static void ClearNoticeErrand(ObjectGuid bot);
    static bool HasNoticeErrand(ObjectGuid bot);
    // An Approach errand that is standing in challenge range of its person.
    static bool IsNoticeErrandArrived(ObjectGuid bot);

    // A bot somebody holds a notice on: kept online and out of battleground
    // queues until released. Bots on an errand are held as well.
    static void SetNoticeHeld(ObjectGuid bot, bool held);
    static bool IsNoticeHeld(ObjectGuid bot);

    // Whether a bot on an errand far from its person may be landed near them
    // (the 210 yard dispatch) or must walk. A config switch, set on every load.
    static void SetNoticeDispatchAllowed(bool allowed);

    // --- the realm's tales (scripts/Custom/custom_tales.cpp) ----------------
    //
    // A tale borrows a few bots and gives each a place to be. It is a notice
    // errand like the ones above: it replaces the bot's own life until it is
    // cleared, and it ends with the bot's session. World thread, maps idle.
    struct SceneOrder
    {
        ObjectGuid Follow;          // stand this near somebody, wherever they go...
        float Near = 6.0f;
        float X = 0.0f;             // ...or, with nobody to follow, on this spot
        float Y = 0.0f;
        float Z = 0.0f;
        float O = 0.0f;
        ObjectGuid Face;            // once there, look at them rather than along O
        bool Walk = false;          // at a walk, not a run
        bool Pacified = false;      // hit or not, it does not fight (a yielded duellist)
        float Reach = 2.0f;         // how near the spot is there
    };
    static void SetSceneErrand(ObjectGuid bot, SceneOrder const& order);

    enum class SceneLanding : uint8
    {
        Done    = 0,
        Retry   = 1,                // out of path budget this second: ask again
        Refused = 2,
    };
    // Why a cast could not be landed, added up over every try: what was wrong,
    // and how often. For the log line of a tale that found no way in.
    struct SceneRefusals
    {
        std::map<std::string, uint32> Counts;
        std::string LastSpot;       // the last landing spot turned down, and why

        void Add(std::string const& reason) { ++Counts[reason]; }
    };
    // Bring a tale's cast to one spot 210 yards from the person it is for: out
    // of everybody's sight, on ground that connects to them on foot. A bot that
    // is near enough to walk is left where it is. All of them or none.
    // Given a direction, the spots nearest to it are tried first.
    static SceneLanding LandSceneCast(std::vector<Player*> const& cast, Player* person,
        SceneRefusals* refusals = nullptr, float const* towards = nullptr);
    // Put one of a cast down somewhere of its own. Refused when anybody would see it arrive.
    static SceneLanding LandAt(Player* bot, Map* map, float x, float y, float z);
    // Whether nobody may strike anybody there: a town that is a sanctuary.
    static bool IsSheltered(Map const* map, float x, float y, float z);
    // Dry ground about this far from the person, near this direction, that they
    // can see and could walk to. With inView false it may be over the next hill.
    // Never in such a town, unless that is where they are.
    static SceneLanding FindSceneSpot(Player* person, float yards, float angle, float& x, float& y, float& z,
        bool inView = true);

    // Somebody else's already: a companion, a notice's bot, in a fight, on its
    // way to a summons, sent or raised to hunt a bounty. World thread.
    // evenHunting: a fight with what lives there does not count, and that is
    // what nearly all of them are in nearly all of the time.
    static bool IsSpokenFor(Player const* bot, bool evenHunting = false);

    // --- hired fighters (scripts/Custom/custom_hirelings.cpp) ---------------
    //
    // A world bot or a likeness (a transient copy) working for one person. The
    // hirelings script owns the contract and says when one starts and stops;
    // the manager owns what the fighter does in between. World thread, except
    // IsHirelingToldToStay.

    // Whether this bot could be hired right now, and if not, a few words that
    // finish "They are ...".
    static bool CanTakeHire(Player* bot, std::string& whyNot);

    // Ground a short walk behind the employer.
    static bool PickHirelingLanding(Player* employer, Position& landing);
    // Teleport a hired fighter to its employer. False when it cannot go yet.
    static bool BringHireling(Player* hireling, Player* employer);

    static void StartHireling(Player* hireling, ObjectGuid employer);
    static void StopHireling(ObjectGuid hireling);
    static bool IsHirelingToldToStay(ObjectGuid hireling);

    enum class HirelingOrder : uint8
    {
        Follow  = 0,
        Stay    = 1,
        Passive = 2,
        Attack  = 3,
    };
    static void OrderHireling(Player* hireling, HirelingOrder order, ObjectGuid target);

    // How aggressive this bot is by nature, 1-100 (the same figure the hunt
    // schedule and the GM stats feed read).
    static uint8 GetBotTemperament(Player const* bot);

    // Whose death chest this item came out of, while the bot that looted it is
    // still holding it back from the auction house for them. World or map
    // thread; takes its own lock.
    static bool GetChestLootOwner(ObjectGuid itemGuid, ObjectGuid& owner);

    // World-population shedding policy. The population manager owns sessions
    // and login/logout; the PvE manager owns the facts those decisions need:
    // drifter/local roles, local home zones, and death-chest auction holds.
    //
    // Priority 0 means do not log this bot out. Higher values are more
    // disposable. Starter bots rank first, then ordinary local bots in zones
    // with no human players.
    static uint8 GetWorldPopulationPrunePriority(Player* player, bool currentZoneHasHuman);

    // A starter bot is a local (banded) bot whose band home is a starter zone
    // and whose level is 10 or below. Where it is standing does not matter: a
    // level 50 crossing Elwynn is not one, and a level 5 whose home is Elwynn is
    // one even while it visits Stormwind. Starter bots stay out of the world
    // population. The home table is built from the complete bot roster, so this
    // answers for offline characters too.
    static bool IsWorldPopulationStarterBot(uint32 characterLowGuid, uint8 level);

    // Login preference for an offline character: 0=exclude (a starter bot),
    // 1=ordinary, 2=preferred (a local whose home currently contains a human),
    // 3=first (a zone guardian or a veteran, so a lower target sheds locals).
    static uint8 GetWorldPopulationLoginPriority(uint32 characterLowGuid, uint8 level, bool homeZoneHasHuman);
    static uint32 GetWorldPopulationHomeZone(uint32 characterLowGuid);
    static bool IsWorldPopulationStarterZone(uint32 zoneId);

    // False until the once-per-uptime band-home table exists. Until then no
    // starter bot can be recognised, so the population manager holds its logins
    // instead of logging starter bots in only to log them straight back out.
    static bool AreWorldPopulationHomesReady();

    // True while a bot is companion-bound to a human (or mid-summon): such a
    // bot must not be queued for battlegrounds or logged out by the
    // population rebalancer.
    static bool IsExemptFromBattlegroundOrchestration(Player const* player);

    // Master -> bot whisper command surface ("follow", "stay", "attack",
    // "passive", "come", "dismiss"). Returns true when the whisper was a
    // recognized PvE command and has been handled.
    static bool HandleWhisperCommand(Player* sender, Player* botReceiver, std::string const& command);

    // .playerbot pve summon <name>: logs the pool character in if needed,
    // teleports it to the summoner and joins the summoner's group.
    static bool RequestCompanionSummon(Player* summoner, std::string const& characterName, std::string& statusMessage);
    static bool RequestCompanionDismiss(Player* requester, Player* bot, std::string& statusMessage);

    // .playerbot pve reset [percent]: strips that share of the online
    // managed bots (companions excluded) back to freshly created level-1
    // characters and ports them to their racial starting spots.
    static uint32 ResetBotsToLevelOne(uint8 percent);
    // Send every managed bot to its assigned zone immediately.
    static uint32 RelocateBotsToHomeZones();
    // Wipe every auction in every house, escrowed items included. World
    // thread only - it mutates the live auction maps.
    static uint32 ClearAuctionHouse();
    // Wipe and re-spend every online managed bot's talents so existing bots
    // conform to the donor builds. Unlike the level-1 reset this deliberately
    // includes guardians and PvP-only bots: a build is a build wherever the
    // bot happens to be posted.
    static uint32 RespecBotsToDonorBuilds();

    // On a realm with Forever's classes: gives a transient copy the talents and
    // trainer spells its never logged in source character is missing. In memory
    // only; the source keeps what it has.
    static void PrepareForeverCopy(Player* copy, ObjectGuid const& source);

    // True for bots on Playerbot.Pve.PvpOnlyAccountIds: they skip every
    // PvE system and only answer the battleground orchestration.
    static bool IsPvpOnlyBot(Player const* player);

    // Whether this bot may pick this person as a target ON ITS OWN INITIATIVE.
    //
    // NOT a question about attackability - the hardcore pseudo-faction makes an
    // armed bot and any real player mutually attackable, and that is left alone
    // so a bot can always defend itself and anyone can always start a fight with
    // one. This asks the narrower question: may the bot start it?
    //
    // No unless the person armed War Mode, or carries a bounty. Consent is
    // assumed inside a battleground or arena (you queued for it) and in a duel
    // with the opponent who accepted. Answered from the same once-a-second
    // snapshot the rest of the proactive machinery reads, so it costs one short
    // scan and never a database or config lookup.
    //
    // Exported because the PvP class engine has its own fallback target scan
    // that runs outside the manager's engagement, and it must ask the same
    // question rather than keep a second answer.
    static bool MayProactivelyEngage(Player const* bot, Player const* human);

    // May this bot heal, shield, cleanse or buff this target right now?
    //
    // No while the target is in a fight with another player that is not the
    // bot's own: a passer-by looks on, whichever of the two it likes. Yes for
    // whoever it travels with, in battlegrounds and arenas, and whenever the
    // target is fighting no player. Map thread of the two.
    static bool MayLendAid(Player const* bot, Unit const* target);

    // A person had a hand in killing a world bot: nobody starts on them for a
    // while (killBreatherSeconds). Any thread.
    static void NoteBotSlainBy(Player const* person);

    // A validated patch of ground between minYards and maxYards of (fromX, fromY),
    // preferring preferredZoneId and falling back to the rest of the map.
    //
    // Answered entirely from the grind-spot cache, which is built once from
    // creature spawn CLUSTERS - so every candidate is somewhere three or more
    // creatures already stand. That makes it reachable and on the ground by
    // construction, and it costs ZERO pathfinding queries: no navmesh, no
    // PathGenerator, nothing that could compete with the fleet's path budget.
    //
    // Returns false rather than building the cache: the build stamps a zone id
    // on ~5900 points via sMapMgr->GetZoneId and must never run inside a map
    // thread answering a player's gossip click.
    //
    // seed makes the choice deterministic per caller, so asking twice for the
    // same contract gives the same place.
    static bool PickGroundSpotInBand(uint32 mapId, uint32 preferredZoneId, float fromX, float fromY,
        float minYards, float maxYards, uint32 seed,
        float& outX, float& outY, float& outZ, uint32& outZoneId);

    // Whether a real person is close enough to see something happen at this
    // spot. Bots do not count as witnesses, GMs do not either, and DEAD players
    // DO - a ghost is still somebody looking at the world.
    //
    // Exported because the hardcore ruleset asks the same question about a
    // bot's death chest that the remote chest looting asks about a chest.
    static bool AnyPersonWithin(WorldObject const* of, float yards);

    // One row per managed bot currently online, for the GM stats addon.
    //
    // The manager owns the per-bot state and its lock, so it does the reading;
    // callers get a flat snapshot they can aggregate however they like without
    // touching the live map.
    struct BotStatsRow
    {
        std::string Name;
        uint32 ZoneId = 0;
        uint32 MapId = 0;
        uint32 MoneyCopper = 0;
        uint8 Level = 0;
        uint8 Class = 0;
        uint8 Aggression = 0;
        uint8 Spec = 0;            // SpecTreeIndex (most talent points): 0/1/2, named client-side
        uint8 HealthPct = 0;
        uint8 PowerPct = 0;        // mana, when the class has any
        uint16 ItemLevel = 0;      // mean of equipped, 0 when naked
        uint32 DisplayId = 0;      // for the client's model view
        uint8 WornCount = 0;       // equipped pieces
        uint8 GreenPlus = 0;       // of those, uncommon or better
        uint16 TimidSeconds = 0;   // 0 when not timid
        bool InCombat = false;
        bool Travelling = false;
        bool PvpOnly = false;
        bool Dead = false;
        // Which population this bot belongs to, resolved server-side because
        // every input is server-side: the guardian post table, the veteran hash
        // and its config divisor, the PvP-only account list, the drifter roster
        // and the companion's master. 0 local, 1 guardian, 2 veteran, 3 pvp,
        // 4 drifter, 5 companion. Named client-side, like Spec.
        uint8 Role = 0;
    };
    static void CollectBotStats(std::vector<BotStatsRow>& out);

    // Config-gated trainer-spell catch-up whenever a managed bot levels.
    static void OnManagedBotLevelChanged(Player* player, uint8 oldLevel);

    static std::string BuildStatusLine(Player const* bot);
};

// The classic level band a zone is FOR, from kClassicZoneBands. Returns false
// for a zone with no band - a city, an instance, a battleground - which callers
// must read as "no opinion" rather than as a band of zero.
//
// Exported because the bands are realm rules, not a playerbot detail: the War
// Mode zone gate asks the same question about a person that the drifter draft
// asks about a bot, and two copies of this table would drift apart.
bool GetZoneLevelBand(uint32 zoneId, uint8& bottom, uint8& top);

// Whether this character's SPEC fights with a weapon in each hand.
//
// Exported for the same reason the zone bands are: the field kit has to answer
// it too, and it is not a question the kit can answer for itself. Proficiency
// is not the answer - every warrior can hold a shield and every warrior past
// twenty can dual wield, so only the spec separates a fury warrior from a
// protection one. Two copies of that rule would drift apart, and the drift
// would be silent: the kit would go on issuing shields to a spec the gear
// scorer was busy taking them off.
bool SpecPrefersDualWield(Player const* bot);

// The weapon types (ITEM_SUBCLASS_WEAPON_*) this character's spec fights with,
// for the field kit's hands. Today that is a rogue's talent tree: daggers for
// Assassination, swords, maces and fist weapons for Combat, swords and maces
// for Subtlety. Empty means any type will do - every other class. Exported for
// SpecPrefersDualWield's reason: it is the rule the gear scorer applies, and a
// kit with its own copy would keep issuing weapons the scorer takes back off.
std::vector<uint32> SpecWeaponSubclasses(Player const* bot);

// Whether this character's SPEC swings one two-handed weapon: Arms,
// Retribution, Enhancement - read off the talent points it has spent. For the
// field kit, which refills an empty main hand and would otherwise rank one-
// and two-handers together by level and follow a one-hander with a shield.
// Exported for SpecPrefersDualWield's reason.
bool SpecPrefersTwoHandedMainhand(Player const* bot);
}

#endif
