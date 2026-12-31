/// @file
/// The engine's default combine script port (capsule/script/combine_port.h, B1): `combine open` picks the inputs
/// from the party through the text box's paged menu (script::menu; "Combine" ends the picks once the method has
/// enough), asks "A + B -> C?" with yes / no from the preview, then (yes) builds the combine::Combination over the
/// attached State, lets the player pick the moves when the method's chooser is the player's (the candidates and
/// "Done"), then from each list the player chooses from ("NAME 30": an entry with its amount), places the result and
/// shows the State's queued texts (the logic's, the method's messages) one by one.
/// `combine run` skips the input menu and the question. A game replaces this file's functions by defining them.
/// A method whose results the player picks lists them in a menu ("?" for a random pick): before the question when the
/// preview leaves nothing to draw, else after yes, once the Combination made its draws.
/// An item slot lists the attached bag's items it takes; one that must be filled and takes a single item is filled
/// without a menu. The question shows an item with its quantity ("A + 3 B -> C?").
/// C9: the draws come only after yes (no reroll by declining); eggs show the eggs' name in the menu and question.
#include "capsule/script/combine_port.h"

#include "capsule/battle/data.h"
#include "capsule/combine/combine.h"
#include "capsule/combine/eggs.h"
#include "capsule/core/memory.h"
#include "capsule/script/menu.h"
#include "capsule/script/port.h"

#include <iterator>
#include <new>

namespace capsule::script::combine
{

namespace
{

namespace cb = capsule::combine;

/// Codes of the question line ("A + B + C -> D?") and of one shown text.
constexpr int kLineCodes = 128;
/// Text cells of one message box row: the default HAL port's box is 30 cells wide less its two frame cells
/// (script_port_hal.cpp kBoxW); the message port prints a row as given, so the shown lines are broken to it here.
constexpr int kBoxTextColumns = 28;
/// The menu entry that ends the picks.
constexpr uint8_t kCombineEntry = 0xFE;
/// The menu entry that ends the picks of moves or from a list.
constexpr uint8_t kDoneEntry = 0xFD;
/// Most entries of a menu (the party and Combine, the move candidates and Done).
constexpr int kMaxEntries = cb::kMaxCandidates + 1;
/// The base of a written quantity, and the digits of the highest one (16 bits).
constexpr uint32_t kDecimal = 10;
/// See kDecimal.
constexpr int kQuantityDigits = 5;
/// The joiners of the question and the menus' own options (the engine port's ASCII page, like menu::kMoreText).
constexpr auto kPlus = text::encode(" + ");
/// " -> ".
constexpr auto kArrow = text::encode(" -> ");
/// The question mark.
constexpr auto kAsk = text::encode("?");
/// Between a quantity and its item.
constexpr auto kSpace = text::encode(" ");
/// The option that ends the picks.
constexpr auto kCombineText = text::encode("Combine");
/// The option that ends the picks of moves or from a list.
constexpr auto kDoneText = text::encode("Done");
/// Between a boxed record's name and its box's.
constexpr auto kInBox = text::encode(", ");
/// The question's result while a random pick is not drawn yet (C9).
constexpr auto kUnknownText = text::encode("?");

/// Where the running statement stands.
enum class Step : uint8_t
{
   Idle,       ///< Nothing runs.
   Pick,       ///< The input menu is open.
   PickItem,   ///< The menu of an item slot is open.
   Ask,        ///< The question is typing.
   Answer,     ///< The yes / no is open.
   Results,    ///< The menu of the results is open.
   Choices,    ///< The menu of moves or of a list is open.
   Texts,      ///< The queued texts are shown.
   Finished,   ///< Over: the next poll answers the result.
};

/// The defaults' state: what attach() gave, the running Combination (built in place: no heap), the menus.
struct Port
{
   battle::State* lent;                                              ///< attach()'s State.
   monster::Party* party;                                            ///< The party.
   storage::Storage* boxes;                                          ///< The boxes.
   rng::Stream* rng;                                                 ///< The stream.
   inventory::Bag* bag;                                              ///< attach_bag()'s bag.
   alignas(cb::Combination) unsigned char combo[sizeof(cb::Combination)];   ///< The running Combination.
   menu::Paged menu;                                                 ///< The open menu.
   text::Code line[kLineCodes];                                      ///< The question / the text shown.
   cb::Option options[cb::kMaxOptions];                              ///< The results to choose from.
   uint8_t entries[kMaxEntries];                                     ///< Menu entry -> party slot / candidate.
   uint16_t picked[cb::kMaxInputs];                                  ///< The inputs picked (party / box slots, items).
   uint8_t boxes_picked;                                             ///< A bit per picked input out of the boxes.
   monster::Record copies[cb::kMaxInputs];                           ///< The boxed inputs a preview reads.
   uint8_t entry_count;                                              ///< Menu entries (an item menu: unused).
   int item_entries;                                                 ///< An item menu's items (0: another menu).
   uint8_t count;                                                    ///< Inputs picked.
   uint8_t method;                                                   ///< The method.
   uint8_t option_count;                                             ///< Results to choose from (0: none asked yet).
   uint8_t wanted;                                                   ///< The one chosen, from 1 (0: none yet).
   Step step;                                                        ///< Where it stands.
   bool live;                                                        ///< A Combination lives in combo.
   bool ask;                                                         ///< Open: ask before combining.
   bool menus_off;                                                   ///< set_menus(false).
   bool named;                                                       ///< The statement named the result (`at N`).
   bool shown;                                                       ///< Texts: a text is in the box.
   int16_t result;                                                   ///< The result once Finished.
   int16_t after_texts;                                              ///< Texts: the result after them.
};

/// The state (zero at start-up; EWRAM on the GBA: not speed-critical).
CAPSULE_EWRAM_BSS Port g;

/// The running Combination.
/// @return it (g.live must be true)
cb::Combination& running()
{
   return *std::launder(reinterpret_cast<cb::Combination*>(g.combo));
}

/// Ends the running Combination (nothing is placed unless place() ran).
void drop()
{
   if (g.live)
   {
      running().~Combination();
      g.live = false;
   }
}

/// Ends the statement.
/// @param result  its result
void finish(int16_t result)
{
   drop();
   port::close_message();
   g.result = result;
   g.step = Step::Finished;
}

/// Appends codes to the line (up to its end).
/// @param at     where the line ends now (moved)
/// @param codes  text ending with kCodeEnd, or nullptr
void append(int& at, const text::Code* codes)
{
   for (int k = 0; codes != nullptr && codes[k] != text::kCodeEnd && at < kLineCodes - 1; ++k)
   {
      g.line[at++] = codes[k];
   }
   g.line[at] = text::kCodeEnd;
}

/// Breaks the line at its spaces so that no row is wider than the message box (a word wider than a row stays whole;
/// escapes count as one cell each, which only breaks earlier).
void wrap_line()
{
   int column = 0;        // cells on the current row
   int last_space = -1;   // the current row's last space, or -1
   for (int k = 0; k < kLineCodes && g.line[k] != text::kCodeEnd; ++k)
   {
      const text::Code c = g.line[k];
      if (c == text::kCodeNewline || c == text::kCodePageBreak)
      {
         column = 0;
         last_space = -1;
         continue;
      }
      if (c == text::kCodeSpace)
      {
         last_space = k;
      }
      ++column;
      if (column > kBoxTextColumns && last_space >= 0)
      {
         // the row ends at its last space: what follows the space starts the next row
         g.line[last_space] = text::kCodeNewline;
         column = k - last_space;
         last_space = -1;
      }
   }
}

/// A record's name on screen: its species' name (C9: an egg's is the eggs' name, never its species).
/// @param rec  the record
/// @return its name, or nullptr
const text::Code* species_name(const monster::Record& rec)
{
   if (cb::is_egg(rec))
   {
      return cb::egg_name();
   }
   const uint16_t sp = battle::find_species(AssetKey{monster::get(rec, monster::Role::SpeciesKey)});
   return sp < battle::kData.species_count ? battle::kData.species[sp].name : nullptr;
}

/// A species' name.
/// @param species  species index, or combine::kNoSpecies (not drawn yet)
/// @return its name, or "?"
const text::Code* name_or_unknown(uint16_t species)
{
   return species < battle::kData.species_count ? battle::kData.species[species].name : kUnknownText.codes;
}

/// What the question names as the result (C9): the eggs' name for a method delivering eggs, "?" for a random pick
/// (its draw comes after yes), else the species the player chose or the preview gives.
/// @param p  the preview of the picked inputs
/// @return the name, or nullptr
const text::Code* result_name(const cb::Preview& p)
{
   const cb::MethodData* m = cb::method_at(g.method);
   if (m != nullptr && m->delivery == cb::Delivery::Egg && cb::egg_name() != nullptr)
   {
      return cb::egg_name();
   }
   return name_or_unknown(g.wanted != 0 ? g.options[g.wanted - 1].species : p.species);
}

/// Whether an input is one out of the boxes.
/// @param boxes  a bit per input
/// @param k      the input
/// @return true when it is
bool boxed(uint8_t boxes, uint8_t k)
{
   return (boxes >> k & 1u) != 0;
}

/// Whether the method takes records out of the boxes.
/// @param method  method index
/// @return true when it does (and there are boxes)
bool takes_boxed(uint8_t method)
{
   const cb::MethodData* m = cb::method_at(method);
   return g.boxes != nullptr && m != nullptr && (m->flags & cb::kFromBoxes) != 0;
}

/// The boxed records the player may still pick, in slot order.
/// @param index  which one
/// @param total  receives how many there are, or nullptr
/// @return its storage slot (storage::kNoSlot past the last)
uint16_t boxed_slot(int index, int* total)
{
   uint16_t found = storage::kNoSlot;
   int seen = 0;
   for (int slot = 0; takes_boxed(g.method) && slot < storage::slot_count(); ++slot)
   {
      bool free = storage::used(*g.boxes, slot);
      for (uint8_t k = 0; k < g.count && free; ++k)
      {
         free = !boxed(g.boxes_picked, k) || g.picked[k] != slot;
      }
      if (free && seen++ == index)
      {
         found = static_cast<uint16_t>(slot);
      }
   }
   if (total != nullptr)
   {
      *total = seen;
   }
   return found;
}

/// Copies a name into a menu option.
/// @param name  the name, or nullptr
/// @param out   room codes
/// @param room  how many codes it has
void option(const text::Code* name, text::Code* out, int room = menu::kOptionCodes)
{
   int k = 0;
   for (; name != nullptr && name[k] != text::kCodeEnd && k < room - 1; ++k)
   {
      out[k] = name[k];
   }
   out[k] = text::kCodeEnd;
}

/// Appends text to a menu option.
/// @param more  the text, or nullptr
/// @param out   the option (what does not fit is left out)
void option_append(const text::Code* more, text::Code* out)
{
   int at = 0;
   while (out[at] != text::kCodeEnd)
   {
      ++at;
   }
   option(more, out + at, menu::kOptionCodes - at);
}

/// Whether an input slot of a method takes an item.
/// @param method  method index
/// @param slot    input slot
/// @return false for a record's slot
bool item_slot(uint8_t method, uint8_t slot)
{
   const cb::SlotData* data = cb::slot_at(method, slot);
   return data != nullptr && data->kind == cb::SlotKind::Item;
}

/// An item's name.
/// @param item  item id
/// @return its name, or nullptr
const text::Code* item_name(uint16_t item)
{
   return item < battle::kData.item_count ? battle::kData.items[item].name : nullptr;
}

/// The bag's items the slot being picked takes, in pocket order (each once).
/// @param index  which one
/// @param total  receives how many there are, or nullptr
/// @return its id (0 past the last)
uint16_t bag_item(int index, int* total)
{
   const cb::SlotData* slot = cb::slot_at(g.method, g.count);
   uint16_t found = 0;
   int seen = 0;
   for (uint8_t p = 0; g.bag != nullptr && p < inventory::kInventory.pocket_count; ++p)
   {
      int used = 0;
      const inventory::BagSlot* slots = inventory::pocket_slots(*g.bag, p, used);
      for (int k = 0; k < used; ++k)
      {
         const uint16_t item = slots[k].item;
         // a store is not the bag, and a pocket of many stacks names an item once
         bool listed = inventory::item_pocket(item) == p && cb::slot_takes(*slot, item);
         for (int j = 0; j < k && listed; ++j)
         {
            listed = slots[j].item != item;
         }
         if (listed && seen++ == index)
         {
            found = item;
         }
      }
   }
   if (total != nullptr)
   {
      *total = seen;
   }
   return found;
}

/// The item menu's entry texts.
/// @param index  entry
/// @param out    its option text
void fill_items(int index, text::Code* out)
{
   option(index < g.item_entries ? item_name(bag_item(index, nullptr)) : kCombineText.codes, out);
}

/// Writes a number's digits.
/// @param value        the number (16 bits)
/// @param[out] digits  kQuantityDigits + 1 codes, written into their end
/// @return the first digit
int write_number(uint32_t value, text::Code* digits)
{
   int first = kQuantityDigits;
   digits[first] = text::kCodeEnd;
   do
   {
      digits[--first] = static_cast<text::Code>('0' + value % kDecimal);
      value /= kDecimal;
   } while (value > 0 && first > 0);
   return first;
}

/// Appends a number to the line.
/// @param at     where the line ends now (moved)
/// @param value  the number (16 bits)
void append_number(int& at, uint32_t value)
{
   text::Code digits[kQuantityDigits + 1] = {};
   const int first = write_number(value, digits);
   append(at, digits + first);
}

/// The input menu's entry texts.
/// @param index  entry
/// @param out    its option text
void fill_pick(int index, text::Code* out)
{
   if (index >= g.entry_count)
   {
      // a boxed record: "NAME, BOX"
      const uint16_t slot = boxed_slot(index - g.entry_count, nullptr);
      monster::Record rec{};
      option(storage::read(*g.boxes, slot, rec) ? species_name(rec) : nullptr, out);
      option_append(kInBox.codes, out);
      option_append(storage::box_name(storage::box_of(slot)), out);
      return;
   }
   const uint8_t e = g.entries[index];
   option(e == kCombineEntry ? kCombineText.codes : species_name(g.party->members[e]), out);
}

/// A name of one of the battle's tables, by an entry's number.
/// @param table   the table (each row has a name)
/// @param count   its rows
/// @param number  the number (1: the first row)
/// @return the name, or nullptr past the end
template <typename Row>
const text::Code* row_name(const Row* table, int count, int number)
{
   return number >= 1 && number <= count ? table[number - 1].name : nullptr;
}

/// What a list's entry is called.
/// @param list    the list
/// @param number  the entry's number (its value, or its place from 1)
/// @return its name, or nullptr (its number is shown)
const text::Code* entry_name(const cb::ListData& list, int number)
{
   const battle::BattleData& data = battle::kData;
   switch (list.name_kind)
   {
   case cb::ListNames::Texts:
      return number >= 1 && number <= list.name_count ? list.names[number - 1] : nullptr;
   case cb::ListNames::Moves:
      return row_name(data.moves, data.move_count, number);
   case cb::ListNames::Passives:
      return row_name(data.passives, data.passive_count, number);
   case cb::ListNames::Items:
      return row_name(data.items, data.item_count, number + 1);   // the item 0 is "none"
   case cb::ListNames::Species:
      return row_name(data.species, data.species_count, number);
   case cb::ListNames::Types:
      return row_name(data.types, data.type_count, number);
   default:
      return nullptr;
   }
}

/// Adds a space (after something) and a number to an option.
/// @param value  the number (16 bits)
/// @param out    the option (what does not fit is left out)
void option_number(uint32_t value, text::Code* out)
{
   text::Code digits[kQuantityDigits + 1] = {};
   const text::Code* const parts[] = {kSpace.codes, digits + write_number(value, digits)};
   int at = 0;
   while (out[at] != text::kCodeEnd)
   {
      ++at;
   }
   for (int p = at > 0 ? 0 : 1; p < static_cast<int>(std::size(parts)); ++p)
   {
      for (int k = 0; parts[p][k] != text::kCodeEnd && at < menu::kOptionCodes - 1; ++k)
      {
         out[at++] = parts[p][k];
      }
   }
   out[at] = text::kCodeEnd;
}

/// The entry texts of the menu of moves or of a list ("NAME 30" where the entries have an amount).
/// @param index  entry
/// @param out    its option text
void fill_choices(int index, text::Code* out)
{
   const uint8_t e = g.entries[index];
   if (e == kDoneEntry)
   {
      option(kDoneText.codes, out);
      return;
   }
   const uint16_t value = running().candidate(e);
   const cb::ListData* list = running().list();
   if (list == nullptr)
   {
      option(value < battle::kData.move_count ? battle::kData.moves[value].name : nullptr, out);
      return;
   }
   const int number = value + (list->entries == cb::ListEntries::Places ? 1 : 0);
   const text::Code* name = entry_name(*list, number);
   option(name, out);
   if (name == nullptr)
   {
      option_number(static_cast<uint32_t>(number), out);
   }
   if ((list->flags & cb::kListAmounts) != 0)
   {
      option_number(running().candidate_amount(e), out);
   }
}

/// The result menu's entry texts.
/// @param index  entry
/// @param out    its option text
void fill_results(int index, text::Code* out)
{
   option(name_or_unknown(g.options[index].species), out);
}

/// Opens the menu of g.options.
/// @param count  how many there are
void open_results(uint8_t count)
{
   g.option_count = count;
   menu::open(g.menu, count, fill_results);
   g.step = Step::Results;
}

/// Shows the State's queued texts, then ends with a result.
/// @param result  the result after them
void texts_then(int16_t result)
{
   g.after_texts = result;
   g.shown = false;
   g.step = Step::Texts;
}

/// Places the result; then the texts.
void place_now()
{
   const cb::Status st = running().place();
   texts_then(st == cb::Status::Ok ? kCombineDone : kCombineRefused);
}

/// Opens the menu of moves or of a list: the candidates not chosen yet, then Done.
void open_choices()
{
   cb::Combination& c = running();
   g.entry_count = 0;
   for (uint8_t k = 0; k < c.candidate_count() && g.entry_count < kMaxEntries - 1; ++k)
   {
      if (!c.chosen(k))
      {
         g.entries[g.entry_count++] = k;
      }
   }
   g.entries[g.entry_count++] = kDoneEntry;
   menu::open(g.menu, g.entry_count, fill_choices);
   g.step = Step::Choices;
}

/// The results after the draws: the one chosen already, else the menu (a weighted draw without menus).
/// @return false while the menu is open, or when the chosen one did not come (refused)
bool settle_result()
{
   cb::Combination& c = running();
   if (g.wanted != 0)
   {
      if (!c.choose_result(c.find_result(g.options[g.wanted - 1])))
      {
         texts_then(kCombineRefused);
         return false;
      }
      return true;
   }
   if (g.menus_off)
   {
      c.choose_result_random();
      return true;
   }
   for (uint8_t k = 0; k < c.result_count(); ++k)
   {
      g.options[k] = c.result_at(k);
   }
   open_results(c.result_count());
   return false;
}

/// After the player said yes (or without a question): the choice of the result, the move picks, else the placement.
void go_on()
{
   cb::Combination& c = running();
   if (c.stage() == cb::Stage::Offered && !settle_result())
   {
      return;
   }
   if (c.stage() == cb::Stage::Refused)
   {
      texts_then(kCombineRefused);   // the logic refused the chosen result
      return;
   }
   if (c.stage() == cb::Stage::Choosing)
   {
      if (g.menus_off)
      {
         c.choose_random();   // the fallback without a menu
      }
      else
      {
         open_choices();
         return;
      }
   }
   place_now();
}

/// Builds the Combination of the picked inputs (its draws happen here): refused (its texts), else on.
void build_combination()
{
   cb::InputRef refs[cb::kMaxInputs] = {};
   for (uint8_t k = 0; k < g.count; ++k)
   {
      refs[k] = cb::InputRef{item_slot(g.method, k)      ? cb::From::Bag
                             : boxed(g.boxes_picked, k) ? cb::From::Storage
                                                        : cb::From::Party,
                             0, g.picked[k]};
   }
   ::new (static_cast<void*>(g.combo)) cb::Combination(*g.lent, *g.party, g.boxes, g.method, refs, g.count, *g.rng,
                                                       g.bag);
   g.live = true;
   if (running().stage() == cb::Stage::Refused)
   {
      texts_then(kCombineRefused);
      return;
   }
   go_on();
}

/// The inputs as a preview takes them.
/// @param method    method index
/// @param picked    party slots, storage slots and item ids, in input order
/// @param count     how many (at most kMaxInputs)
/// @param boxes     a bit per input that is a storage slot (copied into g.copies)
/// @param[out] out  the ingredients (kMaxInputs)
/// @return false for a party slot without a member or an empty storage slot
bool gather(uint8_t method, const uint16_t* picked, uint8_t count, uint8_t boxes, cb::Ingredient* out)
{
   for (uint8_t k = 0; k < count; ++k)
   {
      if (item_slot(method, k))
      {
         out[k] = cb::ingredient_of(g.bag, picked[k]);
      }
      else if (boxed(boxes, k))
      {
         if (!takes_boxed(method) || !storage::read(*g.boxes, picked[k], g.copies[k]))
         {
            return false;
         }
         out[k] = cb::Ingredient{&g.copies[k], 0, 0};
      }
      else if (picked[k] < g.party->count)
      {
         out[k] = cb::Ingredient{&g.party->members[picked[k]], 0, 0};
      }
      else
      {
         return false;
      }
   }
   return true;
}

/// Whether the player picks among results that need no draw (the menu may come before anything happens).
/// @param p  the preview, its results in g.options
/// @return true when they do
bool settled_choice(const cb::Preview& p)
{
   const cb::MethodData* m = cb::method_at(g.method);
   bool settled = m != nullptr && m->result_chooser == cb::ResultChooser::Player && p.options > 1;
   for (uint8_t k = 0; k < p.options; ++k)
   {
      settled = settled && !g.options[k].chance && g.options[k].species != cb::kNoSpecies;
   }
   return settled;
}

/// The picked inputs: the menu of the results (the player's, nothing left to draw) and the question first (open),
/// else the Combination at once.
///
/// C9: the question comes from the preview (no draw): a random pick reads "?", an egg delivery the eggs' name, and
/// the Combination with its draws is built only after yes. Declining leaves the stream as it was, so opening the
/// statement again with the same inputs gives the same draw: the player cannot reroll by saying no. A preview that
/// does not combine builds the Combination at once for its refusal texts (no draw is made before a refusal).
void start_combination()
{
   cb::Ingredient given[cb::kMaxInputs] = {};
   uint16_t quantities[cb::kMaxInputs] = {};
   const bool there = gather(g.method, g.picked, g.count, g.boxes_picked, given);
   const cb::Preview p = cb::preview(g.method, given, there ? g.count : uint8_t{0}, quantities, g.options);
   if (g.named && p.status == cb::Status::Ok && (g.wanted == 0 || g.wanted > p.options))
   {
      texts_then(kCombineRefused);   // no such result
      return;
   }
   if (g.wanted == 0 && !g.menus_off && p.status == cb::Status::Ok && settled_choice(p))
   {
      open_results(p.options);
      return;
   }
   if (!g.ask || p.status != cb::Status::Ok)
   {
      build_combination();
      return;
   }
   // "A + B -> C?"
   int at = 0;
   g.line[0] = text::kCodeEnd;
   for (uint8_t k = 0; k < g.count; ++k)
   {
      if (k > 0)
      {
         append(at, kPlus.codes);
      }
      if (item_slot(g.method, k) && quantities[k] > 1)
      {
         append_number(at, quantities[k]);
         append(at, kSpace.codes);
      }
      append(at, item_slot(g.method, k) ? item_name(g.picked[k]) : species_name(*given[k].record));
   }
   append(at, kArrow.codes);
   append(at, result_name(p));
   append(at, kAsk.codes);
   wrap_line();
   port::message(g.line);
   g.step = Step::Ask;
}

/// Opens the item menu of the slot being picked: the bag's items it takes, and Combine once the method has enough.
/// @param optional  the method has enough inputs already
/// @return false when there is nothing to show
bool open_items(bool optional)
{
   bag_item(0, &g.item_entries);
   const int total = g.item_entries + (optional ? 1 : 0);
   if (total == 0)
   {
      return false;
   }
   menu::open(g.menu, total, fill_items);
   g.step = Step::PickItem;
   return true;
}

/// Opens the input menu: the members not picked yet, Combine once the method has enough, then the boxed records of a
/// method that takes them.
void open_pick()
{
   const cb::MethodData* m = cb::method_at(g.method);
   while (item_slot(g.method, g.count) && g.count < m->min_inputs && cb::slot_at(g.method, g.count)->item_count == 1)
   {
      // it takes this one item only: nothing to choose (too few of it: the method's message says so)
      g.picked[g.count] = cb::kCombine.items[cb::slot_at(g.method, g.count)->first_item];
      ++g.count;
   }
   if (g.count >= m->max_inputs)
   {
      start_combination();
      return;
   }
   if (item_slot(g.method, g.count))
   {
      if (!open_items(g.count >= m->min_inputs))
      {
         finish(kCombineBack);   // the bag has nothing the slot takes
      }
      return;
   }
   g.entry_count = 0;
   for (uint8_t s = 0; s < g.party->count && g.entry_count < kMaxEntries - 1; ++s)
   {
      bool taken = false;
      for (uint8_t k = 0; k < g.count; ++k)
      {
         taken = taken || (!item_slot(g.method, k) && !boxed(g.boxes_picked, k) && g.picked[k] == s);
      }
      if (!taken)
      {
         g.entries[g.entry_count++] = s;
      }
   }
   if (g.count >= m->min_inputs)
   {
      g.entries[g.entry_count++] = kCombineEntry;
   }
   int in_boxes = 0;
   boxed_slot(0, &in_boxes);
   if (g.entry_count + in_boxes == 0)
   {
      finish(kCombineBack);
      return;
   }
   menu::open(g.menu, g.entry_count + in_boxes, fill_pick);
   g.step = Step::Pick;
}

/// After a pick: the next slot's menu, else the question.
/// @param done  the player ended the picks
void go_on_picking(bool done)
{
   if (done)
   {
      start_combination();
   }
   else
   {
      open_pick();   // a method with every input goes on by itself
   }
}

/// Shows the next queued text, or ends.
/// @return true while texts are shown
bool next_text()
{
   battle::Event e{};
   while (battle::pop_event(*g.lent, e))
   {
      if (battle::format_text(*g.lent, e, g.line, kLineCodes))
      {
         wrap_line();
         port::message(g.line);
         g.shown = true;
         return true;
      }
   }
   return false;
}

/// Whether a method can run here (attached, an immediate method).
/// @param method  method index
/// @return true when it can
bool usable(uint8_t method)
{
   const cb::MethodData* m = cb::method_at(method);
   // C9: a nursery method runs in the nursery only (its question would name a result the combination refuses)
   return g.lent != nullptr && g.party != nullptr && g.rng != nullptr && m != nullptr &&
          m->kind == cb::MethodKind::Immediate;
}

/// Starts a statement.
/// @param method  method index
/// @param ask     whether the question comes first
void begin(uint8_t method, bool ask)
{
   if (g.live || g.step != Step::Idle)
   {
      drop();   // a statement left running: it ends here
   }
   g.method = method;
   g.ask = ask;
   g.count = 0;
   g.boxes_picked = 0;
   g.wanted = 0;
   g.named = false;
   g.result = kCombineBack;
   g.step = Step::Finished;
}

/// Combines the inputs a statement gives (after begin()).
/// @param method  method index
/// @param inputs  per slot, in input order: a party slot, or an item slot's item id
/// @param count   how many
void run_picked(uint8_t method, const uint16_t* inputs, uint8_t count)
{
   if (!usable(method) || inputs == nullptr || count > cb::kMaxInputs)
   {
      return;
   }
   for (uint8_t k = 0; k < count; ++k)
   {
      g.picked[k] = inputs[k];
   }
   g.count = count;
   start_combination();
}

/// A query about given inputs (query_inputs(), query_given()).
/// @param kind    Preview, Status, Fee or Options
/// @param method  method index
/// @param inputs  the inputs
/// @param count   how many
/// @param boxes   a bit per input that is a storage slot
/// @return the answer
int32_t query_of(CombineOp kind, uint8_t method, const uint16_t* inputs, uint8_t count, uint8_t boxes)
{
   if (g.party == nullptr || inputs == nullptr || count > cb::kMaxInputs)
   {
      return 0;
   }
   cb::Ingredient given[cb::kMaxInputs] = {};
   if (!gather(method, inputs, count, boxes, given))
   {
      return kind == CombineOp::Status ? static_cast<int32_t>(cb::Status::BadInput) : 0;
   }
   const cb::Preview p = cb::preview(method, given, count);
   switch (kind)
   {
   case CombineOp::Options:
      return p.options;
   case CombineOp::Status:
      return static_cast<int32_t>(p.status);
   case CombineOp::Fee:
      return p.status == cb::Status::Ok ? p.fee : 0;
   default:
      if (p.status != cb::Status::Ok)
      {
         return 0;
      }
      return p.species != cb::kNoSpecies ? int32_t{p.species} + 1 : kCombineRandom;
   }
}

/// A query about one of the results (query_option(), query_given()).
/// @param kind    Option or Fee
/// @param method  method index
/// @param inputs  the inputs
/// @param count   how many
/// @param boxes   a bit per input that is a storage slot
/// @param option  the result, from 1
/// @return the answer
int32_t query_option_of(CombineOp kind, uint8_t method, const uint16_t* inputs, uint8_t count, uint8_t boxes,
                        uint8_t option)
{
   cb::Ingredient given[cb::kMaxInputs] = {};
   if (g.party == nullptr || inputs == nullptr || count > cb::kMaxInputs || !gather(method, inputs, count, boxes, given))
   {
      return 0;
   }
   cb::Option options[cb::kMaxOptions] = {};
   const cb::Preview p = cb::preview(method, given, count, nullptr, options);
   if (option == 0 || option > p.options)
   {
      return 0;
   }
   const cb::Option& o = options[option - 1];
   if (kind == CombineOp::Fee)
   {
      return o.fee;
   }
   return o.species != cb::kNoSpecies ? int32_t{o.species} + 1 : kCombineRandom;
}

} // namespace

void attach(battle::State* lent, monster::Party* party, storage::Storage* boxes, rng::Stream* rng)
{
   g.lent = lent;
   g.party = party;
   g.boxes = boxes;
   g.rng = rng;
}

void attach_bag(inventory::Bag* bag)
{
   g.bag = bag;
}

void set_menus(bool on)
{
   g.menus_off = !on;
}

void open(uint8_t method)
{
   begin(method, true);
   if (usable(method))
   {
      open_pick();
   }
}

void run(uint8_t method, const uint8_t* slots, uint8_t count)
{
   uint16_t inputs[cb::kMaxInputs] = {};
   for (uint8_t k = 0; slots != nullptr && k < count && k < cb::kMaxInputs; ++k)
   {
      inputs[k] = slots[k];
   }
   run_inputs(method, slots != nullptr ? inputs : nullptr, count);
}

void run_inputs(uint8_t method, const uint16_t* inputs, uint8_t count)
{
   begin(method, false);
   run_picked(method, inputs, count);
}

void run_option(uint8_t method, const uint16_t* inputs, uint8_t count, uint8_t option)
{
   begin(method, false);
   g.named = true;
   g.wanted = option;
   run_picked(method, inputs, count);
}

void run_given(uint8_t method, const Given& given)
{
   begin(method, false);
   if (given.boxes != 0 && !takes_boxed(method))
   {
      return;
   }
   g.boxes_picked = given.boxes;
   g.named = given.chosen;
   g.wanted = given.chosen ? given.option : uint8_t{0};
   run_picked(method, given.inputs, given.count);
}

int16_t poll()
{
   switch (g.step)
   {
   case Step::PickItem:
   {
      const int32_t a = menu::poll(g.menu);
      if (a == menu::kWaiting)
      {
         return kCombineRunning;
      }
      if (a == menu::kBack)
      {
         finish(kCombineBack);
         break;
      }
      const bool combine_now = a >= g.item_entries;
      if (!combine_now)
      {
         g.picked[g.count] = bag_item(a, nullptr);
         ++g.count;
      }
      go_on_picking(combine_now);
      return g.step == Step::Finished ? g.result : kCombineRunning;
   }
   case Step::Pick:
   {
      const int32_t a = menu::poll(g.menu);
      if (a == menu::kWaiting)
      {
         return kCombineRunning;
      }
      if (a == menu::kBack)
      {
         finish(kCombineBack);
         break;
      }
      if (a >= g.entry_count)
      {
         const uint16_t slot = boxed_slot(static_cast<int>(a - g.entry_count), nullptr);
         g.boxes_picked = static_cast<uint8_t>(g.boxes_picked | 1u << g.count);
         g.picked[g.count++] = slot;
         go_on_picking(false);
         return g.step == Step::Finished ? g.result : kCombineRunning;
      }
      const uint8_t e = g.entries[a];
      if (e != kCombineEntry)
      {
         g.picked[g.count++] = e;
      }
      go_on_picking(e == kCombineEntry);
      return g.step == Step::Finished ? g.result : kCombineRunning;
   }
   case Step::Ask:
      if (port::message_busy())
      {
         return kCombineRunning;
      }
      port::yesno_open();
      g.step = Step::Answer;
      return kCombineRunning;
   case Step::Answer:
   {
      const int8_t a = port::yesno_poll();
      if (a < 0)
      {
         return kCombineRunning;
      }
      if (a == 0)
      {
         finish(kCombineBack);   // no: nothing changes (no draw was made)
         break;
      }
      build_combination();   // C9: its draws only now
      return kCombineRunning;
   }
   case Step::Results:
   {
      const int32_t a = menu::poll(g.menu);
      if (a == menu::kWaiting)
      {
         return kCombineRunning;
      }
      if (a == menu::kBack)
      {
         if (!g.live)
         {
            finish(kCombineBack);   // nothing happened yet
            break;
         }
         open_results(g.option_count);   // the draws are made: backing out would be a way to draw again
         return kCombineRunning;
      }
      g.wanted = static_cast<uint8_t>(a + 1);
      if (g.live)
      {
         go_on();
      }
      else
      {
         start_combination();
      }
      return kCombineRunning;
   }
   case Step::Choices:
   {
      const int32_t a = menu::poll(g.menu);
      if (a == menu::kWaiting)
      {
         return kCombineRunning;
      }
      cb::Combination& c = running();
      if (a == menu::kBack || g.entries[a] == kDoneEntry)
      {
         c.done_choosing();
      }
      else
      {
         c.choose(g.entries[a]);
      }
      if (c.stage() == cb::Stage::Choosing)
      {
         open_choices();
      }
      else
      {
         place_now();
      }
      return kCombineRunning;
   }
   case Step::Texts:
      if (g.shown && port::message_busy())
      {
         return kCombineRunning;
      }
      if (g.shown && !port::button())
      {
         return kCombineRunning;   // the text waits for a button, as msgbox does
      }
      g.shown = false;
      if (next_text())
      {
         return kCombineRunning;
      }
      finish(g.after_texts);
      break;
   default:
      break;
   }
   g.step = Step::Idle;
   return g.result;
}

int32_t query(CombineOp kind, uint8_t method, const uint8_t* slots, uint8_t count)
{
   uint16_t inputs[cb::kMaxInputs] = {};
   for (uint8_t k = 0; slots != nullptr && k < count && k < cb::kMaxInputs; ++k)
   {
      inputs[k] = slots[k];
   }
   return query_inputs(kind, method, slots != nullptr ? inputs : nullptr, count);
}

int32_t query_inputs(CombineOp kind, uint8_t method, const uint16_t* inputs, uint8_t count)
{
   return query_of(kind, method, inputs, count, 0);
}

int32_t query_option(CombineOp kind, uint8_t method, const uint16_t* inputs, uint8_t count, uint8_t option)
{
   return query_option_of(kind, method, inputs, count, 0, option);
}

int32_t query_given(CombineOp kind, uint8_t method, const Given& given)
{
   return given.chosen ? query_option_of(kind, method, given.inputs, given.count, given.boxes, given.option)
                       : query_of(kind, method, given.inputs, given.count, given.boxes);
}

} // namespace capsule::script::combine
