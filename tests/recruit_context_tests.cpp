/// @file
/// D-51: the recruit devices' reads and results against the battle data compiled from tests/data/recruit_context
/// (the recruit fixture with the structure's battle_context names, a mark and a bond role and an item_use
/// transformation rule): every device passes the sure bonus when its condition holds, else 0 (it breaks free at
/// once).
/// - the battle context (battle::Setup::context): Diver on a deep map, Wader on a wade encounter of a roaming battle;
/// - the clock port (this file's clock::time_of_day()): Dusk in the dark;
/// - the dex (this file's dex::data() through src/battle/caught_dex.cpp, entry = species + 1 without a bestiary): Echo
///   recruits a species caught before;
/// - species and record data: Swift a species of base pace 25 or more, Moon a species a Prism transforms, Pair a
///   creature whose mark role differs from the user's (neither 0);
/// - recruit results: Weight's rate addend in the odds (recruit_odds' rate_bonus), Kept stays in the bag after it
///   broke open (`keep_item`), Cradle's `on recruited` handler writes the bond role into the new record and heals
///   and cures it before it joins the party (the rules keep hit points and status).
#include "capsule/battle/battle.h"
#include "capsule/core/clock.h"
#include "capsule/dex/dex.h"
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

/// @name The fixture's numbers (tests/data/recruit_context)
///@{
constexpr uint8_t kMethodWalk = 0;          ///< battle_context.encounter_methods walk.
constexpr uint8_t kMethodWade = 1;          ///< ... wade.
constexpr uint8_t kKindMeadow = 0;          ///< battle_context.map_kinds meadow.
constexpr uint8_t kKindDeep = 1;            ///< ... deep.
constexpr uint8_t kTimeLight = 0;           ///< battle_context.times_of_day light.
constexpr uint8_t kTimeDark = 1;            ///< ... dark.
constexpr uint32_t kOutOf = 256;            ///< RECRUIT_OUT_OF.
constexpr int32_t kBlobRate = 200;          ///< Blob's recruit_rate.
constexpr int32_t kWeightRate = 50;         ///< Weight's rate addend.
constexpr int32_t kWeightBonus = 10;        ///< Weight's bonus.
constexpr int32_t kTenths = 10;             ///< RECRUIT_TENTHS (bonuses are tenths).
constexpr int32_t kNoStatusBonus = 10;      ///< status_bonus none.
constexpr int32_t kHpWeight = 2;            ///< RECRUIT_HP_WEIGHT.
constexpr uint32_t kBond = 200;             ///< What Cradle's `on recruited` handler writes into the bond role.
constexpr uint8_t kSleepy = 1;              ///< Status id of Sleepy.
constexpr uint32_t kMarkOne = 1;            ///< A mark value.
constexpr uint32_t kMarkTwo = 2;            ///< The other mark value.
///@}
/// @name The test's own numbers
///@{
constexpr uint32_t kRecordSeed = 4242;      ///< Seed of the stream records are made from.
constexpr uint8_t kLevel = 20;              ///< The player's creature's level.
constexpr uint8_t kUnownedLevel = 5;           ///< The unowned creature's level.
constexpr uint32_t kSeed = 99;              ///< The battles' seed.
constexpr int kStepLimit = 2000;            ///< Steps a battle may take in a test.
constexpr uint8_t kPlayer = 0;              ///< The player's battler.
constexpr uint8_t kFoe = 1;                 ///< The other party's battler.
constexpr uint8_t kFoePosition = 1;         ///< Its position in the Single format.
constexpr uint32_t kSome = 3;               ///< A few of an item.
constexpr int32_t kHurt = 5;                ///< Hit points the unowned creature lacks.
constexpr uint16_t kDexEntries = 8;         ///< The test's dex: entries 1 to 8.
///@}

battle::State g_state;             ///< The battle (large; static storage).
monster::Party g_party{};          ///< The player's party.
monster::Party g_unowned{};           ///< The unowned creature.
inventory::Bag g_bag{};            ///< The player's bag.
storage::Buffer<STORAGE_BYTES, STORAGE_USED_BYTES> g_box_bytes{};   ///< The boxes' bytes.
storage::Storage g_storage = storage::view(g_box_bytes);            ///< The storage boxes.
uint8_t g_time = 0;                ///< What this file's clock port answers.
uint8_t g_seen[dex::set_bytes(kDexEntries)] = {};     ///< The test dex's seen set.
uint8_t g_caught[dex::set_bytes(kDexEntries)] = {};   ///< Its caught set.
const dex::Data g_dex{kDexEntries, g_seen, g_caught};  ///< The test's dex.

/// A fresh creature record.
/// @param rec      the record
/// @param species  species
/// @param level    level
void make(monster::Record& rec, uint16_t species, uint8_t level)
{
   rng::Stream r{kRecordSeed + species};
   CHECK(make_monster(rec, species, level, r));
}

/// The player's party (a Blob), an unowned creature of a species, an empty bag and dex.
/// @param species  the unowned creature's species
void reset(uint16_t species = SPECIES_BLOB)
{
   g_party = monster::Party{};
   make(g_party.members[0], SPECIES_BLOB, kLevel);
   g_party.count = 1;
   g_unowned = monster::Party{};
   make(g_unowned.members[0], species, kUnownedLevel);
   g_unowned.count = 1;
   inventory::clear(g_bag);
   storage::clear(g_storage);
   dex::clear();
   g_time = kTimeLight;
}

/// A battle against the unowned creature.
/// @param context  what the battle is about
/// @return true if it started
bool begin(const BattleContext& context = BattleContext{})
{
   Setup su{};
   su.participants[0] = Participant{nullptr, &g_party, nullptr, Controller::Human, 0, 0, 0};
   su.participants[0].bag = &g_bag;
   su.participants[1] = Participant{nullptr, &g_unowned, nullptr, Controller::Ai, 1,
                                    static_cast<uint8_t>(1u << PARTY_UNOWNED), 0};
   su.count = 2;
   su.format = FORMAT_SINGLE;
   su.weather = kNone8;
   su.seed = kSeed;
   su.storage = &g_storage;
   su.context = context;
   return start(g_state, su);
}

/// Runs the battle until it asks the player for a turn's action (or ends).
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
         while (pop_event(g_state, e))
         {
         }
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

/// Throws one device at the unowned creature in a battle about a context.
/// @param item     the device
/// @param context  what the battle is about
/// @return true when it recruited
bool thrown(uint16_t item, const BattleContext& context = BattleContext{})
{
   CHECK(inventory::add(g_bag, item, kSome));
   CHECK(begin(context));
   CHECK(to_action());
   Action a{ActionKind::Item, 0, kFoePosition, 0};
   a.item = item;
   CHECK(choose(g_state, kPlayer, a));
   to_action();
   return g_state.outcome == Outcome::Recruited;
}

/// A battle context.
/// @param method  the encounter method
/// @param kind    the map's kind
/// @param battle  the battle's kind
/// @return it
BattleContext context_of(uint8_t method, uint8_t kind, uint8_t battle)
{
   BattleContext c;
   c.encounter_method = method;
   c.map_kind = kind;
   c.kind = battle;
   return c;
}

/// The battle context: the map's kind, the encounter method and the battle's kind; none by default.
void test_context()
{
   reset();
   CHECK(thrown(ITEM_DIVER, context_of(kMethodWalk, kKindDeep, BATTLE_KIND_ROAMING)));
   reset();
   CHECK(!thrown(ITEM_DIVER, context_of(kMethodWalk, kKindMeadow, BATTLE_KIND_ROAMING)));
   CHECK(inventory::count(g_bag, ITEM_DIVER) == kSome - 1);   // it broke free: used up
   reset();
   CHECK(!thrown(ITEM_DIVER));   // no context: none of them
   CHECK(g_state.context.map_kind == kNone8 && g_state.context.encounter_method == kNone8);
   reset();
   CHECK(thrown(ITEM_WADER, context_of(kMethodWade, kKindMeadow, BATTLE_KIND_ROAMING)));
   reset();
   CHECK(!thrown(ITEM_WADER, context_of(kMethodWade, kKindMeadow, BATTLE_KIND_PARTY)));
   reset();
   CHECK(!thrown(ITEM_WADER, context_of(kMethodWalk, kKindMeadow, BATTLE_KIND_ROAMING)));
}

/// The clock's time of day (the game's port).
void test_time_of_day()
{
   reset();
   CHECK(!thrown(ITEM_DUSK));
   reset();
   g_time = kTimeDark;
   CHECK(thrown(ITEM_DUSK));
}

/// The dex: a species caught before (entry = species + 1 without a bestiary).
void test_caught()
{
   reset();
   CHECK(!thrown(ITEM_ECHO));
   reset();
   dex::set_caught(static_cast<uint16_t>(SPECIES_CUBE + 1));   // another species: not the Blob's
   CHECK(!thrown(ITEM_ECHO));
   reset();
   dex::set_caught(static_cast<uint16_t>(SPECIES_BLOB + 1));
   CHECK(thrown(ITEM_ECHO));
}

/// Species data: a base stat, the item_use transformation rules; record data: a role against the user's.
void test_species_and_record()
{
   reset(SPECIES_BLOB);   // base pace 30
   CHECK(thrown(ITEM_SWIFT));
   reset(SPECIES_CUBE);   // base pace 20
   CHECK(!thrown(ITEM_SWIFT));
   reset(SPECIES_BLOB);   // a Prism makes a Blob a Cube
   CHECK(thrown(ITEM_MOON));
   reset(SPECIES_CUBE);
   CHECK(!thrown(ITEM_MOON));
   reset();
   monster::set(g_party.members[0], static_cast<monster::RoleId>(ROLE_MARK), 0, kMarkOne);
   monster::set(g_unowned.members[0], static_cast<monster::RoleId>(ROLE_MARK), 0, kMarkTwo);
   CHECK(thrown(ITEM_PAIR));
   reset();
   monster::set(g_party.members[0], static_cast<monster::RoleId>(ROLE_MARK), 0, kMarkOne);
   monster::set(g_unowned.members[0], static_cast<monster::RoleId>(ROLE_MARK), 0, kMarkOne);
   CHECK(!thrown(ITEM_PAIR));
   reset();   // a mark of 0 matches nothing
   monster::set(g_party.members[0], static_cast<monster::RoleId>(ROLE_MARK), 0, kMarkOne);
   CHECK(!thrown(ITEM_PAIR));
}

/// The rate addend: the odds preview with and without it, and the throw itself.
void test_rate()
{
   reset();
   CHECK(begin());
   CHECK(to_action());
   const Battler& t = g_state.battlers[kFoe];
   const int32_t missing = kHpWeight * max_hp(t) - t.hp;
   const auto expect = [&t, missing](int32_t rate)
   {
      return static_cast<uint32_t>(rate * missing / (kHpWeight * max_hp(t)) * kWeightBonus / kTenths * kNoStatusBonus /
                                   kTenths);
   };
   const RecruitOdds plain = recruit_odds_preview(g_state, kPlayer, kFoe, kWeightBonus);
   const RecruitOdds heavier = recruit_odds_preview(g_state, kPlayer, kFoe, kWeightBonus, kWeightRate);
   CHECK(plain.out_of == kOutOf && plain.chance == expect(kBlobRate));
   CHECK(heavier.chance == expect(kBlobRate + kWeightRate));
   CHECK(recruit_odds_preview(g_state, kPlayer, kFoe, kWeightBonus, -kBlobRate * kHpWeight).chance == 0);
   reset();
   thrown(ITEM_WEIGHT);
   CHECK(g_state.outcome == Outcome::Recruited || inventory::count(g_bag, ITEM_WEIGHT) == kSome - 1);
}

/// `keep_item`: a device that broke open stays in the bag; a device without it is used up.
void test_keep_item()
{
   reset();
   CHECK(!thrown(ITEM_KEPT));
   CHECK(inventory::count(g_bag, ITEM_KEPT) == kSome);
   CHECK(g_state.item_kept == 0);
}

/// `on recruited`: the handler's role write reaches the new record, its restore and cure carry over although the
/// rules keep hit points and status; a device without one keeps them.
void test_after_recruit()
{
   reset();
   g_unowned.members[0] = monster::Record{};
   make(g_unowned.members[0], SPECIES_BLOB, kUnownedLevel);
   monster::set(g_unowned.members[0], Role::PrimaryStatus, kSleepy);
   monster::Record full = g_unowned.members[0];
   fill_resources(full);
   const uint32_t top = monster::get(full, Role::CurrentHp);
   monster::set(g_unowned.members[0], Role::CurrentHp, top - kHurt);
   CHECK(thrown(ITEM_CRADLE));
   CHECK(g_party.count == 2 && g_state.recruit_record == nullptr);
   const monster::Record& rec = g_party.members[1];
   CHECK(monster::get(rec, static_cast<monster::RoleId>(ROLE_BOND)) == kBond);
   CHECK(monster::get(rec, Role::CurrentHp) == top && monster::get(rec, Role::PrimaryStatus) == 0);
   CHECK(monster::get(rec, static_cast<monster::RoleId>(ROLE_ORB_USED)) == ITEM_CRADLE);
   // Snare has no handler: hurt and sleepy as the rules keep it, no bond
   reset();
   monster::set(g_unowned.members[0], Role::PrimaryStatus, kSleepy);
   monster::set(g_unowned.members[0], Role::CurrentHp, top - kHurt);
   CHECK(thrown(ITEM_SNARE));
   const monster::Record& plain = g_party.members[1];
   CHECK(monster::get(plain, static_cast<monster::RoleId>(ROLE_BOND)) == 0);
   CHECK(monster::get(plain, Role::CurrentHp) == top - kHurt);
   CHECK((monster::get(plain, Role::PrimaryStatus) & kSleepy) == kSleepy);
}

} // namespace

namespace capsule::clock
{
/// The test's clock port: g_time.
/// @return the time of day
uint8_t time_of_day()
{
   return g_time;
}
} // namespace capsule::clock

namespace capsule::dex
{
/// The test's dex (entries 1 to kDexEntries).
/// @return it
const Data* data()
{
   return &g_dex;
}
} // namespace capsule::dex

int main()
{
   test_context();
   test_time_of_day();
   test_caught();
   test_species_and_record();
   test_rate();
   test_keep_item();
   test_after_recruit();
   std::printf("recruit context tests: %d checks, %d failures\n", g_checks, g_failures);
   return g_failures == 0 ? 0 : 1;
}
