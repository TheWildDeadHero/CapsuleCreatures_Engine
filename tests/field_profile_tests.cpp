/// @file
/// Tests for a game's field profile (D-36 §3.2 F1, capsule.field/1): the overworld runner's frame compiled from
/// tests/data/field_profiles/reordered.json instead of the engine's default, on the map tests' world
/// (tests/data/maps). The profile's hooks are defined here: `frozen` (a game condition that ends the frame before
/// anything else runs), `frozen_frame` (the hook that runs then) and `before_field` (a hook before the field). Built
/// with the field's stage trace (CAPSULE_FIELD_TRACE): ctest field_profile_tests compares the trace with
/// tests/data/field_profiles/reordered_trace_expected.txt, which shows the frame in the profile's order.
#include "capsule/field/field.h"
#include "capsule/gfx/palette.h"
#include "capsule/gfx/sprites.h"
#include "capsule/map/map.h"
#include "capsule/overworld/overworld.h"
#include "capsule/overworld/trace.h"
#include "capsule/script/script.h"

#include "reordered_hooks.h"
#include "test_world_ids.h"

#include <cstdio>

namespace
{

using namespace capsule;

constexpr int kSettleFrames = 600;   ///< Most frames a script or a transition is waited for.
constexpr int kFrozenFrames = 20;    ///< Frames run while the game condition holds.
constexpr int kWalkFrames = 40;      ///< Frames the walker is asked to walk.
constexpr int kStartX = 4;           ///< The plaza's start column.
constexpr int kStartY = 4;           ///< Its row.

bool g_frozen = false;          ///< What hooks::frozen() answers.
uint32_t g_frozen_frames = 0;   ///< hooks::frozen_frame() calls.
uint32_t g_before_field = 0;    ///< hooks::before_field() calls.
int g_failures = 0;             ///< Failed checks.
int g_checks = 0;               ///< Checks run.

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

/// Runs the runner until no script or transition is under way.
void settle()
{
   for (int i = 0; i < kSettleFrames && (overworld::script_running() || overworld::transitioning()); ++i)
   {
      overworld::update(field::Intent{});
   }
}

/// Runs the runner for some frames, walking down.
/// @param frames  how many
void walk_down(int frames)
{
   field::Intent down;
   down.direction = field::DIR_DOWN;
   for (int i = 0; i < frames; ++i)
   {
      overworld::update(down);
   }
}

}   // namespace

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

/// The profile's hooks (reordered_hooks.h).
namespace capsule::overworld::hooks
{

/// The game condition.
/// @return g_frozen
bool frozen()
{
   return g_frozen;
}

/// Counts the frames the condition ended.
void frozen_frame()
{
   ++g_frozen_frames;
}

/// Counts the frames the field ran.
void before_field()
{
   ++g_before_field;
}

}   // namespace capsule::overworld::hooks

int main()
{
   gfx::palette::reset();
   gfx::sprites::reset();
   script::clear_all();

   CAPSULE_FIELD_SECTION("start");
   overworld::start(world_ids::MAP_PLAZA, kStartX, kStartY, field::DIR_DOWN);
   overworld::update(field::Intent{});   // the plaza's autorun script starts on the first frame
   settle();
   check(!overworld::script_running(), "the autorun script ends");

   CAPSULE_FIELD_SECTION("frozen");
   g_frozen = true;
   const int y0 = field::walker().y;
   walk_down(kFrozenFrames);
   check(g_frozen_frames == static_cast<uint32_t>(kFrozenFrames), "the game condition's hook runs every frame");
   check(g_before_field == 1 && field::walker().y == y0, "a frozen frame ends before the field (the hook ran on the start frame only)");

   CAPSULE_FIELD_SECTION("walk");
   g_frozen = false;
   const uint32_t before = g_before_field;
   walk_down(kWalkFrames);
   check(g_before_field - before == static_cast<uint32_t>(kWalkFrames), "the hook before the field runs every free frame");
   check(field::walker().y > y0, "the walker walks once the condition ends");

   std::printf("field_profile_tests: %d checks, %d failed\n", g_checks, g_failures);
   return g_failures == 0 ? 0 : 1;
}
