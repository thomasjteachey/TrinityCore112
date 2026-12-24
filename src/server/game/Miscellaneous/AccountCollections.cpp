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

#include "AccountCollections.h"
#include "AsyncCallbackProcessor.h"
#include "Chat.h"
#include "Config.h"
#include "Creature.h"
#include "DatabaseEnv.h"
#include "DBCStores.h"
#include "Duration.h"
#include "EventProcessor.h"
#include "GameTime.h"
#include "Item.h"
#include "ItemTemplate.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "QueryCallback.h"
#include "RiftProgression.h"
#include "SharedDefines.h"
#include "Spell.h"
#include "SpellHistory.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "StringFormat.h"
#include "Timer.h"
#include "Transmogrification.h"
#include "Unit.h"
#include "World.h"
#include "WorldPacket.h"
#include "WorldSession.h"

#include <algorithm>
#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace
{
    using namespace AccountCollections;
    using namespace AccountCollections::Rules;

    // Raised when a message changes shape. The client reads it from COLH.
    constexpr uint32 ProtocolVersion = 1;

    constexpr size_t KindCount = size_t(Kind::Count);

    // The four lists an account collects. Kind::Set comes after them: a set
    // has a row only to carry its favourite flag.
    constexpr size_t CollectedKinds = size_t(Kind::Set);

    constexpr char const* TableNames[KindCount] =
    {
        "account_collection_mounts",
        "account_collection_companions",
        "account_collection_toys",
        "account_collection_appearances",
        "account_collection_sets"
    };

    constexpr char const* IdColumns[KindCount] = { "spell", "spell", "item", "item", "set_id" };

    // The id chunks of a sync, one tag per list.
    constexpr char const* ListTags[CollectedKinds] = { "COLM", "COLP", "COLT", "COLA" };

    // COLL:UI flags, what the client says it can show.
    constexpr uint32 UiWardrobeFrame = 0x1;

    // --------------------------------------------------------------- settings

    struct Settings
    {
        bool enable = false;
        bool backfill = true;
        bool logWire = false;
        bool pushSyncAtLogin = false;
        std::string botAccountPattern = "PLAYERBOT%";
        uint32 syncChunksPerTick = 10;
        uint32 syncTickMs = 100;
    };

    Settings s_settings;

    // Set once LoadData found every table and read the data. Read from every
    // thread, so nothing below is touched while it is false.
    std::atomic<bool> s_ready{ false };

    // ----------------------------------------------- what the realm's data says

    // Filled by LoadData and never written again, so the hooks read these
    // without a lock.
    struct ToyDef
    {
        uint32 spellId = 0;
        uint32 nominalCooldown = 0;     // ms, what the item row promises
    };

    struct SetDef
    {
        uint32 id = 0;
        std::string name;
        std::string label;
        uint32 classMask = 0;
        uint32 flags = 0;
        uint32 order = 0;
        std::vector<uint32> items;          // one per slot, the look of the set
        std::vector<uint32> alternates;     // other items of the set that fill the same slots
    };

    // An item of the older kind, which casts its mount or companion when
    // used instead of teaching it (most of the classic pets).
    struct UseTeacher
    {
        uint32 spellId = 0;
        Kind kind = Kind::Companion;
    };

    std::unordered_map<uint32, ToyDef> s_toys;
    std::unordered_map<uint32, UseTeacher> s_useTeachers;   // by item
    std::unordered_map<uint32, SpellGate> s_gates[2];       // [Kind::Mount], [Kind::Companion]
    std::unordered_set<uint32> s_recheckSpells;             // learning one of these can open a mount (riding)
    std::vector<SetDef> s_sets;
    std::unordered_set<uint32> s_botAccounts;

    // ------------------------------------------------------- what accounts own

    struct Store
    {
        bool loaded = false;        // the rows are in
        bool queryQueued = false;   // the read is on its way
        bool syncWanted = false;    // the character is in the world and waits for it
        uint32 createdMs = 0;

        std::unordered_map<uint32, uint8> entries[KindCount];   // id -> flags

        // The character that is online on the account (there is only one).
        uint32 toySpell = 0;        // a toy cast that was asked for and has not gone off yet
        uint32 toyItem = 0;
        uint32 toyAskedMs = 0;
        ObjectGuid transmogNpc;
        uint32 uiFlags = 0;
        uint32 lastSyncMs = 0;
        uint32 lastSetsMs = 0;
        uint32 windowStartMs = 0;
        uint32 windowRequests = 0;
    };

    // One lock for the registry and everything in it. Held for map lookups
    // only: never across a call into Player, which can come straight back in
    // (LearnSpell -> OnSpellLearned).
    std::mutex s_lock;
    std::unordered_map<uint32, Store> s_stores;
    std::vector<uint32> s_loadQueue;

    // World thread only.
    QueryCallbackProcessor s_queries;
    uint32 s_sweepTimer = 0;

    // ---------------------------------------------------------------- helpers

    bool IsBotAccount(uint32 accountId)
    {
        return s_botAccounts.find(accountId) != s_botAccounts.end();
    }

    // Bots and the transient copies of players (battleground fill, mirrors)
    // collect nothing and are told nothing.
    bool TakesPart(Player const* player)
    {
        if (!s_ready || !player)
            return false;

        WorldSession const* session = player->GetSession();
        if (!session || session->IsVirtualSession() || session->IsTransientPlayerSession())
            return false;

        return !IsBotAccount(session->GetAccountId());
    }

    uint32 AccountOf(Player const* player)
    {
        return player->GetSession()->GetAccountId();
    }

    CharacterFacts FactsOf(Player const* player)
    {
        CharacterFacts facts;
        facts.classMask = player->GetClassMask();
        facts.raceMask = player->GetRaceMask();
        facts.level = player->GetLevel();
        facts.horde = player->GetTeam() == HORDE;
        facts.skillValue = [player](uint32 skill) { return uint32(player->GetSkillValue(skill)); };
        facts.hasSpell = [player](uint32 spell) { return player->HasSpell(spell); };
        facts.reputationRank = [player](uint32 faction) { return uint32(player->GetReputationRank(faction)); };
        return facts;
    }

    WearItem WearItemOf(ItemTemplate const* proto)
    {
        WearItem item;
        item.itemClass = proto->Class;
        item.inventoryType = proto->InventoryType;
        item.displayId = proto->DisplayInfoID;
        item.allowableClass = int32(proto->AllowableClass);
        item.allowableRace = int32(proto->AllowableRace);
        item.hordeOnly = (proto->Flags2 & ITEM_FLAG2_FACTION_HORDE) != 0;
        item.allianceOnly = (proto->Flags2 & ITEM_FLAG2_FACTION_ALLIANCE) != 0;
        item.proficiencySkill = proto->GetSkill();
        return item;
    }

    TeachItem TeachItemOf(ItemTemplate const& proto)
    {
        TeachItem item;
        item.allowableClass = int32(proto.AllowableClass);
        item.allowableRace = int32(proto.AllowableRace);
        item.hordeOnly = (proto.Flags2 & ITEM_FLAG2_FACTION_HORDE) != 0;
        item.allianceOnly = (proto.Flags2 & ITEM_FLAG2_FACTION_ALLIANCE) != 0;
        item.requiredLevel = proto.RequiredLevel;
        item.requiredSkill = proto.RequiredSkill;
        item.requiredSkillRank = proto.RequiredSkillRank;
        item.requiredSpell = proto.RequiredSpell;
        item.requiredReputationFaction = proto.RequiredReputationFaction;
        item.requiredReputationRank = proto.RequiredReputationRank;
        return item;
    }

    SpellGate const* FindGate(uint32 spellId, Kind* kind = nullptr)
    {
        for (size_t i = 0; i < 2; ++i)
        {
            auto const itr = s_gates[i].find(spellId);
            if (itr == s_gates[i].end())
                continue;

            if (kind)
                *kind = Kind(i);
            return &itr->second;
        }

        return nullptr;
    }

    bool IsValidId(Kind kind, uint32 id)
    {
        switch (kind)
        {
            case Kind::Mount:
            case Kind::Companion:
                return s_gates[size_t(kind)].count(id) != 0;
            case Kind::Toy:
                return s_toys.count(id) != 0;
            case Kind::Appearance:
                if (ItemTemplate const* proto = sObjectMgr->GetItemTemplate(id))
                    return IsAppearanceItem(WearItemOf(proto));
                return false;
            case Kind::Set:
                return std::any_of(s_sets.begin(), s_sets.end(), [id](SetDef const& set) { return set.id == id; });
            default:
                return false;
        }
    }

    // ---------------------------------------------------------------- the wire

    void SendTagged(Player* player, std::string_view tag, std::string_view payload)
    {
        std::string message = "CCGAME\t";
        message += tag;
        message += ':';
        message += payload;

        if (s_settings.logWire)
            TC_LOG_INFO("misc", "Collections > {}: {}:{}", player->GetName(), tag, payload);

        WorldPacket data;
        ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER, LANG_ADDON, ObjectGuid::Empty,
            ObjectGuid::Empty, message, 0);
        player->SendDirectMessage(&data);
    }

    using Messages = std::vector<std::pair<std::string, std::string>>;  // tag, payload

    void AddIdChunks(Messages& messages, std::string_view tag, std::string const& head, std::vector<uint32>& ids)
    {
        for (std::string& chunk : EncodeIdChunks(ids, head.size()))
            messages.emplace_back(std::string(tag), head + chunk);
    }

    // A long sync leaves in slices, a few messages every tick of the map the
    // player stands on, so that a wardrobe of thousands neither lands in one
    // frame of the client nor in one write of the socket.
    class SyncSlice : public BasicEvent
    {
    public:
        SyncSlice(Player* player, std::shared_ptr<Messages> messages, size_t next)
            : _player(player), _messages(std::move(messages)), _next(next) { }

        bool Execute(uint64 /*time*/, uint32 /*diff*/) override
        {
            size_t const end = std::min(_messages->size(), _next + std::max<uint32>(1, s_settings.syncChunksPerTick));
            for (; _next < end; ++_next)
                SendTagged(_player, (*_messages)[_next].first, (*_messages)[_next].second);

            if (_next < _messages->size())
                _player->m_Events.AddEventAtOffset(new SyncSlice(_player, _messages, _next),
                    Milliseconds(std::max<uint32>(1, s_settings.syncTickMs)));

            return true;
        }

    private:
        Player* _player;
        std::shared_ptr<Messages> _messages;
        size_t _next;
    };

    void SendPaced(Player* player, Messages&& messages)
    {
        size_t const now = std::min<size_t>(messages.size(), std::max<uint32>(1, s_settings.syncChunksPerTick));
        for (size_t i = 0; i < now; ++i)
            SendTagged(player, messages[i].first, messages[i].second);

        if (now < messages.size())
        {
            auto rest = std::make_shared<Messages>(std::move(messages));
            player->m_Events.AddEventAtOffset(new SyncSlice(player, std::move(rest), now),
                Milliseconds(std::max<uint32>(1, s_settings.syncTickMs)));
        }
    }

    // ---------------------------------------------------------------- storage

    void QueueLoadLocked(uint32 accountId, Store& store)
    {
        if (store.loaded || store.queryQueued)
            return;

        store.queryQueued = true;
        s_loadQueue.push_back(accountId);
    }

    // True when the account did not have it. The row is written at once; an
    // account whose rows are still on their way keeps what is put in here,
    // and the read merges into it.
    bool Insert(uint32 accountId, Kind kind, uint32 id, uint8 flags, ObjectGuid::LowType guid)
    {
        {
            std::lock_guard<std::mutex> guard(s_lock);
            auto [itr, isNew] = s_stores.try_emplace(accountId);
            Store& store = itr->second;
            if (isNew)
                store.createdMs = GameTime::GetGameTimeMS();

            if (!store.entries[size_t(kind)].emplace(id, flags).second)
                return false;

            QueueLoadLocked(accountId, store);
        }

        CharacterDatabase.PExecute("INSERT IGNORE INTO {} (account, {}, flags, guid) VALUES ({}, {}, {}, {})",
            TableNames[size_t(kind)], IdColumns[size_t(kind)], accountId, id, uint32(flags), guid);
        return true;
    }

    bool HasEntry(uint32 accountId, Kind kind, uint32 id)
    {
        std::lock_guard<std::mutex> guard(s_lock);
        auto const itr = s_stores.find(accountId);
        return itr != s_stores.end() && itr->second.entries[size_t(kind)].count(id) != 0;
    }

    std::vector<uint32> IdsOf(uint32 accountId, Kind kind, uint8 withFlag = 0)
    {
        std::vector<uint32> ids;
        std::lock_guard<std::mutex> guard(s_lock);
        auto const itr = s_stores.find(accountId);
        if (itr == s_stores.end())
            return ids;

        auto const& entries = itr->second.entries[size_t(kind)];
        ids.reserve(entries.size());
        for (auto const& [id, flags] : entries)
            if (!withFlag || (flags & withFlag))
                ids.push_back(id);
        return ids;
    }

    // Runs `action` on the account's store under the lock. False when the
    // account has none.
    template<typename Action>
    bool WithStore(uint32 accountId, Action action)
    {
        std::lock_guard<std::mutex> guard(s_lock);
        auto const itr = s_stores.find(accountId);
        if (itr == s_stores.end())
            return false;

        action(itr->second);
        return true;
    }

    // ------------------------------------------------- mounts and companions

    // What the character knows and the account does not: a mount learned
    // before the collections existed, or handed out by a script that writes
    // spells without the learn hook.
    void Harvest(Player* player)
    {
        uint32 const accountId = AccountOf(player);
        ObjectGuid::LowType const guid = player->GetGUID().GetCounter();
        for (size_t kind = 0; kind < 2; ++kind)
            for (auto const& [spellId, gate] : s_gates[kind])
                if (player->HasSpell(spellId))
                    Insert(accountId, Kind(kind), spellId, 0, guid);
    }

    // Teaches what the account owns and this character may have. Before the
    // character is in the world nothing is announced: the spells are simply
    // in its spellbook when the client is told what it knows.
    uint32 TeachCollected(Player* player)
    {
        uint32 const accountId = AccountOf(player);
        CharacterFacts const facts = FactsOf(player);

        uint32 taught = 0;
        for (size_t kind = 0; kind < 2; ++kind)
        {
            for (uint32 spellId : IdsOf(accountId, Kind(kind)))
            {
                if (player->HasSpell(spellId))
                    continue;

                auto const gate = s_gates[kind].find(spellId);
                if (gate == s_gates[kind].end() || !sSpellMgr->GetSpellInfo(spellId))
                    continue;

                if (!CanTeachCollectedSpell(gate->second, facts))
                    continue;

                player->LearnSpell(spellId, false);
                ++taught;
            }
        }

        return taught;
    }

    // A level gained or a riding rank bought may open a mount the account has
    // owned all along. Looked at a moment later, from the player's own
    // update: the caller is in the middle of the change that prompted it.
    void ScheduleRecheck(Player* player)
    {
        player->m_Events.AddEventAtOffset([player]()
        {
            if (TakesPart(player) && player->IsInWorld())
                TeachCollected(player);
        }, 1s);
    }

    // ------------------------------------------------------------------- toys

    uint32 ToyRemainingCooldown(Player const* player, uint32 itemId, ToyDef const& toy)
    {
        SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(toy.spellId);
        if (!spellInfo || !player->GetSpellHistory()->HasCooldown(spellInfo, itemId))
            return 0;

        return player->GetSpellHistory()->GetRemainingCooldown(spellInfo);
    }

    void SendToyCooldown(Player* player, uint32 itemId, uint32 remaining, uint32 total)
    {
        SendTagged(player, "COLC", Trinity::StringFormat("{},{},{}", itemId, remaining, std::max(remaining, total)));
    }

    // ------------------------------------------------------------ the wardrobe

    Creature* TransmogrifierOf(Player* player)
    {
        ObjectGuid npc;
        WithStore(AccountOf(player), [&](Store& store) { npc = store.transmogNpc; });
        if (npc.IsEmpty())
            return nullptr;

        Creature* creature = player->GetNPCIfCanInteractWith(npc, UNIT_NPC_FLAG_GOSSIP);
        if (!creature || creature->GetScriptName() != "npc_transmogrifier")
            return nullptr;

        return creature;
    }

    std::string TransmogStatePayload(Player* player)
    {
        std::string payload = Trinity::StringFormat("{},{},{},{}|",
            player->IsTransmogEnabled() ? 1 : 0,
            Trinity::Transmog::GetTokenEntry(), Trinity::Transmog::GetTokenCost(),
            TransmogrifierOf(player) ? 1 : 0);

        for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
        {
            if (!Trinity::Transmog::IsTransmogSlot(slot))
                continue;

            Item const* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
            if (!item)
                continue;

            if (uint32 const fakeEntry = player->GetTransmogEntry(item->GetGUID()))
                payload += Trinity::StringFormat("{}={};", uint32(slot), fakeEntry);
        }

        return payload;
    }

    void SendTransmogState(Player* player)
    {
        SendTagged(player, "COLX", TransmogStatePayload(player));
    }

    // ---------------------------------------------------------------- the sync

    void SendSync(Player* player)
    {
        uint32 const accountId = AccountOf(player);

        std::vector<uint32> ids[KindCount];
        std::vector<uint32> favorites[KindCount];
        std::vector<uint32> fresh[KindCount];
        static_assert(CollectedKinds == 4, "COLH names four counts");
        {
            std::lock_guard<std::mutex> guard(s_lock);
            auto const itr = s_stores.find(accountId);
            if (itr == s_stores.end())
                return;

            itr->second.lastSyncMs = GameTime::GetGameTimeMS();
            itr->second.syncWanted = false;
            for (size_t kind = 0; kind < KindCount; ++kind)
            {
                for (auto const& [id, flags] : itr->second.entries[kind])
                {
                    ids[kind].push_back(id);
                    if (flags & FlagFavorite)
                        favorites[kind].push_back(id);
                    if (flags & FlagNew)
                        fresh[kind].push_back(id);
                }
            }
        }

        Messages messages;
        messages.emplace_back("COLH", Trinity::StringFormat("{},{},{},{},{}", ProtocolVersion,
            ids[0].size(), ids[1].size(), ids[2].size(), ids[3].size()));

        // The three short lists and what hangs on them first, the wardrobe -
        // by far the longest - last, so the window can open on its first tab
        // before the last look has arrived.
        for (size_t kind = 0; kind < CollectedKinds; ++kind)
        {
            if (Kind(kind) == Kind::Appearance)
                continue;

            AddIdChunks(messages, ListTags[kind], "", ids[kind]);
        }

        for (size_t kind = 0; kind < KindCount; ++kind)
        {
            std::string const head = Trinity::StringFormat("{}|", kind);
            AddIdChunks(messages, "COLG", head, favorites[kind]);
            if (kind < CollectedKinds)
                AddIdChunks(messages, "COLN", head, fresh[kind]);
        }

        for (uint32 itemId : ids[size_t(Kind::Toy)])
        {
            auto const toy = s_toys.find(itemId);
            if (toy == s_toys.end())
                continue;

            if (uint32 const remaining = ToyRemainingCooldown(player, itemId, toy->second))
                messages.emplace_back("COLC", Trinity::StringFormat("{},{},{}", itemId, remaining,
                    std::max(remaining, toy->second.nominalCooldown)));
        }

        messages.emplace_back("COLX", TransmogStatePayload(player));
        AddIdChunks(messages, ListTags[size_t(Kind::Appearance)], "", ids[size_t(Kind::Appearance)]);
        messages.emplace_back("COLE", Trinity::StringFormat("{}", ProtocolVersion));

        SendPaced(player, std::move(messages));
    }

    // The account's rows arrived (world thread).
    void OnStoreLoaded(uint32 accountId, QueryResult result)
    {
        bool syncWanted = false;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            auto const itr = s_stores.find(accountId);
            if (itr == s_stores.end())
                return;

            Store& store = itr->second;
            if (result)
            {
                do
                {
                    Field* fields = result->Fetch();
                    uint32 const kind = fields[0].GetUInt32();
                    if (kind < KindCount)
                        store.entries[kind][fields[1].GetUInt32()] = fields[2].GetUInt8();
                } while (result->NextRow());
            }

            store.loaded = true;
            store.queryQueued = false;
            syncWanted = store.syncWanted;
        }

        // Normally the read is back long before a character is picked, and
        // OnCharacterLoaded does the rest in silence. A character that got
        // into the world first is caught up here.
        WorldSession* session = sWorld->FindSession(accountId);
        Player* player = session ? session->GetPlayer() : nullptr;
        if (!player || !player->IsInWorld() || session->PlayerLoading() || !TakesPart(player))
            return;

        Harvest(player);
        TeachCollected(player);
        if (syncWanted)
            SendSync(player);
    }

    // ------------------------------------------------------------- data loads

    bool TableExists(char const* table)
    {
        return bool(CharacterDatabase.PQuery("SELECT 1 FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = '{}'", table));
    }

    bool WorldTableExists(char const* table)
    {
        return bool(WorldDatabase.PQuery("SELECT 1 FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = '{}'", table));
    }

    void LoadBotAccounts()
    {
        s_botAccounts.clear();
        if (s_settings.botAccountPattern.empty())
            return;

        std::string pattern = s_settings.botAccountPattern;
        LoginDatabase.EscapeString(pattern);
        if (QueryResult result = LoginDatabase.PQuery("SELECT id FROM account WHERE username LIKE '{}'", pattern))
        {
            do
            {
                s_botAccounts.insert(result->Fetch()[0].GetUInt32());
            } while (result->NextRow());
        }
    }

    void LoadGates()
    {
        s_gates[0].clear();
        s_gates[1].clear();
        s_recheckSpells.clear();
        s_useTeachers.clear();

        for (uint32 i = 0; i < sSkillLineAbilityStore.GetNumRows(); ++i)
        {
            SkillLineAbilityEntry const* ability = sSkillLineAbilityStore.LookupEntry(i);
            if (!ability)
                continue;

            size_t kind;
            if (ability->SkillLine == SkillLineMounts)
                kind = size_t(Kind::Mount);
            else if (ability->SkillLine == SkillLineCompanions)
                kind = size_t(Kind::Companion);
            else
                continue;

            SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(ability->Spell);
            if (!spellInfo)
                continue;

            SpellGate& gate = s_gates[kind][ability->Spell];
            gate.spellLevel = spellInfo->SpellLevel;
            if (ability->RaceMask || ability->ClassMask)
                gate.abilities.push_back({ ability->RaceMask, ability->ClassMask });
        }

        // A spell with one open ability row and one restricted row is open.
        for (uint32 i = 0; i < sSkillLineAbilityStore.GetNumRows(); ++i)
        {
            SkillLineAbilityEntry const* ability = sSkillLineAbilityStore.LookupEntry(i);
            if (!ability || ability->RaceMask || ability->ClassMask)
                continue;

            if (ability->SkillLine == SkillLineMounts || ability->SkillLine == SkillLineCompanions)
            {
                auto& gates = s_gates[ability->SkillLine == SkillLineMounts ? 0 : 1];
                auto const itr = gates.find(ability->Spell);
                if (itr != gates.end())
                    itr->second.abilities.clear();
            }
        }

        for (auto const& [entry, proto] : sObjectMgr->GetItemTemplateStore())
        {
            for (_Spell const& spell : proto.Spells)
            {
                if (spell.SpellId <= 0)
                    continue;

                // Two kinds of item hand out a mount or a companion: the one
                // that teaches it, and the older one that casts it when used
                // (which the collection turns into the first kind: see
                // HandleCollectibleItemUse).
                bool const teaches = spell.SpellTrigger == ITEM_SPELLTRIGGER_LEARN_SPELL_ID;
                bool const casts = spell.SpellTrigger == ITEM_SPELLTRIGGER_ON_USE && proto.Class == ITEM_CLASS_MISC;
                if (!teaches && !casts)
                    continue;

                for (size_t kind = 0; kind < 2; ++kind)
                {
                    auto const itr = s_gates[kind].find(uint32(spell.SpellId));
                    if (itr == s_gates[kind].end())
                        continue;

                    itr->second.teachers.push_back(TeachItemOf(proto));
                    if (proto.RequiredSpell)
                        s_recheckSpells.insert(proto.RequiredSpell);

                    if (casts)
                        s_useTeachers.try_emplace(entry, UseTeacher{ uint32(spell.SpellId), Kind(kind) });
                }
            }
        }

        // Whatever raises Riding: the spells that teach the skill.
        for (uint32 i = 0; i < sSpellMgr->GetSpellInfoStoreSize(); ++i)
        {
            SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(i);
            if (!spellInfo)
                continue;

            for (SpellEffectInfo const& effect : spellInfo->GetEffects())
                if (effect.Effect == SPELL_EFFECT_SKILL && uint32(effect.MiscValue) == SKILL_RIDING)
                    s_recheckSpells.insert(spellInfo->Id);
        }

        TC_LOG_INFO("server.loading", "Collections: {} mounts and {} companions can be collected; {} items cast one when used and are collected on first use.",
            s_gates[0].size(), s_gates[1].size(), s_useTeachers.size());
    }

    void LoadToys()
    {
        s_toys.clear();
        if (!WorldTableExists("collection_toys"))
        {
            TC_LOG_ERROR("server.loading", "Collections: world table collection_toys is missing, so there is no toy box.");
            return;
        }

        QueryResult result = WorldDatabase.Query("SELECT item FROM collection_toys");
        if (!result)
            return;

        do
        {
            uint32 const itemId = result->Fetch()[0].GetUInt32();
            ItemTemplate const* proto = sObjectMgr->GetItemTemplate(itemId);
            if (!proto)
            {
                TC_LOG_ERROR("sql.sql", "Collections: collection_toys lists item {}, which does not exist.", itemId);
                continue;
            }

            ToySpell spells[MAX_ITEM_PROTO_SPELLS];
            for (uint8 i = 0; i < MAX_ITEM_PROTO_SPELLS; ++i)
            {
                spells[i].spellId = proto->Spells[i].SpellId > 0 ? uint32(proto->Spells[i].SpellId) : 0;
                spells[i].trigger = proto->Spells[i].SpellTrigger;
                spells[i].cooldown = proto->Spells[i].SpellCooldown;
                spells[i].category = proto->Spells[i].SpellCategory;
                spells[i].categoryCooldown = proto->Spells[i].SpellCategoryCooldown;
            }

            ToySpell const* use = FindToySpell(spells, MAX_ITEM_PROTO_SPELLS);
            if (!use || !sSpellMgr->GetSpellInfo(use->spellId))
            {
                TC_LOG_ERROR("sql.sql", "Collections: collection_toys lists item {} ({}), which casts nothing when used.", itemId, proto->Name1);
                continue;
            }

            ToyDef& toy = s_toys[itemId];
            toy.spellId = use->spellId;
            toy.nominalCooldown = uint32(std::max<int32>(0, std::max(use->cooldown, use->categoryCooldown)));
        }
        while (result->NextRow());

        TC_LOG_INFO("server.loading", "Collections: {} toys.", s_toys.size());
    }

    void LoadSets()
    {
        s_sets.clear();
        if (!WorldTableExists("collection_sets") || !WorldTableExists("collection_set_items"))
        {
            TC_LOG_ERROR("server.loading", "Collections: world tables collection_sets / collection_set_items are missing, so the wardrobe has no sets.");
            return;
        }

        std::unordered_map<uint32, size_t> index;
        if (QueryResult result = WorldDatabase.Query("SELECT id, name, label, class_mask, flags, ui_order FROM collection_sets ORDER BY ui_order, id"))
        {
            do
            {
                Field* fields = result->Fetch();
                SetDef set;
                set.id = fields[0].GetUInt32();
                set.name = fields[1].GetString();
                set.label = fields[2].GetString();
                set.classMask = fields[3].GetUInt32();
                set.flags = fields[4].GetUInt32();
                set.order = fields[5].GetUInt32();

                // '|' frames the fields of a set on the wire.
                std::replace(set.name.begin(), set.name.end(), '|', ' ');
                std::replace(set.label.begin(), set.label.end(), '|', ' ');

                index[set.id] = s_sets.size();
                s_sets.push_back(std::move(set));
            } while (result->NextRow());
        }

        if (QueryResult result = WorldDatabase.Query("SELECT set_id, item, alternate FROM collection_set_items ORDER BY set_id, alternate, sort, item"))
        {
            do
            {
                Field* fields = result->Fetch();
                auto const itr = index.find(fields[0].GetUInt32());
                uint32 const itemId = fields[1].GetUInt32();
                if (itr == index.end() || !sObjectMgr->GetItemTemplate(itemId))
                {
                    TC_LOG_ERROR("sql.sql", "Collections: collection_set_items row (set {}, item {}) names a set or an item that does not exist.",
                        fields[0].GetUInt32(), itemId);
                    continue;
                }

                SetDef& set = s_sets[itr->second];
                (fields[2].GetUInt8() ? set.alternates : set.items).push_back(itemId);
            } while (result->NextRow());
        }

        s_sets.erase(std::remove_if(s_sets.begin(), s_sets.end(), [](SetDef const& set) { return set.items.empty(); }), s_sets.end());
        TC_LOG_INFO("server.loading", "Collections: {} wardrobe sets.", s_sets.size());
    }

    // --------------------------------------------------------------- backfill

    void InsertBatch(Kind kind, std::vector<std::string>& values)
    {
        if (values.empty())
            return;

        std::string sql = Trinity::StringFormat("INSERT IGNORE INTO {} (account, {}, flags, guid) VALUES ",
            TableNames[size_t(kind)], IdColumns[size_t(kind)]);
        for (size_t i = 0; i < values.size(); ++i)
        {
            if (i)
                sql += ',';
            sql += values[i];
        }

        CharacterDatabase.DirectExecute(sql.c_str());
        values.clear();
    }

    std::string JoinIds(std::unordered_set<uint32> const& ids)
    {
        std::string text;
        for (uint32 id : ids)
        {
            if (!text.empty())
                text += ',';
            text += std::to_string(id);
        }
        return text;
    }

    // Offline characters, read from their rows. A bot account's characters
    // are never read.
    BackfillResult Backfill()
    {
        BackfillResult summary;
        std::string const notBots = s_botAccounts.empty() ? std::string() :
            Trinity::StringFormat(" AND c.account NOT IN ({})", JoinIds(s_botAccounts));

        // what is already there, so the count is of rows that are new
        std::unordered_set<uint64> have[KindCount];
        std::unordered_set<uint32> accounts;
        for (size_t kind = 0; kind < CollectedKinds; ++kind)
        {
            if (QueryResult result = CharacterDatabase.PQuery("SELECT account, {} FROM {}", IdColumns[kind], TableNames[kind]))
            {
                do
                {
                    Field* fields = result->Fetch();
                    have[kind].insert((uint64(fields[0].GetUInt32()) << 32) | fields[1].GetUInt32());
                } while (result->NextRow());
            }
        }

        // mounts and companions: whatever a character of the account knows
        for (size_t kind = 0; kind < 2; ++kind)
        {
            if (s_gates[kind].empty())
                continue;

            std::unordered_set<uint32> spells;
            for (auto const& [spellId, gate] : s_gates[kind])
                spells.insert(spellId);

            QueryResult result = CharacterDatabase.PQuery(
                "SELECT c.account, cs.spell, MIN(c.guid) FROM character_spell cs JOIN characters c ON c.guid = cs.guid "
                "WHERE cs.disabled = 0 AND cs.spell IN ({}){} GROUP BY c.account, cs.spell", JoinIds(spells), notBots);
            if (!result)
                continue;

            std::vector<std::string> values;
            do
            {
                Field* fields = result->Fetch();
                uint32 const accountId = fields[0].GetUInt32();
                uint32 const spellId = fields[1].GetUInt32();
                if (!have[kind].insert((uint64(accountId) << 32) | spellId).second)
                    continue;

                values.push_back(Trinity::StringFormat("({},{},0,{})", accountId, spellId, fields[2].GetUInt32()));
                ++summary.added[kind];
                accounts.insert(accountId);
                if (values.size() >= 500)
                    InsertBatch(Kind(kind), values);
            } while (result->NextRow());

            InsertBatch(Kind(kind), values);
        }

        // appearances: every bound item a character holds and could wear, and
        // whatever it is wearing now that never binds
        std::unordered_map<uint32, std::unordered_set<uint32>> skills;  // guid -> armour and weapon skills it has
        if (QueryResult result = CharacterDatabase.PQuery(
            "SELECT cs.guid, cs.skill FROM character_skills cs JOIN characters c ON c.guid = cs.guid WHERE cs.value > 0{}", notBots))
        {
            do
            {
                Field* fields = result->Fetch();
                skills[fields[0].GetUInt32()].insert(fields[1].GetUInt32());
            } while (result->NextRow());
        }

        if (QueryResult result = CharacterDatabase.PQuery(
            "SELECT c.account, c.guid, c.race, c.class, c.level, ii.itemEntry, COUNT(IF((ii.flags & {0}) <> 0, 1, NULL)) "
            "FROM item_instance ii JOIN characters c ON c.guid = ii.owner_guid LEFT JOIN character_inventory ci ON ci.item = ii.guid "
            "WHERE ((ii.flags & {0}) <> 0 OR (ci.bag = 0 AND ci.slot < {1})){2} GROUP BY c.guid, ii.itemEntry",
            uint32(ITEM_FIELD_FLAG_SOULBOUND), uint32(EQUIPMENT_SLOT_END), notBots))
        {
            size_t const kind = size_t(Kind::Appearance);
            std::vector<std::string> values;
            do
            {
                Field* fields = result->Fetch();
                uint32 const accountId = fields[0].GetUInt32();
                uint32 const guid = fields[1].GetUInt32();
                uint8 const race = fields[2].GetUInt8();
                uint8 const classId = fields[3].GetUInt8();
                uint32 const itemId = fields[5].GetUInt32();
                if (!race || !classId)
                    continue;

                ItemTemplate const* proto = sObjectMgr->GetItemTemplate(itemId);
                if (!proto || (proto->Class != ITEM_CLASS_WEAPON && proto->Class != ITEM_CLASS_ARMOR))
                    continue;

                if (!IsCollectedWhenWorn(proto->Bonding == NO_BIND, fields[6].GetUInt64() != 0))
                    continue;

                CharacterFacts facts;
                facts.classMask = 1u << (classId - 1);
                facts.raceMask = 1u << (race - 1);
                facts.level = fields[4].GetUInt8();
                facts.horde = Player::TeamForRace(race) == HORDE;
                auto const known = skills.find(guid);
                facts.skillValue = [&](uint32 skill) -> uint32
                {
                    return known != skills.end() && known->second.count(skill) ? 1 : 0;
                };

                if (!CanCollectAppearance(WearItemOf(proto), facts))
                    continue;

                if (!have[kind].insert((uint64(accountId) << 32) | itemId).second)
                    continue;

                values.push_back(Trinity::StringFormat("({},{},0,{})", accountId, itemId, guid));
                ++summary.added[kind];
                accounts.insert(accountId);
                if (values.size() >= 500)
                    InsertBatch(Kind::Appearance, values);
            } while (result->NextRow());

            InsertBatch(Kind::Appearance, values);
        }

        summary.accounts = uint32(accounts.size());
        CharacterDatabase.DirectExecute("REPLACE INTO account_collection_meta (name, value) VALUES ('backfill', 'done')");
        return summary;
    }

    // --------------------------------------------------------------- requests

    void Reply(Player* player, std::string_view verb, std::string_view result)
    {
        std::string payload(verb);
        payload += ':';
        payload += result;
        SendTagged(player, "COLR", payload);
    }

    bool ParseNumber(std::string_view text, uint32& value)
    {
        if (text.empty() || text.size() > 9)
            return false;

        value = 0;
        for (char c : text)
        {
            if (c < '0' || c > '9')
                return false;
            value = value * 10 + uint32(c - '0');
        }
        return true;
    }

    // Splits "a:b:c" in place: returns "a" and leaves "b:c".
    std::string_view NextField(std::string_view& text)
    {
        size_t const colon = text.find(':');
        std::string_view const field = text.substr(0, colon);
        text = colon == std::string_view::npos ? std::string_view() : text.substr(colon + 1);
        return field;
    }

    bool ParseKind(std::string_view text, Kind& kind)
    {
        uint32 value;
        if (!ParseNumber(text, value) || value >= KindCount)
            return false;

        kind = Kind(value);
        return true;
    }

    void HandleUseToy(Player* player, std::string_view argument)
    {
        uint32 itemId;
        if (!ParseNumber(argument, itemId))
            return Reply(player, "TOY", "bad");

        std::string const id = std::to_string(itemId);
        auto const toy = s_toys.find(itemId);
        ItemTemplate const* proto = sObjectMgr->GetItemTemplate(itemId);
        if (toy == s_toys.end() || !proto || !HasEntry(AccountOf(player), Kind::Toy, itemId))
            return Reply(player, "TOY", "notowned:" + id);

        SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(toy->second.spellId);
        if (!spellInfo)
            return Reply(player, "TOY", "notowned:" + id);

        // What CMSG_USE_ITEM asks of the item, asked of the toy: the item's
        // own requirements, the match rules, and no out-of-combat spell in a
        // fight.
        InventoryResult const usable = player->CanUseItem(proto);
        if (usable != EQUIP_ERR_OK && usable != EQUIP_ERR_NONE)
        {
            player->SendEquipError(usable, nullptr, nullptr, itemId);
            return Reply(player, "TOY", "cantuse:" + id);
        }

        if (RiftProgression::IsItemLocked(player, itemId) ||
            (player->InArena() && proto->HasFlag(ITEM_FLAG_NOT_USEABLE_IN_ARENA)))
        {
            player->SendEquipError(EQUIP_ERR_CANT_DO_RIGHT_NOW, nullptr, nullptr, itemId);
            return Reply(player, "TOY", "notnow:" + id);
        }

        if (player->IsInCombat() && !spellInfo->CanBeUsedInCombat())
        {
            player->SendEquipError(EQUIP_ERR_NOT_IN_COMBAT, nullptr, nullptr, itemId);
            return Reply(player, "TOY", "combat:" + id);
        }

        if (uint32 const remaining = ToyRemainingCooldown(player, itemId, toy->second))
        {
            Spell::SendCastResult(player, spellInfo, 0, SPELL_FAILED_NOT_READY);
            SendToyCooldown(player, itemId, remaining, toy->second.nominalCooldown);
            return Reply(player, "TOY", "cooldown:" + id);
        }

        // The client does not stop itself from asking while it casts, and a
        // second cast would cut the first one short.
        if (player->IsNonMeleeSpellCast(false, true, true))
        {
            Spell::SendCastResult(player, spellInfo, 0, SPELL_FAILED_SPELL_IN_PROGRESS);
            return Reply(player, "TOY", Trinity::StringFormat("failed:{}:{}", itemId, uint32(SPELL_FAILED_SPELL_IN_PROGRESS)));
        }

        // The cooldown starts when the spell goes off (OnSpellCast), not
        // here: a toy with a cast time can still be interrupted.
        WithStore(AccountOf(player), [&](Store& store)
        {
            store.toySpell = spellInfo->Id;
            store.toyItem = itemId;
            store.toyAskedMs = GameTime::GetGameTimeMS();
        });

        Unit* target = player->GetSelectedUnit();
        SpellCastResult const result = player->CastSpell(target ? target : player, spellInfo->Id, false);
        if (result != SPELL_CAST_OK)
        {
            WithStore(AccountOf(player), [](Store& store) { store.toySpell = store.toyItem = 0; });
            return Reply(player, "TOY", Trinity::StringFormat("failed:{}:{}", itemId, uint32(result)));
        }

        Reply(player, "TOY", "ok:" + id);
    }

    void HandleFlag(Player* player, std::string_view argument, std::string_view verb, uint8 flag)
    {
        Kind kind;
        uint32 id = 0;
        uint32 value = 0;
        if (!ParseKind(NextField(argument), kind) || !ParseNumber(NextField(argument), id))
            return Reply(player, verb, "bad");

        // SEEN only ever clears; FAV carries the new state.
        if (flag == FlagFavorite && (!ParseNumber(NextField(argument), value) || value > 1))
            return Reply(player, verb, "bad");

        uint32 const accountId = AccountOf(player);

        // A set is not collected, it only has a star: its row appears with
        // the first one.
        if (kind == Kind::Set)
        {
            if (flag != FlagFavorite)
                return Reply(player, verb, "bad");

            if (!IsValidId(Kind::Set, id))
                return Reply(player, verb, Trinity::StringFormat("notowned:{}:{}", uint32(kind), id));

            Insert(accountId, Kind::Set, id, value ? FlagFavorite : 0, player->GetGUID().GetCounter());
        }
        bool found = false;
        bool changed = false;
        WithStore(accountId, [&](Store& store)
        {
            auto& entries = store.entries[size_t(kind)];
            auto apply = [&](uint8& flags)
            {
                uint8 const next = value ? (flags | flag) : (flags & ~flag);
                changed = changed || next != flags;
                flags = next;
            };

            if (!id && flag == FlagNew)
            {
                found = true;
                for (auto& [entryId, flags] : entries)
                    apply(flags);
                return;
            }

            auto const itr = entries.find(id);
            if (itr == entries.end())
                return;

            found = true;
            apply(itr->second);
        });

        if (!found)
            return Reply(player, verb, Trinity::StringFormat("notowned:{}:{}", uint32(kind), id));

        if (changed)
        {
            if (id)
                CharacterDatabase.PExecute("UPDATE {} SET flags = {} WHERE account = {} AND {} = {}",
                    TableNames[size_t(kind)], value ? Trinity::StringFormat("flags | {}", uint32(flag)) : Trinity::StringFormat("flags & ~{}", uint32(flag)),
                    accountId, IdColumns[size_t(kind)], id);
            else
                CharacterDatabase.PExecute("UPDATE {} SET flags = flags & ~{} WHERE account = {}",
                    TableNames[size_t(kind)], uint32(flag), accountId);
        }

        Reply(player, verb, Trinity::StringFormat("ok:{}:{}:{}", uint32(kind), id, value));
    }

    void HandleSets(Player* player)
    {
        Messages messages;
        for (SetDef const& set : s_sets)
        {
            std::string payload = Trinity::StringFormat("{}|{}|{}|{}|{}|{}|", set.id, set.classMask, set.flags, set.order, set.label, set.name);
            for (size_t i = 0; i < set.items.size(); ++i)
            {
                if (i)
                    payload += ',';
                payload += ToBase36(set.items[i]);
            }

            // Alternates as far as the message has room: a set is whole
            // without them, they only widen what counts as owning a slot.
            bool first = true;
            for (uint32 itemId : set.alternates)
            {
                std::string const token = ToBase36(itemId);
                if (payload.size() + token.size() + 1 > MaxPayload)
                    break;

                payload += first ? '/' : ',';
                payload += token;
                first = false;
            }

            if (payload.size() > MaxPayload)
                continue;

            messages.emplace_back("COLS", std::move(payload));
        }

        messages.emplace_back("COLZ", std::to_string(messages.size()));
        SendPaced(player, std::move(messages));
    }

    void HandleValid(Player* player, std::string_view argument)
    {
        if (!TransmogrifierOf(player))
            return Reply(player, "VALID", "far");

        uint8 first = EQUIPMENT_SLOT_START;
        uint8 last = EQUIPMENT_SLOT_END;
        if (argument != "all")
        {
            uint32 slot;
            if (!ParseNumber(argument, slot) || slot >= EQUIPMENT_SLOT_END || !Trinity::Transmog::IsTransmogSlot(uint8(slot)))
                return Reply(player, "VALID", "bad");

            first = uint8(slot);
            last = first + 1;
        }

        Messages messages;
        std::vector<ItemTemplate const*> sources;
        for (uint8 slot = first; slot < last; ++slot)
        {
            if (!Trinity::Transmog::IsTransmogSlot(slot))
                continue;

            CollectAppearancesForSlot(player, slot, sources);
            std::vector<uint32> ids;
            ids.reserve(sources.size());
            for (ItemTemplate const* source : sources)
                ids.push_back(source->ItemId);

            size_t const count = ids.size();
            AddIdChunks(messages, "COLV", Trinity::StringFormat("{}|", uint32(slot)), ids);
            messages.emplace_back("COLW", Trinity::StringFormat("{}|{}", uint32(slot), count));
        }

        SendPaced(player, std::move(messages));
    }

    void HandleTransmogrify(Player* player, std::string_view argument)
    {
        using namespace Trinity::Transmog;

        if (!Trinity::Transmog::IsEnabled())
            return Reply(player, "TMOG", Trinity::StringFormat("{}:255:{}", uint32(Result::Disabled), GetResultText(Result::Disabled)));

        if (!TransmogrifierOf(player))
            return Reply(player, "TMOG", "far");

        std::vector<SlotChoice> choices;
        if (!ParseSlotChoices(argument, choices))
            return Reply(player, "TMOG", "bad");

        // Everything is checked before anything is paid for or changed: the
        // request is one purchase, and it goes through whole or not at all.
        struct Change
        {
            Item* target;
            uint32 source;      // 0 = restore
        };

        std::vector<Change> changes;
        uint32 paid = 0;
        for (SlotChoice const& choice : choices)
        {
            auto refuse = [&](Result result)
            {
                Reply(player, "TMOG", Trinity::StringFormat("{}:{}:{}", uint32(result), uint32(choice.slot), GetResultText(result)));
            };

            if (!IsTransmogSlot(choice.slot))
                return refuse(Result::BadSlot);

            Item* target = player->GetItemByPos(INVENTORY_SLOT_BAG_0, choice.slot);
            if (!target)
                return refuse(Result::NoTargetItem);

            uint32 const current = player->GetTransmogEntry(target->GetGUID());
            if (!choice.item)
            {
                if (current)
                    changes.push_back({ target, 0 });
                continue;
            }

            if (current == choice.item)
                continue;

            ItemTemplate const* source = sObjectMgr->GetItemTemplate(choice.item);
            if (!source || (!HasAppearance(player, choice.item) && !player->GetItemCount(choice.item, true)))
                return refuse(Result::NoSourceItem);

            Result const result = CanTransmogrify(player, target, source);
            if (result != Result::Ok)
                return refuse(result);

            changes.push_back({ target, choice.item });
            ++paid;
        }

        uint32 const cost = GetTokenEntry() ? GetTokenCost() * paid : 0;
        if (cost && player->GetItemCount(GetTokenEntry(), true) < cost)
            return Reply(player, "TMOG", Trinity::StringFormat("{}:255:{}", uint32(Result::NotEnoughTokens), GetResultText(Result::NotEnoughTokens)));

        if (cost)
            player->DestroyItemCount(GetTokenEntry(), cost, true, false);

        for (Change const& change : changes)
        {
            if (change.source)
                player->SetTransmog(change.target, change.source);
            else
                player->RemoveTransmog(change.target);
        }

        Reply(player, "TMOG", Trinity::StringFormat("ok:{}:{}", changes.size(), cost));
        SendTransmogState(player);
    }

    void HandleDisplay(Player* player, std::string_view argument)
    {
        uint32 value;
        if (!ParseNumber(argument, value) || value > 1)
            return Reply(player, "DISPLAY", "bad");

        if (!Trinity::Transmog::IsEnabled() || !TransmogrifierOf(player))
            return Reply(player, "DISPLAY", "far");

        if (player->IsTransmogEnabled() != (value != 0))
            player->SetTransmogEnabled(value != 0);

        Reply(player, "DISPLAY", Trinity::StringFormat("ok:{}", value));
        SendTransmogState(player);
    }

    // A client can send what it likes as fast as it likes. Twenty requests in
    // a second is more than the window ever needs.
    bool AllowRequest(uint32 accountId)
    {
        bool allowed = false;
        WithStore(accountId, [&](Store& store)
        {
            uint32 const now = GameTime::GetGameTimeMS();
            if (now - store.windowStartMs >= 1000)
            {
                store.windowStartMs = now;
                store.windowRequests = 0;
            }

            allowed = ++store.windowRequests <= 20;
        });
        return allowed;
    }
}

namespace AccountCollections
{

void LoadConfig()
{
    // Named for the realm that has the system (the realms share one binary
    // and tell themselves apart by their conf). Off unless a realm asks.
    s_settings.enable = sConfigMgr->GetBoolDefault("Eternity.Collections.Enable", false, true);
    s_settings.backfill = sConfigMgr->GetBoolDefault("Eternity.Collections.Backfill", true, true);
    s_settings.logWire = sConfigMgr->GetBoolDefault("Eternity.Collections.LogWire", false, true);
    s_settings.pushSyncAtLogin = sConfigMgr->GetBoolDefault("Eternity.Collections.PushSyncAtLogin", false, true);
    s_settings.botAccountPattern = sConfigMgr->GetStringDefault("Eternity.Collections.BotAccountPattern", "PLAYERBOT%", true);
    s_settings.syncChunksPerTick = uint32(std::max(1, sConfigMgr->GetIntDefault("Eternity.Collections.SyncChunksPerTick", 10, true)));
    s_settings.syncTickMs = uint32(std::max(1, sConfigMgr->GetIntDefault("Eternity.Collections.SyncTickMs", 100, true)));
}

void LoadData()
{
    s_ready = false;
    if (!s_settings.enable)
    {
        TC_LOG_INFO("server.loading", "Collections: disabled (Eternity.Collections.Enable = 0).");
        return;
    }

    // A query against a table that is not there aborts the worldserver, and
    // this code reaches realms before their tables do.
    for (char const* table : { TableNames[0], TableNames[1], TableNames[2], TableNames[3], TableNames[4], "account_collection_meta" })
    {
        if (!TableExists(table))
        {
            TC_LOG_ERROR("server.loading", "Collections: characters table {} is missing - account collections are OFF on this realm.", table);
            return;
        }
    }

    LoadBotAccounts();
    LoadGates();
    LoadToys();
    LoadSets();

    if (s_settings.backfill && !CharacterDatabase.Query("SELECT 1 FROM account_collection_meta WHERE name = 'backfill'"))
    {
        uint32 const started = getMSTime();
        BackfillResult const summary = Backfill();
        TC_LOG_INFO("server.loading", "Collections: first backfill added {} mounts, {} companions and {} appearances to {} accounts in {} ms.",
            summary.added[0], summary.added[1], summary.added[3], summary.accounts, GetMSTimeDiffToNow(started));
    }

    s_ready = true;
}

bool IsEnabled()
{
    return s_ready;
}

void Update(uint32 diff)
{
    if (!s_ready)
        return;

    std::vector<uint32> queue;
    {
        std::lock_guard<std::mutex> guard(s_lock);
        queue.swap(s_loadQueue);
    }

    for (uint32 accountId : queue)
    {
        std::string const sql = Trinity::StringFormat(
            "SELECT 0, spell, flags FROM account_collection_mounts WHERE account = {0} "
            "UNION ALL SELECT 1, spell, flags FROM account_collection_companions WHERE account = {0} "
            "UNION ALL SELECT 2, item, flags FROM account_collection_toys WHERE account = {0} "
            "UNION ALL SELECT 3, item, flags FROM account_collection_appearances WHERE account = {0} "
            "UNION ALL SELECT 4, set_id, flags FROM account_collection_sets WHERE account = {0}", accountId);

        s_queries.AddCallback(CharacterDatabase.AsyncQuery(sql.c_str()).WithCallback([accountId](QueryResult result)
        {
            OnStoreLoaded(accountId, std::move(result));
        }));
    }

    s_queries.ProcessReadyCallbacks();

    // Accounts that left: nothing is lost with the store, every row is in
    // the database the moment it is collected.
    s_sweepTimer += diff;
    if (s_sweepTimer < 60 * IN_MILLISECONDS)
        return;

    s_sweepTimer = 0;
    uint32 const now = GameTime::GetGameTimeMS();
    std::lock_guard<std::mutex> guard(s_lock);
    for (auto itr = s_stores.begin(); itr != s_stores.end();)
    {
        Store const& store = itr->second;
        if (!store.queryQueued && now - store.createdMs > 2 * MINUTE * IN_MILLISECONDS && !sWorld->FindSession(itr->first))
            itr = s_stores.erase(itr);
        else
            ++itr;
    }
}

void OnAccountLogin(uint32 accountId)
{
    if (!s_ready || IsBotAccount(accountId))
        return;

    std::lock_guard<std::mutex> guard(s_lock);
    auto [itr, isNew] = s_stores.try_emplace(accountId);
    if (isNew)
        itr->second.createdMs = GameTime::GetGameTimeMS();

    QueueLoadLocked(accountId, itr->second);
}

void OnCharacterLoaded(Player* player)
{
    if (!TakesPart(player))
        return;

    bool loaded = false;
    {
        std::lock_guard<std::mutex> guard(s_lock);
        auto [itr, isNew] = s_stores.try_emplace(AccountOf(player));
        Store& store = itr->second;
        if (isNew)
            store.createdMs = GameTime::GetGameTimeMS();

        store.toySpell = store.toyItem = 0;
        store.transmogNpc.Clear();
        store.uiFlags = 0;
        store.syncWanted = false;
        QueueLoadLocked(itr->first, store);
        loaded = store.loaded;
    }

    Harvest(player);
    if (loaded)
        TeachCollected(player);
}

void OnLogin(Player* player)
{
    // The client asks for its collection when its window code is up
    // (COLL:SYNC): a block pushed before that would be lost on it.
    if (!TakesPart(player) || !s_settings.pushSyncAtLogin)
        return;

    bool loaded = false;
    {
        std::lock_guard<std::mutex> guard(s_lock);
        auto [itr, isNew] = s_stores.try_emplace(AccountOf(player));
        Store& store = itr->second;
        if (isNew)
            store.createdMs = GameTime::GetGameTimeMS();

        QueueLoadLocked(itr->first, store);
        loaded = store.loaded;
        store.syncWanted = !loaded;
    }

    if (loaded)
        SendSync(player);
}

void OnLogout(Player* player)
{
    if (!TakesPart(player))
        return;

    WithStore(AccountOf(player), [](Store& store)
    {
        store.toySpell = store.toyItem = 0;
        store.transmogNpc.Clear();
        store.uiFlags = 0;
        store.syncWanted = false;
    });
}

void OnSpellLearned(Player* player, uint32 spellId)
{
    if (!TakesPart(player))
        return;

    Kind kind;
    if (FindGate(spellId, &kind))
    {
        bool const inPlay = player->IsInWorld() && !player->GetSession()->PlayerLoading();
        if (Insert(AccountOf(player), kind, spellId, inPlay ? FlagNew : 0, player->GetGUID().GetCounter()) && inPlay)
            SendTagged(player, "COL+", Trinity::StringFormat("{}:{}", uint32(kind), spellId));
        return;
    }

    if (player->IsInWorld() && s_recheckSpells.count(spellId))
        ScheduleRecheck(player);
}

void OnLevelChanged(Player* player)
{
    if (TakesPart(player) && player->IsInWorld())
        ScheduleRecheck(player);
}

void OnSpellCast(Player* player, Spell* spell)
{
    if (!s_ready || !spell || spell->m_CastItem || !TakesPart(player))
        return;

    SpellInfo const* spellInfo = spell->GetSpellInfo();
    uint32 itemId = 0;
    WithStore(AccountOf(player), [&](Store& store)
    {
        if (!store.toySpell || store.toySpell != spellInfo->Id)
            return;

        if (GameTime::GetGameTimeMS() - store.toyAskedMs < MINUTE * IN_MILLISECONDS)
            itemId = store.toyItem;
        store.toySpell = store.toyItem = 0;
    });

    if (!itemId)
        return;

    // The toy went off: it is on cooldown as the item would be, the item
    // row's own times, kept with the character like any item cooldown.
    player->GetSpellHistory()->StartCooldown(spellInfo, itemId, spell);

    uint32 const remaining = player->GetSpellHistory()->GetRemainingCooldown(spellInfo);
    if (!remaining)
        return;

    WorldPacket cooldown;
    player->GetSpellHistory()->BuildCooldownPacket(cooldown, SPELL_COOLDOWN_FLAG_NONE, spellInfo->Id, remaining);
    player->SendDirectMessage(&cooldown);
    SendToyCooldown(player, itemId, remaining, remaining);
}

void OnItemBound(Player* player, Item* item)
{
    if (!s_ready || !player || !item)
        return;

    ItemTemplate const* proto = item->GetTemplate();
    if (!proto || (proto->Class != ITEM_CLASS_WEAPON && proto->Class != ITEM_CLASS_ARMOR))
        return;

    // Every item a character owns is stored through here as it logs in;
    // those were collected when they bound, or by the backfill.
    if (!TakesPart(player) || player->GetSession()->PlayerLoading())
        return;

    if (!CanCollectAppearance(WearItemOf(proto), FactsOf(player)))
        return;

    bool const inPlay = player->IsInWorld();
    if (Insert(AccountOf(player), Kind::Appearance, proto->ItemId, inPlay ? FlagNew : 0, player->GetGUID().GetCounter()) && inPlay)
        SendTagged(player, "COL+", Trinity::StringFormat("{}:{}", uint32(Kind::Appearance), proto->ItemId));
}

void OnItemWorn(Player* player, Item* item)
{
    if (!s_ready || !player || !item || !item->GetTemplate())
        return;

    if (IsCollectedWhenWorn(item->GetTemplate()->Bonding == NO_BIND, item->IsSoulBound()))
        OnItemBound(player, item);
}

bool HandleCollectibleItemUse(Player* player, Item* item, uint8 castCount)
{
    if (!s_ready || !player || !item)
        return false;

    uint32 const itemId = item->GetEntry();

    // A mount or companion item of the older kind: its first use puts the
    // spell on the account and in the spellbook, as the teaching kind of item
    // does, and the item is gone. A copy of one the account already has is
    // used as the item it always was.
    auto const teacher = s_useTeachers.find(itemId);
    if (teacher != s_useTeachers.end())
    {
        uint32 const spellId = teacher->second.spellId;
        if (!TakesPart(player) || !Insert(AccountOf(player), teacher->second.kind, spellId, FlagNew, player->GetGUID().GetCounter()))
            return false;

        if (SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId))
            Spell::SendCastResult(player, spellInfo, castCount, SPELL_FAILED_DONT_REPORT);

        uint32 count = 1;
        player->DestroyItemCount(item, count, true);

        SendTagged(player, "COL+", Trinity::StringFormat("{}:{}", uint32(teacher->second.kind), spellId));
        if (!player->HasSpell(spellId))
            player->LearnSpell(spellId, false);
        return true;
    }

    auto const toy = s_toys.find(itemId);
    if (toy == s_toys.end() || !TakesPart(player))
        return false;

    // A second copy of a toy the account has is still the item it always
    // was, and is used as one.
    if (!Insert(AccountOf(player), Kind::Toy, itemId, FlagNew, player->GetGUID().GetCounter()))
        return false;

    // The client is waiting on this cast; it is told there will be none.
    if (SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(toy->second.spellId))
        Spell::SendCastResult(player, spellInfo, castCount, SPELL_FAILED_DONT_REPORT);

    uint32 count = 1;
    player->DestroyItemCount(item, count, true);

    SendTagged(player, "COL+", Trinity::StringFormat("{}:{}", uint32(Kind::Toy), itemId));
    return true;
}

bool HasAppearance(Player const* player, uint32 itemEntry)
{
    return TakesPart(player) && HasEntry(AccountOf(player), Kind::Appearance, itemEntry);
}

void CollectAppearancesForSlot(Player const* player, uint8 slot, std::vector<ItemTemplate const*>& out)
{
    out.clear();
    if (!TakesPart(player) || !Trinity::Transmog::IsTransmogSlot(slot))
        return;

    Item const* target = player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
    if (!target)
        return;

    for (uint32 itemId : IdsOf(AccountOf(player), Kind::Appearance))
        if (ItemTemplate const* proto = sObjectMgr->GetItemTemplate(itemId))
            if (Trinity::Transmog::CanTransmogrify(player, target, proto) == Trinity::Transmog::Result::Ok)
                out.push_back(proto);

    std::sort(out.begin(), out.end(), [](ItemTemplate const* left, ItemTemplate const* right)
    {
        if (left->Quality != right->Quality)
            return left->Quality > right->Quality;
        if (left->Name1 != right->Name1)
            return left->Name1 < right->Name1;
        return left->ItemId < right->ItemId;
    });
}

bool OnTransmogrifierOpened(Player* player, Creature* creature)
{
    if (!TakesPart(player) || !creature)
        return false;

    uint32 uiFlags = 0;
    WithStore(AccountOf(player), [&](Store& store)
    {
        store.transmogNpc = creature->GetGUID();
        uiFlags = store.uiFlags;
    });

    // The wardrobe frame opens on this. A client that has none never said
    // so (COLL:UI) and is shown the gossip menu.
    SendTagged(player, "COLO", Trinity::StringFormat("{:016X}", creature->GetGUID().GetRawValue()));
    SendTransmogState(player);
    return (uiFlags & UiWardrobeFrame) != 0;
}

void HandleRequest(Player* player, std::string_view argument)
{
    if (!player || !player->IsInWorld())
        return;

    if (s_settings.logWire)
        TC_LOG_INFO("misc", "Collections < {}: {}", player->GetName(), argument);

    if (!TakesPart(player))
        return Reply(player, "COLL", "off");

    uint32 const accountId = AccountOf(player);
    if (!AllowRequest(accountId))
        return Reply(player, "COLL", "busy");

    std::string_view const verb = NextField(argument);
    if (verb == "SYNC")
    {
        // Once the rows are in; a sync asked for before that is the one
        // that goes out when they arrive. No more than one in two seconds:
        // it is the only request that can be long.
        bool send = false;
        WithStore(accountId, [&](Store& store)
        {
            if (!store.loaded)
                store.syncWanted = true;
            else if (!store.lastSyncMs || GameTime::GetGameTimeMS() - store.lastSyncMs >= 2000)
                send = true;
        });

        if (send)
            SendSync(player);
        return;
    }

    if (verb == "UI")
    {
        uint32 flags;
        if (!ParseNumber(argument, flags))
            return Reply(player, "UI", "bad");

        WithStore(accountId, [&](Store& store) { store.uiFlags = flags; });
        return Reply(player, "UI", Trinity::StringFormat("ok:{}", flags));
    }

    if (verb == "CLOSE")
    {
        WithStore(accountId, [](Store& store) { store.transmogNpc.Clear(); });
        return Reply(player, "CLOSE", "ok");
    }

    if (verb == "TOY")
        return HandleUseToy(player, argument);

    if (verb == "FAV")
        return HandleFlag(player, argument, verb, FlagFavorite);

    if (verb == "SEEN")
        return HandleFlag(player, argument, verb, FlagNew);

    if (verb == "SETS")
    {
        bool send = false;
        WithStore(accountId, [&](Store& store)
        {
            if (!store.lastSetsMs || GameTime::GetGameTimeMS() - store.lastSetsMs >= 2000)
            {
                store.lastSetsMs = GameTime::GetGameTimeMS();
                send = true;
            }
        });

        if (send)
            HandleSets(player);
        return;
    }

    if (verb == "STATE")
        return SendTransmogState(player);

    if (verb == "VALID")
        return HandleValid(player, argument);

    if (verb == "TMOG")
        return HandleTransmogrify(player, argument);

    if (verb == "DISPLAY")
        return HandleDisplay(player, argument);

    Reply(player, "COLL", "unknown");
}

bool Has(Player const* player, Kind kind, uint32 id)
{
    return TakesPart(player) && kind < Kind::Set && HasEntry(AccountOf(player), kind, id);
}

bool Add(Player* player, Kind kind, uint32 id)
{
    if (!TakesPart(player) || kind >= Kind::Set || !IsValidId(kind, id))
        return false;

    if (!Insert(AccountOf(player), kind, id, FlagNew, player->GetGUID().GetCounter()))
        return false;

    if (player->IsInWorld())
    {
        SendTagged(player, "COL+", Trinity::StringFormat("{}:{}", uint32(kind), id));
        if (kind == Kind::Mount || kind == Kind::Companion)
            TeachCollected(player);
    }

    return true;
}

bool Remove(Player* player, Kind kind, uint32 id)
{
    if (!TakesPart(player) || kind >= Kind::Set)
        return false;

    uint32 const accountId = AccountOf(player);
    bool removed = false;
    WithStore(accountId, [&](Store& store) { removed = store.entries[size_t(kind)].erase(id) != 0; });
    if (!removed)
        return false;

    CharacterDatabase.PExecute("DELETE FROM {} WHERE account = {} AND {} = {}",
        TableNames[size_t(kind)], accountId, IdColumns[size_t(kind)], id);

    if ((kind == Kind::Mount || kind == Kind::Companion) && player->HasSpell(id))
        player->RemoveSpell(id);

    if (player->IsInWorld())
        SendTagged(player, "COL-", Trinity::StringFormat("{}:{}", uint32(kind), id));

    return true;
}

BackfillResult RunBackfill()
{
    if (!s_ready)
        return { };

    BackfillResult const summary = Backfill();

    // Accounts that are online read their rows again; what the backfill
    // found is merged into what they hold.
    std::lock_guard<std::mutex> guard(s_lock);
    for (auto& [accountId, store] : s_stores)
    {
        if (!store.loaded)
            continue;

        store.loaded = false;
        store.syncWanted = true;
        QueueLoadLocked(accountId, store);
    }

    return summary;
}

void WriteStatus(ChatHandler* handler, Player const* player)
{
    if (!s_ready)
    {
        handler->PSendSysMessage("Collections are off on this realm (disabled, or the tables are missing).");
        return;
    }

    handler->PSendSysMessage("Collections: %u mounts, %u companions, %u toys and %u sets can be collected; %u bot accounts are left out.",
        uint32(s_gates[0].size()), uint32(s_gates[1].size()), uint32(s_toys.size()), uint32(s_sets.size()), uint32(s_botAccounts.size()));

    if (!player)
        return;

    if (!TakesPart(player))
    {
        handler->PSendSysMessage("%s takes no part (a bot or a transient copy).", player->GetName().c_str());
        return;
    }

    uint32 counts[KindCount] = { };
    bool loaded = false;
    WithStore(AccountOf(player), [&](Store& store)
    {
        loaded = store.loaded;
        for (size_t kind = 0; kind < KindCount; ++kind)
            counts[kind] = uint32(store.entries[kind].size());
    });

    handler->PSendSysMessage("%s, account %u (%s): %u mounts, %u companions, %u toys, %u appearances.",
        player->GetName().c_str(), AccountOf(player), loaded ? "loaded" : "loading",
        counts[0], counts[1], counts[2], counts[3]);
}

}
