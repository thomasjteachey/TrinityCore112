/*
 * Centurion: live fights on the screen over the Gurubashi Arena, see custom_arena_live.h.
 *
 * The realm is the camera crew: it picks what is worth a look, where in it they fight, and a spot for the camera from which
 * nothing is in the way. Who watches is told what the fighters near that spot look like and do, five times a second; the
 * Mados client has the same models and maps and draws it. Nothing is told of who is not in the picture.
 *
 * One scene at a time, on the addon channel behind CCGAME SCREEN: (custom_arena_screen.cpp sends the lines):
 *   SHOW:<scene>:<kind>:<map>:<left side>:<right side>:<title>
 *                                       kind 0 battleground, 1 arena, 2 duel, 3 a fight in the world
 *   LOOK:<scene>:<n>:<side>:<class>:<race>:<gender>:<skin>:<face>:<hair>:<hair color>:<facial>:<shape>:<eyes>:<flags>:<guild>:
 *        <display>:<items>:<name>       side 0 left, 1 right, 2 creature; race 0 is a creature and looks like its display;
 *                                       flags 1 no helm, 2 no cloak, 4 a pet; items slot.type.display.visual,...
 *   MOVE:<scene>:<shot>:<camera x y z>:<looks at x y z>:<eleven letters for each in the picture>
 *                                       another <shot> is a cut; the same one goes on and may have moved
 *   DO:<scene>:<what>,<n>,...;...       in the order it happened:
 *        c,n,spell,ms,target            begins to cast          h,...   the same for a channeled spell
 *        x,n                            stops casting           g,n,spell,target   it goes off
 *        s,n,target,left hand           swings                  t,n,display,mount,percent   another shape, a mount, a size
 *        a,n,spell,ms                   is under a spell        z,n,spell   no longer
 *   SCORE:<scene>:<left>:<right>
 *   KILL:<scene>:<n of the killer>:<n of the dead>
 *   SAY:<scene>:<text>
 *   REPLAY:<scene>                      behind SHOW: it is a saved one
 *   CUT:<scene>                         it is over and nothing follows yet
 *
 * A target of -1 is nobody in the picture. The eleven letters are digits to the base of 85, '#' for 0: who (two), x, y and z
 * (two each) in steps of 2 cm from 72 yards below what the camera looks at, which way he faces, how he is (health 0 to 20, 21
 * more with a flag in his hands, 42 more in combat) and what he does (enum Doing).
 *
 * Nobody is shown who could not be seen there: who sneaks, is invisible or watches the match.
 *
 * Saved arena replays (custom_arena_film.cpp) go the same way: those that were paid for, and now and then one between two
 * live scenes. There whoever sneaks is shown, half to be seen through: it is long over.
 *
 * When players fight each other right under the screen that is what is on it, and everything else waits until they are done,
 * except for what was paid for.
 */

#include "custom_arena_film.h"
#include "custom_arena_live.h"
#include "Battleground.h"
#include "BattlegroundMgr.h"
#include "BodyShape.h"
#include "CombatManager.h"
#include "Config.h"
#include "Creature.h"
#include "DBCStores.h"
#include "EyeColor.h"
#include "Item.h"
#include "ItemTemplate.h"
#include "Map.h"
#include "MoveSpline.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Pet.h"
#include "Player.h"
#include "Random.h"
#include "ScriptMgr.h"
#include "Spell.h"
#include "SpellAuraEffects.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "StringFormat.h"
#include "Timer.h"
#include "WorldSession.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>

namespace
{
    enum Kind : uint8
    {
        KIND_BATTLEGROUND,
        KIND_ARENA,
        KIND_DUEL,
        KIND_FIGHT
    };

    enum Side : uint8
    {
        SIDE_LEFT,
        SIDE_RIGHT,
        SIDE_CREATURE
    };

    enum Doing : uint8
    {
        DOING_NOTHING,
        DOING_SIT,
        DOING_STUNNED,
        DOING_SWIM,
        DOING_FALL
    };

    constexpr uint32 BASE = 85;
    constexpr size_t MAX_ACTORS = 400;
    constexpr size_t MAX_SEEN = 32;                             // in the picture at once, the nearest
    constexpr size_t LINE_BYTES = 800;
    constexpr float STEP = 0.02f;
    constexpr float REACH = STEP * BASE * BASE / 2;             // 72 yards
    constexpr float SEEN_YARDS = 60.0f;                         // around what the camera looks at
    constexpr float CLUSTER_YARDS = 18.0f;
    constexpr uint32 STAR_MS = 8 * IN_MILLISECONDS;             // somebody else may be in the middle after that
    constexpr uint32 BLIND_MS = 800;                            // something in the way: then from elsewhere
    constexpr uint32 LOOKS_MS = 2 * IN_MILLISECONDS;            // between two looks at what somebody wears
    constexpr int32 LONGEST_AURA_MS = 60 * IN_MILLISECONDS;     // what lasts longer is no part of the fight
    constexpr uint32 SCENE_MS = 90 * IN_MILLISECONDS;           // then something else, if there is anything
    constexpr uint32 FIGHT_MS = 45 * IN_MILLISECONDS;
    constexpr uint32 LAST_LOOK_MS = 6 * IN_MILLISECONDS;        // who won, before the next scene
    constexpr uint32 SEARCH_MS = 3 * IN_MILLISECONDS;           // between two looks for something to show
    constexpr uint32 CALM_MS = 6 * IN_MILLISECONDS;             // without combat a fight is over
    constexpr float DUEL_YARDS = 60.0f;
    constexpr float FIGHT_YARDS = 70.0f;
    constexpr uint32 BELOW_MS = 1 * IN_MILLISECONDS;            // between two looks for a fight there
    constexpr uint32 AHEAD_MS = 600;                            // somebody runs on for so long without news of him

    struct Actor
    {
        ObjectGuid Guid;
        Side Team = SIDE_LEFT;
        uint8 Class = 0;
        std::string Name;
        // What was told of him.
        std::string Looks;
        uint32 Looked = 0;
        uint32 Display = 0;         // 0: his own body
        uint32 Mount = 0;
        uint32 Percent = 100;
        uint32 Casts = 0;
        bool Channels = false;
        uint32 CastEnds = 0;
        uint32 Swing[2] = { };      // what was left until the next one
        std::vector<uint32> Auras;
        bool Seen = false;
    };

    // Somebody on the stage at this moment, in the world or on a film.
    struct Body
    {
        ObjectGuid Guid;
        Side Team = SIDE_LEFT;
        Unit* Living = nullptr;
        ArenaFilm::Somebody const* Filmed = nullptr;
        Position At;
        bool Plays = false;         // no creature
        bool Alive = false;
        bool Fights = false;
        bool Flag = false;
        uint32 Moves = 0;           // movement flags
        ObjectGuid Victim;
    };

    // What he looks like he does.
    struct Act
    {
        uint32 Display = 0;
        uint32 Mount = 0;
        uint32 Percent = 100;
        uint32 Casts = 0;
        bool Channels = false;
        uint32 Ends = 0;            // getMSTime()
        ObjectGuid Target;
        struct Aura { uint32 Spell; uint32 Longest; uint32 Left; };
        std::vector<Aura> Auras;
    };

    struct Scene
    {
        uint32 Id = 0;              // 0: nothing is on
        Kind What = KIND_BATTLEGROUND;
        uint32 MapId = 0;
        uint32 Instance = 0;
        BattlegroundTypeId Type = BATTLEGROUND_TYPE_NONE;
        ObjectGuid First;           // duel: the two; fight: the one in the middle
        ObjectGuid Second;
        float X = 0.0f;             // around here somebody belongs to a fight in the world
        float Y = 0.0f;
        ObjectGuid Star;            // the one in the middle of the picture
        uint32 StarSince = 0;
        uint32 Shot = 0;            // counts the cuts
        uint32 ShotSince = 0;
        uint32 Moved = 0;           // when the last line of who stands where was made
        uint32 Blind = 0;           // since when something is in the way
        float Away = 14.0f;         // how far the camera is
        float High = 5.0f;
        Position Camera;
        Position Focus;
        std::string Names[2];
        std::string Title;
        uint32 Since = 0;
        uint32 Calm = 0;            // since when nobody fights
        uint32 Over = 0;            // since when the result is known
        bool Wished = false;        // staff wanted to see First: he need not fight
        bool Here = false;          // right under the screen
        bool Scored = false;
        uint32 Score[2] = { };
        std::vector<Actor> Actors;
        std::unordered_map<ObjectGuid, uint16> Numbers;
        std::shared_ptr<ArenaFilm> Film;    // a saved match
        uint32 Rolled = 0;          // getMSTime() at which the part of it that is shown began
    };

    struct Candidate
    {
        Kind What;
        Battleground* Match = nullptr;
        Player* First = nullptr;
        Player* Second = nullptr;
    };

    struct Event
    {
        enum What { KILL, DUEL, SPELL, SWING } Type;
        ObjectGuid First;           // killer, winner or caster
        ObjectGuid Second;
        uint32 Spell = 0;
        bool Left = false;          // the hand
    };

    Scene _scene;
    uint32 _nextId = 1;
    uint32 _searched = 0;
    uint32 _below = 0;              // when it was last looked for a fight under the screen
    bool _skip = false;
    ObjectGuid _wanted;             // staff wants to see this one next
    uint64 _last = 0;               // what was shown before, so that it does not come twice in a row

    ArenaLive::Paid _paid;
    ArenaProjector _booth;          // with the replay that was paid for
    ArenaProjector _shelf;          // with the one that comes on by itself next
    std::vector<uint32> _shown;     // those that did
    uint32 _asked = 0;              // staff wants to see this replay next

    // The map threads say who died. They look at _watched first and take the lock only when it is the scene's map.
    std::atomic<uint64> _watched = 0;
    std::mutex _eventLock;
    std::vector<Event> _events;

    uint64 Place(uint32 map, uint32 instance)
    {
        return uint64(map + 1) << 32 | instance;
    }

    std::string Clean(std::string_view name)
    {
        std::string clean;
        for (char c : name)
            if (uint8(c) >= 32 && c != '|' && c != ':' && c != ';' && c != ',')
                clean += c;

        return clean;
    }

    char Digit(uint32 value)
    {
        return char('#' + std::min(value, BASE - 1));
    }

    bool CanBeSeen(Player const* player)
    {
        return player->IsInWorld() && player->IsVisible() && !player->IsSpectator() && !player->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_GHOST) && !player->HasStealthAura()
            && !player->HasInvisibilityAura();
    }

    constexpr uint32 FLAGS[] = { 23333, 23335, 34976 };

    // What is told of however long it lasts: who carries the flag, and who sneaks on a film.
    bool Endless(uint32 spell)
    {
        if (std::find(std::begin(FLAGS), std::end(FLAGS), spell) != std::end(FLAGS))
            return true;

        SpellInfo const* info = sSpellMgr->GetSpellInfo(spell);
        return info && (info->HasAura(SPELL_AURA_MOD_STEALTH) || info->HasAura(SPELL_AURA_MOD_INVISIBILITY));
    }

    bool HasFlag(Player const* player)
    {
        return std::any_of(std::begin(FLAGS), std::end(FLAGS), [player](uint32 spell) { return player->HasAura(spell); });
    }

    std::string ZoneName(uint32 zone)
    {
        AreaTableEntry const* area = sAreaTableStore.LookupEntry(zone);
        char const* name = area ? area->AreaName[LOCALE_enUS] : nullptr;
        return name && *name ? name : "the wilds";
    }

    // The player he fights in the open world, or nullptr.
    Player* Enemy(Player const* player)
    {
        for (auto const& [guid, reference] : player->GetCombatManager().GetPvPCombatRefs())
        {
            Unit* other = reference->GetOther(player);
            if (other->IsAlive() && other->GetTypeId() == TYPEID_PLAYER && other->IsWithinDistInMap(player, FIGHT_YARDS) && CanBeSeen(other->ToPlayer()))
                return other->ToPlayer();
        }

        return nullptr;
    }

    // What somebody in the open world fights with that is worth a look, or nullptr.
    Unit* Opponent(Player const* player)
    {
        if (Player* enemy = Enemy(player))
            return enemy;

        for (auto const& [guid, reference] : player->GetCombatManager().GetPvECombatRefs())
        {
            Creature* other = reference->GetOther(player)->ToCreature();
            if (!other || !other->IsAlive() || !other->IsWithinDistInMap(player, FIGHT_YARDS))
                continue;

            uint32 const rank = other->GetCreatureTemplate()->rank;
            if (rank == CREATURE_ELITE_WORLDBOSS || rank == CREATURE_ELITE_RAREELITE || rank == CREATURE_ELITE_RARE)
                return other;
        }

        return nullptr;
    }

    uint64 Key(Candidate const& one)
    {
        return one.Match ? Place(one.Match->GetMapId(), one.Match->GetInstanceID()) : one.First->GetGUID().GetRawValue();
    }

    std::vector<Candidate> Search(uint32 screenMap, Position const& screen, float seenFrom)
    {
        std::vector<Candidate> found[4];
        for (uint32 type = 1; type < MAX_BATTLEGROUND_TYPE_ID; ++type)
        {
            BattlegroundContainer const* matches = sBattlegroundMgr->GetBattlegroundsByType(BattlegroundTypeId(type));
            if (!matches)
                continue;

            for (auto const& [instance, match] : *matches)
                if (match && match->GetStatus() == STATUS_IN_PROGRESS && !match->IsReplay() && match->GetPlayersSize() > 1 && match->FindBgMap())
                    found[match->isArena() ? KIND_ARENA : KIND_BATTLEGROUND].push_back({ match->isArena() ? KIND_ARENA : KIND_BATTLEGROUND, match });
        }

        {
            std::shared_lock<std::shared_mutex> lock(*HashMapHolder<Player>::GetLock());
            for (auto const& [guid, player] : ObjectAccessor::GetPlayers())
            {
                if (!player->IsInWorld() || !player->IsAlive() || player->GetMap()->Instanceable() || !CanBeSeen(player))
                    continue;

                // What happens in the arena itself they see without us.
                if (player->GetMapId() == screenMap && player->GetExactDist2d(screen) < seenFrom + FIGHT_YARDS)
                    continue;

                if (player->duel)
                {
                    if (player->duel->State == DUEL_STATE_IN_PROGRESS && player->duel->Initiator == player)
                        found[KIND_DUEL].push_back({ KIND_DUEL, nullptr, player, player->duel->Opponent });
                }
                else if (Opponent(player))
                    found[KIND_FIGHT].push_back({ KIND_FIGHT, nullptr, player });
            }
        }

        // First what kind, then which: one duel among thirty fights is not lost. Not the last one again if there is another.
        size_t all = 0;
        for (auto const& kind : found)
            all += kind.size();

        std::vector<Candidate> choice;
        std::vector<size_t> kinds;
        for (size_t kind = 0; kind < 4; ++kind)
        {
            if (all > 1)
                found[kind].erase(std::remove_if(found[kind].begin(), found[kind].end(), [](Candidate const& one) { return Key(one) == _last; }), found[kind].end());

            if (!found[kind].empty())
                kinds.push_back(kind);
        }

        if (!kinds.empty())
        {
            auto const& kind = found[kinds[urand(0, kinds.size() - 1)]];
            choice.push_back(kind[urand(0, kind.size() - 1)]);
        }

        return choice;
    }

    // Players who fight in the Battle Ring, which is under the screen: the middle of most of it, or nothing.
    std::vector<Candidate> Below()
    {
        std::vector<Player*> fighters;
        {
            std::shared_lock<std::shared_mutex> lock(*HashMapHolder<Player>::GetLock());
            for (auto const& [guid, player] : ObjectAccessor::GetPlayers())
            {
                if (!player->IsInWorld() || !player->IsInGurubashiBattleRing() || !player->IsAlive() || !CanBeSeen(player))
                    continue;

                bool const duels = player->duel && player->duel->State == DUEL_STATE_IN_PROGRESS;
                if (duels || Enemy(player))
                    fighters.push_back(player);
            }
        }

        Player* best = nullptr;
        size_t most = 0;
        for (Player* player : fighters)
        {
            size_t const around = std::count_if(fighters.begin(), fighters.end(), [player](Player const* other) { return other->GetExactDist(player) < CLUSTER_YARDS; });
            if (around > most)
            {
                most = around;
                best = player;
            }
        }
        if (!best)
            return {};
        if (best->duel && best->duel->State == DUEL_STATE_IN_PROGRESS && fighters.size() <= 2)
            return { { KIND_DUEL, nullptr, best, best->duel->Opponent } };

        return { { KIND_FIGHT, nullptr, best } };
    }

    // What the one staff wants to see is in, or he alone. Nothing if he is gone.
    std::vector<Candidate> Wish()
    {
        Player* player = ObjectAccessor::FindPlayer(_wanted);
        _wanted.Clear();
        if (!player || !CanBeSeen(player))
            return {};

        if (Battleground* match = player->GetBattleground(); match && match->GetStatus() == STATUS_IN_PROGRESS && match->FindBgMap())
            return { { match->isArena() ? KIND_ARENA : KIND_BATTLEGROUND, match, player } };

        if (player->duel && player->duel->State == DUEL_STATE_IN_PROGRESS)
            return { { KIND_DUEL, nullptr, player, player->duel->Opponent } };

        return { { KIND_FIGHT, nullptr, player } };
    }

    Battleground* Match()
    {
        Battleground* match = sBattlegroundMgr->GetBattleground(_scene.Instance, _scene.Type);
        return match && match->FindBgMap() && match->GetMapId() == _scene.MapId ? match : nullptr;
    }

    std::string ShowLine()
    {
        return Trinity::StringFormat("SHOW:{}:{}:{}:{}:{}:{}", _scene.Id, uint32(_scene.What), _scene.MapId, _scene.Names[0], _scene.Names[1], _scene.Title);
    }

    std::string ScoreLine()
    {
        return Trinity::StringFormat("SCORE:{}:{}:{}", _scene.Id, _scene.Score[0], _scene.Score[1]);
    }

    void Put(std::string& items, uint32 slot, uint32 entry, uint32 visual)
    {
        if (ItemTemplate const* item = entry ? sObjectMgr->GetItemTemplate(entry) : nullptr; item && item->DisplayInfoID)
            items += Trinity::StringFormat("{}{}.{}.{}.{}", items.empty() ? "" : ",", slot, uint32(item->InventoryType), item->DisplayInfoID, visual);
    }

    uint32 ShineOf(uint16 first, uint16 second)
    {
        for (uint16 half : { first, second })
            if (SpellItemEnchantmentEntry const* enchant = sSpellItemEnchantmentStore.LookupEntry(half); enchant && enchant->ItemVisual)
                return enchant->ItemVisual;

        return 0;
    }

    std::string LooksOf(Actor const& actor, ArenaFilm::Somebody const& who)
    {
        std::string items;
        if (!who.Plays)
        {
            for (uint32 slot = 0; slot < 3; ++slot)
                Put(items, EQUIPMENT_SLOT_MAINHAND + slot, who.Value(UNIT_VIRTUAL_ITEM_SLOT_ID + slot), 0);

            return Trinity::StringFormat("{}:0:0:0:0:0:0:0:0:0:0:4:0:{}:{}:{}", uint32(actor.Team), who.Value(UNIT_FIELD_DISPLAYID), items, actor.Name);
        }

        for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
        {
            uint32 const enchants = who.Value(PLAYER_VISIBLE_ITEM_1_ENCHANTMENT + slot * 2);
            Put(items, slot, who.Value(PLAYER_VISIBLE_ITEM_1_ENTRYID + slot * 2), ShineOf(uint16(enchants), uint16(enchants >> 16)));
        }

        uint32 const flags = (who.Value(PLAYER_FLAGS) & PLAYER_FLAGS_HIDE_HELM ? 1 : 0) | (who.Value(PLAYER_FLAGS) & PLAYER_FLAGS_HIDE_CLOAK ? 2 : 0);
        ObjectGuid::LowType const guid = who.Guid.GetCounter();
        return Trinity::StringFormat("{}:{}:{}:{}:{}:{}:{}:{}:{}:{}:{}:{}:{}:0:{}:{}", uint32(actor.Team), uint32(actor.Class), uint32(who.Byte(UNIT_FIELD_BYTES_0, 0)),
            uint32(who.Byte(PLAYER_BYTES_3, 0) & 1), uint32(who.Byte(PLAYER_BYTES, 0)), uint32(who.Byte(PLAYER_BYTES, 1)), uint32(who.Byte(PLAYER_BYTES, 2)),
            uint32(who.Byte(PLAYER_BYTES, 3)), uint32(who.Byte(PLAYER_BYTES_2, 0)), uint32(BodyShape::Get(guid)), uint32(EyeColor::Get(guid)), flags,
            who.Value(PLAYER_GUILDID), items, actor.Name);
    }

    // As others see him: with the looks his gear was given, and what shines on the weapons.
    std::string LooksOf(Actor const& actor, Unit const* unit)
    {
        std::string items;
        Player const* player = unit->ToPlayer();
        if (!player)
        {
            for (uint32 slot = 0; slot < 3; ++slot)
                Put(items, EQUIPMENT_SLOT_MAINHAND + slot, unit->GetVirtualItemId(slot), 0);

            return Trinity::StringFormat("{}:{}:0:0:0:0:0:0:0:0:0:{}:0:{}:{}:{}", uint32(actor.Team), uint32(actor.Class), unit->IsPet() || unit->IsGuardian() ? 4 : 0,
                unit->GetDisplayId(), items, actor.Name);
        }

        for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
        {
            uint16 const field = PLAYER_VISIBLE_ITEM_1_ENCHANTMENT + slot * 2;
            Put(items, slot, player->GetVisibleItemEntryFor(player, slot), ShineOf(player->GetUInt16Value(field, 0), player->GetUInt16Value(field, 1)));
        }

        uint32 const flags = (player->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_HIDE_HELM) ? 1 : 0) | (player->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_HIDE_CLOAK) ? 2 : 0);
        ObjectGuid::LowType const guid = player->GetGUID().GetCounter();
        return Trinity::StringFormat("{}:{}:{}:{}:{}:{}:{}:{}:{}:{}:{}:{}:{}:0:{}:{}", uint32(actor.Team), uint32(actor.Class), uint32(player->GetRace()),
            uint32(player->GetNativeGender()), uint32(player->GetSkinId()), uint32(player->GetFaceId()), uint32(player->GetHairStyleId()), uint32(player->GetHairColorId()),
            uint32(player->GetFacialStyle()), uint32(BodyShape::Get(guid)), uint32(EyeColor::Get(guid)), flags, player->GetGuildId(), items, actor.Name);
    }

    std::string LookLine(size_t number)
    {
        return Trinity::StringFormat("LOOK:{}:{}:{}", _scene.Id, number, _scene.Actors[number].Looks);
    }

    // A player's own client says where he is when he turns, starts and stops, and else twice a second: in between he goes on as
    // he did. Everybody else is moved by the realm itself.
    Position PlaceOf(Unit const* unit)
    {
        constexpr float GRAVITY = 19.29110527f;
        Position at = unit->GetPosition();
        Player const* player = unit->ToPlayer();
        if (!player || player->GetSession()->IsVirtualSession() || !player->movespline->Finalized() || player->HasUnitState(UNIT_STATE_ROOT | UNIT_STATE_STUNNED)
            || player->GetTransport() || player->GetVehicle())
            return at;

        MovementInfo const& info = player->m_movementInfo;
        int32 const passed = int32(getMSTime() - info.time);
        if (passed <= 20 || passed > 3 * IN_MILLISECONDS)
            return at;

        float const t = float(std::min<uint32>(uint32(passed), AHEAD_MS)) / IN_MILLISECONDS;
        uint32 const flags = info.GetMovementFlags();
        float x = 0.0f;
        float y = 0.0f;
        bool const falls = flags & MOVEMENTFLAG_FALLING;
        if (falls)
        {
            x = info.jump.cosAngle * info.jump.xyspeed;
            y = info.jump.sinAngle * info.jump.xyspeed;
        }
        else
        {
            float const ahead = (flags & MOVEMENTFLAG_FORWARD ? 1.0f : 0.0f) - (flags & MOVEMENTFLAG_BACKWARD ? 1.0f : 0.0f);
            float const left = (flags & MOVEMENTFLAG_STRAFE_LEFT ? 1.0f : 0.0f) - (flags & MOVEMENTFLAG_STRAFE_RIGHT ? 1.0f : 0.0f);
            if (ahead == 0.0f && left == 0.0f)
                return at;

            bool const swims = flags & (MOVEMENTFLAG_SWIMMING | MOVEMENTFLAG_FLYING);
            float const speed = player->GetSpeed(swims ? (ahead < 0.0f ? MOVE_SWIM_BACK : MOVE_SWIM) : flags & MOVEMENTFLAG_WALKING ? MOVE_WALK
                : ahead < 0.0f ? MOVE_RUN_BACK : MOVE_RUN) / std::hypot(ahead, left);
            float const c = std::cos(at.GetOrientation());
            float const s = std::sin(at.GetOrientation());
            x = (ahead * c - left * s) * speed;
            y = (ahead * s + left * c) * speed;
        }

        Position to(at.GetPositionX() + x * t, at.GetPositionY() + y * t, at.GetPositionZ(), at.GetOrientation());
        if (falls)
            to.m_positionZ += (-info.jump.zspeed - GRAVITY * std::min<uint32>(info.fallTime, 5000) / IN_MILLISECONDS) * t - GRAVITY * t * t / 2.0f;
        if (!(flags & (MOVEMENTFLAG_SWIMMING | MOVEMENTFLAG_FLYING)))
        {
            float const ground = player->GetMap()->GetHeight(player->GetPhaseMask(), to.GetPositionX(), to.GetPositionY(), std::max(at.GetPositionZ(), to.GetPositionZ()) + 1.5f);
            if (ground > INVALID_HEIGHT && (falls ? to.GetPositionZ() < ground : std::fabs(ground - at.GetPositionZ()) < 3.0f))
                to.m_positionZ = ground;
        }
        // Not through a wall.
        if (!player->GetMap()->isInLineOfSight(at.GetPositionX(), at.GetPositionY(), at.GetPositionZ() + 1.5f, to.GetPositionX(), to.GetPositionY(), to.GetPositionZ() + 1.5f,
            player->GetPhaseMask(), LINEOFSIGHT_ALL_CHECKS, VMAP::ModelIgnoreFlags::Nothing))
            return at;
        return to;
    }

    Body BodyOf(Unit* unit, Side side)
    {
        Body body;
        body.Guid = unit->GetGUID();
        body.Team = side;
        body.Living = unit;
        body.At = PlaceOf(unit);
        body.Moves = unit->GetUnitMovementFlags();
        body.Plays = unit->GetTypeId() == TYPEID_PLAYER;
        body.Alive = unit->IsAlive();
        body.Fights = unit->IsInCombat();
        body.Flag = body.Plays && HasFlag(unit->ToPlayer());
        if (Unit const* victim = unit->GetVictim())
            body.Victim = victim->GetGUID();
        return body;
    }

    std::vector<Body> OnFilm()
    {
        std::vector<Body> bodies;
        for (auto const& [guid, who] : _scene.Film->Everybody())
        {
            ArenaFilm::Somebody const* owner = who.Plays ? &who : _scene.Film->OwnerOf(who);
            if (!owner || !who.OnStage() || (!who.Plays && !who.Alive()))
                continue;

            Body body;
            body.Guid = guid;
            body.Team = owner->Is.Team == ALLIANCE ? SIDE_LEFT : SIDE_RIGHT;
            body.Filmed = &who;
            ArenaFilm::Step const step = _scene.Film->Where(guid);
            body.At = step.At;
            body.Moves = step.Moves;
            body.Plays = who.Plays;
            body.Alive = who.Alive();
            body.Fights = who.Value(UNIT_FIELD_FLAGS) & UNIT_FLAG_IN_COMBAT;
            body.Victim = who.GuidAt(UNIT_FIELD_TARGET);
            bodies.push_back(std::move(body));
        }
        return bodies;
    }

    // Everybody on the stage now, with the side he is on.
    std::vector<Body> Stage(Battleground* match)
    {
        std::vector<Body> bodies;
        if (_scene.Film)
            return OnFilm();

        if (match)
        {
            for (auto const& [guid, entry] : match->GetPlayers())
                if (Player* player = ObjectAccessor::FindPlayer(guid))
                    if (player->GetMapId() == _scene.MapId && player->GetInstanceId() == _scene.Instance && CanBeSeen(player))
                        bodies.push_back(BodyOf(player, player->GetBGTeam() == ALLIANCE ? SIDE_LEFT : SIDE_RIGHT));
        }
        else if (_scene.What == KIND_DUEL)
        {
            for (ObjectGuid guid : { _scene.First, _scene.Second })
                if (Player* player = ObjectAccessor::FindPlayer(guid))
                    if (player->GetMapId() == _scene.MapId && CanBeSeen(player))
                        bodies.push_back(BodyOf(player, guid == _scene.First ? SIDE_LEFT : SIDE_RIGHT));
        }
        else if (Player* middle = ObjectAccessor::FindPlayer(_scene.First); middle && middle->GetMapId() == _scene.MapId)
        {
            bodies.push_back(BodyOf(middle, SIDE_LEFT));
            for (MapReference const& reference : middle->GetMap()->GetPlayers())
                if (Player* player = reference.GetSource())
                    if (player != middle && player->IsWithinDist2d(_scene.X, _scene.Y, FIGHT_YARDS * 1.5f) && CanBeSeen(player))
                        bodies.push_back(BodyOf(player, middle->IsValidAttackTarget(player) ? SIDE_RIGHT : SIDE_LEFT));

            // The creatures that fight one of them.
            for (size_t i = bodies.size(); i--;)
            {
                Unit* const one = bodies[i].Living;
                for (auto const& [guid, reference] : one->GetCombatManager().GetPvECombatRefs())
                    if (Creature* creature = reference->GetOther(one)->ToCreature())
                        if (!creature->GetCharmerOrOwnerPlayerOrPlayerItself() && creature->IsWithinDist2d(_scene.X, _scene.Y, FIGHT_YARDS * 1.5f)
                            && std::none_of(bodies.begin(), bodies.end(), [creature](Body const& other) { return other.Living == creature; }))
                            bodies.push_back(BodyOf(creature, SIDE_CREATURE));
            }
        }

        // Their animals fight too.
        for (size_t i = bodies.size(); i--;)
            if (Player* player = bodies[i].Living->ToPlayer())
                if (Guardian* pet = player->GetGuardianPet(); pet && pet->IsInWorld() && pet->IsAlive() && pet->GetMap() == bodies[i].Living->GetMap() && pet->IsVisible() && !pet->HasStealthAura()
                    && std::none_of(bodies.begin(), bodies.end(), [pet](Body const& one) { return one.Living == pet; }))
                    bodies.push_back(BodyOf(pet, bodies[i].Team));

        return bodies;
    }

    void Cut(std::vector<std::string>& lines)
    {
        if (!_scene.Id)
            return;

        lines.push_back(Trinity::StringFormat("CUT:{}", _scene.Id));
        _watched = 0;
        _scene = Scene();
    }

    void Clear()
    {
        {
            std::lock_guard<std::mutex> lock(_eventLock);
            _events.clear();
        }
        _watched = _scene.Film ? 0 : Place(_scene.MapId, _scene.Instance);
    }

    // `rolled`: getMSTime() at which the part of it that is shown began.
    void Begin(std::shared_ptr<ArenaFilm> const& film, uint32 replay, uint32 rolled)
    {
        _scene = Scene();
        _scene.Id = _nextId++;
        _scene.What = KIND_ARENA;
        _scene.Film = film;
        _scene.Rolled = rolled;
        _scene.Since = _scene.Calm = getMSTime();
        _scene.MapId = film->MapId();
        _scene.Names[0] = "Gold";
        _scene.Names[1] = "Green";
        if (ArenaFilms::Saved const* saved = ArenaFilms::Find(replay))
            _scene.Title = Clean(saved->Arena) + ", " + Clean(saved->Day);
        Clear();
    }

    void Begin(Candidate const& one)
    {
        _last = Key(one);
        _scene = Scene();
        _scene.Id = _nextId++;
        _scene.What = one.What;
        _scene.Since = getMSTime();
        _scene.Calm = _scene.Since;
        if (one.Match)
        {
            _scene.MapId = one.Match->GetMapId();
            _scene.Instance = one.Match->GetInstanceID();
            _scene.Type = one.Match->GetTypeID();
            _scene.Names[0] = one.What == KIND_ARENA ? "Gold" : "Alliance";
            _scene.Names[1] = one.What == KIND_ARENA ? "Green" : "Horde";
            _scene.Title = Clean(one.Match->GetName());
        }
        else
        {
            _scene.MapId = one.First->GetMapId();
            _scene.Instance = one.First->GetInstanceId();
            _scene.First = one.First->GetGUID();
            _scene.X = one.First->GetPositionX();
            _scene.Y = one.First->GetPositionY();
            std::string const where = Clean(ZoneName(one.First->GetZoneId()));
            if (one.What == KIND_DUEL)
            {
                _scene.Second = one.Second->GetGUID();
                _scene.Names[0] = Clean(one.First->GetName());
                _scene.Names[1] = Clean(one.Second->GetName());
                _scene.Title = (one.First->duel && one.First->duel->Mokgora ? "Mok'gora in " : "Duel in ") + where;
            }
            else
            {
                Unit* other = Opponent(one.First);
                _scene.Title = (other && other->GetTypeId() == TYPEID_UNIT ? Clean(other->GetName()) : std::string("Fight")) + " in " + where;
            }
        }

        Clear();
    }

    // His number while he is in the picture, or -1.
    int32 Seen(ObjectGuid guid)
    {
        auto const number = _scene.Numbers.find(guid);
        return number != _scene.Numbers.end() && _scene.Actors[number->second].Seen ? int32(number->second) : -1;
    }

    void Tell(std::vector<std::string>& lines, std::string& deeds)
    {
        for (size_t from = 0; from < deeds.size();)
        {
            size_t end = deeds.size();
            if (end - from > LINE_BYTES)
                end = deeds.rfind(';', from + LINE_BYTES) + 1;

            lines.push_back(Trinity::StringFormat("DO:{}:{}", _scene.Id, std::string_view(deeds).substr(from, end - from)));
            from = end;
        }
        deeds.clear();
    }

    std::string NameOf(ObjectGuid guid)
    {
        auto const number = _scene.Numbers.find(guid);
        return number != _scene.Numbers.end() ? _scene.Actors[number->second].Name : std::string();
    }

    void Say(std::vector<std::string>& lines, std::string const& text)
    {
        lines.push_back(Trinity::StringFormat("SAY:{}:{}", _scene.Id, text));
    }

    void Happened(std::vector<std::string>& lines)
    {
        std::vector<Event> events;
        {
            std::lock_guard<std::mutex> lock(_eventLock);
            events.swap(_events);
        }
        if (_scene.Film)
        {
            events.clear();
            for (ArenaFilm::Event const& one : _scene.Film->TakeEvents())
                events.push_back({ one.Type == ArenaFilm::Event::KILL ? Event::KILL : one.Type == ArenaFilm::Event::SWING ? Event::SWING : Event::SPELL,
                    one.First, one.Second, one.Spell, one.Left });
        }

        std::string deeds;
        for (Event const& event : events)
        {
            if (event.Type == Event::SPELL)
            {
                if (int32 const caster = Seen(event.First); caster >= 0)
                {
                    deeds += Trinity::StringFormat("g,{},{},{};", caster, event.Spell, Seen(event.Second));
                    if (!_scene.Actors[caster].Channels)
                        _scene.Actors[caster].Casts = 0;
                }
                continue;
            }

            if (event.Type == Event::SWING)
            {
                if (int32 const attacker = Seen(event.First); attacker >= 0)
                    deeds += Trinity::StringFormat("s,{},{},{};", attacker, Seen(event.Second), event.Left ? 1 : 0);
                continue;
            }

            if (event.Type == Event::DUEL)
            {
                if (_scene.What == KIND_DUEL && !_scene.Over && (event.First == _scene.First || event.First == _scene.Second)
                    && (event.Second == _scene.First || event.Second == _scene.Second))
                {
                    _scene.Over = std::max<uint32>(getMSTime(), 1);
                    if (std::string const winner = NameOf(event.First); !winner.empty())
                        Say(lines, winner + " wins!");
                }
                continue;
            }

            auto const killer = _scene.Numbers.find(event.First);
            auto const dead = _scene.Numbers.find(event.Second);
            if (killer != _scene.Numbers.end() && dead != _scene.Numbers.end() && killer != dead)
                lines.push_back(Trinity::StringFormat("KILL:{}:{}:{}", _scene.Id, uint32(killer->second), uint32(dead->second)));
        }

        Tell(lines, deeds);
    }

    void Count(std::vector<std::string>& lines, Battleground* match)
    {
        uint32 score[2] = { };
        if (_scene.Film)
        {
            for (auto const& [guid, who] : _scene.Film->Everybody())
                if (who.Plays && who.OnStage() && who.Alive())
                    ++score[who.Is.Team == ALLIANCE ? 0 : 1];
        }
        else
            for (uint8 side = 0; side < 2; ++side)
                score[side] = match->isArena() ? match->GetAlivePlayersCountByTeam(side ? HORDE : ALLIANCE) : match->GetTeamScore(side);

        if (_scene.Scored && score[0] == _scene.Score[0] && score[1] == _scene.Score[1])
            return;

        // Only where a point is a flag.
        if (_scene.Scored && (_scene.MapId == 489 || _scene.MapId == 726))
            for (uint8 side = 0; side < 2; ++side)
                if (score[side] == _scene.Score[side] + 1)
                    Say(lines, _scene.Names[side] + " captures the flag!");

        _scene.Scored = true;
        _scene.Score[0] = score[0];
        _scene.Score[1] = score[1];
        lines.push_back(ScoreLine());
    }

    std::string ShapeDeed(size_t number)
    {
        Actor const& actor = _scene.Actors[number];
        return Trinity::StringFormat("t,{},{},{},{};", number, actor.Display, actor.Mount, actor.Percent);
    }

    bool InView(Body const& star, Position const& from, Position const& to)
    {
        if (star.Filmed)
            return _scene.Film->InView(from, to);

        return star.Living->GetMap()->isInLineOfSight(from.GetPositionX(), from.GetPositionY(), from.GetPositionZ(), to.GetPositionX(), to.GetPositionY(), to.GetPositionZ(),
            star.Living->GetPhaseMask(), LINEOFSIGHT_ALL_CHECKS, VMAP::ModelIgnoreFlags::Nothing);
    }

    // Not under the ground.
    void Lift(Body const& star, Position& spot, float above)
    {
        float const z = spot.GetPositionZ() + above;
        float const ground = star.Filmed ? _scene.Film->Height(spot.GetPositionX(), spot.GetPositionY(), z)
            : star.Living->GetMap()->GetHeight(star.Living->GetPhaseMask(), spot.GetPositionX(), spot.GetPositionY(), z);
        if (ground > INVALID_HEIGHT && spot.GetPositionZ() < ground + 1.5f)
            spot.m_positionZ = ground + 1.5f;
    }

    // The one most is going on around. Who is there already stays a while, or the picture would never come to rest.
    Body const* Star(std::vector<Body> const& bodies)
    {
        uint32 const now = getMSTime();
        Body const* old = nullptr;
        for (Body const& one : bodies)
            if (one.Guid == _scene.Star)
                old = &one;

        if (old && old->Alive && now - _scene.StarSince < STAR_MS)
            return old;

        if (_scene.What == KIND_DUEL || (_scene.What == KIND_FIGHT && !_scene.Here))
            for (Body const& one : bodies)
                if (one.Guid == _scene.First)
                    return &one;

        Body const* best = nullptr;
        float most = -1.0f;
        for (Body const& one : bodies)
        {
            if (!one.Alive || !one.Plays)
                continue;

            float worth = one.Flag ? 3.0f : 0.0f;
            bool enemies = false;
            for (Body const& other : bodies)
                if (other.Alive && other.Fights && other.At.GetExactDist(one.At) < CLUSTER_YARDS)
                {
                    worth += 1.0f;
                    enemies |= one.Team != other.Team;
                }

            if (enemies)
                worth *= 2.0f;
            if (&one == old)
                worth = worth * 1.5f + 0.5f;
            if (worth > most)
            {
                most = worth;
                best = &one;
            }
        }

        // Nobody is alive: then who was there.
        if (!best)
            best = old ? old : bodies.empty() ? nullptr : &bodies.front();
        return best;
    }

    // Between those who fight around the star.
    Position Middle(Body const& star, std::vector<Body> const& bodies)
    {
        float x = star.At.GetPositionX() * 2.0f;
        float y = star.At.GetPositionY() * 2.0f;
        float z = star.At.GetPositionZ() * 2.0f;
        float all = 2.0f;
        for (Body const& one : bodies)
            if (one.Guid != star.Guid && (one.Fights || _scene.What == KIND_DUEL) && one.At.GetExactDist(star.At) < CLUSTER_YARDS * (_scene.What == KIND_DUEL ? 2.0f : 1.0f))
            {
                // The opponent counts as much as he does.
                float const weight = _scene.What == KIND_DUEL || star.Victim == one.Guid ? 2.0f : 0.5f;
                x += one.At.GetPositionX() * weight;
                y += one.At.GetPositionY() * weight;
                z += one.At.GetPositionZ() * weight;
                all += weight;
            }

        return Position(x / all, y / all, z / all + 1.3f);
    }

    // A place from which the middle and most of those around it can be seen.
    void PlaceCamera(Body const& star, std::vector<Body> const& bodies)
    {
        Position const& focus = _scene.Focus;
        float spread = 4.0f;
        float axis = star.At.GetOrientation();
        std::vector<Position> others;
        for (Body const& one : bodies)
            if (one.Guid != star.Guid && one.Alive && one.At.GetExactDist(star.At) < CLUSTER_YARDS && others.size() < 5)
            {
                others.emplace_back(one.At.GetPositionX(), one.At.GetPositionY(), one.At.GetPositionZ() + 1.5f);
                spread = std::max(spread, one.At.GetExactDist(star.At));
                if (star.Victim == one.Guid || _scene.What == KIND_DUEL)
                    axis = star.At.GetAbsoluteAngle(&one.At);
            }

        float const wanted = std::clamp(7.0f + spread * 0.55f, 9.0f, 17.0f);
        // From the side, where two who fight do not hide each other; a little ahead or behind it looks less stiff.
        float const turn = frand(-0.5f, 0.5f);
        float const first = urand(0, 1) ? float(M_PI_2) : -float(M_PI_2);
        float best = -1.0f;
        for (float const part : { 1.0f, 0.65f, 1.4f })
        {
            for (float const high : { 0.35f, 0.7f })
            {
                for (float const angle : { first, -first, first + 0.8f, first - 0.8f, -first + 0.8f, -first - 0.8f, 0.0f, float(M_PI) })
                {
                    float const away = wanted * part;
                    float const towards = axis + angle + turn;
                    Position spot(focus.GetPositionX() + std::cos(towards) * away, focus.GetPositionY() + std::sin(towards) * away, focus.GetPositionZ() + away * high);
                    Lift(star, spot, 2.0f);
                    if (!InView(star, spot, focus))
                        continue;

                    float seen = 1.0f;
                    for (Position const& other : others)
                        seen += InView(star, spot, other) ? 1.0f / others.size() : 0.0f;
                    if (seen > best + 0.05f)
                    {
                        best = seen;
                        _scene.Camera = spot;
                        _scene.Away = away;
                        _scene.High = spot.GetPositionZ() - focus.GetPositionZ();
                    }
                    if (best > 1.8f || (others.empty() && best > 0.0f))
                        break;
                }
                if (best > 1.8f || (others.empty() && best > 0.0f))
                    break;
            }
            if (best > 1.8f || (others.empty() && best > 0.0f))
                break;
        }

        // Between walls on all sides: right over the shoulder.
        if (best < 0.0f)
        {
            _scene.Camera = Position(focus.GetPositionX() - std::cos(star.At.GetOrientation()) * 3.0f, focus.GetPositionY() - std::sin(star.At.GetOrientation()) * 3.0f,
                focus.GetPositionZ() + 1.2f);
            _scene.Away = 3.0f;
            _scene.High = 1.2f;
        }

        ++_scene.Shot;
        _scene.ShotSince = getMSTime();
        _scene.Blind = 0;
    }

    // It is drawn along as if on a rope, and never quite stands still when they do not.
    void FollowCamera(Body const& star)
    {
        float const dx = _scene.Camera.GetPositionX() - _scene.Focus.GetPositionX();
        float const dy = _scene.Camera.GetPositionY() - _scene.Focus.GetPositionY();
        float const away = std::max(0.1f, std::hypot(dx, dy));
        float const wanted = std::clamp(away, _scene.Away * 0.75f, _scene.Away * 1.25f);
        if (wanted == away && std::fabs(_scene.Camera.GetPositionZ() - _scene.Focus.GetPositionZ() - _scene.High) < 2.0f)
            return;

        Position spot(_scene.Focus.GetPositionX() + dx * wanted / away, _scene.Focus.GetPositionY() + dy * wanted / away, 0.0f);
        float const height = _scene.Focus.GetPositionZ() + _scene.High;
        spot.m_positionZ = _scene.Camera.GetPositionZ() + (height - _scene.Camera.GetPositionZ()) * 0.2f;
        Lift(star, spot, 3.0f);
        _scene.Camera = spot;
    }

    Act ActOf(Unit const* unit)
    {
        Act act;
        act.Display = unit->GetTypeId() == TYPEID_PLAYER && unit->GetDisplayId() != unit->GetNativeDisplayId() ? unit->GetDisplayId() : 0;
        act.Mount = unit->GetMountDisplayId();
        act.Percent = uint32(std::clamp(std::lround(unit->GetObjectScale() * 100.0f), 10l, 1000l));

        Spell const* spell = unit->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
        act.Channels = spell != nullptr;
        if (!spell)
            spell = unit->GetCurrentSpell(CURRENT_GENERIC_SPELL);
        if (spell && ((!act.Channels && (spell->getState() != SPELL_STATE_PREPARING || spell->GetCastTime() <= 0)) || (act.Channels && spell->getState() != SPELL_STATE_CASTING)))
            spell = nullptr;
        if (spell)
        {
            act.Casts = spell->GetSpellInfo()->Id;
            act.Ends = getMSTime() + uint32(std::max(0, spell->GetRemainingCastTime()));
            act.Target = spell->m_targets.GetUnitTargetGUID();
        }

        for (auto const& [slot, application] : unit->GetVisibleAuras())
        {
            Aura const* aura = application->GetBase();
            act.Auras.push_back({ aura->GetId(), uint32(std::max(0, aura->GetMaxDuration())), uint32(std::max(0, aura->GetDuration())) });
        }
        return act;
    }

    Act ActOf(ArenaFilm::Somebody const& who)
    {
        Act act;
        act.Display = who.Plays && who.Value(UNIT_FIELD_DISPLAYID) != who.Value(UNIT_FIELD_NATIVEDISPLAYID) ? who.Value(UNIT_FIELD_DISPLAYID) : 0;
        act.Mount = who.Value(UNIT_FIELD_MOUNTDISPLAYID);
        act.Percent = uint32(std::clamp(std::lround(who.Scale() * 100.0f), 10l, 1000l));
        uint32 const now = _scene.Film->Now();
        // Not every end of one is on the film.
        if (who.Casts.Spell && who.Casts.Ends + 300 > now)
        {
            act.Casts = who.Casts.Spell;
            act.Channels = who.Casts.Channels;
            act.Ends = getMSTime() + (who.Casts.Ends > now ? who.Casts.Ends - now : 0);
            act.Target = who.Casts.Target;
        }
        for (auto const& [slot, aura] : who.Auras)
            if (!aura.Longest || aura.Ends > now)
                act.Auras.push_back({ aura.Spell, aura.Longest, aura.Longest ? aura.Ends - now : 0 });
        return act;
    }

    // What he does, from one look to the next: the realm's own map threads need not tell it.
    void Watch(std::string& deeds, std::vector<std::string>& lines, size_t number, Body const& body, uint32 passed)
    {
        Actor& actor = _scene.Actors[number];
        uint32 const now = getMSTime();
        bool const fresh = !actor.Seen;
        actor.Seen = true;
        // On a film he may be on the other side in the next round, and somebody else in his next life.
        bool const other = body.Filmed && body.Plays && (actor.Team != body.Team || actor.Class != body.Filmed->Is.Class || actor.Name != Clean(body.Filmed->Is.Name));
        if (other)
        {
            actor.Team = body.Team;
            actor.Class = body.Filmed->Is.Class;
            actor.Name = Clean(body.Filmed->Is.Name);
        }
        if (fresh || other || now - actor.Looked > LOOKS_MS)
        {
            actor.Looked = now;
            std::string looks = body.Filmed ? LooksOf(actor, *body.Filmed) : LooksOf(actor, body.Living);
            if (looks != actor.Looks)
            {
                actor.Looks = std::move(looks);
                lines.push_back(LookLine(number));
            }
        }

        Act const act = body.Filmed ? ActOf(*body.Filmed) : ActOf(body.Living);
        if (act.Display != actor.Display || act.Mount != actor.Mount || act.Percent != actor.Percent)
        {
            actor.Display = act.Display;
            actor.Mount = act.Mount;
            actor.Percent = act.Percent;
            deeds += ShapeDeed(number);
        }

        if (act.Casts && (act.Casts != actor.Casts || act.Channels != actor.Channels || act.Ends > actor.CastEnds + 1000))
        {
            deeds += Trinity::StringFormat("{},{},{},{},{};", act.Channels ? 'h' : 'c', number, act.Casts, act.Ends - now, Seen(act.Target));
            actor.Casts = act.Casts;
            actor.Channels = act.Channels;
        }
        else if (!act.Casts && actor.Casts)
        {
            // Of a player's spell that went off a line comes of its own, and of everybody's on a film; of a creature's only the
            // time tells.
            if (!actor.Channels && body.Living && !body.Plays && int32(now - actor.CastEnds) > -200)
                deeds += Trinity::StringFormat("g,{},{},{};", number, actor.Casts, body.Victim ? Seen(body.Victim) : -1);
            else
                deeds += Trinity::StringFormat("x,{};", number);
            actor.Casts = 0;
            actor.Channels = false;
        }
        actor.CastEnds = act.Ends;

        for (uint8 hand = 0; hand < 2 && body.Living; ++hand)
        {
            Unit const* unit = body.Living;
            uint32 const left = unit->getAttackTimer(hand ? OFF_ATTACK : BASE_ATTACK);
            // The time until the next swing has grown: there was one.
            if (!fresh && left > actor.Swing[hand] + 100 && left + passed + 400 > unit->GetAttackTime(hand ? OFF_ATTACK : BASE_ATTACK) && unit->GetVictim()
                && unit->HasUnitState(UNIT_STATE_MELEE_ATTACKING) && (!hand || unit->haveOffhandWeapon()) && unit->IsWithinMeleeRange(unit->GetVictim()))
                deeds += Trinity::StringFormat("s,{},{},{};", number, Seen(unit->GetVictim()->GetGUID()), uint32(hand));
            actor.Swing[hand] = left;
        }

        std::vector<uint32> auras;
        for (Act::Aura const& aura : act.Auras)
        {
            bool const lasts = !aura.Longest || aura.Longest > uint32(LONGEST_AURA_MS);
            if (auras.size() >= 24 || (lasts && !Endless(aura.Spell)))
                continue;

            if (std::find(auras.begin(), auras.end(), aura.Spell) != auras.end())
                continue;

            auras.push_back(aura.Spell);
            if (std::find(actor.Auras.begin(), actor.Auras.end(), aura.Spell) == actor.Auras.end())
                deeds += Trinity::StringFormat("a,{},{},{};", number, aura.Spell, lasts ? 0 : aura.Left);
        }
        for (uint32 id : actor.Auras)
            if (std::find(auras.begin(), auras.end(), id) == auras.end())
                deeds += Trinity::StringFormat("z,{},{};", number, id);
        actor.Auras = std::move(auras);
    }

    Doing DoingOf(Body const& body)
    {
        if (body.Filmed)
            return body.Filmed->Value(UNIT_FIELD_FLAGS) & UNIT_FLAG_STUNNED ? DOING_STUNNED : body.Filmed->Byte(UNIT_FIELD_BYTES_1, 0) == UNIT_STAND_STATE_SIT ? DOING_SIT
                : body.Moves & MOVEMENTFLAG_SWIMMING ? DOING_SWIM : body.Moves & MOVEMENTFLAG_FALLING ? DOING_FALL : DOING_NOTHING;

        Unit const* unit = body.Living;
        return unit->HasUnitState(UNIT_STATE_STUNNED) ? DOING_STUNNED : unit->IsSitState() ? DOING_SIT : unit->HasUnitMovementFlag(MOVEMENTFLAG_SWIMMING) ? DOING_SWIM
            : unit->HasUnitMovementFlag(MOVEMENTFLAG_FALLING) ? DOING_FALL : DOING_NOTHING;
    }

    // From 0 for the dead to 1.
    float HealthOf(Body const& body)
    {
        if (!body.Alive)
            return 0.0f;
        if (body.Living)
            return body.Living->HasAuraType(SPELL_AURA_FEIGN_DEATH) ? 0.0f : body.Living->GetHealthPct() / 100.0f;

        return body.Filmed->Value(UNIT_FIELD_FLAGS_2) & UNIT_FLAG2_FEIGN_DEATH ? 0.0f
            : std::min(1.0f, float(body.Filmed->Value(UNIT_FIELD_HEALTH)) / std::max<uint32>(body.Filmed->Value(UNIT_FIELD_MAXHEALTH), 1));
    }

    void PutPlace(std::string& moves, float value, float middle)
    {
        uint32 const steps = uint32(std::clamp<int32>(int32(std::lround((value - middle + REACH) / STEP)), 0, BASE * BASE - 1));
        moves += Digit(steps / BASE);
        moves += Digit(steps % BASE);
    }

    // Who stands where. False: there is nothing to see any more.
    bool Move(std::vector<std::string>& lines, Battleground* match)
    {
        uint32 const now = getMSTime();
        uint32 const passed = _scene.Moved ? now - _scene.Moved : 0;
        _scene.Moved = now;
        std::vector<Body> bodies = Stage(match);
        if (std::any_of(bodies.begin(), bodies.end(), [](Body const& one) { return one.Fights && one.Alive; }))
            _scene.Calm = now;

        Body const* const found = Star(bodies);
        if (!found)
            return false;

        Body const star = *found;
        if (star.Guid != _scene.Star)
        {
            _scene.Star = star.Guid;
            _scene.StarSince = now;
        }

        Position const middle = Middle(star, bodies);
        // Somebody near the old one is still in the picture: the camera only turns to him.
        bool const jump = !_scene.Shot || _scene.Focus.GetExactDist(middle) > 25.0f;
        if (jump)
            _scene.Focus = middle;
        else
            _scene.Focus = Position(_scene.Focus.GetPositionX() + (middle.GetPositionX() - _scene.Focus.GetPositionX()) * 0.35f,
                _scene.Focus.GetPositionY() + (middle.GetPositionY() - _scene.Focus.GetPositionY()) * 0.35f,
                _scene.Focus.GetPositionZ() + (middle.GetPositionZ() - _scene.Focus.GetPositionZ()) * 0.35f);

        if (jump)
            PlaceCamera(star, bodies);
        else
        {
            FollowCamera(star);
            if (InView(star, _scene.Camera, _scene.Focus))
                _scene.Blind = 0;
            else if (!_scene.Blind)
                _scene.Blind = std::max<uint32>(now, 1);
            if (_scene.Blind && now - _scene.Blind > BLIND_MS && now - _scene.ShotSince > 2 * IN_MILLISECONDS)
                PlaceCamera(star, bodies);
        }

        // The nearest, so that nobody in the middle is missing when it is crowded.
        std::erase_if(bodies, [](Body const& one) { return one.At.GetExactDist(_scene.Focus) > SEEN_YARDS; });
        std::sort(bodies.begin(), bodies.end(), [](Body const& a, Body const& b) { return a.At.GetExactDistSq(_scene.Focus) < b.At.GetExactDistSq(_scene.Focus); });
        if (bodies.size() > MAX_SEEN)
            bodies.resize(MAX_SEEN);

        std::vector<std::pair<size_t, Body const*>> seen;
        for (Body const& body : bodies)
        {
            auto const [number, fresh] = _scene.Numbers.try_emplace(body.Guid, uint16(_scene.Actors.size()));
            if (fresh)
            {
                if (_scene.Actors.size() >= MAX_ACTORS)
                {
                    _scene.Numbers.erase(number);
                    continue;
                }
                Actor actor;
                actor.Guid = body.Guid;
                actor.Team = body.Team;
                if (body.Living)
                {
                    actor.Class = uint8(body.Plays ? body.Living->GetClass() : 0);
                    actor.Name = Clean(body.Living->GetName());
                }
                else if (body.Plays)
                {
                    actor.Class = body.Filmed->Is.Class;
                    actor.Name = Clean(body.Filmed->Is.Name);
                }
                else if (CreatureTemplate const* animal = sObjectMgr->GetCreatureTemplate(body.Filmed->Value(OBJECT_FIELD_ENTRY)))
                    actor.Name = Clean(animal->Name);
                _scene.Actors.push_back(std::move(actor));
            }
            seen.emplace_back(number->second, &body);
        }

        // Who left the picture is told anew when he comes back.
        for (size_t i = 0; i < _scene.Actors.size(); ++i)
            if (_scene.Actors[i].Seen && std::none_of(seen.begin(), seen.end(), [i](auto const& one) { return one.first == i; }))
            {
                Actor& actor = _scene.Actors[i];
                actor.Seen = false;
                actor.Looks.clear();
                actor.Auras.clear();
                actor.Casts = 0;
                actor.Display = actor.Mount = 0;
                actor.Percent = 100;
            }

        std::string moves;
        std::string deeds;
        for (auto const& [number, body] : seen)
        {
            Watch(deeds, lines, number, *body, passed);
            float const health = HealthOf(*body);
            uint32 how = health > 0.0f ? std::clamp<uint32>(uint32(std::ceil(health * 20.0f)), 1, 20) : 0;
            if (match && body->Flag)
                how += 21;
            if (body->Fights)
                how += 42;

            moves += Digit(number / BASE);
            moves += Digit(number % BASE);
            PutPlace(moves, body->At.GetPositionX(), _scene.Focus.GetPositionX());
            PutPlace(moves, body->At.GetPositionY(), _scene.Focus.GetPositionY());
            PutPlace(moves, body->At.GetPositionZ(), _scene.Focus.GetPositionZ());
            moves += Digit(uint32(Position::NormalizeOrientation(body->At.GetOrientation()) / (2.0f * float(M_PI)) * BASE));
            moves += Digit(how);
            moves += Digit(DoingOf(*body));
        }

        lines.push_back(Trinity::StringFormat("MOVE:{}:{}:{:.2f} {:.2f} {:.2f}:{:.2f} {:.2f} {:.2f}:{}", _scene.Id, _scene.Shot, _scene.Camera.GetPositionX(),
            _scene.Camera.GetPositionY(), _scene.Camera.GetPositionZ(), _scene.Focus.GetPositionX(), _scene.Focus.GetPositionY(), _scene.Focus.GetPositionZ(), moves));
        Tell(lines, deeds);
        return true;
    }
}

namespace
{
    uint32 Setting(char const* key, int32 fallback, int32 highest)
    {
        return uint32(std::clamp(sConfigMgr->GetIntDefault(key, fallback, true), 0, highest));
    }

    void Opening(std::vector<std::string>& lines)
    {
        lines.push_back(ShowLine());
        if (_scene.Film)
            lines.push_back(Trinity::StringFormat("REPLAY:{}", _scene.Id));
    }

    // False when it is over.
    bool Roll(std::vector<std::string>& lines)
    {
        ArenaFilm& film = *_scene.Film;
        uint32 const at = film.Begins() + (getMSTime() - _scene.Rolled);
        film.Run(at);
        Move(lines, nullptr);
        Happened(lines);
        Count(lines, nullptr);
        if (at >= film.Length() && !_scene.Over)
        {
            _scene.Over = std::max<uint32>(getMSTime(), 1);
            if (std::string const winners = film.Winners(); !winners.empty())
                Say(lines, winners);
        }
        return at < film.Length() + ArenaFilm::LAST_LOOK_MS;
    }

    // The next replay that comes on by itself is fetched while something else is on. Each has its turn before one comes again.
    void Stock()
    {
        _shelf.Update();
        if (_shelf.Busy() || _shelf.Film())
            return;

        uint32 const seconds = std::max<uint32>(Setting("Centurion.ArenaScreen.Replay.AutoLength", 120, 3600), 10);
        if (_asked && _shelf.Replay() == _asked && _shelf.Failed())
            _asked = 0;
        if (_asked)
        {
            _shelf.Ask(_asked, seconds);
            return;
        }

        if (!Setting("Centurion.ArenaScreen.Replay.Percent", 30, 100))
            return;

        std::vector<uint32> fresh;
        for (ArenaFilms::Saved const& saved : ArenaFilms::List())
            if (std::find(_shown.begin(), _shown.end(), saved.Id) == _shown.end())
                fresh.push_back(saved.Id);
        if (fresh.empty())
            _shown.clear();
        else if (uint32 const replay = fresh[urand(0, fresh.size() - 1)]; replay != _shelf.Replay())
            _shelf.Ask(replay, seconds);
        else
            _shown.push_back(replay);       // it could not be read
    }

    void FromTheShelf(std::vector<std::string>& lines)
    {
        _shown.push_back(_shelf.Replay());
        _asked = 0;
        _last = 0;
        Begin(_shelf.Film(), _shelf.Replay(), getMSTime());
        _shelf.Drop();
        Opening(lines);
        Roll(lines);
    }

    // Somebody's gold is in it: it is on when its time has come, whatever else there is.
    void ShowPaid(std::vector<std::string>& lines)
    {
        _booth.Update();
        _booth.Ask(_paid.Replay, _paid.Seconds);
        if (_scene.Id && (!_scene.Film || _scene.Film != _booth.Film()))
            Cut(lines);
        if (!_booth.Film() || _booth.Replay() != _paid.Replay || int32(getMSTime() - _paid.Starts) < 0)
            return;

        if (!_scene.Id)
        {
            Begin(_booth.Film(), _paid.Replay, _paid.Starts);
            Opening(lines);
        }
        // Over, it stays until the next one's time has come.
        Roll(lines);
    }
}

void ArenaLive::Play(Paid const& paid)
{
    // The same one twice in a row begins anew too.
    if (paid.Replay != _paid.Replay || paid.Starts != _paid.Starts)
        _booth.Drop();
    _paid = paid;
}

bool ArenaLive::Unplayable()
{
    return _paid.Replay && _booth.Replay() == _paid.Replay && _booth.Failed();
}

std::vector<std::string> ArenaLive::Look(bool wanted, uint32 screenMap, Position const& screen, float screenSeenFrom)
{
    std::vector<std::string> lines;
    if (!wanted)
    {
        Cut(lines);
        // So that one nobody can show is known, and the next one is there when somebody comes.
        if (_paid.Replay)
        {
            _booth.Update();
            _booth.Ask(_paid.Replay, _paid.Seconds);
        }
        return lines;
    }

    if (_paid.Replay)
    {
        ShowPaid(lines);
        return lines;
    }

    Stock();
    uint32 const now = getMSTime();
    bool replay = _asked && _shelf.Film() && _shelf.Replay() == _asked;
    std::vector<Candidate> below;
    if (_wanted.IsEmpty() && !(_scene.Id && (_scene.Here || _scene.Wished)) && now - _below >= BELOW_MS)
    {
        _below = now;
        below = Below();
    }
    if (!below.empty())
    {
        _skip = false;
        _searched = 0;
        Cut(lines);
        Begin(below.front());
        _scene.Here = true;
        _scene.Title = "Gurubashi Arena";
        Opening(lines);
        Move(lines, nullptr);
        return lines;
    }

    if (_scene.Id)
    {
        bool gone = _skip || replay;
        if (_scene.Film)
        {
            // Of one that was paid for nothing is left when it is out of the queue.
            gone = gone || !Roll(lines);
            if (!gone)
                return lines;
        }

        Battleground* match = _scene.What <= KIND_ARENA && !_scene.Film ? Match() : nullptr;
        gone = gone || (_scene.What <= KIND_ARENA && !match);
        if (!gone)
        {
            gone = !Move(lines, match) && !match;
            Happened(lines);
        }

        if (!gone && match)
        {
            Count(lines, match);
            if (match->GetStatus() != STATUS_IN_PROGRESS && !_scene.Over)
            {
                _scene.Over = std::max<uint32>(now, 1);
                PvPTeamId const winner = match->GetWinner();
                Say(lines, winner == PVP_TEAM_ALLIANCE ? _scene.Names[0] + " wins!" : winner == PVP_TEAM_HORDE ? _scene.Names[1] + " wins!" : std::string("It's a draw!"));
            }
        }

        if (!gone && !_scene.Over)
        {
            // A duel that was broken off has no winner.
            if (_scene.What == KIND_DUEL)
            {
                Player* first = ObjectAccessor::FindPlayer(_scene.First);
                gone = !first || !first->duel;
            }
            else if (_scene.What == KIND_FIGHT)
                gone = _scene.Wished ? now - _scene.Since > SCENE_MS : now - _scene.Calm > CALM_MS;
        }

        if (_scene.Over && now - _scene.Over > LAST_LOOK_MS)
            gone = true;

        if (!gone && (_scene.Over || _scene.Here || _scene.What == KIND_DUEL || now - _scene.Since < (_scene.What == KIND_FIGHT && !_scene.Wished ? FIGHT_MS : SCENE_MS)))
            return lines;

        if (!gone)
        {
            replay = _shelf.Film() && urand(1, 100) <= Setting("Centurion.ArenaScreen.Replay.Percent", 30, 100);
            // Long enough, but better than nothing.
            std::vector<Candidate> const next = Search(screenMap, screen, screenSeenFrom);
            if (!replay && (next.empty() || Key(next.front()) == _last))
            {
                _scene.Since = now;
                return lines;
            }
        }
        else if (!_scene.Film && !_skip)
            replay = replay || (_shelf.Film() && urand(1, 100) <= Setting("Centurion.ArenaScreen.Replay.Percent", 30, 100));

        _skip = false;
        _searched = 0;
        Cut(lines);
    }

    _skip = false;
    bool const wished = !_wanted.IsEmpty();
    if (replay && !wished)
    {
        FromTheShelf(lines);
        return lines;
    }

    if (!wished && _searched && now - _searched < SEARCH_MS)
        return lines;

    _searched = std::max<uint32>(now, 1);
    std::vector<Candidate> const next = wished ? Wish() : Search(screenMap, screen, screenSeenFrom);
    if (next.empty())
    {
        // Nobody fights anywhere.
        if (!wished && _shelf.Film())
            FromTheShelf(lines);
        return lines;
    }

    Begin(next.front());
    if (wished)
    {
        _scene.Wished = true;
        _scene.Star = next.front().First->GetGUID();
        _scene.StarSince = now;
        if (next.front().What == KIND_FIGHT)
            _scene.Title = Clean(next.front().First->GetName()) + " in " + Clean(ZoneName(next.front().First->GetZoneId()));
    }
    Opening(lines);
    Move(lines, next.front().Match);
    if (next.front().Match)
        Count(lines, next.front().Match);

    return lines;
}

std::vector<std::string> ArenaLive::Everything()
{
    std::vector<std::string> lines;
    if (!_scene.Id)
        return lines;

    Opening(lines);
    std::string deeds;
    for (size_t i = 0; i < _scene.Actors.size(); ++i)
    {
        Actor const& actor = _scene.Actors[i];
        if (!actor.Seen)
            continue;

        lines.push_back(LookLine(i));
        if (actor.Display || actor.Mount || actor.Percent != 100)
            deeds += ShapeDeed(i);
        for (uint32 spell : actor.Auras)
            deeds += Trinity::StringFormat("a,{},{},{};", i, spell, Endless(spell) ? 0 : LONGEST_AURA_MS / 4);
    }
    Tell(lines, deeds);
    if (_scene.Scored)
        lines.push_back(ScoreLine());

    return lines;
}

void ArenaLive::Next()
{
    _skip = true;
}

bool ArenaLive::Show(Player const* player)
{
    if (!CanBeSeen(player))
        return false;

    _wanted = player->GetGUID();
    _skip = true;
    return true;
}

bool ArenaLive::ShowReplay(uint32 replay)
{
    if (!ArenaFilms::Find(replay))
        return false;

    _asked = replay;
    if (_shelf.Replay() != replay)
        _shelf.Drop();
    return true;
}

std::string ArenaLive::Title()
{
    return _scene.Film ? "Replay: " + _scene.Title : _scene.Title;
}

class custom_arena_live_player : public PlayerScript
{
public:
    custom_arena_live_player() : PlayerScript("custom_arena_live_player") { }

    void OnPVPKill(Player* killer, Player* killed) override
    {
        Note(killed, { Event::KILL, killer->GetGUID(), killed->GetGUID() });
    }

    void OnSpellCast(Player* player, Spell* spell, bool /*skipCheck*/) override
    {
        if (_watched.load(std::memory_order_relaxed) != Place(player->GetMapId(), player->GetInstanceId()))
            return;

        // What a spell sets off is no gesture of its own, except for the shots that follow each other.
        if (spell->IsTriggered() && !spell->GetSpellInfo()->IsAutoRepeatRangedSpell())
            return;

        Note(player, { Event::SPELL, player->GetGUID(), spell->m_targets.GetUnitTargetGUID(), spell->GetSpellInfo()->Id });
    }

    void OnDuelEnd(Player* winner, Player* loser, DuelCompleteType type) override
    {
        if (type != DUEL_INTERRUPTED)
            Note(winner, { Event::DUEL, winner->GetGUID(), loser->GetGUID() });
    }

private:
    // On the thread of their map.
    static void Note(Player* where, Event const& event)
    {
        if (_watched.load(std::memory_order_relaxed) != Place(where->GetMapId(), where->GetInstanceId()))
            return;

        std::lock_guard<std::mutex> lock(_eventLock);
        if (_events.size() < 200)
            _events.push_back(event);
    }
};

bool ArenaLive::Draw(Player* star, Unit* foe, Position const& from, Still& still)
{
    if (!star || !foe || !star->IsInWorld() || !star->IsInMap(foe) || !CanBeSeen(star))
        return false;

    // They two, what fights for either, and whoever else is at it with the one it is a picture of.
    std::vector<Unit*> cast{ star, foe };
    auto const add = [&cast, star](Unit* one)
    {
        if (one && cast.size() < 6 && one->IsInMap(star) && one->IsAlive() && one->IsWithinDist(star, 14.0f) && std::find(cast.begin(), cast.end(), one) == cast.end()
            && (one->GetTypeId() == TYPEID_PLAYER ? CanBeSeen(one->ToPlayer()) : one->IsVisible() && !one->IsTotem()))
            cast.push_back(one);
    };
    add(star->GetPet());
    for (auto const& [guid, reference] : star->GetCombatManager().GetPvPCombatRefs())
        add(reference->GetOther(star));
    for (auto const& [guid, reference] : star->GetCombatManager().GetPvECombatRefs())
        add(reference->GetOther(star));

    std::vector<Position> at;
    for (Unit const* one : cast)
        at.push_back(PlaceOf(one));
    Position const focus((at[0].GetPositionX() + at[1].GetPositionX()) / 2, (at[0].GetPositionY() + at[1].GetPositionY()) / 2,
        (at[0].GetPositionZ() + at[1].GetPositionZ()) / 2 + 1.3f);

    // From the side he stands on, across the two, or one hides the other, and a little round to where the face of the one it is a
    // picture of can be seen: farther round when they stand apart, which brings them together, and hardly past something huge.
    Map const* map = star->GetMap();
    auto const open = [map, star](Position const& a, Position const& b)
    {
        return map->isInLineOfSight(a.GetPositionX(), a.GetPositionY(), a.GetPositionZ(), b.GetPositionX(), b.GetPositionY(), b.GetPositionZ(), star->GetPhaseMask(),
            LINEOFSIGHT_ALL_CHECKS, VMAP::ModelIgnoreFlags::Nothing);
    };
    float const gap = at[0].GetExactDist2d(&at[1]);
    float const axis = gap > 0.3f ? at[0].GetAbsoluteAngle(&at[1]) : star->GetOrientation();
    float const side = std::sin(from.GetExactDist2d(&focus) > 0.5f ? focus.GetAbsoluteAngle(&from) - axis : 1.0f) < 0.0f ? -1.0f : 1.0f;
    float const lean = gap > 5.0f ? 0.75f : foe->GetCombatReach() > 3.0f ? 0.2f : 0.45f;
    float const across = float(M_PI_2);
    float const away = std::clamp(9.0f + gap * 0.9f, 10.0f, 26.0f);
    Position eye;
    bool found = false;
    for (float const turn : { side * (across - lean), -side * (across - lean), side * across, -side * across, side * (across + 0.4f), -side * (across + 0.4f) })
    {
        for (float const high : { 0.16f, 0.32f })
        {
            eye = Position(focus.GetPositionX() + std::cos(axis + turn) * away, focus.GetPositionY() + std::sin(axis + turn) * away, focus.GetPositionZ() + away * high);
            float const ground = map->GetHeight(star->GetPhaseMask(), eye.GetPositionX(), eye.GetPositionY(), eye.GetPositionZ() + 3.0f);
            if (ground > INVALID_HEIGHT && eye.GetPositionZ() < ground + 1.5f)
                eye.m_positionZ = ground + 1.5f;
            found = open(eye, focus) && std::all_of(at.begin(), at.begin() + 2, [&](Position const& one)
            {
                return open(eye, Position(one.GetPositionX(), one.GetPositionY(), one.GetPositionZ() + 1.4f));
            });
            if (found)
                break;
        }
        if (found)
            break;
    }
    if (!found)
        return false;

    still = Still();
    auto const numberOf = [&cast](ObjectGuid guid)
    {
        auto const itr = std::find_if(cast.begin(), cast.end(), [guid](Unit const* one) { return one->GetGUID() == guid; });
        return itr != cast.end() ? int32(itr - cast.begin()) : -1;
    };
    std::string moves;
    for (size_t i = 0; i < cast.size(); ++i)
    {
        Unit const* unit = cast[i];
        Player const* player = unit->ToPlayer();
        Actor actor;
        actor.Team = !player ? SIDE_CREATURE : player->GetTeam() == star->GetTeam() ? SIDE_LEFT : SIDE_RIGHT;
        actor.Class = player ? player->GetClass() : 0;
        // Only the one it is a picture of has a name in it.
        actor.Name = i ? "" : Clean(star->GetName());
        still.Looks.push_back(LooksOf(actor, unit));

        Act const act = ActOf(unit);
        if (act.Display || act.Mount || act.Percent != 100)
            still.Deeds += Trinity::StringFormat("t,{},{},{},{};", i, act.Display, act.Mount, act.Percent);
        size_t auras = 0;
        for (Act::Aura const& aura : act.Auras)
            if (auras < 8 && (Endless(aura.Spell) || (aura.Longest && aura.Longest <= uint32(LONGEST_AURA_MS))))
            {
                still.Deeds += Trinity::StringFormat("a,{},{},{};", i, aura.Spell, LONGEST_AURA_MS);
                ++auras;
            }
        if (act.Casts)
        {
            still.Moment += Trinity::StringFormat("{},{},{},3000,{};", act.Channels ? 'h' : 'c', i, act.Casts, numberOf(act.Target));
            if (!i)
                still.After = 1000;
        }
        else if (unit->IsAlive() && unit->GetVictim() && unit->IsWithinMeleeRange(unit->GetVictim()))
            still.Moment += Trinity::StringFormat("s,{},{},0;", i, numberOf(unit->GetVictim()->GetGUID()));

        Body body;
        body.Living = cast[i];
        body.Plays = player != nullptr;
        body.Alive = unit->IsAlive();
        float const health = HealthOf(body);
        moves += Digit(uint32(i) / BASE);
        moves += Digit(uint32(i) % BASE);
        PutPlace(moves, at[i].GetPositionX(), focus.GetPositionX());
        PutPlace(moves, at[i].GetPositionY(), focus.GetPositionY());
        PutPlace(moves, at[i].GetPositionZ(), focus.GetPositionZ());
        moves += Digit(uint32(Position::NormalizeOrientation(at[i].GetOrientation()) / (2.0f * float(M_PI)) * BASE));
        moves += Digit((health > 0.0f ? std::clamp<uint32>(uint32(std::ceil(health * 20.0f)), 1, 20) : 0) + (unit->IsInCombat() ? 42 : 0));
        moves += Digit(DoingOf(body));
    }
    if (!still.After)
        still.After = 380;              // the blade is on its way down
    still.Stand = Trinity::StringFormat("1:{:.2f} {:.2f} {:.2f}:{:.2f} {:.2f} {:.2f}:{}", eye.GetPositionX(), eye.GetPositionY(), eye.GetPositionZ(),
        focus.GetPositionX(), focus.GetPositionY(), focus.GetPositionZ(), moves);
    return true;
}

void ArenaLive::Register()
{
    new custom_arena_live_player();
}
