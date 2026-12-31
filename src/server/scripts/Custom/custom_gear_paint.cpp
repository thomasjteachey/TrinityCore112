/*
 * Centurion: gear paint, the script half. The rules are in game/Miscellaneous/GearPaint.cpp and the menu is the
 * transmogrifier's (npc_transmogrifier.cpp); this feeds them, and gives game masters a sponge:
 *
 *   .gearpaint wipe [<player>]      takes the paint off a character, online or not
 */

#include "Chat.h"
#include "ChatCommand.h"
#include "Miscellaneous/AddonRequestRoutes.h"
#include "Miscellaneous/GearPaint.h"
#include "Player.h"
#include "RBAC.h"
#include "ScriptMgr.h"
#include "StringFormat.h"

using namespace Trinity::ChatCommands;

class custom_gear_paint_world : public WorldScript
{
public:
    custom_gear_paint_world() : WorldScript("custom_gear_paint_world") { }

    void OnConfigLoad(bool /*reload*/) override
    {
        GearPaint::OnConfigLoad();
    }

    void OnUpdate(uint32 diff) override
    {
        GearPaint::Update(diff);
    }
};

class custom_gear_paint_player : public PlayerScript
{
public:
    custom_gear_paint_player() : PlayerScript("custom_gear_paint_player") { }

    void OnLogin(Player* player, bool /*firstLogin*/) override
    {
        GearPaint::OnLogin(player);
    }

    void OnLogout(Player* player) override
    {
        GearPaint::OnLogout(player);
    }

    void OnDelete(ObjectGuid guid, uint32 /*accountId*/) override
    {
        GearPaint::OnDelete(guid);
    }
};

class custom_gear_paint_command : public CommandScript
{
public:
    custom_gear_paint_command() : CommandScript("custom_gear_paint_command") { }

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable commands =
        {
            { "gearpaint wipe", HandleWipe, rbac::RBAC_PERM_COMMAND_KICK, Console::Yes },
        };
        return commands;
    }

    static bool HandleWipe(ChatHandler* handler, Optional<PlayerIdentifier> player)
    {
        if (!player)
            player = PlayerIdentifier::FromTarget(handler);

        if (!player)
            return false;

        GearPaint::Wash(player->GetGUID());
        handler->SendSysMessage(Trinity::StringFormat("Washed the paint off {}.", player->GetName()).c_str());
        return true;
    }
};

void AddSC_custom_gear_paint()
{
    AddonRequestRoutes::Register("PAINT", &GearPaint::HandleRequest);
    new custom_gear_paint_world();
    new custom_gear_paint_player();
    new custom_gear_paint_command();
}
