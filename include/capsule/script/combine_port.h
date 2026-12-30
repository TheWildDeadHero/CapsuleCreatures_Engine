/// @file
/// The script port of combination (D-28 section 1, package B1): the statements `combine open NAME -> var(v);`,
/// `combine run NAME (<a>, <b>, ...) -> var(v);` and the queries `combine preview|status|fee NAME (<a>, <b>, ...)
/// -> var(v);` (capsule/script/data.h Op::Combine). The engine's defaults run a combine::Combination over the
/// State, party, boxes and stream given to attach() (src/script/script_combine.cpp): the inputs are picked from the
/// party through the text box's paged menu (script::menu), the result asked about ("A + B -> C?" with yes / no),
/// the moves picked through the menu when the method's chooser is the player's (random when the menus are off:
/// set_menus(false)), and the State's queued texts shown in the text box. A game replaces the file's functions by
/// defining them (link time). A program without battle data links src/script/script_combine_none.cpp (nothing
/// combines).
///
/// C9: `combine open` asks from the preview and draws only after yes (a random pick's result reads "?", an egg
/// delivery the eggs' name; egg inputs show the eggs' name): declining changes nothing, the stream included, so the
/// player cannot reroll a random pick by declining and opening again. The Fee query of a random pick is the highest
/// fee over its candidates (combine::Preview::fee).
///
/// Several results (capsule/combine/data.h ResultChooser): the player's come as a menu of the species ("?" for a random
/// pick). It comes before the question when nothing is left to draw (Back ends the statement), else after yes: the
/// draws are made then, so Back opens it again. `at N` names one of the results the preview lists (from 1), without a
/// menu: `combine run NAME (...) at N`, `combine option|fee NAME (...) at N`.
///
/// Item slots (capsule/combine/data.h SlotKind::Item) take from the bag given to attach_bag(): `combine open` lists the
/// bag's items the slot takes (a slot that must be filled and takes only one item is filled without a menu), and the
/// statements naming the inputs give an item's id (or its name) in the slot's place.
///
/// A method with `from_boxes` (kFromBoxes) also takes records out of the boxes given to attach(): `combine open` lists
/// them after the party's ("NAME, BOX"), and the statements naming the inputs give a storage slot as `box N`.
#pragma once

#include "capsule/battle/battle.h"
#include "capsule/core/random.h"
#include "capsule/inventory/bag.h"
#include "capsule/monster/monster.h"
#include "capsule/script/data.h"
#include "capsule/storage/storage.h"

#include <cstdint>

namespace capsule::script::combine
{

/// @name poll() results (the statement's variable)
///@{
inline constexpr int16_t kCombineRunning = -1;   ///< Still running (a menu, a question, texts).
inline constexpr int16_t kCombineBack = 0;       ///< The player backed out (or nothing is attached).
inline constexpr int16_t kCombineDone = 1;       ///< Combined.
inline constexpr int16_t kCombineRefused = 2;    ///< The method refused (or there was no room for the result).
///@}

/// Gives the defaults what a combination needs (a game calls it once they exist; no battle may run in the State
/// meanwhile).
/// @param lent   the State lent to the combinations, or nullptr (every statement answers kCombineBack / 0)
/// @param party  the player's party
/// @param boxes  the storage boxes, or nullptr
/// @param rng    the draws' stream (rng::gameplay)
void attach(battle::State* lent, monster::Party* party, storage::Storage* boxes, rng::Stream* rng);

/// Gives the defaults the bag the item slots take from (and consumed records' held items go into).
/// @param bag  the bag, or nullptr (it holds nothing)
void attach_bag(inventory::Bag* bag);

/// Whether the player picks moves through the menu (default true); false: a player chooser picks at random (the
/// fallback of a game without a menu).
/// @param on  menus on
void set_menus(bool on);

/// Starts the menu flow of a method (pick the inputs, preview, ask, then combine: its draws after yes).
/// @param method  method index (battle_ids.h COMBINE_METHOD_<NAME>)
void open(uint8_t method);

/// Starts a combination of given party members (no input menu, no question; the move picks when the chooser is the
/// player's).
/// @param method  method index
/// @param slots   party slots, in input order
/// @param count   how many
void run(uint8_t method, const uint8_t* slots, uint8_t count);

/// run() for a method with item slots.
/// @param method  method index
/// @param inputs  per slot, in input order: a party slot, or an item slot's item id
/// @param count   how many
void run_inputs(uint8_t method, const uint16_t* inputs, uint8_t count);

/// run_inputs() with a result chosen already (`at N`; no menu for it).
/// @param method  method index
/// @param inputs  per slot, in input order: a party slot, or an item slot's item id
/// @param count   how many
/// @param option  the result: a place among the ones the preview lists, from 1 (one that is not there, or whose
///                chance does not come true, refuses)
void run_option(uint8_t method, const uint16_t* inputs, uint8_t count, uint8_t option);

/// The inputs of a statement that takes some out of the storage boxes.
struct Given
{
   const uint16_t* inputs;   ///< Per slot, in input order: a party slot, a storage slot or an item id.
   uint8_t count;            ///< How many.
   uint8_t boxes;            ///< A bit per input that is a storage slot (input 0 the low bit).
   bool chosen;              ///< One of its results is named (`at N`).
   uint8_t option;           ///< Which one: a place among the ones the preview lists, from 1.
};

/// run_inputs() (or run_option()) with inputs out of the boxes.
/// @param method  method index (one without kFromBoxes answers kCombineBack)
/// @param given   the inputs
void run_given(uint8_t method, const Given& given);

/// query_inputs() (or query_option()) with inputs out of the boxes.
/// @param kind    Preview, Status, Fee, Options or Option
/// @param method  method index
/// @param given   the inputs
/// @return query()'s (or query_option()'s) answer
int32_t query_given(CombineOp kind, uint8_t method, const Given& given);

/// Polls the running statement (the VM calls it once per frame while it waits).
/// @return kCombineRunning, else the result
int16_t poll();

/// A query about given party members (no change, no draw).
/// @param kind    Preview, Status, Fee or Options
/// @param method  method index
/// @param slots   party slots, in input order
/// @param count   how many
/// @return Preview: the species + 1 (0: none, kCombineRandom: a random pick, or several to choose from); Status:
///         combine::Status; Fee: the fee; Options: how many results it may give
int32_t query(CombineOp kind, uint8_t method, const uint8_t* slots, uint8_t count);

/// query() for a method with item slots.
/// @param kind    Preview, Status, Fee or Options
/// @param method  method index
/// @param inputs  per slot, in input order: a party slot, or an item slot's item id
/// @param count   how many
/// @return query()'s answer
int32_t query_inputs(CombineOp kind, uint8_t method, const uint16_t* inputs, uint8_t count);

/// A query about one of the results a combination may give (no change, no draw).
/// @param kind    Option or Fee
/// @param method  method index
/// @param inputs  per slot, in input order: a party slot, or an item slot's item id
/// @param count   how many
/// @param option  the result: a place among the ones the preview lists, from 1
/// @return Option: its species + 1 (kCombineRandom: a random pick); Fee: its fee; 0 when it is not there
int32_t query_option(CombineOp kind, uint8_t method, const uint16_t* inputs, uint8_t count, uint8_t option);

} // namespace capsule::script::combine
