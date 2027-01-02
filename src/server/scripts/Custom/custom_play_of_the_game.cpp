/*
 * Centurion: Play of the Game, the script half. The match is watched in game/Battlegrounds/BattlegroundPlay.cpp; this
 * only feeds it the client's requests and a reloaded configuration.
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

void AddSC_custom_play_of_the_game()
{
    AddonRequestRoutes::Register("PLAY", &PlayOfTheGame::HandleRequest);
    AddonRequestRoutes::Register("PLAYEND", &PlayOfTheGame::HandleEnd);
    new custom_play_of_the_game_world();
}
