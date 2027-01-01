/// @file
/// The default box queries that read records (capsule/script/port.h namespace boxes: C16: hatched(); D-36 §3.3 N2:
/// find_move()) over the attached storage: the slots slot_used() names, what each record means from the party's
/// record reads (party::record_egg(), party::empty_move()). Weak (CAPSULE_WEAK), as every box default.
#include "capsule/core/memory.h"
#include "capsule/monster/monster.h"
#include "capsule/script/port.h"
#include "capsule/storage/storage.h"

#include <cstring>

namespace capsule::script::boxes
{
namespace
{

/// The record of a storage slot (its box part; the party part's roles read 0).
/// @param st    the storage
/// @param slot  the slot
/// @param out   the record (out)
/// @return true when the slot holds one that is not an egg
bool hatched_record(const storage::Storage& st, int slot, monster::Record& out)
{
   if (!slot_used(st, slot))
   {
      return false;
   }
   const uint32_t bytes = monster::kLayout.box_bytes;
   out = monster::Record{};
   std::memcpy(out.bytes, st.bytes + static_cast<uint32_t>(slot) * bytes, bytes);
   return !party::record_egg(out);
}

} // namespace

CAPSULE_WEAK int32_t hatched()
{
   const storage::Storage* st = attached();
   int32_t n = 0;
   monster::Record rec;
   for (int slot = 0; st != nullptr && slot < storage::slot_count(); ++slot)
   {
      n += hatched_record(*st, slot, rec) ? 1 : 0;
   }
   return n;
}

CAPSULE_WEAK bool find_move(uint16_t move)
{
   const storage::Storage* st = attached();
   const int moves = monster::count(monster::Role::Moves);
   monster::Record rec;
   for (int slot = 0; st != nullptr && move != party::empty_move() && slot < storage::slot_count(); ++slot)
   {
      if (!hatched_record(*st, slot, rec))
      {
         continue;
      }
      for (int s = 0; s < moves; ++s)
      {
         if (monster::get(rec, monster::Role::Moves, s) == move)
         {
            return true;
         }
      }
   }
   return false;
}

} // namespace capsule::script::boxes
