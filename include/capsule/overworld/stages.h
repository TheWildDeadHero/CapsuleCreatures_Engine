/// @file
/// The stages of the overworld runner's frame (D-36 §3.2 step F1), for the frame a field profile generates.
///
/// A game's field profile (`capsule.field/1`, docs/DATA_FORMATS.md) orders these stages, its own hooks and choices
/// over the conditions below; tools/field_compiler.py writes them as run_frame(), which overworld::update() calls
/// once per frame. Without a profile the engine's default (src/overworld/field_default.json, compiled weak into the
/// library) runs them in the runner's own order. Games and apps call overworld::update(), never these directly.
#pragma once

#include "capsule/field/field.h"

namespace capsule::overworld
{

/// One frame of the field in the game's profile's order (generated; see this file's description).
/// @param intent  the frame's input for the field stage
void run_frame(const capsule::field::Intent& intent);

/// The stages a profile names, and the conditions its choices test.
namespace stage
{

void script_frame();   ///< The message box and menus of the script VM (script::frame()).
void timer();          ///< The countdown timer's tick.
void transition();     ///< A warp transition's frame (doors, fades, mosaic, previews).
void text_layer();     ///< Text typing (text::layer::update()).
void script();         ///< The main script context's frame.
void field_held();     ///< The field with no input (the walker stands; objects' routes go on).
void release();        ///< The field's lock released (a script ended).
/// The field with the frame's input.
/// @param intent  the input
void field(const capsule::field::Intent& intent);
void take_event();     ///< The field's event (a warp, a script), else an expiry message, else an on-frame trigger.
void field_effects();  ///< The timed field effects' and the step effects' counts.
void parallel();       ///< The parallel objects' scripts.
void screen();         ///< The screen effects scripts start (tint, flash, shake, camera pan).
void darkness();       ///< A dark map's window and blend.
void banner();         ///< The location banner.
void timer_draw();     ///< The countdown timer's drawing.
void fade();           ///< D-36 §3.2 F2: the screen fade's call (capsule/overworld/fade.h).
void sprites();        ///< D-36 §3.2 F4a: the sprites' frame (gfx::sprites::update()).
void map();            ///< D-36 §3.2 F4a: the map's frame (map::update()); the default's text_layer draws through it.

/// A warp transition is under way.
/// @return true when one is
bool transitioning();
/// The transition is showing a location preview.
/// @return true when it is
bool previewing();
/// The main script context runs.
/// @return true when it does
bool script_running();
/// The field is locked.
/// @return true when it is
bool field_locked();

}   // namespace stage

/// D-36 §3.2 F3: a field script about to start (the profile's "scripts" start hook is told).
struct ScriptStart
{
   uint16_t script;                ///< Its ID.
   uint8_t object;                 ///< The map object it belongs to (talked to, a spotter), or field::kNoObject.
   capsule::field::Source source;  ///< Why it starts.
};

/// D-36 §3.2 F4b: where a script's or a slot's warp comes from (the profile's warp "starting" hook is told).
enum class WarpFrom : uint8_t
{
   Script,     ///< A script's warp command (script::world::warp()).
   Next,       ///< `warp to next`: the Next slot's destination.
   NextFall,   ///< `warp to next fall`: a fall to the Next slot's destination (no centre, no door).
   Hole,       ///< `warp to hole`: a fall to the Hole slot's map, at the walker's cell.
};

/// D-36 §3.2 F4b: a warp the runner is about to start for a script or a slot (the profile's warp "starting" hook may
/// change its transition and facing: the game's colours, its own facing).
struct WarpStart
{
   uint16_t map;          ///< The destination's map index.
   int16_t x;             ///< Its column (a script's -1: the map's centre, already).
   int16_t y;             ///< Its row.
   uint8_t warp;          ///< The Next slot's warp number (NextFall, unless by_cell).
   bool by_cell;          ///< No warp number is known.
   uint8_t transition;    ///< script::Transition, or script::kTransitionDefault (the hook may change it).
   uint8_t facing;        ///< The arrival's field::Direction, or script::kKeepFacing (the hook may change it).
   WarpFrom from;         ///< Why.
   bool door;             ///< Through the door at (door_x, door_y): Transition::Door with a door bound there.
   int16_t door_x;        ///< The door's cell.
   int16_t door_y;        ///< Its row.
};

/// D-36 §3.2 F4c: what a profile's translation hook (a game's id into the engine's terms) answered.
enum class Translated : uint8_t
{
   Default,   ///< No hook: the engine's own meaning.
   Refused,   ///< The hook refused the id: nothing happens.
   Done,      ///< The hook translated it.
};

/// D-36 §3.2 F3: the step events (`capsule.field/1` "step_events"): the checks after the field moved, which the
/// generated profile::step_events() makes in the profile's order. The first that takes the frame wins; the field's
/// event is taken before the first check and handled where the profile's "event" stands.
namespace step
{

/// A finished step, as an on_step hook is told.
struct Info
{
   bool forced_move = false;   ///< It ended a jump, a slide or a push.
   bool event = false;         ///< A field event (a coord event, a warp) waits: a step script does not start.
};

/// An on_step hook's answer for no script.
inline constexpr uint16_t kNoScript = 0xFFFF;

/// Takes the field's event and notes the step (the frame's step input: overworld::step_events(), or the field
/// stage's).
/// @param no_step_kinds  bit k: a cell of capsule::map::BehaviorKind k takes no step (no on_step, no check)
void begin(uint32_t no_step_kinds);
/// The field's controls are locked: only the event (and frame_trigger) runs.
/// @return true when they are
bool locked();
/// What "event" did (the generated code marks it in the trace).
enum class Taken : uint8_t
{
   None,          ///< Nothing.
   Warp,          ///< The field's event, a warp, started.
   Script,        ///< The field's event, a script, started.
   FrameScript,   ///< No event: the on-frame script on_frame found started.
};

/// "spotter": a spotter's event takes the frame.
/// @return true when it did
bool spotter();
/// "on_frame": an on-frame trigger takes it (its script starts with the event's turn).
/// @return true when it did
bool on_frame();
/// A step finished, nothing took the frame and the cell is one a step counts on (on_step runs).
/// @return true then
bool stepping();
/// The step, for the on_step hook.
/// @return it
Info info();
/// Starts the script an on_step hook named, when no event waits.
/// @param id  the script, or kNoScript
/// @return true when it started
bool step_script(uint16_t id);
/// Nothing took the frame, no event waits and the cell is one a step counts on (a check runs).
/// @return true then
bool checking();
/// A step finished this frame.
/// @return true when one did
bool stepped();
/// The field's event was taken this frame (for a game's event hook).
/// @return true when one was
bool has_event();
/// The event taken.
/// @return it
const capsule::field::FieldEvent& field_event();
/// "event": the runner handles the field's event (a warp, a script), else frame_script().
/// @return what it did
Taken event();
/// The on-frame script on_frame found starts (no event was taken).
/// @return true when it started
bool frame_script();
/// "expiry": a timed field effect's expiry message.
/// @return true when one started
bool expiry();
/// "trigger": an on-frame trigger when nothing took the frame and the field is free.
/// @return true when one started
bool trigger();
/// "frame_trigger": an on-frame trigger whenever no script runs and no event waits.
/// @return true when one started
bool frame_trigger();

}   // namespace step

/// D-36 §3.2 F2: the profile's warp (`capsule.field/1` "warp"), generated by tools/field_compiler.py with the hooks
/// it names compiled in; the engine's default is the runner's own warp.
namespace profile
{

/// The warp's choices that are not hooks.
struct Warp
{
   bool door_walk_up = false;      ///< A door is entered by walking up (else toward the door's cell).
   bool exit_door_down = false;    ///< A door is left by walking down (else the door's own exit direction).
   bool arrive_by_game = false;    ///< The game loads the destination itself (arrive_with: a hook).
   bool frame_steps_fade = false;  ///< The frame's "fade" stage steps the fade (else the warp steps it).
   bool field_runs = false;        ///< F2c: the field runs (idle) in every phase of the warp, not only at doors.
   uint8_t load_frames = 0;        ///< Frames the screen stays covered before the destination loads.
   uint8_t slow_fade_step = 0;     ///< The coefficient's step of a slow fade-in (fade_in).
};

/// The profile's warp choices.
/// @return them
const Warp& warp();

/// The "leave" hooks: the leaving fade starts.
void warp_leave();
/// The "covered_until" conditions besides the fade being done.
/// @return true when the load may start
bool warp_covered_ready();
/// The "on_load_frame" hooks.
/// @param frame  the covered frame, from 1
void warp_load_frame(uint8_t frame);
/// The "arrive_with" hook: the game loads the destination (Warp::arrive_by_game).
void warp_arrive_game();
/// The "arrive" hooks: the destination shows.
void warp_arrived();
/// The "fade_in" condition: the destination fades in slowly, Warp::slow_fade_step a frame.
/// @return true for a slow fade-in
bool warp_slow_fade_in();
/// The "exit_hook" condition: the game's own exit (a spin, a fall) still runs.
/// @return true while it runs
bool warp_exit_running();

/// D-36 §3.2 F3: the step events in the profile's order (namespace step).
void step_events();
/// D-36 §3.2 F3: "scripts" spotters_stop: a spotter's script ended stops its group's sight.
/// @return true when it does
bool spotters_stop();
/// D-36 §3.2 F3: the "scripts" start hook.
/// @param start  the script about to start
void script_starting(const ScriptStart& start);
/// D-36 §3.2 F3: the "scripts" end hook.
void script_ended();
/// D-36 §3.2 F4a: the "scripts" stop condition, asked after the VM's frame while the script still runs (a game's
/// native ended it).
/// @return true when the script stops
bool script_stop();
/// D-36 §3.2 F4c: the scripts' "release" hook, run as a script releases the field (before the release).
void script_release();
/// D-36 §3.2 F4c: the "field_cells" metatile hook: a script's setmetatile tile as the cell and its layers.
/// @param x       the cell's column
/// @param y       its row
/// @param tile    the game's tile
/// @param solid   impassable
/// @param cell    in: the shown cell; out: the edited one
/// @param layers  in: none on each layer (map::kNoMetatile); out: the metatile per tile layer
/// @return Default without a hook
Translated cell_metatile(int x, int y, int32_t tile, bool solid, capsule::map::MapCell& cell,
                         capsule::map::MetatileId* layers);
/// D-36 §3.2 F4c: the "field_cells" movement hook: a script's template movement type as the engine's.
/// @param type      the game's movement type
/// @param movement  out: the movement
/// @param arg       out: its argument
/// @param flags     out: its flags
/// @param facing    out: its facing, or field::NUM_DIRECTIONS to keep the template's
/// @return Default without a hook
Translated template_movement(int32_t type, capsule::map::Movement& movement, uint8_t& arg, uint8_t& flags,
                             uint8_t& facing);
/// D-36 §3.2 F4b: the warp's "starting" hook.
/// @param warp  the warp about to start (its transition and facing may change)
void warp_starting(WarpStart& warp);
/// D-36 §3.2 F4a: the "intent" hook: the walker's input the field stage takes.
/// @param given  update()'s intent
/// @return the input (without a hook: given)
capsule::field::Intent field_intent(const capsule::field::Intent& given);

}   // namespace profile

}   // namespace capsule::overworld
