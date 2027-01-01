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
 *   CUT:<scene>                         it is over and nothing follows yet
 *
 * A target of -1 is nobody in the picture. The eleven letters are digits to the base of 85, '#' for 0: who (two), x, y and z
 * (two each) in steps of 2 cm from 72 yards below what the camera looks at, which way he faces, how he is (health 0 to 20, 21
 * more with a flag in his hands, 42 more in combat) and what he does (enum Doing).
 *
 * Nobody is shown who could not be seen there: who sneaks, is invisible or watches the match.
 */

#include "custom_arena_live.h"
#include "Battleground.h"
#include "BattlegroundMgr.h"
#include "BodyShape.h"
#include "CombatManager.h"
#include "Creature.h"
#include "DBCStores.h"
#include "EyeColor.h"
#include "Item.h"
#include "ItemTemplate.h"
#include "Map.h"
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
        bool Scored = false;
        uint32 Score[2] = { };
        std::vector<Actor> Actors;
        std::unordered_map<ObjectGuid, uint16> Numbers;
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
        enum What { KILL, DUEL, SPELL } Type;
        ObjectGuid First;           // killer, winner or caster
        ObjectGuid Second;
        uint32 Spell = 0;
    };

    Scene _scene;
    uint32 _nextId = 1;
    uint32 _searched = 0;
    bool _skip = false;
    ObjectGuid _wanted;             // staff wants to see this one next
    uint64 _last = 0;               // what was shown before, so that it does not come twice in a row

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

    // What somebody in the open world fights with that is worth a look, or nullptr.
    Unit* Opponent(Player const* player)
    {
        for (auto const& [guid, reference] : player->GetCombatManager().GetPvPCombatRefs())
        {
            Unit* other = reference->GetOther(player);
            if (other->IsAlive() && other->GetTypeId() == TYPEID_PLAYER && other->IsWithinDistInMap(player, FIGHT_YARDS) && CanBeSeen(other->ToPlayer()))
                return other;
        }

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
            uint32 visual = 0;
            for (uint8 half = 0; half < 2 && !visual; ++half)
                if (SpellItemEnchantmentEntry const* enchant = sSpellItemEnchantmentStore.LookupEntry(player->GetUInt16Value(PLAYER_VISIBLE_ITEM_1_ENCHANTMENT + slot * 2, half)))
                    visual = enchant->ItemVisual;

            Put(items, slot, player->GetVisibleItemEntryFor(player, slot), visual);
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

    // Everybody on the stage now, with the side he is on.
    std::vector<std::pair<Unit*, Side>> Stage(Battleground* match)
    {
        std::vector<std::pair<Unit*, Side>> units;
        if (match)
        {
            for (auto const& [guid, entry] : match->GetPlayers())
                if (Player* player = ObjectAccessor::FindPlayer(guid))
                    if (player->GetMapId() == _scene.MapId && player->GetInstanceId() == _scene.Instance && CanBeSeen(player))
                        units.emplace_back(player, player->GetBGTeam() == ALLIANCE ? SIDE_LEFT : SIDE_RIGHT);

            return units;
        }

        if (_scene.What == KIND_DUEL)
        {
            for (ObjectGuid guid : { _scene.First, _scene.Second })
                if (Player* player = ObjectAccessor::FindPlayer(guid))
                    if (player->GetMapId() == _scene.MapId && CanBeSeen(player))
                        units.emplace_back(player, guid == _scene.First ? SIDE_LEFT : SIDE_RIGHT);

            return units;
        }

        Player* middle = ObjectAccessor::FindPlayer(_scene.First);
        if (!middle || middle->GetMapId() != _scene.MapId)
            return units;

        units.emplace_back(middle, SIDE_LEFT);
        for (MapReference const& reference : middle->GetMap()->GetPlayers())
            if (Player* player = reference.GetSource())
                if (player != middle && player->IsWithinDist2d(_scene.X, _scene.Y, FIGHT_YARDS * 1.5f) && CanBeSeen(player))
                    units.emplace_back(player, middle->IsValidAttackTarget(player) ? SIDE_RIGHT : SIDE_LEFT);

        // The creatures that fight one of them.
        for (size_t i = units.size(); i--;)
            for (auto const& [guid, reference] : units[i].first->GetCombatManager().GetPvECombatRefs())
                if (Creature* creature = reference->GetOther(units[i].first)->ToCreature())
                    if (!creature->GetCharmerOrOwnerPlayerOrPlayerItself() && creature->IsWithinDist2d(_scene.X, _scene.Y, FIGHT_YARDS * 1.5f)
                        && std::none_of(units.begin(), units.end(), [creature](auto const& one) { return one.first == creature; }))
                        units.emplace_back(creature, SIDE_CREATURE);

        return units;
    }

    void Cut(std::vector<std::string>& lines)
    {
        if (!_scene.Id)
            return;

        lines.push_back(Trinity::StringFormat("CUT:{}", _scene.Id));
        _watched = 0;
        _scene = Scene();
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

        {
            std::lock_guard<std::mutex> lock(_eventLock);
            _events.clear();
        }
        _watched = Place(_scene.MapId, _scene.Instance);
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
        uint32 score[2];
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

    bool InView(Map const* map, Position const& from, Position const& to, uint32 phase)
    {
        return map->isInLineOfSight(from.GetPositionX(), from.GetPositionY(), from.GetPositionZ(), to.GetPositionX(), to.GetPositionY(), to.GetPositionZ(), phase,
            LINEOFSIGHT_ALL_CHECKS, VMAP::ModelIgnoreFlags::Nothing);
    }

    // The one most is going on around. Who is there already stays a while, or the picture would never come to rest.
    Unit* Star(std::vector<std::pair<Unit*, Side>> const& units)
    {
        uint32 const now = getMSTime();
        Unit* old = nullptr;
        for (auto const& [unit, side] : units)
            if (unit->GetGUID() == _scene.Star)
                old = unit;

        if (old && old->IsAlive() && now - _scene.StarSince < STAR_MS)
            return old;

        if (_scene.What == KIND_DUEL || _scene.What == KIND_FIGHT)
            for (auto const& [unit, side] : units)
                if (unit->GetGUID() == _scene.First)
                    return unit;

        Unit* best = nullptr;
        float most = -1.0f;
        for (auto const& [unit, side] : units)
        {
            if (!unit->IsAlive() || unit->GetTypeId() != TYPEID_PLAYER)
                continue;

            float worth = HasFlag(unit->ToPlayer()) ? 3.0f : 0.0f;
            bool enemies = false;
            for (auto const& [other, otherSide] : units)
                if (other->IsAlive() && other->IsInCombat() && other->GetExactDist(unit) < CLUSTER_YARDS)
                {
                    worth += 1.0f;
                    enemies |= side != otherSide;
                }

            if (enemies)
                worth *= 2.0f;
            if (unit == old)
                worth = worth * 1.5f + 0.5f;
            if (worth > most)
            {
                most = worth;
                best = unit;
            }
        }

        // Nobody is alive: then who was there.
        if (!best)
            best = old ? old : units.empty() ? nullptr : units.front().first;
        return best;
    }

    // Between those who fight around the star.
    Position Middle(Unit const* star, std::vector<std::pair<Unit*, Side>> const& units)
    {
        float x = star->GetPositionX() * 2.0f;
        float y = star->GetPositionY() * 2.0f;
        float z = star->GetPositionZ() * 2.0f;
        float all = 2.0f;
        for (auto const& [unit, side] : units)
            if (unit != star && (unit->IsInCombat() || _scene.What == KIND_DUEL) && unit->GetExactDist(star) < CLUSTER_YARDS * (_scene.What == KIND_DUEL ? 2.0f : 1.0f))
            {
                // The opponent counts as much as he does.
                float const weight = _scene.What == KIND_DUEL || star->GetVictim() == unit ? 2.0f : 0.5f;
                x += unit->GetPositionX() * weight;
                y += unit->GetPositionY() * weight;
                z += unit->GetPositionZ() * weight;
                all += weight;
            }

        return Position(x / all, y / all, z / all + 1.3f);
    }

    // A place from which the middle and most of those around it can be seen.
    void PlaceCamera(Unit const* star, std::vector<std::pair<Unit*, Side>> const& units)
    {
        Map const* map = star->GetMap();
        uint32 const phase = star->GetPhaseMask();
        Position const& focus = _scene.Focus;
        float spread = 4.0f;
        float axis = star->GetOrientation();
        std::vector<Position> others;
        for (auto const& [unit, side] : units)
            if (unit != star && unit->IsAlive() && unit->GetExactDist(star) < CLUSTER_YARDS && others.size() < 5)
            {
                others.emplace_back(unit->GetPositionX(), unit->GetPositionY(), unit->GetPositionZ() + 1.5f);
                spread = std::max(spread, unit->GetExactDist(star));
                if (star->GetVictim() == unit || _scene.What == KIND_DUEL)
                    axis = star->GetAbsoluteAngle(unit);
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
                    float const ground = map->GetHeight(phase, spot.GetPositionX(), spot.GetPositionY(), spot.GetPositionZ() + 2.0f);
                    if (ground > INVALID_HEIGHT && spot.GetPositionZ() < ground + 1.5f)
                        spot.m_positionZ = ground + 1.5f;
                    if (!InView(map, spot, focus, phase))
                        continue;

                    float seen = 1.0f;
                    for (Position const& other : others)
                        seen += InView(map, spot, other, phase) ? 1.0f / others.size() : 0.0f;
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
            _scene.Camera = Position(focus.GetPositionX() - std::cos(star->GetOrientation()) * 3.0f, focus.GetPositionY() - std::sin(star->GetOrientation()) * 3.0f,
                focus.GetPositionZ() + 1.2f);
            _scene.Away = 3.0f;
            _scene.High = 1.2f;
        }

        ++_scene.Shot;
        _scene.ShotSince = getMSTime();
        _scene.Blind = 0;
    }

    // It is drawn along as if on a rope, and never quite stands still when they do not.
    void FollowCamera(Unit const* star)
    {
        float const dx = _scene.Camera.GetPositionX() - _scene.Focus.GetPositionX();
        float const dy = _scene.Camera.GetPositionY() - _scene.Focus.GetPositionY();
        float const away = std::max(0.1f, std::hypot(dx, dy));
        float const wanted = std::clamp(away, _scene.Away * 0.75f, _scene.Away * 1.25f);
        if (wanted == away && std::fabs(_scene.Camera.GetPositionZ() - _scene.Focus.GetPositionZ() - _scene.High) < 2.0f)
            return;

        Map const* map = star->GetMap();
        Position spot(_scene.Focus.GetPositionX() + dx * wanted / away, _scene.Focus.GetPositionY() + dy * wanted / away, 0.0f);
        float const height = _scene.Focus.GetPositionZ() + _scene.High;
        spot.m_positionZ = _scene.Camera.GetPositionZ() + (height - _scene.Camera.GetPositionZ()) * 0.2f;
        float const ground = map->GetHeight(star->GetPhaseMask(), spot.GetPositionX(), spot.GetPositionY(), spot.GetPositionZ() + 3.0f);
        if (ground > INVALID_HEIGHT && spot.GetPositionZ() < ground + 1.5f)
            spot.m_positionZ = ground + 1.5f;
        _scene.Camera = spot;
    }

    // What he does, from one look to the next: the realm's own map threads need not tell it.
    void Watch(std::string& deeds, std::vector<std::string>& lines, size_t number, Unit* unit, uint32 passed)
    {
        Actor& actor = _scene.Actors[number];
        uint32 const now = getMSTime();
        bool const fresh = !actor.Seen;
        actor.Seen = true;
        if (fresh || now - actor.Looked > LOOKS_MS)
        {
            actor.Looked = now;
            std::string looks = LooksOf(actor, unit);
            if (looks != actor.Looks)
            {
                actor.Looks = std::move(looks);
                lines.push_back(LookLine(number));
            }
        }

        uint32 const display = unit->GetTypeId() == TYPEID_PLAYER && unit->GetDisplayId() != unit->GetNativeDisplayId() ? unit->GetDisplayId() : 0;
        uint32 const percent = uint32(std::clamp(std::lround(unit->GetObjectScale() * 100.0f), 10l, 1000l));
        if (display != actor.Display || unit->GetMountDisplayId() != actor.Mount || percent != actor.Percent)
        {
            actor.Display = display;
            actor.Mount = unit->GetMountDisplayId();
            actor.Percent = percent;
            deeds += ShapeDeed(number);
        }

        Spell const* spell = unit->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
        bool const channels = spell != nullptr;
        if (!spell)
            spell = unit->GetCurrentSpell(CURRENT_GENERIC_SPELL);
        if (spell && ((!channels && (spell->getState() != SPELL_STATE_PREPARING || spell->GetCastTime() <= 0)) || (channels && spell->getState() != SPELL_STATE_CASTING)))
            spell = nullptr;

        uint32 const casts = spell ? spell->GetSpellInfo()->Id : 0;
        uint32 const ends = spell ? now + uint32(std::max(0, spell->GetRemainingCastTime())) : 0;
        if (spell && (casts != actor.Casts || channels != actor.Channels || ends > actor.CastEnds + 1000))
        {
            deeds += Trinity::StringFormat("{},{},{},{},{};", channels ? 'h' : 'c', number, casts, ends - now, Seen(spell->m_targets.GetUnitTargetGUID()));
            actor.Casts = casts;
            actor.Channels = channels;
        }
        else if (!spell && actor.Casts)
        {
            // Of a player's spell that went off a line comes of its own; of a creature's only the time tells.
            if (!actor.Channels && unit->GetTypeId() != TYPEID_PLAYER && int32(now - actor.CastEnds) > -200)
                deeds += Trinity::StringFormat("g,{},{},{};", number, actor.Casts, unit->GetVictim() ? Seen(unit->GetVictim()->GetGUID()) : -1);
            else
                deeds += Trinity::StringFormat("x,{};", number);
            actor.Casts = 0;
            actor.Channels = false;
        }
        actor.CastEnds = ends;

        for (uint8 hand = 0; hand < 2; ++hand)
        {
            uint32 const left = unit->getAttackTimer(hand ? OFF_ATTACK : BASE_ATTACK);
            // The time until the next swing has grown: there was one.
            if (!fresh && left > actor.Swing[hand] + 100 && left + passed + 400 > unit->GetAttackTime(hand ? OFF_ATTACK : BASE_ATTACK) && unit->GetVictim()
                && unit->HasUnitState(UNIT_STATE_MELEE_ATTACKING) && (!hand || unit->haveOffhandWeapon()) && unit->IsWithinMeleeRange(unit->GetVictim()))
                deeds += Trinity::StringFormat("s,{},{},{};", number, Seen(unit->GetVictim()->GetGUID()), uint32(hand));
            actor.Swing[hand] = left;
        }

        std::vector<uint32> auras;
        for (auto const& [slot, application] : unit->GetVisibleAuras())
        {
            Aura const* aura = application->GetBase();
            bool const flag = std::find(std::begin(FLAGS), std::end(FLAGS), aura->GetId()) != std::end(FLAGS);
            if (auras.size() >= 24 || (!flag && (aura->GetMaxDuration() <= 0 || aura->GetMaxDuration() > LONGEST_AURA_MS)))
                continue;

            if (std::find(auras.begin(), auras.end(), aura->GetId()) != auras.end())
                continue;

            auras.push_back(aura->GetId());
            if (std::find(actor.Auras.begin(), actor.Auras.end(), aura->GetId()) == actor.Auras.end())
                deeds += Trinity::StringFormat("a,{},{},{};", number, aura->GetId(), flag ? 0 : aura->GetDuration());
        }
        for (uint32 id : actor.Auras)
            if (std::find(auras.begin(), auras.end(), id) == auras.end())
                deeds += Trinity::StringFormat("z,{},{};", number, id);
        actor.Auras = std::move(auras);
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
        std::vector<std::pair<Unit*, Side>> units = Stage(match);
        if (std::any_of(units.begin(), units.end(), [](auto const& one) { return one.first->IsInCombat() && one.first->IsAlive(); }))
            _scene.Calm = now;

        Unit* star = Star(units);
        if (!star)
            return false;

        // Their animals fight too.
        for (size_t i = units.size(); i--;)
            if (Player* player = units[i].first->ToPlayer())
                if (Guardian* pet = player->GetGuardianPet(); pet && pet->IsInWorld() && pet->IsAlive() && pet->GetMap() == star->GetMap() && pet->IsVisible()
                    && std::none_of(units.begin(), units.end(), [pet](auto const& one) { return one.first == pet; }))
                    units.emplace_back(pet, units[i].second);

        bool const other = star->GetGUID() != _scene.Star;
        if (other)
        {
            _scene.Star = star->GetGUID();
            _scene.StarSince = now;
        }

        Position const middle = Middle(star, units);
        // Somebody near the old one is still in the picture: the camera only turns to him.
        bool const jump = !_scene.Shot || _scene.Focus.GetExactDist(middle) > 25.0f;
        if (jump)
            _scene.Focus = middle;
        else
            _scene.Focus = Position(_scene.Focus.GetPositionX() + (middle.GetPositionX() - _scene.Focus.GetPositionX()) * 0.35f,
                _scene.Focus.GetPositionY() + (middle.GetPositionY() - _scene.Focus.GetPositionY()) * 0.35f,
                _scene.Focus.GetPositionZ() + (middle.GetPositionZ() - _scene.Focus.GetPositionZ()) * 0.35f);

        if (jump)
            PlaceCamera(star, units);
        else
        {
            FollowCamera(star);
            if (InView(star->GetMap(), _scene.Camera, _scene.Focus, star->GetPhaseMask()))
                _scene.Blind = 0;
            else if (!_scene.Blind)
                _scene.Blind = std::max<uint32>(now, 1);
            if (_scene.Blind && now - _scene.Blind > BLIND_MS && now - _scene.ShotSince > 2 * IN_MILLISECONDS)
                PlaceCamera(star, units);
        }

        // The nearest, so that nobody in the middle is missing when it is crowded.
        std::erase_if(units, [](auto const& one) { return one.first->GetExactDist(_scene.Focus) > SEEN_YARDS; });
        std::sort(units.begin(), units.end(), [](auto const& a, auto const& b) { return a.first->GetExactDistSq(_scene.Focus) < b.first->GetExactDistSq(_scene.Focus); });
        if (units.size() > MAX_SEEN)
            units.resize(MAX_SEEN);

        std::vector<std::pair<size_t, Unit*>> seen;
        for (auto const& [unit, side] : units)
        {
            auto const [number, fresh] = _scene.Numbers.try_emplace(unit->GetGUID(), uint16(_scene.Actors.size()));
            if (fresh)
            {
                if (_scene.Actors.size() >= MAX_ACTORS)
                {
                    _scene.Numbers.erase(number);
                    continue;
                }
                Actor actor;
                actor.Guid = unit->GetGUID();
                actor.Team = side;
                actor.Class = uint8(unit->GetTypeId() == TYPEID_PLAYER ? unit->GetClass() : 0);
                actor.Name = Clean(unit->GetName());
                _scene.Actors.push_back(std::move(actor));
            }
            seen.emplace_back(number->second, unit);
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
        for (auto const& [number, unit] : seen)
        {
            Watch(deeds, lines, number, unit, passed);
            bool const alive = unit->IsAlive() && !unit->HasAuraType(SPELL_AURA_FEIGN_DEATH);
            uint32 how = alive ? std::clamp<uint32>(uint32(std::ceil(unit->GetHealthPct() / 5.0f)), 1, 20) : 0;
            if (Player* player = unit->ToPlayer(); player && match && HasFlag(player))
                how += 21;
            if (unit->IsInCombat())
                how += 42;

            Doing doing = DOING_NOTHING;
            if (unit->HasUnitState(UNIT_STATE_STUNNED))
                doing = DOING_STUNNED;
            else if (unit->IsSitState())
                doing = DOING_SIT;
            else if (unit->HasUnitMovementFlag(MOVEMENTFLAG_SWIMMING))
                doing = DOING_SWIM;
            else if (unit->HasUnitMovementFlag(MOVEMENTFLAG_FALLING))
                doing = DOING_FALL;

            moves += Digit(number / BASE);
            moves += Digit(number % BASE);
            PutPlace(moves, unit->GetPositionX(), _scene.Focus.GetPositionX());
            PutPlace(moves, unit->GetPositionY(), _scene.Focus.GetPositionY());
            PutPlace(moves, unit->GetPositionZ(), _scene.Focus.GetPositionZ());
            moves += Digit(uint32(Position::NormalizeOrientation(unit->GetOrientation()) / (2.0f * float(M_PI)) * BASE));
            moves += Digit(how);
            moves += Digit(doing);
        }

        lines.push_back(Trinity::StringFormat("MOVE:{}:{}:{:.2f} {:.2f} {:.2f}:{:.2f} {:.2f} {:.2f}:{}", _scene.Id, _scene.Shot, _scene.Camera.GetPositionX(),
            _scene.Camera.GetPositionY(), _scene.Camera.GetPositionZ(), _scene.Focus.GetPositionX(), _scene.Focus.GetPositionY(), _scene.Focus.GetPositionZ(), moves));
        Tell(lines, deeds);
        return true;
    }
}

std::vector<std::string> ArenaLive::Look(bool wanted, uint32 screenMap, Position const& screen, float screenSeenFrom)
{
    std::vector<std::string> lines;
    if (!wanted)
    {
        Cut(lines);
        return lines;
    }

    uint32 const now = getMSTime();
    if (_scene.Id)
    {
        Battleground* match = _scene.What <= KIND_ARENA ? Match() : nullptr;
        bool gone = _skip || (_scene.What <= KIND_ARENA && !match);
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

        if (!gone && (_scene.Over || _scene.What == KIND_DUEL || now - _scene.Since < (_scene.What == KIND_FIGHT && !_scene.Wished ? FIGHT_MS : SCENE_MS)))
            return lines;

        if (!gone)
        {
            // Long enough, but better than nothing.
            std::vector<Candidate> const next = Search(screenMap, screen, screenSeenFrom);
            if (next.empty() || Key(next.front()) == _last)
            {
                _scene.Since = now;
                return lines;
            }
        }

        _skip = false;
        _searched = 0;
        Cut(lines);
    }

    _skip = false;
    bool const wished = !_wanted.IsEmpty();
    if (!wished && _searched && now - _searched < SEARCH_MS)
        return lines;

    _searched = std::max<uint32>(now, 1);
    std::vector<Candidate> const next = wished ? Wish() : Search(screenMap, screen, screenSeenFrom);
    if (next.empty())
        return lines;

    Begin(next.front());
    if (wished)
    {
        _scene.Wished = true;
        _scene.Star = next.front().First->GetGUID();
        _scene.StarSince = now;
        if (next.front().What == KIND_FIGHT)
            _scene.Title = Clean(next.front().First->GetName()) + " in " + Clean(ZoneName(next.front().First->GetZoneId()));
    }
    lines.push_back(ShowLine());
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

    lines.push_back(ShowLine());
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
            deeds += Trinity::StringFormat("a,{},{},{};", i, spell, std::find(std::begin(FLAGS), std::end(FLAGS), spell) != std::end(FLAGS) ? 0 : LONGEST_AURA_MS / 4);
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

std::string ArenaLive::Title()
{
    return _scene.Title;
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

void ArenaLive::Register()
{
    new custom_arena_live_player();
}
