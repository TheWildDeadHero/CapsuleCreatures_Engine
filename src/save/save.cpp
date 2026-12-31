/// @file
/// The engine save image (see capsule/save/save.h): versioned sections sized from the manifests, streamed to and
/// from the save medium through a small buffer, a checksum per section and one over the header and table; loading
/// migrates sections of older shapes (C6).
///
/// Code size (C6, review4 finding 22): the byte streams are two plain structs whose per-byte functions are out of
/// line (no template instantiated per stream kind); every section has one encoder and one decoder.
///
/// C7 (final review): copies lie in fixed slots (slot_bytes()), reading stages every section it loads before any
/// lands (the stack stage, then the caller's Stage), sequences compare by serial-number arithmetic (newer()).
#include "capsule/save/save.h"

#include "capsule/bestiary/bestiary.h"
#include "capsule/call/data.h"
#include "capsule/core/memory.h"
#include "capsule/dex/dex.h"
#include "capsule/exclude_config.h"
#include "capsule/hal/save.h"
#include "capsule/script/data.h"
#include "capsule/stats/stats.h"

#include <initializer_list>

namespace capsule::save
{

namespace
{

/// @name Header field offsets
///@{
constexpr uint32_t kMagicOffset = 0;      ///< Magic word.
constexpr uint32_t kVersionOffset = 4;    ///< Format version (16 bits).
constexpr uint32_t kCountOffset = 6;      ///< Section count (8 bits).
constexpr uint32_t kSequenceOffset = 8;   ///< Sequence number.
constexpr uint32_t kBytesOffset = 12;     ///< Bytes after the header.
constexpr uint32_t kChecksumOffset = 16;  ///< Header checksum (not hashed).
constexpr uint32_t kChecksumBytes = 4;    ///< Its size.
///@}
/// @name Section table entry field offsets
///@{
constexpr uint32_t kEntryId = 0;          ///< Section id.
constexpr uint32_t kEntryVersion = 1;     ///< The section's own version.
constexpr uint32_t kEntrySize = 4;        ///< Its bytes.
constexpr uint32_t kEntryChecksum = 8;    ///< Checksum of its bytes.
///@}
/// @name Section versions this build writes and reads
///@{
constexpr uint8_t kBagVersion = 2;        ///< G1: the bag's slots as they are, pocket by pocket.
constexpr uint8_t kBagVersionEntries = 1;   ///< The bag's filled slots as entries (loads by adding them).
constexpr uint8_t kPartyVersion = 1;      ///< Party with its layout hash.
constexpr uint8_t kBoxesVersion = 1;      ///< Boxes with their geometry.
constexpr uint8_t kScriptVersion = 1;     ///< Script sub-banks with their shape hashes.
constexpr uint8_t kNurseryVersion = 1;    ///< B2: one nursery with its geometry.
constexpr uint8_t kNurseryVersionSeveral = 2;   ///< Several nurseries by key (a build with one loads it too).
constexpr uint8_t kGameVersion = 1;       ///< N3: the game's block with its own version and size.
constexpr uint8_t kClockVersion = 2;      ///< M6a K1: the clock's saved state (M6a K4: the last events day).
constexpr uint8_t kClockVersionNoEvents = 1;   ///< M6a K4: the Clock section before the last events day (loads).
constexpr uint8_t kPlotsVersion = 1;      ///< M6a K2: the plots' records.
constexpr uint8_t kStatsVersion = 1;      ///< G2: the game statistics by key.
constexpr uint8_t kDexVersion = 1;        ///< G3: the dex's two sets.
constexpr uint8_t kBestiaryVersion = 1;   ///< D-45: the bestiary's save parameters by key.
constexpr uint8_t kContactsVersion = 1;   ///< The contact lists by key.
///@}
/// Copies of the image a medium keeps at most (the older one takes the next write).
constexpr int kMaxCopies = 2;
/// Bytes the image streams through at a time: an Atmel flash page (C7), and every flush of a write starts on a
/// page boundary (a slot starts on an erase unit), so each page is programmed once per write.
constexpr uint32_t kChunk = 128;
/// Bytes of the header and the longest table.
constexpr uint32_t kHeadRoom = kHeaderBytes + kMaxSections * kSectionEntryBytes;
/// Times a medium read is tried before it counts as failed.
constexpr int kReadRetries = 3;
#if defined(CAPSULE_SAVE_STAGE_BYTES)
/// Bytes of the built-in stage (a test build sets a small one: CAPSULE_SAVE_STAGE_BYTES).
constexpr uint32_t kStageBytes = CAPSULE_SAVE_STAGE_BYTES;
/// The built-in stage lives on the stack while read() runs.
#define CAPSULE_SAVE_STAGE_ON_STACK 1
#elif defined(CAPSULE_PLATFORM_GBA)
/// Bytes of the built-in stage the sections a read loads are staged in, back to back, before any lands (C7). GBA:
/// on the stack (IWRAM) while read() runs; the bag, party and script sections fit, the storage boxes need the
/// caller's Stage (see save.h).
constexpr uint32_t kStageBytes = 0x800u;
/// The built-in stage lives on the stack while read() runs.
#define CAPSULE_SAVE_STAGE_ON_STACK 1
#else
/// Bytes of the built-in stage (C7): the whole budget, a static buffer (hosts have the room), so every image stages.
constexpr uint32_t kStageBytes = kSaveBudget;
/// The built-in stage (hosts).
uint8_t g_stage[kStageBytes];
#endif
/// Half of the serial-number space (RFC 1982: a sequence is newer when it is less than this ahead).
constexpr uint32_t kSerialHalf = 0x80000000u;
/// Bits per byte.
constexpr uint32_t kByteBits = 8;
/// The low byte of a value.
constexpr uint32_t kByteMask = 0xFFu;
/// Bytes of a 16-bit value.
constexpr int kU16Bytes = 2;
/// Bytes of a 32-bit value.
constexpr int kU32Bytes = 4;
/// Bits of a 32-bit value.
constexpr uint32_t kU32Bits = 32;
/// Most nurseries an image's Nursery section may list (the most any platform's build has).
constexpr uint8_t kMaxImageNurseries = 8;
static_assert(combine::kMaxNurseries <= kMaxImageNurseries, "a build's own nurseries load");
static_assert(combine::kMaxNurserySlots <= 8, "a nursery's used bits are one byte");
/// NurseryPlan: no such nursery in this build.
constexpr uint8_t kNowhere = 0xFF;
/// D-45: the most save parameters an image's Bestiary section may list (the bestiary compiler's parameter limit).
constexpr uint8_t kMaxBestiaryParams = 64;
/// Most contact lists an image's Contacts section may name (the most any platform's build has).
constexpr uint8_t kMaxImageContactLists = 8;
static_assert(call::kMaxLists <= kMaxImageContactLists, "a build's own contact lists load");

/// FNV-1a 32 step.
/// @param h  hash so far
/// @param b  next byte
/// @return the hash
constexpr uint32_t fnv(uint32_t h, uint8_t b)
{
   return (h ^ b) * monster::kFnvPrime;
}

/// A little-endian value of bytes.
/// @param p  its first byte
/// @param n  bytes (1 to 4)
/// @return the value
uint32_t get_le(const uint8_t* p, int n)
{
   uint32_t v = 0;
   for (int k = 0; k < n; ++k)
   {
      v |= static_cast<uint32_t>(p[k]) << (static_cast<uint32_t>(k) * kByteBits);
   }
   return v;
}

/// Writes a little-endian value.
/// @param p  its first byte
/// @param v  the value
/// @param n  bytes (1 to 4)
void put_le(uint8_t* p, uint32_t v, int n)
{
   for (int k = 0; k < n; ++k)
   {
      p[k] = static_cast<uint8_t>((v >> (static_cast<uint32_t>(k) * kByteBits)) & kByteMask);
   }
}

/// A size rounded up to whole units.
/// @param v     bytes
/// @param unit  unit (1 or more)
/// @return the rounded size
uint32_t round_up(uint32_t v, uint32_t unit)
{
   return unit <= 1 ? v : (v + unit - 1) / unit * unit;
}

/// The medium's erase unit (1 or more).
/// @return bytes
uint32_t unit_bytes()
{
   const uint32_t unit = hal::save::erase_unit();
   return unit == 0 ? 1 : unit;
}

/// Bytes one copy of this build's largest image takes on the medium.
/// @return whole erase units holding it
uint32_t copy_bytes()
{
   return round_up(image_size(), unit_bytes());
}

/// Medium offset of a copy's slot (C7: from the medium alone, never from an image's size).
/// @param k  copy index
/// @return its first byte
uint32_t copy_base(int k)
{
   return slot_bytes() * static_cast<uint32_t>(k);
}

/// Bytes a copy may take from its slot's start. Writing copy 0: its slot when the medium keeps two copies, else the
/// whole medium; reading copy 0: the whole medium (an image an earlier one-copy build wrote); copy 1: the medium
/// past its slot's start.
/// @param k        copy index
/// @param writing  true: room for a write
/// @return bytes
uint32_t copy_room(int k, bool writing)
{
   const uint32_t capacity = hal::save::capacity();
   if (k == 0)
   {
      return writing && copy_count() == kMaxCopies ? slot_bytes() : capacity;
   }
   return capacity - copy_base(k);
}

/// Whether one sequence number is newer than another (RFC 1982 serial-number arithmetic: a write after
/// 0xFFFFFFFF counts on from 0 and is still the newer one).
/// @param a  a sequence
/// @param b  another
/// @return true if @p a is newer than @p b
bool newer(uint32_t a, uint32_t b)
{
   return a != b && a - b < kSerialHalf;
}

/// Bytes of the storage's used bits of a box geometry.
/// @param slots  slots
/// @return bytes
uint32_t used_bytes(uint32_t slots)
{
   return storage::used_bytes_for(slots);
}

// -- the storage module's cut point (D-36 package 3: a build that leaves storage out saves an empty storage, the
// -- same bytes as a game without boxes, so the image does not change)

/// The box geometry the codec writes and reads.
/// @return the build's (storage::kStorage), or no boxes when the storage module is left out
const storage::StorageData& box_shape()
{
   static constexpr storage::StorageData kNoBoxes = {};
   if constexpr (exclude::kStorage)
   {
      return kNoBoxes;
   }
   else
   {
      return storage::kStorage;
   }
}

/// Slots of every box (storage::slot_count() of box_shape()).
/// @return the count
uint32_t box_slots()
{
   return static_cast<uint32_t>(box_shape().box_count * box_shape().box_size);   // as slot_count()
}

/// Whether a slot holds a record (storage::used()).
/// @param st    the storage
/// @param slot  slot index
/// @return true if used; never without the storage module
bool slot_used(const storage::Storage& st, int slot)
{
   if constexpr (exclude::kStorage)
   {
      return false;
   }
   else
   {
      return storage::used(st, slot);
   }
}

/// Empties every box (storage::clear(): the used bits and the current box).
/// @param st  the storage
void clear_boxes(storage::Storage& st)
{
   if constexpr (exclude::kStorage)
   {
      for (uint16_t k = 0; k < st.used_capacity; ++k)
      {
         st.used[k] = 0;
      }
      st.current = 0;
   }
   else
   {
      storage::clear(st);
   }
}

/// Whether the build's boxes fit a storage (storage::fits()).
/// @param st  the storage
/// @return true if they fit; always without the storage module (no boxes)
bool boxes_fit(const storage::Storage& st)
{
   if constexpr (exclude::kStorage)
   {
      return true;
   }
   else
   {
      return storage::fits(st);
   }
}

// -- streams -----------------------------------------------------------------------------------------------------

/// Bytes read off the medium (through a chunk buffer) or out of a staged copy, hashed as they go. Reading past the
/// section's end gives zeros (a shorter older section reads as zero-filled).
struct Source
{
   const uint8_t* mem;   ///< Staged bytes, or nullptr: the medium.
   uint32_t at;          ///< Medium offset of the next fill (or index into mem).
   uint32_t left;        ///< Bytes left in the section.
   uint32_t hash;        ///< FNV-1a 32 of the bytes so far.
   bool ok;              ///< No medium error so far.
   uint32_t n;           ///< Bytes in buf.
   uint32_t pos;         ///< Next byte in buf.
   uint8_t buf[kChunk];  ///< Bytes read ahead.
};

/// A source over a section.
/// @param s     the source (out)
/// @param mem   staged bytes, or nullptr: the medium
/// @param at    the section's medium offset (or 0 for staged bytes)
/// @param size  its bytes
void open(Source& s, const uint8_t* mem, uint32_t at, uint32_t size)
{
   s.mem = mem;
   s.at = at;
   s.left = size;
   s.hash = monster::kFnvOffsetBasis;
   s.ok = true;
   s.n = 0;
   s.pos = 0;
}

/// Reads medium bytes, retried (kReadRetries).
/// @param at    offset
/// @param dst   destination
/// @param size  bytes
/// @return false when every try failed
[[gnu::noinline]] bool read_medium(uint32_t at, uint8_t* dst, uint32_t size)
{
   for (int t = 0; t < kReadRetries; ++t)
   {
      if (hal::save::read(at, dst, size))
      {
         return true;
      }
   }
   return false;
}

/// The next byte of a source.
/// @param s  the source
/// @return it (0 past the section's end or after a medium error)
[[gnu::noinline]] uint8_t next(Source& s)
{
   if (s.left == 0)
   {
      return 0;
   }
   --s.left;
   uint8_t b = 0;
   if (s.mem != nullptr)
   {
      b = s.mem[s.at++];
   }
   else
   {
      if (s.pos == s.n)
      {
         // a whole chunk, or what is left of the section
         s.n = s.left + 1 < kChunk ? s.left + 1 : kChunk;
         s.ok = s.ok && read_medium(s.at, s.buf, s.n);
         s.at += s.n;
         s.pos = 0;
      }
      b = s.ok ? s.buf[s.pos] : 0;
      ++s.pos;
   }
   s.hash = fnv(s.hash, b);
   return b;
}

/// The next little-endian value of a source.
/// @param s      the source
/// @param bytes  its size (1 to 4)
/// @return the value
[[gnu::noinline]] uint32_t next_le(Source& s, int bytes)
{
   uint32_t v = 0;
   for (int k = 0; k < bytes; ++k)
   {
      v |= static_cast<uint32_t>(next(s)) << (static_cast<uint32_t>(k) * kByteBits);
   }
   return v;
}

/// Skips bytes of a source (hashed).
/// @param s  the source
/// @param n  bytes
void skip(Source& s, uint32_t n)
{
   for (uint32_t k = 0; k < n; ++k)
   {
      next(s);
   }
}

/// Bytes hashed (the first pass of a write) or written to the medium through a chunk buffer.
struct Sink
{
   bool emit;            ///< false: hashed and counted only.
   uint32_t at;          ///< Medium offset of the next flush.
   uint32_t hash;        ///< FNV-1a 32 of the bytes so far.
   uint32_t size;        ///< Bytes so far.
   bool ok;              ///< No medium error so far.
   uint32_t n;           ///< Bytes in buf.
   uint8_t buf[kChunk];  ///< Pending bytes.
};

/// A sink.
/// @param s     the sink (out)
/// @param emit  false: hash only
/// @param at    medium offset of the first byte
void open(Sink& s, bool emit, uint32_t at)
{
   s.emit = emit;
   s.at = at;
   s.hash = monster::kFnvOffsetBasis;
   s.size = 0;
   s.ok = true;
   s.n = 0;
}

/// Writes the buffered bytes.
/// @param s  the sink
[[gnu::noinline]] void flush(Sink& s)
{
   if (s.n != 0)
   {
      s.ok = s.ok && hal::save::program(s.at, s.buf, s.n);
      s.at += s.n;
      s.n = 0;
   }
}

/// One byte into a sink.
/// @param s  the sink
/// @param b  the byte
[[gnu::noinline]] void put(Sink& s, uint8_t b)
{
   s.hash = fnv(s.hash, b);
   ++s.size;
   if (s.emit)
   {
      s.buf[s.n++] = b;
      if (s.n == kChunk)
      {
         flush(s);
      }
   }
}

/// A little-endian value into a sink.
/// @param s      the sink
/// @param v      the value
/// @param bytes  its size (1 to 4)
[[gnu::noinline]] void put_le(Sink& s, uint32_t v, int bytes)
{
   for (int k = 0; k < bytes; ++k)
   {
      put(s, static_cast<uint8_t>((v >> (static_cast<uint32_t>(k) * kByteBits)) & kByteMask));
   }
}

/// Raw bytes into a sink.
/// @param s     the sink
/// @param p     bytes
/// @param size  count
void put_block(Sink& s, const uint8_t* p, uint32_t size)
{
   for (uint32_t k = 0; k < size; ++k)
   {
      put(s, p[k]);
   }
}

// -- the table ---------------------------------------------------------------------------------------------------

/// One section table entry.
struct Entry
{
   uint8_t id;          ///< Section id.
   uint8_t version;     ///< Its version.
   uint32_t size;       ///< Its bytes.
   uint32_t checksum;   ///< Their checksum.
   uint32_t offset;     ///< Medium offset of its first byte (reading), or 0.
};

/// What a copy's header and table say.
struct Table
{
   uint32_t sequence;              ///< Sequence number.
   uint8_t count;                  ///< Entries.
   Entry entries[kMaxSections];    ///< The table.
};

/// The entry of a section in a table.
/// @param t   the table
/// @param id  the section
/// @return the entry, or nullptr when the image has none
const Entry* find(const Table& t, Section id)
{
   for (uint8_t k = 0; k < t.count; ++k)
   {
      if (t.entries[k].id == static_cast<uint8_t>(id))
      {
         return &t.entries[k];
      }
   }
   return nullptr;
}

/// Reads and checks a copy's header and table.
/// @param k  copy index
/// @param t  the table (out)
/// @return Ok, Empty, OtherVersion, Corrupt or MediumError
Status read_table(int k, Table& t)
{
   uint8_t head[kHeadRoom];
   const uint32_t base = copy_base(k);
   const uint32_t room = copy_room(k, false);
   if (!read_medium(base, head, kHeaderBytes))
   {
      return Status::MediumError;
   }
   if (get_le(head + kMagicOffset, kU32Bytes) != kMagic)
   {
      return Status::Empty;
   }
   // G2: an image of the version before (a table of up to 8 entries) reads the same way
   const uint32_t format = get_le(head + kVersionOffset, kU16Bytes);
   if (format != kVersion && format != kVersionEightSections)
   {
      return Status::OtherVersion;
   }
   t.count = head[kCountOffset];
   t.sequence = get_le(head + kSequenceOffset, kU32Bytes);
   const uint32_t table_bytes = t.count * kSectionEntryBytes;
   if (t.count > kMaxSections || get_le(head + kBytesOffset, kU32Bytes) > room - kHeaderBytes)
   {
      return Status::Corrupt;
   }
   if (!read_medium(base + kHeaderBytes, head + kHeaderBytes, table_bytes))
   {
      return Status::MediumError;
   }
   uint32_t h = monster::kFnvOffsetBasis;
   for (uint32_t b = 0; b < kHeaderBytes + table_bytes; ++b)
   {
      if (b < kChecksumOffset || b >= kChecksumOffset + kChecksumBytes)
      {
         h = fnv(h, head[b]);
      }
   }
   if (h != get_le(head + kChecksumOffset, kU32Bytes))
   {
      return Status::Corrupt;
   }
   // the sections follow the table in its order; each must lie inside the copy
   uint32_t at = kHeaderBytes + table_bytes;
   for (uint8_t e = 0; e < t.count; ++e)
   {
      const uint8_t* p = head + kHeaderBytes + e * kSectionEntryBytes;
      Entry& en = t.entries[e];
      en.id = p[kEntryId];
      en.version = p[kEntryVersion];
      en.size = get_le(p + kEntrySize, kU32Bytes);
      en.checksum = get_le(p + kEntryChecksum, kU32Bytes);
      if (en.size > room - at)
      {
         return Status::Corrupt;
      }
      en.offset = base + at;
      at += en.size;
   }
   return Status::Ok;
}

/// Checks a copy whole: header, table and every section's checksum (nothing is stored).
/// @param k  copy index
/// @param t  its table (out)
/// @return Ok when it is a valid image, else why not
Status check_copy(int k, Table& t)
{
   const Status st = read_table(k, t);
   if (st != Status::Ok)
   {
      return st;
   }
   for (uint8_t e = 0; e < t.count; ++e)
   {
      Source s{};
      open(s, nullptr, t.entries[e].offset, t.entries[e].size);
      skip(s, t.entries[e].size);
      if (!s.ok)
      {
         return Status::MediumError;
      }
      if (s.hash != t.entries[e].checksum)
      {
         return Status::Corrupt;
      }
   }
   return Status::Ok;
}

/// The newest valid copy.
/// @param t    its table (out)
/// @param why  the most telling reason when none is valid (out)
/// @return its index, or -1 (then @p why says why)
int newest_copy(Table& t, Status& why)
{
   int best = -1;
   why = Status::Empty;
   const int copies = copy_count();
   if (copies == 0)
   {
      why = Status::NoRoom;
      return -1;
   }
   // every slot, also with one copy: a slot an earlier two-copy build wrote may hold the newest image
   const int slots = slot_bytes() == 0 ? 1 : kMaxCopies;
   for (int k = 0; k < slots && copy_base(k) + kHeaderBytes <= hal::save::capacity(); ++k)
   {
      Table c{};
      const Status st = check_copy(k, c);
      if (st == Status::Ok)
      {
         if (best < 0 || newer(c.sequence, t.sequence))
         {
            best = k;
            t = c;
         }
      }
      else if (st != Status::Empty)
      {
         why = st;   // a copy that is there but unusable says more than an empty one
      }
   }
   return best;
}

// -- Bag -----------------------------------------------------------------------------------------------------------

/// An item's stable key (0 for no item or one past the table).
/// @param item  item id
/// @return its key
uint32_t key_of(uint16_t item)
{
   using inventory::kInventory;
   return kInventory.item_keys != nullptr && item != 0 && item < kInventory.item_count ? kInventory.item_keys[item]
                                                                                       : 0;
}

/// The bag (version 2, G1): per pocket its slots as they are, item key and count, up to its last filled slot.
/// @param s    the sink
/// @param bag  the bag, or nullptr: none
void encode_bag(Sink& s, const inventory::Bag* bag)
{
   using inventory::kInventory;
   const uint8_t pockets = bag != nullptr ? kInventory.pocket_count : 0;
   put(s, pockets);
   for (uint8_t p = 0; p < pockets; ++p)
   {
      int span = 0;
      const inventory::BagSlot* slots = inventory::pocket_slots(*bag, p, span);
      // a pocket's trailing empty slots are left out (a pocket keeping empty slots spans its capacity)
      while (span > 0 && slots[span - 1].item == 0)
      {
         --span;
      }
      put_le(s, static_cast<uint32_t>(span), kU16Bytes);
      for (int k = 0; k < span; ++k)
      {
         put_le(s, key_of(slots[k].item), kU32Bytes);
         put_le(s, slots[k].count, kU16Bytes);
      }
   }
}

/// One loaded entry into its own pocket (version 1, and a slot version 2 cannot keep in place).
/// @param bag    the bag
/// @param item   item id (0: an item the build does not have)
/// @param count  how many
/// @param notes  what migrating changed, or nullptr
void add_entry(inventory::Bag& bag, uint16_t item, uint32_t count, Notes* notes)
{
   using inventory::kInventory;
   const uint8_t pocket = inventory::item_pocket(item);
   const uint16_t most = pocket != inventory::kNoPocket ? kInventory.pockets[pocket].quantity_max : 0;
   bool clamped = false;
   if (count > most)
   {
      count = most;   // review4 finding 2: a lowered quantity_max
      clamped = true;
   }
   const bool added = count != 0 && inventory::add(bag, item, count);
   if (notes != nullptr)
   {
      notes->dropped_items = static_cast<uint16_t>(notes->dropped_items + (added ? 0 : 1));
      notes->clamped_items = static_cast<uint16_t>(notes->clamped_items + (added && clamped ? 1 : 0));
   }
}

/// Loads version 1 bag entries into an empty bag (dropping unknown items and entries without room, clamping counts).
/// @param s      the source over the section
/// @param bag    the bag, or nullptr: only read
/// @param notes  what migrating changed, or nullptr
void decode_bag_entries(Source& s, inventory::Bag* bag, Notes* notes)
{
   const uint32_t n = next_le(s, kU16Bytes);
   for (uint32_t k = 0; k < n; ++k)
   {
      const uint32_t key = next_le(s, kU32Bytes);
      const uint32_t count = next_le(s, kU16Bytes);
      if (bag != nullptr)
      {
         add_entry(*bag, inventory::item_of_key(key), count, notes);
      }
   }
}

/// Loads a version 2 bag: each slot back in place where its pocket still takes it, else through its own pocket.
/// @param s      the source over the section
/// @param bag    the bag, or nullptr: only read
/// @param notes  what migrating changed, or nullptr
void decode_bag_slots(Source& s, inventory::Bag* bag, Notes* notes)
{
   using inventory::kInventory;
   const uint8_t pockets = next(s);
   for (uint8_t p = 0; p < pockets; ++p)
   {
      const uint32_t n = next_le(s, kU16Bytes);
      const bool kept = bag != nullptr && p < kInventory.pocket_count;
      const inventory::PocketData* pd = kept ? &kInventory.pockets[p] : nullptr;
      const bool in_place = pd != nullptr && (pd->flags & inventory::kPocketKeepsEmpty) != 0;
      for (uint32_t k = 0; k < n; ++k)
      {
         const uint32_t key = next_le(s, kU32Bytes);
         uint32_t count = next_le(s, kU16Bytes);
         if (bag == nullptr || key == 0)
         {
            continue;   // only read, or a kept empty slot (already empty)
         }
         const uint16_t item = inventory::item_of_key(key);
         if (pd == nullptr || !inventory::accepts(p, item))
         {
            add_entry(*bag, item, count, notes);   // a pocket the build no longer has, or no longer takes it
            continue;
         }
         const bool clamped = count > pd->quantity_max;
         count = clamped ? pd->quantity_max : count;
         bool placed = false;
         if (in_place && k < pd->capacity && count != 0)
         {
            bag->slots[pd->first + k] = inventory::BagSlot{item, static_cast<uint16_t>(count)};
            placed = true;
         }
         else if (!in_place)
         {
            placed = count != 0 && inventory::add_to(*bag, p, item, count);   // in saved order (appended or sorted)
         }
         if (notes != nullptr)
         {
            notes->dropped_items = static_cast<uint16_t>(notes->dropped_items + (placed ? 0 : 1));
            notes->clamped_items = static_cast<uint16_t>(notes->clamped_items + (placed && clamped ? 1 : 0));
         }
      }
   }
}

/// Loads a bag section of either version into an empty bag.
/// @param s        the source over the section
/// @param bag      the bag, or nullptr: only read
/// @param notes    what migrating changed, or nullptr
/// @param version  the section's version (kBagVersion or kBagVersionEntries)
void decode_bag(Source& s, inventory::Bag* bag, Notes* notes, uint8_t version)
{
   if (bag != nullptr)
   {
      inventory::clear(*bag);
   }
   if (version == kBagVersionEntries)
   {
      decode_bag_entries(s, bag, notes);
   }
   else
   {
      decode_bag_slots(s, bag, notes);
   }
}

// -- Party ---------------------------------------------------------------------------------------------------------

/// The party: its layout, count and members.
/// @param s      the sink
/// @param party  the party, or nullptr: none
void encode_party(Sink& s, const monster::Party* party)
{
   const uint8_t count = party != nullptr && party->count <= monster::kLayout.party_size ? party->count : 0;
   put_le(s, monster::kLayout.record_hash, kU32Bytes);
   put_le(s, monster::kLayout.record_bytes, kU16Bytes);
   put(s, count);
   for (uint8_t m = 0; m < count; ++m)
   {
      put_block(s, party->members[m].bytes, monster::kLayout.record_bytes);
   }
}

/// Whether a section's stored layout hash is this build's record shape (C7: the record hash, which leaves the party
/// size out; the full layout hash too, as images before C7 stored it).
/// @param layout  the stored hash
/// @return true if the records load as they are
bool same_records(uint32_t layout)
{
   return layout == monster::kLayout.record_hash || layout == monster::kLayout.hash;
}

/// Loads (or only checks) a party (C7: of any party size; refused only for more members than the build holds).
/// @param s      the source over the section
/// @param party  the party, or nullptr: only checked
/// @return Ok, or OtherShape (another record layout, more members than the build's party holds)
Status decode_party(Source& s, monster::Party* party)
{
   const uint32_t layout = next_le(s, kU32Bytes);
   const uint32_t bytes = next_le(s, kU16Bytes);
   const uint8_t count = next(s);
   if (!same_records(layout) || bytes != monster::kLayout.record_bytes ||
       count > monster::kLayout.party_size || count > monster::kMaxPartySize)
   {
      return Status::OtherShape;
   }
   if (party != nullptr)
   {
      *party = monster::Party{};
      party->count = count;
   }
   for (uint8_t m = 0; m < count; ++m)
   {
      for (uint32_t b = 0; b < bytes; ++b)
      {
         const uint8_t v = next(s);
         if (party != nullptr)
         {
            party->members[m].bytes[b] = v;
         }
      }
   }
   return Status::Ok;
}

// -- Game (N3) -----------------------------------------------------------------------------------------------------

/// The game's block: its version, size and bytes (none: version 0, no bytes).
/// @param s  the sink
/// @param g  the block
void encode_game(Sink& s, const GameBlock& g)
{
   const uint32_t size = g.bytes != nullptr ? g.size : 0;
   put_le(s, g.version, kU16Bytes);
   put_le(s, size, kU32Bytes);
   if (size != 0)
   {
      put_block(s, g.bytes, size);
   }
}

/// Loads (or only checks) the game's block; G5: one of another version or size through the game's migration.
/// @param s      the source over the section (staged)
/// @param dst    the destinations (dst.game: the block)
/// @param store  copy it (else only checked)
/// @param notes  what migrating changed, or nullptr
/// @return Ok, or OtherShape (another version or size than the destination's, and the game does not migrate it)
Status decode_game(Source& s, const Sources& dst, bool store, Notes* notes)
{
   const GameBlock& g = dst.game;
   const uint32_t version = next_le(s, kU16Bytes);
   const uint32_t size = next_le(s, kU32Bytes);
   if (version != g.version || size != g.size)
   {
      // the old block is read in place from the stage (read() stages every section it loads)
      const bool staged = s.mem != nullptr && s.left >= size;
      if (!staged || !migrate_game_block(static_cast<uint16_t>(version), s.mem + s.at, size, dst, store))
      {
         return Status::OtherShape;
      }
      skip(s, size);
      if (store && notes != nullptr)
      {
         notes->migrated_game = 1;
      }
      return Status::Ok;
   }
   for (uint32_t b = 0; b < size; ++b)
   {
      const uint8_t v = next(s);
      if (store)
      {
         g.bytes[b] = v;
      }
   }
   return Status::Ok;
}

// -- Clock (M6a K1) ------------------------------------------------------------------------------------------------

/// The clock's saved state (none: Saved{}).
/// @param s  the sink
/// @param c  the state, or nullptr
void encode_clock(Sink& s, const clock::Saved* c)
{
   const clock::Saved v = c != nullptr ? *c : clock::Saved{};
   put_le(s, v.economy_seconds, kU32Bytes);
   put_le(s, v.last_seen_rtc, kU32Bytes);
   put_le(s, v.last_wait, kU32Bytes);
   put_le(s, v.wait_offset_hours, 1);
   put_le(s, v.flags, 1);
   put_le(s, v.last_events_day, kU32Bytes);   // M6a K4
}

/// Loads (or only checks) the clock's saved state.
/// @param s        the source over the section
/// @param dst      the destination, or nullptr (only checked)
/// @param version  the section's version (M6a K4: kClockVersionNoEvents has no last events day)
/// @return Ok, or OtherShape (an offset past a week)
Status decode_clock(Source& s, clock::Saved* dst, uint8_t version)
{
   clock::Saved v{};
   v.economy_seconds = next_le(s, kU32Bytes);
   v.last_seen_rtc = next_le(s, kU32Bytes);
   v.last_wait = next_le(s, kU32Bytes);
   v.wait_offset_hours = static_cast<uint8_t>(next_le(s, 1));
   v.flags = static_cast<uint8_t>(next_le(s, 1));
   if (version != kClockVersionNoEvents)
   {
      v.last_events_day = next_le(s, kU32Bytes);   // M6a K4 (a version-1 section: none, Saved's kNever)
   }
   if (v.wait_offset_hours >= clock::kWaitWrapHours)
   {
      return Status::OtherShape;
   }
   if (dst != nullptr)
   {
      *dst = v;
   }
   return Status::Ok;
}

// -- Plots (M6a K2) ------------------------------------------------------------------------------------------------

/// The build's plot places (0 without engine records).
/// @return places
uint16_t plot_places()
{
   const plots::Data* d = plots::data();
   return d != nullptr && d->records != nullptr ? d->place_count : 0;
}

/// The plots' records (none: every record empty).
/// @param s  the sink
/// @param r  plot_places() records, or nullptr
void encode_plots(Sink& s, const plots::PlotRecord* r)
{
   const uint16_t n = plot_places();
   put_le(s, n, kU16Bytes);
   for (uint16_t i = 0; i < n; ++i)
   {
      const plots::PlotRecord v = r != nullptr ? r[i] : plots::PlotRecord{};
      put_le(s, v.planted, kU32Bytes);
      put_le(s, v.crop, kU16Bytes);
      put_le(s, v.watered, 1);
      put_le(s, v.cycle, 1);
      put_le(s, v.start_stage, 1);
      put_le(s, v.modifier, 1);
   }
}

/// Loads (or only checks) the plots' records: the build's places in order, the rest empty; records past them and
/// records of crops the build does not have are dropped.
/// @param s    the source over the section
/// @param dst  plot_places() records, or nullptr (only checked)
void decode_plots(Source& s, plots::PlotRecord* dst)
{
   const plots::Data* d = plots::data();
   const uint16_t have = plot_places();
   const uint16_t n = static_cast<uint16_t>(next_le(s, kU16Bytes));
   for (uint16_t i = 0; i < n; ++i)
   {
      plots::PlotRecord v{};
      v.planted = next_le(s, kU32Bytes);
      v.crop = static_cast<uint16_t>(next_le(s, kU16Bytes));
      v.watered = static_cast<uint8_t>(next_le(s, 1));
      v.cycle = static_cast<uint8_t>(next_le(s, 1));
      v.start_stage = static_cast<uint8_t>(next_le(s, 1));
      v.modifier = static_cast<uint8_t>(next_le(s, 1));
      if (dst != nullptr && i < have)
      {
         dst[i] = v.crop <= d->crop_count ? v : plots::PlotRecord{};
      }
   }
   for (uint16_t i = n; dst != nullptr && i < have; ++i)
   {
      dst[i] = plots::PlotRecord{};   // places the image has no record for
   }
}

// -- Stats (G2) ----------------------------------------------------------------------------------------------------

/// The statistics the engine holds in this build.
/// @return their count (0: no Stats section)
uint8_t held_stats()
{
   uint8_t n = 0;
   for (uint8_t k = 0; k < stats::count(); ++k)
   {
      n = static_cast<uint8_t>(n + (stats::held(k) ? 1 : 0));
   }
   return n;
}

/// The held statistics, each its key and value, in the manifest's order.
/// @param s  the sink
void encode_stats(Sink& s)
{
   put_le(s, held_stats(), 1);
   for (uint8_t k = 0; k < stats::count(); ++k)
   {
      if (stats::held(k))
      {
         put_le(s, stats::key(k), kU32Bytes);
         put_le(s, stats::get(k), kU32Bytes);
      }
   }
}

/// Loads (or only checks) the statistics by key: one this build does not hold is dropped (noted when it is not 0),
/// one the image lacks starts at 0; a value past the stat's max is kept within it (stats::set()).
/// @param s      the source over the section
/// @param store  false: only checked
/// @param notes  what migrating changed, or nullptr
void decode_stats(Source& s, bool store, Notes* notes)
{
   if (store)
   {
      stats::clear();
   }
   const auto n = static_cast<uint8_t>(next_le(s, 1));
   for (uint8_t e = 0; e < n; ++e)
   {
      const uint32_t key = next_le(s, kU32Bytes);
      const uint32_t value = next_le(s, kU32Bytes);
      if (!store)
      {
         continue;
      }
      bool found = false;
      for (uint8_t k = 0; k < stats::count() && !found; ++k)
      {
         found = stats::held(k) && stats::key(k) == key;
         if (found)
         {
            stats::set(k, value);
         }
      }
      if (!found && value != 0 && notes != nullptr)
      {
         ++notes->dropped_stats;
      }
   }
}

// -- Dex (G3) ------------------------------------------------------------------------------------------------------

/// The entry count, then the seen set, then the caught set (each dex::set_bytes(entries) bytes).
/// @param s  the sink
void encode_dex(Sink& s)
{
   const dex::Data* d = dex::data();
   put_le(s, d->entries, kU16Bytes);
   for (const uint8_t* set : {d->seen, d->caught})
   {
      for (uint32_t i = 0; i < dex::set_bytes(d->entries); ++i)
      {
         put_le(s, set[i], 1);
      }
   }
}

/// Loads (or only checks) the two sets: entries past this build's are dropped (noted when set), entries past the
/// image's stay clear.
/// @param s      the source over the section
/// @param store  false: only checked
/// @param notes  what migrating changed, or nullptr
void decode_dex(Source& s, bool store, Notes* notes)
{
   if (store)
   {
      dex::clear();
   }
   const auto saved = static_cast<uint16_t>(next_le(s, kU16Bytes));
   for (const bool caught : {false, true})
   {
      for (uint32_t i = 0; i < dex::set_bytes(saved); ++i)
      {
         const auto byte = static_cast<uint8_t>(next_le(s, 1));
         for (uint32_t b = 0; b < dex::kBitsPerByte && store; ++b)
         {
            const uint32_t entry = i * dex::kBitsPerByte + b + 1;   // entries start at 1
            if ((byte & (1u << b)) == 0 || entry > saved)
            {
               continue;
            }
            if (entry <= dex::entries())
            {
               dex::mark(caught, static_cast<uint16_t>(entry), true);
            }
            else if (notes != nullptr)
            {
               ++notes->dropped_dex;
            }
         }
      }
   }
}

// -- Bestiary (D-45) -----------------------------------------------------------------------------------------------

/// The build's save parameters.
/// @return their count (0: no Bestiary section)
uint8_t bestiary_save_params()
{
   const bestiary::Data* d = bestiary::data();
   uint8_t n = 0;
   for (uint8_t k = 0; d != nullptr && d->save != nullptr && k < d->param_count; ++k)
   {
      n = static_cast<uint8_t>(n + (d->params[k].storage == bestiary::Storage::Save ? 1 : 0));
   }
   return n;
}

/// The entry count, the save parameters (each its key and width byte), then each parameter's value per entry.
/// @param s  the sink
void encode_bestiary(Sink& s)
{
   const bestiary::Data* d = bestiary::data();
   put_le(s, d->entries, kU16Bytes);
   put_le(s, bestiary_save_params(), 1);
   for (uint8_t k = 0; k < d->param_count; ++k)
   {
      const bestiary::Param& p = d->params[k];
      if (p.storage == bestiary::Storage::Save)
      {
         const bool is_signed = (p.flags & bestiary::kFlagSigned) != 0;
         put_le(s, p.key, kU32Bytes);
         put_le(s, p.bytes | (is_signed ? bestiary::kSaveSigned : 0u), 1);
      }
   }
   for (uint8_t k = 0; k < d->param_count; ++k)
   {
      const bestiary::Param& p = d->params[k];
      for (uint32_t b = 0; p.storage == bestiary::Storage::Save && b < d->entries * p.bytes; ++b)
      {
         put_le(s, d->save[p.offset + b], 1);   // the column as it is: little-endian values, entry by entry
      }
   }
}

/// The build's save parameter of a key.
/// @param key  the image's key
/// @return its index, or -1 (none)
int bestiary_param_of(uint32_t key)
{
   const bestiary::Data* d = bestiary::data();
   for (uint8_t k = 0; d != nullptr && k < d->param_count; ++k)
   {
      if (d->params[k].storage == bestiary::Storage::Save && d->params[k].key == key)
      {
         return k;
      }
   }
   return -1;
}

/// Loads (or only checks) the save parameters by key: a value of an entry or a parameter the build lacks is dropped
/// (noted when it is not 0), a value past the build's range is kept within it (bestiary::set()), and what the image
/// lacks starts at its default (bestiary::clear()).
/// @param s      the source over the section
/// @param store  false: only checked
/// @param notes  what migrating changed, or nullptr
/// @return Ok, or OtherShape (more parameters than any build has, or a width that is not 1, 2 or 4 bytes)
Status decode_bestiary(Source& s, bool store, Notes* notes)
{
   if (store)
   {
      bestiary::clear();
   }
   const auto saved = static_cast<uint16_t>(next_le(s, kU16Bytes));
   const auto count = static_cast<uint8_t>(next_le(s, 1));
   if (count > kMaxBestiaryParams)
   {
      return Status::OtherShape;
   }
   // what each of the image's parameters loads into (the build's parameter, or -1) and its width byte: 2 bytes each
   // on the stack (the GBA reads with its stage there too)
   int8_t into[kMaxBestiaryParams];
   uint8_t widths[kMaxBestiaryParams];
   for (uint8_t i = 0; i < count; ++i)
   {
      into[i] = static_cast<int8_t>(bestiary_param_of(next_le(s, kU32Bytes)));
      widths[i] = static_cast<uint8_t>(next_le(s, 1));
      const uint32_t bytes = widths[i] & bestiary::kSaveWidthMask;
      if (bytes != 1 && bytes != bestiary::kU16Bytes && bytes != bestiary::kU32Bytes)
      {
         return Status::OtherShape;
      }
   }
   for (uint8_t i = 0; i < count; ++i)
   {
      const auto bytes = static_cast<uint8_t>(widths[i] & bestiary::kSaveWidthMask);
      const bool is_signed = (widths[i] & bestiary::kSaveSigned) != 0;
      for (uint32_t e = 1; e <= saved; ++e)
      {
         uint8_t raw[bestiary::kU32Bytes] = {};
         for (uint8_t b = 0; b < bytes; ++b)
         {
            raw[b] = static_cast<uint8_t>(next_le(s, 1));
         }
         const int32_t v = bestiary::load_value(raw, bytes, is_signed);
         if (!store)
         {
            continue;
         }
         if (into[i] >= 0 && e <= bestiary::entries())
         {
            bestiary::set(static_cast<uint16_t>(e), static_cast<uint8_t>(into[i]), v);
         }
         else if (v != 0 && notes != nullptr)
         {
            ++notes->dropped_bestiary;
         }
      }
   }
   return Status::Ok;
}

// -- Nursery (B2) --------------------------------------------------------------------------------------------------

/// The build's nurseries (its data only: a program that saves needs no nursery code).
/// @return 0 to combine::kMaxNurseries
uint8_t nursery_count()
{
   if constexpr (exclude::kCombine)
   {
      return 0;   // D-36 package 3: without the combination module there is no nursery (combine_empty.cpp's)
   }
   else
   {
      const uint8_t n = combine::kCombine.nursery_count;
      return n < combine::kMaxNurseries ? n : static_cast<uint8_t>(combine::kMaxNurseries);
   }
}

/// A nursery's slots.
/// @param nursery  the nursery
/// @return 0 to combine::kMaxNurserySlots
uint8_t nursery_slots(uint8_t nursery)
{
   if (nursery >= nursery_count())
   {
      return 0;
   }
   const uint8_t n = combine::kCombine.nurseries[nursery].slots;
   return n < combine::kMaxNurserySlots ? n : static_cast<uint8_t>(combine::kMaxNurserySlots);
}

/// The version of the Nursery section this build writes: one nursery's saves stay as they were.
/// @return kNurseryVersion or kNurseryVersionSeveral
uint8_t nursery_version()
{
   return nursery_count() > 1 ? kNurseryVersionSeveral : kNurseryVersion;
}

/// The used bits of a nursery's first slots.
/// @param slots  how many
/// @return their bits
constexpr uint8_t slot_bits(uint8_t slots)
{
   return static_cast<uint8_t>((1u << slots) - 1u);
}

/// What the Nursery section says of one nursery before its records.
struct NurseryHead
{
   uint32_t key;   ///< The key of its name (version 2).
   uint8_t slots;  ///< Its slots.
   uint8_t used;   ///< Bit per used slot.
   bool pending;   ///< Whether a result waits.
};

/// Where the nurseries of an image go in this build.
struct NurseryPlan
{
   NurseryHead heads[kMaxImageNurseries];   ///< The image's nurseries.
   uint8_t to[kMaxImageNurseries];          ///< Per nursery of the image: the build's, or kNowhere.
   uint8_t result_to[kMaxImageNurseries];   ///< Per nursery of the image: the build's its result goes to.
   uint8_t taken[combine::kMaxNurseries];   ///< Per nursery of the build: the slots taken.
   uint8_t count;                           ///< The image's nurseries.
};

/// What a nursery's section holds before its records.
/// @param n        the nurseries, or nullptr: empty
/// @param nursery  the nursery
/// @return its head
NurseryHead nursery_head(const combine::nursery::State* n, uint8_t nursery)
{
   const uint8_t slots = nursery_slots(nursery);
   const uint8_t used = n != nullptr ? static_cast<uint8_t>(n[nursery].used & slot_bits(slots)) : uint8_t{0};
   return NurseryHead{slots != 0 ? combine::kCombine.nursery_own[nursery].key : 0, slots, used,
                      slots != 0 && n != nullptr && n[nursery].pending != 0};
}

/// A nursery's records: each used slot's level, gained experience and record (slot order), then the waiting result's
/// record.
/// @param s     the sink
/// @param head  its head
/// @param n     the nursery (nullptr: head has nothing used)
void encode_nursery_records(Sink& s, const NurseryHead& head, const combine::nursery::State* n)
{
   for (uint8_t k = 0; k < head.slots; ++k)
   {
      if ((head.used >> k & 1u) == 0)
      {
         continue;
      }
      put(s, n->level[k]);
      put_le(s, n->gained[k], kU32Bytes);
      put_block(s, n->records[k].bytes, monster::kLayout.record_bytes);
   }
   if (head.pending)
   {
      put_block(s, n->result.bytes, monster::kLayout.record_bytes);
   }
}

/// The nurseries: record hash and bytes, (version 2: how many), every nursery's head ((version 2: its key), its slots,
/// the used bits, whether a result waits), then every nursery's records.
/// @param s  the sink
/// @param n  the first nursery (the others after it), or nullptr: empty
void encode_nursery(Sink& s, const combine::nursery::State* n)
{
   const uint8_t count = nursery_count();
   put_le(s, monster::kLayout.record_hash, kU32Bytes);
   put_le(s, monster::kLayout.record_bytes, kU16Bytes);
   if (count > 1)
   {
      put(s, count);
   }
   const uint8_t heads = count > 1 ? count : uint8_t{1};   // without a nursery: an empty one's head
   for (uint8_t k = 0; k < heads; ++k)
   {
      const NurseryHead head = nursery_head(n, k);
      if (count > 1)
      {
         put_le(s, head.key, kU32Bytes);
      }
      put(s, head.slots);
      put(s, head.used);
      put(s, head.pending ? 1 : 0);
   }
   for (uint8_t k = 0; k < count; ++k)
   {
      encode_nursery_records(s, nursery_head(n, k), n != nullptr ? n + k : nullptr);
   }
}

/// Reads the heads of the image's nurseries.
/// @param s          the source over the section
/// @param version    the section's version
/// @param[out] plan  heads and count
/// @return false when it holds records of another shape, or more nurseries or slots than any build has
bool read_nursery_heads(Source& s, uint8_t version, NurseryPlan& plan)
{
   const uint32_t layout = next_le(s, kU32Bytes);
   const uint32_t bytes = next_le(s, kU16Bytes);
   plan.count = version == kNurseryVersionSeveral ? next(s) : uint8_t{1};
   if (!same_records(layout) || bytes != monster::kLayout.record_bytes || plan.count > kMaxImageNurseries)
   {
      return false;
   }
   for (uint8_t k = 0; k < plan.count; ++k)
   {
      NurseryHead& head = plan.heads[k];
      head.key = version == kNurseryVersionSeveral ? next_le(s, kU32Bytes) : 0;
      head.slots = next(s);
      head.used = next(s);
      head.pending = next(s) != 0;
      if (head.slots > kByteBits)
      {
         return false;
      }
      head.used = static_cast<uint8_t>(head.used & slot_bits(head.slots));
   }
   return true;
}

/// The build's nursery an image's one is: the first for a version-1 section, else the one with its key.
/// @param plan     the image's nurseries (those before it placed)
/// @param k        which one
/// @param version  the section's version
/// @return its index, or kNowhere
uint8_t nursery_of_image(const NurseryPlan& plan, uint8_t k, uint8_t version)
{
   for (uint8_t b = 0; b < nursery_count(); ++b)
   {
      bool same = version != kNurseryVersionSeveral || combine::kCombine.nursery_own[b].key == plan.heads[k].key;
      for (uint8_t j = 0; j < k; ++j)
      {
         same = same && plan.to[j] != b;
      }
      if (same)
      {
         return b;
      }
   }
   return kNowhere;
}

/// Places the image's nurseries: each in its own, the results of the ones the build does not have where none waits.
/// @param version  the section's version
/// @param plan     the heads read (to, result_to and taken are written)
/// @return false when the build has no room for a result or for every record
bool place_nurseries(uint8_t version, NurseryPlan& plan)
{
   uint8_t records = 0;
   uint8_t room = 0;
   uint8_t waiting = 0;   // a bit per nursery of the build a result goes to
   for (uint8_t k = 0; k < plan.count; ++k)
   {
      const NurseryHead& head = plan.heads[k];
      for (uint8_t slot = 0; slot < head.slots; ++slot)
      {
         records = static_cast<uint8_t>(records + (head.used >> slot & 1u));
      }
      const uint8_t to = nursery_of_image(plan, k, version);
      plan.to[k] = to;
      plan.result_to[k] = to;
      if (to != kNowhere)
      {
         // the records that keep their slot first, so a moved one cannot take it
         plan.taken[to] = static_cast<uint8_t>(head.used & slot_bits(nursery_slots(to)));
         waiting = static_cast<uint8_t>(waiting | (head.pending ? 1u << to : 0u));
      }
   }
   for (uint8_t b = 0; b < nursery_count(); ++b)
   {
      room = static_cast<uint8_t>(room + nursery_slots(b));
   }
   for (uint8_t k = 0; k < plan.count; ++k)
   {
      for (uint8_t b = 0; plan.heads[k].pending && plan.result_to[k] == kNowhere && b < nursery_count(); ++b)
      {
         if ((waiting >> b & 1u) == 0)
         {
            plan.result_to[k] = b;
            waiting = static_cast<uint8_t>(waiting | 1u << b);
         }
      }
      if (plan.heads[k].pending && plan.result_to[k] == kNowhere)
      {
         return false;
      }
   }
   return records <= room;
}

/// A free slot for a record without its own: in its nursery when it can be, else in the first with one.
/// @param plan          the plan (the slot is taken)
/// @param[in,out] into  the record's nursery in this build, or kNowhere; receives the slot's
/// @return the slot (place_nurseries() made sure one is left)
uint8_t take_free_slot(NurseryPlan& plan, uint8_t& into)
{
   const uint8_t own = into;
   for (uint8_t tried = 0; tried <= nursery_count(); ++tried)
   {
      const uint8_t b = tried == 0 ? own : static_cast<uint8_t>(tried - 1);
      for (uint8_t slot = 0; b != kNowhere && slot < nursery_slots(b); ++slot)
      {
         if ((plan.taken[b] >> slot & 1u) == 0)
         {
            plan.taken[b] = static_cast<uint8_t>(plan.taken[b] | 1u << slot);
            into = b;
            return slot;
         }
      }
   }
   return 0;
}

/// Reads a record's bytes.
/// @param s   the source
/// @param to  the record, or nullptr: passed over
void next_record(Source& s, monster::Record* to)
{
   for (uint32_t b = 0; b < monster::kLayout.record_bytes; ++b)
   {
      const uint8_t v = next(s);
      if (to != nullptr)
      {
         to->bytes[b] = v;
      }
   }
}

/// Empties the build's nurseries.
/// @param n  the first one
void clear_nurseries(combine::nursery::State* n)
{
   n[0] = combine::nursery::State{};
   for (uint8_t k = 1; k < nursery_count(); ++k)
   {
      n[k] = combine::nursery::State{};
   }
}

/// Loads (or only checks) the nurseries: a record keeps its nursery and slot when the build has them, else it goes
/// into a free slot (Notes::moved_records); refused for another record layout, more records than the build's slots or
/// more waiting results than its nurseries.
/// @param s        the source over the section
/// @param n        the first nursery (the build's others after it), or nullptr: only checked
/// @param notes    what migrating changed, or nullptr
/// @param version  the section's version
/// @return Ok or OtherShape
Status decode_nursery(Source& s, combine::nursery::State* n, Notes* notes, uint8_t version)
{
   NurseryPlan plan{};
   if (!read_nursery_heads(s, version, plan) || !place_nurseries(version, plan))
   {
      return Status::OtherShape;
   }
   if (n != nullptr)
   {
      clear_nurseries(n);
   }
   for (uint8_t k = 0; k < plan.count; ++k)
   {
      const NurseryHead& head = plan.heads[k];
      for (uint8_t slot = 0; slot < head.slots; ++slot)
      {
         if ((head.used >> slot & 1u) == 0)
         {
            continue;
         }
         uint8_t into = plan.to[k];
         uint8_t at = slot;
         const bool moved = into == kNowhere || slot >= nursery_slots(into);
         if (moved)
         {
            at = take_free_slot(plan, into);
         }
         if (moved && notes != nullptr)
         {
            ++notes->moved_records;
         }
         const uint8_t level = next(s);
         const uint32_t gained = next_le(s, kU32Bytes);
         if (n != nullptr)
         {
            n[into].level[at] = level;
            n[into].gained[at] = gained;
            n[into].used = static_cast<uint8_t>(n[into].used | 1u << at);
         }
         next_record(s, n != nullptr ? &n[into].records[at] : nullptr);
      }
      if (!head.pending)
      {
         continue;
      }
      const uint8_t into = plan.result_to[k];
      next_record(s, n != nullptr ? &n[into].result : nullptr);
      if (n != nullptr)
      {
         n[into].pending = 1;
      }
      if (into != plan.to[k] && notes != nullptr)
      {
         ++notes->moved_records;
      }
   }
   return Status::Ok;
}

// -- Boxes ---------------------------------------------------------------------------------------------------------

/// Whether a slot's used bit is set in used bits.
/// @param used  the bits
/// @param slot  slot index
/// @return true if set
bool bit_set(const uint8_t* used, uint32_t slot)
{
   return (used[slot / kByteBits] >> (slot % kByteBits) & 1u) != 0;
}

/// Sets a slot's used bit.
/// @param used  the bits
/// @param slot  slot index
void set_bit(uint8_t* used, uint32_t slot)
{
   used[slot / kByteBits] = static_cast<uint8_t>(used[slot / kByteBits] | 1u << (slot % kByteBits));
}

/// The storage boxes: layout, geometry, current box, used bits, the used slots' records (G4a: their box parts).
/// @param s   the sink
/// @param st  the storage, or nullptr: empty boxes
void encode_boxes(Sink& s, const storage::Storage* st)
{
   const uint32_t slots = box_slots();
   put_le(s, monster::kLayout.record_hash, kU32Bytes);
   put_le(s, monster::kLayout.box_bytes, kU16Bytes);   // G4a: a slot's bytes (the box part)
   put(s, box_shape().box_count);
   put_le(s, box_shape().box_size, kU16Bytes);
   put(s, st != nullptr ? st->current : 0);
   for (uint32_t b = 0; b < used_bytes(slots); ++b)
   {
      uint8_t v = 0;
      for (uint32_t k = 0; st != nullptr && k < kByteBits && b * kByteBits + k < slots; ++k)
      {
         v = static_cast<uint8_t>(v | (slot_used(*st, static_cast<int>(b * kByteBits + k)) ? 1u << k : 0u));
      }
      put(s, v);
   }
   for (uint32_t k = 0; st != nullptr && k < slots; ++k)
   {
      if (slot_used(*st, static_cast<int>(k)))
      {
         put_block(s, st->bytes + k * monster::kLayout.box_bytes, monster::kLayout.box_bytes);
      }
   }
}

/// Loads (or only checks) storage boxes: a record keeps its box and place when the build has them, else it goes
/// into the first free slot.
/// @param s      the source over the section
/// @param st     the storage, or nullptr: only checked
/// @param notes  what migrating changed, or nullptr
/// @return Ok, or OtherShape (another layout, more records than the build's slots, a geometry past this platform)
Status decode_boxes(Source& s, storage::Storage* st, Notes* notes)
{
   const uint32_t layout = next_le(s, kU32Bytes);
   const uint32_t bytes = next_le(s, kU16Bytes);
   const uint32_t old_boxes = next(s);
   const uint32_t old_size = next_le(s, kU16Bytes);
   const uint8_t current = next(s);
   const uint32_t old_slots = old_boxes * old_size;
   if (!same_records(layout) || bytes != monster::kLayout.box_bytes ||
       used_bytes(old_slots) > static_cast<uint32_t>(storage::kUsedBytes))
   {
      return Status::OtherShape;
   }
   // the old used bits (a small array: this platform's most slots)
   uint8_t old_used[storage::kUsedBytes] = {};
   for (uint32_t b = 0; b < used_bytes(old_slots); ++b)
   {
      old_used[b] = next(s);
   }
   const uint32_t boxes = box_shape().box_count;
   const uint32_t size = box_shape().box_size;
   const uint32_t slots = boxes * size;
   uint32_t records = 0;
   for (uint32_t k = 0; k < old_slots; ++k)
   {
      records += bit_set(old_used, k) ? 1 : 0;
   }
   if (records > slots)
   {
      return Status::OtherShape;
   }
   if (st != nullptr)
   {
      clear_boxes(*st);
      st->current = static_cast<uint8_t>(boxes == 0 ? 0 : (current < boxes ? current : boxes - 1));
      // the records that keep their place first, so a moved one cannot take it
      for (uint32_t k = 0; k < old_slots; ++k)
      {
         if (bit_set(old_used, k) && k / old_size < boxes && k % old_size < size)
         {
            set_bit(st->used, k / old_size * size + k % old_size);
         }
      }
   }
   uint32_t free_from = 0;
   for (uint32_t k = 0; k < old_slots; ++k)
   {
      if (!bit_set(old_used, k))
      {
         continue;
      }
      uint32_t to = 0;
      if (st != nullptr)
      {
         const bool kept = k / old_size < boxes && k % old_size < size;
         if (kept)
         {
            to = k / old_size * size + k % old_size;
         }
         else
         {
            while (bit_set(st->used, free_from))
            {
               ++free_from;   // records <= slots: a free slot is left
            }
            to = free_from;
            set_bit(st->used, to);
            if (notes != nullptr)
            {
               ++notes->moved_records;
            }
         }
      }
      for (uint32_t b = 0; b < bytes; ++b)
      {
         const uint8_t v = next(s);
         if (st != nullptr)
         {
            st->bytes[to * bytes + b] = v;
         }
      }
   }
   return Status::Ok;
}

// -- Script --------------------------------------------------------------------------------------------------------

/// A sub-bank's storage in this build.
/// @param idx    sub-bank index
/// @param bytes  its size (out)
/// @return its storage (nullptr when empty)
uint8_t* sub_bank(int idx, uint32_t& bytes)
{
   const script::Bank& bank = script::kBank;
   if (idx < script::kSavedLifetimes)
   {
      bytes = bank.flag_bytes[idx];
      return bank.flag_storage[idx];
   }
   if (idx < script::kNameSubBank)
   {
      bytes = bank.var_bytes[idx - script::kSavedLifetimes];
      return bank.var_storage[idx - script::kSavedLifetimes];
   }
   bytes = bank.name_bytes;
   return bank.names;
}

/// The script section: every non-empty sub-bank with its shape hash.
/// @param s  the sink
void encode_script(Sink& s)
{
   uint8_t count = 0;
   for (int k = 0; k < script::kSaveSubBanks; ++k)
   {
      uint32_t bytes = 0;
      count = static_cast<uint8_t>(count + (sub_bank(k, bytes) != nullptr && bytes != 0 ? 1 : 0));
   }
   put(s, count);
   for (int k = 0; k < script::kSaveSubBanks; ++k)
   {
      uint32_t bytes = 0;
      const uint8_t* p = sub_bank(k, bytes);
      if (p == nullptr || bytes == 0)
      {
         continue;
      }
      put(s, static_cast<uint8_t>(k));
      put_le(s, script::kBank.save_hashes[k], kU32Bytes);
      put_le(s, bytes, kU16Bytes);
      put_block(s, p, bytes);
   }
}

/// The recorded remap of an older sub-bank shape.
/// @param idx   sub-bank index
/// @param hash  the older shape's hash
/// @return the remap, or nullptr
const script::SaveRemap* remap_of(int idx, uint32_t hash)
{
   const script::Bank& bank = script::kBank;
   for (uint16_t k = 0; k < bank.save_remap_count; ++k)
   {
      if (bank.save_remaps[k].sub_bank == idx && bank.save_remaps[k].from_hash == hash)
      {
         return &bank.save_remaps[k];
      }
   }
   return nullptr;
}

/// Sets a flag's bit in its bank (the banks were cleared before).
/// @param flag  FlagId
void set_flag_bit(uint16_t flag)
{
   const script::Bank& bank = script::kBank;
   for (int l = 0; l < script::kNumLifetimes; ++l)
   {
      if (flag >= bank.flag_first[l] && flag < bank.flag_first[l + 1] && bank.flag_storage[l] != nullptr)
      {
         set_bit(bank.flag_storage[l], static_cast<uint32_t>(flag - bank.flag_first[l]));
         return;
      }
   }
}

/// Writes a variable's moved value: sign-extended from its old width when it was signed, clamped to its range,
/// stored at its width.
/// @param var     VarId
/// @param raw     the old bytes' value
/// @param width   the old width in bytes
/// @param signed_old  whether the old variable was signed
void put_var(uint16_t var, uint32_t raw, uint8_t width, bool signed_old)
{
   const script::Bank& bank = script::kBank;
   if (var >= bank.var_count)
   {
      return;
   }
   const script::VarInfo& vi = bank.vars[var];
   uint8_t* store = bank.var_storage[static_cast<int>(vi.lifetime)];
   if (store == nullptr)
   {
      return;
   }
   const uint32_t bits = width * kByteBits;
   int64_t v = raw;
   if (signed_old && bits < kU32Bits && (raw >> (bits - 1) & 1u) != 0)
   {
      v -= static_cast<int64_t>(1) << bits;
   }
   else if (signed_old && bits == kU32Bits)
   {
      v = static_cast<int32_t>(raw);
   }
   v = v < vi.min ? vi.min : (v > vi.max ? vi.max : v);
   put_le(store + vi.offset, static_cast<uint32_t>(v), vi.width);
}

/// Counts one dropped entry that held something (C7: Notes::dropped_flags / dropped_vars).
/// @param counter  the count
/// @param held     whether the entry held a set flag, a non-zero value or a non-empty name
void count_dropped(uint16_t& counter, bool held)
{
   counter = static_cast<uint16_t>(counter + (held ? 1 : 0));
}

/// Moves an older sub-bank's entries by its remap.
/// @param s      the source over the sub-bank's bytes
/// @param idx    sub-bank index
/// @param r      the remap
/// @param bytes  the sub-bank's stored bytes
/// @param notes  what migrating changed (dropped entries that held something), or nullptr
void apply_remap(Source& s, int idx, const script::SaveRemap& r, uint32_t bytes, Notes* notes)
{
   uint16_t dropped_flags = 0;
   uint16_t dropped_vars = 0;
   const script::SaveMove* moves = script::kBank.save_moves + r.first;
   uint32_t at = 0;   // bytes of the sub-bank read so far
   uint8_t byte = 0;
   for (uint16_t k = 0; k < r.count; ++k)
   {
      const script::SaveMove& m = moves[k];
      if (idx < script::kSavedLifetimes)
      {
         // a flag: its old bit
         const uint32_t want = m.from / kByteBits;
         while (at <= want && at < bytes)
         {
            byte = next(s);
            ++at;
         }
         const bool set = at == want + 1 && (byte >> (m.from % kByteBits) & 1u) != 0;
         if (m.to != script::kSaveDropped && set)
         {
            set_flag_bit(m.to);
         }
         count_dropped(dropped_flags, m.to == script::kSaveDropped && set);
         continue;
      }
      // a variable or a name slot: its old bytes
      if (m.from < at)
      {
         continue;   // overlaps the entry before (a damaged history): skipped
      }
      skip(s, m.from - at);
      at = m.from;
      if (idx < script::kNameSubBank)
      {
         const uint32_t raw = next_le(s, m.from_size);
         at += m.from_size;
         if (m.to != script::kSaveDropped)
         {
            put_var(m.to, raw, m.from_size, m.to_size != 0);
         }
         count_dropped(dropped_vars, m.to == script::kSaveDropped && raw != 0);
         continue;
      }
      // a name slot: its length byte and codes, truncated to the new capacity
      uint32_t name_bytes = 0;
      uint8_t* names = sub_bank(script::kNameSubBank, name_bytes);
      const uint8_t length = next(s);
      const bool kept = m.to != script::kSaveDropped && names != nullptr && m.to + 1u + m.to_size <= name_bytes;
      const uint8_t keep = length < m.to_size ? length : m.to_size;
      if (kept)
      {
         names[m.to] = keep;
      }
      for (uint32_t c = 0; c < m.from_size; ++c)
      {
         const uint8_t code = next(s);
         if (kept && c < keep)
         {
            names[m.to + 1 + c] = code;
         }
      }
      at += 1u + m.from_size;
      count_dropped(dropped_vars, m.to == script::kSaveDropped && length != 0);
   }
   skip(s, bytes > at ? bytes - at : 0);
   if (notes != nullptr)
   {
      notes->dropped_flags = static_cast<uint16_t>(notes->dropped_flags + dropped_flags);
      notes->dropped_vars = static_cast<uint16_t>(notes->dropped_vars + dropped_vars);
   }
}

/// Stops the timed field effects that do not survive a save (F1, capsule/script/field_effects.h): their implicit
/// variables are cleared in the bank's storage (the load writes no script state through the VM).
void forget_unsaved_field_effects()
{
   const script::Bank& bank = script::kBank;
   for (uint8_t k = 0; k < bank.field_effect_count && bank.field_effects != nullptr; ++k)
   {
      const script::FieldEffectInfo& fx = bank.field_effects[k];
      if ((fx.flags & script::kFieldEffectPersists) != 0 || fx.var >= bank.var_count)
      {
         continue;
      }
      const script::VarInfo& vi = bank.vars[fx.var];
      uint8_t* p = bank.var_storage[static_cast<int>(vi.lifetime)];
      for (uint8_t b = 0; p != nullptr && b < vi.width; ++b)
      {
         p[vi.offset + b] = 0;
      }
   }
}

/// Loads (or only checks) the script section.
/// @param s      the source over the section
/// @param store  false: only checked
/// @param notes  what migrating changed, or nullptr
/// @return Ok, or OtherShape (a permanent or name sub-bank of an unrecorded shape)
Status decode_script(Source& s, bool store, Notes* notes)
{
   if (store)
   {
      // a sub-bank the save does not hold (or resets) starts clear
      for (int k = 0; k < script::kSaveSubBanks; ++k)
      {
         uint32_t bytes = 0;
         uint8_t* p = sub_bank(k, bytes);
         for (uint32_t b = 0; p != nullptr && b < bytes; ++b)
         {
            p[b] = 0;
         }
      }
   }
   const uint8_t count = next(s);
   for (uint8_t n = 0; n < count; ++n)
   {
      const int idx = next(s);
      const uint32_t hash = next_le(s, kU32Bytes);
      const uint32_t bytes = next_le(s, kU16Bytes);
      uint32_t have = 0;
      uint8_t* p = idx < script::kSaveSubBanks ? sub_bank(idx, have) : nullptr;
      if (idx >= script::kSaveSubBanks)
      {
         skip(s, bytes);   // a sub-bank this build does not know: not kept
         continue;
      }
      if (hash == script::kBank.save_hashes[idx] && bytes == have)
      {
         for (uint32_t b = 0; b < bytes; ++b)
         {
            const uint8_t v = next(s);
            if (store)
            {
               p[b] = v;
            }
         }
         continue;
      }
      const script::SaveRemap* r = remap_of(idx, hash);
      if (r != nullptr && r->from_bytes == bytes)
      {
         if (store)
         {
            apply_remap(s, idx, *r, bytes, notes);
            if (notes != nullptr)
            {
               ++notes->migrated_banks;
            }
         }
         else
         {
            skip(s, bytes);
         }
         continue;
      }
      // no remap: a transient lifetime's sub-bank resets, any other refuses the save
      const bool transient = idx != script::kNameSubBank &&
                             idx % script::kSavedLifetimes != static_cast<int>(script::Lifetime::Permanent);
      if (!transient)
      {
         return Status::OtherShape;
      }
      skip(s, bytes);
      if (store && notes != nullptr)
      {
         ++notes->reset_banks;
      }
   }
   if (store)
   {
      forget_unsaved_field_effects();
   }
   return Status::Ok;
}

// -- Contacts ------------------------------------------------------------------------------------------------------

/// The contact lists: record hash and bytes, how many, each one's key and contacts, then every contact.
/// @param s  the sink
void encode_contacts(Sink& s)
{
   const call::CallData& d = call::kCalls;
   const uint32_t bytes = monster::kLayout.record_bytes;
   put_le(s, monster::kLayout.record_hash, kU32Bytes);
   put_le(s, bytes, kU16Bytes);
   put(s, d.list_count);
   for (uint8_t k = 0; k < d.list_count; ++k)
   {
      put_le(s, d.lists[k].key, kU32Bytes);
      put(s, d.counts[k]);
   }
   for (uint8_t k = 0; k < d.list_count; ++k)
   {
      for (uint32_t at = d.lists[k].first; at < static_cast<uint32_t>(d.lists[k].first) + d.counts[k]; ++at)
      {
         const call::ContactInfo& one = d.info[at];
         put_le(s, one.calls, kU16Bytes);
         put_le(s, one.rest, kU16Bytes);
         put_le(s, one.steps, kU16Bytes);
         put(s, static_cast<uint8_t>(one.state));
         put(s, one.told);
         put_le(s, one.method < d.method_count ? d.methods[one.method].key : 0, kU32Bytes);
         for (uint32_t b = 0; b < bytes; ++b)
         {
            put(s, d.records[at * bytes + b]);
         }
      }
   }
}

/// Empties the build's contact lists (and ends a call that rings).
void clear_contacts()
{
   const call::CallData& d = call::kCalls;
   for (uint8_t k = 0; k < d.list_count; ++k)
   {
      d.counts[k] = 0;
   }
   if (d.ringing != nullptr)
   {
      *d.ringing = call::Ringing{0, call::kNone, call::kNone, 0};
   }
}

/// Where the image's contacts go.
struct ContactPlan
{
   uint8_t counts[kMaxImageContactLists];   ///< Per list of the image: its contacts.
   uint8_t to[kMaxImageContactLists];       ///< Per list of the image: the build's, or kNowhere.
   uint8_t used[call::kMaxLists];           ///< Per list of the build: its contacts so far (those that stay first).
   uint8_t count;                           ///< The image's lists.
};

/// Reads the section's head and finds each list's place.
/// @param s     the source
/// @param plan  the plan (out)
/// @return false for another record layout, or more lists or contacts than the build holds
bool plan_contacts(Source& s, ContactPlan& plan)
{
   const call::CallData& d = call::kCalls;
   const uint32_t layout = next_le(s, kU32Bytes);
   const uint32_t bytes = next_le(s, kU16Bytes);
   plan.count = next(s);
   if (layout != monster::kLayout.record_hash || bytes != monster::kLayout.record_bytes ||
       plan.count > kMaxImageContactLists)
   {
      return false;
   }
   uint32_t contacts = 0;
   for (uint8_t k = 0; k < plan.count; ++k)
   {
      const uint32_t key = next_le(s, kU32Bytes);
      plan.counts[k] = next(s);
      plan.to[k] = kNowhere;
      contacts += plan.counts[k];
      for (uint8_t b = 0; b < d.list_count; ++b)
      {
         if (d.lists[b].key == key)
         {
            plan.to[k] = b;
            plan.used[b] = plan.counts[k] < d.lists[b].capacity ? plan.counts[k] : d.lists[b].capacity;
         }
      }
   }
   return contacts <= d.contacts;
}

/// The end of the first list with room, for a contact without its own place.
/// @param plan      the plan (the place is taken)
/// @param[out] to   the list
/// @return the place there (plan_contacts() made sure one is left)
uint8_t take_free_contact(ContactPlan& plan, uint8_t& to)
{
   const call::CallData& d = call::kCalls;
   for (uint8_t b = 0; b < d.list_count; ++b)
   {
      if (plan.used[b] < d.lists[b].capacity)
      {
         to = b;
         return plan.used[b]++;
      }
   }
   to = 0;
   return 0;
}

/// The method an image's contact was called by.
/// @param key   its key
/// @param list  the contact's list in this build
/// @return its index, or call::kNone (none, gone, or one of another list)
uint8_t contact_method(uint32_t key, uint8_t list)
{
   const call::CallData& d = call::kCalls;
   for (uint8_t k = 0; k < d.method_count; ++k)
   {
      if (d.methods[k].key == key && d.methods[k].list == list)
      {
         return k;
      }
   }
   return call::kNone;
}

/// Loads (or only checks) the contact lists: see save.h.
/// @param s      the source over the section
/// @param store  false: only checked
/// @param notes  what migrating changed, or nullptr
/// @return Ok or OtherShape
Status decode_contacts(Source& s, bool store, Notes* notes)
{
   const call::CallData& d = call::kCalls;
   const uint32_t bytes = monster::kLayout.record_bytes;
   ContactPlan plan{};
   if (!plan_contacts(s, plan))
   {
      return Status::OtherShape;
   }
   if (store)
   {
      clear_contacts();
   }
   for (uint8_t k = 0; k < plan.count; ++k)
   {
      for (uint8_t c = 0; c < plan.counts[k]; ++c)
      {
         uint8_t list = plan.to[k];
         uint8_t place = c;
         if (list == kNowhere || c >= d.lists[list].capacity)
         {
            place = take_free_contact(plan, list);
            if (notes != nullptr)
            {
               ++notes->moved_records;
            }
         }
         call::ContactInfo one{};
         one.calls = static_cast<uint16_t>(next_le(s, kU16Bytes));
         one.rest = static_cast<uint16_t>(next_le(s, kU16Bytes));
         one.steps = static_cast<uint16_t>(next_le(s, kU16Bytes));
         const uint8_t state = next(s);
         one.told = next(s);
         one.method = contact_method(next_le(s, kU32Bytes), list);
         one.state = state < static_cast<uint8_t>(call::State::NUM_STATES) ? static_cast<call::State>(state)
                                                                          : call::State::Idle;
         if (one.method == call::kNone)
         {
            // its method is gone: one on its way is free again, one that arrived still waits, no script is told
            one.state = one.state == call::State::Coming ? call::State::Idle : one.state;
            one.steps = 0;
            one.told = call::kNothingToTell;
         }
         const uint32_t at = store ? d.lists[list].first + static_cast<uint32_t>(place) : 0;
         for (uint32_t b = 0; b < bytes; ++b)
         {
            const uint8_t v = next(s);
            if (store)
            {
               d.records[at * bytes + b] = v;
            }
         }
         if (store)
         {
            d.info[at] = one;
         }
      }
   }
   for (uint8_t b = 0; store && b < d.list_count; ++b)
   {
      d.counts[b] = plan.used[b];
   }
   return Status::Ok;
}

// -- sections ------------------------------------------------------------------------------------------------------

/// The version this build writes and reads of a section.
/// @param id  section
/// @return its version
uint8_t version_of(Section id)
{
   switch (id)
   {
   case Section::Bag:
      return kBagVersion;
   case Section::Party:
      return kPartyVersion;
   case Section::Boxes:
      return kBoxesVersion;
   case Section::Nursery:
      return nursery_version();
   case Section::Game:
      return kGameVersion;
   case Section::Clock:
      return kClockVersion;
   case Section::Plots:
      return kPlotsVersion;
   case Section::Stats:
      return kStatsVersion;
   case Section::Dex:
      return kDexVersion;
   case Section::Bestiary:
      return kBestiaryVersion;
   case Section::Contacts:
      return kContactsVersion;
   default:
      return kScriptVersion;
   }
}

/// Encodes a section from its source (nullptr sources write their empty section).
/// @param s    the sink
/// @param id   section
/// @param src  the sources
void encode(Sink& s, Section id, const Sources& src)
{
   switch (id)
   {
   case Section::Bag:
      encode_bag(s, src.bag);
      break;
   case Section::Party:
      encode_party(s, src.party);
      break;
   case Section::Boxes:
      encode_boxes(s, src.storage);
      break;
   case Section::Nursery:
      encode_nursery(s, src.nursery);
      break;
   case Section::Game:
      encode_game(s, src.game);
      break;
   case Section::Clock:
      encode_clock(s, src.clock);
      break;
   case Section::Plots:
      encode_plots(s, src.plots);
      break;
   case Section::Stats:
      encode_stats(s);   // G2: the script bank's, as the Script section is
      break;
   case Section::Dex:
      encode_dex(s);     // G3: the build's dex (dex::data())
      break;
   case Section::Bestiary:
      encode_bestiary(s);   // D-45: the build's bestiary (bestiary::data())
      break;
   case Section::Contacts:
      encode_contacts(s);   // the build's contact lists (call::kCalls)
      break;
   default:
      encode_script(s);
      break;
   }
}

/// Whether a write has a source for a section, or a read a destination (the script bank always is one).
/// @param id   section
/// @param src  the sources
/// @return true if it has
bool has_source(Section id, const Sources& src)
{
   switch (id)
   {
   case Section::Bag:
      return src.bag != nullptr;
   case Section::Party:
      return src.party != nullptr;
   case Section::Boxes:
      return src.storage != nullptr;
   case Section::Nursery:
      return src.nursery != nullptr;
   case Section::Game:
      return src.game.bytes != nullptr;
   case Section::Clock:
      return src.clock != nullptr;
   case Section::Plots:
      return src.plots != nullptr;
   default:
      return true;
   }
}

/// Whether this build loads a section's version: its own, or an older one of the sections that changed
/// (the Nursery section: one nursery's or several).
/// @param id       the section
/// @param version  the image's version of it
/// @return true when it loads
bool accepted_version(Section id, uint8_t version)
{
   return version == version_of(id) || (id == Section::Clock && version == kClockVersionNoEvents) ||
          (id == Section::Bag && version == kBagVersionEntries) ||
          (id == Section::Nursery && (version == kNurseryVersion || version == kNurseryVersionSeveral));
}

/// Decodes a section (store: into its destination; else only checks that it loads).
/// @param s      the source over the section
/// @param id     section
/// @param dst    the destinations
/// @param store  false: only checked
/// @param notes  what migrating changed, or nullptr
/// @param version  the section's version in the image (accepted_version())
/// @return Ok or why it does not load
Status decode(Source& s, Section id, const Sources& dst, bool store, Notes* notes, uint8_t version)
{
   switch (id)
   {
   case Section::Bag:
      decode_bag(s, store ? dst.bag : nullptr, notes, version);
      return Status::Ok;
   case Section::Party:
      return decode_party(s, store ? dst.party : nullptr);
   case Section::Boxes:
      return decode_boxes(s, store ? dst.storage : nullptr, store ? notes : nullptr);
   case Section::Nursery:
      return decode_nursery(s, store ? dst.nursery : nullptr, store ? notes : nullptr, version);
   case Section::Game:
      return decode_game(s, dst, store, notes);
   case Section::Clock:
      return decode_clock(s, store ? dst.clock : nullptr, version);
   case Section::Plots:
      decode_plots(s, store ? dst.plots : nullptr);
      return Status::Ok;
   case Section::Stats:
      decode_stats(s, store, notes);
      return Status::Ok;
   case Section::Dex:
      decode_dex(s, store, notes);
      return Status::Ok;
   case Section::Bestiary:
      return decode_bestiary(s, store, notes);
   case Section::Contacts:
      return decode_contacts(s, store, store ? notes : nullptr);
   default:
      return decode_script(s, store, notes);
   }
}

/// Empties a destination whose section the image does not have.
/// @param id   section
/// @param dst  the destinations
void load_empty(Section id, const Sources& dst)
{
   switch (id)
   {
   case Section::Bag:
      inventory::clear(*dst.bag);
      break;
   case Section::Party:
      *dst.party = monster::Party{};
      break;
   case Section::Boxes:
      clear_boxes(*dst.storage);
      break;
   case Section::Nursery:
      clear_nurseries(dst.nursery);
      break;
   case Section::Game:
      for (uint32_t b = 0; b < dst.game.size; ++b)
      {
         dst.game.bytes[b] = 0;   // N3: no block in the image: zeros (the game tells an empty block apart)
      }
      break;
   case Section::Clock:
      *dst.clock = clock::Saved{};   // M6a K1: a save from before the world's clock starts it at 0
      break;
   case Section::Plots:
      for (uint16_t i = 0; i < plot_places(); ++i)
      {
         dst.plots[i] = plots::PlotRecord{};   // M6a K2: a save from before the world's plots: every plot empty
      }
      break;
   case Section::Stats:
      stats::clear();   // G2: a save from before the stats: every one at 0
      break;
   case Section::Dex:
      dex::clear();     // G3: a save from before the dex: nothing seen or caught
      break;
   case Section::Bestiary:
      bestiary::clear();   // D-45: a save from before the save parameters: each at its default
      break;
   case Section::Contacts:
      clear_contacts();   // a save from before the contact lists: nobody in them
      break;
   default:
   {
      Source none{};
      open(none, nullptr, 0, 0);
      decode_script(none, true, nullptr);   // every sub-bank clear (no bytes: the count reads 0)
      break;
   }
   }
}

/// Copies a section's bytes from another copy (a write without its source), checking their checksum again.
/// @param out  the sink (emitting)
/// @param e    the section's entry in the newest copy
/// @return false on a medium error or bytes that changed
bool copy_through(Sink& out, const Entry& e)
{
   Source in{};
   open(in, nullptr, e.offset, e.size);
   for (uint32_t k = 0; k < e.size; ++k)
   {
      put(out, next(in));
   }
   return in.ok && in.hash == e.checksum;
}

/// N3: reads a section's bytes from the newest copy into RAM, checking their checksum (a single-copy write keeps a
/// section without its source this way: its bytes are where the write erases).
/// @param e   the section's entry in the newest copy
/// @param to  e.size bytes
/// @return false on a medium error or bytes that changed
bool stage_section(const Entry& e, uint8_t* to)
{
   Source in{};
   open(in, nullptr, e.offset, e.size);
   for (uint32_t k = 0; k < e.size; ++k)
   {
      to[k] = next(in);
   }
   return in.ok && in.hash == e.checksum;
}

} // namespace

uint32_t section_size(Section s)
{
   using inventory::kInventory;
   switch (s)
   {
   case Section::Bag:
      return kBagHeadBytes + static_cast<uint32_t>(kInventory.pocket_count) * kBagPocketBytes +
             kInventory.slot_count * kBagEntryBytes;
   case Section::Party:
      return kPartyHeadBytes + static_cast<uint32_t>(monster::kLayout.party_size) * monster::kLayout.record_bytes;
   case Section::Boxes:
   {
      const uint32_t slots = box_slots();
      return slots == 0 ? 0 : kBoxesHeadBytes + used_bytes(slots) + slots * monster::kLayout.box_bytes;
   }
   case Section::Nursery:
   {
      // B2: the head, then per slot its level, gained experience and record, then the result's record (several
      // nurseries: their count and an entry each in the head)
      const uint8_t count = nursery_count();
      const uint32_t rb = monster::kLayout.record_bytes;
      uint32_t bytes = count == 0 ? 0 : count == 1 ? kNurseryHeadBytes : kNurseriesHeadBytes + count * kNurseryEntryBytes;
      for (uint8_t k = 0; k < count; ++k)
      {
         bytes += nursery_slots(k) * (kNurserySlotBytes + rb) + rb;
      }
      return bytes;
   }
   case Section::Game:
   {
      const uint32_t bytes = game_block_bytes();
      return bytes == 0 ? 0 : kGameHeadBytes + bytes;
   }
   case Section::Clock:
      return clock::settings() != nullptr ? kClockBytes : 0;   // M6a K1: only a world with a clock
   case Section::Plots:
   {
      const uint32_t places = plot_places();   // M6a K2: only a world with engine plot records
      return places == 0 ? 0 : kPlotsHeadBytes + places * plots::kRecordBytes;
   }
   case Section::Stats:
   {
      const uint32_t held = held_stats();   // G2: only a build whose scripts manifest has stats without a variable
      return held == 0 ? 0 : kStatsHeadBytes + held * kStatEntryBytes;
   }
   case Section::Dex:
      // G3: only a build whose project declares a dex
      return dex::entries() == 0 ? 0 : kDexHeadBytes + kDexSets * dex::set_bytes(dex::entries());
   case Section::Bestiary:
   {
      // D-45: only a build whose bestiary declares save parameters
      const uint32_t n = bestiary_save_params();
      return n == 0 ? 0 : kBestiaryHeadBytes + n * kBestiaryParamBytes + bestiary::data()->save_bytes;
   }
   case Section::Contacts:
   {
      // only a build whose structure has contact lists
      const call::CallData& d = call::kCalls;
      return d.list_count == 0 ? 0
                               : kContactsHeadBytes + d.list_count * kContactListBytes +
                                    d.contacts * (kContactBytes + monster::kLayout.record_bytes);
   }
   case Section::Script:
   {
      uint32_t n = 0;
      for (int k = 0; k < script::kSaveSubBanks; ++k)
      {
         uint32_t bytes = 0;
         n += sub_bank(k, bytes) != nullptr && bytes != 0 ? kSubBankHeadBytes + bytes : 0;
      }
      return n == 0 ? 0 : kScriptHeadBytes + n;
   }
   default:
      return 0;
   }
}

uint32_t image_size()
{
   uint32_t n = kHeaderBytes;
   for (int k = 0; k < kSectionCount; ++k)
   {
      const uint32_t size = section_size(static_cast<Section>(k));
      n += size == 0 ? 0 : kSectionEntryBytes + size;
   }
   return n;
}

int copy_count()
{
   const uint32_t one = copy_bytes();
   const uint32_t slot = slot_bytes();
   if (slot != 0 && one <= slot)
   {
      return kMaxCopies;
   }
   return one <= hal::save::capacity() ? 1 : 0;
}

Status write(const Sources& src)
{
   const hal::save::Session session(true);
   const int copies = copy_count();
   if (!session.ok)
   {
      return Status::MediumError;
   }
   if (copies == 0 || image_size() > kSaveBudget)
   {
      return Status::NoRoom;
   }
   Table last{};
   Status why = Status::Empty;
   const int newest = newest_copy(last, why);
   // the older copy (the other one), or copy 0 on an empty medium; the sequence counts on from the newest
   const int k = copies == 1 || newest < 0 ? 0 : 1 - newest;
   // pass 1: each section's size and checksum (a section without its source: the newest copy's, unchanged)
   Entry entries[kSectionCount] = {};
   bool copied[kSectionCount] = {};
   uint8_t count = 0;
   uint32_t total = kHeaderBytes;
   for (int s = 0; s < kSectionCount; ++s)
   {
      const Section id = static_cast<Section>(s);
      const Entry* old = newest >= 0 ? find(last, id) : nullptr;
      Entry& e = entries[count];
      if (!has_source(id, src) && old != nullptr)
      {
         e = *old;
         copied[count] = true;
      }
      else if (section_size(id) != 0)
      {
         Sink h{};
         open(h, false, 0);
         encode(h, id, src);
         e = Entry{static_cast<uint8_t>(s), version_of(id), h.size, h.hash, 0};
      }
      else
      {
         continue;   // the build has no such section and no copy keeps one
      }
      total += kSectionEntryBytes + e.size;
      ++count;
   }
   if (total > copy_room(k, true))
   {
      return Status::NoRoom;   // a section copied from an older build's image is larger than the slot
   }
   // N3: one copy only (the image is larger than a slot, so it spans both): the sections kept from the newest copy
   // may be where this write erases, so they are read into the built-in stage first (more than it holds: NoRoom;
   // give their sources)
#if defined(CAPSULE_SAVE_STAGE_ON_STACK)
   uint8_t own[kStageBytes];
#else
   uint8_t* own = g_stage;
#endif
   uint8_t* staged[kSectionCount] = {};
   if (copies == 1)
   {
      uint32_t used = 0;
      for (uint8_t e = 0; e < count; ++e)
      {
         if (!copied[e])
         {
            continue;
         }
         if (entries[e].size > kStageBytes - used)
         {
            return Status::NoRoom;
         }
         staged[e] = own + used;
         used += entries[e].size;
         if (!stage_section(entries[e], staged[e]))
         {
            return Status::MediumError;
         }
      }
   }
   // the header and table, with their checksum
   uint8_t head[kHeadRoom] = {};
   put_le(head + kMagicOffset, kMagic, kU32Bytes);
   put_le(head + kVersionOffset, kVersion, kU16Bytes);
   head[kCountOffset] = count;
   // the next sequence (it wraps from 0xFFFFFFFF to 0, and newer() still ranks it newest)
   put_le(head + kSequenceOffset, newest < 0 ? 1u : last.sequence + 1u, kU32Bytes);
   put_le(head + kBytesOffset, total - kHeaderBytes, kU32Bytes);
   for (uint8_t e = 0; e < count; ++e)
   {
      uint8_t* p = head + kHeaderBytes + e * kSectionEntryBytes;
      p[kEntryId] = entries[e].id;
      p[kEntryVersion] = entries[e].version;
      put_le(p + kEntrySize, entries[e].size, kU32Bytes);
      put_le(p + kEntryChecksum, entries[e].checksum, kU32Bytes);
   }
   const uint32_t head_bytes = kHeaderBytes + count * kSectionEntryBytes;
   uint32_t h = monster::kFnvOffsetBasis;
   for (uint32_t b = 0; b < head_bytes; ++b)
   {
      if (b < kChecksumOffset || b >= kChecksumOffset + kChecksumBytes)
      {
         h = fnv(h, head[b]);
      }
   }
   put_le(head + kChecksumOffset, h, kU32Bytes);
   // pass 2: the bytes (the erase units the image takes; its slot starts on one)
   const uint32_t base = copy_base(k);
   if (!hal::save::erase(base, round_up(total, unit_bytes())))
   {
      return Status::MediumError;
   }
   Sink w{};
   open(w, true, base);
   put_block(w, head, head_bytes);
   bool same = true;
   for (uint8_t e = 0; e < count; ++e)
   {
      if (staged[e] != nullptr)
      {
         put_block(w, staged[e], entries[e].size);   // N3: kept through the built-in stage (one copy)
      }
      else if (copied[e])
      {
         same = copy_through(w, entries[e]) && same;
      }
      else
      {
         encode(w, static_cast<Section>(entries[e].id), src);
      }
   }
   flush(w);
   // C7: durable before it counts as written (the desktop file is synced to its disk)
   return w.ok && same && hal::save::commit() ? Status::Ok : Status::MediumError;
}

Status read(const Sources& dst, Notes* notes, const Stage& stage)
{
   const hal::save::Session session(false);
   if (!session.ok)
   {
      return Status::MediumError;
   }
   if (dst.storage != nullptr && !boxes_fit(*dst.storage))
   {
      return Status::NoRoom;
   }
   Table t{};
   Status why = Status::Empty;
   if (newest_copy(t, why) < 0)
   {
      return why;
   }
#if defined(CAPSULE_SAVE_STAGE_ON_STACK)
   uint8_t own[kStageBytes];
#else
   uint8_t* own = g_stage;
#endif
   // C7: every section this read loads gets its place in a stage, back to back: the built-in stage first, then
   // the caller's; a section that fits neither refuses the read before anything is read again
   uint8_t* home[kMaxSections] = {};
   uint32_t own_used = 0;
   uint32_t extra_used = 0;
   for (uint8_t e = 0; e < t.count; ++e)
   {
      const Entry& en = t.entries[e];
      if (en.id >= kSectionCount || !has_source(static_cast<Section>(en.id), dst))
      {
         continue;
      }
      if (!accepted_version(static_cast<Section>(en.id), en.version))
      {
         return Status::OtherVersion;
      }
      if (en.size <= kStageBytes - own_used)
      {
         home[e] = own + own_used;
         own_used += en.size;
      }
      else if (stage.bytes != nullptr && en.size <= stage.size - extra_used)
      {
         home[e] = stage.bytes + extra_used;
         extra_used += en.size;
      }
      else
      {
         return Status::NoRoom;   // a section larger than the stages (GBA: pass a Stage for the boxes)
      }
   }
   // each section staged and its checksum checked again (the medium may have changed since newest_copy())
   for (uint8_t e = 0; e < t.count; ++e)
   {
      if (home[e] == nullptr)
      {
         continue;
      }
      const Entry& en = t.entries[e];
      if (!read_medium(en.offset, home[e], en.size))
      {
         return Status::MediumError;
      }
      Source s{};
      open(s, home[e], 0, en.size);
      skip(s, en.size);
      if (s.hash != en.checksum)
      {
         return Status::MediumError;   // the medium changed since it was checked
      }
   }
   // every staged section must load into this build (the decoders' answers) before anything changes
   for (uint8_t e = 0; e < t.count; ++e)
   {
      if (home[e] == nullptr)
      {
         continue;
      }
      Source s{};
      open(s, home[e], 0, t.entries[e].size);
      const Status st = decode(s, static_cast<Section>(t.entries[e].id), dst, false, nullptr, t.entries[e].version);
      if (st != Status::Ok)
      {
         return st;
      }
   }
   // commit: the staged bytes land (nothing reads the medium now); a destination whose section the image lacks
   // loads empty
   if (notes != nullptr)
   {
      *notes = Notes{};
   }
   for (int id = 0; id < kSectionCount; ++id)
   {
      const Section sec = static_cast<Section>(id);
      if (!has_source(sec, dst))
      {
         continue;
      }
      const Entry* en = find(t, sec);
      if (en == nullptr)
      {
         load_empty(sec, dst);
         continue;
      }
      const uint8_t e = static_cast<uint8_t>(en - t.entries);
      Source s{};
      open(s, home[e], 0, en->size);
      const Status st = decode(s, sec, dst, true, notes, en->version);
      if (st != Status::Ok)
      {
         return st;   // not reached: the same bytes loaded in the check above
      }
   }
   return Status::Ok;
}

uint32_t slot_bytes()
{
   return hal::save::capacity() / kMaxCopies / unit_bytes() * unit_bytes();
}

Status newest(uint32_t& out)
{
   const hal::save::Session session(false);
   Table t{};
   Status why = Status::Empty;
   if (!session.ok)
   {
      return Status::MediumError;
   }
   if (newest_copy(t, why) < 0)
   {
      return why;
   }
   out = t.sequence;
   return Status::Ok;
}

} // namespace capsule::save

// G5: the engine's default: no older block migrates (a game that keeps older layouts defines it; documented in
// capsule/save/save.h)
CAPSULE_WEAK bool capsule::save::migrate_game_block(uint16_t version, const uint8_t* bytes, uint32_t size,
                                                    const Sources& dst, bool store)
{
   static_cast<void>(version);
   static_cast<void>(bytes);
   static_cast<void>(size);
   static_cast<void>(dst);
   static_cast<void>(store);
   return false;
}

/// The engine's default: no game block (a game with one defines game_block_bytes()).
/// @return 0
CAPSULE_WEAK uint32_t capsule::save::game_block_bytes()
{
   return 0;
}

/// M6a K1: the engine's default: no clock (the generated world of a world.json that declares `clock` defines it;
/// here, with the save, because every program that saves needs an answer, a world or not).
/// @return nullptr
CAPSULE_WEAK const capsule::clock::Settings* capsule::clock::settings()
{
   return nullptr;
}

/// M6a K2: the engine's default: no plots (the generated world of a world.json that declares `plots` defines it;
/// here, with the save, like clock::settings()).
/// @return nullptr
CAPSULE_WEAK const capsule::plots::Data* capsule::plots::data()
{
   return nullptr;
}

/// D-36 §3.1 G3: the engine's default: no dex (a project whose project.json declares "dex" defines it, capsule_game();
/// here, with the save, like plots::data()).
/// @return nullptr
CAPSULE_WEAK const capsule::dex::Data* capsule::dex::data()
{
   return nullptr;
}

/// D-45: the engine's default: no bestiary (a project whose project.json names a "bestiary" defines it, capsule_game();
/// here, with the save, like dex::data()).
/// @return nullptr
CAPSULE_WEAK const capsule::bestiary::Data* capsule::bestiary::data()
{
   return nullptr;
}

/// The engine's default: no held_items function (a bestiary that declares one defines it in its generated source,
/// beside data()).
/// @return nullptr
CAPSULE_WEAK const capsule::bestiary::HeldItems* capsule::bestiary::held_items_data()
{
   return nullptr;
}

/// D-52: the engine's default: no research function (a bestiary that declares one defines it in its generated source,
/// beside data()).
/// @return nullptr
CAPSULE_WEAK const capsule::bestiary::Research* capsule::bestiary::research_data()
{
   return nullptr;
}

/// The engine's default: no places in a worlds tree (no bestiary, or a world without a tree; a bestiary over a tree
/// defines it in its generated source, beside data()).
/// @return nullptr
CAPSULE_WEAK const capsule::bestiary::Places* capsule::bestiary::places_data()
{
   return nullptr;
}
