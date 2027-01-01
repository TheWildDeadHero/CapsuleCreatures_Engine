/// @file
/// D-36 §3.2 F3: the step events and the field scripts' hooks (tests/data/field_profiles/steps.json) on the map
/// tests' world, driven as a game whose frame is its own drives them (overworld::step_events()):
/// - a finished step: the on_step hook is told the step (a forced move) and the script it names starts (the start
///   hook sees it, as a step hook's); the check does not run then;
/// - a step hook naming no script: the check runs, told the step; no step: the check runs, the hook does not;
/// - the controls locked: neither runs;
/// - the end hook once the script ends; a spotter's script ending stops its sight (spotters_stop);
/// - D-36 §3.2 F4a, through overworld::update(): the field stage takes the intent hook's input, not update()'s; the
///   stop condition ends a running script (the end hook, the field released); the profile's part, run by the game
///   on its own (as a screen's open fade runs the field under it), takes the intent hook's input too;
/// - D-36 §3.2 F4c: a script's release runs the release hook first; setmetatile and a template's movement take the
///   game's ids through the field_cells hooks (a refused id changes nothing).
#include "capsule/field/field.h"
#include "capsule/gfx/palette.h"
#include "capsule/gfx/sprites.h"
#include "capsule/overworld/overworld.h"
#include "capsule/overworld/stages.h"
#include "capsule/overworld/trace.h"
#include "capsule/script/port.h"
#include "capsule/script/script.h"
#include "capsule/text/placeholder.h"

#include "steps_hooks.h"
#include "test_map_script_ids.h"
#include "test_world_ids.h"

#include <cstdio>

namespace
{

using namespace capsule;

constexpr int kPlazaX = 4;         ///< Where the plaza is entered.
constexpr int kPlazaY = 4;         ///< Its row.
constexpr uint8_t kObject = 0;     ///< The plaza's object the spotter's script is started for.
constexpr int kMostFrames = 600;   ///< A script that runs longer fails the test.

int g_checks = 0;                  ///< Checks made.
int g_failures = 0;                ///< Failed checks.
int g_steps = 0;                   ///< took_step() calls.
overworld::step::Info g_info{};    ///< What the last one was told.
uint16_t g_step_answer = overworld::step::kNoScript;   ///< What took_step() answers.
int g_checked = 0;                 ///< encounter_check() calls.
bool g_checked_stepped = false;    ///< What the last one was told.
int g_starts = 0;                  ///< script_start() calls.
overworld::ScriptStart g_start{};  ///< What the last one saw.
int g_ends = 0;                    ///< script_end() calls.
int g_intents = 0;                 ///< read_intent() calls.
bool g_own_intent = false;         ///< read_intent() answers g_intent (else update()'s).
field::Intent g_intent{};          ///< What it answers then.
bool g_stop = false;               ///< What script_stops() answers.
constexpr int kTurnFrames = 4;     ///< Frames the intent hook steers.
int g_releases = 0;                ///< F4c: released() calls.
constexpr int32_t kRefused = 99;   ///< F4c: the game id the translation hooks refuse.
constexpr int32_t kGameTile = 5;   ///< F4c: a game tile: metatile kGameTile + kTileOffset, behaviour kTileBehavior.
constexpr map::MetatileId kTileOffset = 1;   ///< What game_tile() adds to the id.
constexpr map::MapCell kTileBehavior = 3;    ///< The behaviour game_tile() gives the cell.
constexpr int32_t kGameWander = 7;           ///< F4c: the game's movement type game_movement() makes a wander.

/// One check.
/// @param ok    it holds
/// @param what  what is checked
void check(bool ok, const char* what)
{
   ++g_checks;
   if (!ok)
   {
      ++g_failures;
      std::printf("FAIL: %s\n", what);
   }
}

/// Runs the main script to its end, as a game's own frame does, then ends it.
void run_script_out()
{
   for (int i = 0; i < kMostFrames && script::running(overworld::main_context()); ++i)
   {
      script::frame();
      script::update(overworld::main_context());
   }
   script::stop(overworld::main_context());
   overworld::end_field_script();
   field::release();
}

/// The step events of a game's own frame.
void steps()
{
   CAPSULE_FIELD_SECTION("start");
   overworld::start(world_ids::MAP_PLAZA, kPlazaX, kPlazaY, field::DIR_DOWN);
   for (int i = 0; i < kMostFrames && (overworld::transitioning() || overworld::script_running()); ++i)
   {
      overworld::update(field::Intent{});
   }
   field::release();

   // A finished step: the hook names a script; it starts (the start hook first); no check
   CAPSULE_FIELD_SECTION("step_script");
   g_step_answer = static_cast<uint16_t>(::script_ids::SCRIPT_HOOK_SCRIPT);
   overworld::step_events(true, true, true);
   CAPSULE_FIELD_END_FRAME();
   check(g_steps == 1 && g_info.forced_move && !g_info.event, "the step hook is told the step");
   check(g_starts == 1 && g_start.script == g_step_answer && g_start.source == field::Source::StepHook,
         "its script starts after the start hook");
   check(script::running(overworld::main_context()) && field::locked(), "the script runs, the field locked");
   check(g_checked == 0, "no check once a script took the frame");
   run_script_out();
   check(g_ends == 1, "the end hook once it ended");

   // The hook names none: the check runs, told the step; with no step it runs too, the hook does not
   CAPSULE_FIELD_SECTION("check");
   g_step_answer = overworld::step::kNoScript;
   overworld::step_events(true, false, true);
   CAPSULE_FIELD_END_FRAME();
   check(g_steps == 2 && g_checked == 1 && g_checked_stepped, "a step with no script: the check");
   overworld::step_events(false, false, true);
   CAPSULE_FIELD_END_FRAME();
   check(g_steps == 2 && g_checked == 2 && !g_checked_stepped, "no step: the check alone");

   // The controls locked: neither
   CAPSULE_FIELD_SECTION("locked");
   overworld::step_events(true, false, false);
   CAPSULE_FIELD_END_FRAME();
   check(g_steps == 2 && g_checked == 2, "locked controls: no step hook, no check");

   // A spotter's script: its sight stops when it ends
   CAPSULE_FIELD_SECTION("spotter");
   check(field::object_count() > kObject && field::object(kObject) != nullptr, "the plaza has an object");
   overworld::start_field_script(static_cast<uint16_t>(::script_ids::SCRIPT_HOOK_SCRIPT), kObject,
                                 field::Source::Spotter);
   check(overworld::field_script_spotter() == kObject && g_start.object == kObject, "a spotter's script");
   run_script_out();
   check(field::object(kObject)->blind, "its sight stops once it ends");
   check(overworld::field_script_spotter() == field::kNoObject, "no spotter's script after it");
}

/// D-36 §3.2 F4a: the intent hook and the stop condition, through the runner's frame.
void runner()
{
   // The field stage asks the intent hook: the walker turns right though update() is told nothing
   CAPSULE_FIELD_SECTION("intent");
   g_own_intent = true;
   g_intent = field::Intent{};
   g_intent.direction = field::DIR_RIGHT;
   const int asked = g_intents;
   for (int i = 0; i < kTurnFrames; ++i)
   {
      overworld::update(field::Intent{});
   }
   g_own_intent = false;
   check(g_intents > asked, "the field stage asks the intent hook");
   check(field::walker().facing == field::DIR_RIGHT, "the walker takes its input");
   for (int i = 0; i < kMostFrames && field::walker().motion != field::Motion::Idle; ++i)
   {
      overworld::update(field::Intent{});
   }

   // The part on its own: the field stage asks the hook there too
   CAPSULE_FIELD_SECTION("part");
   g_own_intent = true;
   g_intent.direction = field::DIR_LEFT;
   const int before_part = g_intents;
   overworld::parts::walk(field::Intent{});
   CAPSULE_FIELD_END_FRAME();
   g_own_intent = false;
   check(g_intents == before_part + 1 && field::walker().facing == field::DIR_LEFT, "the part runs the field");
   for (int i = 0; i < kMostFrames && field::walker().motion != field::Motion::Idle; ++i)
   {
      overworld::update(field::Intent{});
   }

   // A script that waits: it runs on until the stop condition holds, then ends as any script does
   CAPSULE_FIELD_SECTION("stop");
   const int ends = g_ends;
   overworld::start_field_script(static_cast<uint16_t>(::script_ids::SCRIPT_PAR_TICK), field::kNoObject,
                                 field::Source::Trigger);
   overworld::update(field::Intent{});
   check(overworld::script_running() && g_ends == ends, "the waiting script runs on");
   g_stop = true;
   overworld::update(field::Intent{});
   g_stop = false;
   check(!overworld::script_running() && g_ends == ends + 1, "the stop condition ends it, with the end hook");
   check(!field::locked(), "the field is released after it");
}

/// D-36 §3.2 F4c: the release hook and the map edits' translation hooks.
void cells()
{
   CAPSULE_FIELD_SECTION("cells");
   field::lock();
   const int releases = g_releases;
   script::world::release(0, true);
   check(g_releases == releases + 1 && !field::locked(), "release: the hook, then the field released");

   // setmetatile: the game's tile through the hook (the elevation and other bits kept); a refused one: no edit
   const map::Map* m = map::current();
   const field::Walker& w = field::walker();
   const int x = w.x;
   const int y = w.y + 1;
   const map::MapCell before = map::cell_at(*m, x, y);
   script::world::set_metatile(static_cast<int16_t>(x), static_cast<int16_t>(y), kGameTile, false);
   const map::MapCell after = map::cell_at(*m, x, y);
   check(map::metatile_at(*m, 0, x, y) == kGameTile + kTileOffset && (after & map::kCellBehaviorMask) == kTileBehavior &&
         (after & ~map::kCellBehaviorMask) == (before & ~map::kCellBehaviorMask), "setmetatile through the hook");
   const int edits = map::cell_edit_count();
   script::world::set_metatile(static_cast<int16_t>(x + 1), static_cast<int16_t>(y), kRefused, true);
   check(map::cell_edit_count() == edits && !map::is_edited(x + 1, y), "a refused tile: no edit");

   // a template's movement: the game's type through the hook, a refused one changes nothing
   constexpr uint8_t kObject = 0;
   script::world::set_template(kObject, script::TemplateOp::Movement, kGameWander, 0);
   field::show_object(kObject, false);
   field::show_object(kObject, true);
   const field::Object* o = field::object(kObject);
   check(o != nullptr && o->movement == map::Movement::Wander, "a template's movement through the hook");
   script::world::set_template(kObject, script::TemplateOp::Movement, kRefused, 0);
   field::show_object(kObject, false);
   field::show_object(kObject, true);
   o = field::object(kObject);
   check(o != nullptr && o->movement == map::Movement::Wander, "a refused type changes nothing");
}

}   // namespace

/// @name The profile's hooks (steps_hooks.h)
///@{
uint16_t capsule::overworld::hooks::took_step(const capsule::overworld::step::Info& step)
{
   ++g_steps;
   g_info = step;
   return g_step_answer;
}

void capsule::overworld::hooks::encounter_check(bool stepped)
{
   ++g_checked;
   g_checked_stepped = stepped;
}

void capsule::overworld::hooks::script_start(const capsule::overworld::ScriptStart& start)
{
   ++g_starts;
   g_start = start;
}

void capsule::overworld::hooks::script_end()
{
   ++g_ends;
}

bool capsule::overworld::hooks::script_stops()
{
   return g_stop;
}

void capsule::overworld::hooks::released()
{
   ++g_releases;
}

bool capsule::overworld::hooks::game_tile(int x, int y, int32_t tile, bool solid, capsule::map::MapCell& cell,
                                          capsule::map::MetatileId* layers)
{
   (void)x;
   (void)y;
   (void)solid;
   if (tile == kRefused)
   {
      return false;
   }
   layers[0] = static_cast<capsule::map::MetatileId>(tile + kTileOffset);
   cell = (cell & ~capsule::map::kCellBehaviorMask) | kTileBehavior;
   return true;
}

bool capsule::overworld::hooks::game_movement(int32_t type, capsule::map::Movement& movement, uint8_t& arg,
                                              uint8_t& flags, uint8_t& facing)
{
   (void)arg;
   (void)flags;
   (void)facing;
   if (type != kGameWander)
   {
      return false;
   }
   movement = capsule::map::Movement::Wander;
   return true;
}

capsule::field::Intent capsule::overworld::hooks::read_intent(const capsule::field::Intent& given)
{
   ++g_intents;
   return g_own_intent ? g_intent : given;
}
///@}

int main()
{
   gfx::palette::reset();
   gfx::sprites::reset();
   script::clear_all();
   text::set_field_resolver(script::placeholder_text);
   steps();
   runner();
   cells();
   std::printf("field_step_tests: %d checks, %d failed\n", g_checks, g_failures);
   return g_failures == 0 ? 0 : 1;
}
