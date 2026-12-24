/*
 * Legacy system, the script side (the system itself is game/Miscellaneous/Legacy.h):
 *
 *  - the player hooks that tell the core about a login, a map change, a death,
 *    a resurrection and a kill;
 *  - the spell behind the "Dedicated Study" perk;
 *  - the HARDCORE addon route: what the client's Hardcore UI needs to know about
 *    Centurion's challenge modes (ChallengeModes.h), and the guild hand-off that
 *    lets a dead guild master pass leadership to a named member.
 *
 * All of it only with Eternity.Legacy.Enable = 1.
 */

#include "AddonRequestRoutes.h"
#include "ChallengeModes.h"
#include "CharacterCache.h"
#include "Chat.h"
#include "Creature.h"
#include "Guild.h"
#include "GuildMgr.h"
#include "Legacy.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "RBAC.h"
#include "ScriptMgr.h"
#include "SpellScript.h"
#include "StringFormat.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include "custom_barracks_hardcore.h"

using namespace Trinity::ChatCommands;

namespace
{
    enum HardcoreModeBits : uint32
    {
        MODE_HARDCORE       = 0x1,
        MODE_SEMI_HARDCORE  = 0x2,
        MODE_IRON_MAN       = 0x4
    };

    enum SetLeaderResult : uint32
    {
        LEADER_OK           = 0,
        LEADER_NO_GUILD     = 1,
        LEADER_NOT_MASTER   = 2,
        LEADER_NO_MEMBER    = 3,
        LEADER_SELF         = 4,
        LEADER_NOT_NOW      = 5
    };

    void SendLine(Player* player, std::string const& record)
    {
        if (!player || !player->GetSession() || player->GetSession()->IsVirtualSession())
            return;

        WorldPacket data;
        ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER, LANG_ADDON, player->GetGUID(), player->GetGUID(),
            "CCGAME\tHARDCORE:" + record, 0, player->GetName(), player->GetName());
        player->SendDirectMessage(&data);
    }

    bool IsRunOver(Player const* player)
    {
        return sChallengeModes->IsEnabledForPlayer(SETTING_HARDCORE, player) && sChallengeModes->IsEnabledForPlayer(HARDCORE_DEAD, player);
    }

    // STATE <modes> <dead> <kickOnRelease> <canResurrect> <loseGear> <guildMaster> <guildId>
    // dying: the death hook runs before the core changes the death state.
    void SendState(Player* player, bool dying = false)
    {
        if (!player || !Legacy::IsEnabled() || BarracksHardcore::IsPlayerbot(player))
            return;

        bool const hardcore = sChallengeModes->IsEnabledForPlayer(SETTING_HARDCORE, player);
        bool const semi = sChallengeModes->IsEnabledForPlayer(SETTING_SEMI_HARDCORE, player);
        bool const ironMan = sChallengeModes->IsEnabledForPlayer(SETTING_IRON_MAN, player);

        uint32 modes = 0;
        if (hardcore)
            modes |= MODE_HARDCORE;
        if (semi)
            modes |= MODE_SEMI_HARDCORE;
        if (ironMan)
            modes |= MODE_IRON_MAN;

        Guild const* guild = player->GetGuild();
        bool const guildMaster = guild && guild->GetLeaderGUID() == player->GetGUID();

        // Centurion's rules (ChallengeModes.cpp): a Hardcore death is final - the
        // release kicks, every later login kills and kicks again, nothing brings the
        // character back. Iron Man cannot be resurrected either but is not kicked.
        // Semi-Hardcore lives on and loses its equipped items and its gold.
        SendLine(player, Trinity::StringFormat("STATE {} {} {} {} {} {} {}", modes,
            (hardcore && (dying || IsRunOver(player) || !player->IsAlive())) ? 1 : 0,
            hardcore ? 1 : 0,
            (hardcore || ironMan) ? 0 : 1,
            semi ? 1 : 0,
            guildMaster ? 1 : 0,
            player->GetGuildId()));
    }

    // The named character, when it is in the asker's guild and is not the asker.
    ObjectGuid FindGuildMember(Player const* player, std::string name, SetLeaderResult& why)
    {
        why = LEADER_NO_MEMBER;
        if (!player->GetGuildId())
        {
            why = LEADER_NO_GUILD;
            return ObjectGuid::Empty;
        }

        if (!normalizePlayerName(name))
            return ObjectGuid::Empty;

        ObjectGuid const guid = sCharacterCache->GetCharacterGuidByName(name);
        if (guid.IsEmpty() || sCharacterCache->GetCharacterGuildIdByGuid(guid) != player->GetGuildId())
            return ObjectGuid::Empty;

        if (guid == player->GetGUID())
        {
            why = LEADER_SELF;
            return ObjectGuid::Empty;
        }

        why = LEADER_OK;
        return guid;
    }

    void HandleSetLeader(Player* player, std::string const& name)
    {
        SetLeaderResult result = LEADER_OK;
        Guild* guild = player->GetGuild();

        if (!guild)
            result = LEADER_NO_GUILD;
        else if (guild->GetLeaderGUID() != player->GetGUID())
            result = LEADER_NOT_MASTER;
        else if (player->IsAlive() && !IsRunOver(player))
            result = LEADER_NOT_NOW;                        // a living guild master uses the guild command
        else
        {
            ObjectGuid const target = FindGuildMember(player, name, result);
            if (!target.IsEmpty())
            {
                std::string normalized = name;
                normalizePlayerName(normalized);
                guild->HandleSetLeader(player->GetSession(), normalized);
                result = guild->GetLeaderGUID() == target ? LEADER_OK : LEADER_NO_MEMBER;
            }
        }

        SendLine(player, Trinity::StringFormat("SETLEADER {} {}", uint32(result), name));
        if (result == LEADER_OK)
            SendState(player);
    }

    // CCGAMEREQ\tHARDCORE:<request>
    void HandleRequest(Player* player, std::string_view argument)
    {
        if (!player || BarracksHardcore::IsPlayerbot(player))
            return;

        std::size_t const space = argument.find(' ');
        std::string_view const op = argument.substr(0, space);
        std::string_view name = space == std::string_view::npos ? std::string_view() : argument.substr(space + 1);
        name = name.substr(0, name.find(' '));              // the roster shows "Name Surname"; the first name is the key
        std::string const rest(name);

        // a name is letters only; anything else is not worth a lookup (and never reaches the reply)
        bool nameOk = !rest.empty() && rest.size() <= 24;
        for (char c : rest)
            if (c == '|' || static_cast<unsigned char>(c) < 0x20)
                nameOk = false;

        if (op == "STATE")
            SendState(player);
        else if (op == "MEMBER" && nameOk)
        {
            SetLeaderResult why = LEADER_OK;
            bool const found = !FindGuildMember(player, rest, why).IsEmpty();
            SendLine(player, Trinity::StringFormat("MEMBER {} {}", rest, found ? 1 : 0));
        }
        else if (op == "SETLEADER" && nameOk)
            HandleSetLeader(player, rest);
    }
}

class legacy_player : public PlayerScript
{
public:
    legacy_player() : PlayerScript("legacy_player") { }

    void OnLogin(Player* player, bool /*firstLogin*/) override
    {
        Legacy::OnLogin(player);

        // The challenge modes are loaded by another script's OnLogin and the order
        // of those is not defined, so the Hardcore state goes out a moment later.
        if (!BarracksHardcore::IsPlayerbot(player))
            player->m_Events.AddEventAtOffset([player]() { SendState(player); }, 2s);
    }

    void OnMapChanged(Player* player) override
    {
        Legacy::RefreshAuras(player);                       // "not in battlegrounds"
    }

    void OnPlayerRepop(Player* player) override
    {
        Legacy::RefreshAuras(player);                       // ghost speed
    }

    void OnPlayerResurrect(Player* player) override
    {
        Legacy::OnResurrect(player);
    }

    void OnCreatureKill(Player* killer, Creature* killed) override
    {
        Legacy::OnKill(killer, killed);
    }

    void OnPVPKill(Player* killer, Player* killed) override
    {
        Legacy::OnKill(killer, killed);
    }

    void OnPlayerJustDied(Player* victim, Unit* /*killer*/) override
    {
        // the death dialog states the rule from this
        if (victim && !BarracksHardcore::IsPlayerbot(victim))
            SendState(victim, true);
    }
};

// 96110 Dedicated Study: +1 in the lowest tradeskill that can still go up, or
// elemental essences once every tradeskill stands at 300. (legacy_perk_param 6/0)
class spell_legacy_dedicated_study : public SpellScript
{
    PrepareSpellScript(spell_legacy_dedicated_study);

    SpellCastResult CheckStudy()
    {
        Player* player = GetCaster()->ToPlayer();
        if (!player)
            return SPELL_FAILED_BAD_TARGETS;

        if (Legacy::DedicatedStudyPreview(player) == Legacy::STUDY_NOTHING)
        {
            ChatHandler(player->GetSession()).SendSysMessage("Dedicated Study: none of your tradeskills can be raised right now.");
            return SPELL_FAILED_DONT_REPORT;
        }

        return SPELL_CAST_OK;
    }

    void Study(SpellEffIndex /*effIndex*/)
    {
        if (Player* player = GetCaster()->ToPlayer())
            Legacy::DedicatedStudy(player, GetEffectValue());
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_legacy_dedicated_study::CheckStudy);
        OnEffectHit += SpellEffectFn(spell_legacy_dedicated_study::Study, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// .legacy measure [gameobject loot id]: what every perk hook answers for the
// selected player where it stands, for checking the perks and their limits.
class legacy_commandscript : public CommandScript
{
public:
    legacy_commandscript() : CommandScript("legacy_commandscript") { }

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable legacyTable =
        {
            { "measure", HandleMeasure, rbac::RBAC_PERM_COMMAND_ACHIEVEMENT_ADD, Console::No },
        };
        static ChatCommandTable commandTable =
        {
            { "legacy", legacyTable },
        };
        return commandTable;
    }

    static bool HandleMeasure(ChatHandler* handler, Optional<uint32> gatherLoot)
    {
        Player* player = handler->getSelectedPlayerOrSelf();
        if (!player)
            return false;

        for (std::string const& line : Legacy::Measure(player, gatherLoot.value_or(0)))
            handler->SendSysMessage(line);
        return true;
    }
};

void AddSC_custom_legacy()
{
    // World::SetInitialWorldSettings runs Legacy::Load before the scripts are
    // set up. With Eternity.Legacy.Enable = 0 nothing here exists: no hooks, no
    // routes, no messages.
    if (!Legacy::IsEnabled())
        return;

    new legacy_player();
    new legacy_commandscript();
    RegisterSpellScript(spell_legacy_dedicated_study);
    AddonRequestRoutes::Register("HARDCORE", HandleRequest);
    Legacy::SetBotProbe(&BarracksHardcore::IsPlayerbot);
}
