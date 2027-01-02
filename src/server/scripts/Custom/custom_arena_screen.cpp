/*
 * Centurion: the screen over the Gurubashi Arena.
 *
 * Everybody in the arena sees the same YouTube video at the same second. A player who wants to show one talks to the
 * goblin who runs it (npc_arena_screen, beside the arena master) and pays gold: the longer the video and the more videos are in front of it, the more. Nothing longer than MaxLength is taken.
 *
 * The realm never talks to YouTube. It keeps the queue, the clock and the money, and knows a video by its 11 letters;
 * the Mados client plays it with YouTube's own player (WorldClient/ArenaScreen.cpp). The client that asks for a video
 * also tells its length and title. Nobody gains by lying: a video is shown for as long as was paid for, then the next
 * one starts, and what is said to be too long is not taken.
 *
 * The queue is in arena_screen_queue in the characters database, so what was paid for is still there after a restart
 * (the video that was on starts over). arena_screen_block has the videos nobody may show any more.
 *
 * A saved arena replay can be queued instead of a video (custom_arena_film.cpp has them). It is in the queue and in the table
 * as a video whose letters are # and its number. It costs the same, and of a long match the last minutes are shown.
 *
 * Staff (whoever may use .arenascreen) with .gm on pay nothing, need no goblin, and may show what is too long, blocked or more than the
 * queue holds. They also change the order and take things out, in the same window. Who paid for what staff take out gets
 * the gold back, by mail while they are away.
 *
 * What travels on the addon channel (seconds, copper; angles in radians):
 *   CCGAMEREQ  SCREEN:HI:<protocol>                              near the arena, until HERE answers
 *              SCREEN:ADD:<video>:<seconds>:<copper agreed to>:<title>
 *              SCREEN:REPLAYS                                  which there are
 *              SCREEN:REPLAY:<its number>:<copper agreed to>   into the queue with it
 *              SCREEN:MOVE:<id>:<n, from 1>                    staff: to that place; 1 is on the screen
 *              SCREEN:REMOVE:<id>                              staff
 *   CCGAME     SCREEN:HERE:<x>:<y>:<z>:<facing>:<width>:<seen from>
 *              SCREEN:RULES:<longest>:<most in the queue>:<copper base>:<copper a minute>:<percent more for each in front>
 *              SCREEN:STAFF:<0|1>                              whether MOVE and REMOVE are for this player; RULES are his own too
 *              SCREEN:LIST:<count>:<ms the first has been on; under 0: it starts in as many>
 *              SCREEN:ITEM:<n, from 1>:<id>:<mine>:<video>:<seconds>:<who>:<title>      <count> of these follow
 *              SCREEN:OK:<copper paid>:<videos in front>
 *              SCREEN:OPEN                                     the player talks to the goblin
 *              SCREEN:SAVED:<count>
 *              SCREEN:MATCH:<n, from 1>:<its number>:<seconds it is on>:<day>:<arena>:<who>     <count> of these follow
 *              SCREEN:NO:<far|npc|muted|full|long|video|replay|price|gold>
 *              SCREEN:OFF
 * While no video is on, the lines of custom_arena_live.cpp travel the same way: live fights from all over the realm, and the
 * replay whose turn it is. Protocol 1 knows no replays in the queue and is told of a video that does not exist.
 *
 * Everything runs on the world thread. Off unless Centurion.ArenaScreen.Enable = 1.
 */

#include "custom_arena_film.h"
#include "custom_arena_live.h"
#include "CharacterCache.h"
#include "Chat.h"
#include "ChatCommand.h"
#include "Config.h"
#include "Creature.h"
#include "DatabaseEnv.h"
#include "Log.h"
#include "Mail.h"
#include "Miscellaneous/AddonRequestRoutes.h"
#include "ObjectAccessor.h"
#include "ObjectGuid.h"
#include "Player.h"
#include "RBAC.h"
#include "ScriptedCreature.h"
#include "ScriptMgr.h"
#include "SharedDefines.h"
#include "StringConvert.h"
#include "StringFormat.h"
#include "Timer.h"
#include "Util.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include <algorithm>
#include <array>
#include <deque>
#include <unordered_map>
#include <unordered_set>

using namespace Trinity::ChatCommands;

namespace
{
    constexpr uint32 MAP_ID = 0;
    constexpr uint32 NPC_OPERATOR = 925710;
    // The client puts its window away sooner (ArenaScreen.cpp, kTalk).
    constexpr float NPC_YARDS = 15.0f;
    constexpr size_t TITLE_BYTES = 120;
    // For staff. A day still fits the clocks, which count milliseconds in 32 bits; the client takes lists of up to 100.
    constexpr uint32 STAFF_LENGTH = 24 * HOUR;
    constexpr uint32 STAFF_QUEUE = 90;
    // Between two videos: time for the clients to load the next one.
    constexpr int32 BREAK_MS = 3000;
    // A video of 3:20 is a little longer than 200 seconds.
    constexpr int32 TAIL_MS = 1000;
    // Told a little before they are close enough to see it.
    constexpr float TELL_MARGIN = 40.0f;

    struct Video
    {
        uint32 Id = 0;
        std::string Code;
        uint32 Length = 0;
        std::string Title;
        ObjectGuid::LowType Owner = 0;
        std::string OwnerName;
        uint32 Paid = 0;            // copper

        // The number of the replay it is, or 0.
        uint32 Replay() const
        {
            return Code.front() == '#' ? Trinity::StringTo<uint32>(std::string_view(Code).substr(1)).value_or(0) : 0;
        }
    };

    struct Listener
    {
        uint32 Hello = 0;           // when it last said HI
        uint32 Revision = 0;        // of the queue it was told
        bool Watches = false;       // knows the live fight that is on
        uint32 Protocol = 1;
        uint32 Listed = 0;          // when it last asked for the replays
        bool Staff = false;         // what it was told
    };

    std::deque<Video> _queue;       // the first one is on the screen
    uint32 _firstStarts = 0;        // getMSTime() at which it begins; may be ahead
    uint32 _revision = 1;
    uint32 _nextId = 1;
    bool _loaded = false;
    std::unordered_map<ObjectGuid, Listener> _listeners;
    std::unordered_set<std::string> _blocked;

    bool Enabled()
    {
        return sConfigMgr->GetBoolDefault("Centurion.ArenaScreen.Enable", false, true);
    }

    uint32 Number(char const* key, int32 fallback, int32 lowest, int32 highest)
    {
        return uint32(std::clamp(sConfigMgr->GetIntDefault(key, fallback, true), lowest, highest));
    }

    uint32 MaxLength() { return Number("Centurion.ArenaScreen.MaxLength", 300, 10, 3600); }
    uint32 MaxReplay() { return Number("Centurion.ArenaScreen.Replay.MaxLength", 300, 30, 3600); }
    uint32 MaxQueue() { return Number("Centurion.ArenaScreen.MaxQueue", 20, 1, 50); }
    uint32 PriceBase() { return Number("Centurion.ArenaScreen.Price.Base", 20000, 0, 10000000); }
    uint32 PriceMinute() { return Number("Centurion.ArenaScreen.Price.PerMinute", 20000, 0, 10000000); }
    uint32 PriceQueue() { return Number("Centurion.ArenaScreen.Price.QueuePercent", 50, 0, 1000); }
    float SeenFrom() { return std::clamp(sConfigMgr->GetFloatDefault("Centurion.ArenaScreen.SeenFrom", 130.0f, true), 20.0f, 400.0f); }

    Position Place()
    {
        return Position(sConfigMgr->GetFloatDefault("Centurion.ArenaScreen.X", -13205.9f, true),
            sConfigMgr->GetFloatDefault("Centurion.ArenaScreen.Y", 271.8f, true),
            sConfigMgr->GetFloatDefault("Centurion.ArenaScreen.Z", 38.0f, true),
            sConfigMgr->GetFloatDefault("Centurion.ArenaScreen.Facing", 4.239f, true));
    }

    // The client works it out the same way (CenturionArenaScreen.lua): keep the two alike, down to the rounding.
    uint32 Price(uint32 seconds, size_t inFront)
    {
        uint64 const price = (uint64(PriceBase()) + uint64(PriceMinute()) * seconds / 60) * (100 + uint64(PriceQueue()) * inFront) / 100;
        return uint32(std::min<uint64>(price, MAX_MONEY_AMOUNT));
    }

    // With .gm off they are players like everybody.
    bool IsStaff(Player const* player)
    {
        return player->IsGameMaster() && player->GetSession()->HasPermission(rbac::RBAC_PERM_COMMAND_MUTE);
    }

    uint32 MaxReplay(Player const* player)
    {
        return IsStaff(player) ? STAFF_LENGTH : MaxReplay();
    }

    bool IsCode(std::string_view code)
    {
        return code.size() == 11 && std::all_of(code.begin(), code.end(), [](char c)
        {
            return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
        });
    }

    // What a player's client says a video is called goes on the screens of others: no colours, links or line breaks,
    // and no emojis, which neither the client's fonts nor the database connection know.
    std::string CleanTitle(std::string_view text)
    {
        std::wstring wide;
        if (!Utf8toWStr(text, wide))
            return "Untitled";

        std::wstring clean;
        size_t bytes = 0;
        for (wchar_t c : wide)
        {
            if (c < 32 || (c >= 127 && c < 160) || uint32(c) > 0xFFFF)
                continue;

            bytes += c < 0x80 ? 1 : c < 0x800 ? 2 : 3;
            if (bytes > TITLE_BYTES)
                break;

            clean += c == L'|' ? L'/' : c;
        }

        std::string title;
        if (clean.find_first_not_of(L' ') == std::wstring::npos || !WStrToUtf8(clean, title))
            return "Untitled";

        return title;
    }

    void SendLine(Player* player, std::string const& line)
    {
        if (!player->GetSession() || player->GetSession()->IsVirtualSession())
            return;

        WorldPacket data;
        ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER, LANG_ADDON, player->GetGUID(), player->GetGUID(),
            "CCGAME\t" + line, 0, player->GetName(), player->GetName());
        player->SendDirectMessage(&data);
    }

    bool IsNear(Player const* player, float margin)
    {
        return player->IsInWorld() && player->GetMapId() == MAP_ID && player->GetExactDist2d(Place()) <= SeenFrom() + margin;
    }

    int32 Elapsed()
    {
        return _queue.empty() ? 0 : int32(getMSTime() - _firstStarts);
    }

    void SendRules(Player* player)
    {
        Position const place = Place();
        SendLine(player, Trinity::StringFormat("SCREEN:HERE:{:.2f}:{:.2f}:{:.2f}:{:.3f}:{:.1f}:{:.0f}", place.GetPositionX(),
            place.GetPositionY(), place.GetPositionZ(), place.GetOrientation(),
            std::clamp(sConfigMgr->GetFloatDefault("Centurion.ArenaScreen.Width", 26.0f, true), 4.0f, 80.0f), SeenFrom()));
        bool const staff = IsStaff(player);
        _listeners[player->GetGUID()].Staff = staff;
        SendLine(player, Trinity::StringFormat("SCREEN:STAFF:{}", staff ? 1 : 0));
        if (staff)
            SendLine(player, Trinity::StringFormat("SCREEN:RULES:{}:{}:0:0:0", STAFF_LENGTH, STAFF_QUEUE));
        else
            SendLine(player, Trinity::StringFormat("SCREEN:RULES:{}:{}:{}:{}:{}", MaxLength(), MaxQueue(), PriceBase(), PriceMinute(), PriceQueue()));
    }

    void SendQueue(Player* player, Listener& listener)
    {
        listener.Revision = _revision;
        SendLine(player, Trinity::StringFormat("SCREEN:LIST:{}:{}", _queue.size(), Elapsed()));
        uint32 n = 0;
        for (Video const& video : _queue)
            SendLine(player, Trinity::StringFormat("SCREEN:ITEM:{}:{}:{}:{}:{}:{}:{}", ++n, video.Id,
                video.Owner == player->GetGUID().GetCounter() ? 1 : 0, video.Replay() && listener.Protocol < 2 ? "___________" : video.Code, video.Length,
                video.OwnerName, video.Title));
    }

    std::string Coins(uint32 copper)
    {
        return Trinity::StringFormat("{}g {}s {}c", copper / GOLD, copper % GOLD / SILVER, copper % SILVER);
    }

    void GiveBack(Video const& video, CharacterDatabaseTransaction trans)
    {
        if (!video.Paid)
            return;

        std::string const text = Trinity::StringFormat("\"{}\" was taken out of the big screen's queue by a GM. You get your {} back.", video.Title, Coins(video.Paid));
        ObjectGuid const guid = ObjectGuid::Create<HighGuid::Player>(video.Owner);
        Player* owner = ObjectAccessor::FindConnectedPlayer(guid);
        bool const inHand = owner && owner->ModifyMoney(int32(video.Paid), false);
        if (inHand)
        {
            owner->SaveInventoryAndGoldToDB(trans);
            ChatHandler(owner->GetSession()).SendSysMessage(text.c_str());
        }
        else if (sCharacterCache->HasCharacterCacheEntry(guid))
            MailDraft("Your gold from the big screen", text).AddMoney(video.Paid).SendMailTo(trans, MailReceiver(owner, video.Owner), MailSender(MAIL_CREATURE, NPC_OPERATOR));
        else
            return;

        TC_LOG_INFO("entities.player", "Arena screen: {} ({}) got {} copper back for {} '{}'{}", video.OwnerName, guid.ToString(), video.Paid, video.Code,
            video.Title, inHand ? "" : ", by mail");
    }

    // Takes a video out, whether it has been shown or not. The first: the next one comes on.
    void Remove(size_t index, bool giveBack = false)
    {
        // The gold comes and the video goes together.
        CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
        trans->Append(Trinity::StringFormat("DELETE FROM arena_screen_queue WHERE id = {}", _queue[index].Id).c_str());
        if (giveBack)
            GiveBack(_queue[index], trans);
        CharacterDatabase.CommitTransaction(trans);

        _queue.erase(_queue.begin() + index);
        if (!index)
            _firstStarts = getMSTime() + BREAK_MS;

        ++_revision;
    }

    // Both count from 0. What comes to the front begins anew, and so does later what it pushed off the screen.
    void Move(size_t from, size_t to)
    {
        if (from == to)
            return;

        Video video = std::move(_queue[from]);
        _queue.erase(_queue.begin() + from);
        _queue.insert(_queue.begin() + to, std::move(video));

        // The table is read in the order of the numbers, and a client takes a number it knows for the same showing: new ones
        // from the first changed place on, all of them greater than any there was.
        size_t const first = std::min(from, to);
        CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
        for (size_t i = first; i < _queue.size(); ++i)
        {
            uint32 const id = _nextId++;
            trans->Append(Trinity::StringFormat("UPDATE arena_screen_queue SET id = {} WHERE id = {}", id, _queue[i].Id).c_str());
            _queue[i].Id = id;
        }
        CharacterDatabase.CommitTransaction(trans);

        if (!first)
            _firstStarts = getMSTime() + BREAK_MS;

        ++_revision;
    }

    // Staff, in the window. By number and not by place: the queue may have moved on since they saw it.
    void Arrange(Player* player, std::string_view argument, bool remove)
    {
        if (!IsStaff(player))
            return;

        size_t const colon = argument.find(':');
        Optional<uint32> const id = Trinity::StringTo<uint32>(argument.substr(0, colon));
        Optional<uint32> const place = colon == std::string_view::npos ? Optional<uint32>() : Trinity::StringTo<uint32>(argument.substr(colon + 1));
        if (!id || (!remove && !place))
            return;

        auto const itr = std::find_if(_queue.begin(), _queue.end(), [&](Video const& video) { return video.Id == *id; });
        if (itr == _queue.end())
            return;

        size_t const index = itr - _queue.begin();
        size_t const to = remove ? 0 : std::clamp<size_t>(*place, 1, _queue.size()) - 1;
        TC_LOG_INFO("entities.player", "Arena screen: {} ({}) {} {} '{}' of {}, place {}{}", player->GetName(), player->GetGUID().ToString(),
            remove ? "removed" : "moved", itr->Code, itr->Title, itr->OwnerName, index + 1, remove ? std::string() : Trinity::StringFormat(" to {}", to + 1));
        if (remove)
            Remove(index, true);
        else
            Move(index, to);
    }

    void Hello(Player* player, std::string_view protocol)
    {
        Listener& listener = _listeners[player->GetGUID()];
        if (listener.Hello && GetMSTimeDiffToNow(listener.Hello) < 1 * IN_MILLISECONDS)
            return;

        listener.Hello = std::max<uint32>(getMSTime(), 1);
        listener.Revision = 0;      // the queue follows as soon as they are near
        listener.Watches = false;
        listener.Protocol = Trinity::StringTo<uint32>(protocol).value_or(1);
        SendRules(player);
    }

    // Why this player cannot show this video, or nullptr.
    char const* Refusal(Player* player, std::string_view code, uint32 seconds, uint32 agreed, uint32 price, bool replay)
    {
        if (!IsNear(player, 0.0f))
            return "far";

        if (IsStaff(player))
        {
            if (_queue.size() >= STAFF_QUEUE)
                return "full";

            if (!seconds || (!replay && !IsCode(code)))
                return replay ? "replay" : "video";

            return seconds > STAFF_LENGTH ? "long" : nullptr;
        }

        if (!player->IsAlive() || !player->FindNearestCreature(NPC_OPERATOR, NPC_YARDS))
            return "npc";

        if (!player->GetSession()->CanSpeak())
            return "muted";

        if (_queue.size() >= MaxQueue())
            return "full";

        if (replay && (!seconds || _blocked.count(std::string(code))))
            return "replay";

        if (!replay && (!IsCode(code) || !seconds || _blocked.count(std::string(code))))
            return "video";

        if (!replay && seconds > MaxLength())
            return "long";

        // Somebody was quicker, and it costs more than the window said.
        if (price > agreed)
            return "price";

        if (!player->HasEnoughMoney(price))
            return "gold";

        return nullptr;
    }

    void Enqueue(Player* player, std::string const& code, uint32 seconds, uint32 agreed, std::string const& called, bool replay)
    {
        size_t const inFront = _queue.size();
        uint32 const price = IsStaff(player) ? 0 : Price(seconds, inFront);
        if (char const* why = Refusal(player, code, seconds, agreed, price, replay))
        {
            SendLine(player, Trinity::StringFormat("SCREEN:NO:{}", why));
            return;
        }

        Video video;
        video.Id = _nextId++;
        video.Code = code;
        video.Length = seconds;
        video.Title = called;
        video.Owner = player->GetGUID().GetCounter();
        video.OwnerName = player->GetName();
        video.Paid = price;

        // The gold goes and the video comes together, whatever happens to the server next.
        player->ModifyMoney(-int32(price));
        std::string title = video.Title;
        CharacterDatabase.EscapeString(title);
        std::string name = video.OwnerName;
        CharacterDatabase.EscapeString(name);
        CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
        player->SaveInventoryAndGoldToDB(trans);
        trans->Append(Trinity::StringFormat("INSERT INTO arena_screen_queue (id, video, length, title, owner, owner_name, paid) "
            "VALUES ({}, '{}', {}, '{}', {}, '{}', {})", video.Id, video.Code, video.Length, title, video.Owner, name, price).c_str());
        CharacterDatabase.CommitTransaction(trans);

        TC_LOG_INFO("entities.player", "Arena screen: {} ({}) queued {} '{}', {} s, behind {}, for {} copper", player->GetName(),
            player->GetGUID().ToString(), video.Code, video.Title, video.Length, inFront, price);

        if (_queue.empty())
            _firstStarts = getMSTime() + BREAK_MS;

        _queue.push_back(std::move(video));
        ++_revision;
        SendLine(player, Trinity::StringFormat("SCREEN:OK:{}:{}", price, inFront));
    }

    void Add(Player* player, std::string_view argument)
    {
        // The title comes last and may have colons.
        std::array<std::string_view, 3> parts;
        for (std::string_view& part : parts)
        {
            size_t const colon = argument.find(':');
            if (colon == std::string_view::npos)
                return;

            part = argument.substr(0, colon);
            argument.remove_prefix(colon + 1);
        }

        Optional<uint32> const seconds = Trinity::StringTo<uint32>(parts[1]);
        Optional<uint32> const agreed = Trinity::StringTo<uint32>(parts[2]);
        if (!seconds || !agreed)
            return;

        Enqueue(player, std::string(parts[0]), *seconds, *agreed, CleanTitle(argument), false);
    }

    void AddReplay(Player* player, std::string_view argument)
    {
        size_t const colon = argument.find(':');
        if (colon == std::string_view::npos)
            return;

        Optional<uint32> const id = Trinity::StringTo<uint32>(argument.substr(0, colon));
        Optional<uint32> const agreed = Trinity::StringTo<uint32>(argument.substr(colon + 1));
        if (!id || !agreed)
            return;

        ArenaFilms::Saved const* saved = ArenaFilms::Find(*id);
        Enqueue(player, Trinity::StringFormat("#{:010}", *id), saved ? ArenaFilms::Seconds(*saved, MaxReplay(player)) : 0, *agreed,
            saved ? CleanTitle(saved->Names) : std::string(), true);
    }

    void SendReplays(Player* player)
    {
        Listener& listener = _listeners[player->GetGUID()];
        if (listener.Listed && GetMSTimeDiffToNow(listener.Listed) < 1 * IN_MILLISECONDS)
            return;

        listener.Listed = std::max<uint32>(getMSTime(), 1);
        std::vector<std::string> lines;
        for (ArenaFilms::Saved const& saved : ArenaFilms::List())
        {
            if (_blocked.count(Trinity::StringFormat("#{:010}", saved.Id)))
                continue;

            std::string arena = saved.Arena;
            std::replace(arena.begin(), arena.end(), ':', ' ');
            lines.push_back(Trinity::StringFormat("SCREEN:MATCH:{}:{}:{}:{}:{}:{}", lines.size() + 1, saved.Id, ArenaFilms::Seconds(saved, MaxReplay(player)), saved.Day,
                arena, CleanTitle(saved.Names)));
        }

        SendLine(player, Trinity::StringFormat("SCREEN:SAVED:{}", lines.size()));
        for (std::string const& line : lines)
            SendLine(player, line);
    }

    void HandleRequest(Player* player, std::string_view argument)
    {
        if (!player || !player->GetSession() || !Enabled())
            return;

        size_t const colon = argument.find(':');
        std::string_view const verb = argument.substr(0, colon);
        if (verb == "HI")
            Hello(player, colon != std::string_view::npos ? argument.substr(colon + 1) : std::string_view());
        else if (verb == "REPLAYS")
            SendReplays(player);
        else if (verb == "REPLAY" && colon != std::string_view::npos)
            AddReplay(player, argument.substr(colon + 1));
        else if (verb == "ADD" && colon != std::string_view::npos)
            Add(player, argument.substr(colon + 1));
        else if ((verb == "MOVE" || verb == "REMOVE") && colon != std::string_view::npos)
            Arrange(player, argument.substr(colon + 1), verb == "REMOVE");
    }

    void Load()
    {
        CharacterDatabase.DirectExecute("CREATE TABLE IF NOT EXISTS arena_screen_queue ("
            "id INT UNSIGNED NOT NULL, video CHAR(11) CHARACTER SET ascii COLLATE ascii_bin NOT NULL COMMENT 'YouTube', "
            "length INT UNSIGNED NOT NULL COMMENT 'seconds', title VARCHAR(255) CHARACTER SET utf8mb4 NOT NULL, "
            "owner INT UNSIGNED NOT NULL COMMENT 'characters.guid', owner_name VARCHAR(64) CHARACTER SET utf8mb4 NOT NULL, "
            "paid INT UNSIGNED NOT NULL COMMENT 'copper', PRIMARY KEY (id)) ENGINE=InnoDB");
        CharacterDatabase.DirectExecute("CREATE TABLE IF NOT EXISTS arena_screen_block ("
            "video CHAR(11) CHARACTER SET ascii COLLATE ascii_bin NOT NULL, PRIMARY KEY (video)) ENGINE=InnoDB");

        if (QueryResult result = CharacterDatabase.Query("SELECT video FROM arena_screen_block"))
        {
            do
                _blocked.insert((*result)[0].GetString());
            while (result->NextRow());
        }

        if (QueryResult result = CharacterDatabase.Query("SELECT id, video, length, title, owner, owner_name, paid FROM arena_screen_queue ORDER BY id"))
        {
            do
            {
                Field const* fields = result->Fetch();
                Video video;
                video.Id = fields[0].GetUInt32();
                video.Code = fields[1].GetString();
                video.Length = fields[2].GetUInt32();
                video.Title = fields[3].GetString();
                video.Owner = fields[4].GetUInt32();
                video.OwnerName = fields[5].GetString();
                video.Paid = fields[6].GetUInt32();
                _nextId = video.Id + 1;
                _queue.push_back(std::move(video));
            } while (result->NextRow());
        }

        ArenaFilms::Load();
        _firstStarts = getMSTime() + BREAK_MS;
        _loaded = true;
    }

    std::string Clock(uint32 seconds)
    {
        return Trinity::StringFormat("{}:{:02}", seconds / 60, seconds % 60);
    }
}

// The one who puts the videos on. Everything else happens in the client's window.
class npc_arena_screen : public CreatureScript
{
public:
    npc_arena_screen() : CreatureScript("npc_arena_screen") { }

    struct npc_arena_screenAI : public ScriptedAI
    {
        npc_arena_screenAI(Creature* creature) : ScriptedAI(creature) { }

        bool OnGossipHello(Player* player) override
        {
            if (!Enabled())
                me->Whisper("The screen's out of order. Come back later, pal.", LANG_UNIVERSAL, player);
            else if (!_listeners.count(player->GetGUID()))
                me->Whisper("You can't work my screen with that old client, pal.", LANG_UNIVERSAL, player);
            else
                SendLine(player, "SCREEN:OPEN");

            return true;
        }
    };

    CreatureAI* GetAI(Creature* creature) const override
    {
        return new npc_arena_screenAI(creature);
    }
};

class custom_arena_screen_world : public WorldScript
{
public:
    custom_arena_screen_world() : WorldScript("custom_arena_screen_world") { }

    void OnConfigLoad(bool reload) override
    {
        bool const enabled = Enabled();
        if (enabled && !_loaded)
            Load();

        if (!reload)
            return;

        // Everybody who knows the screen learns where it is now, what it costs, or that it is gone. The clock went on.
        for (auto& [guid, listener] : _listeners)
        {
            if (Player* player = ObjectAccessor::FindConnectedPlayer(guid))
            {
                if (enabled)
                    SendRules(player);
                else
                    SendLine(player, "SCREEN:OFF");
            }
            listener.Revision = 0;
        }
    }

    void OnUpdate(uint32 diff) override
    {
        if (_untilLive > diff)
            _untilLive -= diff;
        else
        {
            _untilLive = 200;
            if (Enabled())
                ShowLive();
        }

        if (_untilLook > diff)
        {
            _untilLook -= diff;
            return;
        }

        _untilLook = 500;
        if (!Enabled())
            return;

        ArenaFilms::Update();
        if (!_queue.empty() && Elapsed() >= int32(_queue.front().Length) * IN_MILLISECONDS + TAIL_MS)
            Remove(0);
        else if (ArenaLive::Unplayable())
        {
            TC_LOG_ERROR("entities.player", "Arena screen: replay {} that {} paid for cannot be shown", _queue.front().Code, _queue.front().OwnerName);
            Remove(0);
        }

        for (auto& [guid, listener] : _listeners)
        {
            Player* player = ObjectAccessor::FindConnectedPlayer(guid);
            if (!player || !IsNear(player, TELL_MARGIN))
                continue;

            // .gm on or off
            if (listener.Staff != IsStaff(player))
                SendRules(player);

            if (listener.Revision != _revision)
                SendQueue(player, listener);
        }
    }

private:
    // Live fights cost something only while there is no video and somebody is there to see them.
    static void ShowLive()
    {
        ArenaLive::Paid paid;
        if (!_queue.empty())
            if (uint32 const replay = _queue.front().Replay())
                paid = { replay, _queue.front().Length, _firstStarts };
        ArenaLive::Play(paid);

        std::vector<std::pair<Player*, Listener*>> watchers;
        if (paid.Replay || (_queue.empty() && sConfigMgr->GetBoolDefault("Centurion.ArenaScreen.Live", true, true)))
        {
            for (auto& [guid, listener] : _listeners)
            {
                Player* player = ObjectAccessor::FindConnectedPlayer(guid);
                // Twice as far: from there the picture is small, but it is seen (ArenaScreen.cpp, Render).
                if (player && IsNear(player, SeenFrom()))
                    watchers.emplace_back(player, &listener);
                else
                    listener.Watches = false;
            }
        }
        else
            for (auto& [guid, listener] : _listeners)
                listener.Watches = false;

        // Who has just come hears it from the beginning, before the news.
        for (auto& [player, listener] : watchers)
        {
            if (listener->Watches)
                continue;

            listener->Watches = true;
            for (std::string const& line : ArenaLive::Everything())
                SendLine(player, "SCREEN:" + line);
        }

        for (std::string const& line : ArenaLive::Look(!watchers.empty(), MAP_ID, Place(), SeenFrom()))
            for (auto& [player, listener] : watchers)
                SendLine(player, "SCREEN:" + line);
    }

    uint32 _untilLook = 0;
    uint32 _untilLive = 0;
};

class custom_arena_screen_player : public PlayerScript
{
public:
    custom_arena_screen_player() : PlayerScript("custom_arena_screen_player") { }

    void OnLogout(Player* player) override
    {
        _listeners.erase(player->GetGUID());
    }
};

// .arenascreen                  what is on and what comes, with who paid for it
// .arenascreen move <n> <to>    the n-th to another place; to 1: at once. With .gm on
// .arenascreen remove <n>       takes the n-th out; 1 is the one on the screen
// .arenascreen block <n>        the same, and nobody can show that video again
// .arenascreen unblock <video>  the 11 letters of its address
// .arenascreen next             another live fight, while no video is on
// .arenascreen show <player>    what he is in, or he alone, for a minute and a half
// .arenascreen replay <number>  the end of a saved arena match, while no video is on; without a number which there are
// Who paid for what remove and block take out gets the gold back.
class custom_arena_screen_commandscript : public CommandScript
{
public:
    custom_arena_screen_commandscript() : CommandScript("custom_arena_screen_commandscript") { }

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable screenCommandTable =
        {
            { "move",    HandleMove,    rbac::RBAC_PERM_COMMAND_MUTE, Console::Yes },
            { "remove",  HandleRemove,  rbac::RBAC_PERM_COMMAND_MUTE, Console::Yes },
            { "block",   HandleBlock,   rbac::RBAC_PERM_COMMAND_MUTE, Console::Yes },
            { "unblock", HandleUnblock, rbac::RBAC_PERM_COMMAND_MUTE, Console::Yes },
            { "next",    HandleNext,    rbac::RBAC_PERM_COMMAND_MUTE, Console::Yes },
            { "show",    HandlePerson,  rbac::RBAC_PERM_COMMAND_MUTE, Console::Yes },
            { "replay",  HandleReplay,  rbac::RBAC_PERM_COMMAND_MUTE, Console::Yes },
            { "",        HandleShow,    rbac::RBAC_PERM_COMMAND_MUTE, Console::Yes },
        };
        static ChatCommandTable commandTable =
        {
            { "arenascreen", screenCommandTable },
        };
        return commandTable;
    }

    static bool HandleShow(ChatHandler* handler)
    {
        if (_queue.empty() && Enabled() && !ArenaLive::Title().empty())
            handler->SendSysMessage(("On now: " + ArenaLive::Title()).c_str());
        else if (_queue.empty())
            handler->SendSysMessage(Enabled() ? "Nothing is on the big screen." : "The big screen is off (Centurion.ArenaScreen.Enable).");

        uint32 n = 0;
        for (Video const& video : _queue)
            handler->SendSysMessage(Trinity::StringFormat("{}. {} ({}) by {}, {}", ++n, video.Title, Clock(video.Length),
                video.OwnerName, video.Code).c_str());

        return true;
    }

    static bool HandleNext(ChatHandler* handler)
    {
        ArenaLive::Next();
        handler->SendSysMessage("Something else comes on, if there is anything.");
        return true;
    }

    static bool HandlePerson(ChatHandler* handler, Trinity::ChatCommands::PlayerIdentifier who)
    {
        Player const* player = who.GetConnectedPlayer();
        if (!player || !ArenaLive::Show(player))
            return Refuse(handler, "Nobody can see that player.");

        handler->SendSysMessage(("The screen goes to " + who.GetName() + ", if no video is on and somebody watches.").c_str());
        return true;
    }

    static bool HandleReplay(ChatHandler* handler, Optional<uint32> replay)
    {
        if (!replay)
        {
            handler->SendSysMessage(Trinity::StringFormat("{} saved matches can be shown.", ArenaFilms::List().size()).c_str());
            for (ArenaFilms::Saved const& saved : ArenaFilms::List())
                handler->SendSysMessage(Trinity::StringFormat("{}: {} ({}), {}, {}", saved.Id, saved.Names, Clock(saved.Length / IN_MILLISECONDS), saved.Arena, saved.Day).c_str());
            return true;
        }

        if (!ArenaLive::ShowReplay(*replay))
            return Refuse(handler, "There is no such replay, see .arenascreen replay.");

        handler->SendSysMessage("It comes on next, if no video is on and somebody watches.");
        return true;
    }

    static bool HandleMove(ChatHandler* handler, uint32 n, uint32 to)
    {
        if (handler->GetSession() && !handler->GetSession()->GetPlayer()->IsGameMaster())
            return Refuse(handler, "Only with .gm on.");

        if (!n || n > _queue.size() || !to || to > _queue.size())
            return Refuse(handler, "There is no such place, see .arenascreen.");

        Move(n - 1, to - 1);
        return HandleShow(handler);
    }

    static bool HandleRemove(ChatHandler* handler, uint32 n)
    {
        return Take(handler, n, false);
    }

    static bool HandleBlock(ChatHandler* handler, uint32 n)
    {
        return Take(handler, n, true);
    }

    static bool HandleUnblock(ChatHandler* handler, std::string code)
    {
        if (!_blocked.erase(code))
            return Refuse(handler, "That video is not blocked.");

        CharacterDatabase.Execute(Trinity::StringFormat("DELETE FROM arena_screen_block WHERE video = '{}'", code).c_str());
        handler->SendSysMessage("Players can show it again.");
        return true;
    }

private:
    static bool Refuse(ChatHandler* handler, char const* why)
    {
        handler->SendSysMessage(why);
        handler->SetSentErrorMessage(true);
        return false;
    }

    static bool Take(ChatHandler* handler, uint32 n, bool block)
    {
        if (!n || n > _queue.size())
            return Refuse(handler, "There is no such video, see .arenascreen.");

        Video const video = _queue[n - 1];
        Remove(n - 1, true);
        if (block)
        {
            // Every other copy in the queue goes too.
            for (size_t i = _queue.size(); i--;)
                if (_queue[i].Code == video.Code)
                    Remove(i, true);

            _blocked.insert(video.Code);
            CharacterDatabase.Execute(Trinity::StringFormat("INSERT IGNORE INTO arena_screen_block (video) VALUES ('{}')", video.Code).c_str());
        }

        handler->SendSysMessage(Trinity::StringFormat("{} {} by {}.{}", block ? "Blocked" : "Removed", video.Title, video.OwnerName,
            video.Paid ? " They get " + Coins(video.Paid) + " back." : "").c_str());
        return true;
    }
};

void AddSC_custom_arena_screen()
{
    AddonRequestRoutes::Register("SCREEN", &HandleRequest);
    ArenaLive::Register();
    new npc_arena_screen();
    new custom_arena_screen_world();
    new custom_arena_screen_player();
    new custom_arena_screen_commandscript();
}
