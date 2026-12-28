#include "TanarisWarField.h"

// ------------------------------------------------------------------- scouting

// Whether a side can see that spot. Everything a console is told about the
// enemy asks this first. For now everybody sees everything.
bool TanarisWar::Sees(TeamId /*team*/, Position const& /*pos*/) const
{
    return true;
}
