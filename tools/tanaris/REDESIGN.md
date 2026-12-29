# War for Tanaris, the redesign: plan and rules for everybody working on it

The owner (2026-12-27) wants this RTS "to be like wc3", with "the same strategic complexity as wc3 or sc2". Units stay
**playerbots**. Three sessions build it at once; the coordinator is the session "RTS with Goblin Workshop DLL".

What the owner has said, in their words where it matters:
- "lasso the map frame or something and command my units and attack move them"
- "a more advanced tech tree and a reason to build multiple unit production centers"
- **"i don't want a shorter field. just make mounts move faster if rush distance is the worry"**: the Cores stay put.
- The console should "look kinda like wc3" (done: `CENTURION_TanarisWar.lua`; our own art, never Blizzard's or the map's copied).
- Buildings must not go "on weird steep slopes", and a placement preview is red wherever the place is invalid (done for the
  workshop; every new building must do both).
- **"you should have to go inside a goblin workshop to train units, it shouldn't be global"**, and not with greyed buttons: "build it
  into the actual thing. like the way we used to have it is a vehicle so it had a mount spot and we could train from there (although
  you weren't allowed to rotate it)" (27 Dec). Every building that trains is boarded with a right-click and hires from its own bar:
  `npc_spellclick_spells`, Vehicle 1000 / seat 90000, `creature_template_spell`, `spell_rts_hire`; data in `tools/tanaris/garrison/`.
  Nothing hires from the console. What is queued goes on without you. The computer, which has no body, is exempt.
- **"there should be a way to increase your economy like gold mines and stuff and you train peons but have to build a core there or
  something. the cores should have less hp. enemy with no cores loses."**, and "you have to
  train peons and be in the actual core to train them" (28 Dec): see "Economy and winning" below.
- General taste: few mechanics that explain themselves, no second system for one job, nothing generic to unstick bots.

## The design
**Backbone Warcraft 3:** armies of about 20 bots a side, each soldier matters. From StarCraft: scouting,
building add-ons. From Sacrifice: you are on the field yourself, as the hero. All numbers are first guesses to tune.

| Part | Who | What |
|---|---|---|
| 1 Map control | control | Drag on the map to lasso, Shift adds. Right-click moves, or attacks an enemy or objective. A + click attack-moves. Hold, stop, patrol, control groups (Ctrl+1-9 to set, a click on their tab to select), queued orders with Shift, rally point per building. The map zooms. Portraits of the selected soldiers. The same orders by clicking the ground in the world. |
| 2 Base and tech | base | The Core upgrades twice (tiers 2, 3). Barracks (tier 1: warriors, paladins), Lodge (1: rogues, hunters), Sanctum (2: mages, warlocks), Temple (2: priests, shamans, druids), Goblin Workshop (2: bot-driven siege, good against buildings), Forge (1: upgrades for the whole army). Training takes 25-40 s, each building trains only its own classes and takes ONE add-on: two at once, or its elite unit. Counters between the classes. Upkeep: a big army earns less. Gold mines, peons and more Cores: "Economy and winning". |
| 3 Marching | field | Mounts about twice as fast for everybody in this mode (you, your soldiers, the enemy), out of fights: Core to Core (2,860 yards by road) in about 90 s instead of 205. Bots must still keep to the road. |
| 4 Computer | field | Groups gather at a rally point, march at the slowest one's pace and retreat together. Then openings: rush (first squad at about 2:30), timing attack (tier 2 and one upgrade at 6-8 min), turtle (cannons, tier 3). |
| 5 Scouting and hero | field | You see on the map only what your side can see. Neutral camps whose fall gives the hero levels and powers. |
| 6 Overhead camera | control, last | A camera over the battle with the same lasso and clicks in the world. |

## Economy and winning (owner, 28 Dec)
The owner on 28 Dec, to the base session: "this should be how you get money, not from camps. maybe the camps have gold mines there
instead", and "you can't build a core too close to a gold mine, similar to wc3 right" (yes).
Fixed by the owner: gold comes from mines only and the camps have mines, not pay; gold mines, peons you train while you sit in a Core (its own bar, nowhere else), a Core has to be built at a mine to use it, Cores with less health, a side without
Cores loses. The rest is the coordinator's first guess; numbers are to tune.
- **Gold is the one currency.** It replaces supplies under that name, and mines replace the wells' income: no income for holding a
  flag beside it. The five free mines lie in the five bigger camps, and a Core goes
  up there only once the camp is cleared; the two small camps give experience alone. Each side starts with a mine beside its Core and
  five peons at work.
- **Peons** walk between a mine and the nearest finished Core of their side within about 40 yards and carry gold; that is all the
  income there is, so killing peons hurts. At most eight are useful at one mine. They are trained in a Core, from its own bar like in every
  other building. They are plain creatures, not playerbots: they do not fight, and do not count against the army.
- **A mine runs dry**, so a side has to expand. How much is left stands on its tooltip and on the map.
- **A Core can be built only beside a free mine, not right on top of it** (one per mine; costly, slow to finish, preview red anywhere else with the reason,
  slope rule as always). An unfinished Core takes no gold and does not save a side from losing.
- **Cores have less health**: a dozen soldiers left alone with one bring it down in about a minute.
- **A side loses the moment its last finished Core falls.** The top bar shows how many Cores each side has, and the health of the
  one under attack.
Who: mines, peons, building and losing Cores, health, the end of the match: base (`Core(team)` now means several: every caller has to
say which one). The computer expanding, guarding its peons and raiding yours, and the top bar: field. Mines, peons and all Cores on the map: control.
Base starts, and pushes the types and functions the other two need (list of mines, Cores of a side) first, before the rest works.

### Choosing a second Core

Hover over **Gold** to compare sites. The list uses the last report from your side. Scout an open mine before committing the gold.
Each home mine starts with 3,000 gold. All five expansion mines start with 2,500 each. Clearing the camp opens the site to either side.

| Site | Guards | Suggested force with your hero |
|---|---|---|
| West and east | Wastewander bandits | 5 soldiers |
| South and north | Dunemaul ogres | 7 soldiers |
| Center | Raging Dune Smasher | 11 soldiers |

A new Core costs 400 gold and takes 60 seconds to finish. Place it on level ground 26 to 40 yards from the mine.
When the completion message arrives, select peons at home and right-click the new mine to move them, or board the new Core
to train peons for 50 gold each. Moving peons saves gold but cuts production at home while they travel.

Your side gets a warning when a mine drops below 800 gold, the same point at which the computer starts looking for a replacement.
A depleted mine still has a Core worth defending. Each Core reports attacks independently. If several finished Cores are under
attack, **Defend** sends the selected soldiers to the one with the lowest health percentage. With no attacks it picks the nearest
finished Core.

## Whose file is whose
Server, `src/server/game/Battlegrounds/Zones/`: `TanarisWarArmy.cpp` control; `TanarisWarBase.cpp` base; `TanarisWarComputer.cpp`
and new `TanarisWarScouting.cpp`, `TanarisWarHero.cpp` field. Shared, small targeted edits: `BattlegroundTRTWar.cpp/.h`,
`TanarisWarField.h`, `scripts/Custom/rts_building.cpp`. New `RTS:` verbs: a function in your own file, one line in `HandleRequest`.
Client (centurion-mados, `WoW/Source/Ui/Centurion/Gameplay/Realm/Modules/`): the map block and the order buttons are control's
(moving the map to a file of its own, `CENTURION_TanarisWarMap.lua`, is control's first commit); the hire and build buttons,
building cards and tooltips are base's; top bar and hero display are field's. One line per message in the header comment of
`CENTURION_TanarisWar.lua` is the protocol's only documentation: keep it true.
Meeting points: `bool TanarisWar::Sees(TeamId, Position const&) const` (field writes it, first as `return true`; control asks it
before sending an enemy's position); every WarUnit has its own order (control), and the computer orders through the same
functions a player's clicks reach (field); base says which class a building trains, the bot fleet seats it.

## Rules
1. Own worktrees: the server one the app made for you (put it on `origin/tanaris-redesign` first), and for the client
   `git -C C:\Projects\Gamedev\wow\clients\centurion-remastered-source\live-pack-test-src worktree add ..\war-<you>-src -b war-<you> origin/tanaris-redesign`.
2. Both repositories: work on your own branch `war-<you>`; when a piece compiles, works and leaves the mode playable, rebase onto
   `origin/tanaris-redesign` and push it there. **Never push to CENTURION, to the client's `main` or to the public client repository,
   never build or deploy a realm, never publish a client or a pack.** The coordinator releases, on the owner's word.
3. Database rows, art and pack files: files in `tools/tanaris/redesign/<you>/` (idempotent SQL, with its undo), not run on
   `centurionworld` or `centuriondevworld`. The coordinator puts them on the test realm. Take ids nothing uses in any of our worlds.
4. Compile check without a build: `tools/tanaris/check_compile.sh <you>` (seconds). Client Lua: load it in a Lua first.
5. The PC has 16 GB and one client queue for everybody. Client builds only through `D:\mados-forever\mf-build.ps1`, test runs only
   through the queue scripts, never a second copy. Put several changes in one build. No subagents unless you cannot do without.
   Never touch the owner's own game (`clients\centurion\WowClient64.exe`).
6. Tests: the private test realm, a copy of CenturionDev nobody else sees. `tools/tanaris/realm/rts.sh` (its first lines say how):
   `build` your branch (about a minute when little changed, one build at a time for all; `status` shows whose), `stop`, `install`,
   `sql world < rows.sql`, `start`, `cmd 'rts watch ...'`, and always `stop` afterwards. With the client:
   `tools/tanaris/realm/rts-qa.ps1` (waits for the PC's queue, starts and stops the realm itself; `-Lua` tries a UI file without
   building a client, `-Pack` an archive). Example: `clientedits/mados/qa/scenarios/tanaris_console_*`. It is one realm for all
   three of you: before `install`, `sql`, `world` or `chars`, look at `status`; when somebody is at it, wait or message them.
   Give `rts-qa.ps1 -Server <your commit>`: it installs your own finished build when your run's turn comes (the last six are kept).
   Extend `.rts` commands and scenarios rather than playing long matches. Say plainly what has not been seen in the game.
7. When a part is done, or you are blocked, or a decision is the owner's: end your turn with a short plain report (what a player
   notices, what is tested, what is not). The coordinator reads it.
8. Before ending a turn stop what you started in the background. No wakeups, loops or cron jobs. No sessions of your own.
