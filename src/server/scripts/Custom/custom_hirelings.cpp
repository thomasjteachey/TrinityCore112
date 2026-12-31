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

// Hired help off the bounty boards. See custom_hirelings.h for what it is; this is how.
//
// --- threads ----------------------------------------------------------------
//
// Everything that changes a contract or a listing runs on the world thread: the
// board's requests, the gossip's answers, the one-second tick, logins and
// logouts. The only reader anywhere else is the board's gossip menu, which is
// built on a map thread. So the lists have a lock, writers hold it while they
// change them, and world-thread reads go without.
//
// --- the wire ----------------------------------------------------------------
//
//   client -> server  CCGAMEREQ\tBOUNTY:HIRE:<guid>:<minutes>       pay a posted bot
//                     CCGAMEREQ\tBOUNTY:GUARDS:0                    the bodyguards page
//                     CCGAMEREQ\tBOUNTY:GUARD:<guid>:<minutes>      hire a likeness
//                     CCGAMEREQ\tBOUNTY:OFFER:<copper an hour>      offer mine (0: take it down)
//                     CCGAMEREQ\tHIRELING:<STATE|FOLLOW|STAY|ATTACK|DISMISS>   from anywhere
//
//   server -> client  BBHO:<on>,<likenesses on>,<levels above>,<cut %>,<min level>,<lapse hours>,<minutes>/<minutes>/...
//                     BBPH:<guid>|<copper an hour, 0 no>|<why not>
//                     BBGL:<guid>,<level>,<race>,<class>,<t1>,<t2>,<t3>,<copper an hour>,<free 1|0>,<name>;...
//                     BBGM:<copper an hour, 0 none>,<out now>,<times hired>,<earned>
//                     BBGE:<count>                                  end of the page
//                     BBGH:<state>,<kind>,<seconds left>,<seconds in all>,<class>,<level>,<staying>,<name>
//                            state 0 nobody, 1 at your side, 2 on the way, 3 paused, 4 dead

#include "custom_hirelings.h"

#include "ChallengeModes.h"
#include "custom_barracks_hardcore.h"
#include "custom_bounty_board.h"
#include "custom_nemesis.h"
#include "Playerbot/Pve/PlayerbotPveManager.h"
#include "Playerbot/Pvp/PlayerbotObcClone.h"
#include "Playerbot/Pvp/PlayerbotRandomBotParticipation.h"

#include "CharacterCache.h"
#include "Chat.h"
#include "Configuration/Config.h"
#include "DatabaseEnv.h"
#include "DBCStores.h"
#include "GameObject.h"
#include "GameTime.h"
#include "Group.h"
#include "Log.h"
#include "Mail.h"
#include "Map.h"
#include "Miscellaneous/AddonRequestRoutes.h"
#include "Miscellaneous/AllStar.h"
#include "Miscellaneous/Hirelings.h"
#include "Miscellaneous/TournamentMode.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "Random.h"
#include "ScriptedGossip.h"
#include "ScriptMgr.h"
#include "SharedDefines.h"
#include "StringConvert.h"
#include "StringFormat.h"
#include "Util.h"
#include "WorldSession.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <list>
#include <mutex>
#include <string>
#include <vector>

namespace
{
    // ---------------------------------------------------------------- switches

    bool s_enabled = false;
    bool s_likenesses = true;
    bool s_gossip = true;
    std::vector<uint32> s_minutes = { 30, 60, 120 };
    uint32 s_levelsAbove = 0;          // how far above its employer a fighter may be
    uint32 s_max = 2;                  // beside one person at once, recruits off the road included
    uint32 s_copperPerLevelSq = 25;    // a bot's price an hour: level x level x this
    uint32 s_returnSeconds = 60;       // from a fighter's death to its return
    uint32 s_unavailableMinutes = 10;  // nobody to send for this long: money back
    uint32 s_lapseHours = 72;          // unused for this long: the contract is over
    uint32 s_minOfferLevel = 10;
    uint32 s_maxCopies = 3;            // copies of one likeness out at once
    uint32 s_cutPct = 5;
    uint32 s_minPrice = 100;
    uint32 s_maxPrice = 100000000;
    float s_sideYards = 150.0f;        // "at your side", for the clock

    void LoadConfig()
    {
        s_enabled = sConfigMgr->GetBoolDefault("Centurion.BountyBoard.Hirelings.Enable", false);
        s_likenesses = sConfigMgr->GetBoolDefault("Centurion.BountyBoard.Hirelings.Likeness.Enable", true);
        s_max = uint32(std::clamp(sConfigMgr->GetIntDefault("Centurion.Hirelings.Max", 2), 1, 4));
        s_gossip = sConfigMgr->GetBoolDefault("Centurion.BountyBoard.Hirelings.Gossip.Enable", true);
        s_levelsAbove = uint32(std::clamp(sConfigMgr->GetIntDefault("Centurion.BountyBoard.Hirelings.MaxLevelsAbove", 0), 0, 80));
        s_copperPerLevelSq = uint32(std::clamp(sConfigMgr->GetIntDefault("Centurion.BountyBoard.Hirelings.CopperPerLevelSquared", 25), 0, 10000));
        s_returnSeconds = uint32(std::clamp(sConfigMgr->GetIntDefault("Centurion.BountyBoard.Hirelings.ReturnSeconds", 60), 15, 3600));
        s_unavailableMinutes = uint32(std::clamp(sConfigMgr->GetIntDefault("Centurion.BountyBoard.Hirelings.UnavailableMinutes", 10), 1, 1440));
        s_lapseHours = uint32(std::clamp(sConfigMgr->GetIntDefault("Centurion.BountyBoard.Hirelings.LapseHours", 72), 1, 24 * 30));
        s_minOfferLevel = uint32(std::clamp(sConfigMgr->GetIntDefault("Centurion.BountyBoard.Hirelings.Likeness.MinLevel", 10), 1, 80));
        s_maxCopies = uint32(std::clamp(sConfigMgr->GetIntDefault("Centurion.BountyBoard.Hirelings.Likeness.MaxHired", 3), 1, 20));
        s_cutPct = uint32(std::clamp(sConfigMgr->GetIntDefault("Centurion.BountyBoard.Hirelings.Likeness.CutPct", 5), 0, 100));
        s_minPrice = uint32(std::clamp(sConfigMgr->GetIntDefault("Centurion.BountyBoard.Hirelings.Likeness.MinPrice", 100), 1, 100000000));
        s_maxPrice = uint32(std::clamp(sConfigMgr->GetIntDefault("Centurion.BountyBoard.Hirelings.Likeness.MaxPrice", 100000000),
            int32(s_minPrice), 100000000));

        s_minutes.clear();
        std::string const minutes = sConfigMgr->GetStringDefault("Centurion.BountyBoard.Hirelings.Minutes", "30,60,120");
        for (std::string_view entry : Trinity::Tokenize(minutes, ',', false))
            if (Optional<uint32> const value = Trinity::StringTo<uint32>(entry); value && *value && *value <= 480)
                s_minutes.push_back(*value);
        std::sort(s_minutes.begin(), s_minutes.end());
        s_minutes.erase(std::unique(s_minutes.begin(), s_minutes.end()), s_minutes.end());
        if (s_minutes.size() > 4)
            s_minutes.resize(4);
        if (s_minutes.empty())
            s_minutes.push_back(60);
    }

    // ---------------------------------------------------------------- state

    enum class Kind : uint8
    {
        Bot      = 0,
        Likeness = 1,
    };

    struct Contract
    {
        uint32 Id = 0;
        ObjectGuid Employer;
        std::string EmployerName;
        Kind What = Kind::Bot;
        ObjectGuid Source;             // the bot, or the player whose likeness it is
        std::string Name;              // the bot's or the player's own name
        uint8 Class = 0;
        uint8 Level = 0;
        uint32 Paid = 0;
        uint32 Total = 0;              // seconds
        uint32 Left = 0;               // seconds
        time_t LastUsed = 0;

        // From here down nothing outlives a restart.
        ObjectGuid Live;               // the fighter in the world; empty while there is none
        uint32 LoadToken = 0;          // a likeness being fetched; 0 when none is
        time_t LoadSince = 0;
        time_t NextTryAt = 0;
        uint32 Unavailable = 0;        // seconds the employer waited with nobody to send
        std::string WhyNot;
        uint32 Apart = 0;              // seconds out of reach
        uint32 Ineligible = 0;         // seconds the employer has been somewhere it cannot follow
        time_t DiedAt = 0;
        bool Greeted = false;
        uint8 SentState = 255;
        uint32 SinceSave = 0;
        ObjectGuid::LowType GroupSeen = 0;
        bool OutOfParty = false;        // its employer took it out of the group
        time_t Recoloured = 0;
    };

    struct Listing
    {
        ObjectGuid Owner;
        std::string Name;
        uint8 Level = 0;
        uint8 Race = 0;
        uint8 Class = 0;
        std::array<uint32, 3> Talents = { 0, 0, 0 };
        uint32 PricePerHour = 0;
        uint32 TimesHired = 0;
        uint64 Earned = 0;
    };

    enum State : uint8
    {
        STATE_NONE   = 0,
        STATE_HERE   = 1,
        STATE_COMING = 2,
        STATE_PAUSED = 3,
        STATE_DEAD   = 4,
    };

    std::mutex g_lock;
    std::list<Contract> g_contracts;   // a list: the tick keeps references across changes
    std::vector<Listing> g_listings;
    uint32 g_nextId = 0;
    uint32 g_nextToken = 0;
    std::atomic<bool> s_tablesReady{ false };

    constexpr uint32 kSenderMenu = 900340;       // action: 1 blades, 2 bodyguards, 3 let go, 4 take mine down
    constexpr uint32 kSenderHireBot = 900341;    // action: the bot
    constexpr uint32 kSenderHireGuard = 900342;  // action: the owner
    constexpr uint32 kSenderOffer = 900343;      // a coded box: gold an hour

    bool On()
    {
        return s_enabled && s_tablesReady;
    }

    // ---------------------------------------------------------------- words

    void Tell(Player* player, std::string const& text)
    {
        if (player && player->GetSession())
            ChatHandler(player->GetSession()).SendSysMessage(("|cffc8a050[Hire]|r " + text).c_str());
    }

    void Result(Player* player, bool ok, std::string const& text)
    {
        BountyBoard::SendTagged(player, "BBMS", Trinity::StringFormat("{}|{}", ok ? 1 : 0, text));
        Tell(player, text);
    }

    std::string MoneyText(uint64 copper)
    {
        uint64 const gold = copper / 10000;
        uint64 const silver = (copper % 10000) / 100;
        uint64 const rest = copper % 100;
        std::string out;
        if (gold)
            out += Trinity::StringFormat("{}g", gold);
        if (silver)
            out += Trinity::StringFormat("{}{}s", out.empty() ? "" : " ", silver);
        if (rest || out.empty())
            out += Trinity::StringFormat("{}{}c", out.empty() ? "" : " ", rest);
        return out;
    }

    std::string TimeText(uint32 seconds)
    {
        uint32 const minutes = (seconds + 59) / 60;
        if (minutes >= 60 && minutes % 60 == 0)
            return minutes == 60 ? "an hour" : Trinity::StringFormat("{} hours", minutes / 60);
        if (minutes > 60)
            return Trinity::StringFormat("{}h {}m", minutes / 60, minutes % 60);
        return Trinity::StringFormat("{} minute{}", minutes, minutes == 1 ? "" : "s");
    }

    std::string Scrubbed(std::string text)
    {
        for (char& c : text)
            if (c == ',' || c == ';' || c == '|')
                c = ' ';
        return text;
    }

    // What the employer sees over its head. The prefix is what keeps a copy
    // from being taken for the player - by people, and by anything on the
    // realm that finds a character by name.
    std::string LikenessName(std::string const& name)
    {
        return "Bodyguard " + name;
    }

    std::string ShownName(Contract const& contract)
    {
        return contract.What == Kind::Likeness ? LikenessName(contract.Name) : contract.Name;
    }

    // Only bots talk. A likeness belongs to somebody, and words put in its
    // mouth would be words put in theirs.
    void Speak(Contract const& contract, Player* fighter, std::vector<char const*> const& lines)
    {
        if (contract.What == Kind::Bot && fighter && fighter->IsInWorld() && fighter->IsAlive() && !lines.empty())
            fighter->Say(lines[urand(0, uint32(lines.size()) - 1)], LANG_UNIVERSAL);
    }

    std::vector<char const*> const kGreetings =
    {
        "Your coin is good. Where are we going?",
        "You paid, I'm here. Point me at something.",
        "They said you needed a blade. You look like you need two.",
        "I fight what you fight. I don't carry bags.",
        "Right. Try not to get me killed, it's bad for business.",
    };
    std::vector<char const*> const kReturns =
    {
        "That hurt. I'm adding it to my price next time.",
        "Back. Still on your coin.",
        "I've died for less. Not much less.",
        "Where were we?",
    };
    std::vector<char const*> const kLastMinutes =
    {
        "Not much left of your hour. Spend it well.",
        "My time's nearly up. Anything else you want dead?",
        "A few minutes more, then I've my own business.",
    };
    std::vector<char const*> const kFarewells =
    {
        "That's my time. Good hunting.",
        "We're square. Don't look for me on a friendly board next time.",
        "Contract's done. If there's a price on you tomorrow, no hard feelings.",
        "Time's up. You know where the boards are.",
    };

    // ---------------------------------------------------------------- who is who

    bool IsPerson(Player const* player)
    {
        if (!player || BarracksHardcore::IsPlayerbot(player))
            return false;
        WorldSession const* session = player->GetSession();
        return session && !session->IsTransientPlayerSession() && !session->IsVirtualSession();
    }

    Contract* ContractOf(ObjectGuid employer)
    {
        for (Contract& contract : g_contracts)
            if (contract.Employer == employer)
                return &contract;
        return nullptr;
    }

    Contract* FindContract(uint32 id)
    {
        for (Contract& contract : g_contracts)
            if (contract.Id == id)
                return &contract;
        return nullptr;
    }

    Listing* ListingOf(ObjectGuid owner)
    {
        for (Listing& listing : g_listings)
            if (listing.Owner == owner)
                return &listing;
        return nullptr;
    }

    uint32 CopiesOut(ObjectGuid owner)
    {
        uint32 out = 0;
        for (Contract const& contract : g_contracts)
            if (contract.What == Kind::Likeness && contract.Source == owner)
                ++out;
        return out;
    }

    bool IsSpokenFor(ObjectGuid bot)
    {
        return std::any_of(g_contracts.begin(), g_contracts.end(), [bot](Contract const& contract)
            { return contract.What == Kind::Bot && contract.Source == bot; });
    }

    uint32 BotPricePerHour(Player const* bot)
    {
        uint64 const base = uint64(bot->GetLevel()) * bot->GetLevel() * s_copperPerLevelSq;
        // Up to double for one that has killed people: that is what they are for.
        uint32 const kills = std::min<uint32>(100, BountyBoard::LifetimeKills(bot->GetGUID().GetCounter()));
        return uint32(std::min<uint64>(base * (100 + kills) / 100, 100000000));
    }

    uint32 PriceFor(uint32 perHour, uint32 minutes)
    {
        return uint32(std::max<uint64>(perHour ? 1 : 0, uint64(perHour) * minutes / 60));
    }

    // Somewhere a fighter can be: the open world, on its employer's own feet.
    // Not a dungeon, a battleground, an arena or a flight path.
    bool CanBeFollowed(Player const* employer)
    {
        if (!employer || !employer->IsInWorld() || employer->IsBeingTeleportedFar() || employer->IsInFlight() ||
            employer->InBattleground())
            return false;
        Map const* map = employer->FindMap();
        return map && !map->Instanceable();
    }

    // A likeness is copied from its owner as they stand. In a match, or while
    // they wear somebody else's talents, that is not who they are.
    bool CanBeCopiedNow(ObjectGuid owner)
    {
        Player const* player = ObjectAccessor::FindConnectedPlayer(owner);
        return !player || (!player->InBattleground() && !player->InArena() && !AllStar::IsSwapInProgress(player) &&
            !AllStar::IsPersonaFromTemplate(player));
    }

    // Why this person may not hire anybody at all; empty when they may.
    std::string WhyMayNotHire(Player const* player)
    {
        if (!On())
            return "Nobody is for hire just now.";
        if (Tournament::IsTournamentCharacter(player))
            return "Tournament characters fight alone.";
        if (sChallengeModes->IsEnabledForPlayer(SETTING_IRON_MAN, player))
            return "You swore to do this alone.";
        if (Contract const* contract = ContractOf(player->GetGUID()))
            return Trinity::StringFormat("{} is still in your service, with {} left. Let them go first.",
                ShownName(*contract), TimeText(contract->Left));
        if (!CustomHirelings::HasRoom(player->GetGUID()))
            return Trinity::StringFormat("You have {} at your side already, and nobody leads more. Let one go first.",
                s_max == 1 ? "a fighter" : Trinity::StringFormat("{} fighters", s_max));
        return "";
    }

    // ---------------------------------------------------------------- persistence

    void SaveContract(Contract& contract)
    {
        contract.SinceSave = 0;
        if (!s_tablesReady)
            return;
        std::string employer = contract.EmployerName;
        std::string name = contract.Name;
        CharacterDatabase.EscapeString(employer);
        CharacterDatabase.EscapeString(name);
        CharacterDatabase.PExecute(
            "REPLACE INTO character_hireling (id, employer, employerName, kind, source, name, class, level, paid, total, "
            "`left`, lastUsed) VALUES ({}, {}, '{}', {}, {}, '{}', {}, {}, {}, {}, {}, {})",
            contract.Id, contract.Employer.GetCounter(), employer, uint32(contract.What), contract.Source.GetCounter(), name,
            uint32(contract.Class), uint32(contract.Level), contract.Paid, contract.Total, contract.Left,
            uint32(contract.LastUsed));
    }

    void SaveListing(Listing const& listing)
    {
        if (!s_tablesReady)
            return;
        std::string name = listing.Name;
        CharacterDatabase.EscapeString(name);
        CharacterDatabase.PExecute(
            "REPLACE INTO character_likeness (guid, name, level, race, class, talents1, talents2, talents3, pricePerHour, "
            "timesHired, earned) VALUES ({}, '{}', {}, {}, {}, {}, {}, {}, {}, {}, {})",
            listing.Owner.GetCounter(), name, uint32(listing.Level), uint32(listing.Race), uint32(listing.Class),
            listing.Talents[0], listing.Talents[1], listing.Talents[2], listing.PricePerHour, listing.TimesHired, listing.Earned);
    }

    void SnapshotOwner(Listing& listing, Player const* owner)
    {
        listing.Name = owner->GetName();
        listing.Level = owner->GetLevel();
        listing.Race = owner->GetRace();
        listing.Class = owner->GetClass();
        listing.Talents = BountyBoard::TalentPoints(owner);
    }

    void MailMoney(ObjectGuid to, std::string const& subject, std::string const& body, uint32 copper)
    {
        CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
        MailDraft draft(subject, body);
        if (copper)
            draft.AddMoney(copper);
        Player* receiver = ObjectAccessor::FindConnectedPlayer(to);
        draft.SendMailTo(trans, receiver ? MailReceiver(receiver) : MailReceiver(to.GetCounter()), MailSender(MAIL_NORMAL, 0));
        CharacterDatabase.CommitTransaction(trans);
    }

    // ---------------------------------------------------------------- the wire

    class Chunker
    {
    public:
        Chunker(Player* viewer, std::string tag) : _viewer(viewer), _tag(std::move(tag)) { }

        void Add(std::string const& row)
        {
            if (!_body.empty() && _body.size() + row.size() + 1 > 236)
                Flush();
            _body += row;
            _body += ';';
        }

        void Flush()
        {
            if (_body.empty())
                return;
            BountyBoard::SendTagged(_viewer, _tag, _body);
            _body.clear();
        }

    private:
        Player* _viewer;
        std::string _tag;
        std::string _body;
    };

    uint8 StateOf(Contract const& contract, Player const* employer)
    {
        if (contract.DiedAt)
            return STATE_DEAD;
        if (!CanBeFollowed(employer))
            return STATE_PAUSED;
        if (contract.Live.IsEmpty() || contract.Apart)
            return STATE_COMING;
        return STATE_HERE;
    }

    void SendMyHireling(Player* employer)
    {
        if (!employer)
            return;
        Contract* contract = ContractOf(employer->GetGUID());
        if (!contract)
        {
            BountyBoard::SendTagged(employer, "BBGH", "0");
            return;
        }

        contract->SentState = StateOf(*contract, employer);
        bool const staying = !contract->Live.IsEmpty() && playerbot::PveManager::IsHirelingToldToStay(contract->Live);
        BountyBoard::SendTagged(employer, "BBGH", Trinity::StringFormat("{},{},{},{},{},{},{},{}", uint32(contract->SentState),
            uint32(contract->What), contract->Left, contract->Total, uint32(contract->Class), uint32(contract->Level),
            staying ? 1 : 0, Scrubbed(ShownName(*contract))));
    }

    void SendMyListing(Player* viewer)
    {
        Listing const* listing = ListingOf(viewer->GetGUID());
        BountyBoard::SendTagged(viewer, "BBGM", Trinity::StringFormat("{},{},{},{}", listing ? listing->PricePerHour : 0,
            CopiesOut(viewer->GetGUID()), listing ? listing->TimesHired : 0, listing ? listing->Earned : 0));
    }

    // Everybody whose likeness this reader could take with them, strongest
    // first and cheapest first among equals.
    std::vector<Listing const*> ListingsFor(Player const* viewer)
    {
        std::vector<Listing const*> out;
        for (Listing const& listing : g_listings)
            if (listing.Owner != viewer->GetGUID() && uint32(listing.Level) <= uint32(viewer->GetLevel()) + s_levelsAbove)
                out.push_back(&listing);
        std::sort(out.begin(), out.end(), [](Listing const* a, Listing const* b)
        {
            if (a->Level != b->Level)
                return a->Level > b->Level;
            if (a->PricePerHour != b->PricePerHour)
                return a->PricePerHour < b->PricePerHour;
            return a->Name < b->Name;
        });
        return out;
    }

    bool IsFree(Listing const& listing)
    {
        return CopiesOut(listing.Owner) < s_maxCopies && CanBeCopiedNow(listing.Owner);
    }

    void SendGuardsPage(Player* viewer)
    {
        if (!On())
            return;

        std::vector<Listing const*> rows;
        if (s_likenesses)
            rows = ListingsFor(viewer);
        if (rows.size() > 80)
            rows.resize(80);

        Chunker out(viewer, "BBGL");
        for (Listing const* listing : rows)
            out.Add(Trinity::StringFormat("{},{},{},{},{},{},{},{},{},{}", listing->Owner.GetCounter(), uint32(listing->Level),
                uint32(listing->Race), uint32(listing->Class), listing->Talents[0], listing->Talents[1], listing->Talents[2],
                listing->PricePerHour, IsFree(*listing) ? 1 : 0, Scrubbed(listing->Name)));
        out.Flush();

        SendMyListing(viewer);
        SendMyHireling(viewer);
        BountyBoard::SendTagged(viewer, "BBGE", std::to_string(rows.size()));
    }

    // ---------------------------------------------------------------- the fighter in the world

    void DestroyLikeness(ObjectGuid live)
    {
        playerbot::PlayerbotObcCloneManager::DestroyWorldClone(live);
    }

    // Take the fighter out of its employer's service without ending the
    // contract: a likeness vanishes, a bot goes back to being itself.
    void Detach(Contract& contract, time_t nextTry)
    {
        contract.NextTryAt = nextTry;
        contract.LoadToken = 0;
        contract.Apart = 0;
        if (contract.Live.IsEmpty())
            return;

        ObjectGuid const live = contract.Live;
        contract.Live = ObjectGuid::Empty;
        playerbot::PveManager::StopHireling(live);
        if (contract.What == Kind::Likeness)
            DestroyLikeness(live);
    }

    void OnArrived(Contract& contract, Player* fighter)
    {
        contract.Unavailable = 0;
        contract.WhyNot.clear();
        if (!contract.Greeted)
        {
            contract.Greeted = true;
            fighter->HandleEmoteCommand(EMOTE_ONESHOT_SALUTE);
            Speak(contract, fighter, kGreetings);
        }
    }

    // A likeness's owner has loaded, or not. World thread, maps idle.
    void SeatLikeness(uint32 contractId, uint32 token, Player* source)
    {
        Contract* contract = FindContract(contractId);
        if (!contract || contract->LoadToken != token || !contract->Live.IsEmpty())
            return;
        contract->LoadToken = 0;

        time_t const now = GameTime::GetGameTime();
        contract->NextTryAt = now + 5;

        Player* employer = ObjectAccessor::FindConnectedPlayer(contract->Employer);
        if (!CanBeFollowed(employer) || !employer->IsAlive())
            return;
        if (!source)
        {
            contract->WhyNot = "nowhere to be found";
            return;
        }

        Position landing;
        if (!playerbot::PveManager::PickHirelingLanding(employer, landing))
            return;

        Player* copy = playerbot::PlayerbotObcCloneManager::CreateWorldClone(source, employer->GetMap(), landing,
            /*immuneToCreatures*/ false, LikenessName(contract->Name));
        if (!copy)
        {
            contract->WhyNot = "nowhere to be found";
            return;
        }

        contract->Live = copy->GetGUID();
        contract->Level = copy->GetLevel();
        playerbot::PveManager::StartHireling(copy, employer->GetGUID());
        if (contract->OutOfParty)
            Hirelings::PutOut(contract->Live, contract->Employer);
        TC_LOG_INFO("scripts", "Hirelings: a likeness of {} ({}) serves {}, {} s left.", contract->Name,
            copy->GetGUID().ToString(), employer->GetName(), contract->Left);
    }

    void TryAttach(Contract& contract, Player* employer, time_t now)
    {
        if (contract.What == Kind::Likeness)
        {
            if (contract.LoadToken)
            {
                if (now - contract.LoadSince < 30)
                    return;
                contract.LoadToken = 0;     // lost; ask again
            }
            if (!CanBeCopiedNow(contract.Source))
            {
                contract.WhyNot = "in a match";
                contract.NextTryAt = now + 5;
                return;
            }

            uint32 const token = ++g_nextToken;
            uint32 const id = contract.Id;
            contract.LoadToken = token;
            contract.LoadSince = now;
            if (!playerbot::PlayerbotObcCloneManager::LoadOfflineCloneSourceOnWorldThread(contract.Source,
                    [id, token](Player* source) { SeatLikeness(id, token, source); }))
            {
                contract.LoadToken = 0;
                contract.WhyNot = "nowhere to be found";
                contract.NextTryAt = now + 10;
            }
            return;
        }

        Player* bot = ObjectAccessor::FindConnectedPlayer(contract.Source);
        if (!bot)
        {
            playerbot::RandomBotParticipationManager::RequestBotLoginByGuidLow(contract.Source.GetCounter());
            contract.WhyNot = "asleep";
            contract.NextTryAt = now + 10;
            return;
        }

        std::string whyNot;
        if (!playerbot::PveManager::CanTakeHire(bot, whyNot))
        {
            contract.WhyNot = whyNot;
            contract.NextTryAt = now + 3;
            return;
        }

        contract.Live = bot->GetGUID();
        contract.Level = bot->GetLevel();
        playerbot::PveManager::StartHireling(bot, employer->GetGUID());
        if (contract.OutOfParty)
            Hirelings::PutOut(contract.Live, contract.Employer);
        if (bot->GetMapId() != employer->GetMapId() || bot->GetDistance(employer) > 60.0f)
            playerbot::PveManager::BringHireling(bot, employer);
        TC_LOG_INFO("scripts", "Hirelings: {} serves {}, {} s left.", bot->GetName(), employer->GetName(), contract.Left);
    }

    // ---------------------------------------------------------------- the end of a contract

    // The time that was served goes to whoever served it. `served` is what they
    // are paid of what was put down; the rest has gone back to the employer.
    void PayFighter(Contract const& contract, uint32 served)
    {
        if (!served)
            return;

        if (contract.What == Kind::Bot)
        {
            if (Player* bot = ObjectAccessor::FindConnectedPlayer(contract.Source))
                bot->ModifyMoney(int64(served));
            return;
        }

        std::string name;
        if (!sCharacterCache->GetCharacterNameByGuid(contract.Source, name))
            return;     // the character is gone, and its mailbox with it

        uint32 const cut = uint32(uint64(served) * s_cutPct / 100);
        uint32 const wage = served - cut;
        MailMoney(contract.Source, "Your likeness stood guard", Trinity::StringFormat(
            "{} hired your likeness off a bounty board for {} and paid {}. The board keeps {}% for the nail it hung on.\n\n"
            "Your likeness stays on the boards until you take it down.",
            contract.EmployerName, TimeText(contract.Total), MoneyText(served), s_cutPct), wage);
        if (Player* owner = ObjectAccessor::FindConnectedPlayer(contract.Source))
            Tell(owner, Trinity::StringFormat("{} is done with your likeness. {} is in your mailbox.", contract.EmployerName,
                MoneyText(wage)));

        if (Listing* listing = ListingOf(contract.Source))
        {
            {
                std::lock_guard<std::mutex> guard(g_lock);
                listing->Earned += wage;
            }
            SaveListing(*listing);
        }
    }

    void EndContract(uint32 id)
    {
        if (s_tablesReady)
            CharacterDatabase.PExecute("DELETE FROM character_hireling WHERE id = {}", id);
        std::lock_guard<std::mutex> guard(g_lock);
        g_contracts.remove_if([id](Contract const& contract) { return contract.Id == id; });
    }

    void Finish(Contract& contract, Player* employer)
    {
        Player* fighter = contract.Live.IsEmpty() ? nullptr : ObjectAccessor::FindConnectedPlayer(contract.Live);
        Speak(contract, fighter, kFarewells);
        Tell(employer, Trinity::StringFormat("{}'s time is up.", ShownName(contract)));
        Detach(contract, 0);
        PayFighter(contract, contract.Paid);
        TC_LOG_INFO("scripts", "Hirelings: {} has served {} out.", ShownName(contract), contract.EmployerName);
        EndContract(contract.Id);
        SendMyHireling(employer);
    }

    // Nobody to send: what was not served goes back.
    void Refund(Contract& contract, Player* employer)
    {
        uint32 const back = contract.Total ? uint32(uint64(contract.Paid) * contract.Left / contract.Total) : 0;
        std::string const why = contract.WhyNot.empty() ? "nowhere to be found" : contract.WhyNot;
        Detach(contract, 0);
        MailMoney(contract.Employer, "Your money back", Trinity::StringFormat(
            "{} did not turn up: {}. Here is what you paid for the time you did not get.", ShownName(contract), why), back);
        Tell(employer, Trinity::StringFormat("{} is not coming ({}). {} is in your mailbox.", ShownName(contract), why,
            MoneyText(back)));
        PayFighter(contract, contract.Paid - back);
        TC_LOG_INFO("scripts", "Hirelings: {} never came to {} ({}); {}c back.", ShownName(contract), contract.EmployerName,
            why, back);
        EndContract(contract.Id);
        SendMyHireling(employer);
    }

    // ---------------------------------------------------------------- the tick

    // One contract, once a second. True when it is over and gone.
    bool TickContract(Contract& contract, time_t now)
    {
        Player* employer = ObjectAccessor::FindConnectedPlayer(contract.Employer);
        if (!employer)
        {
            if (!contract.Live.IsEmpty() || contract.LoadToken)
            {
                Detach(contract, now + 5);
                SaveContract(contract);
            }
            if (now - contract.LastUsed > time_t(s_lapseHours) * HOUR)
            {
                TC_LOG_INFO("scripts", "Hirelings: {}'s contract with {} lapsed.", contract.EmployerName, ShownName(contract));
                Detach(contract, 0);
                PayFighter(contract, contract.Paid);
                EndContract(contract.Id);
                return true;
            }
            return false;
        }

        // Switched off with contracts out: they wait, nobody loses anything.
        if (!On())
        {
            Detach(contract, now + 5);
            contract.LastUsed = now;
            return false;
        }

        // Somewhere it cannot follow. A few seconds' grace: a loading screen
        // looks like this too.
        if (!CanBeFollowed(employer))
        {
            if (++contract.Ineligible >= 5 && (!contract.Live.IsEmpty() || contract.LoadToken))
            {
                Detach(contract, now + 2);
                SaveContract(contract);
            }
            return false;
        }
        contract.Ineligible = 0;

        // It fell. The body lies a moment, then it is let go of, and it is back
        // once ReturnSeconds have passed since the blow.
        if (contract.DiedAt)
        {
            if (!contract.Live.IsEmpty() && now - contract.DiedAt >= (contract.What == Kind::Bot ? 3 : 12))
                Detach(contract, contract.DiedAt + time_t(s_returnSeconds));
            if (now - contract.DiedAt < time_t(s_returnSeconds))
                return false;
            contract.DiedAt = 0;
        }

        if (contract.Live.IsEmpty())
        {
            if (employer->IsAlive())
            {
                ++contract.Unavailable;
                if (contract.Unavailable >= s_unavailableMinutes * MINUTE)
                {
                    Refund(contract, employer);
                    return true;
                }
                if (now >= contract.NextTryAt)
                    TryAttach(contract, employer, now);
                if (contract.Unavailable == 45 && !contract.WhyNot.empty())
                    Tell(employer, Trinity::StringFormat("{} is {}. If they cannot come within {} minutes you get your "
                        "money back.", ShownName(contract), contract.WhyNot, s_unavailableMinutes));
            }
            return false;
        }

        Player* fighter = ObjectAccessor::FindConnectedPlayer(contract.Live);
        if (!fighter)
        {
            Detach(contract, now + 5);
            return false;
        }
        if (!fighter->IsInWorld() || fighter->IsBeingTeleportedFar())
            return false;

        if (!fighter->IsAlive())
        {
            contract.DiedAt = now;
            Tell(employer, Trinity::StringFormat("{} has fallen. They will be back in {}; the clock has stopped.",
                ShownName(contract), TimeText(s_returnSeconds)));
            SaveContract(contract);
            return false;
        }

        bool const sameMap = fighter->GetMapId() == employer->GetMapId();
        bool const staying = playerbot::PveManager::IsHirelingToldToStay(contract.Live);
        bool const here = sameMap && (staying || fighter->GetDistance(employer) <= s_sideYards);
        if (!here || (!staying && fighter->GetDistance(employer) > 90.0f))
        {
            if (!here || !fighter->IsInCombat())
                ++contract.Apart;
            // It has tried to walk. Six seconds is a long ride behind.
            if (contract.Apart >= 6 && !employer->IsBeingTeleportedNear())
            {
                contract.Apart = 1;
                playerbot::PveManager::BringHireling(fighter, employer);
            }
            if (!here)
                return false;
        }
        else
            contract.Apart = 0;

        if (contract.Unavailable || !contract.Greeted)
        {
            bool const back = contract.Greeted && contract.Unavailable > 0 && fighter->GetDistance(employer) < 60.0f;
            OnArrived(contract, fighter);
            if (back)
                Speak(contract, fighter, kReturns);
        }

        // One of the party, unless its employer would rather it were not.
        bool const out = Hirelings::IsPutOutByEmployer(contract.Live);
        if (out && !contract.OutOfParty)
            Tell(employer, Trinity::StringFormat("{} is out of your party, but still at your side. Invite them to have them "
                "back in it.", ShownName(contract)));
        contract.OutOfParty = out;
        Hirelings::KeepInParty(fighter, employer);

        // Colours are worked out per viewer, and nothing tells the core when a
        // bystander arms War Mode or somebody joins the party.
        ObjectGuid::LowType const group = employer->GetGroup() ? employer->GetGroup()->GetLowGUID() : 0;
        if (group != contract.GroupSeen || now - contract.Recoloured >= 3)
        {
            contract.GroupSeen = group;
            contract.Recoloured = now;
            Hirelings::Recolour(fighter);
        }

        if (!employer->IsAlive())
            return false;

        contract.LastUsed = now;
        if (contract.Left)
            --contract.Left;
        if (!contract.Left)
        {
            Finish(contract, employer);
            return true;
        }

        if (contract.Left == 5 * MINUTE && contract.Total > 10 * MINUTE)
        {
            Tell(employer, Trinity::StringFormat("{} has five minutes left in your service.", ShownName(contract)));
            Speak(contract, fighter, kLastMinutes);
        }
        else if (contract.Left == MINUTE)
            Tell(employer, Trinity::StringFormat("{} has one minute left in your service.", ShownName(contract)));

        if (++contract.SinceSave >= 60)
            SaveContract(contract);
        return false;
    }

    void TickContracts()
    {
        if (g_contracts.empty())
            return;

        time_t const now = GameTime::GetGameTime();
        std::vector<uint32> ids;
        ids.reserve(g_contracts.size());
        for (Contract const& contract : g_contracts)
            ids.push_back(contract.Id);

        for (uint32 id : ids)
        {
            Contract* contract = FindContract(id);
            if (!contract || TickContract(*contract, now))
                continue;

            // The little window over at the client counts down by itself; it is
            // told when something changes, and set right once in a while.
            if (Player* employer = ObjectAccessor::FindConnectedPlayer(contract->Employer))
                if (StateOf(*contract, employer) != contract->SentState || contract->Left % 60 == 30)
                    SendMyHireling(employer);
        }
    }

    // ---------------------------------------------------------------- hiring

    bool IsOfferedDuration(uint32 minutes)
    {
        return std::find(s_minutes.begin(), s_minutes.end(), minutes) != s_minutes.end();
    }

    void Open(Player* player, Kind what, ObjectGuid source, std::string const& name, uint8 cls, uint8 level, uint32 minutes,
        uint32 cost)
    {
        player->ModifyMoney(-int64(cost));

        time_t const now = GameTime::GetGameTime();
        Contract contract;
        contract.Employer = player->GetGUID();
        contract.EmployerName = player->GetName();
        contract.What = what;
        contract.Source = source;
        contract.Name = name;
        contract.Class = cls;
        contract.Level = level;
        contract.Paid = cost;
        contract.Total = minutes * MINUTE;
        contract.Left = contract.Total;
        contract.LastUsed = now;
        contract.NextTryAt = now + 3;
        {
            std::lock_guard<std::mutex> guard(g_lock);
            contract.Id = ++g_nextId;
            g_contracts.push_back(contract);
        }
        SaveContract(g_contracts.back());
        // The row that says what was bought is already on its way, so the purse
        // it was paid from goes with it.
        CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
        player->SaveInventoryAndGoldToDB(trans);
        CharacterDatabase.CommitTransaction(trans);

        Result(player, true, Trinity::StringFormat("{} is yours for {} and will be with you in a moment. The clock only runs "
            "while they are at your side.", ShownName(contract), TimeText(contract.Total)));
        SendMyHireling(player);
        TC_LOG_INFO("scripts", "Hirelings: {} hired {} for {} minutes, {}c.", player->GetName(), ShownName(contract), minutes, cost);
    }

    // Why this reader cannot have this bot; empty when they can.
    std::string WhyNotThisBot(Player const* viewer, Player* bot)
    {
        if (uint32(bot->GetLevel()) > uint32(viewer->GetLevel()) + s_levelsAbove)
            return "They will not take orders from somebody that green.";
        if (IsSpokenFor(bot->GetGUID()))
            return "They are already working for somebody.";
        if (Nemesis::IsHunting(bot->GetGUID()) || Nemesis::IsWarchief(bot->GetGUID()))
            return "They answer to nobody's coin.";
        std::string whyNot;
        if (!playerbot::PveManager::CanTakeHire(bot, whyNot))
            return "They are " + whyNot + ".";
        return "";
    }

    void HireBot(Player* player, ObjectGuid::LowType guidLow, uint32 minutes)
    {
        if (std::string const why = WhyMayNotHire(player); !why.empty())
        {
            Result(player, false, why);
            return;
        }
        if (!IsOfferedDuration(minutes))
            return;

        Player* bot = ObjectAccessor::FindConnectedPlayer(ObjectGuid::Create<HighGuid::Player>(guidLow));
        if (!BountyBoard::IsOnTheBoard(bot))
        {
            Result(player, false, "That one is not on the boards any more.");
            return;
        }
        if (std::string const why = WhyNotThisBot(player, bot); !why.empty())
        {
            Result(player, false, why);
            return;
        }

        uint32 const cost = PriceFor(BotPricePerHour(bot), minutes);
        if (!player->HasEnoughMoney(cost))
        {
            Result(player, false, Trinity::StringFormat("{} wants {} for that.", BountyBoard::NoticeName(bot), MoneyText(cost)));
            return;
        }
        Open(player, Kind::Bot, bot->GetGUID(), BountyBoard::NoticeName(bot), bot->GetClass(), bot->GetLevel(), minutes, cost);
    }

    void HireLikeness(Player* player, ObjectGuid::LowType guidLow, uint32 minutes, Optional<uint32> expected)
    {
        if (std::string const why = WhyMayNotHire(player); !why.empty())
        {
            Result(player, false, why);
            return;
        }
        if (!s_likenesses || !IsOfferedDuration(minutes))
            return;

        Listing* listing = ListingOf(ObjectGuid::Create<HighGuid::Player>(guidLow));
        if (!listing)
        {
            Result(player, false, "That likeness has been taken down.");
            return;
        }
        if (listing->Owner == player->GetGUID())
        {
            Result(player, false, "You cannot hire yourself.");
            return;
        }
        if (uint32(listing->Level) > uint32(player->GetLevel()) + s_levelsAbove)
        {
            Result(player, false, "They only stand guard for somebody of their own level or higher.");
            return;
        }
        if (CopiesOut(listing->Owner) >= s_maxCopies)
        {
            Result(player, false, Trinity::StringFormat("Every copy of {} is already standing guard somewhere.", listing->Name));
            return;
        }
        if (!CanBeCopiedNow(listing->Owner))
        {
            Result(player, false, Trinity::StringFormat("{} is in a match just now. Try again once it is over.", listing->Name));
            return;
        }
        // The owner may have changed the price since this page was read.
        if (expected && *expected != listing->PricePerHour)
        {
            Result(player, false, Trinity::StringFormat("{} now asks {} an hour.", listing->Name, MoneyText(listing->PricePerHour)));
            SendGuardsPage(player);
            return;
        }

        uint32 const cost = PriceFor(listing->PricePerHour, minutes);
        if (!player->HasEnoughMoney(cost))
        {
            Result(player, false, Trinity::StringFormat("{} asks {} for that.", listing->Name, MoneyText(cost)));
            return;
        }

        {
            std::lock_guard<std::mutex> guard(g_lock);
            ++listing->TimesHired;
        }
        SaveListing(*listing);
        if (Player* owner = ObjectAccessor::FindConnectedPlayer(listing->Owner))
            Tell(owner, Trinity::StringFormat("{} has hired your likeness for {}. Your pay comes by mail when they are done.",
                player->GetName(), TimeText(minutes * MINUTE)));
        Open(player, Kind::Likeness, listing->Owner, listing->Name, listing->Class, listing->Level, minutes, cost);
    }

    void Offer(Player* player, uint32 perHour)
    {
        if (!perHour)
        {
            if (!ListingOf(player->GetGUID()))
                return;
            {
                std::lock_guard<std::mutex> guard(g_lock);
                g_listings.erase(std::remove_if(g_listings.begin(), g_listings.end(), [player](Listing const& listing)
                    { return listing.Owner == player->GetGUID(); }), g_listings.end());
            }
            CharacterDatabase.PExecute("DELETE FROM character_likeness WHERE guid = {}", player->GetGUID().GetCounter());
            Result(player, true, "Your likeness is off the boards. Whoever has hired it already keeps it until their time is up.");
            return;
        }

        if (!On() || !s_likenesses)
        {
            Result(player, false, "The boards are not taking likenesses just now.");
            return;
        }
        if (player->IsGameMaster() || Tournament::IsTournamentCharacter(player))
        {
            Result(player, false, "This character's likeness is not for hire.");
            return;
        }
        if (player->GetLevel() < s_minOfferLevel)
        {
            Result(player, false, Trinity::StringFormat("Come back at level {}. Nobody pays for a bodyguard they have to guard.",
                s_minOfferLevel));
            return;
        }
        if (perHour < s_minPrice || perHour > s_maxPrice)
        {
            Result(player, false, Trinity::StringFormat("Ask for something between {} and {} an hour.", MoneyText(s_minPrice),
                MoneyText(s_maxPrice)));
            return;
        }

        Listing* listing = nullptr;
        {
            std::lock_guard<std::mutex> guard(g_lock);
            listing = ListingOf(player->GetGUID());
            if (!listing)
            {
                g_listings.emplace_back();
                listing = &g_listings.back();
                listing->Owner = player->GetGUID();
            }
            SnapshotOwner(*listing, player);
            listing->PricePerHour = perHour;
        }
        SaveListing(*listing);
        Result(player, true, Trinity::StringFormat("Your likeness hangs on every board at {} an hour. When somebody has used it, "
            "your pay comes by mail, less the board's {}%.", MoneyText(perHour), s_cutPct));
        TC_LOG_INFO("scripts", "Hirelings: {} offers a likeness at {}c an hour.", player->GetName(), perHour);
    }

    void Order(Player* employer, std::string_view order)
    {
        Contract* contract = ContractOf(employer->GetGUID());
        if (!contract)
        {
            SendMyHireling(employer);
            return;
        }
        if (order == "STATE")
        {
            SendMyHireling(employer);
            return;
        }
        if (order == "DISMISS")
        {
            CustomHirelings::Dismiss(employer);
            return;
        }

        Player* fighter = contract->Live.IsEmpty() ? nullptr : ObjectAccessor::FindConnectedPlayer(contract->Live);
        if (!fighter || !fighter->IsInWorld() || !fighter->IsAlive() || fighter->GetMapId() != employer->GetMapId())
        {
            Tell(employer, Trinity::StringFormat("{} is not at your side.", ShownName(*contract)));
            return;
        }

        using HirelingOrder = playerbot::PveManager::HirelingOrder;
        if (order == "FOLLOW")
            playerbot::PveManager::OrderHireling(fighter, HirelingOrder::Follow, ObjectGuid::Empty);
        else if (order == "STAY")
            playerbot::PveManager::OrderHireling(fighter, HirelingOrder::Stay, ObjectGuid::Empty);
        else if (order == "ATTACK")
        {
            Unit* target = ObjectAccessor::GetUnit(*employer, employer->GetTarget());
            if (!target || !target->IsAlive() || target->GetDistance(employer) > 40.0f || !fighter->IsValidAttackTarget(target))
            {
                Tell(employer, Trinity::StringFormat("{} cannot attack that.", ShownName(*contract)));
                return;
            }
            playerbot::PveManager::OrderHireling(fighter, HirelingOrder::Attack, target->GetGUID());
        }
        SendMyHireling(employer);
    }

    // "HIRELING:<order>", from the little window: it has to work a long way from
    // any board, unlike everything on the BOUNTY route.
    void HandleOrderRequest(Player* player, std::string_view argument)
    {
        if (!player->IsInWorld() || !IsPerson(player))
            return;
        Order(player, argument.substr(0, argument.find(':')));
    }

    // "<guid>:<minutes>" and "<guid>:<minutes>:<price seen>".
    struct HireArgument
    {
        uint32 Guid = 0;
        uint32 Minutes = 0;
        Optional<uint32> Price;
    };

    Optional<HireArgument> ReadHire(std::string_view argument)
    {
        std::vector<std::string_view> const parts = Trinity::Tokenize(argument, ':', true);
        if (parts.size() < 2)
            return {};
        Optional<uint32> const guid = Trinity::StringTo<uint32>(parts[0]);
        Optional<uint32> const minutes = Trinity::StringTo<uint32>(parts[1]);
        if (!guid || !minutes)
            return {};
        HireArgument out;
        out.Guid = *guid;
        out.Minutes = *minutes;
        if (parts.size() > 2)
            out.Price = Trinity::StringTo<uint32>(parts[2]);
        return out;
    }

    // The gossip hires by the hour, or by whatever is nearest to one.
    uint32 GossipMinutes()
    {
        return IsOfferedDuration(60) ? 60 : s_minutes[s_minutes.size() / 2];
    }

    char const* ClassName(uint8 cls)
    {
        ChrClassesEntry const* entry = sChrClassesStore.LookupEntry(cls);
        return entry && entry->Name[LOCALE_enUS] ? entry->Name[LOCALE_enUS] : "";
    }
}

namespace CustomHirelings
{
    bool Enabled()
    {
        return On();
    }

    bool HasRoom(ObjectGuid employer)
    {
        uint32 count = Hirelings::CountOf(employer);
        // One that is paid for and not here just now is still theirs.
        if (On())
            for (Contract const& contract : g_contracts)
                if (contract.Employer == employer &&
                    (contract.Live.IsEmpty() || Hirelings::EmployerGuid(contract.Live) != employer))
                    ++count;
        return count < s_max;
    }

    void SendBoardState(Player* viewer)
    {
        if (!viewer)
            return;
        std::string minutes;
        for (uint32 value : s_minutes)
            minutes += (minutes.empty() ? "" : "/") + std::to_string(value);
        BountyBoard::SendTagged(viewer, "BBHO", Trinity::StringFormat("{},{},{},{},{},{},{}", On() ? 1 : 0,
            On() && s_likenesses ? 1 : 0, s_levelsAbove, s_cutPct, s_minOfferLevel, s_lapseHours, minutes));
        if (On())
            SendMyHireling(viewer);
    }

    void SendPosterPrice(Player* viewer, Player* bot)
    {
        if (!On() || !viewer || !bot)
            return;
        std::string const why = WhyNotThisBot(viewer, bot);
        BountyBoard::SendTagged(viewer, "BBPH", Trinity::StringFormat("{}|{}|{}", bot->GetGUID().GetCounter(),
            why.empty() ? BotPricePerHour(bot) : 0, Scrubbed(why)));
    }

    bool HandleRequest(Player* player, std::string_view verb, std::string_view argument)
    {
        if (verb == "HIRE")
        {
            if (Optional<HireArgument> const hire = ReadHire(argument))
                HireBot(player, hire->Guid, hire->Minutes);
            return true;
        }
        if (verb == "GUARDS")
        {
            SendGuardsPage(player);
            return true;
        }
        if (verb == "GUARD")
        {
            if (Optional<HireArgument> const hire = ReadHire(argument))
                HireLikeness(player, hire->Guid, hire->Minutes, hire->Price);
            SendGuardsPage(player);
            return true;
        }
        if (verb == "OFFER")
        {
            if (Optional<uint32> const copper = Trinity::StringTo<uint32>(argument))
                Offer(player, *copper);
            SendGuardsPage(player);
            return true;
        }
        return false;
    }

    void Dismiss(Player* employer)
    {
        Contract* contract = employer ? ContractOf(employer->GetGUID()) : nullptr;
        if (!contract)
            return;

        // Never turned up: nothing was served, so nothing is owed.
        if (!contract->Greeted)
        {
            contract->WhyNot = "you called it off before they arrived";
            Refund(*contract, employer);
            return;
        }

        Player* fighter = contract->Live.IsEmpty() ? nullptr : ObjectAccessor::FindConnectedPlayer(contract->Live);
        Speak(*contract, fighter, kFarewells);
        Tell(employer, Trinity::StringFormat("You let {} go.", ShownName(*contract)));
        Detach(*contract, 0);
        PayFighter(*contract, contract->Paid);
        TC_LOG_INFO("scripts", "Hirelings: {} let {} go with {} s left.", employer->GetName(), ShownName(*contract), contract->Left);
        EndContract(contract->Id);
        SendMyHireling(employer);
    }

    void AddGossipOptions(Player* player)
    {
        if (!On() || !s_gossip || !player)
            return;

        std::string serving;
        bool listed = false;
        {
            std::lock_guard<std::mutex> guard(g_lock);
            if (Contract const* contract = ContractOf(player->GetGUID()))
                serving = ShownName(*contract);
            listed = ListingOf(player->GetGUID()) != nullptr;
        }

        if (serving.empty())
        {
            AddGossipItemFor(player, GOSSIP_ICON_MONEY_BAG, "I want to hire a blade.", kSenderMenu, 1);
            if (s_likenesses)
                AddGossipItemFor(player, GOSSIP_ICON_MONEY_BAG, "I want to hire a bodyguard.", kSenderMenu, 2);
        }
        else
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, Trinity::StringFormat("Let {} go.", serving), kSenderMenu, 3,
                Trinity::StringFormat("Let {} go? You get nothing back for the time left.", serving), 0, false);

        if (s_likenesses)
        {
            AddGossipItemFor(player, GOSSIP_ICON_MONEY_BAG, listed ? "Change what my likeness costs." :
                "Hang my likeness here as a bodyguard.", kSenderOffer, 0,
                "How much gold an hour? (Copies of you stand guard for whoever pays. You lose nothing.)", 0, true);
            if (listed)
                AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Take my likeness down.", kSenderMenu, 4);
        }
    }

    bool OnGossipSelect(Player* player, GameObject* board, uint32 sender, uint32 action)
    {
        if (sender != kSenderMenu && sender != kSenderHireBot && sender != kSenderHireGuard)
            return false;
        if (!On() || !s_gossip)
        {
            CloseGossipMenuFor(player);
            return true;
        }

        uint32 const minutes = GossipMinutes();
        if (sender == kSenderHireBot || sender == kSenderHireGuard)
        {
            CloseGossipMenuFor(player);
            if (sender == kSenderHireBot)
                HireBot(player, action, minutes);
            else
                HireLikeness(player, action, minutes, {});
            return true;
        }

        switch (action)
        {
            case 1:
            {
                ClearGossipMenuFor(player);
                std::vector<Player*> bots;
                for (Player* bot : BountyBoard::BotsOnBoard(board->GetZoneId()))
                    if (WhyNotThisBot(player, bot).empty())
                        bots.push_back(bot);
                std::sort(bots.begin(), bots.end(), [](Player const* a, Player const* b) { return a->GetLevel() > b->GetLevel(); });
                if (bots.size() > 12)
                    bots.resize(12);
                if (bots.empty())
                {
                    CloseGossipMenuFor(player);
                    Tell(player, "Nobody posted here would take your coin just now.");
                    return true;
                }
                for (Player const* bot : bots)
                {
                    uint32 const cost = PriceFor(BotPricePerHour(bot), minutes);
                    AddGossipItemFor(player, GOSSIP_ICON_BATTLE, Trinity::StringFormat("{}, level {} {} - {} for {}",
                        BountyBoard::NoticeName(bot), uint32(bot->GetLevel()), ClassName(bot->GetClass()), MoneyText(cost),
                        TimeText(minutes * MINUTE)), kSenderHireBot, bot->GetGUID().GetCounter(),
                        Trinity::StringFormat("Hire {} for {}?", BountyBoard::NoticeName(bot), TimeText(minutes * MINUTE)), cost, false);
                }
                SendGossipMenuFor(player, BountyBoard::GossipTextId(), board->GetGUID());
                return true;
            }
            case 2:
            {
                ClearGossipMenuFor(player);
                uint32 shown = 0;
                for (Listing const* listing : ListingsFor(player))
                {
                    if (!IsFree(*listing))
                        continue;
                    uint32 const cost = PriceFor(listing->PricePerHour, minutes);
                    AddGossipItemFor(player, GOSSIP_ICON_BATTLE, Trinity::StringFormat("{}, level {} {} - {} for {}", listing->Name,
                        uint32(listing->Level), ClassName(listing->Class), MoneyText(cost), TimeText(minutes * MINUTE)),
                        kSenderHireGuard, listing->Owner.GetCounter(), Trinity::StringFormat("Hire {}'s likeness for {}?",
                        listing->Name, TimeText(minutes * MINUTE)), cost, false);
                    if (++shown >= 12)
                        break;
                }
                if (!shown)
                {
                    CloseGossipMenuFor(player);
                    Tell(player, "No likeness you could take with you hangs here just now.");
                    return true;
                }
                SendGossipMenuFor(player, BountyBoard::GossipTextId(), board->GetGUID());
                return true;
            }
            case 3:
                CloseGossipMenuFor(player);
                Dismiss(player);
                return true;
            case 4:
                CloseGossipMenuFor(player);
                Offer(player, 0);
                return true;
            default:
                return false;
        }
    }

    bool OnGossipSelectCode(Player* player, uint32 sender, uint32 /*action*/, char const* code)
    {
        if (sender != kSenderOffer)
            return false;
        CloseGossipMenuFor(player);
        if (!On() || !s_gossip)
            return true;

        // Gold, with or without a fraction: "12" or "2.5".
        double const gold = code ? std::atof(code) : 0.0;
        double const copper = std::round(gold * 10000.0);
        if (!(copper >= 1.0) || copper > double(s_maxPrice))
        {
            Result(player, false, Trinity::StringFormat("Name a price in gold, between {} and {} an hour.", MoneyText(s_minPrice),
                MoneyText(s_maxPrice)));
            return true;
        }
        Offer(player, uint32(copper));
        return true;
    }
}

// ---------------------------------------------------------------------------
// Lifecycle.
// ---------------------------------------------------------------------------
class custom_hirelings_world : public WorldScript
{
public:
    custom_hirelings_world() : WorldScript("custom_hirelings_world") { }

    void OnConfigLoad(bool /*reload*/) override
    {
        LoadConfig();
    }

    void OnStartup() override
    {
        LoadConfig();

        CharacterDatabase.DirectExecute(
            "CREATE TABLE IF NOT EXISTS character_hireling ("
            "id INT UNSIGNED NOT NULL PRIMARY KEY,"
            "employer INT UNSIGNED NOT NULL DEFAULT 0,"
            "employerName VARCHAR(32) NOT NULL DEFAULT '',"
            "kind TINYINT UNSIGNED NOT NULL DEFAULT 0,"
            "source INT UNSIGNED NOT NULL DEFAULT 0,"
            "name VARCHAR(64) NOT NULL DEFAULT '',"
            "class TINYINT UNSIGNED NOT NULL DEFAULT 0,"
            "level TINYINT UNSIGNED NOT NULL DEFAULT 0,"
            "paid INT UNSIGNED NOT NULL DEFAULT 0,"
            "total INT UNSIGNED NOT NULL DEFAULT 0,"
            "`left` INT UNSIGNED NOT NULL DEFAULT 0,"
            "lastUsed INT UNSIGNED NOT NULL DEFAULT 0"
            ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4");
        CharacterDatabase.DirectExecute(
            "CREATE TABLE IF NOT EXISTS character_likeness ("
            "guid INT UNSIGNED NOT NULL PRIMARY KEY,"
            "name VARCHAR(32) NOT NULL DEFAULT '',"
            "level TINYINT UNSIGNED NOT NULL DEFAULT 0,"
            "race TINYINT UNSIGNED NOT NULL DEFAULT 0,"
            "class TINYINT UNSIGNED NOT NULL DEFAULT 0,"
            "talents1 TINYINT UNSIGNED NOT NULL DEFAULT 0,"
            "talents2 TINYINT UNSIGNED NOT NULL DEFAULT 0,"
            "talents3 TINYINT UNSIGNED NOT NULL DEFAULT 0,"
            "pricePerHour INT UNSIGNED NOT NULL DEFAULT 0,"
            "timesHired INT UNSIGNED NOT NULL DEFAULT 0,"
            "earned BIGINT UNSIGNED NOT NULL DEFAULT 0"
            ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4");

        // Checked, not assumed: a query against a missing table takes the realm down.
        QueryResult const tables = CharacterDatabase.Query(
            "SELECT COUNT(*) FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME IN "
            "('character_hireling', 'character_likeness')");
        s_tablesReady = tables && (*tables)[0].GetUInt64() == 2;
        if (!s_tablesReady)
        {
            TC_LOG_ERROR("server.loading", "Hirelings: a table is missing - hiring is off.");
            return;
        }

        std::lock_guard<std::mutex> guard(g_lock);
        g_contracts.clear();
        g_listings.clear();
        if (QueryResult result = CharacterDatabase.Query(
                "SELECT id, employer, employerName, kind, source, name, class, level, paid, total, `left`, lastUsed "
                "FROM character_hireling"))
        {
            do
            {
                Field* f = result->Fetch();
                Contract contract;
                contract.Id = f[0].GetUInt32();
                contract.Employer = ObjectGuid::Create<HighGuid::Player>(f[1].GetUInt32());
                contract.EmployerName = f[2].GetString();
                contract.What = f[3].GetUInt8() ? Kind::Likeness : Kind::Bot;
                contract.Source = ObjectGuid::Create<HighGuid::Player>(f[4].GetUInt32());
                contract.Name = f[5].GetString();
                contract.Class = f[6].GetUInt8();
                contract.Level = f[7].GetUInt8();
                contract.Paid = f[8].GetUInt32();
                contract.Total = f[9].GetUInt32();
                contract.Left = f[10].GetUInt32();
                contract.LastUsed = time_t(f[11].GetUInt32());
                contract.Greeted = contract.Left < contract.Total;
                g_nextId = std::max(g_nextId, contract.Id);
                g_contracts.push_back(contract);
            } while (result->NextRow());
        }
        if (QueryResult result = CharacterDatabase.Query(
                "SELECT l.guid, l.name, l.level, l.race, l.class, l.talents1, l.talents2, l.talents3, l.pricePerHour, "
                "l.timesHired, l.earned FROM character_likeness l JOIN characters c ON c.guid = l.guid "
                "WHERE c.deleteDate IS NULL"))
        {
            do
            {
                Field* f = result->Fetch();
                Listing listing;
                listing.Owner = ObjectGuid::Create<HighGuid::Player>(f[0].GetUInt32());
                listing.Name = f[1].GetString();
                listing.Level = f[2].GetUInt8();
                listing.Race = f[3].GetUInt8();
                listing.Class = f[4].GetUInt8();
                listing.Talents = { f[5].GetUInt8(), f[6].GetUInt8(), f[7].GetUInt8() };
                listing.PricePerHour = f[8].GetUInt32();
                listing.TimesHired = f[9].GetUInt32();
                listing.Earned = f[10].GetUInt64();
                g_listings.push_back(listing);
            } while (result->NextRow());
        }

        TC_LOG_INFO("server.loading", "Hirelings: {} - {} contract(s), {} likeness(es) on the boards.", On() ? "on" : "OFF",
            g_contracts.size(), g_listings.size());
    }

    void OnUpdate(uint32 diff) override
    {
        _sinceTick += diff;
        if (_sinceTick < 1000)
            return;
        // One second of clock per pass, never several at once: a stall is not
        // the employer's to pay for.
        _sinceTick = std::min<uint32>(_sinceTick - 1000, 999);
        TickContracts();
    }

    void OnShutdown() override
    {
        for (Contract& contract : g_contracts)
            SaveContract(contract);
    }

private:
    uint32 _sinceTick = 0;
};

class custom_hirelings_player : public PlayerScript
{
public:
    custom_hirelings_player() : PlayerScript("custom_hirelings_player") { }

    void OnLogin(Player* player, bool /*firstLogin*/) override
    {
        if (!On() || !IsPerson(player))
            return;
        if (Contract const* contract = ContractOf(player->GetGUID()))
            Tell(player, Trinity::StringFormat("{} is still in your service, with {} left.", ShownName(*contract),
                TimeText(contract->Left)));
    }

    void OnLogout(Player* player) override
    {
        if (!s_tablesReady || !player)
            return;

        // The bot itself, on its way out of the world.
        if (Hirelings::IsHireling(player))
        {
            for (Contract& contract : g_contracts)
                if (contract.Live == player->GetGUID())
                {
                    contract.Live = ObjectGuid::Empty;
                    contract.NextTryAt = GameTime::GetGameTime() + 5;
                }
            playerbot::PveManager::StopHireling(player->GetGUID());
            return;
        }

        if (!IsPerson(player))
            return;

        if (Contract* contract = ContractOf(player->GetGUID()))
        {
            contract->SentState = 255;
            contract->DiedAt = 0;
            Detach(*contract, GameTime::GetGameTime() + 5);
            SaveContract(*contract);
        }
        Refresh(player);
    }

    void OnLevelChanged(Player* player, uint8 /*oldLevel*/) override
    {
        // Can run on a map thread, and the page reads the level off the listing:
        // so only the number, under the lock.
        if (!s_tablesReady || !IsPerson(player))
            return;
        std::lock_guard<std::mutex> guard(g_lock);
        if (Listing* listing = ListingOf(player->GetGUID()))
            listing->Level = player->GetLevel();
    }

private:
    // What the page says of an owner is how they were when they last left.
    static void Refresh(Player* player)
    {
        Listing* listing = ListingOf(player->GetGUID());
        if (!listing || player->InBattleground() || AllStar::IsPersonaFromTemplate(player))
            return;
        {
            std::lock_guard<std::mutex> guard(g_lock);
            SnapshotOwner(*listing, player);
        }
        SaveListing(*listing);
    }
};

void AddSC_custom_hirelings()
{
    LoadConfig();
    new custom_hirelings_world();
    new custom_hirelings_player();
    AddonRequestRoutes::Register("HIRELING", HandleOrderRequest);
}
