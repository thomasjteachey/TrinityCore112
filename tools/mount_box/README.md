# Random Mount on Centurion and Eternity

Item 200032 rolls once from group 1. Each row has zero explicit chance, so the
core selects uniformly among eligible rows. The migration adds 26 entries to
the existing 126 and refreshes the numeric pool description from the table.
The original pool already contains repeated spells.

## Selection

The catalog uses Forever 1.60.1.71619 Mount, MountXDisplay, CreatureDisplayInfo
and CreatureModelData plus the Mottled Raptor and Sentinel Nightsaber from
ForeverCore 1225. Model and texture columns are file data IDs. The first entry
for a model supplies its model row. Keep entries stable and append new rows.

- Use only named mount appearances with an available original model. The
  Warden Sabers (including Shadowsong Prowler), Devilsaurs and Druid Moose
  (including Mossmane Groverunner) lack their original models in this source.
  The Writhing Brood has no display mapping.
- Omit placeholder Prideclaws, the Translocation effect and reissues of
  existing classic mounts. Ochre Skeletal Warhorse, Swift Spectral Tiger and
  the red riding wolf appearance already drop from the box.
- Box IDs 96500–96525 identify the item, spell, skill ability, creature and
  display in their respective tables. These are unrestricted +100% ground
  mounts like the other fast box rewards. The two Forsaken class appearances
  grant no class spells. No changes to original teachers or Legacy rewards.

## Staging and checks

Use separate directories for inputs and output. Each input folder holds bare
DBCs from its own current source. Record published checksums before staging.

- ROOT/centurion and ROOT/eternity each need Spell, SkillLineAbility, Item,
  CreatureDisplayInfo, CreatureModelData, SpellIcon and ItemDisplayInfo.
- ROOT/client/PACK needs both creature tables from each of patch-enUS-A,
  patch-enUS-B, patch-W, patch-F, patch-enUS-K, all, players, stock and eternity.
  Include Spell and SpellIcon in A, B, W and eternity, and Item, ItemDisplayInfo
  and SkillLineAbility in A and eternity. Use the current published Mados packs.
  The original profile and eternity-world contained none of these tables.

    python tools/mount_box/stage.py ROOT OUT
    python tools/mount_box/verify.py ROOT OUT --art-tools PATH_TO_ETERNITY_TOOLS/art

The second command checks the existing rows and all new links. The optional
art check uses the local Eternity art workspace and validates models, skins,
rider attachment 34 and textures in memory. It produces no game assets.

## Release inputs

Deployment requires separate authorization. Recheck checksums and restage if
any input changed. Use OUT/client/PACK for only the corresponding archive's
DBFilesClient entries. The new creature tables are also inputs for the
existing Eternity art pipeline. Its numeric path resolver understands the
file IDs in OUT/art.txt. Include the resolved MountBox art, 00.skin files
and model texture dependencies in shared patch-W for both realms. Verify
all references in the final archives before publishing. Never ship the DBCs
alone or edit the launcher's active realm slots.

Use each server's own staged DBCs. Apply OUT/world.sql separately to
centurionworld and eternityworld in MySQL batch mode with stop-on-error.
Regenerate the account collection data where enabled with the staged DBCs
and updated loot sources (centurion/collections). The DBC and item changes
require a restart. Smoke test opening, learning and riding on both realms
with HD creatures on and off.
