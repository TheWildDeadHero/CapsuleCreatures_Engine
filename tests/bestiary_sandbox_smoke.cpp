/// @file
/// D-45: the bestiary sandbox's headless smoke test: its browser (apps/sandbox_bestiary/src/browser.cpp) over its own
/// bestiary and world (apps/sandbox_bestiary/data), as cmake/parts/bestiary.cmake compiles them, on the engine
/// library's headless HAL. Every entry of both dexes is visited (each has its parameters, its habitat is lit only on
/// listed areas, a hidden one on none), the dex switch keeps the entry, the met count survives a save and a load, and
/// the held items are the Starter species' unowned_items. D-51: every lit area has a tier (or none for an added
/// area), and the reveal rules follow the seen and caught marks (this test's own dex: capsule_game() would give the
/// sandbox one) and the met count. D-52: sightings and defeats raise the research counters; their points and levels,
/// and the color shown at research level 1.
#include "browser.h"

#include "capsule/bestiary/bestiary.h"
#include "capsule/dex/dex.h"
#include "capsule/hal/system.h"
#include "capsule/script/port.h"

#include "bestiary_ids.h"

#include <cstdint>
#include <cstdio>

namespace
{

namespace bs = capsule::bestiary;
namespace sb = sandbox_bestiary;
using namespace bestiary_ids;

/// D-51: the test dex's sets (the sandbox's eight entries: one byte each).
uint8_t g_seen[capsule::dex::set_bytes(NUM_BESTIARY_ENTRIES)] = {};
uint8_t g_caught[capsule::dex::set_bytes(NUM_BESTIARY_ENTRIES)] = {};   ///< Likewise.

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
      for (uint16_t a = 0; a < NUM_BESTIARY_AREAS; ++a)   // D-51: a tier where it appears by a method
      {
         const bs::Record* r = bs::record_in(e, a);
         const bool tiered = r != nullptr && r->methods != 0;
         CHECK(tiered == (sb::tier(b, a) < NUM_BESTIARY_TIERS));
      }
      sb::act(b, sb::Action::Down);
   }
   CHECK(b.number == from);   // wrapped around
}

/// D-51: the reveal over the marks and the met count (parameters and the habitat and held items functions), on the
/// cursor's entry (no marks, met 0 at the start).
/// @param b  the browser
void check_reveal(sb::Browser& b)
{
   CHECK(!sb::shown(b, BESTIARY_PARAM_CATEGORY) && !sb::shown(b, BESTIARY_FUNCTION_HABITAT));
   CHECK(sb::shown(b, BESTIARY_PARAM_MET));   // no rule names it
   sb::act(b, sb::Action::Seen);
   CHECK(sb::shown(b, BESTIARY_PARAM_CATEGORY) && sb::shown(b, BESTIARY_FUNCTION_HABITAT));
   CHECK(!sb::shown(b, BESTIARY_PARAM_HEIGHT) && !sb::shown(b, BESTIARY_FUNCTION_HELD));
   sb::act(b, sb::Action::Caught);
   CHECK(sb::shown(b, BESTIARY_PARAM_HEIGHT) && sb::shown(b, BESTIARY_PARAM_HOME));
   CHECK(sb::shown(b, BESTIARY_FUNCTION_HELD));   // the held items function, named by the caught rule
   CHECK(!sb::shown(b, BESTIARY_PARAM_SIZES));   // caught, met fewer than twice
   CHECK(!sb::shown(b, BESTIARY_PARAM_COLOR) && sb::research_level(b) == 0);   // D-52: research level 1
   sb::act(b, sb::Action::Sighting);
   CHECK(sb::research_points(b) == 10 && sb::research_level(b) == 0);
   sb::act(b, sb::Action::Sighting);
   CHECK(sb::shown(b, BESTIARY_PARAM_SIZES));
   CHECK(sb::research_points(b) == 20 && sb::research_level(b) == 1 && sb::shown(b, BESTIARY_PARAM_COLOR));
   sb::act(b, sb::Action::Seen);   // the seen mark off: caught still counts as seen
   CHECK(sb::shown(b, BESTIARY_PARAM_CATEGORY));
   sb::act(b, sb::Action::Reset);  // a new game: no marks, met 0
   CHECK(!sb::shown(b, BESTIARY_PARAM_CATEGORY) && !sb::shown(b, BESTIARY_PARAM_SIZES));
   CHECK(sb::research_points(b) == 0 && !sb::shown(b, BESTIARY_PARAM_COLOR));
}

} // namespace

/// D-51: the test dex (the engine's default answers none).
/// @return it
const capsule::dex::Data* capsule::dex::data()
{
   static const capsule::dex::Data kDex = {NUM_BESTIARY_ENTRIES, g_seen, g_caught};
   return &kDex;
}

int main()
{
   capsule::hal::system::init();
   sb::Browser b;
   sb::start(b);
   walk_dex(b);
   check_reveal(b);
   CHECK(sb::tier(b, BESTIARY_AREA_MEADOW) == BESTIARY_TIER_HABITAT_COMMON);   // Sproutle
   // national number 1 is Sproutle, valley's number 2: switching keeps it
   sb::act(b, sb::Action::NextDex);
   CHECK(b.dex == BESTIARY_DEX_VALLEY && b.number == 2 && sb::entry(b) == BESTIARY_ENTRY_SPROUTLE);
   walk_dex(b);
   sb::act(b, sb::Action::PrevDex);
   CHECK(b.dex == BESTIARY_DEX_NATIONAL && sb::entry(b) == BESTIARY_ENTRY_SPROUTLE);
   CHECK(sb::lit(b, BESTIARY_AREA_MEADOW) && !sb::lit(b, BESTIARY_AREA_POND));
   sb::act(b, sb::Action::Up);   // wraps to the last number: Starmote, hidden
   CHECK(sb::entry(b) == BESTIARY_ENTRY_STARMOTE && bs::habitat_hidden(BESTIARY_ENTRY_STARMOTE));
   CHECK(bs::tier(BESTIARY_ENTRY_VOLTMINK, BESTIARY_AREA_MEADOW, bs::kAnyMethod) == BESTIARY_TIER_HABITAT_RARE);
   CHECK(bs::tier(BESTIARY_ENTRY_DUSKOWL, BESTIARY_AREA_CAVE, bs::kAnyMethod) == BESTIARY_TIER_HABITAT_UNCOMMON);

   // the habitat by the world's worlds tree (data/world.json: the valley's lowlands, region 0, and highlands, 1)
   constexpr uint8_t kLowlands = 0;
   constexpr uint8_t kHighlands = 1;
   constexpr uint8_t kValley = 0;
   CHECK(bs::in_region(BESTIARY_ENTRY_DUSKOWL, kHighlands) && bs::in_world(BESTIARY_ENTRY_DUSKOWL, kValley));
   CHECK(bs::area_place(BESTIARY_AREA_MEADOW)->subregion == bs::kNoLevel);   // across the two meadows
   CHECK(bs::area_place(BESTIARY_AREA_MEADOW)->region == kLowlands);
   CHECK(bs::area_place(BESTIARY_AREA_RIDGE)->world == bs::kNoLevel);       // no maps
   CHECK(bs::in_region(BESTIARY_ENTRY_SPROUTLE, kLowlands) && !bs::in_region(BESTIARY_ENTRY_SPROUTLE, kHighlands));
   CHECK(bs::dex_scope(BESTIARY_DEX_VALLEY).level == bs::kNoLevel);   // no dex is scoped
   CHECK(sb::lives_in(b, bs::Level::World, kValley) == !bs::habitat_hidden(sb::entry(b)));

   // D-52: the research counters raised by the events (sightings and defeats), saved, reset, loaded back
   sb::act(b, sb::Action::Sighting);
   sb::act(b, sb::Action::Sighting);
   sb::act(b, sb::Action::Defeat);
   CHECK(bs::number(BESTIARY_ENTRY_STARMOTE, BESTIARY_PARAM_MET) == 2);
   CHECK(bs::number(BESTIARY_ENTRY_STARMOTE, BESTIARY_PARAM_DEFEATED) == 1);
   constexpr uint32_t kStarmotePoints = 10 + 10 + 10;   // sightings at 1 and 2, defeats at 1
   CHECK(sb::research_points(b) == kStarmotePoints && sb::research_level(b) == 1);
   sb::act(b, sb::Action::Defeat);
   sb::act(b, sb::Action::Defeat);   // defeats at 3: 20 more, level 2
   CHECK(sb::research_points(b) == kStarmotePoints + 20 && sb::research_level(b) == 2);
   sb::act(b, sb::Action::Save);
   CHECK(b.last == capsule::save::Status::Ok);
   sb::act(b, sb::Action::Reset);
   CHECK(bs::number(BESTIARY_ENTRY_STARMOTE, BESTIARY_PARAM_MET) == 0);
   sb::act(b, sb::Action::Load);
   CHECK(b.last == capsule::save::Status::Ok && b.notes.dropped_bestiary == 0);
   CHECK(bs::number(BESTIARY_ENTRY_STARMOTE, BESTIARY_PARAM_MET) == 2);
   CHECK(bs::number(BESTIARY_ENTRY_STARMOTE, BESTIARY_PARAM_DEFEATED) == 3 && sb::research_level(b) == 2);
   CHECK(b.changes > 0);
   // the battle's way in: a sighting of Duskowl's species raises its first entry's met count
   CHECK(bs::raise_event(bs::TaskEvent::Seen, bs::species(BESTIARY_ENTRY_DUSKOWL)) == 1);
   CHECK(bs::number(BESTIARY_ENTRY_DUSKOWL, BESTIARY_PARAM_MET) == 1);
   CHECK(capsule::script::dex::research_points(BESTIARY_ENTRY_DUSKOWL) == 10);

   // the held items: Tidepup's two (the Starter's unowned_items, 50% and 5% of a draw of 100), Glimmet's one, none for
   // an entry whose species lists none
   CHECK(bs::held_items(BESTIARY_ENTRY_TIDEPUP).count == 2);
   CHECK(bs::held_chance(BESTIARY_ENTRY_TIDEPUP, 0) == bs::kChanceScale / 2);
   constexpr uint32_t kPercent = 100;     // held_chance() in whole percents
   constexpr uint32_t kRarePercent = 5;   // Tidepup's second item
   CHECK(bs::held_chance(BESTIARY_ENTRY_TIDEPUP, 1, kPercent) == kRarePercent);
   CHECK(bs::held_item(BESTIARY_ENTRY_GLIMMET, 0) != 0);
   CHECK(bs::held_chance(BESTIARY_ENTRY_GLIMMET, 0) == bs::kChanceScale);
   CHECK(bs::held_items(BESTIARY_ENTRY_SPROUTLE).count == 0 && bs::held_item(BESTIARY_ENTRY_SPROUTLE, 0) == 0);
   // the Dex statement's port (`dex held item`, `dex held chance`)
   CHECK(capsule::script::dex::held_item(BESTIARY_ENTRY_TIDEPUP, 1) == bs::held_item(BESTIARY_ENTRY_TIDEPUP, 1));
   CHECK(capsule::script::dex::held_chance(BESTIARY_ENTRY_TIDEPUP, 0) == static_cast<int32_t>(bs::kChanceScale / 2));
   CHECK(capsule::script::dex::held_item(BESTIARY_ENTRY_TIDEPUP, 2) == 0);
   CHECK(capsule::script::dex::held_item(-1, 0) == 0);
   std::printf("bestiary sandbox smoke: %d checks, %d failures\n", g_checks, g_failures);
   return g_failures == 0 ? 0 : 1;
}
