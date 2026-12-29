/// @file
/// Unowned held items (capsule/battle/data/unowned_items.h) on the Starter sample (samples/starter): Tidepup lists
/// Mana Drop 50% and Focus Lens 5%, Glimmet Remedy 100%, under the structure's draw of 100 with the empty share
/// first (a draw below 45 holds nothing, below 95 Mana Drop, else Focus Lens). Checks roll_unowned_item()'s draw
/// against the stream (one draw, none for a species without a list or with one item taking the whole share), the
/// draws start() makes for unowned battlers only (in battler order, from the battle's seed), a record's own item
/// kept, the setup flag that skips them, and that every outcome comes up over a run of seeds.
#include "capsule/battle/battle.h"
#include "capsule/core/random.h"
#include "capsule/monster/monster.h"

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
using namespace capsule::battle;
using namespace battle_ids;

int g_failures = 0;   ///< Failed checks.
int g_checks = 0;     ///< Checks made.

/// Counts a check and reports a failed one.
/// @param ok    the condition
/// @param what  its text
/// @param line  its line
void check(bool ok, const char* what, int line)
{
   ++g_checks;
   if (!ok)
   {
      std::printf("FAIL line %d: %s\n", line, what);
      ++g_failures;
   }
}

/// Checks a condition (its text and line in the report).
#define CHECK(cond) check((cond), #cond, __LINE__)

/// @name The Starter's unowned item draw (samples/starter: structure unowned_item_roll, Tidepup's list)
///@{
constexpr uint32_t kOutOf = 100;       ///< The draw's outcomes.
constexpr uint32_t kEmptyShare = 45;   ///< The empty share, first in the draw.
constexpr uint32_t kCommonEnd = 95;    ///< Draws below this (and from kEmptyShare) hold Mana Drop (50%).
///@}

/// @name Fixed seeds and levels
///@{
constexpr uint32_t kSeed = 1234;       ///< The battles' seed.
constexpr uint32_t kRecordSeed = 77;   ///< The records' generation stream.
constexpr uint32_t kSeeds = 2000;      ///< Seeds of the outcome run.
constexpr uint8_t kLevel = 10;         ///< Every creature's level.
///@}

/// The record parties (static: they are large).
monster::Party g_player;
monster::Party g_unowned;   ///< The unowned party.
/// The battle (static, as on the handheld: State is several KB).
State g_state;

/// The item Tidepup's list gives for a draw of the Starter's layout.
/// @param draw  0 to kOutOf - 1
/// @return the item, or 0
uint16_t expected_item(uint32_t draw)
{
   if (draw < kEmptyShare)
   {
      return 0;
   }
   return draw < kCommonEnd ? ITEM_MANA_DROP : ITEM_FOCUS_LENS;
}

/// Adds a creature to a party.
/// @param p        the party
/// @param species  its species
/// @return the record
monster::Record& add(monster::Party& p, uint16_t species)
{
   rng::Stream r{kRecordSeed + p.count};
   monster::Record& rec = p.members[p.count++];
   rec = monster::Record{};
   CHECK(make_monster(rec, species, kLevel, r));
   return rec;
}

/// Starts a single battle: the player's party against the unowned one.
/// @param flags  SetupFlag bits
/// @return start()'s result
bool begin(uint8_t flags = 0)
{
   Setup su{};
   su.participants[0] = Participant{nullptr, &g_player, nullptr, Controller::Human, 0, 0, 0};
   su.participants[1] =
      Participant{nullptr, &g_unowned, nullptr, Controller::Ai, 1, static_cast<uint8_t>(1u << PARTY_UNOWNED), 0};
   su.count = 2;
   su.format = FORMAT_SINGLE;
   su.flags = flags;
   su.weather = kNone8;
   su.seed = kSeed;
   return start(g_state, su);
}

/// The battler of a party's first member.
/// @param party  0 (the player) or 1 (the unowned one)
/// @return it
const Battler& first_of(int party)
{
   return g_state.battlers[g_state.parties[party].first_battler];
}

/// roll_unowned_item(): one draw for a list, none otherwise.
void test_roll()
{
   CHECK(unowned_item_data() != nullptr);
   for (uint32_t seed = 0; seed < kSeeds; seed += kSeeds / kOutOf)
   {
      rng::Stream r{seed};
      rng::Stream copy = r;
      const uint32_t draw = rng::below(copy, kOutOf);
      CHECK(roll_unowned_item(SPECIES_TIDEPUP, r) == expected_item(draw));
      CHECK(r.state == copy.state);   // exactly one draw
   }

   // one item with the whole share, and no list at all: no draw
   rng::Stream r{kSeed};
   CHECK(roll_unowned_item(SPECIES_GLIMMET, r) == ITEM_REMEDY);
   CHECK(roll_unowned_item(SPECIES_EMBERKIT, r) == 0);
   CHECK(roll_unowned_item(kNone16, r) == 0);
   CHECK(r.state == kSeed);
}

/// start(): the unowned battler draws from the battle's stream; the player's does not.
void test_start()
{
   g_player = monster::Party{};
   g_unowned = monster::Party{};
   add(g_player, SPECIES_TIDEPUP);
   add(g_unowned, SPECIES_TIDEPUP);
   CHECK(begin());
   rng::Stream r{kSeed};
   const uint16_t want = roll_unowned_item(SPECIES_TIDEPUP, r);
   CHECK(first_of(1).item == want);
   CHECK(first_of(0).item == 0);
   CHECK(g_state.rng.state == r.state);   // the start's only draw

   // skipped by the setup flag: no item, no draw
   CHECK(begin(static_cast<uint8_t>(1u << SETUP_NO_UNOWNED_ITEMS)));
   CHECK(first_of(1).item == 0);
   CHECK(g_state.rng.state == kSeed);

   // a creature that already holds an item keeps it (no draw)
   monster::set(g_unowned.members[0], monster::Role::HeldItem, ITEM_TONIC);
   CHECK(begin());
   CHECK(first_of(1).item == ITEM_TONIC);
   CHECK(g_state.rng.state == kSeed);

   // an unowned creature without a list draws nothing; one whose item takes the whole share holds it
   g_unowned = monster::Party{};
   add(g_unowned, SPECIES_EMBERKIT);
   CHECK(begin());
   CHECK(first_of(1).item == 0);
   CHECK(g_state.rng.state == kSeed);
   g_unowned = monster::Party{};
   add(g_unowned, SPECIES_GLIMMET);
   CHECK(begin());
   CHECK(first_of(1).item == ITEM_REMEDY);
   CHECK(g_state.rng.state == kSeed);
}

/// Every outcome of Tidepup's list comes up over a run of seeds, in about its share.
void test_outcomes()
{
   uint32_t none = 0;
   uint32_t common = 0;
   uint32_t rare = 0;
   for (uint32_t seed = 0; seed < kSeeds; ++seed)
   {
      rng::Stream r{seed};
      const uint16_t item = roll_unowned_item(SPECIES_TIDEPUP, r);
      none += item == 0 ? 1 : 0;
      common += item == ITEM_MANA_DROP ? 1 : 0;
      rare += item == ITEM_FOCUS_LENS ? 1 : 0;
   }
   CHECK(none + common + rare == kSeeds);
   CHECK(none > 0 && common > 0 && rare > 0);
   CHECK(common > none && none > rare);   // 50% > 45% > 5%
}

} // namespace

/// Runs the checks.
/// @return 0 when every check passed
int main()
{
   test_roll();
   test_start();
   test_outcomes();
   std::printf("unowned items: %d checks, %d failures\n", g_checks, g_failures);
   return g_failures == 0 ? 0 : 1;
}
