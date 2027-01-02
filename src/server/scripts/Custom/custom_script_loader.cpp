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

// This is where scripts' loading functions should be declared:

// The name of this function should match:
// void Add${NameOfDirectory}Scripts()
#include "BGReplay.cpp"

void AddAutoBalanceScripts();
void LoadHiddenItemsetBonuses();
void AddSC_mod_challenge_modes();
void AddSC_custom_hidden_itemset_bonus();
void AddSC_custom_zone_group_rules();
void AddSC_custom_warmode_zone_gate();
void AddSC_mod_pvp_titles();
void AddSC_custom_diremaul_beads();
void AddSC_custom_barracks_hardcore();
void AddSC_custom_legacy();
void AddSC_custom_bounty();
void AddSC_custom_weekly_deaths();
void AddSC_custom_account_collections();
void AddSC_custom_bounty_board();
void AddSC_custom_bounty_notices();
void AddSC_custom_nemesis();
void AddSC_custom_atmosphere();
void AddSC_custom_odd_gear();
void AddSC_custom_tales();
void AddSC_custom_timeslip();
void AddSC_custom_gossip();
void AddSC_custom_painter();
void AddSC_custom_bounty_writs();
void AddSC_custom_hirelings();
void AddSC_custom_remote_gm();
void AddSC_custom_notoriety();
void AddSC_custom_graceful_shutdown();
void AddSC_custom_bot_map_feed();
void AddSC_centurion_bot_stats_feed();
void AddSC_centurion_gm_online_feed();
void AddSC_custom_gurubashi_arena();
void AddSC_custom_depleted_mark_exchange();
void AddSC_custom_pvpve_dungeon();
void AddSC_npc_scarlet_chapel_queue();
void AddSC_npc_account_banker();
void AddSC_npc_character_services();
void AddSC_go_lplus_jump_pad();
void AddSC_custom_game_lobby();
void AddSC_balin_heroes();
void AddSC_npc_transmogrifier();
void AddSC_custom_t1_set_bonuses();
void AddSC_custom_t2_warrior_paladin();
void AddSC_custom_t2_shaman_warlock();
void AddSC_custom_t2_druid_hunter();
void AddSC_custom_t2_priest_mage();
void AddSC_custom_t2_rogue_armor();
void AddSC_custom_wrapped_spells();
void AddSC_custom_southpark_nolife();
void AddSC_custom_caverns_unlock_ceremony();
void AddSC_custom_sucky_demon();
void AddSC_custom_starter_booster();
void AddSC_custom_recruit_resolve();
void AddSC_GOMove_commandscript();
void AddSC_GOEditor();
void AddSC_rts_building();
void AddSC_rts_hero();
void AddSC_centurion_capstones();
void AddSC_custom_rift_progression();
void AddSC_custom_rift_items();
void AddSC_custom_los_blocker();
void AddSC_custom_player_collision();
void AddSC_custom_global_collision();
void AddSC_custom_client_attest();
void AddSC_violet_hold_boons();
void AddSC_violet_hold_class_boons();
void AddSC_custom_spell_propagate();
void AddSC_custom_tournament_mode();
void AddSC_custom_mokgora();
void AddSC_custom_info_command();
void AddSC_custom_name_markers();
void AddSC_custom_absorb_feed();
void AddSC_blood_beneath_arena();
void AddSC_custom_always_known_flight_paths();
void AddSC_custom_spawn_commands();
void AddSC_custom_death_throw_command();
void AddSC_custom_play_of_the_game();
void AddSC_custom_sprays();
void AddSC_custom_arena_screen();
void AddSC_custom_fart_cloud();
void AddSC_pet_garden();
void AddSC_kings_menagerie();
void AddSC_custom_rolled_gear();
void AddSC_custom_gear_paint();
void AddSC_custom_tactical_mastery();
void AddSC_custom_eternity_zephras();
void AddSC_custom_eternity_outfitter();
void AddSC_eternity_fight_spells();
void AddSC_eternity_instance_blackmaw_hold();
void AddSC_eternity_instance_shapers_terrace();
void AddSC_eternity_instance_alcaz_prison();
void AddSC_eternity_instance_the_drowned_city();
void AddSC_eternity_instance_kroldok_stronghold();
void AddSC_eternity_instance_forever_raids();

void AddCustomScripts()
{
    AddSC_mod_challenge_modes();
    AddAutoBalanceScripts();
    LoadHiddenItemsetBonuses();
    AddSC_custom_hidden_itemset_bonus();
    AddSC_custom_los_blocker();
    AddSC_custom_player_collision();
    AddSC_custom_global_collision();
    AddSC_custom_client_attest();
    AddSC_custom_spell_propagate();
    AddSC_custom_tournament_mode();
    AddSC_custom_mokgora();
    AddSC_custom_info_command();
    AddSC_custom_name_markers();
    AddSC_custom_absorb_feed();
    AddBGReplayScripts();
    AddSC_custom_zone_group_rules();
    AddSC_custom_warmode_zone_gate();
    AddSC_mod_pvp_titles();
    AddSC_custom_diremaul_beads();
    AddSC_custom_barracks_hardcore();
    AddSC_custom_legacy();
    AddSC_custom_bounty();
    AddSC_custom_weekly_deaths();
    AddSC_custom_account_collections();
    AddSC_custom_bounty_board();
    AddSC_custom_bounty_notices();
    AddSC_custom_nemesis();
    AddSC_custom_atmosphere();
    AddSC_custom_odd_gear();
    AddSC_custom_tales();
    AddSC_custom_timeslip();
    AddSC_custom_gossip();
    AddSC_custom_painter();
    AddSC_custom_bounty_writs();
    AddSC_custom_hirelings();
    AddSC_custom_remote_gm();
    AddSC_custom_notoriety();
    AddSC_custom_graceful_shutdown();
    AddSC_custom_bot_map_feed();
    AddSC_centurion_bot_stats_feed();
    AddSC_centurion_gm_online_feed();
    AddSC_custom_gurubashi_arena();
    AddSC_custom_depleted_mark_exchange();
    AddSC_custom_pvpve_dungeon();
    AddSC_npc_scarlet_chapel_queue();
    AddSC_npc_account_banker();
    AddSC_npc_character_services();
    AddSC_go_lplus_jump_pad();
    AddSC_custom_game_lobby();
    AddSC_balin_heroes();
    AddSC_npc_transmogrifier();
    AddSC_custom_t1_set_bonuses();
    AddSC_custom_t2_warrior_paladin();
    AddSC_custom_t2_shaman_warlock();
    AddSC_custom_t2_druid_hunter();
    AddSC_custom_t2_priest_mage();
    AddSC_custom_t2_rogue_armor();
    AddSC_custom_wrapped_spells();
    AddSC_custom_southpark_nolife();
    AddSC_custom_caverns_unlock_ceremony();
    AddSC_custom_sucky_demon();
    AddSC_custom_starter_booster();
    AddSC_custom_recruit_resolve();
    AddSC_GOMove_commandscript();
    AddSC_GOEditor();
    AddSC_rts_building();
    AddSC_rts_hero();
    AddSC_centurion_capstones();
    AddSC_custom_rift_progression();
    AddSC_custom_rift_items();
    AddSC_violet_hold_boons();
    AddSC_violet_hold_class_boons();
    AddSC_blood_beneath_arena();
    AddSC_custom_always_known_flight_paths();
    AddSC_custom_spawn_commands();
    AddSC_custom_death_throw_command();
    AddSC_custom_play_of_the_game();
    AddSC_custom_sprays();
    AddSC_custom_arena_screen();
    AddSC_custom_fart_cloud();
    AddSC_pet_garden();
    AddSC_kings_menagerie();
    AddSC_custom_rolled_gear();
    AddSC_custom_gear_paint();
    AddSC_custom_tactical_mastery();
    AddSC_custom_eternity_zephras();
    AddSC_custom_eternity_outfitter();
    AddSC_eternity_fight_spells();
    AddSC_eternity_instance_blackmaw_hold();
    AddSC_eternity_instance_shapers_terrace();
    AddSC_eternity_instance_alcaz_prison();
    AddSC_eternity_instance_the_drowned_city();
    AddSC_eternity_instance_kroldok_stronghold();
    AddSC_eternity_instance_forever_raids();
}
