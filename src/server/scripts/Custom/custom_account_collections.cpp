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

// Account collections (mounts, companions, toys, appearances): the script
// side. Everything of substance is in game/Miscellaneous/AccountCollections.cpp;
// this file hands it the events the script library is told about, registers
// the addon verb, and adds the GM commands.
//
//   .collection status [player]
//   .collection add <player> <mount|pet|toy|look> <id>
//   .collection remove <player> <mount|pet|toy|look> <id>
//   .collection give <player> <item>        an item into the bags, as loot would put it there
//   .collection request <player> <text>     an addon request, as the player's client would send it
//   .collection backfill                    the one-time backfill, again (it only adds)

#include "AccountCollections.h"
#include "AddonRequestRoutes.h"
#include "Chat.h"
#include "ChatCommand.h"
#include "Item.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "RBAC.h"
#include "ScriptMgr.h"
#include "WorldSession.h"

#include <string>
#include <string_view>

using namespace Trinity::ChatCommands;

namespace
{
    void HandleCollectionRequest(Player* sender, std::string_view argument)
    {
        AccountCollections::HandleRequest(sender, argument);
    }

    bool ParseKind(std::string_view text, AccountCollections::Kind& kind)
    {
        using AccountCollections::Kind;
        if (text == "mount" || text == "0")
            kind = Kind::Mount;
        else if (text == "pet" || text == "companion" || text == "1")
            kind = Kind::Companion;
        else if (text == "toy" || text == "2")
            kind = Kind::Toy;
        else if (text == "look" || text == "appearance" || text == "3")
            kind = Kind::Appearance;
        else
            return false;

        return true;
    }

    Player* OnlinePlayer(ChatHandler* handler, PlayerIdentifier const& who)
    {
        Player* player = who.GetConnectedPlayer();
        if (!player || !player->IsInWorld())
        {
            handler->PSendSysMessage("collection: %s is not online.", who.GetName().c_str());
            return nullptr;
        }

        return player;
    }
}

class centurion_account_collections_world : public WorldScript
{
public:
    centurion_account_collections_world() : WorldScript("centurion_account_collections_world") { }

    void OnConfigLoad(bool /*reload*/) override
    {
        AccountCollections::LoadConfig();
    }

    void OnStartup() override
    {
        AccountCollections::LoadConfig();
        AccountCollections::LoadData();
    }

    void OnUpdate(uint32 diff) override
    {
        AccountCollections::Update(diff);
    }
};

class centurion_account_collections_account : public AccountScript
{
public:
    centurion_account_collections_account() : AccountScript("centurion_account_collections_account") { }

    void OnAccountLogin(uint32 accountId) override
    {
        AccountCollections::OnAccountLogin(accountId);
    }
};

class centurion_account_collections_player : public PlayerScript
{
public:
    centurion_account_collections_player() : PlayerScript("centurion_account_collections_player") { }

    void OnLogin(Player* player, bool /*firstLogin*/) override
    {
        AccountCollections::OnLogin(player);
    }

    void OnLogout(Player* player) override
    {
        AccountCollections::OnLogout(player);
    }

    void OnLearnSpell(Player* player, uint32 spellId) override
    {
        AccountCollections::OnSpellLearned(player, spellId);
    }

    void OnLevelChanged(Player* player, uint8 /*oldLevel*/) override
    {
        AccountCollections::OnLevelChanged(player);
    }

    void OnSpellCast(Player* player, Spell* spell, bool /*skipCheck*/) override
    {
        AccountCollections::OnSpellCast(player, spell);
    }
};

class centurion_account_collections_commands : public CommandScript
{
public:
    centurion_account_collections_commands() : CommandScript("centurion_account_collections_commands") { }

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable collectionTable =
        {
            { "status",   HandleStatus,   rbac::RBAC_PERM_COMMAND_GM,      Console::Yes },
            { "add",      HandleAdd,      rbac::RBAC_PERM_COMMAND_ADDITEM, Console::Yes },
            { "remove",   HandleRemove,   rbac::RBAC_PERM_COMMAND_ADDITEM, Console::Yes },
            { "give",     HandleGive,     rbac::RBAC_PERM_COMMAND_ADDITEM, Console::Yes },
            { "request",  HandleRequest,  rbac::RBAC_PERM_COMMAND_ADDITEM, Console::Yes },
            { "backfill", HandleBackfill, rbac::RBAC_PERM_COMMAND_ADDITEM, Console::Yes },
        };
        static ChatCommandTable commandTable =
        {
            { "collection", collectionTable },
        };
        return commandTable;
    }

    static bool HandleStatus(ChatHandler* handler, Optional<PlayerIdentifier> who)
    {
        if (!who)
            who = PlayerIdentifier::FromTargetOrSelf(handler);

        AccountCollections::WriteStatus(handler, who ? who->GetConnectedPlayer() : nullptr);
        return true;
    }

    static bool HandleAdd(ChatHandler* handler, PlayerIdentifier who, std::string_view kindText, uint32 id)
    {
        AccountCollections::Kind kind;
        if (!ParseKind(kindText, kind))
            return false;

        Player* player = OnlinePlayer(handler, who);
        if (!player)
            return true;

        if (AccountCollections::Add(player, kind, id))
            handler->PSendSysMessage("collection: added %u to the account of %s.", id, player->GetName().c_str());
        else
            handler->PSendSysMessage("collection: nothing added - %u is not one of those, the account has it, or %s takes no part.", id, player->GetName().c_str());
        return true;
    }

    static bool HandleRemove(ChatHandler* handler, PlayerIdentifier who, std::string_view kindText, uint32 id)
    {
        AccountCollections::Kind kind;
        if (!ParseKind(kindText, kind))
            return false;

        Player* player = OnlinePlayer(handler, who);
        if (!player)
            return true;

        if (AccountCollections::Remove(player, kind, id))
            handler->PSendSysMessage("collection: removed %u from the account of %s.", id, player->GetName().c_str());
        else
            handler->PSendSysMessage("collection: the account of %s does not have %u.", player->GetName().c_str(), id);
        return true;
    }

    // An item put into the bags the way loot, a quest or a vendor puts it
    // there (Player::StoreNewItem), so a bind-on-pickup item binds - and is
    // collected - exactly as it would in play.
    static bool HandleGive(ChatHandler* handler, PlayerIdentifier who, uint32 itemId)
    {
        Player* player = OnlinePlayer(handler, who);
        if (!player)
            return true;

        if (!sObjectMgr->GetItemTemplate(itemId))
        {
            handler->PSendSysMessage("collection: there is no item %u.", itemId);
            return true;
        }

        ItemPosCountVec dest;
        InventoryResult const result = player->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, itemId, 1);
        if (result != EQUIP_ERR_OK)
        {
            handler->PSendSysMessage("collection: %s cannot take item %u (inventory result %u).", player->GetName().c_str(), itemId, uint32(result));
            return true;
        }

        if (Item* item = player->StoreNewItem(dest, itemId, true))
        {
            player->SendNewItem(item, 1, true, false);
            handler->PSendSysMessage("collection: item %u is in the bags of %s%s.", itemId, player->GetName().c_str(),
                item->IsSoulBound() ? " (soulbound)" : "");
        }
        return true;
    }

    static bool HandleRequest(ChatHandler* handler, PlayerIdentifier who, Tail text)
    {
        Player* player = OnlinePlayer(handler, who);
        if (!player || text.empty())
            return true;

        AccountCollections::HandleRequest(player, text);
        handler->PSendSysMessage("collection: sent \"%s\" as %s.", std::string(text).c_str(), player->GetName().c_str());
        return true;
    }

    static bool HandleBackfill(ChatHandler* handler)
    {
        if (!AccountCollections::IsEnabled())
        {
            handler->PSendSysMessage("collection: collections are off on this realm.");
            return true;
        }

        AccountCollections::BackfillResult const summary = AccountCollections::RunBackfill();
        handler->PSendSysMessage("collection: backfill added %u mounts, %u companions and %u appearances to %u accounts.",
            summary.added[0], summary.added[1], summary.added[3], summary.accounts);
        return true;
    }
};

void AddSC_custom_account_collections()
{
    new centurion_account_collections_world();
    new centurion_account_collections_account();
    new centurion_account_collections_player();
    new centurion_account_collections_commands();
    AddonRequestRoutes::Register("COLL", &HandleCollectionRequest);
}
