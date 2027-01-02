/*
 * Centurion: the Pet Garden (map 1700).
 *
 * A walled meadow where the companion pets a player has collected run free: they wander, chase each
 * other, swim and nap. The player pets them, picks fruit from five trees and feeds it to them, and
 * enters them in races and battles against other players' pets.
 *
 * Everybody has a garden of their own, a party shares its leader's, and the host can invite anybody by
 * name (SharedInstances.h: no instance saves, no locks). The pets of everyone inside are out together; a
 * pet obeys only its owner. Nothing about a visit is saved in the instance. What lasts is in the
 * characters database, made at the start when it is missing:
 *
 *   pet_garden       per character: the fruit in the basket, when each tree was last picked, the day of the last prize
 *   pet_garden_pet   per character and pet: its five skills, cups entered and won, the rank it goes for in each
 *                    kind of cup, whether it is asked out or kept home, when it will be rested again, the expedition it is on
 *   pet_garden_game  per character and game: the best score, and the fruit it has brought today
 *   pet_garden_shrine  the realm's addon pets: what each addon turned out to be, and who woke it first
 *   pet_garden_farm  per character and tile of their field: what grows there, how far it is and how long it stays wet; no row: weeds
 *   pet_garden_barn  per character: seeds, harvest and golden crops
 *   pet_garden_mark  per account: the day of the last depleted mark, and how many cups have paid on which day
 *
 *   pet_garden_group per character and number: a group of pets that is led together, by name
 *
 * A player can have many of one kind. The first is the one whose spell they know; an item that would teach it again brings another
 * (KnownCompanions.h), which has a key of its own (COPY) and a row in pet_garden_pet from the start. Pets grow (STAGES): one that has
 * learned and won enough becomes bigger when its owner says so, and stays it, out in the world too. That is for the looks alone.
 *
 * Mind control (Lead): the owner picks pets, one or a group, in the window of CENTURION_PetGardenControl.lua and sends them somewhere,
 * has them follow or stay. They go in ranks and arrive together.
 *
 * The five skills are Run, Swim, Fly, Power and Stamina, 0-100. Each fruit raises one. A kind of pet is
 * gifted in two of them (world table pet_garden_species) and gains more from those fruits. A race has a
 * leg for each skill, over ground made by tools/petgarden/garden.py: COURSES here follow COURSE and
 * TRAILS there. A drill (DRILLS) raises one skill more than a fruit does and lowers another a little; it
 * tires the pet, and a tired one learns less until it has slept it off, here or at home. In a battle (Bout) two pets face each other in the ring, near or far; energy fills with
 * time and pays for moves. Cups of rank E to S are the ladder in both; friendly ones cost and give nothing.
 *
 * The addon shrine (Shrine) wakes the player's addons as pets. An expedition (PLACES) takes a pet away for hours. Every prize of these is
 * fruit, a little silver, an ornament for the garden or a Random Pet: nothing that helps anybody in an arena or a battleground.
 *
 * The garden is for fun. What it earns for the world outside stays well below quests and battlegrounds: a full field (CROPS, FIELD)
 * about a gold a day, cups, games and expeditions some silver, and all of it together one depleted mark a day for an account (GiveMark).
 * Everybody has a field of their own on the same ground. Its objects are put up for one player and seen by nobody else
 * (GameObjectAI::IsSeenBy), and a click on a tile does what comes next there (Work). Plants grow only while the soil is wet.
 *
 * Six small games (GAMES), at the keeper: two are played in the garden (Hunt, Shell), four in windows of the client, which only
 * reports the score. So what a game brings is little and once a day, and a score is checked against the time it took.
 *
 * The windows are client modules (CENTURION_PetGarden.lua, CENTURION_PetGardenGames.lua). They talk over
 * CCGAME / CCGAMEREQ whispers with the verb PETG; the lines are described above Tell().
 *
 * All of a garden lives in its InstanceScript and runs on that map's thread.
 *
 * Off unless Centurion.PetGarden.Enable = 1.
 */

#include "PetGarden.h"
#include "CharacterCache.h"
#include "Chat.h"
#include "Config.h"
#include "Containers.h"
#include "Creature.h"
#include "CreatureAI.h"
#include "DBCStores.h"
#include "DatabaseEnv.h"
#include "GameObject.h"
#include "GameObjectAI.h"
#include "GameTime.h"
#include "InstanceScript.h"
#include "Item.h"
#include "Log.h"
#include "Mail.h"
#include "Map.h"
#include "Miscellaneous/DepletedMarks.h"
#include "Miscellaneous/KingsMenagerie.h"
#include "Miscellaneous/KnownCompanions.h"
#include "MapManager.h"
#include "MiscPackets.h"
#include "MotionMaster.h"
#include "MoveSpline.h"
#include "MoveSplineInit.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "QueryCallback.h"
#include "AsyncCallbackProcessor.h"
#include "Random.h"
#include "ScriptMgr.h"
#include "ScriptedCreature.h"
#include "AddonRequestRoutes.h"
#include "Group.h"
#include "SharedInstances.h"
#include "SocialMgr.h"
#include "TournamentMode.h"
#include "WorldSession.h"
#include "ScriptedGossip.h"
#include "SpellAuras.h"
#include "Playerbot/Pvp/PlayerbotResourceGovernor.h"
#include "StringConvert.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "StringFormat.h"
#include "TemporarySummon.h"
#include "WorldSession.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <limits>
#include <map>
#include <mutex>
#include <set>
#include <unordered_map>

namespace
{
    enum Ids : uint32
    {
        MAP_GARDEN          = 1700,

        NPC_KEEPER          = 925700,   // on the outside, and the one inside
        NPC_BARREL          = 925711,
        GO_FIRST_FRUIT      = 925701,   // ..925705, in the order of Skill
        GUID_FIRST_FRUIT    = 5925721,  // ..5925735, FRUIT_HANGING on each tree
        FRUIT_HANGING       = 3,
        GO_SHRINE           = 925706,
        GO_FIRST_ORNAMENT   = 925710,   // ..925721, in the order of ORNAMENTS
        GO_WEEDS            = 925730,
        GO_DRY_SOIL         = 925731,
        GO_WET_SOIL         = 925732,
        GO_FIRST_CROP       = 925733,   // ..925737, in the order of CROPS

        TEXT_OUTSIDE        = 925700,
        TEXT_INSIDE         = 925701,
        TEXT_HOW            = 925702,
        TEXT_OWN_PET        = 925703,
        TEXT_OTHER_PET      = 925704,
        TEXT_CHOOSE         = 925705,
        TEXT_RACE           = 925706,
        TEXT_BATTLE         = 925707,
        TEXT_VISITORS       = 925708,
        TEXT_TRAIN          = 925709,
        TEXT_PLACES         = 925710,
        TEXT_GAMES          = 925711,
        TEXT_FARM           = 925712,
        TEXT_PLANT          = 925713,
        TEXT_HARVEST        = 925714,

        SPELL_HEARTS        = 62011,    // Cosmetic - Love
        SPELL_ZZZ           = 55474,    // Cosmetic - Sleep Zzz
        SPELL_FIREWORK      = 62077,
        SPELL_WAKES         = 24171,    // Resurrection Impact Visual

        SOUND_EATS          = 45,
        SOUND_SPLASH        = 1090,
        SOUND_DIGS          = 1143,
        SOUND_COINS         = 120,
        SOUND_PICKED        = 1279,
        SOUND_RIGHT         = 878,
        SOUND_WRONG         = 847,
        SOUND_HORN          = 15881,    // the tournament's squires
        SOUND_GONG          = 12827,
        SOUND_CHEER         = 8571,

        FACTION_GARDEN      = 35
    };

    enum Skill : uint8 { RUN, SWIM, FLY, POWER, STAMINA, SKILLS };

    constexpr char const* SKILL_NAMES[SKILLS] = { "Run", "Swim", "Fly", "Power", "Stamina" };
    constexpr char const* FRUIT_NAMES[SKILLS] = { "orange", "melon", "pear", "apple", "banana" };
    constexpr char const* FRUITS_NAMES[SKILLS] = { "oranges", "melons", "pears", "apples", "bananas" };

    constexpr uint32 SKILL_MAX = 100;
    constexpr uint32 GAIN = 3;
    constexpr uint32 GAIN_GIFTED = 5;
    constexpr uint32 BASKET_MAX = 50;
    constexpr size_t LANES = 6;

    // Garden coordinates (x north, y west, yards from the middle) as in garden.py.
    constexpr float CENTRE = -800.0f / 3.0f;
    constexpr float WATER = -0.6f;
    constexpr float SWIM_DEPTH = 0.25f;
    Position const ARRIVAL(CENTRE - 46.0f, CENTRE + 17.0f, 1.6f, 5.9f);
    Position const HOME(-13225.6f, 222.3f, 33.24f, 4.26f);    // beside the keeper in front of the Gurubashi Arena
    constexpr uint32 HOME_MAP = 0;
    constexpr uint32 VISITORS_MAX = 10;                       // MapDifficulty.dbc says the same
    constexpr size_t PETS_ALWAYS = 12;                        // of each visitor find room, however many the others have brought
    G3D::Vector2 const RING(-14.0f, -6.0f);
    constexpr float RING_RADIUS = 8.0f;
    G3D::Vector2 const SHRINE(-34.0f, -17.0f);
    G3D::Vector2 const GATE(-49.0f, 18.0f);                   // where they leave for an expedition, and come back

    struct Leg
    {
        Skill skill;
        float pace;                                     // against running on the flat
        std::vector<G3D::Vector2> points;
        char const* leader;                             // what the keeper calls out when the first one starts it
    };

    struct Course
    {
        char const* name;
        std::vector<Leg> legs;
    };

    // Every course starts and ends at the flag.
    std::vector<Course> const COURSES =
    {
        { "Meadow Dash",
        {
            { RUN,   1.00f, { { -38, 6 }, { -30, 30 }, { -10, 42 } },                         nullptr },
            { RUN,   1.00f, { { -10, 42 }, { 2, 36 }, { 3, 20 } },                            "{} is first into the turn!" },
            { RUN,   1.00f, { { 3, 20 }, { -6, 13 }, { -24, 15 }, { -38, 6 } },               "{} leads on the way home!" }
        } },
        { "Pond Round",
        {
            { RUN,   1.00f, { { -38, 6 }, { -30, 30 }, { -10, 42 }, { 12, 42 }, { 24, 36 } }, nullptr },
            { SWIM,  0.90f, { { 24, 36 }, { 28, 30 }, { 28, -14 }, { 23, -22 } },             "{} is the first one into the water!" },
            { RUN,   1.00f, { { 23, -22 }, { 10, -9 }, { 0, 3 }, { -14, 7 }, { -38, 6 } },    "{} is out of the pond first!" }
        } },
        { "Cliff Climb",
        {
            { RUN,   1.00f, { { -38, 6 }, { -14, 7 }, { 0, 3 }, { 10, -9 }, { 23, -22 } },    nullptr },
            { POWER, 0.55f, { { 23, -22 }, { 15, -31 }, { 13, -40 } },                        "{} leads to the cliff!" },
            { RUN,   1.00f, { { 13, -40 }, { 0, -44 }, { -12, -44 } },                        "{} is up on the ledge!" },
            { FLY,   1.25f, { { -12, -44 }, { -38, -6 } },                                    "{} jumps first!" }
        } },
        { "Garden Tour",
        {
            { RUN,   1.00f, { { -38, 6 }, { -30, 30 }, { -10, 42 }, { 12, 42 }, { 24, 36 } }, nullptr },
            { SWIM,  0.90f, { { 24, 36 }, { 28, 30 }, { 28, -14 }, { 23, -22 } },             "{} is the first one into the water!" },
            { POWER, 0.55f, { { 23, -22 }, { 15, -31 }, { 13, -40 } },                        "{} leads to the cliff!" },
            { RUN,   1.00f, { { 13, -40 }, { 0, -44 }, { -12, -44 } },                        "{} is up on the ledge!" },
            { FLY,   1.25f, { { -12, -44 }, { -38, -6 } },                                    "{} jumps first!" }
        } },
        { "Grand Tour",
        {
            { RUN,   1.00f, { { -38, 6 }, { -30, 30 }, { -10, 42 }, { 2, 36 }, { 3, 20 } },   nullptr },
            { RUN,   1.00f, { { 3, 20 }, { -6, 13 }, { -24, 15 }, { -38, 6 } },               "{} leads the first lap!" },
            { RUN,   1.00f, { { -38, 6 }, { -30, 30 }, { -10, 42 }, { 12, 42 }, { 24, 36 } }, "{} starts the big lap in front!" },
            { SWIM,  0.90f, { { 24, 36 }, { 28, 30 }, { 28, -14 }, { 23, -22 } },             "{} is the first one into the water!" },
            { POWER, 0.55f, { { 23, -22 }, { 15, -31 }, { 13, -40 } },                        "{} leads to the cliff!" },
            { RUN,   1.00f, { { 13, -40 }, { 0, -44 }, { -12, -44 } },                        "{} is up on the ledge!" },
            { FLY,   1.25f, { { -12, -44 }, { -38, -6 } },                                    "{} jumps first!" }
        } }
    };

    // Training. Each skill has a drill, and each drill costs a little of another skill.
    struct Drill
    {
        char const* name;                               // in the menu, and in "is back from its ..." without the capital
        Skill costs;
        float speed;
        std::vector<G3D::Vector2> points;
        bool jump;                                      // off the ledge at the end
    };

    std::array<Drill, SKILLS> const DRILLS =
    {{
        { "Laps around the meadow",  POWER,   9.0f, { { -38, 6 }, { -30, 30 }, { -10, 42 }, { 2, 36 }, { 3, 20 }, { -6, 13 }, { -24, 15 }, { -38, 6 } },            false },
        { "Lengths in the pond",     RUN,     6.0f, { { 24, 36 }, { 28, 30 }, { 28, -14 }, { 28, 30 }, { 24, 36 } },                                               false },
        { "Jump off the ledge",      STAMINA, 8.0f, { { 10, -9 }, { 23, -22 }, { 15, -31 }, { 13, -40 }, { 0, -44 }, { -12, -44 } },                               true },
        { "Climbs up the cliff",     FLY,     6.0f, { { 10, -9 }, { 23, -22 }, { 15, -31 }, { 13, -40 }, { 15, -31 }, { 23, -22 }, { 15, -31 }, { 13, -40 }, { 15, -31 }, { 23, -22 }, { 10, -9 } }, false },
        { "Walk the long way round", SWIM,    7.5f, { { -38, 6 }, { -30, 30 }, { -10, 42 }, { 12, 42 }, { 24, 36 }, { 12, 42 }, { -10, 42 }, { -30, 30 }, { -38, 6 }, { -14, 7 }, { 0, 3 } }, false }
    }};
    G3D::Vector2 const LEDGE_LANDING(-38.0f, -6.0f);

    constexpr uint32 DRILL_GAIN = 6;
    constexpr uint32 DRILL_GAIN_GIFTED = 9;
    constexpr uint32 DRILL_LOSS = 2;
    constexpr uint32 DRILL_TIRES = 35;                  // of 100

    // How tired a pet is, and what that does to a drill.
    struct Mood
    {
        uint32 upTo;                                    // tiredness, of 100
        char const* name;
        int32 great;                                    // chance that it goes half as well again, and that it goes only half as well
        int32 poor;
    };

    constexpr std::array<Mood, 4> MOODS =
    {{
        { 25,  "rested",         30, 0 },
        { 50,  "a little tired", 12, 20 },
        { 74,  "tired",          0,  50 },
        { 100, "worn out",       0,  100 }              // it does not train at all
    }};
    constexpr int32 CHEERED_HELPS = 20;

    // The ladder of cups. LEVEL is what the others in a cup have in each skill, about.
    enum Kind : uint8 { RACES, BATTLES };
    constexpr char const* KIND_NAMES[2] = { "race", "battle" };
    constexpr uint8 RANKS = 6;
    constexpr uint32 CUP_SILVER = 5;                    // for rank E, twice that for D and so on,
    constexpr uint32 CUPS_A_DAY = 3;                    // for so many cups a day of an account
    constexpr uint8 RANK_OF_MARKS = 4;                  // A and S bring a depleted mark, if the day has had none
    constexpr uint32 GAME_SILVER = 3;                   // with each fruit that a game brings
    constexpr char const* RANK_NAMES[RANKS] = { "E", "D", "C", "B", "A", "S" };
    constexpr int32 RANK_LEVEL[RANKS] = { 4, 20, 36, 54, 72, 90 };
    constexpr uint8 RANK_COURSE[RANKS] = { 0, 1, 2, 3, 4, 4 };
    constexpr uint32 RANK_FRUIT = 5;                    // for winning a rank the first time

    // What makes a pet grow: its skills together, and CUP_GROWS for each of the first CUPS_GROW cups it has won.
    struct Stage
    {
        char const* name;
        uint32 from;
        float size;                                     // times its own
        float width;                                    // yards it has at least: a frog twice its size is still a small frog
    };

    constexpr std::array<Stage, 4> STAGES = {{ { "", 0, 1.0f, 0.0f }, { "big", 120, 1.5f, 1.0f }, { "huge", 260, 2.3f, 1.9f }, { "giant", 400, 3.5f, 3.0f } }};
    constexpr uint32 CUP_GROWS = 10;
    constexpr uint32 CUPS_GROW = 10;
    constexpr float WIDEST = 6.0f;                      // nobody grows beyond this, though everybody grows a little

    using Skills = std::array<uint32, SKILLS>;

    uint32 Total(Skills const& skills)
    {
        uint32 total = 0;
        for (uint32 skill : skills)
            total += skill;
        return total;
    }

    // ------------------------------------------------------------------------------------- what the realm knows

    struct Species
    {
        Skill first = RUN;
        Skill second = STAMINA;
        bool sleeps = false;                            // its model has a sleeping pose
    };

    // A kind of pet goes by its creature entry. The shrine's pets are one of a kind: their key has the top bit set.
    constexpr uint32 SHRINE_PET = 0x80000000;
    // One more of a kind: the entry with the number of the copy, 1.., above it.
    constexpr uint32 COPY = 1 << 20;
    constexpr uint32 COPIES_MOST = SHRINE_PET / COPY - 1;

    bool IsCopy(uint32 key) { return !(key & SHRINE_PET) && key >= COPY; }
    uint32 KindOf(uint32 key) { return key & SHRINE_PET ? key : key % COPY; }

    struct Companion
    {
        uint32 spell = 0;
        uint32 entry = 0;
        std::string name;
        uint32 key = 0;
    };

    std::string Lower(std::string text)
    {
        std::transform(text.begin(), text.end(), text.begin(), [](unsigned char letter) { return char(std::tolower(letter)); });
        return text;
    }

    // Whether others can be made to read it. The client's own list (NamesProfanity.dbc) lets the plainest words through. The one of
    // reserved names does not matter here: a pet may well be a Sir or a Lothar.
    bool IsClean(std::string const& name)
    {
        std::string letters;
        for (unsigned char sign : Lower(name))
            if (sign < 128 && std::isalpha(sign))
                letters += char(sign);
        for (char const* word : { "fuck", "shit", "cunt", "nigg", "faggot", "whore", "bitch", "hitler", "pussy", "penis", "vagina" })
            if (letters.find(word) != std::string::npos)
                return false;
        std::wstring wide;
        return Utf8toWStr(name, wide) && ValidateName(wide, LOCALE_enUS) != CHAR_NAME_PROFANE;
    }

    std::unordered_map<uint32 /*entry*/, Species> _species;
    std::unordered_map<uint32 /*spell*/, Companion> _companions;
    std::vector<uint32 /*spell*/> _companionSpells;
    std::map<uint32 /*entry*/, uint32 /*spell*/> _spellOf;

    // The great names of the world, a yard tall. Only the addon shrine has them (world table pet_garden_legend).
    struct Rarity
    {
        char const* name;
        char const* color;
        uint32 below;                                   // of a hundred addons, how many are of this kind or a better one
    };

    constexpr std::array<Rarity, 3> RARITIES = {{ { "rare", "ff0060c0", 100 }, { "epic", "ff8a20c8", 40 }, { "legendary", "ffc05000", 10 } }};

    struct Legend
    {
        std::string name;
        Species species;
        uint8 rarity = 0;
    };

    std::map<uint32 /*entry*/, Legend> _legends;

    bool Enabled() { return sConfigMgr->GetBoolDefault("Centurion.PetGarden.Enable", false, true); }
    // Of one player; 0 is as many as they have. Everybody's together stop at GardenMax(): each pet looks at all those around it when it
    // moves, so ten visitors with every pet there is would cost a hundred times what one of them does.
    uint32 MaxPets() { return uint32(std::max(sConfigMgr->GetIntDefault("Centurion.PetGarden.MaxPets", 232, true), 0)); }
    // While the realm's ticks are long: the two levels of the bots' governor (Playerbot.Governor.SoftUpdateTimeMs and HardUpdateTimeMs).
    using Pressure = playerbot::ResourcePressureLevel;
    uint32 MaxPetsAt(Pressure pressure)
    {
        uint32 const most = MaxPets() ? MaxPets() : std::numeric_limits<uint32>::max();
        if (pressure == Pressure::Normal)
            return most;
        return std::min(most, uint32(std::max(pressure == Pressure::Soft ? sConfigMgr->GetIntDefault("Centurion.PetGarden.MaxPetsSlow", 60, true)
            : sConfigMgr->GetIntDefault("Centurion.PetGarden.MaxPetsVerySlow", 12, true), 1)));
    }
    uint32 MaxOfKind() { return uint32(std::clamp(sConfigMgr->GetIntDefault("Centurion.PetGarden.MaxOfKind", 50, true), 1, int32(COPIES_MOST))); }
    uint32 CalmSeconds() { return uint32(std::clamp(sConfigMgr->GetIntDefault("Centurion.PetGarden.CalmSeconds", 60, true), 0, 3600)); }
    uint32 GardenMax() { return uint32(std::max(sConfigMgr->GetIntDefault("Centurion.PetGarden.MaxPetsTogether", 500, true), 0)); }
    uint32 FruitSeconds() { return uint32(std::clamp(sConfigMgr->GetIntDefault("Centurion.PetGarden.FruitMinutes", 120, true), 1, 10080)) * MINUTE; }
    uint32 FruitMax() { return uint32(std::clamp(sConfigMgr->GetIntDefault("Centurion.PetGarden.FruitPerTree", 3, true), 1, 20)); }
    uint32 RestSeconds() { return uint32(std::clamp(sConfigMgr->GetIntDefault("Centurion.PetGarden.RestMinutes", 240, true), 1, 10080)) * MINUTE; }
    uint32 WakesADay() { return uint32(std::clamp(sConfigMgr->GetIntDefault("Centurion.PetGarden.WakesADay", 1, true), 0, 1000)); }
    uint32 HourSeconds() { return uint32(std::clamp(sConfigMgr->GetIntDefault("Centurion.PetGarden.ExpeditionHour", 60, true), 0, 10080)) * MINUTE; }
    uint32 FarmHour() { return uint32(std::clamp(sConfigMgr->GetIntDefault("Centurion.PetGarden.FarmHourSeconds", int32(HOUR), true), 1, int32(DAY))); }
    uint32 GoldPercent() { return uint32(std::clamp(sConfigMgr->GetIntDefault("Centurion.PetGarden.GoldPercent", 100, true), 0, 1000)); }
    uint32 GoldenChance() { return uint32(std::clamp(sConfigMgr->GetIntDefault("Centurion.PetGarden.FarmGoldenPercent", 100, true), 0, 10000)); }
    uint32 PrizeItem() { return uint32(std::max(sConfigMgr->GetIntDefault("Centurion.PetGarden.PrizeItem", 204200, true), 0)); }

    Species SpeciesOfKind(uint32 entry)
    {
        auto itr = _species.find(entry);
        return itr != _species.end() ? itr->second : Species();
    }

    // ----------------------------------------------------------------------------------------- the addon shrine

    // An addon put into the shrine wakes as a pet, and the same addon wakes as the same pet for everybody. Everything about it comes
    // from the addon's name, but no two addons get the same legend: the first one to wake it settles it for the realm (characters
    // table pet_garden_shrine).
    struct ShrinePet
    {
        Companion companion;                            // its kind, under its own name and key
        std::string addon;
        std::string kind;
        std::string finder;
        Species species;
        uint8 rarity = 0;
        uint8 glow = 0;
        float scale = 1.0f;
        Skills skills = {};                             // what it knows when it wakes
    };

    struct Glow
    {
        char const* name;
        uint32 aura;
        uint32 more = 0;
    };

    // Light tints with particles: the game's "Glowy" auras of a strong colour paint the whole pet over.
    constexpr std::array<Glow, 8> GLOWS =
    {{
        { "", 0 }, { "fiery", 45457 }, { "frosty", 23116, 26388 }, { "fel", 40071 }, { "golden", 22580 }, { "shadowy", 45455 }, { "arcane", 45832 }, { "sparkling", 26388 }
    }};

    class Shrine
    {
    public:
        static constexpr size_t LONGEST = 64;

        static uint64 HashOf(std::string const& addon)
        {
            uint64 hash = 14695981039346656037ull;
            for (unsigned char letter : Lower(addon))
                hash = (hash ^ letter) * 1099511628211ull;
            return hash;
        }

        static uint32 KeyOf(std::string const& addon) { return SHRINE_PET | uint32(Mix(HashOf(addon), 0)); }

        ShrinePet const* Find(uint32 key)
        {
            std::lock_guard<std::mutex> guard(_lock);
            auto itr = _pets.find(key);
            return itr != _pets.end() ? &itr->second : nullptr;                 // never removed, so good for ever
        }

        void Load()
        {
            QueryResult result = CharacterDatabase.Query("SELECT pet, addon, name, entry, first, second, scale, glow, finder FROM pet_garden_shrine");
            if (!result)
                return;

            std::lock_guard<std::mutex> guard(_lock);
            do
            {
                Field* fields = result->Fetch();
                auto legend = _legends.find(fields[3].GetUInt32());
                if (legend == _legends.end())
                    continue;

                ShrinePet pet = Dream(fields[1].GetString(), legend->first);
                pet.companion.key = fields[0].GetUInt32();
                pet.companion.name = fields[2].GetString();
                pet.species.first = Skill(std::min<uint8>(fields[4].GetUInt8(), STAMINA));
                pet.species.second = Skill(std::min<uint8>(fields[5].GetUInt8(), STAMINA));
                pet.scale = fields[6].GetUInt32() / 100.0f;
                pet.glow = std::min<uint8>(fields[7].GetUInt8(), uint8(GLOWS.size() - 1));
                pet.finder = fields[8].GetString();
                _taken[legend->first].insert(pet.glow);
                _pets.emplace(pet.companion.key, pet);
            } while (result->NextRow());
        }

        ShrinePet const* Wake(std::string const& addon, std::string const& finder)
        {
            if (_legends.empty())
                return nullptr;

            uint32 const key = KeyOf(addon);
            std::lock_guard<std::mutex> guard(_lock);
            if (auto itr = _pets.find(key); itr != _pets.end())
                return &itr->second;

            uint32 const luck = Draw(HashOf(addon), 6, 100);
            uint8 rarity = 0;
            while (rarity + 1u < RARITIES.size() && luck < RARITIES[rarity + 1].below)
                ++rarity;

            // One that no other addon has: of its rarity, or else of any. When all are taken, one that glows as no other of its kind does.
            uint32 entry = Choose(addon, [&](uint32 kind, Legend const& legend) { return legend.rarity == rarity && !_taken.count(kind); });
            if (!entry)
                entry = Choose(addon, [&](uint32 kind, Legend const&) { return !_taken.count(kind); });
            if (!entry)
                entry = Choose(addon, [&](uint32 kind, Legend const& legend) { return legend.rarity == rarity && _taken[kind].size() < GLOWS.size(); });
            if (!entry)
                entry = Choose(addon, [&](uint32 kind, Legend const&) { return _taken[kind].size() < GLOWS.size(); });
            if (!entry)
                entry = Choose(addon, [](uint32, Legend const&) { return true; });

            ShrinePet pet = Dream(addon, entry);
            std::set<uint8>& glows = _taken[entry];
            for (size_t tries = 0; tries < GLOWS.size() && glows.count(pet.glow); ++tries)
                pet.glow = uint8((pet.glow + 1) % GLOWS.size());
            glows.insert(pet.glow);
            pet.finder = finder;
            CharacterDatabase.EscapeString(pet.addon);
            std::string name = pet.companion.name, by = finder;
            CharacterDatabase.EscapeString(name);
            CharacterDatabase.EscapeString(by);
            CharacterDatabase.Execute(Trinity::StringFormat("REPLACE INTO pet_garden_shrine (pet, addon, name, entry, first, second, scale, glow, finder, found) "
                "VALUES ({}, '{}', '{}', {}, {}, {}, {}, {}, '{}', NOW())", key, pet.addon, name, entry, uint32(pet.species.first), uint32(pet.species.second),
                uint32(std::lround(pet.scale * 100)), uint32(pet.glow), by).c_str());
            pet.addon = addon;
            return &_pets.emplace(key, pet).first->second;
        }

    private:
        static uint64 Mix(uint64 hash, uint64 salt)
        {
            uint64 mixed = hash + (salt + 1) * 0x9E3779B97F4A7C15ull;
            mixed = (mixed ^ (mixed >> 30)) * 0xBF58476D1CE4E5B9ull;
            mixed = (mixed ^ (mixed >> 27)) * 0x94D049BB133111EBull;
            return mixed ^ (mixed >> 31);
        }

        static uint32 Draw(uint64 hash, uint32 what, uint32 sides) { return uint32(Mix(hash, 1000000000ull + what) % sides); }

        // Each legend draws a number for this addon and the highest wins.
        template <class Fits>
        static uint32 Choose(std::string const& addon, Fits&& fits)
        {
            uint64 const hash = HashOf(addon);
            uint32 entry = 0;
            uint64 highest = 0;
            for (auto const& [kind, legend] : _legends)
                if (fits(kind, legend))
                    if (uint64 const number = Mix(hash, kind); !entry || number > highest)
                    {
                        highest = number;
                        entry = kind;
                    }
            return entry;
        }

        static ShrinePet Dream(std::string const& addon, uint32 entry)
        {
            uint64 const hash = HashOf(addon);
            auto draw = [&](uint32 what, uint32 sides) { return Draw(hash, what, sides); };
            Legend const& legend = _legends.at(entry);

            ShrinePet pet;
            pet.addon = addon;
            pet.companion.spell = _companionSpells.empty() ? 0 : _companionSpells.front();
            pet.companion.entry = entry;
            pet.kind = legend.name;
            pet.companion.key = KeyOf(addon);
            pet.companion.name = NameOf(addon, pet.kind);
            pet.species = legend.species;
            pet.rarity = legend.rarity;
            pet.scale = (92 + draw(3, 21)) / 100.0f;
            pet.glow = uint8(draw(4, 3) ? 0 : 1 + draw(5, GLOWS.size() - 1));
            for (uint8 skill = 0; skill < SKILLS; ++skill)
                pet.skills[skill] = skill == pet.species.first || skill == pet.species.second ? 10 + 5 * pet.rarity + draw(10 + skill, 11) : 3 * pet.rarity + draw(10 + skill, 9);
            return pet;
        }

        // "Prat-3.0_HighCPUUsageModules" is Prat-3.0, "Blizzard_GuildBankUI" is Guild Bank. One that says nothing goodly is called by its kind.
        static std::string NameOf(std::string addon, std::string const& kind)
        {
            constexpr std::string_view OWN = "blizzard_", UI = "UI";
            bool const own = Lower(addon).compare(0, OWN.size(), OWN) == 0;
            if (own)
                addon.erase(0, OWN.size());
            if (own && addon.size() > UI.size() && addon.compare(addon.size() - UI.size(), UI.size(), UI) == 0)
                addon.erase(addon.size() - UI.size());

            std::string name;
            bool letters = false;
            for (size_t i = 0; i < addon.size() && name.size() < 24; ++i)
            {
                unsigned char const letter = addon[i];
                bool const word = letter == '_' || letter == ' ';
                if (word && name.size() >= 8)
                    break;
                if (word || (own && i && std::isupper(letter) && std::islower(static_cast<unsigned char>(addon[i - 1]))))
                    if (!name.empty() && name.back() != ' ')
                        name += ' ';
                if (letter < 128 && (std::isalnum(letter) || ((letter == '-' || letter == '.' || letter == '\'') && !name.empty())))
                    name += char(letter);
                letters = letters || (letter < 128 && std::isalpha(letter));
            }
            while (!name.empty() && !std::isalnum(static_cast<unsigned char>(name.back())))
                name.pop_back();

            if (!letters || name.size() < 2 || !IsClean(name))
                return kind;
            name[0] = char(std::toupper(static_cast<unsigned char>(name[0])));
            return name;
        }

        std::mutex _lock;
        std::unordered_map<uint32 /*key*/, ShrinePet> _pets;
        std::map<uint32 /*entry*/, std::set<uint8 /*glow*/>> _taken;
    };

    Shrine _shrine;

    Companion const* CompanionOf(uint32 key)
    {
        if (key & SHRINE_PET)
        {
            ShrinePet const* pet = _shrine.Find(key);
            return pet ? &pet->companion : nullptr;
        }
        auto spell = _spellOf.find(KindOf(key));
        return spell != _spellOf.end() ? &_companions[spell->second] : nullptr;
    }

    Species SpeciesOf(uint32 key)
    {
        if (key & SHRINE_PET)
            if (ShrinePet const* pet = _shrine.Find(key))
                return pet->species;
        return SpeciesOfKind(KindOf(key));
    }

    // ------------------------------------------------------------------------------------------------ expeditions

    constexpr uint32 PLACE_SILVER_AN_HOUR = 2;          // on a good day
    constexpr int32 PLACE_MARK_CHANCE = 15;             // on a great one
    constexpr size_t STORIES = 7;
    constexpr size_t ORNAMENTS_EACH = 4;

    // A pet goes there for hours and brings back what it finds: fruit, a few coins, something for the garden, now and then a Random Pet.
    struct Place
    {
        char const* name;
        uint32 hours;
        Skill first;                                    // those who are good at these find more
        Skill second;
        uint32 fruit;
        int32 ornament;                                 // chance of one that is not in the garden yet
        int32 friends;                                  // chance of a Random Pet
        std::array<char const*, STORIES> stories;       // three of a great day, two of a good one, two of a poor one
    };

    std::array<Place, 3> const PLACES =
    {{
        { "the coral shore", 2, SWIM, STAMINA, 2, 30, 2,
        {
            "{} raced a school of fish around the reef and says that it won.",
            "{} dived off the pier until the fishermen clapped.",
            "{} rode a turtle all the way around the bay.",
            "{} followed a crab for an hour. The crab knew where the good fruit was.",
            "{} dug forty-one holes in the beach. There was something in the last one.",
            "{} sat under an umbrella the whole time and still got sand everywhere.",
            "{} was afraid of the waves, and later of a seagull too."
        } },
        { "the jungle hills", 4, POWER, RUN, 4, 45, 4,
        {
            "{} climbed the highest hill and stood up there like a king.",
            "{} outran a raptor. The raptor would like to do it again.",
            "{} pushed a boulder aside, and behind it was an old orchard.",
            "{} found a troll camp, was given dinner and left before anybody asked questions.",
            "{} got lost twice and found something both times.",
            "{} got stuck in a bush, and then in the bush behind that one.",
            "{} met a very loud frog and went the other way."
        } },
        { "the cloud isles", 8, FLY, STAMINA, 8, 70, 8,
        {
            "{} caught a warm wind and stayed up there until evening.",
            "{} jumped from cloud to cloud. One of them was a sheep.",
            "{} went up higher than the birds and came back with a cold nose.",
            "{} shared a cloud with an old owl, who talks a lot.",
            "{} counted the stars, fell asleep at nine hundred and began again.",
            "{} got dizzy on the first cloud and held on to it.",
            "{} was blown back by the wind three times."
        } }
    }};

    struct Ornament
    {
        char const* name;
        float x, y;                                     // garden coordinates
        float facing;
        float above;                                    // the ground
    };

    // Objects 925710.. in this order: four from each place. They stand in the garden of whoever found them.
    std::array<Ornament, PLACES.size() * ORNAMENTS_EACH> const ORNAMENTS =
    {{
        { "an old rowboat",       16.5f,  -9.0f, 0.9f, 0.0f },
        { "a great pearl",        12.0f,  20.0f, 0.0f, 0.0f },
        { "a ship's anchor",      10.0f,  -1.5f, 2.6f, 0.0f },
        { "a coral tree",         38.0f,  22.0f, 0.0f, 0.0f },
        { "a laughing tiki",     -33.0f,  43.0f, 5.4f, 0.0f },
        { "a troll gong",        -16.0f,  54.0f, 4.7f, 0.0f },
        { "a stone bear",        -44.0f, -17.0f, 0.5f, 0.0f },
        { "a giant drum",          0.0f,  54.0f, 4.7f, 0.0f },
        { "a moon lantern",      -52.0f,   8.0f, 0.0f, 0.0f },
        { "a globe",             -40.0f,  35.0f, 5.6f, 0.0f },
        { "a floating crystal",   22.0f,  46.0f, 0.0f, 0.0f },
        { "an elven fountain",   -14.0f,  30.0f, 0.0f, 0.0f }
    }};

    constexpr uint32 AWAY_MAX = 3;

    // ------------------------------------------------------------------------------------------------ small games

    enum GameNumber : uint8 { HIDE_AND_SEEK, BARRELS, MEMORY, HANDS, BOUNCE, BALL, GAMES };        // the client counts from 1

    struct Game
    {
        char const* menu;
        bool window;                                    // played in the client's, which reports the score
        uint32 seconds;                                 // it cannot be over sooner
        float perSecond;                                // nor can anybody score faster
        uint32 most;
        std::array<uint32, 3> levels;                   // the scores that bring one, two and three fruits
    };

    constexpr std::array<Game, GAMES> GAME =
    {{
        { "Hide and seek: how many can you find in two minutes?",     false, 0,  0.0f, 1000, { 2, 5, 8 } },
        { "Three barrels: which one is it in?",                       false, 0,  0.0f, 1000, { 1, 3, 5 } },
        { "Memory: seven pairs, and a pet that moves the cards.",     true,  8,  3.0f, 23,   { 1, 11, 16 } },
        { "Rock, Paper, Scissors: thirty seconds, ten cards.",        true,  25, 2.0f, 60,   { 4, 9, 14 } },
        { "Bounce: keep a pet in the air and catch the coins.",       true,  3,  3.0f, 150,  { 5, 15, 25 } },
        { "Ball: ten of one colour have to touch.",                   true,  8,  4.0f, 480,  { 10, 30, 60 } }
    }};

    struct GameRecord
    {
        uint32 best = 0;
        uint32 day = 0;                                 // unix time / 86400 of
        uint32 paid = 0;                                // the fruit it brought
    };

    struct HidingPlace
    {
        float x, y;
        char const* where;
    };

    std::array<HidingPlace, 20> const HIDING_PLACES =
    {{
        { 9, 24, "by the pond" }, { 12, -7, "by the pond" }, { 14, 34, "by the pond" }, { 20, 42, "by the pond" },
        { 24, 14, "in the water" }, { 34, -3, "in the water" }, { 22, -5, "in the water" },
        { 6, -43, "up on the ledge" }, { -5, -46, "up on the ledge" }, { 17, -47, "up on the ledge" }, { -9, -42, "up on the ledge" },
        { -25, -23, "under a fruit tree" }, { 10, 30, "under a fruit tree" }, { -29, 51, "under a fruit tree" }, { -48, -28, "under a fruit tree" }, { 8, -21, "under a fruit tree" },
        { -53, 3, "at the wall behind you, where you came in" }, { -51, 23, "at the wall behind you, where you came in" },
        { -13, 54, "at the wall on the far side of the big lawn" }, { 5, 54, "at the wall on the far side of the big lawn" }
    }};

    // ------------------------------------------------------------------------------------------------- the field

    struct Crop
    {
        char const* name;
        char const* names;
        char const* one;                                // of them, in a sentence
        Skill skill;                                    // what it raises in a pet, and how much
        uint32 gain;
        uint32 gainGifted;
        uint32 hours;                                   // on wet soil
        uint32 seed;                                    // what a seed costs, in copper
        uint32 price;                                   // and what the keeper pays for the harvest
        uint32 golden;                                  // percent
    };

    constexpr size_t CROPS_COUNT = 5;

    // A full field tended well earns about a gold a day, and about every other day a golden crop, whatever grows on it.
    constexpr std::array<Crop, CROPS_COUNT> CROPS =
    {{
        { "wheat",       "wheat",        "some wheat",  STAMINA, 1,  2,  6,   200,   450,   1 },
        { "sunflower",   "sunflowers",   "a sunflower", FLY,     2,  3,  24,  500,   1300,  4 },
        { "redberries",  "redberries",   "redberries",  RUN,     4,  6,  48,  1000,  2800,  8 },
        { "pumpkin",     "pumpkins",     "a pumpkin",   POWER,   6,  9,  96,  2000,  5600,  16 },
        { "moon lily",   "moon lilies",  "a moon lily", SWIM,    10, 15, 168, 3000,  9000,  30 }
    }};

    constexpr uint32 SEEDS_AT_ONCE = 4;
    constexpr uint32 BARN_MAX = 200;                    // of each
    constexpr uint32 WET_HOURS = 24;                    // that one watering lasts
    constexpr uint32 THIRSTY_HOURS = 12;                // it can be watered again when fewer are left

    // Four by three tiles, on the level ground garden.py made for them (FIELD there).
    constexpr size_t TILES = 12;
    G3D::Vector2 const FIELD(-26.0f, -34.0f);
    G3D::Vector2 PlaceOf(size_t tile) { return FIELD + G3D::Vector2((float(tile % 4) - 1.5f) * 2.8f, (float(tile / 4) - 1.0f) * 2.4f); }

    struct Tile
    {
        bool tilled = false;
        uint8 crop = 0;                                 // 1..; 0: nothing planted
        uint32 grown = 0;                               // seconds, up to
        uint32 counted = 0;                             // this unix time
        uint32 wet = 0;                                 // unix time at which it is dry again
        uint32 look = 0;                                // the soil object that is up
        ObjectGuid soil;
        ObjectGuid plant;

        uint32 Needs() const { return crop ? CROPS[crop - 1].hours * FarmHour() : 0; }
        bool Ripe() const { return crop && grown >= Needs(); }
        float Share() const { return crop ? std::min(float(grown) / float(Needs()), 1.0f) : 0.0f; }

        bool Thirsty() const
        {
            uint32 const now = uint32(GameTime::GetGameTime());
            return crop && !Ripe() && wet < now + THIRSTY_HOURS * FarmHour();
        }

        // Counts the time since the last look, as far as the soil was wet.
        void Grow()
        {
            uint32 const now = uint32(GameTime::GetGameTime());
            if (uint32 const until = std::min(now, wet); crop && until > counted)
                grown = std::min(grown + until - counted, Needs());
            counted = now;
        }
    };

    struct Farm
    {
        bool known = false;
        std::array<Tile, TILES> tiles;
        std::array<uint32, CROPS_COUNT> seeds = {};
        std::array<uint32, CROPS_COUNT> barn = {};
        uint32 golden = 0;
        uint32 markDay = 0;                             // the account's last mark
        uint32 cupDay = 0;                              // and its last day with a cup that paid,
        uint32 cups = 0;                                // with so many of them
        size_t sowing = CROPS_COUNT;                    // the seed they chose last,
        uint32 sowingUntil = 0;                         // which the next tiles get too until then
        uint32 help = 25 * IN_MILLISECONDS;             // until a pet looks for a dry tile
    };

    std::string Money(uint32 copper)
    {
        std::string text;
        if (copper >= GOLD)
            text = Trinity::StringFormat("{} gold", copper / GOLD);
        if (uint32 const silver = copper % GOLD / SILVER)
            text += Trinity::StringFormat("{}{} silver", text.empty() ? "" : " ", silver);
        if (uint32 const rest = copper % SILVER; rest || text.empty())
            text += Trinity::StringFormat("{}{} copper", text.empty() ? "" : " ", rest);
        return text;
    }

    // Everybody in the garden seeks together, and each finds for themself.
    struct Hunt
    {
        uint32 timer = 0;                               // left; 0: nobody plays
        uint32 clock = 0;                               // since it was asked for the one that is wanted
        bool hinted = false;
        std::map<ObjectGuid, size_t /*hiding place*/> hidden;
        ObjectGuid wanted;
        std::map<ObjectGuid /*player*/, uint32> found;
    };

    enum class ShellStage : uint8 { None, HopsIn, Shuffle, Guess, Reveal };

    // One pet, three barrels, one player.
    struct Shell
    {
        ShellStage stage = ShellStage::None;
        uint32 timer = 0;
        uint32 round = 1;
        uint32 swaps = 0;
        ObjectGuid player;
        ObjectGuid pet;
        std::array<ObjectGuid, 3> barrels;
        std::array<uint8, 3> at = { 0, 1, 2 };          // the place each barrel stands at
        uint8 holds = 0;                                // the barrel it is in
        bool right = false;
    };
    G3D::Vector2 const BARRELS_AT(-27.0f, 11.0f);
    constexpr float BARRELS_APART = 3.2f;
    constexpr uint32 ROUNDS_MAX = 10;

    // What people call their pets, for those of them who are online.
    class Nicknames
    {
    public:
        static constexpr size_t LONGEST = 16;

        void Set(ObjectGuid owner, uint32 key, std::string const& name)
        {
            std::lock_guard<std::mutex> guard(_lock);
            if (!name.empty())
                _names[owner][key] = name;
            else if (auto itr = _names.find(owner); itr != _names.end())
                itr->second.erase(key);
        }

        // Empty when it has none.
        std::string Of(ObjectGuid owner, uint32 key)
        {
            std::lock_guard<std::mutex> guard(_lock);
            if (auto itr = _names.find(owner); itr != _names.end())
                if (auto name = itr->second.find(key); name != itr->second.end())
                    return name->second;
            return std::string();
        }

        void Forget(ObjectGuid owner)
        {
            std::lock_guard<std::mutex> guard(_lock);
            _names.erase(owner);
        }

        // Letters, and a space, a hyphen or an apostrophe between two of them. Others read it, so it goes past the list of bad words.
        static bool IsGood(std::string const& name)
        {
            if (name.size() < 2 || name.size() > LONGEST)
                return false;

            bool letter = false;
            for (unsigned char sign : name)
            {
                bool const another = sign < 128 && std::isalpha(sign);
                if (!another && (!letter || (sign != ' ' && sign != '-' && sign != '\'')))
                    return false;
                letter = another;
            }
            return letter && IsClean(name);
        }

    private:
        std::mutex _lock;
        std::unordered_map<ObjectGuid, std::map<uint32 /*key*/, std::string>> _names;
    };

    Nicknames _nicknames;

    // How big the pets of those who are online have grown, which of them there are more than once, and who of those comes along.
    class Household
    {
    public:
        struct Member
        {
            uint8 stage = 0;
            bool walks = false;
        };

        void Open(ObjectGuid owner)
        {
            std::lock_guard<std::mutex> guard(_lock);
            _homes[owner];
        }

        void Forget(ObjectGuid owner)
        {
            std::lock_guard<std::mutex> guard(_lock);
            _homes.erase(owner);
        }

        void Set(ObjectGuid owner, uint32 key, Member const& member)
        {
            std::lock_guard<std::mutex> guard(_lock);
            if (auto home = _homes.find(owner); home != _homes.end())
                home->second[key] = member;
        }

        std::vector<uint32> CopiesOf(ObjectGuid owner)
        {
            std::lock_guard<std::mutex> guard(_lock);
            std::vector<uint32> copies;
            if (auto home = _homes.find(owner); home != _homes.end())
                for (auto const& [key, member] : home->second)
                    if (IsCopy(key))
                        copies.push_back(key);
            return copies;
        }

        // One more of this kind: its key, and how many there are with it. No key: there are as many as there can be, or, with none
        // at all, nobody has looked yet.
        std::pair<uint32 /*key*/, uint32 /*how many*/> Another(ObjectGuid owner, uint32 kind, uint32 most)
        {
            std::lock_guard<std::mutex> guard(_lock);
            auto home = _homes.find(owner);
            if (home == _homes.end())
                return { 0, 0 };

            uint32 number = 1, many = 1, free = 0;
            for (; number <= COPIES_MOST; ++number)
            {
                if (home->second.count(kind + number * COPY))
                    ++many;
                else if (!free)
                    free = number;
                if (free && number > free + most)
                    break;
            }
            if (!free || many >= most)
                return { 0, many };
            home->second[kind + free * COPY];
            return { kind + free * COPY, many + 1 };
        }

        // The one that comes when its owner calls this kind: who was asked to, or else the first.
        std::pair<uint32 /*key*/, Member> Walker(ObjectGuid owner, uint32 kind)
        {
            std::lock_guard<std::mutex> guard(_lock);
            auto home = _homes.find(owner);
            if (home == _homes.end())
                return { kind, Member() };
            for (auto const& [key, member] : home->second)
                if (member.walks && KindOf(key) == kind)
                    return { key, member };
            auto first = home->second.find(kind);
            return { kind, first != home->second.end() ? first->second : Member() };
        }

    private:
        std::mutex _lock;
        std::unordered_map<ObjectGuid, std::map<uint32 /*key*/, Member>> _homes;
    };

    Household _household;

    // Hearts over it, for a moment: the spell itself never ends.
    void Love(Creature* pet)
    {
        pet->CastSpell(pet, SPELL_HEARTS, true);
        if (Aura* hearts = pet->GetAura(SPELL_HEARTS))
        {
            hearts->SetMaxDuration(6000);
            hearts->SetDuration(6000);
        }
    }

    // Yards, of a creature with this look and scale.
    float WidthOf(uint32 displayId, float scale)
    {
        CreatureDisplayInfoEntry const* display = sCreatureDisplayInfoStore.LookupEntry(displayId);
        CreatureModelDataEntry const* model = display ? sCreatureModelDataStore.LookupEntry(display->ModelID) : nullptr;
        if (!model)
            return 0.0f;

        float widest = 0.0f;
        for (uint8 side = 0; side < 3; ++side)
            widest = std::max(widest, model->GeoBoxMax[side] - model->GeoBoxMin[side]);
        return widest * model->ModelScale * display->CreatureModelScale * scale;
    }

    // The scale of a pet of this stage that began with this one.
    float GrownScale(uint32 displayId, float scale, uint8 stage)
    {
        if (!stage || stage >= STAGES.size())
            return scale;

        float grows = STAGES[stage].size;
        if (float const width = WidthOf(displayId, scale); width > 0.0f)
        {
            // one that is wide already goes the rest of the way in equal steps
            float const widest = width + (WIDEST - width) * float(stage) / float(STAGES.size() - 1);
            grows = std::clamp(STAGES[stage].width / width, grows, 7.0f);
            grows = std::max(std::min(grows, widest / width), 1.0f + 0.12f * stage);
        }
        return scale * grows;
    }

    // The client asks for the name of a unit with a pet number instead of taking that of its kind. It keeps the answers by that
    // number, so the number comes from the name.
    void CallIt(Creature* pet, std::string const& name)
    {
        uint32 number = 2166136261u;
        for (unsigned char letter : name)
            number = (number ^ letter) * 16777619u;
        pet->SetName(name);
        pet->SetPetNumberForClient(number | 0x80000000);
        pet->SetPetNameTimestamp(1);
    }

    // Who is away for whom, to tell them wherever they are that a pet is back.
    class Expeditions
    {
    public:
        void Set(ObjectGuid owner, uint32 key, uint32 back)
        {
            std::lock_guard<std::mutex> guard(_lock);
            _away[owner][key] = back;
        }

        void Done(ObjectGuid owner, uint32 key)
        {
            std::lock_guard<std::mutex> guard(_lock);
            if (auto itr = _away.find(owner); itr != _away.end())
            {
                itr->second.erase(key);
                if (itr->second.empty())
                    _away.erase(itr);
            }
        }

        void Forget(ObjectGuid owner)
        {
            std::lock_guard<std::mutex> guard(_lock);
            _away.erase(owner);
        }

        // On the world thread. Nobody is disturbed in a match.
        void Announce()
        {
            std::lock_guard<std::mutex> guard(_lock);
            uint32 const now = uint32(GameTime::GetGameTime());
            for (auto owner = _away.begin(); owner != _away.end(); )
            {
                Player* player = ObjectAccessor::FindConnectedPlayer(owner->first);
                if (!player || !player->IsInWorld() || player->InBattleground() || player->IsBeingTeleported() || player->GetMapId() == MAP_GARDEN)
                {
                    ++owner;
                    continue;
                }

                for (auto pet = owner->second.begin(); pet != owner->second.end(); )
                {
                    if (pet->second > now)
                    {
                        ++pet;
                        continue;
                    }
                    if (Companion const* companion = CompanionOf(pet->first))
                    {
                        std::string const nick = _nicknames.Of(owner->first, pet->first);
                        ChatHandler(player->GetSession()).PSendSysMessage("%s is back from its expedition and waits for you in the Pet Garden.", (nick.empty() ? companion->name : nick).c_str());
                    }
                    pet = owner->second.erase(pet);
                }
                owner = owner->second.empty() ? _away.erase(owner) : std::next(owner);
            }
        }

    private:
        std::mutex _lock;
        std::unordered_map<ObjectGuid, std::map<uint32 /*key*/, uint32 /*back*/>> _away;
    };

    Expeditions _expeditions;

    // ---------------------------------------------------------------------------------- whose garden is which

    // One entry for each running copy of the map, and who is on the way to one. Written on the world
    // thread and by the gardens' own threads.
    class Gardens
    {
    public:
        struct Invitation
        {
            uint32 instance = 0;
            time_t until = 0;
        };

        uint32 Choose(Player* player, uint32 loginInstanceId)
        {
            std::lock_guard<std::mutex> guard(_lock);
            if (auto accepted = _accepted.find(player->GetGUID()); accepted != _accepted.end())
            {
                uint32 const instance = accepted->second.instance;
                _accepted.erase(accepted);
                if (_open.count(instance))
                    return instance;
            }

            // Back to where they logged out. The number alone does not say so: that of a closed garden is given out again.
            if (auto open = _open.find(loginInstanceId); open != _open.end() && open->second.been.count(player->GetGUID()) && HasRoom(loginInstanceId))
                return loginInstanceId;

            // The party leader's, then that of anybody in the party, then one's own. Not those nobody is in any more, they only wait to be closed.
            uint32 own = 0, friends = 0;
            Group const* group = player->GetGroup();
            for (auto const& [instance, open] : _open)
            {
                bool const mine = open.host == player->GetGUID();
                if ((!mine && (!group || !group->IsMember(open.host))) || !HasRoom(instance) || (!mine && !IsInUse(instance, open)))
                    continue;
                if (group && group->GetLeaderGUID() == open.host)
                    return instance;
                (mine ? own : friends) = instance;
            }
            return friends ? friends : own;
        }

        void Opened(ObjectGuid host, uint32 instance)
        {
            std::lock_guard<std::mutex> guard(_lock);
            _open[instance] = { host, GameTime::GetGameTime(), {} };
        }

        void Entered(Player const* player, uint32 instance)
        {
            std::lock_guard<std::mutex> guard(_lock);
            if (auto open = _open.find(instance); open != _open.end())
                open->second.been.insert(player->GetGUID());
        }

        // With those who are on their way there.
        bool IsFull(uint32 instance)
        {
            std::lock_guard<std::mutex> guard(_lock);
            return !HasRoom(instance);
        }

        void Closed(uint32 instance)
        {
            std::lock_guard<std::mutex> guard(_lock);
            _open.erase(instance);
        }

        ObjectGuid HostOf(uint32 instance)
        {
            std::lock_guard<std::mutex> guard(_lock);
            auto itr = _open.find(instance);
            return itr != _open.end() ? itr->second.host : ObjectGuid::Empty;
        }

        // False when this one was asked to the same garden moments ago.
        bool Invite(ObjectGuid guest, uint32 instance)
        {
            std::lock_guard<std::mutex> guard(_lock);
            Invitation& invitation = _invited[guest][instance];
            time_t const now = GameTime::GetGameTime();
            if (invitation.until > now + INVITE_SECONDS - INVITE_AGAIN_SECONDS)
                return false;
            invitation = { instance, now + INVITE_SECONDS };
            return true;
        }

        // Uses the invitation up; false when there is none, or it is too old, or the garden has closed.
        bool TakeInvitation(ObjectGuid guest, uint32 instance)
        {
            std::lock_guard<std::mutex> guard(_lock);
            auto invited = _invited.find(guest);
            if (invited == _invited.end())
                return false;
            auto itr = invited->second.find(instance);
            bool const good = itr != invited->second.end() && itr->second.until >= GameTime::GetGameTime() && _open.count(instance);
            if (itr != invited->second.end())
                invited->second.erase(itr);
            if (invited->second.empty())
                _invited.erase(invited);
            return good;
        }

        void Accept(ObjectGuid guest, uint32 instance)
        {
            std::lock_guard<std::mutex> guard(_lock);
            _accepted[guest] = { instance, GameTime::GetGameTime() + ON_THE_WAY_SECONDS };
        }

        void Refuse(ObjectGuid guest)
        {
            std::lock_guard<std::mutex> guard(_lock);
            _accepted.erase(guest);
        }

        // The way back is where they came from.
        void Remember(Player const* player)
        {
            std::lock_guard<std::mutex> guard(_lock);
            if (!player->GetMap()->Instanceable())
                _cameFrom[player->GetGUID()] = player->GetWorldLocation();
        }

        void SendBack(Player* player)
        {
            WorldLocation to(HOME_MAP, HOME);
            bool known = false;
            {
                std::lock_guard<std::mutex> guard(_lock);
                if (auto itr = _cameFrom.find(player->GetGUID()); itr != _cameFrom.end())
                {
                    to = itr->second;
                    known = true;
                    _cameFrom.erase(itr);
                }
            }

            // After a restart nobody remembers. The arena is home to tournament characters only.
            if (!known && !Tournament::IsTournamentCharacter(player))
                player->TeleportTo(player->m_homebindMapId, player->m_homebindX, player->m_homebindY, player->m_homebindZ, player->GetOrientation());
            else
                player->TeleportTo(to);
        }

    private:
        static constexpr int32 INVITE_SECONDS = 120;
        static constexpr int32 INVITE_AGAIN_SECONDS = 30;
        static constexpr int32 ON_THE_WAY_SECONDS = 60;

        struct Open
        {
            ObjectGuid host;
            time_t since = 0;
            std::set<ObjectGuid> been;                  // everybody who was in there
        };

        // Both on the world thread and under the lock.
        static uint32 Inside(uint32 instance)
        {
            Map const* map = sMapMgr->FindMap(MAP_GARDEN, instance);
            return map ? map->GetPlayersCountExceptGMs() : 0;
        }

        bool HasRoom(uint32 instance) const
        {
            time_t const now = GameTime::GetGameTime();
            return Inside(instance) + std::count_if(_accepted.begin(), _accepted.end(), [&](auto const& guest) { return guest.second.instance == instance && guest.second.until > now; }) < VISITORS_MAX;
        }

        // Its host may still be looking at the loading screen.
        static bool IsInUse(uint32 instance, Open const& open) { return Inside(instance) || open.since + ON_THE_WAY_SECONDS > GameTime::GetGameTime(); }

        std::mutex _lock;
        std::map<uint32 /*instance*/, Open> _open;
        std::unordered_map<ObjectGuid, std::map<uint32 /*instance*/, Invitation>> _invited;
        std::unordered_map<ObjectGuid, Invitation> _accepted;                                   // and on their way
        std::unordered_map<ObjectGuid, WorldLocation> _cameFrom;
    };

    Gardens _gardens;

    // To the client's module CENTURION_PetGarden.lua, fields split on '^':
    //   PETG:INVITE:<garden>^<host>                       "come and visit"; answered with PETG:ACCEPT:<garden>
    //   PETG:RING:<stage>^<yours>^<name 1>^<name 2>^<what>^<seconds>^<energy a second 1>^<2>
    //        stage 0 nothing, 1 waiting for another pet, 2 about to start, 3 fighting, 4 over; yours 1, 2, or 0 for a spectator
    //   PETG:STAT:<near 1|0>^<health 1>^<of>^<energy 1>^<health 2>^<of>^<energy 2>
    //   PETG:HIT:<who struck 1|2>^<move>^<damage, 0 dodged>
    //   PETG:END:<winner 1|2|0>
    //   PETG:SHRINE:<how many it wakes today>             the shrine's window; follows a WOKE line for each pet this player has from it
    //   PETG:WOKE:<addon>^<name>^<kind>^<creature>        one that is awake already
    //   PETG:WAKES:<addon>^<name>^<kind>^<creature>^<glow>^<first woken by>^<how many more today>    it wakes now
    //   PETG:CARD:<name>^<creature>^<place 1-3>^<how it went 1-3>^<story>^<what it brings>    back from an expedition
    //   PETG:GAME:<number>^<best so far>^<creature>^<name>    play this one now, with this pet
    //   PETG:SCORED:<number>^<score>^<best>^<what it brings, or nothing>
    //   PETG:CONTROL:<pet, or 0>                          the window of mind control, with this one picked; pets go by their keys, in hex
    //   PETG:PETS:0, then PETG:MY:<pet>^<spawn number>^<creature>^<stage 0-3>^<name>^<kind> for each that is out, PETG:SET:<group>^<1 first line|0 more>^<name>^<pet>,<pet>.. and PETG:LISTED:0
    //        again whenever it changes, for as long as the window is open
    // and from it: PETG:MINE:<1 window open|0 closed>, PETG:PICK:<1 these only|0 these too>^<pet>,<pet>.., and for those picked: PETG:SEND:<x>^<y>, PETG:FOLLOW:0,
    //   PETG:STAY:0, PETG:FREE:0, PETG:GROUP:<number>^<name>; PETG:UNGROUP:<number>
    // as well as: PETG:PLAY:<number>, PETG:SCORE:<number>^<score>, PETG:MOVE:<1 quick|2 strong|3 closer or further>, PETG:ACCEPT:<garden>, PETG:WAKE:<addon>
    void Tell(Player const* player, std::string const& line)
    {
        WorldPacket data;
        ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER, LANG_ADDON, ObjectGuid::Empty, ObjectGuid::Empty, "CCGAME\tPETG:" + line, 0);
        player->SendDirectMessage(&data);
    }

    uint32 Today() { return uint32(GameTime::GetGameTime() / DAY); }

    // ------------------------------------------------------------------------------------------- the lie of it

    float EllipseOf(float x, float y, float cx, float cy, float rx, float ry)
    {
        return std::hypot((x - cx) / rx, (y - cy) / ry);
    }

    G3D::Vector2 const LAWN(-20.0f, 15.0f);             // the open grass between start and pond

    bool OnLawn(float x, float y)
    {
        return EllipseOf(x, y, 0, 0, 57, 65) < 0.84f && EllipseOf(x, y, 30, 10, 17, 27) > 1.3f && y > -28.0f
            && std::hypot(x - RING.x, y - RING.y) > RING_RADIUS + 1.5f && std::hypot(x - SHRINE.x, y - SHRINE.y) > 4.0f;
    }

    // Where pets can be sent: the lawn and the pond, not the cliff, the ring or the shrine.
    G3D::Vector2 InReach(G3D::Vector2 at)
    {
        for (uint32 tries = 0; tries < 40 && !(EllipseOf(at.x, at.y, 0, 0, 57, 65) < 0.84f && at.y > -28.0f && std::hypot(at.x - RING.x, at.y - RING.y) > RING_RADIUS + 0.5f
            && std::hypot(at.x - SHRINE.x, at.y - SHRINE.y) > 3.0f); ++tries)
            at = at.lerp(LAWN, 0.1f);
        return at;
    }

    struct Trail
    {
        Movement::PointsArray points;
        bool swim = false;
        bool fly = false;
    };

    // Through the air, from here to the ground there.
    Trail Glide(Creature const* pet, G3D::Vector2 const& to)
    {
        G3D::Vector3 const from(pet->GetPositionX(), pet->GetPositionY(), pet->GetPositionZ());
        G3D::Vector3 const down(CENTRE + to.x, CENTRE + to.y, pet->GetMap()->GetHeight(pet->GetPhaseMask(), CENTRE + to.x, CENTRE + to.y, 30.0f, true, 60.0f));
        Trail glide;
        glide.fly = true;
        for (float part : { 0.0f, 0.2f, 0.45f, 0.7f, 1.0f })
            glide.points.push_back(from.lerp(down, part) + G3D::Vector3(0, 0, 7.0f * part * (1.0f - part) * (1.6f - part)));
        return glide;
    }

    // Straight lines along the ground through the given points, cut where they enter or leave the water.
    void LayTrails(Creature const* pet, std::vector<G3D::Vector2> const& through, std::deque<Trail>& out)
    {
        Trail trail;
        bool first = true;
        auto put = [&](float x, float y)
        {
            float const worldX = CENTRE + x, worldY = CENTRE + y;
            float z = pet->GetMap()->GetHeight(pet->GetPhaseMask(), worldX, worldY, 30.0f, true, 60.0f);
            if (z <= INVALID_HEIGHT)
                z = pet->GetPositionZ();
            bool const swim = z < WATER - 0.4f;
            if (swim)
                z = WATER - SWIM_DEPTH;

            G3D::Vector3 const point(worldX, worldY, z);
            if (!first && swim != trail.swim)
            {
                trail.points.push_back(point);
                out.push_back(trail);
                trail.points.clear();
            }
            first = false;
            trail.swim = swim;
            trail.points.push_back(point);
        };

        for (size_t i = 0; i + 1 < through.size(); ++i)
        {
            G3D::Vector2 const step = through[i + 1] - through[i];
            uint32 const pieces = std::max(1, int32(step.length() / 1.8f));
            for (uint32 piece = i ? 1 : 0; piece <= pieces; ++piece)
                put(through[i].x + step.x * piece / pieces, through[i].y + step.y * piece / pieces);
        }

        if (trail.points.size() > 1)
            out.push_back(trail);
    }

    void Follow(Creature* pet, Trail const& trail, float speed)
    {
        if (trail.swim && !pet->HasUnitMovementFlag(MOVEMENTFLAG_SWIMMING))
            pet->PlayDistanceSound(SOUND_SPLASH);
        pet->SetSwim(trail.swim);
        Movement::MoveSplineInit init(pet);
        init.MovebyPath(trail.points);
        init.SetVelocity(speed);
        init.SetWalk(!trail.fly && !trail.swim && speed < 3.5f);
        if (trail.fly)
            init.SetFly();
        init.Launch();
    }

    // ---------------------------------------------------------------------------------------------------- pets

    struct PetRecord
    {
        Skills skills = {};
        uint32 races = 0;                               // cups entered and won, of both kinds
        uint32 wins = 0;
        std::array<uint8, 2> rank = {};                 // the cup it goes for next: races, battles; RANKS when it has won them all
        uint8 wish = 0;                                 // 0 no wish, 1 out, 2 at home
        uint32 rested = 0;                              // unix time at which it is quite rested
        uint32 since = 0;                               // unix time at which the shrine woke it
        uint32 place = 0;                               // 1..: where it is on an expedition
        uint32 back = 0;                                // unix time at which it is back from there
        std::string nick;                               // what its owner calls it, or nothing
        uint8 stage = 0;                                // how far it has grown
        bool walks = false;                             // of several of a kind, the one that comes along in the world

        uint32 Growth() const { return Total(skills) + CUP_GROWS * std::min(wins, CUPS_GROW); }
        bool CanGrow() const { return stage + 1u < STAGES.size() && Growth() >= STAGES[stage + 1].from; }

        uint32 Tiredness() const
        {
            uint32 const now = uint32(GameTime::GetGameTime());
            return rested > now ? std::min<uint32>(100, uint32((uint64(rested - now) * 100 + RestSeconds() - 1) / RestSeconds())) : 0;
        }

        Mood const& Feels() const
        {
            uint32 const tired = Tiredness();
            return *std::find_if(MOODS.begin(), MOODS.end() - 1, [tired](Mood const& mood) { return tired <= mood.upTo; });
        }

        bool WornOut() const { return &Feels() == &MOODS.back(); }

        void Tire()
        {
            uint32 const now = uint32(GameTime::GetGameTime());
            rested = now + std::min(std::max(rested, now) - now + RestSeconds() * DRILL_TIRES / 100, RestSeconds());
        }
    };

    struct Troop
    {
        std::string name;
        std::vector<uint32 /*key*/> pets;
    };
    constexpr uint32 TROOPS = 12;
    constexpr size_t TROOP_NAME = 24;

    struct Visitor
    {
        bool loaded = false;
        size_t spells = 0;                              // how many they knew when their companions were counted
        std::map<uint32 /*key*/, PetRecord> pets;
        std::map<uint32 /*key*/, uint32 /*spell*/> owned;
        std::map<uint32 /*key*/, ObjectGuid> out;
        std::array<uint32, SKILLS> basket = {};
        std::array<uint32, SKILLS> picked = {};         // unix time up to which each tree's fruit is taken
        std::array<uint8, SKILLS> turn = {};            // which of the pieces on the tree is the next to be ripe
        uint32 prizeDay = 0;
        uint32 ornaments = 0;                           // a bit for each that was found
        std::array<GameRecord, GAMES> games;
        bool gamesKnown = false;
        uint8 playing = GAMES;                          // the game its window is open for
        uint32 playingSince = 0;
        Farm farm;
        std::map<uint8 /*number*/, Troop> troops;       // the groups they have made
        std::set<uint32 /*key*/> chosen;                // whom the next order is for
        bool leads = false;                             // the window is open
        bool listOld = false;                           // and shows what was
        uint32 listed = 0, ordered = 0;                 // getMSTime() of the last list and the last order
        uint32 march = 0;                               // until those who follow look where their owner is
        G3D::Vector2 marchAt;                           // where that was
        float heading = 0.0f;

        uint32 WokenToday() const
        {
            return uint32(std::count_if(pets.begin(), pets.end(), [](auto const& pet) { return pet.second.since / DAY == Today(); }));
        }

        uint32 Away() const
        {
            return uint32(std::count_if(pets.begin(), pets.end(), [](auto const& pet) { return pet.second.place != 0; }));
        }
    };

    struct instance_pet_garden;

    struct GardenPetAI : public CreatureAI
    {
        GardenPetAI(Creature* creature, instance_pet_garden* garden, ObjectGuid owner, uint32 key, bool guest)
            : CreatureAI(creature), Garden(garden), Owner(owner), Key(key), Guest(guest) { }

        void InitializeAI() override
        {
            me->SetReactState(REACT_PASSIVE);
            me->GetMotionMaster()->Clear();
            me->GetMotionMaster()->MoveIdle();
        }

        void MoveInLineOfSight(Unit* /*who*/) override { }
        void AttackStart(Unit* /*target*/) override { }
        void EnterEvadeMode(EvadeReason /*why*/) override { }
        void OnCharmed(bool /*isNew*/) override { }

        bool OnGossipHello(Player* player) override;
        bool OnGossipSelect(Player* player, uint32 menuId, uint32 gossipListId) override;
        bool OnGossipSelectCode(Player* player, uint32 menuId, uint32 gossipListId, char const* code) override;
        bool ShowRaces(Player* player, Visitor& visitor);
        bool ShowBattles(Player* player, Visitor& visitor);
        bool ShowDrills(Player* player, Visitor& visitor);
        bool ShowPlaces(Player* player, Visitor& visitor);
        bool ShowHarvest(Player* player, Visitor& visitor);
        void UpdateAI(uint32 diff) override;

        void Wake()
        {
            if (!Napping)
                return;

            Napping = false;
            me->RemoveAurasDueToSpell(SPELL_ZZZ);
            me->SetStandState(UNIT_STAND_STATE_STAND);
        }

        void Nap(uint32 time)
        {
            Napping = true;
            me->SetStandState(UNIT_STAND_STATE_SLEEP);
            me->CastSpell(me, SPELL_ZZZ, true);
            Next = time;
        }

        void Start()
        {
            if (Trails.empty())
                return;
            Follow(me, Trails.front(), Speed);
            Trails.pop_front();
        }

        // A frog on the race track is a third of a yard long, nobody could follow it. Those that small are bigger while everybody watches them.
        void OnStage(bool on)
        {
            if (!Size)
                Size = me->GetObjectScale();

            float bigger = 1.0f;
            if (float const widest = on ? WidthOf(me->GetDisplayId(), Size) : 0.0f; widest > 0.0f)
                bigger = std::clamp(1.35f / widest, 1.0f, 2.2f);
            me->SetObjectScale(Size * bigger);
        }

        // Stops what it is doing and looks at them for a moment.
        void Attend(Unit const* who)
        {
            if (Busy)
                return;

            Wake();
            Watering = 0;
            Trails.clear();
            me->StopMoving();
            me->SetFacingToObject(who);
            Next = 12 * IN_MILLISECONDS;
        }

        // Runs over there and stays for a while.
        void Come(G3D::Vector2 const& to)
        {
            if (Busy)
                return;

            Wake();
            Watering = 0;
            GoTo(to.x, to.y, 9.0f);
            Next = 12 * IN_MILLISECONDS;
        }

        void Hop(float high = 6.0f)
        {
            if (!me->HasUnitMovementFlag(MOVEMENTFLAG_SWIMMING))
                me->GetMotionMaster()->MoveJump(me->GetPosition(), 0.5f, high);
        }

        // At somebody through the air, and on to a place of one's own from there.
        void Lunge(Creature const* at, G3D::Vector2 const& back, float speed)
        {
            Trails.clear();
            float const angle = at->GetAbsoluteAngle(me);
            G3D::Vector2 const to(at->GetPositionX() - CENTRE + std::cos(angle), at->GetPositionY() - CENTRE + std::sin(angle));
            LayTrails(me, { to, back }, Trails);
            Speed = 9.0f;
            Leap(G3D::Vector3(CENTRE + to.x, CENTRE + to.y, at->GetPositionZ()), speed, 1.2f);
        }

        void Leap(G3D::Vector3 const& to, float speed, float height)
        {
            Movement::MoveSplineInit init(me);
            init.MoveTo(to.x, to.y, to.z, false);
            init.SetParabolic(height, 0.0f);
            init.SetVelocity(speed);
            init.Launch();
        }

        bool Settled() const { return Trails.empty() && me->movespline->Finalized(); }

        void GoTo(float x, float y, float speed)
        {
            Trails.clear();
            LayTrails(me, { { me->GetPositionX() - CENTRE, me->GetPositionY() - CENTRE }, { x, y } }, Trails);
            Speed = speed;
        }

        instance_pet_garden* Garden;
        ObjectGuid Owner;
        uint32 Key;
        bool Guest;                                     // here for one race or battle only
        bool Busy = false;                              // in a race, in the ring or at a drill: driven by the garden
        Optional<Skill> Drilling;
        bool Hiding = false;                            // one of those to be found in a game
        bool Leaving = false;                           // on its way to the gate and off on an expedition
        bool Cheered = false;
        uint8 Watering = 0;                             // 1..: on its way to this tile of its owner's field
        float Size = 0.0f;                              // of the creature itself, while it is on stage
        float Young = 0.0f;                             // its scale before it grew
        enum class Bidding : uint8 { Free, Stay, Follow } Bidden = Bidding::Free;
        Optional<float> Facing;                         // where it looks when it has got to where it was sent

        std::deque<Trail> Trails;
        float Speed = 2.0f;
        uint32 Next = 0;
        bool Napping = false;
    };

    uint32 KeyOf(Creature const* pet) { return ENSURE_AI(GardenPetAI, pet->AI())->Key; }

    // --------------------------------------------------------------------------------------------------- races

    struct Racer
    {
        ObjectGuid guid;
        ObjectGuid owner;
        std::string name;                               // "Mojo", or "Mojo (Baku)" when it is somebody's
        Skills skills = {};
        bool cheered = false;
        size_t leg = 0;
        std::deque<Trail> trails;
        float speed = 0.0f;
        uint32 time = 0;                                // when it came in, 0 while it runs
    };

    struct Rival
    {
        ObjectGuid owner;
        uint32 key = 0;
        Skills skills = {};
        std::string ownerName;
        std::string nick;
    };

    enum class RaceStage : uint8 { None, Lineup, Countdown, Running, Over };

    // -------------------------------------------------------------------------------------------------- battles

    // Run fills the energy, Swim dodges, Fly strikes from afar, Power from close by, Stamina is health.
    enum MoveNumber : uint8 { MOVE_QUICK = 1, MOVE_STRONG, MOVE_STEP };

    struct BoutMove
    {
        char const* name;
        float energy;
        float damage;
        Skill skill;
        uint32 visual;                                  // SpellVisualKit on the one that is struck
        bool lunge;                                     // goes there and strikes
        bool turns;                                     // near becomes far, or far near
    };

    constexpr BoutMove MOVES[2][3] =                    // the names are in the client's module too
    {
        { { "Gust",   20.0f, 13.0f, FLY,   13709, false, false }, { "Dive", 45.0f, 34.0f, FLY,   283, true, true }, { "Step in",   10.0f, 0.0f, RUN, 0, false, true } },
        { { "Pounce", 20.0f, 13.0f, POWER, 437,   true,  false }, { "Slam", 45.0f, 34.0f, POWER, 283, true, true }, { "Step back", 10.0f, 0.0f, RUN, 0, false, true } }
    };

    struct Fighter
    {
        ObjectGuid guid;
        ObjectGuid owner;
        std::string name;
        Skills skills = {};
        float health = 0.0f;
        float maxHealth = 1.0f;
        float energy = 0.0f;
        bool cheered = false;
        uint8 order = 0;                                // the move it does as soon as it can
        uint32 idle = 0;                                // since the last order
        uint32 pause = 0;

        float EnergyRate() const { return 9.0f + 0.05f * skills[RUN]; }
        float Share() const { return health / maxHealth; }
    };

    struct Blow
    {
        uint32 in = 0;
        uint8 side = 0;
        BoutMove const* move = nullptr;
    };

    enum class BoutStage : uint8 { None, Waiting, Ready, Fight, Over };     // sent to the client as they are

    struct Bout
    {
        BoutStage stage = BoutStage::None;
        std::array<Fighter, 2> fighters;
        std::vector<Blow> blows;
        std::string what;
        bool cup = false;
        uint8 rank = 0;
        uint32 around = 0;
        bool near = false;
        uint32 timer = 0;
        uint32 clock = 0;
        uint32 report = 0;
    };

    struct instance_pet_garden : public InstanceScript
    {
        explicit instance_pet_garden(InstanceMap* map) : InstanceScript(map) { }
        ~instance_pet_garden() { _gardens.Closed(instance->GetInstanceId()); }

        // Nothing to keep: the garden is the same every time.
        std::string GetSaveData() override { return std::string(); }
        void Load(char const* /*data*/) override { }

        void OnCreatureCreate(Creature* creature) override
        {
            if (creature->GetEntry() == NPC_KEEPER)
                _keeper = creature->GetGUID();
        }

        void OnPlayerEnter(Player* player) override
        {
            if (player->GetSession()->IsVirtualSession())
                return;

            // It is always a bright afternoon here. Every change of map sends the real time again.
            WorldPackets::Misc::LoginSetTimeSpeed afternoon;
            afternoon.NewSpeed = 0.00001f;
            afternoon.GameTime = *GameTime::GetWowTime();
            afternoon.GameTime.SetHour(14);
            afternoon.GameTime.SetMinute(0);
            player->SendDirectMessage(afternoon.Write());

            for (auto const& [guid, other] : _visitors)
                if (Player* present = instance->GetPlayer(guid))
                    ChatHandler(present->GetSession()).PSendSysMessage("%s comes to visit.", player->GetName().c_str());

            _gardens.Entered(player, instance->GetInstanceId());
            Visitor& visitor = _visitors[player->GetGUID()];
            visitor = Visitor();
            FindOwned(player, visitor);

            _queries.AddCallback(CharacterDatabase.AsyncQuery(Trinity::StringFormat("SELECT game, best, day, paid FROM pet_garden_game WHERE guid = {}",
                player->GetGUID().GetCounter()).c_str()).WithCallback([this, guid = player->GetGUID()](QueryResult result)
            {
                auto itr = _visitors.find(guid);
                if (itr == _visitors.end())
                    return;

                itr->second.gamesKnown = true;
                if (result)
                    do
                    {
                        Field* fields = result->Fetch();
                        if (uint8 const game = fields[0].GetUInt8(); game < GAMES)
                            itr->second.games[game] = { fields[1].GetUInt32(), fields[2].GetUInt32(), fields[3].GetUInt32() };
                    } while (result->NextRow());
            }));

            // The field: its tiles, what is in the barn, and the day of the account's last mark.
            _queries.AddCallback(CharacterDatabase.AsyncQuery(Trinity::StringFormat(
                "SELECT 0, tile, crop, grown, counted, wet, 0, 0, 0, 0, 0, 0 FROM pet_garden_farm WHERE guid = {0} "
                "UNION ALL SELECT 1, seed0, seed1, seed2, seed3, seed4, crop0, crop1, crop2, crop3, crop4, golden FROM pet_garden_barn WHERE guid = {0} "
                "UNION ALL SELECT 2, day, cup_day, cups, 0, 0, 0, 0, 0, 0, 0, 0 FROM pet_garden_mark WHERE account = {1}",
                player->GetGUID().GetCounter(), player->GetSession()->GetAccountId()).c_str()).WithCallback([this, guid = player->GetGUID()](QueryResult result) { OpenFarm(guid, result); }));

            // One question for both tables: the character's own row comes as pet 0.
            _queries.AddCallback(CharacterDatabase.AsyncQuery(Trinity::StringFormat(
                "SELECT pet, run, swim, fly, power, stamina, races, wins, wish, race_rank, battle_rank, rested, since, place, back, nick, stage, walks FROM pet_garden_pet WHERE guid = {0} "
                "UNION ALL SELECT 0, fruit0, fruit1, fruit2, fruit3, fruit4, picked0, picked1, picked2, picked3, picked4, prize_day, ornaments, 0, 0, '', 0, 0 FROM pet_garden WHERE guid = {0}",
                player->GetGUID().GetCounter()).c_str()).WithCallback([this, guid = player->GetGUID()](QueryResult result) { Welcome(guid, result); }));

            _queries.AddCallback(CharacterDatabase.AsyncQuery(Trinity::StringFormat("SELECT number, name, pets FROM pet_garden_group WHERE guid = {}",
                player->GetGUID().GetCounter()).c_str()).WithCallback([this, guid = player->GetGUID()](QueryResult result)
            {
                auto itr = _visitors.find(guid);
                if (itr == _visitors.end() || !result)
                    return;

                do
                {
                    Field* fields = result->Fetch();
                    if (uint8 const number = fields[0].GetUInt8(); number >= 1 && number <= TROOPS)
                        itr->second.troops[number] = { fields[1].GetString(), KeysIn(fields[2].GetString()) };
                } while (result->NextRow());
            }));
        }

        // Which companions they know. Returns those that are new.
        static std::vector<uint32> FindOwned(Player const* player, Visitor& visitor)
        {
            std::vector<uint32> found;
            visitor.spells = player->GetSpellMap().size();
            for (auto const& [spell, state] : player->GetSpellMap())
                if (state.state != PLAYERSPELL_REMOVED && state.active && !state.disabled)
                    if (auto itr = _companions.find(spell); itr != _companions.end() && visitor.owned.emplace(itr->second.entry, spell).second)
                        found.push_back(itr->second.entry);
            return found;
        }

        // For one more pet of this visitor.
        bool HasRoom(Visitor const& visitor) const
        {
            if (visitor.out.size() >= MaxPetsAt(_pressure))
                return false;
            return visitor.out.size() < PETS_ALWAYS || Together() < TogetherMax();
        }

        size_t Together() const
        {
            size_t together = 0;
            for (auto const& [guid, other] : _visitors)
                together += other.out.size();
            return together;
        }

        // A slow realm has room for two visitors' worth.
        size_t TogetherMax() const
        {
            return _pressure == Pressure::Normal ? GardenMax() : std::min<size_t>(GardenMax(), size_t(MaxPetsAt(_pressure)) * 2);
        }

        bool IsThrottled() const { return _pressure != Pressure::Normal; }

        // Those who want to be out and are not: asked out first, then the ones that were raised, then whoever turns up.
        static std::vector<uint32> Waiting(Visitor& visitor)
        {
            std::vector<uint32> order;
            for (auto const& [entry, spell] : visitor.owned)
                if (!visitor.out.count(entry) && visitor.pets[entry].wish != 2 && !visitor.pets[entry].place)
                    order.push_back(entry);
            Trinity::Containers::RandomShuffle(order);
            Rank(visitor, order);
            return order;
        }

        static void Rank(Visitor& visitor, std::vector<uint32>& keys)
        {
            std::stable_sort(keys.begin(), keys.end(), [&](uint32 left, uint32 right)
            {
                PetRecord const& a = visitor.pets[left];
                PetRecord const& b = visitor.pets[right];
                return std::make_pair(a.wish, Total(a.skills)) > std::make_pair(b.wish, Total(b.skills));
            });
        }

        // Every two seconds. Ticks that stay long for six send pets home, a single long one does not; they come back a few at a time after
        // a minute without. What their owner wants stays as it is.
        void Throttle()
        {
            Pressure const now = playerbot::ResourceGovernor::GetPressureLevel();
            _slow = now > _pressure ? _slow + 1 : 0;
            _calm = now < _pressure ? _calm + 1 : 0;
            if (_slow >= 3)
            {
                _pressure = now;
                _slow = 0;
            }
            else if (_calm && _calm * 2 >= CalmSeconds())
            {
                _pressure = now;
                _calm = 0;
            }

            for (auto& [guid, visitor] : _visitors)
            {
                Player* player = visitor.loaded ? instance->GetPlayer(guid) : nullptr;
                if (!player)
                    continue;

                if (IsThrottled())
                {
                    std::vector<uint32> out;
                    for (auto const& [key, pet] : visitor.out)
                        out.push_back(key);
                    Rank(visitor, out);
                    uint32 sent = 0;
                    for (auto key = out.rbegin(); key != out.rend() && (visitor.out.size() > MaxPetsAt(_pressure) || (visitor.out.size() > PETS_ALWAYS && Together() > TogetherMax())); ++key)
                        sent += SendHome(visitor, *key);
                    if (sent)
                        ChatHandler(player->GetSession()).PSendSysMessage("The realm is very busy. %u of your pets went home and come back when it is calmer.", sent);
                }
                else if (now == Pressure::Normal && HasRoom(visitor))
                {
                    std::vector<uint32> const waiting = Waiting(visitor);
                    for (size_t i = 0; i < std::min<size_t>(waiting.size(), 10) && HasRoom(visitor); ++i)
                        BringOut(player, visitor, waiting[i]);
                }
            }
        }

        // A box opened in here: the new friend comes out at once.
        void NewFriends(Player* player, Visitor& visitor)
        {
            std::vector<uint32> friends;
            if (visitor.spells != player->GetSpellMap().size())
                friends = FindOwned(player, visitor);
            for (uint32 key : _household.CopiesOf(player->GetGUID()))
                if (Companion const* companion = CompanionOf(key); companion && visitor.owned.emplace(key, companion->spell).second)
                    friends.push_back(key);

            for (uint32 key : friends)
                if (HasRoom(visitor) && visitor.pets[key].wish != 2 && !visitor.pets[key].place)
                    if (Creature* pet = PutOut(player, visitor, key, SpotNear(player)))
                        Love(pet);
        }

        static G3D::Vector2 SpotNear(Player const* player)
        {
            G3D::Vector2 at(player->GetPositionX() - CENTRE + 3.0f * std::cos(player->GetOrientation()), player->GetPositionY() - CENTRE + 3.0f * std::sin(player->GetOrientation()));
            for (uint32 tries = 0; tries < 20 && !OnLawn(at.x, at.y); ++tries)
                at = at.lerp(LAWN, 0.15f);
            return at;
        }

        void OnPlayerLeave(Player* player) override
        {
            auto itr = _visitors.find(player->GetGUID());
            if (itr == _visitors.end())
                return;

            // What they have found so far counts.
            if (auto hunter = _hunt.found.find(player->GetGUID()); hunter != _hunt.found.end())
            {
                uint32 const found = hunter->second;
                _hunt.found.erase(hunter);
                if (itr->second.loaded && found)
                    Scored(player, itr->second, HIDE_AND_SEEK, found);
            }
            if (_shell.player == player->GetGUID())
                EndShell();

            for (auto const& [entry, guid] : itr->second.out)
                if (Creature* pet = instance->GetCreature(guid))
                    pet->DespawnOrUnsummon();
            for (Tile& tile : itr->second.farm.tiles)
            {
                TakeDown(tile.soil);
                TakeDown(tile.plant);
            }
            _visitors.erase(itr);

            _entered.erase(std::remove_if(_entered.begin(), _entered.end(), [&](Racer const& racer) { return racer.owner == player->GetGUID(); }), _entered.end());
            for (auto const& [guid, other] : _visitors)
                if (Player* present = instance->GetPlayer(guid))
                    ChatHandler(present->GetSession()).PSendSysMessage("%s went home.", player->GetName().c_str());
            if (_visitors.empty())
            {
                EndRace();
                EndBout();
                EndHunt();
            }
        }

        void Update(uint32 diff) override
        {
            _queries.ProcessReadyCallbacks();
            UpdateRace(diff);
            UpdateBout(diff);
            UpdateHunt(diff);
            UpdateShell(diff);

            _fruitShown -= std::min(_fruitShown, diff);
            if (!_fruitShown)
            {
                _fruitShown = 20 * IN_MILLISECONDS;
                ShowFruit();
                for (auto& [guid, visitor] : _visitors)
                    ShowField(guid, visitor.farm);
            }
            UpdateHelp(diff);
            UpdateLed(diff);

            _homecoming -= std::min(_homecoming, diff);
            if (!_homecoming)
            {
                _homecoming = 2 * IN_MILLISECONDS;
                Homecomings();
                Throttle();
            }
        }

        // ------------------------------------------------------------------------------------------ the visitors

        Visitor* Find(Player const* player)
        {
            auto itr = _visitors.find(player->GetGUID());
            return itr != _visitors.end() && itr->second.loaded ? &itr->second : nullptr;
        }

        void Welcome(ObjectGuid guid, QueryResult result)
        {
            Player* player = instance->GetPlayer(guid);
            auto itr = _visitors.find(guid);
            if (!player || itr == _visitors.end())
                return;

            // They went out and in again before the first answer came.
            Visitor& visitor = itr->second;
            if (visitor.loaded)
                return;

            // A first visit finds every tree full.
            visitor.picked.fill(uint32(GameTime::GetGameTime()) - FruitMax() * FruitSeconds());
            if (result)
            {
                do
                {
                    Field* fields = result->Fetch();
                    auto number = [&](uint32 field) { return uint32(fields[field].GetInt64()); };
                    if (uint32 const pet = number(0))
                    {
                        PetRecord& record = visitor.pets[pet];
                        for (uint8 skill = 0; skill < SKILLS; ++skill)
                            record.skills[skill] = std::min(number(1 + skill), SKILL_MAX);
                        record.races = number(6);
                        record.wins = number(7);
                        record.wish = uint8(number(8));
                        record.rank = { uint8(std::min<uint32>(number(9), RANKS)), uint8(std::min<uint32>(number(10), RANKS)) };
                        record.rested = number(11);
                        record.since = number(12);
                        record.place = std::min<uint32>(number(13), PLACES.size());
                        record.back = number(14);
                        record.nick = fields[15].GetString();
                        record.stage = uint8(std::min<uint32>(number(16), STAGES.size() - 1));
                        record.walks = number(17) != 0;
                        if (pet & SHRINE_PET || IsCopy(pet))
                            if (Companion const* companion = CompanionOf(pet))
                                visitor.owned.emplace(pet, companion->spell);
                    }
                    else
                    {
                        for (uint8 skill = 0; skill < SKILLS; ++skill)
                        {
                            visitor.basket[skill] = std::min(number(1 + skill), BASKET_MAX);
                            visitor.picked[skill] = number(6 + skill);
                        }
                        visitor.prizeDay = number(11);
                        visitor.ornaments = number(12);
                    }
                } while (result->NextRow());
            }
            visitor.loaded = true;
            ShowFruit();
            if (_bout.stage != BoutStage::None)
                TellRing(player);

            // Into an empty garden nobody has measured anything yet.
            if (_visitors.size() == 1)
                _pressure = playerbot::ResourceGovernor::GetPressureLevel();
            for (uint32 entry : Waiting(visitor))
            {
                if (!HasRoom(visitor))
                    break;
                BringOut(player, visitor, entry);
            }
            if (_gardens.HostOf(instance->GetInstanceId()) == guid)
                for (size_t number = 0; number < ORNAMENTS.size(); ++number)
                    if (visitor.ornaments >> number & 1)
                        PutUp(number);
            _homecoming = std::min<uint32>(_homecoming, 4 * IN_MILLISECONDS);

            if (visitor.owned.empty())
                ChatHandler(player->GetSession()).SendSysMessage("You have no companion pets yet. GamBot, in front of the Gurubashi Arena, sells random ones.");
        }

        Creature* Summon(Companion const& companion, ObjectGuid owner, G3D::Vector2 const& at, bool guest)
        {
            float const x = CENTRE + at.x, y = CENTRE + at.y;
            float z = instance->GetHeight(PHASEMASK_NORMAL, x, y, 30.0f, true, 60.0f);
            bool const wet = z < WATER - 0.4f;
            if (wet)
                z = WATER - SWIM_DEPTH;
            TempSummon* pet = instance->SummonCreature(companion.entry, Position(x, y, z, frand(0.0f, 2.0f * float(M_PI))), nullptr, 0, nullptr, companion.spell);
            if (!pet)
                return nullptr;

            // The client reads "<Name>'s Companion" off these two.
            pet->SetCreatorGUID(owner);
            pet->SetCreatedBySpell(companion.spell);
            pet->SetFaction(FACTION_GARDEN);
            pet->SetImmuneToAll(true);
            pet->SetSwim(wet);
            pet->ReplaceAllNpcFlags(guest ? UNIT_NPC_FLAG_NONE : UNIT_NPC_FLAG_GOSSIP);
            pet->AIM_Initialize(new GardenPetAI(pet, this, owner, companion.key, guest));
            if (companion.name != pet->GetName())
                CallIt(pet, companion.name);
            if (ShrinePet const* shrine = companion.key & SHRINE_PET ? _shrine.Find(companion.key) : nullptr)
            {
                pet->SetObjectScale(pet->GetObjectScale() * shrine->scale);
                PetGarden::Glow(pet, shrine->glow);
            }
            return pet;
        }

        void BringOut(Player* player, Visitor& visitor, uint32 entry)
        {
            if (visitor.out.count(entry))
                return;

            G3D::Vector2 at;
            do
                at = { frand(-45.0f, 25.0f), frand(-26.0f, 52.0f) };
            while (!OnLawn(at.x, at.y));

            PutOut(player, visitor, entry, at);
        }

        Creature* PutOut(Player* player, Visitor& visitor, uint32 key, G3D::Vector2 const& at)
        {
            Companion const* known = CompanionOf(key);
            if (!known)
                return nullptr;

            PetRecord const& record = visitor.pets[key];
            Companion companion = Named(*known, record.nick);
            companion.key = key;
            Creature* pet = Summon(companion, player->GetGUID(), at, false);
            if (pet)
            {
                Raise(pet, record.stage);
                visitor.out[key] = pet->GetGUID();
                visitor.listOld = true;
            }
            return pet;
        }

        // As big as one of this stage is.
        static void Raise(Creature* pet, uint8 stage)
        {
            GardenPetAI* ai = ENSURE_AI(GardenPetAI, pet->AI());
            if (!ai->Young)
                ai->Young = pet->GetObjectScale();
            ai->Size = 0.0f;
            pet->SetObjectScale(GrownScale(pet->GetDisplayId(), ai->Young, stage));
        }

        void Grow(Player* player, Creature* pet, GardenPetAI& ai)
        {
            Visitor* visitor = Find(player);
            if (!visitor || ai.Owner != player->GetGUID() || ai.Busy)
                return;

            PetRecord& record = visitor->pets[ai.Key];
            if (!record.CanGrow())
                return;

            ++record.stage;
            SavePet(player, ai.Key, record);
            visitor->listOld = true;
            ai.Attend(player);
            Raise(pet, record.stage);
            pet->CastSpell(pet, SPELL_WAKES, true);
            Love(pet);
            ai.Hop();
            Sound(record.stage + 1u == STAGES.size() ? SOUND_CHEER : SOUND_RIGHT);
            Call(Trinity::StringFormat("{} grows! It is {} now.", pet->GetName(), STAGES[record.stage].name));
            ChatHandler(player->GetSession()).PSendSysMessage("%s is %s now, here and wherever it goes with you.", pet->GetName().c_str(), STAGES[record.stage].name);
        }

        // Of several of a kind, the one that comes when its owner calls one outside. Until somebody is asked to, the first does.
        static uint32 WalkerOf(Visitor const& visitor, uint32 kind)
        {
            for (auto const& [key, record] : visitor.pets)
                if (record.walks && KindOf(key) == kind)
                    return key;
            return kind;
        }

        static bool HasSeveral(Visitor const& visitor, uint32 kind)
        {
            return std::count_if(visitor.owned.begin(), visitor.owned.end(), [kind](auto const& pet) { return KindOf(pet.first) == kind; }) > 1;
        }

        void TakeAlong(Player* player, Creature* pet, GardenPetAI& ai)
        {
            Visitor* visitor = Find(player);
            if (!visitor || ai.Owner != player->GetGUID())
                return;

            visitor->pets[ai.Key].walks = true;
            for (auto& [key, record] : visitor->pets)
                if (KindOf(key) == KindOf(ai.Key) && (record.walks || key == ai.Key))
                {
                    record.walks = key == ai.Key;
                    SavePet(player, key, record);
                }
            Love(pet);
            ChatHandler(player->GetSession()).PSendSysMessage("%s comes along now when you call a %s outside.", pet->GetName().c_str(), CompanionOf(ai.Key)->name.c_str());
        }

        // ------------------------------------------------------------------------------------------ mind control

        static std::vector<uint32> KeysIn(std::string_view text)
        {
            std::vector<uint32> keys;
            for (std::string_view one : Trinity::Tokenize(text, ',', false))
                if (Optional<uint32> const key = Trinity::StringTo<uint32>(one, 16))
                    keys.push_back(*key);
            return keys;
        }

        static std::string TextOf(std::vector<uint32> const& keys, size_t from = 0, size_t many = std::numeric_limits<size_t>::max())
        {
            std::string text;
            for (size_t i = from; i < keys.size() && i - from < many; ++i)
                text += Trinity::StringFormat("{}{:x}", i == from ? "" : ",", keys[i]);
            return text;
        }

        void OpenControl(Player* player, uint32 key)
        {
            if (Find(player))
                Tell(player, Trinity::StringFormat("CONTROL:{:x}", key));
        }

        void Watch(Player* player, bool open)
        {
            Visitor* visitor = Find(player);
            if (!visitor)
                return;

            visitor->leads = open;
            visitor->listOld = open;
        }

        void TellPets(Player* player, Visitor& visitor)
        {
            visitor.listOld = false;
            visitor.listed = getMSTime();
            Tell(player, "PETS:0");
            for (auto const& [key, guid] : visitor.out)
                if (Companion const* companion = CompanionOf(key))
                {
                    ShrinePet const* shrine = key & SHRINE_PET ? _shrine.Find(key) : nullptr;
                    Tell(player, Trinity::StringFormat("MY:{:x}^{}^{}^{}^{}^{}", key, guid.GetCounter(), companion->entry, uint32(visitor.pets[key].stage), NameIn(visitor, key), shrine ? shrine->kind : companion->name));
                }
            constexpr size_t A_LINE = 20;
            for (auto const& [number, troop] : visitor.troops)
                for (size_t from = 0; from == 0 || from < troop.pets.size(); from += A_LINE)
                    Tell(player, Trinity::StringFormat("SET:{}^{}^{}^{}", uint32(number), from ? 0 : 1, troop.name, TextOf(troop.pets, from, A_LINE)));
            Tell(player, "LISTED:0");
        }

        void PickPets(Player* player, bool fresh, std::vector<uint32> const& keys)
        {
            Visitor* visitor = Find(player);
            if (!visitor)
                return;

            if (fresh)
                visitor->chosen.clear();
            for (uint32 key : keys)
                if (visitor->owned.count(key))
                    visitor->chosen.insert(key);
        }

        // Nobody gives five orders a second.
        static bool MayOrder(Visitor& visitor)
        {
            uint32 const now = getMSTime();
            if (visitor.ordered && getMSTimeDiff(visitor.ordered, now) < 150)
                return false;
            visitor.ordered = now ? now : 1;
            return true;
        }

        // Those that can come: not in a race, in the ring, at a drill or on their way to an expedition.
        template <class Fits>
        std::vector<Creature*> Led(Visitor const& visitor, Fits&& fits)
        {
            std::vector<Creature*> pets;
            for (auto const& [key, guid] : visitor.out)
                if (Creature* pet = instance->GetCreature(guid))
                    if (GardenPetAI* ai = ENSURE_AI(GardenPetAI, pet->AI()); !ai->Busy && !ai->Leaving && fits(key, ai))
                        pets.push_back(pet);
            return pets;
        }

        std::vector<Creature*> Picked(Visitor const& visitor)
        {
            return Led(visitor, [&](uint32 key, GardenPetAI const*) { return visitor.chosen.count(key) != 0; });
        }

        static G3D::Vector2 SpotOf(WorldObject const* who) { return { who->GetPositionX() - CENTRE, who->GetPositionY() - CENTRE }; }

        // Ranks around a place, or with their front on it. Who is in front goes to the front and who is on the left to the left, so that they do not run through each other.
        static std::vector<std::pair<Creature*, G3D::Vector2>> Ranks(std::vector<Creature*> pets, G3D::Vector2 const& at, float heading, bool behind)
        {
            G3D::Vector2 const ahead(std::cos(heading), std::sin(heading)), aside(-ahead.y, ahead.x);
            size_t const wide = std::max<size_t>(1, size_t(std::ceil(std::sqrt(1.6f * float(pets.size()))))), deep = (pets.size() + wide - 1) / wide;
            float room = 1.3f;
            for (Creature const* pet : pets)
                room = std::max(room, WidthOf(pet->GetDisplayId(), pet->GetObjectScale()) * 1.1f + 0.3f);
            room = std::min({ room, 4.5f, 34.0f / float(wide) });

            auto along = [](G3D::Vector2 const& way) { return [way](Creature const* left, Creature const* right) { return SpotOf(left).dot(way) > SpotOf(right).dot(way); }; };
            std::sort(pets.begin(), pets.end(), along(ahead));
            std::vector<std::pair<Creature*, G3D::Vector2>> places;
            for (size_t row = 0; row < deep; ++row)
            {
                auto const first = pets.begin() + row * wide, last = pets.begin() + std::min(pets.size(), (row + 1) * wide);
                std::sort(first, last, along(aside));
                float const back = (float(row) - (behind ? 0.0f : 0.5f * float(deep - 1))) * room, half = 0.5f * float(last - first - 1);
                for (auto pet = first; pet != last; ++pet)
                    places.emplace_back(*pet, InReach(at - ahead * back + aside * ((half - float(pet - first)) * room)));
            }
            return places;
        }

        static void Bid(Creature* pet, GardenPetAI::Bidding bidding)
        {
            GardenPetAI* ai = ENSURE_AI(GardenPetAI, pet->AI());
            ai->Wake();
            ai->Watering = 0;
            ai->Facing.reset();
            ai->Bidden = bidding;
        }

        void LeadTo(Player* player, float worldX, float worldY)
        {
            Visitor* visitor = Find(player);
            if (!visitor || !std::isfinite(worldX) || !std::isfinite(worldY) || !MayOrder(*visitor))
                return;

            std::vector<Creature*> const pets = Picked(*visitor);
            if (pets.empty())
                return;

            G3D::Vector2 const to = InReach({ std::clamp(worldX - CENTRE, -100.0f, 100.0f), std::clamp(worldY - CENTRE, -100.0f, 100.0f) });
            G3D::Vector2 from(0.0f, 0.0f);
            for (Creature const* pet : pets)
                from += SpotOf(pet) / float(pets.size());
            float const heading = (to - from).length() > 1.5f ? std::atan2(to.y - from.y, to.x - from.x) : player->GetOrientation();

            // The one with the longest way runs, and the others arrive with it.
            auto const places = Ranks(pets, to, heading, false);
            float longest = 1.0f;
            for (auto const& [pet, place] : places)
                longest = std::max(longest, (place - SpotOf(pet)).length());
            for (auto const& [pet, place] : places)
            {
                Bid(pet, GardenPetAI::Bidding::Stay);
                GardenPetAI* ai = ENSURE_AI(GardenPetAI, pet->AI());
                ai->GoTo(place.x, place.y, std::max(3.6f, 8.0f * (place - SpotOf(pet)).length() / longest));
                ai->Facing = heading;
                ai->Start();
            }
        }

        void LeadAlong(Player* player)
        {
            Visitor* visitor = Find(player);
            if (!visitor || !MayOrder(*visitor))
                return;

            for (Creature* pet : Picked(*visitor))
                Bid(pet, GardenPetAI::Bidding::Follow);
            visitor->heading = player->GetOrientation();
            visitor->marchAt = SpotOf(player);
            March(player, *visitor);
        }

        void Halt(Player* player, bool free)
        {
            Visitor* visitor = Find(player);
            if (!visitor || !MayOrder(*visitor))
                return;

            for (Creature* pet : Picked(*visitor))
            {
                Bid(pet, free ? GardenPetAI::Bidding::Free : GardenPetAI::Bidding::Stay);
                GardenPetAI* ai = ENSURE_AI(GardenPetAI, pet->AI());
                ai->Trails.clear();
                pet->StopMoving();
                ai->Next = free ? urand(500, 4000) : urand(8000, 20000);
            }
        }

        // Those who follow take their places behind their owner. The more there are, the less often: each of them is a packet for everybody here.
        void March(Player const* player, Visitor& visitor)
        {
            std::vector<Creature*> const pets = Led(visitor, [](uint32, GardenPetAI const* ai) { return ai->Bidden == GardenPetAI::Bidding::Follow; });
            visitor.march = 500 + 4 * uint32(pets.size());
            if (pets.empty())
                return;

            G3D::Vector2 const ahead(std::cos(visitor.heading), std::sin(visitor.heading));
            for (auto const& [pet, place] : Ranks(pets, SpotOf(player) - ahead * 3.0f, visitor.heading, true))
            {
                float const away = (place - SpotOf(pet)).length();
                if (away < 1.0f)
                    continue;
                GardenPetAI* ai = ENSURE_AI(GardenPetAI, pet->AI());
                ai->GoTo(place.x, place.y, std::clamp(away * 1.4f, 4.0f, 14.0f));
                ai->Facing = visitor.heading;
                ai->Start();
            }
        }

        void UpdateLed(uint32 diff)
        {
            for (auto& [guid, visitor] : _visitors)
            {
                Player* player = visitor.loaded ? instance->GetPlayer(guid) : nullptr;
                if (!player)
                    continue;

                if (visitor.leads && visitor.listOld && (!visitor.listed || GetMSTimeDiffToNow(visitor.listed) > 1000))
                    TellPets(player, visitor);

                visitor.march -= std::min(visitor.march, diff);
                if (visitor.march)
                    continue;

                visitor.march = 500;
                if (G3D::Vector2 const way = SpotOf(player) - visitor.marchAt; way.length() > 1.5f)
                {
                    visitor.marchAt += way;
                    visitor.heading = std::atan2(way.y, way.x);
                    March(player, visitor);
                }
            }
        }

        void MakeTroop(Player* player, uint32 number, std::string name)
        {
            Visitor* visitor = Find(player);
            if (!visitor || number < 1 || number > TROOPS || visitor->chosen.empty() || !MayOrder(*visitor))
                return;

            std::wstring wide;
            name.erase(0, name.find_first_not_of(' '));
            name.erase(name.find_last_not_of(' ') + 1);
            if (name.empty() || name.size() > TROOP_NAME || !Utf8toWStr(name, wide)
                || std::any_of(name.begin(), name.end(), [](unsigned char letter) { return letter < 32 || letter == '^' || letter == '|'; }))
                return;

            Troop& troop = visitor->troops[uint8(number)];
            troop = { name, std::vector<uint32>(visitor->chosen.begin(), visitor->chosen.end()) };
            visitor->listOld = true;
            CharacterDatabase.EscapeString(name);
            CharacterDatabase.Execute(Trinity::StringFormat("REPLACE INTO pet_garden_group (guid, number, name, pets) VALUES ({}, {}, '{}', '{}')",
                player->GetGUID().GetCounter(), number, name, TextOf(troop.pets)).c_str());
        }

        void EndTroop(Player* player, uint32 number)
        {
            Visitor* visitor = Find(player);
            if (!visitor || number > TROOPS || !visitor->troops.erase(uint8(number)))
                return;

            visitor->listOld = true;
            CharacterDatabase.Execute(Trinity::StringFormat("DELETE FROM pet_garden_group WHERE guid = {} AND number = {}", player->GetGUID().GetCounter(), number).c_str());
        }

        // ---------------------------------------------------------------------------------------------- their names

        static Companion Named(Companion companion, std::string const& nick)
        {
            if (!nick.empty())
                companion.name = nick;
            return companion;
        }

        // Its owner's name for it, or its own.
        static std::string NameIn(Visitor const& visitor, uint32 key)
        {
            if (auto pet = visitor.pets.find(key); pet != visitor.pets.end() && !pet->second.nick.empty())
                return pet->second.nick;
            Companion const* companion = CompanionOf(key);
            return companion ? companion->name : std::string();
        }

        void Rename(Player* player, Creature* pet, GardenPetAI& ai, std::string name)
        {
            Visitor* visitor = Find(player);
            Companion const* companion = CompanionOf(ai.Key);
            if (!visitor || !companion || ai.Owner != player->GetGUID() || ai.Busy)
                return;

            name.erase(0, name.find_first_not_of(' '));
            name.erase(name.find_last_not_of(' ') + 1);
            ChatHandler chat(player->GetSession());
            if (!name.empty() && !Nicknames::IsGood(name))
            {
                chat.PSendSysMessage("It does not listen to that. A name has 2 to %u letters; spaces, hyphens and apostrophes may stand between them.", uint32(Nicknames::LONGEST));
                return;
            }

            if (!name.empty())
                name[0] = char(std::toupper(static_cast<unsigned char>(name[0])));
            if (name == companion->name)
                name.clear();
            PetRecord& record = visitor->pets[ai.Key];
            if (record.nick == name)
                return;

            std::string const before = NameIn(*visitor, ai.Key);
            record.nick = name;
            SavePet(player, ai.Key, record);
            _nicknames.Set(player->GetGUID(), ai.Key, name);

            // Everybody here learns the name with a pet they have not seen yet.
            G3D::Vector2 const at(pet->GetPositionX() - CENTRE, pet->GetPositionY() - CENTRE);
            pet->DespawnOrUnsummon();
            visitor->out.erase(ai.Key);
            if (Creature* same = PutOut(player, *visitor, ai.Key, at))
            {
                GardenPetAI* now = ENSURE_AI(GardenPetAI, same->AI());
                now->Cheered = ai.Cheered;
                now->Bidden = ai.Bidden;
                now->Attend(player);
                Love(same);
            }
            if (name.empty())
                chat.PSendSysMessage("%s is called %s again.", before.c_str(), companion->name.c_str());
            else
                chat.PSendSysMessage("%s listens to the name %s now.", before.c_str(), name.c_str());
        }

        bool SendHome(Visitor& visitor, uint32 entry)
        {
            auto itr = visitor.out.find(entry);
            if (itr == visitor.out.end() || IsEntered(itr->second) || IsFighting(itr->second))
                return false;

            if (Creature* pet = instance->GetCreature(itr->second))
            {
                if (ENSURE_AI(GardenPetAI, pet->AI())->Drilling || ENSURE_AI(GardenPetAI, pet->AI())->Leaving)
                    return false;
                pet->DespawnOrUnsummon();
            }
            visitor.out.erase(itr);
            visitor.listOld = true;
            return true;
        }

        void SavePet(Player const* player, uint32 entry, PetRecord const& record)
        {
            std::string nick = record.nick;
            CharacterDatabase.EscapeString(nick);
            CharacterDatabase.Execute(Trinity::StringFormat(
                "REPLACE INTO pet_garden_pet (guid, pet, run, swim, fly, power, stamina, races, wins, wish, race_rank, battle_rank, rested, since, place, back, nick, stage, walks) "
                "VALUES ({}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, '{}', {}, {})",
                player->GetGUID().GetCounter(), entry, record.skills[RUN], record.skills[SWIM], record.skills[FLY], record.skills[POWER], record.skills[STAMINA],
                record.races, record.wins, uint32(record.wish), uint32(record.rank[RACES]), uint32(record.rank[BATTLES]), record.rested, record.since, record.place, record.back, nick,
                uint32(record.stage), record.walks ? 1 : 0).c_str());
            _household.Set(player->GetGUID(), entry, { record.stage, record.walks });
        }

        void SaveVisitor(Player const* player, Visitor const& visitor)
        {
            CharacterDatabase.Execute(Trinity::StringFormat(
                "REPLACE INTO pet_garden (guid, fruit0, fruit1, fruit2, fruit3, fruit4, picked0, picked1, picked2, picked3, picked4, prize_day, ornaments) "
                "VALUES ({}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {})", player->GetGUID().GetCounter(),
                visitor.basket[0], visitor.basket[1], visitor.basket[2], visitor.basket[3], visitor.basket[4],
                visitor.picked[0], visitor.picked[1], visitor.picked[2], visitor.picked[3], visitor.picked[4], visitor.prizeDay, visitor.ornaments).c_str());
        }

        // ---------------------------------------------------------------------------------------------- the trees

        // How much of its full size a piece of fruit has for this visitor: everybody picks for themselves. One after the other they
        // grow back; what was just picked is gone for a moment.
        float FruitGrown(Player const* player, uint32 skill, uint32 piece)
        {
            Visitor const* visitor = Find(player);
            if (!visitor || skill >= SKILLS)
                return 1.0f;

            uint32 const now = uint32(GameTime::GetGameTime());
            uint32 const before = (piece + FRUIT_HANGING - visitor->turn[skill]) % FRUIT_HANGING;       // so many are ripe before this one
            float const grown = float(now - std::min(visitor->picked[skill], now)) / float(FruitSeconds()) - float(before);
            if (before >= FruitMax() || grown < 0.01f)
                return 0.01f;                           // gone: the client divides by it, so not nothing
            return grown >= 1.0f ? 1.0f : 0.15f + 0.75f * grown;
        }

        // Tells everybody here how big their fruit is now.
        void ShowFruit()
        {
            for (auto const& [spawn, go] : instance->GetGameObjectBySpawnIdStore())
                if (go->GetEntry() >= GO_FIRST_FRUIT && go->GetEntry() < GO_FIRST_FRUIT + SKILLS)
                    go->ForceValuesUpdateAtIndex(OBJECT_FIELD_SCALE_X);
        }

        void Pick(Player* player, Skill skill)
        {
            Visitor* visitor = Find(player);
            if (!visitor)
                return;

            ChatHandler chat(player->GetSession());
            uint32 const now = uint32(GameTime::GetGameTime());
            uint32 const grow = FruitSeconds();
            uint32& picked = visitor->picked[skill];
            // A tree holds no more than its share, however long nobody came.
            picked = std::max(std::min(picked, now), now - std::min(now, FruitMax() * grow));
            uint32 const ripe = std::min((now - picked) / grow, BASKET_MAX - std::min(visitor->basket[skill], BASKET_MAX));
            if (!ripe)
            {
                if (visitor->basket[skill] >= BASKET_MAX)
                    chat.PSendSysMessage("Your basket is full of %s. Feed some to your pets first.", FRUITS_NAMES[skill]);
                else
                {
                    uint32 const minutes = (picked + grow - now + MINUTE - 1) / MINUTE;
                    chat.PSendSysMessage("Nothing is ripe here yet. The next %s takes %u more minute%s.", FRUIT_NAMES[skill], minutes, minutes == 1 ? "" : "s");
                }
                return;
            }

            picked += ripe * grow;
            visitor->turn[skill] = (visitor->turn[skill] + ripe) % FRUIT_HANGING;
            ShowFruit();
            visitor->basket[skill] += ripe;
            SaveVisitor(player, *visitor);
            player->HandleEmoteCommand(EMOTE_ONESHOT_LOOT);
            player->PlayDirectSound(SOUND_PICKED, player);
            chat.PSendSysMessage("You pick %u %s. Talk to one of your pets to feed it: %s raise %s.", ripe, ripe == 1 ? FRUIT_NAMES[skill] : FRUITS_NAMES[skill], FRUITS_NAMES[skill], SKILL_NAMES[skill]);
        }

        void Feed(Player* player, Creature* pet, GardenPetAI& ai, Skill skill)
        {
            Visitor* visitor = Find(player);
            if (!visitor || ai.Owner != player->GetGUID() || !visitor->basket[skill])
                return;

            uint32 const entry = KeyOf(pet);
            PetRecord& record = visitor->pets[entry];
            uint32& value = record.skills[skill];
            if (value >= SKILL_MAX)
                return;

            Species const species = SpeciesOf(entry);
            uint32 const before = value;
            value = std::min(value + (species.first == skill || species.second == skill ? GAIN_GIFTED : GAIN), SKILL_MAX);
            --visitor->basket[skill];
            SavePet(player, entry, record);
            SaveVisitor(player, *visitor);

            ai.Attend(player);
            ai.Hop();
            pet->PlayDistanceSound(SOUND_EATS);
            ChatHandler(player->GetSession()).PSendSysMessage("%s eats the %s: %s %u -> %u.", pet->GetName().c_str(), FRUIT_NAMES[skill], SKILL_NAMES[skill], before, value);
        }

        // --------------------------------------------------------------------------------------------- the field

        void OpenFarm(ObjectGuid guid, QueryResult result)
        {
            Player* player = instance->GetPlayer(guid);
            auto itr = _visitors.find(guid);
            if (!player || itr == _visitors.end() || itr->second.farm.known)
                return;

            Farm& farm = itr->second.farm;
            bool first = true;
            if (result)
                do
                {
                    Field* fields = result->Fetch();
                    auto number = [&](uint32 field) { return uint32(fields[field].GetInt64()); };
                    switch (number(0))
                    {
                        case 0:
                            if (number(1) < TILES && number(2) <= CROPS.size())
                            {
                                Tile& tile = farm.tiles[number(1)];
                                tile.tilled = true;
                                tile.crop = uint8(number(2));
                                tile.grown = number(3);
                                tile.counted = number(4);
                                tile.wet = number(5);
                            }
                            break;
                        case 1:
                            first = false;
                            for (size_t crop = 0; crop < CROPS.size(); ++crop)
                            {
                                farm.seeds[crop] = number(1 + uint32(crop));
                                farm.barn[crop] = number(6 + uint32(crop));
                            }
                            farm.golden = number(11);
                            break;
                        default:
                            farm.markDay = number(1);
                            farm.cupDay = number(2);
                            farm.cups = number(3);
                            break;
                    }
                } while (result->NextRow());

            farm.known = true;
            if (first)
            {
                farm.seeds[0] = SEEDS_AT_ONCE;
                SaveFarm(player, farm);
                ChatHandler(player->GetSession()).PSendSysMessage("Poppy has a field for you, at the foot of the ledge where the scarecrow stands. Here are %u wheat seeds to begin with. Click a tile to work on it.", SEEDS_AT_ONCE);
            }
            ShowField(guid, farm);
        }

        // The barn, the tile if one changed, and what they carry if money or an item went with it: all of it or nothing.
        void SaveFarm(Player* player, Farm const& farm, Optional<size_t> number = {}, bool inventory = false)
        {
            CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
            uint32 const guid = player->GetGUID().GetCounter();
            trans->Append(Trinity::StringFormat("REPLACE INTO pet_garden_barn (guid, seed0, seed1, seed2, seed3, seed4, crop0, crop1, crop2, crop3, crop4, golden) "
                "VALUES ({}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {})", guid, farm.seeds[0], farm.seeds[1], farm.seeds[2], farm.seeds[3], farm.seeds[4],
                farm.barn[0], farm.barn[1], farm.barn[2], farm.barn[3], farm.barn[4], farm.golden).c_str());
            if (number)
            {
                Tile const& tile = farm.tiles[*number];
                if (tile.tilled)
                    trans->Append(Trinity::StringFormat("REPLACE INTO pet_garden_farm (guid, tile, crop, grown, counted, wet) VALUES ({}, {}, {}, {}, {}, {})",
                        guid, *number, uint32(tile.crop), tile.grown, tile.counted, tile.wet).c_str());
                else
                    trans->Append(Trinity::StringFormat("DELETE FROM pet_garden_farm WHERE guid = {} AND tile = {}", guid, *number).c_str());
            }
            if (inventory)
                player->SaveInventoryAndGoldToDB(trans);
            CharacterDatabase.CommitTransaction(trans);
        }

        void TakeDown(ObjectGuid& guid)
        {
            if (GameObject* go = guid ? instance->GetGameObject(guid) : nullptr)
                go->AddObjectToRemoveList();
            guid.Clear();
        }

        // Puts something on a tile that only its farmer sees.
        ObjectGuid PutDown(ObjectGuid farmer, size_t number, uint32 entry, float above);

        // The field as it is now, for the one it belongs to.
        void ShowField(ObjectGuid farmer, Farm& farm)
        {
            if (!farm.known)
                return;

            uint32 const now = uint32(GameTime::GetGameTime());
            for (size_t number = 0; number < TILES; ++number)
            {
                Tile& tile = farm.tiles[number];
                tile.Grow();
                if (uint32 const look = !tile.tilled ? GO_WEEDS : tile.wet > now ? GO_WET_SOIL : GO_DRY_SOIL; look != tile.look)
                {
                    TakeDown(tile.soil);
                    tile.soil = PutDown(farmer, number, look, look == GO_DRY_SOIL ? -0.6f : look == GO_WET_SOIL ? -0.76f : 0.0f);      // just the top shows
                    tile.look = look;
                }

                if (!tile.crop)
                    TakeDown(tile.plant);
                else if (!tile.plant)
                    tile.plant = PutDown(farmer, number, GO_FIRST_CROP + tile.crop - 1, 0.1f);
                if (GameObject* plant = tile.plant ? instance->GetGameObject(tile.plant) : nullptr)
                {
                    float const size = plant->GetGOInfo()->size * (tile.Ripe() ? 1.0f : 0.2f + 0.65f * tile.Share());
                    if (std::abs(plant->GetObjectScale() - size) > 0.005f)
                    {
                        plant->SetObjectScale(size);
                        if (GameObject* soil = tile.Ripe() ? instance->GetGameObject(tile.soil) : nullptr)
                            soil->ForceValuesUpdateAtIndex(GAMEOBJECT_DYNAMIC);
                    }
                }
            }
        }

        bool IsRipe(ObjectGuid farmer, size_t number) const
        {
            auto itr = _visitors.find(farmer);
            return itr != _visitors.end() && number < TILES && itr->second.farm.tiles[number].Ripe();
        }

        // "in 5 hours", on a clock that may run faster for a test.
        static std::string HoursOf(uint32 seconds)
        {
            uint32 const minutes = uint32(uint64(seconds) * 60 / FarmHour()) + 1;
            if (minutes < 60)
                return Trinity::StringFormat("{} minute{}", minutes, minutes == 1 ? "" : "s");
            uint32 const hours = (minutes + 30) / 60;
            if (hours < 48)
                return Trinity::StringFormat("{} hour{}", hours, hours == 1 ? "" : "s");
            return Trinity::StringFormat("{} days", (hours + 12) / 24);
        }

        // A click on a tile: what comes next there.
        void Work(Player* player, size_t number, GameObject* clicked)
        {
            Visitor* visitor = Find(player);
            if (!visitor || !visitor->farm.known || number >= TILES)
                return;

            Farm& farm = visitor->farm;
            Tile& tile = farm.tiles[number];
            tile.Grow();
            ChatHandler chat(player->GetSession());
            uint32 const now = uint32(GameTime::GetGameTime());
            if (!tile.tilled)
            {
                tile = Tile{ .tilled = true, .look = tile.look, .soil = tile.soil, .plant = tile.plant };
                SaveFarm(player, farm, number);
                player->HandleEmoteCommand(EMOTE_ONESHOT_ATTACK2HTIGHT);
                player->PlayDirectSound(SOUND_DIGS, player);
                ShowField(player->GetGUID(), farm);
                return;
            }

            if (!tile.crop)
            {
                if (farm.sowing < CROPS.size() && farm.sowingUntil >= now && farm.seeds[farm.sowing])
                    return Plant(player, number, farm.sowing);

                size_t const kinds = size_t(std::count_if(farm.seeds.begin(), farm.seeds.end(), [](uint32 seeds) { return seeds != 0; }));
                if (!kinds)
                    chat.SendSysMessage("You have no seeds. Poppy sells them.");
                else if (kinds == 1)
                    Plant(player, number, size_t(std::find_if(farm.seeds.begin(), farm.seeds.end(), [](uint32 seeds) { return seeds != 0; }) - farm.seeds.begin()));
                else
                {
                    ClearGossipMenuFor(player);
                    for (size_t crop = 0; crop < CROPS.size(); ++crop)
                        if (farm.seeds[crop])
                            AddGossipItemFor(player, GOSSIP_ICON_INTERACT_1, Trinity::StringFormat("{}: ripe in {}, you have {} seed{}", Capital(CROPS[crop].names), HoursOf(CROPS[crop].hours * FarmHour() - 1),
                                farm.seeds[crop], farm.seeds[crop] == 1 ? "" : "s"), GOSSIP_SENDER_MAIN, uint32(crop + 1));
                    SendGossipMenuFor(player, TEXT_PLANT, clicked->GetGUID());
                }
                return;
            }

            if (tile.Ripe())
                return Harvest(player, number);

            if (tile.Thirsty())
            {
                Water(player, farm, number);
                player->HandleEmoteCommand(EMOTE_ONESHOT_USE_STANDING);
                player->PlayDirectSound(SOUND_SPLASH, player);
                return;
            }

            uint32 const left = tile.Needs() - tile.grown;
            chat.PSendSysMessage("The %s will be ripe in %s. The soil is wet for another %s%s.", CROPS[tile.crop - 1].name, HoursOf(left).c_str(), HoursOf(tile.wet - now).c_str(),
                tile.wet - now < left ? ", then it stops growing until somebody waters it" : "");
        }

        static std::string Capital(std::string text)
        {
            text[0] = char(std::toupper(static_cast<unsigned char>(text[0])));
            return text;
        }

        void Plant(Player* player, size_t number, size_t crop)
        {
            Visitor* visitor = Find(player);
            if (!visitor || !visitor->farm.known || number >= TILES || crop >= CROPS.size())
                return;

            Farm& farm = visitor->farm;
            Tile& tile = farm.tiles[number];
            if (!tile.tilled || tile.crop || !farm.seeds[crop])
                return;

            --farm.seeds[crop];
            tile.crop = uint8(crop + 1);
            tile.grown = 0;
            tile.counted = uint32(GameTime::GetGameTime());
            tile.wet = 0;
            farm.sowing = crop;
            farm.sowingUntil = tile.counted + 15;
            SaveFarm(player, farm, number);
            player->HandleEmoteCommand(EMOTE_ONESHOT_KNEEL);
            player->PlayDirectSound(SOUND_PICKED, player);
            ChatHandler(player->GetSession()).PSendSysMessage("You plant %s, %u seed%s left. Now it needs water.", CROPS[crop].one, farm.seeds[crop], farm.seeds[crop] == 1 ? "" : "s");
            ShowField(player->GetGUID(), farm);
        }

        void Water(Player* player, Farm& farm, size_t number)
        {
            Tile& tile = farm.tiles[number];
            tile.Grow();
            tile.wet = uint32(GameTime::GetGameTime()) + WET_HOURS * FarmHour();
            SaveFarm(player, farm, number);
            ShowField(player->GetGUID(), farm);
        }

        void Harvest(Player* player, size_t number)
        {
            Farm& farm = Find(player)->farm;
            Tile& tile = farm.tiles[number];
            size_t const which = tile.crop - 1;
            Crop const& crop = CROPS[which];
            ChatHandler chat(player->GetSession());
            bool const golden = roll_chance_f(float(crop.golden) * float(GoldenChance()) / 100.0f);
            if (!golden && farm.barn[which] >= BARN_MAX)
            {
                chat.PSendSysMessage("You have no room for more %s. Sell some to Poppy or feed them to your pets.", crop.names);
                return;
            }

            tile = Tile{ .look = tile.look, .soil = tile.soil, .plant = tile.plant };
            if (golden)
                ++farm.golden;
            else
                ++farm.barn[which];
            SaveFarm(player, farm, number);
            player->HandleEmoteCommand(EMOTE_ONESHOT_LOOT);
            player->PlayDirectSound(golden ? SOUND_RIGHT : SOUND_PICKED, player);
            if (golden)
            {
                player->CastSpell(player, SPELL_FIREWORK, true);
                chat.PSendSysMessage("|cffffd100You harvest %s, and it is made of gold!|r Show it to Poppy: she gives a Depleted Mark for a golden crop, once a day.", crop.one);
            }
            else
                chat.PSendSysMessage("You harvest %s, you have %u now. Sell it to Poppy, or feed it to one of your pets: it raises %s.", crop.one, farm.barn[which], SKILL_NAMES[crop.skill]);
            ShowField(player->GetGUID(), farm);
        }

        void BuySeeds(Player* player, size_t crop)
        {
            Visitor* visitor = Find(player);
            if (!visitor || !visitor->farm.known || crop >= CROPS.size())
                return;

            Farm& farm = visitor->farm;
            uint32 const cost = CROPS[crop].seed * SEEDS_AT_ONCE;
            if (farm.seeds[crop] + SEEDS_AT_ONCE > BARN_MAX)
                player->GetSession()->SendAreaTriggerMessage("You have more than enough of those.");
            else if (!player->HasEnoughMoney(cost))
                player->GetSession()->SendAreaTriggerMessage("You do not have enough money.");
            else
            {
                player->ModifyMoney(-int32(cost));
                farm.seeds[crop] += SEEDS_AT_ONCE;
                SaveFarm(player, farm, {}, true);
                player->PlayDirectSound(SOUND_COINS, player);
            }
        }

        static uint32 PriceOf(size_t crop) { return CROPS[crop].price * GoldPercent() / 100; }

        void SellHarvest(Player* player, size_t crop)
        {
            Visitor* visitor = Find(player);
            if (!visitor || !visitor->farm.known || crop >= CROPS.size() || !visitor->farm.barn[crop] || !PriceOf(crop))
                return;

            Farm& farm = visitor->farm;
            uint32 const pays = farm.barn[crop] * PriceOf(crop);
            if (!player->ModifyMoney(int32(pays)))
                return;

            uint32 const sold = farm.barn[crop];
            farm.barn[crop] = 0;
            SaveFarm(player, farm, {}, true);
            player->PlayDirectSound(SOUND_COINS, player);
            TC_LOG_INFO("scripts", "Pet Garden: {} sells {} {} for {} copper.", player->GetGUID().ToString(), sold, CROPS[crop].names, pays);
            ChatHandler(player->GetSession()).PSendSysMessage("Poppy pays you %s for %u %s.", Money(pays).c_str(), sold, sold == 1 ? CROPS[crop].name : CROPS[crop].names);
        }

        // Silver for something done in the garden; what it says about it, or nothing when it pays nothing.
        static std::string Pay(Player* player, uint32 silver)
        {
            uint32 const copper = silver * SILVER * GoldPercent() / 100;
            if (!copper || !player->ModifyMoney(int32(copper)))
                return {};

            CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();      // what it was for counts from now on too
            player->SaveInventoryAndGoldToDB(trans);
            CharacterDatabase.CommitTransaction(trans);
            TC_LOG_INFO("scripts", "Pet Garden: {} gets {} copper.", player->GetGUID().ToString(), copper);
            return Money(copper);
        }

        static void SaveMark(Player* player, Farm const& farm)
        {
            CharacterDatabase.Execute(Trinity::StringFormat("REPLACE INTO pet_garden_mark (account, day, cup_day, cups) VALUES ({}, {}, {}, {})",
                player->GetSession()->GetAccountId(), farm.markDay, farm.cupDay, farm.cups).c_str());
        }

        // One a day for all characters of an account together, whatever it is for.
        bool GiveMark(Player* player, Farm& farm, char const* what)
        {
            uint32 const mark = Trinity::Custom::GetDepletedMarkEntryForPlayer(player);
            if (!farm.known || farm.markDay == Today() || !mark)
                return false;

            farm.markDay = Today();
            SaveMark(player, farm);
            TC_LOG_INFO("scripts", "Pet Garden: {} gets depleted mark {} for {}.", player->GetGUID().ToString(), mark, what);
            Give(player, mark, "From the garden", "Your bags were full, so here is your mark by mail. You have earned it!", "Your bags are full: the mark is in your mailbox.");
            return true;
        }

        void SwapGolden(Player* player)
        {
            Visitor* visitor = Find(player);
            if (!visitor || !visitor->farm.golden || !GiveMark(player, visitor->farm, "a golden crop"))
                return;

            --visitor->farm.golden;
            SaveFarm(player, visitor->farm);
        }

        void FeedCrop(Player* player, Creature* pet, GardenPetAI& ai, size_t which)
        {
            Visitor* visitor = Find(player);
            if (!visitor || ai.Owner != player->GetGUID() || which >= CROPS.size() || !visitor->farm.barn[which])
                return;

            Crop const& crop = CROPS[which];
            uint32 const entry = KeyOf(pet);
            PetRecord& record = visitor->pets[entry];
            uint32& value = record.skills[crop.skill];
            if (value >= SKILL_MAX)
                return;

            Species const species = SpeciesOf(entry);
            uint32 const before = value;
            value = std::min(value + (species.first == crop.skill || species.second == crop.skill ? crop.gainGifted : crop.gain), SKILL_MAX);
            --visitor->farm.barn[which];
            SavePet(player, entry, record);
            SaveFarm(player, visitor->farm);

            ai.Attend(player);
            ai.Hop();
            pet->PlayDistanceSound(SOUND_EATS);
            ChatHandler(player->GetSession()).PSendSysMessage("%s eats %s: %s %u -> %u.", pet->GetName().c_str(), crop.one, SKILL_NAMES[crop.skill], before, value);
        }

        // Once in a while a pet that has nothing to do waters a tile of its owner's: the better trained, the more often.
        void UpdateHelp(uint32 diff)
        {
            for (auto& [guid, visitor] : _visitors)
            {
                if (!visitor.loaded || !visitor.farm.known)
                    continue;

                visitor.farm.help -= std::min(visitor.farm.help, diff);
                if (visitor.farm.help)
                    continue;

                visitor.farm.help = urand(30, 60) * IN_MILLISECONDS;
                std::vector<std::pair<Creature*, uint32>> idle;
                uint32 watering = 0;
                for (auto const& [key, pet] : visitor.out)
                    if (Creature* creature = instance->GetCreature(pet))
                    {
                        GardenPetAI* ai = ENSURE_AI(GardenPetAI, creature->AI());
                        if (ai->Watering)
                            watering |= 1u << (ai->Watering - 1);
                        else if (!ai->Busy && !ai->Hiding && !ai->Leaving && !ai->Napping && ai->Bidden == GardenPetAI::Bidding::Free && ai->Settled() && ai->Next < 8 * IN_MILLISECONDS && !visitor.pets[key].WornOut())
                            idle.emplace_back(creature, 50 + Total(visitor.pets[key].skills));
                    }

                std::vector<size_t> dry;
                for (size_t number = 0; number < TILES; ++number)
                {
                    visitor.farm.tiles[number].Grow();
                    if (visitor.farm.tiles[number].Thirsty() && !(watering >> number & 1))
                        dry.push_back(number);
                }
                if (idle.empty() || dry.empty())
                    continue;

                auto const& [pet, weight] = *Trinity::Containers::SelectRandomWeightedContainerElement(idle, [](auto const& one) { return double(one.second); });
                if (!roll_chance_f(25.0f + 60.0f * float(weight - 50) / float(SKILLS * SKILL_MAX)))
                    continue;

                size_t const number = Trinity::Containers::SelectRandomContainerElement(dry);
                GardenPetAI* ai = ENSURE_AI(GardenPetAI, pet->AI());
                G3D::Vector2 const to = PlaceOf(number);
                ai->Watering = uint8(number + 1);
                ai->GoTo(to.x, to.y + 1.2f, 6.0f);
            }
        }

        // It is there.
        void PetWaters(Creature* pet, GardenPetAI& ai)
        {
            size_t const number = ai.Watering - 1;
            ai.Watering = 0;
            ai.Next = 4 * IN_MILLISECONDS;
            auto itr = _visitors.find(ai.Owner);
            Player* player = instance->GetPlayer(ai.Owner);
            G3D::Vector2 const at = PlaceOf(number);
            if (itr == _visitors.end() || !player || !itr->second.farm.tiles[number].Thirsty() || pet->GetDistance2d(CENTRE + at.x, CENTRE + at.y) > 3.0f)
                return;

            Tile const& tile = itr->second.farm.tiles[number];
            pet->SetFacingTo(pet->GetAbsoluteAngle(CENTRE + at.x, CENTRE + at.y));
            ai.Hop(4.0f);
            pet->PlayDistanceSound(SOUND_SPLASH);
            Love(pet);
            ChatHandler(player->GetSession()).PSendSysMessage("%s waters your %s.", pet->GetName().c_str(), CROPS[tile.crop - 1].names);
            Water(player, itr->second.farm, number);
        }

        // -------------------------------------------------------------------------------------------- the drills

        void Train(Player* player, Creature* pet, GardenPetAI& ai, Skill skill)
        {
            Visitor* visitor = Find(player);
            if (!visitor || ai.Owner != player->GetGUID() || ai.Busy)
                return;

            PetRecord const& record = visitor->pets[KeyOf(pet)];
            if (record.WornOut() || record.skills[skill] >= SKILL_MAX)
                return;

            Drill const& drill = DRILLS[skill];
            ai.Wake();
            ai.Busy = true;
            ai.Drilling = skill;
            ai.Trails.clear();
            ai.Speed = drill.speed;
            std::vector<G3D::Vector2> way = { { pet->GetPositionX() - CENTRE, pet->GetPositionY() - CENTRE } };
            way.insert(way.end(), drill.points.begin(), drill.points.end());
            LayTrails(pet, way, ai.Trails);
            ChatHandler(player->GetSession()).PSendSysMessage("%s sets off: %s.", pet->GetName().c_str(), Uncapital(drill.name).c_str());
        }

        static std::string WithArticle(std::string const& word) { return (std::string_view("AEIOUaeiou").find(word[0]) != std::string_view::npos ? "an " : "a ") + word; }

        static std::string Uncapital(std::string text)
        {
            text[0] = char(std::tolower(text[0]));
            return text;
        }

        // It has run its way. True: there is more to do.
        bool DrillGoesOn(Creature* pet, GardenPetAI& ai)
        {
            // The jump is laid when it stands on the ledge.
            if (!DRILLS[*ai.Drilling].jump || pet->GetPositionZ() < 3.0f)
                return false;

            ai.Speed = 9.0f;
            ai.Trails.push_back(Glide(pet, LEDGE_LANDING));
            return true;
        }

        void Drilled(Creature* pet, GardenPetAI& ai)
        {
            Skill const skill = *ai.Drilling;
            ai.Drilling.reset();
            ai.Busy = false;
            ai.Next = 6 * IN_MILLISECONDS;

            Player* player = instance->GetPlayer(ai.Owner);
            Visitor* visitor = player ? Find(player) : nullptr;
            if (!visitor)
                return;

            uint32 const entry = KeyOf(pet);
            PetRecord& record = visitor->pets[entry];
            Mood const& mood = record.Feels();
            int32 const help = std::exchange(ai.Cheered, false) ? CHEERED_HELPS : 0;
            int32 const roll = irand(0, 99);
            bool const great = roll < mood.great + help;
            bool const poor = !great && roll >= 100 - std::max(0, mood.poor - help);

            Species const species = SpeciesOf(entry);
            Skill const costs = DRILLS[skill].costs;
            uint32 gain = species.first == skill || species.second == skill ? DRILL_GAIN_GIFTED : DRILL_GAIN;
            gain = great ? gain * 3 / 2 : poor ? gain / 2 : gain;
            uint32 const before = record.skills[skill], other = record.skills[costs];
            record.skills[skill] = std::min(before + gain, SKILL_MAX);
            record.skills[costs] = other - std::min(other, DRILL_LOSS);
            record.Tire();
            SavePet(player, entry, record);

            std::string lost;
            if (record.skills[costs] != other)
                lost = Trinity::StringFormat(", {} {} -> {}", SKILL_NAMES[costs], other, record.skills[costs]);
            ChatHandler(player->GetSession()).PSendSysMessage("%s %s %s %u -> %u%s. It is %s now.", pet->GetName().c_str(),
                great ? "did great!" : poor ? "was too tired to do well." : "did well.", SKILL_NAMES[skill], before, record.skills[skill], lost.c_str(), record.Feels().name);

            if (great)
                Love(pet);
            if (record.WornOut() && species.sleeps && !pet->HasUnitMovementFlag(MOVEMENTFLAG_SWIMMING))
                ai.Nap(45 * IN_MILLISECONDS);
            else if (!poor)
                ai.Hop();
        }

        // -------------------------------------------------------------------------------------------- the shrine

        void OpenShrine(Player* player)
        {
            Visitor* visitor = Find(player);
            if (!visitor)
                return;

            for (auto const& [key, spell] : visitor->owned)
                if (ShrinePet const* pet = key & SHRINE_PET ? _shrine.Find(key) : nullptr)
                    Tell(player, Trinity::StringFormat("WOKE:{}^{}^{}^{}^{}", pet->addon, NameIn(*visitor, key), pet->kind, pet->companion.entry, uint32(pet->rarity)));
            Tell(player, Trinity::StringFormat("SHRINE:{}", WakesADay() - std::min(WakesADay(), visitor->WokenToday())));
        }

        void WakeAddon(Player* player, std::string const& addon)
        {
            Visitor* visitor = Find(player);
            if (!visitor || visitor->owned.count(Shrine::KeyOf(addon)))
                return;

            uint32 const woken = visitor->WokenToday();
            if (woken >= WakesADay())
            {
                ChatHandler(player->GetSession()).SendSysMessage("The shrine is quiet for today. Come back tomorrow to wake another addon.");
                return;
            }

            ShrinePet const* pet = _shrine.Wake(addon, player->GetName());
            if (!pet)
                return;

            uint32 const key = pet->companion.key;
            visitor->owned[key] = pet->companion.spell;
            PetRecord& record = visitor->pets[key];
            if (!record.since)
            {
                record.skills = pet->skills;
                record.since = uint32(GameTime::GetGameTime());
            }
            record.wish = 1;
            SavePet(player, key, record);

            // Somebody makes room for it when the garden is full.
            if (!HasRoom(*visitor))
            {
                std::vector<uint32> out;
                for (auto const& [other, guid] : visitor->out)
                    out.push_back(other);
                std::sort(out.begin(), out.end(), [&](uint32 left, uint32 right) { return Total(visitor->pets[left].skills) < Total(visitor->pets[right].skills); });
                for (uint32 other : out)
                    if (SendHome(*visitor, other))
                        break;
            }

            char const* glow = GLOWS[pet->glow].name;
            if (Creature* creature = PutOut(player, *visitor, key, SHRINE + G3D::Vector2(2.2f, 1.6f)))
            {
                Love(creature);
                creature->CastSpell(creature, SPELL_WAKES, true);
                ENSURE_AI(GardenPetAI, creature->AI())->Attend(player);
            }
            std::string what = WithArticle(RARITIES[pet->rarity].name) + " pet";
            if (*glow)
                what += " with " + WithArticle(glow) + " glow";
            if (pet->rarity + 1u == RARITIES.size())
                Sound(SOUND_CHEER);
            Call(Trinity::StringFormat("{} wakes in the shrine! It is {}{}!", pet->companion.name, pet->kind != pet->companion.name ? pet->kind + ", " : std::string(), what));
            Tell(player, Trinity::StringFormat("WAKES:{}^{}^{}^{}^{}^{}^{}^{}", addon, NameIn(*visitor, key), pet->kind, pet->companion.entry, uint32(pet->rarity), glow, pet->finder == player->GetName() ? "" : pet->finder, WakesADay() - woken - 1));
            ChatHandler chat(player->GetSession());
            if (pet->finder == player->GetName())
                chat.PSendSysMessage("%s lives in your garden now. You are the first one ever to wake it!", pet->companion.name.c_str());
            else
                chat.PSendSysMessage("%s lives in your garden now. %s was the first one to wake it.", pet->companion.name.c_str(), pet->finder.c_str());
        }

        // ------------------------------------------------------------------------------------------ expeditions

        void SetOff(Player* player, Creature* pet, GardenPetAI& ai, uint32 number)
        {
            Visitor* visitor = Find(player);
            if (!visitor || ai.Owner != player->GetGUID() || ai.Busy || number >= PLACES.size() || visitor->Away() >= AWAY_MAX)
                return;

            PetRecord& record = visitor->pets[ai.Key];
            if (record.WornOut())
                return;

            Place const& place = PLACES[number];
            record.place = number + 1;
            record.back = uint32(GameTime::GetGameTime()) + place.hours * HourSeconds();
            SavePet(player, ai.Key, record);
            _expeditions.Set(player->GetGUID(), ai.Key, record.back);

            ai.Wake();
            ai.Busy = ai.Leaving = true;
            ai.GoTo(GATE.x, GATE.y, 7.0f);
            Love(pet);
            ChatHandler(player->GetSession()).PSendSysMessage("%s sets off for %s. It will be back in %s.", pet->GetName().c_str(), place.name, InTime(record.back).c_str());
        }

        // It has reached the gate.
        void Gone(Creature* pet, GardenPetAI& ai)
        {
            if (auto visitor = _visitors.find(ai.Owner); visitor != _visitors.end())
            {
                visitor->second.out.erase(ai.Key);
                visitor->second.listOld = true;
            }
            pet->DespawnOrUnsummon();
        }

        static std::string InTime(uint32 when)
        {
            uint32 const now = uint32(GameTime::GetGameTime());
            uint32 const minutes = when > now ? (when - now + MINUTE - 1) / MINUTE : 0;
            if (minutes < 100)
                return Trinity::StringFormat("{} minute{}", minutes, minutes == 1 ? "" : "s");
            return Trinity::StringFormat("{} hours", (minutes + 30) / 60);
        }

        void Homecomings()
        {
            uint32 const now = uint32(GameTime::GetGameTime());
            for (auto& [guid, visitor] : _visitors)
                if (Player* player = visitor.loaded ? instance->GetPlayer(guid) : nullptr)
                {
                    for (auto& [key, record] : visitor.pets)
                        if (record.place && record.back <= now && !visitor.out.count(key))
                            ComeHome(player, visitor, key, record);
                    NewFriends(player, visitor);
                }
        }

        void ComeHome(Player* player, Visitor& visitor, uint32 key, PetRecord& record)
        {
            Place const& place = PLACES[record.place - 1];
            uint32 const number = record.place;
            record.place = record.back = 0;
            _expeditions.Done(player->GetGUID(), key);
            Companion const* companion = CompanionOf(key);
            if (!companion || !visitor.owned.count(key))
            {
                SavePet(player, key, record);
                return;
            }

            // 0..100 in the two skills that count there: from one great day in five to seven in ten, from two poor ones in five to none.
            int32 const good = int32(record.skills[place.first] + record.skills[place.second]) / 2;
            int32 const roll = irand(0, 99);
            bool const great = roll < 20 + good / 2;
            bool const poor = !great && roll >= 60 + good * 2 / 5;
            uint32 const fruit = std::max(1u, great ? place.fruit * 3 / 2 : poor ? place.fruit / 2 : place.fruit);

            std::vector<std::string> brings;
            std::array<uint32, 2> const found = { fruit - fruit / 2, fruit / 2 };
            std::array<Skill, 2> const kinds = { place.first, place.second };
            for (size_t i = 0; i < 2; ++i)
                if (uint32 const more = std::min(found[i], BASKET_MAX - std::min(BASKET_MAX, visitor.basket[kinds[i]])))
                {
                    visitor.basket[kinds[i]] += more;
                    brings.push_back(Trinity::StringFormat("{} {}", more, more == 1 ? FRUIT_NAMES[kinds[i]] : FRUITS_NAMES[kinds[i]]));
                }

            if (!poor && roll_chance_i(place.ornament + (great ? 20 : 0)))
            {
                std::vector<size_t> missing;
                for (size_t i = (number - 1) * ORNAMENTS_EACH; i < number * ORNAMENTS_EACH; ++i)
                    if (!(visitor.ornaments >> i & 1))
                        missing.push_back(i);
                if (!missing.empty())
                {
                    size_t const which = Trinity::Containers::SelectRandomContainerElement(missing);
                    visitor.ornaments |= 1u << which;
                    brings.push_back(std::string(ORNAMENTS[which].name) + " for your garden");
                    if (_gardens.HostOf(instance->GetInstanceId()) == player->GetGUID())
                        PutUp(which);
                }
            }

            bool const friends = PrizeItem() && sObjectMgr->GetItemTemplate(PrizeItem()) && roll_chance_i(place.friends + (great ? place.friends : 0));
            if (friends)
                brings.push_back("a new friend");
            uint32 const silver = place.hours * PLACE_SILVER_AN_HOUR;
            if (std::string const coins = Pay(player, great ? silver * 3 / 2 : poor ? silver / 2 : silver); !coins.empty())
                brings.push_back(coins);
            if (great && roll_chance_i(PLACE_MARK_CHANCE) && GiveMark(player, visitor.farm, "an expedition"))
                brings.push_back("a Depleted Mark");

            SavePet(player, key, record);
            SaveVisitor(player, visitor);

            std::string list;
            for (size_t i = 0; i < brings.size(); ++i)
                list += (i ? i + 1 == brings.size() ? " and " : ", " : "") + brings[i];
            if (list.empty())
                list = "nothing, your basket is full";
            std::string const name = NameIn(visitor, key);
            std::string const story = Trinity::StringFormat(fmt::runtime(place.stories[great ? urand(0, 2) : poor ? urand(5, 6) : urand(3, 4)]), name);
            Tell(player, Trinity::StringFormat("CARD:{}^{}^{}^{}^{}^{}", name, companion->entry, number, great ? 3 : poor ? 1 : 2, story, list));
            ChatHandler(player->GetSession()).PSendSysMessage("%s is back from %s. %s It brings you %s.", name.c_str(), place.name, story.c_str(), list.c_str());
            if (friends)
                GivePet(player);

            if (Creature* pet = PutOut(player, visitor, key, GATE))
            {
                Love(pet);
                G3D::Vector2 const at(player->GetPositionX() - CENTRE + 2.0f, player->GetPositionY() - CENTRE);
                ENSURE_AI(GardenPetAI, pet->AI())->Come(OnLawn(at.x, at.y) ? at : LAWN);
            }
        }

        // --------------------------------------------------------------------------------------------- the games

        void Play(Player* player, uint8 game)
        {
            Visitor* visitor = Find(player);
            if (!visitor || game >= GAMES || !visitor->gamesKnown)
                return;

            if (game == HIDE_AND_SEEK)
                StartHunt(player);
            else if (game == BARRELS)
                StartShell(player);
            else
            {
                visitor->playing = game;
                visitor->playingSince = getMSTime();
                Optional<Companion> const friend_ = SomeFriend(*visitor);
                Tell(player, Trinity::StringFormat("GAME:{}^{}^{}^{}", game + 1, visitor->games[game].best, friend_ ? friend_->entry : 0, friend_ ? friend_->name : std::string("A pet")));
            }
        }

        // One of their own to play with, or any.
        Optional<Companion> SomeFriend(Visitor const& visitor)
        {
            std::vector<uint32> out;
            for (auto const& [key, guid] : visitor.out)
                out.push_back(key);
            if (!out.empty())
            {
                uint32 const key = Trinity::Containers::SelectRandomContainerElement(out);
                if (Companion const* companion = CompanionOf(key))
                    return Named(*companion, NameIn(visitor, key));
            }
            if (_companionSpells.empty())
                return std::nullopt;
            return _companions[Trinity::Containers::SelectRandomContainerElement(_companionSpells)];
        }

        // What the client's window says.
        void Report(Player* player, uint8 game, uint32 score)
        {
            Visitor* visitor = Find(player);
            if (!visitor || game >= GAMES || !GAME[game].window || visitor->playing != game)
                return;

            visitor->playing = GAMES;
            float const seconds = GetMSTimeDiffToNow(visitor->playingSince) / 1000.0f;
            if (score > GAME[game].most || (score && (seconds < GAME[game].seconds || score > seconds * GAME[game].perSecond)))
                return;
            Scored(player, *visitor, game, score);
        }

        void Scored(Player* player, Visitor& visitor, uint8 game, uint32 score)
        {
            if (!visitor.gamesKnown)
                return;

            GameRecord& record = visitor.games[game];
            bool const best = score > record.best;
            record.best = std::max(record.best, score);
            if (record.day != Today())
            {
                record.day = Today();
                record.paid = 0;
            }

            // The day's best result counts: a better one brings what is missing.
            uint32 const level = uint32(std::count_if(GAME[game].levels.begin(), GAME[game].levels.end(), [score](uint32 needed) { return score >= needed; }));
            std::map<uint8, uint32> found;
            for (; record.paid < level; ++record.paid)
            {
                std::vector<uint8> room;
                for (uint8 kind = 0; kind < SKILLS; ++kind)
                    if (visitor.basket[kind] < BASKET_MAX)
                        room.push_back(kind);
                if (room.empty())
                    break;

                uint8 const kind = Trinity::Containers::SelectRandomContainerElement(room);
                ++visitor.basket[kind];
                ++found[kind];
            }

            std::string brings;
            uint32 silver = 0;
            for (auto const& [kind, number] : found)
            {
                silver += number * GAME_SILVER;
                brings += Trinity::StringFormat("{}{} {}", brings.empty() ? "" : ", ", number, number == 1 ? FRUIT_NAMES[kind] : FRUITS_NAMES[kind]);
            }
            if (!found.empty())
            {
                if (std::string const coins = Pay(player, silver); !coins.empty())
                    brings += " and " + coins;
                SaveVisitor(player, visitor);
            }
            CharacterDatabase.Execute(Trinity::StringFormat("REPLACE INTO pet_garden_game (guid, game, best, day, paid) VALUES ({}, {}, {}, {}, {})",
                player->GetGUID().GetCounter(), uint32(game), record.best, record.day, record.paid).c_str());

            if (GAME[game].window)
                Tell(player, Trinity::StringFormat("SCORED:{}^{}^{}^{}", game + 1, score, record.best, brings));
            ChatHandler chat(player->GetSession());
            if (!GAME[game].window)
                chat.PSendSysMessage(game == HIDE_AND_SEEK ? "You found %u of them.%s" : score == 1 ? "You got it right %u time.%s" : "You got it right %u times.%s", score, best && score ? " Your best so far!" : "");
            if (!brings.empty())
                chat.PSendSysMessage("You win %s.", brings.c_str());
            else if (record.paid == GAME[game].levels.size() && level == record.paid)
                chat.SendSysMessage("You have won all this game brings today. Tomorrow there is more.");
            else if (record.paid < level)
                chat.SendSysMessage("Your basket is full. Feed some fruit to your pets, and this game still has some for you.");
        }

        std::string GameLine(Visitor const& visitor, uint8 game) const
        {
            GameRecord const& record = visitor.games[game];
            uint32 const paid = record.day == Today() ? record.paid : 0;
            std::string line = GAME[game].menu;
            if (record.best)
                line += Trinity::StringFormat(" Your best: {}.", record.best);
            if (paid < GAME[game].levels.size())
            {
                uint32 const fruit = GAME[game].levels.size() - paid;
                uint32 const copper = fruit * GAME_SILVER * SILVER * GoldPercent() / 100;
                line += Trinity::StringFormat(" |cff1a7a1a({} fruit{}{} to win)|r", fruit, copper ? " and " : "", copper ? Money(copper) : "");
            }
            return line;
        }

        // Hide and seek.
        void StartHunt(Player* player)
        {
            if (_hunt.timer)
            {
                ChatHandler(player->GetSession()).SendSysMessage("They are hiding already. Join in!");
                return;
            }

            // Those nobody has here come first: with somebody's whole collection out there are none, and the others have to do.
            std::vector<uint32> kinds;
            for (auto const& [entry, spell] : _spellOf)
                kinds.push_back(entry);
            Trinity::Containers::RandomShuffle(kinds);
            std::stable_partition(kinds.begin(), kinds.end(), [&](uint32 entry)
            {
                return std::none_of(_visitors.begin(), _visitors.end(), [entry](auto const& visitor) { return visitor.second.out.count(entry) != 0; });
            });

            _hunt = Hunt();
            std::vector<std::string> names;
            for (uint32 entry : kinds)
            {
                Companion const* companion = CompanionOf(entry);
                if (_hunt.hidden.size() >= HIDING_PLACES.size())
                    break;
                if (std::find(names.begin(), names.end(), companion->name) != names.end())
                    continue;

                size_t const place = _hunt.hidden.size();
                Creature* pet = Summon(*companion, ObjectGuid::Empty, { HIDING_PLACES[place].x, HIDING_PLACES[place].y }, true);
                if (!pet)
                    continue;

                GardenPetAI* ai = ENSURE_AI(GardenPetAI, pet->AI());
                ai->Busy = ai->Hiding = true;
                pet->ReplaceAllNpcFlags(UNIT_NPC_FLAG_GOSSIP);
                _hunt.hidden[pet->GetGUID()] = place;
                names.push_back(companion->name);
            }
            if (_hunt.hidden.empty())
                return;

            _hunt.timer = 2 * MINUTE * IN_MILLISECONDS;
            _hunt.found[player->GetGUID()] = 0;
            Call("They are all hiding now. Two minutes, off you go!");
            Sound(SOUND_HORN);
            NextWanted();
        }

        void NextWanted()
        {
            if (_hunt.hidden.empty())
            {
                Shout("You found them all!");
                EndHunt();
                return;
            }

            _hunt.wanted = Trinity::Containers::SelectRandomContainerElement(_hunt.hidden).first;
            _hunt.clock = 0;
            _hunt.hinted = false;
            if (Creature* pet = instance->GetCreature(_hunt.wanted))
                Shout(Trinity::StringFormat("Find {}!", pet->GetName()));
        }

        void Found(Player* player, Creature* pet)
        {
            Creature* wanted = _hunt.timer ? instance->GetCreature(_hunt.wanted) : nullptr;
            if (!wanted || !Find(player) || !_hunt.hidden.count(pet->GetGUID()))
                return;

            if (pet != wanted)
            {
                player->GetSession()->SendAreaTriggerMessage("That is %s. Find %s!", pet->GetName().c_str(), wanted->GetName().c_str());
                return;
            }

            ++_hunt.found[player->GetGUID()];
            player->PlayDirectSound(SOUND_RIGHT, player);
            _hunt.hidden.erase(pet->GetGUID());
            pet->ReplaceAllNpcFlags(UNIT_NPC_FLAG_NONE);
            Love(pet);
            ENSURE_AI(GardenPetAI, pet->AI())->Hop(4.0f);
            pet->DespawnOrUnsummon(2s);
            NextWanted();
        }

        void UpdateHunt(uint32 diff)
        {
            if (!_hunt.timer)
                return;

            uint32 const before = _hunt.timer;
            _hunt.timer -= std::min(_hunt.timer, diff);
            if (!_hunt.timer)
            {
                Shout("Time! Out they come.");
                EndHunt();
                return;
            }
            if (before > 30 * IN_MILLISECONDS && _hunt.timer <= 30 * IN_MILLISECONDS)
                Call("Thirty seconds left!");

            // After a while a word about the place, and then it cannot sit still any more.
            Creature* pet = instance->GetCreature(_hunt.wanted);
            uint32 const clock = _hunt.clock;
            _hunt.clock += diff;
            if (!pet)
                return;
            if (!_hunt.hinted && _hunt.clock >= 10 * IN_MILLISECONDS)
            {
                _hunt.hinted = true;
                Shout(Trinity::StringFormat("{} is {}!", pet->GetName(), HIDING_PLACES[_hunt.hidden[_hunt.wanted]].where));
            }
            if (_hunt.clock >= 20 * IN_MILLISECONDS && clock / 4000 != _hunt.clock / 4000)
            {
                Love(pet);
                ENSURE_AI(GardenPetAI, pet->AI())->Hop(5.0f);
            }
        }

        void EndHunt()
        {
            Hunt const over = std::exchange(_hunt, Hunt());
            for (auto const& [guid, place] : over.hidden)
                if (Creature* pet = instance->GetCreature(guid))
                    pet->DespawnOrUnsummon();
            for (auto const& [guid, found] : over.found)
                if (Player* player = instance->GetPlayer(guid))
                    if (Visitor* visitor = Find(player))
                        Scored(player, *visitor, HIDE_AND_SEEK, found);
        }

        // The three barrels.
        static G3D::Vector2 BarrelPlace(uint8 place) { return BARRELS_AT + G3D::Vector2(0.0f, BARRELS_APART * (float(place) - 1.0f)); }

        Creature* Barrel(uint8 number) { return instance->GetCreature(_shell.barrels[number]); }

        void StartShell(Player* player)
        {
            ChatHandler chat(player->GetSession());
            if (_shell.stage != ShellStage::None)
            {
                chat.SendSysMessage("Somebody is playing with the barrels. Try again in a moment.");
                return;
            }

            Optional<Companion> const friend_ = SomeFriend(*Find(player));
            Creature* pet = friend_ ? Summon(*friend_, ObjectGuid::Empty, BARRELS_AT + G3D::Vector2(4.0f, 0.0f), true) : nullptr;
            if (!pet)
                return;

            _shell = Shell();
            _shell.player = player->GetGUID();
            _shell.pet = pet->GetGUID();
            ENSURE_AI(GardenPetAI, pet->AI())->Busy = true;
            for (uint8 number = 0; number < 3; ++number)
            {
                G3D::Vector2 const at = BarrelPlace(number);
                float const x = CENTRE + at.x, y = CENTRE + at.y;
                if (Creature* barrel = instance->SummonCreature(NPC_BARREL, Position(x, y, instance->GetHeight(PHASEMASK_NORMAL, x, y, 30.0f, true, 60.0f), float(M_PI))))
                {
                    barrel->SetFaction(FACTION_GARDEN);
                    barrel->SetImmuneToAll(true);
                    barrel->SetReactState(REACT_PASSIVE);
                    _shell.barrels[number] = barrel->GetGUID();
                }
            }
            Call(Trinity::StringFormat("Keep your eyes on {}!", pet->GetName()));
            HopIn();
        }

        void HopIn()
        {
            Creature* pet = instance->GetCreature(_shell.pet);
            if (!pet)
                return;

            _shell.stage = ShellStage::HopsIn;
            _shell.timer = 2600;
            _shell.holds = uint8(urand(0, 2));
            G3D::Vector2 const into = BarrelPlace(_shell.at[_shell.holds]);
            ENSURE_AI(GardenPetAI, pet->AI())->GoTo(into.x, into.y, 4.0f);
        }

        // Two barrels trade places, each on half a circle around the middle between them.
        void Swap(uint32 time)
        {
            uint8 const first = uint8(urand(0, 2)), second = uint8((first + urand(1, 2)) % 3);
            G3D::Vector2 const a = BarrelPlace(_shell.at[first]), b = BarrelPlace(_shell.at[second]);
            std::swap(_shell.at[first], _shell.at[second]);
            G3D::Vector2 const middle = (a + b) / 2.0f, arm = a - middle, across(arm.y * 0.55f, -arm.x * 0.55f);
            for (uint8 which = 0; which < 2; ++which)
            {
                Creature* barrel = Barrel(which ? second : first);
                if (!barrel)
                    continue;

                float const sign = which ? -1.0f : 1.0f;
                Movement::PointsArray points;
                float length = 0.0f;
                for (uint32 step = 0; step <= 8; ++step)
                {
                    float const angle = float(M_PI) * float(step) / 8.0f;
                    G3D::Vector2 const at = middle + (arm * std::cos(angle) + across * std::sin(angle)) * sign;
                    float const x = CENTRE + at.x, y = CENTRE + at.y;
                    points.emplace_back(x, y, instance->GetHeight(PHASEMASK_NORMAL, x, y, 30.0f, true, 60.0f));
                    if (step)
                        length += (points[step] - points[step - 1]).length();
                }
                Movement::MoveSplineInit init(barrel);
                init.MovebyPath(points);
                init.SetVelocity(length * IN_MILLISECONDS / time);
                init.SetOrientationFixed(true);
                init.Launch();
            }
        }

        void UpdateShell(uint32 diff)
        {
            if (_shell.stage == ShellStage::None)
                return;

            Creature* pet = instance->GetCreature(_shell.pet);
            Player* player = instance->GetPlayer(_shell.player);
            if (!pet || !player || !Barrel(0) || !Barrel(1) || !Barrel(2))
            {
                EndShell();
                return;
            }

            _shell.timer -= std::min(_shell.timer, diff);
            if (_shell.timer)
                return;

            switch (_shell.stage)
            {
                case ShellStage::HopsIn:
                    pet->SetVisible(false);
                    _shell.stage = ShellStage::Shuffle;
                    _shell.swaps = 2 + _shell.round;
                    _shell.timer = 700;
                    break;
                case ShellStage::Shuffle:
                    if (_shell.swaps)
                    {
                        --_shell.swaps;
                        uint32 const time = std::max<int32>(280, 950 - 85 * int32(_shell.round));
                        Swap(time);
                        _shell.timer = time + 90;
                        break;
                    }
                    for (uint8 number = 0; number < 3; ++number)
                        Barrel(number)->ReplaceAllNpcFlags(UNIT_NPC_FLAG_GOSSIP);
                    Shout("Which one is it in?");
                    _shell.stage = ShellStage::Guess;
                    _shell.timer = 20 * IN_MILLISECONDS;
                    break;
                case ShellStage::Guess:
                    Call("It got bored and came out by itself.");
                    Reveal(false);
                    break;
                case ShellStage::Reveal:
                    if (!_shell.right || _shell.round >= ROUNDS_MAX)
                    {
                        EndShell();
                        break;
                    }
                    ++_shell.round;
                    HopIn();
                    break;
                default:
                    break;
            }
        }

        void Guess(Player* player, Creature const* barrel)
        {
            if (_shell.stage != ShellStage::Guess || _shell.player != player->GetGUID())
                return;

            bool const right = _shell.barrels[_shell.holds] == barrel->GetGUID();
            Shout(right ? _shell.round >= ROUNDS_MAX ? "Right again! Nobody can fool you." : "Right! Once more, a little faster." : "No, it was in another one.");
            Sound(right ? SOUND_RIGHT : SOUND_WRONG);
            Reveal(right);
        }

        void Reveal(bool right)
        {
            for (uint8 number = 0; number < 3; ++number)
                Barrel(number)->ReplaceAllNpcFlags(UNIT_NPC_FLAG_NONE);
            _shell.right = right;
            _shell.stage = ShellStage::Reveal;
            _shell.timer = 3 * IN_MILLISECONDS;

            Creature* pet = instance->GetCreature(_shell.pet);
            Creature* barrel = Barrel(_shell.holds);
            pet->NearTeleportTo(barrel->GetPositionX(), barrel->GetPositionY(), barrel->GetPositionZ(), 0.0f);
            pet->SetVisible(true);
            G3D::Vector2 const out = BarrelPlace(_shell.at[_shell.holds]) + G3D::Vector2(3.0f, 0.0f);
            ENSURE_AI(GardenPetAI, pet->AI())->Leap(G3D::Vector3(CENTRE + out.x, CENTRE + out.y,
                instance->GetHeight(PHASEMASK_NORMAL, CENTRE + out.x, CENTRE + out.y, 30.0f, true, 60.0f)), 6.0f, 1.5f);
            if (right)
                Love(pet);
        }

        void EndShell()
        {
            Shell const over = std::exchange(_shell, Shell());
            if (over.stage == ShellStage::None)
                return;

            if (Creature* pet = instance->GetCreature(over.pet))
                pet->DespawnOrUnsummon();
            for (ObjectGuid guid : over.barrels)
                if (Creature* barrel = instance->GetCreature(guid))
                    barrel->DespawnOrUnsummon();
            if (Player* player = instance->GetPlayer(over.player))
                if (Visitor* visitor = Find(player))
                    Scored(player, *visitor, BARRELS, over.right && over.stage == ShellStage::Reveal ? over.round : over.round - 1);
        }

        // One of the host's finds stands in the garden.
        void PutUp(size_t number)
        {
            if (_standing >> number & 1)
                return;

            _standing |= 1 << number;
            Ornament const& ornament = ORNAMENTS[number];
            float const x = CENTRE + ornament.x, y = CENTRE + ornament.y;
            float const z = instance->GetHeight(PHASEMASK_NORMAL, x, y, 30.0f, true, 60.0f) + ornament.above;
            if (Creature* keeper = Keeper())
                keeper->SummonGameObject(GO_FIRST_ORNAMENT + uint32(number), Position(x, y, z, ornament.facing),
                    QuaternionData::fromEulerAnglesZYX(ornament.facing, 0.0f, 0.0f), 0s, GO_SUMMON_TIMED_DESPAWN);
        }

        // ---------------------------------------------------------------------------------------------- the race

        Creature* Keeper() { return instance->GetCreature(_keeper); }

        // The keeper says it, and it is heard on the ledge and behind the pond as well.
        void Call(std::string const& text)
        {
            if (Creature* keeper = Keeper())
            {
                WorldPacket data;
                ChatHandler::BuildChatPacket(data, CHAT_MSG_MONSTER_SAY, LANG_UNIVERSAL, keeper, nullptr, text);
                instance->SendToPlayers(&data);
            }
        }

        bool IsEntered(ObjectGuid pet) const
        {
            return std::any_of(_entered.begin(), _entered.end(), [&](Racer const& racer) { return racer.guid == pet; });
        }

        bool IsFighting(ObjectGuid pet) const
        {
            return _bout.stage != BoutStage::None && (_bout.fighters[0].guid == pet || _bout.fighters[1].guid == pet);
        }

        // Somebody's friendly race has places left; as many of one's own pets as one likes.
        bool CanJoinRace() const { return _stage == RaceStage::Lineup && !_cup && _entered.size() < LANES; }
        bool CanStartRace() const { return _stage == RaceStage::None; }
        char const* CourseName() const { return COURSES[_course].name; }

        void Enter(Player* player, Creature* pet, GardenPetAI& ai, size_t course, bool cup)
        {
            Visitor* visitor = Find(player);
            if (!visitor || ai.Owner != player->GetGUID() || (!CanStartRace() && !CanJoinRace()))
                return;

            if (CanStartRace())
            {
                _cup = cup;
                _cupOwner = player->GetGUID();
                _cupPet = pet->GetGUID();
                _rank = std::min<uint8>(visitor->pets[KeyOf(pet)].rank[RACES], RANKS - 1);
                _course = cup ? RANK_COURSE[_rank] : std::min(course, COURSES.size() - 1);
            }

            Racer racer;
            racer.guid = pet->GetGUID();
            racer.owner = player->GetGUID();
            racer.name = pet->GetName() + " (" + player->GetName() + ")";
            racer.skills = visitor->pets[KeyOf(pet)].skills;
            racer.cheered = std::exchange(ai.Cheered, false);
            _entered.push_back(racer);

            ai.Wake();
            ai.Busy = true;
            ai.OnStage(true);
            ai.GoTo(LanePoint({ -38, 6 }, _entered.size() - 1).x, LanePoint({ -38, 6 }, _entered.size() - 1).y, 7.0f);

            if (_stage == RaceStage::None)
            {
                _stage = RaceStage::Lineup;
                // Nobody can join a cup, and alone with one pet there is nobody to wait for.
                bool const wait = !_cup && (_visitors.size() > 1 || visitor->out.size() > 1);
                _timer = wait ? 15 * IN_MILLISECONDS : 6 * IN_MILLISECONDS;
                if (_cup)
                    Call(Trinity::StringFormat("{} goes for the race cup of rank {}: the {}!", racer.name, RANK_NAMES[_rank], CourseName()));
                else
                    Call(Trinity::StringFormat("{} is at the start line for the {}!{}", racer.name, CourseName(), wait ? " It begins in 15 seconds, bring more pets!" : " Let me find somebody to race."));
                _around = _cup ? uint32(RANK_LEVEL[_rank]) * SKILLS : Total(racer.skills);
                FindRivals(player->GetGUID(), _around, _rivals);
            }
            else
                Call(racer.name + " joins the race!");
        }

        // Pets other players raised, about as good as this one.
        void FindRivals(ObjectGuid player, uint32 total, std::vector<Rival>& rivals)
        {
            rivals.clear();
            _queries.AddCallback(CharacterDatabase.AsyncQuery(Trinity::StringFormat(
                "SELECT p.guid, p.pet, p.run, p.swim, p.fly, p.power, p.stamina, c.name, p.nick FROM pet_garden_pet p JOIN characters c ON c.guid = p.guid "
                "WHERE p.guid <> {} AND p.run + p.swim + p.fly + p.power + p.stamina BETWEEN {} AND {} ORDER BY RAND() LIMIT {}",
                player.GetCounter(), std::max<int32>(1, int32(total) - 40), total + 40, LANES).c_str()).WithCallback([&rivals](QueryResult result)
            {
                if (!result)
                    return;

                do
                {
                    Field* fields = result->Fetch();
                    Rival rival;
                    rival.owner = ObjectGuid::Create<HighGuid::Player>(fields[0].GetUInt32());
                    rival.key = fields[1].GetUInt32();
                    for (uint8 skill = 0; skill < SKILLS; ++skill)
                        rival.skills[skill] = fields[2 + skill].GetUInt32();
                    rival.ownerName = fields[7].GetString();
                    rival.nick = fields[8].GetString();
                    rivals.push_back(rival);
                } while (result->NextRow());
            }));
        }

        static G3D::Vector2 LanePoint(G3D::Vector2 const& at, size_t lane)
        {
            G3D::Vector2 const inward = -at / std::max(1.0f, at.length());
            return at + inward * ((float(lane) - float(LANES - 1) / 2.0f) * 1.2f);
        }

        void FillLanes()
        {
            for (Rival const& rival : _rivals)
            {
                if (_entered.size() >= LANES)
                    break;

                Companion const* companion = CompanionOf(rival.key);
                if (!companion || _visitors.count(rival.owner))
                    continue;

                Companion const named = Named(*companion, rival.nick);
                AddGuest(named, rival.owner, named.name + " (" + rival.ownerName + ")", rival.skills);
            }

            // Nobody's pets for the lanes that are left, a little worse or better than the one that asked.
            for (uint32 tries = 0; _entered.size() < LANES && !_companionSpells.empty() && tries < 40; ++tries)
            {
                Companion const& companion = _companions[Trinity::Containers::SelectRandomContainerElement(_companionSpells)];
                if (std::any_of(_entered.begin(), _entered.end(), [&](Racer const& racer) { return racer.guid.GetEntry() == companion.entry; }))
                    continue;

                AddGuest(companion, ObjectGuid::Empty, companion.name, SomeSkills(companion.entry, _around));
            }
        }

        static Skills SomeSkills(uint32 entry, uint32 total)
        {
            Species const species = SpeciesOf(entry);
            Skills skills;
            for (uint8 skill = 0; skill < SKILLS; ++skill)
                skills[skill] = uint32(std::clamp(int32(total / SKILLS) + irand(-9, 5) + (skill == species.first || skill == species.second ? 6 : 0), 0, int32(SKILL_MAX)));
            return skills;
        }

        void AddGuest(Companion const& companion, ObjectGuid owner, std::string name, Skills const& skills)
        {
            Creature* pet = Summon(companion, owner, LanePoint({ -38, 6 }, _entered.size()), true);
            if (!pet)
                return;

            ENSURE_AI(GardenPetAI, pet->AI())->Busy = true;
            ENSURE_AI(GardenPetAI, pet->AI())->OnStage(true);
            pet->SetFacingTo(float(M_PI) / 2.0f);

            Racer racer;
            racer.guid = pet->GetGUID();
            racer.name = std::move(name);               // no owner: nobody here takes it home
            racer.skills = skills;
            _entered.push_back(racer);
        }

        void StartLeg(Racer& racer, size_t lane, Creature* pet)
        {
            std::vector<Leg> const& legs = COURSES[_course].legs;
            Leg const& leg = legs[racer.leg];
            std::vector<G3D::Vector2> points;
            points.emplace_back(pet->GetPositionX() - CENTRE, pet->GetPositionY() - CENTRE);
            for (size_t i = 1; i < leg.points.size(); ++i)
                points.push_back(LanePoint(leg.points[i], lane));

            racer.speed = (4.0f + 0.055f * racer.skills[leg.skill]) * leg.pace * frand(0.93f, 1.07f);
            if (racer.cheered)
                racer.speed *= 1.04f;
            // The second half tires those without stamina.
            if (racer.leg * 2 >= legs.size())
                racer.speed *= 0.8f + 0.002f * racer.skills[STAMINA];

            racer.trails.clear();
            if (leg.skill == FLY)
                racer.trails.push_back(Glide(pet, points.back()));
            else
                LayTrails(pet, points, racer.trails);

            if (racer.leg > _leaders)
            {
                _leaders = racer.leg;
                Call(Trinity::StringFormat(fmt::runtime(leg.leader), racer.name));
            }
        }

        void UpdateRace(uint32 diff)
        {
            if (_stage == RaceStage::None)
                return;

            _timer -= std::min(_timer, diff);
            switch (_stage)
            {
                case RaceStage::Lineup:
                    if (_timer)
                        return;
                    if (_entered.empty())
                    {
                        EndRace();
                        return;
                    }
                    FillLanes();
                    for (Racer const& racer : _entered)
                        if (Creature* pet = instance->GetCreature(racer.guid))
                            pet->SetFacingTo(float(M_PI) / 2.0f);
                    _stage = RaceStage::Countdown;
                    _count = 4;
                    break;
                case RaceStage::Countdown:
                    if (_timer)
                        return;
                    _timer = IN_MILLISECONDS;
                    if (--_count)
                    {
                        Shout(std::to_string(_count) + "...");
                        return;
                    }
                    Shout("Go!");
                    Sound(SOUND_HORN);
                    _stage = RaceStage::Running;
                    _clock = 0;
                    _leaders = 0;
                    _places.clear();
                    for (size_t lane = 0; lane < _entered.size(); ++lane)
                        if (Creature* pet = instance->GetCreature(_entered[lane].guid))
                            StartLeg(_entered[lane], lane, pet);
                    break;
                case RaceStage::Running:
                    _clock += diff;
                    UpdateRunning();
                    break;
                case RaceStage::Over:
                    if (!_timer)
                        EndRace();
                    break;
                default:
                    break;
            }
        }

        void UpdateRunning()
        {
            bool allIn = true;
            for (size_t lane = 0; lane < _entered.size(); ++lane)
            {
                Racer& racer = _entered[lane];
                Creature* pet = racer.time ? nullptr : instance->GetCreature(racer.guid);
                if (!pet)
                    continue;

                allIn = false;
                if (!pet->movespline->Finalized())
                    continue;

                if (racer.trails.empty())
                {
                    if (++racer.leg >= COURSES[_course].legs.size())
                    {
                        CrossLine(racer, pet);
                        continue;
                    }
                    StartLeg(racer, lane, pet);
                }

                Follow(pet, racer.trails.front(), racer.speed);
                racer.trails.pop_front();
            }

            // Far more than the slowest pet needs for the longest course.
            if (allIn || _clock > 4 * MINUTE * IN_MILLISECONDS)
                Results();
        }

        void CrossLine(Racer& racer, Creature* pet)
        {
            racer.time = std::max(_clock, 1u);
            _places.push_back(racer);

            // On past the line, out of the others' way.
            GardenPetAI* ai = ENSURE_AI(GardenPetAI, pet->AI());
            ai->GoTo(-40.0f + 2.0f * _places.size(), 9.0f + 1.5f * _places.size(), 4.0f);
            if (_places.size() > 1)
                return;

            Love(pet);
            if (Creature* keeper = Keeper())
                keeper->CastSpell(keeper, SPELL_FIREWORK, true);
            Shout(racer.name + " wins!");
            Sound(SOUND_CHEER);
        }

        void Results()
        {
            std::string board = "The finish:";
            for (size_t place = 0; place < _places.size(); ++place)
                board += Trinity::StringFormat(" {}. {} {:.1f}s{}", place + 1, _places[place].name, _places[place].time / 1000.0f, place + 1 < _places.size() ? "," : ".");
            for (auto const& [guid, visitor] : _visitors)
                if (Player* player = instance->GetPlayer(guid))
                    ChatHandler(player->GetSession()).SendSysMessage(board.c_str());

            if (_cup)
                CupOver(_cupOwner, _cupPet, RACES, !_places.empty() && _places.front().guid == _cupPet);

            _stage = RaceStage::Over;
            _timer = 8 * IN_MILLISECONDS;
        }

        // The one that asked for the cup is home: its record, the next rank, the prizes.
        void CupOver(ObjectGuid owner, ObjectGuid guid, Kind kind, bool won)
        {
            Player* player = instance->GetPlayer(owner);
            Visitor* visitor = player ? Find(player) : nullptr;
            Creature* pet = visitor ? instance->GetCreature(guid) : nullptr;
            if (!pet)
                return;

            ChatHandler chat(player->GetSession());
            PetRecord& record = visitor->pets[KeyOf(pet)];
            uint8& rank = record.rank[kind];
            uint8 const cup = std::min<uint8>(rank, RANKS - 1);
            ++record.races;
            if (won)
            {
                ++record.wins;
                if (rank < RANKS)
                {
                    ++rank;
                    Skill const taste = SpeciesOf(KeyOf(pet)).first;
                    uint32 const fruit = std::min(RANK_FRUIT, BASKET_MAX - std::min(visitor->basket[taste], BASKET_MAX));
                    visitor->basket[taste] += fruit;
                    SaveVisitor(player, *visitor);
                    std::string const next = rank < RANKS ? Trinity::StringFormat("The {} cup of rank {} is open to it now.", KIND_NAMES[kind], RANK_NAMES[rank])
                        : Trinity::StringFormat("It has won every {} cup there is!", KIND_NAMES[kind]);
                    chat.PSendSysMessage("%s wins the %s cup of rank %s! %s%s", pet->GetName().c_str(), KIND_NAMES[kind], RANK_NAMES[rank - 1], next.c_str(),
                        fruit ? Trinity::StringFormat(" It brings you {} {}.", fruit, fruit == 1 ? FRUIT_NAMES[taste] : FRUITS_NAMES[taste]).c_str() : "");
                }
                PayCup(player, visitor->farm, cup);
                Reward(player, *visitor);
            }
            else
                chat.PSendSysMessage("%s did not win this one. Fruit raises its skills, and you can try again right away.", pet->GetName().c_str());
            SavePet(player, KeyOf(pet), record);
        }

        void PayCup(Player* player, Farm& farm, uint8 cup)
        {
            if (!farm.known)
                return;

            ChatHandler chat(player->GetSession());
            if (uint32 const left = CupsLeft(farm))
                if (std::string const coins = Pay(player, (cup + 1) * CUP_SILVER); !coins.empty())
                {
                    farm.cupDay = Today();
                    farm.cups = CUPS_A_DAY - left + 1;
                    SaveMark(player, farm);
                    chat.PSendSysMessage("The prize money is %s.", coins.c_str());
                }
            if (cup >= RANK_OF_MARKS && GiveMark(player, farm, "a cup"))
                chat.SendSysMessage("And a Depleted Mark, for winning with the best!");
        }

        static uint32 CupsLeft(Farm const& farm) { return farm.cupDay == Today() ? CUPS_A_DAY - std::min(farm.cups, CUPS_A_DAY) : CUPS_A_DAY; }

        // What the cup of that rank would pay now, for the menu.
        static std::string CupPrize(Farm const& farm, uint8 cup)
        {
            uint32 const copper = CupsLeft(farm) ? (cup + 1) * CUP_SILVER * SILVER * GoldPercent() / 100 : 0;
            bool const mark = cup >= RANK_OF_MARKS && farm.markDay != Today();
            if (!farm.known || (!copper && !mark))
                return {};
            return Trinity::StringFormat(" |cff1a7a1a({}{}{})|r", copper ? Money(copper) : "", copper && mark ? " and " : "", mark ? "a Depleted Mark" : "");
        }

        // The first cup won each day is worth a random pet.
        void Reward(Player* player, Visitor& visitor)
        {
            uint32 const item = PrizeItem();
            if (visitor.prizeDay == Today() || !item || !sObjectMgr->GetItemTemplate(item))
                return;

            visitor.prizeDay = Today();
            SaveVisitor(player, visitor);
            ChatHandler(player->GetSession()).SendSysMessage("Your first cup of the day: here is a new friend!");
            GivePet(player);
        }

        void GivePet(Player* player)
        {
            Give(player, PrizeItem(), "A new friend", "Your bags were full, so I am sending your new friend this way. See you in the garden!", "Your bags are full: your new friend is in your mailbox.");
        }

        // Into the bags, or by mail when they are full.
        void Give(Player* player, uint32 item, char const* subject, char const* body, char const* mailed)
        {
            ItemPosCountVec dest;
            if (player->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, item, 1) == EQUIP_ERR_OK)
            {
                // Saved at once, like the day it is the prize of.
                player->AddItem(item, 1);
                CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
                player->SaveInventoryAndGoldToDB(trans);
                CharacterDatabase.CommitTransaction(trans);
                return;
            }

            // The bags are full: by mail.
            if (Item* prize = Item::CreateItem(item, 1, player))
            {
                CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
                prize->SaveToDB(trans);
                MailDraft(subject, body)
                    .AddItem(prize).SendMailTo(trans, player, MailSender(MAIL_CREATURE, NPC_KEEPER));
                CharacterDatabase.CommitTransaction(trans);
                ChatHandler(player->GetSession()).SendSysMessage(mailed);
            }
        }

        void EndRace()
        {
            for (Racer const& racer : _entered)
            {
                Creature* pet = instance->GetCreature(racer.guid);
                if (!pet)
                    continue;

                GardenPetAI* ai = ENSURE_AI(GardenPetAI, pet->AI());
                ai->Busy = false;
                ai->Next = 3 * IN_MILLISECONDS;
                ai->OnStage(false);
                pet->SetSwim(false);
                if (ai->Guest)
                    pet->DespawnOrUnsummon();
            }
            _entered.clear();
            _rivals.clear();
            _places.clear();
            _stage = RaceStage::None;
            _timer = 0;
        }

        // --------------------------------------------------------------------------------------------- the battle

        static G3D::Vector2 RingSpot(uint8 side, bool near)
        {
            float const apart = near ? 1.6f : 6.2f;
            return RING + G3D::Vector2(side ? apart : -apart, 0.0f);
        }

        Creature* FighterOf(uint8 side) { return instance->GetCreature(_bout.fighters[side].guid); }

        // The two may belong to one player, who then gives orders to the first.
        ObjectGuid Commander(uint8 side) const
        {
            Fighter const& fighter = _bout.fighters[side];
            return side && fighter.owner == _bout.fighters[0].owner ? ObjectGuid::Empty : fighter.owner;
        }

        bool CanStartBout() const { return _bout.stage == BoutStage::None; }
        bool CanJoinBout() const { return _bout.stage == BoutStage::Waiting && !_bout.cup && !_bout.fighters[1].guid; }
        std::string const& Challenger() const { return _bout.fighters[0].name; }

        void EnterRing(Player* player, Creature* pet, GardenPetAI& ai, bool cup)
        {
            Visitor* visitor = Find(player);
            if (!visitor || ai.Owner != player->GetGUID() || (!CanStartBout() && !CanJoinBout()))
                return;

            uint8 const side = CanJoinBout() ? 1 : 0;
            if (!side)
                _bout = Bout();

            PetRecord const& record = visitor->pets[KeyOf(pet)];
            SetFighter(side, pet, player->GetGUID(), pet->GetName() + " (" + player->GetName() + ")", record.skills);
            _bout.fighters[side].cheered = std::exchange(ai.Cheered, false);
            ai.Wake();
            ai.Busy = true;
            ai.OnStage(true);
            ai.GoTo(RingSpot(side, false).x, RingSpot(side, false).y, 7.0f);

            if (side)
            {
                Call(pet->GetName() + " steps into the ring against " + Challenger() + "!");
                _bout.timer = 0;
                return;
            }

            bool const wait = !cup && (_visitors.size() > 1 || visitor->out.size() > 1);
            _bout.stage = BoutStage::Waiting;
            _bout.cup = cup;
            _bout.rank = std::min<uint8>(record.rank[BATTLES], RANKS - 1);
            _bout.what = cup ? Trinity::StringFormat("Battle cup, rank {}", RANK_NAMES[_bout.rank]) : std::string("Friendly battle");
            _bout.timer = wait ? 15 * IN_MILLISECONDS : 4 * IN_MILLISECONDS;
            _bout.around = cup ? uint32(RANK_LEVEL[_bout.rank]) * SKILLS : Total(record.skills);
            if (cup)
                Call(Trinity::StringFormat("{} goes for the battle cup of rank {}!", Challenger(), RANK_NAMES[_bout.rank]));
            else
                Call(Challenger() + " waits in the ring! " + (wait ? "Who steps in? You have 15 seconds." : "Let me find somebody."));
            FindRivals(player->GetGUID(), _bout.around, _challengers);
            TellRing();
        }

        void SetFighter(uint8 side, Creature* pet, ObjectGuid owner, std::string name, Skills const& skills)
        {
            Fighter& fighter = _bout.fighters[side];
            fighter.guid = pet->GetGUID();
            fighter.owner = owner;
            fighter.name = std::move(name);
            fighter.skills = skills;
            fighter.health = fighter.maxHealth = 130.0f + 2.2f * skills[STAMINA];
            fighter.energy = 30.0f;
        }

        void FindOpponent()
        {
            Optional<Companion> companion;
            std::string name;
            Skills skills;
            for (Rival const& rival : _challengers)
            {
                Companion const* known = CompanionOf(rival.key);
                if (!known || _visitors.count(rival.owner))
                    continue;
                companion = Named(*known, rival.nick);
                name = companion->name + " (" + rival.ownerName + ")";
                skills = rival.skills;
                break;
            }

            if (!companion && !_companionSpells.empty())
            {
                companion = _companions[Trinity::Containers::SelectRandomContainerElement(_companionSpells)];
                name = companion->name;
                skills = SomeSkills(companion->entry, _bout.around);
            }

            if (Creature* pet = companion ? Summon(*companion, ObjectGuid::Empty, RingSpot(1, false), true) : nullptr)
            {
                ENSURE_AI(GardenPetAI, pet->AI())->Busy = true;
                ENSURE_AI(GardenPetAI, pet->AI())->OnStage(true);
                SetFighter(1, pet, ObjectGuid::Empty, name, skills);
            }
        }

        // What the player pressed; the pet does it as soon as it has the energy.
        void Order(Player const* player, uint8 move)
        {
            if (_bout.stage != BoutStage::Fight || move < MOVE_QUICK || move > MOVE_STEP)
                return;

            for (uint8 side = 0; side < 2; ++side)
                if (Commander(side) == player->GetGUID())
                {
                    _bout.fighters[side].order = move;
                    _bout.fighters[side].idle = 0;
                }
        }

        void UpdateBout(uint32 diff)
        {
            if (_bout.stage == BoutStage::None)
                return;

            _bout.timer -= std::min(_bout.timer, diff);
            // One of them left with its owner.
            if (!FighterOf(0) || (_bout.fighters[1].guid && !FighterOf(1)))
            {
                if (_bout.stage != BoutStage::Over)
                    Call("The battle is off.");
                EndBout();
                return;
            }

            switch (_bout.stage)
            {
                case BoutStage::Waiting:
                    if (_bout.timer)
                        return;
                    if (!_bout.fighters[1].guid)
                        FindOpponent();
                    if (!_bout.fighters[1].guid)
                    {
                        EndBout();
                        return;
                    }
                    _bout.stage = BoutStage::Ready;
                    _bout.timer = 5 * IN_MILLISECONDS;
                    TellRing();
                    break;
                case BoutStage::Ready:
                    FaceEachOther();
                    if (_bout.timer)
                        return;
                    // The second one may still be on its way from the far end of the lawn.
                    if (_bout.clock < 15 * IN_MILLISECONDS && !(ENSURE_AI(GardenPetAI, FighterOf(0)->AI())->Settled() && ENSURE_AI(GardenPetAI, FighterOf(1)->AI())->Settled()))
                    {
                        _bout.clock += diff;
                        return;
                    }
                    _bout.stage = BoutStage::Fight;
                    _bout.clock = 0;
                    Shout("Fight!");
                    Sound(SOUND_GONG);
                    TellRing();
                    TellState();
                    break;
                case BoutStage::Fight:
                    _bout.clock += diff;
                    UpdateFight(diff);
                    break;
                case BoutStage::Over:
                    if (!_bout.timer)
                        EndBout();
                    break;
                default:
                    break;
            }
        }

        void FaceEachOther()
        {
            for (uint8 side = 0; side < 2; ++side)
                if (Creature* pet = FighterOf(side))
                    if (ENSURE_AI(GardenPetAI, pet->AI())->Settled() && !pet->HasInArc(0.6f, FighterOf(1 - side)))
                        pet->SetFacingToObject(FighterOf(1 - side));
        }

        void UpdateFight(uint32 diff)
        {
            FaceEachOther();
            for (size_t i = 0; i < _bout.blows.size(); )
            {
                if (_bout.blows[i].in > diff)
                {
                    _bout.blows[i++].in -= diff;
                    continue;
                }
                Blow const blow = _bout.blows[i];
                _bout.blows.erase(_bout.blows.begin() + i);
                Land(blow);
                if (_bout.stage != BoutStage::Fight)
                    return;
            }

            for (uint8 side = 0; side < 2; ++side)
            {
                Fighter& fighter = _bout.fighters[side];
                fighter.energy = std::min(100.0f, fighter.energy + fighter.EnergyRate() * diff / IN_MILLISECONDS);
                fighter.pause -= std::min(fighter.pause, diff);
                fighter.idle += diff;
                if (fighter.pause)
                    continue;

                // A pet whose owner says nothing helps itself, late.
                if (!fighter.order && (!Commander(side) || (fighter.energy >= 95.0f && fighter.idle > 6 * IN_MILLISECONDS)))
                    Think(side);
                if (fighter.order && fighter.energy >= MOVES[_bout.near][fighter.order - 1].energy)
                    Move(side, std::exchange(fighter.order, 0));
            }

            if (_bout.clock > 90 * IN_MILLISECONDS)
            {
                Shout("Time!");
                FinishBout(_bout.fighters[0].Share() >= _bout.fighters[1].Share() ? 0 : 1);
                return;
            }

            _bout.report += diff;
            if (_bout.report >= 500)
                TellState();
        }

        // Fights where it is the better one, and saves up for a strong move now and then.
        void Think(uint8 side)
        {
            Fighter& fighter = _bout.fighters[side];
            Fighter const& other = _bout.fighters[1 - side];
            bool const wantsNear = int32(fighter.skills[POWER]) - int32(other.skills[POWER]) >= int32(fighter.skills[FLY]) - int32(other.skills[FLY]);
            fighter.order = wantsNear != _bout.near && roll_chance_i(40) ? MOVE_STEP : roll_chance_i(40) ? MOVE_STRONG : MOVE_QUICK;
        }

        void Move(uint8 side, uint8 number)
        {
            Fighter& fighter = _bout.fighters[side];
            Creature* pet = FighterOf(side);
            Creature* target = FighterOf(1 - side);
            GardenPetAI* ai = ENSURE_AI(GardenPetAI, pet->AI());
            BoutMove const& move = MOVES[_bout.near][number - 1];
            fighter.energy -= move.energy;
            fighter.pause = 1100 + (Commander(side) ? 0 : urand(200, 1500 - 200 * _bout.rank));

            if (number == MOVE_STEP)
            {
                _bout.near = !_bout.near;
                for (uint8 who = 0; who < 2; ++who)
                    ENSURE_AI(GardenPetAI, FighterOf(who)->AI())->GoTo(RingSpot(who, _bout.near).x, RingSpot(who, _bout.near).y, 9.0f);
                TellAll(Trinity::StringFormat("HIT:{}^{}^-1", side + 1, move.name));
                TellState();
                return;
            }

            Blow blow;
            blow.side = side;
            blow.move = &move;
            blow.in = 350;
            pet->HandleEmoteCommand(EMOTE_ONESHOT_ATTACK_UNARMED);
            if (move.lunge)
            {
                if (move.turns)
                    _bout.near = !_bout.near;
                float const far = pet->GetExactDist2d(target), speed = far > 5.0f ? 20.0f : 9.0f;
                ai->Lunge(target, RingSpot(side, _bout.near), speed);
                blow.in = uint32(std::max(150.0f, (far - 1.0f) / speed * IN_MILLISECONDS));
            }
            else
                ai->Hop(3.0f);
            _bout.blows.push_back(blow);
        }

        void Land(Blow const& blow)
        {
            Fighter& fighter = _bout.fighters[blow.side];
            Fighter& victim = _bout.fighters[1 - blow.side];
            Creature* target = FighterOf(1 - blow.side);
            BoutMove const& move = *blow.move;
            GardenPetAI* ai = ENSURE_AI(GardenPetAI, target->AI());

            uint32 damage = 0;
            if (frand(0.0f, 100.0f) >= 4.0f + 0.22f * victim.skills[SWIM])
            {
                float hit = move.damage * (0.8f + 0.008f * fighter.skills[move.skill]) * frand(0.88f, 1.12f);
                if (fighter.cheered)
                    hit *= 1.05f;
                damage = std::max(1u, uint32(hit));
                victim.health = std::max(0.0f, victim.health - damage);
                target->SendPlaySpellVisual(move.visual);
            }
            else if (ai->Settled())
                ai->Hop(5.0f);

            TellAll(Trinity::StringFormat("HIT:{}^{}^{}", blow.side + 1, move.name, damage));
            // Thrown apart, or run into: both take their new places.
            if (move.turns)
                ai->GoTo(RingSpot(1 - blow.side, _bout.near).x, RingSpot(1 - blow.side, _bout.near).y, 10.0f);
            TellState();
            if (victim.health <= 0.0f)
                FinishBout(blow.side);
        }

        void FinishBout(uint8 winner)
        {
            _bout.stage = BoutStage::Over;
            _bout.timer = 7 * IN_MILLISECONDS;
            _bout.blows.clear();
            TellState();
            TellAll(Trinity::StringFormat("END:{}", winner + 1));

            Creature* first = FighterOf(winner);
            Creature* second = FighterOf(1 - winner);
            Love(first);
            GardenPetAI* loser = ENSURE_AI(GardenPetAI, second->AI());
            loser->Trails.clear();
            // Nobody is hurt: it lies down for a moment.
            if (SpeciesOf(KeyOf(second)).sleeps)
            {
                loser->Napping = true;
                second->SetStandState(UNIT_STAND_STATE_SLEEP);
            }
            if (Creature* keeper = Keeper())
                keeper->CastSpell(keeper, SPELL_FIREWORK, true);
            Shout(_bout.fighters[winner].name + " wins!");
            Sound(SOUND_CHEER);
            if (_bout.cup)
                CupOver(_bout.fighters[0].owner, _bout.fighters[0].guid, BATTLES, winner == 0);
        }

        void EndBout()
        {
            for (uint8 side = 0; side < 2; ++side)
            {
                Creature* pet = FighterOf(side);
                if (!pet)
                    continue;

                GardenPetAI* ai = ENSURE_AI(GardenPetAI, pet->AI());
                ai->Wake();
                ai->Busy = false;
                ai->Next = 2 * IN_MILLISECONDS;
                ai->OnStage(false);
                if (ai->Guest)
                    pet->DespawnOrUnsummon();
            }
            _bout = Bout();
            _challengers.clear();
            TellRing();
        }

        void TellAll(std::string const& line)
        {
            for (auto const& [guid, visitor] : _visitors)
                if (Player* player = instance->GetPlayer(guid))
                    Tell(player, line);
        }

        void TellRing(Player const* to = nullptr)
        {
            if (!to)
            {
                for (auto const& [guid, visitor] : _visitors)
                    if (Player* player = instance->GetPlayer(guid))
                        TellRing(player);
                return;
            }

            uint32 yours = 0;
            for (uint8 side = 0; side < 2; ++side)
                if (_bout.fighters[side].guid && Commander(side) == to->GetGUID())
                    yours = side + 1;
            Tell(to, Trinity::StringFormat("RING:{}^{}^{}^{}^{}^{}^{:.1f}^{:.1f}", uint32(_bout.stage), yours, _bout.fighters[0].name, _bout.fighters[1].name, _bout.what,
                (_bout.timer + 999) / IN_MILLISECONDS, _bout.fighters[0].EnergyRate(), _bout.fighters[1].EnergyRate()));
        }

        void TellState()
        {
            _bout.report = 0;
            Fighter const& a = _bout.fighters[0];
            Fighter const& b = _bout.fighters[1];
            TellAll(Trinity::StringFormat("STAT:{}^{:.0f}^{:.0f}^{:.0f}^{:.0f}^{:.0f}^{:.0f}", _bout.near ? 1 : 0, a.health, a.maxHealth, a.energy, b.health, b.maxHealth, b.energy));
        }

        // /whistle: their pets run to them, in rows before their feet, or as near as the lawn goes.
        void Whistle(Player* player)
        {
            Visitor* visitor = Find(player);
            if (!visitor)
                return;

            // Five in the first row, and each row behind it as many more as it is longer.
            uint32 number = 0, row = 0, wide = 5;
            for (auto const& [entry, guid] : visitor->out)
                if (Creature* pet = instance->GetCreature(guid))
                {
                    if (number == wide)
                    {
                        number = 0;
                        wide = 5 + 2 * ++row;
                    }
                    float const angle = player->GetOrientation() + (float(number) / float(wide - 1) - 0.5f) * 2.0f;
                    float const away = 2.8f + 1.5f * float(row);
                    G3D::Vector2 at(player->GetPositionX() - CENTRE + away * std::cos(angle), player->GetPositionY() - CENTRE + away * std::sin(angle));
                    for (uint32 tries = 0; tries < 20 && !OnLawn(at.x, at.y); ++tries)
                        at = at.lerp(LAWN, 0.15f);

                    ENSURE_AI(GardenPetAI, pet->AI())->Come(at);
                    ++number;
                }
        }

        // ------------------------------------------------------------------------------------------------ visits

        void Invite(Player* host, std::string name)
        {
            ChatHandler chat(host->GetSession());
            Player* guest = normalizePlayerName(name) ? ObjectAccessor::FindConnectedPlayerByName(name) : nullptr;
            // Nobody learns from this that they are being ignored.
            if (!guest || guest->GetSession()->IsVirtualSession() || guest->GetSocial()->HasIgnore(host->GetGUID()))
                chat.PSendSysMessage("There is nobody called %s online who could come.", name.empty() ? "that" : name.c_str());
            else if (guest == host || guest->FindMap() == instance)
                chat.PSendSysMessage("%s already here.", guest == host ? "You are" : (guest->GetName() + " is").c_str());
            else if (_visitors.size() >= VISITORS_MAX)
                chat.SendSysMessage("Your garden is full.");
            else if (!_gardens.Invite(guest->GetGUID(), instance->GetInstanceId()))
                chat.PSendSysMessage("You have just asked %s. Give them a moment.", guest->GetName().c_str());
            else
            {
                Tell(guest, Trinity::StringFormat("INVITE:{}^{}", instance->GetInstanceId(), host->GetName()));
                ChatHandler(guest->GetSession()).PSendSysMessage("%s invites you to their Pet Garden.", host->GetName().c_str());
                chat.PSendSysMessage("You invite %s to your garden.", guest->GetName().c_str());
            }
        }

        void Sound(uint32 id)
        {
            for (auto const& [guid, visitor] : _visitors)
                if (Player* player = instance->GetPlayer(guid))
                    player->PlayDirectSound(id, player);
        }

        void Shout(std::string const& text)
        {
            Call(text);
            for (auto const& [guid, visitor] : _visitors)
                if (Player* player = instance->GetPlayer(guid))
                    player->GetSession()->SendAreaTriggerMessage("%s", text.c_str());
        }

        // Somebody else's pet near this one, to play with.
        bool IsWornOut(Creature const* pet, ObjectGuid owner) const
        {
            auto visitor = _visitors.find(owner);
            if (visitor == _visitors.end())
                return false;
            auto record = visitor->second.pets.find(KeyOf(pet));
            return record != visitor->second.pets.end() && record->second.WornOut();
        }

        Creature* Playmate(Creature const* pet)
        {
            std::vector<Creature*> near;
            for (auto const& [guid, visitor] : _visitors)
                for (auto const& [entry, other] : visitor.out)
                    if (other != pet->GetGUID())
                        if (Creature* mate = instance->GetCreature(other))
                            if (mate->IsWithinDist(pet, 30.0f) && !ENSURE_AI(GardenPetAI, mate->AI())->Busy && !ENSURE_AI(GardenPetAI, mate->AI())->Napping)
                                near.push_back(mate);
            return near.empty() ? nullptr : Trinity::Containers::SelectRandomContainerElement(near);
        }

        std::map<ObjectGuid, Visitor> _visitors;
        QueryCallbackProcessor _queries;
        ObjectGuid _keeper;
        uint32 _homecoming = 2 * IN_MILLISECONDS;
        Pressure _pressure = Pressure::Normal;          // what the limits go by: the realm's own goes up and down faster
        uint32 _slow = 0, _calm = 0;                    // how often in a row the realm was worse, or better, than that
        uint32 _fruitShown = 0;

        RaceStage _stage = RaceStage::None;
        uint32 _timer = 0;
        uint32 _count = 0;
        uint32 _clock = 0;
        uint32 _around = 0;
        size_t _leaders = 0;
        std::vector<Racer> _entered;
        std::vector<Racer> _places;
        std::vector<Rival> _rivals;
        size_t _course = 0;
        bool _cup = false;
        ObjectGuid _cupOwner, _cupPet;
        uint8 _rank = 0;
        Bout _bout;
        std::vector<Rival> _challengers;
        Hunt _hunt;
        uint32 _standing = 0;                           // ornaments that are up: the garden outlives its host's visits
        Shell _shell;
    };

    instance_pet_garden* GardenOf(WorldObject const* object)
    {
        if (object->GetMapId() != MAP_GARDEN)
            return nullptr;
        InstanceMap* map = object->GetMap()->ToInstanceMap();
        return map ? static_cast<instance_pet_garden*>(map->GetInstanceScript()) : nullptr;
    }

    // ------------------------------------------------------------------------------------- what pets do all day

    enum PetActions : uint32 { ACTION_PET = 1, ACTION_RACE, ACTION_BATTLE, ACTION_BACK, ACTION_JOIN_RACE, ACTION_RACE_CUP, ACTION_RING, ACTION_BATTLE_CUP, ACTION_TRAIN,
        ACTION_FEED = 10, ACTION_DRILL = 15, ACTION_COURSE = 20, ACTION_PLACES = 30, ACTION_PLACE = 31, ACTION_NAME = 40, ACTION_HARVEST = 50, ACTION_CROP = 51,
        ACTION_GROW = 60, ACTION_CONTROL = 61, ACTION_ALONG = 62 };

    void GardenPetAI::UpdateAI(uint32 diff)
    {
        // Whatever it was told before, it does something else now, and is free afterwards.
        if (Busy || Hiding)
            Bidden = Bidding::Free;

        // A racer on the course is driven by the garden; Trails only take it to the start and away from the finish.
        if (!Trails.empty())
        {
            if (me->movespline->Finalized())
            {
                Follow(me, Trails.front(), Speed);
                Trails.pop_front();
            }
            return;
        }

        if (Drilling)
        {
            if (me->movespline->Finalized() && !Garden->DrillGoesOn(me, *this))
                Garden->Drilled(me, *this);
            return;
        }

        if (Watering && me->movespline->Finalized())
        {
            Garden->PetWaters(me, *this);
            return;
        }

        if (Leaving && me->movespline->Finalized())
        {
            Garden->Gone(me, *this);
            return;
        }

        if (Busy)
            return;

        // It stands where it was sent, and now and then it cannot keep quite still.
        if (Bidden != Bidding::Free)
        {
            if (!me->movespline->Finalized())
                return;
            if (Facing)
            {
                me->SetFacingTo(*Facing);
                Facing.reset();
                Next = urand(6000, 20000);
            }
            else if (Next > diff)
                Next -= diff;
            else
            {
                Next = urand(8000, 25000);
                if (!urand(0, 2))
                    Hop(3.0f);
            }
            return;
        }

        if (Next > diff)
        {
            Next -= diff;
            return;
        }

        if (!me->movespline->Finalized())
            return;

        Next = urand(2000, 7000);
        if (Napping)
        {
            Wake();
            return;
        }

        bool const wet = me->GetPositionZ() < WATER;
        Species const species = SpeciesOf(Key);
        uint32 const roll = urand(0, 99);

        // Its owner is near: come and look.
        if (!wet && roll < 14)
            if (Player* owner = ObjectAccessor::GetPlayer(*me, Owner))
                if (me->IsWithinDist(owner, 25.0f) && !me->IsWithinDist(owner, 4.0f))
                {
                    Position const beside = owner->GetNearPosition(2.5f, frand(-1.2f, 1.2f));
                    if (OnLawn(beside.GetPositionX() - CENTRE, beside.GetPositionY() - CENTRE))
                    {
                        GoTo(beside.GetPositionX() - CENTRE, beside.GetPositionY() - CENTRE, 5.5f);
                        return;
                    }
                }

        // Chase a friend.
        if (!wet && roll < 34)
            if (Creature* mate = Garden->Playmate(me))
                if (OnLawn(mate->GetPositionX() - CENTRE, mate->GetPositionY() - CENTRE))
                {
                    Position const beside = mate->GetNearPosition(1.5f, frand(0.0f, 6.0f));
                    GoTo(beside.GetPositionX() - CENTRE, beside.GetPositionY() - CENTRE, 7.0f);
                    Next = 1500;
                    return;
                }

        if (!wet && roll < 44)
        {
            Hop();
            return;
        }

        // One that is worn out sleeps most of the time.
        if (!wet && species.sleeps && roll < (Garden->IsWornOut(me, Owner) ? 95u : 54u))
        {
            Nap(urand(15000, 40000));
            return;
        }

        // A swim, for those who like the water.
        bool const swimmer = species.first == SWIM || species.second == SWIM;
        if (roll > (swimmer ? 70u : 97u))
        {
            float const angle = frand(0.0f, 2.0f * float(M_PI)), part = frand(0.0f, 0.7f);
            GoTo(30.0f + 17.0f * part * std::cos(angle), 10.0f + 27.0f * part * std::sin(angle), 3.0f);
            return;
        }

        // Anywhere, mostly not far.
        float const x = me->GetPositionX() - CENTRE, y = me->GetPositionY() - CENTRE;
        for (uint32 tries = 0; tries < 12; ++tries)
        {
            float const reach = wet ? 40.0f : 18.0f;
            float const toX = x + frand(-reach, reach), toY = y + frand(-reach, reach);
            if (OnLawn(toX, toY))
            {
                GoTo(toX, toY, roll & 1 ? 2.2f : 5.5f);
                return;
            }
        }
    }

    std::string RankOf(PetRecord const& record, Kind kind)
    {
        return record.rank[kind] >= RANKS ? std::string(" (won every cup)") : Trinity::StringFormat(" (rank {})", RANK_NAMES[record.rank[kind]]);
    }

    bool GardenPetAI::ShowRaces(Player* player, Visitor& visitor)
    {
        ClearGossipMenuFor(player);
        uint8 const rank = std::min<uint8>(visitor.pets[Key].rank[RACES], RANKS - 1);
        if (Garden->CanJoinRace())
            AddGossipItemFor(player, GOSSIP_ICON_BATTLE, Trinity::StringFormat("Join the {}!", Garden->CourseName()), GOSSIP_SENDER_MAIN, ACTION_JOIN_RACE);
        else if (Garden->CanStartRace())
        {
            AddGossipItemFor(player, GOSSIP_ICON_BATTLE, Trinity::StringFormat("The cup of rank {}: {}{}", RANK_NAMES[rank], COURSES[RANK_COURSE[rank]].name, Garden->CupPrize(visitor.farm, rank)), GOSSIP_SENDER_MAIN, ACTION_RACE_CUP);
            for (uint32 course = 0; course < COURSES.size(); ++course)
                AddGossipItemFor(player, GOSSIP_ICON_CHAT, Trinity::StringFormat("A friendly race: {}", COURSES[course].name), GOSSIP_SENDER_MAIN, ACTION_COURSE + course);
        }
        else
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, "There is a race going on. Try again after it.", GOSSIP_SENDER_MAIN, ACTION_BACK);
        AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Back.", GOSSIP_SENDER_MAIN, ACTION_BACK);
        SendGossipMenuFor(player, TEXT_RACE, me);
        return true;
    }

    bool GardenPetAI::ShowBattles(Player* player, Visitor& visitor)
    {
        ClearGossipMenuFor(player);
        uint8 const rank = std::min<uint8>(visitor.pets[Key].rank[BATTLES], RANKS - 1);
        if (Garden->CanJoinBout())
            AddGossipItemFor(player, GOSSIP_ICON_BATTLE, "Step into the ring against " + Garden->Challenger() + "!", GOSSIP_SENDER_MAIN, ACTION_RING);
        else if (Garden->CanStartBout())
        {
            AddGossipItemFor(player, GOSSIP_ICON_BATTLE, Trinity::StringFormat("The cup of rank {}{}", RANK_NAMES[rank], Garden->CupPrize(visitor.farm, rank)), GOSSIP_SENDER_MAIN, ACTION_BATTLE_CUP);
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, "A friendly battle", GOSSIP_SENDER_MAIN, ACTION_RING);
        }
        else
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, "The ring is taken. Try again after this battle.", GOSSIP_SENDER_MAIN, ACTION_BACK);
        AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Back.", GOSSIP_SENDER_MAIN, ACTION_BACK);
        SendGossipMenuFor(player, TEXT_BATTLE, me);
        return true;
    }

    bool GardenPetAI::ShowDrills(Player* player, Visitor& visitor)
    {
        ClearGossipMenuFor(player);
        PetRecord const& record = visitor.pets[Key];
        Species const species = SpeciesOf(Key);
        if (record.WornOut())
        {
            uint32 const minutes = std::max<uint32>(1, (record.Tiredness() - (MOODS.end() - 2)->upTo) * RestSeconds() / 100 / MINUTE);
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, Trinity::StringFormat("It is worn out and needs a rest. It will train again in about {} minute{}.", minutes, minutes == 1 ? "" : "s"), GOSSIP_SENDER_MAIN, ACTION_BACK);
        }
        else
            for (uint8 skill = 0; skill < SKILLS; ++skill)
            {
                if (record.skills[skill] >= SKILL_MAX)
                {
                    AddGossipItemFor(player, GOSSIP_ICON_CHAT, Trinity::StringFormat("{}: {} is as good as it gets", DRILLS[skill].name, SKILL_NAMES[skill]), GOSSIP_SENDER_MAIN, ACTION_TRAIN);
                    continue;
                }

                bool const gifted = species.first == skill || species.second == skill;
                Skill const costs = DRILLS[skill].costs;
                std::string line = Trinity::StringFormat("{}: {} +{}", DRILLS[skill].name, SKILL_NAMES[skill], gifted ? DRILL_GAIN_GIFTED : DRILL_GAIN);
                if (record.skills[costs])
                    line += Trinity::StringFormat(", {} -{}", SKILL_NAMES[costs], std::min(record.skills[costs], DRILL_LOSS));
                AddGossipItemFor(player, GOSSIP_ICON_INTERACT_1, line, GOSSIP_SENDER_MAIN, ACTION_DRILL + skill);
            }
        AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Back.", GOSSIP_SENDER_MAIN, ACTION_BACK);
        SendGossipMenuFor(player, TEXT_TRAIN, me);
        return true;
    }

    bool GardenPetAI::ShowPlaces(Player* player, Visitor& visitor)
    {
        ClearGossipMenuFor(player);
        if (visitor.pets[Key].WornOut())
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, "It is worn out and would rather sleep.", GOSSIP_SENDER_MAIN, ACTION_BACK);
        else if (visitor.Away() >= AWAY_MAX)
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, Trinity::StringFormat("{} of your pets are away already. This one waits for them.", AWAY_MAX), GOSSIP_SENDER_MAIN, ACTION_BACK);
        else
            for (uint32 number = 0; number < PLACES.size(); ++number)
            {
                Place const& place = PLACES[number];
                std::string name = place.name;
                name[0] = char(std::toupper(name[0]));
                AddGossipItemFor(player, GOSSIP_ICON_TAXI, Trinity::StringFormat("{}: {} hours ({} and {} help it)", name, place.hours, SKILL_NAMES[place.first], SKILL_NAMES[place.second]),
                    GOSSIP_SENDER_MAIN, ACTION_PLACE + number);
            }
        AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Back.", GOSSIP_SENDER_MAIN, ACTION_BACK);
        SendGossipMenuFor(player, TEXT_PLACES, me);
        return true;
    }

    bool GardenPetAI::ShowHarvest(Player* player, Visitor& visitor)
    {
        ClearGossipMenuFor(player);
        PetRecord const& record = visitor.pets[Key];
        Species const species = SpeciesOf(Key);
        for (size_t which = 0; which < CROPS.size(); ++which)
            if (uint32 const left = visitor.farm.barn[which])
            {
                Crop const& crop = CROPS[which];
                bool const gifted = species.first == crop.skill || species.second == crop.skill;
                std::string const does = record.skills[crop.skill] >= SKILL_MAX ? "as good as it gets" : Trinity::StringFormat("+{}", gifted ? crop.gainGifted : crop.gain);
                AddGossipItemFor(player, GOSSIP_ICON_INTERACT_1, Trinity::StringFormat("{}: {} {} ({}, you have {})", instance_pet_garden::Capital(crop.one), SKILL_NAMES[crop.skill], record.skills[crop.skill], does, left),
                    GOSSIP_SENDER_MAIN, ACTION_CROP + uint32(which));
            }
        AddGossipItemFor(player, GOSSIP_ICON_CHAT, "That is all.", GOSSIP_SENDER_MAIN, ACTION_BACK);
        SendGossipMenuFor(player, TEXT_HARVEST, me);
        return true;
    }

    bool GardenPetAI::OnGossipHello(Player* player)
    {
        Visitor* visitor = Garden->Find(player);
        if (visitor && Hiding)
            Garden->Found(player, me);
        if (!visitor || Busy)
            return true;

        Attend(player);
        ClearGossipMenuFor(player);
        bool const own = Owner == player->GetGUID();
        AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Pet it.", GOSSIP_SENDER_MAIN, ACTION_PET);
        if (own)
        {
            PetRecord const& record = visitor->pets[Key];
            Species const species = SpeciesOf(Key);
            for (uint8 skill = 0; skill < SKILLS; ++skill)
            {
                bool const gifted = species.first == skill || species.second == skill;
                std::string line = Trinity::StringFormat("{}: {}{}", SKILL_NAMES[skill], record.skills[skill], gifted ? " |cff1a7a1a(gifted)|r" : "");
                if (record.skills[skill] >= SKILL_MAX)
                    line += " - as good as it gets";
                else if (visitor->basket[skill])
                    line += Trinity::StringFormat(" - feed it {} (+{}, you have {})", FRUIT_NAMES[skill] == std::string("orange") || FRUIT_NAMES[skill] == std::string("apple") ? std::string("an ") + FRUIT_NAMES[skill] : std::string("a ") + FRUIT_NAMES[skill], gifted ? GAIN_GIFTED : GAIN, visitor->basket[skill]);
                else
                    line += Trinity::StringFormat(" - you have no {}", FRUITS_NAMES[skill]);
                AddGossipItemFor(player, GOSSIP_ICON_INTERACT_1, line, GOSSIP_SENDER_MAIN, ACTION_FEED + skill);
            }

            if (std::any_of(visitor->farm.barn.begin(), visitor->farm.barn.end(), [](uint32 crops) { return crops != 0; }))
                AddGossipItemFor(player, GOSSIP_ICON_INTERACT_1, "Feed it something from your field.", GOSSIP_SENDER_MAIN, ACTION_HARVEST);
            AddGossipItemFor(player, GOSSIP_ICON_TRAINER, Trinity::StringFormat("Train! ({})", record.Feels().name), GOSSIP_SENDER_MAIN, ACTION_TRAIN);
            AddGossipItemFor(player, GOSSIP_ICON_TAXI, "Go on an expedition!", GOSSIP_SENDER_MAIN, ACTION_PLACES);
            AddGossipItemFor(player, GOSSIP_ICON_BATTLE, "Race!" + RankOf(record, RACES), GOSSIP_SENDER_MAIN, ACTION_RACE);
            AddGossipItemFor(player, GOSSIP_ICON_BATTLE, "Battle!" + RankOf(record, BATTLES), GOSSIP_SENDER_MAIN, ACTION_BATTLE);
            if (record.CanGrow())
                AddGossipItemFor(player, GOSSIP_ICON_INTERACT_1, Trinity::StringFormat("|cff1a7a1aIt is ready to grow! It will be {}.|r", STAGES[record.stage + 1].name), GOSSIP_SENDER_MAIN, ACTION_GROW);
            else if (record.stage + 1u < STAGES.size())
                AddGossipItemFor(player, GOSSIP_ICON_INTERACT_1, Trinity::StringFormat("It will be {} at {}: {} now (its skills together, and {} for a cup)", STAGES[record.stage + 1].name,
                    STAGES[record.stage + 1].from, record.Growth(), CUP_GROWS), GOSSIP_SENDER_MAIN, ACTION_BACK);
            if (!(Key & SHRINE_PET) && instance_pet_garden::HasSeveral(*visitor, KindOf(Key)) && instance_pet_garden::WalkerOf(*visitor, KindOf(Key)) != Key)
                AddGossipItemFor(player, GOSSIP_ICON_CHAT, "You are the one I want with me out in the world.", GOSSIP_SENDER_MAIN, ACTION_ALONG);
            AddGossipItemFor(player, GOSSIP_ICON_INTERACT_2, "Mind control!", GOSSIP_SENDER_MAIN, ACTION_CONTROL);
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, record.nick.empty() ? "Give it a name." : "Call it something else.", GOSSIP_SENDER_MAIN, ACTION_NAME, "", 0, true);
        }
        SendGossipMenuFor(player, own ? TEXT_OWN_PET : TEXT_OTHER_PET, me);
        return true;
    }

    bool GardenPetAI::OnGossipSelect(Player* player, uint32 /*menuId*/, uint32 gossipListId)
    {
        uint32 const action = GetGossipActionFor(player, gossipListId);
        if (Busy || !Garden->Find(player))
        {
            CloseGossipMenuFor(player);
            return true;
        }

        if (action == ACTION_PET)
        {
            CloseGossipMenuFor(player);
            Attend(player);
            Love(me);
            Hop(4.0f);
            if (Owner == player->GetGUID() && !Cheered)
            {
                Cheered = true;
                ChatHandler(player->GetSession()).PSendSysMessage("%s cheers up. It will do a little better in its next race, battle or drill.", me->GetName().c_str());
            }
            return true;
        }

        if (action == ACTION_BACK)
            return OnGossipHello(player);

        // All that follows is for its owner; everybody else only pets it.
        if (Owner != player->GetGUID())
        {
            CloseGossipMenuFor(player);
            return true;
        }

        // A box that was left empty comes as a plain click.
        if (action == ACTION_NAME)
        {
            CloseGossipMenuFor(player);
            Garden->Rename(player, me, *this, "");
            return true;
        }

        if (action == ACTION_GROW || action == ACTION_ALONG || action == ACTION_CONTROL)
        {
            CloseGossipMenuFor(player);
            if (action == ACTION_GROW)
                Garden->Grow(player, me, *this);
            else if (action == ACTION_ALONG)
                Garden->TakeAlong(player, me, *this);
            else
                Garden->OpenControl(player, Key);
            return true;
        }

        if (action == ACTION_RACE)
            return ShowRaces(player, *Garden->Find(player));
        if (action == ACTION_TRAIN)
            return ShowDrills(player, *Garden->Find(player));
        if (action >= ACTION_DRILL && action < uint32(ACTION_DRILL) + SKILLS)
        {
            CloseGossipMenuFor(player);
            Garden->Train(player, me, *this, Skill(action - ACTION_DRILL));
            return true;
        }
        if (action == ACTION_PLACES)
            return ShowPlaces(player, *Garden->Find(player));
        if (action >= ACTION_PLACE && action < ACTION_PLACE + PLACES.size())
        {
            CloseGossipMenuFor(player);
            Garden->SetOff(player, me, *this, action - ACTION_PLACE);
            return true;
        }
        if (action == ACTION_HARVEST)
            return ShowHarvest(player, *Garden->Find(player));
        if (action >= ACTION_CROP && action < ACTION_CROP + CROPS.size())
        {
            Garden->FeedCrop(player, me, *this, action - ACTION_CROP);
            return ShowHarvest(player, *Garden->Find(player));
        }
        if (action == ACTION_BATTLE)
            return ShowBattles(player, *Garden->Find(player));

        if (action == ACTION_JOIN_RACE || action == ACTION_RACE_CUP || (action >= ACTION_COURSE && action < ACTION_COURSE + COURSES.size()))
        {
            CloseGossipMenuFor(player);
            Garden->Enter(player, me, *this, action >= ACTION_COURSE ? action - ACTION_COURSE : 0, action == ACTION_RACE_CUP);
            return true;
        }

        if (action == ACTION_RING || action == ACTION_BATTLE_CUP)
        {
            CloseGossipMenuFor(player);
            Garden->EnterRing(player, me, *this, action == ACTION_BATTLE_CUP);
            return true;
        }

        if (action >= ACTION_FEED && action < uint32(ACTION_FEED) + SKILLS)
        {
            Garden->Feed(player, me, *this, Skill(action - ACTION_FEED));
            return OnGossipHello(player);
        }

        CloseGossipMenuFor(player);
        return true;
    }

    bool GardenPetAI::OnGossipSelectCode(Player* player, uint32 /*menuId*/, uint32 gossipListId, char const* code)
    {
        uint32 const action = GetGossipActionFor(player, gossipListId);
        CloseGossipMenuFor(player);
        if (action == ACTION_NAME)
            Garden->Rename(player, me, *this, code);
        return true;
    }

    // --------------------------------------------------------------------------------------------- the keeper

    struct npc_pet_garden_keeper : public ScriptedAI
    {
        npc_pet_garden_keeper(Creature* creature) : ScriptedAI(creature) { }

        enum Actions : uint32 { GO_IN = 1, GO_OUT, HOW, CHOOSE, BACK, INVITE, VISITORS, PLAY, FARM, LEAD, GAME_FIRST = 20, SEEDS = 40, SELL = 50, GOLDEN = 60, MENAGERIE = 70, LOST_PIECE, SEND_HOME = 100, PAGE = 1000, TOGGLE = 10000 };
        static constexpr size_t PER_PAGE = 12;

        void MoveInLineOfSight(Unit* /*who*/) override { }
        void AttackStart(Unit* /*target*/) override { }

        bool OnGossipHello(Player* player) override
        {
            ClearGossipMenuFor(player);
            if (instance_pet_garden* garden = GardenOf(me))
            {
                AddGossipItemFor(player, GOSSIP_ICON_BATTLE, "Let us play a game!", GOSSIP_SENDER_MAIN, PLAY);
                AddGossipItemFor(player, GOSSIP_ICON_VENDOR, "I am here about my field.", GOSSIP_SENDER_MAIN, FARM);
                AddGossipItemFor(player, GOSSIP_ICON_CHAT, "I want to choose which of my pets are out.", GOSSIP_SENDER_MAIN, CHOOSE);
                AddGossipItemFor(player, GOSSIP_ICON_INTERACT_2, "I want to lead my pets. (Mind control)", GOSSIP_SENDER_MAIN, LEAD);
                if (IsHost(player))
                {
                    AddGossipItemFor(player, GOSSIP_ICON_CHAT, "I would like to invite somebody.", GOSSIP_SENDER_MAIN, INVITE, "", 0, true);
                    if (garden->_visitors.size() > 1)
                        AddGossipItemFor(player, GOSSIP_ICON_CHAT, "A visitor should go home now.", GOSSIP_SENDER_MAIN, VISITORS);
                }
                if (KingsMenagerie::IsFor(player))
                    AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Tell me about the King's Menagerie.", GOSSIP_SENDER_MAIN, MENAGERIE);
                AddGossipItemFor(player, GOSSIP_ICON_CHAT, "What is there to do here?", GOSSIP_SENDER_MAIN, HOW);
                AddGossipItemFor(player, GOSSIP_ICON_TAXI, "Take me back.", GOSSIP_SENDER_MAIN, GO_OUT);
                SendGossipMenuFor(player, TEXT_INSIDE, me);
                return true;
            }

            if (!Enabled())
                return true;

            AddGossipItemFor(player, GOSSIP_ICON_TAXI, "Take me to the Pet Garden.", GOSSIP_SENDER_MAIN, GO_IN);
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, "What is there to do?", GOSSIP_SENDER_MAIN, HOW);
            SendGossipMenuFor(player, TEXT_OUTSIDE, me);
            return true;
        }

        bool IsHost(Player const* player) { return _gardens.HostOf(me->GetInstanceId()) == player->GetGUID(); }

        bool OnGossipSelectCode(Player* player, uint32 /*menuId*/, uint32 gossipListId, char const* code) override
        {
            uint32 const action = GetGossipActionFor(player, gossipListId);
            CloseGossipMenuFor(player);
            if (instance_pet_garden* garden = GardenOf(me); garden && action == INVITE && IsHost(player))
                garden->Invite(player, code);
            return true;
        }

        // The others here, in the order of the list.
        static std::vector<Player*> VisitorsOf(instance_pet_garden* garden, Player const* host)
        {
            std::vector<Player*> others;
            for (auto const& [guid, visitor] : garden->_visitors)
                if (Player* other = garden->instance->GetPlayer(guid); other && other != host)
                    others.push_back(other);
            return others;
        }

        bool OnGossipSelect(Player* player, uint32 /*menuId*/, uint32 gossipListId) override
        {
            uint32 const action = GetGossipActionFor(player, gossipListId);
            instance_pet_garden* garden = GardenOf(me);
            if (action == BACK)
                return OnGossipHello(player);

            // A visitor is picked by name: the list may have changed while the menu was open.
            GossipMenuItem const* item = player->PlayerTalkClass->GetGossipMenu().GetItem(gossipListId);
            std::string const picked = item ? item->Message : std::string();
            ClearGossipMenuFor(player);
            if (action == HOW)
            {
                AddGossipItemFor(player, GOSSIP_ICON_CHAT, "I see.", GOSSIP_SENDER_MAIN, BACK);
                SendGossipMenuFor(player, TEXT_HOW, me);
                return true;
            }

            if (garden && action >= LOST_PIECE && action < LOST_PIECE + KingsMenagerie::PIECES && KingsMenagerie::IsFor(player))
                KingsMenagerie::Replace(player, action - LOST_PIECE);
            if (garden && action >= MENAGERIE && action < LOST_PIECE + KingsMenagerie::PIECES && KingsMenagerie::IsFor(player))
            {
                KingsMenagerie::ShowTo(player, me, LOST_PIECE, BACK);
                return true;
            }

            if (garden && action == PLAY)
            {
                if (Visitor* visitor = garden->Find(player))
                    for (uint8 game = 0; game < GAMES; ++game)
                        AddGossipItemFor(player, GOSSIP_ICON_BATTLE, garden->GameLine(*visitor, game), GOSSIP_SENDER_MAIN, GAME_FIRST + game);
                AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Another time.", GOSSIP_SENDER_MAIN, BACK);
                SendGossipMenuFor(player, TEXT_GAMES, me);
                return true;
            }

            if (garden && action >= GAME_FIRST && action < uint32(GAME_FIRST) + GAMES)
            {
                CloseGossipMenuFor(player);
                garden->Play(player, uint8(action - GAME_FIRST));
                return true;
            }

            if (garden && action == LEAD)
            {
                CloseGossipMenuFor(player);
                garden->OpenControl(player, 0);
                return true;
            }

            if (garden && action == FARM)
                return ShowFarm(player, garden);
            if (garden && action >= SEEDS && action < SEEDS + CROPS.size())
            {
                garden->BuySeeds(player, action - SEEDS);
                return ShowFarm(player, garden);
            }
            if (garden && action >= SELL && action < SELL + CROPS.size())
            {
                garden->SellHarvest(player, action - SELL);
                return ShowFarm(player, garden);
            }
            if (garden && action == GOLDEN)
            {
                garden->SwapGolden(player);
                return ShowFarm(player, garden);
            }

            if (garden && action == VISITORS && IsHost(player))
            {
                uint32 number = SEND_HOME;
                for (Player const* other : VisitorsOf(garden, player))
                    AddGossipItemFor(player, GOSSIP_ICON_CHAT, other->GetName(), GOSSIP_SENDER_MAIN, number++);
                AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Nobody, they can all stay.", GOSSIP_SENDER_MAIN, BACK);
                SendGossipMenuFor(player, TEXT_VISITORS, me);
                return true;
            }

            if (garden && action >= SEND_HOME && action < SEND_HOME + VISITORS_MAX && IsHost(player))
            {
                CloseGossipMenuFor(player);
                for (Player* other : VisitorsOf(garden, player))
                    if (other->GetName() == picked)
                    {
                        ChatHandler(other->GetSession()).PSendSysMessage("%s closes the garden for today. See you next time!", player->GetName().c_str());
                        _gardens.SendBack(other);
                        break;
                    }
                return true;
            }

            if (garden && action == CHOOSE)
                return ShowPets(player, garden, 0);
            if (garden && action >= TOGGLE)
                return Toggle(player, garden, action - TOGGLE);
            if (garden && action >= PAGE)
                return ShowPets(player, garden, action - PAGE);

            CloseGossipMenuFor(player);
            if (garden && action == GO_OUT)
                _gardens.SendBack(player);
            else if (!garden && action == GO_IN && Enabled())
            {
                if (player->IsInCombat() || player->IsInFlight() || !player->IsAlive())
                    player->GetSession()->SendAreaTriggerMessage("You cannot go there right now.");
                else
                {
                    _gardens.Remember(player);
                    player->TeleportTo(MAP_GARDEN, ARRIVAL.GetPositionX(), ARRIVAL.GetPositionY(), ARRIVAL.GetPositionZ(), ARRIVAL.GetOrientation());
                }
            }
            return true;
        }

        bool ShowFarm(Player* player, instance_pet_garden* garden)
        {
            Visitor* visitor = garden->Find(player);
            if (!visitor || !visitor->farm.known)
            {
                CloseGossipMenuFor(player);
                return true;
            }

            ClearGossipMenuFor(player);
            Farm const& farm = visitor->farm;
            if (farm.golden)
                AddGossipItemFor(player, GOSSIP_ICON_MONEY_BAG, farm.markDay == Today() ? Trinity::StringFormat("Look, a golden crop! (one mark a day, come back tomorrow; you have {})", farm.golden)
                    : Trinity::StringFormat("Look, a golden crop! (one Depleted Mark, you have {})", farm.golden), GOSSIP_SENDER_MAIN, GOLDEN);
            for (size_t crop = 0; crop < CROPS.size(); ++crop)
                if (uint32 const price = instance_pet_garden::PriceOf(crop); price && farm.barn[crop])
                    AddGossipItemFor(player, GOSSIP_ICON_MONEY_BAG, Trinity::StringFormat("Sell {} {} for {}.", farm.barn[crop], farm.barn[crop] == 1 ? CROPS[crop].name : CROPS[crop].names, Money(farm.barn[crop] * price)),
                        GOSSIP_SENDER_MAIN, SELL + uint32(crop));
            for (size_t crop = 0; crop < CROPS.size(); ++crop)
                AddGossipItemFor(player, GOSSIP_ICON_VENDOR, Trinity::StringFormat("{} {} seeds for {}: ripe in {}{}", SEEDS_AT_ONCE, CROPS[crop].name, Money(CROPS[crop].seed * SEEDS_AT_ONCE),
                    instance_pet_garden::HoursOf(CROPS[crop].hours * FarmHour() - 1), farm.seeds[crop] ? Trinity::StringFormat(" (you have {})", farm.seeds[crop]) : std::string()), GOSSIP_SENDER_MAIN, SEEDS + uint32(crop));
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, "That is all.", GOSSIP_SENDER_MAIN, BACK);
            SendGossipMenuFor(player, TEXT_FARM, me);
            return true;
        }

        // Every pet of the player by name.
        static std::vector<uint32> Sorted(Visitor const& visitor)
        {
            std::set<std::pair<std::string, uint32>> names;
            for (auto const& [key, spell] : visitor.owned)
                names.emplace(instance_pet_garden::NameIn(visitor, key), key);
            std::vector<uint32> keys;
            for (auto const& [name, key] : names)
                keys.push_back(key);
            return keys;
        }

        bool ShowPets(Player* player, instance_pet_garden* garden, size_t page)
        {
            Visitor* visitor = garden->Find(player);
            if (!visitor)
            {
                CloseGossipMenuFor(player);
                return true;
            }

            ClearGossipMenuFor(player);
            std::vector<uint32> const entries = Sorted(*visitor);
            for (size_t i = page * PER_PAGE; i < std::min(entries.size(), (page + 1) * PER_PAGE); ++i)
            {
                bool const out = visitor->out.count(entries[i]) != 0;
                std::string line = instance_pet_garden::NameIn(*visitor, entries[i]);
                if (ShrinePet const* shrine = entries[i] & SHRINE_PET ? _shrine.Find(entries[i]) : nullptr)
                    line = Trinity::StringFormat("{}|c{}{}|r", shrine->kind != line ? line + ", " : std::string(), RARITIES[shrine->rarity].color, shrine->kind);
                else if (Companion const* kind = CompanionOf(entries[i]); kind && kind->name != line)
                    line += ", " + kind->name;
                PetRecord const& record = visitor->pets[entries[i]];
                if (record.stage)
                    line += Trinity::StringFormat(" ({})", STAGES[record.stage].name);
                if (record.place)
                    line += " |cff7a4a1a(back in " + instance_pet_garden::InTime(record.back) + ")|r";
                else if (out)
                    line += " |cff1a7a1a(in the garden)|r";
                AddGossipItemFor(player, out ? GOSSIP_ICON_DOT : record.place ? GOSSIP_ICON_TAXI : GOSSIP_ICON_CHAT, line, GOSSIP_SENDER_MAIN, TOGGLE + uint32(i));
            }
            if (page)
                AddGossipItemFor(player, GOSSIP_ICON_INTERACT_1, "Previous page", GOSSIP_SENDER_MAIN, PAGE + uint32(page) - 1);
            if ((page + 1) * PER_PAGE < entries.size())
                AddGossipItemFor(player, GOSSIP_ICON_INTERACT_1, "Next page", GOSSIP_SENDER_MAIN, PAGE + uint32(page) + 1);
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, "That is all.", GOSSIP_SENDER_MAIN, BACK);
            SendGossipMenuFor(player, TEXT_CHOOSE, me);
            return true;
        }

        bool Toggle(Player* player, instance_pet_garden* garden, size_t index)
        {
            Visitor* visitor = garden->Find(player);
            std::vector<uint32> const entries = visitor ? Sorted(*visitor) : std::vector<uint32>();
            if (index >= entries.size())
            {
                CloseGossipMenuFor(player);
                return true;
            }

            uint32 const entry = entries[index];
            PetRecord& record = visitor->pets[entry];
            if (record.place)
                player->GetSession()->SendAreaTriggerMessage("It is on an expedition to %s.", PLACES[record.place - 1].name);
            else if (visitor->out.count(entry))
            {
                if (garden->SendHome(*visitor, entry))
                {
                    record.wish = 2;
                    garden->SavePet(player, entry, record);
                }
            }
            else if (!garden->HasRoom(*visitor))
                player->GetSession()->SendAreaTriggerMessage(garden->IsThrottled() ? "The realm is very busy. Send one of your pets home first, or wait until it is calmer." : "The garden is full. Send one of your pets home first.");
            else
            {
                garden->BringOut(player, *visitor, entry);
                record.wish = 1;
                garden->SavePet(player, entry, record);
            }
            return ShowPets(player, garden, index / PER_PAGE);
        }
    };

    struct npc_pet_garden_barrel : public CreatureAI
    {
        npc_pet_garden_barrel(Creature* creature) : CreatureAI(creature) { }

        void InitializeAI() override
        {
            me->SetReactState(REACT_PASSIVE);
            me->GetMotionMaster()->Clear();
            me->GetMotionMaster()->MoveIdle();
        }

        void MoveInLineOfSight(Unit* /*who*/) override { }
        void AttackStart(Unit* /*target*/) override { }
        void EnterEvadeMode(EvadeReason /*why*/) override { }
        void UpdateAI(uint32 /*diff*/) override { }

        bool OnGossipHello(Player* player) override
        {
            if (instance_pet_garden* garden = GardenOf(me))
                garden->Guess(player, me);
            return true;
        }
    };

    struct go_pet_garden_fruit : public GameObjectAI
    {
        go_pet_garden_fruit(GameObject* go) : GameObjectAI(go) { }

        bool OnGossipHello(Player* player) override
        {
            uint32 const skill = me->GetEntry() - GO_FIRST_FRUIT;
            if (instance_pet_garden* garden = GardenOf(me); garden && skill < SKILLS)
                garden->Pick(player, Skill(skill));
            return true;
        }

        float GetScaleFor(Player const* viewer) const override
        {
            float const full = me->GetObjectScale();
            if (instance_pet_garden* garden = GardenOf(me); garden && me->GetSpawnId() >= GUID_FIRST_FRUIT)
                return full * garden->FruitGrown(viewer, me->GetEntry() - GO_FIRST_FRUIT, (me->GetSpawnId() - GUID_FIRST_FRUIT) % FRUIT_HANGING);
            return full;
        }
    };

    // A tile of somebody's field, or what grows there.
    struct go_pet_garden_tile : public GameObjectAI
    {
        go_pet_garden_tile(GameObject* go) : GameObjectAI(go) { }

        bool OnGossipHello(Player* player) override
        {
            if (instance_pet_garden* garden = GardenOf(me); garden && player->GetGUID() == Farmer)
                garden->Work(player, Number, me);
            return true;
        }

        bool OnGossipSelect(Player* player, uint32 /*menuId*/, uint32 gossipListId) override
        {
            uint32 const action = GetGossipActionFor(player, gossipListId);
            CloseGossipMenuFor(player);
            if (instance_pet_garden* garden = GardenOf(me); garden && action && player->GetGUID() == Farmer)
                garden->Plant(player, Number, action - 1);
            return true;
        }

        bool IsSeenBy(Player const* viewer) const override { return viewer->GetGUID() == Farmer; }

        // The soil does it for the crop: the sparkles are as far above an object as it is scaled up.
        bool SparklesFor(Player const* /*viewer*/) const override
        {
            instance_pet_garden* garden = me->GetEntry() < GO_FIRST_CROP ? GardenOf(me) : nullptr;
            return garden && garden->IsRipe(Farmer, Number);
        }

        ObjectGuid Farmer;
        size_t Number = TILES;
    };

    ObjectGuid instance_pet_garden::PutDown(ObjectGuid farmer, size_t number, uint32 entry, float above)
    {
        G3D::Vector2 const at = PlaceOf(number);
        float const x = CENTRE + at.x, y = CENTRE + at.y;
        float const facing = entry >= GO_FIRST_CROP || entry == GO_WEEDS ? 2.4f * number : 0.0f;
        // The ground alone: what stood on the tile until now is still there, and would lift this up.
        Position const place(x, y, instance->GetHeight(x, y, 30.0f, true, 60.0f) + above, facing);
        if (!sObjectMgr->GetGameObjectTemplate(entry))
            return ObjectGuid::Empty;

        GameObject* go = new GameObject();
        if (!go->Create(instance->GenerateLowGuid<HighGuid::GameObject>(), entry, instance, PHASEMASK_NORMAL, place, QuaternionData::fromEulerAnglesZYX(facing, 0.0f, 0.0f), 255, GO_STATE_READY))
        {
            delete go;
            return ObjectGuid::Empty;
        }

        // Who it is for has to be known before anybody can look at it.
        if (go_pet_garden_tile* ai = dynamic_cast<go_pet_garden_tile*>(go->AI()))
        {
            ai->Farmer = farmer;
            ai->Number = number;
        }
        if (entry >= GO_FIRST_CROP)
            go->SetObjectScale(go->GetGOInfo()->size * 0.2f);
        go->SetRespawnTime(0);
        go->SetSpawnedByDefault(false);
        instance->AddToMap(go);
        return go->GetGUID();
    }

    struct go_pet_garden_shrine : public GameObjectAI
    {
        go_pet_garden_shrine(GameObject* go) : GameObjectAI(go) { }

        bool OnGossipHello(Player* player) override
        {
            if (instance_pet_garden* garden = GardenOf(me))
                garden->OpenShrine(player);
            return true;
        }
    };

    class pet_garden_map : public InstanceMapScript
    {
    public:
        pet_garden_map() : InstanceMapScript("instance_pet_garden", MAP_GARDEN) { }

        InstanceScript* GetInstanceScript(InstanceMap* map) const override { return new instance_pet_garden(map); }
    };

    class pet_garden_world : public WorldScript
    {
    public:
        pet_garden_world() : WorldScript("pet_garden_world") { }

        void OnConfigLoad(bool /*reload*/) override
        {
            if (!Enabled())
                return;

            CharacterDatabase.DirectExecute("CREATE TABLE IF NOT EXISTS pet_garden ("
                "guid INT UNSIGNED NOT NULL PRIMARY KEY, "
                "fruit0 INT UNSIGNED NOT NULL, fruit1 INT UNSIGNED NOT NULL, fruit2 INT UNSIGNED NOT NULL, fruit3 INT UNSIGNED NOT NULL, fruit4 INT UNSIGNED NOT NULL, "
                "picked0 INT UNSIGNED NOT NULL, picked1 INT UNSIGNED NOT NULL, picked2 INT UNSIGNED NOT NULL, picked3 INT UNSIGNED NOT NULL, picked4 INT UNSIGNED NOT NULL, "
                "prize_day INT UNSIGNED NOT NULL COMMENT 'unix time / 86400') ENGINE=InnoDB");
            CharacterDatabase.DirectExecute("CREATE TABLE IF NOT EXISTS pet_garden_pet ("
                "guid INT UNSIGNED NOT NULL, pet INT UNSIGNED NOT NULL COMMENT 'creature entry, or a pet_garden_shrine one', "
                "run INT UNSIGNED NOT NULL, swim INT UNSIGNED NOT NULL, fly INT UNSIGNED NOT NULL, power INT UNSIGNED NOT NULL, stamina INT UNSIGNED NOT NULL, "
                "races INT UNSIGNED NOT NULL, wins INT UNSIGNED NOT NULL, wish INT UNSIGNED NOT NULL COMMENT '1 out, 2 at home', "
                "race_rank INT UNSIGNED NOT NULL COMMENT 'the cup it goes for: 0 E .. 5 S, 6 all won', battle_rank INT UNSIGNED NOT NULL, "
                "PRIMARY KEY (guid, pet)) ENGINE=InnoDB");
            CharacterDatabase.DirectExecute("CREATE TABLE IF NOT EXISTS pet_garden_shrine ("
                "pet INT UNSIGNED NOT NULL PRIMARY KEY COMMENT 'pet_garden_pet.pet', addon VARCHAR(64) CHARACTER SET utf8mb4 NOT NULL, name VARCHAR(32) CHARACTER SET utf8mb4 NOT NULL, "
                "entry INT UNSIGNED NOT NULL COMMENT 'world.pet_garden_legend', first TINYINT UNSIGNED NOT NULL, second TINYINT UNSIGNED NOT NULL COMMENT 'gifts: 0 run 1 swim 2 fly 3 power 4 stamina', "
                "scale INT UNSIGNED NOT NULL COMMENT 'percent', glow TINYINT UNSIGNED NOT NULL, finder VARCHAR(16) CHARACTER SET utf8mb4 NOT NULL, found DATETIME NOT NULL) ENGINE=InnoDB");
            CharacterDatabase.DirectExecute("CREATE TABLE IF NOT EXISTS pet_garden_game ("
                "guid INT UNSIGNED NOT NULL, game TINYINT UNSIGNED NOT NULL COMMENT '0 hide and seek, 1 barrels, 2 memory, 3 hands, 4 bounce, 5 ball', "
                "best INT UNSIGNED NOT NULL, day INT UNSIGNED NOT NULL COMMENT 'unix time / 86400', paid INT UNSIGNED NOT NULL COMMENT 'fruit it brought that day', "
                "PRIMARY KEY (guid, game)) ENGINE=InnoDB");
            CharacterDatabase.DirectExecute("CREATE TABLE IF NOT EXISTS pet_garden_farm ("
                "guid INT UNSIGNED NOT NULL, tile TINYINT UNSIGNED NOT NULL, crop INT UNSIGNED NOT NULL COMMENT '1 wheat, 2 sunflower, 3 redberries, 4 pumpkin, 5 moon lily, 0 only tilled', "
                "grown INT UNSIGNED NOT NULL COMMENT 'seconds on wet soil', counted INT UNSIGNED NOT NULL COMMENT 'unix time up to which grown is', "
                "wet INT UNSIGNED NOT NULL COMMENT 'unix time at which it is dry again', PRIMARY KEY (guid, tile)) ENGINE=InnoDB");
            CharacterDatabase.DirectExecute("CREATE TABLE IF NOT EXISTS pet_garden_barn ("
                "guid INT UNSIGNED NOT NULL PRIMARY KEY, "
                "seed0 INT UNSIGNED NOT NULL, seed1 INT UNSIGNED NOT NULL, seed2 INT UNSIGNED NOT NULL, seed3 INT UNSIGNED NOT NULL, seed4 INT UNSIGNED NOT NULL, "
                "crop0 INT UNSIGNED NOT NULL, crop1 INT UNSIGNED NOT NULL, crop2 INT UNSIGNED NOT NULL, crop3 INT UNSIGNED NOT NULL, crop4 INT UNSIGNED NOT NULL, "
                "golden INT UNSIGNED NOT NULL) ENGINE=InnoDB");
            CharacterDatabase.DirectExecute("CREATE TABLE IF NOT EXISTS pet_garden_mark ("
                "account INT UNSIGNED NOT NULL PRIMARY KEY, day INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'unix time / 86400 of the last depleted mark', "
                "cup_day INT UNSIGNED NOT NULL DEFAULT 0, cups INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'cups that paid on cup_day') ENGINE=InnoDB");
            CharacterDatabase.DirectExecute("CREATE TABLE IF NOT EXISTS pet_garden_group ("
                "guid INT UNSIGNED NOT NULL, number TINYINT UNSIGNED NOT NULL, name VARCHAR(24) CHARACTER SET utf8mb4 NOT NULL, "
                "pets TEXT CHARACTER SET ascii NOT NULL COMMENT 'pet_garden_pet.pet, in hex', PRIMARY KEY (guid, number)) ENGINE=InnoDB");
            // The first release had no drills, no shrine and no expeditions.
            AddColumn("pet_garden_pet", "rested", "COMMENT 'unix time at which it is rested again'");
            AddColumn("pet_garden_pet", "since", "COMMENT 'unix time at which the shrine woke it'");
            AddColumn("pet_garden_pet", "place", "COMMENT 'the expedition it is on, 1..'");
            AddColumn("pet_garden_pet", "back", "COMMENT 'unix time at which it is back'");
            AddColumn("pet_garden_pet", "nick", "COMMENT 'what its owner calls it'", "VARCHAR(16) CHARACTER SET utf8mb4 NOT NULL DEFAULT ''");
            AddColumn("pet_garden", "ornaments", "COMMENT 'a bit for each one found'");
            AddColumn("pet_garden_pet", "stage", "COMMENT 'how far it has grown, 0-3'");
            AddColumn("pet_garden_pet", "walks", "COMMENT '1: of several of a kind the one that comes along'");

            // Opened by a reload: the tables above are there only now.
            if (_started)
                _shrine.Load();
        }

        static void AddColumn(char const* table, char const* column, char const* comment, char const* type = "INT UNSIGNED NOT NULL DEFAULT 0")
        {
            if (!CharacterDatabase.Query(Trinity::StringFormat("SELECT 1 FROM information_schema.COLUMNS WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = '{}' AND COLUMN_NAME = '{}'", table, column).c_str()))
                CharacterDatabase.DirectExecute(Trinity::StringFormat("ALTER TABLE {} ADD COLUMN {} {} {}", table, column, type, comment).c_str());
        }

        // Once in a while, for those who are elsewhere.
        void OnUpdate(uint32 diff) override
        {
            _announce -= std::min(_announce, diff);
            if (_announce)
                return;
            _announce = 5 * IN_MILLISECONDS;
            _expeditions.Announce();
        }

        void OnStartup() override
        {
            // Every spell of the companion tab that summons one.
            for (SkillLineAbilityEntry const* ability : sSkillLineAbilityStore)
            {
                if (ability->SkillLine != SKILL_COMPANIONS)
                    continue;

                SpellInfo const* spell = sSpellMgr->GetSpellInfo(ability->Spell);
                if (!spell)
                    continue;

                for (SpellEffectInfo const& effect : spell->GetEffects())
                {
                    CreatureTemplate const* creature = effect.IsEffect(SPELL_EFFECT_SUMMON) ? sObjectMgr->GetCreatureTemplate(uint32(effect.MiscValue)) : nullptr;
                    if (!creature)
                        continue;
                    if (creature->Entry >= COPY)
                    {
                        TC_LOG_ERROR("server.loading", "Pet Garden: companion {} (spell {}) has too high a number for the garden.", creature->Entry, spell->Id);
                        continue;
                    }

                    if (_companions.emplace(spell->Id, Companion{ spell->Id, creature->Entry, creature->Name, creature->Entry }).second)
                    {
                        _companionSpells.push_back(spell->Id);
                        _spellOf.emplace(creature->Entry, spell->Id);
                    }
                    break;
                }
            }

            // Without the table every kind is as good as the next.
            if (WorldDatabase.Query("SELECT 1 FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'pet_garden_species'"))
                if (QueryResult result = WorldDatabase.Query("SELECT entry, first, second, sleeps FROM pet_garden_species"))
                    do
                    {
                        Field* fields = result->Fetch();
                        Species species;
                        species.first = Skill(std::min<uint8>(fields[1].GetUInt8(), STAMINA));
                        species.second = Skill(std::min<uint8>(fields[2].GetUInt8(), STAMINA));
                        species.sleeps = fields[3].GetUInt8() != 0;
                        _species[fields[0].GetUInt32()] = species;
                    } while (result->NextRow());

            if (WorldDatabase.Query("SELECT 1 FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'pet_garden_legend'"))
                if (QueryResult result = WorldDatabase.Query("SELECT entry, rarity, first, second, sleeps FROM pet_garden_legend"))
                    do
                    {
                        Field* fields = result->Fetch();
                        CreatureTemplate const* creature = sObjectMgr->GetCreatureTemplate(fields[0].GetUInt32());
                        if (!creature)
                            continue;

                        Legend legend;
                        legend.name = creature->Name;
                        legend.rarity = std::min<uint8>(fields[1].GetUInt8(), uint8(RARITIES.size() - 1));
                        legend.species.first = Skill(std::min<uint8>(fields[2].GetUInt8(), STAMINA));
                        legend.species.second = Skill(std::min<uint8>(fields[3].GetUInt8(), STAMINA));
                        legend.species.sleeps = fields[4].GetUInt8() != 0;
                        _legends[creature->Entry] = legend;
                    } while (result->NextRow());

            _started = true;
            if (Enabled())
                _shrine.Load();

            TC_LOG_INFO("server.loading", ">> Pet Garden: {} companions, {} kinds known, {} legends, {}.", _companions.size(), _species.size(), _legends.size(), Enabled() ? "open" : "closed");
        }

    private:
        bool _started = false;
        uint32 _announce = 0;
    };

    // A companion out in the world goes by the name it has in the garden, for everybody who meets it, and is as big as there.
    class pet_garden_companion : public AllCreatureScript
    {
    public:
        pet_garden_companion() : AllCreatureScript("pet_garden_companion") { }

        void OnCreatureAddWorld(Creature* creature) override
        {
            if (!creature->HasUnitTypeMask(UNIT_MASK_MINION))
                return;

            SummonPropertiesEntry const* properties = creature->ToTempSummon()->m_Properties;
            if (!properties || properties->Title != SUMMON_TYPE_MINIPET)
                return;

            auto const [key, member] = _household.Walker(creature->GetOwnerGUID(), creature->GetEntry());
            std::string const nick = _nicknames.Of(creature->GetOwnerGUID(), key);
            if (!nick.empty())
                CallIt(creature, nick);
            if (member.stage)
                creature->SetObjectScale(GrownScale(creature->GetDisplayId(), creature->GetObjectScale(), member.stage));
        }
    };

    class pet_garden_player : public PlayerScript
    {
    public:
        pet_garden_player() : PlayerScript("pet_garden_player") { }

        void OnTextEmote(Player* player, uint32 textEmote, uint32 /*emoteNum*/, ObjectGuid /*guid*/) override
        {
            if (textEmote == TEXT_EMOTE_WHISTLE)
                if (instance_pet_garden* garden = GardenOf(player))
                    garden->Whistle(player);
        }

        void OnLogin(Player* player, bool /*firstLogin*/) override
        {
            if (!Enabled() || player->GetSession()->IsVirtualSession())
                return;

            player->GetSession()->GetQueryProcessor().AddCallback(CharacterDatabase.AsyncQuery(Trinity::StringFormat(
                "SELECT pet, place, back, nick, stage, walks FROM pet_garden_pet WHERE guid = {} AND (place > 0 OR nick <> '' OR stage > 0 OR walks > 0 OR (pet >= {} AND pet < {}))",
                player->GetGUID().GetCounter(), COPY, SHRINE_PET).c_str()).WithCallback([guid = player->GetGUID()](QueryResult result)
            {
                _household.Open(guid);
                if (!result)
                    return;

                do
                {
                    Field* fields = result->Fetch();
                    if (fields[1].GetUInt32())
                        _expeditions.Set(guid, fields[0].GetUInt32(), fields[2].GetUInt32());
                    _nicknames.Set(guid, fields[0].GetUInt32(), fields[3].GetString());
                    _household.Set(guid, fields[0].GetUInt32(), { uint8(std::min<uint32>(fields[4].GetUInt32(), STAGES.size() - 1)), fields[5].GetUInt32() != 0 });
                } while (result->NextRow());
            }));
        }

        void OnLogout(Player* player) override
        {
            _expeditions.Forget(player->GetGUID());
            _nicknames.Forget(player->GetGUID());
            _household.Forget(player->GetGUID());
        }

        // A deleted character's pets do not race on.
        void OnDelete(ObjectGuid guid, uint32 /*accountId*/) override
        {
            if (!Enabled())
                return;

            CharacterDatabase.Execute(Trinity::StringFormat("DELETE FROM pet_garden WHERE guid = {}", guid.GetCounter()).c_str());
            CharacterDatabase.Execute(Trinity::StringFormat("DELETE FROM pet_garden_game WHERE guid = {}", guid.GetCounter()).c_str());
            CharacterDatabase.Execute(Trinity::StringFormat("DELETE FROM pet_garden_farm WHERE guid = {}", guid.GetCounter()).c_str());
            CharacterDatabase.Execute(Trinity::StringFormat("DELETE FROM pet_garden_barn WHERE guid = {}", guid.GetCounter()).c_str());
            CharacterDatabase.Execute(Trinity::StringFormat("DELETE FROM pet_garden_pet WHERE guid = {}", guid.GetCounter()).c_str());
            CharacterDatabase.Execute(Trinity::StringFormat("DELETE FROM pet_garden_group WHERE guid = {}", guid.GetCounter()).c_str());
        }
    };

    // An item that teaches a companion they know: one more of its kind lives in their garden.
    bool OneMore(Player* player, Item* item)
    {
        if (!Enabled() || player->GetSession()->IsVirtualSession() || player->InArena() || item->IsInTrade())
            return false;

        uint32 const spell = uint32(std::max(0, item->GetTemplate()->Spells[1].SpellId));
        auto itr = _companions.find(spell);
        if (itr == _companions.end() || !player->HasSpell(spell))
            return false;

        Companion const& companion = itr->second;
        ChatHandler chat(player->GetSession());
        auto const [key, many] = _household.Another(player->GetGUID(), companion.entry, MaxOfKind());
        if (!key)
        {
            if (many)
                chat.PSendSysMessage("You have %u of %s. No more of them find room in your Pet Garden.", many, companion.name.c_str());
            else
                chat.SendSysMessage("Poppy is still counting your pets. Try again in a moment.");
            return true;
        }

        uint32 one = 1;
        player->DestroyItemCount(item, one, true);
        // Both or neither: the item is gone when the pet is there.
        CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
        trans->Append(Trinity::StringFormat("INSERT IGNORE INTO pet_garden_pet (guid, pet, run, swim, fly, power, stamina, races, wins, wish, race_rank, battle_rank) "
            "VALUES ({}, {}, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)", player->GetGUID().GetCounter(), key).c_str());
        player->SaveInventoryAndGoldToDB(trans);
        CharacterDatabase.CommitTransaction(trans);

        TC_LOG_INFO("scripts", "Pet Garden: {} has {} of companion {} now.", player->GetGUID().ToString(), many, companion.entry);
        chat.PSendSysMessage("One more %s moves into your Pet Garden. You have %u of them now.", companion.name.c_str(), many);
        return true;
    }
}

bool PetGarden::IsOpen()
{
    return Enabled();
}

uint32 PetGarden::CompanionOf(uint32 spell)
{
    auto itr = _companions.find(spell);
    return itr != _companions.end() ? itr->second.entry : 0;
}

uint32 PetGarden::KindOf(uint32 pet)
{
    return pet & SHRINE_PET ? 0 : ::KindOf(pet);
}

void PetGarden::Grown(Creature* pet, uint8 stage)
{
    pet->SetObjectScale(GrownScale(pet->GetDisplayId(), pet->GetObjectScale(), stage));
}

void PetGarden::Glow(Creature* pet, uint8 glow)
{
    ::Glow const& light = GLOWS[std::min<size_t>(glow, GLOWS.size() - 1)];
    for (uint32 const aura : { light.aura, light.more })
        if (aura)
            pet->AddAura(aura, pet);
}

// PETG:<what>:<argument>, from CENTURION_PetGarden.lua. On the world thread.
static void HandlePetGardenRequest(Player* player, std::string_view request)
{
    size_t const colon = request.find(':');
    std::string_view const what = request.substr(0, colon);
    if (what == "WAKE" && colon != std::string_view::npos && Enabled())
    {
        // Anything a folder can be called. What it says is up to the one who names it, so NameOf() looks at it before others see it.
        std::string const addon(request.substr(colon + 1));
        instance_pet_garden* garden = GardenOf(player);
        if (garden && !addon.empty() && addon.size() <= Shrine::LONGEST && std::none_of(addon.begin(), addon.end(), [](unsigned char letter) { return letter < 32 || letter == '^' || letter == '|'; }))
            garden->WakeAddon(player, addon);
        return;
    }

    if (colon != std::string_view::npos && (what == "MINE" || what == "PICK" || what == "SEND" || what == "FOLLOW" || what == "STAY" || what == "FREE" || what == "GROUP" || what == "UNGROUP"))
    {
        instance_pet_garden* garden = Enabled() ? GardenOf(player) : nullptr;
        if (!garden)
            return;

        std::string_view const rest = request.substr(colon + 1);
        size_t const caret = rest.find('^');
        std::string_view const first = rest.substr(0, caret), second = caret != std::string_view::npos ? rest.substr(caret + 1) : std::string_view();
        if (what == "MINE")
            garden->Watch(player, first == "1");
        else if (what == "PICK")
            garden->PickPets(player, first == "1", instance_pet_garden::KeysIn(second));
        else if (what == "SEND")
        {
            Optional<float> const x = Trinity::StringTo<float>(first), y = Trinity::StringTo<float>(second);
            if (x && y)
                garden->LeadTo(player, *x, *y);
        }
        else if (what == "FOLLOW")
            garden->LeadAlong(player);
        else if (what == "STAY" || what == "FREE")
            garden->Halt(player, what == "FREE");
        else if (Optional<uint32> const number = Trinity::StringTo<uint32>(first))
        {
            if (what == "GROUP")
                garden->MakeTroop(player, *number, std::string(second));
            else
                garden->EndTroop(player, *number);
        }
        return;
    }

    if (what == "SCORE" && colon != std::string_view::npos)
    {
        std::string_view const rest = request.substr(colon + 1);
        size_t const caret = rest.find('^');
        Optional<uint32> const game = Trinity::StringTo<uint32>(rest.substr(0, caret));
        Optional<uint32> const score = caret != std::string_view::npos ? Trinity::StringTo<uint32>(rest.substr(caret + 1)) : std::nullopt;
        if (instance_pet_garden* garden = GardenOf(player); garden && game && score && *game >= 1 && *game <= GAMES)
            garden->Report(player, uint8(*game - 1), *score);
        return;
    }

    Optional<uint32> const number = colon != std::string_view::npos ? Trinity::StringTo<uint32>(request.substr(colon + 1)) : std::nullopt;
    if (!number || !Enabled())
        return;

    if (what == "MOVE")
    {
        if (instance_pet_garden* garden = GardenOf(player); garden && *number <= MOVE_STEP)
            garden->Order(player, uint8(*number));
        return;
    }

    if (what == "PLAY")
    {
        if (instance_pet_garden* garden = GardenOf(player); garden && *number >= 1 && *number <= GAMES && GAME[*number - 1].window)
            garden->Play(player, uint8(*number - 1));
        return;
    }

    if (what != "ACCEPT" || !_gardens.TakeInvitation(player->GetGUID(), *number))
        return;

    if (player->IsInCombat() || player->IsInFlight() || !player->IsAlive() || player->InBattleground() || player->IsBeingTeleported() || player->GetMap()->Instanceable())
    {
        player->GetSession()->SendAreaTriggerMessage("You cannot leave here right now. Ask for another invitation later.");
        return;
    }

    Map const* garden = sMapMgr->FindMap(MAP_GARDEN, *number);
    if (!garden || _gardens.IsFull(*number))
    {
        player->GetSession()->SendAreaTriggerMessage("The garden is full.");
        return;
    }

    _gardens.Remember(player);
    _gardens.Accept(player->GetGUID(), *number);
    if (!player->TeleportTo(MAP_GARDEN, ARRIVAL.GetPositionX(), ARRIVAL.GetPositionY(), ARRIVAL.GetPositionZ(), ARRIVAL.GetOrientation()))
        _gardens.Refuse(player->GetGUID());
}

void AddSC_pet_garden()
{
    SharedInstances::Register(MAP_GARDEN, { [](Player* player, uint32 login) { return _gardens.Choose(player, login); },
        [](Player* player, uint32 instance) { _gardens.Opened(player->GetGUID(), instance); } });
    AddonRequestRoutes::Register("PETG", &HandlePetGardenRequest);
    KnownCompanions::Register(&OneMore);
    new pet_garden_map();
    new pet_garden_world();
    new pet_garden_player();
    new pet_garden_companion();
    RegisterCreatureAI(npc_pet_garden_keeper);
    RegisterCreatureAI(npc_pet_garden_barrel);
    RegisterGameObjectAI(go_pet_garden_fruit);
    RegisterGameObjectAI(go_pet_garden_shrine);
    RegisterGameObjectAI(go_pet_garden_tile);
}
