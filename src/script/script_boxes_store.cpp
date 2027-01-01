/// @file
/// The storage and the party the engine's default box and party statements work on (capsule/script/port.h namespace
/// boxes: attach()), and the box queries over them (C7, C16: count(), free() and current(), over slot_used(); weak:
/// CAPSULE_WEAK). Apart from the moves and the menu (src/script/script_boxes.cpp), so a game with its own does not
/// link their state (D-36 §3.3 N1).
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

CAPSULE_WEAK bool slot_used(const storage::Storage& st, int slot)
{
   return storage::used(st, slot);
}

CAPSULE_WEAK int32_t count()
{
   int32_t n = 0;
   for (int slot = 0; g_storage != nullptr && slot < storage::slot_count(); ++slot)
   {
      n += slot_used(*g_storage, slot) ? 1 : 0;
   }
   return n;
}

CAPSULE_WEAK int32_t free()
{
   return g_storage != nullptr ? storage::slot_count() - count() : 0;
}

CAPSULE_WEAK int32_t current()
{
   return g_storage != nullptr ? g_storage->current : 0;
}

} // namespace capsule::script::boxes
