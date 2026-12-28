# Repository Agent Instructions

- Do **not** implement gameplay/code changes under `playerbot reference/`; that directory is reference-only.
- If playerbot behavior changes are requested, apply them in the active/source code location used by this repository build, not in the reference mirror.
- Do **not** add new per-battleground gameplay or movement special cases; prefer generic playerbot pathing fixes that work across battlegrounds.
- Do **not** run builds unless the user explicitly asks for one.
- Even when asked, **check who is online first**. A realm build ends in a worldserver
  restart, which disconnects everyone on the realm — unless it is run as
  `jenkinsbuild.sh <realm> --build-only` (compiles, restarts nothing; still
  loads the box, so players see lag). `--deploy-only` installs the job's last
  finished build and **does** restart. If anyone is logged in other
  than the owner's own accounts (`BROKILODELUXE` / "Baku", and the alt account
  `acct3`), say who is on and **ask before triggering the build** — batching
  several commits into one later build is usually the right answer. Playerbot
  accounts do not count as logged-in players for this rule. Check with:
  `~/wow/bin/sqlq.sh <realm>characters "SELECT name, account FROM characters WHERE online = 1"`,
  resolving account IDs against `legionnaireauth.account.username` for all
  three current realms. Mados shares the Jenkins slot with realm jobs.
  The Mados job compiles only and never restarts a realm.

## Integrating work from concurrent sessions

| Work | Repository and shared branch | Local checkout |
|---|---|---|
| Centurion, Centurion Dev and Eternity server | `TrinityCore112` → `origin/CENTURION` | `C:\Projects\Gamedev\wow\servers\tc-lplus` |
| Mados client code and UI | private `centurion-mados` → `origin/main` | `C:\Projects\Gamedev\wow\clients\centurion-remastered-source\live-pack-test-src` |
| Launcher and packaging scripts | `centurionlauncher` → `origin/main` | `C:\Projects\Gamedev\wow\tools\centurionlauncher` |

- Check `git remote -v`, `git status -sb` and `git worktree list`. Fetch the
  intended branch before editing. The server remote's default branch is
  `master`, but the shared realm branch is `CENTURION`. Local checkouts can
  lag by hundreds of commits. Start isolated work from the fetched target.
- Unless the user requests a different workflow, commit only the completed
  task, fetch again, merge the latest target and review overlapping edits.
  Preserve concurrent changes even when the merge applies cleanly. Rerun
  affected checks. Respect required PRs. For direct integration use a normal
  push, e.g. `git push origin HEAD:refs/heads/CENTURION` for the server.
  If the branch moved, fetch, merge and test again. Never force-push or
  reset another session's worktree.
- Fetch after integration. Verify both the previous shared tip and the task
  commit with `git merge-base --is-ancestor <sha> origin/<branch>`. For a
  squashed PR verify the merged result. Report the remote branch and commit
  or the blocker. Keep unfinished work out of shared branches.
- Merge, build, public mirroring and deployment are separate operations.
  For shared packages, record the published checksum before editing and
  compare again immediately before publishing. If it changed, reapply the
  edits to the new package, validate and check for concurrent changes again.

---

# Deployment reference

Current realm configuration, launcher packages and Jenkins targets checked
2026-12-28. Older data and incident notes below are historical. Verify current
state on the server and update these instructions if it differs.

## 1. Connections

### SSH (Linux host `tyrantserver`, 192.168.1.226)

```bash
MSYS_NO_PATHCONV=1 plink -batch \
  -hostkey "SHA256:A+/c0SFXvxUzvp9UtQeh/49loAJqkby0eEXNVy0O9Wc" \
  brokilodeluxe@192.168.1.226 "<command>"
```

Auth is via **Pageant** holding `brokilodeluxe.ppk`. Never accept a password or
passphrase in chat — if Pageant is not loaded, launch it so its own dialog
prompts. Repeated failed attempts trip fail2ban.

`MSYS_NO_PATHCONV=1` is required from Git Bash or paths get mangled.

To push a local file up (byte-exact, no heredoc escaping problems):

```bash
plink -batch -hostkey "..." user@host "cat > /tmp/x.py" < localfile
```

Avoid bash heredocs for anything containing backslashes — they get stripped.
Quoted heredocs (`<<'EOF'`) are safe but `cat >` is safer still.

### MySQL (on the server)

```bash
mysql --defaults-file=/home/brokilodeluxe/itemforge/my.cnf -N -B -e "SELECT 1"
```

Use the active world and character schemas in section 2. The shared login
schema is `legionnaireauth`. `dbc` contains legacy mirrors and `helper` holds
Item Forge procedures and the `forge_item` registry. `lplusworld` and
`lplusdevworld` are legacy databases.

**Do not use `mysql -B` (tab-separated) to read tables containing text.** Spell
descriptions and area names contain tabs/newlines and silently shift columns.
Use `mysql --xml --raw` and parse the XML.

Information_schema column names come back UPPERCASE on MySQL 8 — alias them
explicitly (`SELECT table_name AS t`).

---

## 2. Servers

| Jenkins target | Service | World and character schemas | DBC directory |
|---|---|---|---|
| `centurion` | `centurionworld.service` | `centurionworld`, `centurioncharacters` | `~/wow/servers/tc-centurion/data/dbc/` |
| `centuriondev` | `centuriondevworld.service` | `centuriondevworld`, `centuriondevcharacters` | `~/wow/servers/tc-centuriondev/data/dbc/` |
| `eternity` | `eternityworld.service` | `eternityworld`, `eternitycharacters` | `~/wow/servers/tc-eternity/data/dbc/` |

- The three realms use loopback SOAP. Use `~/wow/bin/soapcmd.sh <target> <command>`.
  Commands requiring a player selection must be typed in game.
- Use `~/wow/bin/jenkinsbuild.sh <target> status` to check the job and its
  last build stamp. Confirm the exact revision before an authorized deploy.
  Only Eternity supports `--branch` for a server build. Direct production
  restarts remain the owner's responsibility.
- `Spell.dbc` and other DBCs are read once at startup and are **not**
  runtime-reloadable. A new spell needs a worldserver restart.
- An `item_template` row edit needs a worldserver restart. Only the locale
  table has a reload command in `cs_reload.cpp`. The server calls
  `LoadItemTemplates()` during initialization in `World.cpp`.

Server C++ builds go through Jenkins. See section 4 for Mados client releases.

---

## 3. DBC architecture

Trace the requested realm from its actual server DBC through the published
Mados packages and the client's active mounts. A SQL mirror, the forge copy,
and `centurion\dbc` can each differ from both the server and client.
Centurion and Centurion Dev share the base client packages. Eternity mounts
additional archives that can replace entire tables, including player models,
spells and talents. Check section 4 before changing a package.

### Historical realm data and tools

The following mirror and generator notes describe older realms. Check the
target and copy destinations before running any writer. Keep the frozen
3.3.5 client archives untouched.

Legionnaire+ and Barracks+ were retired from the launcher when they merged
into Centurion. For changes to legacy realm data, check both sets of copies:

| surface | Legionnaire+ | Barracks+ |
|---|---|---|
| MySQL mirror | `dbc.<table>_lplus` | `dbc.<table>_bplus` |
| local working copy (Windows) | `centurion\dbc\` (shared, see §4) | `centurion\dbc\` (shared, see §4) |
| PROD server binary | `~/wow/servers/tc-legionnaireplus/data/dbc/` | `~/wow/servers/tc-barracksplus/data/dbc/` |
| frozen client archive | `patch-enUS-8` | `patch-enUS-A` |
| world DB | `lplusworld` | `bplusworld` |
| service | `legionnaireplusworld.service` | `barracksplusworld.service` |

Verified 2026-09-15: the B+ mirror set is incomplete. In particular,
`dbc.worldstateui_bplus` does not exist; B+ `WorldStateUI.dbc` is currently
maintained directly as a binary. Do not assume the L+ mirror represents the B+
binary. For B+ WorldStateUI changes, patch and verify the current B+ server
binary, local B+ reference, and `patch-enUS-A` independently until that mirror
is created.

For Mados use the launcher mappings in section 4. The legacy `FileMap` and
the directory lister at `/var/www/html/downloads/patches/index.php` cannot
identify which Mados packages apply to a realm.

Two rules that follow from this, both learned the hard way:

- **The mirror is not what the server reads.** The worldserver loads the binary.
  `dbc.skilllineability_bplus` once held every racial row while the B+ binary had
  none, so every mirror-vs-mirror comparison looked clean and proved nothing.
  Parse the binary before concluding anything.
- **The server binary is not what the player reads.** Tooltip *text and values*
  come from the client's copy. Fixing only the server makes the server compute the
  new value while the client keeps displaying the old one — the fix looks broken.
  Any change to displayed data needs the client patch republished and its
  `.version` bumped, or clients never re-download.

### Which side is authoritative is PER TABLE

There is no global rule, and assuming one destroys data.

- **`ItemDisplayInfo`, `Item`** — the Item Forge writes the *binaries* directly
  and has never written the mirror. Binary wins.
- **`ItemSet`** — the **binary** is authoritative and the SQL mirror is a
  *partial* copy: binary 566 sets vs table 529. Generating the DBC from the
  table would silently drop 37 sets. Edit sets through the forge
  (`/api/setedit`), which writes the binary and mirrors to SQL. `set_sql_sync`
  only ever pushes, never pulls.
- **`AreaTable`, `BattlemasterList`, `Map`, most others** — edited in SQL first,
  so a difference just means "not regenerated yet". Mirror wins.

### `dbcgen.py` — mirror → binary

`~/wow/tools/dbcgen/dbcgen.py`, config `dbcgen.conf` (mode 0600, contains a
plaintext MySQL password — don't echo it). Its `[copy]` section writes generated
files into **both** servers' `data/dbc` automatically.

```bash
cd ~/wow/tools/dbcgen
python3 dbcgen.py --no-copy --out /tmp/out ItemDisplayInfo Item
```

- Maps table columns to DBC fields **by name**, from
  `WotLK 3.3.5 (12340).xml`. A missing column makes it fail outright (fail-safe).
- `CreatureModelData` and `Vehicle` mirrors lack required columns, so dbcgen
  **cannot** build those tables at all.
- **A row-loss guard was added 2026-08-11**: before writing, it reads the file
  it would replace and refuses if that file holds record ids the MySQL table
  does not, naming the ids. Override with `--allow-row-loss`.

### `dbc_mirror_sync.py` — binary → mirror (the inverse)

`~/wow/tools/dbcgen/dbc_mirror_sync.py`. Report mode is read-only:

```bash
python3 ~/wow/tools/dbcgen/dbc_mirror_sync.py            # report all mirrors
python3 ~/wow/tools/dbcgen/dbc_mirror_sync.py --apply    # fix the safe ones
```

Only syncs the binary-authoritative allowlist (`ItemDisplayInfo`, `Item`,
`TaxiPath`, `TaxiPathNode`); everything else is reported and left alone.
Mirrors are MyISAM, so it dumps to `~/itemforge/registry-backups/` first.

Known outstanding: **`dbc.spellicon_lplus` has lost every backslash**
(`InterfaceIconsTrade_Engineering`, verified by `HEX()` — no `0x5C`).
Regenerating SpellIcon would break every icon in the game. The row-loss guard
does NOT catch this — it compares ids, not values.

### `Spell.dbc` — has its own generator

```bash
cd ~/itemforge/app/itemforge
~/itemforge/venv/bin/python spell_dbc.py \
  --defaults ~/itemforge/my.cnf --out /tmp/Spell.dbc
```

The legacy generator maps 232 SQL columns to 234 binary fields. Compare the
generated result against each intended realm's current binary, including IDs
and changed fields. Preserve realm-specific rows. Use the Mados package process
below for player-visible changes.

## 4. Mados client updates and load order

### The old 3.3.5 client is frozen (owner, 2026-12-24)

Players run the Mados client (`WowClient64.exe`). The launcher updates it from
`/var/www/html/downloads/mados/patches/`. The 3.3.5 client (`WoW.exe` with the
`dinput8.dll` client-tweaks DLL) no longer receives updates:

- Publish nothing under `/var/www/html/downloads/patches/`: no `patch-enUS-A`,
  `client-tweaks`, `stealth-glide`, `addons` or optional pack, and no `.version`
  bump there. `publish_files.py` and the DLL's `package.ps1` (both in
  `C:\Projects\Gamedev\wow\clientedits`) refuse to run unless asked for the old
  client by name.
- Release no old-client launcher (1.1.x). The Windows 7/8 channel
  (`centurionlauncher-legacy`) carries the Mados launcher since 1.2.41
  (2026-12-24), never run on Windows 7 or 8 before release. Every launcher
  release needs that channel's build too: `scripts/build-legacy.ps1` in the
  launcher repository, published as `centurionlauncher-legacy.zip` with
  `centurionlauncher-legacy.version` written last.
- Send client-visible changes to Mados only: DBCs and art with
  `publish-mados-patch.py`, UI and client code through the `centurion-mados`
  source and a runtime publish.
- Delete nothing. The files under `patches/`, the legacy full-client ZIP and the
  launcher's fallback to `WoW.exe` stay until the owner says otherwise.

The Item Forge test stream is separate. Old MPQ procedures are retained at
the end of this section for historical reference only.

### Client release builds come from Jenkins (owner, 2026-12-24)

A `WowClient64.exe` meant for players is built on the Jenkins box, never on a PC:

1. Fetch the private `centurion-mados` repository and verify `origin/main`
   contains all intended commits. Record the exact tip for this release.
2. By hand, from a clone that contains `origin/main`, run
   `Tools/publish-public/publish.sh` to check, then again with `--push`. It copies
   all of `main` to the public `centurion-mados-public`, not only your commits, so
   nothing secret, unfinished or taken from the game may be on `main`. Never commit
   to the public repository directly, and do not automate this step. The script
   fetches each time. Check the private and public revisions it reports. If the
   private tip advances, review the additional changes before releasing.
3. On the server, `~/wow/bin/jenkinsbuild.sh mados`, then
   `~/wow/bin/jenkinsbuild.sh mados status`. The job shares the realm build slot,
   so a realm build waits for it.
4. Compare the Jenkins revision and `build-info.txt` against the public
   revision from step 2. A concurrent change may be the last commit. Checking
   the subject alone can miss a stale build. Verify the intended changes
   before taking the executable from the build page.

Jenkins builds only the public `main` and publishes nothing: the runtime publish
stays a separate step. Test builds of feature branches and self-test builds are
still made on the PC.

### Mados Remastered launcher releases

Starting with launcher 1.2.39, Mados checks independent packages in
`/var/www/html/downloads/mados/patches/`. Each package has a ZIP, a SHA-256
file and a `.version`. Keep older versioned directories intact for older
launchers. Ordinary MPQ and runtime edits no longer require a launcher build.
Start each edit from that package's published Mados ZIP.
The regular Centurion `patch-enUS-A.MPQ` contains legacy FrameXML overrides
and breaks Mados when entering the world. In-place edits of the Mados archive
have also produced invalid file references even when the edited Spell.dbc
round-tripped successfully. Rebuild from a clean Mados archive when that happens.

Use `python3 ~/wow/tools/mados-release/publish-mados-patch.py` with one
`--mpq /path/to/patch-name.MPQ` per changed archive. The tool validates the
archives, writes the ZIPs and checksums, and bumps their versions last.
Use `--check-only` for a preview. For Spell.dbc, check `patch-enUS-A`,
`patch-enUS-B` and `patch-W` independently. All three carried the table at
the switch. SkillLineAbility.dbc was in A. For Eternity check its own
packages as well. Use the published package checksum to identify the exact
source. The legacy procedure below does not apply to Mados.

Use `--runtime /path/to/runtime.zip` for the game runtime or
`--extras /path/to/extras.zip` for doublejump and the minimap add-on.
The launcher repository's `scripts/package-mados-release.py` prepares both ZIPs.
Only launcher code changes and changes to the package list require a
launcher release. Use `~/wow/tools/mados-release/activate-mados-release.py`
with `--mpq-reader ~/itemforge/app/mpqpy/mpqread.py` for that release. The
gate checks file tables, CharBaseInfo.dbc and stock FrameXML/GlueXML
overrides before switching the launcher ZIP and version. Smoke-test through
entering the world.

### Check what Mados loads

- Launcher 1.2.45 on both Windows channels checks shared packages and the
  selected realm's packages. In launcher `origin/main` see `REALMS` in
  `src/common/constants.ts`, `mpqPaths` in `src/main/modules/madosPatches.ts`
  and `syncRealmPacks` in `src/main/modules/madosRelease.ts`.
- Check the running `WowClient64.exe` path. In that install compare
  `.launcher/mados-install.json` with `/var/www/html/downloads/mados/patches/versions.json`
  and each published `.sha256`. Check the actual files, since QA installs
  and other worktrees can use different revisions.
- On launch, Eternity's `CenturionOptions/Realms/eternity.MPQ` and
  `eternity-world.MPQ` are linked or copied to `Data/patch-{.MPQ` and
  `Data/patch-}.MPQ` respectively. The launcher clears unused realm slots
  on other realms. Never edit the slots in place. Their contents may be
  hard-linked to the installed packages.
- Use `tools/mpqpy/mpqread.py` to inspect the actual archives, including
  `Data/enUS`, the realm slots and `CenturionOptions/ModelProfiles`.
  Check `CenturionOptions/LiveGraphics.enabled` and `ActiveTestPacks.txt`
  against `WoW/Source/CenturionGraphicsPacks.cpp` and `CenturionPackRefresh.cpp`
  in the matching Mados revision. Directory order alone cannot determine
  the effective model. HD players use `patch-V.MPQ` and `all.MPQ`, plus
  `players.MPQ` when HD creatures are off. SD players use `original.MPQ`
  with HD creatures or `stock.MPQ` without.
- Private Mados commit `bebec4f` applies HD player rows over Eternity's tables
  on startup and live swaps. Verify that the running build includes the fix
  before relying on it. For a male Night Elf follow display 55 from
  `CreatureDisplayInfo` to `CreatureModelData` and check `CharSections`.
  The current profiles use model 55 for SD and 100107 for HD.
- `~/publish_patch.py` is stale. Do not run it.

### Historical 3.3.5 archive notes only

These steps document old archives and do not authorize a release. Never
publish to the frozen `/var/www/html/downloads/patches/` tree.

| path | served as | notes |
|---|---|---|
| `/var/www/html/downloads/patches/` | live | `patch-Y.zip`, `patch-enUS-8.zip`, … |
| `/var/www/html/downloads/patches/itemforge/` | **test** | `patch-*-test.zip` |

**The `-test` suffix is stripped on install.** `patch-enUS-T-test.zip` contains
`patch-enUS-T.MPQ` and lands in the client as `patch-enUS-T.MPQ`. This is the
single biggest trap in the whole setup: the test stream carries full copies of
`Spell.dbc`, `Item.dbc`, `ItemDisplayInfo.dbc`, `ItemSet.dbc` and three
SpellVisual tables, and **T outranks 8**, so anything published only to the live
patch is invisible until the test patch is refreshed too.

> This was the legacy arrangement. Both player-facing 3.3.5 streams are frozen.

#### Historical 3.3.5 load order

`_priority()` in `recolor.py`: `patch-<digit>` → `10 + digit`;
`patch-<letter>` → `20 + (letter - 'a' + 1)`.

So: `enUS-7`=17 < `enUS-8`=18 < `enUS-9`=19 < `enUS-A`=21 < `enUS-T`=40.

**Letters outrank digits.** Alphabetical order is NOT load order. The folder
(`Data\` vs `Data\enUS\`) does not matter — only the letter/digit does, so
`Data\patch-F` beats `Data\enUS\patch-enUS-8`.

**Optional HD packs ship their own DBCs, and DBCs replace whole-file.**
`hd-creatures.zip` (`patch-F`) carries CreatureDisplayInfo, CreatureModelData,
CreatureDisplayInfoExtra, CreatureSoundData, SpellVisualEffectName;
`hd-spells.zip` (`patch-G`/`patch-H`) carries SpellVisual, SpellVisualKit,
SpellVisualEffectName. Two consequences:

- **Never put CreatureDisplayInfo/CreatureModelData in patch-Y or patch-Z.**
  Those are mandatory and outrank F, so an F-lineage copy there is live for
  players who have HD Creatures OFF — with no F to supply the HD models it
  references, they get cubes + green textures everywhere (2026-08-10 →
  2026-08-16 incident: 1,551 broken displays). A stock-lineage copy there
  would instead override the HD pack's remaps for HD-ON players.
- New creature display rows must be added **twice**: stock lineage into
  `patch-enUS-8` (HD off), and into F's own copies inside `hd-creatures.zip`
  (HD on — F shadows enUS-8). Same for spell-visual rows vs `patch-H`.

#### Historical archive recipe (what `write_into_patch` does, replicated by hand)

1. Extract the inner `.MPQ` from the `.zip`
2. **`smpq -d <mpq> 'DBFilesClient\Name.dbc'` FIRST**, then
   `smpq -a -f <mpq> <relative paths>` with `cwd` = a stage dir
   (internal names come out backslash-separated and match automatically)
3. Re-zip **DEFLATED** with the entry named for the REAL patch
   (`patch-Y.MPQ`, not `patch-Y-test.MPQ`)
4. Verify by extracting the file back OUT of the rebuilt archive and
   **comparing md5 against the source** — see the trap below
5. Bump the sibling `.version` file — **last**, so a failure never advertises a
   half-written archive. Format is exactly `%s.%05d` (`1.00042`), **no trailing
   newline**. Clients only re-download when this changes.

> **`smpq -a` SILENTLY NO-OPS when the entry already exists** — it prints
> `Cannot create new file: File exists` and **still exits 0**. Skipping the
> `-d` in step 2 therefore "succeeds" while publishing nothing at all. The md5
> round-trip in step 4 is the only trustworthy check; a matching size proves
> nothing.
>
> `smpq -d` printing `No space left on device` is StormLib hash-table
> compaction noise — **the delete succeeded**. Don't chase it.

### The local DBC copy is `centurion\dbc\` (in this repo) — a REFERENCE that goes stale

The old `wow\data\dbc\{bplus,lplus}` folders were deleted 2026-09-30. Before the
delete, their local-only rows were merged into `centurion\dbc\`: Goblin Workshop
(CDI 40000-40002, CMD 4000-4002, GODI 11000/11001, Vehicle 1000, VehicleSeat
90000), Beast Rider 89799 (Vehicle/VehicleSeat), SpellVisual/Kit 21000-21101 and
90000, SpellVisualEffectName 9000/9001/21100, and TaxiPath 90241/90242 with their
33 nodes. The stale L+ `PvpDifficulty` row 91191 was deliberately left out.

Nothing regenerates this copy. Publish **from the server**, then resync it down —
never the reverse, or you silently revert live data. But **never blind-copy the
whole folder**: some rows (e.g. Vehicle/VehicleSeat, which dbcgen cannot build)
may exist only locally. Compare id sets per file and skip any file with
local-only ids.

Legacy art used `patch-Y` (base) and `patch-Z` (**registry items only**).
Legacy data used `patch-enUS-8` and the test `patch-enUS-T`.

`smpq` error 87 = the WoW client is holding the archive open. Repeated writes
leave orphaned blocks; `compact()` reclaims them.

---

## 5. Item Forge

- Runs on the server, `127.0.0.1:8770`, behind Apache.
- Auth header: **`X-Forge-Token`**, value from `~/itemforge/token`.
- Started with `--assets ~/itemforge/app/itemforge/bundle` — it reads art from a
  pre-extracted 1.4 GB bundle (33k BLPs), **not** from client MPQs. The base
  Earthfury/stock art IS in the bundle but is NOT in any published patch.
- `recolor.py` has Windows paths (`C:\Projects\...`) that never resolve on
  Linux; the `--assets` mode replaces `recolor.fetch` wholesale.

**Four copies of the UI exist and must stay byte-identical:**

```
/var/www/html/forge-assets/{app.js,index.html}          <- Apache serves JS
~/itemforge/app/itemforge/static/{app.js,index.html}    <- backend serves HTML
```

When patching them: validate the GENERATED text with `node --check` **before**
writing (checking the deployed file afterwards is worthless), and never
substitute a bare `\n` into JS source — that blanked the whole page once.

Registry: `helper.forge_item`. Patch-day promotion is `/api/patchday`
(per-item, approved only). `lplusdevworld` is wiped from `lplusworld` on patch
days, which is why the registry stores a replayable `share_state`.

---

## 6. Item level tuning — two behaviours that will mislead you

`helper.sp_ScaleItemToIlvl_SimpleGreedy_v2(entry, target_ilvl, apply,
scale_auras, keep_bonus_armor, scale_unknown_auras)`
(`_Dev` suffix = `lplusdevworld`; unsuffixed = `lplusworld`).

1. **It exits early when the stored `ItemLevel` already equals the target.**
   Calling it at 66 on an item stamped 66 does *nothing*. To make it actually
   recompute, set `ItemLevel` to something else first.
2. **Its writes have escaped `START TRANSACTION … ROLLBACK`** on an InnoDB
   table (observed: a test left an item at ilvl 80 permanently). The proc
   contains no `COMMIT` of its own and this is unexplained — do not trust
   transactional previews around it. Dump and restore instead.

Useful facts: primary stats (types 3,4,5,6,7) all weight 230, so moving points
between them is budget-neutral. Spell-power auras ARE priced, ~5 spell power per
stat point — but only visible with `scale_auras=1` **and** a forced recompute.

Classic itemisation: there is no spell power stat. Use the equip aura family
`Increase Spell Dam N` = `EffectAura_1=13` (damage, school mask 126) +
`EffectAura_2=135` (healing) at equal values. **Spell names are unreliable** —
27925 is called "Increase Healing 20" and grants 11. Always read
`EffectBasePoints`. Filter to `Name_Lang_enUS LIKE 'Increase Spell Dam%'` or you
will pick up consumables like 28273 Bloodthistle that share the aura pair.

---

## 7. Historical project notes

Recheck the relevant realm before treating any old deployment or pending restart as current.

### Goblin Workshop (incomplete)

| piece | state |
|---|---|
| `creature_template` 900116 "Goblin Workshop" | in both worlds, `ScriptName npc_rts_building`, model 40000 |
| `gameobject_template` 900001 (collision shell) | in both worlds |
| `src/server/scripts/Custom/rts_building.cpp` | committed; the AI summons the shell itself |
| spell **90216** "Summon Goblin Workshop" | created: effect 28 → 900116, SummonProperties 64, `ImplicitTargetA=32`, `Targets=64` (ground reticle), `RangeIndex=4`, `DurationIndex=21` (permanent), icon 1 |
| deployed | mirror + all 3 `data/dbc` + `patch-enUS-8` v1.00213 + `patch-enUS-T-test` v1.00012 |
| client display rows (CDI 40000-40002, CMD 4000-4002, GODI 11000/11001, Vehicle/VehicleSeat) | stock lineage in `patch-enUS-8` v1.00242 AND F lineage inside `hd-creatures.zip` v1.00004 (2026-08-16); pulled out of `patch-Y` (v1.00014) after the HD-off incident (§4). Any future row must again go to BOTH |


## 8. Historical items to recheck

- `dbc.spellicon_lplus` backslash corruption (§3)
- Forge's `dbc/ItemDisplayInfo.dbc` and `Item.dbc` are dated Aug 9 while the
  servers' are newer — the next forge export will republish the test patch from
  those stale copies and shadow live data again
- ItemSet 1045's set bonuses reference spells 21895 / 90125 / 90126 — unverified
- Prod worldserver restart pending for spell 90216
- Prod worldserver restart also picks up the synced `data/dbc/CreatureDisplayInfo.dbc` (146 pet-display scale bumps, 2026-08-16 — the client, servers and `dbc.creaturedisplayinfo_lplus` now agree; only collision-height math changes server-side)
- `VehicleSeat` seat 90000 AttachmentOffset differs: client patch (0.48, -2.26, 32.51 — the workshop rider-placement tuning) vs servers + `dbc.vehicleseat_lplus` (0, 0, 0). Client value = where the rider renders; server value = passenger's server position. Deliberately left as-is 2026-08-16 — decide, then copy the chosen file to the other side
