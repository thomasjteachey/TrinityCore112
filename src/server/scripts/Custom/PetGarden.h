/*
 * What other scripts may ask pet_garden.cpp about companion pets.
 */

#ifndef CENTURION_PET_GARDEN_H
#define CENTURION_PET_GARDEN_H

#include "Define.h"

class Creature;

namespace PetGarden
{
    // Centurion.PetGarden.Enable. The tables pet_garden_* are only sure to exist while it is on.
    bool IsOpen();

    // The creature a spell of the companion tab summons, or 0 when it is no such spell.
    uint32 CompanionOf(uint32 spell);

    // The light around one of the addon shrine's pets (pet_garden_shrine.glow).
    void Glow(Creature* pet, uint8 glow);
}

#endif
