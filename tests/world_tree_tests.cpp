/// @file
/// Worlds tree tests on the fixture tests/data/world_tree (tools/world_tree.py, capsule/map/world_tree.h): each map's
/// subregion, region and world, the shown map's levels, the rules the levels gave the maps (running, darkness, tags
/// joined and replaced, the map kind), the rule modules and their cap, the scoped fade rules before the world's own,
/// a map's own fade rule and flight menu scope (advanced configuration), the flight menu's scope, and level names;
/// the bestiary's habitat by level over hand-made tables (areas placed under the fixture's levels, a regional dex).
#include "capsule/bestiary/bestiary.h"
#include "capsule/map/map.h"
#include "capsule/map/world_tree.h"

#include "../src/hal/soft/soft_video.h"

#include "world_tree_world_ids.h"

#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace capsule::hal::system
{
/// Test build: report and abort.
/// @param expr  failed condition
/// @param file  file
/// @param line  line
[[noreturn]] void assert_failed(const char* expr, const char* file, int line)
{
   std::printf("ASSERT %s:%d: %s\n", file, line, expr);
   std::abort();
}
} // namespace capsule::hal::system

namespace
{

namespace bs = capsule::bestiary;

/// The bestiary's habitat records: entry 1 in areas 0 and 2, entry 2 in area 1.
constexpr bs::Record kRecords[] = {{0, 1, 0}, {2, 1, 0}, {1, 1, 0}};
/// Each entry's first record, and the end.
constexpr uint16_t kFirst[] = {0, 2, 3};
/// No hidden habitat.
constexpr uint8_t kHidden[] = {0};
/// The habitat.
constexpr bs::Habitat kHabitat = {kRecords, kFirst, kHidden, nullptr};
/// Two dexes of every entry.
constexpr bs::Dex kDexes[] = {{2, nullptr, nullptr}, {2, nullptr, nullptr}};
/// Two entries, three areas, two dexes, the habitat.
const bs::Data kData = {2, 3, 0, 2, 0, nullptr, kDexes, nullptr, nullptr, nullptr, nullptr, 0, &kHabitat, nullptr,
                        nullptr};
/// Area 0 in the fields, area 1 across the mainland's regions, area 2 on the reef.
constexpr bs::AreaPlace kAreas[] = {{world_ids::SUBREGION_FIELDS, world_ids::REGION_NORTH, world_ids::WORLD_MAINLAND},
                                    {bs::kNoLevel, bs::kNoLevel, world_ids::WORLD_MAINLAND},
                                    {world_ids::SUBREGION_REEF, world_ids::REGION_ISLES, world_ids::WORLD_ISLANDS}};
/// Dex 0 the whole bestiary, dex 1 the north region's.
constexpr bs::DexScope kScopes[] = {{bs::kNoLevel, bs::kNoLevel},
                                    {static_cast<uint8_t>(bs::Level::Region), world_ids::REGION_NORTH}};
/// The places.
constexpr bs::Places kPlaces = {kAreas, kScopes, 3, 2};

} // namespace

/// The test's bestiary.
/// @return kData
const capsule::bestiary::Data* capsule::bestiary::data()
{
   return &kData;
}

/// The test's places.
/// @return kPlaces
const capsule::bestiary::Places* capsule::bestiary::places_data()
{
   return &kPlaces;
}

namespace
{

using namespace capsule;
namespace wt = capsule::world_tree;

int g_checks = 0;     ///< Checks run.
int g_failures = 0;   ///< Checks failed.

/// Counts a check and reports a failure.
/// @param ok    the result
/// @param expr  its text
/// @param line  its line
void check(bool ok, const char* expr, int line)
{
   ++g_checks;
   if (!ok)
   {
      ++g_failures;
      std::printf("FAIL line %d: %s\n", line, expr);
   }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

/// The fixture's map tags, as bits of Map::tags (world map_tags order).
constexpr uint16_t kTagDark = 1u << 0;
constexpr uint16_t kTagWet = 1u << 1;
constexpr uint16_t kTagQuiet = 1u << 2;
/// The fixture's map kinds (Map::kind = map_kinds index + 1).
constexpr uint8_t kKindTown = 1;
constexpr uint8_t kKindOutside = 2;
constexpr uint8_t kKindCave = 3;
/// The darkness the south region gives its maps, and the reef's own.
constexpr uint8_t kSouthDarkness = 2;
constexpr uint8_t kReefDarkness = 1;

/// Each map's subregion, region and world; a map outside the world.
void levels()
{
   using namespace world_ids;
   CHECK(wt::data() != nullptr);
   CHECK(wt::subregion_of(MAP_VILLAGE) == SUBREGION_VILLAGE);
   CHECK(wt::subregion_of(MAP_LAKE) == SUBREGION_FIELDS);
   CHECK(wt::region_of(MAP_MEADOW) == REGION_NORTH);
   CHECK(wt::region_of(MAP_CAVERN) == REGION_SOUTH);
   CHECK(wt::world_of(MAP_CAVERN) == WORLD_MAINLAND);
   CHECK(wt::world_of(MAP_REEF) == WORLD_ISLANDS);
   CHECK(wt::level_of(MAP_ISLE, wt::Level::Region) == REGION_ISLES);
   CHECK(wt::in_level(MAP_LAKE, wt::Level::World, WORLD_MAINLAND));
   CHECK(!wt::in_level(MAP_LAKE, wt::Level::Region, REGION_SOUTH));
   CHECK(!wt::in_level(MAP_LAKE, wt::Level::Region, wt::kNone));
   const uint16_t past_the_maps = map::kWorld.map_count;
   CHECK(wt::subregion_of(past_the_maps) == wt::kNone);
   CHECK(wt::region_of(past_the_maps) == wt::kNone);
   CHECK(wt::world_of(past_the_maps) == wt::kNone);
   CHECK(wt::data()->world_count == NUM_WORLDS);
   CHECK(wt::data()->region_count == NUM_REGIONS);
   CHECK(wt::data()->subregion_count == NUM_SUBREGIONS);
}

/// The values the levels gave the maps' own data (resolved at build time).
void resolved_rules()
{
   using namespace world_ids;
   const map::Map* maps = map::kWorld.maps;
   CHECK((maps[MAP_VILLAGE].flags & map::kMapNoRun) != 0);    // the north region's can_run
   CHECK((maps[MAP_LAKE].flags & map::kMapNoRun) == 0);       // the lake's own wins
   CHECK(maps[MAP_CAVERN].darkness == kSouthDarkness);
   CHECK(maps[MAP_REEF].darkness == kReefDarkness);
   CHECK(maps[MAP_VILLAGE].tags == kTagQuiet);                   // the world's
   CHECK(maps[MAP_MEADOW].tags == (kTagQuiet | kTagWet));        // joined with the subregion's
   CHECK((maps[MAP_CAVERN].tags & kTagDark) == 0);               // the region replaced, the map replaced again
   CHECK(maps[MAP_CAVERN].tags == 0);
   CHECK(maps[MAP_ISLE].tags == 0);
   CHECK(maps[MAP_VILLAGE].kind == kKindTown);
   CHECK(maps[MAP_MEADOW].kind == kKindOutside);
   CHECK(maps[MAP_CAVERN].kind == kKindCave);
   CHECK((maps[MAP_ISLE].flags & map::kMapEscapePoint) != 0);    // the islands world's escape_point
   CHECK((maps[MAP_VILLAGE].flags & map::kMapEscapePoint) == 0);
}

/// The rule modules: world first, each once; a replace starts over; a map's own join last.
void rule_modules()
{
   using namespace world_ids;
   CHECK(wt::module_on_map(MAP_VILLAGE, RULE_MODULE_STANDARD));
   CHECK(wt::module_on_map(MAP_VILLAGE, RULE_MODULE_WEATHER));
   CHECK(!wt::module_on_map(MAP_VILLAGE, RULE_MODULE_FISHING));
   CHECK(wt::module_on_map(MAP_LAKE, RULE_MODULE_FISHING));
   CHECK(wt::module_on_map(MAP_CAVERN, RULE_MODULE_UNDERGROUND));
   CHECK(!wt::module_on_map(MAP_CAVERN, RULE_MODULE_STANDARD));
   CHECK(!wt::module_on_map(MAP_ISLE, RULE_MODULE_STANDARD));
   CHECK(!wt::module_on_map(MAP_VILLAGE, wt::kMaxRuleModules));
}

/// Scoped fade rules first, nearest level first, only for warps leaving the level's maps; then the world's.
void fades()
{
   using namespace world_ids;
   const map::FadeRule* r = wt::fade_rule(MAP_VILLAGE, kKindTown, kKindOutside);   // the mainland world's
   CHECK(r != nullptr && r->white_out && r->white_in);
   r = wt::fade_rule(MAP_CAVERN, kKindCave, kKindTown);   // the south region's
   CHECK(r != nullptr && r->white_out && !r->white_in);
   CHECK(wt::fade_rule(MAP_MEADOW, kKindOutside, kKindTown) == nullptr);   // the south's rule is not the north's
   CHECK(wt::fade_rule(MAP_ISLE, kKindTown, kKindOutside) == nullptr);     // nor the other world's
   CHECK(map::fade_rule(kKindOutside, kKindCave) != nullptr);              // the world's own still answer
}

/// A map's own fade rule (advanced configuration) comes before its levels'; only for warps leaving that map.
void map_fades()
{
   using namespace world_ids;
   CHECK(wt::data()->map_fade_count == 1);
   const map::FadeRule* r = wt::fade_rule(MAP_LAKE, kKindOutside, kKindTown);   // the lake's own
   CHECK(r != nullptr && r->white_out && r->white_in);
   CHECK(wt::fade_rule(MAP_MEADOW, kKindOutside, kKindTown) == nullptr);         // its neighbour has none
   r = wt::fade_rule(MAP_LAKE, kKindTown, kKindOutside);                         // its world's still follow
   CHECK(r != nullptr && r->white_out && r->white_in);
   CHECK(wt::fade_rule(MAP_LAKE, kKindOutside, kKindCave) == nullptr);
}

/// The flight menu's scope: the north region's maps list their region's points, the islands world's its world's,
/// the reef its subregion's, the south (no rule) every point.
void flight_menu()
{
   using namespace world_ids;
   CHECK(wt::flight_listed(MAP_VILLAGE, MAP_LAKE));
   CHECK(!wt::flight_listed(MAP_VILLAGE, MAP_CAVERN));
   CHECK(!wt::flight_listed(MAP_ISLE, MAP_VILLAGE));
   CHECK(wt::flight_listed(MAP_ISLE, MAP_REEF));
   CHECK(!wt::flight_listed(MAP_REEF, MAP_ISLE));
   CHECK(wt::flight_listed(MAP_REEF, MAP_REEF));
   CHECK(wt::flight_listed(MAP_CAVERN, MAP_ISLE));
   CHECK(wt::data()->map_flight_menus != nullptr);   // the lake gives its own scope (advanced configuration)
   CHECK(wt::flight_listed(MAP_LAKE, MAP_CAVERN));   // "all", over its region's "region"
   CHECK(wt::flight_listed(MAP_LAKE, MAP_ISLE));
   CHECK(!wt::flight_listed(MAP_MEADOW, MAP_CAVERN)); // its subregion neighbour keeps the region's scope
}

/// The rule module cap is one setting: the mask type has its width.
void rule_module_cap()
{
   static_assert(sizeof(wt::RuleModuleMask) * CHAR_BIT == wt::kRuleModuleBits, "the mask is the cap's width");
   static_assert(wt::kMaxRuleModules == wt::kRuleModuleBits, "the cap is the setting");
   CHECK(wt::data()->module_count <= wt::kMaxRuleModules);
}

/// The shown map's levels; none before a map is shown.
void shown()
{
   using namespace world_ids;
   CHECK(wt::current_subregion() == wt::kNone);
   CHECK(wt::current_world() == wt::kNone);
   map::enter(map::kWorld.maps[MAP_LAKE], 0, 0);
   CHECK(wt::current_subregion() == SUBREGION_FIELDS);
   CHECK(wt::current_region() == REGION_NORTH);
   CHECK(wt::current_world() == WORLD_MAINLAND);
   CHECK(wt::module_on(RULE_MODULE_FISHING));
   map::enter(map::kWorld.maps[MAP_REEF], 0, 0);
   CHECK(wt::current_subregion() == SUBREGION_REEF);
   CHECK(wt::current_world() == WORLD_ISLANDS);
   CHECK(!wt::module_on(RULE_MODULE_FISHING));
   map::leave();
}

/// Debug names (the fixture compiles with --debug-names).
void names()
{
   using namespace world_ids;
   CHECK(std::strcmp(wt::name_of(wt::Level::World, WORLD_ISLANDS), "islands") == 0);
   CHECK(std::strcmp(wt::name_of(wt::Level::Region, REGION_SOUTH), "south") == 0);
   CHECK(std::strcmp(wt::name_of(wt::Level::Subregion, SUBREGION_FIELDS), "fields") == 0);
   CHECK(std::strcmp(wt::name_of(wt::Level::Subregion, wt::kNone), "") == 0);
}

/// The habitat by level: an area under a subregion counts for its region and world; one across regions only for its
/// world; a regional dex's scope.
void habitat_by_level()
{
   using namespace world_ids;
   CHECK(bs::in_subregion(1, SUBREGION_FIELDS));
   CHECK(bs::in_region(1, REGION_NORTH));
   CHECK(bs::in_world(1, WORLD_MAINLAND));
   CHECK(bs::in_world(1, WORLD_ISLANDS));         // its reef area
   CHECK(!bs::in_region(1, REGION_SOUTH));
   CHECK(bs::in_world(2, WORLD_MAINLAND));        // the spanning area
   CHECK(!bs::in_region(2, REGION_NORTH));        // sits under no region
   CHECK(!bs::in_subregion(2, bs::kNoLevel));
   CHECK(!bs::in_world(3, WORLD_MAINLAND));       // no such entry
   CHECK(bs::area_in(2, bs::Level::Subregion, SUBREGION_REEF));
   CHECK(bs::area_place(3) == nullptr);
   CHECK(bs::dex_scope(0).level == bs::kNoLevel);
   CHECK(bs::dex_scope(1).level == static_cast<uint8_t>(bs::Level::Region) && bs::dex_scope(1).index == REGION_NORTH);
   CHECK(bs::dex_scope(2).level == bs::kNoLevel);
}

} // namespace

int main()
{
   hal::soft::reset();
   levels();
   resolved_rules();
   rule_modules();
   fades();
   map_fades();
   flight_menu();
   rule_module_cap();
   shown();
   names();
   habitat_by_level();
   std::printf("world_tree_tests: %d checks, %d failed\n", g_checks, g_failures);
   return g_failures == 0 ? 0 : 1;
}
