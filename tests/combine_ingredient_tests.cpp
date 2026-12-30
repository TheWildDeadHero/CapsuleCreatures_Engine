/// @file
/// Tests for the combination's ingredients (tests/data/combine_ingredients): item slots with a list, any item and a
/// quantity by expression, slots left empty, one item in two slots, methods over one record or items alone, what
/// happens to each input (kept, consumed, changed: party, boxes, nursery), the held items of consumed records (the
/// result, the bag, no room for them), the logic's item reads, and the default combine port with a bag (the item
/// menu, the question, the slots filled by themselves, the statements that name items). The text box and the menus
/// are the test's stand-ins.
#include "capsule/battle/battle.h"
#include "capsule/battle/data.h"
#include "capsule/combine/combine.h"
#include "capsule/combine/nursery.h"
#include "capsule/inventory/bag.h"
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

/// @name The fixture's numbers (tests/data/combine_ingredients)
///@{
constexpr uint8_t kLow = 3;                ///< A level below brew's 10 (one reagent).
constexpr uint8_t kHigh = 20;              ///< A level from it on (three).
constexpr uint32_t kManySalve = 3;         ///< What brew takes of the reagent then.
constexpr int32_t kFeePerRecord = 100;     ///< brew's fee: count * 100 + the reagent's id.
constexpr uint32_t kEtherBond = 200;       ///< The bond an Ether gives a brew.
constexpr uint32_t kDistillPlus = 7;       ///< The counter a distilled record starts with.
constexpr uint8_t kDistillLevel = 4;       ///< Its level.
constexpr int32_t kDistillOdds = 10;       ///< The odds of a method over items alone (no count, no levels).
constexpr uint32_t kDistillSalve = 2;      ///< What distill takes.
constexpr uint32_t kDrillBond = 99;        ///< What drill writes on its student.
constexpr uint32_t kHeirBond = 22;         ///< What merge writes on its heir.
constexpr uint32_t kNestBond = 33;         ///< What the nursery's method writes on its first record.
constexpr uint32_t kFreshBond = 70;        ///< The bond a record starts with.
///@}
/// @name The test's own numbers
///@{
constexpr uint32_t kRecordSeed = 77;     ///< Seed of the stream records are made from.
constexpr uint32_t kCombineSeed = 4040;  ///< Seed of the combinations' stream.
constexpr uint32_t kPlenty = 5;          ///< The most of an item the goods pocket holds.
constexpr int kNurseryTries = 200;       ///< Checks within which the nursery's odds must come true.
constexpr int kShownCodes = 128;         ///< Codes of a shown message.
///@}

battle::State g_state;                                              ///< The lent State.
monster::Party g_party{};                                           ///< The party.
storage::Buffer<STORAGE_BYTES, STORAGE_USED_BYTES> g_box_bytes{};   ///< The boxes' bytes.
storage::Storage g_boxes = storage::view(g_box_bytes);              ///< The storage boxes.
inventory::Bag g_bag{};                                             ///< The bag.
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
/// @param held     the item it holds, or 0
/// @return the record
monster::Record make(uint16_t species, uint8_t level, uint16_t held = 0)
{
   monster::Record rec{};
   rng::Stream r{kRecordSeed + species};
   CHECK(battle::make_monster(rec, species, level, r));
   monster::set(rec, Role::HeldItem, held);
   return rec;
}

/// A record's species.
/// @param rec  the record
/// @return its species index
uint16_t species_of(const monster::Record& rec)
{
   return battle::find_species(AssetKey{monster::get(rec, Role::SpeciesKey)});
}

/// A record's bond.
/// @param rec  the record
/// @return it
uint32_t bond_of(const monster::Record& rec)
{
   return monster::get(rec, monster::RoleId{ROLE_BOND}, 0);
}

/// Empties the party, the boxes and the bag.
void reset()
{
   g_party = monster::Party{};
   storage::clear(g_boxes);
   inventory::clear(g_bag);
}

/// Adds a party member.
/// @param rec  the record
void join(const monster::Record& rec)
{
   g_party.members[g_party.count++] = rec;
}

/// A party member as an input.
/// @param slot  party slot
/// @return the ref
InputRef party(uint16_t slot)
{
   return InputRef{From::Party, 0, slot};
}

/// An item of the bag as an input.
/// @param item  item id
/// @return the ref
InputRef item(uint16_t item)
{
   return InputRef{From::Bag, 0, item};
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

/// A preview of a record and items.
/// @param method  method
/// @param rec     the record
/// @param a       the item after it
/// @param b       another item, or 0
/// @return the preview
Preview look(uint8_t method, const monster::Record& rec, uint16_t a, uint16_t b = 0)
{
   const Ingredient in[] = {{&rec, 0, 0}, ingredient_of(&g_bag, a), ingredient_of(&g_bag, b)};
   return preview(method, in, static_cast<uint8_t>(b != 0 ? 3 : 2));
}

/// The compiled slots.
void test_tables()
{
   const SlotData* reagent = slot_at(COMBINE_METHOD_BREW, 1);
   const SlotData* extra = slot_at(COMBINE_METHOD_BREW, 2);
   CHECK(reagent != nullptr && reagent->kind == SlotKind::Item && reagent->afterwards == Afterwards::Consumed);
   CHECK(slot_takes(*reagent, ITEM_SALVE) && slot_takes(*reagent, ITEM_ETHER) && !slot_takes(*reagent, ITEM_GLOW_MOSS));
   CHECK(extra != nullptr && extra->afterwards == Afterwards::Kept && slot_takes(*extra, ITEM_GLOW_MOSS));
   CHECK(!slot_takes(*extra, 0) && !slot_takes(*slot_at(COMBINE_METHOD_BREW, 0), ITEM_SALVE));
   CHECK(slot_at(COMBINE_METHOD_BREW, 3) == nullptr);
   CHECK(slot_at(COMBINE_METHOD_DRILL, 0)->record == kNoRecord && slot_at(COMBINE_METHOD_DRILL, 1)->record == 0);
   CHECK(method_at(COMBINE_METHOD_SOLO)->min_inputs == 1);
}

/// Previews with items: the quantity, the item's fit, the recipes, the fee.
void test_previews()
{
   reset();
   const monster::Record pix = make(SPECIES_PIXLET, kLow);
   const monster::Record pup = make(SPECIES_PUPKIN, kHigh);
   Preview p = look(COMBINE_METHOD_BREW, pix, ITEM_ETHER);
   CHECK(p.status == Status::NotEnough && p.slot == 1);
   CHECK(inventory::add(g_bag, ITEM_ETHER, 1) && inventory::add(g_bag, ITEM_SALVE, kManySalve - 1));
   p = look(COMBINE_METHOD_BREW, pix, ITEM_ETHER);
   CHECK(p.status == Status::Ok && p.species == SPECIES_OWLSEER && p.fee == kFeePerRecord + ITEM_ETHER);
   p = look(COMBINE_METHOD_BREW, pup, ITEM_SALVE);
   CHECK(p.status == Status::NotEnough && p.slot == 1);
   CHECK(inventory::add(g_bag, ITEM_SALVE, 1) && inventory::add(g_bag, ITEM_GLOW_MOSS, 1));
   p = look(COMBINE_METHOD_BREW, pup, ITEM_SALVE);
   CHECK(p.status == Status::Ok && p.species == SPECIES_PUPKIN);
   p = look(COMBINE_METHOD_BREW, pup, ITEM_SALVE, ITEM_GLOW_MOSS);
   CHECK(p.status == Status::Ok && p.species == SPECIES_CUBE);
   p = look(COMBINE_METHOD_BREW, pup, ITEM_GLOW_MOSS);
   CHECK(p.status == Status::Unfit && p.slot == 1);
   // an item in a record's slot, and records alone for a method with an item slot
   const Ingredient swapped[] = {ingredient_of(&g_bag, ITEM_SALVE), {&pup, 0, 0}};
   CHECK(preview(COMBINE_METHOD_BREW, swapped, 2).status == Status::BadInput);
   const monster::Record* const records[] = {&pix, &pup};
   CHECK(preview(COMBINE_METHOD_BREW, records, 2).status == Status::BadInput);
   // two slots share what there is of one item
   CHECK(look(COMBINE_METHOD_TWICE, pix, ITEM_SALVE, ITEM_SALVE).status == Status::NotEnough);
   CHECK(look(COMBINE_METHOD_TWICE, pix, ITEM_SALVE, ITEM_SALVE).slot == 2);
   CHECK(inventory::add(g_bag, ITEM_SALVE, 1));
   CHECK(look(COMBINE_METHOD_TWICE, pix, ITEM_SALVE, ITEM_SALVE).status == Status::Ok);
   const monster::Record* const alone[] = {&pix};
   CHECK(preview(COMBINE_METHOD_SOLO, alone, 1).species == SPECIES_GLIMMERWING);
}

/// A record with items: the reagent leaves the bag, the extra stays, the result holds what the base held.
void test_brew()
{
   reset();
   join(make(SPECIES_CUBE, kLow));
   join(make(SPECIES_PIXLET, kLow, ITEM_WARM_STONE));
   CHECK(inventory::add(g_bag, ITEM_ETHER, 2) && inventory::add(g_bag, ITEM_POINT_UP, 1));
   {
      const InputRef in[] = {party(1), item(ITEM_ETHER)};
      Combination c(g_state, g_party, &g_boxes, COMBINE_METHOD_BREW, in, 2, g_rng, &g_bag);
      CHECK(c.stage() == Stage::Ready && species_of(*c.input(0)) == SPECIES_PIXLET && c.input(1) == nullptr);
      CHECK(bond_of(c.record()) == kEtherBond && monster::get(c.record(), monster::RoleId{ROLE_PLUS}, 0) == 1);
      CHECK(inventory::count(g_bag, ITEM_ETHER) == 2);   // nothing leaves before it is placed
      CHECK(c.place() == Status::Ok && c.placed().from == From::Party && c.placed().index == 1);
   }
   CHECK(next_says("Owlseer drank Ether!"));
   CHECK(g_party.count == 2 && species_of(g_party.members[1]) == SPECIES_OWLSEER);
   CHECK(monster::get(g_party.members[1], Role::HeldItem) == ITEM_WARM_STONE);
   CHECK(inventory::count(g_bag, ITEM_ETHER) == 1 && inventory::count(g_bag, ITEM_WARM_STONE) == 0);
   // three of the reagent at a high level; the extra is needed but stays
   g_party.members[0] = make(SPECIES_PUPKIN, kHigh);
   CHECK(inventory::add(g_bag, ITEM_SALVE, kManySalve) && inventory::add(g_bag, ITEM_GLOW_MOSS, 1));
   {
      const InputRef in[] = {party(0), item(ITEM_SALVE), item(ITEM_GLOW_MOSS)};
      Combination c(g_state, g_party, &g_boxes, COMBINE_METHOD_BREW, in, 3, g_rng, &g_bag);
      CHECK(c.place() == Status::Ok);
   }
   CHECK(species_of(g_party.members[0]) == SPECIES_CUBE && inventory::count(g_bag, ITEM_SALVE) == 0);
   CHECK(inventory::count(g_bag, ITEM_GLOW_MOSS) == 1);
   while (next_says("Cube drank Salve!"))
   {
   }
}

/// Refusals with items: the messages name the item, and nothing changes; no bag holds nothing.
void test_brew_refused()
{
   reset();
   join(make(SPECIES_PUPKIN, kHigh));
   CHECK(inventory::add(g_bag, ITEM_SALVE, 1) && inventory::add(g_bag, ITEM_WARM_STONE, 1));
   {
      const InputRef in[] = {party(0), item(ITEM_SALVE)};
      const Combination c(g_state, g_party, &g_boxes, COMBINE_METHOD_BREW, in, 2, g_rng, &g_bag);
      CHECK(c.stage() == Stage::Refused && c.result().status == Status::NotEnough);
      CHECK(next_says("Pupkin needs more Salve."));
   }
   {
      const InputRef in[] = {party(0), item(ITEM_WARM_STONE)};
      const Combination c(g_state, g_party, &g_boxes, COMBINE_METHOD_BREW, in, 2, g_rng, &g_bag);
      CHECK(c.result().status == Status::Unfit && next_says("Warm Stone does not suit Pupkin."));
   }
   {
      const InputRef in[] = {party(0), item(ITEM_SALVE)};
      const Combination c(g_state, g_party, &g_boxes, COMBINE_METHOD_BREW, in, 2, g_rng);
      CHECK(c.result().status == Status::NotEnough && next_says("Pupkin needs more Salve."));
   }
   CHECK(g_party.count == 1 && inventory::count(g_bag, ITEM_SALVE) == 1);
   // the bag emptied between the check and the placement
   CHECK(inventory::add(g_bag, ITEM_SALVE, kManySalve - 1));
   const InputRef in[] = {party(0), item(ITEM_SALVE)};
   Combination c(g_state, g_party, &g_boxes, COMBINE_METHOD_BREW, in, 2, g_rng, &g_bag);
   CHECK(c.stage() == Stage::Ready && inventory::remove(g_bag, ITEM_SALVE, 1));
   CHECK(c.place() == Status::NotEnough && c.stage() == Stage::Ready && next_says("Pupkin needs more Salve."));
   CHECK(species_of(g_party.members[0]) == SPECIES_PUPKIN && inventory::count(g_bag, ITEM_SALVE) == kManySalve - 1);
}

/// Items alone give a record; the tool stays.
void test_distill()
{
   reset();
   CHECK(inventory::add(g_bag, ITEM_WARM_STONE, 1) && inventory::add(g_bag, ITEM_SALVE, 1));
   const InputRef in[] = {item(ITEM_WARM_STONE), item(ITEM_SALVE)};
   {
      const Combination c(g_state, g_party, &g_boxes, COMBINE_METHOD_DISTILL, in, 2, g_rng, &g_bag);
      CHECK(c.result().status == Status::NotEnough && next_says("Too little Salve."));
   }
   CHECK(inventory::add(g_bag, ITEM_SALVE, kDistillSalve));
   Combination c(g_state, g_party, &g_boxes, COMBINE_METHOD_DISTILL, in, 2, g_rng, &g_bag);
   CHECK(c.stage() == Stage::Ready && c.result().odds == kDistillOdds && c.result().level == kDistillLevel);
   CHECK(monster::get(c.record(), monster::RoleId{ROLE_PLUS}, 0) == kDistillPlus);
   CHECK(c.place() == Status::Ok && g_party.count == 1 && species_of(g_party.members[0]) == SPECIES_CUBE);
   CHECK(inventory::count(g_bag, ITEM_SALVE) == 1 && inventory::count(g_bag, ITEM_WARM_STONE) == 1);
}

/// An item before the record: the record's slot, its moves and its changes follow it, in the party and the boxes.
void test_drill()
{
   reset();
   join(make(SPECIES_PUPKIN, kHigh));
   const uint16_t boxed = storage::deposit(g_boxes, make(SPECIES_CUBE, kHigh));
   CHECK(inventory::add(g_bag, ITEM_DISC_TAP, 1));
   {
      const InputRef in[] = {item(ITEM_DISC_TAP), party(0)};
      Combination c(g_state, g_party, &g_boxes, COMBINE_METHOD_DRILL, in, 2, g_rng, &g_bag);
      CHECK(c.stage() == Stage::Ready && c.input(0) == nullptr && bond_of(*c.input(1)) == kDrillBond);
      CHECK(monster::get(c.record(), Role::Moves, 0) == monster::get(g_party.members[0], Role::Moves, 0));
      CHECK(bond_of(g_party.members[0]) == kFreshBond);   // written back only when it is placed
      CHECK(c.place() == Status::Ok);
   }
   CHECK(g_party.count == 2 && species_of(g_party.members[0]) == SPECIES_PUPKIN);
   CHECK(bond_of(g_party.members[0]) == kDrillBond && inventory::count(g_bag, ITEM_DISC_TAP) == 1);
   const InputRef in[] = {item(ITEM_DISC_TAP), {From::Storage, 0, boxed}};
   Combination c(g_state, g_party, &g_boxes, COMBINE_METHOD_DRILL, in, 2, g_rng, &g_bag);
   monster::Record rec{};
   CHECK(c.place() == Status::Ok && storage::read(g_boxes, boxed, rec) && bond_of(rec) == kDrillBond);
}

/// Three records with three fates; the consumed one's held item goes into the bag, or refuses without room.
void test_merge()
{
   reset();
   join(make(SPECIES_CUBE, kHigh, ITEM_SALVE));
   join(make(SPECIES_PUPKIN, kHigh, ITEM_ETHER));
   join(make(SPECIES_IMPLET, kHigh));
   CHECK(inventory::add(g_bag, ITEM_SALVE, kPlenty));
   const InputRef in[] = {party(0), party(1), party(2)};
   Combination c(g_state, g_party, &g_boxes, COMBINE_METHOD_MERGE, in, 3, g_rng, &g_bag);
   CHECK(c.stage() == Stage::Ready && c.place() == Status::NoRoom && c.stage() == Stage::Ready);
   CHECK(next_says("No room for Cube.") && bond_of(g_party.members[2]) == kFreshBond);
   CHECK(monster::get(g_party.members[0], Role::HeldItem) == ITEM_SALVE);
   CHECK(inventory::remove(g_bag, ITEM_SALVE, 1) && c.place() == Status::Ok);
   CHECK(g_party.count == 3 && inventory::count(g_bag, ITEM_SALVE) == kPlenty);
   CHECK(monster::get(g_party.members[0], Role::HeldItem) == 0);
   CHECK(bond_of(g_party.members[1]) == kFreshBond && bond_of(g_party.members[2]) == kHeirBond);
   CHECK(monster::get(g_party.members[1], Role::HeldItem) == ITEM_ETHER);
}

/// One record in, one out; a held item without a bag has nowhere to go.
void test_solo()
{
   reset();
   join(make(SPECIES_PIXLET, kHigh, ITEM_SALVE));
   const InputRef in[] = {party(0)};
   Combination bagless(g_state, g_party, &g_boxes, COMBINE_METHOD_SOLO, in, 1, g_rng);
   CHECK(bagless.place() == Status::NoRoom && species_of(g_party.members[0]) == SPECIES_PIXLET);
   Combination c(g_state, g_party, &g_boxes, COMBINE_METHOD_SOLO, in, 1, g_rng, &g_bag);
   CHECK(c.place() == Status::Ok && g_party.count == 1 && species_of(g_party.members[0]) == SPECIES_GLIMMERWING);
   CHECK(inventory::count(g_bag, ITEM_SALVE) == 1);
   // a full party: the result goes into the boxes with what the consumed box record held
   reset();
   while (g_party.count < monster::kLayout.party_size)
   {
      join(make(SPECIES_PUPKIN, kLow));
   }
   const uint16_t boxed = storage::deposit(g_boxes, make(SPECIES_PIXLET, kLow, ITEM_GLOW_MOSS));
   CHECK(inventory::add(g_bag, ITEM_ETHER, 1));
   const InputRef stored[] = {{From::Storage, 0, boxed}, item(ITEM_ETHER)};
   Combination b(g_state, g_party, &g_boxes, COMBINE_METHOD_BREW, stored, 2, g_rng, &g_bag);
   monster::Record rec{};
   CHECK(b.place() == Status::Ok && b.placed().from == From::Storage && storage::count(g_boxes) == 1);
   CHECK(storage::read(g_boxes, b.placed().index, rec) && species_of(rec) == SPECIES_OWLSEER);
   CHECK(monster::get(rec, Role::HeldItem) == ITEM_GLOW_MOSS);
   // a full party and full boxes: nothing changes, the held items neither
   reset();
   while (storage::deposit(g_boxes, make(SPECIES_CUBE, kLow)) != storage::kNoSlot)
   {
   }
   while (g_party.count < monster::kLayout.party_size)
   {
      join(make(SPECIES_PUPKIN, kLow));
   }
   CHECK(inventory::add(g_bag, ITEM_DISC_TAP, 1));
   const InputRef full[] = {item(ITEM_DISC_TAP), party(0)};
   Combination d(g_state, g_party, &g_boxes, COMBINE_METHOD_DRILL, full, 2, g_rng, &g_bag);
   CHECK(d.place() == Status::NoRoom && bond_of(g_party.members[0]) == kFreshBond);
}

/// The nursery keeps its changed record as the logic left it and lets the consumed one go.
void test_nursery()
{
   reset();
   nursery::clear();
   join(make(SPECIES_PIXLET, kLow));
   join(make(SPECIES_PUPKIN, kLow));
   join(make(SPECIES_CUBE, kLow));
   CHECK(nursery::deposit(g_party, 0) == nursery::Result::Ok && nursery::deposit(g_party, 0) == nursery::Result::Ok);
   bool found = false;
   for (int k = 0; k < kNurseryTries && !found; ++k)
   {
      found = nursery::check(g_state, g_party, g_rng);
   }
   CHECK(found && nursery::count() == 1);
   CHECK(nursery::record(0) != nullptr && bond_of(*nursery::record(0)) == kNestBond);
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

/// Answers the question and shows the texts to the end.
/// @param yes  the answer
/// @return the statement's result
int16_t answer(bool yes)
{
   g_yes = yes ? 1 : 0;
   int16_t r = script::combine::kCombineRunning;
   while (r == script::combine::kCombineRunning)
   {
      r = script::combine::poll();
   }
   return r;
}

/// `combine open` with item slots, and the statements that name items.
void test_port()
{
   reset();
   script::combine::attach(&g_state, &g_party, &g_boxes, &g_rng);
   script::combine::attach_bag(&g_bag);
   join(make(SPECIES_PUPKIN, kHigh));
   CHECK(inventory::add(g_bag, ITEM_GLOW_MOSS, 1) && inventory::add(g_bag, ITEM_SALVE, kPlenty));
   script::combine::open(COMBINE_METHOD_BREW);
   CHECK(g_option_count == 1 && pick(0) == script::combine::kCombineRunning);
   // the reagent's menu lists only what the slot takes; the extra's every item and Combine
   CHECK(g_option_count == 1 && says(g_options[0], "Salve") && pick(0) == script::combine::kCombineRunning);
   CHECK(g_option_count == 3 && says(g_options[0], "Glow Moss") && says(g_options[2], "Combine"));
   CHECK(pick(0) == script::combine::kCombineRunning && says(g_shown, "Pupkin + 3 Salve + Glow Moss -> Cube?"));
   CHECK(answer(false) == script::combine::kCombineBack && inventory::count(g_bag, ITEM_SALVE) == kPlenty);
   script::combine::open(COMBINE_METHOD_BREW);
   pick(0);
   pick(0);
   CHECK(pick(2) == script::combine::kCombineRunning && says(g_shown, "Pupkin + 3 Salve -> Pupkin?"));
   CHECK(answer(true) == script::combine::kCombineDone && says(g_shown, "Pupkin drank Salve!"));
   CHECK(inventory::count(g_bag, ITEM_SALVE) == kPlenty - kManySalve);
   // slots that take one item only are filled without a menu
   CHECK(inventory::add(g_bag, ITEM_WARM_STONE, 1));
   const int menus = g_menus;
   script::combine::open(COMBINE_METHOD_DISTILL);
   CHECK(g_menus == menus && says(g_shown, "Warm Stone + 2 Salve -> Cube?"));
   CHECK(answer(true) == script::combine::kCombineDone && inventory::count(g_bag, ITEM_SALVE) == 0);
   // a slot nothing in the bag fits ends the statement; too little of the only item says so
   script::combine::open(COMBINE_METHOD_BREW);
   CHECK(pick(0) == script::combine::kCombineBack);
   script::combine::open(COMBINE_METHOD_DISTILL);
   CHECK(answer(true) == script::combine::kCombineRefused && says(g_shown, "Too little Salve."));
   // the statements with party slots and item ids
   const uint16_t given[] = {0, ITEM_ETHER};
   using script::CombineOp;
   CHECK(script::combine::query_inputs(CombineOp::Status, COMBINE_METHOD_BREW, given, 2) ==
         static_cast<int32_t>(Status::NotEnough));
   g_party.members[0] = make(SPECIES_PIXLET, kLow);
   CHECK(inventory::add(g_bag, ITEM_ETHER, 1));
   CHECK(script::combine::query_inputs(CombineOp::Preview, COMBINE_METHOD_BREW, given, 2) == SPECIES_OWLSEER + 1);
   CHECK(script::combine::query_inputs(CombineOp::Fee, COMBINE_METHOD_BREW, given, 2) == kFeePerRecord + ITEM_ETHER);
   script::combine::run_inputs(COMBINE_METHOD_BREW, given, 2);
   CHECK(answer(true) == script::combine::kCombineDone && species_of(g_party.members[0]) == SPECIES_OWLSEER);
   CHECK(inventory::count(g_bag, ITEM_ETHER) == 0);
}

} // namespace

/// Runs every test.
/// @return 0 when all checks pass
int main()
{
   test_tables();
   test_previews();
   test_brew();
   test_brew_refused();
   test_distill();
   test_drill();
   test_merge();
   test_solo();
   test_nursery();
   test_port();
   std::printf("combine_ingredient_tests: %d checks, %d failures\n", g_checks, g_failures);
   return g_failures == 0 ? 0 : 1;
}
