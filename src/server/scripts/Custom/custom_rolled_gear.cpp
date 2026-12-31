/*
 * Centurion: rolled gear and monster rarity, the script half: settings, map changes and two commands for testing.
 * The rules are in game/Miscellaneous/RolledGear.cpp.
 */

#include "Chat.h"
#include "ChatCommand.h"
#include "Creature.h"
#include "Item.h"
#include "Miscellaneous/RolledGear.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "RBAC.h"
#include "ScriptMgr.h"

using namespace Trinity::ChatCommands;

class custom_rolled_gear_world : public WorldScript
{
public:
    custom_rolled_gear_world() : WorldScript("custom_rolled_gear_world") { }

    void OnConfigLoad(bool /*reload*/) override
    {
        RolledGear::LoadConfig();
    }
};

class custom_rolled_gear_player : public PlayerScript
{
public:
    custom_rolled_gear_player() : PlayerScript("custom_rolled_gear_player") { }

    // Into a battleground the bonuses go, out of it they come back.
    void OnMapChanged(Player* player) override
    {
        player->UpdateRolledGear();
    }
};

class custom_rolled_gear_commands : public CommandScript
{
public:
    custom_rolled_gear_commands() : CommandScript("custom_rolled_gear_commands") { }

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable rolledTable =
        {
            { "monster", HandleMonster, rbac::RBAC_PERM_COMMAND_NPC_SET_LEVEL, Console::No },
            { "totals",  HandleTotals,  rbac::RBAC_PERM_COMMAND_NPC_SET_LEVEL, Console::No },
        };
        static ChatCommandTable commandTable =
        {
            { "rolled", rolledTable },
        };
        return commandTable;
    }

    // .rolled monster <0-4>: the creature you have selected becomes white, green, blue, purple or orange
    static bool HandleMonster(ChatHandler* handler, uint8 rarity)
    {
        Creature* creature = handler->getSelectedCreature();
        if (!creature || rarity >= RolledGear::RARITY_COUNT)
            return false;
        RolledGear::MakeMonster(creature, rarity);
        handler->PSendSysMessage("%s: %u of %u health", RolledGear::MonsterName(RolledGear::MonsterField(creature), creature->GetName().c_str()).c_str(),
            creature->GetHealth(), creature->GetMaxHealth());
        return true;
    }

    // .rolled totals: what the rolled gear on you, or on the player you have selected, adds up to
    static bool HandleTotals(ChatHandler* handler)
    {
        Player* player = handler->getSelectedPlayerOrSelf();
        if (!player)
            return false;
        handler->PSendSysMessage("Rolled gear of %s%s:", player->GetName().c_str(), RolledGear::WorksOn(player->FindMap()) ? "" : " (off here)");
        for (uint8 stat = 0; stat < RolledGear::STAT_COUNT; ++stat)
            if (std::string const line = RolledGear::StatLine(stat, player->GetRolledGear()[stat]); !line.empty())
                handler->SendSysMessage(line);
        return true;
    }
};

void AddSC_custom_rolled_gear()
{
    new custom_rolled_gear_world();
    new custom_rolled_gear_player();
    new custom_rolled_gear_commands();
}
