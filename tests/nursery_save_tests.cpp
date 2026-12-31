/// @file
/// The save image's Nursery section across builds with one nursery and with several: built twice, on
/// tests/data/combine (one nursery) and on tests/data/combine_nurseries (three). Each build writes its own section and
/// reads it back, then reads the images tests/nursery_images.py made: sections of one nursery (what every save before
/// several nurseries holds) and of several, in another order, with more slots, with nurseries the build does not have,
/// and ones it has no room for (refused, nothing changed).
/// The script VM's variables are stand-ins defined here.
#include "capsule/combine/nursery.h"
#include "capsule/hal/save.h"
#include "capsule/save/save.h"
#include "capsule/script/script.h"

#include <cstdint>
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

namespace capsule::script
{
/// save::load() calls it after a load.
void bump_state()
{
}
/// @return 0
int32_t var(VarId)
{
   return 0;
}
/// Nothing is kept.
void set_var(VarId, int32_t)
{
}
} // namespace capsule::script

namespace
{

using namespace capsule;
namespace cn = capsule::combine::nursery;

/// A record in a nursery (or its waiting result) after loading.
struct Held
{
   uint8_t nursery;   ///< The nursery.
   uint8_t slot;      ///< Its slot (a result: 0).
   uint8_t byte;      ///< Every byte of the record.
};

/// An image another build wrote and what this one makes of it.
struct ImageCase
{
   const char* name;       ///< What it is.
   const uint8_t* bytes;   ///< The image.
   uint32_t size;          ///< Its bytes.
   const Held* held;       ///< The held records, then the results.
   uint8_t held_count;     ///< The held records.
   uint8_t result_count;   ///< The results.
   uint8_t moved;          ///< What Notes::moved_records counts.
   bool loads;             ///< Whether it loads (else OtherShape).
};

#include CAPSULE_NURSERY_IMAGES

int g_failures = 0;   ///< Failed checks.
int g_checks = 0;     ///< Checks run.

/// Records one check.
/// @param cond  condition that must hold
/// @param what  the case it belongs to
#define CHECK_IN(cond, what)                                                                                           \
   do                                                                                                                  \
   {                                                                                                                   \
      ++g_checks;                                                                                                      \
      if (!(cond))                                                                                                     \
      {                                                                                                                \
         ++g_failures;                                                                                                 \
         std::printf("FAIL %s:%d: %s: %s\n", __FILE__, __LINE__, what, #cond);                                         \
      }                                                                                                                \
   } while (0)

constexpr uint32_t kGainedPerByte = 1000;   ///< The images' experience gained: this times the record's byte.
constexpr uint8_t kMark = 77;               ///< A record's byte before a load.

/// Whether a record is one byte repeated.
/// @param rec   the record
/// @param byte  the byte
/// @return true when it is
bool is_all(const monster::Record& rec, uint8_t byte)
{
   bool same = true;
   for (uint32_t k = 0; k < monster::kLayout.record_bytes; ++k)
   {
      same = same && rec.bytes[k] == byte;
   }
   return same;
}

/// Puts a record of one byte into a nursery's slot.
/// @param nursery  the nursery
/// @param slot     its slot
/// @param byte     the byte
void hold(uint8_t nursery, uint8_t slot, uint8_t byte)
{
   cn::State& s = cn::state(nursery);
   for (uint32_t k = 0; k < monster::kLayout.record_bytes; ++k)
   {
      s.records[slot].bytes[k] = byte;
   }
   s.level[slot] = static_cast<uint8_t>(byte + 1);
   s.gained[slot] = byte * kGainedPerByte;
   s.used = static_cast<uint8_t>(s.used | 1u << slot);
}

/// Writes an image over the medium.
/// @param c  the image
/// @return true when it was written
bool put_image(const ImageCase& c)
{
   namespace medium = capsule::hal::save;
   const bool ok = medium::begin(true) && medium::erase(0, medium::capacity()) &&
                   medium::program(0, c.bytes, c.size) && medium::commit();
   medium::end();
   return ok;
}

/// The build's own section: each nursery's slots and result come back, and its size is the one announced.
void test_own()
{
   const char* const what = "own";
   cn::clear();
   for (uint8_t n = 0; n < cn::nursery_count(); ++n)
   {
      hold(n, static_cast<uint8_t>(cn::slot_count(n) - 1), static_cast<uint8_t>(n + 1));
      cn::state(n).pending = 1;
      cn::state(n).result = cn::state(n).records[cn::slot_count(n) - 1];
   }
   const save::Sources src{nullptr, nullptr, nullptr, &cn::state()};
   CHECK_IN(save::write(src) == save::Status::Ok, what);
   cn::clear();
   save::Notes notes{};
   CHECK_IN(save::read(src, &notes) == save::Status::Ok && notes.moved_records == 0, what);
   for (uint8_t n = 0; n < cn::nursery_count(); ++n)
   {
      const auto slot = static_cast<uint8_t>(cn::slot_count(n) - 1);
      const auto byte = static_cast<uint8_t>(n + 1);
      CHECK_IN(cn::count(n) == 1 && cn::record(slot, n) != nullptr && is_all(*cn::record(slot, n), byte), what);
      CHECK_IN(cn::state(n).gained[slot] == byte * kGainedPerByte && cn::state(n).level[slot] == byte + 1, what);
      CHECK_IN(cn::result_ready(n) && is_all(*cn::result(n), byte), what);
   }
}

/// One image another build wrote.
/// @param c  the case
void test_image(const ImageCase& c)
{
   CHECK_IN(put_image(c), c.name);
   cn::clear();
   hold(0, 0, kMark);
   const save::Sources src{nullptr, nullptr, nullptr, &cn::state()};
   save::Notes notes{};
   const save::Status got = save::read(src, &notes);
   if (!c.loads)
   {
      CHECK_IN(got == save::Status::OtherShape, c.name);
      CHECK_IN(cn::count() == 1 && is_all(cn::state().records[0], kMark), c.name);   // nothing changed
      return;
   }
   CHECK_IN(got == save::Status::Ok && notes.moved_records == c.moved, c.name);
   int held = 0;
   int waiting = 0;
   for (uint8_t n = 0; n < cn::nursery_count(); ++n)
   {
      held += cn::count(n);
      waiting += cn::result_ready(n) ? 1 : 0;
   }
   CHECK_IN(held == c.held_count && waiting == c.result_count, c.name);
   for (uint8_t k = 0; k < c.held_count; ++k)
   {
      const Held& h = c.held[k];
      const monster::Record* rec = cn::record(h.slot, h.nursery);
      CHECK_IN(rec != nullptr && is_all(*rec, h.byte), c.name);
      CHECK_IN(cn::state(h.nursery).level[h.slot] == h.byte + 1, c.name);
      CHECK_IN(cn::state(h.nursery).gained[h.slot] == h.byte * kGainedPerByte, c.name);
   }
   for (uint8_t k = 0; k < c.result_count; ++k)
   {
      const Held& h = c.held[c.held_count + k];
      CHECK_IN(cn::result(h.nursery) != nullptr && is_all(*cn::result(h.nursery), h.byte), c.name);
   }
}

} // namespace

/// Runs the checks.
/// @return process exit status
int main()
{
   test_own();
   for (const ImageCase& c : kCases)
   {
      test_image(c);
   }
   std::printf("nursery_save_tests: %d checks, %d failures\n", g_checks, g_failures);
   return g_failures == 0 ? 0 : 1;
}
