/// @file
/// The bestiary (D-45): a game's entries, the parameters its manifest declares for them, any number of dexes (each its
/// own numbering over the entries) and the functions the engine computes for them (the first: the habitat, the areas
/// where an entry's species appears in the world's encounter tables).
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
/// Every function is inline over data() and reads the ROM tables with the little-endian helpers (P-19), so a program
/// links only what it calls.
#pragma once

#include "capsule/core/endian.h"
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

/// The habitat function's result (tools/bestiary_compiler.py: the world's encounter tables, then the overrides).
struct Habitat
{
   const Record* records;      ///< Every entry's records, entry by entry, each entry's in area order.
   const uint16_t* first;      ///< entries() + 1 offsets: entry e's records are [first[e - 1], first[e]).
   const uint8_t* hidden;      ///< One bit per entry (entry e: bit (e - 1) % 8 of byte (e - 1) / 8): its habitat
                               ///< is hidden (it has no records).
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
   const Names* names;           ///< Debug names, or nullptr.
};

/// The build's bestiary (link time: the generated source of a project's "bestiary" defines it; the engine's default
/// answers nullptr).
/// @return it, or nullptr when the project names none
const Data* data();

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

///@}

} // namespace capsule::bestiary
