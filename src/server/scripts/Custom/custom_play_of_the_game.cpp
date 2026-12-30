/*
 * Centurion: Play of the Game, the script half. The match is watched in game/Battlegrounds/BattlegroundPlay.cpp; this
 * only feeds it the client's requests, a reloaded configuration and the logouts.
 */

#include "BattlegroundPlay.h"
#include "Miscellaneous/AddonRequestRoutes.h"
#include "ScriptMgr.h"

class custom_play_of_the_game_world : public WorldScript
{
public:
    custom_play_of_the_game_world() : WorldScript("custom_play_of_the_game_world") { }

    void OnConfigLoad(bool /*reload*/) override
    {
        PlayOfTheGame::OnConfigLoad();
    }
};

class custom_play_of_the_game_player : public PlayerScript
{
public:
    custom_play_of_the_game_player() : PlayerScript("custom_play_of_the_game_player") { }

    void OnLogout(Player* player) override
    {
        PlayOfTheGame::OnLogout(player);
    }
};

void AddSC_custom_play_of_the_game()
{
    AddonRequestRoutes::Register("PLAY", &PlayOfTheGame::HandleRequest);
    new custom_play_of_the_game_world();
    new custom_play_of_the_game_player();
}
