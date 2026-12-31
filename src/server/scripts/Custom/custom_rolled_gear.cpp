/*
 * Centurion: rolled gear and monster rarity, the script half: settings, the ember's spell and two commands for testing.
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
#include "SpellInfo.h"
#include "SpellScript.h"
#include "Util.h"
#include "WorldSession.h"

using namespace Trinity::ChatCommands;

class custom_rolled_gear_world : public WorldScript
{
public:
    custom_rolled_gear_world() : WorldScript("custom_rolled_gear_world") { }

    void OnConfigLoad(bool /*reload*/) override
    {
        RolledGear::LoadConfig();
    }

    void OnStartup() override
    {
        RolledGear::MailLeftWeapons();
        RolledGear::WidenSeeds();
    }

    void OnUpdate(uint32 /*diff*/) override
    {
        RolledGear::MailLostWeapons();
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

    // .rolled monster <0-4> [modifier...]: the creature you have selected becomes white, green, blue, purple or orange,
    // with the modifiers you name (swift, feast, cowardice...) or with random ones
    static bool HandleMonster(ChatHandler* handler, uint8 rarity, Tail names)
    {
        Creature* creature = handler->getSelectedCreature();
        if (!creature || rarity >= RolledGear::RARITY_COUNT)
            return false;

        std::vector<uint8> mods;
        for (std::string_view name : Trinity::Tokenize(names, ' ', false))
        {
            uint8 mod = RolledGear::MOD_NONE + 1;
            while (mod < RolledGear::MONSTER_MOD_COUNT && !StringContainsStringI(RolledGear::MonsterModAbout(mod).name, name))
                ++mod;
            if (mod == RolledGear::MONSTER_MOD_COUNT)
                return false;
            mods.push_back(mod);
        }
        RolledGear::MakeMonster(creature, rarity, mods);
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
        handler->PSendSysMessage("Rolled gear of %s:", player->GetName().c_str());
        for (uint8 stat = 0; stat < RolledGear::STAT_COUNT; ++stat)
            if (std::string const line = RolledGear::StatLine(stat, player->GetRolledGear()[stat]); !line.empty())
                handler->SendSysMessage(line);
        return true;
    }
};

// 94700 - Wildforge Ember: used on a piece of rolled gear, one of its modifiers becomes another one
class spell_wildforge_ember : public SpellScript
{
    PrepareSpellScript(spell_wildforge_ember);

    SpellCastResult CheckItem()
    {
        return RolledGear::CanReroll(GetCaster()->ToPlayer(), GetExplTargetItem()) ? SPELL_CAST_OK : SPELL_FAILED_BAD_TARGETS;
    }

    void HandleReroll(SpellEffIndex /*effIndex*/)
    {
        Player* player = GetCaster()->ToPlayer();
        if (std::string const text = RolledGear::RerollOne(player, GetExplTargetItem()); !text.empty())
            ChatHandler(player->GetSession()).SendSysMessage(text);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_wildforge_ember::CheckItem);
        OnEffectHitTarget += SpellEffectFn(spell_wildforge_ember::HandleReroll, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// 94701 to 94718 - the orbs, in the order of RolledGear::Orb
class spell_wildforge_orb : public SpellScript
{
    PrepareSpellScript(spell_wildforge_orb);

    static constexpr uint32 FIRST_SPELL = 94701;

    RolledGear::Orb GetOrb() const { return RolledGear::Orb(GetSpellInfo()->Id - FIRST_SPELL); }

    bool Validate(SpellInfo const* spellInfo) override
    {
        return spellInfo->Id >= FIRST_SPELL && spellInfo->Id < FIRST_SPELL + RolledGear::ORB_COUNT;
    }

    bool Load() override
    {
        return GetCaster()->GetTypeId() == TYPEID_PLAYER;
    }

    SpellCastResult CheckItem()
    {
        Player* player = GetCaster()->ToPlayer();
        char const* why = RolledGear::WhyNot(player, GetExplTargetItem(), GetOrb());
        if (!why)
            return SPELL_CAST_OK;
        player->GetSession()->SendNotification("%s", why);
        return SPELL_FAILED_DONT_REPORT;
    }

    void HandleUse(SpellEffIndex /*effIndex*/)
    {
        Player* player = GetCaster()->ToPlayer();
        if (std::string const text = RolledGear::UseOrb(player, GetExplTargetItem(), GetOrb()); !text.empty())
            ChatHandler(player->GetSession()).SendSysMessage(text);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_wildforge_orb::CheckItem);
        OnEffectHitTarget += SpellEffectFn(spell_wildforge_orb::HandleUse, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

void AddSC_custom_rolled_gear()
{
    RegisterSpellScript(spell_wildforge_orb);
    RegisterSpellScript(spell_wildforge_ember);
    new custom_rolled_gear_world();
    new custom_rolled_gear_commands();
}
