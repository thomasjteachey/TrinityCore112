/*
 * Centurion: gear paint. See GearPaint.h.
 *
 * What travels. <slot> is an equipment slot, <item> the item's guid, <key> the CRC of a painting's text, which stands
 * for the painting:
 *   CCGAMEREQ  PAINT:HI:2                                         after every map load
 *              PAINT:GET:<player>:<slot>:<key>                    a painting the client does not have yet
 *              PAINT:PUT:<slot>:<item>:<offset>:<length>:<text>   new paint for a worn item; length 0: none any more
 *              PAINT:BUY:<count>                                  that was all, for so many items: takes the price
 *   CCGAME     PAINT:ON:3
 *              PAINT:SEE:<player>:<slot>:<item>:<key>             draw what this player wears there so; key 0: clean
 *              PAINT:HIDE:<player>                                all of it clean
 *              PAINT:DATA:<key>:<offset>:<length>:<text>
 *              PAINT:OPEN:<price>:<has it>:<token name>           from the transmogrifier's menu
 *              PAINT:SAVED
 *              PAINT:NO:<off|far|poor|moved|bad>
 * A client that says HI:1 painted characters and not items: it is told nothing.
 */

#include "GearPaint.h"
#include "Chat.h"
#include "Config.h"
#include "Creature.h"
#include "DatabaseEnv.h"
#include "Item.h"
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
#include <array>
#include <map>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <zlib.h>

namespace
{
    constexpr size_t MAX_TEXT = 16004;      // 12000 bytes as text; the client keeps to it
    constexpr size_t PIECE = 2000;          // the client reads lines of up to 3000
    constexpr uint32 LOOK = 50;             // ms: who wears what
    constexpr uint32 SCAN = 500;            // ms: who sees whom

    struct Painting
    {
        std::string Text;
        uint32 Key = 0;
    };

    struct Worn
    {
        uint32 Item = 0;                    // 0: nothing painted there
        std::shared_ptr<Painting const> Paint;
    };

    struct Wearer
    {
        std::array<Worn, EQUIPMENT_SLOT_END> Slots;
        GuidUnorderedSet Told;              // whose client draws it now
    };

    struct Upload
    {
        uint32 Item = 0;
        size_t Length = 0;
        std::string Text;
    };

    struct Note
    {
        enum Kind : uint8 { OPEN, WASH, WIPE } What;
        ObjectGuid Player;
        ObjectGuid Transmogrifier;
    };

    std::unordered_map<ObjectGuid, Wearer> _wearers;                    // online, with paint on
    std::unordered_map<ObjectGuid, std::map<uint8, Upload>> _uploads;   // by slot
    std::unordered_map<ObjectGuid, ObjectGuid> _opened;                 // at which transmogrifier they paint
    bool _loaded = false;
    uint32 _untilLook = 0;
    uint32 _untilScan = 0;

    // Read or written by map threads too.
    std::mutex _lock;
    std::vector<Note> _notes;
    GuidUnorderedSet _listeners;                                        // whose client said HI
    // Every painted item there is, also those in a mail, an auction or a bank. Written on the world thread alone.
    std::unordered_map<uint32, std::shared_ptr<Painting const>> _items;

    bool Enabled()
    {
        return sConfigMgr->GetBoolDefault("Centurion.GearPaint.Enable", false, true) && Trinity::Transmog::IsEnabled();
    }

    bool CanBePainted(uint8 slot)
    {
        switch (slot)
        {
            case EQUIPMENT_SLOT_HEAD:
            case EQUIPMENT_SLOT_SHOULDERS:
            case EQUIPMENT_SLOT_BODY:
            case EQUIPMENT_SLOT_CHEST:
            case EQUIPMENT_SLOT_WAIST:
            case EQUIPMENT_SLOT_LEGS:
            case EQUIPMENT_SLOT_FEET:
            case EQUIPMENT_SLOT_WRISTS:
            case EQUIPMENT_SLOT_HANDS:
            case EQUIPMENT_SLOT_BACK:
            case EQUIPMENT_SLOT_MAINHAND:
            case EQUIPMENT_SLOT_OFFHAND:
            case EQUIPMENT_SLOT_RANGED:
            case EQUIPMENT_SLOT_TABARD:
                return true;
            default:
                return false;
        }
    }

    uint32 ItemIn(Player const* player, uint8 slot)
    {
        Item const* item = CanBePainted(slot) ? player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot) : nullptr;
        return item ? uint32(item->GetGUID().GetCounter()) : 0;
    }

    std::shared_ptr<Painting const> PaintOn(uint32 item)
    {
        auto const itr = _items.find(item);
        return item && itr != _items.end() ? itr->second : nullptr;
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

    void SendSee(Player* viewer, ObjectGuid owner, uint8 slot, Worn const& worn)
    {
        SendLine(viewer, Trinity::StringFormat("SEE:{}:{}:{}:{}", owner.GetCounter(), slot, worn.Item, worn.Paint ? worn.Paint->Key : 0));
    }

    void Hide(ObjectGuid owner, Wearer& wearer)
    {
        for (ObjectGuid const& guid : wearer.Told)
            if (Player* viewer = ObjectAccessor::FindConnectedPlayer(guid))
                SendLine(viewer, Trinity::StringFormat("HIDE:{}", owner.GetCounter()));

        wearer.Told.clear();
    }

    void Forget(ObjectGuid guid)
    {
        auto const itr = _wearers.find(guid);
        if (itr == _wearers.end())
            return;

        Hide(guid, itr->second);
        _wearers.erase(itr);
    }

    void Spread(Player const* owner, Wearer& wearer)
    {
        for (auto itr = wearer.Told.begin(); itr != wearer.Told.end();)
        {
            Player* viewer = ObjectAccessor::FindConnectedPlayer(*itr);
            if (viewer && CanSee(viewer, owner))
            {
                ++itr;
                continue;
            }

            if (viewer)
                SendLine(viewer, Trinity::StringFormat("HIDE:{}", owner->GetGUID().GetCounter()));

            itr = wearer.Told.erase(itr);
        }

        if (!owner->IsInWorld() || !owner->IsTransmogEnabled())
            return;

        for (MapReference const& ref : owner->GetMap()->GetPlayers())
            if (Player* viewer = ref.GetSource())
                if (!wearer.Told.count(viewer->GetGUID()) && CanSee(viewer, owner) && IsListening(viewer->GetGUID()))
                {
                    for (uint8 slot = 0; slot < EQUIPMENT_SLOT_END; ++slot)
                        if (wearer.Slots[slot].Paint)
                            SendSee(viewer, owner->GetGUID(), slot, wearer.Slots[slot]);

                    wearer.Told.insert(viewer->GetGUID());
                }
    }

    // What this player has on now, told to those who see them at once: another helmet must not wear the last one's paint.
    void Look(Player const* player)
    {
        auto itr = _wearers.find(player->GetGUID());
        bool painted = false;
        for (uint8 slot = 0; slot < EQUIPMENT_SLOT_END; ++slot)
        {
            Worn now;
            now.Paint = PaintOn(ItemIn(player, slot));
            if (now.Paint)
            {
                now.Item = ItemIn(player, slot);
                painted = true;
                if (itr == _wearers.end())
                    itr = _wearers.emplace(player->GetGUID(), Wearer()).first;
            }

            if (itr == _wearers.end())
                continue;

            Worn& worn = itr->second.Slots[slot];
            if (worn.Item == now.Item && worn.Paint == now.Paint)
                continue;

            worn = now;
            for (ObjectGuid const& guid : itr->second.Told)
                if (Player* viewer = ObjectAccessor::FindConnectedPlayer(guid))
                    SendSee(viewer, player->GetGUID(), slot, worn);
        }

        if (!painted)
            Forget(player->GetGUID());
    }

    // An empty text: the item is clean again.
    void Set(uint32 item, std::string text)
    {
        if (text.empty())
        {
            CharacterDatabase.Execute(Trinity::StringFormat("DELETE FROM item_gear_paint WHERE item = {}", item).c_str());
            std::lock_guard<std::mutex> lock(_lock);
            _items.erase(item);
            return;
        }

        // Only letters, digits and + / = are in it, see Put.
        CharacterDatabase.Execute(Trinity::StringFormat(
            "REPLACE INTO item_gear_paint (item, painted, painting) VALUES ({}, UNIX_TIMESTAMP(), '{}')", item, text).c_str());
        auto painting = std::make_shared<Painting>();
        painting->Key = uint32(crc32(0, reinterpret_cast<Bytef const*>(text.data()), uInt(text.size())));
        painting->Text = std::move(text);
        std::lock_guard<std::mutex> lock(_lock);
        _items[item] = std::move(painting);
    }

    void DoOpen(Player* player, ObjectGuid transmogrifier)
    {
        _opened[player->GetGUID()] = transmogrifier;
        _uploads.erase(player->GetGUID());
        uint32 const price = Trinity::Transmog::GetTokenEntry() ? Trinity::Transmog::GetTokenCost() : 0;
        SendLine(player, Trinity::StringFormat("OPEN:{}:{}:{}", price,
            Trinity::Transmog::HasEnoughTokens(player) ? 1 : 0, Trinity::Transmog::GetTokenName()));
    }

    void DoWash(ObjectGuid guid, bool all)
    {
        Player const* player = ObjectAccessor::FindConnectedPlayer(guid);
        if (player)
            for (uint8 slot = 0; slot < EQUIPMENT_SLOT_END; ++slot)
                if (uint32 const item = ItemIn(player, slot); PaintOn(item))
                    Set(item, "");

        // The game master's sponge also takes what is in the bags and the bank, as last saved.
        if (all)
            if (QueryResult carried = CharacterDatabase.Query(Trinity::StringFormat(
                "SELECT ci.item FROM character_inventory ci JOIN item_gear_paint p ON p.item = ci.item WHERE ci.guid = {}", guid.GetCounter()).c_str()))
                do
                    Set((*carried)[0].GetUInt32(), "");
                while (carried->NextRow());

        if (player)
            Look(player);
    }

    void Put(Player* player, std::string_view argument)
    {
        std::array<uint32, 4> numbers;      // slot, item, offset, length
        for (uint32& number : numbers)
        {
            size_t const colon = argument.find(':');
            Optional<uint32> const value = colon == std::string_view::npos ? Optional<uint32>() : Trinity::StringTo<uint32>(argument.substr(0, colon));
            if (!value)
                return;

            number = *value;
            argument.remove_prefix(colon + 1);
        }

        auto const [slot, item, offset, length] = numbers;
        if (!item || slot >= EQUIPMENT_SLOT_END || !CanBePainted(uint8(slot)) || !_opened.count(player->GetGUID()))
            return;

        bool const clean = std::all_of(argument.begin(), argument.end(), [](char c)
        {
            return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '+' || c == '/' || c == '=';
        });

        auto& uploads = _uploads[player->GetGUID()];
        Upload& upload = uploads[uint8(slot)];
        if (!offset)
            upload = { item, length, "" };

        if (!clean || length > MAX_TEXT || item != upload.Item || offset != upload.Text.size() || length != upload.Length ||
            argument.empty() != !length || offset + argument.size() > length)
        {
            _uploads.erase(player->GetGUID());  // BUY will miss it
            return;
        }

        upload.Text += argument;
    }

    // Why this player cannot buy what they sent, or nullptr when it is theirs.
    char const* Buy(Player* player, std::map<uint8, Upload>& uploads, size_t count)
    {
        if (!Enabled() || !player->IsTransmogEnabled())
            return "off";

        auto const opened = _opened.find(player->GetGUID());
        if (opened == _opened.end() || !player->IsAlive() || !player->GetNPCIfCanInteractWith(opened->second, UNIT_NPC_FLAG_GOSSIP))
            return "far";

        if (!count || uploads.size() != count)
            return "bad";

        bool costs = false;                 // washing is free, and so is what looks so already
        for (auto const& [slot, upload] : uploads)
        {
            if (upload.Text.size() != upload.Length)
                return "bad";

            if (ItemIn(player, slot) != upload.Item)
                return "moved";

            std::shared_ptr<Painting const> const old = PaintOn(upload.Item);
            costs |= !upload.Text.empty() && (!old || old->Text != upload.Text);
        }

        if (costs && !Trinity::Transmog::TakeTokens(player))
            return "poor";

        for (auto& [slot, upload] : uploads)
        {
            std::shared_ptr<Painting const> const old = PaintOn(upload.Item);
            if (old ? old->Text == upload.Text : upload.Text.empty())
                continue;

            TC_LOG_DEBUG("entities.player", "GearPaint: {} painted item {} in slot {}, {} letters", player->GetGUID().ToString(), upload.Item, slot, upload.Text.size());
            Set(upload.Item, std::move(upload.Text));
        }

        return nullptr;
    }

    void HandleBuy(Player* player, std::string_view argument)
    {
        std::map<uint8, Upload> uploads;
        if (auto const itr = _uploads.find(player->GetGUID()); itr != _uploads.end())
        {
            uploads = std::move(itr->second);
            _uploads.erase(itr);
        }

        if (char const* why = Buy(player, uploads, Trinity::StringTo<uint32>(argument).value_or(0)))
        {
            SendLine(player, Trinity::StringFormat("NO:{}", why));
            return;
        }

        Look(player);
        if (auto const itr = _wearers.find(player->GetGUID()); itr != _wearers.end())
            Spread(player, itr->second);

        SendLine(player, "SAVED");
    }

    void Get(Player* player, std::string_view argument)
    {
        size_t const first = argument.find(':');
        size_t const second = first == std::string_view::npos ? first : argument.find(':', first + 1);
        if (second == std::string_view::npos)
            return;

        Optional<uint32> const owner = Trinity::StringTo<uint32>(argument.substr(0, first));
        Optional<uint32> const slot = Trinity::StringTo<uint32>(argument.substr(first + 1, second - first - 1));
        Optional<uint32> const key = Trinity::StringTo<uint32>(argument.substr(second + 1));
        if (!owner || !slot || *slot >= EQUIPMENT_SLOT_END || !key)
            return;

        // Only what this client was told to draw.
        auto const itr = _wearers.find(ObjectGuid::Create<HighGuid::Player>(*owner));
        if (itr == _wearers.end() || !itr->second.Told.count(player->GetGUID()))
            return;

        std::shared_ptr<Painting const> const paint = itr->second.Slots[*slot].Paint;
        if (!paint || paint->Key != *key)
            return;                         // changed meanwhile: the client has heard of the new one

        for (size_t offset = 0; offset < paint->Text.size(); offset += PIECE)
            SendLine(player, Trinity::StringFormat("DATA:{}:{}:{}:{}", *key, offset, paint->Text.size(), paint->Text.substr(offset, PIECE)));
    }

    // The client has just loaded a map and knows of nobody's paint.
    void Hello(Player* player, std::string_view version)
    {
        if (Trinity::StringTo<uint32>(version).value_or(0) < 2)
            return;

        {
            std::lock_guard<std::mutex> lock(_lock);
            _listeners.insert(player->GetGUID());
        }

        for (auto& [guid, wearer] : _wearers)
            wearer.Told.erase(player->GetGUID());

        SendLine(player, "ON:3");
    }
}

GearPaint::Offer GearPaint::GetOffer(Player const* player)
{
    if (!Enabled() || !player->IsTransmogEnabled())
        return Offer::None;

    std::lock_guard<std::mutex> lock(_lock);
    if (!_listeners.count(player->GetGUID()))
        return Offer::None;

    for (uint8 slot = 0; slot < EQUIPMENT_SLOT_END; ++slot)
        if (PaintOn(ItemIn(player, slot)))
            return Offer::PaintOrWash;

    return Offer::Paint;
}

void GearPaint::Open(Player const* player, Creature const* transmogrifier)
{
    std::lock_guard<std::mutex> lock(_lock);
    _notes.push_back({ Note::OPEN, player->GetGUID(), transmogrifier->GetGUID() });
}

void GearPaint::Wash(ObjectGuid player, bool all)
{
    std::lock_guard<std::mutex> lock(_lock);
    _notes.push_back({ all ? Note::WIPE : Note::WASH, player, ObjectGuid::Empty });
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
        Hello(player, argument);
    else if (verb == "GET")
        Get(player, argument);
    else if (verb == "PUT")
        Put(player, argument);
    else if (verb == "BUY")
        HandleBuy(player, argument);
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
        if (note.What != Note::OPEN)
            DoWash(note.Player, note.What == Note::WIPE);
        else if (Player* player = ObjectAccessor::FindConnectedPlayer(note.Player))
            DoOpen(player, note.Transmogrifier);
    }

    if (_untilLook > diff)
        _untilLook -= diff;
    else
    {
        _untilLook = LOOK;
        if (!_items.empty() || !_wearers.empty())
        {
            std::vector<Player const*> players;
            {
                std::shared_lock<std::shared_mutex> lock(*HashMapHolder<Player>::GetLock());
                for (auto const& [guid, player] : ObjectAccessor::GetPlayers())
                    players.push_back(player);
            }

            for (Player const* player : players)
                Look(player);
        }
    }

    if (_untilScan > diff)
    {
        _untilScan -= diff;
        return;
    }

    _untilScan = SCAN;
    for (auto& [guid, wearer] : _wearers)
        if (Player const* owner = ObjectAccessor::FindConnectedPlayer(guid))
            Spread(owner, wearer);
}

void GearPaint::OnConfigLoad(bool reload)
{
    if (_loaded || !sConfigMgr->GetBoolDefault("Centurion.GearPaint.Enable", false, true))
        return;

    _loaded = true;
    CharacterDatabase.DirectExecute("CREATE TABLE IF NOT EXISTS item_gear_paint ("
        "item INT UNSIGNED NOT NULL COMMENT 'item_instance.guid', painted INT UNSIGNED NOT NULL COMMENT 'unix time', "
        "painting TEXT CHARACTER SET ascii COLLATE ascii_bin NOT NULL COMMENT 'see GearPaint.cpp of the Mados client', "
        "PRIMARY KEY (item)) ENGINE=InnoDB");

    // An item that is gone leaves its paint behind; a later item may get its number, but only after a restart.
    if (!reload)
        CharacterDatabase.DirectExecute("DELETE p FROM item_gear_paint p LEFT JOIN item_instance i ON i.guid = p.item WHERE i.guid IS NULL");

    QueryResult result = CharacterDatabase.Query("SELECT item, painting FROM item_gear_paint");
    if (!result)
        return;

    std::lock_guard<std::mutex> lock(_lock);
    do
    {
        Field const* fields = result->Fetch();
        auto painting = std::make_shared<Painting>();
        painting->Text = fields[1].GetString();
        painting->Key = uint32(crc32(0, reinterpret_cast<Bytef const*>(painting->Text.data()), uInt(painting->Text.size())));
        if (!painting->Text.empty() && painting->Text.size() <= MAX_TEXT)
            _items[fields[0].GetUInt32()] = std::move(painting);
    } while (result->NextRow());
    TC_LOG_INFO("server.loading", "GearPaint: {} painted items", _items.size());
}

void GearPaint::OnLogout(Player const* player)
{
    ObjectGuid const guid = player->GetGUID();
    Forget(guid);
    _uploads.erase(guid);
    _opened.erase(guid);
    for (auto& [owner, wearer] : _wearers)
        wearer.Told.erase(guid);

    std::lock_guard<std::mutex> lock(_lock);
    _listeners.erase(guid);
}
