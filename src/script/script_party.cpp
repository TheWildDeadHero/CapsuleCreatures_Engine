/// @file
/// C7: the engine's default party statements that need the battle data (capsule/script/port.h namespace party:
/// heal(); C8: give(), give_egg(); C13: has_type(); C15: member_data(); C16: boxes::hatched()) over the party the
/// box statements were given, and the record reads the searches share (D-36 §3.3 N1: record_used(), record_egg(),
/// record_species(), empty_move(); the searches: src/script/script_party_find.cpp). Weak (CAPSULE_WEAK): a game that
/// keeps its own party defines them. The stash is in src/script/script_party_stash.cpp.
#include "capsule/battle/battle.h"
#include "capsule/battle/data.h"
#include "capsule/combine/data.h"
#include "capsule/combine/eggs.h"
#include "capsule/core/memory.h"
#include "capsule/core/random.h"
#include "capsule/monster/monster.h"
#include "capsule/script/ops.h"
#include "capsule/script/port.h"
#include "capsule/storage/storage.h"

namespace capsule::script::party
{
namespace
{

constexpr uint8_t kEggLevel = 1;   ///< C8: the level a given egg is built at (the lowest make_monster() accepts).

/// C13: a member's species index.
/// @param rec  its record
/// @return it, or kNone16 for a species the battle data does not hold
uint16_t species_of(const monster::Record& rec)
{
   return battle::find_species(AssetKey{monster::get(rec, monster::Role::SpeciesKey)});
}

/// C8: places a new record: the party when it has room, else the attached boxes.
/// @param rec  the record
/// @return kGivenParty, kGivenBoxes or kGivenNone
int32_t place(const monster::Record& rec)
{
   monster::Party* p = boxes::party();
   if (p != nullptr && p->count < monster::kLayout.party_size && p->count < monster::kMaxPartySize)
   {
      p->members[p->count++] = rec;
      return kGivenParty;
   }
   storage::Storage* st = boxes::attached();
   return st != nullptr && storage::deposit(*st, rec) != storage::kNoSlot ? kGivenBoxes : kGivenNone;
}

/// C8: the steps of an egg cycle: the first combination method that delivers eggs, else 0.
/// @return them
uint16_t egg_cycle_steps()
{
   for (uint8_t i = 0; i < combine::kCombine.method_count; ++i)
   {
      if (combine::kCombine.methods[i].cycle_steps != 0)
      {
         return combine::kCombine.methods[i].cycle_steps;
      }
   }
   return 0;
}

} // namespace

CAPSULE_WEAK bool record_used(const monster::Party& p, int32_t slot)
{
   return slot >= 0 && slot < p.count;
}

CAPSULE_WEAK bool record_egg(const monster::Record& rec)
{
   return combine::is_egg(rec);
}

CAPSULE_WEAK uint16_t record_species(const monster::Record& rec)
{
   return species_of(rec);
}

CAPSULE_WEAK uint16_t empty_move()
{
   return monster::kNoMove;
}

CAPSULE_WEAK void heal()
{
   monster::Party* p = boxes::party();
   for (int i = 0; p != nullptr && i < p->count && i < monster::kMaxPartySize; ++i)
   {
      // hit points and move points to their maxima, then no status
      battle::fill_resources(p->members[i]);
      monster::set(p->members[i], monster::Role::PrimaryStatus, 0);
   }
}

CAPSULE_WEAK int32_t give(uint16_t species, uint8_t level, uint16_t item)
{
   monster::Record rec{};
   if (!battle::make_monster(rec, species, level, rng::gameplay))
   {
      return kGivenNone;
   }
   monster::set(rec, monster::Role::HeldItem, item);
   return place(rec);
}

CAPSULE_WEAK int32_t give_egg(uint16_t species)
{
   monster::Record rec{};
   if (!battle::make_monster(rec, species, kEggLevel, rng::gameplay) || !combine::make_egg(rec, egg_cycle_steps()))
   {
      return kGivenNone;
   }
   return place(rec);
}

CAPSULE_WEAK bool has_type(int32_t type)
{
   const monster::Party* p = boxes::party();
   for (int i = 0; p != nullptr && i < p->count && i < monster::kMaxPartySize; ++i)
   {
      const uint16_t species = species_of(p->members[i]);
      if (combine::is_egg(p->members[i]) || species >= battle::kData.species_count)
      {
         continue;   // an egg has no type yet
      }
      const battle::SpeciesData& sp = battle::kData.species[species];
      for (uint8_t k = 0; k < battle::kData.species_types && k < battle::kMaxTypesPer; ++k)
      {
         if (sp.types[k] == type)
         {
            return true;
         }
      }
   }
   return false;
}

CAPSULE_WEAK int32_t member_data(int32_t slot, int32_t id)
{
   const monster::Party* p = boxes::party();
   if (p == nullptr || slot < 0 || slot >= p->count || slot >= monster::kMaxPartySize || id < 0 ||
       id >= monster::kNoRole)
   {
      return 0;
   }
   return static_cast<int32_t>(monster::get(p->members[slot], static_cast<monster::RoleId>(id)));   // C15
}

} // namespace capsule::script::party

namespace capsule::script::boxes
{

CAPSULE_WEAK int32_t hatched()
{
   // C16: here rather than in src/script/script_boxes_store.cpp, as eggs need the battle data
   const storage::Storage* st = attached();
   int32_t n = 0;
   for (int slot = 0; st != nullptr && slot < storage::slot_count(); ++slot)
   {
      monster::Record rec{};
      if (storage::read(*st, slot, rec) && !combine::is_egg(rec))
      {
         ++n;
      }
   }
   return n;
}

} // namespace capsule::script::boxes
