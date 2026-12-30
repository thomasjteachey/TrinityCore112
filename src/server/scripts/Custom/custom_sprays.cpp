/*
 * Centurion: sprays, the script half. The rules are in game/Miscellaneous/Sprays.cpp; this only feeds them
 * the client's requests, the time, a reloaded configuration and the logouts.
 */

#include "Miscellaneous/AddonRequestRoutes.h"
#include "Miscellaneous/Sprays.h"
#include "ScriptMgr.h"

class custom_sprays_world : public WorldScript
{
public:
    custom_sprays_world() : WorldScript("custom_sprays_world") { }

    void OnConfigLoad(bool reload) override
    {
        Sprays::OnConfigLoad(reload);
    }

    void OnUpdate(uint32 diff) override
    {
        Sprays::Update(diff);
    }
};

class custom_sprays_player : public PlayerScript
{
public:
    custom_sprays_player() : PlayerScript("custom_sprays_player") { }

    void OnLogout(Player* player) override
    {
        Sprays::OnLogout(player);
    }
};

void AddSC_custom_sprays()
{
    AddonRequestRoutes::Register("SPRAY", &Sprays::HandleRequest);
    new custom_sprays_world();
    new custom_sprays_player();
}
