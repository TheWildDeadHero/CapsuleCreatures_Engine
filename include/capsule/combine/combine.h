/// @file
/// Combination (D-28 section 1, package B1): N records go in, the method's rules pick a result species, the
/// `on combine` effect logic builds the result record and the engine delivers it. The rules are the manifest's
/// (capsule/combine/data.h, tools/battlec/combine.py); this module evaluates them.
///
/// - preview() runs a method's checks and result rules on records without their random parts (nothing changes, no
///   draw): the menus' and the studio's "A + B -> C". A random pick answers its group instead of a species, and
///   (C9) the highest fee over the group's candidates its where holds for (the level stays the expression's without
///   a result species).
/// - Combination is a scope over a State the game lends (as growth::Change): it checks the inputs (count, each
///   slot's requirement, the odds), picks the result (random picks draw from the stream given), makes the result
///   record (battle::make_monster() at the level expression's level), runs the `on combine` handlers of the game's
///   global rules in a field context (the result as battler 0, the inputs' copies as battlers 1..N: read only; role
///   writes and the inherit primitives write the result's record; a handler that fails or blocks refuses the
///   combination), gathers the moves of the method's sources and lets its chooser pick them (Stage::Choosing waits
///   for the player's picks when the chooser is the player's and there are more candidates than it takes). place()
///   then delivers the result (into the party slot of the first consumed party input, else the party's end, else
///   the storage boxes) and only after that removes the consumed inputs. Its texts (the method's messages, the
///   logic's `say` / `text`) queue in the lent State as in battle: take them with pop_event() / format_text().
///
/// Ingredients: a slot takes a record or a quantity of an item from the bag (SlotData::kind). An item slot's input is
/// checked and counted like a record but is no record: the logic, the moves and the aggregates see the records only
/// (`field.combine_item(ROLE)` reads the item). Each slot says what happens to its input: kept, consumed, or changed
/// (a record that stays with the role writes the logic made to it). The items that consumed records hold are lost,
/// go into the bag or are held by the result (MethodData::held_items). A method may take one record, or items alone.
/// place() changes the party, the boxes and the bag together or not at all.
///
/// Results: a method gives its first match, or (MethodData::result_chooser) offers every match: the player picks one
/// (Stage::Offered waits for choose_result()), a draw by the rules' weights does, or the highest weight wins. A species
/// is offered once. preview() lists them (Option) without a draw: a rule with a chance is marked, a random pick is its
/// group. The Combination makes the draws first, so its options are what the player really can have.
///
/// Lists: besides its moves a result may inherit from any list a record holds (MethodData::list_count, ListData): a
/// custom role's values with an amount beside each, or a per-stat role's places. After the logic and the moves each
/// list gathers its entries from the inputs, its formula says how much of an entry carries over, and its chooser picks
/// up to its limit; the player picks list after list (list(), candidate(), candidate_amount()).
///
/// B2: a method delivering eggs places its result as an egg (capsule/combine/eggs.h make_egg()); a nursery method
/// runs only over the nursery's records (inputs From::Nursery: capsule/combine/nursery.h, which keeps the result
/// instead of placing it), an immediate one only over party and storage records (else Status::NotImmediate).
/// preview() takes either kind. An egg input is unfit unless the method allows eggs.
#pragma once

#include "capsule/battle/battle.h"
#include "capsule/combine/data.h"
#include "capsule/core/random.h"
#include "capsule/inventory/bag.h"
#include "capsule/monster/monster.h"
#include "capsule/storage/storage.h"

#include <cstdint>

namespace capsule::combine
{

/// What a check or a combination says (tools/battlec/combine.py STATUSES).
enum class Status : uint8_t
{
   Ok,             ///< It combines (or combined).
   WrongCount,     ///< Fewer or more inputs than the method takes.
   Unfit,          ///< An input fails its slot's requirement (Preview::slot).
   Incompatible,   ///< The odds are 0.
   Refused,        ///< No result rule matched, or the `on combine` logic refused.
   NotImmediate,   ///< A nursery method outside the nursery, or an immediate one over nursery records.
   Unsupported,    ///< Not used since B2 (egg delivery runs); kept for the order.
   NoRoom,         ///< Neither the party nor the boxes have room for the result.
   BadInput,       ///< An unknown method, an input that is not there, or one given twice.
   NotEnough,      ///< The bag holds too few of an item (Preview::slot).
   NUM_STATUSES    ///< Number of statuses.
};

/// No slot or rule (Preview::slot / rule).
inline constexpr uint8_t kNone = 0xFF;
/// What a Combination chooses from first: the moves (its method's lists follow, from kFirstList).
inline constexpr uint8_t kMoveList = 0;
/// See kMoveList.
inline constexpr uint8_t kFirstList = 1;
/// No group (a pick that is not random).
inline constexpr uint16_t kNoGroup = 0xFFFF;

/// One result a combination may give.
struct Option
{
   uint16_t species;   ///< Its species, or kNoSpecies (a random pick that is not drawn yet).
   uint16_t group;     ///< The random pick's group (its table's cell), else kNoGroup.
   uint16_t weight;    ///< Its weight (1 without one; for a random pick worked out without a result).
   uint8_t rule;       ///< The rule that gives it.
   uint8_t level;      ///< Its level.
   bool chance;        ///< A preview: its rule has a chance, so it may not come.
   int32_t fee;        ///< Its fee (a random pick's: the highest over its candidates).
};

/// What a method would give.
struct Preview
{
   Status status;      ///< Ok, or why not.
   uint8_t slot;       ///< Unfit, NotEnough: the input slot, else kNone.
   uint8_t rule;       ///< The rule that matched, or kNone (or several results stand to choose from).
   uint8_t level;      ///< The result's level (Ok).
   uint16_t species;   ///< The result's species, or kNoSpecies (a random pick, only rules with a chance, several
                       ///< results nobody chose from yet, or not Ok).
   uint16_t group;     ///< A random pick's group (its table's cell), else kNoGroup.
   int32_t odds;       ///< The odds (1 without an odds expression).
   int32_t fee;        ///< The fee (0 without a fee expression; C9: before a draw the most it can cost: the highest
                       ///< over a random pick's candidates, the rules a chance could give instead and the options).
   bool chance;        ///< A preview: a matching rule before this result has a chance, so the draw may give that
                       ///< rule's result instead (Ok without a rule: only such rules match, and it may be refused).
   uint8_t options;    ///< How many results it may give (the Option list; 0 when not Ok).
};

/// Where an input record is.
enum class From : uint8_t
{
   Party,     ///< A party member (InputRef::index: its slot).
   Storage,   ///< A storage slot (InputRef::index).
   Nursery,   ///< A nursery slot (InputRef::index: nursery::ref_index(); B2: only for a nursery's
              ///< method).
   Bag,       ///< An item of the bag (InputRef::index: its item id; an item slot takes its quantity of it).
};

/// One input of a combination.
struct InputRef
{
   From from;          ///< Where it is.
   uint8_t reserved;   ///< 0.
   uint16_t index;     ///< Its party slot, storage slot, nursery slot or item id.
};
CAPSULE_POD(InputRef, 4);

/// What a preview is given for one slot: a record, or an item and how many the player has.
struct Ingredient
{
   const monster::Record* record;   ///< The record, or nullptr for an item.
   uint16_t item;                   ///< The item id (0 for a record).
   uint16_t held;                   ///< How many of the item there are.
};

/// How many methods the build has.
/// @return 0 to kMaxMethods
uint8_t method_count();

/// A method's data.
/// @param method  method index (battle_ids.h COMBINE_METHOD_<NAME>)
/// @return it, or nullptr
const MethodData* method_at(uint8_t method);

/// What a method would give for some records, without the random parts (no draw, nothing changes; the context
/// values through growth::make_context()).
/// @param method  method index
/// @param inputs  the input records, in slot order
/// @param count   how many
/// @return the preview
Preview preview(uint8_t method, const monster::Record* const* inputs, uint8_t count);

/// What a method would give for records and items (preview() above, for methods with item slots).
/// @param method  method index
/// @param inputs  the ingredients, in slot order
/// @param count   how many
/// @param[out] quantities  how many each item slot takes (kMaxInputs; 0: a record), or nullptr
/// @param[out] options     the results it may give in the order they are offered (kMaxOptions; Preview::options of
///                         them), or nullptr
/// @return the preview
Preview preview(uint8_t method, const Ingredient* inputs, uint8_t count, uint16_t* quantities = nullptr,
                Option* options = nullptr);

/// An item of the bag as an ingredient.
/// @param bag   the bag, or nullptr (none held)
/// @param item  item id
/// @return the ingredient
Ingredient ingredient_of(const inventory::Bag* bag, uint16_t item);

/// Whether an item slot takes an item (its quantity apart).
/// @param slot  the slot
/// @param item  item id
/// @return false for a record slot too
bool slot_takes(const SlotData& slot, uint16_t item);

/// The slots of a method.
/// @param method  method index
/// @param slot    input slot
/// @return the slot, or nullptr past the method's
const SlotData* slot_at(uint8_t method, uint8_t slot);

/// The fee of a combination whose result is known.
/// @param method   method index
/// @param inputs   the input records
/// @param count    how many
/// @param species  the result's species
/// @param level    its level
/// @return the fee (0 without a fee expression)
int32_t fee_of(uint8_t method, const monster::Record* const* inputs, uint8_t count, uint16_t species, uint8_t level);

/// A nursery's own expression over a record it holds (NurseryOwnData::gain / fee).
/// @param expr  the expression (rules::combine_value() id)
/// @param rec   the held record
/// @param stay  its stay
/// @return the value (0 to the highest fee)
int32_t stay_value(uint16_t expr, const monster::Record& rec, const Stay& stay);

/// The value of one of the calls' expressions (capsule/call/call.h).
/// @param expr    its id (rules::combine_value())
/// @param callee  the contact's record (the expressions' `callee`)
/// @param caller  the party member's (their `caller`), or nullptr
/// @param call    the call
/// @return the value (0 to the most an expression gives)
int32_t call_value(uint16_t expr, const monster::Record& callee, const monster::Record* caller, const Call& call);

/// Where a Combination stands.
enum class Stage : uint8_t
{
   Refused,    ///< It does not combine (result().status says why); nothing changed.
   Choosing,   ///< The result is built; the player picks its moves, or from the list list() (choose(), done_choosing()).
   Ready,      ///< The result is built; place() delivers it.
   Placed,     ///< Delivered (and the consumed inputs removed).
   Offered,    ///< Several results: the player picks one (choose_result()), which builds it.
   NUM_STAGES  ///< Number of stages.
};

/// One combination, as a scope over a State the game lends (no battle may run in it meanwhile).
class Combination
{
public:
   /// Checks the inputs, picks the result, builds its record and runs the `on combine` logic (see the file
   /// comment); Offered, Choosing or Ready when it combines, else Refused.
   /// @param s       a State the game lends (its texts queue there)
   /// @param party   the player's party
   /// @param boxes   the storage boxes, or nullptr
   /// @param method  method index
   /// @param inputs  where the inputs are, in slot order
   /// @param count   how many
   /// @param rng     the draws' stream (random picks, inheritance, the random chooser)
   /// @param bag     the bag the items come from and the held items go to, or nullptr (it holds and takes nothing)
   Combination(battle::State& s, monster::Party& party, storage::Storage* boxes, uint8_t method,
               const InputRef* inputs, uint8_t count, rng::Stream& rng, inventory::Bag* bag = nullptr);
   Combination(const Combination&) = delete;              ///< Not copied.
   Combination& operator=(const Combination&) = delete;   ///< Not assigned.
   /// Lets go of the lent State (nothing is placed unless place() was called).
   ~Combination() = default;

   /// Where it stands.
   /// @return the stage
   Stage stage() const { return m_stage; }

   /// What it gives: the status, the rule, the species (a random pick's draw included), the level, odds and fee.
   /// @return the preview of this combination
   const Preview& result() const { return m_result; }

   /// The results it offers, after its draws (Offered: the menu's entries).
   /// @return how many
   uint8_t result_count() const { return m_result.options; }

   /// One result it offers.
   /// @param k  0 to result_count() - 1
   /// @return it (the last one past the end)
   const Option& result_at(uint8_t k) const;

   /// Where a result a preview listed is among the ones offered now (a random pick is found by its rule).
   /// @param seen  the preview's option
   /// @return 0 to result_count() - 1, or kNone (its chance did not come true)
   uint8_t find_result(const Option& seen) const;

   /// The player takes a result (Offered): its record is built and the logic runs, then it is Choosing or Ready, or
   /// Refused by the logic.
   /// @param k  0 to result_count() - 1
   /// @return false when it is not Offered or k is out of range
   bool choose_result(uint8_t k);

   /// Takes a result by a weighted draw (the fallback of a game without a menu; Offered only).
   void choose_result_random();

   /// The result record (Choosing / Ready / Placed).
   /// @return it
   const monster::Record& record() const { return m_result_party.members[0]; }

   /// An input's record as the logic left it (what a changed input becomes).
   /// @param slot  input slot
   /// @return it, or nullptr for an item or a slot without an input
   const monster::Record* input(uint8_t slot) const;

   /// What is chosen from (Choosing).
   /// @return the method's list, or nullptr for the moves
   const ListData* list() const;

   /// The moves the sources gathered, or the list's entries (Choosing: the menu's entries).
   /// @return how many
   uint8_t candidate_count() const { return m_candidate_count; }

   /// One candidate.
   /// @param k  0 to candidate_count() - 1
   /// @return its move (monster::kNoMove past the end), or the list's value or place (from 0)
   uint16_t candidate(uint8_t k) const;

   /// How much of a list's entry would carry over.
   /// @param k  0 to candidate_count() - 1
   /// @return the amount (0 for a move)
   uint16_t candidate_amount(uint8_t k) const;

   /// Whether a candidate is chosen already.
   /// @param k  candidate
   /// @return true when chosen
   bool chosen(uint8_t k) const;

   /// How many moves the chooser takes (MethodData::move_limit).
   /// @return the limit
   uint8_t move_limit() const;

   /// How many the chooser takes of what is chosen from now (move_limit(), or the list's).
   /// @return the limit
   uint8_t choice_limit() const;

   /// The player takes a candidate (Choosing); at the limit the next list opens, after the last one it is Ready.
   /// @param k  candidate
   /// @return false when it is not Choosing, k is out of range or already chosen
   bool choose(uint8_t k);

   /// The player is done picking from this list (what is picked so far, the result's own fill the rest): the next one
   /// the player chooses from opens (still Choosing), or it is Ready.
   void done_choosing();

   /// Picks the rest at random, the lists after this one too (the fallback of a game without a menu; Choosing ->
   /// Ready).
   void choose_random();

   /// Delivers the result, writes the changed inputs back and removes the consumed ones (Ready -> Placed); queues the
   /// method's combined, no-room or not-enough message.
   /// @return Ok, NoRoom or NotEnough (nothing changed: it stays Ready) or Refused (not Ready)
   Status place();

   /// Where the result went (Placed).
   /// @return From::Party (index: its party slot) or From::Storage (index: the storage slot)
   InputRef placed() const { return m_placed; }

private:
   /// Builds the result m_result names: its record, the `on combine` logic, the moves.
   void build();
   /// The inputs as the rules take them: the records' copies and what the bag holds of the items.
   /// @param[out] given  the ingredients (kMaxInputs)
   void ingredients(Ingredient* given) const;
   /// Refuses with a status (and the method's message for it).
   /// @param status  why
   /// @param slot    Unfit: the slot
   void refuse(Status status, uint8_t slot = kNone);
   /// Goes through the moves and the lists: gathers and picks each, until the player has to choose (Choosing) or all
   /// are done (Ready).
   /// @param first   the first one (kMoveList, then the method's lists)
   /// @param random  whether the player's choices are drawn too
   void pick_lists(uint8_t first, bool random);
   /// Gathers and picks the moves.
   /// @param random  whether the player's choice is drawn too
   /// @return false when the player has to choose
   bool pick_moves(bool random);
   /// Gathers and picks from the list m_list.
   /// @param random  whether the player's choice is drawn too
   /// @return false when the player has to choose
   bool pick_list(bool random);
   /// Draws candidates not chosen yet until the limit.
   void draw_candidates();
   /// Writes what was chosen from the moves or the list into the result.
   void apply_choice();
   /// Gathers the entries of a list and what carries over of each.
   /// @param list  the list
   void gather_list(const ListData& list);
   /// Writes the chosen entries of a list into the result.
   /// @param list  the list
   void apply_list(const ListData& list);
   /// Gathers the moves of the method's sources.
   void gather_moves();
   /// Gathers one source's moves from its one input (C9: `from: ROLE`): that input's moves in slot order that the
   /// source's list holds (Known: all of them; CombineMoves: the result's combine_moves; SharedLevelUp: its
   /// learnset; TeachableKnown: its teachable moves).
   /// @param src  the source (from set)
   /// @param sp   the result's species
   /// @param add  adds one candidate
   template <typename Add>
   void gather_from(const MoveSourceData& src, uint16_t sp, Add& add) const;
   /// Writes the chosen moves (then the result's own ones when the method fills) into the result.
   void apply_moves();
   /// C9, kPushMoves: the result's own moves, then each chosen one in order (a known one skipped; when full the
   /// first goes, the rest move up, the new one is last).
   /// @param moves  receives the moves (monster::kMaxMoveSlots)
   /// @param n      receives their count
   void push_moves(uint16_t* moves, int& n) const;
   /// Queues a method's message about a record ({user}) and an item ({item}).
   /// @param moment  which
   /// @param about   the record, or nullptr (a method over items alone)
   /// @param item    the item id, or 0 (the first item among the inputs)
   void say(Moment moment, const monster::Record* about, uint16_t item = 0);
   /// Copies the inputs' records from where they are.
   /// @param inputs        where the inputs are
   /// @param count         how many
   /// @param[out] nursery  whether they are the nursery's
   /// @return false for an input that is not there, one given twice, or nursery records with others
   bool take_inputs(const InputRef* inputs, uint8_t count, bool& nursery);
   /// Runs the game's `on combine` handlers over the result and the inputs' copies.
   /// @return Ok, Refused (a handler failed or blocked) or BadInput (no context)
   Status run_logic();
   /// The first input record, which the messages about no record in particular name.
   /// @return it, or nullptr (a method over items alone)
   const monster::Record* first_record() const;
   /// What happens to an input.
   /// @param slot  input slot
   /// @return its slot's setting
   Afterwards afterwards(uint8_t slot) const;
   /// Whether the bag holds what the item slots take.
   /// @return the first slot it holds too little for, or kNone
   uint8_t missing_item() const;
   /// Moves the consumed records' held items to where the method says (all or nothing).
   /// @param result  the result's record (its held item may change)
   /// @return false when the bag has no room (nothing changed)
   bool pass_held_items(monster::Record& result);
   /// Writes the changed records back and removes the consumed inputs.
   /// @param at      the party slot the result took over, or kNone
   /// @param placed  where the result is (its party slot moves down with the members that leave before it)
   void settle_inputs(uint8_t at, InputRef& placed);

   battle::State& m_state;                       ///< The lent State.
   monster::Party& m_party;                      ///< The player's party.
   storage::Storage* m_boxes;                    ///< The boxes, or nullptr.
   rng::Stream& m_rng;                           ///< The draws.
   monster::Party m_result_party;                ///< The result (member 0).
   inventory::Bag* m_bag;                        ///< The bag, or nullptr.
   monster::Party m_inputs;                      ///< The input records' copies, slot order (the items left out).
   InputRef m_refs[kMaxInputs];                  ///< Where the inputs are.
   uint16_t m_quantities[kMaxInputs];            ///< How many each item slot takes (0: a record).
   uint16_t m_candidates[kMaxCandidates];        ///< The gathered moves, or a list's entries.
   uint16_t m_amounts[kMaxCandidates];           ///< How much of each entry carries over.
   uint8_t m_order[kMaxCandidates];              ///< The chosen candidates, in pick order.
   Preview m_result;                             ///< What it gives.
   Option m_options[kMaxOptions];                ///< The results it offers.
   InputRef m_placed;                            ///< Where the result went.
   uint8_t m_method;                             ///< The method.
   uint8_t m_count;                              ///< Inputs, the items included.
   uint8_t m_list;                               ///< What is chosen from: kMoveList, then the method's lists from 1.
   uint8_t m_candidate_count;                    ///< Gathered moves or entries.
   uint8_t m_chosen_count;                       ///< Chosen ones.
   Stage m_stage;                                ///< Where it stands.
};

} // namespace capsule::combine
