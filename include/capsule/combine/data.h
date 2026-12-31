/// @file
/// Combination tables (D-28 section 1, package B1): the structure's combination methods, compiled from the battle
/// manifests by tools/battlec/combine.py into capsule::combine::kCombine with rules::combine_value() (in the
/// generated battle.cpp; src/combine/combine_empty.cpp is the empty default of a program without battle data).
///
/// The engine has no idea of breeding, fusion or synthesis: a method takes N ingredients (records, or items with a
/// quantity), its ordered result rules
/// (recipes, tables with a pick, expressions) choose a species, the `on combine` effect logic builds the result
/// record and the result is delivered (capsule/combine/combine.h). Every rule, table, number and name is manifest
/// data; the engine only evaluates the generated expressions.
#pragma once

#include "capsule/core/pod.h"
#include "capsule/monster/monster.h"
#include "capsule/text/encode.h"

#include <cstdint>

namespace capsule::growth
{
struct Context;      // capsule/growth/data.h: the context values a requirement reads
struct WhenInputs;   // capsule/growth/data.h: what a requirement reads
} // namespace capsule::growth

namespace capsule::combine
{

#if defined(CAPSULE_PLATFORM_GBA)
/// Most records one combination takes (tools/build_settings.py max_combine_inputs).
inline constexpr int kMaxInputs = 4;
#else
/// Most records one combination takes (tools/build_settings.py max_combine_inputs).
inline constexpr int kMaxInputs = 8;
#endif
#if defined(CAPSULE_PLATFORM_GBA)
/// Most nursery slots (B2; tools/build_settings.py max_nursery_slots).
inline constexpr int kMaxNurserySlots = 4;
/// Most nurseries (tools/build_settings.py max_nurseries).
inline constexpr int kMaxNurseries = 4;
#else
/// Most nursery slots (B2; tools/build_settings.py max_nursery_slots).
inline constexpr int kMaxNurserySlots = 8;
/// Most nurseries (tools/build_settings.py max_nurseries).
inline constexpr int kMaxNurseries = 8;
#endif
/// Most methods a manifest declares (tools/battlec/combine.py MAX_METHODS).
inline constexpr int kMaxMethods = 16;
/// Most move sources of one method (combine.py MAX_SOURCES).
inline constexpr int kMaxMoveSources = 4;
/// Most moves the sources gather for the chooser (combine.py MAX_CANDIDATES).
inline constexpr int kMaxCandidates = 16;
/// Most results one combination offers (combine.py MAX_OPTIONS); the ones after them are left out.
inline constexpr int kMaxOptions = 16;
/// Most lists of one method besides the moves (combine.py MAX_LISTS).
inline constexpr int kMaxLists = 4;
/// Most elements of a role a list uses (combine.py MAX_LIST_ELEMENTS).
inline constexpr int kMaxListElements = 16;
/// No expression (a rule without `when`, `chance` or `weight`, a method without odds or fee, a pick without where).
inline constexpr uint16_t kNoExpr = 0xFFFF;
/// No growth rule (a slot without a requirement).
inline constexpr uint16_t kNoRequirement = 0xFFFF;
/// No species (a rule's result besides a recipe's).
inline constexpr uint16_t kNoSpecies = 0xFFFF;
/// No field (a table keyed by the type, a pick ordered by the species index).
inline constexpr uint8_t kNoField = 0xFF;
/// No message for a moment.
inline constexpr uint8_t kNoMessage = 0xFF;
/// No step effect (a build without eggs or a nursery).
inline constexpr uint8_t kNoStepEffect = 0xFF;
/// C9: a move source that reads every input (MoveSourceData::from).
inline constexpr uint8_t kAnyInput = 0xFF;
/// Not a record: an item slot's SlotData::record.
inline constexpr uint8_t kNoRecord = 0xFF;

/// @name MethodData::flags
///@{
inline constexpr uint8_t kFillMoves = 1;   ///< The result's own moves fill the slots the sources leave.
inline constexpr uint8_t kAllowEggs = 2;   ///< Eggs may be inputs (B2: the structure's egg role).
/// C9: the result keeps its own moves first and learns the chosen ones after them in order, each pushing the first
/// move out when the slots are full (an already known move is skipped); the ordered chooser takes every candidate.
inline constexpr uint8_t kPushMoves = 4;
inline constexpr uint8_t kFromBoxes = 8;   ///< The script statements may take inputs out of the storage boxes.
///@}

/// @name EggData::flags (the refusal flags of the systems that use records; default refused)
///@{
inline constexpr uint8_t kEggsBattle = 1;    ///< Eggs may battle (structure rules.allow_eggs).
inline constexpr uint8_t kEggsRecruit = 2;   ///< An egg may be recruited (structure recruit.allow_eggs).
inline constexpr uint8_t kEggsLead = 4;      ///< C9: an egg may be the encounter lead (structure lead.allow_eggs).
inline constexpr uint8_t kEggsTransform = 8;   ///< C9: an egg may transform (structure transformation.allow_eggs).
/// C9: a transferred egg is received hatched by a build without eggs (structure `transfer_eggs: "hatch"`; default
/// refused: capsule::battle::import_record()). Set without an egg section too.
inline constexpr uint8_t kEggsTransferHatch = 16;
///@}

/// @name NurseryData::flags
///@{
inline constexpr uint8_t kNurseryGain = 1;   ///< Held records gain experience per step (pipeline nursery_gain).
inline constexpr uint8_t kNurseryFee = 2;    ///< Taking a record back costs (pipeline nursery_fee).
///@}

/// @name MoveSourceData::flags
///@{
inline constexpr uint8_t kSourceOn = 1;    ///< The source is on.
inline constexpr uint8_t kSourceAll = 2;   ///< combine_moves: the whole list (not only the moves an input knows).
///@}

/// Where a method runs (combine.py KINDS).
enum class MethodKind : uint8_t
{
   Nursery,     ///< Records are left in a nursery; the result appears over steps (B2: capsule/combine/nursery.h).
   Immediate,   ///< A script or menu combines records on the spot.
};

/// How the result arrives (combine.py DELIVERIES).
enum class Delivery : uint8_t
{
   Immediate,   ///< The party, else the storage boxes.
   Egg,         ///< An egg that hatches by steps (B2: capsule/combine/eggs.h).
};

/// What happens to an input (combine.py SLOT_AFTERWARDS; a method's own setting is Kept or Consumed).
enum class Afterwards : uint8_t
{
   Kept,       ///< It stays (breeding; an item that is needed but not used up).
   Consumed,   ///< It leaves the party, boxes or bag once the result is placed (fusion, synthesis).
   Changed,    ///< A record that stays with the role writes the `on combine` logic made to it.
};

/// What a slot takes (combine.py SLOT_KINDS).
enum class SlotKind : uint8_t
{
   Record,   ///< One record.
   Item,     ///< A quantity of one item from the bag.
};

/// Where the items that consumed records hold go (combine.py HELD_ITEMS).
enum class HeldItems : uint8_t
{
   Lost,     ///< They leave with their record.
   Bag,      ///< Into the bag.
   Result,   ///< The first one is held by the result when it holds nothing, the others go into the bag.
};

/// Who picks the result's moves among the candidates (combine.py CHOOSERS).
enum class Chooser : uint8_t
{
   Ordered,   ///< The first ones, in source order.
   Random,    ///< At random.
   Player,    ///< A menu through the script port (random without one).
};

/// Which result a method gives when several of its rules match (combine.py RESULT_CHOOSERS).
enum class ResultChooser : uint8_t
{
   First,    ///< The first rule that matches; the ones after it are not tried.
   Player,   ///< Every match is offered: a menu through the script port (a weighted draw without one).
   Random,   ///< A draw among every match by the rules' weights.
   Best,     ///< The match with the highest weight (the first of equal ones).
};

/// Where candidate moves come from (combine.py MOVE_SOURCES).
enum class MoveSource : uint8_t
{
   Known,           ///< The inputs' moves.
   CombineMoves,    ///< The result species' combine_moves list known by an input (kSourceAll: the whole list).
   SharedLevelUp,   ///< Moves of the result's learnset every input knows.
   TeachableKnown,  ///< The result's teachable moves an input knows.
};

/// What a list's role holds (combine.py LIST_ENTRIES).
enum class ListEntries : uint8_t
{
   Values,   ///< A list of values (0: empty), each of them once; an amount may lie beside each (ListData::amounts).
   Places,   ///< One amount per place (a per-stat role, a custom role of counters).
};

/// What a list's entries are called on screen (combine.py LIST_NAMES).
enum class ListNames : uint8_t
{
   Numbers,    ///< Their number (Places: from 1).
   Texts,      ///< The manifest's own names (ListData::names).
   Moves,      ///< The battle's moves (the entry 1 is the first one).
   Passives,   ///< Its passives.
   Items,      ///< Its items.
   Species,    ///< Its species.
   Types,      ///< Its types.
};

/// @name ListData::flags
///@{
inline constexpr uint8_t kListFill = 1;     ///< The result's own entries stay where nothing chosen takes their place.
inline constexpr uint8_t kListAmounts = 2;  ///< Its entries have an amount (menus show it).
///@}

/// A result rule's kind (combine.py RULE_KINDS).
enum class RuleKind : uint8_t
{
   Recipe,       ///< An exact (multi)set of species or species-field values.
   Table,        ///< A table's cell is a group; a pick chooses a species in it.
   Expression,   ///< An expression gives the species (index + 1; 0: no match).
};

/// A pick's choice among the candidates its where holds for (combine.py PICK_CHOICES).
enum class PickChoose : uint8_t
{
   First,    ///< The lowest by the pick's order.
   Last,     ///< The highest.
   Random,   ///< A random one.
   Every,    ///< All of them, by the pick's order (a method that offers its results).
};

/// What a pick does when where holds for no member (combine.py PICK_ELSE).
enum class PickElse : uint8_t
{
   None,    ///< The rule does not match.
   First,   ///< The lowest member of the group.
   Last,    ///< The highest.
};

/// What a recipe matcher compares (combine.py MATCHER_KINDS).
enum class MatcherKind : uint8_t
{
   Species,   ///< The species index.
   Field,     ///< A species field's value.
   Type,      ///< The first type.
   Any,       ///< Nothing: every input fits.
   When,      ///< A condition over the input's record (a rules::growth_when() id, like a slot's requirement).
   Item,      ///< The item id of an item slot's input.
};

/// What a table is keyed by (combine.py KEY_KINDS).
enum class KeyKind : uint8_t
{
   Field,   ///< A species field.
   Type,    ///< The first type.
};

/// The moments a method's messages name (combine.py MOMENTS).
enum class Moment : uint8_t
{
   Unfit,          ///< An input fails its slot's requirement.
   Incompatible,   ///< The odds are 0.
   Refused,        ///< No result rule matched (or the logic refused).
   NoRoom,         ///< Neither the party nor the boxes have room (or the bag none for the held items).
   Combined,       ///< The result was placed.
   NotEnough,      ///< The bag holds too few of an item slot's item.
   NUM_MOMENTS     ///< Number of moments.
};

/// One input slot.
struct SlotData
{
   uint16_t requirement;    ///< Its requirement (rules::growth_when() id over the input), or kNoRequirement.
   uint16_t quantity;       ///< Item: how many it takes (rules::combine_value() id), or kNoExpr (one).
   uint16_t first_item;     ///< Item: the first item it takes (CombineData::items).
   uint16_t item_count;     ///< Item: how many different items it takes (0: any item).
   SlotKind kind;           ///< What it takes.
   Afterwards afterwards;   ///< What happens to its input.
   uint8_t record;          ///< Record: its place among the method's records, else kNoRecord.
   uint8_t reserved;        ///< 0.
};
CAPSULE_POD(SlotData, 12);

/// One recipe matcher.
struct MatcherData
{
   MatcherKind kind;   ///< What it compares.
   uint8_t field;      ///< Field: the species field.
   uint16_t value;     ///< The species index, field value, type, item id or (When) the condition's rule.
};
CAPSULE_POD(MatcherData, 4);

/// One table: cells (a, b) -> group.
struct TableData
{
   uint16_t first_cell;    ///< First of its cells.
   uint16_t cell_count;    ///< Its cells.
   KeyKind key;            ///< What it is keyed by.
   uint8_t field;          ///< Field: the species field.
   uint8_t first_input;    ///< The input slot of a.
   uint8_t second_input;   ///< The input slot of b.
   uint8_t symmetric;      ///< 1: (a, b) also matches (b, a).
   uint8_t reserved[kPadAfterOneByte];    ///< 0.
};
CAPSULE_POD(TableData, 12);

/// One table cell.
struct CellData
{
   uint16_t a;          ///< The first input's key value.
   uint16_t b;          ///< The second input's.
   uint16_t value;      ///< The group.
   uint16_t reserved;   ///< 0.
};
CAPSULE_POD(CellData, 8);

/// One result rule.
struct RuleData
{
   uint16_t when;        ///< Its condition (rules::combine_value() id), or kNoExpr.
   uint16_t expr;        ///< Expression: the species expression; Table: the pick's where (or kNoExpr).
   uint16_t first;       ///< Recipe: its first matcher; Table: its table (CombineData::tables index).
   uint16_t result;      ///< Recipe: the species it gives.
   uint16_t chance;      ///< Its chance (rules::combine_value() id: this many times in out_of), or kNoExpr (always).
   uint16_t out_of;      ///< What the chance is out of (1 without a chance).
   RuleKind kind;        ///< What it is.
   uint8_t count;        ///< Recipe: its matchers (one per input).
   uint8_t order;        ///< Table: the species field the pick orders by, or kNoField (the species index).
   PickChoose choose;    ///< Table: the pick's choice.
   PickElse otherwise;   ///< Table: the pick's fallback.
   uint8_t reserved;     ///< 0.
   uint16_t weight;      ///< Its results' weight (rules::combine_value() id, with the result), or kNoExpr (1).
};
CAPSULE_POD(RuleData, 20);

/// One move source.
struct MoveSourceData
{
   MoveSource kind;    ///< Where the moves come from.
   uint8_t limit;      ///< Most moves it gives (0: no limit).
   uint8_t flags;      ///< kSourceOn, kSourceAll.
   uint8_t from;       ///< C9: the one record it reads (`from: ROLE`: SlotData::record; its moves in slot order),
                       ///< or kAnyInput.
};
CAPSULE_POD(MoveSourceData, 4);

/// One list a result inherits by choice, besides its moves.
struct ListData
{
   const text::Code* const* names;   ///< Texts: name_count names, else nullptr.
   uint16_t amount;                  ///< How much of an entry carries over (rules::combine_value() id, with the entry),
                                     ///< or kNoExpr (the highest amount an input has).
   uint8_t name_count;               ///< Texts: how many.
   monster::RoleId role;             ///< The role the entries are in.
   monster::RoleId amounts;          ///< Values: the role with an amount beside each of them, or monster::kNoRole.
   uint8_t from;                     ///< The one record it reads (SlotData::record), or kAnyInput.
   uint8_t limit;                    ///< Most entries the chooser gives.
   Chooser chooser;                  ///< Who picks them.
   ListEntries entries;              ///< What the role holds.
   ListNames name_kind;              ///< What the entries are called.
   uint8_t flags;                    ///< kListFill, kListAmounts.
};

/// One combination method.
struct MethodData
{
   const text::Code* label;                        ///< What menus show.
   uint16_t first_slot;                            ///< First of its slots (CombineData::slots).
   uint16_t first_rule;                            ///< First of its result rules.
   uint16_t odds;                                  ///< Its odds expression (through rules::combine_odds()), or kNoExpr.
   uint16_t fee;                                   ///< Its fee expression (through rules::combine_fee()), or kNoExpr.
   uint16_t level;                                 ///< The result's level expression.
   uint8_t rule_count;                             ///< Its rules, in the order they are tried.
   MethodKind kind;                                ///< Where it runs.
   Delivery delivery;                              ///< How the result arrives.
   Afterwards afterwards;                          ///< What happens to the inputs of slots that do not say.
   Chooser chooser;                                ///< Who picks the moves.
   uint8_t min_inputs;                             ///< Fewest inputs.
   uint8_t max_inputs;                             ///< Most inputs (its slots).
   uint8_t move_limit;                             ///< Most moves the chooser gives.
   uint8_t source_count;                           ///< Its move sources.
   uint8_t flags;                                  ///< kFillMoves, kAllowEggs, kPushMoves, kFromBoxes.
   HeldItems held_items;                           ///< Where the items consumed records hold go.
   ResultChooser result_chooser;                   ///< Which result it gives when several rules match.
   MoveSourceData sources[kMaxMoveSources];        ///< The move sources, in order.
   uint8_t messages[static_cast<int>(Moment::NUM_MOMENTS)];   ///< Message id per moment, or kNoMessage.
   uint16_t cycle_steps;                           ///< B2, egg delivery: steps of one egg cycle (else 0).
   uint8_t first_list;                             ///< First of its lists (CombineData::lists).
   uint8_t list_count;                             ///< The lists its result inherits by choice, besides the moves.
};

/// The egg rules (B2, D-28 section 3; tools/battlec/nursery.py: structure `eggs` and the refusal flags).
struct EggData
{
   const text::Code* name;     ///< What an egg is called on screen, or nullptr (a build without eggs).
   uint32_t sprite;            ///< The default egg sprite's AssetKey value, or 0.
   uint32_t field_actions;     ///< Bit per field action an egg may do (field_actions[].allow_eggs).
   uint32_t step_effects;      ///< C9: bit per step effect whose handlers run on eggs (step_effects[].allow_eggs).
   monster::RoleId role;       ///< The egg role (non-zero: an egg), or monster::kNoRole (no eggs).
   monster::RoleId counter;    ///< The hatch counter role (steps left).
   uint8_t cycles_field;       ///< The species field of the hatch cycles.
   uint8_t sprite_field;       ///< The species field of the egg look, or kNoField.
   uint8_t step_effect;        ///< The egg cycle's step effect, or kNoStepEffect.
   uint8_t flags;              ///< kEggs* bits.
};

/// A nursery (B2, D-28 section 2; tools/battlec/nursery.py: structure `nursery` or an entry of `nurseries`).
struct NurseryData
{
   uint16_t odds_scale;   ///< A check's chance is the method's odds in this.
   uint8_t slots;         ///< Records it holds.
   uint8_t method;        ///< The combination method it runs (kind Nursery).
   uint8_t check;         ///< The checks' step effect, or kNoStepEffect.
   uint8_t flags;         ///< kNursery* bits.
   uint8_t reserved[kPadAfterTwoBytes];   ///< 0.
};
CAPSULE_POD(NurseryData, 8);

/// What a nursery has of its own besides (CombineData::nursery_own, in the nurseries' order).
struct NurseryOwnData
{
   uint32_t key;    ///< The key of its name (what the save image finds it by).
   uint16_t gain;   ///< kNurseryGain: its own experience per step (rules::combine_value() id, with the stay), or
                    ///< kNoExpr (the pipeline nursery_gain).
   uint16_t fee;    ///< kNurseryFee: its own price (the same), or kNoExpr (the pipeline nursery_fee).
};
CAPSULE_POD(NurseryOwnData, 8);

/// The game's combination tables.
struct CombineData
{
   const MethodData* methods;     ///< method_count methods.
   const SlotData* slots;         ///< The methods' slots.
   const RuleData* rules;         ///< Their result rules.
   const MatcherData* matchers;   ///< The recipes' matchers.
   const TableData* tables;       ///< Their tables.
   const CellData* cells;         ///< The tables' cells.
   const uint16_t* move_first;    ///< Per species (species_count + 1): the first of its combine moves in moves.
   const uint16_t* moves;         ///< The species' combine moves.
   const uint16_t* base;          ///< Per species: its base stage (the transformation rules walked backwards).
   const uint16_t* items;         ///< The item slots' items (ids).
   uint16_t species_count;        ///< Entries of base (the battle's species, or 0 without methods).
   uint8_t method_count;          ///< Methods (<= kMaxMethods).
   EggData eggs;                  ///< B2: the egg rules.
   const NurseryData* nurseries;  ///< B2: nursery_count nurseries (nullptr without one).
   const NurseryOwnData* nursery_own;   ///< Each one's own key and expressions.
   uint8_t nursery_count;         ///< Nurseries (<= kMaxNurseries).
   const ListData* lists;         ///< The methods' lists.
};

/// The build's tables (generated with the battle data; the default has no methods).
extern const CombineData kCombine;

/// A part of an input or a candidate an expression reads (combine.py INPUT_PARTS, then a species field).
enum class Part : uint8_t
{
   Species,   ///< The species index + 1 (0: no input in the slot).
   Base,      ///< Its base stage + 1.
   Type,      ///< Its first type.
   Field,     ///< A species field (the argument).
};

/// An aggregate of the inputs (combine.py AGGREGATES).
enum class Aggregate : uint8_t
{
   LevelSum,      ///< The sum of their levels.
   LevelAvg,      ///< Their average level (rounded down).
   LevelMin,      ///< Their lowest level.
   LevelMax,      ///< Their highest level.
   SameSpecies,   ///< 1 when every input is one species.
};

/// One entry of a list, as its amount reads it (`entry.*`).
struct ListEntry
{
   int32_t value;   ///< The value, or the place (from 0).
   int32_t best;    ///< The highest amount an input has of it (1 in a list without amounts).
   int32_t sum;     ///< The inputs' amounts added up.
   int32_t count;   ///< How many inputs have it (an amount above 0).
   int32_t own;     ///< The result's own amount before it inherits.
};

/// A held record's stay, as its nursery's own gain or fee reads it (nursery.py STAY_PARTS).
struct Stay
{
   int32_t level;           ///< Its level: now (the fee), or when it was left (the experience).
   int32_t levels_gained;   ///< The levels it gained there (the fee; else 0).
   int32_t count;           ///< The records held there.
   int32_t slot;            ///< Its slot.
};

/// A call as its expressions read it, besides the two records (call.py CALL_PARTS; capsule/call/call.h).
struct Call
{
   int32_t calls;   ///< The answered calls with the contact so far.
   uint8_t list;    ///< Its contact list (capsule::call::list_part() counts what an expression reads of it).
};

/// What the generated rules::combine_value() reads.
struct ValueInputs
{
   const monster::Record* recs[kMaxInputs];   ///< The inputs, slot order (nullptr: an item, or no input).
   uint16_t species[kMaxInputs];              ///< Their species indices (kNoSpecies without a record).
   uint16_t items[kMaxInputs];                ///< The item slots' item ids (0: a record, or no input).
   const int32_t* contexts;                   ///< The context values (growth::Context::values).
   uint16_t candidate;                        ///< A pick's candidate species, or kNoSpecies.
   uint16_t result_species;                   ///< The result species + 1 (the level, the fee and a weight; 0 before
                                              ///< one is known).
   uint8_t result_level;                      ///< The result's level (a fee, a weight).
   uint8_t count;                             ///< Records given (what `count` and the aggregates are over).
   uint8_t given;                             ///< Inputs given, the items included.
   ListEntry entry;                           ///< A list's entry (its amount only).
   Stay stay;                                 ///< A held record's stay (a nursery's own gain and fee only).
   Call call;                                 ///< A call (the call methods' and contact lists' expressions only).
};

/// @name What the generated expressions read (src/combine/combine.cpp)
///@{

/// An input's record role (battle::record_value()).
/// @param in       the inputs
/// @param slot     input slot
/// @param role     the role
/// @param element  its element
/// @return the value (0 for a slot without an input)
uint32_t input_role(const ValueInputs& in, int slot, monster::RoleId role, int element);

/// An input's species, base stage or type.
/// @param in    the inputs
/// @param slot  input slot
/// @param part  Species, Base or Type
/// @return the value (0 for a slot without an input)
int32_t input_part(const ValueInputs& in, int slot, Part part);

/// An input's species field.
/// @param in     the inputs
/// @param slot   input slot
/// @param field  species field
/// @return its value (0 for a slot without an input)
int32_t input_field(const ValueInputs& in, int slot, int field);

/// An input's permanent stat (battle::record_stats(): its form's base stats, genes, training and level).
/// @param in    the inputs
/// @param slot  input slot
/// @param stat  stat index (BattleData::stats order)
/// @return the value (0 for a slot without an input)
int32_t input_stat(const ValueInputs& in, int slot, int stat);

/// Whether an input knows a move.
/// @param in    the inputs
/// @param slot  input slot
/// @param move  the move's index
/// @return 1 or 0 (0 for a slot without an input)
int32_t input_knows(const ValueInputs& in, int slot, int32_t move);

/// An input's passive.
/// @param in    the inputs
/// @param slot  input slot
/// @return its index + 1 (0: none, or a slot without an input)
int32_t input_passive(const ValueInputs& in, int slot);

/// Whether an input's species has a type (any of its types).
/// @param in    the inputs
/// @param slot  input slot
/// @param type  the type's index
/// @return 1 or 0 (0 for a slot without an input)
int32_t input_has_type(const ValueInputs& in, int slot, int type);

/// The item given to an item slot.
/// @param in    the inputs
/// @param slot  input slot
/// @return its item id (0 for a slot without an input)
int32_t input_item(const ValueInputs& in, int slot);

/// Whether a pick's candidate has a type (any of its types).
/// @param in    the inputs (candidate set)
/// @param type  the type's index
/// @return 1 or 0
int32_t candidate_has_type(const ValueInputs& in, int type);

/// Whether the result has a type (any of its types; the level and fee expressions).
/// @param in    the inputs (result_species set; 0 before the result is known: no type)
/// @param type  the type's index
/// @return 1 or 0
int32_t result_has_type(const ValueInputs& in, int type);

/// An aggregate of the input records (items do not count).
/// @param in  the inputs
/// @param a   which
/// @return its value
int32_t aggregate(const ValueInputs& in, Aggregate a);

/// A pick's candidate's species, base stage, type or species field.
/// @param in     the inputs (candidate set)
/// @param part   which part
/// @param field  Field: the species field
/// @return its value
int32_t candidate_part(const ValueInputs& in, Part part, int field);

/// The result's species, base stage, type or species field (the level and fee expressions).
/// @param in     the inputs (result_species set; 0 before the result is known: every part reads 0)
/// @param part   which part
/// @param field  Field: the species field
/// @return its value
int32_t result_part(const ValueInputs& in, Part part, int field);
///@}

} // namespace capsule::combine

namespace capsule::rules
{

/// A combination expression's value (generated from the manifest's combination methods; B1).
/// @param expr  expression id (MethodData::odds / fee / level, RuleData::when / expr / chance / weight,
///              ListData::amount, NurseryOwnData::gain / fee, capsule::call::ListData / MethodData / ChangeData)
/// @param in    the inputs (and a pick's candidate, a fee's result)
/// @return its value (0 for an unknown id)
int32_t combine_value(int32_t expr, const combine::ValueInputs& in);

/// The record's species, base stage or first type, for a slot's requirement or a recipe's condition (the generated
/// rules::growth_when() calls it for `species`, `base` and `type`).
/// @param in    the record
/// @param part  Species, Base or Type
/// @return the value (species and base: the index + 1)
int32_t member_part(const growth::WhenInputs& in, combine::Part part);

/// Whether the record's species has a type (any of its types), for a slot's requirement or a recipe's condition
/// (`has_type.NAME`).
/// @param in    the record
/// @param type  the type's index
/// @return 1 or 0
int32_t member_has_type(const growth::WhenInputs& in, int32_t type);

} // namespace capsule::rules
