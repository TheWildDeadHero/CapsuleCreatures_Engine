/// @file
/// D-51: the engine library's port battle::species_caught() (capsule/battle/battle.h; effect `holder.caught`): the
/// dex's caught set (capsule/dex/dex.h) at the species' entry. With a bestiary the entry is the bestiary's first
/// entry of the species (capsule/bestiary/bestiary.h entry_of(): one species may fill several entries); without one
/// the entry is the species index + 1 (the battle's species order). Weak: a game whose dex numbers its species
/// otherwise defines its own.
#include "capsule/battle/battle.h"
#include "capsule/bestiary/bestiary.h"
#include "capsule/core/memory.h"
#include "capsule/dex/dex.h"

namespace capsule::battle
{

CAPSULE_WEAK bool species_caught(uint16_t species)
{
   if (bestiary::data() != nullptr)
   {
      return dex::caught(bestiary::entry_of(species));   // kNoEntry: no entry, never caught
   }
   // no bestiary: entry n is species n - 1 (entry 0 is none)
   const uint32_t entry = static_cast<uint32_t>(species) + 1u;
   return entry <= dex::kMaxEntries && dex::caught(static_cast<uint16_t>(entry));
}

} // namespace capsule::battle
