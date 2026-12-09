/// @file
/// D-36 §3.1 G5: a game's older block through capsule::save::migrate_game_block(). An image written with the test
/// game's old layout (another version and size) is read into the new one by the test's migration, which also writes
/// another destination (the party's count, as a game moves a party its old block held); the hook is asked first
/// without storing and then with it; a refused migration (an older version) refuses the read with nothing changed;
/// the read's notes say the block was migrated. The engine's weak default (refusing) is save_game_tests.cpp's. On the
/// engine library's defaults and the RAM save medium.
#include "capsule/save/save.h"

#include <cstdint>
#include <cstdio>

namespace
{

namespace save = capsule::save;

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

constexpr uint32_t kOldBytes = 48;       ///< The old layout's block.
constexpr uint32_t kNewBytes = 64;       ///< The new layout's.
constexpr uint16_t kOldVersion = 4;      ///< The old layout's version (migrates).
constexpr uint16_t kNewVersion = 5;      ///< The new one's.
constexpr uint16_t kOlderVersion = 3;    ///< A layout the test game no longer reads.
constexpr uint8_t kPattern = 0x21;       ///< The old block's bytes start from this.
constexpr uint8_t kMoved = 1;            ///< The migration adds this to each old byte.
constexpr int kPartyByte = 0;            ///< The old block's byte that holds the party's count.
constexpr uint8_t kSentinel = 0xEE;      ///< What the destinations hold before a refused read.

uint8_t g_block[kNewBytes];        ///< The game's block (old or new layout).
uint8_t g_read[kNewBytes];         ///< Where a read puts it.
uint32_t g_bytes = kOldBytes;      ///< The block's size in this part of the test.
capsule::monster::Party g_party;   ///< The party destination.
int g_asked = 0;                   ///< Calls with store false.
int g_stored = 0;                  ///< Calls with store true.

/// Sources with a game block and a party.
/// @param bytes    the block, or nullptr
/// @param version  its version
/// @return the sources
save::Sources sources(uint8_t* bytes, uint16_t version)
{
   save::Sources s{nullptr, &g_party, nullptr, nullptr};
   s.game = save::GameBlock{bytes, g_bytes, version};
   return s;
}

}   // namespace

/// The test game's block size.
/// @return its bytes in this part of the test
uint32_t capsule::save::game_block_bytes()
{
   return g_bytes;
}

/// The test game's migration: its old layout (kOldVersion, kOldBytes) into the new one, every old byte + kMoved and
/// the rest 0; the old block's first byte is the party's count.
/// @param version  the image's version
/// @param bytes    the old block
/// @param size     its bytes
/// @param dst      the destinations
/// @param store    write them
/// @return true for the old layout
bool capsule::save::migrate_game_block(uint16_t version, const uint8_t* bytes, uint32_t size, const Sources& dst,
                                       bool store)
{
   if (version != kOldVersion || size != kOldBytes || dst.game.size != kNewBytes)
   {
      return false;
   }
   if (!store)
   {
      ++g_asked;
      return true;
   }
   ++g_stored;
   for (uint32_t i = 0; i < kNewBytes; ++i)
   {
      dst.game.bytes[i] = i < size ? static_cast<uint8_t>(bytes[i] + kMoved) : 0;
   }
   if (dst.party != nullptr)
   {
      dst.party->count = bytes[kPartyByte];
   }
   return true;
}

int main()
{
   // an image of the old layout
   for (uint32_t i = 0; i < kOldBytes; ++i)
   {
      g_block[i] = static_cast<uint8_t>(kPattern + i);
   }
   CHECK(save::write(sources(g_block, kOldVersion)) == save::Status::Ok);
   // read by the new layout: migrated, the hook asked before it stores, the party written, the notes say so
   g_bytes = kNewBytes;
   save::Notes notes{};
   CHECK(save::read(sources(g_read, kNewVersion), &notes) == save::Status::Ok);
   CHECK(g_asked == 1 && g_stored == 1);
   bool same = true;
   for (uint32_t i = 0; i < kNewBytes; ++i)
   {
      const uint8_t want = i < kOldBytes ? static_cast<uint8_t>(kPattern + i + kMoved) : 0;
      same = same && g_read[i] == want;
   }
   CHECK(same);
   CHECK(g_party.count == kPattern);
   CHECK(notes.migrated_game == 1);
   // a layout the game no longer reads: refused, nothing written
   g_bytes = kOldBytes;
   CHECK(save::write(sources(g_block, kOlderVersion)) == save::Status::Ok);
   g_bytes = kNewBytes;
   for (uint8_t& b : g_read)
   {
      b = kSentinel;
   }
   g_party.count = kSentinel;
   CHECK(save::read(sources(g_read, kNewVersion)) == save::Status::OtherShape);
   CHECK(g_read[0] == kSentinel && g_read[kNewBytes - 1] == kSentinel && g_party.count == kSentinel);
   CHECK(g_stored == 1);
   // the build's own layout reads as it always did, and says nothing was migrated
   for (uint32_t i = 0; i < kNewBytes; ++i)
   {
      g_block[i] = static_cast<uint8_t>(kPattern ^ i);
   }
   CHECK(save::write(sources(g_block, kNewVersion)) == save::Status::Ok);
   CHECK(save::read(sources(g_read, kNewVersion), &notes) == save::Status::Ok);
   CHECK(g_read[0] == g_block[0] && g_read[kNewBytes - 1] == g_block[kNewBytes - 1] && notes.migrated_game == 0);
   std::printf("save game migration tests: %d checks, %d failures\n", g_checks, g_failures);
   return g_failures == 0 ? 0 : 1;
}
