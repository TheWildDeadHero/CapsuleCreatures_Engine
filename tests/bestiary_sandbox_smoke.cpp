/// @file
/// D-45: the bestiary sandbox's headless smoke test: its browser (apps/sandbox_bestiary/src/browser.cpp) over its own
/// bestiary and world (apps/sandbox_bestiary/data), as cmake/parts/bestiary.cmake compiles them, on the engine
/// library's headless HAL. Every entry of both dexes is visited (each has its parameters, its habitat is lit only on
/// listed areas, a hidden one on none), the dex switch keeps the entry, and the met count survives a save and a load.
#include "browser.h"

#include "capsule/bestiary/bestiary.h"
#include "capsule/hal/system.h"

#include "bestiary_ids.h"

#include <cstdint>
#include <cstdio>

namespace
{

namespace bs = capsule::bestiary;
namespace sb = sandbox_bestiary;
using namespace bestiary_ids;

int g_failures = 0;   ///< Failed checks.
int g_checks = 0;     ///< Checks run.

/// Records one check.
/// @param cond  condition that must hold
#define CHECK(cond)                                                                                                    \
   do                                                                                                                  \
   {                                                                                                                   \
      ++g_checks;                                                                                                      \
      if (!(cond))                                                                                                     \
      {                                                                                                                \
         ++g_failures;                                                                                                 \
         std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                                   \
      }                                                                                                                \
   }                                                                                                                   \
   while (false)

/// Walks every number of the shown dex (Down, round to where it started), checking each entry.
/// @param b  the browser
void walk_dex(sb::Browser& b)
{
   const uint16_t size = bs::dex_size(b.dex);
   const uint16_t from = b.number;
   CHECK(size > 0);
   for (uint16_t n = 1; n <= size; ++n)
   {
      const uint16_t e = sb::entry(b);
      CHECK(bs::valid(e) && bs::number_in(b.dex, e) == b.number);
      CHECK(bs::text(e, BESTIARY_PARAM_CATEGORY) != nullptr);
      CHECK(bs::choice(e, BESTIARY_PARAM_COLOR) <= BESTIARY_CHOICE_COLOR_WHITE);
      int lit = 0;
      for (uint16_t a = 0; a < NUM_BESTIARY_AREAS; ++a)
      {
         lit += sb::lit(b, a) ? 1 : 0;
      }
      CHECK(lit == bs::habitat(e).count);
      CHECK(!bs::habitat_hidden(e) || lit == 0);
      sb::act(b, sb::Action::Down);
   }
   CHECK(b.number == from);   // wrapped around
}

} // namespace

int main()
{
   capsule::hal::system::init();
   sb::Browser b;
   sb::start(b);
   walk_dex(b);
   // national number 1 is Sproutle, valley's number 2: switching keeps it
   sb::act(b, sb::Action::NextDex);
   CHECK(b.dex == BESTIARY_DEX_VALLEY && b.number == 2 && sb::entry(b) == BESTIARY_ENTRY_SPROUTLE);
   walk_dex(b);
   sb::act(b, sb::Action::PrevDex);
   CHECK(b.dex == BESTIARY_DEX_NATIONAL && sb::entry(b) == BESTIARY_ENTRY_SPROUTLE);
   CHECK(sb::lit(b, BESTIARY_AREA_MEADOW) && !sb::lit(b, BESTIARY_AREA_POND));
   sb::act(b, sb::Action::Up);   // wraps to the last number: Starmote, hidden
   CHECK(sb::entry(b) == BESTIARY_ENTRY_STARMOTE && bs::habitat_hidden(BESTIARY_ENTRY_STARMOTE));

   // the met count: bumped, saved, reset, loaded back
   sb::act(b, sb::Action::Bump);
   sb::act(b, sb::Action::Bump);
   sb::act(b, sb::Action::Bump);
   sb::act(b, sb::Action::Unbump);
   CHECK(bs::number(BESTIARY_ENTRY_STARMOTE, BESTIARY_PARAM_MET) == 2);
   sb::act(b, sb::Action::Save);
   CHECK(b.last == capsule::save::Status::Ok);
   sb::act(b, sb::Action::Reset);
   CHECK(bs::number(BESTIARY_ENTRY_STARMOTE, BESTIARY_PARAM_MET) == 0);
   sb::act(b, sb::Action::Load);
   CHECK(b.last == capsule::save::Status::Ok && b.notes.dropped_bestiary == 0);
   CHECK(bs::number(BESTIARY_ENTRY_STARMOTE, BESTIARY_PARAM_MET) == 2);
   CHECK(b.changes > 0);
   std::printf("bestiary sandbox smoke: %d checks, %d failures\n", g_checks, g_failures);
   return g_failures == 0 ? 0 : 1;
}
