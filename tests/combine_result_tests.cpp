/// @file
/// Tests for a combination's several results (tests/data/combine_results): the options a preview lists (rules in order,
/// a pick that gives every member, a species once, weights that leave one out, chances, random picks), the player's
/// choice before the record is built, the weighted draw, the heaviest result, the nursery without a player, and the
/// default combine port (the menu before the question or after the draws, a result named by the statement). The text
/// box and the menus are the test's stand-ins.
#include "capsule/battle/battle.h"
#include "capsule/battle/data.h"
#include "capsule/combine/combine.h"
#include "capsule/combine/nursery.h"
#include "capsule/script/combine_port.h"
#include "capsule/script/menu.h"
#include "capsule/script/port.h"
#include "capsule/storage/storage.h"

#include "battle_ids.h"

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
using namespace capsule::combine;
using namespace battle_ids;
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
   }                                                                                                                   \
   while (false)

/// @name The fixture's numbers (tests/data/combine_results)
///@{
constexpr uint8_t kLow = 3;                  ///< A level at which litter's kin pick falls back.
constexpr uint8_t kMid = 6;                  ///< One at which it gives two birds.
constexpr uint8_t kHigh = 20;                ///< One at which it gives all, and the first input's own species.
constexpr uint8_t kWise = 15;                ///< One at which prime's kin pick gives two birds.
constexpr int32_t kOwlFee = 100;             ///< litter's fee of an Owlseer (its base level * 10).
constexpr int32_t kLordFee = 300;            ///< The one of a Faelord: the highest.
constexpr uint16_t kRareWeight = 24;         ///< prime's rule with a chance.
constexpr int32_t kGlimmerFee = 12;          ///< prime's fee of a Glimmerwing.
constexpr int32_t kRareFee = 24;             ///< The one of what the chance gives.
constexpr uint8_t kSure = 50;                ///< The second input's level at which a chance always comes true.
constexpr uint8_t kHalf = 25;                ///< The one at which it comes true half the time.
///@}
/// @name The test's own numbers
///@{
constexpr uint32_t kRecordSeed = 77;      ///< Seed of the stream records are made from.
constexpr uint32_t kCombineSeed = 4040;   ///< Seed of the combinations' stream.
constexpr int kDraws = 400;               ///< Weighted draws counted.
constexpr int kDrawSlack = 40;            ///< How far a count may be from its share.
constexpr int kTries = 100;               ///< Combinations within which a chance must come true and fail.
constexpr int kNurseryTries = 200;        ///< Checks within which the nursery's odds must come true.
constexpr int16_t kBackChoice = script::kMaxChoices;   ///< The menu's answer for Back.
constexpr int kShownCodes = 128;          ///< Codes of a shown message.
///@}

battle::State g_state;                                              ///< The lent State.
monster::Party g_party{};                                           ///< The party.
storage::Buffer<STORAGE_BYTES, STORAGE_USED_BYTES> g_box_bytes{};   ///< The boxes' bytes.
storage::Storage g_boxes = storage::view(g_box_bytes);              ///< The storage boxes.
rng::Stream g_rng{kCombineSeed};                                    ///< The combinations' stream.

text::Code g_shown[kShownCodes] = {};   ///< The last message shown.
text::Code g_options[script::kMaxChoices][script::menu::kOptionCodes] = {};   ///< The open menu's options.
uint8_t g_option_count = 0;             ///< How many.
int g_menus = 0;                        ///< Menus opened.
int16_t g_choice = -1;                  ///< The stand-in menu's answer (-1: waiting).
int8_t g_yes = -1;                      ///< The stand-in yes / no answer (-1: waiting).

} // namespace

namespace capsule::script::port
{
/// Keeps the message.
/// @param codes  the text
void message(const text::Code* codes)
{
   int k = 0;
   for (; codes != nullptr && codes[k] != text::kCodeEnd && k < kShownCodes - 1; ++k)
   {
      g_shown[k] = codes[k];
   }
   g_shown[k] = text::kCodeEnd;
}
/// @return false (texts print at once)
bool message_busy()
{
   return false;
}
/// Nothing to close.
void close_message()
{
}
/// @return true (pressed)
bool button()
{
   return true;
}
/// Nothing to open.
void yesno_open()
{
}
/// @return g_yes
int8_t yesno_poll()
{
   return g_yes;
}
/// Keeps the options.
/// @param options  their texts
/// @param count    how many
/// @param cancel   unused
void choice_open(const text::Code* const* options, uint8_t count, uint8_t cancel)
{
   (void)cancel;
   ++g_menus;
   g_option_count = count;
   for (uint8_t k = 0; k < count; ++k)
   {
      int c = 0;
      for (; options[k][c] != text::kCodeEnd && c < menu::kOptionCodes - 1; ++c)
      {
         g_options[k][c] = options[k][c];
      }
      g_options[k][c] = text::kCodeEnd;
   }
}
/// @return g_choice
int16_t choice_poll()
{
   return g_choice;
}
} // namespace capsule::script::port

namespace
{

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

/// Empties the party and the boxes.
void reset()
{
   g_party = monster::Party{};
   storage::clear(g_boxes);
}

/// Adds a party member.
/// @param rec  the record
void join(const monster::Record& rec)
{
   g_party.members[g_party.count++] = rec;
}

/// Whether a text equals an ASCII string (a line break counts as a space).
/// @param codes  the text
/// @param ascii  the string
/// @return true when they match
bool says(const text::Code* codes, const char* ascii)
{
   int k = 0;
   for (; ascii[k] != '\0'; ++k)
   {
      const text::Code c = codes[k] == text::kCodeNewline ? text::kCodeSpace : codes[k];
      if (c != static_cast<text::Code>(ascii[k]))
      {
         return false;
      }
   }
   return codes[k] == text::kCodeEnd;
}

/// Whether the next queued text of the State is a string.
/// @param ascii  the string
/// @return true when it is
bool next_says(const char* ascii)
{
   battle::Event e{};
   text::Code out[kShownCodes] = {};
   return battle::pop_event(g_state, e) && battle::format_text(g_state, e, out, kShownCodes) && says(out, ascii);
}

/// The party's first two members as the inputs.
constexpr InputRef kPair[] = {{From::Party, 0, 0}, {From::Party, 0, 1}};
/// How many they are.
constexpr uint8_t kPairCount = 2;

/// The first two members replaced.
/// @param a        the first one's species
/// @param level_a  its level
/// @param b        the second one's species
/// @param level_b  its level
void pair(uint16_t a, uint8_t level_a, uint16_t b, uint8_t level_b)
{
   reset();
   join(make(a, level_a));
   join(make(b, level_b));
}

/// A preview of the pair.
/// @param method   method
/// @param options  receives the results
/// @return the preview
Preview look(uint8_t method, Option* options)
{
   const Ingredient in[] = {{&g_party.members[0], 0, 0}, {&g_party.members[1], 0, 0}};
   return preview(method, in, kPairCount, nullptr, options);
}

/// The compiled tables.
void test_tables()
{
   CHECK(method_at(COMBINE_METHOD_LITTER)->result_chooser == ResultChooser::Player);
   CHECK(method_at(COMBINE_METHOD_LOTS)->result_chooser == ResultChooser::Random);
   CHECK(method_at(COMBINE_METHOD_PRIME)->result_chooser == ResultChooser::Best);
}

/// What a preview lists: the rules in order, every member by the order, the fallback, a weight of 0, one alone.
void test_options()
{
   Option o[kMaxOptions] = {};
   pair(SPECIES_PIXLET, kMid, SPECIES_PUPKIN, kMid);
   Preview p = look(COMBINE_METHOD_LITTER, o);
   CHECK(p.status == Status::Ok && p.options == 2 && p.species == kNoSpecies && p.rule == kNone && !p.chance);
   CHECK(o[0].species == SPECIES_OWLSEER && o[0].rule == 0 && o[0].fee == kOwlFee && o[0].level == kMid);
   CHECK(o[1].species == SPECIES_GLIMMERWING && o[1].rule == 1 && p.fee == o[1].fee);
   // the owl is a bird too, but offered once; the first input's own species has a weight only from level 10 on
   pair(SPECIES_PIXLET, kHigh, SPECIES_PUPKIN, kHigh);
   p = look(COMBINE_METHOD_LITTER, o);
   CHECK(p.options == 4 && o[2].species == SPECIES_FAELORD && o[3].species == SPECIES_PIXLET && p.fee == kLordFee);
   // no plant is low enough: the fallback gives one, which is the result without a choice
   pair(SPECIES_PUPKIN, kLow, SPECIES_PUPKIN, kLow);
   p = look(COMBINE_METHOD_LITTER, o);
   CHECK(p.options == 1 && p.species == SPECIES_SCALEDRAKE && p.rule == 1 && p.fee == o[0].fee);
   const Combination c(g_state, g_party, &g_boxes, COMBINE_METHOD_LITTER, kPair, kPairCount, g_rng);
   CHECK(c.stage() != Stage::Offered && species_of(c.record()) == SPECIES_SCALEDRAKE);
   // nothing at all
   pair(SPECIES_WYRMLING, kLow, SPECIES_WYRMLING, kLow);
   CHECK(look(COMBINE_METHOD_LITTER, o).status == Status::Refused);
   CHECK(look(COMBINE_METHOD_LITTER, o).options == 0);
}

/// The player's choice: nothing is built before it, then the moves are chosen and the result is placed.
void test_player()
{
   pair(SPECIES_PIXLET, kHigh, SPECIES_PUPKIN, kHigh);
   Combination c(g_state, g_party, &g_boxes, COMBINE_METHOD_LITTER, kPair, kPairCount, g_rng);
   CHECK(c.stage() == Stage::Offered && c.result_count() == 4 && c.place() == Status::Refused);
   CHECK(!c.choose(0) && !c.choose_result(c.result_count()) && c.stage() == Stage::Offered);
   CHECK(c.result_at(2).species == SPECIES_FAELORD && c.find_result(c.result_at(2)) == 2);
   CHECK(c.choose_result(2) && c.stage() == Stage::Choosing && species_of(c.record()) == SPECIES_FAELORD);
   CHECK(c.result().species == SPECIES_FAELORD && c.result().fee == kLordFee && c.result().rule == 1);
   CHECK(monster::get(c.record(), monster::RoleId{ROLE_PLUS}, 0) == kPairCount);   // the logic ran over it
   CHECK(!c.choose_result(0));
   c.done_choosing();
   CHECK(c.place() == Status::Ok && g_party.count == 1 && species_of(g_party.members[0]) == SPECIES_FAELORD);
   CHECK(next_says("Faelord has come!"));
   // the logic refuses one of them once it is chosen
   pair(SPECIES_TUSKHORN, kHigh, SPECIES_PIXLET, kHigh);
   Combination r(g_state, g_party, &g_boxes, COMBINE_METHOD_LITTER, kPair, kPairCount, g_rng);
   CHECK(r.stage() == Stage::Offered && r.result_at(r.result_count() - 1).species == SPECIES_TUSKHORN);
   CHECK(r.choose_result(static_cast<uint8_t>(r.result_count() - 1)) && r.stage() == Stage::Refused);
   CHECK(r.result().status == Status::Refused && next_says("Nothing comes of Tuskhorn.") && g_party.count == 2);
}

/// Chances and random picks among the player's results: marked in the preview, drawn before the choice.
void test_draws()
{
   Option o[kMaxOptions] = {};
   pair(SPECIES_PIXLET, kMid, SPECIES_PUPKIN, kHalf);
   const Preview p = look(COMBINE_METHOD_SURPRISE, o);
   CHECK(p.options == 3 && p.chance && o[0].chance && o[0].species == SPECIES_FAELORD);
   CHECK(o[1].species == kNoSpecies && o[1].group != kNoGroup && !o[1].chance && o[2].species == SPECIES_PIXLET);
   int rare = 0;
   int drawn = 0;
   for (int k = 0; k < kTries; ++k)
   {
      const Combination c(g_state, g_party, &g_boxes, COMBINE_METHOD_SURPRISE, kPair, kPairCount, g_rng);
      CHECK(c.stage() == Stage::Offered && c.result_count() >= 2);
      const uint8_t bird = c.find_result(o[1]);
      rare += c.result_at(0).species == SPECIES_FAELORD && c.result_at(0).rule == 0 ? 1 : 0;
      drawn += bird != kNone && c.result_at(bird).species != kNoSpecies ? 1 : 0;
      for (uint8_t j = 0; j < c.result_count(); ++j)
      {
         CHECK(!c.result_at(j).chance && c.result_at(j).species != kNoSpecies);
      }
   }
   CHECK(rare > 0 && rare < kTries && drawn > 0);
   // a chance that always comes true is no chance
   pair(SPECIES_PIXLET, kMid, SPECIES_PUPKIN, kSure);
   CHECK(!look(COMBINE_METHOD_SURPRISE, o).chance && !o[0].chance);
}

/// The weighted draw: each result as often as its weight, none for a weight of 0.
void test_random()
{
   Option o[kMaxOptions] = {};
   pair(SPECIES_PIXLET, kLow, SPECIES_PUPKIN, kMid);
   Preview p = look(COMBINE_METHOD_LOTS, o);
   CHECK(p.status == Status::Ok && p.options == 2 && p.species == kNoSpecies);
   CHECK(o[0].species == SPECIES_OWLSEER && o[0].weight == 3 && o[1].species == SPECIES_CUBE && o[1].weight == 1);
   int owls = 0;
   for (int k = 0; k < kDraws; ++k)
   {
      const Combination c(g_state, g_party, &g_boxes, COMBINE_METHOD_LOTS, kPair, kPairCount, g_rng);
      CHECK(c.stage() == Stage::Ready && c.result().species == species_of(c.record()));
      owls += c.result().species == SPECIES_OWLSEER ? 1 : 0;
   }
   constexpr int kExpected = kDraws * 3 / 4;
   CHECK(owls > kExpected - kDrawSlack && owls < kExpected + kDrawSlack);
   pair(SPECIES_PIXLET, kMid, SPECIES_PUPKIN, kMid);
   p = look(COMBINE_METHOD_LOTS, o);
   CHECK(p.options == 3 && o[2].species == SPECIES_PIXLET && o[2].weight == kMid - 3);
}

/// The heaviest result: known without a draw, unless a heavier one has a chance.
void test_best()
{
   Option o[kMaxOptions] = {};
   pair(SPECIES_PIXLET, kWise, SPECIES_PUPKIN, kHalf);
   Preview p = look(COMBINE_METHOD_PRIME, o);
   CHECK(p.options == 3 && p.species == SPECIES_GLIMMERWING && p.chance && p.fee == kRareFee);
   CHECK(o[2].species == SPECIES_SCALEDRAKE && o[2].chance && o[2].weight == kRareWeight);
   int rare = 0;
   for (int k = 0; k < kTries; ++k)
   {
      const Combination c(g_state, g_party, &g_boxes, COMBINE_METHOD_PRIME, kPair, kPairCount, g_rng);
      CHECK(c.stage() == Stage::Ready);
      const bool lucky = c.result().species == SPECIES_SCALEDRAKE;
      CHECK(lucky || (c.result().species == SPECIES_GLIMMERWING && c.result().fee == kGlimmerFee));
      rare += lucky ? 1 : 0;
   }
   CHECK(rare > 0 && rare < kTries);
   // only the chance could give one: Ok without a result, or a refusal once it is drawn
   pair(SPECIES_PIXLET, 1, SPECIES_PUPKIN, 1);
   p = look(COMBINE_METHOD_PRIME, o);
   CHECK(p.status == Status::Ok && p.options == 1 && p.species == kNoSpecies && p.chance);
   int refused = 0;
   for (int k = 0; k < kTries; ++k)
   {
      const Combination c(g_state, g_party, &g_boxes, COMBINE_METHOD_PRIME, kPair, kPairCount, g_rng);
      refused += c.stage() == Stage::Refused && c.result().status == Status::Refused ? 1 : 0;
   }
   CHECK(refused > kTries / 2);
}

/// The nursery has nobody to ask: a weighted draw picks.
void test_nursery()
{
   int firsts = 0;
   int found = 0;
   for (int k = 0; k < kNurseryTries; ++k)
   {
      pair(SPECIES_PIXLET, kMid, SPECIES_PUPKIN, kMid);
      join(make(SPECIES_CUBE, kMid));   // somebody stays
      nursery::clear();
      CHECK(nursery::deposit(g_party, 0) == nursery::Result::Ok && nursery::deposit(g_party, 0) == nursery::Result::Ok);
      if (nursery::check(g_state, g_party, g_rng))
      {
         ++found;
         firsts += species_of(*nursery::result()) == SPECIES_PIXLET ? 1 : 0;
      }
   }
   CHECK(found > 0 && firsts > 0 && firsts < found);
   nursery::clear();
}

/// Polls the port with a menu answer.
/// @param choice  the menu's answer (-1: none)
/// @return the port's poll()
int16_t pick(int16_t choice)
{
   g_choice = choice;
   return script::combine::poll();
}

/// Answers the question and the menus after it and shows the texts to the end.
/// @param yes     the question's answer
/// @param choice  the menus' answer
/// @return the statement's result
int16_t answer(bool yes, int16_t choice = 0)
{
   g_yes = yes ? 1 : 0;
   g_choice = choice;
   int16_t r = script::combine::kCombineRunning;
   while (r == script::combine::kCombineRunning)
   {
      r = script::combine::poll();
   }
   return r;
}

/// `combine open` with a choice of results: before the question when nothing is drawn, after it else.
void test_port()
{
   namespace sc = script::combine;
   sc::attach(&g_state, &g_party, &g_boxes, &g_rng);
   pair(SPECIES_PIXLET, kHigh, SPECIES_PUPKIN, kHigh);
   sc::open(COMBINE_METHOD_LITTER);
   pick(0);
   CHECK(pick(0) == sc::kCombineRunning && g_option_count == 4);
   CHECK(says(g_options[0], "Owlseer") && says(g_options[2], "Faelord") && says(g_options[3], "Pixlet"));
   CHECK(pick(2) == sc::kCombineRunning && says(g_shown, "Pixlet + Pupkin -> Faelord?"));
   CHECK(answer(false) == sc::kCombineBack && g_party.count == 2);
   // Back from the results ends the statement: nothing has happened
   sc::open(COMBINE_METHOD_LITTER);
   pick(0);
   pick(0);
   CHECK(pick(kBackChoice) == sc::kCombineBack && g_party.count == 2);
   sc::open(COMBINE_METHOD_LITTER);
   pick(0);
   pick(0);
   pick(1);
   CHECK(answer(true) == sc::kCombineDone && species_of(g_party.members[0]) == SPECIES_GLIMMERWING);
   // something is left to draw: the question first, then the results that came; Back opens them again
   pair(SPECIES_PIXLET, kMid, SPECIES_PUPKIN, kSure);
   sc::open(COMBINE_METHOD_SURPRISE);
   pick(0);
   CHECK(pick(0) == sc::kCombineRunning && says(g_shown, "Pixlet + Pupkin -> ??"));
   g_yes = 1;
   pick(-1);
   const int menus = g_menus;
   CHECK(pick(-1) == sc::kCombineRunning && g_menus == menus + 1 && says(g_options[0], "Faelord"));
   CHECK(pick(kBackChoice) == sc::kCombineRunning && g_menus == menus + 2);
   CHECK(answer(true) == sc::kCombineDone && species_of(g_party.members[2]) == SPECIES_FAELORD);
}

/// The statements that give the inputs: the menu, a result named (`at`), the queries, no menus.
void test_statements()
{
   namespace sc = script::combine;
   using script::CombineOp;
   constexpr uint16_t kGiven[] = {0, 1};
   constexpr uint8_t kThird = 3;
   constexpr uint8_t kPast = 5;
   pair(SPECIES_PIXLET, kHigh, SPECIES_PUPKIN, kHigh);
   CHECK(sc::query_inputs(CombineOp::Options, COMBINE_METHOD_LITTER, kGiven, 2) == 4);
   CHECK(sc::query_inputs(CombineOp::Preview, COMBINE_METHOD_LITTER, kGiven, 2) == script::kCombineRandom);
   CHECK(sc::query_option(CombineOp::Option, COMBINE_METHOD_LITTER, kGiven, 2, kThird) == SPECIES_FAELORD + 1);
   CHECK(sc::query_option(CombineOp::Fee, COMBINE_METHOD_LITTER, kGiven, 2, kThird) == kLordFee);
   CHECK(sc::query_option(CombineOp::Option, COMBINE_METHOD_LITTER, kGiven, 2, kPast) == 0);
   CHECK(sc::query_option(CombineOp::Option, COMBINE_METHOD_LITTER, kGiven, 2, 0) == 0);
   sc::run_option(COMBINE_METHOD_LITTER, kGiven, 2, kPast);
   CHECK(answer(true) == sc::kCombineRefused && g_party.count == 2);
   sc::run_option(COMBINE_METHOD_LITTER, kGiven, 2, 0);
   CHECK(answer(true) == sc::kCombineRefused && g_party.count == 2);
   sc::run_option(COMBINE_METHOD_LITTER, kGiven, 2, kThird);
   CHECK(answer(true) == sc::kCombineDone && species_of(g_party.members[0]) == SPECIES_FAELORD);
   pair(SPECIES_PIXLET, kHigh, SPECIES_PUPKIN, kHigh);
   sc::run_inputs(COMBINE_METHOD_LITTER, kGiven, 2);
   CHECK(g_option_count == 4 && answer(true) == sc::kCombineDone);
   CHECK(species_of(g_party.members[0]) == SPECIES_OWLSEER);
   // a random pick is asked about as such, and named it is drawn
   pair(SPECIES_PIXLET, kMid, SPECIES_PUPKIN, kSure);
   CHECK(sc::query_option(CombineOp::Option, COMBINE_METHOD_SURPRISE, kGiven, 2, 2) == script::kCombineRandom);
   // without menus a weighted draw picks
   sc::set_menus(false);
   const int menus = g_menus;
   sc::run_inputs(COMBINE_METHOD_SURPRISE, kGiven, 2);
   CHECK(answer(true) == sc::kCombineDone && g_party.count == 3 && g_menus == menus);
   sc::set_menus(true);
}

} // namespace

/// Runs every test.
/// @return 0 when all checks pass
int main()
{
   test_tables();
   test_options();
   test_player();
   test_draws();
   test_random();
   test_best();
   test_nursery();
   test_port();
   test_statements();
   std::printf("combine_result_tests: %d checks, %d failures\n", g_checks, g_failures);
   return g_failures == 0 ? 0 : 1;
}
