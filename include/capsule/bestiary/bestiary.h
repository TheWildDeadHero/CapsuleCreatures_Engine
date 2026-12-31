/// @file
/// The bestiary (D-45): a game's entries, the parameters its manifest declares for them, any number of dexes (each its
/// own numbering over the entries) and the functions the engine computes for them (the habitat, the areas where an
/// entry's species appears in the world's encounter tables; the held items, the unowned held items of its species).
///
/// The engine fixes no field: a project's `capsule.bestiary/1` manifest (project.json `"bestiary"`) declares every
/// parameter (number, text, choice, flags, species, area, or a list of one of them), where it is kept (`"rom"`:
/// constant data; `"save"`: a per-game value in the save image's Bestiary section) and each entry's values.
/// tools/bestiary_compiler.py turns it into data() (the game's generated bestiary.cpp) and the ids game code uses
/// (bestiary_ids.h: BESTIARY_PARAM_..., BESTIARY_CHOICE_..., BESTIARY_FLAG_..., BESTIARY_DEX_..., BESTIARY_AREA_...,
/// BESTIARY_ENTRY_...). Without a bestiary data() is nullptr (its weak default is in src/save/save.cpp, as
/// dex::data()'s) and every query answers nothing: no table, no RAM.
///
/// Entries are numbered 1 to entries() in the manifest's order, the same numbering as the dex's seen and caught sets
/// (capsule/dex/dex.h): a bestiary gives the project's dex its entry count.
///
/// D-51: the habitat's records may carry spawn-rarity tiers (the manifest's named tiers, from each method's share of
/// its tables: tier()), and a reveal function decides which parameters and functions an entry shows from its dex
/// state and its save counters (shown()).
///
/// D-52: a research function names tasks, each a save counter of the entry that events raise (a recruit, a foe
/// defeated, a transformation or form change, a move used, a foe seen: raise_event(); the battle raises them through
/// its port capsule::battle::research_event()), with steps that give points; the points reach research levels
/// (research_points(), research_level()), which a reveal rule may ask for. Its tables come through
/// research_data() (a weak default answers nullptr), so a build without one links no table.
///
/// Every function is inline over data() and reads the ROM tables with the little-endian helpers (P-19), so a program
/// links only what it calls.
#pragma once

#include "capsule/core/endian.h"
#include "capsule/core/pod.h"
#include "capsule/dex/dex.h"
#include "capsule/text/encode.h"

#include <cstdint>

namespace capsule::bestiary
{

/// @name Limits and markers
///@{
inline constexpr uint16_t kNoEntry = 0;            ///< Entry 0: none (entries start at 1).
inline constexpr uint16_t kNoNumber = 0;           ///< A dex number of 0: the entry is not in that dex.
inline constexpr uint16_t kNoValue = 0xFFFF;       ///< A species or area value that names none.
inline constexpr uint16_t kMaxEntries = 0xFFFF;    ///< The most entries (the dex's u16 count).
inline constexpr uint32_t kBitsPerByte = 8;        ///< Bits of one byte (the hidden-habitat set).
inline constexpr uint8_t kFlagSigned = 0x01;       ///< Param::flags: the value is signed (sign-extended on read).
inline constexpr uint8_t kFlagList = 0x02;         ///< Param::flags: a list (Param::items holds its values).
inline constexpr uint8_t kSaveSigned = 0x80;       ///< The save section's width byte: the value was signed.
inline constexpr uint8_t kSaveWidthMask = 0x0F;    ///< The save section's width byte: the value's bytes.
inline constexpr uint32_t kByteBits = 8;           ///< Bits of a byte (sign extension).
inline constexpr uint32_t kWordBits = 32;          ///< Bits of a 32-bit value.
inline constexpr uint32_t kU16Bytes = 2;           ///< Bytes of a 16-bit value.
inline constexpr uint32_t kU32Bytes = 4;           ///< Bytes of a 32-bit value.
inline constexpr uint32_t kParamReserved = 3;      ///< Param's reserved bytes (it is 32 bytes).
inline constexpr uint8_t kNoTier = 0xFF;           ///< D-51: a record's method without a tier (or no such method).
inline constexpr int32_t kAnyMethod = -1;          ///< D-51: tier()'s method for the record's most common tier.
inline constexpr uint32_t kTiersReserved = 3;      ///< D-51: Tiers' reserved bytes.
inline constexpr uint8_t kFunctionSubject = 0x80;  ///< D-51: a function's subject id: this plus its index (shown()).
inline constexpr uint32_t kRevealTestReserved = 2; ///< D-51: RevealTest's reserved bytes (it is 8 bytes).
inline constexpr uint32_t kMethodBits = 16;        ///< D-51: Record::methods' bits.
inline constexpr uint16_t kAnyMove = 0xFFFF;       ///< D-52: a research task raised by every move (and no move).
inline constexpr uint32_t kTaskReserved = 1;       ///< D-52: ResearchTask's reserved bytes (it is 12 bytes).
inline constexpr uint8_t kNoTask = 0xFF;           ///< D-52: a task index that names none.
inline constexpr uint8_t kNoLevel = 0xFF;          ///< A world, region or subregion index that names none.
///@}

/// A parameter's kind (tools/bestiary_compiler.py KINDS, in this order).
enum class Kind : uint8_t
{
   Number,    ///< An integer (its bits, optional range).
   Text,      ///< A text in the game's code page (FF-terminated codes).
   Choice,    ///< One of a named list (its index; bestiary_ids.h BESTIARY_CHOICE_<PARAM>_<NAME>).
   Flags,     ///< Named bits (bestiary_ids.h BESTIARY_FLAG_<PARAM>_<NAME>: the bit's index).
   Species,   ///< A species of the battle manifest (its index; kNoValue: none).
   Area,      ///< One of the manifest's areas (its index; kNoValue: none).
   NUM_KINDS  ///< Number of kinds.
};

/// Where a parameter's values are kept.
enum class Storage : uint8_t
{
   Rom,       ///< Constant data (the manifest's values).
   Save,      ///< Per game, in RAM and the save image's Bestiary section (starts at the parameter's default).
   NUM_STORAGES   ///< Number of storages.
};

/// One parameter of every entry. A scalar's column holds one value of `bytes` bytes per entry (entry e at
/// (e - 1) * bytes); a text's column holds per entry its offset into Data::texts (`bytes` wide); a list's column
/// holds entries() + 1 item offsets (`bytes` wide; entry e's items are [offset(e - 1), offset(e))) into its items,
/// each `item_bytes` wide, at Data::rom + `items`.
struct Param
{
   uint32_t key;          ///< FNV-1a 32 of "bestiary:<name>" (the save section matches parameters by it).
   uint32_t offset;       ///< Its column: in Data::rom (Rom) or Data::save (Save).
   uint32_t items;        ///< A list's items in Data::rom (else 0).
   int32_t min;           ///< The lowest value (a save write is kept within [min, max]).
   int32_t max;           ///< The highest value.
   int32_t initial;       ///< Save: each entry's value in a new game (the manifest's default).
   Kind kind;             ///< Its kind (a list: its items' kind).
   Storage storage;       ///< Where its values are.
   uint8_t bytes;         ///< Bytes of a column value (1, 2 or 4).
   uint8_t item_bytes;    ///< A list's bytes per item (else 0).
   uint8_t flags;         ///< kFlagSigned, kFlagList.
   uint8_t reserved[kParamReserved];   ///< 0.
};

/// One dex: a numbering 1 to count over some entries.
struct Dex
{
   uint16_t count;               ///< Its numbers: 1 to count.
   const uint16_t* entries;      ///< count entries, number n's at [n - 1]; nullptr: every entry in order.
   const uint16_t* numbers;      ///< entries() numbers, entry e's at [e - 1] (kNoNumber: not in it); nullptr: e.
};

/// One area of an entry's habitat.
struct Record
{
   uint16_t area;         ///< The area (bestiary_ids.h BESTIARY_AREA_...).
   uint16_t methods;      ///< The world's encounter methods it appears by there (bit i: encounter_ids.h method i;
                          ///< 0: an area the manifest adds, which no table holds).
   uint32_t conditions;   ///< The encounter conditions every one of its appearances there requires (bit i:
                          ///< condition i; 0: none, or an added area).
};

/// D-51: the habitat's spawn-rarity tiers (the manifest's "tiers": tier 0 the most common, the last the rarest).
/// Each record holds one value per method bit it has, in bit order; an added area (methods 0) holds none.
struct Tiers
{
   const uint8_t* values;      ///< The tier of each method of each record, record by record.
   const uint16_t* first;      ///< entries() + 1 offsets: entry e's values are [first[e - 1], first[e]).
   uint8_t count;              ///< The tiers (bestiary_ids.h NUM_BESTIARY_TIERS).
   uint8_t reserved[kTiersReserved];   ///< 0.
};

/// The habitat function's result (tools/bestiary_compiler.py: the world's encounter tables, then the overrides).
struct Habitat
{
   const Record* records;      ///< Every entry's records, entry by entry, each entry's in area order.
   const uint16_t* first;      ///< entries() + 1 offsets: entry e's records are [first[e - 1], first[e]).
   const uint8_t* hidden;      ///< One bit per entry (entry e: bit (e - 1) % 8 of byte (e - 1) / 8): its habitat
                               ///< is hidden (it has no records).
   const Tiers* tiers;         ///< D-51: the records' tiers, or nullptr (the manifest declares none).
};

/// D-51: what one reveal condition asks (tools/bestiary_compiler.py REVEAL_WHENS, in this order).
enum class RevealWhen : uint8_t
{
   Seen,      ///< The entry was seen (or caught: capsule::dex).
   Caught,    ///< The entry was caught.
   AtLeast,   ///< A save parameter of the entry (a counter) is at least RevealTest::at_least.
   ResearchLevel,   ///< D-52: the entry's research level (research_level()) is at least RevealTest::at_least.
   NUM_WHENS  ///< Number of conditions.
};

/// D-51: one condition of a reveal rule.
struct RevealTest
{
   int32_t at_least;      ///< AtLeast: the least value.
   RevealWhen when;       ///< What it asks.
   uint8_t param;         ///< AtLeast: the save parameter (bestiary_ids.h BESTIARY_PARAM_...).
   uint8_t reserved[kRevealTestReserved];   ///< 0.
};

/// D-51: one rule of the reveal for one subject: shown when all its conditions hold.
struct RevealRule
{
   uint8_t subject;       ///< A parameter's id, or kFunctionSubject + a function's (BESTIARY_FUNCTION_...).
   uint8_t count;         ///< Its conditions.
   uint16_t first;        ///< The first in Reveal::tests.
};

/// D-51: the reveal function's result (a subject no rule names is always shown).
struct Reveal
{
   const RevealRule* rules;    ///< rule_count rules, a manifest rule once per subject it names.
   const RevealTest* tests;    ///< Their conditions.
   uint16_t rule_count;        ///< The rules.
   uint16_t reserved;          ///< 0.
};

/// One unowned held item of an entry (the held_items function: its species' `unowned_items`).
struct HeldItem
{
   uint16_t item;    ///< The item (an item id of the battle data, 1 and up).
   uint16_t share;   ///< Its share of the battle's draw (of HeldItems::out_of).
};

/// The held_items function's result (tools/bestiary_compiler.py: the battle manifest's species `unowned_items`).
struct HeldItems
{
   const HeldItem* list;     ///< Every entry's items, entry by entry, each entry's in its species' order.
   const uint16_t* first;    ///< entries() + 1 offsets: entry e's items are [first[e - 1], first[e]).
   uint16_t out_of;          ///< The draw's outcomes a share is of (the structure's unowned_item_roll).
   uint16_t reserved;        ///< 0.
};

/// D-52: what raises a research task's counter (tools/bestiary_compiler.py TASK_EVENTS, in this order; the battle's
/// capsule::battle::ResearchEvent has the same order).
enum class TaskEvent : uint8_t
{
   Recruited,     ///< A creature of the species was recruited.
   Defeated,      ///< A creature of the species on a side opposing the player's fainted.
   Transformed,   ///< A creature of the species transformed into another species (counted for the one it was).
   FormChanged,   ///< A creature of the species changed its form.
   MoveUsed,      ///< A creature of the species used a move (either side; ResearchTask::move filters it).
   Seen,          ///< A creature of the species on a side opposing the player's entered the field.
   NUM_EVENTS     ///< Number of events.
};

/// D-52: one step of a research task: reached when the task's counter is at least at_least.
struct ResearchStep
{
   int32_t at_least;     ///< The counter's least value.
   uint16_t points;      ///< The points the step gives once reached.
   uint16_t reserved;    ///< 0.
};

/// D-52: one research task: an event raises an entry's counter (a save number parameter) by one.
struct ResearchTask
{
   uint16_t move;          ///< MoveUsed: the move (battle_ids.h MOVE_...), or kAnyMove.
   uint16_t first_step;    ///< Its first step in Research::steps.
   uint16_t first_entry;   ///< Its first entry in Research::entries.
   uint16_t entry_count;   ///< Its entries (0: every entry).
   TaskEvent event;        ///< What raises it.
   uint8_t counter;        ///< The counter (bestiary_ids.h BESTIARY_PARAM_...).
   uint8_t step_count;     ///< Its steps, the least value rising.
   uint8_t reserved[kTaskReserved];   ///< 0.
};

/// D-52: the research function's result (tools/bestiary_compiler.py: the manifest's tasks and levels).
struct Research
{
   const ResearchTask* tasks;   ///< task_count tasks (bestiary_ids.h BESTIARY_TASK_...).
   const ResearchStep* steps;   ///< Their steps, task by task.
   const uint16_t* entries;     ///< The entries of the tasks that name some, task by task, rising.
   const uint32_t* levels;      ///< level_count points: level n needs levels[n - 1] points (rising).
   uint8_t task_count;          ///< The tasks.
   uint8_t level_count;         ///< The levels.
   uint16_t reserved;           ///< 0.
};

/// A level of the world's worlds tree (tools/world_tree.py; capsule/map/world_tree.h numbers them the same).
enum class Level : uint8_t
{
   World,       ///< A world (world_ids.h WORLD_...).
   Region,      ///< A region (REGION_...).
   Subregion,   ///< A subregion (SUBREGION_...).
};

/// Where an area sits in the worlds tree (ROM): under the nearest level holding all its maps. An area within one
/// subregion has all three; one spanning subregions of a region has kNoLevel as its subregion; one spanning regions
/// of a world only its world; an area without maps none.
struct AreaPlace
{
   uint8_t subregion;   ///< Its subregion, or kNoLevel.
   uint8_t region;      ///< Its region, or kNoLevel.
   uint8_t world;       ///< Its world, or kNoLevel.
};
CAPSULE_POD(AreaPlace, 3);

/// A dex's scope (ROM): the level whose dex it is (a regional dex), or none.
struct DexScope
{
   uint8_t level;   ///< Level, or kNoLevel (the whole bestiary).
   uint8_t index;   ///< That level's index.
};
CAPSULE_POD(DexScope, 2);

/// The areas' and dexes' places in the worlds tree (only with one: places_data()).
struct Places
{
   const AreaPlace* areas;   ///< area_count places, area a's at [a].
   const DexScope* dexes;    ///< dex_count scopes.
   uint16_t area_count;      ///< Entries of areas.
   uint8_t dex_count;        ///< Entries of dexes.
};

/// Names for debugging (project.json "debug_names"; else Data::names is nullptr).
struct Names
{
   const char* const* entries;      ///< entries() names (the manifest's keys), entry e's at [e - 1].
   const char* const* params;       ///< param_count names.
   const char* const* dexes;        ///< dex_count names.
   const char* const* areas;        ///< area_count names.
};

/// The build's bestiary (tools/bestiary_compiler.py).
struct Data
{
   uint16_t entries;             ///< Entries 1 to entries.
   uint16_t area_count;          ///< The manifest's areas.
   uint8_t param_count;          ///< Its parameters.
   uint8_t dex_count;            ///< Its dexes.
   uint16_t reserved;            ///< 0.
   const Param* params;          ///< param_count parameters (bestiary_ids.h BESTIARY_PARAM_...).
   const Dex* dexes;             ///< dex_count dexes (bestiary_ids.h BESTIARY_DEX_...).
   const uint16_t* species;      ///< entries() species indices (kNoValue: an entry without a species).
   const uint8_t* rom;           ///< The ROM parameters' columns and list items.
   const text::Code* texts;      ///< The text parameters' texts, each ending with text::kCodeEnd.
   uint8_t* save;                ///< The save parameters' columns (EWRAM, save_bytes bytes; nullptr: none).
   uint32_t save_bytes;          ///< Their bytes.
   const Habitat* habitat;       ///< The habitat function's result, or nullptr (the manifest declares none).
   const Reveal* reveal;         ///< D-51: the reveal function's result, or nullptr (every subject shown).
   const Names* names;           ///< Debug names, or nullptr.
};

/// The build's bestiary (link time: the generated source of a project's "bestiary" defines it; the engine's default
/// answers nullptr).
/// @return it, or nullptr when the project names none
const Data* data();

/// The held_items function's result (link time: a bestiary declaring the function defines it in its generated
/// source; the engine's weak default, src/save/save.cpp, answers nullptr).
/// @return it, or nullptr (no bestiary, or it declares no held_items function)
const HeldItems* held_items_data();

/// D-52: the research function's result (link time: a bestiary declaring the function defines it in its generated
/// source; the engine's weak default, src/save/save.cpp, answers nullptr).
/// @return it, or nullptr (no bestiary, or it declares no research function)
const Research* research_data();

/// Where the areas and dexes sit in the world's worlds tree (link time: a bestiary over a world with a tree defines
/// it in its generated source; the engine's weak default, src/save/save.cpp, answers nullptr).
/// @return it, or nullptr (no bestiary, or no tree)
const Places* places_data();

/// @name Entries
///@{

/// The build's entries.
/// @return 1 to entries() are valid (0 without a bestiary)
inline uint16_t entries()
{
   const Data* d = data();
   return d != nullptr ? d->entries : 0;
}

/// Whether an entry exists.
/// @param entry  1 to entries()
/// @return true when it does
inline bool valid(uint16_t entry)
{
   return entry != kNoEntry && entry <= entries();
}

/// An entry's species (an index of the battle manifest's species).
/// @param entry  1 to entries()
/// @return its index, or kNoValue (no species, or no such entry)
inline uint16_t species(uint16_t entry)
{
   return valid(entry) ? data()->species[entry - 1u] : kNoValue;
}

/// The first entry of a species (one species may fill several entries, e.g. forms).
/// @param index  a species index
/// @return its first entry, or kNoEntry
inline uint16_t entry_of(uint16_t index)
{
   for (uint32_t e = 1; e <= entries(); ++e)
   {
      if (data()->species[e - 1u] == index && index != kNoValue)
      {
         return static_cast<uint16_t>(e);
      }
   }
   return kNoEntry;
}

///@}
/// @name Parameters
///@{

/// A parameter of the build.
/// @param param  its index (bestiary_ids.h BESTIARY_PARAM_...)
/// @return it, or nullptr (no bestiary or no such parameter)
inline const Param* param(uint8_t param)
{
   const Data* d = data();
   return d != nullptr && param < d->param_count ? &d->params[param] : nullptr;
}

/// A little-endian value of 1, 2 or 4 bytes (signed: sign-extended).
/// @param p          its first byte
/// @param bytes      1, 2 or 4
/// @param is_signed  sign-extend it
/// @return the value
inline int32_t load_value(const uint8_t* p, uint8_t bytes, bool is_signed)
{
   uint32_t v = bytes == 1 ? p[0] : bytes == kU16Bytes ? load_le16(p) : load_le32(p);
   const uint32_t bits = bytes * kByteBits;
   if (is_signed && bits < kWordBits && (v & (1u << (bits - 1u))) != 0)
   {
      v |= ~((1u << bits) - 1u);   // sign extension above the value's bits
   }
   return static_cast<int32_t>(v);
}

/// Writes a little-endian value of 1, 2 or 4 bytes.
/// @param p      its first byte
/// @param bytes  1, 2 or 4
/// @param v      the value (its low bytes)
inline void store_value(uint8_t* p, uint8_t bytes, int32_t v)
{
   const auto u = static_cast<uint32_t>(v);
   if (bytes == 1)
   {
      p[0] = static_cast<uint8_t>(u);
   }
   else if (bytes == kU16Bytes)
   {
      store_le16(p, static_cast<uint16_t>(u));
   }
   else
   {
      store_le32(p, u);
   }
}

/// The byte of an entry's value in a scalar parameter's column.
/// @param p      the parameter
/// @param entry  1 to entries()
/// @return its first byte (ROM or save), or nullptr (a text or a list, or no such entry)
inline const uint8_t* value_at(const Param& p, uint16_t entry)
{
   if (!valid(entry) || p.kind == Kind::Text || (p.flags & kFlagList) != 0)
   {
      return nullptr;
   }
   const uint8_t* base = p.storage == Storage::Save ? data()->save : data()->rom;
   return base + p.offset + static_cast<uint32_t>(entry - 1u) * p.bytes;
}

/// An entry's value of a number, choice, flags, species or area parameter (ROM or save).
/// @param entry  1 to entries()
/// @param id     the parameter (bestiary_ids.h BESTIARY_PARAM_...)
/// @return its value (species and area: kNoValue for none), or 0 (no such entry or parameter, a text or a list)
inline int32_t number(uint16_t entry, uint8_t id)
{
   const Param* p = param(id);
   const uint8_t* at = p != nullptr ? value_at(*p, entry) : nullptr;
   return at != nullptr ? load_value(at, p->bytes, (p->flags & kFlagSigned) != 0) : 0;
}

/// An entry's choice (number() of a choice parameter).
/// @param entry  1 to entries()
/// @param id     the parameter
/// @return the choice's index (bestiary_ids.h BESTIARY_CHOICE_<PARAM>_<NAME>)
inline uint16_t choice(uint16_t entry, uint8_t id)
{
   return static_cast<uint16_t>(number(entry, id));
}

/// An entry's flags (number() of a flags parameter).
/// @param entry  1 to entries()
/// @param id     the parameter
/// @return the bits (bit i: bestiary_ids.h BESTIARY_FLAG_<PARAM>_<NAME> = i)
inline uint32_t flags(uint16_t entry, uint8_t id)
{
   return static_cast<uint32_t>(number(entry, id));
}

/// Whether one of an entry's flags is set.
/// @param entry  1 to entries()
/// @param id     the parameter
/// @param bit    the flag (bestiary_ids.h BESTIARY_FLAG_<PARAM>_<NAME>)
/// @return true when it is
inline bool flag(uint16_t entry, uint8_t id, uint8_t bit)
{
   return bit < kWordBits && (flags(entry, id) & (1u << bit)) != 0;
}

/// An entry's text.
/// @param entry  1 to entries()
/// @param id     a text parameter
/// @return its codes (ending with text::kCodeEnd), or nullptr (no such entry, not a text parameter)
inline const text::Code* text(uint16_t entry, uint8_t id)
{
   const Param* p = param(id);
   if (p == nullptr || p->kind != Kind::Text || !valid(entry))
   {
      return nullptr;
   }
   const uint8_t* at = data()->rom + p->offset + static_cast<uint32_t>(entry - 1u) * p->bytes;
   return data()->texts + static_cast<uint32_t>(load_value(at, p->bytes, false));
}

/// The items of an entry's list.
/// @param entry  1 to entries()
/// @param id     a list parameter
/// @return how many it has (0: none, or not a list)
inline uint16_t list_count(uint16_t entry, uint8_t id)
{
   const Param* p = param(id);
   if (p == nullptr || (p->flags & kFlagList) == 0 || !valid(entry))
   {
      return 0;
   }
   const uint8_t* col = data()->rom + p->offset + static_cast<uint32_t>(entry - 1u) * p->bytes;
   return static_cast<uint16_t>(load_value(col + p->bytes, p->bytes, false) - load_value(col, p->bytes, false));
}

/// One item of an entry's list.
/// @param entry  1 to entries()
/// @param id     a list parameter
/// @param i      0 to list_count() - 1
/// @return the item's value (as number() reads its kind), or 0 (no such item)
inline int32_t list_item(uint16_t entry, uint8_t id, uint16_t i)
{
   if (i >= list_count(entry, id))
   {
      return 0;
   }
   const Param& p = *param(id);
   const uint8_t* col = data()->rom + p.offset + static_cast<uint32_t>(entry - 1u) * p.bytes;
   const auto first = static_cast<uint32_t>(load_value(col, p.bytes, false));
   return load_value(data()->rom + p.items + (first + i) * p.item_bytes, p.item_bytes, (p.flags & kFlagSigned) != 0);
}

///@}
/// @name Save parameters
///@{

/// Sets an entry's value of a save parameter, kept within the parameter's [min, max].
/// @param entry  1 to entries()
/// @param id     a save parameter
/// @param value  the value
/// @return true when it was set (false: no such entry, or not a save parameter)
inline bool set(uint16_t entry, uint8_t id, int32_t value)
{
   const Param* p = param(id);
   if (p == nullptr || p->storage != Storage::Save || !valid(entry))
   {
      return false;
   }
   const int32_t v = value < p->min ? p->min : value > p->max ? p->max : value;
   store_value(data()->save + p->offset + static_cast<uint32_t>(entry - 1u) * p->bytes, p->bytes, v);
   return true;
}

/// Adds to an entry's value of a save parameter (a counter), kept within [min, max] (no overflow: P-18).
/// @param entry  1 to entries()
/// @param id     a save parameter
/// @param delta  what to add (negative: take away)
/// @return the new value (0: no such entry, or not a save parameter)
inline int32_t add(uint16_t entry, uint8_t id, int32_t delta)
{
   const int64_t sum = static_cast<int64_t>(number(entry, id)) + delta;
   const Param* p = param(id);
   if (p == nullptr || !set(entry, id, sum < p->min ? p->min : sum > p->max ? p->max : static_cast<int32_t>(sum)))
   {
      return 0;
   }
   return number(entry, id);
}

/// Every save parameter back to its default (a new game).
inline void clear()
{
   const Data* d = data();
   if (d == nullptr || d->save == nullptr)
   {
      return;
   }
   for (uint8_t k = 0; k < d->param_count; ++k)
   {
      if (d->params[k].storage != Storage::Save)
      {
         continue;
      }
      for (uint32_t e = 1; e <= d->entries; ++e)
      {
         set(static_cast<uint16_t>(e), k, d->params[k].initial);
      }
   }
}

///@}
/// @name Dexes
///@{

/// The build's dexes.
/// @return their count (bestiary_ids.h NUM_BESTIARY_DEXES)
inline uint8_t dex_count()
{
   const Data* d = data();
   return d != nullptr ? d->dex_count : 0;
}

/// A dex's numbers.
/// @param dex  the dex (bestiary_ids.h BESTIARY_DEX_...)
/// @return its count: numbers 1 to it (0: no such dex)
inline uint16_t dex_size(uint8_t dex)
{
   return dex < dex_count() ? data()->dexes[dex].count : 0;
}

/// An entry's number in a dex.
/// @param dex    the dex
/// @param entry  1 to entries()
/// @return its number, or kNoNumber (not in that dex, or no such dex or entry)
inline uint16_t number_in(uint8_t dex, uint16_t entry)
{
   if (dex >= dex_count() || !valid(entry))
   {
      return kNoNumber;
   }
   const Dex& x = data()->dexes[dex];
   return x.numbers == nullptr ? entry : x.numbers[entry - 1u];
}

/// The entry at a dex's number.
/// @param dex     the dex
/// @param number  1 to dex_size()
/// @return its entry, or kNoEntry
inline uint16_t entry_at(uint8_t dex, uint16_t number)
{
   if (number == kNoNumber || number > dex_size(dex))
   {
      return kNoEntry;
   }
   const Dex& x = data()->dexes[dex];
   return x.entries == nullptr ? number : x.entries[number - 1u];
}

///@}
/// @name Habitat
///@{

/// An entry's habitat records.
struct Span
{
   const Record* records;   ///< The first record (nullptr: none).
   uint16_t count;          ///< How many.
};

/// An entry's habitat: the areas where its species appears, each with its methods and conditions.
/// @param entry  1 to entries()
/// @return its records (none: no habitat function, a hidden habitat, no such entry or no area)
inline Span habitat(uint16_t entry)
{
   const Data* d = data();
   if (d == nullptr || d->habitat == nullptr || !valid(entry))
   {
      return Span{nullptr, 0};
   }
   const Habitat& h = *d->habitat;
   const uint16_t first = h.first[entry - 1u];
   const auto count = static_cast<uint16_t>(h.first[entry] - first);
   return Span{count != 0 ? &h.records[first] : nullptr, count};
}

/// Whether an entry's habitat is hidden (the manifest's override: the game shows it as unknown).
/// @param entry  1 to entries()
/// @return true when it is
inline bool habitat_hidden(uint16_t entry)
{
   const Data* d = data();
   if (d == nullptr || d->habitat == nullptr || !valid(entry))
   {
      return false;
   }
   const uint32_t bit = entry - 1u;
   return (d->habitat->hidden[bit / kBitsPerByte] & (1u << (bit % kBitsPerByte))) != 0;
}

/// An entry's record of one area.
/// @param entry  1 to entries()
/// @param area   the area (bestiary_ids.h BESTIARY_AREA_...)
/// @return it, or nullptr (the species does not appear there)
inline const Record* record_in(uint16_t entry, uint16_t area)
{
   const Span s = habitat(entry);
   for (uint16_t i = 0; i < s.count; ++i)
   {
      if (s.records[i].area == area)
      {
         return &s.records[i];
      }
   }
   return nullptr;
}

/// Whether an entry's species appears in an area.
/// @param entry  1 to entries()
/// @param area   the area
/// @return true when its habitat lists the area
inline bool in_area(uint16_t entry, uint16_t area)
{
   return record_in(entry, area) != nullptr;
}

/// Where an area sits in the worlds tree.
/// @param area  the area (bestiary_ids.h BESTIARY_AREA_...)
/// @return its place, or nullptr (no tree, or no such area)
inline const AreaPlace* area_place(uint16_t area)
{
   const Places* p = places_data();
   return p != nullptr && area < p->area_count ? &p->areas[area] : nullptr;
}

/// Whether an area sits under a level (that level or one below it).
/// @param area   the area
/// @param level  the kind of level
/// @param index  its index (world_ids.h WORLD_... / REGION_... / SUBREGION_...)
/// @return true when it does
inline bool area_in(uint16_t area, Level level, uint8_t index)
{
   const AreaPlace* a = area_place(area);
   if (a == nullptr || index == kNoLevel)
   {
      return false;
   }
   switch (level)
   {
   case Level::World:
      return a->world == index;
   case Level::Region:
      return a->region == index;
   case Level::Subregion:
      return a->subregion == index;
   }
   return false;
}

/// Whether an entry's habitat lists an area under a level (the habitat rolled up by level).
/// @param entry  1 to entries()
/// @param level  the kind of level
/// @param index  its index
/// @return true when one of its records' areas sits under it
inline bool in_level(uint16_t entry, Level level, uint8_t index)
{
   const Span s = habitat(entry);
   for (uint16_t i = 0; i < s.count; ++i)
   {
      if (area_in(s.records[i].area, level, index))
      {
         return true;
      }
   }
   return false;
}

/// Whether an entry lives in a subregion (an area of its habitat sits in it).
/// @param entry      1 to entries()
/// @param subregion  world_ids.h SUBREGION_...
/// @return true when it does
inline bool in_subregion(uint16_t entry, uint8_t subregion)
{
   return in_level(entry, Level::Subregion, subregion);
}

/// Whether an entry lives in a region (an area of its habitat sits in it or in one of its subregions).
/// @param entry   1 to entries()
/// @param region  world_ids.h REGION_...
/// @return true when it does
inline bool in_region(uint16_t entry, uint8_t region)
{
   return in_level(entry, Level::Region, region);
}

/// Whether an entry lives in a world.
/// @param entry  1 to entries()
/// @param world  world_ids.h WORLD_...
/// @return true when it does
inline bool in_world(uint16_t entry, uint8_t world)
{
   return in_level(entry, Level::World, world);
}

/// A dex's scope (a regional dex's level).
/// @param dex  0 to dex_count() - 1
/// @return its scope ({kNoLevel, kNoLevel}: the whole bestiary, no tree or no such dex)
inline DexScope dex_scope(uint8_t dex)
{
   const Places* p = places_data();
   return p != nullptr && dex < p->dex_count ? p->dexes[dex] : DexScope{kNoLevel, kNoLevel};
}

/// D-51: the habitat's tiers.
/// @return their count (0: no habitat, or no tiers)
inline uint8_t tier_count()
{
   const Data* d = data();
   return d != nullptr && d->habitat != nullptr && d->habitat->tiers != nullptr ? d->habitat->tiers->count : 0;
}

/// D-51: the methods of a mask below a bit (a record's tier values before that method's).
/// @param methods  a record's methods
/// @param below    the bit
/// @return how many of its bits are below it
inline uint32_t methods_below(uint16_t methods, uint32_t below)
{
   uint32_t n = 0;
   for (uint32_t b = 0; b < below && b < kMethodBits; ++b)
   {
      n += (methods >> b) & 1u;
   }
   return n;
}

/// D-51: an entry's spawn-rarity tier in an area, by one method (the manifest's tiers: 0 the most common).
/// @param entry   1 to entries()
/// @param area    the area (bestiary_ids.h BESTIARY_AREA_...)
/// @param method  the encounter method (encounter_ids.h), or kAnyMethod: the record's most common tier
/// @return the tier (bestiary_ids.h BESTIARY_TIER_<HABITAT>_<NAME>), or kNoTier (no tiers, the species does not
///         appear there by that method, or an added area)
inline uint8_t tier(uint16_t entry, uint16_t area, int32_t method)
{
   if (tier_count() == 0 || (method != kAnyMethod && (method < 0 || method >= static_cast<int32_t>(kMethodBits))))
   {
      return kNoTier;
   }
   const Tiers& t = *data()->habitat->tiers;
   const Span s = habitat(entry);
   uint32_t at = s.count != 0 ? t.first[entry - 1u] : 0;
   for (uint16_t i = 0; i < s.count; ++i)
   {
      const uint16_t methods = s.records[i].methods;
      if (s.records[i].area != area)
      {
         at += methods_below(methods, kMethodBits);   // past this record's values
         continue;
      }
      if (method != kAnyMethod)
      {
         const bool has = ((methods >> method) & 1u) != 0;
         return has ? t.values[at + methods_below(methods, static_cast<uint32_t>(method))] : kNoTier;
      }
      uint8_t best = kNoTier;   // the lowest index: the most common
      for (uint32_t k = 0; k < methods_below(methods, kMethodBits); ++k)
      {
         best = t.values[at + k] < best ? t.values[at + k] : best;
      }
      return best;
   }
   return kNoTier;
}

///@}
/// @name Research
///@{

/// D-52: the research function's tasks.
/// @return their count (bestiary_ids.h NUM_BESTIARY_TASKS; 0: no research function)
inline uint8_t task_count()
{
   const Research* r = research_data();
   return r != nullptr ? r->task_count : 0;
}

/// D-52: whether a research task is one of an entry's (it names no entries, or names this one).
/// @param task   0 to task_count() - 1
/// @param entry  1 to entries()
/// @return true when it is (false: no such task or entry)
inline bool task_applies(uint8_t task, uint16_t entry)
{
   if (task >= task_count() || !valid(entry))
   {
      return false;
   }
   const Research& r = *research_data();
   const ResearchTask& t = r.tasks[task];
   for (uint16_t k = 0; k < t.entry_count; ++k)
   {
      if (r.entries[t.first_entry + k] == entry)
      {
         return true;
      }
   }
   return t.entry_count == 0;
}

/// D-52: the steps of a task an entry has reached (its counter at least each step's least value).
/// @param entry  1 to entries()
/// @param task   0 to task_count() - 1
/// @return 0 to the task's step count (0: not one of the entry's tasks)
inline uint8_t task_steps(uint16_t entry, uint8_t task)
{
   if (!task_applies(task, entry))
   {
      return 0;
   }
   const Research& r = *research_data();
   const ResearchTask& t = r.tasks[task];
   const int32_t counter = number(entry, t.counter);
   uint8_t reached = 0;
   while (reached < t.step_count && counter >= r.steps[t.first_step + reached].at_least)
   {
      ++reached;   // the steps' least values rise: the first one not reached ends the run
   }
   return reached;
}

/// D-52: the points one task gives an entry (the points of every step it has reached).
/// @param entry  1 to entries()
/// @param task   0 to task_count() - 1
/// @return the points
inline uint32_t task_points(uint16_t entry, uint8_t task)
{
   const uint8_t reached = task_steps(entry, task);
   uint32_t points = 0;
   for (uint8_t k = 0; k < reached; ++k)
   {
      points += research_data()->steps[research_data()->tasks[task].first_step + k].points;
   }
   return points;
}

/// D-52: an entry's research points (every task's of the entry).
/// @param entry  1 to entries()
/// @return the points (0: no research function, or no such entry)
inline uint32_t research_points(uint16_t entry)
{
   uint32_t points = 0;
   for (uint8_t k = 0; k < task_count(); ++k)
   {
      points += task_points(entry, k);
   }
   return points;
}

/// D-52: an entry's research level: the levels whose points its research points reach.
/// @param entry  1 to entries()
/// @return 0 to the research's level count
inline uint8_t research_level(uint16_t entry)
{
   const Research* r = research_data();
   if (r == nullptr)
   {
      return 0;
   }
   const uint32_t points = research_points(entry);
   uint8_t level = 0;
   while (level < r->level_count && points >= r->levels[level])
   {
      ++level;
   }
   return level;
}

/// D-52: raises an entry's research counters for an event: every task of the entry that the event raises (and, for
/// MoveUsed, whose move is the one used or kAnyMove) adds one to its counter, kept within the counter's range.
/// @param entry  1 to entries()
/// @param event  what happened
/// @param move   MoveUsed: the move used (else kAnyMove)
/// @return the counters raised
inline uint8_t raise_entry(uint16_t entry, TaskEvent event, uint16_t move = kAnyMove)
{
   uint8_t raised = 0;
   for (uint8_t k = 0; k < task_count(); ++k)
   {
      const ResearchTask& t = research_data()->tasks[k];
      if (t.event != event || (t.move != kAnyMove && t.move != move) || !task_applies(k, entry))
      {
         continue;
      }
      add(entry, t.counter, 1);   // saturates at the counter's max (P-18)
      ++raised;
   }
   return raised;
}

/// D-52: raises the research counters of a species' entry for an event (the battle's port calls it). The entry is
/// the species' first (entry_of(): one species may fill several entries, e.g. forms; raise_entry() names one).
/// @param event    what happened
/// @param species  the creature's species index
/// @param move     MoveUsed: the move used (else kAnyMove)
/// @return the counters raised (0: no research function, or no entry of the species)
inline uint8_t raise_event(TaskEvent event, uint16_t species, uint16_t move = kAnyMove)
{
   if (task_count() == 0)
   {
      return 0;   // no research: not even the entry search
   }
   return raise_entry(entry_of(species), event, move);
}

///@}
/// @name Reveal
///@{

/// D-51: whether one reveal condition holds for an entry.
/// @param test   the condition
/// @param entry  1 to entries()
/// @return true when it does
inline bool reveal_holds(const RevealTest& test, uint16_t entry)
{
   switch (test.when)
   {
   case RevealWhen::Seen:
      return capsule::dex::seen(entry) || capsule::dex::caught(entry);
   case RevealWhen::Caught:
      return capsule::dex::caught(entry);
   case RevealWhen::AtLeast:
      return number(entry, test.param) >= test.at_least;
   case RevealWhen::ResearchLevel:
      return static_cast<int32_t>(research_level(entry)) >= test.at_least;
   case RevealWhen::NUM_WHENS:
      break;
   }
   return false;
}

/// D-51: whether an entry shows a parameter or a function (the reveal function's rules over its dex state, the dex's
/// seen and caught sets, and its save counters). A subject no rule names is always shown; one that rules name is
/// shown when every condition of one of them holds.
/// @param entry    1 to entries()
/// @param subject  a parameter (BESTIARY_PARAM_...) or a function (BESTIARY_FUNCTION_...)
/// @return true when it is shown (false: no such entry)
inline bool shown(uint16_t entry, uint8_t subject)
{
   if (!valid(entry))
   {
      return false;
   }
   const Reveal* r = data()->reveal;
   if (r == nullptr)
   {
      return true;
   }
   bool named = false;
   for (uint16_t i = 0; i < r->rule_count; ++i)
   {
      const RevealRule& rule = r->rules[i];
      if (rule.subject != subject)
      {
         continue;
      }
      named = true;
      bool all = true;
      for (uint16_t k = 0; k < rule.count && all; ++k)
      {
         all = reveal_holds(r->tests[rule.first + k], entry);
      }
      if (all)
      {
         return true;
      }
   }
   return !named;
}

///@}

/// @name Held items
///@{

/// The chance scale of held_chance(): hundredths of a percent (10000: always).
inline constexpr uint32_t kChanceScale = 10000;

/// An entry's unowned held items.
struct HeldSpan
{
   const HeldItem* items;   ///< The first one (nullptr: none).
   uint16_t count;          ///< How many.
};

/// An entry's unowned held items: the items a creature of its species met without an owner holds, each with its share.
/// @param entry  1 to entries()
/// @return its items (none: no held_items function, no such entry, or its species lists none)
inline HeldSpan held_items(uint16_t entry)
{
   const HeldItems* h = held_items_data();
   if (h == nullptr || !valid(entry))
   {
      return HeldSpan{nullptr, 0};
   }
   const uint16_t first = h->first[entry - 1u];
   const auto count = static_cast<uint16_t>(h->first[entry] - first);
   return HeldSpan{count != 0 ? &h->list[first] : nullptr, count};
}

/// One of an entry's unowned held items.
/// @param entry  1 to entries()
/// @param k      0 to held_items().count - 1
/// @return the item id, or 0 (no such item)
inline uint16_t held_item(uint16_t entry, uint16_t k)
{
   const HeldSpan s = held_items(entry);
   return k < s.count ? s.items[k].item : uint16_t{0};
}

/// The chance of one of an entry's unowned held items, scaled.
/// @param entry  1 to entries()
/// @param k      0 to held_items().count - 1
/// @param scale  what the whole draw is worth (kChanceScale: hundredths of a percent)
/// @return share * scale / out_of, rounded down (0: no such item)
inline uint32_t held_chance(uint16_t entry, uint16_t k, uint32_t scale = kChanceScale)
{
   const HeldSpan s = held_items(entry);
   if (k >= s.count)
   {
      return 0;
   }
   const uint32_t out_of = held_items_data()->out_of;
   return out_of != 0 ? s.items[k].share * scale / out_of : 0;
}

///@}

} // namespace capsule::bestiary
