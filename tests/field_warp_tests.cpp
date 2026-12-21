/// @file
/// Tests for the field profile's fade and warp (D-36 §3.2 F2): the stepped and linear fade styles call by call
/// (capsule/overworld/fade.h), and two warps on the map tests' world (tests/data/maps) run by
/// tests/data/field_profiles/warps.json, whose hooks are defined here:
/// - garden to plaza: the world's fade rule (grounds to square) makes it white; the leaving hook; the covered screen
///   waiting for `ready`; three load frames with a hook on the second; the game's own load; the arrival hook; a slow
///   fade-in of 4 a frame;
/// - plaza to the small map (no kind): black, the game's own exit (`exiting`) instead of the fade-in.
/// Built with the field's stage trace: ctest field_warp_tests compares it with
/// tests/data/field_profiles/warps_trace_expected.txt.
#include "capsule/field/field.h"
#include "capsule/gfx/palette.h"
#include "capsule/gfx/sprites.h"
#include "capsule/map/map.h"
#include "capsule/overworld/fade.h"
#include "capsule/overworld/overworld.h"
#include "capsule/overworld/trace.h"
#include "capsule/script/script.h"
#include "capsule/text/placeholder.h"

#include "warps_hooks.h"
#include "test_world_ids.h"

#include <cstdio>

namespace
{

using namespace capsule;

constexpr int kMostFrames = 400;       ///< Most frames any wait below takes.
constexpr int kNotReadyFrames = 5;     ///< Frames the covered screen is held by `ready`.
constexpr int kExitFrames = 3;         ///< Frames the game's own exit runs.
constexpr int kPlazaX = 4;             ///< Where the plaza is entered.
constexpr int kPlazaY = 4;             ///< Its row.
constexpr int kGardenX = 3;            ///< Where the garden starts.
constexpr int kGardenY = 3;            ///< Its row.
constexpr int kSmallX = -4;            ///< Where the small map is entered (its warp's landing).
constexpr int kSmallY = -4;            ///< Its row.
constexpr uint8_t kFull = gfx::palette::kFadeFull;   ///< The colour's coefficient.
constexpr uint8_t kSlowStep = 4;       ///< The profile's fade_in step.
constexpr uint8_t kHalfway = 8;        ///< A coefficient shown before a fade-out (from_shown).
constexpr uint8_t kLinearFrames = 4;   ///< The linear fade tested.
constexpr uint8_t kDelay = 2;          ///< A stepped fade's delay tested.
constexpr uint8_t kBigDelta = 4;       ///< Its step.

bool g_ready = false;        ///< hooks::ready().
bool g_slow = false;         ///< hooks::slow().
int g_exit_left = 0;         ///< Frames hooks::exiting() still answers true.
int g_leaving = 0;           ///< hooks::leaving() calls.
int g_second = 0;            ///< hooks::second_load_frame() calls.
int g_loads = 0;             ///< hooks::load_destination() calls.
int g_arrived = 0;           ///< hooks::arrived() calls.
uint16_t g_destination = 0;  ///< The map load_destination() enters.
int g_destination_x = 0;     ///< Its column.
int g_destination_y = 0;     ///< Its row.
int g_failures = 0;          ///< Failed checks.
int g_checks = 0;            ///< Checks run.

/// Records one check.
/// @param ok    the condition held
/// @param what  what it checks
void check(bool ok, const char* what)
{
   ++g_checks;
   if (!ok)
   {
      ++g_failures;
      std::printf("FAIL: %s\n", what);
   }
}

/// Steps a fade and records the coefficient after each call.
/// @param out   coefficients (count entries)
/// @param count calls
/// @return the calls until it stopped (count if it still runs)
int run_fade(uint8_t* out, int count)
{
   int stopped = count;
   for (int i = 0; i < count; ++i)
   {
      overworld::fade::step();
      out[i] = overworld::fade::coefficient();
      if (!overworld::fade::active() && stopped == count)
      {
         stopped = i + 1;
      }
   }
   return stopped;
}

/// The fade styles, call by call against hand-worked numbers.
void fade_styles()
{
   using overworld::fade::Kind;
   using overworld::fade::Style;
   constexpr int kCalls = 24;
   uint8_t c[kCalls] = {};

   // Stepped, alternate, delta 2, hold 4, first at once: begin() shows 0; then a step every two calls (the
   // coefficient after call 2k is 2k), 16 after call 16; the end seen on call 17, held 4 calls, done on call 22.
   const Style stepped{Kind::Stepped, 0, 2, true, 4, true, true};
   overworld::fade::reset();
   overworld::fade::begin(stepped, true, overworld::fade::kBlack, 0);
   check(overworld::fade::coefficient() == 0 && overworld::fade::active(), "stepped: begin() runs the first call");
   check(run_fade(c, kCalls) == 22, "stepped: done on the 22nd call");
   check(c[0] == 0 && c[1] == 2 && c[2] == 2 && c[3] == 4 && c[14] == 14 && c[15] == 16 && c[21] == 16,
         "stepped: 2 every two calls, then held");

   // from_shown: a fade-out from 8 blends 8 + 8 * y / 16 (9 after call 2, 16 at the end)
   overworld::fade::show(overworld::fade::kBlack, kHalfway);
   overworld::fade::begin(stepped, true, overworld::fade::kBlack, 0);
   check(overworld::fade::coefficient() == kHalfway, "from_shown: starts at the coefficient shown");
   run_fade(c, kCalls);
   check(c[1] == kHalfway + 1 && c[15] == kFull, "from_shown: 9 after call 2, 16 at the end");

   // A fade-in: 16 down by 2
   overworld::fade::begin(stepped, false, overworld::fade::kWhite, 0);
   check(overworld::fade::coefficient() == kFull, "fade-in: begins covered");
   run_fade(c, kCalls);
   check(c[1] == kFull - 2 && c[15] == 0, "fade-in: 14 after call 2, 0 at the end");

   // A delay of 2, no alternation, delta 4, no hold, nothing at once: the first step undelayed (call 1 shows 0),
   // each next after two waiting calls (call 4: 4, call 7: 8, call 10: 12, call 13: 16, where the end is seen);
   // with no hold it is done on call 14.
   const Style delayed{Kind::Stepped, 0, kBigDelta, false, 0, false, false};
   overworld::fade::begin(delayed, true, overworld::fade::kBlack, kDelay);
   check(run_fade(c, kCalls) == 14, "delay: done on the 14th call");
   check(c[0] == 0 && c[2] == 0 && c[3] == 4 && c[6] == 8 && c[9] == 12 && c[12] == 16, "delay: a step every 3 calls");

   // Linear over 4 frames: 4, 8, 12, 16, done
   const Style linear{Kind::Linear, kLinearFrames, 0, false, 0, false, false};
   overworld::fade::begin(linear, true, overworld::fade::kBlack, 0);
   check(run_fade(c, kCalls) == kLinearFrames, "linear: done after its frames");
   check(c[0] == 4 && c[1] == 8 && c[3] == kFull, "linear: even steps");
   overworld::fade::reset();
}

/// Runs the runner until a condition, at most kMostFrames frames.
/// @param until  the condition
/// @return frames run
template <typename F>
int run_until(F until)
{
   int n = 0;
   while (!until() && n < kMostFrames)
   {
      overworld::update(field::Intent{});
      ++n;
   }
   return n;
}

/// The two warps (see this file's description).
void warps()
{
   CAPSULE_FIELD_SECTION("start");
   overworld::start(world_ids::MAP_GARDEN, kGardenX, kGardenY, field::DIR_DOWN);
   run_until([] { return !overworld::transitioning() && !overworld::script_running(); });

   // Garden (grounds) to plaza (square): the world's rule makes it white
   CAPSULE_FIELD_SECTION("to_plaza");
   g_slow = true;
   g_destination = world_ids::MAP_PLAZA;
   g_destination_x = kPlazaX;
   g_destination_y = kPlazaY;
   overworld::warp(world_ids::MAP_PLAZA, kPlazaX, kPlazaY, field::DIR_DOWN, script::kTransitionDefault);
   check(g_leaving == 1, "the leave hook runs as the fade starts");
   const int out = run_until([] { return overworld::fade::coefficient() == kFull && !overworld::fade::active(); });
   check(out > 0 && out < kMostFrames, "the leaving fade reaches the colour");
   for (int i = 0; i < kNotReadyFrames; ++i)
   {
      overworld::update(field::Intent{});
   }
   check(g_loads == 0 && g_second == 0, "the covered screen waits for ready");
   g_ready = true;
   overworld::update(field::Intent{});
   overworld::update(field::Intent{});
   check(g_second == 1 && g_loads == 0, "the second covered frame's hook");
   overworld::update(field::Intent{});
   check(g_loads == 1 && g_arrived == 1, "the third covered frame loads, the game's way");
   check(map::current() == &map::kWorld.maps[world_ids::MAP_PLAZA], "the game's load entered the plaza");
   check(overworld::fade::coefficient() == kFull, "the slow fade-in starts covered");
   overworld::update(field::Intent{});
   check(overworld::fade::coefficient() == kFull - kSlowStep, "the slow fade-in steps 4 a frame");
   run_until([] { return !overworld::transitioning(); });
   check(overworld::fade::coefficient() == 0, "the warp ends uncovered");

   // Plaza (square) to the small map (no kind): no rule (black); the game's own exit instead of a fade-in
   CAPSULE_FIELD_SECTION("to_small");
   g_slow = false;
   g_ready = true;
   g_destination = world_ids::MAP_SMALL;
   g_destination_x = kSmallX;
   g_destination_y = kSmallY;
   overworld::warp(world_ids::MAP_SMALL, kSmallX, kSmallY, field::DIR_DOWN, script::kTransitionDefault);
   check(g_leaving == 2, "the leave hook again");
   run_until([] { return g_loads == 2; });
   check(g_loads == 2 && map::current() == &map::kWorld.maps[world_ids::MAP_SMALL], "the small map loaded");
   const int exit = run_until([] { return !overworld::transitioning(); });
   check(exit >= kExitFrames && exit <= kExitFrames + 1, "the warp ends with the game's exit");
   check(g_exit_left == 0, "the exit ran to its end");
}

}   // namespace

/// The profile's hooks (warps_hooks.h).
namespace capsule::overworld::hooks
{

/// The leaving fade starts.
void leaving()
{
   ++g_leaving;
}

/// The covered screen may load.
/// @return g_ready
bool ready()
{
   return g_ready;
}

/// The second covered frame.
void second_load_frame()
{
   ++g_second;
}

/// The game's own load: the destination entered, the exit started when the plaza is left.
void load_destination()
{
   ++g_loads;
   field::enter(g_destination, g_destination_x, g_destination_y, field::DIR_DOWN);
   g_exit_left = g_destination == world_ids::MAP_SMALL ? kExitFrames : 0;
}

/// The destination shows.
void arrived()
{
   ++g_arrived;
}

/// The arrival fades in slowly.
/// @return g_slow
bool slow()
{
   return g_slow;
}

/// The game's own exit runs (it counts its frames down as it is asked).
/// @return true while it runs
bool exiting()
{
   if (g_exit_left > 0)
   {
      --g_exit_left;
      return true;
   }
   return false;
}

}   // namespace capsule::overworld::hooks

namespace capsule::field::game
{
/// The test world's step hooks ask for nothing.
/// @param hook  hook ID
/// @return kNoScript
uint16_t step_hook(uint16_t hook)
{
   (void)hook;
   return field::kNoScript;
}
}   // namespace capsule::field::game

int main()
{
   gfx::palette::reset();
   gfx::sprites::reset();
   script::clear_all();
   text::set_field_resolver(script::placeholder_text);   // the garden's name holds a name slot
   fade_styles();
   warps();
   std::printf("field_warp_tests: %d checks, %d failed\n", g_checks, g_failures);
   return g_failures == 0 ? 0 : 1;
}
