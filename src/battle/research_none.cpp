/// @file
/// D-52: the default port battle::research_event() of a program with the battle modules but without the engine
/// library's bestiary (the tests, the bench): no research, so the battle's events raise nothing. Weak, in the
/// defaults' static library (cmake/parts/growth.cmake), so src/battle/research_dex.cpp or a game's own wins.
#include "capsule/battle/battle.h"
#include "capsule/core/memory.h"

namespace capsule::battle
{

CAPSULE_WEAK void research_event(ResearchEvent event, uint16_t species, uint16_t move)
{
   (void)event;
   (void)species;
   (void)move;
}

} // namespace capsule::battle
