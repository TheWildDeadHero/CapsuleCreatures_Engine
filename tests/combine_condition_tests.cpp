/// @file
/// Tests for the combination's conditions against the battle data compiled from tests/data/combine_conditions: odds,
/// fees, rules and picks reading an input's stats, genes, list elements, types, moves and passive and the scripts'
/// flags and variables; slot requirements and recipe matchers over a whole record; the matcher every input fits; and
/// result rules with a chance (what a preview shows, how often the draw gives them, a refusal). The script VM's flags
/// and variables are the test's stand-ins; the bank is the fixture's (no field action: the methods alone put the
/// references in it).
#include "capsule/battle/battle.h"
#include "capsule/battle/data.h"
#include "capsule/combine/combine.h"
#include "capsule/growth/growth.h"
#include "capsule/script/data.h"
#include "capsule/script/menu.h"

#include "battle_ids.h"
#include "combine_conditions_script_ids.h"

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

/// Flags and variables the stand-ins hold.
constexpr int kStandInSlots = 64;

bool g_flags[kStandInSlots] = {};      ///< The stand-in flags.
int32_t g_vars[kStandInSlots] = {};    ///< The stand-in variables.

} // namespace

/// @name Stand-ins: the script VM's flags and variables, and the flight menu's functions (never called here; a linker
/// that keeps unused functions needs them)
///@{
namespace capsule::script
{
bool flag(FlagId f)
{
   return g_flags[static_cast<uint16_t>(f) % kStandInSlots];
}
void set_flag(FlagId f, bool on)
{
   g_flags[static_cast<uint16_t>(f) % kStandInSlots] = on;
}
int32_t var(VarId v)
{
   return g_vars[static_cast<uint16_t>(v) % kStandInSlots];
}
void set_var(VarId v, int32_t value)
{
   g_vars[static_cast<uint16_t>(v) % kStandInSlots] = value;
}
namespace menu
{
void open(Paged& m, int total, Fill fill)
{
   (void)m;
   (void)total;
   (void)fill;
}
int32_t poll(Paged& m)
{
   (void)m;
   return kBack;
}
} // namespace menu
} // namespace capsule::script
///@}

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

/// @name The fixture's numbers (tests/data/combine_conditions)
///@{
constexpr int32_t kOpenOdds = 10;           ///< weigh: the odds with the gate open ...
constexpr int32_t kTally = 5;               ///< ... and what the test's variable adds.
constexpr int32_t kFeePerGene = 1000;       ///< weigh: the fee per gene of b.
constexpr int32_t kFeeGlowResult = 100000;  ///< weigh: the fee of a result with the type Glow.
constexpr int32_t kFeePerMark = 1000000;    ///< weigh: the fee per point of a's second mark.
constexpr uint8_t kGlowLevel = 5;           ///< weigh: the level of a result with the type Glow.
constexpr uint8_t kFitMark = 3;             ///< fit: the third mark b needs.
constexpr int32_t kFeePerBase = 100;        ///< luck and gamble: the fee per base level of the result.
constexpr int32_t kOwlseerBase = 10;        ///< Owlseer's base level.
constexpr int kLuckPercent = 30;            ///< luck: the first rule's chance.
constexpr uint8_t kSureLevel = 41;          ///< gamble: a's level that always comes true (level - 1 in 40).
constexpr uint8_t kEvenLevel = 21;          ///< gamble: a's level that comes true every other time.
constexpr uint8_t kNeverLevel = 1;          ///< gamble: a's level that never comes true.
///@}
/// @name The test's own numbers
///@{
constexpr uint32_t kRecordSeed = 77;     ///< Seed of the stream records are made from.
constexpr uint32_t kCombineSeed = 4040;  ///< Seed of the combinations' stream.
constexpr uint8_t kLow = 3;              ///< A level below weigh's 5.
constexpr uint8_t kHigh = 20;            ///< One above it.
constexpr uint32_t kGenes = 6;           ///< b's genes.
constexpr uint32_t kMark = 2;            ///< a's second mark.
constexpr int kSecondMark = 1;           ///< Element of a's second mark.
constexpr int kThirdMark = 2;            ///< Element of b's third mark.
constexpr int kTries = 1000;             ///< Combinations of a chance.
constexpr int kSlack = 50;               ///< How far from its share a chance may land in them.
constexpr int kPercent = 100;            ///< A whole in percent.
constexpr int kTextCodes = 128;          ///< Codes of one formatted text.
///@}

battle::State g_state;                 ///< The lent State.
monster::Party g_party{};              ///< The party.
rng::Stream g_rng{kCombineSeed};       ///< The combinations' stream.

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

/// A preview of records.
/// @param method  method
/// @param a       first input
/// @param b       second input
/// @param c       third input, or nullptr
/// @return the preview
Preview look(uint8_t method, const monster::Record& a, const monster::Record& b, const monster::Record* c = nullptr)
{
   const monster::Record* recs[] = {&a, &b, c};
   return preview(method, recs, static_cast<uint8_t>(c != nullptr ? 3 : 2));
}

/// Gives a record a move in its first slot (the others empty).
/// @param rec   the record
/// @param move  the move
void only_move(monster::Record& rec, uint16_t move)
{
   for (int slot = 0; slot < battle::move_slots(); ++slot)
   {
      monster::set(rec, Role::Moves, slot, slot == 0 ? move : monster::kNoMove);
   }
}

/// Opens or shuts the gate and sets the tally.
/// @param open  the flag
void gate(bool open)
{
   script::set_flag(script_ids::FLAG_GATE_OPEN, open);
   script::set_var(script_ids::VAR_TALLY, kTally);
}

/// How many messages the State holds (they are taken).
/// @return the count
int texts()
{
   int n = 0;
   battle::Event e{};
   text::Code out[kTextCodes] = {};
   while (battle::pop_event(g_state, e))
   {
      n += battle::format_text(g_state, e, out, kTextCodes) ? 1 : 0;
   }
   return n;
}

/// Odds from a flag and a variable; a fee from a stat, a gene, a mark and the result's types.
void test_values()
{
   monster::Record a = make(SPECIES_PIXLET, kHigh);
   monster::Record b = make(SPECIES_PUPKIN, kHigh);
   only_move(a, MOVE_SPARK);
   gate(false);
   CHECK(look(COMBINE_METHOD_WEIGH, a, b).status == Status::Incompatible);
   gate(true);
   monster::set(b, Role::StatGenes, STAT_POWER, kGenes);
   monster::set(a, monster::RoleId{ROLE_MARKS}, kSecondMark, kMark);
   uint16_t stats[battle::kMaxStats] = {};
   battle::record_stats(a, stats);
   const int32_t base = stats[STAT_POWER] + static_cast<int32_t>(kGenes) * kFeePerGene +
                        static_cast<int32_t>(kMark) * kFeePerMark;
   Preview p = look(COMBINE_METHOD_WEIGH, a, b);
   CHECK(p.status == Status::Ok && p.odds == kOpenOdds + kTally);
   CHECK(p.rule == 1 && p.species == SPECIES_OWLSEER && p.level == 1 && p.fee == base);
   CHECK(!p.chance);
   // three inputs, c without Tap: any three give Cube, a Glow species (the fee and the level read its types)
   monster::Record c = make(SPECIES_PUPKIN, kLow);
   only_move(c, MOVE_RUSH);
   p = look(COMBINE_METHOD_WEIGH, a, b, &c);
   CHECK(p.status == Status::Ok && p.rule == 0 && p.species == SPECIES_CUBE && p.level == kGlowLevel);
   CHECK(p.fee == base + kFeeGlowResult);
   only_move(c, MOVE_TAP);
   CHECK(look(COMBINE_METHOD_WEIGH, a, b, &c).status == Status::Refused);
}

/// Recipe conditions over a whole record, in any order; a pick by the candidate's types.
void test_recipes()
{
   gate(true);
   monster::Record a = make(SPECIES_PIXLET, kHigh);
   const monster::Record b = make(SPECIES_PUPKIN, kLow);
   only_move(a, MOVE_SPARK);
   CHECK(look(COMBINE_METHOD_WEIGH, a, b).rule == 1);
   CHECK(look(COMBINE_METHOD_WEIGH, b, a).rule == 1);   // Pupkin's second type is Glow
   // a condition reads the context value too
   growth::set_context_value(CONTEXT_MOON_PHASE, CONTEXT_MOON_PHASE_NEW);
   CHECK(look(COMBINE_METHOD_WEIGH, a, b).status == Status::Refused);
   growth::set_context_value(CONTEXT_MOON_PHASE, CONTEXT_MOON_PHASE_HALF);
   // too low a level for the first condition
   monster::Record low = make(SPECIES_PIXLET, kLow);
   only_move(low, MOVE_SPARK);
   CHECK(look(COMBINE_METHOD_WEIGH, low, b).status == Status::Refused);
   // two Pixlets: a has Plain, b's passive is Calm, the slime species with Glow is Cube
   const Preview p = look(COMBINE_METHOD_WEIGH, low, low);
   CHECK(p.status == Status::Ok && p.rule == 2 && p.species == SPECIES_CUBE);
   // Cube has no passive: the rule's condition fails
   CHECK(look(COMBINE_METHOD_WEIGH, low, make(SPECIES_CUBE, kLow)).status == Status::Refused);
}

/// Slot requirements reading the species, its type, a flag, a list element, a stat and the passive.
void test_requirements()
{
   gate(false);
   const monster::Record pixlet = make(SPECIES_PIXLET, kLow);
   monster::Record pupkin = make(SPECIES_PUPKIN, kLow);
   Preview p = look(COMBINE_METHOD_FIT, pixlet, pupkin);
   CHECK(p.status == Status::Unfit && p.slot == 1);   // no third mark yet
   monster::set(pupkin, monster::RoleId{ROLE_MARKS}, kThirdMark, kFitMark);
   p = look(COMBINE_METHOD_FIT, pixlet, pupkin);
   CHECK(p.status == Status::Ok && p.species == SPECIES_PUPKIN);
   CHECK(look(COMBINE_METHOD_FIT, make(SPECIES_CUBE, kLow), pupkin).status == Status::Ok);   // its first type
   p = look(COMBINE_METHOD_FIT, make(SPECIES_OWLSEER, kLow), pupkin);
   CHECK(p.status == Status::Unfit && p.slot == 0);
   gate(true);
   CHECK(look(COMBINE_METHOD_FIT, make(SPECIES_OWLSEER, kLow), pupkin).status == Status::Ok);
   monster::Record cube = make(SPECIES_CUBE, kLow);
   monster::set(cube, monster::RoleId{ROLE_MARKS}, kThirdMark, kFitMark);
   CHECK(look(COMBINE_METHOD_FIT, pixlet, cube).slot == 1);   // no passive
}

/// What a preview shows of rules with a chance.
void test_chance_preview()
{
   const monster::Record pixlet = make(SPECIES_PIXLET, kLow);
   const monster::Record pupkin = make(SPECIES_PUPKIN, kLow);
   // luck: the sure result, that a chance may change it, and the most it can cost
   Preview p = look(COMBINE_METHOD_LUCK, pixlet, pupkin);
   CHECK(p.status == Status::Ok && p.species == SPECIES_CUBE && p.rule == 1 && p.chance);
   CHECK(p.fee == kOwlseerBase * kFeePerBase);
   p = look(COMBINE_METHOD_LUCK, pixlet, pixlet);
   CHECK(p.status == Status::Ok && p.species == SPECIES_CUBE && !p.chance && p.fee == kFeePerBase);
   // gamble: nothing is sure
   p = look(COMBINE_METHOD_GAMBLE, make(SPECIES_PIXLET, kEvenLevel), pupkin);
   CHECK(p.status == Status::Ok && p.species == kNoSpecies && p.rule == kNone && p.chance && p.level == 1);
   CHECK(p.fee == kOwlseerBase * kFeePerBase);
   p = look(COMBINE_METHOD_GAMBLE, make(SPECIES_PIXLET, kSureLevel), pupkin);
   CHECK(p.status == Status::Ok && p.species == SPECIES_OWLSEER && !p.chance);
   CHECK(look(COMBINE_METHOD_GAMBLE, make(SPECIES_PIXLET, kNeverLevel), pupkin).status == Status::Refused);
}

/// Combines the party's first two members once.
/// @param method   the method
/// @param species  receives the result's species (kNoSpecies: refused)
/// @return the status
Status combine_once(uint8_t method, uint16_t& species)
{
   const InputRef refs[] = {{From::Party, 0, 0}, {From::Party, 0, 1}};
   const Combination c(g_state, g_party, nullptr, method, refs, 2, g_rng);
   species = c.stage() == Stage::Refused ? kNoSpecies : c.result().species;
   return c.result().status;
}

/// The draws: a chance comes true its share of the time, the next rule or a refusal follows, and a refusal the
/// preview shows makes no draw.
void test_chance_draw()
{
   g_party = monster::Party{};
   g_party.count = 2;
   g_party.members[0] = make(SPECIES_PIXLET, kEvenLevel);
   g_party.members[1] = make(SPECIES_PUPKIN, kLow);
   int lucky = 0;
   int won = 0;
   int refused = 0;
   for (int k = 0; k < kTries; ++k)
   {
      uint16_t species = kNoSpecies;
      CHECK(combine_once(COMBINE_METHOD_LUCK, species) == Status::Ok);
      CHECK(species == SPECIES_OWLSEER || species == SPECIES_CUBE);
      lucky += species == SPECIES_OWLSEER ? 1 : 0;
      const Status st = combine_once(COMBINE_METHOD_GAMBLE, species);
      won += st == Status::Ok && species == SPECIES_OWLSEER ? 1 : 0;
      if (st == Status::Refused)
      {
         ++refused;
         CHECK(texts() == 1);   // mix_refused
      }
   }
   const int share = kTries * kLuckPercent / kPercent;
   CHECK(lucky > share - kSlack && lucky < share + kSlack);
   CHECK(won + refused == kTries && won > kTries / 2 - kSlack && won < kTries / 2 + kSlack);
   CHECK(g_party.count == 2);   // a refused gamble consumes nothing (and nothing was placed)
   // no draw before a refusal the preview shows
   g_party.members[0] = make(SPECIES_PIXLET, kNeverLevel);
   rng::Stream before = g_rng;
   uint16_t species = kNoSpecies;
   CHECK(combine_once(COMBINE_METHOD_GAMBLE, species) == Status::Refused);
   CHECK(rng::below(before, kTries) == rng::below(g_rng, kTries));
   texts();
}

} // namespace

int main()
{
   test_values();
   test_recipes();
   test_requirements();
   test_chance_preview();
   test_chance_draw();
   std::printf("combine condition tests: %d checks, %d failures\n", g_checks, g_failures);
   return g_failures == 0 ? 0 : 1;
}
