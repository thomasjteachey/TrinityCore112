/*
 * What other scripts may ask pet_garden.cpp about companion pets.
 */

#ifndef CENTURION_PET_GARDEN_H
#define CENTURION_PET_GARDEN_H

#include "Define.h"

class Creature;
class Player;

namespace PetGarden
{
    // Centurion.PetGarden.Enable. The tables pet_garden_* are only sure to exist while it is on.
    bool IsOpen();

    // The creature a spell of the companion tab summons, or 0 when it is no such spell.
    uint32 CompanionOf(uint32 spell);

    // The kind (creature entry) of a pet by its number in pet_garden_pet, also when it is one more of a kind; 0 for one of the shrine.
    uint32 KindOf(uint32 pet);

    // As big as a pet is that has grown this far (pet_garden_pet.stage).
    void Grown(Creature* pet, uint8 stage);

    // The light around one of the addon shrine's pets (pet_garden_shrine.glow).
    void Glow(Creature* pet, uint8 glow);
}

// What the keeper of the garden has to say about the set (kings_menagerie.cpp).
namespace KingsMenagerie
{
    constexpr uint32 PIECES = 8;

    // A menu: what each piece takes and how far they are. A line of a piece they have lost is the action lost + its number.
    void ShowTo(Player* player, Creature* keeper, uint32 lost, uint32 back);

    // Once more.
    void Replace(Player* player, uint32 piece);
}

#endif
