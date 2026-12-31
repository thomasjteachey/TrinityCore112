/*
 * Violet Hold boons
 *
 * A wave-clear reward in the Violet Hold survival battleground can be an
 * ethereal broker instead of a floor rune. He rolls THREE offers when first
 * spoken to and shows the same three to everyone in the party; the first
 * player to take one consumes him. Offers come from two pools:
 *
 *  - Boons: permanent self-auras whose base points are ONE unit per stack
 *    (1%, 1 resistance, 1 level). Spell.dbc StackAmount is the hard ceiling;
 *    the advertised cap rounds down to a whole number of configured grants.
 *    At the default 1.5 multiplier, "+12% speed, stacks to 252%" is 12 stacks
 *    per pick of a 255-stack, 1%-per-stack aura. The engine multiplies base
 *    points by the stack count in
 *    AuraEffect::CalculateAmount, which is what keeps the family data-driven.
 *
 *  - Class spells: three per class (Killing Spree, Lava Burst, ...) taught
 *    for the run only. The rank granted is the highest one a character of
 *    that level could have trained; where no rank existed at 60 a level-60
 *    version was made (90260-90262). They are learned as DEPENDENT spells,
 *    which Player::_SaveSpells never writes, so a logout drops them by
 *    itself; StripAll() unlearns them for every other exit.
 *
 *  - Legendaries: one per archetype - Thunderfury (one-hand melee),
 *    Sulfuras (two-hand melee), and seven run-only items: five wearing the
 *    Kael'thas weapons' names and models - Infinity Blade (caster one-hand),
 *    Staff of Disintegration (caster staff), Cosmic Infuser (healer),
 *    Phaseshift Bulwark (tank shield), Netherstrand Longbow (hunter, needs
 *    no ammo) - the Sunwell feral staff, Stanchion of Primal Instinct (cat
 *    and bear), and Shard of the Defiler (Backstab rogue dagger).
 *    One-hand pieces are tuned against Thunderfury, two-handers against
 *    Sulfuras: the same stat cut against their tier's best epic, and a
 *    signature proc (custom spells 94101-94114) worth about what
 *    Thunderfury's (or Sulfuras') is.
 *
 * The pool is filtered by the run's roster, not by whoever is clicking: an
 * offer only rolls while someone on the human team could still use it (a
 * class spell needs a member of that class who does not already know it, a
 * boon needs a matching member below the cap; the swing and spell boons and
 * the legendaries also need a member whose talent spec uses them, so a
 * Balance druid alone rolls neither Flurry nor Sulfuras). Whoever clicks an
 * offer meant
 * for another class gets an error and the broker stays put for the right
 * person.
 *
 * Boons only exist inside the Violet Hold. They are stripped by StripAll()
 * when the player leaves the battleground for ANY reason (BattlegroundVHR::
 * RemovePlayer covers the leave button, the match ending, GM teleports and
 * AFK kicks), and by OnLogin() for the one path that has no Player object
 * to strip - logging out inside and being timed out of the run while away.
 *
 * The level boon is the awkward one. The extra levels are real
 * (Player::GiveLevel), so the marker aura 90247 records the level the
 * character had before the first pick in its effect base amount, and
 * StripAll() puts them back on it. That base amount is persisted with the
 * aura in character_aura, which is why a relog cannot lose it.
 */

#ifndef TRINITYCORE_VIOLET_HOLD_BOONS_H
#define TRINITYCORE_VIOLET_HOLD_BOONS_H

#include "Define.h"
#include "ObjectGuid.h"
#include "Optional.h"
#include "SharedDefines.h"
#include <string>
#include <vector>

class BattlegroundVHR;
class HealInfo;
class Player;
class SpellInfo;
class Unit;

namespace VioletHoldBoons
{
    enum class Boon : uint8
    {
        Speed = 0,
        Damage,
        DamageTaken,
        CcDuration,
        ManaCost,
        RageCost,
        EnergyCost,
        Stamina,        // was Max Health; +% Stamina covers it and shows on the sheet
        ExtraAttack,
        Doublecast,
        Crit,
        SpellCrit,
        AttackSpeed,
        CastSpeed,
        MountSpeed,
        Cooldown,
        Resistance,
        Level,
        Strength,
        Agility,
        Intellect,
        Spirit,
        EnergyRegen,
        RageGeneration,

        // Second batch (2026-08-16).
        Ricochet,       // damage has a chance to leap to a second enemy for half
        Overkill,       // unique: ALL excess killing-blow damage splashes nearby enemies
        Reflection,     // % of damage taken (any kind) thrown back
        Vampire,        // % of damage dealt returned as health
        Phoenix,        // survive one killing blow at full hp/mana (unique per pick)
        Greed,          // RUN-WIDE: brokers show an extra option
        Hoarder,        // RUN-WIDE: up to two extra brokers every wave
        Beastmaster,    // pets & guardians +% damage and health
        Menagerie,      // random guardians summoned as each wave opens
        Fellowship,     // RUN-WIDE: a random playerbot joins the party for the run

        Respite,        // leave PvP combat 1 sec sooner per stack (CombatManager)

        // Third batch (2026-10-26, a player's suggestions).
        Resilience,     // less chance to be critically hit (aura 197)
        Divinity,       // % of damage and healing done builds an absorb shield
        Clearcasting,   // damage/heal chance: the next spell or ability costs nothing
        Viper,          // % of damage dealt drained from the target's mana into yours
        Protector,      // % armor (aura 101, armor school)
        Weaponmaster,   // shorter disarms on you (aura 232, MECHANIC_DISARM)
        Aggression,     // your hits cut the target's healing received for 10 sec
        Healthstone,    // unique: a healthstone for your level that is never used up

        // 2026-11-13.
        Abundance,      // RUN-WIDE: an extra rune after every wave, up to 3
        Communion,      // rare, unique: a rune you take is given to the whole party too

        // 2026-11-13, later.
        Multitudes,     // very rare, one per RUN: every killing blow calls a 25% copy of you for the wave
        Tempo,          // 0.1 sec off every global cooldown per stack (Spell::TriggerGlobalCooldown + client DLL)
        Deliverance,    // unique, party only: a crit frees a random ally from crowd control, +50% speed 3 sec
        Inheritance,    // unique, party only: when you die, your stacking boons go to the living party until the wave ends
        Kinship,        // unique, party only: +10% damage per living ally
        FocusFire,      // unique, party only: +10% damage to a target an ally hit in the last 3 sec
        Herald,         // one per RUN: as each wave opens, the whole party gets +30% haste, +100% speed for 10 sec
        PackLeader,     // one per RUN, party only: allies within 30 yd of you take 15% less damage
        Undying,        // one per RUN: a killing blow leaves you immune to everything for 30 sec instead, then you die

        // Class boons, the ARTIFACT tier (2026-11-13 onward): offered
        // only to that class, rolled a little rarer than a legendary weapon
        // (ARTIFACT_ROLL_QUARTERS) and shown on the top card frame. The work is
        // in VioletHoldClassBoons.{h,cpp} and scripts/Custom/violet_hold_class_boons.cpp.
        // Keep these contiguous: IsArtifact is a range check.
        Juggernaut,     // warrior: Charge / Intercept stun every enemy near the target
        Relentless,     // warrior: Overpower and Revenge always usable
        Warlord,        // warrior: Shield Wall / Recklessness / Retaliation stop sharing a cooldown
        Sealkeeper,     // paladin: every seal at once, all judged; seals free, -0.5 s GCD, twice as long (was Unbound Light)
        RadiantHost,    // paladin: every Aura at once
        JudgementDay,   // paladin: Judgement hits every enemy within 20 yd of the target
        PointBlank,     // hunter: no dead zone; Auto/Aimed/Multi-Shot while moving (Skirmisher folded in)
        Trapper,        // hunter: traps unshared, in combat, one of each down; Freezing Trap holds through damage
        Barrage,        // hunter: Multi-Shot sweeps every non-CC target in range (was Skirmisher)
        Assassin,       // rogue: Backstab from the front, unavoidable; Sinister Strike cleaves; Hemorrhage +1 combo point
        Unseen,         // rogue: Stealth does not break from damage or effects
        Crippler,       // rogue: Kidney Shot lasts 3x as long
        Dread,          // priest: Psychic Scream does not break from damage
        ShatteredWard,  // priest: Power Word: Shield explodes for what it absorbed
        Agony,          // priest: Shadow Word: Pain all at once
        Frostwalker,    // mage: Blink casts Frost Nova where you leave and where you land
        Spellbreaker,   // mage: Counterspell clears allied lockouts and spreads its school lockout to every enemy
        Transmutation,  // mage: instant Polymorph, on up to three targets
        Contagion,      // warlock: DoTs jump when their target dies
        Indelible,      // warlock: undispellable debuffs
        EternalPact,    // warlock: the demon returns at once when it dies (20 sec)
        Untamed,        // druid: shapeshift out of stun / fear
        Wellspring,     // druid: below 50% mana -> 5 sec party Innervate (once per wave)
        Serenity,       // druid: Tranquility is free and lands all at once
        Stormcaller,    // shaman: Purge removes every magic buff
        TotemLord,      // shaman: totems follow, never expire, no shared slots
        Ancestors,      // shaman: once per wave a killing blow Reincarnates you on the spot (Phoenix-style)

        // 2026-11-14. Not artifacts - offered by spec, not by class.
        Atonement,      // healers: once per wave, the 5th heal makes the next damaging spell x10, unmissable
        Gale,           // casters (no paladins): damaging spells have a 15% chance to throw the target up

        // A fourth class boon per class, the second artifact block (2026-11-14
        // onward). Keep contiguous: IsArtifact checks this range too.
        FieldMedic,     // hunter: every shot (Auto Shot too) can target an ally and heals them
        Slipstream,     // mage: Blink takes every ally within 10 yd along, freed of stuns and roots
        SecondComing,   // priest: once per wave Resurrection is instant, works in combat, full health
        Aegis,          // paladin: Divine Shield also shields every ally within 10 yd for 4 sec
        Vengeance,      // warrior: an ally dying within 30 yd sends you berserk for 12 sec
        BodyDouble,     // rogue: swap places with an ally falling below 25%; they vanish, untouchable, 6 sec
        Plaguebearer,   // warlock: pull your allies' harmful effects onto yourself, +10% damage each
        Wildcaller,     // druid: each form you shift into gives the party its own buff
        SpiritLink,     // priest: every 2 sec the health of allies near you is evened out
        Windlord,       // shaman: Windfury Weapon and Windfury Totem proc 50% of the time

        // 2026-11-16.
        Overflow,       // healers: 100% of overhealing jumps to the lowest-health nearby ally
        SecondOpinion,  // RUN-WIDE, unique: three whole-hand broker rerolls
        Crucible,       // RUN-WIDE, unique: a deathless clear calls a common-only broker
        PrimalEcho,     // druid artifact: shifting leaves the previous form beside you for 12 sec

        // 2026-11-18. Approved class artifacts. These are implemented in
        // VioletHoldClassBoons; the record auras are 94406-94414 in this order.
        UnendingVolley, // hunter: Volley is permanent, movable ground control
        WarBanner,      // warrior: Battle Shout moves a permanent hostile danger zone
        AspectSavant,   // hunter: every Aspect coexists; Cheetah/Pack never daze
        MirrorImage,    // mage: cancel a cast -> an image completes it (5 sec)
        ManaConduit,    // mage, party: Evocation feeds every primary resource
        Curseweaver,    // warlock: curses coexist and one cast applies them all
        PatientGrowth,  // druid: HoTs pause while their target is full
        Cleanse,        // paladin, party: one automatic raid dispel every 6 sec
        LightningRod,   // shaman: every totem fires a 10-sec Lightning Bolt line

        // 2026-11-18, the owner's fourth artifact block. Record auras 94415-94426
        // in this order; keep contiguous (IsArtifact, static_assert).
        Unstoppable,    // warrior: Heroic Strike makes you immune to crowd control for 30 sec
        Cyclone,        // warrior: Whirlwind's radius doubled (record-aura spellmod)
        Unburdened,     // paladin: no Forbearance on you or from you; Lay on Hands fills your mana
        SwiftLight,     // paladin: Flash of Light instant, on its own global cooldown
        Sacrifice,      // paladin, party: Hand of Sacrifice undispellable, 3 min
        Alpha,          // hunter: pet +500% speed, +50% damage, crowd-control immune
        Butcher,        // rogue: finishing moves spend at most 2 combo points
        LongReach,      // rogue: melee and melee abilities reach 10 yd farther
        Diversion,      // rogue: Distract stuns every enemy in its area for 6 sec
        Shadowstalker,  // rogue: a killing blow restealths you, 3 sec total immunity
        Domination,     // priest: Mind Control = 10 sec autonomous ally, 50% faster cast, 10 sec cd
        PrimalReserves, // druid: double maximum mana, rage and energy

        // 2026-11-18 (later), the fifth artifact block. Record auras 94432-94438
        // in this order; keep contiguous.
        WrathOfTheLight, // paladin: Hammer of Wrath at any health; a kill resets its cooldown
        GuardianBeast,   // hunter, party: an ally knocked below 50% -> pet teleports to the attacker and taunts
        MarkedPrey,      // hunter, party: +20% damage to your Hunter's Mark target; the mark jumps on death
        SmokeBomb,       // rogue, party: Vanish stealths every ally, 3 sec total immunity
        HolyPyre,        // priest: Holy Fire instant, usable in Shadowform, its burn spreads 8 yd
        BottomlessPact,  // warlock: Life Tap costs no health
        SiphonSoul,      // warlock, party: Drain Life heals the most injured ally instead, x2

        // Sixth block (record 94441).
        Commander,       // warrior, party: the stance rallies allies within 30 yd (crit / damage taken / haste)

        // Seventh block (records 94445-94451, in this order; keep contiguous).
        BloodPact,       // warrior, party: Bloodrage gives allies within 30 yd 20% of their resource
        BladeDance,      // rogue, party: Slice and Dice's speed (+20% casting) goes to allies within 30 yd
        InnerFlame,      // priest: Inner Fire never runs out of charges, triple armor (record spellmods)
        IceFortress,     // mage: Ice Armor freezes melee attackers 3 sec (once per 10 sec each)
        SoulSwap,        // warlock: Death Coil swaps health percentages with the target
        SoulBond,        // warlock, party: the demon takes an ally's killing blow and dies instead
        WildKinship,     // druid, party: you and your Mark of the Wild wearers heal 1%/2 sec; undispellable mark

        // Eighth block (records 94454-94456, in this order; keep contiguous).
        InnerLight,      // priest, party: Inner Fire can be cast on an ally
        ElementalWard,   // mage: Fire Ward and Frost Ward absorb every school, five times as much
        EndlessCycle,    // druid: Rip and Moonfire never end; nothing the druid casts can be dispelled

        // Ninth block (records 94457-94459, in this order; keep contiguous).
        WoolenPrison,    // mage: Polymorph holds through damage and stops health regeneration
        StormCleave,     // shaman: Windfury Weapon's extra attacks hit every enemy within 10 yd of the target
        SuperchargedShield, // shaman, party: Lightning Shield orbs deal 5x and it can be cast on an ally

        // A common stacking boon, after the artifact blocks (2026-11-18).
        Devastation,     // +15% critical strike damage per stack, up to +300%

        // Tenth artifact block (records 94461-94462, in this order; keep contiguous).
        SpellMirror,     // shaman: Grounding Totem reflects what it catches and dies; dying resets its cooldown
        GuardianFlame,   // shaman, party: Searing Totem hits cut the target's damage 5% for good, up to 75%

        // Shop boons (2026-11-20): sold only in a shop run (BattlegroundVHR::
        // UsesShop), never by a broker. Records 94464-94470, in this order.
        Gambler,         // one free shop reroll every wave, per stack
        Safekeeping,     // lock up to SAFEKEEPING_LOCKS shop cards: they never reroll, and still get cheaper
        Tithes,          // +1 shard per stack for every cleared wave
        Bazaar,          // RUN-WIDE: one more card in the shop for the whole party
        Usurer,          // every cleared wave, +1 shard per USURER_SHARDS_PER held (up to USURER_MAX)
        Bounties,        // +1 shard per stack for every killing blow
        Haggler,         // every shop price is 1 shard less per stack, never under 1
        Fortune,         // party-wide: rare-and-better shop cards come up FORTUNE_PCT_PER_STACK% more per stack

        Max
    };

    // Spell ids. Contiguous on purpose so IsBoonSpell is a range check.
    enum Spells : uint32
    {
        SPELL_BOON_FIRST        = 90230,
        SPELL_BOON_SPEED        = 90230,
        SPELL_BOON_DAMAGE       = 90231,
        SPELL_BOON_DAMAGE_TAKEN = 90232,
        SPELL_BOON_CC_DURATION  = 90233,
        SPELL_BOON_MANA_COST    = 90234,
        SPELL_BOON_RAGE_COST    = 90235,
        SPELL_BOON_ENERGY_COST  = 90236,
        SPELL_BOON_STAMINA      = 90237,   // reused: was Max Health, now +% Stamina
        SPELL_BOON_EXTRA_ATTACK = 90238,
        SPELL_BOON_DOUBLECAST   = 90239,
        SPELL_BOON_CRIT         = 90240,
        SPELL_BOON_SPELL_CRIT   = 90241,
        SPELL_BOON_ATTACK_SPEED = 90242,
        SPELL_BOON_CAST_SPEED   = 90243,
        SPELL_BOON_MOUNT_SPEED  = 90244,
        SPELL_BOON_COOLDOWN     = 90245,
        SPELL_BOON_RESISTANCE   = 90246,
        SPELL_BOON_LEVEL        = 90247,
        SPELL_BOON_LAST         = 90247,

        // Later additions, past the marker/swing ids.
        SPELL_BOON_STRENGTH     = 90251,
        SPELL_BOON_AGILITY      = 90252,
        SPELL_BOON_INTELLECT    = 90253,
        SPELL_BOON_SPIRIT       = 90254,
        SPELL_BOON_ENERGY_REGEN = 90255,   // MOD_POWER_REGEN_PERCENT on energy
        SPELL_BOON_RAGE_GEN     = 90256,   // dummy read by Unit::RewardRage
        SPELL_BOON_EXTRA_FIRST  = 90251,
        SPELL_BOON_EXTRA_LAST   = 90256,

        // Boon of Alacrity is a real SPELLMOD_COOLDOWN pct spellmod so the
        // CLIENT computes the shortened cooldowns too (its own timers and its
        // "not ready" pre-check). Spellmods work by spell family, so there is
        // one variant per class: id = SPELL_BOON_COOLDOWN_CLASS_BASE + ChrClasses
        // id (90271 warrior ... 90281 druid; 90276/90280 unused). 90245 is the
        // old dummy, kept only so StripAll can clean it off old characters.
        SPELL_BOON_COOLDOWN_CLASS_BASE  = 90270,
        SPELL_BOON_COOLDOWN_CLASS_FIRST = 90271,
        SPELL_BOON_COOLDOWN_CLASS_LAST  = 90281,

        // Second batch. 90283-90286 are the spells the procs and hooks FIRE
        // (hostile single-target holy damage that ignores hit/crit/done-bonus
        // and cannot itself proc anything, plus one heal) - deliberately not
        // boon auras and not pinned positive. 90287 is what Beastmaster puts on
        // the pets. 90288-90297 are the boon auras (dummies; the work happens
        // in scripts/Custom/violet_hold_boons.cpp procs, Unit::DealDamage,
        // Unit::SetMinion and BattlegroundVHR).
        SPELL_RICOCHET_DAMAGE      = 90283,
        SPELL_OVERKILL_DAMAGE      = 90284,
        SPELL_REFLECTION_DAMAGE    = 90285,
        SPELL_VAMPIRE_HEAL         = 90286,
        SPELL_BEASTMASTER_BLESSING = 90287,
        SPELL_BOON_RICOCHET     = 90288,
        SPELL_BOON_OVERKILL     = 90289,
        SPELL_BOON_REFLECTION   = 90290,
        SPELL_BOON_VAMPIRE      = 90291,
        SPELL_BOON_PHOENIX      = 90292,
        SPELL_BOON_GREED        = 90293,
        SPELL_BOON_HOARDER      = 90294,
        SPELL_BOON_BEASTMASTER  = 90295,
        SPELL_BOON_MENAGERIE    = 90296,
        SPELL_BOON_FELLOWSHIP   = 90297,
        SPELL_BOON_BATCH2_FIRST = 90287,
        SPELL_BOON_BATCH2_LAST  = 90297,

        // 90298 is taken (Reinforced), so Respite sits on its own past it.
        SPELL_BOON_RESPITE      = 90299,

        // Third batch. 90401-90418 is one block, so IsBoonSpell is a range
        // check: the per-class Clearcasting buffs first (id = base + ChrClasses
        // id, the Alacrity layout - 90406/90410 unused), then the boon auras.
        // The healthstone's record aura sits just below it. 90395/94304/90419
        // belong to the procs (the name on the Viper mana gain, the healing
        // debuff, the shield) - not boon auras and deliberately not in
        // IsBoonSpell.
        SPELL_BOON_HEALTHSTONE          = 90397,   // record only; the item is the boon
        SPELL_BOON_CLEARCAST_CLASS_BASE = 90400,
        SPELL_BOON_CLEARCAST_CLASS_FIRST = 90401,
        SPELL_BOON_CLEARCAST_CLASS_LAST = 90411,
        SPELL_BOON_RESILIENCE   = 90412,
        SPELL_BOON_DIVINITY     = 90413,
        SPELL_BOON_CLEARCASTING = 90414,
        SPELL_BOON_VIPER        = 90415,
        SPELL_BOON_PROTECTOR    = 90416,
        SPELL_BOON_WEAPONMASTER = 90417,
        SPELL_BOON_AGGRESSION   = 90418,
        SPELL_BOON_BATCH3_FIRST = 90401,
        SPELL_BOON_BATCH3_LAST  = 90418,
        SPELL_VIPER_DRAIN       = 90395,   // only names the mana gain in the log
        // Mortal Wound, 1% healing received per stack, up to 50 stacks. It
        // replaced 90396, a fixed-amount row whose tooltip could not show the
        // real cut ("0 to 1%"); 90396 stays in the DBC, unused.
        SPELL_AGGRESSION_WOUND  = 94304,
        SPELL_DIVINITY_SHIELD   = 90419,

        // Boon of Abundance, a run-wide record aura like Hoarder's (StackAmount
        // 3). Past the Violet Hold runes 94310-94314.
        SPELL_BOON_ABUNDANCE    = 94315,
        // Boon of Communion, Hoarder's shape (unique). BattlegroundVHR::
        // OnRuneTaken does the sharing.
        SPELL_BOON_COMMUNION    = 94316,
        // Boon of Multitudes, the same record-aura shape. BattlegroundVHR::
        // HandleKillPlayer calls the copies.
        SPELL_BOON_MULTITUDES   = 94317,
        // Boon of Tempo, Respite's shape (a visible dummy, 125 ms per stack,
        // StackAmount 4). The CLIENT must see it: the client-tweaks DLL
        // (clientedits/src/gcdtempo.cpp) reads its stack count off the aura
        // to shorten its own GCD the same way the server does.
        SPELL_BOON_TEMPO        = 94318,
        // Boon of Deliverance (unique record-and-proc dummy; spell_proc row:
        // crits only, 3 sec cooldown) and the 50% / 3 sec run speed it puts on
        // the freed ally. The proc is spell_vhr_boon_deliverance in
        // scripts/Custom/violet_hold_boons.cpp. 94321 is not a boon aura.
        SPELL_BOON_DELIVERANCE  = 94320,
        SPELL_DELIVERANCE_SPEED = 94321,
        // Five more party boons, all unique DUMMY record auras (Communion's
        // shape); the work is in code. 94326 and 94328 are the buffs they put
        // on the party and are not boon auras.
        SPELL_BOON_INHERITANCE  = 94322,   // HandleKillPlayer -> PassInheritance
        SPELL_BOON_KINSHIP      = 94323,   // GetPartyDamageBonusPct
        SPELL_BOON_FOCUS_FIRE   = 94324,   // GetPartyDamageBonusPct + BattlegroundVHR::NoteHit
        SPELL_BOON_HERALD       = 94325,   // OpenWaveCell -> SoundHerald
        SPELL_HERALD_CALL       = 94326,   // +30% melee/ranged/cast haste, +100% run speed, 10 sec
        SPELL_BOON_PACK_LEADER  = 94327,   // native 30 yd party area aura
        SPELL_PACK_LEADER_GUARD = 94328,   // retired refresh helper; kept for DBC/save compatibility
        // Boon of the Undying (record aura, Communion's shape) and the state it
        // puts its holder in: "Undying", Divine Shield's school immunity and
        // bubble without its penalty, cooldown or Forbearance, uncancellable,
        // 31 sec on the client. BattlegroundVHR's own 30-sec clock ends it.
        // 94330 is not a boon aura.
        SPELL_BOON_UNDYING      = 94329,   // Unit::DealDamage -> TryUndying, before Phoenix
        SPELL_UNDYING_STATE     = 94330,

        // The 27 class (artifact) boons, one contiguous block in Boon order
        // (Juggernaut first), so the spell is SPELL_BOON_CLASS_FIRST + offset.
        // Communion's record shape; Relentless, Trapper and Transmutation also
        // carry the client-visible effect that does their work (see
        // VioletHoldClassBoons.h). 94367-94371 are what the hooks cast.
        SPELL_BOON_CLASS_FIRST  = 94340,
        SPELL_BOON_CLASS_LAST   = 94366,

        // 2026-11-14. Boon of Atonement (Communion's record shape) and the
        // charge it builds: "your next damaging spell deals 10x and cannot miss
        // or be resisted" (a visible dummy; the cast that spends it is marked
        // Spell::IsVioletHoldEmpowered). Boon of the Gale, the same record
        // shape; the knock-up is done in code (Unit::KnockbackFrom). 94380 is
        // not a boon aura. 94372-94378 are the Mana Surge rune (spell_generic.cpp).
        SPELL_BOON_ATONEMENT     = 94379,
        SPELL_ATONEMENT_EMPOWERED = 94380,
        SPELL_BOON_GALE          = 94381,

        // The second artifact block's record auras (Communion's shape). Their
        // ids are not contiguous with the first block; the hooks name them
        // (VioletHoldClassBoons). The client half of Field Medic is the
        // client-tweaks DLL (clientedits rulerelax.cpp, rule `fieldmedic`).
        SPELL_BOON_FIELD_MEDIC   = 94383,
        SPELL_BOON_SLIPSTREAM    = 94384,
        SPELL_BOON_SECOND_COMING = 94385,   // 94386 is its once-per-wave charge (not a boon aura)
        // The rest of the second block. The even ids between them (94388,
        // 94390, ...) and 94396-94399 are what they put on people, not boon
        // auras - see VioletHoldClassBoons.h.
        SPELL_BOON_AEGIS         = 94387,
        SPELL_BOON_VENGEANCE     = 94389,
        SPELL_BOON_BODY_DOUBLE   = 94391,
        SPELL_BOON_PLAGUEBEARER  = 94393,
        SPELL_BOON_WILDCALLER    = 94395,
        SPELL_BOON_SPIRIT_LINK   = 94400,
        SPELL_BOON_WINDLORD      = 94401,

        SPELL_BOON_OVERFLOW       = 94402,
        SPELL_BOON_SECOND_OPINION = 94403,
        SPELL_BOON_CRUCIBLE       = 94404,
        SPELL_BOON_PRIMAL_ECHO    = 94405,

        SPELL_BOON_CLASS_THIRD_FIRST = 94406,
        SPELL_BOON_UNENDING_VOLLEY = 94406,
        SPELL_BOON_WAR_BANNER      = 94407,
        SPELL_BOON_ASPECT_SAVANT   = 94408,
        SPELL_BOON_MIRROR_IMAGE    = 94409,
        SPELL_BOON_MANA_CONDUIT    = 94410,
        SPELL_BOON_CURSEWEAVER     = 94411,
        SPELL_BOON_PATIENT_GROWTH  = 94412,
        SPELL_BOON_CLEANSE         = 94413,
        SPELL_BOON_LIGHTNING_ROD   = 94414,
        SPELL_BOON_CLASS_THIRD_LAST = 94414,

        // The fourth artifact block (2026-11-18), in Boon order.
        SPELL_BOON_CLASS_FOURTH_FIRST = 94415,
        SPELL_BOON_UNSTOPPABLE     = 94415,
        SPELL_BOON_CYCLONE         = 94416,
        SPELL_BOON_UNBURDENED      = 94417,
        SPELL_BOON_SWIFT_LIGHT     = 94418,
        SPELL_BOON_SACRIFICE       = 94419,
        SPELL_BOON_ALPHA           = 94420,
        SPELL_BOON_BUTCHER         = 94421,
        SPELL_BOON_LONG_REACH      = 94422,
        SPELL_BOON_DIVERSION       = 94423,
        SPELL_BOON_SHADOWSTALKER   = 94424,
        SPELL_BOON_DOMINATION      = 94425,
        SPELL_BOON_PRIMAL_RESERVES = 94426,
        SPELL_BOON_CLASS_FOURTH_LAST = 94426,

        // The fifth artifact block (2026-11-18, later), in Boon order. 94427-94431
        // between the blocks are the fourth block's helper spells.
        SPELL_BOON_CLASS_FIFTH_FIRST = 94432,
        SPELL_BOON_WRATH_OF_THE_LIGHT = 94432,
        SPELL_BOON_GUARDIAN_BEAST  = 94433,
        SPELL_BOON_MARKED_PREY     = 94434,
        SPELL_BOON_SMOKE_BOMB      = 94435,
        SPELL_BOON_HOLY_PYRE       = 94436,
        SPELL_BOON_BOTTOMLESS_PACT = 94437,
        SPELL_BOON_SIPHON_SOUL     = 94438,
        SPELL_BOON_CLASS_FIFTH_LAST = 94438,

        // A single artifact past the fifth block's helpers (94439/94440).
        SPELL_BOON_COMMANDER       = 94441,

        // The seventh block, past Commander's helpers (94442-94444), in Boon order.
        SPELL_BOON_CLASS_SEVENTH_FIRST = 94445,
        SPELL_BOON_BLOOD_PACT      = 94445,
        SPELL_BOON_BLADE_DANCE     = 94446,
        SPELL_BOON_INNER_FLAME     = 94447,
        SPELL_BOON_ICE_FORTRESS    = 94448,
        SPELL_BOON_SOUL_SWAP       = 94449,
        SPELL_BOON_SOUL_BOND       = 94450,
        SPELL_BOON_WILD_KINSHIP    = 94451,
        SPELL_BOON_CLASS_SEVENTH_LAST = 94451,

        // The eighth block, past the seventh block's helpers (94452/94453).
        SPELL_BOON_CLASS_EIGHTH_FIRST = 94454,
        SPELL_BOON_INNER_LIGHT     = 94454,
        SPELL_BOON_ELEMENTAL_WARD  = 94455,
        SPELL_BOON_ENDLESS_CYCLE   = 94456,
        SPELL_BOON_CLASS_EIGHTH_LAST = 94456,

        // The ninth block, straight after the eighth.
        SPELL_BOON_CLASS_NINTH_FIRST = 94457,
        SPELL_BOON_WOOLEN_PRISON   = 94457,
        SPELL_BOON_STORM_CLEAVE    = 94458,
        SPELL_BOON_SUPERCHARGED_SHIELD = 94459,
        SPELL_BOON_CLASS_NINTH_LAST = 94459,

        // Common stacking boon: aura 163 MOD_CRIT_DAMAGE_BONUS, every school,
        // 15 per stack, StackAmount 20.
        SPELL_BOON_DEVASTATION     = 94460,

        // The tenth artifact block.
        SPELL_BOON_CLASS_TENTH_FIRST = 94461,
        SPELL_BOON_SPELL_MIRROR    = 94461,
        SPELL_BOON_GUARDIAN_FLAME  = 94462,
        SPELL_BOON_CLASS_TENTH_LAST = 94462,

        // Shop boons, Boon::Gambler .. Boon::Haggler in order. Bookkeeping
        // records: hidden from the buff bar (Attributes 0x80).
        SPELL_BOON_SHOP_FIRST      = 94464,
        SPELL_BOON_GAMBLER         = 94464,
        SPELL_BOON_SAFEKEEPING     = 94465,
        SPELL_BOON_TITHES          = 94466,
        SPELL_BOON_BAZAAR          = 94467,
        SPELL_BOON_USURER          = 94468,
        SPELL_BOON_BOUNTIES        = 94469,
        SPELL_BOON_HAGGLER         = 94470,
        SPELL_BOON_FORTUNE         = 94471,
        SPELL_BOON_SHOP_LAST       = 94471,

        // Stock "Resurrection Impact Visual", played on a Phoenix rescue.
        SPELL_PHOENIX_VISUAL    = 24171,

        // Hidden marker whose three effect base amounts hold the class spells
        // (table spellId, first rank) the broker taught this character - a
        // class has exactly three, so three slots is the whole answer. Persists
        // in character_aura, which is how a relog INTO a live run re-teaches
        // them (dependent spells themselves are never saved).
        SPELL_KNOWLEDGE_MARKER = 90248,

        // Same idea for the two legendaries a character can also own for real
        // (Thunderfury, Sulfuras): effect base amounts hold the low guids of the
        // granted copies, one slot per table index, so StripAll destroys exactly
        // those items and never a copy the character genuinely owns. The
        // run-only legendaries do not need it - see ItemGrantInfo::runOnly.
        SPELL_CACHE_MARKER = 90257,

        // The extra swing granted by SPELL_BOON_EXTRA_ATTACK's proc.
        SPELL_BOON_EXTRA_ATTACK_SWING = 90250,

        // Level-60 editions of class spells that only exist at 64+ in the
        // stock data. See sql/custom/dbc/2026_08_15_01_dbc_violet_hold_class_spells.sql.
        SPELL_L60_SPELL_REFLECTION = 90260,   // 23920 was repurposed as the passive "Shield Reflection" here
        SPELL_L60_LAVA_BURST       = 90261,
        SPELL_L60_NOURISH          = 90262,

        // The realm merge gave 781 Disengage back its CLASSIC shape - drop
        // threat and leave combat - which every hunter already trains at 20,
        // so the broker's Disengage offer could never roll. Backflip is the
        // WotLK Disengage rebuilt as its own spell: the backwards leap, and
        // nothing else. See the deploy notes in the handoff; EffectLeapBack
        // reads its negative EffectMiscValue as "jump the other way".
        SPELL_BACKFLIP = 90263,

        SPELL_FIREWALL     = 94478,
        SPELL_FIREWALL_HIT = 94479
    };

    struct BoonInfo
    {
        Boon boon;
        uint32 spellId;
        uint8 grantStacks;      // base stacks one pick adds, before configured scaling
        uint8 maxStacks;        // must equal the spell's StackAmount
        // Classes the boon is offered to, as a ChrClasses bitmask (1 << (class-1)).
        // A rage discount is noise to a mage; the roll skips it instead.
        uint32 classMask;
        // Relative roll weight in the broker's pool (see RollOffers). Class
        // spells use CLASS_SPELL_WEIGHT, items their own; a plain useful boon
        // sits around 8-10, the run-defining ones lower. 0 is the very-rare
        // tier: a quarter of a 1 (VERY_RARE_ROLL_QUARTERS), shown on a
        // legendary card frame.
        uint8 weight;
        char const* name;
        char const* summary;    // one line for the gossip menu, without numbers
        char const* unit;       // "%", " resistance", " level" - what one stack is
    };

    // A class spell the broker can teach for the run. `spellId` is the first
    // rank of the chain (or the standalone spell); the rank actually taught is
    // picked per player level by ResolveRank. `companion` is a second spell
    // taught alongside (Demonic Circle's teleport). `alias` is a stock spell
    // that counts as "already knowing this" (the level-80 Nourish for our
    // level-60 edition), including every rank of its chain.
    struct ClassSpellInfo
    {
        uint8 classId;
        uint32 spellId;
        uint32 companion;
        uint32 alias;
        char const* name;
    };

    constexpr uint8 CLASS_SPELL_COUNT = 27;

    // A legendary the broker can hand out for the run. It is a real item,
    // soulbound on the way into the bags and destroyed on the way out.
    //
    // `runOnly` items exist for nothing but this: their own entries (1608xx),
    // limited to map 1608 in item_template, so nobody can own one outside the
    // Hold and StripAll removes them by entry. The others are real-world
    // legendaries a character may also own, so their granted copy is tracked
    // by guid in SPELL_CACHE_MARKER's slot `index` - which is why those must
    // keep the first table indices (the marker has three slots).
    // Talent specs, as read off the tree with the most points. Only the classes
    // whose trees split roles get one (druid, paladin, priest, shaman); every
    // other class, and anyone with no talents spent, has none and suits all.
    enum SpecRole : uint8
    {
        SPEC_NONE   = 0x00,
        SPEC_MELEE  = 0x01,
        SPEC_TANK   = 0x02,
        SPEC_CASTER = 0x04,
        SPEC_HEALER = 0x08,
        SPEC_ANY    = 0x0F
    };

    struct ItemGrantInfo
    {
        uint32 itemEntry;
        uint32 classMask;   // who it is offered to (who could wield it)
        uint8 specs;        // which of those classes' specs it rolls for (SpecRole bits)
        uint8 weight;
        uint32 enchantId;   // permanent enchant it comes with (SpellItemEnchantment)
        bool runOnly;
        char const* name;
    };

    constexpr uint8 ITEM_GRANT_COUNT = 9;
    // Every class spell rolls at this weight. Three per present class add up
    // fast, so it sits at the bottom of the scale (with the legendaries):
    // a full party's spells make up well under a fifth of the pool.
    constexpr uint8 CLASS_SPELL_WEIGHT = 2;

    // What the broker actually shows: a boon, a class spell or an item.
    struct Offer
    {
        enum class Kind : uint8 { Boon, ClassSpell, Item };

        Kind kind = Kind::Boon;
        uint8 index = 0;   // enum Boon value, or index into the class-spell / item table

        // Packed for gossip actions and back (never stored). Boons take 0..199,
        // class spells 200.., items 300..; codes stay < 400 so the broker's pick
        // actions (ACTION_PICK_BASE + code) stay below ACTION_REROLL. Class
        // spells sat at 100.. until 2026-11-18, which the boon enum outgrew
        // (Boon::Max passed 100 and a class-spell card decoded as a boon).
        static constexpr uint32 CODE_CLASS_SPELL_BASE = 200;
        static constexpr uint32 CODE_ITEM_BASE = 300;
        uint32 Encode() const { return kind == Kind::Boon ? index : kind == Kind::ClassSpell ? CODE_CLASS_SPELL_BASE + index : CODE_ITEM_BASE + index; }
        static bool Decode(uint32 code, Offer& out);

        bool operator==(Offer const& other) const { return kind == other.kind && index == other.index; }
    };

    enum class PickResult : uint8
    {
        Ok,
        WrongClass,     // a class spell / item / class-gated boon for a class the picker is not
        AlreadyKnown,   // the picker already knows some rank of the spell, or already has the item
        AtCap,          // the boon is at its stack cap for the picker
        LevelCeiling,   // the level boon at LEVEL_BOON_CEILING
        TooLowLevel,    // the picker is below what this boon or item is for
        NoRoom,         // the item does not fit in the picker's bags
        NoProficiency,  // the picker has not trained the item's weapon or shield skill
        Failed          // the grant itself did not take
    };

    constexpr uint32 NPC_BOON_BROKER = 900117;
    constexpr uint32 NPC_TEXT_BOON_BROKER = 900117;
    constexpr uint8 OFFERS_PER_BROKER = 3;
    // The level boon is refused past this. Stats already stop scaling at the
    // realm cap; this only keeps the client-side level display sane.
    constexpr uint8 LEVEL_BOON_CEILING = 80;

    // Boon of the Outrider makes mounts summon instantly, which is worth
    // nothing to somebody who has no mount. Classic hands out riding at 40.
    //
    // It is the only boon with a floor, and that is not an oversight: the rest
    // are percentage increases to stats, costs and crit, as useful at 14 as at
    // 60. The legendaries are gated on their own item RequiredLevel instead, so
    // retuning the item moves the gate with it.
    constexpr uint8 BOON_OUTRIDER_MIN_LEVEL = 40;

    TC_GAME_API BoonInfo const& GetBoon(Boon boon);
    // Effective stacks awarded by one pick. Numeric stacking boons use the
    // live config multiplier; Tempo, Beastmaster, Ascension, one-stack
    // mechanics, and rage/energy talents retain their base grant.
    TC_GAME_API uint8 GetGrantStacks(BoonInfo const& info);
    // The advertised/reachable cap. It never exceeds the aura's DBC cap and
    // rounds down to a whole number of configured grants.
    TC_GAME_API uint8 GetMaxStacks(BoonInfo const& info);
    TC_GAME_API ClassSpellInfo const& GetClassSpell(uint8 index);
    TC_GAME_API ItemGrantInfo const& GetItemGrant(uint8 index);
    TC_GAME_API BoonInfo const* FindBySpell(uint32 spellId);
    TC_GAME_API bool IsBoonSpell(uint32 spellId);

    // Boon of Communion: whether a rune this player takes goes to the whole
    // party as well.
    TC_GAME_API bool SharesRunes(Player const* player);

    // Roll weights are counted in quarters, so a boon can be rarer than the
    // rarest whole weight (1 = 4 quarters). A table weight of 0 rolls at this.
    constexpr uint32 ROLL_QUARTERS_PER_WEIGHT = 4;
    constexpr uint32 VERY_RARE_ROLL_QUARTERS = 1;

    // The artifact tier (class boons, Boon::Juggernaut .. Boon::Ancestors,
    // and the second block from Boon::FieldMedic).
    // Every legendary weapon rolls at weight 2 = 8 quarters; an artifact rolls
    // at 6, three quarters of a legendary's odds. Their kBoons weight column
    // is ignored. Shown on the top (tier 6) card frame.
    constexpr uint32 ARTIFACT_ROLL_QUARTERS = 6;
    TC_GAME_API bool IsArtifact(Boon boon);

    // Boons only one member of a run may ever hold: once taken, no broker in
    // that run offers it again, even if its holder leaves.
    TC_GAME_API bool IsRunUnique(Boon boon);

    // Greed, Hoarder, Second Opinion and Crucible: boons about brokers, which
    // mean nothing in a run that has the shop instead (BattlegroundVHR::UsesShop).
    TC_GAME_API bool IsBrokerOnlyBoon(Boon boon);

    // The shop boons (Boon::Gambler .. Boon::Fortune): offered only in a shop
    // run, and refused anywhere else.
    TC_GAME_API bool IsShopOnlyBoon(Boon boon);
    // Boon of Safekeeping: how many shop cards its holder may keep locked.
    constexpr uint32 SAFEKEEPING_LOCKS = 3;
    // Boon of the Usurer: one shard per this many held, at most USURER_MAX.
    // Defaults of the Shop.UsurerShardsPer and Shop.UsurerMax tuning knobs.
    constexpr uint32 USURER_SHARDS_PER = 7;
    constexpr uint32 USURER_MAX = 7;

    // The card's frame colour, read off the roll weight so a card that looks
    // rare is rare in the pool: 1 common, 2 uncommon, 3 rare, 4 class spell,
    // 5 legendary (and the very-rare weight-0 boons), 6 artifact. The shop
    // prices by it too (Centurion.VioletHold.Shop.TierPrices).
    TC_GAME_API uint8 GetRarityTier(Offer offer);

    // Boon of Multitudes: each killing blow its holder lands on a wave clone
    // calls a copy of the holder for the rest of the wave, at 25% power
    // (MULTITUDES_DIMINISHED_STACKS of Diminished: 75% less damage and
    // healing done, 75% more damage taken, a quarter of the size). The last
    // kill of a wave calls nothing - the wave is over. At most
    // MULTITUDES_MAX_PER_WAVE copies a wave, so a holder clearing a 40-clone
    // wave alone does not seat 39 extra bots on the realm.
    TC_GAME_API bool CallsMultitudes(Player const* player);
    constexpr uint8 MULTITUDES_DIMINISHED_STACKS = 75;
    constexpr uint8 MULTITUDES_MAX_PER_WAVE = 20;

    // The aura a boon puts on THIS player - the same for everyone except the
    // per-class spellmod variants (Alacrity).
    TC_GAME_API uint32 GetBoonSpellFor(Boon boon, uint8 classId);

    // The Clearcasting buff for this class (a cost spellmod only works inside
    // the class's own spell family, client side too), or 0 for a class that
    // has none.
    TC_GAME_API uint32 GetClearcastingBuffFor(uint8 classId);

    // Boon of Divinity: the shield never holds more than this share of the
    // holder's maximum health, and lasts 30 sec past its last top-up (90419's
    // duration). The number is also written in the kBoons summary and in
    // 90413's tooltip - change all three together.
    constexpr uint8 DIVINITY_SHIELD_CAP_PCT = 25;

    // Boon of the Healthstone: the run-only, never-used-up healthstone a
    // character of this level gets (the improved stone of the best rank the
    // level can use), or 0.
    TC_GAME_API uint32 GetHealthstoneFor(uint8 level);

    // Stacks the player currently holds of a boon (0 if none).
    TC_GAME_API uint8 GetStacks(Player const* player, Boon boon);

    // Would granting this to THIS player work right now? Ok, or the reason not.
    TC_GAME_API PickResult CanTake(Player const* player, Offer offer);

    // Highest rank of `firstRankSpellId`'s chain trainable at `level`
    // (SpellLevel in 1..level); the first rank when nothing qualifies, which
    // is what makes a level-64+ utility spell teachable at 60 unchanged.
    TC_GAME_API uint32 ResolveRank(uint32 firstRankSpellId, uint8 level);

    // `count` distinct offers (OFFERS_PER_BROKER plus the run's Greed bonus)
    // that at least one member of `roster` (the run's human team) could take.
    // Fewer if the pool has run dry.
    TC_GAME_API std::vector<Offer> RollOffers(std::vector<Player const*> const& roster, uint8 count = OFFERS_PER_BROKER,
        bool commonBoonsOnly = false);

    // One card for the shop: the same weighted draw as RollOffers, leaving out
    // `exclude` (what the shop's other slots already show) and the broker-only
    // boons. Nothing when the pool has run dry.
    TC_GAME_API Optional<Offer> RollShopOffer(std::vector<Player const*> const& roster, std::vector<Offer> const& exclude);

    // Apply one pick. Ok on success; otherwise nothing changed.
    TC_GAME_API PickResult Take(Player* player, Offer offer);

    // Player-facing text for a non-Ok result.
    TC_GAME_API char const* GetPickResultText(PickResult result);

    // Remove every boon, undo the level boon and unlearn every class spell the
    // broker taught. Idempotent.
    TC_GAME_API void StripAll(Player* player);

    // Note the weapons in the character's hands as it walks into the Hold,
    // before the tournament loadout can stash them; StripAll puts them back on
    // whatever hands are empty once the broker's weapons are gone.
    TC_GAME_API void RememberHandsOnEntry(Player* player);

    // Login-time sweep: a character carrying boons who is not being placed
    // back into a Violet Hold run loses them here; one who IS placed back
    // gets the taught class spells re-learned from the knowledge marker.
    TC_GAME_API void OnLogin(Player* player);

    // Re-teach whatever SPELL_KNOWLEDGE_MARKER says the broker taught (the
    // dependent spells themselves do not survive a logout).
    TC_GAME_API void RestoreTaughtSpells(Player* player);

    // Player::LearnTalent reports every talent rank spent inside a Violet Hold
    // run here; StripAll undoes them newest-first, only as far as the lost
    // levels' points require.
    TC_GAME_API void OnTalentLearnedInRun(Player* player, uint32 talentSpellId, uint32 previousRankSpellId);

    // Drop the character back to `baseLevel`, first undoing just enough of the
    // run-spent talents (newest first) that InitTalentForLevel never has to
    // fall back to its full reset. Used by StripAll and the marker's script.
    TC_GAME_API void RollbackBorrowedLevels(Player* player, uint8 baseLevel);

    // The level the character REALLY has: the Ascension marker's recorded
    // pre-boon level while boosted, GetLevel() otherwise.
    TC_GAME_API uint8 GetBaseLevel(Player const* player);

    // End of a run: roll the character back to its real level and retire the
    // Ascension marker, leaving every other boon for StripAll. The run's payout
    // is paid against the real level (BattlegroundVHR::EndBattleground calls
    // this just before paying). Idempotent.
    TC_GAME_API void ReturnBorrowedLevels(Player* player);

    // Boon of Overflow: after a heal lands, turn 100% of its overheal into a
    // heal on the lowest-health living party member within 40 yd. The helper
    // heal is logged under the boon spell and cannot overflow again.
    TC_GAME_API void ShareOverflow(HealInfo const& healInfo);

    // Destroy one broker-granted weapon by its item low guid (cache marker
    // slot content). False if the character no longer has it.
    TC_GAME_API bool DestroyGrantedItemByGuidLow(Player* player, uint32 itemGuidLow);

    // Gossip line for `viewer`: "Boon of Might: +3% damage done [6/255%]" or
    // "Lava Burst (Shaman)".
    TC_GAME_API std::string DescribeOffer(Player const* viewer, Offer offer);

    // --- hooks consulted by the core -----------------------------------------
    // All return 0 when the unit holds no such boon, so callers stay cheap.

    // Percent taken off the duration of a hostile aura with a crowd-control
    // mechanic (WorldObject::ModSpellDuration).
    TC_GAME_API int32 GetCcDurationReductionPct(Unit const* target, uint32 mechanicMask);
    // Milliseconds taken off a mount summon (WorldObject::ModSpellCastTime).
    TC_GAME_API int32 GetMountCastTimeReductionMs(Unit const* caster);
    // Boon of the Outrider also lets mounts be summoned in combat (Spell::CheckCast).
    TC_GAME_API bool AllowsMountingInCombat(Unit const* caster);
    // Percent added to rage gained from dealing and taking damage (Unit::RewardRage).
    TC_GAME_API int32 GetRageGenerationPct(Unit const* unit);
    // Milliseconds sooner `unit` drops out of PvP combat - the clones are
    // players, so that 5 sec timer is the one that ends a Violet Hold fight
    // (PvPCombatReference::RefreshTimer).
    TC_GAME_API uint32 GetCombatDropReductionMs(Unit const* unit);
    constexpr uint8 RESPITE_MAX_SECONDS = 4;

    // Boon of Tempo: the global cooldown `caster` actually gets for a cast
    // whose GCD came out of the normal rules (spellmods, haste clamp) as
    // `gcd` ms. 125 ms per stack, never below TEMPO_FLOOR_MS, never touching
    // a GCD that is already 0 (off-GCD spells) or at the floor. This runs
    // AFTER the haste clamp, so it reaches under the client's 1.0 sec haste
    // floor. The client-tweaks DLL does the identical sum on its side
    // (clientedits/src/gcdtempo.cpp, defaults MsPerStack 125 / MaxMs 500 /
    // FloorMs 500) - change both together, or the client refuses casts the
    // server would take.
    TC_GAME_API int32 ApplyGlobalCooldownReduction(Unit const* caster, int32 gcd);
    constexpr int32 TEMPO_MS_PER_STACK = 125;
    constexpr int32 TEMPO_MAX_MS = 500;
    constexpr int32 TEMPO_FLOOR_MS = 500;

    // Devastation: one stack is 15% (aura 163 holds 15 per stack); 300% does
    // not fit an aura's uint8 stack count at 1% a stack.
    constexpr uint32 DEVASTATION_PCT_PER_STACK = 15;

    // How much one stack reads as on cards and in the deck: Tempo's 125 ms,
    // Devastation's 15%, and 1 for every other boon.
    // Boon of Fortune: each stack anyone in the party holds makes the shop's
    // rare-and-better cards (card tier 3+) this much more likely, in percent
    // (the Shop.FortunePercentPerStack tuning knob, 50 by default).
    TC_GAME_API uint32 GetFortunePercentPerStack();
    // Boon of Safekeeping: shared shop locks per stack the run holds (the
    // Shop.SafekeepingLocks tuning knob, 1 by default).
    TC_GAME_API uint32 GetSafekeepingLocksPerStack();
    // Boon of the Usurer's card and menu text, written from the knobs that pay
    // it, so the words always match the payout.
    TC_GAME_API std::string GetUsurerSummary();

    inline uint32 DisplayPerStack(Boon boon)
    {
        switch (boon)
        {
            case Boon::Tempo:       return uint32(TEMPO_MS_PER_STACK);
            case Boon::Devastation: return DEVASTATION_PCT_PER_STACK;
            case Boon::Fortune:     return GetFortunePercentPerStack();
            case Boon::Safekeeping: return GetSafekeepingLocksPerStack();
            default:                return 1;
        }
    }

    // --- second-batch hooks -------------------------------------------------
    // Ricochet, Reflection and Vampire are aura procs (scripts/Custom). These
    // are the ones the core itself has to call.

    // Unit::DealDamage, when `damage` would kill `victim`: a Phoenix holder
    // spends the boon and the caller clamps the blow to leave 1 health, then
    // calls CompletePhoenixRescue (full health and mana) once the damage has
    // been applied. True when the boon was spent.
    TC_GAME_API bool TryPhoenixRescue(Unit* victim);
    TC_GAME_API void CompletePhoenixRescue(Unit* victim);

    // Boon of the Undying, checked in Unit::DealDamage BEFORE Phoenix: a blow
    // that would kill a holder (or anyone already Undying) is clamped to leave
    // one health; BeginUndying then puts the holder in the Undying state -
    // immune to all damage, hostile effects and healing - for UNDYING_MS, and
    // the run's clock (BattlegroundVHR::UpdateUndying) kills them when it runs
    // out. Phoenix gets its turn at that death. Clearing the wave first ends
    // the state and the party restore puts them at full health. Every lethal
    // blow does this again; it is not spent.
    TC_GAME_API bool TryUndying(Unit* victim);
    TC_GAME_API void BeginUndying(Unit* victim);
    // Unit::DealHeal: healing on someone Undying lands as nothing.
    TC_GAME_API bool BlocksHealing(Unit const* target);
    constexpr uint32 UNDYING_MS = 30000;
    constexpr uint8 PHOENIX_RESTORE_PCT = 100;

    // Unit::DealDamage, on a killing blow: Overkill splashes `overkill` (the
    // damage past the victim's health) onto enemies near the victim.
    TC_GAME_API void OnKillingBlow(Unit* attacker, Unit* victim, uint32 overkill, SpellInfo const* spellProto);
    constexpr float OVERKILL_SPLASH_RADIUS = 15.0f;
    constexpr float RICOCHET_RADIUS = 10.0f;

    // Unit::SetMinion(apply): a Beastmaster owner's blessing goes on the new
    // pet/guardian, at the owner's stack count.
    TC_GAME_API void OnMinionAdded(Unit* owner, Unit* minion);
    // Re-sync the blessing on everything the player controls (after a pick).
    TC_GAME_API void RefreshBeastmaster(Player* player);

    // Wave clones copied from a party member fight with that member's boons,
    // at the same stack counts (PlayerbotVhrWaveDriver; the clone manager
    // copies the spellbook and gear but wipes auras). The run-wide records
    // (Greed, Hoarder, Fellowship), the Menagerie and the Ascension marker are
    // NOT copied - they only mean anything to the battleground's own
    // bookkeeping, which knows nothing about clones.
    TC_GAME_API void CopyBoonsTo(Player const* source, Player* target);

    // Menagerie: `count` random guardians appear beside `owner`, fight with
    // PetAI at the owner's level, and are appended to `out` for the
    // battleground to take down when the wave is over.
    TC_GAME_API void SummonMenagerie(Player* owner, uint8 count, std::vector<ObjectGuid>& out);

    // --- Party boons (2026-11-13) --------------------------------------------

    // Boon of Inheritance: stacks lent to one heir until the wave ends.
    struct InheritedStacks
    {
        ObjectGuid heir;
        uint32 spellId;
        uint8 stacks;
    };

    // `dead` (a party member holding Inheritance) just fell: every living
    // party member gets that player's stacking boons on top of their own, up
    // to each boon's cap, and what was actually added goes in `ledger`.
    TC_GAME_API void PassInheritance(BattlegroundVHR* run, Player const* dead, std::vector<InheritedStacks>& ledger);
    // Takes every lent stack back (the wave is over) and empties `ledger`.
    TC_GAME_API void ReturnInheritance(std::vector<InheritedStacks>& ledger);
    // Takes back only what `heir` was lent - they are leaving or logging out,
    // and must not be saved with someone else's stacks.
    TC_GAME_API void ReturnInheritanceOf(Player* heir, std::vector<InheritedStacks>& ledger);

    // Kinship and Focus Fire: the % more damage `attacker` (a player holding
    // either) deals to `victim`. 0 for everyone else.
    // Boon of Kinship: per OTHER player in the run who holds it too.
    constexpr int32 KINSHIP_PCT_PER_HOLDER = 10;
    constexpr int32 FOCUS_FIRE_PCT = 10;
    constexpr uint32 FOCUS_FIRE_WINDOW_MS = 3000;
    TC_GAME_API int32 GetPartyDamageBonusPct(Unit const* attacker, Unit const* victim);
    // Every hit in a run, for Focus Fire: who (the player behind a pet or a
    // totem) hit what, and when.
    TC_GAME_API void NoteHit(Unit const* attacker, Unit const* victim);

    // Boon of the Herald: the wave just opened.
    TC_GAME_API void SoundHerald(BattlegroundVHR* run);

    // Boon of the Pack Leader is a native party area aura in Spell.dbc. The
    // aura system applies and removes its 15% guard exactly at this radius;
    // there is no refresh clock or short-lived helper buff.
    constexpr float PACK_LEADER_RANGE = 30.0f;

    // --- Spec boons and the Mana Surge rune (2026-11-14) ---------------------

    // A member who casts for a living: every mage, warlock and priest, and a
    // druid, shaman or paladin whose talents are not feral / enhancement /
    // protection / retribution (no talents spent counts as a caster). The
    // Mana Surge rune only drops while one is in the party.
    TC_GAME_API bool IsCasterSpec(Player const* player);

    // Boon of Atonement: heals counted toward the charge, once per wave.
    constexpr uint32 ATONEMENT_HEALS = 5;
    constexpr int32 ATONEMENT_DAMAGE_MULTIPLIER = 10;
    // Played on the healer when the charge goes up, seen and heard by everyone
    // near them: stock SpellVisualKit ids, each carrying its own sound.
    // Avenging Wrath's impact (golden burst at the feet, avengingwrath_impact_base)
    // and Heroism's (flames over the head, Heroism_Cast's drums).
    constexpr uint32 ATONEMENT_ARMED_KITS[] = { 6839, 6897 };
    // Spell::_cast, once the cast is going ahead. Counts a holder's heals
    // (the fifth of the wave puts SPELL_ATONEMENT_EMPOWERED up, once per wave)
    // and, for a damaging spell, spends that charge. True = this cast is the
    // empowered one. `triggered` / `byAura`: a triggered cast only counts when
    // nothing triggered it from an aura and it is a class spell - Holy Shock's
    // and Penance's halves, not procs or the boons' own helper spells.
    TC_GAME_API bool OnSpellCast(Unit* caster, SpellInfo const* spellInfo, bool triggered, bool byAura);

    // Boon of the Gale: GALE_CHANCE_PCT per damaging spell hit to throw the
    // target into the air - half the height of the Volatile Core blast (94314:
    // 18 up, 4 out), so 18 / sqrt(2) up. Spell::TargetInfo::DoDamageAndTriggers.
    constexpr uint32 GALE_CHANCE_PCT = 15;
    constexpr float GALE_SPEED_Z = 12.73f;
    constexpr float GALE_SPEED_XY = 4.0f;
    TC_GAME_API void OnSpellDamageDealt(Unit* caster, Unit* victim, SpellInfo const* spellInfo, bool triggered, bool byAura);
}

#endif // TRINITYCORE_VIOLET_HOLD_BOONS_H
