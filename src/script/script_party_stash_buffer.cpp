/// @file
/// D-36 §3.3 N1: where the default party stash keeps its copy (capsule/script/port.h party::stash_party()): a buffer
/// of its own. Weak (CAPSULE_WEAK) and alone in this file: a game that keeps the copy elsewhere (its saved party)
/// defines it and does not link this buffer (one party: 604 B on the GBA).
#include "capsule/core/memory.h"
#include "capsule/monster/monster.h"
#include "capsule/script/port.h"

namespace capsule::script::party
{
namespace
{

/// The stash.
struct Stash
{
   monster::Party party;   ///< The copy.
   bool held;              ///< A copy is held.
};
CAPSULE_EWRAM_BSS Stash g_stash;   ///< The default stash (zero at start-up; EWRAM on the GBA).

} // namespace

CAPSULE_WEAK monster::Party* stash_party(bool writing)
{
   g_stash.held = g_stash.held || writing;
   return g_stash.held ? &g_stash.party : nullptr;   // nothing to restore before a stash
}

} // namespace capsule::script::party
