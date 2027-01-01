/// @file
/// D-36 §3.3 N1: the default party searches (capsule/script/port.h namespace party: C7: count(), find_move(); C13:
/// lead(), count_alive(), member_field(); C15: find_species(); N2: forget_move()) over the party the box statements
/// were given. What a record means comes from the record reads (record_used(), record_egg(), record_species(),
/// record_owner(), empty_move()), so a game whose records are not the battle data's defines those and keeps the
/// searches; this file needs neither the battle data nor the egg rules. Weak (CAPSULE_WEAK), as every party default.
#include "capsule/core/memory.h"
#include "capsule/monster/monster.h"
#include "capsule/script/ops.h"
#include "capsule/script/port.h"

#include <initializer_list>

namespace capsule::script::party
{
namespace
{

/// C13: the name of the layout's custom role the Member op's friendship reads.
constexpr uint32_t kFriendshipRole = monster::name_hash("friendship");

/// The attached party's member in a slot.
/// @param slot  its party slot
/// @return its record, or nullptr for an unused slot or without a party
const monster::Record* member(int32_t slot)
{
   const monster::Party* p = boxes::party();
   const bool held = p != nullptr && slot >= 0 && slot < monster::kMaxPartySize &&
                     slot < monster::kLayout.party_size && record_used(*p, slot);
   return held ? &p->members[slot] : nullptr;
}

/// Whether a record knows a move.
/// @param rec   the record
/// @param move  the move
/// @return true when one of its move slots holds it
bool knows(const monster::Record& rec, uint16_t move)
{
   for (int s = 0; s < monster::count(monster::Role::Moves); ++s)
   {
      if (monster::get(rec, monster::Role::Moves, s) == move)
      {
         return true;
      }
   }
   return false;
}

} // namespace

// Each search goes through the used slots in order and ends at the first unused one.

CAPSULE_WEAK int32_t count(bool hatched)
{
   int32_t n = 0;
   const monster::Record* rec = nullptr;
   for (int32_t i = 0; (rec = member(i)) != nullptr; ++i)
   {
      n += !hatched || !record_egg(*rec) ? 1 : 0;
   }
   return n;
}

CAPSULE_WEAK bool find_move(uint16_t move, int32_t& slot, int32_t& species)
{
   const monster::Record* rec = nullptr;
   for (int32_t i = 0; move != empty_move() && (rec = member(i)) != nullptr; ++i)
   {
      // an egg knows no move yet
      if (!record_egg(*rec) && knows(*rec, move))
      {
         slot = i;
         species = record_species(*rec);
         return true;
      }
   }
   slot = monster::kLayout.party_size;
   return false;
}

CAPSULE_WEAK int32_t lead()
{
   const monster::Record* rec = nullptr;
   for (int32_t i = 0; (rec = member(i)) != nullptr; ++i)
   {
      if (!record_egg(*rec))
      {
         return i;
      }
   }
   return 0;
}

CAPSULE_WEAK int32_t count_alive(int32_t except)
{
   int32_t n = 0;
   const monster::Record* rec = nullptr;
   for (int32_t i = 0; (rec = member(i)) != nullptr; ++i)
   {
      const bool alive = !record_egg(*rec) && monster::get(*rec, monster::Role::CurrentHp) != 0;
      n += i != except && alive ? 1 : 0;
   }
   return n;
}

CAPSULE_WEAK int32_t find_species(int32_t species)
{
   const monster::Record* rec = nullptr;
   for (int32_t i = 0; (rec = member(i)) != nullptr; ++i)
   {
      if (!record_egg(*rec) && record_species(*rec) == species)
      {
         return i;   // C15: an egg is no species yet
      }
   }
   return monster::kLayout.party_size;
}

CAPSULE_WEAK int32_t member_field(int32_t slot, MemberField field)
{
   const monster::Record* rec = member(slot);
   if (rec == nullptr)
   {
      return 0;
   }
   switch (field)
   {
   case MemberField::Species:
   {
      const uint16_t species = record_species(*rec);
      return species != kNoRecordSpecies ? species : 0;
   }
   case MemberField::Egg:
      return record_egg(*rec) ? 1 : 0;
   case MemberField::Moves:
   {
      const uint16_t empty = empty_move();
      int32_t n = 0;
      for (int s = 0; s < monster::count(monster::Role::Moves); ++s)
      {
         n += monster::get(*rec, monster::Role::Moves, s) != empty ? 1 : 0;
      }
      return n;
   }
   case MemberField::Friendship:
   {
      const monster::RoleId role = monster::find_custom(kFriendshipRole);
      return role != monster::kNoRole ? static_cast<int32_t>(monster::get(*rec, role)) : 0;
   }
   case MemberField::Owner:
      return static_cast<int32_t>(record_owner(*rec));
   case MemberField::Data:   // C15: member_data()
   case MemberField::NUM_MEMBER_FIELDS:
      break;
   }
   return 0;
}

CAPSULE_WEAK void forget_move(int32_t slot, int32_t move_slot)
{
   using monster::Role;
   const int last = monster::count(Role::Moves) - 1;
   if (member(slot) == nullptr || move_slot < 0 || move_slot > last)
   {
      return;
   }
   monster::Record& rec = boxes::party()->members[slot];
   for (int s = move_slot; s < last; ++s)
   {
      // the next move up, with its points and raises
      for (const Role role : {Role::Moves, Role::Pp, Role::PpUps})
      {
         monster::set(rec, role, s, monster::get(rec, role, s + 1));
      }
   }
   monster::set(rec, Role::Moves, last, empty_move());
   monster::set(rec, Role::Pp, last, 0);
   monster::set(rec, Role::PpUps, last, 0);
}

} // namespace capsule::script::party
