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

#ifndef TRINITYCORE_ETERNITY_WORLD_RULES_H
#define TRINITYCORE_ETERNITY_WORLD_RULES_H

#include "Define.h"

class Creature;
class GameObject;
class ObjectGuid;
class Player;
class Quest;
class Unit;
class WorldObject;

// The parts of WoW: Forever's world that 3.3.5 has no rules for (Eternity
// realm, realm 9): resting at a camp fire, and quest objectives that ask for
// something other than a kill, an item or an object. Each has a conf key
// (Eternity.Rules.*) that only Eternity's worldserver.conf sets; without it
// every function here does nothing.
namespace EternityRules
{
    // --- Eternity.Rules.Camping ----------------------------------------------
    // "Grants various camp benefits after 1 min spent sitting near the
    // campfire. You may also craft using tradeskills, as long as you do not
    // move." Any fire one can cook at will do, not only those players build,
    // and the next minute starts by itself while the player stays.
    // Off: only Basic Campfires, from go_ety_campfire (spell_eternity_item_uses.cpp).
    enum CampSpells : uint32
    {
        SPELL_CAMP_REST_OLD     = 1229739,  // Welcoming Campfire as the item spells use it
        SPELL_CAMP_REST         = 1289723,  // Welcoming Campfire as Forever gives it; its text allows crafting
        SPELL_CAMP_BENEFITS     = 1229741,  // what a player sees: a list of the buffs gained
        SPELL_BOOSTED_REST      = 1229451   // Camp Tent; shows as a buff of its own
    };

    enum CampObjects : uint32
    {
        GO_CAMP_TENT            = 528996,
        GO_CAMP_CHAIR           = 612275,
        GO_BASIC_CAMPFIRE       = 529161,
        NPC_CAMP_TENT           = 263398    // the tent of the camping trainers' camp
    };

    constexpr uint32 SPELL_FOCUS_COOKING_FIRE = 4;
    constexpr float CAMP_FIRE_RANGE = 15.0f;        // how close to the fire one has to sit
    constexpr float CAMP_FEATURE_RANGE = 20.0f;     // how close a tent, a lute ... has to stand (radius of 1229741's area effects)

    TC_GAME_API bool Camping();
    // The spell of the minute's rest on this realm: SPELL_CAMP_REST if its row is in Spell.dbc.
    TC_GAME_API uint32 GetCampRestSpell();
    // The fire the player is close enough to, or the one that belongs to the Camp Chair they sit in.
    TC_GAME_API GameObject* FindCampfire(Player* player);
    // The camping trainers' camps count as having a tent: it is a part of the map there.
    TC_GAME_API bool IsAtTrainersCamp(Player* player);
    // Starts the rest of a player who sits or crafts at a fire, once a second (Player::Update).
    TC_GAME_API void UpdateCamping(Player* player, uint32 diff);
    // Standing up ends it (the client's own request to stand, not the server's when a cast begins).
    TC_GAME_API void OnPlayerStandsUp(Player* player);

    // --- Eternity.Rules.QuestCriteria ----------------------------------------
    // Forever's quests can ask for "Raise your cooking skill to 20", "Win 10
    // duels" or "Gain the Boosted Rest buff". Here such an objective is a kill
    // credit, and the table eternity_quest_criteria (Credit, Type, Asset,
    // Value) says what gives it. Type is the number both Forever's Criteria
    // and 3.3.5's AchievementCriteriaTypes use:
    enum QuestCriteriaType : uint32
    {
        QUEST_CRITERIA_SKILL            = 7,    // skill Asset is at least Value; also looked at when the quest is taken
        QUEST_CRITERIA_BATTLEGROUND     = 15,   // a battleground on map Asset ended
        QUEST_CRITERIA_SPELL_TARGET     = 28,   // was hit by spell Asset
        QUEST_CRITERIA_CAST_SPELL       = 29,   // cast spell Asset
        QUEST_CRITERIA_AURA             = 69,   // got the camp buff Asset; also looked at when the quest is taken
        QUEST_CRITERIA_PLAYER_KILL      = 70,   // an honorable kill on map Asset
        QUEST_CRITERIA_WIN_DUEL         = 76
    };

    TC_GAME_API bool QuestCriteria();
    TC_GAME_API void OnQuestCriteria(Player* player, uint32 type, uint32 asset);
    TC_GAME_API void OnQuestTaken(Player* player, Quest const* quest);

    // --- Eternity.Rules.DisenchantAnyItem ------------------------------------
    // Two of Forever's quests hand out a thing to disenchant that is neither
    // weapon nor armour. On: a DisenchantID is enough.
    TC_GAME_API bool DisenchantAnyItem();

    // --- Eternity.Rules.DailyBossLoot ----------------------------------------
    // A Tarnished Undermine Real drops for each player, from each dungeon boss
    // once a day. The table eternity_daily_loot (Creature, Item, Quest) names a
    // quest nobody sees (SpecialFlags 8, so that it takes no daily quest slot);
    // looting the item marks it done, and a loot condition of type 43
    // (CONDITION_DAILY_QUEST_DONE) holds the item back until the daily reset.
    TC_GAME_API bool DailyBossLoot();
    TC_GAME_API void OnLootItem(Player* player, uint32 item, ObjectGuid const& source);

    // Currency goes into the bags while a kill's loot is being made, before
    // anybody has opened the corpse, so OnLootItem sees no corpse then. Called
    // once that loot is there, for whatever each player has been given of it.
    TC_GAME_API void OnCreatureLootMade(Creature* creature);

    // --- Eternity.Rules.BattlegroundMarks -------------------------------------
    // The end of a match in Warsong Gulch, Arathi Basin or Alterac Valley gives
    // that battleground's own Mark of Honor: three for the winners, one for the
    // losers, as Forever's spells 24950-24955 say. Its quartermasters and the
    // turn-in quests outside the battlegrounds ask for them.
    TC_GAME_API void GiveBattlegroundMarks(Player* player, uint32 battlegroundType, bool won);

    // --- Eternity.Rules.EnemyDamage.OutdoorPct / HighDungeonPct / HighDungeonMaps
    // Forever's players have 15 health per point of Stamina (HealthPerStamina)
    // and, since the same day, enemies that hit harder: 20% outdoors, 10% in
    // the dungeons for level 50 and up. The factor for what a creature nobody
    // controls does to players and what they control; 1 for everything else.
    TC_GAME_API float GetEnemyDamageMod(Unit const* attacker, Unit const* victim);
}

#endif
