/*
 * Centurion: the /fart cloud. The client draws it (Mados: UnitFart.cpp); this is the server's idea of the same cloud: it is let
 * out at the same moment, hangs at the same place for as long as it can be seen, and every other player who gets into it is
 * Crop Dusted: 1 Spirit less for 5 minutes. Friend or foe makes no difference, and it is no attack: nobody enters combat, is
 * flagged or loses Stealth over it, so the victim is the caster of their own debuff.
 */

#include "Map.h"
#include "ObjectGuid.h"
#include "Player.h"
#include "ScriptMgr.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace
{
constexpr uint32 SPELL_CROP_DUSTED = 94480;

// The client's numbers: CM2Gesture::kRelease, and UnitFart.cpp's kCloudMs with a part of the time it takes to thin out.
constexpr uint32 RELEASE_MS = 1050;
constexpr uint32 CLOUD_MS = 5000;
constexpr uint32 TICK_MS = 200;
constexpr float BEHIND = 0.6f;              // yd behind the player's middle
constexpr float RADIUS = 2.0f;              // yd, with the width of whoever walks through
constexpr float HEIGHT = 3.0f;              // yd up or down
constexpr float WATCH = 30.0f;              // yd: from here on a player's steps are followed
constexpr float LONGEST_STEP = 15.0f;       // yd between two looks; more than that was a teleport
constexpr uint32 MOST_CLOUDS = 3;           // of one player at a time

std::mutex s_lock;                          // maps are updated in several threads
std::unordered_map<ObjectGuid, uint32> s_clouds;

struct FartCloud
{
    explicit FartCloud(Player const* player) : Owner(player->GetGUID()), Where(player->GetMap()), Phase(player->GetPhaseMask()) { }
    FartCloud(FartCloud const&) = delete;
    FartCloud& operator=(FartCloud const&) = delete;

    // Also when the owner logs out and their events go with them.
    ~FartCloud()
    {
        std::lock_guard<std::mutex> guard(s_lock);
        auto itr = s_clouds.find(Owner);
        if (itr != s_clouds.end() && !--itr->second)
            s_clouds.erase(itr);
    }

    ObjectGuid Owner;
    Map const* Where;                       // only compared
    uint32 Phase;
    uint32 Age = 0;                         // since the emote, then since the release
    bool Released = false;
    Position Place;
    float Radius = RADIUS;
    std::unordered_map<ObjectGuid, Position> Seen;
    std::unordered_set<ObjectGuid> Dusted;
};

// Whoever does not just stand there has no pose, so their cloud comes at once (UnitFart.cpp, Stands).
bool Stands(Player const* player)
{
    return player->IsAlive() && !player->isMoving() && player->IsStandState() && !player->IsMounted() && !player->IsInCombat();
}

// A running player's place arrives twice a second, yards apart, so the way between two places counts too.
bool Crosses(FartCloud const& cloud, Position const& from, Position const& to)
{
    if (std::fabs(to.GetPositionZ() - cloud.Place.GetPositionZ()) > HEIGHT)
        return false;
    float const dx = to.GetPositionX() - from.GetPositionX(), dy = to.GetPositionY() - from.GetPositionY();
    float const cx = cloud.Place.GetPositionX() - from.GetPositionX(), cy = cloud.Place.GetPositionY() - from.GetPositionY();
    float const length = dx * dx + dy * dy;
    float const along = length > 0.0f ? std::clamp((cx * dx + cy * dy) / length, 0.0f, 1.0f) : 0.0f;
    float const x = cx - along * dx, y = cy - along * dy;
    return x * x + y * y <= cloud.Radius * cloud.Radius;
}

void Dust(FartCloud& cloud, Map const* map)
{
    for (MapReference const& reference : map->GetPlayers())
    {
        Player* player = reference.GetSource();
        if (!player || player->GetGUID() == cloud.Owner || cloud.Dusted.count(player->GetGUID()))
            continue;
        if (player->GetExactDist2d(cloud.Place) > WATCH)
        {
            cloud.Seen.erase(player->GetGUID());
            continue;
        }

        Position const now = player->GetPosition();
        auto [last, first] = cloud.Seen.try_emplace(player->GetGUID(), now);
        Position const before = first || last->second.GetExactDist2d(now) > LONGEST_STEP ? now : last->second;
        last->second = now;

        if (!player->IsAlive() || player->IsGameMaster() || player->IsSpectator() || !player->InSamePhase(cloud.Phase) || !Crosses(cloud, before, now))
            continue;
        if (player->AddAura(SPELL_CROP_DUSTED, player))
            cloud.Dusted.insert(player->GetGUID());
    }
}

void Next(Player* player, std::shared_ptr<FartCloud> cloud)
{
    player->m_Events.AddEventAtOffset([player, cloud]()
    {
        if (player->FindMap() != cloud->Where)
            return;

        cloud->Age += TICK_MS;
        if (!cloud->Released && (cloud->Age >= RELEASE_MS || !Stands(player)))
        {
            float const scale = player->GetObjectScale(), facing = player->GetOrientation();
            cloud->Released = true;
            cloud->Age = 0;
            cloud->Radius = RADIUS * std::max(scale, 1.0f);
            cloud->Place.Relocate(player->GetPositionX() - BEHIND * scale * std::cos(facing), player->GetPositionY() - BEHIND * scale * std::sin(facing), player->GetPositionZ());
        }

        if (cloud->Released)
            Dust(*cloud, player->GetMap());
        if (!cloud->Released || cloud->Age < CLOUD_MS)
            Next(player, cloud);
    }, Milliseconds(TICK_MS));
}
}

class custom_fart_cloud_player : public PlayerScript
{
public:
    custom_fart_cloud_player() : PlayerScript("custom_fart_cloud_player") { }

    void OnTextEmote(Player* player, uint32 textEmote, uint32 /*emoteNum*/, ObjectGuid /*guid*/) override
    {
        if (textEmote != TEXT_EMOTE_FART || !player->IsInWorld())
            return;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            uint32& clouds = s_clouds[player->GetGUID()];
            if (clouds >= MOST_CLOUDS)
                return;
            ++clouds;
        }
        Next(player, std::make_shared<FartCloud>(player));
    }
};

void AddSC_custom_fart_cloud()
{
    new custom_fart_cloud_player();
}
