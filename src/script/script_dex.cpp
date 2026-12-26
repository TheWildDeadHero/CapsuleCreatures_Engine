/// @file
/// D-36 §3.1 G3: the Dex statement's port (capsule/script/port.h, capsule::script::dex) over the engine's records
/// (capsule/dex/dex.h). Weak: a game with its own rules (a regional list, a completion rule, ids that are not its dex
/// numbers) defines these. Without a regional list the regional count is every entry's; completion and the national
/// mode are game rules, so they answer 0 and do nothing. D-45: a bestiary entry's parameter, area and dex number
/// answer from the project's bestiary (capsule/bestiary/bestiary.h: 0 without one).
#include "capsule/bestiary/bestiary.h"
#include "capsule/core/memory.h"
#include "capsule/dex/dex.h"
#include "capsule/script/port.h"

namespace capsule::script::dex
{

CAPSULE_WEAK int32_t count(bool caught, bool regional)
{
   (void)regional;   // no regional list in the engine: every entry
   return static_cast<int32_t>(capsule::dex::count(caught, 1, capsule::dex::kMaxEntries));
}

CAPSULE_WEAK int32_t species(bool caught, int32_t id)
{
   // the id as the entry (a game whose species ids are not its dex numbers replaces this)
   if (id <= 0 || id > capsule::dex::kMaxEntries)
   {
      return 0;
   }
   return capsule::dex::has(caught, static_cast<uint16_t>(id)) ? 1 : 0;
}

CAPSULE_WEAK int32_t complete(bool regional)
{
   (void)regional;
   return 0;
}

CAPSULE_WEAK int32_t national()
{
   return 0;
}

CAPSULE_WEAK void enable_national()
{
}

namespace
{

/// An operand as a bestiary id of 16 bits (an entry, an area).
/// @param v  the operand
/// @return it, or capsule::bestiary::kNoValue when it is out of 0 to 0xFFFE (no entry or area has it)
uint16_t id16(int32_t v)
{
   return v >= 0 && v < capsule::bestiary::kNoValue ? static_cast<uint16_t>(v) : capsule::bestiary::kNoValue;
}

/// An operand as a bestiary id of 8 bits (a parameter, a dex).
/// @param v  the operand
/// @return it, or 0xFF when it is out of 0 to 254 (no parameter or dex has it: the limits are 64 and 32)
uint8_t id8(int32_t v)
{
   constexpr int32_t kNone = 0xFF;
   return static_cast<uint8_t>(v >= 0 && v < kNone ? v : kNone);
}

} // namespace

CAPSULE_WEAK int32_t param(int32_t entry, int32_t id)
{
   return capsule::bestiary::number(id16(entry), id8(id));
}

CAPSULE_WEAK int32_t in_area(int32_t entry, int32_t area)
{
   return capsule::bestiary::in_area(id16(entry), id16(area)) ? 1 : 0;
}

CAPSULE_WEAK int32_t number(int32_t dex, int32_t entry)
{
   return capsule::bestiary::number_in(id8(dex), id16(entry));
}

} // namespace capsule::script::dex
