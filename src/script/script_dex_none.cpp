/// @file
/// D-36 §3.1 G3: the Dex statement's port of a program without the engine library's records (the tests that build
/// the script VM themselves): every answer 0. Weak, like the engine library's src/script/script_dex.cpp.
#include "capsule/core/memory.h"
#include "capsule/script/port.h"

namespace capsule::script::dex
{

CAPSULE_WEAK int32_t count(bool caught, bool regional)
{
   (void)caught;
   (void)regional;
   return 0;
}

CAPSULE_WEAK int32_t species(bool caught, int32_t id)
{
   (void)caught;
   (void)id;
   return 0;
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

CAPSULE_WEAK int32_t param(int32_t entry, int32_t id)
{
   (void)entry;
   (void)id;
   return 0;
}

CAPSULE_WEAK int32_t in_area(int32_t entry, int32_t area)
{
   (void)entry;
   (void)area;
   return 0;
}

CAPSULE_WEAK int32_t in_level(int32_t entry, int32_t level, int32_t index)
{
   (void)entry;
   (void)level;
   (void)index;
   return 0;
}

CAPSULE_WEAK int32_t number(int32_t dex, int32_t entry)
{
   (void)dex;
   (void)entry;
   return 0;
}

CAPSULE_WEAK int32_t tier(int32_t entry, int32_t area, int32_t method)
{
   constexpr int32_t kNoTier = 0xFF;   // capsule::bestiary::kNoTier: none
   (void)entry;
   (void)area;
   (void)method;
   return kNoTier;
}

CAPSULE_WEAK int32_t shown(int32_t entry, int32_t subject)
{
   (void)entry;
   (void)subject;
   return 0;
}

CAPSULE_WEAK int32_t held_item(int32_t entry, int32_t k)
{
   (void)entry;
   (void)k;
   return 0;
}

CAPSULE_WEAK int32_t held_chance(int32_t entry, int32_t k)
{
   (void)entry;
   (void)k;
   return 0;
}

CAPSULE_WEAK int32_t raise(int32_t entry, int32_t id, int32_t amount)
{
   (void)entry;
   (void)id;
   (void)amount;
   return 0;
}

CAPSULE_WEAK int32_t research_points(int32_t entry)
{
   (void)entry;
   return 0;
}

CAPSULE_WEAK int32_t research_level(int32_t entry)
{
   (void)entry;
   return 0;
}

} // namespace capsule::script::dex
