/*
 * This file is part of the TrinityCore Project. See AUTHORS file for Copyright information
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation; either version 2 of the License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program. If not, see <http://www.gnu.org/licenses/>.
 */

// .deaththrow                       the settings as they are
// .deaththrow on|off                bodies are thrown, or drop where they stood
// .deaththrow distance <yards>      how far the hardest throw goes
// .deaththrow overkill <percent>    the overkill, in percent of full health, that throws that far
// .deaththrow scale <factor>        multiplies every throw
//
// Each change holds from the next death on, is told to every client online, and is saved in worldserver.conf
// (Centurion.DeathThrow.*, see there and DeathThrow.h). Whoever may .reload config may use it, the console too.

#include "Chat.h"
#include "ChatCommand.h"
#include "Config.h"
#include "DeathThrow.h"
#include "RBAC.h"
#include "ScriptMgr.h"
#include "StringFormat.h"

using namespace Trinity::ChatCommands;

namespace
{
    void ShowSettings(ChatHandler* handler)
    {
        bool const enabled = sConfigMgr->GetBoolDefault("Centurion.DeathThrow.Enable", false, true);
        float const distance = sConfigMgr->GetFloatDefault("Centurion.DeathThrow.MaxDistance", 20.0f, true);
        float const overkill = sConfigMgr->GetFloatDefault("Centurion.DeathThrow.FullOverkillPercent", 50.0f, true);
        float const scale = sConfigMgr->GetFloatDefault("Centurion.DeathThrow.Scale", 1.0f, true);

        handler->SendSysMessage(Trinity::StringFormat("Death throw is {}: distance {:g} yd, overkill {:g}%, scale {:g}.",
            enabled ? "on" : "off", distance, overkill, scale).c_str());

        if (distance * scale > DeathThrow::FARTHEST)
            handler->SendSysMessage(Trinity::StringFormat("Distance times scale is {:g} yd, but no body flies further than {:g} yd.",
                distance * scale, DeathThrow::FARTHEST).c_str());
    }

    bool Change(ChatHandler* handler, char const* key, std::string const& value)
    {
        std::string error;
        if (!sConfigMgr->SetAndSave(key, value, error))
        {
            handler->SendSysMessage(Trinity::StringFormat("Nothing changed: {}.", error).c_str());
            handler->SetSentErrorMessage(true);
            return false;
        }

        DeathThrow::SendSettings();
        ShowSettings(handler);
        return true;
    }

    bool ChangeNumber(ChatHandler* handler, char const* key, float value, float lowest, float highest)
    {
        if (!(value >= lowest && value <= highest))
        {
            handler->SendSysMessage(Trinity::StringFormat("Give a number from {:g} to {:g}.", lowest, highest).c_str());
            handler->SetSentErrorMessage(true);
            return false;
        }

        return Change(handler, key, Trinity::StringFormat("{:g}", value));
    }
}

class custom_death_throw_commandscript : public CommandScript
{
public:
    custom_death_throw_commandscript() : CommandScript("custom_death_throw_commandscript") { }

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable deathThrowCommandTable =
        {
            { "on",         HandleOn,       rbac::RBAC_PERM_COMMAND_RELOAD_CONFIG, Console::Yes },
            { "off",        HandleOff,      rbac::RBAC_PERM_COMMAND_RELOAD_CONFIG, Console::Yes },
            { "distance",   HandleDistance, rbac::RBAC_PERM_COMMAND_RELOAD_CONFIG, Console::Yes },
            { "overkill",   HandleOverkill, rbac::RBAC_PERM_COMMAND_RELOAD_CONFIG, Console::Yes },
            { "scale",      HandleScale,    rbac::RBAC_PERM_COMMAND_RELOAD_CONFIG, Console::Yes },
            { "",           HandleShow,     rbac::RBAC_PERM_COMMAND_RELOAD_CONFIG, Console::Yes },
        };
        static ChatCommandTable commandTable =
        {
            { "deaththrow", deathThrowCommandTable },
        };
        return commandTable;
    }

    static bool HandleShow(ChatHandler* handler)
    {
        ShowSettings(handler);
        handler->SendSysMessage("Change it with .deaththrow on, off, distance <yards>, overkill <percent> or scale <factor>.");
        return true;
    }

    static bool HandleOn(ChatHandler* handler)
    {
        return Change(handler, "Centurion.DeathThrow.Enable", "1");
    }

    static bool HandleOff(ChatHandler* handler)
    {
        return Change(handler, "Centurion.DeathThrow.Enable", "0");
    }

    static bool HandleDistance(ChatHandler* handler, float yards)
    {
        return ChangeNumber(handler, "Centurion.DeathThrow.MaxDistance", yards, 0.0f, DeathThrow::FARTHEST);
    }

    static bool HandleOverkill(ChatHandler* handler, float percent)
    {
        return ChangeNumber(handler, "Centurion.DeathThrow.FullOverkillPercent", percent, 1.0f, 1000.0f);
    }

    static bool HandleScale(ChatHandler* handler, float factor)
    {
        return ChangeNumber(handler, "Centurion.DeathThrow.Scale", factor, 0.0f, 10.0f);
    }
};

void AddSC_custom_death_throw_command()
{
    new custom_death_throw_commandscript();
}
