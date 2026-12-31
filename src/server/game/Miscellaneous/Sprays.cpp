/*
 * Centurion: sprays. See Sprays.h.
 *
 * What travels (x, y, z in yards on the map; the normal points away from the wall or ground):
 *   CCGAMEREQ  SPRAY:HI:<protocol>                                       after every map load, until OWN answers
 *              SPRAY:PUT:<emblem>:<x>:<y>:<z>:<nx>:<ny>:<nz>:<turn>
 *   CCGAME     SPRAY:ADD:<id>:<mine>:<emblem>:<x>:<y>:<z>:<nx>:<ny>:<nz>:<turn>:<age ms>:<left ms>
 *              SPRAY:DEL:<id>
 *              SPRAY:NO:<soon|dead|hidden|far|here|locked>
 *              SPRAY:OWN:0:<count>                 forget the icons known to be won, there are <count>
 *              SPRAY:OWN:<icon>:<hex>              won icons from <icon> on, a bit each, lowest bit first
 *              SPRAY:GOT:<icon>:<count>            one more, out of a box
 */

#include "Sprays.h"
#include "Battleground.h"
#include "Chat.h"
#include "Config.h"
#include "DatabaseEnv.h"
#include "Item.h"
#include "Log.h"
#include "Map.h"
#include "MapManager.h"
#include "ObjectAccessor.h"
#include "ObjectGuid.h"
#include "Player.h"
#include "Random.h"
#include "SharedDefines.h"
#include "StringConvert.h"
#include "StringFormat.h"
#include "Timer.h"
#include "Util.h"
#include "World.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include "WorldStatePackets.h"
#include <G3D/Vector3.h>
#include <algorithm>
#include <array>
#include <bitset>
#include <cmath>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace
{
    // How far away a spray is worth telling about; the client stops drawing it there too.
    constexpr float SEEN_FROM = 100.0f;
    // AreaCap counts the sprays this near to each other.
    constexpr float AREA = 20.0f;
    // The camera may look past the player at a spot a little further than their arm reaches.
    constexpr float RANGE_SLACK = 1.0f;

    struct Spray
    {
        uint32 Id = 0;
        ObjectGuid Owner;
        uint32 MapId = 0;
        uint32 InstanceId = 0;
        uint32 PhaseMask = 0;
        uint32 Emblem = 0;
        G3D::Vector3 At;
        G3D::Vector3 Normal;
        float Turn = 0.0f;
        uint32 Born = 0;            // getMSTime()
        uint32 Life = 0;            // milliseconds
        GuidUnorderedSet Told;      // who has it on their client
    };

    // The icons an account has won.
    struct Album
    {
        std::bitset<Sprays::ICONS> Won;
        bool Loaded = false;
    };

    std::unordered_map<uint32, Album> _albums;              // by account, kept from its first login on
    std::vector<Spray> _sprays;                             // oldest first
    std::unordered_map<ObjectGuid, uint32> _lastSpray;      // when each player last sprayed
    std::unordered_map<ObjectGuid, uint32> _listeners;      // whose client said HI, and when
    std::vector<std::pair<ObjectGuid, ObjectGuid>> _boxes;  // player and box, waiting to be opened
    std::mutex _boxesLock;                                  // the only thing here that map threads touch
    uint32 _nextId = 1;
    uint32 _untilScan = 0;

    bool Enabled()
    {
        return sConfigMgr->GetBoolDefault("Centurion.Sprays.Enable", false, true);
    }

    uint32 CooldownSeconds()
    {
        return uint32(std::clamp(sConfigMgr->GetIntDefault("Centurion.Sprays.Cooldown", 5, true), 0, 600));
    }

    uint32 DurationSeconds()
    {
        return uint32(std::clamp(sConfigMgr->GetIntDefault("Centurion.Sprays.Duration", 180, true), 5, 3600));
    }

    float Range()
    {
        return std::clamp(sConfigMgr->GetFloatDefault("Centurion.Sprays.Range", 12.0f, true), 2.0f, 40.0f);
    }

    size_t AreaCap()
    {
        return size_t(std::clamp(sConfigMgr->GetIntDefault("Centurion.Sprays.AreaCap", 12, true), 1, 100));
    }

    uint32 BoxItem()
    {
        return uint32(std::max(sConfigMgr->GetIntDefault("Centurion.Sprays.BoxItem", 35721, true), 0));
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

    void Tell(Player* player, Spray& spray)
    {
        uint32 const age = std::min(GetMSTimeDiffToNow(spray.Born), spray.Life);
        SendLine(player, Trinity::StringFormat("SPRAY:ADD:{}:{}:{}:{:.2f}:{:.2f}:{:.2f}:{:.3f}:{:.3f}:{:.3f}:{:.3f}:{}:{}",
            spray.Id, player->GetGUID() == spray.Owner ? 1 : 0, spray.Emblem, spray.At.x, spray.At.y, spray.At.z,
            spray.Normal.x, spray.Normal.y, spray.Normal.z, spray.Turn, age, spray.Life - age));
        spray.Told.insert(player->GetGUID());
    }

    // Takes a spray off every client that has it. One that ran out is not worth a message: the client
    // knows the time.
    void Withdraw(Spray const& spray)
    {
        for (ObjectGuid const& guid : spray.Told)
            if (Player* player = ObjectAccessor::FindConnectedPlayer(guid))
                SendLine(player, Trinity::StringFormat("SPRAY:DEL:{}", spray.Id));
    }

    bool CanSee(Player const* player, Spray const& spray)
    {
        return player->IsInWorld() && player->GetMapId() == spray.MapId && player->GetInstanceId() == spray.InstanceId &&
            (player->GetPhaseMask() & spray.PhaseMask) != 0 &&
            player->GetExactDist(spray.At.x, spray.At.y, spray.At.z) <= SEEN_FROM;
    }

    bool IsOver(Battleground const* battleground)
    {
        return battleground && battleground->GetStatus() == STATUS_WAIT_LEAVE;
    }

    // Shows a spray to everybody near it who does not have it yet.
    void Spread(Map const* map, Spray& spray)
    {
        for (MapReference const& ref : map->GetPlayers())
            if (Player* player = ref.GetSource())
                if (_listeners.count(player->GetGUID()) && !spray.Told.count(player->GetGUID()) && CanSee(player, spray))
                    Tell(player, spray);
    }

    void SendAlbum(Player* player, Album const& album)
    {
        constexpr size_t BYTES = 96;                        // a line has room for this many
        SendLine(player, Trinity::StringFormat("SPRAY:OWN:0:{}", album.Won.count()));
        for (size_t first = 0; first < Sprays::ICONS; first += BYTES * 8)
        {
            std::string hex;
            bool any = false;
            for (size_t at = first; at < std::min<size_t>(first + BYTES * 8, Sprays::ICONS); at += 8)
            {
                uint32 bits = 0;
                for (size_t bit = 0; bit < 8 && at + bit < Sprays::ICONS; ++bit)
                    if (album.Won[at + bit])
                        bits |= 1 << bit;

                any = any || bits;
                hex += Trinity::StringFormat("{:02x}", bits);
            }

            if (any)
                SendLine(player, Trinity::StringFormat("SPRAY:OWN:{}:{}", Sprays::FIRST_ICON + first, hex));
        }
    }

    // Reads what the account has won, once; the client hears of it either way.
    void LoadAlbum(Player* player)
    {
        uint32 const account = player->GetSession()->GetAccountId();
        Album const& album = _albums[account];
        if (album.Loaded)
        {
            SendAlbum(player, album);
            return;
        }

        player->GetSession()->GetQueryProcessor().AddCallback(CharacterDatabase.AsyncQuery(
            Trinity::StringFormat("SELECT icon FROM account_spray WHERE account = {}", account).c_str())
            .WithCallback([account, guid = player->GetGUID()](QueryResult result)
        {
            Album& album = _albums[account];
            if (!album.Loaded && result)
            {
                do
                {
                    uint32 const icon = (*result)[0].GetUInt32();
                    if (icon >= Sprays::FIRST_ICON && icon < Sprays::FIRST_ICON + Sprays::ICONS)
                        album.Won.set(icon - Sprays::FIRST_ICON);
                } while (result->NextRow());
            }

            album.Loaded = true;
            if (Player* player = ObjectAccessor::FindConnectedPlayer(guid))
                SendAlbum(player, album);
        }));
    }

    // One of our own emblems, or an icon this account has won.
    bool MayUse(Player const* player, uint32 emblem)
    {
        if (emblem <= Sprays::EMBLEMS)
            return true;

        auto const album = _albums.find(player->GetSession()->GetAccountId());
        return album != _albums.end() && album->second.Won[emblem - Sprays::FIRST_ICON];
    }

    // Why this player may not spray there, or nullptr.
    char const* Refusal(Player* player, G3D::Vector3 const& at, G3D::Vector3 const& normal)
    {
        if (!player->IsAlive())
            return "dead";

        // Not a signal from somebody nobody is supposed to notice.
        if (player->HasStealthAura() || player->HasInvisibilityAura() || !player->isGMVisible() || player->IsSpectator())
            return "hidden";

        if (!player->IsInWorld() || player->IsBeingTeleported() || player->GetTransport() || IsOver(player->GetBattleground()))
            return "here";

        auto last = _lastSpray.find(player->GetGUID());
        if (last != _lastSpray.end() && GetMSTimeDiffToNow(last->second) < CooldownSeconds() * IN_MILLISECONDS)
            return "soon";

        float const eyes = player->GetPositionZ() + player->GetCollisionHeight();
        if (player->GetExactDist(at.x, at.y, at.z) > Range() + RANGE_SLACK)
            return "far";

        // Seen from the player's head, up to just in front of the surface.
        G3D::Vector3 const before = at + normal * 0.3f;
        if (!player->GetMap()->isInLineOfSight(player->GetPositionX(), player->GetPositionY(), eyes, before.x, before.y, before.z,
            player->GetPhaseMask(), LINEOFSIGHT_ALL_CHECKS, VMAP::ModelIgnoreFlags::Nothing))
            return "far";

        return nullptr;
    }

    void Put(Player* player, std::string_view argument)
    {
        std::vector<std::string_view> const parts = Trinity::Tokenize(argument, ':', true);
        if (parts.size() != 8)
            return;

        Optional<uint32> const emblem = Trinity::StringTo<uint32>(parts[0]);
        if (!emblem || *emblem < 1 || (*emblem > Sprays::EMBLEMS && *emblem < Sprays::FIRST_ICON) ||
            *emblem >= Sprays::FIRST_ICON + Sprays::ICONS)
            return;

        std::array<float, 7> numbers;
        for (size_t i = 0; i < numbers.size(); ++i)
        {
            Optional<float> const number = Trinity::StringTo<float>(parts[i + 1]);
            if (!number || !std::isfinite(*number) || std::fabs(*number) > 40000.0f)
                return;

            numbers[i] = *number;
        }

        G3D::Vector3 const at(numbers[0], numbers[1], numbers[2]);
        G3D::Vector3 normal(numbers[3], numbers[4], numbers[5]);
        float const length = normal.length();
        if (length < 0.5f || length > 2.0f)
            return;

        normal /= length;

        if (char const* why = MayUse(player, *emblem) ? Refusal(player, at, normal) : "locked")
        {
            SendLine(player, Trinity::StringFormat("SPRAY:NO:{}", why));
            return;
        }

        Map* map = player->GetMap();
        uint32 const now = getMSTime();

        // The player's last one goes, and the oldest around here if the place is full.
        for (auto itr = _sprays.begin(); itr != _sprays.end();)
        {
            if (itr->Owner == player->GetGUID())
            {
                Withdraw(*itr);
                itr = _sprays.erase(itr);
            }
            else
                ++itr;
        }

        auto const isNear = [&](Spray const& spray)
        {
            return spray.MapId == map->GetId() && spray.InstanceId == map->GetInstanceId() &&
                (spray.At - at).squaredLength() < AREA * AREA;
        };
        for (size_t count = std::count_if(_sprays.begin(), _sprays.end(), isNear), cap = AreaCap(); count >= cap; --count)
        {
            auto const oldest = std::find_if(_sprays.begin(), _sprays.end(), isNear);
            Withdraw(*oldest);
            _sprays.erase(oldest);
        }

        Spray& spray = _sprays.emplace_back();
        spray.Id = _nextId++;
        spray.Owner = player->GetGUID();
        spray.MapId = map->GetId();
        spray.InstanceId = map->GetInstanceId();
        spray.PhaseMask = player->GetPhaseMask();
        spray.Emblem = *emblem;
        spray.At = at;
        spray.Normal = normal;
        spray.Turn = std::remainder(numbers[6], float(2 * M_PI));
        spray.Born = now;
        spray.Life = DurationSeconds() * IN_MILLISECONDS;
        _lastSpray[player->GetGUID()] = now;

        Spread(map, spray);
    }

    // The client has just loaded a map and has no sprays on it.
    void Hello(Player* player)
    {
        // Not more than one a second: the answer is long.
        auto const [listener, isNew] = _listeners.try_emplace(player->GetGUID(), getMSTime());
        if (!isNew)
        {
            if (GetMSTimeDiffToNow(listener->second) < 1 * IN_MILLISECONDS)
                return;

            listener->second = getMSTime();
        }

        LoadAlbum(player);
        for (Spray& spray : _sprays)
        {
            spray.Told.erase(player->GetGUID());
            if (CanSee(player, spray))
                Tell(player, spray);
        }
    }

    void OpenOne(Player* player, Item* item)
    {
        ChatHandler chat(player->GetSession());
        uint32 const account = player->GetSession()->GetAccountId();
        auto const found = _albums.find(account);
        if (!Enabled())
        {
            player->SendEquipError(EQUIP_ERR_CANT_DO_RIGHT_NOW, item, nullptr);
            return;
        }

        if (!_listeners.count(player->GetGUID()) || found == _albums.end() || !found->second.Loaded)
        {
            chat.SendSysMessage("Sprays need the Centurion Remastered client.");
            return;
        }

        Album& album = found->second;
        if (album.Won.all())
        {
            chat.SendSysMessage("You already have every spray there is.");
            return;
        }

        // Any icon that is not there yet, each as likely as the next.
        size_t icon = 0;
        for (uint32 skip = urand(0, uint32(Sprays::ICONS - album.Won.count()) - 1); album.Won[icon] || skip--; ++icon) { }

        uint32 count = 1;
        player->DestroyItemCount(item, count, true);
        album.Won.set(icon);
        uint32 const number = Sprays::FIRST_ICON + uint32(icon);

        // The box goes and the icon comes together, whatever happens to the server next.
        CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
        player->SaveInventoryAndGoldToDB(trans);
        trans->Append(Trinity::StringFormat(
            "INSERT IGNORE INTO account_spray (account, icon, won) VALUES ({}, {}, UNIX_TIMESTAMP())", account, number).c_str());
        CharacterDatabase.CommitTransaction(trans);
        SendLine(player, Trinity::StringFormat("SPRAY:GOT:{}:{}", number, album.Won.count()));
        TC_LOG_DEBUG("entities.player", "Sprays: {} won icon {}, has {} of {}", player->GetGUID().ToString(), number,
            album.Won.count(), Sprays::ICONS);
    }

    void OpenBoxes()
    {
        std::vector<std::pair<ObjectGuid, ObjectGuid>> boxes;
        {
            std::lock_guard<std::mutex> lock(_boxesLock);
            boxes.swap(_boxes);
        }

        for (auto const& [guid, box] : boxes)
            if (Player* player = ObjectAccessor::FindConnectedPlayer(guid))
                if (Item* item = player->GetItemByGuid(box))
                    if (player->IsInWorld() && item->GetEntry() == BoxItem())
                        OpenOne(player, item);
    }

    void Clear()
    {
        for (Spray const& spray : _sprays)
            Withdraw(spray);

        _sprays.clear();
        _lastSpray.clear();
    }
}

uint32 Sprays::GetWorldState()
{
    return Enabled() ? 1 + 10 * CooldownSeconds() : 0;
}

void Sprays::HandleRequest(Player* player, std::string_view argument)
{
    if (!player || !player->GetSession() || !Enabled())
        return;

    size_t const colon = argument.find(':');
    std::string_view const verb = argument.substr(0, colon);
    if (verb == "HI")
        Hello(player);
    else if (verb == "PUT" && colon != std::string_view::npos)
        Put(player, argument.substr(colon + 1));
}

bool Sprays::OpenBox(Player const* player, Item const* item)
{
    uint32 const box = BoxItem();
    if (!box || item->GetEntry() != box || !Enabled())
        return false;

    std::lock_guard<std::mutex> lock(_boxesLock);
    _boxes.emplace_back(player->GetGUID(), item->GetGUID());
    return true;
}

void Sprays::Update(uint32 diff)
{
    OpenBoxes();

    if (_untilScan > diff)
    {
        _untilScan -= diff;
        return;
    }

    _untilScan = 1 * IN_MILLISECONDS;

    for (auto itr = _sprays.begin(); itr != _sprays.end();)
    {
        Map const* map = sMapMgr->FindMap(itr->MapId, itr->InstanceId);
        if (!map || GetMSTimeDiffToNow(itr->Born) >= itr->Life)
        {
            itr = _sprays.erase(itr);
            continue;
        }

        // A match that is decided wipes its walls.
        BattlegroundMap const* battle = map->ToBattlegroundMap();
        if (battle && IsOver(const_cast<BattlegroundMap*>(battle)->GetBG()))
        {
            Withdraw(*itr);
            itr = _sprays.erase(itr);
            continue;
        }

        Spread(map, *itr);
        ++itr;
    }

    // Nobody waits longer than this for the next one.
    for (auto itr = _lastSpray.begin(); itr != _lastSpray.end();)
    {
        if (GetMSTimeDiffToNow(itr->second) > 600 * IN_MILLISECONDS)
            itr = _lastSpray.erase(itr);
        else
            ++itr;
    }
}

void Sprays::OnConfigLoad(bool reload)
{
    if (Enabled())
        CharacterDatabase.DirectExecute("CREATE TABLE IF NOT EXISTS account_spray ("
            "account INT UNSIGNED NOT NULL, icon SMALLINT UNSIGNED NOT NULL COMMENT 'line of spray_icons.txt + 100', "
            "won INT UNSIGNED NOT NULL COMMENT 'unix time', PRIMARY KEY (account, icon)) ENGINE=InnoDB");
    else
        Clear();

    if (!reload)
        return;

    WorldPackets::WorldState::UpdateWorldState state;
    state.VariableID = WORLD_STATE;
    state.Value = GetWorldState();
    sWorld->SendGlobalMessage(state.Write());
}

void Sprays::OnLogout(Player const* player)
{
    _listeners.erase(player->GetGUID());
    for (Spray& spray : _sprays)
        spray.Told.erase(player->GetGUID());
}
