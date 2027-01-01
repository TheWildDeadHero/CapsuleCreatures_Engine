/// @file
/// The storage and the party the engine's default box and party statements work on (capsule/script/port.h namespace
/// boxes: attach()), and the box queries over them (C7, C16: count(), free() and current(), weak: CAPSULE_WEAK).
/// Apart from the moves and the menu (src/script/script_boxes.cpp), so a game with its own does not link their state
/// (D-36 §3.3 N1).
#include "capsule/core/memory.h"
#include "capsule/monster/monster.h"
#include "capsule/script/port.h"
#include "capsule/storage/storage.h"

namespace capsule::script::boxes
{
namespace
{

CAPSULE_EWRAM_BSS storage::Storage* g_storage;   ///< attach()'s storage.
CAPSULE_EWRAM_BSS monster::Party* g_party;       ///< attach()'s party.

} // namespace

void attach(storage::Storage* st, monster::Party* party)
{
   g_storage = st;
   g_party = party;
}

storage::Storage* attached()
{
   return g_storage;
}

monster::Party* party()
{
   return g_party;
}

CAPSULE_WEAK int32_t count()
{
   return g_storage != nullptr ? storage::count(*g_storage) : 0;
}

CAPSULE_WEAK int32_t free()
{
   if (g_storage == nullptr)
   {
      return 0;
   }
   const int32_t slots = storage::slot_count();
   const int32_t used = storage::count(*g_storage);
   return slots > used ? slots - used : 0;
}

CAPSULE_WEAK int32_t current()
{
   return g_storage != nullptr ? g_storage->current : 0;
}

} // namespace capsule::script::boxes
