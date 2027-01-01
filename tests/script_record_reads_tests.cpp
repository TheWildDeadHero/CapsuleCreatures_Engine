/// @file
/// D-36 §3.3 N1: the default party searches (src/script/script_party_find.cpp) and stash over a game's own records:
/// this program defines the record reads (a species key that is the species number, 0 for an unused slot, whatever
/// the party's count says; an egg by a custom role, seen by scripts as the species kEggSpecies; 0 for an empty move
/// slot) and keeps the stash in its own party, with no battle data and no egg rules. Then the PC item storage
/// (items::in_pc() over pc_pocket()): one slot holding that many, not the slots' total. N2: the owner, a forgotten
/// move, and the boxes' queries (src/script/script_boxes_find.cpp, script_boxes_store.cpp) over slots written in
/// place, which the storage's used marks do not know.
#include "capsule/inventory/bag.h"
#include "capsule/inventory/data.h"
#include "capsule/monster/monster.h"
#include "capsule/script/ops.h"
#include "capsule/script/port.h"
#include "capsule/storage/storage.h"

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
/// @name The program's record: species key, four moves, hit points, then two custom roles
///@{
constexpr uint8_t kPartySize = 4;                  ///< Members a party holds.
constexpr uint8_t kMoveSlots = 4;                  ///< Moves a member knows.
constexpr uint16_t kMovesAt = 32;                  ///< First bit of the moves (after the 32-bit species key).
constexpr uint16_t kHitPointsAt = 96;              ///< First bit of the hit points.
constexpr uint16_t kFriendshipAt = 112;            ///< First bit of the friendship.
constexpr uint16_t kHatchingAt = 120;              ///< First bit of the egg mark.
constexpr uint16_t kPointsAt = 128;                ///< First bit of the moves' points.
constexpr uint16_t kRaisesAt = 160;                ///< First bit of their raises.
constexpr uint8_t kByteBits = 8;                   ///< Bits of each custom role.
constexpr uint16_t kRecordBytes = 24;              ///< The record's bytes.
constexpr int kCustomRoles = 2;                    ///< The custom roles.
constexpr uint16_t kOffsets[] = {
   0,                        // species_key
   capsule::monster::kAbsent, capsule::monster::kAbsent, capsule::monster::kAbsent, capsule::monster::kAbsent,
   capsule::monster::kAbsent,
   kMovesAt,                 // moves
   kPointsAt,                // pp
   kRaisesAt,                // pp_ups
   capsule::monster::kAbsent, capsule::monster::kAbsent, capsule::monster::kAbsent, capsule::monster::kAbsent,
   capsule::monster::kAbsent, capsule::monster::kAbsent,
   kHitPointsAt,             // current_hp
   capsule::monster::kAbsent, capsule::monster::kAbsent, capsule::monster::kAbsent, capsule::monster::kAbsent,
   capsule::monster::kAbsent, capsule::monster::kAbsent, capsule::monster::kAbsent, capsule::monster::kAbsent};
static_assert(sizeof(kOffsets) / sizeof(kOffsets[0]) == static_cast<int>(capsule::monster::Role::NUM_ROLES));
constexpr capsule::monster::RoleSlot kCustom[kCustomRoles] = {
   {capsule::monster::name_hash("friendship"), 0, kFriendshipAt, kByteBits, 1},
   {capsule::monster::name_hash("hatching"), 0, kHatchingAt, kByteBits, 1}};
///@}

/// @name The program's bag: a pocket, and a store of several stacks
///@{
constexpr uint16_t kPocketSlots = 2;      ///< The pocket's slots.
constexpr uint16_t kStoreSlots = 3;       ///< The store's slots.
constexpr uint16_t kStackMost = 5;        ///< Most of one item in a slot.
constexpr uint8_t kStorePocket = 1;       ///< The store's index.
constexpr uint16_t kItems = 3;            ///< Item entries (0: no item).
constexpr capsule::inventory::PocketData kPockets[] = {
   {nullptr, 0, kPocketSlots, kStackMost, {}, 0},
   {nullptr, kPocketSlots, kStoreSlots, kStackMost, {},
    capsule::inventory::kPocketManyStacks | capsule::inventory::kPocketKeepsEmpty | capsule::inventory::kPocketStore}};
constexpr capsule::inventory::ItemInfo kItemInfos[kItems] = {};   // every item in the first pocket
///@}

/// @name The program's boxes
///@{
constexpr uint8_t kBoxes = 2;             ///< Boxes.
constexpr uint16_t kBoxSlots = 5;         ///< Slots of each.
constexpr uint32_t kSlotsPerUsedByte = 8;   ///< Used marks a byte holds.
constexpr uint32_t kUsedBytes = (kBoxes * kBoxSlots + kSlotsPerUsedByte - 1) / kSlotsPerUsedByte;   ///< Their bytes.
///@}

constexpr uint16_t kEggSpecies = 99;   ///< The species scripts see in an egg.

capsule::monster::Party g_party{};      ///< The party in play.
capsule::monster::Party g_kept{};       ///< The program's own stash.
capsule::storage::Buffer<kBoxes * kBoxSlots * kRecordBytes, kUsedBytes> g_box_bytes{};   ///< The boxes' bytes.
capsule::storage::Storage g_boxes = capsule::storage::view(g_box_bytes);                 ///< The boxes.
capsule::inventory::Bag g_bag{};        ///< The bag and the store.
bool g_store = true;                    ///< The program has a PC item storage.
} // namespace

namespace capsule::monster
{
const Layout kLayout = {kOffsets, nullptr, nullptr, kCustom, 0, kRecordBytes, kRecordBytes, kDefaultStatCount,
                        kMoveSlots, kPartySize, kCustomRoles, 0, {0}, 0};
} // namespace capsule::monster

namespace capsule::storage
{
const StorageData kStorage = {nullptr, kBoxSlots, kBoxes, 0};
} // namespace capsule::storage

namespace capsule::inventory
{
const InventoryData kInventory = {kPockets, kItemInfos, nullptr, nullptr, kItems, kPocketSlots + kStoreSlots,
                                  sizeof(kPockets) / sizeof(kPockets[0]), 0, {}, nullptr};
} // namespace capsule::inventory

// The program's records, stash and store.
namespace capsule::script::party
{
bool record_used(const monster::Party& p, int32_t slot)
{
   return monster::get(p.members[slot], monster::Role::SpeciesKey) != 0;
}

bool record_egg(const monster::Record& rec)
{
   return monster::get(rec, monster::find_custom(monster::name_hash("hatching"))) != 0;
}

uint16_t record_species(const monster::Record& rec)
{
   return record_egg(rec) ? kEggSpecies : static_cast<uint16_t>(monster::get(rec, monster::Role::SpeciesKey));
}

/// A record with this much friendship is another owner's.
constexpr uint32_t kOthersFriendship = 5;

MemberOwner record_owner(const monster::Record& rec)
{
   const bool other = monster::get(rec, monster::find_custom(monster::name_hash("friendship"))) == kOthersFriendship;
   return other ? MemberOwner::OtherId : MemberOwner::Player;
}

uint16_t empty_move()
{
   return 0;
}

monster::Party* stash_party(bool)
{
   return &g_kept;
}
} // namespace capsule::script::party

namespace capsule::script::items
{
uint8_t pc_pocket()
{
   return g_store ? kStorePocket : inventory::kNoPocket;
}
} // namespace capsule::script::items

namespace capsule::script::boxes
{
/// A slot is used when its record's species key (the first 32 bits) is not 0.
bool slot_used(const storage::Storage& st, int slot)
{
   uint32_t key = 0;
   std::memcpy(&key, st.bytes + static_cast<uint32_t>(slot) * kRecordBytes, sizeof key);
   return key != 0;
}
} // namespace capsule::script::boxes

namespace
{

using namespace capsule;
using monster::Role;
using script::MemberField;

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

/// @name The party the searches run over
///@{
constexpr uint16_t kFirstSpecies = 7;     ///< The egg's own species (slot 0).
constexpr uint16_t kSecondSpecies = 8;    ///< Slot 1's.
constexpr uint16_t kThirdSpecies = 9;     ///< Slot 2's.
constexpr uint16_t kEggMove = 3;          ///< A move only the egg has.
constexpr uint16_t kSharedMove = 4;       ///< A move of slots 1 and 2.
constexpr uint32_t kHitPoints = 20;       ///< Hit points of a member that has not fainted.
constexpr uint32_t kFriendly = 70;        ///< Slot 2's friendship.
constexpr int32_t kMembers = 3;           ///< Members of the party.
constexpr uint8_t kWrongCount = 1;        ///< A count that disagrees with the slots.
///@}

/// Adds a member.
/// @param slot     its slot
/// @param species  its species
/// @param move     its one move (in the second move slot)
/// @param hp       its hit points
void put(int slot, uint16_t species, uint16_t move, uint32_t hp)
{
   monster::Record& rec = g_party.members[slot];
   monster::set(rec, Role::SpeciesKey, species);
   monster::set(rec, monster::id_of(Role::Moves), 1, move);
   monster::set(rec, Role::CurrentHp, hp);
}

/// An egg, a fainted member and one in health; the party's count wrong on purpose.
void build()
{
   g_party = monster::Party{};
   put(0, kFirstSpecies, kEggMove, kHitPoints);
   monster::set(g_party.members[0], monster::find_custom(monster::name_hash("hatching")), 0, 1);
   put(1, kSecondSpecies, kSharedMove, 0);
   put(2, kThirdSpecies, kSharedMove, kHitPoints);
   monster::set(g_party.members[2], monster::find_custom(monster::name_hash("friendship")), 0, kFriendly);
   g_party.count = kWrongCount;
   script::boxes::attach(nullptr, &g_party);
}

/// The searches read the records through the program's functions.
void test_searches()
{
   build();
   CHECK(script::party::count(false) == kMembers && script::party::count(true) == kMembers - 1);
   CHECK(script::party::lead() == 1);
   CHECK(script::party::count_alive(script::kNoMember) == 1 && script::party::count_alive(2) == 0);
   int32_t slot = -1;
   int32_t species = -1;
   CHECK(script::party::find_move(kSharedMove, slot, species) && slot == 1 && species == kSecondSpecies);
   CHECK(!script::party::find_move(kEggMove, slot, species) && slot == kPartySize);   // an egg knows none
   CHECK(!script::party::find_move(0, slot, species) && slot == kPartySize);          // an empty slot is no move
   CHECK(script::party::find_species(kThirdSpecies) == 2);
   CHECK(script::party::find_species(kFirstSpecies) == kPartySize);   // the egg's own
   CHECK(script::party::find_species(kEggSpecies) == kPartySize);     // an egg is no species
}

/// A member's fields; an unused slot, and one past the party, read 0.
void test_member()
{
   build();
   CHECK(script::party::member_field(0, MemberField::Species) == kEggSpecies);
   CHECK(script::party::member_field(0, MemberField::Egg) == 1);
   CHECK(script::party::member_field(2, MemberField::Species) == kThirdSpecies);
   CHECK(script::party::member_field(2, MemberField::Egg) == 0);
   CHECK(script::party::member_field(2, MemberField::Moves) == 1);
   CHECK(script::party::member_field(2, MemberField::Friendship) == static_cast<int32_t>(kFriendly));
   CHECK(script::party::member_field(kMembers, MemberField::Species) == 0);
   CHECK(script::party::member_field(kPartySize, MemberField::Egg) == 0);
   CHECK(script::party::member_field(-1, MemberField::Species) == 0);
}

/// The stash is the program's own party.
void test_stash()
{
   build();
   script::party::stash();
   CHECK(monster::get(g_kept.members[1], Role::SpeciesKey) == kSecondSpecies);
   g_party = monster::Party{};
   CHECK(script::party::count(false) == 0 && script::party::lead() == 0);
   script::party::restore();
   CHECK(script::party::count(false) == kMembers);
}

/// Nothing attached: nothing found.
void test_nothing()
{
   script::boxes::attach(nullptr, nullptr);
   CHECK(script::party::count(false) == 0 && script::party::find_species(kThirdSpecies) == kPartySize);
   script::party::stash();
   script::party::restore();
   CHECK(script::boxes::current() == 0);
}

/// The PC's items: one slot holding that many.
void test_store()
{
   constexpr uint16_t kItem = 1;
   constexpr uint32_t kStored = kStackMost + 2;   // two slots: five and two
   inventory::clear(g_bag);
   CHECK(!script::items::in_pc(kItem, 1));   // no bag yet
   script::items::attach(&g_bag);
   CHECK(inventory::add_to(g_bag, kStorePocket, kItem, kStored));
   CHECK(script::items::in_pc(kItem, kStackMost));
   CHECK(!script::items::in_pc(kItem, static_cast<int32_t>(kStored)));   // not the slots' total
   CHECK(!script::items::in_pc(kItem + 1, 1));
   CHECK(!script::items::in_pc(kItem, -1));
   CHECK(script::items::count(kItem) == 0);   // the store is not the bag
   g_store = false;
   CHECK(!script::items::in_pc(kItem, 1));    // a game without one
}

/// N2: whose a member is, and a move forgotten: the later ones up with their points and raises.
void test_owner_and_forget()
{
   constexpr uint32_t kPoints[kMoveSlots] = {11, 12, 13, 14};   // each move's points
   constexpr uint32_t kRaises[kMoveSlots] = {1, 2, 3, 0};       // and raises
   build();
   CHECK(script::party::member_field(1, MemberField::Owner) == static_cast<int32_t>(script::MemberOwner::Player));
   monster::set(g_party.members[1], monster::find_custom(monster::name_hash("friendship")), 0,
                script::party::kOthersFriendship);
   CHECK(script::party::member_field(1, MemberField::Owner) == static_cast<int32_t>(script::MemberOwner::OtherId));
   monster::Record& rec = g_party.members[2];
   for (int s = 0; s < kMoveSlots; ++s)
   {
      monster::set(rec, monster::id_of(Role::Moves), s, static_cast<uint32_t>(s + 1));
      monster::set(rec, monster::id_of(Role::Pp), s, kPoints[s]);
      monster::set(rec, monster::id_of(Role::PpUps), s, kRaises[s]);
   }
   script::party::forget_move(2, 1);
   CHECK(monster::get(rec, Role::Moves, 0) == 1 && monster::get(rec, Role::Moves, 1) == 3);
   CHECK(monster::get(rec, Role::Moves, 2) == 4 && monster::get(rec, Role::Moves, 3) == 0);
   CHECK(monster::get(rec, Role::Pp, 1) == kPoints[2] && monster::get(rec, Role::Pp, 2) == kPoints[3]);
   CHECK(monster::get(rec, Role::Pp, 3) == 0);
   CHECK(monster::get(rec, Role::PpUps, 1) == kRaises[2] && monster::get(rec, Role::PpUps, 3) == 0);
   script::party::forget_move(2, kMoveSlots);    // no such move slot
   script::party::forget_move(kMembers, 0);      // no such member
   CHECK(script::party::member_field(2, MemberField::Moves) == kMoveSlots - 1);
}

/// N2: the boxes' queries over slots written in place.
void test_boxes()
{
   constexpr int32_t kSlots = kBoxes * kBoxSlots;
   constexpr int kEggSlot = 1;
   constexpr int kHatchedSlot = 4;
   build();
   std::memset(g_box_bytes.bytes, 0, sizeof g_box_bytes.bytes);
   script::boxes::attach(&g_boxes, &g_party);
   CHECK(script::boxes::count() == 0 && script::boxes::free() == kSlots && !script::boxes::find_move(kSharedMove));
   std::memcpy(g_box_bytes.bytes + kEggSlot * kRecordBytes, g_party.members[0].bytes, kRecordBytes);
   std::memcpy(g_box_bytes.bytes + kHatchedSlot * kRecordBytes, g_party.members[1].bytes, kRecordBytes);
   CHECK(storage::count(g_boxes) == 0);   // the used marks know nothing of them
   CHECK(script::boxes::count() == 2 && script::boxes::hatched() == 1 && script::boxes::free() == kSlots - 2);
   CHECK(script::boxes::find_move(kSharedMove));
   CHECK(!script::boxes::find_move(kEggMove));   // only an egg's
   CHECK(!script::boxes::find_move(0));          // an empty slot is no move
}

} // namespace

int main()
{
   test_searches();
   test_member();
   test_stash();
   test_nothing();
   test_store();
   test_owner_and_forget();
   test_boxes();
   std::printf("script_record_reads_tests: %d checks, %d failed\n", g_checks, g_failures);
   return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
