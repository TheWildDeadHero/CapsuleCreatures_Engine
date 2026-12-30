/// @file
/// Tests for the lists a combination's result inherits by choice (tests/data/combine_lists): values with amounts beside
/// them, values alone, a per-stat role's places and a role of counters; the formula that says how much carries over,
/// the one input a list reads, the limit, the result's own entries, the choosers (by order, at random, the player list
/// after list), the nursery without a player, and the default combine port's menus. The text box and the menus are the
/// test's stand-ins.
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

/// @name The fixture's roles and lists (tests/data/combine_lists)
///@{
constexpr int kSkills = 3;                   ///< Elements of skill and skill_points.
constexpr int kColours = 4;                  ///< Elements of affinity.
constexpr uint32_t kColourStart = 1;         ///< An element of affinity in a new record.
constexpr uint32_t kBlaze = 1;               ///< blend's skills.
constexpr uint32_t kFrost = 2;               ///< See kBlaze.
constexpr uint32_t kGale = 3;                ///< See kBlaze.
constexpr uint32_t kQuake = 4;               ///< See kBlaze.
constexpr uint32_t kNameless = 9;            ///< A skill without a name.
constexpr uint8_t kSkillLimit = 2;           ///< How many blend and study take.
constexpr uint8_t kGeneLimit = 2;            ///< How many of the second input's genes traits takes.
constexpr uint32_t kTopPoints = 127;         ///< The most points (7 bits).
constexpr uint32_t kLoss = 10;               ///< What train takes off an input's points.
///@}
/// @name The test's own numbers
///@{
constexpr uint32_t kRecordSeed = 77;      ///< Seed of the stream records are made from.
constexpr uint32_t kCombineSeed = 5050;   ///< Seed of the combinations' stream.
constexpr uint8_t kLevel = 10;            ///< Both inputs' level.
constexpr uint32_t kMany = 100;           ///< Points of a skill both inputs may have.
constexpr uint32_t kSome = 30;            ///< Fewer.
constexpr uint32_t kFew = 4;              ///< Too few for train.
constexpr int kTries = 100;               ///< Combinations within which every pair of genes should differ once.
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

/// The party's first two members as the inputs.
constexpr InputRef kPair[] = {{From::Party, 0, 0}, {From::Party, 0, 1}};
/// How many they are.
constexpr uint8_t kPairCount = 2;

/// The custom roles.
constexpr monster::RoleId kSkill{ROLE_SKILL};
constexpr monster::RoleId kPoints{ROLE_SKILL_POINTS};       ///< The points beside each skill.
constexpr monster::RoleId kAffinity{ROLE_AFFINITY};         ///< One counter per colour.

/// A skill with its points.
struct Skill
{
   uint32_t value;    ///< The skill (0: none).
   uint32_t points;   ///< Its points.
};

/// Gives a party member skills.
/// @param member  party slot
/// @param skills  its three skills
void teach(uint8_t member, const Skill (&skills)[kSkills])
{
   for (int k = 0; k < kSkills; ++k)
   {
      monster::set(g_party.members[member], kSkill, k, skills[k].value);
      monster::set(g_party.members[member], kPoints, k, skills[k].points);
   }
}

/// Whether a record has exactly these skills, in this order.
/// @param rec     the record
/// @param skills  the three skills
/// @return true when it does
bool has_skills(const monster::Record& rec, const Skill (&skills)[kSkills])
{
   bool same = true;
   for (int k = 0; k < kSkills; ++k)
   {
      same = same && monster::get(rec, kSkill, k) == skills[k].value && monster::get(rec, kPoints, k) == skills[k].points;
   }
   return same;
}

/// The party: a Pixlet and a Pupkin, whose skills overlap in Frost.
void pair()
{
   reset();
   join(make(SPECIES_PIXLET, kLevel));
   join(make(SPECIES_PUPKIN, kLevel));
   teach(0, {{kBlaze, kSome}, {kFrost, kMany}, {0, 0}});
   teach(1, {{kFrost, kMany}, {kNameless, kSome}, {0, 0}});
}

/// The compiled tables.
void test_tables()
{
   const MethodData& blend = *method_at(COMBINE_METHOD_BLEND);
   const MethodData& traits = *method_at(COMBINE_METHOD_TRAITS);
   CHECK(blend.list_count == 2 && traits.list_count == 2 && traits.first_list == blend.first_list + blend.list_count);
   const ListData& skills = kCombine.lists[blend.first_list];
   CHECK(skills.role == kSkill && skills.amounts == kPoints && skills.entries == ListEntries::Values);
   CHECK(skills.limit == kSkillLimit && skills.chooser == Chooser::Player && says(skills.names[0], "Blaze"));
   const ListData& genes = kCombine.lists[traits.first_list];
   CHECK(genes.role == monster::id_of(Role::StatGenes) && genes.entries == ListEntries::Places && genes.from == 1);
   CHECK(genes.amount == kNoExpr && genes.name_count == monster::count(Role::StatGenes));
}

/// The player goes through the moves, then list after list; the formula and its cap; the result's own entries.
void test_player()
{
   pair();
   Combination c(g_state, g_party, &g_boxes, COMBINE_METHOD_BLEND, kPair, kPairCount, g_rng);
   CHECK(c.stage() == Stage::Choosing && c.list() == nullptr && c.choice_limit() == c.move_limit());
   c.done_choosing();
   CHECK(c.stage() == Stage::Choosing && c.list() != nullptr && c.list()->role == kSkill);
   // each skill once, in the inputs' order; (the points of both + the level) / 2, at most what the role holds
   CHECK(c.candidate_count() == 3 && c.candidate(0) == kBlaze && c.candidate(1) == kFrost && c.candidate(2) == kNameless);
   CHECK(c.candidate_amount(0) == (kSome + kLevel) / 2 && c.candidate_amount(1) == (kMany + kMany + kLevel) / 2);
   CHECK(c.candidate_amount(3) == 0 && c.choice_limit() == kSkillLimit);
   CHECK(c.choose(1) && !c.choose(1) && c.chosen(1) && c.choose(0));
   // the next list opens at the limit
   CHECK(c.stage() == Stage::Choosing && c.list()->role == kAffinity && c.candidate_count() == kColours);
   CHECK(!c.chosen(0) && c.place() == Status::Refused);
   c.done_choosing();
   CHECK(c.stage() == Stage::Ready);
   CHECK(has_skills(c.record(), {{kFrost, (kMany + kMany + kLevel) / 2}, {kBlaze, (kSome + kLevel) / 2}, {0, 0}}));
   CHECK(monster::get(c.record(), kAffinity, 0) == kColourStart);   // nothing chosen: its own stays
   CHECK(c.place() == Status::Ok && g_party.count == 1);
   // the amount never passes what the role holds
   pair();
   teach(0, {{kGale, kTopPoints}, {kBlaze, 1}, {kFrost, 1}});
   teach(1, {{kGale, kTopPoints}, {0, 0}, {0, 0}});
   Combination top(g_state, g_party, &g_boxes, COMBINE_METHOD_BLEND, kPair, kPairCount, g_rng);
   top.done_choosing();
   CHECK(top.candidate(0) == kGale && top.candidate_amount(0) == kTopPoints);
   // no more entries than the limit: nothing to ask
   pair();
   teach(0, {{0, 0}, {0, 0}, {0, 0}});
   Combination few(g_state, g_party, &g_boxes, COMBINE_METHOD_BLEND, kPair, kPairCount, g_rng);
   few.done_choosing();
   CHECK(few.stage() == Stage::Choosing && few.list()->role == kAffinity);
   few.choose_random();
   CHECK(few.stage() == Stage::Ready && monster::get(few.record(), kSkill, 1) == kNameless);
}

/// A game without menus: the rest at random, every list after the first one too.
void test_random_rest()
{
   pair();
   Combination c(g_state, g_party, &g_boxes, COMBINE_METHOD_BLEND, kPair, kPairCount, g_rng);
   c.choose_random();
   CHECK(c.stage() == Stage::Ready);
   int skills = 0;
   for (int k = 0; k < kSkills; ++k)
   {
      skills += monster::get(c.record(), kSkill, k) != 0 ? 1 : 0;
   }
   CHECK(skills == kSkillLimit);
}

/// Places: two of one input's genes at random, the others the result's own; counters both inputs have, added.
void test_places()
{
   constexpr uint32_t kMark = 15;   // the most a gene holds: what a new record has here is 7
   pair();
   monster::Record& second = g_party.members[1];
   const int genes = monster::count(Role::StatGenes);
   for (int k = 0; k < genes; ++k)
   {
      monster::set(second, Role::StatGenes, k, kMark);
   }
   monster::set(g_party.members[0], kAffinity, 0, kFew);
   monster::set(second, kAffinity, 0, 1);
   monster::set(second, kAffinity, 1, 0);
   bool seen[kMaxListElements] = {};
   for (int t = 0; t < kTries; ++t)
   {
      const Combination c(g_state, g_party, &g_boxes, COMBINE_METHOD_TRAITS, kPair, kPairCount, g_rng);
      CHECK(c.stage() == Stage::Ready);
      int taken = 0;
      for (int k = 0; k < genes; ++k)
      {
         const bool from_second = monster::get(c.record(), Role::StatGenes, k) == kMark;
         taken += from_second ? 1 : 0;
         seen[k] = seen[k] || from_second;
      }
      CHECK(taken == kGeneLimit);
      // only the first input has the second colour left: less than 0 leaves it out, and `fill` false empties it
      CHECK(monster::get(c.record(), kAffinity, 0) == kFew + 1 && monster::get(c.record(), kAffinity, 1) == 0);
      CHECK(monster::get(c.record(), kAffinity, 2) == kColourStart + kColourStart);
   }
   for (int k = 0; k < genes; ++k)
   {
      CHECK(seen[k]);
   }
}

/// Values without amounts from one input, by order; one leaves itself out; one record's list kept as it is.
void test_values()
{
   pair();
   teach(1, {{kGale, 0}, {kFrost, 0}, {kQuake, 0}});
   const Combination c(g_state, g_party, &g_boxes, COMBINE_METHOD_STUDY, kPair, kPairCount, g_rng);
   CHECK(c.stage() == Stage::Ready && c.candidate_count() == 2);
   CHECK(has_skills(c.record(), {{kGale, 0}, {kQuake, 0}, {0, 0}}));
   // a single input: its points less a loss, a skill with none left is gone
   pair();
   teach(0, {{kBlaze, kSome}, {kGale, kFew}, {kFrost, kMany}});
   const Combination one(g_state, g_party, &g_boxes, COMBINE_METHOD_TRAIN, kPair, 1, g_rng);
   CHECK(one.stage() == Stage::Ready);
   CHECK(has_skills(one.record(), {{kBlaze, kSome - kLoss}, {kFrost, kMany - kLoss}, {0, 0}}));
}

/// The nursery draws what a player would pick.
void test_nursery()
{
   int found = 0;
   for (int k = 0; k < kNurseryTries && found == 0; ++k)
   {
      pair();
      join(make(SPECIES_CUBE, kLevel));   // somebody stays
      nursery::clear();
      CHECK(nursery::deposit(g_party, 0) == nursery::Result::Ok && nursery::deposit(g_party, 0) == nursery::Result::Ok);
      if (nursery::check(g_state, g_party, g_rng))
      {
         ++found;
         CHECK(monster::get(*nursery::result(), kSkill, 0) != 0 && monster::get(*nursery::result(), kPoints, 0) != 0);
         CHECK(monster::get(*nursery::result(), kSkill, 1) == 0);   // one of them
      }
   }
   CHECK(found > 0);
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

/// The default port: a menu per list, the entries' names, numbers and amounts, Done and Back.
void test_port()
{
   namespace sc = script::combine;
   constexpr uint16_t kGiven[] = {0, 1};
   sc::attach(&g_state, &g_party, &g_boxes, &g_rng);
   pair();
   sc::run_inputs(COMBINE_METHOD_BLEND, kGiven, kPairCount);
   CHECK(g_menus == 1 && says(g_options[g_option_count - 1], "Done"));
   pick(kBackChoice);   // the moves
   CHECK(g_menus == 2 && g_option_count == 4 && says(g_options[0], "Blaze 20") && says(g_options[1], "Frost 105"));
   CHECK(says(g_options[2], "9 20") && says(g_options[3], "Done"));
   pick(2);
   CHECK(g_menus == 3 && g_option_count == 3 && says(g_options[1], "Frost 105"));
   pick(2);   // Done
   CHECK(g_menus == 4 && g_option_count == kColours + 1 && says(g_options[0], "Red 1") && says(g_options[3], "White 1"));
   pick(1);
   while (sc::poll() == sc::kCombineRunning)
   {
   }
   CHECK(g_menus == 4 && g_party.count == 1 && has_skills(g_party.members[0], {{kNameless, 20}, {0, 0}, {0, 0}}));
   // without menus everything is drawn
   pair();
   sc::set_menus(false);
   sc::run_inputs(COMBINE_METHOD_BLEND, kGiven, kPairCount);
   while (sc::poll() == sc::kCombineRunning)
   {
   }
   CHECK(g_menus == 4 && g_party.count == 1 && monster::get(g_party.members[0], kSkill, 1) != 0);
   sc::set_menus(true);
}

} // namespace

/// Runs every test.
/// @return 0 when all checks pass
int main()
{
   test_tables();
   test_player();
   test_random_rest();
   test_places();
   test_values();
   test_nursery();
   test_port();
   std::printf("combine_list_tests: %d checks, %d failures\n", g_checks, g_failures);
   return g_failures == 0 ? 0 : 1;
}
