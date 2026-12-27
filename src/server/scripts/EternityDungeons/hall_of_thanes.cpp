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

// The Hall of Thanes (map 3065), under Old Ironforge. Its bosses fight by
// SmartAI; this file holds the doors. Which boss opens which door is from
// ForeverCore's live capture.

#include "ScriptMgr.h"
#include "eternity_dungeons.h"
#include "GameObject.h"
#include "GameObjectAI.h"
#include "Map.h"
#include "Player.h"
#include <sstream>

enum HallOfThanes
{
    BOSS_FALDRIM_ANVILMAR       = 0,
    BOSS_MAGMATUS               = 1,
    BOSS_PLUNDER                = 2,
    BOSS_DURGEN_DIRGEHAMMER     = 3,
    MAX_HALL_OF_THANES_BOSS     = 4,

    DATA_ANCIENT_SWITCH         = 1,

    GO_PORTCULLIS_1             = 642024,
    GO_PORTCULLIS_2             = 642025,
    GO_IRON_DOOR_PLUNDER        = 645389,
    GO_IRON_DOOR_SWITCH_1       = 645391,
    GO_IRON_DOOR_SWITCH_2       = 645392
};

EternityBoss const HallOfThanesBosses[] =
{
    { BOSS_FALDRIM_ANVILMAR,   261306 },
    { BOSS_MAGMATUS,           261316 },
    { BOSS_PLUNDER,            261311 },
    { BOSS_DURGEN_DIRGEHAMMER, 261319 }
};

DoorData const HallOfThanesDoors[] =
{
    { GO_PORTCULLIS_1,      BOSS_FALDRIM_ANVILMAR, DOOR_TYPE_PASSAGE },
    { GO_PORTCULLIS_2,      BOSS_FALDRIM_ANVILMAR, DOOR_TYPE_PASSAGE },
    { GO_IRON_DOOR_PLUNDER, BOSS_PLUNDER,          DOOR_TYPE_PASSAGE },
    { 0,                    0,                     DOOR_TYPE_ROOM    }  // END
};

class instance_eternity_hall_of_thanes : public InstanceMapScript
{
    public:
        instance_eternity_hall_of_thanes() : InstanceMapScript("instance_eternity_hall_of_thanes", MAP_HALL_OF_THANES) { }

        struct instance_eternity_hall_of_thanes_InstanceMapScript : public EternityDungeonInstance
        {
            instance_eternity_hall_of_thanes_InstanceMapScript(InstanceMap* map) : EternityDungeonInstance(map, HallOfThanesBosses)
            {
                SetHeaders("EHOT");
                SetBossNumber(MAX_HALL_OF_THANES_BOSS);
                LoadDoorData(HallOfThanesDoors);
            }

            void OnGameObjectCreate(GameObject* go) override
            {
                EternityDungeonInstance::OnGameObjectCreate(go);

                if (go->GetEntry() == GO_IRON_DOOR_SWITCH_1 || go->GetEntry() == GO_IRON_DOOR_SWITCH_2)
                {
                    _switchDoors.push_back(go->GetGUID());
                    if (_switched)
                        HandleGameObject(ObjectGuid::Empty, true, go);
                }
            }

            void SetData(uint32 type, uint32 /*data*/) override
            {
                if (type != DATA_ANCIENT_SWITCH || _switched)
                    return;

                _switched = true;
                for (ObjectGuid const& guid : _switchDoors)
                    HandleGameObject(guid, true);

                DoSendNotifyToInstance("The sound of heavy metal grinding upon stone echoes in the distance.");
                SaveToDB();
            }

            void WriteSaveDataMore(std::ostringstream& data) override
            {
                data << uint32(_switched);
            }

            void ReadSaveDataMore(std::istringstream& data) override
            {
                uint32 switched = 0;
                data >> switched;
                _switched = switched != 0;
            }

        private:
            std::vector<ObjectGuid> _switchDoors;
            bool _switched = false;
        };

        InstanceScript* GetInstanceScript(InstanceMap* map) const override
        {
            return new instance_eternity_hall_of_thanes_InstanceMapScript(map);
        }
};

// 673473 - Ancient Switch, behind the last boss: opens the short way back to the entrance
struct eternity_go_ancient_switch : public GameObjectAI
{
    eternity_go_ancient_switch(GameObject* go) : GameObjectAI(go) { }

    bool OnGossipHello(Player* /*player*/) override
    {
        if (InstanceScript* instance = me->GetInstanceScript())
            instance->SetData(DATA_ANCIENT_SWITCH, 1);

        return false;                           // and the button moves as any other
    }
};

void AddSC_eternity_hall_of_thanes()
{
    new instance_eternity_hall_of_thanes();
    RegisterGameObjectAI(eternity_go_ancient_switch);
}
