/// @file
/// Several nurseries and combinations out of the storage boxes, on tests/data/combine_nurseries: meadow (the
/// combination fixture's one: the pipelines' experience and fee), farm (the same method on its own step effect, odds
/// out of 20, its own experience and fee expressions) and pond (a method that takes one or two records and consumes
/// them, on the farm's step effect). Each nursery's slots, experience, fee, checks and result apart from the others',
/// two on one step effect, the script port's statements naming one; the fusion method's inputs out of the boxes: the
/// menu that lists them, `box N` (run, status, fee), a method that takes none, and a result that takes a consumed
/// input's slot when nothing else is free.
/// The script VM's variables, the overworld runner and the text box are stand-ins defined here.
#include "capsule/battle/battle.h"
#include "capsule/battle/data.h"
#include "capsule/battle/step_effects.h"
#include "capsule/combine/combine.h"
#include "capsule/combine/eggs.h"
#include "capsule/combine/nursery.h"
#include "capsule/overworld/overworld.h"
#include "capsule/script/combine_port.h"
#include "capsule/script/menu.h"
#include "capsule/script/nursery_port.h"
#include "capsule/script/port.h"
#include "capsule/script/script.h"
#include "capsule/script/step_effects.h"
#include "capsule/storage/storage.h"

#include "battle_ids.h"
#include "nurseries_script_ids.h"

#include <cstdio>
#include <cstdlib>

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

using namespace capsule;

/// Variables the stand-in script VM keeps.
constexpr int kStandInSlots = 32;
/// ScriptId the stand-in runner reports when it started none.
constexpr uint16_t kNoneStarted = 0xFFFF;
/// The stand-in yes / no answer before one is set.
constexpr int8_t kNoAnswer = -1;

int32_t g_vars[kStandInSlots] = {};   ///< The stand-in variables.
uint16_t g_started = kNoneStarted;    ///< The script the stand-in runner started last.
int g_scripts = 0;                    ///< Scripts it started.
bool g_runner_busy = false;           ///< The stand-in runner refuses to start a script.
bool g_busy_after_start = false;      ///< C9: a started script keeps running (the runner stays busy).
int8_t g_yes = kNoAnswer;             ///< The stand-in yes / no answer (1 yes, 0 no).
int16_t g_choice = -1;                ///< The stand-in menu's answer (an option, or -1: waiting).
int g_messages = 0;                   ///< Messages shown.
/// Codes the stand-in text box keeps of the last message.
constexpr int kShownCodes = 128;
text::Code g_shown[kShownCodes] = {};   ///< C9: the last message's codes.
/// C9: the option texts of the last menu the stand-in opened.
text::Code g_options[script::kMaxChoices][script::menu::kOptionCodes] = {};
uint8_t g_option_count = 0;             ///< Their count.

} // namespace

/// @name Stand-ins: the script VM's variables, the overworld runner's script start, the text box
///@{
namespace capsule::script
{
/// save::load() calls it after a load.
void bump_state()
{
}
int32_t var(VarId v)
{
   return g_vars[static_cast<uint16_t>(v) % kStandInSlots];
}
void set_var(VarId v, int32_t value)
{
   // the bank's declared range, as the VM clamps
   const VarInfo& info = kBank.vars[static_cast<uint16_t>(v)];
   g_vars[static_cast<uint16_t>(v) % kStandInSlots] = value < info.min ? info.min : (value > info.max ? info.max
                                                                                                     : value);
}
namespace port
{
void message(const text::Code* codes)
{
   int k = 0;
   for (; codes != nullptr && codes[k] != text::kCodeEnd && k < kShownCodes - 1; ++k)
   {
      g_shown[k] = codes[k];
   }
   g_shown[k] = text::kCodeEnd;
   ++g_messages;
}
bool message_busy()
{
   return false;
}
void close_message()
{
}
bool button()
{
   return true;
}
void yesno_open()
{
}
int8_t yesno_poll()
{
   return g_yes;
}
void choice_open(const text::Code* const* options, uint8_t count, uint8_t cancel)
{
   (void)cancel;
   g_option_count = count < script::kMaxChoices ? count : static_cast<uint8_t>(script::kMaxChoices);
   for (uint8_t k = 0; k < g_option_count; ++k)
   {
      int c = 0;
      for (; options[k][c] != text::kCodeEnd && c < script::menu::kOptionCodes - 1; ++c)
      {
         g_options[k][c] = options[k][c];
      }
      g_options[k][c] = text::kCodeEnd;
   }
}
int16_t choice_poll()
{
   return g_choice;
}
int16_t menu_open(const MenuRequest&)
{
   return 0;   // C3: no menus here
}
int16_t menu_poll()
{
   return 0;
}
} // namespace port
} // namespace capsule::script

namespace capsule::overworld
{
bool can_run_script()
{
   return !g_runner_busy;
}
bool run_script(uint16_t script, uint8_t self)
{
   (void)self;
   if (g_runner_busy)
   {
      return false;
   }
   g_started = script;
   ++g_scripts;
   g_runner_busy = g_busy_after_start;   // C9: the script may still run when the steps are polled again
   return true;
}
} // namespace capsule::overworld
///@}

namespace
{

using namespace battle_ids;
using namespace script_ids;
using namespace capsule::combine;
using monster::Role;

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
   } while (0)

/// @name The fixture's numbers (tests/data/combine_nurseries)
///@{
constexpr uint8_t kMeadowSlots = 3;     ///< The meadow's slots.
constexpr uint8_t kSmallSlots = 2;      ///< The farm's and the pond's.
constexpr uint32_t kMeadowGain = 2;     ///< The nursery_gain pipeline.
constexpr int32_t kMeadowFee = 10;      ///< The nursery_fee pipeline without a level gained.
constexpr int32_t kPupkinBase = 2;      ///< Pupkin's base_level (the farm's experience: it times the count + slot).
constexpr int32_t kImpletBase = 5;      ///< Implet's.
constexpr int32_t kFarmPerLevel = 100;  ///< The farm's fee: per level gained ...
constexpr int32_t kFarmBeast = 1000;    ///< ... and for a beast.
constexpr uint8_t kSpawnLevel = 5;      ///< The spawn method's result level.
constexpr uint32_t kFarmEvery = 8;      ///< The farm_check step effect's steps.
///@}
/// @name The test's own numbers
///@{
constexpr uint32_t kRecordSeed = 91;    ///< Seed of the stream records are made from.
constexpr uint32_t kTestSeed = 5150;    ///< Seed of the checks' stream.
constexpr uint8_t kLevel = 3;           ///< The members' level.
constexpr uint32_t kWalk = 10;          ///< Steps walked.
constexpr int32_t kRich = 5000;         ///< Money that covers a fee.
constexpr int32_t kPoor = 3;            ///< Money that does not.
constexpr int kMaxPolls = 200;          ///< Polls before a statement must have ended.
///@}

battle::State g_state;               ///< The State lent to the field contexts.
monster::Party g_party{};            ///< The party.
rng::Stream g_rng{kTestSeed};        ///< The draws.
storage::Buffer<storage::kMaxStorageBytes, storage::kUsedBytes> g_box_bytes;   ///< The boxes' bytes.
storage::Storage g_boxes = storage::view(g_box_bytes);   ///< The boxes.

/// A fresh record.
/// @param species  species index
/// @param level    level
/// @return the record
monster::Record make(uint16_t species, uint8_t level)
{
   monster::Record rec{};
   rng::Stream r{kRecordSeed + species};
   CHECK(battle::make_monster(rec, species, level, r));
   return rec;
}

/// A record's species.
/// @param rec  the record
/// @return its species index
uint16_t species_of(const monster::Record& rec)
{
   return battle::find_species(AssetKey{monster::get(rec, Role::SpeciesKey)});
}

/// Sets the party.
/// @param recs   its records
/// @param count  how many
void party_of(const monster::Record* recs, uint8_t count)
{
   g_party = monster::Party{};
   for (uint8_t k = 0; k < count; ++k)
   {
      g_party.members[k] = recs[k];
   }
   g_party.count = count;
}

/// Whether a text equals an ASCII string.
/// @param codes  the text
/// @param ascii  the string
/// @return true when they match
bool says(const text::Code* codes, const char* ascii)
{
   int k = 0;
   for (; ascii[k] != '\0'; ++k)
   {
      if (codes[k] != static_cast<text::Code>(ascii[k]))
      {
         return false;
      }
   }
   return codes[k] == text::kCodeEnd;
}

/// The nurseries' slots, records, experience and fees, each apart from the others'.
void test_apart()
{
   namespace cn = nursery;
   cn::clear();
   CHECK(cn::nursery_count() == NUM_NURSERIES && cn::exists(NURSERY_POND) && !cn::exists(NUM_NURSERIES));
   CHECK(cn::slot_count() == kMeadowSlots && cn::slot_count(NURSERY_FARM) == kSmallSlots);
   CHECK(cn::slot_count(NUM_NURSERIES) == 0 && cn::count(NUM_NURSERIES) == 0 && cn::odds(NUM_NURSERIES) == 0);
   const monster::Record party[] = {make(SPECIES_CUBE, kLevel), make(SPECIES_PUPKIN, kLevel),
                                    make(SPECIES_IMPLET, kLevel), make(SPECIES_CUBE, kLevel)};
   party_of(party, 4);
   CHECK(cn::deposit(g_party, 0, nullptr, NUM_NURSERIES) == cn::Result::NoNursery && g_party.count == 4);
   uint8_t slot = kMeadowSlots;
   CHECK(cn::deposit(g_party, 0) == cn::Result::Ok);                                   // Cube: the meadow
   CHECK(cn::deposit(g_party, 0, &slot, NURSERY_FARM) == cn::Result::Ok && slot == 0);   // Pupkin: the farm
   CHECK(cn::deposit(g_party, 0, &slot, NURSERY_FARM) == cn::Result::Ok && slot == 1);   // Implet
   CHECK(cn::count() == 1 && cn::count(NURSERY_FARM) == 2 && cn::count(NURSERY_POND) == 0);
   CHECK(species_of(*cn::record(0)) == SPECIES_CUBE && species_of(*cn::record(0, NURSERY_FARM)) == SPECIES_PUPKIN);
   CHECK(cn::record(0, NURSERY_POND) == nullptr && cn::record(kSmallSlots, NURSERY_FARM) == nullptr);
   // the meadow's pipeline, the farm's own expression over the record and its stay
   cn::walked(kWalk);
   CHECK(cn::state().gained[0] == kWalk * kMeadowGain);
   CHECK(cn::state(NURSERY_FARM).gained[0] == kWalk * (kPupkinBase * 2));
   CHECK(cn::state(NURSERY_FARM).gained[1] == kWalk * (kImpletBase * 2 + 1));
   CHECK(cn::fee(0) == kMeadowFee && cn::fee(0, NURSERY_POND) == 0);
   const int32_t gained = cn::levels_gained(1, NURSERY_FARM);
   CHECK(gained > 0 && cn::fee(1, NURSERY_FARM) == kFarmPerLevel * gained + cn::level_now(1, NURSERY_FARM) + 1);
   CHECK(cn::fee(0, NURSERY_FARM) == cn::levels_gained(0, NURSERY_FARM) * kFarmPerLevel +
         cn::level_now(0, NURSERY_FARM) + kFarmBeast);
   // back out of the farm; the meadow keeps its own
   CHECK(cn::withdraw(g_party, 1, NURSERY_FARM) == cn::Result::Ok && cn::count(NURSERY_FARM) == 1 && cn::count() == 1);
   CHECK(species_of(g_party.members[g_party.count - 1]) == SPECIES_IMPLET);
   CHECK(cn::withdraw(g_party, 0, NURSERY_POND) == cn::Result::Empty);
   cn::clear();
   CHECK(cn::count(NURSERY_FARM) == 0);
}

/// Each nursery's checks: its own odds and method, its own waiting result.
void test_checks()
{
   namespace cn = nursery;
   cn::clear();
   const monster::Record party[] = {make(SPECIES_PUPKIN, kLevel), make(SPECIES_IMPLET, kLevel),
                                    make(SPECIES_CUBE, kLevel), make(SPECIES_GLIMMERWING, kLevel)};
   party_of(party, 4);
   CHECK(cn::deposit(g_party, 0, nullptr, NURSERY_FARM) == cn::Result::Ok);
   CHECK(!cn::check(g_state, g_party, g_rng, NURSERY_FARM));   // one record: no check
   CHECK(cn::deposit(g_party, 0, nullptr, NURSERY_FARM) == cn::Result::Ok);
   CHECK(!cn::check(g_state, g_party, g_rng) && cn::odds() == 0 && cn::odds(NURSERY_FARM) > 0);
   CHECK(cn::check(g_state, g_party, g_rng, NURSERY_FARM));   // 20 in 20
   CHECK(cn::result_ready(NURSERY_FARM) && !cn::result_ready() && is_egg(*cn::result(NURSERY_FARM)));
   CHECK(cn::count(NURSERY_FARM) == 2 && !cn::check(g_state, g_party, g_rng, NURSERY_FARM));
   // the pond takes one record, consumes it and keeps what comes out while the farm's still waits
   CHECK(cn::deposit(g_party, 1, nullptr, NURSERY_POND) == cn::Result::Ok);   // Glimmerwing: its base is Pixlet
   CHECK(cn::check(g_state, g_party, g_rng, NURSERY_POND) && cn::count(NURSERY_POND) == 0);
   const monster::Record* out = cn::result(NURSERY_POND);
   CHECK(out != nullptr && !is_egg(*out) && species_of(*out) == SPECIES_PIXLET);
   CHECK(out != nullptr && monster::get(*out, Role::Level) == kSpawnLevel);
   CHECK(cn::take_result(g_party) == cn::Result::Empty);
   CHECK(cn::take_result(g_party, NURSERY_POND) == cn::Result::Ok && cn::result_ready(NURSERY_FARM));
   CHECK(species_of(g_party.members[g_party.count - 1]) == SPECIES_PIXLET);
}

/// Two nurseries on one step effect: its run checks both; the meadow's, on another, waits for its own.
void test_steps()
{
   namespace cn = nursery;
   namespace se = script::step_effects;
   cn::clear();
   const monster::Record party[] = {make(SPECIES_PUPKIN, kLevel), make(SPECIES_IMPLET, kLevel),
                                    make(SPECIES_CUBE, kLevel), make(SPECIES_CUBE, kLevel)};
   party_of(party, 4);
   CHECK(cn::deposit(g_party, 0, nullptr, NURSERY_FARM) == cn::Result::Ok);
   CHECK(cn::deposit(g_party, 0, nullptr, NURSERY_FARM) == cn::Result::Ok);
   CHECK(cn::deposit(g_party, 0, nullptr, NURSERY_POND) == cn::Result::Ok);
   battle::StepScope scope(g_state, g_party, g_rng);
   battle::StepEvent ev{};
   se::walked(kFarmEvery - 1);
   while (battle::step_next(ev))
   {
   }
   CHECK(!cn::result_ready(NURSERY_FARM) && !cn::result_ready(NURSERY_POND));
   se::walked(1);
   while (battle::step_next(ev))
   {
   }
   CHECK(cn::result_ready(NURSERY_FARM) && cn::result_ready(NURSERY_POND) && !cn::result_ready());
}

/// The nursery port: the statements that name a nursery, and the first one's without a name.
void test_port()
{
   namespace np = script::nursery;
   using Op = script::NurseryOp;
   nursery::clear();
   np::attach(&g_party);
   const monster::Record party[] = {make(SPECIES_PUPKIN, kLevel), make(SPECIES_IMPLET, kLevel),
                                    make(SPECIES_CUBE, kLevel)};
   party_of(party, 3);
   CHECK(np::query_in(NURSERY_FARM, Op::Deposit, 0) == 1 && np::query_in(NURSERY_FARM, Op::Deposit, 0) == 1);
   CHECK(np::query(Op::Count, 0) == 0 && np::query_in(NURSERY_FARM, Op::Count, 0) == 2);
   CHECK(np::query_in(NURSERY_FARM, Op::Odds, 0) == nursery::odds(NURSERY_FARM));
   CHECK(np::query_in(NURSERY_FARM, Op::Fee, 0) == kLevel + kFarmBeast);
   CHECK(np::query_in(NURSERY_FARM, Op::Levels, 0) == 0 && np::query_in(NURSERY_FARM, Op::Ready, 0) == 0);
   CHECK(np::query_in(NURSERY_FARM, Op::Take, 0) == 0 && np::query_in(NUM_NURSERIES, Op::Deposit, 0) == 0);
   int32_t paid = 0;
   CHECK(np::withdraw(0, kRich, paid) == 0);   // the meadow is empty
   CHECK(np::withdraw_in(NURSERY_FARM, 0, kPoor, paid) == script::kNurseryPoor && paid == 0);
   CHECK(np::withdraw_in(NURSERY_FARM, 0, kRich, paid) == 1 && paid == kLevel + kFarmBeast);
   CHECK(np::withdraw_in(NURSERY_FARM, 1, -1, paid) == 1 && paid == 0 && g_party.count == 3);
}

/// Polls the combine port until its statement ends (texts pass by themselves; no menu may be open).
/// @return its value
int16_t finish_combine()
{
   g_choice = 0;
   g_yes = 1;
   int16_t r = script::combine::kCombineRunning;
   for (int k = 0; k < kMaxPolls && r == script::combine::kCombineRunning; ++k)
   {
      r = script::combine::poll();
   }
   return r;
}

/// The fusion's inputs out of the boxes: named by `box N`, refused for an empty slot or a method that takes none.
void test_box_inputs()
{
   namespace sc = script::combine;
   using Op = script::CombineOp;
   sc::attach(&g_state, &g_party, &g_boxes, &g_rng);
   sc::set_menus(false);
   storage::clear(g_boxes);
   const monster::Record party[] = {make(SPECIES_CUBE, kLevel)};
   party_of(party, 1);
   constexpr int kFirst = 3;    // the slots used, one in each box
   constexpr int kSecond = 5;
   CHECK(storage::put(g_boxes, kFirst, make(SPECIES_PUPKIN, kLevel)));
   CHECK(storage::put(g_boxes, kSecond, make(SPECIES_IMPLET, kLevel)));
   const uint16_t mixed[] = {0, kFirst};
   const sc::Given one{mixed, 2, 1u << 1, false, 0};
   CHECK(sc::query_given(Op::Status, COMBINE_METHOD_FUSION, one) == static_cast<int32_t>(Status::Ok));
   const uint16_t boxed[] = {kFirst, kSecond};
   const sc::Given both{boxed, 2, 1u | 1u << 1, false, 0};
   const int32_t result = sc::query_given(Op::Preview, COMBINE_METHOD_FUSION, both);
   CHECK(result != 0 && sc::query_given(Op::Fee, COMBINE_METHOD_FUSION, both) > 0);
   const sc::Given named{boxed, 2, 1u | 1u << 1, true, 1};
   CHECK(sc::query_given(Op::Option, COMBINE_METHOD_FUSION, named) == result);
   const uint16_t empty[] = {0, kFirst + 1};
   const sc::Given gone{empty, 2, 1u << 1, false, 0};
   CHECK(sc::query_given(Op::Status, COMBINE_METHOD_FUSION, gone) == static_cast<int32_t>(Status::BadInput));
   CHECK(sc::query_given(Op::Status, COMBINE_METHOD_SYNTHESIS, both) == static_cast<int32_t>(Status::BadInput));
   sc::run_given(COMBINE_METHOD_SYNTHESIS, both);
   CHECK(finish_combine() == sc::kCombineBack && storage::count(g_boxes) == 2);
   // two boxed records: both leave, the result joins the party
   sc::run_given(COMBINE_METHOD_FUSION, both);
   CHECK(finish_combine() == sc::kCombineDone && storage::count(g_boxes) == 0 && g_party.count == 2);
   CHECK(species_of(g_party.members[1]) + 1 == result);
}

/// A full party and full boxes: the result takes a consumed boxed input's slot.
void test_full_boxes()
{
   storage::clear(g_boxes);
   const monster::Record cube = make(SPECIES_CUBE, kLevel);
   const monster::Record full[] = {cube, cube, cube};
   party_of(full, monster::kLayout.party_size);
   CHECK(storage::put(g_boxes, 0, make(SPECIES_PUPKIN, kLevel)) && storage::put(g_boxes, 1, make(SPECIES_IMPLET, kLevel)));
   for (int k = 2; k < storage::slot_count(); ++k)
   {
      CHECK(storage::put(g_boxes, k, cube));
   }
   const InputRef refs[] = {{From::Storage, 0, 1}, {From::Storage, 0, 0}};
   Combination c(g_state, g_party, &g_boxes, COMBINE_METHOD_FUSION, refs, 2, g_rng);
   c.choose_random();
   const uint16_t species = c.result().species;
   CHECK(c.place() == Status::Ok && c.placed().from == From::Storage && c.placed().index == 1);
   monster::Record got{};
   CHECK(storage::read(g_boxes, 1, got) && species_of(got) == species && !storage::used(g_boxes, 0));
   CHECK(storage::count(g_boxes) == storage::slot_count() - 1 && g_party.count == monster::kLayout.party_size);
}

/// `combine open`: the menu lists the boxed records after the party's, each once; a method that takes none does not.
void test_box_menu()
{
   namespace sc = script::combine;
   sc::set_menus(true);
   storage::clear(g_boxes);
   const monster::Record party[] = {make(SPECIES_CUBE, kLevel)};
   party_of(party, 1);
   CHECK(storage::put(g_boxes, 1, make(SPECIES_PUPKIN, kLevel)) && storage::put(g_boxes, 5, make(SPECIES_IMPLET, kLevel)));
   sc::open(COMBINE_METHOD_FUSION);
   CHECK(g_option_count == 3 && says(g_options[0], "Cube") && says(g_options[1], "Pupkin, Box 1"));
   CHECK(says(g_options[2], "Implet, Box 2"));
   g_choice = 1;   // Pupkin
   CHECK(sc::poll() == sc::kCombineRunning && g_option_count == 2 && says(g_options[1], "Implet, Box 2"));
   g_choice = 1;   // Implet: the fusion may take a third (Combine comes after the party's)
   CHECK(sc::poll() == sc::kCombineRunning && g_option_count == 2 && says(g_options[1], "Combine"));
   g_choice = 1;
   const int before = g_messages;
   CHECK(sc::poll() == sc::kCombineRunning && g_messages == before + 1);   // the question names both
   CHECK(g_shown[0] == 'P' && storage::count(g_boxes) == 2);
   g_choice = -1;
   g_yes = 0;
   CHECK(sc::poll() == sc::kCombineRunning && sc::poll() == sc::kCombineBack && storage::count(g_boxes) == 2);
   sc::open(COMBINE_METHOD_SYNTHESIS);
   CHECK(g_option_count == 1);   // the party's only
}

} // namespace

/// Runs the checks.
/// @return process exit status
int main()
{
   test_apart();
   test_checks();
   test_steps();
   test_port();
   test_box_inputs();
   test_full_boxes();
   test_box_menu();
   std::printf("nurseries_tests: %d checks, %d failures\n", g_checks, g_failures);
   return g_failures == 0 ? 0 : 1;
}
