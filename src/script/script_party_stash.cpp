/// @file
/// C7: the engine's default party stash (capsule/script/port.h party::stash() / restore()): one copy of the
/// attached party, kept until restored. Where the copy is kept is stash_party() (D-36 §3.3 N1; the default's buffer:
/// src/script/script_party_stash_buffer.cpp). Weak (CAPSULE_WEAK).
#include "capsule/core/memory.h"
#include "capsule/monster/monster.h"
#include "capsule/script/port.h"

namespace capsule::script::party
{

CAPSULE_WEAK void stash()
{
   const monster::Party* p = boxes::party();
   monster::Party* copy = p != nullptr ? stash_party(true) : nullptr;
   if (copy != nullptr)
   {
      *copy = *p;
   }
}

CAPSULE_WEAK void restore()
{
   monster::Party* p = boxes::party();
   const monster::Party* copy = p != nullptr ? stash_party(false) : nullptr;
   if (copy != nullptr)
   {
      *p = *copy;
   }
}

} // namespace capsule::script::party
