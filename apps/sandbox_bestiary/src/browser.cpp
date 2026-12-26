/// @file
/// The bestiary sandbox's browser (see browser.h).
#include "browser.h"

#include "capsule/bestiary/bestiary.h"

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

} // namespace

uint16_t entry(const Browser& b)
{
   return bs::entry_at(b.dex, b.number);
}

void start(Browser& b)
{
   b = Browser{};
   bs::clear();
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
   case Action::Bump:
      bs::add(entry(b), bestiary_ids::BESTIARY_PARAM_MET, 1);
      break;
   case Action::Unbump:
      bs::add(entry(b), bestiary_ids::BESTIARY_PARAM_MET, -1);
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

} // namespace sandbox_bestiary
