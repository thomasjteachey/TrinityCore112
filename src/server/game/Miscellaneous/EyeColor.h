#pragma once

#include "DatabaseEnvFwd.h"
#include "ObjectGuid.h"

namespace EyeColor
{
    // Zero follows the original face. Explicit selections use Forever's UI order, one based.
    // The creation, paid change and barber packets have one optional trailing byte.
    // Character enumeration uses bits 8..12 of customizeFlags. In the world and on corpses
    // the high five bits of the shape byte carry the selection. Shape itself stays in 0..4.
    constexpr uint8 Count(uint8 race, uint8 playerClass)
    {
        if (race == 23 || race == 24) // Skyborne use their own eye textures.
            return 9;
        if (playerClass == 6)
            return 0;
        switch (race)
        {
            case 1: case 3: return 19;
            case 2: return 15;
            case 6: return 7;
            case 7: return 13;
            case 8: return 10;
            case 10: return 11;
            default: return 0;
        }
    }

    void Load();
    uint8 Get(ObjectGuid::LowType guid);
    uint8 Allowed(uint8 color, uint8 race, uint8 playerClass);
    void Set(ObjectGuid::LowType guid, uint8 color, CharacterDatabaseTransaction trans);
}
