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

// Part of custom_tales.cpp, in the middle of its namespace: something to
// remember it by.
//
// Every tale that can go well has one odd thing of its own to give away, with
// the bot's name on it. None of them makes anybody stronger. They are items,
// and what they do, out of the world database (tales_keepsake,
// tales_keepsake_line; both made by tools/tales/keepsakes.py). Somebody who has
// it already gets the purse instead, where there would have been nothing.

    struct Keepsake
    {
        uint32 Item = 0;
        uint32 Emote = 0;
        uint32 Kit = 0;
        uint32 Sound = 0;
        uint32 Spell = 0;
        bool Late = false;              // the spell waits for the last word
        uint32 Looks = 0;
        uint32 Seconds = 0;
        std::vector<std::string> Lines;
    };
    // Filled on the world thread while no map runs, and only read by them.
    std::unordered_map<uint32, Keepsake> g_keepsakes;       // by item
    std::unordered_map<uint8, uint32> g_keepsakeOf;         // tale -> item

    uint32 LoadKeepsakes()
    {
        g_keepsakes.clear();
        g_keepsakeOf.clear();
        QueryResult const tables = WorldDatabase.Query("SELECT COUNT(*) FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() "
            "AND TABLE_NAME IN ('tales_keepsake', 'tales_keepsake_line')");
        if (!tables || tables->Fetch()[0].GetUInt64() != 2)
        {
            TC_LOG_INFO("scripts.tales", "Tales: no tales_keepsake tables in the world database, so nobody gives anything away but money.");
            return 0;
        }
        if (QueryResult result = WorldDatabase.Query("SELECT tale, item, emote, kit, sound, spell, late, looks, seconds FROM tales_keepsake"))
            do
            {
                Field* fields = result->Fetch();
                Tale const tale = Tales::FromKey(fields[0].GetString());
                uint32 const entry = fields[1].GetUInt32();
                uint32 const spell = fields[5].GetUInt32();
                if (tale == Tale::Any || !sObjectMgr->GetItemTemplate(entry) || (spell && !sSpellMgr->GetSpellInfo(spell)))
                {
                    TC_LOG_ERROR("sql.sql", "tales_keepsake: '{}' gives item {} with spell {}, and one of them does not exist.", fields[0].GetString(), entry, spell);
                    continue;
                }
                Keepsake& thing = g_keepsakes[entry];
                thing.Item = entry;
                thing.Emote = fields[2].GetUInt32();
                thing.Kit = fields[3].GetUInt32();
                thing.Sound = fields[4].GetUInt32();
                thing.Spell = spell;
                thing.Late = fields[6].GetUInt8() != 0;
                thing.Looks = fields[7].GetUInt32();
                thing.Seconds = fields[8].GetUInt32();
                g_keepsakeOf[uint8(tale)] = entry;
            } while (result->NextRow());
        if (QueryResult result = WorldDatabase.Query("SELECT item, text FROM tales_keepsake_line ORDER BY item, number"))
            do
            {
                Field* fields = result->Fetch();
                if (auto const itr = g_keepsakes.find(fields[0].GetUInt32()); itr != g_keepsakes.end())
                    itr->second.Lines.push_back(fields[1].GetString());
            } while (result->NextRow());
        return uint32(g_keepsakes.size());
    }

    // ---------------------------------------------------------------- giving it

    // What this tale has to give that they have not got, or 0.
    uint32 KeepsakeFor(Player const* person, Tale tale)
    {
        if (!s_cfg.Keepsakes || !person)
            return 0;
        auto const itr = g_keepsakeOf.find(uint8(tale));
        return itr == g_keepsakeOf.end() || person->HasItemCount(itr->second, 1, true) ? 0 : itr->second;
    }

    // What it gives this time: now and then something to wear (custom_odd_gear.h),
    // and otherwise its keepsake, for those who have not got it.
    uint32 GiftFor(Player const* person, Tale tale)
    {
        if (person && s_cfg.Keepsakes && roll_chance_i(int32(s_cfg.OddGearChance)))
            if (uint32 const entry = OddGear::For(tale, person))
                return entry;
        return KeepsakeFor(person, tale);
    }

    Item* Signed(Item* item, Player* person, ObjectGuid from)
    {
        if (item)
        {
            item->SetGuidValue(ITEM_FIELD_CREATOR, from);   // "<Made by ...>"
            item->SetState(ITEM_CHANGED, person);
        }
        return item;
    }

    // Into a letter that is being written anyway.
    void Enclose(MailDraft& draft, CharacterDatabaseTransaction trans, Player* person, uint32 entry, ObjectGuid from)
    {
        Item* item = entry ? Item::CreateItem(entry, 1, person) : nullptr;
        if (!item)
            return;
        item->SetGuidValue(ITEM_FIELD_CREATOR, from);
        item->SaveToDB(trans);
        draft.AddItem(item);
        TC_LOG_INFO("scripts.tales", "{} finds {} in the letter.", person->GetName(), item->GetTemplate()->Name1);
    }

    // Into their hands, or after them by post. False when there was nothing to give.
    bool HandOver(Player* person, Tale tale, ObjectGuid from, std::string const& name)
    {
        uint32 const entry = GiftFor(person, tale);
        if (!entry)
            return false;
        ItemPosCountVec dest;
        if (person->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, entry, 1) == EQUIP_ERR_OK)
        {
            Item* item = Signed(person->StoreNewItem(dest, entry, true), person, from);
            if (!item)
                return false;
            person->SendNewItem(item, 1, true, false);
        }
        else
        {
            CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
            MailDraft draft("You left this", "Your bags were full, so I have sent it after you.");
            Enclose(draft, trans, person, entry, from);
            draft.SendMailTo(trans, MailReceiver(person), MailSender(MAIL_NORMAL, from.GetCounter()));
            CharacterDatabase.CommitTransaction(trans);
        }
        TC_LOG_INFO("scripts.tales", "{} ({}) leaves {} with {}.", name, Tales::KeyOf(tale), person->GetName(), sObjectMgr->GetItemTemplate(entry)->Name1);
        return true;
    }

    // Once in a tale, whichever way it came to that. orPurse: those who have the
    // thing get money, as nothing else here pays them.
    void LeaveSomething(Scene& scene, size_t who, bool orPurse)
    {
        Player* person = PersonOf(scene);
        if (scene.Gifted || !person || who >= scene.Cast.size() || !s_cfg.Keepsakes)
            return;
        scene.Gifted = true;
        if (!HandOver(person, scene.What, scene.Cast[who].Guid, scene.Cast[who].Name) && orPurse && s_cfg.SecretCopperPerLevel)
            Give(person, PurseFor(person));
    }

    // Those who mean it when they fight. Cutting down the census clerk is no victory.
    bool IsFighter(Tale tale)
    {
        return (tale > Tale::Any && tale <= Tale::Friend) || tale == Tale::BloodDebt || tale == Tale::Toll || tale == Tale::Apprentice ||
            tale == Tale::Blade || tale == Tale::Hunters || tale == Tale::Flesh || tale == Tale::Kingpin;
    }

    // ---------------------------------------------------------------- using it

    struct Use
    {
        ObjectGuid Person;
        uint32 Item = 0;
        ObjectGuid From;
    };
    std::mutex g_useLock;
    std::vector<Use> g_uses;                    // left by the map threads

    // Most of them share one spell that does nothing, and the game keeps one wait
    // for a spell, whatever it was cast from: one thing used would have put all the
    // others away with it. So each has a wait of its own here, and the spell's is
    // set to that before every cast.
    constexpr uint32 SPELL_KEEPSAKE = 67429;    // NOTHING in keepsakes.py
    std::map<std::pair<ObjectGuid, uint32>, TimePoint> g_waits;     // whose and which -> until; under g_useLock

    // Whether it may be used now. If so its wait has begun.
    bool BeginWait(Player* person, ItemTemplate const& thing)
    {
        TimePoint const now = GameTime::Now();
        TimePoint& until = g_waits[{ person->GetGUID(), thing.ItemId }];
        SpellHistory* history = person->GetSpellHistory();
        history->ResetCooldown(SPELL_KEEPSAKE);
        if (until > now)
        {
            // The cast will say so.
            history->AddCooldown(SPELL_KEEPSAKE, thing.ItemId, std::chrono::duration_cast<Milliseconds>(until - now));
            return false;
        }
        until = now + Milliseconds(std::max<int32>(thing.Spells[0].SpellCooldown, 0));
        return true;
    }

    struct Utterance
    {
        ObjectGuid Person;
        uint32 At = 0;
        std::string Text;
        uint32 Spell = 0;
        uint32 Seconds = 0;
    };
    std::vector<Utterance> g_turns;                  // what they have still to say

    struct Disguise
    {
        uint32 Display = 0;
        uint32 Until = 0;
    };
    std::unordered_map<uint64, Disguise> g_disguises;

    // Whether somebody may play with it now: out on the road, and not in the
    // middle of anything. Any thread, for their own map.
    bool MayPlay(Player const* person)
    {
        return person->IsAlive() && !person->IsInCombat() && !person->InBattleground() && !person->IsInFlight() && !person->duel && !person->GetVehicle();
    }

    void CastOnThemselves(Player* person, uint32 spell, uint32 seconds)
    {
        person->CastSpell(person, spell, TRIGGERED_FULL_MASK);
        if (Aura* aura = seconds ? person->GetAura(spell) : nullptr)
        {
            aura->SetMaxDuration(int32(seconds * IN_MILLISECONDS));
            aura->SetDuration(int32(seconds * IN_MILLISECONDS));
        }
    }

    // One part of a line, by what it begins with.
    void Recite(Player* person, std::string text)
    {
        char const how = text.empty() ? '\0' : text[0];
        if (how == '*' || how == '!' || how == '~')
            text.erase(0, 1);
        if (text.empty())
            return;
        if (how == '~')
            return ChatHandler(person->GetSession()).SendSysMessage(text);
        if (!person->GetSession()->CanSpeak())
            return;
        if (how == '*')
            return person->TextEmote(text);
        if (how == '!')
            person->Yell(text, LANG_UNIVERSAL);
        else
            person->Say(text, LANG_UNIVERSAL);
    }

    void Play(Use const& use)
    {
        Player* person = Find(use.Person);
        auto const itr = g_keepsakes.find(use.Item);
        if (!person || itr == g_keepsakes.end() || !MayPlay(person))
            return;
        Keepsake const& thing = itr->second;
        if (thing.Emote && !person->IsMounted() && !person->isMoving())
            person->HandleEmoteCommand(Emote(thing.Emote));
        if (thing.Kit)
            person->SendPlaySpellVisual(thing.Kit);
        if (thing.Sound)
            ForAudience(person, [&thing](Player* one) { Atmosphere::Play(one, thing.Sound); });
        if (thing.Looks)
            g_disguises[person->GetGUID().GetRawValue()] = { thing.Looks, Now() + thing.Seconds * IN_MILLISECONDS };
        if (thing.Spell && !thing.Late)
            CastOnThemselves(person, thing.Spell, thing.Seconds);

        // Whatever they were still saying, this is instead.
        g_turns.erase(std::remove_if(g_turns.begin(), g_turns.end(), [&use](Utterance const& turn) { return turn.Person == use.Person; }), g_turns.end());
        uint32 at = Now();
        if (!thing.Lines.empty())
        {
            Unit const* target = person->GetSelectedUnit();
            std::string from;
            sCharacterCache->GetCharacterNameByGuid(use.From, from);
            std::string const text = Fill(thing.Lines[urand(0, uint32(thing.Lines.size()) - 1)], person, use.From, from,
                target && target != person ? target->GetName() : "everybody", "");
            for (std::string const& part : Parts(text))
            {
                g_turns.push_back({ use.Person, at, part, 0, 0 });
                at += std::clamp<uint32>(900 + uint32(part.size()) * 35, 1300, 4500);
            }
        }
        if (thing.Spell && thing.Late)
            g_turns.push_back({ use.Person, at > Now() ? at - 900 : at, "", thing.Spell, thing.Seconds });
    }

    void TickKeepsakes()
    {
        std::vector<Use> uses;
        {
            std::lock_guard<std::mutex> guard(g_useLock);
            uses.swap(g_uses);
        }
        for (Use const& use : uses)
            Play(use);

        for (size_t i = 0; i < g_turns.size(); )
        {
            Utterance const turn = g_turns[i];
            Player* person = Find(turn.Person);
            if (person && turn.At > Now())
            {
                ++i;
                continue;
            }
            g_turns.erase(g_turns.begin() + ptrdiff_t(i));
            if (!person || !person->IsAlive() || person->InBattleground())
                continue;
            if (!turn.Text.empty())
                Recite(person, turn.Text);
            if (turn.Spell && MayPlay(person))
                CastOnThemselves(person, turn.Spell, turn.Seconds);
        }

        for (auto itr = g_disguises.begin(); itr != g_disguises.end(); )
        {
            ObjectGuid const guid(itr->first);
            Player* person = Find(guid);
            if (!person)
            {
                // Between maps, or gone; and whoever logs in again is themselves.
                itr = ObjectAccessor::FindConnectedPlayer(guid) ? std::next(itr) : g_disguises.erase(itr);
                continue;
            }
            // Hitting anybody, riding off or turning into something else ends it.
            bool const other = !person->GetAuraEffectsByType(SPELL_AURA_TRANSFORM).empty() || person->GetModelForForm(person->GetShapeshiftForm(), 0);
            if (itr->second.Until > Now() && MayPlay(person) && !person->IsMounted() && !other)
            {
                if (person->GetDisplayId() != itr->second.Display)
                    person->SetUInt32Value(UNIT_FIELD_DISPLAYID, itr->second.Display);
                ++itr;
                continue;
            }
            if (!other && person->GetDisplayId() == itr->second.Display)
                person->RestoreDisplayId();
            itr = g_disguises.erase(itr);
        }
    }
