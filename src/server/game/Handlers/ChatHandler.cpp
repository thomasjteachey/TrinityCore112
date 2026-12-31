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

#include "WorldSession.h"
#include "AccountMgr.h"
#include "CellImpl.h"
#include "ClientTweaksAttest.h"
#include "CharacterCache.h"
#include "Common.h"
#include "Channel.h"
#include "ChannelMgr.h"
#include "BattlegroundWS.h"
#include "BattlegroundTP.h"
#include "Chat.h"
#include "ChatPackets.h"
#include "DatabaseEnv.h"
#include "DBCStores.h"
#include "GameTime.h"
#include "GridNotifiersImpl.h"
#include "Group.h"
#include "Guild.h"
#include "GuildMgr.h"
#include "Language.h"
#include "Log.h"
#include "Miscellaneous/AddonRequestRoutes.h"
#include "Miscellaneous/Mokgora.h"
#include "Miscellaneous/Surnames.h"
#include "Miscellaneous/TournamentMode.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "MotionMaster.h"
#include "Opcodes.h"
#include "Player.h"
#include "ScriptMgr.h"
#include "SpellAuraEffects.h"
#include "Util.h"
#include "Warden.h"
#include "World.h"
#include "WorldPacket.h"
#include <algorithm>
#include <array>

namespace
{
std::array<std::string_view, 2> const CHROMI_WHISPER_NAMES = { "Chromi", "Chromie" };
ObjectGuid::LowType constexpr CHROMIE_FAKE_GUID = 1;

// The /fart emote: a small green puff without a sound, at the bottom of the squat.
uint32 constexpr FART_CLOUD_VISUAL_KIT = 12612;
Milliseconds constexpr FART_CLOUD_DELAY = 250ms;
bool IsChromiWhisperTarget(std::string const& targetName)
{
    std::string normalizedTarget = targetName;
    if (std::string::size_type realmSeparator = normalizedTarget.find('-'); realmSeparator != std::string::npos)
        normalizedTarget.erase(realmSeparator);

    if (!normalizePlayerName(normalizedTarget))
        return false;

    return std::find(CHROMI_WHISPER_NAMES.begin(), CHROMI_WHISPER_NAMES.end(), normalizedTarget) != CHROMI_WHISPER_NAMES.end();
}

Player* GetOrCreateChromiWhisperPlayer()
{
    // Deliberately never destroyed.
    //
    // This is a process-lifetime fake Player that exists only to be a whisper source.
    // Player::Create leaves default auras applied and ~Unit asserts m_appliedAuras
    // empty (Unit.cpp:561), so letting a static unique_ptr destroy it during STATIC
    // teardown aborted the process on exit - on any uptime where somebody had actually
    // whispered Chromie, since this is created lazily on the first whisper. By that
    // point World, the aura machinery and ObjectAccessor are already gone, and this
    // object is still registered with ObjectAccessor below, so there is nothing left
    // to unregister it from either.
    //
    // There is exactly one for the life of the process and the OS reclaims it at exit.
    // Same trade custom_game_lobby.cpp makes for its manager, and for the same reason.
    static WorldSession* hiddenSession = nullptr;
    static Player* hiddenChromi = nullptr;

    for (std::string_view chromiName : CHROMI_WHISPER_NAMES)
        if (Player* chromi = ObjectAccessor::FindConnectedPlayerByName(chromiName))
            return chromi;

    if (!hiddenChromi)
    {
        hiddenSession = new WorldSession(0, "chromie_hidden", std::shared_ptr<WorldSocket>(), SEC_GAMEMASTER, EXPANSION_WRATH_OF_THE_LICH_KING,
            0, Minutes(0), DEFAULT_LOCALE, 0, false);

        hiddenChromi = new Player(hiddenSession);
        hiddenChromi->GetMotionMaster()->Initialize();

        CharacterCreateInfo createInfo;
        createInfo.SetName("Chromie")
            .SetRace(RACE_GNOME)
            .SetClass(CLASS_MAGE)
            .SetGender(GENDER_FEMALE)
            .SetSkin(0)
            .SetFace(0)
            .SetHairStyle(0)
            .SetHairColor(0)
            .SetFacialHair(0)
            .SetOutfitId(0);

        if (!hiddenChromi->Create(sObjectMgr->GetGenerator<HighGuid::Player>().Generate(), &createInfo))
        {
            // Runtime, not teardown, so the world is still up and this is the one
            // place it is safe to actually destroy it.
            hiddenChromi->CleanupsBeforeDelete();
            delete hiddenChromi;
            hiddenChromi = nullptr;
            delete hiddenSession;
            hiddenSession = nullptr;
            return nullptr;
        }

        if (!sCharacterCache->HasCharacterCacheEntry(hiddenChromi->GetGUID()))
            sCharacterCache->AddCharacterCacheEntry(hiddenChromi->GetGUID(), hiddenSession->GetAccountId(), hiddenChromi->GetName(),
                hiddenChromi->GetNativeGender(), hiddenChromi->GetRace(), hiddenChromi->GetClass(), hiddenChromi->GetLevel());

        hiddenChromi->SetGameMaster(true);
        hiddenChromi->SetAcceptWhispers(true);
        hiddenChromi->SetGMVisible(false);
        hiddenSession->SetPlayer(hiddenChromi);
        ObjectAccessor::AddObject(hiddenChromi);
    }

    return hiddenChromi;
}

std::string_view GetRandomChromiCatFact()
{
    static constexpr std::array catFacts =
    {
        "CAT FACT 1: Cats can rotate their ears up to 180 degrees.",
        "CAT FACT 2: A cat can jump about six times its body length in one leap.",
        "CAT FACT 3: Every cat's nose print is unique.",
        "CAT FACT 4: Cats have a reflective eye layer called the tapetum lucidum.",
        "CAT FACT 5: Most cats sleep between 12 and 16 hours a day.",
        "CAT FACT 6: Kittens are born with blue eyes that can change color later.",
        "CAT FACT 7: A cat's whiskers are about as wide as its body.",
        "CAT FACT 8: Cats use their whiskers to detect nearby objects in the dark.",
        "CAT FACT 9: Domestic cats can run at speeds of around 30 mph (48 km/h).",
        "CAT FACT 10: Cats have five toes on their front paws and four on most back paws.",
        "CAT FACT 11: The scientific name for a domestic cat is Felis catus.",
        "CAT FACT 12: Cats groom themselves to help regulate body temperature.",
        "CAT FACT 13: A cat's purr often falls in a frequency range linked to healing.",
        "CAT FACT 14: Cats can make over 100 different vocal sounds.",
        "CAT FACT 15: Adult cats generally meow mostly to communicate with humans.",
        "CAT FACT 16: A group of cats is called a clowder.",
        "CAT FACT 17: A female cat is called a queen.",
        "CAT FACT 18: A male cat is called a tom.",
        "CAT FACT 19: Newborn kittens cannot fully retract their claws until they are a few weeks old.",
        "CAT FACT 20: Cats have a special righting reflex that helps them land on their feet.",
        "CAT FACT 21: A cat's collarbone is tiny and not attached like in humans.",
        "CAT FACT 22: Cats have an extra scent organ on the roof of the mouth.",
        "CAT FACT 23: The flehmen response helps cats analyze scents more deeply.",
        "CAT FACT 24: Cats are crepuscular, meaning most active at dawn and dusk.",
        "CAT FACT 25: House cats share about 95% of their DNA with tigers.",
        "CAT FACT 26: Cats can hear higher frequencies than humans and many dogs.",
        "CAT FACT 27: Cat whiskers are rooted deeply and connected to nerves.",
        "CAT FACT 28: Cats have a third eyelid called the nictitating membrane.",
        "CAT FACT 29: Many cats are lactose intolerant as adults.",
        "CAT FACT 30: Cats sweat mainly through their paw pads.",
        "CAT FACT 31: Tail position is a key part of cat body language.",
        "CAT FACT 32: Slow blinking is often a sign of trust in cats.",
        "CAT FACT 33: Cats can be right-pawed or left-pawed.",
        "CAT FACT 34: A cat's heartbeat is faster than a human's at rest.",
        "CAT FACT 35: Cats have excellent balance thanks to their inner ear and tail.",
        "CAT FACT 36: Some cats are naturally polydactyl and have extra toes.",
        "CAT FACT 37: The first cloned pet cat was named CC, short for Copy Cat.",
        "CAT FACT 38: Cats can rotate each ear independently.",
        "CAT FACT 39: Cats rely heavily on scent to identify people and places.",
        "CAT FACT 40: A cat's rough tongue is covered in tiny backward-facing spines.",
        "CAT FACT 41: Those tongue spines are made of keratin, like human fingernails.",
        "CAT FACT 42: Cats bury waste instinctively to avoid attracting predators.",
        "CAT FACT 43: Not all cats respond to catnip; sensitivity is genetic.",
        "CAT FACT 44: Catnip sensitivity usually appears after kittenhood.",
        "CAT FACT 45: Cats can chirp and chatter when watching birds or small prey.",
        "CAT FACT 46: Kneading behavior often starts in kittenhood while nursing.",
        "CAT FACT 47: Cats have fewer taste receptors for sweetness than humans.",
        "CAT FACT 48: A cat's field of view is wider than a human's.",
        "CAT FACT 49: Cats are generally farsighted compared with humans.",
        "CAT FACT 50: Each cat has a unique pattern of tabby stripes or spots.",
        "CAT FACT 51: Tortoiseshell and calico cats are usually female.",
        "CAT FACT 52: Cats can recognize their names, even if they ignore them.",
        "CAT FACT 53: Purring does not always mean a cat is happy; it can also self-soothe.",
        "CAT FACT 54: Cats mark territory by rubbing scent glands on objects.",
        "CAT FACT 55: Cats have about 300 million neurons in their cerebral cortex, supporting strong sensory processing.",
        "CAT FACT 56: Cats can dream during REM sleep.",
        "CAT FACT 57: Whisker fatigue can make some cats dislike deep food bowls.",
        "CAT FACT 58: Cats can drink seawater better than many mammals thanks to efficient kidneys.",
        "CAT FACT 59: The world's oldest known pet cat was found in a 9,500-year-old burial.",
        "CAT FACT 60: Ancient Egyptians revered cats and associated them with protection.",
        "CAT FACT 61: Cats can learn routines and anticipate regular schedules.",
        "CAT FACT 62: Domestic cats can live 15 years or more with good care.",
        "CAT FACT 63: Black cats are considered lucky in some cultures.",
        "CAT FACT 64: Cats can use different meows to ask for food, attention, or access.",
        "CAT FACT 65: A cat's tail can contain nearly 10% of its body's bones.",
        "CAT FACT 66: Cats use paw pads to sense vibrations in the ground.",
        "CAT FACT 67: Socialized cats can form strong bonds with people and other pets.",
        "CAT FACT 68: Some cats enjoy puzzle feeders that stimulate hunting instincts.",
        "CAT FACT 69: Indoor cats with daily interactive play are less likely to develop obesity-related health issues."
    };

    return catFacts[urand(0, catFacts.size() - 1)];
}

bool HandleWSGFlagSyncRequest(Player* sender, uint32 type, uint32 lang, std::string const& msg)
{
    if (!sender || lang != LANG_ADDON || type != CHAT_MSG_BATTLEGROUND)
        return false;

    std::size_t const separator = msg.find('\t');
    if (separator == std::string::npos)
        return false;

    if (msg.compare(0, separator, "CWSGREQ") != 0 || msg.compare(separator + 1, std::string::npos, "FULL") != 0)
        return false;

    if (Battleground* battleground = sender->GetBattleground())
    {
        if (battleground->GetStatus() != STATUS_IN_PROGRESS)
            return true;

        switch (battleground->GetTypeID())
        {
            case BATTLEGROUND_WS:
                static_cast<BattlegroundWS*>(battleground)->SendWSGFlagFullStateTo(sender);
                break;
            case BATTLEGROUND_TP:
                static_cast<BattlegroundTP*>(battleground)->SendCTFFlagFullStateTo(sender);
                break;
            default:
                break;
        }
    }

    return true;
}

// The multi-team arena frames (CenturionSquadFrames.lua) ask for the whole
// picture once their UI is up: every squad's roster and state, or "SQ:-"
// outside a squad match, which clears them.
bool HandleSquadFeedRequest(Player* sender, uint32 lang, std::string const& msg)
{
    if (!sender || lang != LANG_ADDON || msg != "CCGAMEREQ\tSQUADS")
        return false;

    if (Battleground* battleground = sender->GetBattleground())
        battleground->SendSquadFeedTo(sender);
    else
        Battleground::SendSquadFeedLine(sender, "SQ:-");
    return true;
}

// A client that can show a third talent spec says so once its UI is up. Until
// then it is sent two at most, because the stock client has room for two and
// believes whatever count the packet carries.
bool HandleTalentGroupsRequest(Player* sender, uint32 lang, std::string const& msg)
{
    static constexpr std::string_view Request = "CCGAMEREQ\tTALENTGROUPS:";
    if (!sender || lang != LANG_ADDON || !StringStartsWith(msg, Request))
        return false;

    uint8 const groups = uint8(std::clamp<int32>(atoi(msg.c_str() + Request.size()), STOCK_CLIENT_TALENT_SPECS, MAX_TALENT_SPECS));
    WorldSession* session = sender->GetSession();
    if (session->GetClientTalentGroups() != groups)
    {
        session->SetClientTalentGroups(groups);
        if (sender->GetSpecsCount() > STOCK_CLIENT_TALENT_SPECS)
            sender->SendTalentsInfoData(false);
    }

    return true;
}

bool HandleCustomGameRulesRequest(Player* sender, uint32 type, uint32 lang, std::string const& msg)
{
    if (!sender || lang != LANG_ADDON || type != CHAT_MSG_BATTLEGROUND || msg != "CCGAMEREQ\tRULES")
        return false;

    if (Battleground* battleground = sender->GetBattleground())
        battleground->SendCustomGameRulesTo(sender);

    return true;
}

}

inline bool isNasty(uint8 c)
{
    if (c == '\t')
        return false;
    if (c <= '\037') // ASCII control block
        return true;
    return false;
}

void WorldSession::HandleMessagechatOpcode(WorldPacket& recvData)
{
    uint32 type;
    uint32 lang;

    recvData >> type;
    recvData >> lang;

    if (type >= MAX_CHAT_MSG_TYPE)
    {
        TC_LOG_ERROR("network", "CHAT: Wrong message type received: {}", type);
        recvData.rfinish();
        return;
    }

    if (lang == LANG_UNIVERSAL && type != CHAT_MSG_AFK && type != CHAT_MSG_DND)
    {
        TC_LOG_ERROR("entities.player.cheat", "CMSG_MESSAGECHAT: Possible hacking-attempt: {} tried to send a message in universal language", GetPlayerInfo());
        SendNotification(LANG_UNKNOWN_LANGUAGE);
        recvData.rfinish();
        return;
    }

    Player* sender = GetPlayer();

    //TC_LOG_DEBUG("CHAT: packet received. type {}, lang {}", type, lang);

    // prevent talking at unknown language (cheating)
    LanguageDesc const* langDesc = GetLanguageDescByID(lang);
    if (!langDesc)
    {
        SendNotification(LANG_UNKNOWN_LANGUAGE);
        recvData.rfinish();
        return;
    }

    // An All-Star persona is swapped on in place, so the client keeps the chat
    // language it chose at zone-in for the real character's race, which the
    // borrowed kit may not know. Every line goes out as Universal anyway
    // (ChatHandler::BuildChatPacket), so the language is not checked.
    if (langDesc->skill_id != 0 && !sender->HasSkill(langDesc->skill_id) && !sender->HasAllStarPersona())
    {
        // also check SPELL_AURA_COMPREHEND_LANGUAGE (client offers option to speak in that language)
        Unit::AuraEffectList const& langAuras = sender->GetAuraEffectsByType(SPELL_AURA_COMPREHEND_LANGUAGE);
        bool foundAura = false;
        for (Unit::AuraEffectList::const_iterator i = langAuras.begin(); i != langAuras.end(); ++i)
        {
            if ((*i)->GetMiscValue() == int32(lang))
            {
                foundAura = true;
                break;
            }
        }
        if (!foundAura)
        {
            SendNotification(LANG_NOT_LEARNED_LANGUAGE);
            recvData.rfinish();
            return;
        }
    }

    if (lang == LANG_ADDON)
    {
        // LANG_ADDON is only valid for the following message types
        switch (type)
        {
            case CHAT_MSG_PARTY:
            case CHAT_MSG_RAID:
            case CHAT_MSG_GUILD:
            case CHAT_MSG_BATTLEGROUND:
            case CHAT_MSG_WHISPER:
                // check if addon messages are disabled
                if (!sWorld->getBoolConfig(CONFIG_ADDON_CHANNEL))
                {
                    recvData.rfinish();
                    return;
                }
                break;
            default:
                TC_LOG_ERROR("network", "Player {}{} sent a chatmessage with an invalid language/message type combination",
                                                     GetPlayer()->GetName(), GetPlayer()->GetGUID().ToString());

                recvData.rfinish();
                return;
        }
    }
    else
    {
        // send in universal language if player in .gm on mode (ignore spell effects)
        if (sender->IsGameMaster())
            lang = LANG_UNIVERSAL;
        else
        {
            Unit::AuraEffectList const& ModLangAuras = sender->GetAuraEffectsByType(SPELL_AURA_MOD_LANGUAGE);
            if (!ModLangAuras.empty())
                lang = ModLangAuras.front()->GetMiscValue();
            else if (HasPermission(rbac::RBAC_PERM_TWO_SIDE_INTERACTION_CHAT))
                lang = LANG_UNIVERSAL;
            else
            {
                switch (type)
                {
                    case CHAT_MSG_PARTY:
                    case CHAT_MSG_PARTY_LEADER:
                    case CHAT_MSG_RAID:
                    case CHAT_MSG_RAID_LEADER:
                    case CHAT_MSG_RAID_WARNING:
                        // allow two side chat at group channel if two side group allowed
                        if (sWorld->getBoolConfig(CONFIG_ALLOW_TWO_SIDE_INTERACTION_GROUP))
                            lang = LANG_UNIVERSAL;
                        break;
                    case CHAT_MSG_GUILD:
                    case CHAT_MSG_OFFICER:
                        // allow two side chat at guild channel if two side guild allowed
                        if (sWorld->getBoolConfig(CONFIG_ALLOW_TWO_SIDE_INTERACTION_GUILD))
                            lang = LANG_UNIVERSAL;
                        break;
                }
            }
        }
    }

    if (!CanSpeak())
    {
        std::string timeStr = secsToTimeString(m_muteTime - GameTime::GetGameTime());
        SendNotification(GetTrinityString(LANG_WAIT_BEFORE_SPEAKING), timeStr.c_str());
        recvData.rfinish(); // Prevent warnings
        return;
    }

    if (type != CHAT_MSG_AFK && type != CHAT_MSG_DND)
        sender->UpdateSpeakTime(lang == LANG_ADDON ? Player::ChatFloodThrottle::ADDON : Player::ChatFloodThrottle::REGULAR);

    if (sender->HasAura(1852) && type != CHAT_MSG_WHISPER)
    {
        SendNotification(GetTrinityString(LANG_GM_SILENCE), sender->GetName().c_str());
        recvData.rfinish();
        return;
    }

    std::string to, channel, msg;
    switch (type)
    {
        case CHAT_MSG_SAY:
        case CHAT_MSG_EMOTE:
        case CHAT_MSG_YELL:
        case CHAT_MSG_PARTY:
        case CHAT_MSG_PARTY_LEADER:
        case CHAT_MSG_GUILD:
        case CHAT_MSG_OFFICER:
        case CHAT_MSG_RAID:
        case CHAT_MSG_RAID_LEADER:
        case CHAT_MSG_RAID_WARNING:
        case CHAT_MSG_BATTLEGROUND:
        case CHAT_MSG_BATTLEGROUND_LEADER:
        case CHAT_MSG_AFK:
        case CHAT_MSG_DND:
            msg = recvData.ReadCString(lang != LANG_ADDON);
            break;
        case CHAT_MSG_WHISPER:
            recvData >> to;
            msg = recvData.ReadCString(lang != LANG_ADDON);
            break;
        case CHAT_MSG_CHANNEL:
            recvData >> channel;
            msg = recvData.ReadCString(lang != LANG_ADDON);
            break;
    }

    if (msg.size() > 255)
        return;

    // Our Warden module also uses SendAddonMessage as a way to communicate Lua check results to the server, see if this is that
    if ((type == CHAT_MSG_GUILD) && (lang == LANG_ADDON))
    {
        if (_warden && _warden->ProcessLuaCheckResponse(msg))
            return;
    }

    // no chat commands in AFK/DND autoreply, and it can be empty
    if (!(type == CHAT_MSG_AFK || type == CHAT_MSG_DND))
    {
        if (msg.empty())
            return;
        if (HandleWSGFlagSyncRequest(sender, type, lang, msg))
            return;
        if (HandleCustomGameRulesRequest(sender, type, lang, msg))
            return;
        if (HandleSquadFeedRequest(sender, lang, msg))
            return;
        if (HandleTalentGroupsRequest(sender, lang, msg))
            return;
        // The mount journal can open while the pet is dismissed or temporarily
        // unsummoned. Use the same living pet as the Beast Rider aura.
        if (lang == LANG_ADDON && type == CHAT_MSG_WHISPER && msg == "CCGAMEREQ\tBEASTRIDER")
        {
            WorldPacket data;
            ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER, LANG_ADDON, ObjectGuid::Empty, ObjectGuid::Empty,
                "CCGAME\tBEASTRIDER:" + std::to_string(sender->GetLivingPetDisplayId()), 0);
            sender->SendDirectMessage(&data);
            return;
        }
        if (Tournament::HandleAddonRequest(sender, lang, msg))
            return;
        if (ClientTweaksAttest::HandleToken(sender, type, lang, msg))
            return;
        // CCGAMEREQ verbs a script registered - the inn bounty boards, which
        // need the playerbot fleet and the hardcore rules to answer.
        if (AddonRequestRoutes::Dispatch(sender, lang, msg))
            return;
        // Above the command parser on purpose: Mok'gora is a player-facing
        // feature and _ParseCommands refuses regular accounts outright, so a
        // spoken ".mokgora" would never reach a handler registered as a
        // command. This takes both that and the addon's own protocol.
        if (Mokgora::HandleChatMessage(sender, type, lang, msg))
            return;

        // CCGAME is the server's own channel TO the Centurion addons (bot map,
        // bot stats, GM online list, battleground rules). A client never sends
        // on it - the requests travel as CCGAMEREQ, CCGACK, CWSGREQ and the
        // TrinityCore command channel, none of which this matches - so one sent
        // by a player is a forgery meant to plant data in somebody's window.
        if (lang == LANG_ADDON && StringStartsWith(msg, "CCGAME\t"))
            return;

        if (lang == LANG_ADDON)
        {
            if (AddonChannelCommandHandler(this).ParseCommands(msg.c_str()))
                return;
        }
        else
        {
            if (ChatHandler(this).ParseCommands(msg.c_str()))
                return;
        }
    }

    // do message validity checks
    if (lang != LANG_ADDON)
    {
        // cut at the first newline or carriage return
        std::string::size_type pos = msg.find_first_of("\n\r");
        if (pos == 0)
            return;
        else if (pos != std::string::npos)
            msg.erase(pos);

        // abort on any sort of nasty character
        for (uint8 c : msg)
            if (isNasty(c))
            {
                TC_LOG_ERROR("network", "Player {} {} sent a message containing invalid character {} - blocked", GetPlayer()->GetName(),
                    GetPlayer()->GetGUID().ToString(), uint8(c));
                return;
            }

        // collapse multiple spaces into one
        if (sWorld->getBoolConfig(CONFIG_CHAT_FAKE_MESSAGE_PREVENTING))
        {
            auto end = std::unique(msg.begin(), msg.end(), [](char c1, char c2) { return (c1 == ' ') && (c2 == ' '); });
            msg.erase(end, msg.end());
        }

        // validate hyperlinks
        if (!ValidateHyperlinksAndMaybeKick(msg))
            return;
    }

    switch (type)
    {
        // Centurion: the dead may speak too, corpse or ghost. The stock core
        // dropped say, yell and emote from them without a word (Player::Say).
        case CHAT_MSG_SAY:
        {
            if (sender->GetLevel() < sWorld->getIntConfig(CONFIG_CHAT_SAY_LEVEL_REQ))
            {
                SendNotification(GetTrinityString(LANG_SAY_REQ), sWorld->getIntConfig(CONFIG_CHAT_SAY_LEVEL_REQ));
                return;
            }

            sender->Say(msg, Language(lang));
            break;
        }
        case CHAT_MSG_EMOTE:
        {
            if (sender->GetLevel() < sWorld->getIntConfig(CONFIG_CHAT_EMOTE_LEVEL_REQ))
            {
                SendNotification(GetTrinityString(LANG_SAY_REQ), sWorld->getIntConfig(CONFIG_CHAT_EMOTE_LEVEL_REQ));
                return;
            }

            sender->TextEmote(msg);
            break;
        }
        case CHAT_MSG_YELL:
        {
            if (sender->GetLevel() < sWorld->getIntConfig(CONFIG_CHAT_YELL_LEVEL_REQ))
            {
                SendNotification(GetTrinityString(LANG_SAY_REQ), sWorld->getIntConfig(CONFIG_CHAT_YELL_LEVEL_REQ));
                return;
            }

            sender->Yell(msg, Language(lang));
            break;
        }
        case CHAT_MSG_WHISPER:
        {
            // The Centurion whisper box keeps two words together as the target,
            // since nearly every name now has a family name
            // (Miscellaneous/Surnames.h). Chromi has none: "/w Chromi hi there"
            // arrives as "Chromi Hi" and "there".
            if (lang != LANG_ADDON && to.find(' ') != std::string::npos && IsChromiWhisperTarget(to.substr(0, to.find(' '))))
            {
                msg = to.substr(to.find(' ') + 1) + ' ' + msg;
                to.erase(to.find(' '));
            }

            if (IsChromiWhisperTarget(to))
            {
                if (Player* chromi = GetOrCreateChromiWhisperPlayer())
                {
                    sender->Whisper(msg, Language(lang), chromi);
                    chromi->Whisper(GetRandomChromiCatFact(), LANG_UNIVERSAL, sender);
                }

                return;
            }

            // The second word as the sender typed it, before normalization
            // capitalizes it: it may be going back into the message.
            std::string rawSecondWord;
            if (std::size_t const rawSpace = to.find(' '); rawSpace != std::string::npos)
                rawSecondWord = to.substr(rawSpace + 1);

            if (!normalizePlayerName(to))
            {
                SendPlayerNotFoundNotice(to);
                break;
            }

            // "/w Elgrom Fernbloom hi" reached us split on the space inside the
            // name: the target is "Elgrom" and the family name is at the front
            // of the message (Miscellaneous/Surnames.h). Put them back together.
            // And the other way round: the whisper box sends two words, so
            // "/w Elgrom hi there" comes as the target "Elgrom Hi". Hand that
            // second word back to the message.
            if (lang != LANG_ADDON && !Surnames::JoinWhisperTarget(to, msg))
                Surnames::SplitWhisperTarget(to, msg, rawSecondWord);

            // A transient clone in the sender's match (battleground fill, a
            // Violet Hold ally, a "Dark" mirror) plays under an internal name
            // and is shown under its character-cache one - the name typed here.
            // The name index never holds that, so the plain lookup finds nobody,
            // or the clone's source character somewhere in the world, which is
            // not the unit the sender is looking at. Ask the match first.
            Player* receiver = nullptr;
            if (Battleground* battleground = sender->GetBattleground())
            {
                receiver = battleground->FindTransientPlayerByDisplayName(to, sender->GetBGTeam());

                // "/w Elgrom drop" arrives as "Elgrom Drop". SplitWhisperTarget
                // only hands the word back when the first name is unique across
                // every character, which a copy's source need not be; the match
                // itself can still say who "Elgrom" is.
                std::size_t const space = to.find(' ');
                if (!receiver && lang != LANG_ADDON && space != std::string::npos &&
                    !sCharacterCache->GetCharacterCacheByFullName(to))
                {
                    if (Player* firstNameMatch = battleground->FindTransientPlayerByDisplayName(
                        std::string_view(to).substr(0, space), sender->GetBGTeam()))
                    {
                        receiver = firstNameMatch;
                        msg = (rawSecondWord.empty() ? to.substr(space + 1) : rawSecondWord) + ' ' + msg;
                        to.erase(space);
                    }
                }
            }
            // The whole name (Miscellaneous/Surnames.h): the online name map
            // knows first names only, which since family names arrived no
            // longer say who is meant.
            if (!receiver)
                receiver = ObjectAccessor::FindConnectedPlayerByFullName(to);

            // A whisper is not worth refusing over a family name the sender did
            // not type: a first name only one character answers to still finds
            // them. Two characters sharing it finds neither, which is the whole
            // reason the rest of the server asks for the pair.
            if (!receiver)
                if (ObjectGuid const guid = sCharacterCache->GetCharacterGuidByName(to))
                    receiver = ObjectAccessor::FindConnectedPlayer(guid);
            if (!receiver || (lang != LANG_ADDON && !receiver->isAcceptWhispers() && receiver->GetSession()->HasPermission(rbac::RBAC_PERM_CAN_FILTER_WHISPERS) && !receiver->IsInWhisperWhiteList(sender->GetGUID())))
            {
                SendPlayerNotFoundNotice(to);
                return;
            }

            // Apply checks only if receiver is not already in whitelist and if receiver is not a GM with ".whisper on"
            if (!receiver->IsInWhisperWhiteList(sender->GetGUID()) && !receiver->IsGameMasterAcceptingWhispers())
            {
                if (!sender->IsGameMaster() && sender->GetLevel() < sWorld->getIntConfig(CONFIG_CHAT_WHISPER_LEVEL_REQ))
                {
                    SendNotification(GetTrinityString(LANG_WHISPER_REQ), sWorld->getIntConfig(CONFIG_CHAT_WHISPER_LEVEL_REQ));
                    return;
                }

                if (GetPlayer()->GetTeam() != receiver->GetTeam() && !HasPermission(rbac::RBAC_PERM_TWO_SIDE_INTERACTION_CHAT))
                {
                    SendWrongFactionNotice();
                    return;
                }
            }

            if (GetPlayer()->HasAura(1852) && !receiver->IsGameMaster())
            {
                SendNotification(GetTrinityString(LANG_GM_SILENCE), GetPlayer()->GetName().c_str());
                return;
            }

            // If player is a Gamemaster and doesn't accept whisper, we auto-whitelist every player that the Gamemaster is talking to
            // We also do that if a player is under the required level for whispers.
            if (receiver->GetLevel() < sWorld->getIntConfig(CONFIG_CHAT_WHISPER_LEVEL_REQ) ||
                (HasPermission(rbac::RBAC_PERM_CAN_FILTER_WHISPERS) && !sender->isAcceptWhispers() && !sender->IsInWhisperWhiteList(receiver->GetGUID())))
                sender->AddWhisperWhiteList(receiver->GetGUID());

            GetPlayer()->Whisper(msg, Language(lang), receiver);
            break;
        }
        case CHAT_MSG_PARTY:
        case CHAT_MSG_PARTY_LEADER:
        {
            // if player is in battleground, he cannot say to battleground members by /p
            Group* group = GetPlayer()->GetOriginalGroup();
            if (!group)
            {
                group = sender->GetGroup();
                if (!group || group->isBGGroup())
                    return;
            }

            if (type == CHAT_MSG_PARTY_LEADER && !group->IsLeader(sender->GetGUID()))
                return;

            sScriptMgr->OnPlayerChat(GetPlayer(), type, lang, msg, group);

            WorldPacket data;
            ChatHandler::BuildChatPacket(data, ChatMsg(type), Language(lang), sender, nullptr, msg);
            group->BroadcastPacket(&data, false, group->GetMemberGroup(GetPlayer()->GetGUID()));
            break;
        }
        case CHAT_MSG_GUILD:
        {
            if (GetPlayer()->GetGuildId())
            {
                if (Guild* guild = sGuildMgr->GetGuildById(GetPlayer()->GetGuildId()))
                {
                    sScriptMgr->OnPlayerChat(GetPlayer(), type, lang, msg, guild);

                    guild->BroadcastToGuild(this, false, msg, lang == LANG_ADDON ? LANG_ADDON : LANG_UNIVERSAL);
                }
            }
            break;
        }
        case CHAT_MSG_OFFICER:
        {
            if (GetPlayer()->GetGuildId())
            {
                if (Guild* guild = sGuildMgr->GetGuildById(GetPlayer()->GetGuildId()))
                {
                    sScriptMgr->OnPlayerChat(GetPlayer(), type, lang, msg, guild);

                    guild->BroadcastToGuild(this, true, msg, lang == LANG_ADDON ? LANG_ADDON : LANG_UNIVERSAL);
                }
            }
            break;
        }
        case CHAT_MSG_RAID:
        {
            // if player is in battleground, he cannot say to battleground members by /ra
            Group* group = GetPlayer()->GetOriginalGroup();
            if (!group)
            {
                group = GetPlayer()->GetGroup();
                if (!group || group->isBGGroup() || !group->isRaidGroup())
                    return;
            }

            sScriptMgr->OnPlayerChat(GetPlayer(), type, lang, msg, group);

            WorldPacket data;
            ChatHandler::BuildChatPacket(data, CHAT_MSG_RAID, Language(lang), sender, nullptr, msg);
            group->BroadcastPacket(&data, false);
            break;
        }
        case CHAT_MSG_RAID_LEADER:
        {
            // if player is in battleground, he cannot say to battleground members by /ra
            Group* group = GetPlayer()->GetOriginalGroup();
            if (!group)
            {
                group = GetPlayer()->GetGroup();
                if (!group || group->isBGGroup() || !group->isRaidGroup() || !group->IsLeader(sender->GetGUID()))
                    return;
            }

            sScriptMgr->OnPlayerChat(GetPlayer(), type, lang, msg, group);

            WorldPacket data;
            ChatHandler::BuildChatPacket(data, CHAT_MSG_RAID_LEADER, Language(lang), sender, nullptr, msg);
            group->BroadcastPacket(&data, false);
            break;
        }
        case CHAT_MSG_RAID_WARNING:
        {
            Group* group = GetPlayer()->GetGroup();
            if (!group || !(group->isRaidGroup() || sWorld->getBoolConfig(CONFIG_CHAT_PARTY_RAID_WARNINGS)) || !(group->IsLeader(GetPlayer()->GetGUID()) || group->IsAssistant(GetPlayer()->GetGUID())) || group->isBGGroup())
                return;

            sScriptMgr->OnPlayerChat(GetPlayer(), type, lang, msg, group);

            WorldPacket data;
            //in battleground, raid warning is sent only to players in battleground - code is ok
            ChatHandler::BuildChatPacket(data, CHAT_MSG_RAID_WARNING, Language(lang), sender, nullptr, msg);
            group->BroadcastPacket(&data, false);
            break;
        }
        case CHAT_MSG_BATTLEGROUND:
        {
            //battleground raid is always in Player->GetGroup(), never in GetOriginalGroup()
            Group* group = GetPlayer()->GetGroup();
            if (!group || !group->isBGGroup())
                return;

            sScriptMgr->OnPlayerChat(GetPlayer(), type, lang, msg, group);

            WorldPacket data;
            ChatHandler::BuildChatPacket(data, CHAT_MSG_BATTLEGROUND, Language(lang), sender, nullptr, msg);
            group->BroadcastPacket(&data, false);
            break;
        }
        case CHAT_MSG_BATTLEGROUND_LEADER:
        {
            // battleground raid is always in Player->GetGroup(), never in GetOriginalGroup()
            Group* group = GetPlayer()->GetGroup();
            if (!group || !group->isBGGroup() || !group->IsLeader(GetPlayer()->GetGUID()))
                return;

            sScriptMgr->OnPlayerChat(GetPlayer(), type, lang, msg, group);

            WorldPacket data;
            ChatHandler::BuildChatPacket(data, CHAT_MSG_BATTLEGROUND_LEADER, Language(lang), sender, nullptr, msg);;
            group->BroadcastPacket(&data, false);
            break;
        }
        case CHAT_MSG_CHANNEL:
        {
            if (!HasPermission(rbac::RBAC_PERM_SKIP_CHECK_CHAT_CHANNEL_REQ))
            {
                if (sender->GetLevel() < sWorld->getIntConfig(CONFIG_CHAT_CHANNEL_LEVEL_REQ))
                {
                    SendNotification(GetTrinityString(LANG_CHANNEL_REQ), sWorld->getIntConfig(CONFIG_CHAT_CHANNEL_LEVEL_REQ));
                    return;
                }
            }

            if (Channel* chn = ChannelMgr::GetChannelForPlayerByNamePart(channel, sender))
            {
                sScriptMgr->OnPlayerChat(sender, type, lang, msg, chn);
                chn->Say(sender->GetGUID(), msg, lang);
            }
            break;
        }
        case CHAT_MSG_AFK:
        {
            if (!sender->IsInCombat())
            {
                if (sender->isAFK())                       // Already AFK
                {
                    if (msg.empty())
                        sender->ToggleAFK();               // Remove AFK
                    else
                        sender->autoReplyMsg = msg;        // Update message
                }
                else                                        // New AFK mode
                {
                    sender->autoReplyMsg = msg.empty() ? GetTrinityString(LANG_PLAYER_AFK_DEFAULT) : msg;

                    if (sender->isDND())
                        sender->ToggleDND();

                    sender->ToggleAFK();
                }

                sScriptMgr->OnPlayerChat(sender, type, lang, msg);
            }
            break;
        }
        case CHAT_MSG_DND:
        {
            if (sender->isDND())                           // Already DND
            {
                if (msg.empty())
                    sender->ToggleDND();                   // Remove DND
                else
                    sender->autoReplyMsg = msg;            // Update message
            }
            else                                            // New DND mode
            {
                sender->autoReplyMsg = msg.empty() ? GetTrinityString(LANG_PLAYER_DND_DEFAULT) : msg;

                if (sender->isAFK())
                    sender->ToggleAFK();

                sender->ToggleDND();
            }

            sScriptMgr->OnPlayerChat(sender, type, lang, msg);
            break;
        }
        default:
            TC_LOG_ERROR("network", "CHAT: unknown message type {}, lang: {}", type, lang);
            break;
    }
}

void WorldSession::HandleEmoteOpcode(WorldPackets::Chat::EmoteClient& packet)
{
    Emote emoteId = static_cast<Emote>(packet.EmoteID);

    // restrict to the only emotes hardcoded in client
    if (emoteId != EMOTE_ONESHOT_NONE && emoteId != EMOTE_ONESHOT_WAVE)
        return;

    if (!_player->IsAlive() || _player->HasUnitState(UNIT_STATE_DIED))
        return;

    sScriptMgr->OnPlayerEmote(_player, emoteId);
    _player->HandleEmoteCommand(emoteId);
}

namespace Trinity
{
    class EmoteChatBuilder
    {
        public:
            EmoteChatBuilder(Player const& player, uint32 text_emote, uint32 emote_num, Unit const* target)
                : i_player(player), i_text_emote(text_emote), i_emote_num(emote_num), i_target(target) { }

            void operator()(WorldPacket& data, LocaleConstant loc_idx)
            {
                std::string const name(i_target ? i_target->GetNameForLocaleIdx(loc_idx) : "");
                uint32 namlen = name.size();

                data.Initialize(SMSG_TEXT_EMOTE, 20 + namlen);
                data << i_player.GetGUID();
                data << uint32(i_text_emote);
                data << uint32(i_emote_num);
                data << uint32(namlen);
                if (namlen > 1)
                    data << name;
                else
                    data << uint8(0x00);
            }

        private:
            Player const& i_player;
            uint32        i_text_emote;
            uint32        i_emote_num;
            Unit const*   i_target;
    };
}                                                           // namespace Trinity

void WorldSession::HandleTextEmoteOpcode(WorldPacket& recvData)
{
    if (!GetPlayer()->IsAlive())
        return;

    if (!CanSpeak())
    {
        std::string timeStr = secsToTimeString(m_muteTime - GameTime::GetGameTime());
        SendNotification(GetTrinityString(LANG_WAIT_BEFORE_SPEAKING), timeStr.c_str());
        return;
    }

    uint32 text_emote, emoteNum;
    ObjectGuid guid;

    recvData >> text_emote;
    recvData >> emoteNum;
    recvData >> guid;

    sScriptMgr->OnPlayerTextEmote(GetPlayer(), text_emote, emoteNum, guid);

    EmotesTextEntry const* em = sEmotesTextStore.LookupEntry(text_emote);
    if (!em)
        return;

    Emote emote = static_cast<Emote>(em->EmoteID);

    // EmotesText.dbc gives /fart only its text: squat (the landing pose of a jump) and let out a little gas cloud.
    if (text_emote == TEXT_EMOTE_FART)
    {
        emote = EMOTE_ONESHOT_JUMPEND;
        if (!GetPlayer()->HasUnitState(UNIT_STATE_DIED))
        {
            Player* player = GetPlayer();
            player->m_Events.AddEventAtOffset([player]() { player->SendPlaySpellVisual(FART_CLOUD_VISUAL_KIT); }, FART_CLOUD_DELAY);
        }
    }

    bool sendTextEmote = true;

    switch (emote)
    {
        case EMOTE_STATE_SLEEP:
        case EMOTE_STATE_SIT:
        case EMOTE_STATE_KNEEL:
            sendTextEmote = false;
            break;
        case EMOTE_ONESHOT_NONE:
            break;
        default:
            // Only allow text-emotes for "dead" entities (feign death included)
            if (GetPlayer()->HasUnitState(UNIT_STATE_DIED))
                break;
            GetPlayer()->HandleEmoteCommand(emote);
            break;
    }

    Unit* unit = ObjectAccessor::GetUnit(*_player, guid);

    if (sendTextEmote)
    {
        CellCoord p = Trinity::ComputeCellCoord(GetPlayer()->GetPositionX(), GetPlayer()->GetPositionY());

        Cell cell(p);
        cell.SetNoCreate();

        Trinity::EmoteChatBuilder emote_builder(*GetPlayer(), text_emote, emoteNum, unit);
        Trinity::LocalizedPacketDo<Trinity::EmoteChatBuilder > emote_do(emote_builder);
        Trinity::PlayerDistWorker<Trinity::LocalizedPacketDo<Trinity::EmoteChatBuilder > > emote_worker(GetPlayer(), sWorld->getFloatConfig(CONFIG_LISTEN_RANGE_TEXTEMOTE), emote_do);
        TypeContainerVisitor<Trinity::PlayerDistWorker<Trinity::LocalizedPacketDo<Trinity::EmoteChatBuilder> >, WorldTypeMapContainer> message(emote_worker);
        cell.Visit(p, message, *GetPlayer()->GetMap(), *GetPlayer(), sWorld->getFloatConfig(CONFIG_LISTEN_RANGE_TEXTEMOTE));
    }

    GetPlayer()->UpdateAchievementCriteria(ACHIEVEMENT_CRITERIA_TYPE_DO_EMOTE, text_emote, 0, unit);

    //Send scripted event call
    if (unit && unit->GetTypeId() == TYPEID_UNIT && ((Creature*)unit)->AI())
        ((Creature*)unit)->AI()->ReceiveEmote(GetPlayer(), text_emote);
}

void WorldSession::HandleChatIgnoredOpcode(WorldPacket& recvData)
{
    ObjectGuid iguid;
    uint8 unk;
    //TC_LOG_DEBUG("network", "WORLD: Received CMSG_CHAT_IGNORED");

    recvData >> iguid;
    recvData >> unk;                                       // probably related to spam reporting

    Player* player = ObjectAccessor::FindConnectedPlayer(iguid);
    if (!player || !player->GetSession())
        return;

    WorldPacket data;
    ChatHandler::BuildChatPacket(data, CHAT_MSG_IGNORED, LANG_UNIVERSAL, _player, _player, GetPlayer()->GetName());
    player->SendDirectMessage(&data);
}

void WorldSession::HandleChannelDeclineInvite(WorldPacket &recvPacket)
{
    TC_LOG_DEBUG("network", "Opcode {}", recvPacket.GetOpcode());
}

void WorldSession::SendPlayerNotFoundNotice(std::string const& name)
{
    WorldPacket data(SMSG_CHAT_PLAYER_NOT_FOUND, name.size()+1);
    data << name;
    SendPacket(&data);
}

void WorldSession::SendPlayerAmbiguousNotice(std::string const& name)
{
    WorldPacket data(SMSG_CHAT_PLAYER_AMBIGUOUS, name.size()+1);
    data << name;
    SendPacket(&data);
}

void WorldSession::SendWrongFactionNotice()
{
    WorldPacket data(SMSG_CHAT_WRONG_FACTION, 0);
    SendPacket(&data);
}

void WorldSession::SendChatRestrictedNotice(ChatRestrictionType restriction)
{
    switch (restriction)
    {
        case ERR_CHAT_RESTRICTED:
        case ERR_CHAT_THROTTLED:
        case ERR_USER_SQUELCHED:
        case ERR_YELL_RESTRICTED:
            break;
        default:
            TC_LOG_ERROR("network", "WorldSession::SendChatRestrictedNotice received invalid restriction {} for account {}", uint32(restriction), GetAccountId());
            return;
    }

    WorldPacket data(SMSG_CHAT_RESTRICTED, 1);
    data << uint8(restriction);
    SendPacket(&data);
}
