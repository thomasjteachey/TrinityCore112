/*
 * Centurion: gear paint. See GearPaint.h.
 *
 * What travels; <key> is the CRC of a painting's text and stands for the painting:
 *   CCGAMEREQ  PAINT:HI:1                                  after every map load
 *              PAINT:GET:<player>:<key>                    a painting the client does not have yet
 *              PAINT:PUT:<offset>:<length>:<text>          a new one, bought with the last piece
 *   CCGAME     PAINT:ON:2                                  takes paintings of helm, shoulders, cape and weapons too
 *              PAINT:SEE:<player>:<key>                    draw this player so
 *              PAINT:HIDE:<player>                         no more
 *              PAINT:DATA:<key>:<offset>:<length>:<text>
 *              PAINT:OPEN:<price>:<has it>:<token name>    from the transmogrifier's menu
 *              PAINT:SAVED
 *              PAINT:NO:<off|far|poor|bad>
 */

#include "GearPaint.h"
#include "Chat.h"
#include "Config.h"
#include "Creature.h"
#include "DatabaseEnv.h"
#include "Log.h"
#include "Map.h"
#include "MapReference.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "SharedDefines.h"
#include "StringConvert.h"
#include "StringFormat.h"
#include "Transmogrification.h"
#include "UnitDefines.h"
#include "Util.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include <algorithm>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <zlib.h>

namespace
{
    constexpr size_t MAX_TEXT = 32004;      // 24000 bytes as text; the client keeps to it
    constexpr size_t PIECE = 2000;          // the client reads lines of up to 3000
    constexpr uint32 SCAN = 500;            // ms

    struct Painted
    {
        std::string Text;
        uint32 Key = 0;
        GuidUnorderedSet Told;              // whose client draws it now
    };

    struct Upload
    {
        std::string Text;
        size_t Length = 0;
    };

    struct Note
    {
        ObjectGuid Player;
        ObjectGuid Transmogrifier;          // empty: wash
    };

    std::unordered_map<ObjectGuid, Painted> _painted;       // online characters with paint
    std::unordered_map<ObjectGuid, Upload> _uploads;
    std::unordered_map<ObjectGuid, ObjectGuid> _opened;     // at which transmogrifier they paint
    uint32 _untilScan = 0;

    // Read or written by map threads too.
    std::mutex _lock;
    std::vector<Note> _notes;
    GuidUnorderedSet _listeners;                            // whose client said HI
    GuidUnorderedSet _withPaint;                            // the keys of _painted

    bool Enabled()
    {
        return sConfigMgr->GetBoolDefault("Centurion.GearPaint.Enable", false, true) && Trinity::Transmog::IsEnabled();
    }

    void SendLine(Player* player, std::string const& line)
    {
        if (!player->GetSession() || player->GetSession()->IsVirtualSession())
            return;

        WorldPacket data;
        ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER, LANG_ADDON, player->GetGUID(), player->GetGUID(),
            "CCGAME\tPAINT:" + line, 0, player->GetName(), player->GetName());
        player->SendDirectMessage(&data);
    }

    bool IsListening(ObjectGuid guid)
    {
        std::lock_guard<std::mutex> lock(_lock);
        return _listeners.count(guid) != 0;
    }

    // Both have transmog on, as for a transmogrified piece. Nobody hears of a player their client does not
    // have: that would give away the stealthed.
    bool CanSee(Player const* viewer, Player const* owner)
    {
        return Enabled() && owner->IsTransmogEnabled() && viewer->IsTransmogEnabled() &&
            viewer->IsInWorld() && owner->IsInWorld() && viewer->GetMap() == owner->GetMap() && viewer->HaveAtClient(owner);
    }

    void Hide(ObjectGuid owner, Painted& painted)
    {
        for (ObjectGuid const& guid : painted.Told)
            if (Player* viewer = ObjectAccessor::FindConnectedPlayer(guid))
                SendLine(viewer, Trinity::StringFormat("HIDE:{}", owner.GetCounter()));

        painted.Told.clear();
    }

    void Spread(Player const* owner, Painted& painted)
    {
        for (auto itr = painted.Told.begin(); itr != painted.Told.end();)
        {
            Player* viewer = ObjectAccessor::FindConnectedPlayer(*itr);
            if (viewer && CanSee(viewer, owner))
            {
                ++itr;
                continue;
            }

            if (viewer)
                SendLine(viewer, Trinity::StringFormat("HIDE:{}", owner->GetGUID().GetCounter()));

            itr = painted.Told.erase(itr);
        }

        if (!owner->IsInWorld() || !owner->IsTransmogEnabled())
            return;

        for (MapReference const& ref : owner->GetMap()->GetPlayers())
            if (Player* viewer = ref.GetSource())
                if (!painted.Told.count(viewer->GetGUID()) && CanSee(viewer, owner) && IsListening(viewer->GetGUID()))
                {
                    SendLine(viewer, Trinity::StringFormat("SEE:{}:{}", owner->GetGUID().GetCounter(), painted.Key));
                    painted.Told.insert(viewer->GetGUID());
                }
    }

    void Set(ObjectGuid guid, std::string text)
    {
        Painted& painted = _painted[guid];
        Hide(guid, painted);
        painted.Key = uint32(crc32(0, reinterpret_cast<Bytef const*>(text.data()), uInt(text.size())));
        painted.Text = std::move(text);

        std::lock_guard<std::mutex> lock(_lock);
        _withPaint.insert(guid);
    }

    void Forget(ObjectGuid guid)
    {
        auto const itr = _painted.find(guid);
        if (itr != _painted.end())
        {
            Hide(guid, itr->second);
            _painted.erase(itr);
        }

        std::lock_guard<std::mutex> lock(_lock);
        _withPaint.erase(guid);
    }

    void DoOpen(Player* player, ObjectGuid transmogrifier)
    {
        _opened[player->GetGUID()] = transmogrifier;
        _uploads.erase(player->GetGUID());
        uint32 const price = Trinity::Transmog::GetTokenEntry() ? Trinity::Transmog::GetTokenCost() : 0;
        SendLine(player, Trinity::StringFormat("OPEN:{}:{}:{}", price,
            Trinity::Transmog::HasEnoughTokens(player) ? 1 : 0, Trinity::Transmog::GetTokenName()));
    }

    void DoWash(ObjectGuid guid)
    {
        CharacterDatabase.Execute(Trinity::StringFormat("DELETE FROM character_gear_paint WHERE guid = {}", guid.GetCounter()).c_str());
        Forget(guid);
    }

    // Why this player cannot buy a painting now, or nullptr. Takes the price as the last thing.
    char const* Refusal(Player* player)
    {
        if (!Enabled() || !player->IsTransmogEnabled())
            return "off";

        auto const opened = _opened.find(player->GetGUID());
        if (opened == _opened.end() || !player->IsAlive() || !player->GetNPCIfCanInteractWith(opened->second, UNIT_NPC_FLAG_GOSSIP))
            return "far";

        return Trinity::Transmog::TakeTokens(player) ? nullptr : "poor";
    }

    void Put(Player* player, std::string_view argument)
    {
        size_t const first = argument.find(':');
        size_t const second = first == std::string_view::npos ? first : argument.find(':', first + 1);
        if (second == std::string_view::npos)
            return;

        Optional<uint32> const offset = Trinity::StringTo<uint32>(argument.substr(0, first));
        Optional<uint32> const length = Trinity::StringTo<uint32>(argument.substr(first + 1, second - first - 1));
        std::string_view const text = argument.substr(second + 1);
        if (!offset || !length || !*length || *length > MAX_TEXT || !_opened.count(player->GetGUID()))
            return;

        bool const clean = std::all_of(text.begin(), text.end(), [](char c)
        {
            return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '+' || c == '/' || c == '=';
        });

        Upload& upload = _uploads[player->GetGUID()];
        if (!*offset)
        {
            upload.Text.clear();
            upload.Length = *length;
        }

        if (!clean || text.empty() || *offset != upload.Text.size() || *length != upload.Length || upload.Text.size() + text.size() > upload.Length)
        {
            _uploads.erase(player->GetGUID());
            SendLine(player, "NO:bad");
            return;
        }

        upload.Text += text;
        if (upload.Text.size() < upload.Length)
            return;

        std::string whole = std::move(upload.Text);
        _uploads.erase(player->GetGUID());
        auto const old = _painted.find(player->GetGUID());
        if (old == _painted.end() || old->second.Text != whole)     // the same again is free
        {
            if (char const* why = Refusal(player))
            {
                SendLine(player, Trinity::StringFormat("NO:{}", why));
                return;
            }

            // Only letters, digits and + / = are in it, see above.
            CharacterDatabase.Execute(Trinity::StringFormat(
                "REPLACE INTO character_gear_paint (guid, painted, painting) VALUES ({}, UNIX_TIMESTAMP(), '{}')",
                player->GetGUID().GetCounter(), whole).c_str());
            TC_LOG_DEBUG("entities.player", "GearPaint: {} saved a painting of {} letters", player->GetGUID().ToString(), whole.size());
            Set(player->GetGUID(), std::move(whole));
        }

        SendLine(player, "SAVED");
        Spread(player, _painted[player->GetGUID()]);
    }

    void Get(Player* player, std::string_view argument)
    {
        size_t const colon = argument.find(':');
        if (colon == std::string_view::npos)
            return;

        Optional<uint32> const owner = Trinity::StringTo<uint32>(argument.substr(0, colon));
        Optional<uint32> const key = Trinity::StringTo<uint32>(argument.substr(colon + 1));
        if (!owner || !key)
            return;

        // Only what this client was told to draw.
        auto const itr = _painted.find(ObjectGuid::Create<HighGuid::Player>(*owner));
        if (itr == _painted.end() || itr->second.Key != *key || !itr->second.Told.count(player->GetGUID()))
            return;

        std::string const& text = itr->second.Text;
        for (size_t offset = 0; offset < text.size(); offset += PIECE)
            SendLine(player, Trinity::StringFormat("DATA:{}:{}:{}:{}", *key, offset, text.size(), text.substr(offset, PIECE)));
    }

    // The client has just loaded a map and knows of nobody's paint.
    void Hello(Player* player)
    {
        {
            std::lock_guard<std::mutex> lock(_lock);
            _listeners.insert(player->GetGUID());
        }

        for (auto& [guid, painted] : _painted)
            painted.Told.erase(player->GetGUID());

        SendLine(player, "ON:2");
    }
}

GearPaint::Offer GearPaint::GetOffer(Player const* player)
{
    if (!Enabled() || !player->IsTransmogEnabled())
        return Offer::None;

    std::lock_guard<std::mutex> lock(_lock);
    if (!_listeners.count(player->GetGUID()))
        return Offer::None;

    return _withPaint.count(player->GetGUID()) ? Offer::PaintOrWash : Offer::Paint;
}

void GearPaint::Open(Player const* player, Creature const* transmogrifier)
{
    std::lock_guard<std::mutex> lock(_lock);
    _notes.push_back({ player->GetGUID(), transmogrifier->GetGUID() });
}

void GearPaint::Wash(ObjectGuid player)
{
    std::lock_guard<std::mutex> lock(_lock);
    _notes.push_back({ player, ObjectGuid::Empty });
}

void GearPaint::HandleRequest(Player* player, std::string_view argument)
{
    if (!player || !player->GetSession() || !Enabled())
        return;

    size_t const colon = argument.find(':');
    if (colon == std::string_view::npos)
        return;

    std::string_view const verb = argument.substr(0, colon);
    argument.remove_prefix(colon + 1);
    if (verb == "HI")
        Hello(player);
    else if (verb == "GET")
        Get(player, argument);
    else if (verb == "PUT")
        Put(player, argument);
}

void GearPaint::Update(uint32 diff)
{
    std::vector<Note> notes;
    {
        std::lock_guard<std::mutex> lock(_lock);
        notes.swap(_notes);
    }

    for (Note const& note : notes)
    {
        if (note.Transmogrifier.IsEmpty())
            DoWash(note.Player);
        else if (Player* player = ObjectAccessor::FindConnectedPlayer(note.Player))
            DoOpen(player, note.Transmogrifier);
    }

    if (_untilScan > diff)
    {
        _untilScan -= diff;
        return;
    }

    _untilScan = SCAN;
    for (auto& [guid, painted] : _painted)
        if (Player const* owner = ObjectAccessor::FindConnectedPlayer(guid))
            Spread(owner, painted);
}

void GearPaint::OnConfigLoad()
{
    if (sConfigMgr->GetBoolDefault("Centurion.GearPaint.Enable", false, true))
        CharacterDatabase.DirectExecute("CREATE TABLE IF NOT EXISTS character_gear_paint ("
            "guid INT UNSIGNED NOT NULL, painted INT UNSIGNED NOT NULL COMMENT 'unix time', "
            "painting MEDIUMTEXT CHARACTER SET ascii COLLATE ascii_bin NOT NULL COMMENT 'see GearPaint.cpp of the Mados client', "
            "PRIMARY KEY (guid)) ENGINE=InnoDB");
}

void GearPaint::OnLogin(Player* player)
{
    if (!player->GetSession() || player->GetSession()->IsVirtualSession() || !sConfigMgr->GetBoolDefault("Centurion.GearPaint.Enable", false, true))
        return;

    player->GetSession()->GetQueryProcessor().AddCallback(CharacterDatabase.AsyncQuery(
        Trinity::StringFormat("SELECT painting FROM character_gear_paint WHERE guid = {}", player->GetGUID().GetCounter()).c_str())
        .WithCallback([guid = player->GetGUID()](QueryResult result)
    {
        if (result && ObjectAccessor::FindConnectedPlayer(guid))
        {
            std::string text = (*result)[0].GetString();
            if (!text.empty() && text.size() <= MAX_TEXT)
                Set(guid, std::move(text));
        }
    }));
}

void GearPaint::OnLogout(Player const* player)
{
    ObjectGuid const guid = player->GetGUID();
    Forget(guid);
    _uploads.erase(guid);
    _opened.erase(guid);
    for (auto& [owner, painted] : _painted)
        painted.Told.erase(guid);

    std::lock_guard<std::mutex> lock(_lock);
    _listeners.erase(guid);
}

void GearPaint::OnDelete(ObjectGuid player)
{
    if (sConfigMgr->GetBoolDefault("Centurion.GearPaint.Enable", false, true))
        DoWash(player);
}
