/// @file
/// D-45: the bestiary (capsule/bestiary/bestiary.h) over its fixture (tests/data/bestiary/bestiary.json, compiled
/// with the fixture world by cmake/parts/bestiary.cmake), on the engine library's headless HAL:
///   - the entries and their species (one species in two entries), every parameter kind's reads (number, signed
///     number, text, choice, flags, species, area, a list), reads out of range;
///   - the dexes: their sizes, an entry's number in each (0 when absent) and the entry at a number;
///   - the habitat's records (methods and conditions per area), the overrides (an added area, a removed one, a hidden
///     habitat), in_area();
///   - the save parameters: set within the range, add(), clear() to their defaults, a save and load round trip, and
///     older images (tests/test_bestiary_compiler.py writes them): more entries and a removed parameter (dropped,
///     noted), a wider value past the range (kept within it), fewer entries (the rest at their defaults), a width no
///     build writes (refused);
///   - the Dex statement's port defaults (src/script/script_dex.cpp): `dex param`, `dex area`, `dex number`, and
///     `dex held item` / `dex held chance` without a held_items function;
///   - D-51: the habitat's spawn-rarity tiers (per method, the most common of a record, none for an added area) and
///     the reveal rules over the dex's seen and caught sets (this test's own dex, switched on for those checks only:
///     the save checks run without one) and a save counter; `dex tier` and `dex shown`;
///   - D-52: the research function (tasks, steps, points, levels; raising by events, the move filter, the tasks'
///     entries, the counter's range), a research level in a reveal rule, the engine library's battle port
///     (src/battle/research_dex.cpp) and the Dex statement's `dex raise` and `dex research points|level`.
#include "capsule/battle/battle.h"
#include "capsule/bestiary/bestiary.h"
#include "capsule/dex/dex.h"
#include "capsule/hal/save.h"
#include "capsule/hal/system.h"
#include "capsule/save/save.h"
#include "capsule/script/port.h"

#include "bestiary_ids.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

namespace
{

namespace bs = capsule::bestiary;
namespace save = capsule::save;
using namespace bestiary_ids;

/// D-51: the test dex's sets (the fixture's 7 entries: one byte each).
uint8_t g_seen[capsule::dex::set_bytes(NUM_BESTIARY_ENTRIES)] = {};
uint8_t g_caught[capsule::dex::set_bytes(NUM_BESTIARY_ENTRIES)] = {};   ///< Likewise.
bool g_dex_on = false;   ///< D-51: dex::data() answers the test dex (else none: the save checks' images hold no dex).

int g_failures = 0;   ///< Failed checks.
int g_checks = 0;     ///< Checks run.
const char* g_folder = ".";   ///< The fixture's folder (the older images).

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

constexpr uint16_t kMethodWalk = 1u << 0;   ///< The fixture world's methods: walk ...
constexpr uint16_t kMethodSwim = 1u << 1;   ///< ... swim ...
constexpr uint16_t kMethodLure = 1u << 2;   ///< ... and the lure (a script method).
constexpr uint32_t kNight = 1u << 0;        ///< Its conditions: night ...
constexpr uint32_t kRain = 1u << 1;         ///< ... and rain.

/// Whether a text's codes are an ASCII string (the default code page).
/// @param codes  the codes (ending with the end code)
/// @param s      the string
/// @return true when they match
bool text_is(const capsule::text::Code* codes, const char* s)
{
   if (codes == nullptr)
   {
      return false;
   }
   size_t i = 0;
   for (; s[i] != '\0'; ++i)
   {
      if (codes[i] != static_cast<uint8_t>(s[i]))
      {
         return false;
      }
   }
   return codes[i] == capsule::text::kCodeEnd;
}

/// No sources but the engine's own sections (the bestiary's is one: it needs none).
/// @return the sources
save::Sources none()
{
   return save::Sources{nullptr, nullptr, nullptr, nullptr};
}

/// Puts an older image on the RAM medium (the whole medium erased first).
/// @param name  its file in the fixture folder
/// @return true when it was read and written
bool put_image(const char* name)
{
   char path[512];
   std::snprintf(path, sizeof(path), "%s/%s", g_folder, name);
   std::FILE* f = std::fopen(path, "rb");
   CHECK(f != nullptr);
   if (f == nullptr)
   {
      return false;
   }
   static uint8_t data[4096];
   const size_t n = std::fread(data, 1, sizeof(data), f);
   std::fclose(f);
   namespace medium = capsule::hal::save;
   const bool ok = medium::begin(true) && medium::erase(0, medium::capacity()) &&
                   medium::program(0, data, static_cast<uint32_t>(n)) && medium::commit();
   medium::end();
   return ok;
}

void test_entries()
{
   CHECK(bs::data() != nullptr);
   CHECK(bs::entries() == NUM_BESTIARY_ENTRIES);
   CHECK(bs::valid(BESTIARY_ENTRY_CLODBUN) && !bs::valid(0) && !bs::valid(NUM_BESTIARY_ENTRIES + 1));
   CHECK(bs::species(BESTIARY_ENTRY_SPROUTLE) == bs::species(BESTIARY_ENTRY_SPROUTLE_BLOOM));
   CHECK(bs::species(BESTIARY_ENTRY_SPROUTLE) != bs::species(BESTIARY_ENTRY_DUSKOWL));
   CHECK(bs::species(0) == bs::kNoValue);
   CHECK(bs::entry_of(bs::species(BESTIARY_ENTRY_SPROUTLE_BLOOM)) == BESTIARY_ENTRY_SPROUTLE);   // the first one
   CHECK(bs::entry_of(bs::kNoValue) == bs::kNoEntry);
   CHECK(bs::data()->names != nullptr);   // compiled with --debug-names
}

void test_reads()
{
   CHECK(text_is(bs::text(BESTIARY_ENTRY_SPROUTLE, BESTIARY_PARAM_CATEGORY), "Seed"));
   CHECK(text_is(bs::text(BESTIARY_ENTRY_TIDEPUP, BESTIARY_PARAM_CATEGORY), "Seed"));   // stored once
   CHECK(bs::text(BESTIARY_ENTRY_SPROUTLE, BESTIARY_PARAM_CATEGORY) ==
         bs::text(BESTIARY_ENTRY_TIDEPUP, BESTIARY_PARAM_CATEGORY));
   CHECK(text_is(bs::text(BESTIARY_ENTRY_VOLTMINK, BESTIARY_PARAM_CATEGORY), ""));   // the default
   CHECK(bs::text(BESTIARY_ENTRY_SPROUTLE, BESTIARY_PARAM_HEIGHT) == nullptr);       // not a text
   CHECK(bs::text(0, BESTIARY_PARAM_CATEGORY) == nullptr);
   CHECK(bs::number(BESTIARY_ENTRY_DUSKOWL, BESTIARY_PARAM_HEIGHT) == 12);
   CHECK(bs::number(BESTIARY_ENTRY_SPROUTLE, BESTIARY_PARAM_WEIGHT) == 40);
   CHECK(bs::number(BESTIARY_ENTRY_DUSKOWL, BESTIARY_PARAM_WEIGHT) == 10);   // the declared default
   CHECK(bs::choice(BESTIARY_ENTRY_TIDEPUP, BESTIARY_PARAM_COLOR) == BESTIARY_CHOICE_COLOR_BLUE);
   CHECK(bs::choice(BESTIARY_ENTRY_GLIMMET, BESTIARY_PARAM_COLOR) == BESTIARY_CHOICE_COLOR_GREEN);   // the first
   CHECK(bs::flag(BESTIARY_ENTRY_DUSKOWL, BESTIARY_PARAM_MARKS, BESTIARY_FLAG_MARKS_GLOWS));
   CHECK(!bs::flag(BESTIARY_ENTRY_SPROUTLE, BESTIARY_PARAM_MARKS, BESTIARY_FLAG_MARKS_GLOWS));
   CHECK(bs::flags(BESTIARY_ENTRY_DUSKOWL, BESTIARY_PARAM_MARKS) == 0x3u);
   CHECK(bs::number(BESTIARY_ENTRY_SPROUTLE, BESTIARY_PARAM_RIVAL) == bs::species(BESTIARY_ENTRY_DUSKOWL));
   CHECK(bs::number(BESTIARY_ENTRY_DUSKOWL, BESTIARY_PARAM_RIVAL) == bs::kNoValue);
   CHECK(bs::number(BESTIARY_ENTRY_TIDEPUP, BESTIARY_PARAM_HOME) == BESTIARY_AREA_POND);
   CHECK(bs::list_count(BESTIARY_ENTRY_SPROUTLE, BESTIARY_PARAM_SIZES) == 3);
   CHECK(bs::list_item(BESTIARY_ENTRY_SPROUTLE, BESTIARY_PARAM_SIZES, 2) == 7);
   CHECK(bs::list_item(BESTIARY_ENTRY_SPROUTLE, BESTIARY_PARAM_SIZES, 3) == 0);   // past its items
   CHECK(bs::list_count(BESTIARY_ENTRY_DUSKOWL, BESTIARY_PARAM_SIZES) == 1);
   CHECK(bs::list_item(BESTIARY_ENTRY_DUSKOWL, BESTIARY_PARAM_SIZES, 0) == 9);
   CHECK(bs::list_count(BESTIARY_ENTRY_GLIMMET, BESTIARY_PARAM_SIZES) == 0);
   CHECK(bs::list_count(BESTIARY_ENTRY_SPROUTLE, BESTIARY_PARAM_HEIGHT) == 0);   // not a list
   CHECK(bs::number(BESTIARY_ENTRY_SPROUTLE, BESTIARY_PARAM_SIZES) == 0);        // a list has no scalar
   CHECK(bs::number(BESTIARY_ENTRY_SPROUTLE, NUM_BESTIARY_PARAMS) == 0);          // no such parameter
   CHECK(bs::param(NUM_BESTIARY_PARAMS) == nullptr);
   CHECK(bs::param(BESTIARY_PARAM_TEMPER)->storage == bs::Storage::Save);
}

void test_dexes()
{
   CHECK(bs::dex_count() == NUM_BESTIARY_DEXES);
   CHECK(bs::dex_size(BESTIARY_DEX_NATIONAL) == NUM_BESTIARY_ENTRIES);
   CHECK(bs::dex_size(BESTIARY_DEX_VALLEY) == 3);
   CHECK(bs::dex_size(NUM_BESTIARY_DEXES) == 0);
   CHECK(bs::number_in(BESTIARY_DEX_NATIONAL, BESTIARY_ENTRY_TIDEPUP) == BESTIARY_ENTRY_TIDEPUP);
   CHECK(bs::number_in(BESTIARY_DEX_VALLEY, BESTIARY_ENTRY_DUSKOWL) == 1);
   CHECK(bs::number_in(BESTIARY_DEX_VALLEY, BESTIARY_ENTRY_SPROUTLE) == 2);
   CHECK(bs::number_in(BESTIARY_DEX_VALLEY, BESTIARY_ENTRY_GLIMMET) == bs::kNoNumber);
   CHECK(bs::entry_at(BESTIARY_DEX_VALLEY, 3) == BESTIARY_ENTRY_TIDEPUP);
   CHECK(bs::entry_at(BESTIARY_DEX_VALLEY, 4) == bs::kNoEntry);
   CHECK(bs::entry_at(BESTIARY_DEX_VALLEY, 0) == bs::kNoEntry);
   CHECK(bs::entry_at(BESTIARY_DEX_NATIONAL, NUM_BESTIARY_ENTRIES) == BESTIARY_ENTRY_CLODBUN);
   for (uint16_t n = 1; n <= bs::dex_size(BESTIARY_DEX_VALLEY); ++n)
   {
      CHECK(bs::number_in(BESTIARY_DEX_VALLEY, bs::entry_at(BESTIARY_DEX_VALLEY, n)) == n);
   }
}

void test_habitat()
{
   const bs::Span s = bs::habitat(BESTIARY_ENTRY_TIDEPUP);
   CHECK(s.count == 1 && s.records[0].area == BESTIARY_AREA_POND);
   CHECK(s.records[0].methods == (kMethodSwim | kMethodLure) && s.records[0].conditions == 0);
   const bs::Record* dusk = bs::record_in(BESTIARY_ENTRY_DUSKOWL, BESTIARY_AREA_MEADOW);
   CHECK(dusk != nullptr && dusk->methods == kMethodWalk && dusk->conditions == kNight);
   const bs::Record* volt = bs::record_in(BESTIARY_ENTRY_VOLTMINK, BESTIARY_AREA_MEADOW);
   CHECK(volt != nullptr && volt->conditions == kRain);
   CHECK(!bs::in_area(BESTIARY_ENTRY_VOLTMINK, BESTIARY_AREA_POND));   // removed by its override
   CHECK(bs::in_area(BESTIARY_ENTRY_GLIMMET, BESTIARY_AREA_HEIGHTS));  // added
   CHECK(bs::record_in(BESTIARY_ENTRY_GLIMMET, BESTIARY_AREA_HEIGHTS)->methods == 0);
   CHECK(bs::habitat(BESTIARY_ENTRY_CLODBUN).count == 0 && bs::habitat_hidden(BESTIARY_ENTRY_CLODBUN));
   CHECK(!bs::habitat_hidden(BESTIARY_ENTRY_GLIMMET));
   CHECK(bs::habitat(0).count == 0 && bs::habitat(0).records == nullptr);
   CHECK(bs::in_area(BESTIARY_ENTRY_SPROUTLE_BLOOM, BESTIARY_AREA_MEADOW));   // the same species' tables
   CHECK(bs::habitat(BESTIARY_ENTRY_DUSKOWL).count == 2 && bs::in_area(BESTIARY_ENTRY_DUSKOWL, BESTIARY_AREA_CAVE));
}

void test_save_parameters()
{
   bs::clear();
   CHECK(bs::number(BESTIARY_ENTRY_SPROUTLE, BESTIARY_PARAM_DEFEATED) == 0);
   CHECK(bs::number(BESTIARY_ENTRY_SPROUTLE, BESTIARY_PARAM_TEMPER) == -1);   // its default
   CHECK(bs::set(BESTIARY_ENTRY_SPROUTLE, BESTIARY_PARAM_DEFEATED, 300));
   CHECK(bs::number(BESTIARY_ENTRY_SPROUTLE, BESTIARY_PARAM_DEFEATED) == 300);
   CHECK(bs::add(BESTIARY_ENTRY_SPROUTLE, BESTIARY_PARAM_DEFEATED, 65535) == 65535);   // kept within the range
   CHECK(bs::add(BESTIARY_ENTRY_DUSKOWL, BESTIARY_PARAM_TEMPER, -100) == -8);
   CHECK(bs::set(BESTIARY_ENTRY_TIDEPUP, BESTIARY_PARAM_TEMPER, 6));
   CHECK(!bs::set(BESTIARY_ENTRY_SPROUTLE, BESTIARY_PARAM_HEIGHT, 1));   // a ROM parameter
   CHECK(!bs::set(0, BESTIARY_PARAM_DEFEATED, 1));
   CHECK(bs::number(BESTIARY_ENTRY_SPROUTLE, BESTIARY_PARAM_HEIGHT) == 7);
   CHECK(bs::number(BESTIARY_ENTRY_CLODBUN, BESTIARY_PARAM_DEFEATED) == 0);   // the other entries untouched
   // the section's size: head, four parameters (D-52: the research's two 1-byte counters), 7 entries of
   // 2 + 1 + 1 + 1 bytes
   constexpr uint32_t kSaveParams = 4;
   constexpr uint32_t kEntryBytes = 5;
   CHECK(save::section_size(save::Section::Bestiary) ==
         save::kBestiaryHeadBytes + kSaveParams * save::kBestiaryParamBytes + NUM_BESTIARY_ENTRIES * kEntryBytes);

   // a round trip
   CHECK(save::write(none()) == save::Status::Ok);
   bs::clear();
   CHECK(bs::number(BESTIARY_ENTRY_SPROUTLE, BESTIARY_PARAM_DEFEATED) == 0);
   save::Notes notes{};
   CHECK(save::read(none(), &notes) == save::Status::Ok);
   CHECK(bs::number(BESTIARY_ENTRY_SPROUTLE, BESTIARY_PARAM_DEFEATED) == 65535);
   CHECK(bs::number(BESTIARY_ENTRY_DUSKOWL, BESTIARY_PARAM_TEMPER) == -8);
   CHECK(bs::number(BESTIARY_ENTRY_TIDEPUP, BESTIARY_PARAM_TEMPER) == 6);
   CHECK(bs::number(BESTIARY_ENTRY_CLODBUN, BESTIARY_PARAM_TEMPER) == -1);
   CHECK(notes.dropped_bestiary == 0);
}

void test_older_images()
{
   // more entries, a wider defeated (one value past the range), a removed parameter
   save::Notes notes{};
   CHECK(put_image("more_entries.bin"));
   CHECK(save::read(none(), &notes) == save::Status::Ok);
   CHECK(bs::number(BESTIARY_ENTRY_SPROUTLE, BESTIARY_PARAM_DEFEATED) == 5);
   CHECK(bs::number(BESTIARY_ENTRY_TIDEPUP, BESTIARY_PARAM_DEFEATED) == 65535);   // 70000 kept within the range
   CHECK(bs::number(BESTIARY_ENTRY_DUSKOWL, BESTIARY_PARAM_TEMPER) == -5);
   CHECK(bs::number(BESTIARY_ENTRY_TIDEPUP, BESTIARY_PARAM_TEMPER) == 7);
   CHECK(bs::number(BESTIARY_ENTRY_SPROUTLE, BESTIARY_PARAM_TEMPER) == 0);   // the image's 0, not the default
   CHECK(notes.dropped_bestiary == 2);   // entry 8's defeated and the removed parameter's value

   // fewer entries and no temper: the rest at their defaults
   notes = save::Notes{};
   CHECK(put_image("fewer_entries.bin"));
   CHECK(save::read(none(), &notes) == save::Status::Ok);
   CHECK(bs::number(BESTIARY_ENTRY_TIDEPUP, BESTIARY_PARAM_DEFEATED) == 3);
   CHECK(bs::number(BESTIARY_ENTRY_VOLTMINK, BESTIARY_PARAM_DEFEATED) == 0);
   CHECK(bs::number(BESTIARY_ENTRY_DUSKOWL, BESTIARY_PARAM_TEMPER) == -1);
   CHECK(notes.dropped_bestiary == 0);

   // a width no build writes: refused, nothing changes
   bs::set(BESTIARY_ENTRY_SPROUTLE, BESTIARY_PARAM_DEFEATED, 42);
   CHECK(put_image("bad_width.bin"));
   CHECK(save::read(none()) == save::Status::OtherShape);
   CHECK(bs::number(BESTIARY_ENTRY_SPROUTLE, BESTIARY_PARAM_DEFEATED) == 42);
}

void test_script_port()
{
   namespace port = capsule::script::dex;
   CHECK(port::param(BESTIARY_ENTRY_DUSKOWL, BESTIARY_PARAM_HEIGHT) == 12);
   CHECK(port::param(BESTIARY_ENTRY_TIDEPUP, BESTIARY_PARAM_COLOR) == BESTIARY_CHOICE_COLOR_BLUE);
   CHECK(port::param(-1, BESTIARY_PARAM_HEIGHT) == 0 && port::param(1, 300) == 0);
   CHECK(port::in_area(BESTIARY_ENTRY_TIDEPUP, BESTIARY_AREA_POND) == 1);
   CHECK(port::in_area(BESTIARY_ENTRY_VOLTMINK, BESTIARY_AREA_POND) == 0);
   CHECK(port::number(BESTIARY_DEX_VALLEY, BESTIARY_ENTRY_TIDEPUP) == 3);
   CHECK(port::number(BESTIARY_DEX_VALLEY, BESTIARY_ENTRY_GLIMMET) == 0);
   CHECK(port::number(-1, BESTIARY_ENTRY_TIDEPUP) == 0);
   // the fixture declares no held_items function: no held items (the weak default table)
   CHECK(bs::held_items_data() == nullptr && bs::held_items(BESTIARY_ENTRY_TIDEPUP).count == 0);
   CHECK(port::held_item(BESTIARY_ENTRY_TIDEPUP, 0) == 0 && port::held_chance(BESTIARY_ENTRY_TIDEPUP, 0) == 0);
}

void test_tiers()
{
   constexpr int32_t kWalk = 0;   // the fixture world's methods' indices
   constexpr int32_t kSwim = 1;
   constexpr int32_t kLure = 2;
   CHECK(bs::tier_count() == NUM_BESTIARY_TIERS && NUM_BESTIARY_TIERS == 3);
   CHECK(bs::tier(BESTIARY_ENTRY_SPROUTLE, BESTIARY_AREA_MEADOW, kWalk) == BESTIARY_TIER_HABITAT_COMMON);
   CHECK(bs::tier(BESTIARY_ENTRY_DUSKOWL, BESTIARY_AREA_MEADOW, kWalk) == BESTIARY_TIER_HABITAT_COMMON);
   CHECK(bs::tier(BESTIARY_ENTRY_DUSKOWL, BESTIARY_AREA_CAVE, kWalk) == BESTIARY_TIER_HABITAT_UNCOMMON);
   CHECK(bs::tier(BESTIARY_ENTRY_VOLTMINK, BESTIARY_AREA_MEADOW, kWalk) == BESTIARY_TIER_HABITAT_RARE);
   CHECK(bs::tier(BESTIARY_ENTRY_TIDEPUP, BESTIARY_AREA_POND, kSwim) == BESTIARY_TIER_HABITAT_COMMON);
   CHECK(bs::tier(BESTIARY_ENTRY_TIDEPUP, BESTIARY_AREA_POND, kLure) == BESTIARY_TIER_HABITAT_COMMON);
   CHECK(bs::tier(BESTIARY_ENTRY_TIDEPUP, BESTIARY_AREA_POND, kWalk) == bs::kNoTier);     // not by that method
   CHECK(bs::tier(BESTIARY_ENTRY_TIDEPUP, BESTIARY_AREA_MEADOW, kSwim) == bs::kNoTier);   // not in that area
   CHECK(bs::tier(BESTIARY_ENTRY_DUSKOWL, BESTIARY_AREA_CAVE, bs::kAnyMethod) == BESTIARY_TIER_HABITAT_UNCOMMON);
   CHECK(bs::tier(BESTIARY_ENTRY_GLIMMET, BESTIARY_AREA_HEIGHTS, bs::kAnyMethod) == bs::kNoTier);   // added
   CHECK(bs::tier(BESTIARY_ENTRY_CLODBUN, BESTIARY_AREA_CAVE, kWalk) == bs::kNoTier);   // hidden
   CHECK(bs::tier(0, BESTIARY_AREA_MEADOW, kWalk) == bs::kNoTier);
   CHECK(bs::tier(BESTIARY_ENTRY_SPROUTLE, BESTIARY_AREA_MEADOW, -2) == bs::kNoTier);
   CHECK(bs::tier(BESTIARY_ENTRY_SPROUTLE, BESTIARY_AREA_MEADOW, 16) == bs::kNoTier);
}

void test_reveal()
{
   namespace dex = capsule::dex;
   g_dex_on = true;
   std::memset(g_seen, 0, sizeof(g_seen));
   std::memset(g_caught, 0, sizeof(g_caught));
   bs::clear();
   constexpr uint16_t e = BESTIARY_ENTRY_SPROUTLE;
   CHECK(bs::shown(e, BESTIARY_PARAM_MARKS));             // no rule names it
   CHECK(!bs::shown(e, BESTIARY_PARAM_CATEGORY));         // unseen
   CHECK(!bs::shown(e, BESTIARY_FUNCTION_HABITAT));
   CHECK(!bs::shown(0, BESTIARY_PARAM_MARKS));            // no such entry
   dex::mark(false, e, true);
   CHECK(bs::shown(e, BESTIARY_PARAM_CATEGORY) && bs::shown(e, BESTIARY_FUNCTION_HABITAT));
   CHECK(!bs::shown(e, BESTIARY_PARAM_HEIGHT));           // caught only
   CHECK(!bs::shown(BESTIARY_ENTRY_DUSKOWL, BESTIARY_PARAM_CATEGORY));   // another entry's state
   dex::mark(false, e, false);
   dex::mark(true, e, true);
   CHECK(bs::shown(e, BESTIARY_PARAM_CATEGORY));          // caught counts as seen
   CHECK(bs::shown(e, BESTIARY_PARAM_HEIGHT) && bs::shown(e, BESTIARY_PARAM_WEIGHT));
   CHECK(!bs::shown(e, BESTIARY_PARAM_SIZES));            // caught, but fewer than 3 defeats
   bs::set(e, BESTIARY_PARAM_DEFEATED, 3);
   CHECK(bs::shown(e, BESTIARY_PARAM_SIZES));
   dex::mark(true, e, false);
   CHECK(!bs::shown(e, BESTIARY_PARAM_SIZES));            // 3 defeats alone: not caught
   bs::set(e, BESTIARY_PARAM_DEFEATED, 10);
   CHECK(bs::shown(e, BESTIARY_PARAM_SIZES));             // the second rule: 10 defeats
   namespace port = capsule::script::dex;
   CHECK(port::shown(e, BESTIARY_PARAM_SIZES) == 1 && port::shown(e, BESTIARY_PARAM_HEIGHT) == 0);
   CHECK(port::shown(-1, BESTIARY_PARAM_MARKS) == 0);
   CHECK(port::tier(BESTIARY_ENTRY_VOLTMINK, BESTIARY_AREA_MEADOW, 0) == BESTIARY_TIER_HABITAT_RARE);
   CHECK(port::tier(BESTIARY_ENTRY_TIDEPUP, BESTIARY_AREA_POND, -1) == BESTIARY_TIER_HABITAT_COMMON);
   CHECK(port::tier(BESTIARY_ENTRY_GLIMMET, BESTIARY_AREA_HEIGHTS, -1) == bs::kNoTier);
   bs::clear();
   g_dex_on = false;
}

/// D-52: the research function: the tasks' steps and points, the levels, raising by events (the move filter, the
/// tasks' entries, the counters' range), the research level in a reveal rule, the engine library's battle port and the
/// Dex statement's port (`dex raise`, `dex research points|level`).
void test_research()
{
   namespace dex = capsule::dex;
   namespace port = capsule::script::dex;
   constexpr uint16_t kStrike = 0;      // the Starter's move Strike (the strikes task's move)
   constexpr uint16_t kFireball = 2;    // another move
   constexpr int32_t kMostDefeats = 65535;   // the defeated counter's max
   g_dex_on = true;
   std::memset(g_seen, 0, sizeof(g_seen));
   std::memset(g_caught, 0, sizeof(g_caught));
   bs::clear();
   CHECK(bs::research_data() != nullptr && bs::task_count() == NUM_BESTIARY_TASKS && NUM_BESTIARY_TASKS == 3);
   CHECK(NUM_BESTIARY_RESEARCH_LEVELS == 3);
   constexpr uint16_t e = BESTIARY_ENTRY_SPROUTLE;
   CHECK(bs::research_points(e) == 0 && bs::research_level(e) == 0);
   CHECK(bs::task_applies(BESTIARY_TASK_STRIKES, e) && !bs::task_applies(BESTIARY_TASK_STRIKES, BESTIARY_ENTRY_TIDEPUP));
   CHECK(!bs::task_applies(bs::kNoTask, e) && !bs::task_applies(BESTIARY_TASK_DEFEATS, 0));

   // a defeat: one step of defeats (10 points), level 1
   CHECK(bs::raise_event(bs::TaskEvent::Defeated, bs::species(e)) == 1);
   CHECK(bs::number(e, BESTIARY_PARAM_DEFEATED) == 1 && bs::task_steps(e, BESTIARY_TASK_DEFEATS) == 1);
   CHECK(bs::research_points(e) == 10 && bs::research_level(e) == 1);
   // sightings: the first step at 2 (5 points), the second at 5 (15 more)
   bs::raise_event(bs::TaskEvent::Seen, bs::species(e));
   CHECK(bs::task_points(e, BESTIARY_TASK_SIGHTINGS) == 0);
   bs::raise_event(bs::TaskEvent::Seen, bs::species(e));
   CHECK(bs::task_points(e, BESTIARY_TASK_SIGHTINGS) == 5 && bs::research_points(e) == 15);
   // the move filter: another move raises nothing; Strike raises the strikes counter (20 points: level 2)
   CHECK(bs::raise_event(bs::TaskEvent::MoveUsed, bs::species(e), kFireball) == 0);
   CHECK(bs::raise_event(bs::TaskEvent::MoveUsed, bs::species(e), kStrike) == 1);
   CHECK(bs::research_points(e) == 35 && bs::research_level(e) == 2);
   CHECK(!bs::shown(BESTIARY_ENTRY_DUSKOWL, BESTIARY_PARAM_COLOR) && bs::shown(e, BESTIARY_PARAM_COLOR));
   // an entry the strikes task does not name; an event no task counts
   CHECK(bs::raise_entry(BESTIARY_ENTRY_TIDEPUP, bs::TaskEvent::MoveUsed, kStrike) == 0);
   CHECK(bs::raise_event(bs::TaskEvent::Recruited, bs::species(e)) == 0);
   CHECK(bs::raise_event(bs::TaskEvent::Seen, bs::kNoValue) == 0);   // no entry of that species
   // the counter's range: saturates at its max; every step reached
   bs::set(e, BESTIARY_PARAM_DEFEATED, kMostDefeats);
   bs::raise_event(bs::TaskEvent::Defeated, bs::species(e));
   CHECK(bs::number(e, BESTIARY_PARAM_DEFEATED) == kMostDefeats && bs::task_steps(e, BESTIARY_TASK_DEFEATS) == 3);
   CHECK(bs::research_points(e) == 3 * 10 + 5 + 20 && bs::research_level(e) == 2);
   // the battle's port in the engine library (src/battle/research_dex.cpp): the species' first entry
   capsule::battle::research_event(capsule::battle::ResearchEvent::Seen, bs::species(BESTIARY_ENTRY_DUSKOWL),
                                   capsule::battle::kNone16);
   CHECK(bs::number(BESTIARY_ENTRY_DUSKOWL, BESTIARY_PARAM_SIGHTINGS) == 1);
   capsule::battle::research_event(capsule::battle::ResearchEvent::MoveUsed, bs::species(BESTIARY_ENTRY_DUSKOWL),
                                   kStrike);
   CHECK(bs::number(BESTIARY_ENTRY_DUSKOWL, BESTIARY_PARAM_STRIKES) == 1);
   // the Dex statement's port
   CHECK(port::research_points(e) == static_cast<int32_t>(bs::research_points(e)));
   CHECK(port::research_level(e) == 2 && port::research_level(-1) == 0);
   CHECK(port::raise(BESTIARY_ENTRY_TIDEPUP, BESTIARY_PARAM_SIGHTINGS, 5) == 5);
   CHECK(port::research_points(BESTIARY_ENTRY_TIDEPUP) == 20 && port::research_level(BESTIARY_ENTRY_TIDEPUP) == 1);
   CHECK(port::raise(BESTIARY_ENTRY_TIDEPUP, BESTIARY_PARAM_SIGHTINGS, -1) == 4);
   CHECK(port::raise(BESTIARY_ENTRY_TIDEPUP, BESTIARY_PARAM_HEIGHT, 1) == 0);   // a ROM parameter
   CHECK(port::raise(-1, BESTIARY_PARAM_SIGHTINGS, 1) == 0);
   bs::clear();
   CHECK(bs::research_points(e) == 0);
   g_dex_on = false;
}

} // namespace

/// D-51: the test dex (the engine's default answers none), on while test_reveal() runs.
/// @return it, or nullptr
const capsule::dex::Data* capsule::dex::data()
{
   static const capsule::dex::Data kDex = {NUM_BESTIARY_ENTRIES, g_seen, g_caught};
   return g_dex_on ? &kDex : nullptr;
}

int main(int argc, char** argv)
{
   if (argc > 1)
   {
      g_folder = argv[1];
   }
   capsule::hal::system::init();
   test_entries();
   test_reads();
   test_dexes();
   test_habitat();
   test_save_parameters();
   test_older_images();
   test_script_port();
   test_tiers();
   test_reveal();
   test_research();
   std::printf("bestiary tests: %d checks, %d failures\n", g_checks, g_failures);
   return g_failures == 0 ? 0 : 1;
}
