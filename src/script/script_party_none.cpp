/// @file
/// C7: the party statements' port of a program without battle data (capsule/script/port.h namespace party):
/// heal() has no maxima to fill and does nothing; count() counts every member of the party boxes::attach() gave
/// (no eggs without battle data); find_move() finds nothing (no move table); C8's give() and give_egg() give
/// nothing (no species data); C13: lead() is slot 0, count_alive() and has_type() find nothing and member_field()
/// reads 0 (no species or eggs without battle data); C16: boxes::hatched() counts every boxed record. Weak
/// (CAPSULE_WEAK), as the engine library's defaults (src/script/script_party.cpp, script_party_find.cpp), which
/// programs with the battle modules or records of their own link instead.
#include "capsule/core/memory.h"
#include "capsule/monster/monster.h"
#include "capsule/script/ops.h"
#include "capsule/script/port.h"

namespace capsule::script::party
{

CAPSULE_WEAK void heal()
{
}

CAPSULE_WEAK int32_t count(bool hatched)
{
   (void)hatched;
   const monster::Party* p = boxes::party();
   return p != nullptr ? p->count : 0;
}

CAPSULE_WEAK bool find_move(uint16_t move, int32_t& slot, int32_t& species)
{
   (void)move;
   (void)species;
   slot = monster::kLayout.party_size;
   return false;
}

CAPSULE_WEAK int32_t give(uint16_t species, uint8_t level, uint16_t item)
{
   (void)species;
   (void)level;
   (void)item;
   return kGivenNone;   // no species data to build from
}

CAPSULE_WEAK int32_t give_egg(uint16_t species)
{
   (void)species;
   return kGivenNone;
}

CAPSULE_WEAK int32_t lead()
{
   return 0;
}

CAPSULE_WEAK int32_t count_alive(int32_t except)
{
   (void)except;
   return 0;   // no hit points without battle data
}

CAPSULE_WEAK bool has_type(int32_t type)
{
   (void)type;
   return false;
}

CAPSULE_WEAK void forget_move(int32_t slot, int32_t move_slot)
{
   (void)slot;
   (void)move_slot;   // N2: no move table
}

CAPSULE_WEAK int32_t role_bits(uint8_t slot, uint8_t role, uint8_t element, uint8_t first, uint8_t count)
{
   (void)slot;
   (void)role;
   (void)element;
   (void)first;
   (void)count;
   return 0;   // N2: no records (the engine's port reads them: src/script/script_port_hal.cpp)
}

CAPSULE_WEAK int32_t member_data(int32_t slot, int32_t id)
{
   (void)slot;
   (void)id;
   return 0;   // C15: no records
}

CAPSULE_WEAK int32_t find_species(int32_t species)
{
   (void)species;
   return monster::kLayout.party_size;   // C15: no party, none found
}

CAPSULE_WEAK int32_t member_field(int32_t slot, MemberField field)
{
   (void)slot;
   (void)field;
   return 0;
}

} // namespace capsule::script::party

namespace capsule::script::boxes
{

CAPSULE_WEAK int32_t hatched()
{
   return count();   // C16: no eggs without battle data
}

CAPSULE_WEAK bool find_move(uint16_t move)
{
   (void)move;
   return false;   // N2: no move table
}

} // namespace capsule::script::boxes
