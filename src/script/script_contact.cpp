/// @file
/// The engine's default contact script port (capsule/script/contact_port.h): the statements over capsule::call and the
/// party of the boxes port; `contact pick` is the text box's paged menu, one row per contact with its nickname (when
/// it has one) or its species' name. A game replaces this file's functions by defining them.
#include "capsule/script/contact_port.h"

#include "capsule/battle/battle.h"
#include "capsule/battle/data.h"
#include "capsule/call/call.h"
#include "capsule/core/memory.h"
#include "capsule/core/random.h"
#include "capsule/core/saturate.h"
#include "capsule/script/menu.h"
#include "capsule/script/port.h"

namespace capsule::script::contact
{

namespace
{

namespace cc = capsule::call;

/// The menu under way (zero at start-up; EWRAM on the GBA: not speed-critical).
struct Port
{
   menu::Paged menu;    ///< The open menu.
   uint8_t list;        ///< Its contact list.
   bool open;           ///< Whether it is open.
};

/// The state.
CAPSULE_EWRAM_BSS Port g;

/// A contact's place from a script's value.
/// @param value  the value
/// @return the place (a value past every list: cc::kNone, which no list holds)
uint8_t place_of(int32_t value)
{
   return value >= 0 && value < cc::kNone ? static_cast<uint8_t>(value) : cc::kNone;
}

/// A record's species index.
/// @param rec  the record
/// @return it, or battle::kNone16
uint16_t species_of(const monster::Record& rec)
{
   return battle::find_species(AssetKey{monster::get(rec, monster::Role::SpeciesKey)});
}

/// The menu's entry texts: the contact's nickname, or its species' name.
/// @param index  entry (a contact's place)
/// @param out    menu::kOptionCodes codes
void fill_contact(int index, text::Code* out)
{
   monster::Record rec{};
   cc::record(g.list, static_cast<uint8_t>(index), rec);
   int n = 0;
   const int codes = monster::count(monster::Role::Nickname);
   for (; n < codes && n < menu::kOptionCodes - 1; ++n)
   {
      const auto code = static_cast<text::Code>(monster::get(rec, monster::Role::Nickname, n));
      if (code == text::kCodeEnd || code == 0)   // a fresh record's nickname is all 0: none
      {
         break;
      }
      out[n] = code;
   }
   const uint16_t species = species_of(rec);
   if (n == 0 && species < battle::kData.species_count)
   {
      const text::Code* name = battle::kData.species[species].name;
      for (; name[n] != text::kCodeEnd && n < menu::kOptionCodes - 1; ++n)
      {
         out[n] = name[n];
      }
   }
   out[n] = text::kCodeEnd;
}

/// A new creature joins a list.
/// @param list     contact list
/// @param species  its species
/// @param level    its level
/// @return whether it joined
bool meet(uint8_t list, int32_t species, int32_t level)
{
   if (cc::count(list) >= cc::capacity(list) || species < 0 || species >= battle::kData.species_count)
   {
      return false;   // nothing is drawn for a creature that has no room
   }
   monster::Record rec{};
   const auto at = static_cast<uint8_t>(clamp_to<int32_t>(level, 1, battle::kData.rules.level_max));
   return battle::make_monster(rec, static_cast<uint16_t>(species), at, rng::gameplay) &&
          cc::add(list, rec, boxes::party()) == cc::Result::Ok;
}

/// What a statement reads of one contact.
/// @param kind     Species, Calls or Role
/// @param list     contact list
/// @param contact  its place
/// @param role     Role: the record role
/// @return the value (0 without such a contact)
int32_t read(ContactOp kind, uint8_t list, uint8_t contact, monster::RoleId role)
{
   monster::Record rec{};
   if (!cc::record(list, contact, rec))
   {
      return 0;
   }
   if (kind == ContactOp::Calls)
   {
      return cc::info(list, contact)->calls;
   }
   if (kind == ContactOp::Species)
   {
      const uint16_t species = species_of(rec);
      return species != battle::kNone16 ? species : 0;
   }
   const uint32_t value = battle::record_value(rec, role);
   return static_cast<int32_t>(value < static_cast<uint32_t>(INT32_MAX) ? value : static_cast<uint32_t>(INT32_MAX));
}

/// A place as a statement's value.
/// @param contact  the place, or cc::kNone
/// @return it + 1 (0: none)
int32_t shown(uint8_t contact)
{
   return contact != cc::kNone ? contact + 1 : 0;
}

} // namespace

void pick_open(uint8_t list)
{
   g.list = list;
   g.open = cc::count(list) != 0;
   if (g.open)
   {
      menu::open(g.menu, cc::count(list), fill_contact);
   }
}

int16_t poll()
{
   if (!g.open)
   {
      return 0;
   }
   const int32_t a = menu::poll(g.menu);
   if (a == menu::kWaiting)
   {
      return kContactRunning;
   }
   g.open = false;
   port::close_message();
   return a == menu::kBack ? int16_t{0} : static_cast<int16_t>(a + 1);
}

int32_t query(ContactOp kind, uint8_t index, int32_t arg, int32_t more)
{
   monster::Party* party = boxes::party();
   const uint8_t place = place_of(arg);
   switch (kind)
   {
   case ContactOp::Count:
      return cc::count(index);
   case ContactOp::Add:
      return party != nullptr && cc::add_member(index, *party, place) == cc::Result::Ok ? 1 : 0;
   case ContactOp::Meet:
      return meet(index, arg, more) ? 1 : 0;
   case ContactOp::Drop:
      return cc::drop(index, place) == cc::Result::Ok ? 1 : 0;
   case ContactOp::Waiting:
      return shown(cc::arrived(index));
   case ContactOp::Take:
      return party != nullptr && cc::take(index, *party) == cc::Result::Ok ? 1 : 0;
   case ContactOp::Species:
   case ContactOp::Calls:
   case ContactOp::Role:
      return read(kind, index, place, static_cast<monster::RoleId>(more));
   case ContactOp::Status:
      return static_cast<int32_t>(cc::standing(index, place, party));
   case ContactOp::Odds:
      return cc::odds(index, place, party);
   case ContactOp::Fee:
      return cc::fee(index, place, party);
   case ContactOp::Ringing:
   case ContactOp::Answer:
   case ContactOp::Ignore:
   {
      // about the method named only: another method's call goes on ringing
      const cc::Ringing* ring = cc::ringing();
      if (ring == nullptr || ring->method != index)
      {
         return 0;
      }
      return kind == ContactOp::Ringing
                ? shown(ring->contact)
                : static_cast<int32_t>(cc::answer(kind == ContactOp::Answer, party, rng::gameplay));
   }
   case ContactOp::Pick:
   case ContactOp::Call:
   case ContactOp::NUM_CONTACT_OPS:
      break;
   }
   return 0;
}

int32_t call(uint8_t method, int32_t contact, int32_t money, int32_t& paid)
{
   return static_cast<int32_t>(
      cc::place_call(method, place_of(contact), money, boxes::party(), rng::gameplay, paid));
}

} // namespace capsule::script::contact
