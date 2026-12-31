/// @file
/// D-36 §3.1 G3: the Dex statement's port (capsule/script/port.h, capsule::script::dex) over the engine's records
/// (capsule/dex/dex.h). Weak: a game with its own rules (a regional list, a completion rule, ids that are not its dex
/// numbers) defines these. Without a regional list the regional count is every entry's; completion and the national
/// mode are game rules, so they answer 0 and do nothing. D-45: a bestiary entry's parameter, area, dex number and
/// unowned held items answer from the project's bestiary (capsule/bestiary/bestiary.h: 0 without one); D-51: its
/// tiers and reveal too; D-52: its research (a counter raised by the script, an entry's points and level).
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

CAPSULE_WEAK int32_t in_level(int32_t entry, int32_t level, int32_t index)
{
   static_assert(kLevelWorld == static_cast<int32_t>(capsule::bestiary::Level::World) &&
                 kLevelRegion == static_cast<int32_t>(capsule::bestiary::Level::Region) &&
                 kLevelSubregion == static_cast<int32_t>(capsule::bestiary::Level::Subregion));
   if (level < 0 || level >= kLevelKinds)
   {
      return 0;
   }
   return capsule::bestiary::in_level(id16(entry), static_cast<capsule::bestiary::Level>(level), id8(index)) ? 1 : 0;
}

CAPSULE_WEAK int32_t number(int32_t dex, int32_t entry)
{
   return capsule::bestiary::number_in(id8(dex), id16(entry));
}

CAPSULE_WEAK int32_t tier(int32_t entry, int32_t area, int32_t method)
{
   return capsule::bestiary::tier(id16(entry), id16(area), method);
}

CAPSULE_WEAK int32_t shown(int32_t entry, int32_t subject)
{
   return capsule::bestiary::shown(id16(entry), id8(subject)) ? 1 : 0;
}

CAPSULE_WEAK int32_t held_item(int32_t entry, int32_t k)
{
   return capsule::bestiary::held_item(id16(entry), id16(k));
}

CAPSULE_WEAK int32_t held_chance(int32_t entry, int32_t k)
{
   return static_cast<int32_t>(capsule::bestiary::held_chance(id16(entry), id16(k)));
}

CAPSULE_WEAK int32_t raise(int32_t entry, int32_t id, int32_t amount)
{
   return capsule::bestiary::add(id16(entry), id8(id), amount);
}

CAPSULE_WEAK int32_t research_points(int32_t entry)
{
   constexpr uint32_t kMost = 0x7FFFFFFF;   // the answer's int32 range (no sum of 16-bit points reaches it)
   const uint32_t points = capsule::bestiary::research_points(id16(entry));
   return static_cast<int32_t>(points < kMost ? points : kMost);
}

CAPSULE_WEAK int32_t research_level(int32_t entry)
{
   return capsule::bestiary::research_level(id16(entry));
}

} // namespace capsule::script::dex
