/// @file
/// Tests for the field profile's fade and warp (D-36 §3.2 F2): the stepped and linear fade styles call by call
/// (capsule/overworld/fade.h), and two warps on the map tests' world (tests/data/maps) run by
/// tests/data/field_profiles/warps.json, whose hooks are defined here:
/// - garden to plaza: the world's fade rule (grounds to square) makes it white; the leaving hook; the covered screen
///   waiting for `ready`; three load frames with a hook on the second; the game's own load; the arrival hook; a slow
///   fade-in of 4 a frame;
/// - plaza to the small map (no kind): black, the game's own exit (`exiting`) instead of the fade-in;
/// - F2c: the field runs under the warp (`field_runs`: a step started before it ends during the fade); a white
///   warp stays white with no rule and under a black one (plaza to garden); a door warp walks in where no door is
///   bound; the game's load asks for a step out (set_arrival_exit()); a warp that starts covered (warp_arrive());
/// - F4b: the warp slots: `warp to next` (the slot taken once), `warp to next fall` (the starting hook changes its
///   transition), `warp to hole` (a fall at the walker's cell), a script's warp to a map's centre (the hook is told
///   -1 and sets the cell), the Dynamic slot (by cell; the save's accessors; a warp landing on map crowd's dynamic
///   warp records the way back, which the next dynamic warp takes by number);
/// - F4c, a profile with no field_cells hooks: setmetatile puts a world metatile on each layer the cell draws (solid:
///   its collision, the behaviour kept); a template's movement is a map::Movement (another number changes nothing).
/// Built with the field's stage trace: ctest field_warp_tests compares it with
/// tests/data/field_profiles/warps_trace_expected.txt.
#include "capsule/field/doors.h"
#include "capsule/field/field.h"
#include "capsule/gfx/palette.h"
#include "capsule/gfx/sprites.h"
#include "capsule/map/map.h"
#include "capsule/overworld/fade.h"
#include "capsule/overworld/overworld.h"
#include "capsule/overworld/trace.h"
#include "capsule/script/port.h"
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
constexpr int kStepFrames = 20;        ///< Frames a one-cell walk surely takes at most (16 pixels, 1 a frame).

bool g_ready = false;        ///< hooks::ready().
bool g_slow = false;         ///< hooks::slow().
int g_exit_left = 0;         ///< Frames hooks::exiting() still answers true.
int g_leaving = 0;           ///< hooks::leaving() calls.
int g_second = 0;            ///< hooks::second_load_frame() calls.
int g_loads = 0;             ///< hooks::load_destination() calls.
int g_arrived = 0;           ///< hooks::arrived() calls.
int g_starts = 0;            ///< F4b: hooks::warp_starting() calls.
overworld::WarpStart g_start{};   ///< What the last one was told.
bool g_to_fade = false;      ///< warp_starting() turns the warp's transition into a fade.
bool g_set_centre = false;   ///< warp_starting() sets a centre cell (-1) to g_destination's.
uint16_t g_destination = 0;  ///< The map load_destination() enters.
int g_destination_x = 0;     ///< Its column.
int g_destination_y = 0;     ///< Its row.
bool g_step_exit = false;    ///< load_destination() asks for a step out (F2c).
bool g_step_clear = false;   ///< The step out's cell was clear when the map loaded.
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

   // F2c: reset() with the coefficient a game's screen shows: a stepped fade-out from the shown starts there
   overworld::fade::reset(kHalfway);
   check(overworld::fade::coefficient() == kHalfway && !overworld::fade::active(), "reset: keeps the shown");
   overworld::fade::begin(stepped, true, overworld::fade::kBlack, 0);
   check(overworld::fade::coefficient() == kHalfway, "reset: a fade-out from the shown starts there");
   overworld::fade::reset();
}

/// A direction the walker can step to from where it stands.
/// @return a field::Direction, or field::kNoDirection
uint8_t clear_direction()
{
   for (uint8_t d = 0; d < field::NUM_DIRECTIONS; ++d)
   {
      if (field::walker_path_clear(d, 1))
      {
         return d;
      }
   }
   return field::kNoDirection;
}

/// Whether the first BG colour shows white (the screen faded to white).
/// @return true when it does
bool shows_white()
{
   return gfx::palette::visible(false, 0) == overworld::fade::kWhite;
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
   check(!overworld::warp_loading(), "not loading while the covered screen waits");
   g_ready = true;
   overworld::update(field::Intent{});
   check(overworld::warp_loading(), "loading from the first covered frame counted");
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

/// D-36 §3.2 F2c: the field under the warp, white warps, a door with none bound, a step out, a covered start.
void game_frame_warps()
{
   // Small to plaza, white with no rule: a step started before it ends under the fade (field_runs)
   CAPSULE_FIELD_SECTION("field_runs");
   g_destination = world_ids::MAP_PLAZA;
   g_destination_x = kPlazaX;
   g_destination_y = kPlazaY;
   const uint8_t d = clear_direction();
   check(d != field::kNoDirection, "the walker has a clear step");
   field::move_walker(d, 1);
   overworld::warp(world_ids::MAP_PLAZA, kPlazaX, kPlazaY, field::DIR_DOWN,
                   static_cast<uint8_t>(script::Transition::White));
   for (int i = 0; i < kStepFrames; ++i)
   {
      overworld::update(field::Intent{});
   }
   check(!field::walker_moving() && overworld::fade::active(), "the step ended while the fade runs");
   run_until([] { return overworld::warp_loading(); });
   check(shows_white(), "a white warp with no rule fades out white");
   run_until([] { return g_loads == 3; });
   check(shows_white(), "and fades in from white");
   run_until([] { return !overworld::transitioning(); });

   // Plaza (square) to garden (grounds): the black rule keeps a white warp white
   CAPSULE_FIELD_SECTION("white_stays");
   g_destination = world_ids::MAP_GARDEN;
   g_destination_x = kGardenX;
   g_destination_y = kGardenY;
   overworld::warp(world_ids::MAP_GARDEN, kGardenX, kGardenY, field::DIR_DOWN,
                   static_cast<uint8_t>(script::Transition::White));
   run_until([] { return overworld::warp_loading(); });
   check(shows_white(), "a black rule leaves a white warp white");
   run_until([] { return !overworld::transitioning(); });

   // Garden to plaza through the cell above, no door bound to it (the profile walks up into doors): the walker
   // walks in; the game's load asks for a step out
   CAPSULE_FIELD_SECTION("door_step");
   const field::Walker& w = field::walker();
   const int door_x = w.x;
   const int door_y = w.y - 1;
   check(field::walker_path_clear(field::DIR_UP, 1), "the cell above is clear");
   check(field::doors::at(door_x, door_y) == nullptr, "no door is bound to the cell");
   g_destination = world_ids::MAP_PLAZA;
   g_destination_x = kPlazaX;
   g_destination_y = kPlazaY;
   g_step_exit = true;
   overworld::warp_through_door(world_ids::MAP_PLAZA, kPlazaX, kPlazaY, field::DIR_DOWN,
                                static_cast<uint8_t>(script::Transition::Fade), door_x, door_y);
   run_until([] { return overworld::warp_loading(); });
   check(field::walker().x == door_x && field::walker().y == door_y, "the walker walked into the cell");
   run_until([] { return !overworld::transitioning(); });
   g_step_exit = false;
   check(field::walker().x == kPlazaX && field::walker().y == kPlazaY + (g_step_clear ? 1 : 0),
         "the walker stepped out of the landing (forward, down)");

   // Covered: the white-out's warp loads at once and fades in from black
   CAPSULE_FIELD_SECTION("covered");
   g_destination = world_ids::MAP_GARDEN;
   g_destination_x = kGardenX;
   g_destination_y = kGardenY;
   overworld::fade::show(overworld::fade::kBlack, kFull);
   const int loads = g_loads;
   overworld::warp_arrive(world_ids::MAP_GARDEN, kGardenX, kGardenY, field::DIR_DOWN);
   check(g_loads == loads + 1, "the destination loads at once");
   check(overworld::fade::active() && overworld::fade::coefficient() == kFull && !shows_white(),
         "it fades in from black");
   run_until([] { return !overworld::transitioning(); });
   check(overworld::fade::coefficient() == 0, "and ends uncovered");
}

/// F4b: the warp slots and the dynamic warp.
void warp_slots()
{
   const auto fall = static_cast<uint8_t>(script::Transition::Fall);
   const auto fade = static_cast<uint8_t>(script::Transition::Fade);
   const uint16_t plaza = world_ids::MAP_PLAZA;
   const uint16_t garden = world_ids::MAP_GARDEN;

   // warp to next: the slot's destination, once
   CAPSULE_FIELD_SECTION("slot_next");
   check(!script::world::warp_to(script::WarpSlot::Next, fade), "no next warp remembered: nothing");
   script::world::set_warp(script::WarpSlot::Next, map::key_of(plaza), kPlazaX, kPlazaY);
   check(overworld::warp_slot(script::WarpSlot::Next).set, "set_warp remembers it");
   g_destination = plaza;
   g_destination_x = kPlazaX;
   g_destination_y = kPlazaY;
   const int starts = g_starts;
   check(script::world::warp_to(script::WarpSlot::Next, fade) && overworld::transitioning(), "warp to next starts");
   check(g_starts == starts + 1 && g_start.from == overworld::WarpFrom::Next && g_start.map == plaza &&
         g_start.x == kPlazaX && g_start.y == kPlazaY, "the starting hook is told the next warp");
   check(!overworld::warp_slot(script::WarpSlot::Next).set, "the slot is taken");
   run_until([] { return !overworld::transitioning(); });

   // warp to next fall: no centre, no door; the hook turns the fall into a fade
   CAPSULE_FIELD_SECTION("slot_fall");
   script::world::set_warp(script::WarpSlot::Next, map::key_of(garden), kGardenX, kGardenY);
   g_destination = garden;
   g_destination_x = kGardenX;
   g_destination_y = kGardenY;
   g_to_fade = true;
   check(script::world::warp_to(script::WarpSlot::Next, fall), "warp to next fall starts");
   g_to_fade = false;
   check(g_start.from == overworld::WarpFrom::NextFall && g_start.by_cell && g_start.transition == fade,
         "the hook is told a fall and makes it a fade");
   run_until([] { return !overworld::transitioning(); });

   // warp to hole: a fall at the walker's cell on the hole's map
   CAPSULE_FIELD_SECTION("slot_hole");
   check(!script::world::warp_to(script::WarpSlot::Hole, fade), "no hole remembered: nothing");
   script::world::set_warp(script::WarpSlot::Hole, map::key_of(plaza), 0, 0);
   const field::Walker& w = field::walker();
   g_destination = plaza;
   g_destination_x = w.x;
   g_destination_y = w.y;
   check(script::world::warp_to(script::WarpSlot::Hole, fade), "warp to hole starts");
   check(g_start.from == overworld::WarpFrom::Hole && g_start.transition == fall && g_start.x == g_destination_x &&
         g_start.y == g_destination_y, "a fall at the walker's cell");
   check(overworld::warp_slot(script::WarpSlot::Hole).set, "the hole stays remembered");
   run_until([] { return !overworld::transitioning(); });

   // a script's warp to a map's centre: the hook is told -1 and gives the cell
   CAPSULE_FIELD_SECTION("centre");
   g_destination = garden;
   g_destination_x = kGardenX;
   g_destination_y = kGardenY;
   g_set_centre = true;
   script::world::warp(map::key_of(garden), -1, -1, script::kKeepFacing, script::kTransitionDefault);
   g_set_centre = false;
   check(g_start.from == overworld::WarpFrom::Script && g_start.x == -1 && g_start.y == -1 &&
         overworld::transitioning(), "a script's warp starts, the hook told the centre");
   run_until([] { return !overworld::transitioning(); });

   // the Dynamic slot: by cell, kept by a save, and recorded by a warp landing on a dynamic warp
   CAPSULE_FIELD_SECTION("dynamic");
   const uint16_t crowd = world_ids::MAP_CROWD;
   script::world::set_warp(script::WarpSlot::Dynamic, map::key_of(crowd), -1, -1);
   check(script::world::warp_map(script::WarpSlot::Dynamic) == crowd, "the dynamic warp's map");
   field::FieldEvent dynamic{};
   dynamic.what = field::Request::Warp;
   dynamic.map = map::kDynamicWarp;
   overworld::WarpTarget to{};
   check(overworld::resolve_warp(dynamic, to) && to.map == crowd && to.by_cell && to.x == -1,
         "a dynamic warp by cell (the centre left to the game)");
   const overworld::WarpSlotData kept = overworld::warp_slot(script::WarpSlot::Dynamic);
   overworld::set_warp_slot(script::WarpSlot::Dynamic, overworld::WarpSlotData{});
   overworld::set_warp_slot(script::WarpSlot::Dynamic, kept);
   check(script::world::warp_map(script::WarpSlot::Dynamic) == crowd, "a save keeps the slot");
   constexpr int kBackX = 4;       // crowd's warp 4, onto its dynamic warp 3
   constexpr int kBackY = 15;
   constexpr int kDynamicX = 3;    // warp 3's cell
   constexpr uint8_t kBackWarp = 4;
   constexpr uint8_t kDynamicWarp = 3;
   field::enter(crowd, kBackX, kBackY - 1, field::DIR_DOWN);
   field::FieldEvent back{};
   back.what = field::Request::Warp;
   back.map = crowd;
   back.x = kDynamicX;
   back.y = kBackY;
   back.at_x = kBackX;
   back.at_y = kBackY;
   check(overworld::resolve_warp(back, to) && to.map == crowd && !to.by_cell && to.warp == kDynamicWarp,
         "a plain warp: its destination's warp number");
   const overworld::WarpSlotData d = overworld::warp_slot(script::WarpSlot::Dynamic);
   check(d.map == crowd && !d.by_cell && d.warp == kBackWarp, "landing on a dynamic warp records the way back");
   check(overworld::resolve_warp(dynamic, to) && to.x == kBackX && to.y == kBackY && to.warp == kBackWarp,
         "the dynamic warp now lands on warp 4's cell");
}

/// F4c: the map edits without a profile's hooks (the engine's own meaning).
void cells_default()
{
   CAPSULE_FIELD_SECTION("cells_default");
   const map::Map* m = map::current();
   const field::Walker& w = field::walker();
   const int x = w.x;
   const int y = w.y + 1;
   constexpr int32_t kTile = 2;   // a metatile of the test world
   const map::MapCell before = map::cell_at(*m, x, y);
   script::world::set_metatile(static_cast<int16_t>(x), static_cast<int16_t>(y), kTile, true);
   const map::MapCell after = map::cell_at(*m, x, y);
   bool layers = true;
   for (int l = 0; l < map::kMaxLayers; ++l)
   {
      layers = layers && (map::metatile_at(*m, l, x, y) == map::kNoMetatile || map::metatile_at(*m, l, x, y) == kTile);
   }
   check(layers && map::metatile_at(*m, 0, x, y) == kTile, "a world metatile on each layer the cell draws");
   check(map::cell_collision(after) != 0 && map::cell_behavior(after) == map::cell_behavior(before),
         "solid: its collision; the behaviour kept");

   constexpr uint8_t kObject = 0;
   script::world::set_template(kObject, script::TemplateOp::Movement, static_cast<int32_t>(map::Movement::Wander), 0);
   field::show_object(kObject, false);
   field::show_object(kObject, true);
   const field::Object* o = field::object(kObject);
   check(o != nullptr && o->movement == map::Movement::Wander, "a template's movement: a map::Movement");
   script::world::set_template(kObject, script::TemplateOp::Movement,
                               static_cast<int32_t>(map::Movement::NUM_MOVEMENTS), 0);
   field::show_object(kObject, false);
   field::show_object(kObject, true);
   o = field::object(kObject);
   check(o != nullptr && o->movement == map::Movement::Wander, "another number changes nothing");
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
   if (g_step_exit)
   {
      overworld::set_arrival_exit(overworld::ArrivalExit::Step);   // F2c: the walker steps out once it shows
      g_step_clear = field::walker_path_clear(field::DIR_DOWN, 1);
   }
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

/// F4b: a script's or a slot's warp starts.
/// @param warp  the warp (its transition and cell may change)
void warp_starting(capsule::overworld::WarpStart& warp)
{
   ++g_starts;
   if (g_to_fade)
   {
      warp.transition = static_cast<uint8_t>(script::Transition::Fade);
   }
   g_start = warp;
   if (g_set_centre && warp.x < 0)
   {
      warp.x = static_cast<int16_t>(g_destination_x);
      warp.y = static_cast<int16_t>(g_destination_y);
   }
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
   game_frame_warps();
   warp_slots();
   cells_default();
   std::printf("field_warp_tests: %d checks, %d failed\n", g_checks, g_failures);
   return g_failures == 0 ? 0 : 1;
}
