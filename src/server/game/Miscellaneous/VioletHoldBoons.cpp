/*
 * Violet Hold boons - see VioletHoldBoons.h for the design.
 */

#include "VioletHoldBoons.h"
#include "VioletHoldClassBoons.h"

#include "Battleground.h"
#include "BattlegroundVHR.h"
#include "CellImpl.h"
#include "Chat.h"
#include "Config.h"
#include "Containers.h"
#include "VioletHoldTuning.h"
#include "DatabaseEnv.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "Map.h"
#include "PetAI.h"
#include "TemporarySummon.h"
#include "WorldSession.h"
#include "DBCStores.h"
#include "Errors.h"
#include "GameTime.h"
#include "ObjectAccessor.h"
#include "Item.h"
#include "ItemEnchantmentMgr.h"
#include "ItemTemplate.h"
#include "Log.h"
#include "Mail.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "Random.h"
#include "SpellAuraEffects.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "StringFormat.h"
#include "TournamentMode.h"
#include "World.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <list>

namespace VioletHoldBoons
{
namespace
{
constexpr uint32 ClassBit(uint8 classId) { return 1u << (classId - 1); }

constexpr uint32 MASK_ALL = CLASSMASK_ALL_PLAYABLE;

// Pure casters have no melee to speak of, so the swing-based boons skip them.
constexpr uint32 MASK_MELEE = MASK_ALL & ~(ClassBit(CLASS_PRIEST) | ClassBit(CLASS_MAGE) | ClassBit(CLASS_WARLOCK));
// Flurry's proc only answers melee swings (ProcTypeMask 0x14), so hunters,
// whose crit and haste boons do reach their shots, get nothing from it.
constexpr uint32 MASK_SWING = MASK_MELEE & ~ClassBit(CLASS_HUNTER);
// Classes a disarm actually takes something from: the melee classes but the
// druid (forms, no weapon to lose) and the hunter (fights with the bow).
constexpr uint32 MASK_ARMED = MASK_MELEE & ~(ClassBit(CLASS_DRUID) | ClassBit(CLASS_HUNTER));

// Classes with real spellcasting: cast time, spell crit and doublecast. Hunters
// are out - their shots are ranged-class and scale off ranged haste/crit.
constexpr uint32 MASK_CASTER = ClassBit(CLASS_PALADIN) | ClassBit(CLASS_PRIEST) | ClassBit(CLASS_SHAMAN)
                             | ClassBit(CLASS_MAGE) | ClassBit(CLASS_WARLOCK) | ClassBit(CLASS_DRUID);

constexpr uint32 MASK_MANA   = MASK_CASTER | ClassBit(CLASS_HUNTER);

// Classes with a heal of their own (Boon of Atonement: anyone with a heal may
// take it; it only ROLLS for a healing spec - SuitsSpec).
constexpr uint32 MASK_HEALS  = ClassBit(CLASS_PALADIN) | ClassBit(CLASS_PRIEST) | ClassBit(CLASS_SHAMAN) | ClassBit(CLASS_DRUID);
// Boon of the Gale: the casters, paladins left out (owner, 2026-11-14).
constexpr uint32 MASK_GALE   = MASK_CASTER & ~ClassBit(CLASS_PALADIN);
constexpr uint32 MASK_RAGE   = ClassBit(CLASS_WARRIOR) | ClassBit(CLASS_DRUID);
constexpr uint32 MASK_ENERGY = ClassBit(CLASS_ROGUE) | ClassBit(CLASS_DRUID);

// Beastmaster is reserved for the two dedicated pet classes. Short-lived
// guardians such as Shadowfiend, treants and elementals do not qualify.
constexpr uint32 MASK_PETS   = ClassBit(CLASS_HUNTER) | ClassBit(CLASS_WARLOCK);

// Order matches enum Boon. maxStacks MUST match the spell's StackAmount in
// Spell.dbc - the DBC is what Aura::ModStackAmount clamps against; the value
// here only drives the "cap" readout and the offer filter.
// Weights follow the realm's item-budget scale (helper.sp_EstimateItemLevels:
// a primary-stat point is worth 230, 1% crit 3200, 1% spell crit 2600, a
// resist point 230 per school): the cheaper a pick is in that currency, the
// more often it rolls. So +5% stats sit at 10, +3% crit / damage at 5, the
// run-defining ones (Echoes, Alacrity, Ascension) lower still, the pure fluff
// (Outrider) at 2. Class spells roll at CLASS_SPELL_WEIGHT (2), legendaries at 2.
BoonInfo const kBoons[uint8(Boon::Max)] =
{
    { Boon::Speed,        SPELL_BOON_SPEED,        8, 255, MASK_ALL,    10, "Boon of Swiftness",    "movement speed",                          "%" },
    { Boon::Damage,       SPELL_BOON_DAMAGE,       3, 255, MASK_ALL,      5, "Boon of Might",        "damage done",                             "%" },
    { Boon::DamageTaken,  SPELL_BOON_DAMAGE_TAKEN, 3,  50, MASK_ALL,     8, "Boon of Fortitude",    "less damage taken",                       "%" },
    { Boon::CcDuration,   SPELL_BOON_CC_DURATION, 19,  95, MASK_ALL,     7, "Boon of Resolve",      "shorter crowd control (stuns, roots, snares, fears...) and interrupt lockouts on you", "%" },
    { Boon::ManaCost,     SPELL_BOON_MANA_COST,   10, 100, MASK_MANA,    7, "Boon of Clarity",      "cheaper mana costs",                      "%" },
    { Boon::RageCost,     SPELL_BOON_RAGE_COST,   10,  75, MASK_RAGE,    7, "Boon of Fury",         "cheaper rage costs",                      "%" },
    { Boon::EnergyCost,   SPELL_BOON_ENERGY_COST, 10,  75, MASK_ENERGY,  7, "Boon of Finesse",      "cheaper energy costs",                    "%" },
    { Boon::Stamina,      SPELL_BOON_STAMINA,      5, 255, MASK_ALL,     10, "Boon of Vitality",     "Stamina",                                 "%" },
    { Boon::ExtraAttack,  SPELL_BOON_EXTRA_ATTACK, 3, 100, MASK_SWING,   6, "Boon of Flurry",       "chance for attacks to swing again",       "%" },
    { Boon::Doublecast,   SPELL_BOON_DOUBLECAST,   6, 100, MASK_CASTER,  5, "Boon of Echoes",       "chance for damage/heal spells to double", "%" },
    { Boon::Crit,         SPELL_BOON_CRIT,         3, 100, MASK_MELEE,    5, "Boon of Precision",    "melee and ranged crit",                   "%" },
    { Boon::SpellCrit,    SPELL_BOON_SPELL_CRIT,   3, 100, MASK_CASTER,   5, "Boon of Insight",      "spell crit",                              "%" },
    { Boon::AttackSpeed,  SPELL_BOON_ATTACK_SPEED, 4, 255, MASK_MELEE,    6, "Boon of Haste",        "attack speed",                            "%" },
    { Boon::CastSpeed,    SPELL_BOON_CAST_SPEED,  12, 100, MASK_CASTER,   6, "Boon of Celerity",     "casting speed",                           "%" },
    { Boon::MountSpeed,   SPELL_BOON_MOUNT_SPEED,  1,   1, MASK_ALL,     2, "Boon of the Outrider", "mounts summon instantly, even in combat (unique)", "" },
    { Boon::Cooldown,     SPELL_BOON_COOLDOWN,    10, 100, MASK_ALL,     4, "Boon of Alacrity",     "cooldown reduction",                      "%" },
    { Boon::Resistance,   SPELL_BOON_RESISTANCE,   8, 255, MASK_ALL,      6, "Boon of Warding",      "to all resistances",                      "" },
    { Boon::Level,        SPELL_BOON_LEVEL,        1, 100, MASK_ALL,     3, "Boon of Ascension",    "level, with its talent point (until you leave)", "" },
    { Boon::Strength,     SPELL_BOON_STRENGTH,     5, 255, MASK_ALL,     10, "Boon of Brawn",        "Strength",                                "%" },
    { Boon::Agility,      SPELL_BOON_AGILITY,      5, 255, MASK_ALL,     10, "Boon of Grace",        "Agility",                                 "%" },
    { Boon::Intellect,    SPELL_BOON_INTELLECT,    5, 255, MASK_ALL,     10, "Boon of Wit",          "Intellect",                               "%" },
    { Boon::Spirit,       SPELL_BOON_SPIRIT,       5, 255, MASK_ALL,     10, "Boon of Soul",         "Spirit",                                  "%" },
    { Boon::EnergyRegen,  SPELL_BOON_ENERGY_REGEN, 20, 100, MASK_ENERGY,  7, "Boon of Vigor",        "energy regeneration",                     "%" },
    { Boon::RageGeneration, SPELL_BOON_RAGE_GEN,   20, 100, MASK_RAGE,    7, "Boon of Wrath",        "rage generation",                         "%" },

    // Second batch. The run-wide ones (Greed, Hoarder, Fellowship) count and
    // cap against the RUN, not the taker - see CanTake/GetStacks; their aura on
    // the taker is only the record of who bought them.
    { Boon::Ricochet,     SPELL_BOON_RICOCHET,     8,  50, MASK_ALL,      6, "Boon of Ricochet",     "chance for damage to ricochet to a nearby enemy for half", "%" },
    { Boon::Overkill,     SPELL_BOON_OVERKILL,     1,   1, MASK_ALL,      3, "Boon of Overkill",     "all overkill damage from your killing blows splashes enemies within 15 yd (unique)", "" },
    { Boon::Reflection,   SPELL_BOON_REFLECTION,  12,  50, MASK_ALL,      5, "Boon of Reflection",   "of damage taken reflected",               "%" },
    { Boon::Vampire,      SPELL_BOON_VAMPIRE,      3,  30, MASK_ALL,      4, "Boon of the Vampire",  "of damage dealt returned as health",      "%" },
    { Boon::Phoenix,      SPELL_BOON_PHOENIX,      1,   1, MASK_ALL,      2, "Boon of the Phoenix",  "survive one killing blow at full health and mana (unique)", "" },
    { Boon::Greed,        SPELL_BOON_GREED,        1,   3, MASK_ALL,      3, "Boon of Greed",        "extra option at every broker from now on (run-wide)",    "" },
    { Boon::Hoarder,      SPELL_BOON_HOARDER,      1,   2, MASK_ALL,      2, "Boon of the Hoarder",  "extra broker after every wave from now on (run-wide, up to two)", "" },
    { Boon::Beastmaster,  SPELL_BOON_BEASTMASTER, 20, 100, MASK_PETS,     5, "Boon of the Beastmaster", "pet and guardian damage and health",  "%" },
    { Boon::Menagerie,    SPELL_BOON_MENAGERIE,    1,   20, MASK_ALL,     4, "Boon of the Menagerie", "random guardian fights beside you each wave", "" },
    { Boon::Fellowship,   SPELL_BOON_FELLOWSHIP,   1,   3, MASK_ALL,      3, "Boon of Fellowship",   "a random champion joins your side for the rest of the run (run-wide)", "" },
    { Boon::Respite,      SPELL_BOON_RESPITE,      1,   4, MASK_ALL,      5, "Boon of Respite",      "sooner out of combat",                    "s" },

    // Third batch. Resilience, Protector and Weaponmaster are plain auras the
    // engine already applies (197 crit taken, 101 armor %, 232 disarm
    // duration); the other four are procs in scripts/Custom/violet_hold_boons.cpp.
    // Weaponmaster covers what Resolve leaves out on purpose: disarms.
    { Boon::Resilience,   SPELL_BOON_RESILIENCE,   6,  45, MASK_ALL,      7, "Boon of Resilience",   "less chance to be critically hit",        "%" },
    { Boon::Divinity,     SPELL_BOON_DIVINITY,     5,  25, MASK_ALL,      5, "Boon of Divinity",     "of your damage and healing builds a shield (up to 25% of your health)", "%" },
    { Boon::Clearcasting, SPELL_BOON_CLEARCASTING, 5,  40, MASK_ALL,      5, "Boon of Clearcasting", "chance on damage or healing that your next spell or ability costs nothing", "%" },
    { Boon::Viper,        SPELL_BOON_VIPER,        5,  25, MASK_MANA,     6, "Boon of the Viper",    "of damage dealt returned to you as mana", "%" },
    { Boon::Protector,    SPELL_BOON_PROTECTOR,   10, 100, MASK_ALL,      8, "Boon of the Protector", "armor",                                  "%" },
    { Boon::Weaponmaster, SPELL_BOON_WEAPONMASTER, 10, 90, MASK_ARMED,    4, "Boon of the Weaponmaster", "shorter disarms on you",              "%" },
    { Boon::Aggression,   SPELL_BOON_AGGRESSION,   5,  50, MASK_ALL,      6, "Boon of Aggression",   "less healing received by whatever you hit (10 sec)", "%" },
    { Boon::Healthstone,  SPELL_BOON_HEALTHSTONE,  1,   1, MASK_ALL,      4, "Boon of the Healthstone", "never used up, lasts the run (unique)", "" },

    // Run-wide like Hoarder, counted against the run (RunHeld).
    { Boon::Abundance,    SPELL_BOON_ABUNDANCE,    1,   3, MASK_ALL,      3, "Boon of Abundance",    "extra rune after every wave from now on (run-wide)", "" },
    // The rarest roll in the pool, and only ever offered to a party of two
    // or more (CanTake).
    { Boon::Communion,    SPELL_BOON_COMMUNION,    1,   1, MASK_ALL,      1, "Boon of Communion",    "every rune you take is given to your whole party too (unique)", "" },
    // Rarer still (weight 0 = VERY_RARE_ROLL_QUARTERS, a quarter of
    // Communion's odds), and only one member of a run may ever take it.
    { Boon::Multitudes,   SPELL_BOON_MULTITUDES,   1,   1, MASK_ALL,      0, "Boon of Multitudes",   "every killing blow you land calls a copy of you at 25% strength for the rest of the wave (one per run)", "" },
    // One stack is 125 ms. CardLine, SendDeck and DescribeOffer convert the
    // stored stack count to milliseconds for display.
    { Boon::Tempo,        SPELL_BOON_TEMPO,        1,   4, MASK_ALL,      4, "Boon of Tempo",        "off your global cooldown (never below 0.5 sec)", " ms" },
    // Communion's shape: unique, and only offered to a party of two or more
    // (CanTake) - with nobody else in the run it would never do anything.
    { Boon::Deliverance,  SPELL_BOON_DELIVERANCE,  1,   1, MASK_ALL,      2, "Boon of Deliverance",  "your critical strikes free a random ally from all crowd control and give them 50% speed for 3 sec (once every 3 sec, unique)", "" },
    // Four more party boons, all offered only to a party of two or more
    // (CanTake). Herald and the Pack Leader are one per run (IsRunUnique).
    { Boon::Inheritance,  SPELL_BOON_INHERITANCE,  1,   1, MASK_ALL,      3, "Boon of Inheritance",  "when you die, your stacking boons pass to the living party until the wave ends (unique)", "" },
    { Boon::Kinship,      SPELL_BOON_KINSHIP,      1,   1, MASK_ALL,      3, "Boon of Kinship",      "+10% damage for every other player with a Boon of Kinship (unique)", "" },
    { Boon::FocusFire,    SPELL_BOON_FOCUS_FIRE,   1,   1, MASK_ALL,      4, "Boon of Focus Fire",   "+10% damage to a target an ally hit in the last 3 sec (unique)", "" },
    { Boon::Herald,       SPELL_BOON_HERALD,       1,   1, MASK_ALL,      2, "Boon of the Herald",   "as each wave opens, your whole party gets 30% haste and 100% movement speed for 10 sec (one per run)", "" },
    { Boon::PackLeader,   SPELL_BOON_PACK_LEADER,  1,   1, MASK_ALL,      2, "Boon of the Pack Leader", "allies within 30 yd of you take 15% less damage (one per run)", "" },
    // Phoenix's weight; one per run (IsRunUnique). TryUndying, before Phoenix.
    { Boon::Undying,      SPELL_BOON_UNDYING,      1,   1, MASK_ALL,      2, "Boon of the Undying",  "a blow that would kill you leaves you immune to all damage, effects and healing for 30 sec instead - then you die, unless the wave falls first (one per run)", "" },

    // The artifact tier: unique (one stack), offered to that
    // class only. Weight is unused - every artifact rolls at
    // ARTIFACT_ROLL_QUARTERS (GetOfferWeight). Spell ids run in table order
    // from SPELL_BOON_CLASS_FIRST.
    { Boon::Juggernaut,    94340, 1, 1, ClassBit(CLASS_WARRIOR), 0, "Boon of the Juggernaut",    "Charge and Intercept stun every enemy within 8 yd of your target", "" },
    { Boon::Relentless,    94341, 1, 1, ClassBit(CLASS_WARRIOR), 0, "Boon of the Relentless",    "Overpower and Revenge are always usable - no dodge, block or parry needed", "" },
    { Boon::Warlord,       94342, 1, 1, ClassBit(CLASS_WARRIOR), 0, "Boon of the Warlord",       "Shield Wall, Recklessness and Retaliation no longer share a cooldown", "" },
    { Boon::Sealkeeper,    94343, 1, 1, ClassBit(CLASS_PALADIN), 0, "Boon of the Sealkeeper",    "every seal can be up at once and Judgement judges all of them; your seals cost no mana, have 0.5 sec less global cooldown and last twice as long", "" },
    { Boon::RadiantHost,   94344, 1, 1, ClassBit(CLASS_PALADIN), 0, "Boon of the Radiant Host",  "all of your Auras can be active at once", "" },
    { Boon::JudgementDay,  94345, 1, 1, ClassBit(CLASS_PALADIN), 0, "Boon of Judgement Day",     "Judgement also strikes every enemy within 25 yd of your target and does not consume your seals", "" },
    { Boon::PointBlank,    94346, 1, 1, ClassBit(CLASS_HUNTER),  0, "Boon of Point Blank",       "no dead zone; Auto Shot keeps firing while moving, and Aimed Shot and Multi-Shot can be cast while moving", "" },
    { Boon::Trapper,       94347, 1, 1, ClassBit(CLASS_HUNTER),  0, "Boon of the Trapper",       "your traps no longer share a cooldown and can be laid in combat, you can have one of each trap down, and Freezing Trap no longer breaks on damage", "" },
    { Boon::Barrage,       94348, 1, 1, ClassBit(CLASS_HUNTER),  0, "Boon of the Barrage",       "Multi-Shot hits every non-crowd-controlled target within range of you, regardless of where you aim", "" },
    { Boon::Assassin,      94349, 1, 1, ClassBit(CLASS_ROGUE),   0, "Boon of the Assassin",      "Backstab works from the front and is never dodged, parried or blocked; Sinister Strike also hits a second enemy; Hemorrhage gives 1 extra combo point", "" },
    { Boon::Unseen,        94350, 1, 1, ClassBit(CLASS_ROGUE),   0, "Boon of the Unseen",        "damage and hostile effects no longer break your Stealth", "" },
    { Boon::Crippler,      94351, 1, 1, ClassBit(CLASS_ROGUE),   0, "Boon of the Crippler",      "Kidney Shot lasts three times as long", "" },
    { Boon::Dread,         94352, 1, 1, ClassBit(CLASS_PRIEST),  0, "Boon of Dread",             "your Psychic Scream is undispellable, ignores diminishing returns, and no longer breaks from damage", "" },
    { Boon::ShatteredWard, 94353, 1, 1, ClassBit(CLASS_PRIEST),  0, "Boon of the Shattered Ward", "your Power Word: Shield explodes when it breaks or expires, dealing what it absorbed to enemies within 10 yd", "" },
    { Boon::Agony,         94354, 1, 1, ClassBit(CLASS_PRIEST),  0, "Boon of Agony",             "Shadow Word: Pain deals all of its damage at once, on an 8 sec cooldown", "" },
    { Boon::Frostwalker,   94355, 1, 1, ClassBit(CLASS_MAGE),    0, "Boon of the Frostwalker",   "Blink casts Frost Nova where you leave and where you land", "" },
    { Boon::Spellbreaker,  94356, 1, 1, ClassBit(CLASS_MAGE),    0, "Boon of the Spellbreaker",  "a successful Counterspell clears every spell school lockout on you and your allies, then locks every enemy out of the interrupted school", "" },
    { Boon::Transmutation, 94357, 1, 1, ClassBit(CLASS_MAGE),    0, "Boon of Transmutation",     "Polymorph is instant, and you can polymorph up to 3 targets at once", "" },
    { Boon::Contagion,     94358, 1, 1, ClassBit(CLASS_WARLOCK), 0, "Boon of Contagion",         "when a target dies, your damage over time effects on it jump to the nearest enemy", "" },
    { Boon::Indelible,     94359, 1, 1, ClassBit(CLASS_WARLOCK), 0, "Boon of the Indelible",     "your harmful effects cannot be dispelled", "" },
    { Boon::EternalPact,   94360, 1, 1, ClassBit(CLASS_WARLOCK), 0, "Boon of the Eternal Pact",  "your demon comes back at once when it dies - no cast, no Soul Shard (once every 20 sec)", "" },
    { Boon::Untamed,       94361, 1, 1, ClassBit(CLASS_DRUID),   0, "Boon of the Untamed",       "you can shapeshift while stunned or feared, and the shift breaks it", "" },
    { Boon::Wellspring,    94362, 1, 1, ClassBit(CLASS_DRUID),   0, "Boon of the Wellspring",    "falling below 50% mana gives you and your party a 5 sec Innervate (once per wave)", "" },
    { Boon::Serenity,      94363, 1, 1, ClassBit(CLASS_DRUID),   0, "Boon of Serenity",          "Tranquility costs no mana and heals its full amount at once, with no channel", "" },
    { Boon::Stormcaller,   94364, 1, 1, ClassBit(CLASS_SHAMAN),  0, "Boon of the Stormcaller",   "Purge steals every magic buff on the target", "" },
    { Boon::TotemLord,     94365, 1, 1, ClassBit(CLASS_SHAMAN),  0, "Boon of the Totem Lord",    "your totems slowly follow you, never expire and no longer share a slot by element", "" },
    { Boon::Ancestors,     94366, 1, 1, ClassBit(CLASS_SHAMAN),  0, "Boon of the Ancestors",     "once per wave a killing blow Reincarnates you on the spot instead (no cooldown, no Ankh; Improved Reincarnation adds to it)", "" },

    // By spec, not class (SuitsSpec): Atonement only rolls while a healing
    // spec is in the party, though anyone with a heal may take it; the Gale
    // rolls for a caster spec. Both unique.
    { Boon::Atonement,     SPELL_BOON_ATONEMENT, 1, 1, MASK_HEALS, 3, "Boon of Atonement",  "once per wave, your fifth heal makes your next damaging spell deal 10 times damage - it cannot miss or be resisted (unique)", "" },
    { Boon::Gale,          SPELL_BOON_GALE,      1, 1, MASK_GALE,  4, "Boon of the Gale",   "your damaging spells have a 15% chance to knock the target into the air (unique)", "" },

    // The second artifact block: a fourth class boon per class.
    { Boon::FieldMedic,    SPELL_BOON_FIELD_MEDIC, 1, 1, ClassBit(CLASS_HUNTER), 0, "Boon of the Field Medic", "your shots, Auto Shot included, can target allies and heal them for what they would have hit for", "" },
    { Boon::Slipstream,    SPELL_BOON_SLIPSTREAM,  1, 1, ClassBit(CLASS_MAGE),   0, "Boon of the Slipstream",  "Blink takes every ally within 15 yd with you, and frees them from all crowd control", "" },
    { Boon::SecondComing,  SPELL_BOON_SECOND_COMING, 1, 1, ClassBit(CLASS_PRIEST), 0, "Boon of the Second Coming", "once per wave, Resurrection is instant, can be cast in combat and brings the ally back at full health", "" },
    { Boon::Aegis,         SPELL_BOON_AEGIS,        1, 1, ClassBit(CLASS_PALADIN), 0, "Boon of the Aegis",        "Divine Shield also shields every ally within 20 yd from all damage and effects for 4 sec", "" },
    { Boon::Vengeance,     SPELL_BOON_VENGEANCE,    1, 1, ClassBit(CLASS_WARRIOR), 0, "Boon of Vengeance",        "when an ally dies, you go berserk for 12 sec: +50% damage, immune to crowd control, and every kill heals you for 10%", "" },
    { Boon::BodyDouble,    SPELL_BOON_BODY_DOUBLE,  1, 1, ClassBit(CLASS_ROGUE),   0, "Boon of the Body Double",  "when an ally within 30 yd drops below 25% health, you swap places with them and gain Evasion; they are stealthed and immune to all damage and effects for 6 sec (once every 30 sec)", "" },
    { Boon::Plaguebearer,  SPELL_BOON_PLAGUEBEARER, 1, 1, ClassBit(CLASS_WARLOCK), 0, "Boon of the Plaguebearer", "every 3 sec one harmful effect on an ally within 20 yd jumps onto you; +10% damage for every harmful effect you carry", "" },
    { Boon::Wildcaller,    SPELL_BOON_WILDCALLER,   1, 1, ClassBit(CLASS_DRUID),   0, "Boon of the Wildcaller",   "shifting forms rallies your party for 8 sec: Cat +15% damage, Bear 15% less damage taken, caster form 25% cheaper mana costs, Moonkin turns them into moonkins whose spells have a 50% chance to cast twice", "" },
    { Boon::SpiritLink,    SPELL_BOON_SPIRIT_LINK,  1, 1, ClassBit(CLASS_PRIEST),  0, "Boon of the Spirit Link",  "every 2 sec the health of you and your allies within 20 yd is evened out", "" },
    { Boon::Windlord,      SPELL_BOON_WINDLORD,     1, 1, ClassBit(CLASS_SHAMAN),  0, "Boon of the Windlord",     "Windfury Weapon and Windfury Totem have a 50% chance to proc", "" },

    { Boon::Overflow,      SPELL_BOON_OVERFLOW,       1, 1, MASK_HEALS,             3, "Boon of Overflow",       "100% of your overhealing jumps to the lowest-health ally within 40 yd (unique)", "" },
    { Boon::SecondOpinion, SPELL_BOON_SECOND_OPINION, 1, 1, MASK_ALL,               3, "Boon of Second Opinion", "three times this run, the party may reroll a broker's whole hand (run-wide, unique)", "" },
    { Boon::Crucible,      SPELL_BOON_CRUCIBLE,       1, 1, MASK_ALL,               1, "Boon of the Crucible",   "a deathless wave calls an extra broker for the next wave who offers only common boons (run-wide, unique)", "" },
    { Boon::PrimalEcho,    SPELL_BOON_PRIMAL_ECHO,    1, 1, ClassBit(CLASS_DRUID),  0, "Boon of the Primal Echo", "shifting leaves the form you left beside you for 12 sec, fighting or healing in your place", "" },

    { Boon::UnendingVolley, SPELL_BOON_UNENDING_VOLLEY, 1, 1, ClassBit(CLASS_HUNTER),  0, "Boon of the Unending Volley", "Volley never ends; you may act after placing it, and recasting Volley moves it", "" },
    { Boon::WarBanner,      SPELL_BOON_WAR_BANNER,      1, 1, ClassBit(CLASS_WARRIOR), 0, "Boon of the War Banner",      "Battle Shout plants a permanent banner; you and your allies within 30 yd deal 10% more damage and take 10% less, and recasting moves it", "" },
    { Boon::AspectSavant,   SPELL_BOON_ASPECT_SAVANT,   1, 1, ClassBit(CLASS_HUNTER),  0, "Boon of the Aspect Savant",   "all of your Aspects can be active at once, and Cheetah and Pack no longer daze", "" },
    { Boon::MirrorImage,    SPELL_BOON_MIRROR_IMAGE,    1, 1, ClassBit(CLASS_MAGE),    0, "Boon of the Mirror Image",    "once every 5 sec, canceling a cast spawns a copy of you that finishes the cast", "" },
    { Boon::ManaConduit,    SPELL_BOON_MANA_CONDUIT,    1, 1, ClassBit(CLASS_MAGE),    0, "Boon of the Mana Conduit",    "each Evocation tick restores 5% of every nearby ally's maximum primary resource, including rage and energy", "" },
    { Boon::Curseweaver,    SPELL_BOON_CURSEWEAVER,     1, 1, ClassBit(CLASS_WARLOCK), 0, "Boon of the Curseweaver",     "all Curses can coexist; casting one Curse applies every Curse you know", "" },
    { Boon::PatientGrowth,  SPELL_BOON_PATIENT_GROWTH,  1, 1, ClassBit(CLASS_DRUID),   0, "Boon of Patient Growth",      "Rejuvenation and Regrowth become stacking heals that last 2 min and only tick while their target is injured; recasting adds more", "" },
    { Boon::Cleanse,        SPELL_BOON_CLEANSE,         1, 1, ClassBit(CLASS_PALADIN), 0, "Boon of Cleanse",             "every 6 sec, automatically remove one Cleanse-eligible harmful effect from an ally, without range or line of sight", "" },
    { Boon::LightningRod,   SPELL_BOON_LIGHTNING_ROD,   1, 1, ClassBit(CLASS_SHAMAN),  0, "Boon of the Lightning Rod",   "every totem draws a Lightning Bolt from you every 10 sec, striking every enemy in its path", "" },

    // The fourth artifact block (2026-11-18), spells 94415-94426 in this order.
    { Boon::Unstoppable,    SPELL_BOON_UNSTOPPABLE,     1, 1, ClassBit(CLASS_WARRIOR), 0, "Boon of the Unstoppable",  "Heroic Strike makes you immune to crowd control for 30 sec", "" },
    { Boon::Cyclone,        SPELL_BOON_CYCLONE,         1, 1, ClassBit(CLASS_WARRIOR), 0, "Boon of the Cyclone",      "Whirlwind's range is doubled", "" },
    { Boon::Unburdened,     SPELL_BOON_UNBURDENED,      1, 1, ClassBit(CLASS_PALADIN), 0, "Boon of the Unburdened",   "you are never affected by Forbearance and never apply it, and Lay on Hands completely restores your mana", "" },
    { Boon::SwiftLight,     SPELL_BOON_SWIFT_LIGHT,     1, 1, ClassBit(CLASS_PALADIN), 0, "Boon of Swift Light",      "Flash of Light is instant and has its own global cooldown", "" },
    { Boon::Sacrifice,      SPELL_BOON_SACRIFICE,       1, 1, ClassBit(CLASS_PALADIN), 0, "Boon of Sacrifice",        "your Hand of Sacrifice cannot be dispelled and lasts 3 min", "" },
    { Boon::Alpha,          SPELL_BOON_ALPHA,           1, 1, ClassBit(CLASS_HUNTER),  0, "Boon of the Alpha",        "your pet moves 500% faster, deals 50% more damage and cannot be crowd controlled", "" },
    { Boon::Butcher,        SPELL_BOON_BUTCHER,         1, 1, ClassBit(CLASS_ROGUE),   0, "Boon of the Butcher",      "your finishing moves spend at most 2 combo points, however many you have", "" },
    { Boon::LongReach,      SPELL_BOON_LONG_REACH,      1, 1, ClassBit(CLASS_ROGUE),   0, "Boon of the Long Reach",   "your melee attacks and melee abilities reach 10 yd farther", "" },
    { Boon::Diversion,      SPELL_BOON_DIVERSION,       1, 1, ClassBit(CLASS_ROGUE),   0, "Boon of Diversion",        "Distract stuns every enemy in its area for 6 sec", "" },
    { Boon::Shadowstalker,  SPELL_BOON_SHADOWSTALKER,   1, 1, ClassBit(CLASS_ROGUE),   0, "Boon of the Shadowstalker", "any killing blow puts you back in Stealth and makes you immune to all damage and effects for 3 sec", "" },
    { Boon::Domination,     SPELL_BOON_DOMINATION,      1, 1, ClassBit(CLASS_PRIEST),  0, "Boon of Domination",       "Mind Control makes the victim fight for you on its own for 10 sec while you act freely; its cast is 50% faster and it has a 10 sec cooldown", "" },
    { Boon::PrimalReserves, SPELL_BOON_PRIMAL_RESERVES, 1, 1, ClassBit(CLASS_DRUID),   0, "Boon of Primal Reserves",  "your maximum mana, rage and energy are doubled", "" },

    // The fifth artifact block (2026-11-18, later), spells 94432-94438 in this order.
    { Boon::WrathOfTheLight, SPELL_BOON_WRATH_OF_THE_LIGHT, 1, 1, ClassBit(CLASS_PALADIN), 0, "Boon of the Wrath of the Light", "Hammer of Wrath is usable at any health, and a kill resets its cooldown", "" },
    { Boon::GuardianBeast,  SPELL_BOON_GUARDIAN_BEAST,  1, 1, ClassBit(CLASS_HUNTER),  0, "Boon of the Guardian Beast", "when a hit brings a party member below 50% health, your pet teleports to the attacker and taunts it", "" },
    { Boon::MarkedPrey,     SPELL_BOON_MARKED_PREY,     1, 1, ClassBit(CLASS_HUNTER),  0, "Boon of Marked Prey",      "allies deal 20% more damage to your Hunter's Mark target, and the mark jumps to the nearest enemy when its target dies", "" },
    { Boon::SmokeBomb,      SPELL_BOON_SMOKE_BOMB,      1, 1, ClassBit(CLASS_ROGUE),   0, "Boon of the Smoke Bomb",   "Vanish also stealths every ally and makes them immune to everything for 3 sec", "" },
    { Boon::HolyPyre,       SPELL_BOON_HOLY_PYRE,       1, 1, ClassBit(CLASS_PRIEST),  0, "Boon of the Holy Pyre",    "Holy Fire is instant, usable in Shadowform, and its burn spreads to every enemy within 8 yd of the target", "" },
    { Boon::BottomlessPact, SPELL_BOON_BOTTOMLESS_PACT, 1, 1, ClassBit(CLASS_WARLOCK), 0, "Boon of the Bottomless Pact", "Life Tap costs no health", "" },
    { Boon::SiphonSoul,     SPELL_BOON_SIPHON_SOUL,     1, 1, ClassBit(CLASS_WARLOCK), 0, "Boon of the Siphon Soul",  "Drain Life heals your most injured ally instead of you, for twice as much", "" },

    { Boon::Commander,      SPELL_BOON_COMMANDER,       1, 1, ClassBit(CLASS_WARRIOR), 0, "Boon of the Commander",    "your stance rallies allies within 30 yd: Battle Stance +10% critical strike chance with attacks and spells, Defensive Stance 10% less damage taken, Berserker Stance +10% attack and casting speed", "" },

    // The seventh block, spells 94445-94451 in this order.
    { Boon::BloodPact,      SPELL_BOON_BLOOD_PACT,      1, 1, ClassBit(CLASS_WARRIOR), 0, "Boon of the Blood Pact",   "Bloodrage also gives every ally within 30 yd 20% of their maximum mana, rage or energy", "" },
    { Boon::BladeDance,     SPELL_BOON_BLADE_DANCE,     1, 1, ClassBit(CLASS_ROGUE),   0, "Boon of the Blade Dance",  "Slice and Dice also gives every ally within 30 yd its attack speed, plus 20% faster casting", "" },
    { Boon::InnerFlame,     SPELL_BOON_INNER_FLAME,     1, 1, ClassBit(CLASS_PRIEST),  0, "Boon of the Inner Flame",  "Inner Fire never runs out of charges, and its armor is tripled", "" },
    { Boon::IceFortress,    SPELL_BOON_ICE_FORTRESS,    1, 1, ClassBit(CLASS_MAGE),    0, "Boon of the Ice Fortress", "while Ice Armor is up, enemies who hit you in melee are frozen solid for 3 sec (once per 10 sec each)", "" },
    { Boon::SoulSwap,       SPELL_BOON_SOUL_SWAP,       1, 1, ClassBit(CLASS_WARLOCK), 0, "Boon of the Soul Swap",    "Death Coil swaps your health percentage with the target's", "" },
    { Boon::SoulBond,       SPELL_BOON_SOUL_BOND,       1, 1, ClassBit(CLASS_WARLOCK), 0, "Boon of the Soul Bond",    "when an ally within 30 yd would take a killing blow, your demon takes it instead and dies", "" },
    { Boon::WildKinship,    SPELL_BOON_WILD_KINSHIP,    1, 1, ClassBit(CLASS_DRUID),   0, "Boon of Wild Kinship",     "you and allies wearing your Mark of the Wild heal 1% of their maximum health every 2 sec, and your Mark of the Wild cannot be dispelled", "" },

    // The eighth block, spells 94454-94456 in this order.
    { Boon::InnerLight,     SPELL_BOON_INNER_LIGHT,     1, 1, ClassBit(CLASS_PRIEST),  0, "Boon of the Inner Light",  "Inner Fire can be cast on an ally: cast it with a friendly player targeted and it goes to them", "" },
    { Boon::ElementalWard,  SPELL_BOON_ELEMENTAL_WARD,  1, 1, ClassBit(CLASS_MAGE),    0, "Boon of the Elemental Ward", "Fire Ward and Frost Ward absorb every school and five times as much", "" },
    { Boon::EndlessCycle,   SPELL_BOON_ENDLESS_CYCLE,   1, 1, ClassBit(CLASS_DRUID),   0, "Boon of the Endless Cycle", "Rip and Moonfire's burn never end, and none of your effects can be dispelled", "" },

    // The ninth block, spells 94457-94459 in this order.
    { Boon::WoolenPrison,   SPELL_BOON_WOOLEN_PRISON,   1, 1, ClassBit(CLASS_MAGE),    0, "Boon of the Woolen Prison", "Polymorph no longer breaks from damage and no longer regenerates the target's health", "" },
    { Boon::StormCleave,    SPELL_BOON_STORM_CLEAVE,    1, 1, ClassBit(CLASS_SHAMAN),  0, "Boon of the Storm Cleave", "Windfury Weapon's extra attacks also hit every enemy within 10 yd of the target", "" },
    { Boon::SuperchargedShield, SPELL_BOON_SUPERCHARGED_SHIELD, 1, 1, ClassBit(CLASS_SHAMAN), 0, "Boon of the Supercharged Shield", "Lightning Shield's orbs deal five times as much damage, and it can be cast on an ally: cast it with a friendly player targeted and it goes to them", "" },

    // One stack is 15% (DisplayPerStack): a pick adds 15%, up to 300% at 20
    // stacks. grantStacks 1 keeps the stacking grant multiplier off it.
    { Boon::Devastation,  SPELL_BOON_DEVASTATION,  1,  20, MASK_ALL,      5, "Boon of Devastation",  "critical strike damage",                  "%" },

    // The tenth artifact block, spells 94461-94462 in this order.
    { Boon::SpellMirror,  SPELL_BOON_SPELL_MIRROR, 1, 1, ClassBit(CLASS_SHAMAN), 0, "Boon of the Spell Mirror", "Grounding Totem reflects the spell it catches back at whoever cast it, and that kills the totem; its cooldown resets whenever it dies", "" },
    { Boon::GuardianFlame, SPELL_BOON_GUARDIAN_FLAME, 1, 1, ClassBit(CLASS_SHAMAN), 0, "Boon of the Guardian Flame", "every Searing Totem hit permanently lowers the target's damage by 5%, stacking up to 75%", "" },
    // Shop boons: only in a shop run (IsShopOnlyBoon). Their grants are exempt
    // from the stacking multiplier: one stack is one shard, slot or reroll.
    { Boon::Gambler,     SPELL_BOON_GAMBLER,     1, 3, MASK_ALL, 3, "Boon of the Gambler", "free shop reroll every wave", "" },
    { Boon::Safekeeping, SPELL_BOON_SAFEKEEPING, 1, 3, MASK_ALL, 4, "Boon of Safekeeping", "lock in the shop, for the whole party: a locked card never rerolls, and still gets cheaper", "" },
    { Boon::Tithes,      SPELL_BOON_TITHES,      2, 6, MASK_ALL, 4, "Boon of Tithes",      "shards for every cleared wave", "" },
    { Boon::Bazaar,      SPELL_BOON_BAZAAR,      1, 3, MASK_ALL, 3, "Boon of the Bazaar",  "card in the shop, for the whole party", "" },
    // Its text carries the live rate: GetUsurerSummary.
    { Boon::Usurer,      SPELL_BOON_USURER,      1, 1, MASK_ALL, 2, "Boon of the Usurer",  "interest on your shards every cleared wave", "" },
    { Boon::Bounties,    SPELL_BOON_BOUNTIES,    1, 3, MASK_ALL, 3, "Boon of Bounties",    "shard for every killing blow", "" },
    { Boon::Haggler,     SPELL_BOON_HAGGLER,     1, 2, MASK_ALL, 4, "Boon of the Haggler", "shard off every price in the shop (never below 1)", "" },
    // One stack reads as FORTUNE_PCT_PER_STACK% (DisplayPerStack).
    { Boon::Fortune,     SPELL_BOON_FORTUNE,     1, 3, MASK_ALL, 4, "Boon of Fortune",     "chance of rare and better cards in the shop, for the whole party", "%" }
};

static_assert(uint8(Boon::Fortune) - uint8(Boon::Gambler) == SPELL_BOON_SHOP_LAST - SPELL_BOON_SHOP_FIRST,
    "the shop boons and their spell block must be the same length");

// Boon of the Healthstone hands out one of these: the warlock's improved
// (2/2) stone of each rank, cloned as item_template 160808-160812 with no
// charges (never used up), soulbound, unique and limited to Map 1608 - the
// same run-only shape as the legendaries. Ordered by level; the best one the
// picker's level can use is the one granted.
struct RunHealthstone
{
    uint32 itemEntry;
    uint8 requiredLevel;   // the stock rank's RequiredLevel; the item row says the same
};

RunHealthstone const kRunHealthstones[] =
{
    { 160808,  1 },   // Everlasting Minor Healthstone   (19005)
    { 160809, 12 },   // Everlasting Lesser Healthstone  (19007)
    { 160810, 24 },   // Everlasting Healthstone         (19009)
    { 160811, 36 },   // Everlasting Greater Healthstone (19011)
    { 160812, 48 }    // Everlasting Major Healthstone   (19013)
};

// The broker's healthstone the character carries, if any. GetItemByEntry looks
// through the bags and what is worn, not the bank - there is no banker inside
// the Hold, and outside it the item's Map limit deletes the stone at login.
Item* GetRunHealthstone(Player const* player)
{
    for (RunHealthstone const& stone : kRunHealthstones)
        if (Item* item = player->GetItemByEntry(stone.itemEntry))
            return item;
    return nullptr;
}

// Three per class. spellId is the FIRST rank where a chain exists
// (Shadowfury 30283 -> r2 30413 at 60; Water Shield 52127 -> r6 52138 at 60;
// Penance 47540 is r1 at 60 already) or the single spell. Utility spells that
// only appear past 60 (Master's Call 75, Cloak of Shadows 66, Shadowfiend 66,
// Mass Dispel 70, Demonic Circle 80) have no level-scaled numbers and are
// taught as they are - ResolveRank falls back to the first rank. Lava Burst,
// Nourish and Spell Reflection DO scale (or, for Spell Reflection, no longer
// exist as an active here), so they got level-60 editions.
//
// The hunter's second pick is Backflip (90263), not Disengage. 781 is the
// CLASSIC Disengage here - a threat drop every hunter already has at 20 - so
// offering it taught nobody anything; 90263 is the WotLK leap on its own id.
ClassSpellInfo const kClassSpells[CLASS_SPELL_COUNT] =
{
    { CLASS_HUNTER,  34490, 0,     0,     "Silencing Shot" },
    { CLASS_HUNTER,  SPELL_BACKFLIP, 0, 0, "Backflip" },
    { CLASS_HUNTER,  53271, 0,     0,     "Master's Call" },

    { CLASS_MAGE,    SPELL_FIREWALL, 0, 0, "Firewall" },
    { CLASS_MAGE,    31687, 0,     0,     "Summon Water Elemental" },
    { CLASS_MAGE,    31589, 0,     0,     "Slow" },

    { CLASS_ROGUE,   51690, 0,     0,     "Killing Spree" },
    { CLASS_ROGUE,   31224, 0,     0,     "Cloak of Shadows" },
    { CLASS_ROGUE,   51713, 0,     0,     "Shadow Dance" },

    { CLASS_DRUID,   SPELL_L60_NOURISH, 0, 50464, "Nourish" },
    { CLASS_DRUID,   33831, 0,     0,     "Force of Nature" },
    { CLASS_DRUID,   50334, 0,     0,     "Berserk" },

    { CLASS_PALADIN, 53385, 0,     0,     "Divine Storm" },
    { CLASS_PALADIN, 53595, 0,     0,     "Hammer of the Righteous" },
    { CLASS_PALADIN, 53563, 0,     0,     "Beacon of Light" },

    { CLASS_PRIEST,  34433, 0,     0,     "Shadowfiend" },
    { CLASS_PRIEST,  47540, 0,     0,     "Penance" },
    { CLASS_PRIEST,  32375, 0,     0,     "Mass Dispel" },

    { CLASS_SHAMAN,  51533, 0,     0,     "Feral Spirit" },
    { CLASS_SHAMAN,  SPELL_L60_LAVA_BURST, 0, 51505, "Lava Burst" },
    { CLASS_SHAMAN,  52127, 0,     0,     "Water Shield" },

    { CLASS_WARLOCK, 48018, 48020, 0,     "Demonic Circle" },
    { CLASS_WARLOCK, 30283, 0,     0,     "Shadowfury" },
    { CLASS_WARLOCK, 30146, 0,     0,     "Summon Felguard" },

    { CLASS_WARRIOR, 46924, 0,     0,     "Bladestorm" },
    { CLASS_WARRIOR, SPELL_L60_SPELL_REFLECTION, 0, 0, "Spell Reflection" },
    { CLASS_WARRIOR, 60970, 0,     0,     "Heroic Fury" }
};

// Each legendary comes with its archetype's best classic weapon or shield
// enchant on it, the way the melee pair always came with Crusader.
constexpr uint32 ENCHANT_CRUSADER         = 1900;
constexpr uint32 ENCHANT_SPELL_DAMAGE_30  = 2504;
constexpr uint32 ENCHANT_HEALING_55       = 2505;
constexpr uint32 ENCHANT_SCOPE_HIT_3      = 2523;   // Biznicks 247x128 Accurascope
constexpr uint32 ENCHANT_SHIELD_STAMINA_7 = 929;
// Crusader's chance is computed off the weapon's own speed (3.0 on the feral
// staff), so a cat swinging every second would proc it three times as often.
constexpr uint32 ENCHANT_AGILITY_25       = 2646;

// Classes that both cast for damage and can wield a dagger or a staff
// (paladins can do neither).
constexpr uint32 MASK_SPELL_DPS = ClassBit(CLASS_PRIEST) | ClassBit(CLASS_SHAMAN) | ClassBit(CLASS_MAGE)
                                | ClassBit(CLASS_WARLOCK) | ClassBit(CLASS_DRUID);
constexpr uint32 MASK_HEALER    = ClassBit(CLASS_PALADIN) | ClassBit(CLASS_PRIEST) | ClassBit(CLASS_SHAMAN)
                                | ClassBit(CLASS_DRUID);
constexpr uint32 MASK_TANK      = ClassBit(CLASS_WARRIOR) | ClassBit(CLASS_PALADIN);

// Legendary weapons for the run, one per archetype. Offered while someone of
// a listed class is in the party; the item is a real one in the bags,
// soulbound so it cannot be traded away inside, and destroyed on the way out.
// The two real-world legendaries MUST stay at indices 0 and 1 - their guids
// live in the cache marker's slots by index (checked below MARKER_SLOTS).
//
// The run-only seven are their own rows (item_template 160801-160807, Map 1608):
// five on the Kael'thas weapons' names and models, the Sunwell feral staff for
// cat and bear druids, and classic's unreleased Shard of the Defiler, a
// one-hand dagger for Backstab rogues. The tuning, in short: a one-hander is cut a
// little below the best AQ40/BWL piece of its kind and carries a proc worth
// about what Thunderfury's is (~30 damage per second, or ~5% of healing), a
// two-hander matches its tier's best and adds 30 resistance and a minor proc,
// as Sulfuras does. The procs are custom spells 94101-94113 (chains, a void
// pool, a bouncing heal, a damage-shift buff, slows, a bleed).
constexpr ItemGrantInfo kItemGrants[ITEM_GRANT_COUNT] =
{
    { 19019,  ClassBit(CLASS_WARRIOR) | ClassBit(CLASS_ROGUE) | ClassBit(CLASS_HUNTER) | ClassBit(CLASS_PALADIN), SPEC_MELEE | SPEC_TANK, 2, ENCHANT_CRUSADER, false, "Thunderfury, Blessed Blade of the Windseeker" },
    { 17182,  ClassBit(CLASS_WARRIOR) | ClassBit(CLASS_PALADIN) | ClassBit(CLASS_SHAMAN),                          SPEC_MELEE | SPEC_TANK, 2, ENCHANT_CRUSADER, false, "Sulfuras, Hand of Ragnaros" },
    { 160801, MASK_SPELL_DPS,         SPEC_CASTER,              2, ENCHANT_SPELL_DAMAGE_30,  true, "Infinity Blade" },
    { 160802, MASK_SPELL_DPS,         SPEC_CASTER,              2, ENCHANT_SPELL_DAMAGE_30,  true, "Staff of Disintegration" },
    { 160803, MASK_HEALER,            SPEC_HEALER,              2, ENCHANT_HEALING_55,       true, "Cosmic Infuser" },
    { 160804, MASK_TANK,              SPEC_TANK,                2, ENCHANT_SHIELD_STAMINA_7, true, "Phaseshift Bulwark" },
    { 160805, ClassBit(CLASS_HUNTER), SPEC_ANY,                 2, ENCHANT_SCOPE_HIT_3,      true, "Netherstrand Longbow" },
    { 160806, ClassBit(CLASS_DRUID),  SPEC_MELEE | SPEC_TANK,   2, ENCHANT_AGILITY_25,       true, "Stanchion of Primal Instinct" },
    { 160807, ClassBit(CLASS_ROGUE),  SPEC_ANY,                 2, ENCHANT_CRUSADER,         true, "Shard of the Defiler" }
};

// Mechanics that count as crowd control for Boon of Resolve. Disarms are
// left out; snares and dazes (Crippling Poison, Hamstring, Frostbolt's slow,
// Concussive Shot) are in. Interrupt lockouts ARE in: Kick /
// Pummel / Counterspell / Spell Lock / Mind Freeze carry MECHANIC_INTERRUPT
// (on the spell or the interrupt effect) and Spell::EffectInterruptCast runs
// the lockout duration through ModSpellDuration with that effect's mask, so
// the same hook shortens the school lock (SpellHistory::LockSpellSchool tells
// the client the exact server duration - nothing to sync).
constexpr uint32 CC_MECHANIC_MASK =
      (1 << MECHANIC_CHARM)
    | (1 << MECHANIC_INTERRUPT)
    | (1 << MECHANIC_SNARE)
    | (1 << MECHANIC_DAZE)
    | (1 << MECHANIC_DISORIENTED)
    | (1 << MECHANIC_FEAR)
    | (1 << MECHANIC_GRIP)
    | (1 << MECHANIC_ROOT)
    | (1 << MECHANIC_SILENCE)
    | (1 << MECHANIC_SLEEP)
    | (1 << MECHANIC_STUN)
    | (1 << MECHANIC_FREEZE)
    | (1 << MECHANIC_KNOCKOUT)
    | (1 << MECHANIC_POLYMORPH)
    | (1 << MECHANIC_BANISH)
    | (1 << MECHANIC_SHACKLE)
    | (1 << MECHANIC_TURN)
    | (1 << MECHANIC_HORROR)
    | (1 << MECHANIC_SAPPED);

// The Violet Hold run a player is standing in, or nullptr.
BattlegroundVHR* GetRunOf(Player const* player)
{
    if (!player)
        return nullptr;
    Battleground* bg = player->GetBattleground();
    if (!bg || bg->GetTypeID() != BATTLEGROUND_VHR)
        return nullptr;
    return static_cast<BattlegroundVHR*>(bg);
}

// Run-wide boons: how much of it the RUN already holds (what the [x/cap]
// readout and the cap check use). -1 for boons that are per player.
int32 RunHeld(Player const* player, Boon boon)
{
    switch (boon)
    {
        case Boon::Greed:
        case Boon::Hoarder:
        case Boon::Fellowship:
        case Boon::Abundance:
        case Boon::SecondOpinion:
        case Boon::Crucible:
        case Boon::Bazaar:
        case Boon::Safekeeping:
            break;
        default:
            return -1;
    }

    BattlegroundVHR const* run = GetRunOf(player);
    if (!run)
        return 0;

    // In personal-broker mode Greed and Hoarder are ordinary holder auras;
    // returning -1 makes GetStacks read that aura instead of the legacy
    // run-wide counters.
    if (run->UsesPersonalBrokers() && (boon == Boon::Greed || boon == Boon::Hoarder))
        return -1;

    switch (boon)
    {
        case Boon::Greed:      return int32(run->GetBrokerBonusOffers(player));
        case Boon::Hoarder:    return int32(run->GetBonusBrokersPerWave(player));
        case Boon::Abundance:  return int32(run->GetBonusRunesPerWave());
        // Spawned allies plus the requests still with the driver, so a pick
        // already promised is not offered twice and the [x/cap] readout says
        // the same thing the cap check does.
        case Boon::Fellowship: return int32(run->GetAllyCount() + run->GetPendingAllyRequestCount());
        case Boon::SecondOpinion: return run->UsesPersonalBrokers()
            ? (player->HasAura(SPELL_BOON_SECOND_OPINION) ? 1 : 0)
            : (run->GetSecondOpinionCharges(player) ? 1 : 0);
        case Boon::Crucible:      return run->HasCrucible(player) ? 1 : 0;
        // The slots the party's Bazaar picks have added to the shop.
        case Boon::Bazaar:        return int32(run->GetShop().GetExtraSlots());
        // The party's shared locks (owner 2026-11-21: run-wide, up to 3).
        case Boon::Safekeeping:   return int32(run->GetShop().GetLockStacks());
        default:               return 0;
    }
}

int32 AmountOf(Unit const* unit, uint32 spellId, int32 cap)
{
    if (!unit)
        return 0;

    AuraEffect const* eff = unit->GetAuraEffect(spellId, EFFECT_0);
    if (!eff)
        return 0;

    return std::clamp<int32>(eff->GetAmount(), 0, cap);
}

// Every rank of the chain `firstRankSpellId` heads (just itself when it is
// not ranked), first to last.
std::vector<uint32> ChainOf(uint32 firstRankSpellId)
{
    std::vector<uint32> ranks;
    SpellInfo const* info = sSpellMgr->GetSpellInfo(firstRankSpellId);
    if (!info)
        return ranks;

    for (SpellInfo const* rank = info->GetFirstRankSpell(); rank; rank = rank->GetNextRankSpell())
    {
        ranks.push_back(rank->Id);
        if (ranks.size() > 32)   // a cycle in spell_ranks would be a data bug; do not spin on it
            break;
    }
    return ranks;
}

// All spells that mean "has this class spell": every rank of the spell, of
// its alias, and the companion.
std::vector<uint32> AllIdsOf(ClassSpellInfo const& info)
{
    std::vector<uint32> ids = ChainOf(info.spellId);
    if (info.alias)
        for (uint32 id : ChainOf(info.alias))
            ids.push_back(id);
    if (info.companion)
        ids.push_back(info.companion);
    return ids;
}

bool KnowsAny(Player const* player, ClassSpellInfo const& info)
{
    for (uint32 id : AllIdsOf(info))
        if (player->HasSpell(id))
            return true;
    return false;
}

// Was this spell put on the character by the broker? Taught spells are
// dependent (never saved); trained and talent spells are not.
bool IsTaughtByBroker(Player const* player, uint32 spellId)
{
    PlayerSpellMap const& spells = player->GetSpellMap();
    auto itr = spells.find(spellId);
    if (itr == spells.end())
        return false;
    return itr->second.state != PLAYERSPELL_REMOVED && itr->second.dependent;
}

ClassSpellInfo const* FindClassSpell(uint32 tableSpellId)
{
    if (!tableSpellId)
        return nullptr;
    for (ClassSpellInfo const& info : kClassSpells)
        if (info.spellId == tableSpellId)
            return &info;
    return nullptr;
}

// A marker aura's three slots, kept in its effect BASE amounts (the saved,
// stack-independent number): the knowledge marker holds table spellIds of
// what the broker taught, the cache marker the low guids of the items he
// handed out. 0 = empty. Read back here and rewritten by recasting.
constexpr uint8 MARKER_SLOTS = 3;
using MarkerSlots = std::array<uint32, MARKER_SLOTS>;

MarkerSlots ReadMarker(Player const* player, uint32 markerSpellId)
{
    MarkerSlots slots{};
    Aura const* marker = player->GetAura(markerSpellId);
    if (!marker)
        return slots;

    // Reinterpreted, not clamped: an item low guid past 2^31 comes back as a
    // negative base amount and must round-trip untouched.
    for (uint8 i = 0; i < MARKER_SLOTS; ++i)
        if (AuraEffect const* eff = marker->GetEffect(i))
            slots[i] = uint32(eff->GetBaseAmount());
    return slots;
}

// Recasting an existing self-aura overwrites its base amounts with the new
// cast's values (Unit::_TryStackingOrRefreshingExistingAura), which is what
// makes "rewrite the slots" a plain cast.
void WriteMarker(Player* player, uint32 markerSpellId, MarkerSlots const& slots)
{
    CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
    args.AddSpellMod(SPELLVALUE_BASE_POINT0, int32(slots[0]));
    args.AddSpellMod(SPELLVALUE_BASE_POINT1, int32(slots[1]));
    args.AddSpellMod(SPELLVALUE_BASE_POINT2, int32(slots[2]));
    player->CastSpell(player, markerSpellId, args);
}

MarkerSlots ReadKnowledge(Player const* player) { return ReadMarker(player, SPELL_KNOWLEDGE_MARKER); }

void RecordTaught(Player* player, uint32 tableSpellId)
{
    MarkerSlots slots = ReadKnowledge(player);
    for (uint32 slot : slots)
        if (slot == tableSpellId)
            return;

    for (uint32& slot : slots)
    {
        if (!slot)
        {
            slot = tableSpellId;
            WriteMarker(player, SPELL_KNOWLEDGE_MARKER, slots);
            return;
        }
    }

    TC_LOG_ERROR("bg.battleground", "VioletHoldBoons: no free knowledge slot on {} for class spell {}; it will not survive a relog.",
        player->GetGUID().ToString(), tableSpellId);
}

// Every legendary tracked by guid needs a cache-marker slot of its own.
constexpr bool GuidTrackedGrantsFitTheMarker()
{
    for (uint8 i = 0; i < ITEM_GRANT_COUNT; ++i)
        if (!kItemGrants[i].runOnly && i >= MARKER_SLOTS)
            return false;
    return true;
}
static_assert(GuidTrackedGrantsFitTheMarker(), "a real-world legendary in kItemGrants sits past the cache marker's slots");

// The broker's copy of table entry `index`, if the character still has it: by
// the cache marker's guid for a real-world legendary (anywhere in inventory or
// bank), by entry for a run-only one (nobody owns those any other way).
Item* GetGrantedItem(Player* player, uint8 index)
{
    if (index >= ITEM_GRANT_COUNT)
        return nullptr;
    if (kItemGrants[index].runOnly)
        return player->GetItemByEntry(kItemGrants[index].itemEntry);
    if (index >= MARKER_SLOTS)
        return nullptr;
    uint32 const low = ReadMarker(player, SPELL_CACHE_MARKER)[index];
    if (!low)
        return nullptr;
    return player->GetItemByGuid(ObjectGuid::Create<HighGuid::Item>(low));
}

void RecordGranted(Player* player, uint8 index, ObjectGuid itemGuid)
{
    if (index >= MARKER_SLOTS)
        return;
    MarkerSlots slots = ReadMarker(player, SPELL_CACHE_MARKER);
    slots[index] = uint32(itemGuid.GetCounter());
    WriteMarker(player, SPELL_CACHE_MARKER, slots);
}

// The hand slots (main hand, off hand, ranged) are indexed from the main hand
// in Player::GetVioletHoldDisplacedWeapons.
static_assert(EQUIPMENT_SLOT_OFFHAND == EQUIPMENT_SLOT_MAINHAND + 1 && EQUIPMENT_SLOT_RANGED == EQUIPMENT_SLOT_MAINHAND + 2,
    "the displaced-weapon record assumes the three hand slots are consecutive");

bool IsGrantedItem(Player* player, Item const* item)
{
    for (uint8 i = 0; i < ITEM_GRANT_COUNT; ++i)
        if (GetGrantedItem(player, i) == item)
            return true;
    return false;
}

// Put the weapons the character walked in with (RememberHandsOnEntry) back into
// every hand that is empty once the broker's weapons are gone - whichever hand a
// broker weapon was worn in, and whatever the tournament loadout did with the
// originals meanwhile (it stashes them on entry and hands them back, into the
// bags when a broker weapon is still in the way, under the same guids).
// Anything that no longer fits is left where it is: an item that is gone (sold,
// destroyed), sits in the bank, or cannot be worn. A dead character is skipped -
// EquipItem adds no stats to the dead, but the next unequip would still take
// them away. Returns whether anything was put on.
bool ReequipDisplacedWeapons(Player* player)
{
    if (!player->IsAlive())
        return false;

    bool equipped = false;
    std::array<uint32, 3> const& displaced = player->GetVioletHoldDisplacedWeapons();
    for (uint8 i = 0; i < 3; ++i)
    {
        if (!displaced[i])
            continue;

        uint8 const slot = EQUIPMENT_SLOT_MAINHAND + i;
        if (player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
            continue;

        Item* item = player->GetItemByGuid(ObjectGuid::Create<HighGuid::Item>(displaced[i]));
        if (!item || item->IsEquipped() || Player::IsBankPos(item->GetPos()))
            continue;

        // not_loading false: the run is handing the weapon back, not the
        // character changing it mid-fight.
        uint16 dest = 0;
        if (player->CanEquipItem(slot, dest, item, false, false) != EQUIP_ERR_OK)
            continue;

        player->RemoveItem(item->GetBagSlot(), item->GetSlot(), true);
        player->EquipItem(dest, item, true);
        equipped = true;
    }
    return equipped;
}

// The character is about to drop back to `baseLevel`. Take back, newest
// first, exactly as many run-spent talent ranks as needed for the spent total
// to fit that level's allowance - so InitTalentForLevel finds nothing over
// budget and never reaches for its full reset. Ranks bought with points the
// character owned before the run are left standing (they are undone last, and
// only if the arithmetic demands it, which it will not).
void UndoRunTalentsFor(Player* player, uint8 baseLevel)
{
    uint32 const allowed = player->CalculateTalentsPointsForLevel(baseLevel);
    uint32 guard = 0;
    while (player->GetUsedTalentCount() > allowed && !player->GetVioletHoldRunTalents().empty() && guard++ < 128)
    {
        VioletHoldRunTalent const entry = player->GetVioletHoldRunTalents().back();
        player->PopVioletHoldRunTalent();

        uint32 const before = player->GetUsedTalentCount();
        player->UnlearnTalentSpell(entry.spell, entry.previousSpell, baseLevel);
        if (player->GetUsedTalentCount() >= before)
        {
            // Nothing came back (rank already gone?) - keep going, the loop
            // is bounded by the ledger and the guard either way.
            TC_LOG_DEBUG("bg.battleground", "VioletHoldBoons: undoing run talent {} on {} refunded nothing.",
                entry.spell, player->GetGUID().ToString());
        }
    }

    if (player->GetUsedTalentCount() > allowed)
        TC_LOG_ERROR("bg.battleground", "VioletHoldBoons: {} still has {} talent points spent against {} allowed at level {} after undoing the run's talents; InitTalentForLevel will reset.",
            player->GetGUID().ToString(), player->GetUsedTalentCount(), allowed, uint32(baseLevel));
}

// Teach the rank a player of this level gets, plus the companion. The
// caller has already decided the player may have it.
bool TeachClassSpell(Player* player, ClassSpellInfo const& info)
{
    uint32 const rank = ResolveRank(info.spellId, player->GetLevel());
    if (!sSpellMgr->GetSpellInfo(rank))
    {
        TC_LOG_ERROR("bg.battleground", "VioletHoldBoons: class spell {} ({}) resolved to unknown spell {}.",
            info.name, info.spellId, rank);
        return false;
    }

    // Player::AddSpell books a talent spell's cost against
    // m_usedTalentCount, and a strip would not give it back - that is a
    // guaranteed talent wipe at the next InitTalentForLevel. Reject any
    // spell listed as a talent in the realm's Talent.dbc.
    if (GetTalentSpellCost(rank) > 0 || (info.companion && GetTalentSpellCost(info.companion) > 0))
    {
        TC_LOG_ERROR("bg.battleground", "VioletHoldBoons: class spell {} ({}) is a talent spell on this realm; not teaching it.",
            info.name, rank);
        return false;
    }

    // Dependent: never written to character_spell, so it evaporates on
    // logout. AddSpell also teaches the lower ranks the same way, which is
    // why KnowsAny refuses anyone who already has ANY rank - a real rank
    // would otherwise be flipped to dependent and lost on save.
    player->LearnSpell(rank, true);
    if (info.companion)
        player->LearnSpell(info.companion, true);

    if (!player->HasSpell(rank))
    {
        TC_LOG_ERROR("bg.battleground", "VioletHoldBoons: {} did not learn {} ({}).",
            player->GetGUID().ToString(), info.name, rank);
        return false;
    }
    return true;
}
}

BoonInfo const& GetBoon(Boon boon)
{
    ASSERT(boon < Boon::Max);
    return kBoons[uint8(boon)];
}

static bool UsesStackingGrantMultiplier(BoonInfo const& info)
{
    switch (info.boon)
    {
        case Boon::Level:
        case Boon::RageCost:
        case Boon::EnergyCost:
        case Boon::EnergyRegen:
        case Boon::RageGeneration:
        case Boon::Beastmaster:
        case Boon::CcDuration:
        case Boon::Tempo:
            return false;
        default:
            break;
    }

    // A shop boon's stack is a count of shards, slots or rerolls.
    if (IsShopOnlyBoon(info.boon))
        return false;

    // A one-stack grant normally represents a discrete mechanic rather than
    // a numeric power value (one broker, one guardian, one unlock, and so on).
    return info.grantStacks > 1;
}

uint8 GetGrantStacks(BoonInfo const& info)
{
    if (!UsesStackingGrantMultiplier(info))
        return info.grantStacks;

    float const multiplier = sWorld->getFloatConfig(CONFIG_CENTURION_VHR_STACKING_BOON_GRANT_MULTIPLIER);
    return uint8(std::clamp<int32>(int32(std::lround(float(info.grantStacks) * multiplier)), 1, info.maxStacks));
}

uint8 GetMaxStacks(BoonInfo const& info)
{
    if (!UsesStackingGrantMultiplier(info))
        return info.maxStacks;

    // Resilience's 45% ceiling is intentional. With a stacking grant
    // multiplier its final pick clamps to the remaining amount instead of
    // lowering the cap to the nearest multiple of the effective grant.
    if (info.boon == Boon::Resilience)
        return info.maxStacks;

    uint8 const grantStacks = GetGrantStacks(info);
    if (grantStacks <= 1)
        return info.maxStacks;

    return info.maxStacks - (info.maxStacks % grantStacks);
}

ClassSpellInfo const& GetClassSpell(uint8 index)
{
    ASSERT(index < CLASS_SPELL_COUNT);
    return kClassSpells[index];
}

ItemGrantInfo const& GetItemGrant(uint8 index)
{
    ASSERT(index < ITEM_GRANT_COUNT);
    return kItemGrants[index];
}

BoonInfo const* FindBySpell(uint32 spellId)
{
    for (BoonInfo const& info : kBoons)
        if (info.spellId == spellId)
            return &info;
    return nullptr;
}

bool IsBoonSpell(uint32 spellId)
{
    return (spellId >= SPELL_BOON_FIRST && spellId <= SPELL_BOON_LAST)
        || (spellId >= SPELL_BOON_SHOP_FIRST && spellId <= SPELL_BOON_SHOP_LAST)
        || (spellId >= SPELL_BOON_EXTRA_FIRST && spellId <= SPELL_BOON_EXTRA_LAST)
        || (spellId >= SPELL_BOON_COOLDOWN_CLASS_FIRST && spellId <= SPELL_BOON_COOLDOWN_CLASS_LAST)
        || (spellId >= SPELL_BOON_BATCH2_FIRST && spellId <= SPELL_BOON_BATCH2_LAST)
        || spellId == SPELL_BOON_RESPITE
        || (spellId >= SPELL_BOON_BATCH3_FIRST && spellId <= SPELL_BOON_BATCH3_LAST)
        || spellId == SPELL_BOON_HEALTHSTONE
        || spellId == SPELL_BOON_ABUNDANCE
        || spellId == SPELL_BOON_COMMUNION
        || spellId == SPELL_BOON_MULTITUDES
        || spellId == SPELL_BOON_TEMPO
        || spellId == SPELL_BOON_DELIVERANCE
        || spellId == SPELL_BOON_INHERITANCE
        || spellId == SPELL_BOON_KINSHIP
        || spellId == SPELL_BOON_FOCUS_FIRE
        || spellId == SPELL_BOON_HERALD
        || spellId == SPELL_BOON_PACK_LEADER
        || spellId == SPELL_BOON_UNDYING
        || spellId == SPELL_BOON_ATONEMENT
        || spellId == SPELL_BOON_GALE
        || spellId == SPELL_BOON_FIELD_MEDIC
        || spellId == SPELL_BOON_SLIPSTREAM
        || spellId == SPELL_BOON_SECOND_COMING
        || spellId == SPELL_BOON_AEGIS
        || spellId == SPELL_BOON_VENGEANCE
        || spellId == SPELL_BOON_BODY_DOUBLE
        || spellId == SPELL_BOON_PLAGUEBEARER
        || spellId == SPELL_BOON_WILDCALLER
        || spellId == SPELL_BOON_SPIRIT_LINK
        || spellId == SPELL_BOON_WINDLORD
        || spellId == SPELL_BOON_OVERFLOW
        || spellId == SPELL_BOON_SECOND_OPINION
        || spellId == SPELL_BOON_CRUCIBLE
        || spellId == SPELL_BOON_PRIMAL_ECHO
        || (spellId >= SPELL_BOON_CLASS_THIRD_FIRST && spellId <= SPELL_BOON_CLASS_THIRD_LAST)
        || (spellId >= SPELL_BOON_CLASS_FOURTH_FIRST && spellId <= SPELL_BOON_CLASS_FOURTH_LAST)
        || (spellId >= SPELL_BOON_CLASS_FIFTH_FIRST && spellId <= SPELL_BOON_CLASS_FIFTH_LAST)
        || spellId == SPELL_BOON_COMMANDER
        || (spellId >= SPELL_BOON_CLASS_SEVENTH_FIRST && spellId <= SPELL_BOON_CLASS_SEVENTH_LAST)
        || (spellId >= SPELL_BOON_CLASS_EIGHTH_FIRST && spellId <= SPELL_BOON_CLASS_EIGHTH_LAST)
        || (spellId >= SPELL_BOON_CLASS_NINTH_FIRST && spellId <= SPELL_BOON_CLASS_NINTH_LAST)
        || spellId == SPELL_BOON_DEVASTATION
        || (spellId >= SPELL_BOON_CLASS_TENTH_FIRST && spellId <= SPELL_BOON_CLASS_TENTH_LAST)
        || (spellId >= SPELL_BOON_CLASS_FIRST && spellId <= SPELL_BOON_CLASS_LAST)
        || spellId == SPELL_KNOWLEDGE_MARKER
        || spellId == SPELL_BOON_EXTRA_ATTACK_SWING;
}

bool IsArtifact(Boon boon)
{
    return (boon >= Boon::Juggernaut && boon <= Boon::Ancestors)
        || (boon >= Boon::FieldMedic && boon <= Boon::Windlord)
        || boon == Boon::PrimalEcho
        || (boon >= Boon::UnendingVolley && boon <= Boon::LightningRod)
        || (boon >= Boon::Unstoppable && boon <= Boon::PrimalReserves)
        || (boon >= Boon::WrathOfTheLight && boon <= Boon::SiphonSoul)
        || boon == Boon::Commander
        || (boon >= Boon::BloodPact && boon <= Boon::WildKinship)
        || (boon >= Boon::InnerLight && boon <= Boon::EndlessCycle)
        || (boon >= Boon::WoolenPrison && boon <= Boon::SuperchargedShield)
        || (boon >= Boon::SpellMirror && boon <= Boon::GuardianFlame);
}

static_assert(uint8(Boon::GuardianFlame) - uint8(Boon::SpellMirror)
    == SPELL_BOON_CLASS_TENTH_LAST - SPELL_BOON_CLASS_TENTH_FIRST,
    "the tenth artifact block and its spell block must be the same length");

static_assert(uint8(Boon::SuperchargedShield) - uint8(Boon::WoolenPrison)
    == SPELL_BOON_CLASS_NINTH_LAST - SPELL_BOON_CLASS_NINTH_FIRST,
    "the ninth artifact block and its spell block must be the same length");

static_assert(uint8(Boon::EndlessCycle) - uint8(Boon::InnerLight)
    == SPELL_BOON_CLASS_EIGHTH_LAST - SPELL_BOON_CLASS_EIGHTH_FIRST,
    "the eighth artifact block and its spell block must be the same length");

static_assert(uint8(Boon::WildKinship) - uint8(Boon::BloodPact)
    == SPELL_BOON_CLASS_SEVENTH_LAST - SPELL_BOON_CLASS_SEVENTH_FIRST,
    "the seventh artifact block and its spell block must be the same length");

// The artifact rows must sit on their spell ids in order: the class boon hooks
// (VioletHoldClassBoons) name the spells, the table names the boons.
static_assert(uint8(Boon::Ancestors) - uint8(Boon::Juggernaut) == SPELL_BOON_CLASS_LAST - SPELL_BOON_CLASS_FIRST,
    "the artifact boons and their spell block must be the same length");
static_assert(uint8(Boon::LightningRod) - uint8(Boon::UnendingVolley)
    == SPELL_BOON_CLASS_THIRD_LAST - SPELL_BOON_CLASS_THIRD_FIRST,
    "the third artifact block and its spell block must be the same length");
static_assert(uint8(Boon::PrimalReserves) - uint8(Boon::Unstoppable)
    == SPELL_BOON_CLASS_FOURTH_LAST - SPELL_BOON_CLASS_FOURTH_FIRST,
    "the fourth artifact block and its spell block must be the same length");
static_assert(uint8(Boon::SiphonSoul) - uint8(Boon::WrathOfTheLight)
    == SPELL_BOON_CLASS_FIFTH_LAST - SPELL_BOON_CLASS_FIFTH_FIRST,
    "the fifth artifact block and its spell block must be the same length");

bool SharesRunes(Player const* player)
{
    return player && player->HasAura(SPELL_BOON_COMMUNION);
}

bool IsRunUnique(Boon boon)
{
    return boon == Boon::Multitudes || boon == Boon::Herald || boon == Boon::PackLeader || boon == Boon::Undying
        || boon == Boon::SecondOpinion || boon == Boon::Crucible;
}

bool IsBrokerOnlyBoon(Boon boon)
{
    return boon == Boon::Greed || boon == Boon::Hoarder || boon == Boon::SecondOpinion || boon == Boon::Crucible;
}

bool IsShopOnlyBoon(Boon boon)
{
    return boon >= Boon::Gambler && boon <= Boon::Fortune;
}

uint32 GetFortunePercentPerStack()
{
    return uint32(std::max<int32>(0, VioletHoldTuning::Int("Shop.FortunePercentPerStack")));
}

uint32 GetSafekeepingLocksPerStack()
{
    return uint32(std::max<int32>(0, VioletHoldTuning::Int("Shop.SafekeepingLocks")));
}

std::string GetUsurerSummary()
{
    return Trinity::StringFormat("every cleared wave, 1 extra shard for every {} you are holding (up to {})",
        std::max<int32>(1, VioletHoldTuning::Int("Shop.UsurerShardsPer")),
        std::max<int32>(0, VioletHoldTuning::Int("Shop.UsurerMax")));
}

namespace
{
// Boons carded above what their table weight gives (owner 2026-11-20): the
// rare greed boons go epic, Communion goes artifact. 0 = the weight decides.
// `.vhr boon <name> tier` / BoonTiers override this too.
uint8 GetDefaultTierOverride(Boon boon)
{
    switch (boon)
    {
        case Boon::Safekeeping:
        case Boon::Bazaar:
        case Boon::Haggler:
        case Boon::Fortune:
            return 4;
        case Boon::Communion:
            return 6;
        default:
            return 0;
    }
}

uint8 GetTierOverride(uint8 boonIndex)
{
    if (Optional<uint8> const tuned = VioletHoldTuning::GetBoonTier(boonIndex))
        return *tuned;
    return boonIndex < uint8(Boon::Max) ? GetDefaultTierOverride(Boon(boonIndex)) : 0;
}

// The roll odds of a boon moved to `tier`, in quarters: what that tier's own
// cards roll at (tier 4 a class spell, 5 a legendary, 6 an artifact).
uint32 GetTierQuarters(uint8 tier)
{
    switch (tier)
    {
        case 1:  return 10 * ROLL_QUARTERS_PER_WEIGHT;
        case 2:  return 6 * ROLL_QUARTERS_PER_WEIGHT;
        case 3:  return 3 * ROLL_QUARTERS_PER_WEIGHT;
        case 4:  return CLASS_SPELL_WEIGHT * ROLL_QUARTERS_PER_WEIGHT;
        case 5:  return 2 * ROLL_QUARTERS_PER_WEIGHT;
        default: return ARTIFACT_ROLL_QUARTERS;
    }
}
}

uint8 GetRarityTier(Offer offer)
{
    if (offer.kind == Offer::Kind::Item)
        return 5;
    if (offer.kind == Offer::Kind::ClassSpell)
        return 4;
    if (offer.index >= uint8(Boon::Max))
        return 1;
    if (uint8 const tier = GetTierOverride(offer.index))
        return tier;
    if (IsArtifact(Boon(offer.index)))
        return 6;
    uint8 const weight = kBoons[offer.index].weight;
    if (!weight)
        return 5;
    return weight >= 8 ? 1 : weight >= 5 ? 2 : 3;
}

bool CallsMultitudes(Player const* player)
{
    return player && player->HasAura(SPELL_BOON_MULTITUDES);
}

static_assert(uint32(Boon::Max) <= Offer::CODE_CLASS_SPELL_BASE, "boon codes would run into the class-spell codes");
static_assert(Offer::CODE_CLASS_SPELL_BASE + CLASS_SPELL_COUNT <= Offer::CODE_ITEM_BASE, "class-spell codes would run into the item codes");
static_assert(Offer::CODE_ITEM_BASE + ITEM_GRANT_COUNT < 400, "broker pick actions must stay below ACTION_REROLL");

bool Offer::Decode(uint32 code, Offer& out)
{
    if (code < uint8(Boon::Max))
    {
        out.kind = Kind::Boon;
        out.index = uint8(code);
        return true;
    }
    if (code >= CODE_CLASS_SPELL_BASE && code < CODE_CLASS_SPELL_BASE + CLASS_SPELL_COUNT)
    {
        out.kind = Kind::ClassSpell;
        out.index = uint8(code - CODE_CLASS_SPELL_BASE);
        return true;
    }
    if (code >= CODE_ITEM_BASE && code < CODE_ITEM_BASE + ITEM_GRANT_COUNT)
    {
        out.kind = Kind::Item;
        out.index = uint8(code - CODE_ITEM_BASE);
        return true;
    }
    return false;
}

uint32 GetBoonSpellFor(Boon boon, uint8 classId)
{
    if (boon == Boon::Cooldown && classId >= CLASS_WARRIOR && classId < MAX_CLASSES)
        return SPELL_BOON_COOLDOWN_CLASS_BASE + classId;
    return GetBoon(boon).spellId;
}

uint32 GetClearcastingBuffFor(uint8 classId)
{
    // Death knights (6) and the unused class 10 have no variant.
    if (classId < CLASS_WARRIOR || classId >= MAX_CLASSES || classId == CLASS_DEATH_KNIGHT || classId == 10)
        return 0;
    return SPELL_BOON_CLEARCAST_CLASS_BASE + classId;
}

uint32 GetHealthstoneFor(uint8 level)
{
    uint32 best = 0;
    for (RunHealthstone const& stone : kRunHealthstones)
        if (level >= stone.requiredLevel)
            best = stone.itemEntry;
    return best;
}

uint8 GetStacks(Player const* player, Boon boon)
{
    if (!player)
        return 0;

    // Run-wide boons read the run, not the taker's aura.
    if (int32 held = RunHeld(player, boon); held >= 0)
        return uint8(std::min<int32>(held, 255));

    if (Aura const* aura = player->GetAura(GetBoonSpellFor(boon, player->GetClass())))
        return aura->GetStackAmount();
    return 0;
}

uint32 ResolveRank(uint32 firstRankSpellId, uint8 level)
{
    uint32 best = firstRankSpellId;
    for (uint32 id : ChainOf(firstRankSpellId))
    {
        SpellInfo const* info = sSpellMgr->GetSpellInfo(id);
        if (!info)
            continue;
        if (info->SpellLevel >= 1 && info->SpellLevel <= level)
            best = id;
    }
    return best;
}

PickResult CanTake(Player const* player, Offer offer)
{
    if (!player)
        return PickResult::Failed;

    if (offer.kind == Offer::Kind::Boon)
    {
        if (offer.index >= uint8(Boon::Max))
            return PickResult::Failed;

        BoonInfo const& info = kBoons[offer.index];
        if (!(info.classMask & player->GetClassMask()))
            return PickResult::WrongClass;

        if (info.boon == Boon::MountSpeed && player->GetLevel() < BOON_OUTRIDER_MIN_LEVEL)
            return PickResult::TooLowLevel;

        // The healthstone is an item behind a one-stack record aura: the bags
        // must take it, and a stone still carried (its record lost some other
        // way) counts as having it. No item row loaded = never on offer.
        if (info.boon == Boon::Healthstone)
        {
            if (GetStacks(player, info.boon) >= GetMaxStacks(info))
                return PickResult::AtCap;
            uint32 const entry = GetHealthstoneFor(player->GetLevel());
            if (!entry || !sObjectMgr->GetItemTemplate(entry))
                return PickResult::Failed;
            if (GetRunHealthstone(player))
                return PickResult::AlreadyKnown;
            ItemPosCountVec dest;
            if (player->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, entry, 1) != EQUIP_ERR_OK)
                return PickResult::NoRoom;
            return PickResult::Ok;
        }

        if (info.boon == Boon::Level)
            return player->GetLevel() < LEVEL_BOON_CEILING ? PickResult::Ok : PickResult::LevelCeiling;

        // A shop boon is worth nothing without the shop.
        if (IsShopOnlyBoon(info.boon))
        {
            BattlegroundVHR const* run = GetRunOf(player);
            if (!run || !run->UsesShop())
                return PickResult::Failed;
            if (info.boon == Boon::Bazaar && !run->GetShop().HasRoomForSlot())
                return PickResult::AtCap;
        }

        // Sharing with nobody is nothing: the party boons are for a party of
        // two or more. (Herald also helps a lone holder, so it is not here.)
        // The whole second artifact block (Field Medic .. Windlord) acts
        // on allies - no allies, no use.
        if (info.boon == Boon::Communion || info.boon == Boon::Deliverance || info.boon == Boon::Inheritance
            || info.boon == Boon::Kinship || info.boon == Boon::FocusFire || info.boon == Boon::PackLeader
            || info.boon == Boon::Overflow || info.boon == Boon::ManaConduit || info.boon == Boon::Cleanse
            // Every party-column class boon (owner 2026-11-18: "all party
            // boons should need a party, including spellbreaker").
            || info.boon == Boon::Sacrifice || info.boon == Boon::Spellbreaker
            || info.boon == Boon::Wellspring || info.boon == Boon::WarBanner
            || info.boon == Boon::GuardianBeast || info.boon == Boon::MarkedPrey
            || info.boon == Boon::SmokeBomb || info.boon == Boon::SiphonSoul
            || info.boon == Boon::Commander || info.boon == Boon::BloodPact || info.boon == Boon::BladeDance
            || info.boon == Boon::SoulBond || info.boon == Boon::WildKinship || info.boon == Boon::InnerLight
            || info.boon == Boon::SuperchargedShield || info.boon == Boon::GuardianFlame
            || (info.boon >= Boon::FieldMedic && info.boon <= Boon::Windlord))
        {
            BattlegroundVHR const* run = GetRunOf(player);
            if (!run)
                return PickResult::Failed;
            std::vector<Player const*> party;
            run->CollectHumanPlayers(party);
            if (party.size() < 2)
                return PickResult::Failed;
        }

        // Run-wide boons live on the battleground; without one there is nothing
        // to apply them to (never the case for a broker offer, but CanTake is
        // public).
        if (RunHeld(player, info.boon) >= 0 && !GetRunOf(player))
            return PickResult::Failed;

        // One per run: somebody already took it, so nobody else can - and
        // with nobody able to, it neither rolls nor stays on a board.
        bool const personalBrokerUnique = GetRunOf(player) && GetRunOf(player)->UsesPersonalBrokers()
            && (info.boon == Boon::SecondOpinion || info.boon == Boon::Crucible);
        if (IsRunUnique(info.boon) && !personalBrokerUnique)
        {
            BattlegroundVHR const* run = GetRunOf(player);
            if (!run)
                return PickResult::Failed;
            if (run->IsRunUniqueBoonClaimed(offer.index))
                return PickResult::AtCap;
        }

        return GetStacks(player, info.boon) < GetMaxStacks(info) ? PickResult::Ok : PickResult::AtCap;
    }

    if (offer.kind == Offer::Kind::Item)
    {
        if (offer.index >= ITEM_GRANT_COUNT)
            return PickResult::Failed;

        ItemGrantInfo const& info = kItemGrants[offer.index];
        if (!(info.classMask & player->GetClassMask()))
            return PickResult::WrongClass;

        // The item states its own requirement - every legendary is 60 - so the
        // number is never repeated here and cannot drift from the item.
        ItemTemplate const* proto = sObjectMgr->GetItemTemplate(info.itemEntry);
        if (!proto)
            return PickResult::Failed;
        if (player->GetLevel() < proto->RequiredLevel)
            return PickResult::TooLowLevel;

        // A dagger nobody trained cannot be equipped, and the grant cannot
        // teach the skill, so it is not on offer to that character at all.
        if (uint32 const skill = proto->GetSkill())
            if (!player->GetSkillValue(skill))
                return PickResult::NoProficiency;

        // One each: a broker copy still in the bags, or a genuinely owned one
        // (the legendaries are unique anyway).
        if (GetGrantedItem(const_cast<Player*>(player), offer.index) || player->HasItemCount(info.itemEntry, 1, true))
            return PickResult::AlreadyKnown;

        ItemPosCountVec dest;
        if (player->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, info.itemEntry, 1) != EQUIP_ERR_OK)
            return PickResult::NoRoom;

        return PickResult::Ok;
    }

    if (offer.index >= CLASS_SPELL_COUNT)
        return PickResult::Failed;

    ClassSpellInfo const& info = kClassSpells[offer.index];
    if (player->GetClass() != info.classId)
        return PickResult::WrongClass;

    if (!sSpellMgr->GetSpellInfo(info.spellId))
        return PickResult::Failed;

    if (KnowsAny(player, info))
        return PickResult::AlreadyKnown;

    // TeachClassSpell refuses a talent spell: do not offer one.
    if (GetTalentSpellCost(ResolveRank(info.spellId, player->GetLevel())) > 0
        || (info.companion && GetTalentSpellCost(info.companion) > 0))
        return PickResult::Failed;

    return PickResult::Ok;
}

namespace
{
// A member's spec, off the talent tree with the most points (TalentTab
// OrderIndex: druid Balance/Feral/Restoration, paladin Holy/Protection/
// Retribution, priest Discipline/Holy/Shadow, shaman Elemental/Enhancement/
// Restoration). Classes whose trees do not split roles, and anyone with no
// talents spent, get SPEC_NONE and suit everything.
uint8 GetSpecRole(Player const* player)
{
    static uint8 const kRoles[MAX_CLASSES][MAX_TALENT_TABS] =
    {
        { },                                            // none
        { },                                            // warrior
        { SPEC_HEALER, SPEC_TANK,   SPEC_MELEE  },      // paladin
        { },                                            // hunter
        { },                                            // rogue
        { SPEC_HEALER, SPEC_HEALER, SPEC_CASTER },      // priest
        { },                                            // death knight
        { SPEC_CASTER, SPEC_MELEE,  SPEC_HEALER },      // shaman
        { },                                            // mage
        { },                                            // warlock
        { },                                            // unused
        { SPEC_CASTER, SPEC_MELEE,  SPEC_HEALER },      // druid
    };

    uint8 const classId = player->GetClass();
    if (classId >= MAX_CLASSES || !kRoles[classId][0])
        return SPEC_NONE;

    uint32 const* tabs = GetTalentTabPages(classId);
    uint32 points[MAX_TALENT_TABS] = { };
    for (uint32 talentId = 0; talentId < sTalentStore.GetNumRows(); ++talentId)
    {
        TalentEntry const* talent = sTalentStore.LookupEntry(talentId);
        if (!talent)
            continue;
        for (uint8 tab = 0; tab < MAX_TALENT_TABS; ++tab)
        {
            if (talent->TabID != tabs[tab])
                continue;
            for (int8 rank = MAX_TALENT_RANK - 1; rank >= 0; --rank)
            {
                if (talent->SpellRank[rank] && player->HasTalent(talent->SpellRank[rank], player->GetActiveSpec()))
                {
                    points[tab] += rank + 1;
                    break;
                }
            }
            break;
        }
    }

    uint8 top = 0;
    for (uint8 tab = 1; tab < MAX_TALENT_TABS; ++tab)
        if (points[tab] > points[top])
            top = tab;
    return points[top] ? kRoles[classId][top] : SPEC_NONE;
}

// Primary-stat offers should help the character who owns the broker. Pure
// physical classes keep both physical stats (Strength still gives rogues AP;
// Agility still gives warriors crit/dodge), hunters use Agility and Intellect,
// and pure casters use Intellect and Spirit. Hybrid talent trees decide which
// half they see. As elsewhere in this file, an untalented hybrid is treated as
// a caster rather than having all four stats dilute its first few drafts.
bool SuitsPrimaryStat(Player const* player, Boon boon)
{
    uint8 const classId = player->GetClass();
    uint8 const role = GetSpecRole(player);
    bool const physicalHybrid = role & (SPEC_MELEE | SPEC_TANK);

    switch (boon)
    {
        case Boon::Strength:
        case Boon::Agility:
            switch (classId)
            {
                case CLASS_WARRIOR:
                case CLASS_ROGUE:
                    return true;
                case CLASS_DEATH_KNIGHT:
                    return boon == Boon::Strength;
                case CLASS_HUNTER:
                    return boon == Boon::Agility;
                case CLASS_PALADIN:
                case CLASS_SHAMAN:
                case CLASS_DRUID:
                    return physicalHybrid;
                default:
                    return false;
            }
        case Boon::Intellect:
            switch (classId)
            {
                case CLASS_HUNTER:
                case CLASS_PRIEST:
                case CLASS_MAGE:
                case CLASS_WARLOCK:
                    return true;
                case CLASS_PALADIN:
                case CLASS_SHAMAN:
                case CLASS_DRUID:
                    return !physicalHybrid;
                default:
                    return false;
            }
        case Boon::Spirit:
            switch (classId)
            {
                case CLASS_PRIEST:
                case CLASS_MAGE:
                case CLASS_WARLOCK:
                    return true;
                case CLASS_PALADIN:
                case CLASS_SHAMAN:
                case CLASS_DRUID:
                    return !physicalHybrid;
                default:
                    return false;
            }
        default:
            return true;
    }
}

// Roll-time only: CanTake still lets a member take an off-spec offer somebody
// else's spec put on the table.
bool SuitsSpec(Player const* player, Offer const& offer)
{
    if (offer.kind == Offer::Kind::Item)
    {
        if (offer.index >= ITEM_GRANT_COUNT)
            return true;
        uint8 const role = GetSpecRole(player);
        return role == SPEC_NONE || (kItemGrants[offer.index].specs & role);
    }

    if (offer.kind != Offer::Kind::Boon || offer.index >= uint8(Boon::Max))
        return true;

    Boon const boon = Boon(offer.index);
    if (boon == Boon::Strength || boon == Boon::Agility || boon == Boon::Intellect || boon == Boon::Spirit)
        return SuitsPrimaryStat(player, boon);

    // Atonement rolls only for somebody actually specced to heal - not for a
    // class that merely could, and not for anyone with no talents spent.
    if (boon == Boon::Atonement)
        return GetSpecRole(player) == SPEC_HEALER;
    if (boon == Boon::Overflow)
        return GetSpecRole(player) == SPEC_HEALER;

    // The swing and spell halves: a Balance druid stops pulling Flurry, Haste,
    // Fury or Vigor into the pool and a Feral one stops pulling Echoes. Rage
    // and energy are the druid's cat and bear forms, so they go with melee.
    // Mana stays for everyone: a Feral druid still shifts on it.
    uint32 const mask = kBoons[offer.index].classMask;
    bool const meleeBoon = mask == MASK_MELEE || mask == MASK_SWING || mask == MASK_ARMED || mask == MASK_RAGE || mask == MASK_ENERGY;
    if (!meleeBoon && mask != MASK_CASTER && mask != MASK_GALE)
        return true;

    uint8 const role = GetSpecRole(player);
    if (role == SPEC_NONE)
        return true;
    return meleeBoon == bool(role & (SPEC_MELEE | SPEC_TANK));
}

}

// In quarters (ROLL_QUARTERS_PER_WEIGHT), so the very-rare tier can sit below
// the rarest whole weight. Scaling everything by the same factor leaves every
// other offer's odds exactly where they were.
uint32 GetOfferQuarters(Offer const& offer)
{
    switch (offer.kind)
    {
        case Offer::Kind::Boon:
            if (offer.index >= uint8(Boon::Max))
                return 0;
            // A balancing override (.vhr boon <name> weight, BoonWeights) wins.
            if (Optional<uint32> const tuned = VioletHoldTuning::GetBoonQuarters(offer.index))
                return *tuned;
            // Taken out of the pool (owner 2026-11-20); a weight override
            // above still brings it back.
            if (Boon(offer.index) == Boon::Overkill)
                return 0;
            // Moved to another card tier: that tier's odds.
            if (uint8 const tier = GetTierOverride(offer.index))
                return GetTierQuarters(tier);
            // Class boons: a little rarer than any one legendary weapon.
            if (IsArtifact(Boon(offer.index)))
                return ARTIFACT_ROLL_QUARTERS;
            return kBoons[offer.index].weight ? kBoons[offer.index].weight * ROLL_QUARTERS_PER_WEIGHT : VERY_RARE_ROLL_QUARTERS;
        case Offer::Kind::ClassSpell: return offer.index < CLASS_SPELL_COUNT ? CLASS_SPELL_WEIGHT * ROLL_QUARTERS_PER_WEIGHT : 0;
        case Offer::Kind::Item:       return offer.index < ITEM_GRANT_COUNT ? kItemGrants[offer.index].weight * ROLL_QUARTERS_PER_WEIGHT : 0;
    }
    return 0;
}

// The roll weight: quarters x 100, except the top of the pool - class
// spells, legendaries, the very-rare boons and the artifacts (card tiers 4-6)
// - which roll at Centurion.VioletHold.TopTierRollPercent of that (owner
// 2026-11-20: "i'm seeing the really powerful boons a little too much").
// Read at every draw, so `.reload config` retunes it for the next broker or
// shop card. Brokers and the shop share it.
uint32 GetOfferWeight(Offer const& offer)
{
    uint32 const quarters = GetOfferQuarters(offer);
    if (!quarters)
        return 0;
    if (GetRarityTier(offer) < 4)
        return quarters * 100;
    uint32 const percent = uint32(std::max<int32>(0, VioletHoldTuning::Int("TopTierRollPercent")));
    return std::max<uint32>(1, quarters * percent);
}

namespace
{
// RollOffers' draw, over only the offers `allowed` lets through, each at the
// weight `weigh` gives it.
template <typename Allowed, typename Weigh>
std::vector<Offer> RollOffersWhere(std::vector<Player const*> const& roster, uint8 count, bool commonBoonsOnly,
    Allowed const& allowed, Weigh const& weigh)
{
    // "Only rolls when it makes sense": something is in the pool while at
    // least one person on the team could take it. Two hunters and one who
    // already has Silencing Shot still leaves it rollable for the other.
    auto anyoneCan = [&roster, &allowed](Offer const& offer)
    {
        if (!allowed(offer))
            return false;
        for (Player const* member : roster)
            if (member && CanTake(member, offer) == PickResult::Ok && SuitsSpec(member, offer))
                return true;
        return false;
    };

    std::vector<Offer> pool;
    pool.reserve(uint8(Boon::Max) + CLASS_SPELL_COUNT + ITEM_GRANT_COUNT);

    for (uint8 i = 0; i < uint8(Boon::Max); ++i)
    {
        Offer offer{ Offer::Kind::Boon, i };
        if ((!commonBoonsOnly || kBoons[i].weight >= 8) && anyoneCan(offer))
            pool.push_back(offer);
    }
    for (uint8 i = 0; !commonBoonsOnly && i < CLASS_SPELL_COUNT; ++i)
    {
        Offer offer{ Offer::Kind::ClassSpell, i };
        if (anyoneCan(offer))
            pool.push_back(offer);
    }
    for (uint8 i = 0; !commonBoonsOnly && i < ITEM_GRANT_COUNT; ++i)
    {
        Offer offer{ Offer::Kind::Item, i };
        if (anyoneCan(offer))
            pool.push_back(offer);
    }

    // Weighted draw without replacement: each pick's odds are its weight over
    // the weight still in the pool.
    std::vector<Offer> picked;
    while (picked.size() < count && !pool.empty())
    {
        uint32 total = 0;
        for (Offer const& offer : pool)
            total += weigh(offer);
        if (!total)
            break;

        uint32 roll = urand(1, total);
        size_t chosen = 0;
        for (size_t i = 0; i < pool.size(); ++i)
        {
            uint32 const w = weigh(pool[i]);
            if (roll <= w)
            {
                chosen = i;
                break;
            }
            roll -= w;
        }

        picked.push_back(pool[chosen]);
        pool.erase(pool.begin() + chosen);
    }

    return picked;
}
}

std::vector<Offer> RollOffers(std::vector<Player const*> const& roster, uint8 count, bool commonBoonsOnly)
{
    // Brokers never sell the shop boons (CanTake refuses them without a shop
    // anyway; this keeps them out of a GM's mixed run too).
    return RollOffersWhere(roster, count, commonBoonsOnly, [](Offer const& offer)
    {
        return offer.kind != Offer::Kind::Boon || !IsShopOnlyBoon(Boon(offer.index));
    }, GetOfferWeight);
}

Optional<Offer> RollShopOffer(std::vector<Player const*> const& roster, std::vector<Offer> const& exclude)
{
    // Boon of Fortune, everybody's stacks together: rare and better cards
    // weigh FORTUNE_PCT_PER_STACK% more per stack.
    uint32 fortunePct = 0;
    for (Player const* member : roster)
        if (member)
            fortunePct += GetStacks(member, Boon::Fortune) * GetFortunePercentPerStack();

    std::vector<Offer> const rolled = RollOffersWhere(roster, 1, false, [&exclude](Offer const& offer)
    {
        if (offer.kind == Offer::Kind::Boon && IsBrokerOnlyBoon(Boon(offer.index)))
            return false;
        return std::find(exclude.begin(), exclude.end(), offer) == exclude.end();
    }, [fortunePct](Offer const& offer)
    {
        uint32 const weight = GetOfferWeight(offer);
        if (!fortunePct || GetRarityTier(offer) < 3)
            return weight;
        return uint32(uint64(weight) * (100 + fortunePct) / 100);
    });
    if (rolled.empty())
        return {};
    return rolled.front();
}

PickResult Take(Player* player, Offer offer)
{
    PickResult const check = CanTake(player, offer);
    if (check != PickResult::Ok)
        return check;

    if (offer.kind == Offer::Kind::ClassSpell)
    {
        ClassSpellInfo const& info = kClassSpells[offer.index];
        if (!TeachClassSpell(player, info))
            return PickResult::Failed;

        // Remembered in the persistent marker so a relog into the still-running
        // run can teach it again (RestoreTaughtSpells).
        RecordTaught(player, info.spellId);
        return PickResult::Ok;
    }

    if (offer.kind == Offer::Kind::Item)
    {
        ItemGrantInfo const& info = kItemGrants[offer.index];

        ItemPosCountVec dest;
        if (player->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, info.itemEntry, 1) != EQUIP_ERR_OK)
            return PickResult::NoRoom;

        Item* item = player->StoreNewItem(dest, info.itemEntry, true, GenerateItemRandomPropertyId(info.itemEntry));
        if (!item)
        {
            TC_LOG_ERROR("bg.battleground", "VioletHoldBoons::Take: could not create item {} for {}.",
                info.itemEntry, player->GetGUID().ToString());
            return PickResult::Failed;
        }

        // Soulbound whatever the row says. Thunderfury and Sulfuras are
        // bonding 0 here, and an unbound copy could be traded to a party
        // member, whose own strip would not know to take it back.
        item->SetBinding(true);

        // The archetype's enchant, as a permanent one. It is applied when the
        // item is equipped, exactly like a scroll would be.
        if (info.enchantId)
            item->SetEnchantment(PERM_ENCHANTMENT_SLOT, info.enchantId, 0, 0, player->GetGUID());
        item->SetState(ITEM_CHANGED, player);
        player->SendNewItem(item, 1, true, false);

        // The guid, not the entry: StripAll must never touch a Thunderfury the
        // character actually owns. Run-only items are found by entry instead.
        if (!info.runOnly)
            RecordGranted(player, offer.index, item->GetGUID());
        return PickResult::Ok;
    }

    BoonInfo const& info = kBoons[offer.index];

    if (info.boon == Boon::Level)
    {
        uint8 const oldLevel = player->GetLevel();

        // The marker goes on first, carrying the level being left behind in its
        // base amount, so a crash between the two calls can only ever be undone
        // in the player's favour.
        if (Aura* marker = player->GetAura(SPELL_BOON_LEVEL))
            marker->ModStackAmount(1);
        else
        {
            CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
            args.AddSpellBP0(int32(oldLevel));
            player->CastSpell(player, SPELL_BOON_LEVEL, args);
            if (!player->HasAura(SPELL_BOON_LEVEL))
            {
                TC_LOG_ERROR("bg.battleground", "VioletHoldBoons::Take: level marker {} did not apply to {}; not levelling.",
                    uint32(SPELL_BOON_LEVEL), player->GetGUID().ToString());
                return PickResult::Failed;
            }
        }

        player->GiveLevel(uint8(oldLevel + 1), /*borrowed*/ true);
        return PickResult::Ok;
    }

    uint8 const grantStacks = GetGrantStacks(info);
    uint8 const maxStacks = GetMaxStacks(info);
    uint32 const boonSpellId = GetBoonSpellFor(info.boon, player->GetClass());
    Aura* aura = player->GetAura(boonSpellId);
    uint8 const heldStacks = aura ? aura->GetStackAmount() : 0;
    uint8 const targetStacks = std::min<uint16>(uint16(heldStacks) + grantStacks, maxStacks);
    if (!aura)
    {
        player->CastSpell(player, boonSpellId, true);
        aura = player->GetAura(boonSpellId);
        if (!aura)
        {
            TC_LOG_ERROR("bg.battleground", "VioletHoldBoons::Take: boon spell {} did not apply to {}.",
                boonSpellId, player->GetGUID().ToString());
            return PickResult::Failed;
        }

        // The cast made stack one. Apply only the remainder up to the effective
        // cap, which also handles a live config change between picks.
        int32 const delta = int32(targetStacks) - int32(aura->GetStackAmount());
        if (delta)
            aura->ModStackAmount(delta);
    }
    else
    {
        int32 const delta = int32(targetStacks) - int32(aura->GetStackAmount());
        if (delta)
            aura->ModStackAmount(delta);
    }

    // Taken for the whole run, whatever becomes of the aura from here.
    bool const personalBrokerUnique = GetRunOf(player) && GetRunOf(player)->UsesPersonalBrokers()
        && (info.boon == Boon::SecondOpinion || info.boon == Boon::Crucible);
    if (IsRunUnique(info.boon) && !personalBrokerUnique)
        if (BattlegroundVHR* run = GetRunOf(player))
            run->ClaimRunUniqueBoon(offer.index);

    // Class boons that have to set something up the moment they are held
    // (the warrior's lit Overpower/Revenge).
    if (IsArtifact(info.boon))
        VioletHoldClassBoons::OnTaken(player);

    // Boons whose effect is not the aura itself.
    switch (info.boon)
    {
        case Boon::Greed:
            if (BattlegroundVHR* run = GetRunOf(player))
                run->AddBrokerBonusOffers(player, grantStacks);
            break;
        case Boon::Hoarder:
            if (BattlegroundVHR* run = GetRunOf(player))
                run->AddBonusBrokersPerWave(player, grantStacks);
            break;
        case Boon::Abundance:
            if (BattlegroundVHR* run = GetRunOf(player))
                run->AddBonusRunesPerWave(grantStacks);
            break;
        case Boon::SecondOpinion:
            if (BattlegroundVHR* run = GetRunOf(player))
                run->AddSecondOpinionCharges(player, 3);
            break;
        case Boon::Crucible:
            if (BattlegroundVHR* run = GetRunOf(player))
                run->EnableCrucible(player);
            break;
        case Boon::Bazaar:
            if (BattlegroundVHR* run = GetRunOf(player))
                for (uint8 i = 0; i < grantStacks; ++i)
                    run->AddShopSlot();
            break;
        case Boon::Safekeeping:
            if (BattlegroundVHR* run = GetRunOf(player))
            {
                run->GetShop().AddLockStacks(grantStacks);
                run->NotifyShopChanged();
            }
            break;
        case Boon::Fellowship:
            if (BattlegroundVHR* run = GetRunOf(player))
                for (uint8 i = 0; i < grantStacks; ++i)
                    run->RequestAlly(player);
            break;
        case Boon::Beastmaster:
            RefreshBeastmaster(player);
            break;
        case Boon::Healthstone:
        {
            // The record aura went on above; the stone itself now. Without
            // the stone the record would only block a later pick, so it goes.
            uint32 const entry = GetHealthstoneFor(player->GetLevel());
            ItemPosCountVec dest;
            Item* item = nullptr;
            if (entry && player->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, entry, 1) == EQUIP_ERR_OK)
                item = player->StoreNewItem(dest, entry, true);
            if (!item)
            {
                TC_LOG_ERROR("bg.battleground", "VioletHoldBoons::Take: could not create healthstone {} for {}.",
                    entry, player->GetGUID().ToString());
                player->RemoveAurasDueToSpell(boonSpellId);
                return PickResult::Failed;
            }
            item->SetBinding(true);
            item->SetState(ITEM_CHANGED, player);
            player->SendNewItem(item, 1, true, false);
            break;
        }
        default:
            break;
    }

    return PickResult::Ok;
}

char const* GetPickResultText(PickResult result)
{
    switch (result)
    {
        case PickResult::Ok:           return "Done.";
        case PickResult::WrongClass:   return "That is not something you can learn or use. Someone else in your party can.";
        case PickResult::AlreadyKnown: return "You already know that.";
        case PickResult::AtCap:        return "You already hold as much of that as you can.";
        case PickResult::LevelCeiling: return "You cannot be raised any higher.";
        case PickResult::TooLowLevel:  return "You are not yet ready for that.";
        case PickResult::NoRoom:       return "You have no room for that.";
        case PickResult::NoProficiency: return "You have not trained that kind of weapon.";
        default:                       return "The broker's offer fizzles.";
    }
}

void RememberHandsOnEntry(Player* player)
{
    if (!player)
        return;

    std::array<uint32, 3>& displaced = player->GetVioletHoldDisplacedWeapons();
    for (uint8 i = 0; i < 3; ++i)
    {
        Item* held = player->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND + i);
        displaced[i] = held && !IsGrantedItem(player, held) ? uint32(held->GetGUID().GetCounter()) : 0;
    }
}

void StripAll(Player* player)
{
    if (!player)
        return;

    // Levels first, while the marker still exists to say where "back" is.
    if (Aura const* marker = player->GetAura(SPELL_BOON_LEVEL))
    {
        if (AuraEffect const* eff = marker->GetEffect(EFFECT_0))
        {
            int32 const baseLevel = eff->GetBaseAmount();
            if (baseLevel > 0 && baseLevel < int32(player->GetLevel()))
                RollbackBorrowedLevels(player, uint8(baseLevel));
        }
    }

    // Whatever was spent in here that the levels above did not force out
    // was paid with points the character had anyway - it stays. Either way
    // the run's ledger is closed.
    player->ClearVioletHoldRunTalents();

    // Granted weapons go back, wherever they ended up (equipped, bags, bank).
    // Every copy of a run-only entry goes. There is only ever one, but the
    // loop costs nothing and the guard keeps it finite. Then the weapons the
    // character walked in with go back on - left empty, a hand stayed empty
    // (and the next tournament match dressed it in the class's template
    // weapon, which the player had never owned).
    bool handsChanged = false;
    for (uint8 i = 0; i < ITEM_GRANT_COUNT; ++i)
        for (uint8 guard = 0; guard < 8; ++guard)
        {
            Item* item = GetGrantedItem(player, i);
            if (!item)
                break;
            if (item->IsEquipped())
                handsChanged = true;
            player->DestroyItem(item->GetBagSlot(), item->GetSlot(), true);
            if (!kItemGrants[i].runOnly)
                break;
        }

    if (ReequipDisplacedWeapons(player))
        handsChanged = true;
    player->GetVioletHoldDisplacedWeapons().fill(0);

    // This runs as the character leaves for the world, and a client in the
    // middle of a world port keeps showing the weapon it last saw - Thunderfury
    // stayed in a rogue's hand after the run. Say the hands again on arrival.
    if (handsChanged)
        Tournament::RefreshVisualsAfterPort(player);

    // The broker's healthstone: run-only entries, so by entry (bags and worn).
    for (RunHealthstone const& stone : kRunHealthstones)
        for (uint8 guard = 0; guard < 8; ++guard)
        {
            Item* item = player->GetItemByEntry(stone.itemEntry);
            if (!item)
                break;
            player->DestroyItem(item->GetBagSlot(), item->GetSlot(), true);
        }

    // Taught class spells: ONLY the chains the knowledge marker says the broker
    // taught (read before the marker goes), top rank first so RemoveSpell's
    // own "unlearn higher ranks" recursion never surprises us. The dependent
    // flag alone is NOT proof of a broker teach - the core marks every lower
    // rank of a genuinely trained chain dependent too, and RemoveSpell on one
    // of those would climb the chain and delete the real top rank. So a chain
    // is also left alone if any known rank in it is non-dependent (a real
    // rank owns it); RecordTaught only ever happens on a chain with no known
    // rank at all, so a recorded chain is entirely the broker's.
    // Older knowledge markers can still record broker-taught Combustion.
    constexpr ClassSpellInfo retiredCombustion{ CLASS_MAGE, 11129, 0, 0, "Combustion" };
    MarkerSlots const taught = ReadKnowledge(player);
    for (uint32 tableSpellId : taught)
    {
        ClassSpellInfo const* info = tableSpellId == retiredCombustion.spellId ? &retiredCombustion : FindClassSpell(tableSpellId);
        if (!info)
            continue;

        std::vector<uint32> ids = AllIdsOf(*info);

        bool ownsRealRank = false;
        for (uint32 id : ids)
        {
            PlayerSpellMap const& spells = player->GetSpellMap();
            auto itr = spells.find(id);
            if (itr != spells.end() && itr->second.state != PLAYERSPELL_REMOVED && !itr->second.dependent)
            {
                ownsRealRank = true;
                break;
            }
        }
        if (ownsRealRank)
        {
            TC_LOG_ERROR("bg.battleground", "VioletHoldBoons::StripAll: {} owns a real rank of taught class spell {}; leaving the chain alone.",
                player->GetGUID().ToString(), tableSpellId);
            continue;
        }

        for (auto itr = ids.rbegin(); itr != ids.rend(); ++itr)
            if (IsTaughtByBroker(player, *itr))
                player->RemoveSpell(*itr, false, false);
    }

    // Class boons with state outside their aura (lit reactives, never-ending
    // totems) let go of it while the auras still say who held what.
    VioletHoldClassBoons::OnStripped(player);

    for (BoonInfo const& info : kBoons)
        player->RemoveAurasDueToSpell(info.spellId);
    for (uint32 id = SPELL_BOON_COOLDOWN_CLASS_FIRST; id <= SPELL_BOON_COOLDOWN_CLASS_LAST; ++id)
        player->RemoveAurasDueToSpell(id);
    // What the third batch's procs leave on the holder: a pending free cast
    // and the Divinity shield.
    for (uint32 id = SPELL_BOON_CLEARCAST_CLASS_FIRST; id <= SPELL_BOON_CLEARCAST_CLASS_LAST; ++id)
        player->RemoveAurasDueToSpell(id);
    player->RemoveAurasDueToSpell(SPELL_DIVINITY_SHIELD);
    player->RemoveAurasDueToSpell(SPELL_UNDYING_STATE);
    player->RemoveAurasDueToSpell(SPELL_ATONEMENT_EMPOWERED);
    player->RemoveAurasDueToSpell(SPELL_KNOWLEDGE_MARKER);
    player->RemoveAurasDueToSpell(SPELL_CACHE_MARKER);
    // A wave event's aura (Blood Moon, Quicksilver...) never leaves the Hold.
    BattlegroundVHR::RemoveWaveEventAuras(player);

    // The Beastmaster blessing rides on the pets, not the player.
    RefreshBeastmaster(player);
}

void RestoreTaughtSpells(Player* player)
{
    if (!player)
        return;

    for (uint32 tableSpellId : ReadKnowledge(player))
    {
        ClassSpellInfo const* info = FindClassSpell(tableSpellId);
        if (!info)
            continue;

        // The marker is per character, so a class mismatch means bad data.
        if (info->classId != player->GetClass())
            continue;

        // Already there (a relog while the run kept the spell somehow, or a
        // real rank picked up since) - leave it alone.
        if (KnowsAny(player, *info))
            continue;

        TeachClassSpell(player, *info);
    }
}

// Gear put on while the borrowed levels lasted is still worn after they go:
// the level drop checks nothing. It kept working (stats and all) until the
// next login, where _LoadInventory refused it and posted it back as "problems
// with equipping item(s)". Take it off now - into the bags, or by post when
// they are full. The broker's own weapons are left where they are: StripAll
// destroys them next, and a posted run-only legendary would escape that.
static void UnequipAboveLevel(Player* player)
{
    std::array<Item*, ITEM_GRANT_COUNT> granted{};
    for (uint8 i = 0; i < ITEM_GRANT_COUNT; ++i)
        granted[i] = GetGrantedItem(player, i);

    for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
    {
        Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
        if (!item || player->GetLevel() >= item->GetTemplate()->RequiredLevel)
            continue;
        if (std::find(granted.begin(), granted.end(), item) != granted.end())
            continue;

        ItemPosCountVec dest;
        if (player->CanStoreItem(NULL_BAG, NULL_SLOT, dest, item, false) == EQUIP_ERR_OK)
        {
            player->RemoveItem(INVENTORY_SLOT_BAG_0, slot, true);
            player->StoreItem(dest, item, true);
            ChatHandler(player->GetSession()).PSendSysMessage("%s is above your level now and was put in your bags.", item->GetTemplate()->Name1.c_str());
            continue;
        }

        player->MoveItemFromInventory(INVENTORY_SLOT_BAG_0, slot, true);
        CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
        item->DeleteFromInventoryDB(trans);
        item->SaveToDB(trans);
        ChatHandler(player->GetSession()).PSendSysMessage("%s is above your level now and your bags are full, so it was sent to your mailbox.", item->GetTemplate()->Name1.c_str());
        MailDraft(item->GetTemplate()->Name1, "Your bags were full when you left the Violet Hold, so this came back by post.")
            .AddItem(item)
            .SendMailTo(trans, player, MailSender(player, MAIL_STATIONERY_GM), MAIL_CHECK_MASK_COPIED);
        CharacterDatabase.CommitTransaction(trans);
    }
}

void RollbackBorrowedLevels(Player* player, uint8 baseLevel)
{
    if (!player || !baseLevel || baseLevel >= player->GetLevel())
        return;

    // Talents first, so the level drop below never finds points over budget.
    UndoRunTalentsFor(player, baseLevel);
    player->GiveLevel(baseLevel, /*borrowed*/ true);
    UnequipAboveLevel(player);
}

uint8 GetBaseLevel(Player const* player)
{
    if (!player)
        return 0;

    if (Aura const* marker = player->GetAura(SPELL_BOON_LEVEL))
        if (AuraEffect const* eff = marker->GetEffect(EFFECT_0))
            if (eff->GetBaseAmount() > 0 && eff->GetBaseAmount() < int32(player->GetLevel()))
                return uint8(eff->GetBaseAmount());

    return player->GetLevel();
}

void ReturnBorrowedLevels(Player* player)
{
    if (!player)
        return;

    uint8 const baseLevel = GetBaseLevel(player);
    if (baseLevel < player->GetLevel())
        RollbackBorrowedLevels(player, baseLevel);

    // The marker goes too, and only after the rollback (its removal script
    // then finds nothing left to undo). Left on, it would still name the
    // pre-boon level after the payout had levelled the character for real,
    // and StripAll would take that earned level away as if it were borrowed.
    player->RemoveAurasDueToSpell(SPELL_BOON_LEVEL);
}

void ShareOverflow(HealInfo const& healInfo)
{
    Unit* healer = healInfo.GetHealer();
    Unit* originalTarget = healInfo.GetTarget();
    SpellInfo const* originalSpell = healInfo.GetSpellInfo();
    if (!healer || !originalTarget || !originalSpell || originalSpell->Id == SPELL_BOON_OVERFLOW
        || BlocksHealing(originalTarget))
        return;

    Player* holder = healer->GetCharmerOrOwnerPlayerOrPlayerItself();
    BattlegroundVHR* run = GetRunOf(holder);
    if (!holder || !run || holder->GetBGTeam() != run->GetHumanTeam() || run->IsAlly(holder->GetGUID())
        || !holder->HasAura(SPELL_BOON_OVERFLOW))
        return;

    uint32 const landed = healInfo.GetHeal();
    uint32 const effective = healInfo.GetEffectiveHeal();
    if (landed <= effective)
        return;

    uint32 const amount = landed - effective;
    if (!amount)
        return;

    std::vector<Player const*> roster;
    run->CollectHumanPlayers(roster);
    Player* lowest = nullptr;
    for (Player const* candidateConst : roster)
    {
        Player* candidate = const_cast<Player*>(candidateConst);
        if (!candidate || candidate == originalTarget || !candidate->IsAlive() || !candidate->IsInWorld()
            || candidate->GetMap() != holder->GetMap() || !candidate->IsWithinDistInMap(holder, 40.0f)
            || candidate->GetHealth() >= candidate->GetMaxHealth())
            continue;

        if (!lowest || uint64(candidate->GetHealth()) * lowest->GetMaxHealth()
            < uint64(lowest->GetHealth()) * candidate->GetMaxHealth())
            lowest = candidate;
    }
    if (!lowest)
        return;

    SpellInfo const* overflowSpell = sSpellMgr->GetSpellInfo(SPELL_BOON_OVERFLOW);
    if (!overflowSpell)
        return;

    HealInfo overflow(holder, lowest, amount, overflowSpell, SPELL_SCHOOL_MASK_HOLY);
    holder->HealBySpell(overflow);
}

bool DestroyGrantedItemByGuidLow(Player* player, uint32 itemGuidLow)
{
    if (!player || !itemGuidLow)
        return false;

    Item* item = player->GetItemByGuid(ObjectGuid::Create<HighGuid::Item>(itemGuidLow));
    if (!item)
        return false;

    player->DestroyItem(item->GetBagSlot(), item->GetSlot(), true);
    return true;
}

void OnTalentLearnedInRun(Player* player, uint32 talentSpellId, uint32 previousRankSpellId)
{
    if (!player || !talentSpellId)
        return;
    player->RecordVioletHoldRunTalent(talentSpellId, previousRankSpellId);
}

void OnLogin(Player* player)
{
    if (!player)
        return;

    if (Battleground const* bg = player->GetBattleground())
    {
        if (bg->GetTypeID() == BATTLEGROUND_VHR)
        {
            // Back into the run: boons and levels came with the character;
            // the taught spells did not (dependent, never saved) - put them
            // back from the marker.
            RestoreTaughtSpells(player);

            // Boon of the Outrider is a spellmod now (was a dummy). A copy
            // saved by an older build carries the dummy's amount (2999) into
            // the spellmod slot, which would ADD three seconds. Re-cast so the
            // amounts come from the current DBC. Unique, so nothing is lost.
            if (player->HasAura(SPELL_BOON_MOUNT_SPEED))
            {
                player->RemoveAurasDueToSpell(SPELL_BOON_MOUNT_SPEED);
                player->CastSpell(player, SPELL_BOON_MOUNT_SPEED, true);
            }
            return;
        }
    }

    bool carrying = player->HasAura(SPELL_KNOWLEDGE_MARKER) || player->HasAura(SPELL_CACHE_MARKER)
        || player->HasAura(GetBoonSpellFor(Boon::Cooldown, player->GetClass()))
        || BattlegroundVHR::HasWaveEventAura(player);
    // The map limit on the run-only legendaries already deletes them at login
    // for a living character; a dead one keeps them until this sweep.
    for (ItemGrantInfo const& info : kItemGrants)
        if (info.runOnly && player->GetItemByEntry(info.itemEntry))
            carrying = true;
    if (GetRunHealthstone(player))
        carrying = true;
    for (BoonInfo const& info : kBoons)
        if (carrying || player->HasAura(info.spellId))
        {
            carrying = true;
            break;
        }

    if (!carrying)
        return;

    TC_LOG_DEBUG("bg.battleground", "VioletHoldBoons::OnLogin: {} logged in outside the Violet Hold carrying boons; stripping.",
        player->GetGUID().ToString());
    StripAll(player);
}

// Why `viewer` cannot take this offer, as a short suffix for the gossip line.
// The offers are SHARED by everyone at a broker, so a line that is useless to
// the reader (a warrior looking at a mage spell, or at a unique boon he has
// already taken) still has to be shown for whoever it does fit - it just says
// so rather than letting the player find out by clicking.
static char const* OfferBlockedSuffix(Player const* viewer, Offer offer)
{
    switch (CanTake(viewer, offer))
    {
        case PickResult::Ok:           return "";
        case PickResult::WrongClass:   return " - not for you";
        case PickResult::AlreadyKnown: return " - already yours";
        case PickResult::AtCap:        return " - already at your cap";
        case PickResult::LevelCeiling: return " - you can go no higher";
        case PickResult::TooLowLevel:  return " - not yet";
        case PickResult::NoRoom:       return " - your bags are full";
        case PickResult::NoProficiency: return " - weapon skill not trained";
        default:                       return "";
    }
}

std::string DescribeOffer(Player const* viewer, Offer offer)
{
    char const* blocked = OfferBlockedSuffix(viewer, offer);

    if (offer.kind == Offer::Kind::Item)
    {
        if (offer.index >= ITEM_GRANT_COUNT)
            return "?";
        ItemGrantInfo const& info = kItemGrants[offer.index];
        char const* name = info.name;
        if (ItemTemplate const* proto = sObjectMgr->GetItemTemplate(info.itemEntry))
            name = proto->Name1.c_str();
        // "Crusader", "Spell Damage +30", "+3% Hit" - the enchant's own name.
        SpellItemEnchantmentEntry const* enchant = sSpellItemEnchantmentStore.LookupEntry(info.enchantId);
        if (!enchant || !*enchant->Name[LOCALE_enUS])
            return Trinity::StringFormat("Take up {}{}", name, blocked);
        return Trinity::StringFormat("Take up {} (with {}){}", name, enchant->Name[LOCALE_enUS], blocked);
    }

    if (offer.kind == Offer::Kind::ClassSpell)
    {
        if (offer.index >= CLASS_SPELL_COUNT)
            return "?";
        ClassSpellInfo const& info = kClassSpells[offer.index];
        char const* className = "?";
        if (ChrClassesEntry const* entry = sChrClassesStore.LookupEntry(info.classId))
            className = entry->Name[LOCALE_enUS];
        return Trinity::StringFormat("Learn {} ({}){}", info.name, className, blocked);
    }

    if (offer.index >= uint8(Boon::Max))
        return "?";

    BoonInfo const& info = kBoons[offer.index];
    uint8 const held = GetStacks(viewer, info.boon);
    uint8 const maxStacks = GetMaxStacks(info);

    // Artifacts are one-stack: "Boon of the Juggernaut (artifact): ...".
    if (IsArtifact(info.boon))
        return Trinity::StringFormat("{} (artifact): {}{}", info.name, info.summary, blocked);

    if (BattlegroundVHR const* run = GetRunOf(viewer); run && run->UsesPersonalBrokers())
        switch (info.boon)
        {
            case Boon::Greed:
                return Trinity::StringFormat("{}: extra option at each of your brokers [{}/{}]{}", info.name,
                    uint32(held), uint32(maxStacks), blocked);
            case Boon::Hoarder:
                return Trinity::StringFormat("{}: an extra private broker after every wave [{}/{}]{}", info.name,
                    uint32(held), uint32(maxStacks), blocked);
            case Boon::SecondOpinion:
                return Trinity::StringFormat("{}: three whole-hand rerolls for your brokers{}", info.name, blocked);
            case Boon::Crucible:
                return Trinity::StringFormat("{}: a deathless wave calls you an extra common-boon broker{}", info.name, blocked);
            default:
                break;
        }

    uint8 const grantStacks = GetGrantStacks(info);
    switch (info.boon)
    {
        case Boon::MountSpeed:
        case Boon::Phoenix:
        case Boon::Overkill:
        case Boon::Communion:
        case Boon::Multitudes:
        case Boon::Deliverance:
        case Boon::Inheritance:
        case Boon::Kinship:
        case Boon::FocusFire:
        case Boon::Herald:
        case Boon::PackLeader:
        case Boon::Undying:
        case Boon::Atonement:
        case Boon::Gale:
        case Boon::Overflow:
        case Boon::SecondOpinion:
        case Boon::Crucible:
            return Trinity::StringFormat("{}: {}{}", info.name, info.summary, blocked);
        case Boon::Usurer:
            return Trinity::StringFormat("{}: {}{}", info.name, GetUsurerSummary(), blocked);
        case Boon::Level:
            return Trinity::StringFormat("{}: +1 {}{}", info.name, info.summary, blocked);
        case Boon::Healthstone:
        {
            // Named for the reader's level: "Everlasting Major Healthstone".
            char const* stone = "a healthstone";
            if (ItemTemplate const* proto = sObjectMgr->GetItemTemplate(GetHealthstoneFor(viewer ? viewer->GetLevel() : 0)))
                stone = proto->Name1.c_str();
            return Trinity::StringFormat("{}: {}, {}{}", info.name, stone, info.summary, blocked);
        }
        case Boon::Greed:
        case Boon::Fellowship:
        case Boon::Menagerie:
        case Boon::Abundance:
            return Trinity::StringFormat("{}: {} [{}/{}]{}", info.name, info.summary, uint32(held), uint32(maxStacks), blocked);
        case Boon::Tempo:
            // "[250/500 ms]", not the default's "[2/4 ms]".
            return Trinity::StringFormat("{}: {} ms {} [{}/{} ms]{}", info.name,
                uint32(grantStacks) * TEMPO_MS_PER_STACK, info.summary,
                uint32(held) * TEMPO_MS_PER_STACK, uint32(maxStacks) * TEMPO_MS_PER_STACK, blocked);
        default:
        {
            uint32 const perStack = DisplayPerStack(info.boon);
            return Trinity::StringFormat("{}: +{}{} {} [{}/{}{}]{}", info.name, uint32(grantStacks) * perStack, info.unit,
                info.summary, uint32(held) * perStack, uint32(maxStacks) * perStack, info.unit, blocked);
        }
    }
}

int32 GetCcDurationReductionPct(Unit const* target, uint32 mechanicMask)
{
    if (!(mechanicMask & CC_MECHANIC_MASK))
        return 0;
    return AmountOf(target, SPELL_BOON_CC_DURATION, 95);
}

int32 GetMountCastTimeReductionMs(Unit const* caster)
{
    return AmountOf(caster, SPELL_BOON_MOUNT_SPEED, 3000);
}

bool AllowsMountingInCombat(Unit const* caster)
{
    return caster && caster->HasAura(SPELL_BOON_MOUNT_SPEED);
}

int32 GetRageGenerationPct(Unit const* unit)
{
    return AmountOf(unit, SPELL_BOON_RAGE_GEN, 100);
}

uint32 GetCombatDropReductionMs(Unit const* unit)
{
    return uint32(AmountOf(unit, SPELL_BOON_RESPITE, RESPITE_MAX_SECONDS)) * IN_MILLISECONDS;
}

int32 ApplyGlobalCooldownReduction(Unit const* caster, int32 gcd)
{
    // Off-GCD spells (0) and anything already at the floor are left exactly
    // as they are: a cut must never raise a GCD or invent one.
    if (!caster || gcd <= TEMPO_FLOOR_MS)
        return gcd;

    // Read off the STACK COUNT, not the effect amount: the stack count is all
    // the client gets, and both sides have to land on the same number.
    Aura const* tempo = caster->GetAura(SPELL_BOON_TEMPO);
    if (!tempo)
        return gcd;

    int32 const cut = std::min<int32>(int32(tempo->GetStackAmount()) * TEMPO_MS_PER_STACK, TEMPO_MAX_MS);
    return std::max<int32>(TEMPO_FLOOR_MS, gcd - cut);
}

// --- second batch ------------------------------------------------------------

namespace
{
// Living hostile units within `radius` of `around` that `attacker` may hit,
// excluding `around` itself. Behind-the-gate wave clones are NON_ATTACKABLE
// during preparation and fall out through IsValidAttackTarget.
std::vector<Unit*> HostilesAround(Unit* around, Unit* attacker, float radius)
{
    std::vector<Unit*> out;
    if (!around || !attacker || !around->IsInWorld())
        return out;

    std::list<Unit*> found;
    Trinity::AnyUnfriendlyUnitInObjectRangeCheck check(around, attacker, radius);
    Trinity::UnitListSearcher<Trinity::AnyUnfriendlyUnitInObjectRangeCheck> searcher(around, found, check);
    Cell::VisitAllObjects(around, searcher, radius);

    for (Unit* unit : found)
        if (unit != around && unit->IsAlive() && attacker->IsValidAttackTarget(unit))
            out.push_back(unit);
    return out;
}

// The player who owns a boon-relevant unit: the player itself, or a pet's /
// guardian's owner (Overkill and Beastmaster count pet kills and pet stacks).
Player* BoonOwnerOf(Unit* unit)
{
    return unit ? unit->GetCharmerOrOwnerPlayerOrPlayerItself() : nullptr;
}

void ApplyBeastmasterBlessing(Player* owner, Unit* minion, uint8 stacks)
{
    if (!minion)
        return;

    // Dead pets are handled too: the blessing is death-persistent (so a pet
    // that dies keeps it for Revive Pet) and CAN_TARGET_DEAD (so a pet that
    // is dead at pick time gets it, and one that is dead at strip time loses
    // it). It is never saved to pet_aura (SPELL_ATTR0_CU_AURA_CANNOT_BE_SAVED,
    // pinned in SpellMgr::LoadSpellInfoCustomAttributes), so it cannot follow
    // a pet out of the Hold through the database.
    // "Pets and guardians": totems are neither, and their health is set by
    // the summon spell rather than by unit mods anyway.
    if (minion->IsTotem())
        return;

    bool changed = false;
    if (!stacks)
    {
        changed = minion->HasAura(SPELL_BEASTMASTER_BLESSING);
        if (changed)
            minion->RemoveAurasDueToSpell(SPELL_BEASTMASTER_BLESSING);
    }
    else
    {
        // AddAura rather than CastSpell: SetMinion runs before the summon is
        // added to its map, and an aura can be created on a not-yet-in-world
        // unit while a cast cannot target one. The stack count is the owner's,
        // so the pet's tooltip and numbers say the same thing the owner's boon
        // does.
        Aura* aura = minion->GetAura(SPELL_BEASTMASTER_BLESSING);
        if (!aura)
        {
            aura = owner->AddAura(SPELL_BEASTMASTER_BLESSING, minion);
            changed = aura != nullptr;
        }
        if (aura && aura->GetStackAmount() != stacks)
        {
            aura->SetStackAmount(stacks);
            changed = true;
        }
    }

    // Guardians (treants, elementals, mirror images, the Menagerie) and pets
    // that were not loaded from the database never get CanModifyStats, so a
    // percent aura changing on one that is already out only stores the
    // modifier - recompute so max health and melee damage actually move.
    // ONLY when the blessing itself moved: this also runs from SetMinion for
    // every pet on the realm whose owner holds no stacks, and must be a no-op
    // there. Fresh summons are covered by InitStatsForLevel.
    if (changed && minion->IsInWorld() && !minion->CanModifyStats())
        minion->UpdateAllStats();
}

struct MenagerieEntry
{
    uint32 entry;
    char const* name;
};

// Every one of these has a Guardian::InitStatsForLevel special case that
// scales it from the owner's attack/spell power, so a level-60 guardian hits
// like a level-60 guardian whoever summoned it. Water elementals and warlock
// demons are missing on purpose: they scale through pet_levelstats as PETS
// and would come out as bare creatures here.
MenagerieEntry const kMenagerie[] =
{
    { 1964,  "Treant" },
    { 29264, "Spirit Wolf" },
    { 19668, "Shadowfiend" },
    { 15352, "Greater Earth Elemental" },
    { 15438, "Greater Fire Elemental" },
    { 31216, "Mirror Image" }
};

// SummonProperties 61: Control ALLY, Title GUARDIAN. A plain guardian, so it
// never competes with the owner's real pet for the pet slot (SetMinion
// dismisses a different-entry "guardian pet", which the pet-control
// properties the class spells use would make every one of these).
constexpr uint32 MENAGERIE_SUMMON_PROPERTIES = 61;
}

bool TryPhoenixRescue(Unit* victim)
{
    Player* player = victim ? victim->ToPlayer() : nullptr;
    if (!player || !player->IsAlive() || !player->HasAura(SPELL_BOON_PHOENIX))
        return false;

    // Spent now, before the damage lands, so nothing between here and
    // CompletePhoenixRescue can spend it twice.
    player->RemoveAurasDueToSpell(SPELL_BOON_PHOENIX);
    return true;
}

namespace
{
// The run a party member holding the Undying boon or state is fighting in.
// Clones and allies are not the party, and the clock that ends the state
// belongs to the run - outside one, nothing would ever end it.
BattlegroundVHR* UndyingRunOf(Player const* player)
{
    BattlegroundVHR* run = GetRunOf(player);
    if (!run || player->GetBGTeam() != run->GetHumanTeam() || run->IsAlly(player->GetGUID()))
        return nullptr;
    return run;
}
}

bool TryUndying(Unit* victim)
{
    Player* player = victim ? victim->ToPlayer() : nullptr;
    if (!player || !player->IsAlive())
        return false;

    // Already Undying: whatever got through the immunity (a fall, lava)
    // is clamped too, and the clock that is already running decides.
    if (!player->HasAura(SPELL_BOON_UNDYING) && !player->HasAura(SPELL_UNDYING_STATE))
        return false;

    return UndyingRunOf(player) != nullptr;
}

void BeginUndying(Unit* victim)
{
    Player* player = victim ? victim->ToPlayer() : nullptr;
    if (!player || !player->IsAlive() || player->HasAura(SPELL_UNDYING_STATE))
        return;

    BattlegroundVHR* run = UndyingRunOf(player);
    if (!run)
        return;

    // Triggered: it is an aura the boon puts on, not a spell the holder can be
    // stopped from casting. Its own 31-sec duration is only the client's
    // countdown; the run's 30-sec clock ends it first and does the killing.
    player->CastSpell(player, SPELL_UNDYING_STATE, TRIGGERED_FULL_MASK);
    if (!player->HasAura(SPELL_UNDYING_STATE))
    {
        TC_LOG_ERROR("bg.battleground", "VioletHoldBoons::BeginUndying: {} did not take {}; they live on at 1 health.",
            player->GetGUID().ToString(), uint32(SPELL_UNDYING_STATE));
        return;
    }

    run->StartUndying(player, UNDYING_MS);
    if (WorldSession* session = player->GetSession())
        session->SendNotification("You refuse to die - for 30 seconds.");
}

bool BlocksHealing(Unit const* target)
{
    return target && target->GetTypeId() == TYPEID_PLAYER && target->HasAura(SPELL_UNDYING_STATE);
}

void CompletePhoenixRescue(Unit* victim)
{
    Player* player = victim ? victim->ToPlayer() : nullptr;
    if (!player || !player->IsAlive())
        return;

    player->SetHealth(std::max<uint32>(1, player->CountPctFromMaxHealth(PHOENIX_RESTORE_PCT)));
    if (player->GetMaxPower(POWER_MANA))
        player->SetPower(POWER_MANA, player->CountPctFromMaxPower(POWER_MANA, PHOENIX_RESTORE_PCT));

    player->CastSpell(player, SPELL_PHOENIX_VISUAL, TRIGGERED_FULL_MASK);
    if (WorldSession* session = player->GetSession())
        session->SendNotification("The phoenix rises!");
}

void OnKillingBlow(Unit* attacker, Unit* victim, uint32 overkill, SpellInfo const* spellProto)
{
    // Damage landing on a corpse (a second damage shield after the first one
    // killed the attacker) is not a killing blow, and neither is dying to
    // your own fall damage or Hellfire.
    if (!attacker || !victim || !overkill || attacker == victim || !victim->IsAlive())
        return;

    // Splash never splashes: a chain of overkills would otherwise recurse
    // through DealDamage until nothing in the room was left standing.
    if (spellProto && (spellProto->Id == SPELL_OVERKILL_DAMAGE || spellProto->Id == SPELL_RICOCHET_DAMAGE))
        return;

    Player* owner = BoonOwnerOf(attacker);
    if (!owner)
        return;

    if (!GetStacks(owner, Boon::Overkill))
        return;

    // Unique boon: the entire excess, on everyone in range.
    uint32 const splash = overkill;

    // Collected before any of it is dealt: a splash that kills may reshape the
    // neighbourhood mid-loop otherwise.
    std::vector<Unit*> targets = HostilesAround(victim, owner, OVERKILL_SPLASH_RADIUS);
    for (Unit* target : targets)
    {
        CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
        args.AddSpellBP0(int32(std::min<uint32>(splash, uint32(INT32_MAX))));
        owner->CastSpell(target, SPELL_OVERKILL_DAMAGE, args);
    }
}

void OnMinionAdded(Unit* owner, Unit* minion)
{
    Player* player = owner ? owner->ToPlayer() : nullptr;
    if (!player || !minion)
        return;

    // Unconditional: with no stacks this scrubs a stale blessing off a pet
    // that somehow arrived carrying one.
    ApplyBeastmasterBlessing(player, minion, GetStacks(player, Boon::Beastmaster));
    // Boon of the Alpha's pet blessing, the same way.
    VioletHoldClassBoons::OnMinionAdded(player, minion);
}

void RefreshBeastmaster(Player* player)
{
    if (!player)
        return;

    uint8 const stacks = GetStacks(player, Boon::Beastmaster);
    // Copy first: SetStackAmount / RemoveAuras may not touch the list, but a
    // dying totem in the middle of an aura update could. Only OWNED minions -
    // m_Controlled also holds charmed units (a mind-controlled wave clone),
    // which SetMinion never blessed and which must not walk away with it.
    std::vector<Unit*> controlled(player->m_Controlled.begin(), player->m_Controlled.end());
    for (Unit* unit : controlled)
        if (unit->GetTypeId() == TYPEID_UNIT && unit->GetOwnerGUID() == player->GetGUID())
            ApplyBeastmasterBlessing(player, unit, stacks);
}

void CopyBoonsTo(Player const* source, Player* target)
{
    if (!source || !target || source == target)
        return;

    auto copyOne = [source, target](uint32 spellId)
    {
        Aura const* held = source->GetAura(spellId);
        if (!held)
            return;

        Aura* copy = target->GetAura(spellId);
        if (!copy)
            copy = target->AddAura(spellId, target);
        if (copy)
            copy->SetStackAmount(held->GetStackAmount());
    };

    auto copiesAcross = [](Boon boon)
    {
        switch (boon)
        {
            // Bookkeeping the battleground does itself, for the party only.
            case Boon::Greed:
            case Boon::Hoarder:
            case Boon::Fellowship:
            case Boon::Abundance:
            case Boon::SecondOpinion:
            case Boon::Crucible:
            case Boon::Menagerie:
            // Calls copies onto the PARTY's side (BattlegroundVHR::
            // RequestReflection refuses anyone else) - nothing on a clone.
            case Boon::Multitudes:
            // The clone is built at the source's CURRENT level, borrowed
            // levels included, so the marker has nothing left to mark.
            case Boon::Level:
            // Alacrity lives in a per-class variant, not the table's id.
            case Boon::Cooldown:
            // The record aura is nothing without the stone, and a clone has
            // no bags worth filling.
            case Boon::Healthstone:
            // The party boons work for the party. On a wave clone Kinship
            // would count a whole wave of "allies"; on a reflection Herald,
            // Pack Leader and Inheritance would fire twice.
            case Boon::Inheritance:
            case Boon::Kinship:
            case Boon::FocusFire:
            case Boon::Herald:
            case Boon::PackLeader:
            // Its clock lives on the party's run, and TryUndying ignores
            // anyone who is not the party.
            case Boon::Undying:
            // Counts heals on the party's run - nothing on a clone.
            case Boon::Atonement:
                return false;
            default:
                // The class (artifact) boons never go onto a clone.
                return !IsArtifact(boon);
        }
    };

    for (BoonInfo const& info : kBoons)
        if (copiesAcross(info.boon))
            copyOne(info.spellId);

    // The clone shares the source's class, so the same variant fits.
    copyOne(GetBoonSpellFor(Boon::Cooldown, source->GetClass()));

    // Self-audit: anything the source holds that did not make it across is a
    // real defect (a refused AddAura, an immunity, a missing DBC row) and is
    // otherwise completely silent - the copy has no return value and the
    // players only find out by inspecting a clone mid-fight.
    for (BoonInfo const& info : kBoons)
        if (copiesAcross(info.boon) && source->HasAura(info.spellId) && !target->HasAura(info.spellId))
            TC_LOG_ERROR("bg.battleground", "VioletHoldBoons::CopyBoonsTo: boon {} ({}) did not copy from {} to clone {}.",
                info.spellId, info.name, source->GetGUID().ToString(), target->GetGUID().ToString());

    // Anything the clone already has out (its mirrored hunter pet) gets the
    // Beastmaster blessing the copy just handed it.
    RefreshBeastmaster(target);
}

void SummonMenagerie(Player* owner, uint8 count, std::vector<ObjectGuid>& out)
{
    if (!owner || !count || !owner->IsInWorld() || !owner->IsAlive())
        return;

    Map* map = owner->GetMap();
    SummonPropertiesEntry const* properties = sSummonPropertiesStore.LookupEntry(MENAGERIE_SUMMON_PROPERTIES);
    if (!map || !properties)
        return;

    for (uint8 i = 0; i < count; ++i)
    {
        MenagerieEntry const& pick = kMenagerie[urand(0, uint32(std::size(kMenagerie)) - 1)];

        Position pos = owner->GetNearPosition(3.0f, frand(0.0f, 2.0f * float(M_PI)));
        // Duration 0: they live until the battleground takes them down (or the
        // owner leaves the map, which unsummons everything it controls).
        TempSummon* summon = map->SummonCreature(pick.entry, pos, properties, 0, owner);
        if (!summon)
        {
            TC_LOG_ERROR("bg.battleground", "VioletHoldBoons::SummonMenagerie: could not summon {} ({}) for {}.",
                pick.name, pick.entry, owner->GetGUID().ToString());
            continue;
        }

        // A Title-GUARDIAN summon has no CharmInfo, and PetAI (and the
        // PetAI-derived pet scripts) bail out without one. Give it the charm
        // info and re-pick the AI: scripted entries keep their script, the
        // rest get PetAI so they follow the owner and take the owner's fights.
        summon->InitCharmInfo();
        if (summon->GetScriptId())
            summon->AIM_Initialize();
        else
            summon->AIM_Initialize(new PetAI(summon));
        summon->SetReactState(REACT_AGGRESSIVE);

        out.push_back(summon->GetGUID());
    }
}

// --- Party boons (2026-11-13) ------------------------------------------------

namespace
{
// Every player on the party's side of `run` who is in `ref`'s map: the real
// party, Fellowship champions and reflections. `humansOnly` keeps the real
// party (the GetHumanRoster rule: no transient sessions).
std::vector<Player*> PartySide(BattlegroundVHR const* run, WorldObject const& ref, bool livingOnly, bool humansOnly)
{
    std::vector<Player*> out;
    for (auto const& [guid, bgPlayer] : run->GetPlayers())
    {
        if (bgPlayer.Team != run->GetHumanTeam() || bgPlayer.OfflineRemoveTime)
            continue;
        Player* player = ObjectAccessor::GetPlayer(ref, guid);
        if (!player || !player->IsInWorld() || (livingOnly && !player->IsAlive()))
            continue;
        if (humansOnly && (!player->GetSession() || player->GetSession()->IsTransientPlayerSession()))
            continue;
        out.push_back(player);
    }
    return out;
}

// Kinship's count: the other players in the run holding Kinship too (owner
// 2026-11-20). Players only - Fellowship champions and reflections never
// carry it (copiesAcross).
uint32 CountOtherKinshipHolders(BattlegroundVHR const* run, Player const* holder)
{
    uint32 count = 0;
    for (Player const* member : PartySide(run, *holder, false, true))
        if (member != holder && member->HasAura(SPELL_BOON_KINSHIP))
            ++count;
    return count;
}

// Takes one ledger entry's stacks back off its heir.
void ReturnLent(Player* heir, InheritedStacks const& lent)
{
    if (!heir)
        return;
    if (Aura* aura = heir->GetAura(lent.spellId))
        aura->ModStackAmount(-int32(lent.stacks));   // to zero removes it
    if (BoonInfo const* info = FindBySpell(lent.spellId); info && info->boon == Boon::Beastmaster)
        RefreshBeastmaster(heir);
}
}

void PassInheritance(BattlegroundVHR* run, Player const* dead, std::vector<InheritedStacks>& ledger)
{
    if (!run || !dead || run->GetStatus() != STATUS_IN_PROGRESS || !dead->HasAura(SPELL_BOON_INHERITANCE))
        return;

    std::vector<Player*> heirs;
    for (Player* member : PartySide(run, *dead, true, true))
        if (member != dead)
            heirs.push_back(member);
    if (heirs.empty())
        return;

    bool passedAny = false;
    for (BoonInfo const& info : kBoons)
    {
        // Stacking, per-player boons only. Run-wide ones belong to the run
        // already; Ascension's stacks are levels, and the Menagerie's
        // guardians only come out as a wave opens.
        if (info.maxStacks <= 1 || RunHeld(dead, info.boon) >= 0 || info.boon == Boon::Level || info.boon == Boon::Menagerie)
            continue;

        uint8 const stacks = GetStacks(dead, info.boon);
        if (!stacks)
            continue;

        for (Player* heir : heirs)
        {
            if (!(info.classMask & heir->GetClassMask()))
                continue;

            // Alacrity's per-class variant is the HEIR's class.
            uint32 const spellId = GetBoonSpellFor(info.boon, heir->GetClass());
            Aura* aura = heir->GetAura(spellId);
            uint32 const before = aura ? aura->GetStackAmount() : 0;
            uint32 const after = std::min<uint32>(before + stacks, GetMaxStacks(info));
            if (after <= before)
                continue;

            if (!aura)
            {
                heir->CastSpell(heir, spellId, true);
                aura = heir->GetAura(spellId);
                if (!aura)
                    continue;
            }
            // The cast (if any) made stack one; ModStackAmount clamps to the DBC cap.
            int32 const delta = int32(after) - int32(aura->GetStackAmount());
            if (delta)
                aura->ModStackAmount(delta);

            ledger.push_back({ heir->GetGUID(), spellId, uint8(aura->GetStackAmount() - before) });
            passedAny = true;

            if (info.boon == Boon::Beastmaster)
                RefreshBeastmaster(heir);
        }
    }

    if (passedAny)
        for (Player* heir : heirs)
            if (WorldSession* session = heir->GetSession())
                session->SendNotification("%s's boons are yours until the wave ends.", dead->GetName().c_str());
}

void ReturnInheritance(std::vector<InheritedStacks>& ledger)
{
    for (InheritedStacks const& lent : ledger)
        ReturnLent(ObjectAccessor::FindPlayer(lent.heir), lent);
    ledger.clear();
}

void ReturnInheritanceOf(Player* heir, std::vector<InheritedStacks>& ledger)
{
    if (!heir)
        return;
    for (InheritedStacks const& lent : ledger)
        if (lent.heir == heir->GetGUID())
            ReturnLent(heir, lent);
    ledger.erase(std::remove_if(ledger.begin(), ledger.end(),
        [&heir](InheritedStacks const& lent) { return lent.heir == heir->GetGUID(); }), ledger.end());
}

int32 GetPartyDamageBonusPct(Unit const* attacker, Unit const* victim)
{
    // The holder's own damage; pets and totems are their own units.
    Player const* holder = attacker ? attacker->ToPlayer() : nullptr;
    if (!holder || !victim || victim == attacker)
        return 0;

    bool const kinship = holder->HasAura(SPELL_BOON_KINSHIP);
    bool const focusFire = holder->HasAura(SPELL_BOON_FOCUS_FIRE);
    if (!kinship && !focusFire)
        return 0;

    BattlegroundVHR const* run = GetRunOf(holder);
    if (!run || run->GetStatus() != STATUS_IN_PROGRESS || holder->GetBGTeam() != run->GetHumanTeam())
        return 0;

    int32 pct = 0;
    if (kinship)
        pct += KINSHIP_PCT_PER_HOLDER * int32(CountOtherKinshipHolders(run, holder));
    if (focusFire && run->WasHitByOtherAlly(victim->GetGUID(), holder->GetGUID(), GameTime::GetGameTimeMS(), FOCUS_FIRE_WINDOW_MS))
        pct += FOCUS_FIRE_PCT;
    return pct;
}

void NoteHit(Unit const* attacker, Unit const* victim)
{
    if (!attacker || !victim || attacker == victim)
        return;

    // A pet's or a totem's hit is its owner's.
    Player const* player = attacker->GetCharmerOrOwnerPlayerOrPlayerItself();
    if (!player)
        return;

    BattlegroundVHR* run = GetRunOf(player);
    if (!run || run->GetStatus() != STATUS_IN_PROGRESS || player->GetBGTeam() != run->GetHumanTeam())
        return;

    run->NoteHit(victim->GetGUID(), player->GetGUID(), GameTime::GetGameTimeMS());
}

namespace
{
// The real party members holding `spellId`.
std::vector<Player*> HoldersOf(BattlegroundVHR const* run, uint32 spellId)
{
    std::vector<Player*> out;
    for (auto const& [guid, bgPlayer] : run->GetPlayers())
    {
        if (bgPlayer.Team != run->GetHumanTeam() || bgPlayer.OfflineRemoveTime)
            continue;
        Player* player = ObjectAccessor::FindPlayer(guid);
        if (player && player->IsInWorld() && player->GetSession() && !player->GetSession()->IsTransientPlayerSession()
            && player->HasAura(spellId))
            out.push_back(player);
    }
    return out;
}
}

void SoundHerald(BattlegroundVHR* run)
{
    if (!run)
        return;

    // Everyone on the party's side, the holder included. Cast by each member
    // on themselves so distance and line of sight play no part.
    for (Player* holder : HoldersOf(run, SPELL_BOON_HERALD))
        for (Player* member : PartySide(run, *holder, true, false))
        {
            CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
            args.SetOriginalCaster(holder->GetGUID());
            member->CastSpell(member, SPELL_HERALD_CALL, args);
        }
}

// --- Spec boons and the Mana Surge rune (2026-11-14) -------------------------

bool IsCasterSpec(Player const* player)
{
    if (!player)
        return false;
    switch (player->GetClass())
    {
        case CLASS_MAGE:
        case CLASS_WARLOCK:
        case CLASS_PRIEST:
            return true;
        case CLASS_PALADIN:
        case CLASS_SHAMAN:
        case CLASS_DRUID:
            // Holy, Elemental, Restoration and Balance cast; Protection,
            // Retribution, Enhancement and Feral do not.
            return !(GetSpecRole(player) & (SPEC_MELEE | SPEC_TANK));
        default:
            return false;
    }
}

namespace
{
// A class spell the caster chose to cast, or one half of such a spell (Holy
// Shock, Penance) - never a proc, an item, a potion or the boons' own helpers.
bool IsOwnClassCast(SpellInfo const* spellInfo, bool triggered, bool byAura)
{
    return spellInfo->SpellFamilyName != SPELLFAMILY_GENERIC && !(triggered && byAura) && !spellInfo->IsPassive();
}

// Direct damage only: Atonement's charge multiplies the hit, so a pure DoT
// would spend it for nothing.
bool IsDirectDamageSpell(SpellInfo const* spellInfo)
{
    if (spellInfo->IsPositive())
        return false;
    for (SpellEffectInfo const& effect : spellInfo->GetEffects())
    {
        switch (effect.Effect)
        {
            case SPELL_EFFECT_SCHOOL_DAMAGE:
            case SPELL_EFFECT_HEALTH_LEECH:
            case SPELL_EFFECT_WEAPON_DAMAGE_NOSCHOOL:
            case SPELL_EFFECT_WEAPON_PERCENT_DAMAGE:
            case SPELL_EFFECT_WEAPON_DAMAGE:
            case SPELL_EFFECT_NORMALIZED_WEAPON_DMG:
                return true;
            default:
                break;
        }
    }
    return false;
}

bool IsHealingSpell(SpellInfo const* spellInfo)
{
    return spellInfo->HasEffect(SPELL_EFFECT_HEAL) || spellInfo->HasEffect(SPELL_EFFECT_HEAL_PCT)
        || spellInfo->HasAura(SPELL_AURA_PERIODIC_HEAL);
}
}

bool OnSpellCast(Unit* caster, SpellInfo const* spellInfo, bool triggered, bool byAura)
{
    Player* player = caster ? caster->ToPlayer() : nullptr;
    if (!player || !spellInfo || !player->HasAura(SPELL_BOON_ATONEMENT) || !IsOwnClassCast(spellInfo, triggered, byAura))
        return false;

    // The charge, spent by the next damaging spell.
    if (IsDirectDamageSpell(spellInfo))
    {
        if (!player->HasAura(SPELL_ATONEMENT_EMPOWERED))
            return false;
        player->RemoveAurasDueToSpell(SPELL_ATONEMENT_EMPOWERED);
        return true;
    }

    if (!IsHealingSpell(spellInfo))
        return false;

    // Heals count on the party's run, per wave; the fifth one charges it, and
    // only once a wave.
    BattlegroundVHR* run = GetRunOf(player);
    if (!run || player->GetBGTeam() != run->GetHumanTeam())
        return false;
    if (run->CountPerWave(SPELL_BOON_ATONEMENT, player->GetGUID()) != ATONEMENT_HEALS)
        return false;
    if (run->ClaimOncePerWave(SPELL_BOON_ATONEMENT, player->GetGUID()))
    {
        player->CastSpell(player, SPELL_ATONEMENT_EMPOWERED, TRIGGERED_FULL_MASK);
        // Big and unmistakable: the next damaging spell is the one.
        for (uint32 kit : ATONEMENT_ARMED_KITS)
            player->SendPlaySpellVisual(kit);
    }
    return false;
}

void OnSpellDamageDealt(Unit* caster, Unit* victim, SpellInfo const* spellInfo, bool triggered, bool byAura)
{
    if (!caster || !victim || caster == victim || !spellInfo || !caster->HasAura(SPELL_BOON_GALE))
        return;
    if (!victim->IsAlive() || !victim->IsInWorld() || !IsOwnClassCast(spellInfo, triggered, byAura))
        return;
    if (!roll_chance_i(int(GALE_CHANCE_PCT)))
        return;
    victim->KnockbackFrom(caster->GetPositionX(), caster->GetPositionY(), GALE_SPEED_XY, GALE_SPEED_Z);
}
}
