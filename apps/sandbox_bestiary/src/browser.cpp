/// @file
/// The bestiary sandbox's browser (see browser.h).
#include "browser.h"

#include "capsule/bestiary/bestiary.h"
#include "capsule/dex/dex.h"

#include "bestiary_ids.h"

namespace sandbox_bestiary
{

namespace
{

namespace bs = capsule::bestiary;
namespace save = capsule::save;

/// What the browser saves: only the engine sections that need no source (the bestiary's, the dex's, the script
/// bank's); the bag, party, boxes and nursery sources are none.
/// @return the sources
save::Sources sources()
{
   return save::Sources{nullptr, nullptr, nullptr, nullptr};
}

/// Moves to a dex, keeping the entry when that dex has it.
/// @param b    the browser
/// @param dex  the dex
void go_to_dex(Browser& b, uint8_t dex)
{
   const uint16_t e = entry(b);
   b.dex = dex;
   const uint16_t n = bs::number_in(dex, e);
   b.number = n != bs::kNoNumber ? n : 1;
}

/// Every dex mark clear (a new game's dex).
void clear_marks()
{
   for (uint32_t e = 1; e <= capsule::dex::entries(); ++e)
   {
      capsule::dex::mark(false, static_cast<uint16_t>(e), false);
      capsule::dex::mark(true, static_cast<uint16_t>(e), false);
   }
}

} // namespace

uint16_t entry(const Browser& b)
{
   return bs::entry_at(b.dex, b.number);
}

void start(Browser& b)
{
   b = Browser{};
   bs::clear();
   clear_marks();
}

void act(Browser& b, Action a)
{
   const uint16_t size = bs::dex_size(b.dex);
   const uint8_t dexes = bs::dex_count();
   if (size == 0 || dexes == 0)
   {
      return;   // no bestiary: nothing to browse
   }
   switch (a)
   {
   case Action::Up:
      b.number = b.number > 1 ? static_cast<uint16_t>(b.number - 1) : size;   // wraps to the last number
      break;
   case Action::Down:
      b.number = b.number < size ? static_cast<uint16_t>(b.number + 1) : 1;
      break;
   case Action::PrevDex:
      go_to_dex(b, static_cast<uint8_t>((b.dex + dexes - 1) % dexes));
      break;
   case Action::NextDex:
      go_to_dex(b, static_cast<uint8_t>((b.dex + 1) % dexes));
      break;
   case Action::Sighting:
      bs::raise_entry(entry(b), bs::TaskEvent::Seen);   // the entry itself (its species' first entry may be another)
      break;
   case Action::Defeat:
      bs::raise_entry(entry(b), bs::TaskEvent::Defeated);
      break;
   case Action::Save:
      b.last = save::write(sources());
      break;
   case Action::Load:
      b.notes = save::Notes{};
      b.last = save::load(sources(), &b.notes);
      break;
   case Action::Reset:
      bs::clear();
      clear_marks();
      break;
   case Action::Seen:
      capsule::dex::mark(false, entry(b), !capsule::dex::seen(entry(b)));
      break;
   case Action::Caught:
      capsule::dex::mark(true, entry(b), !capsule::dex::caught(entry(b)));
      break;
   case Action::NUM_ACTIONS:
      return;
   }
   ++b.changes;
}

bool lit(const Browser& b, uint16_t area)
{
   return bs::in_area(entry(b), area);
}

bool lives_in(const Browser& b, capsule::bestiary::Level level, uint8_t index)   // the header's spelling (Doxygen)
{
   return bs::in_level(entry(b), level, index);
}

uint8_t tier(const Browser& b, uint16_t area)
{
   return bs::tier(entry(b), area, bs::kAnyMethod);
}

bool shown(const Browser& b, uint8_t subject)
{
   return bs::shown(entry(b), subject);
}

uint32_t research_points(const Browser& b)
{
   return bs::research_points(entry(b));
}

uint8_t research_level(const Browser& b)
{
   return bs::research_level(entry(b));
}

} // namespace sandbox_bestiary
