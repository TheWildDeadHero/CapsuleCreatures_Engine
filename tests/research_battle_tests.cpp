/// @file
/// D-52: the battle's research events (capsule/battle/battle.h research_event(), the port the bestiary's research
/// tasks count through) against the battle data compiled from tests/data/recruit. This program defines the port
/// itself and records every call:
/// - Seen: each battler of a side opposing the human party entering the field (the unowned Blob at the start), never
///   the player's own;
/// - MoveUsed: every move used, by either side, with the move;
/// - Defeated: a foe fainting (the player's Spark knocks the level 5 Blob out);
/// - Recruited: a recruit whose every check passed (Snare: sure), with the recruited battler's species;
/// - Transformed: transform_battler(), counted for the species it was;
/// - a battle without a human party has no foes: no Seen, no Defeated (its moves still count).
#include "capsule/battle/battle.h"
#include "capsule/growth/growth.h"
#include "capsule/inventory/bag.h"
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
using namespace capsule::battle;
using namespace battle_ids;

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

/// @name The test's numbers
///@{
constexpr uint32_t kRecordSeed = 4242;     ///< Seed of the stream records are made from.
constexpr uint8_t kLevel = 20;             ///< The player's creature's level.
constexpr uint8_t kWildLevel = 5;          ///< The unowned creature's level (one Spark knocks it out).
constexpr uint32_t kOwner = 0x1234;        ///< The player's owner id.
constexpr uint32_t kSeed = 99;             ///< The battles' seed.
constexpr int kStepLimit = 2000;           ///< Steps a battle may take in a test.
constexpr uint8_t kPlayer = 0;             ///< The player's battler.
constexpr uint8_t kFoe = 1;                ///< The other party's battler.
constexpr uint8_t kFoePosition = 1;        ///< Its position in the Single format.
constexpr uint8_t kSparkSlot = 0;          ///< Blob's first move: Spark.
constexpr int kMostCalls = 64;             ///< Port calls one test keeps.
///@}

/// One call of the port.
struct Call
{
   ResearchEvent event;   ///< What happened.
   uint16_t species;      ///< The species.
   uint16_t move;         ///< The move (kNone16: none).
};

Call g_calls[kMostCalls] = {};   ///< The calls since reset().
int g_count = 0;                 ///< How many.

battle::State g_state;             ///< The battle (large; static storage).
monster::Party g_party{};          ///< The player's party.
monster::Party g_wild{};           ///< The unowned creature (or the other AI party).
inventory::Bag g_bag{};            ///< The player's bag.
storage::Buffer<STORAGE_BYTES, STORAGE_USED_BYTES> g_box_bytes{};   ///< The boxes' bytes.
storage::Storage g_storage = storage::view(g_box_bytes);            ///< The storage boxes.

/// How many calls of one event (and, when given, one species or move).
/// @param e        the event
/// @param species  the species, or kNone16: any
/// @param move     the move, or kNone16: any
/// @return the count
int count(ResearchEvent e, uint16_t species = kNone16, uint16_t move = kNone16)
{
   int n = 0;
   for (int k = 0; k < g_count; ++k)
   {
      const Call& c = g_calls[k];
      n += c.event == e && (species == kNone16 || c.species == species) && (move == kNone16 || c.move == move) ? 1 : 0;
   }
   return n;
}

/// A fresh creature record.
/// @param rec      the record
/// @param species  species
/// @param level    level
void make(monster::Record& rec, uint16_t species, uint8_t level)
{
   rng::Stream r{kRecordSeed + species};
   CHECK(make_monster(rec, species, level, r));
}

/// The player's Blob, the unowned Blob, an empty bag and storage, no calls.
void reset()
{
   g_party = monster::Party{};
   make(g_party.members[0], SPECIES_BLOB, kLevel);
   g_party.count = 1;
   g_wild = monster::Party{};
   make(g_wild.members[0], SPECIES_BLOB, kWildLevel);
   g_wild.count = 1;
   inventory::clear(g_bag);
   storage::clear(g_storage);
   g_count = 0;
}

/// A battle of the player (human, or AI for a battle without a human party) against the unowned creature.
/// @param human  the player's party is human
/// @return true if it started
bool begin(bool human)
{
   Setup su{};
   su.participants[0] = Participant{nullptr, &g_party, nullptr, human ? Controller::Human : Controller::Ai, 0, 0, 0};
   su.participants[0].bag = &g_bag;
   su.participants[1] = Participant{nullptr, &g_wild, nullptr, Controller::Ai, 1,
                                    static_cast<uint8_t>(1u << PARTY_UNOWNED), 0};
   su.count = 2;
   su.format = FORMAT_SINGLE;
   su.weather = kNone8;
   su.seed = kSeed;
   su.owner_id = kOwner;
   su.storage = &g_storage;
   return start(g_state, su);
}

/// Runs the battle until it asks the player for an action (or ends).
/// @return true when it waits for the action
bool to_action()
{
   Event e;
   for (int k = 0; k < kStepLimit; ++k)
   {
      while (pop_event(g_state, e))
      {
      }
      const Progress p = step(g_state);
      if (p == Progress::Ended)
      {
         return false;
      }
      Request r;
      if (p == Progress::Input && request(g_state, r) && r.kind == RequestKind::Action)
      {
         return true;
      }
   }
   return false;
}

/// The start: the foe is seen, the player's own creature is not.
void test_seen()
{
   reset();
   CHECK(begin(true));
   CHECK(to_action());
   CHECK(count(ResearchEvent::Seen) == 1 && count(ResearchEvent::Seen, SPECIES_BLOB) == 1);
   CHECK(count(ResearchEvent::Defeated) == 0 && count(ResearchEvent::Recruited) == 0);
}

/// Spark knocks the unowned Blob out: the player's move is used (with its move) and the foe defeated.
void test_moves_and_defeat()
{
   reset();
   CHECK(begin(true));
   CHECK(to_action());
   CHECK(choose(g_state, kPlayer, Action{ActionKind::Move, kSparkSlot, kFoePosition, 0}));
   to_action();
   CHECK(count(ResearchEvent::MoveUsed, SPECIES_BLOB, MOVE_SPARK) >= 1);
   CHECK(count(ResearchEvent::Defeated, SPECIES_BLOB) == 1);
   CHECK(g_state.battlers[kFoe].hp == 0);
}

/// Snare: every check passes, the recruited Blob is counted once; transform_battler() counts the species it was.
void test_recruit_and_transform()
{
   reset();
   CHECK(inventory::add(g_bag, ITEM_SNARE, 1));
   CHECK(begin(true));
   CHECK(to_action());
   Action a{ActionKind::Item, 0, kFoePosition, 0};
   a.item = ITEM_SNARE;
   CHECK(choose(g_state, kPlayer, a));
   CHECK(!to_action());
   CHECK(g_state.outcome == Outcome::Recruited);
   CHECK(count(ResearchEvent::Recruited) == 1 && count(ResearchEvent::Recruited, SPECIES_BLOB) == 1);
   CHECK(count(ResearchEvent::Defeated) == 0);

   reset();
   CHECK(begin(true));
   CHECK(to_action());
   CHECK(transform_battler(g_state, kFoe, SPECIES_CUBE));
   CHECK(count(ResearchEvent::Transformed) == 1 && count(ResearchEvent::Transformed, SPECIES_BLOB) == 1);
}

/// Without a human party nobody is a foe: no Seen, no Defeated; moves still count.
void test_no_human()
{
   reset();
   CHECK(begin(false));
   for (int k = 0; k < kStepLimit && step(g_state) != Progress::Ended; ++k)
   {
      Event e;
      while (pop_event(g_state, e))
      {
      }
   }
   CHECK(count(ResearchEvent::Seen) == 0 && count(ResearchEvent::Defeated) == 0);
   CHECK(count(ResearchEvent::MoveUsed) > 0);
}

} // namespace

/// The research port: records the call (the engine library's port would raise the bestiary's counters).
/// @param event    what happened
/// @param species  the species
/// @param move     the move, or kNone16
void capsule::battle::research_event(ResearchEvent event, uint16_t species, uint16_t move)
{
   if (g_count < kMostCalls)
   {
      g_calls[g_count++] = Call{event, species, move};
   }
}

int main()
{
   test_seen();
   test_moves_and_defeat();
   test_recruit_and_transform();
   test_no_human();
   std::printf("research battle tests: %d checks, %d failures\n", g_checks, g_failures);
   return g_failures == 0 ? 0 : 1;
}
