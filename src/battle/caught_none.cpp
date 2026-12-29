/// @file
/// D-51: the default port battle::species_caught() of a program with the battle modules but without the engine
/// library's save image (the tests, the bench): no dex, so nothing is caught (effect `holder.caught` reads 0). Weak, in
/// the defaults' static library (cmake/parts/growth.cmake), so src/battle/caught_dex.cpp or a game's own wins.
#include "capsule/battle/battle.h"
#include "capsule/core/memory.h"

namespace capsule::battle
{

CAPSULE_WEAK bool species_caught(uint16_t species)
{
   (void)species;
   return false;
}

} // namespace capsule::battle
