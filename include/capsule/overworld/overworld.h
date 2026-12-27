/// @file
/// The overworld runner (D-17): plays the field the way a game does, so a
/// game's overworld scene only feeds it input and draws its own HUD.
///
/// Each frame, update():
/// - advances a warp transition, if one runs (the player waits);
/// - otherwise runs the field script in the main context (the field gets no
///   input meanwhile; field::release() when it ends), or updates the field
///   with the input, then carries out what it requests: a warp (with its
///   transition) or a script (started with its object as `self`), and polls
///   the map's on_frame triggers (field::lock() while one runs);
/// - runs the scripts of Parallel objects in up to kMaxParallel contexts of
///   their own, restarted when they end and stopped when their page changes;
/// - advances the screen effects scripts start (tint, flash, shake, camera
///   pan), the countdown timer (shown on BG0 at the top right) and the
///   location banner;
/// - types text (text::layer::update()).
/// Encounters stay with the game: field::take_encounter() after update().
/// That order is the engine's default field profile: a game may order the frame's stages, with hooks of its own, in
/// a `capsule.field/1` profile (D-36 §3.2; capsule/overworld/stages.h, docs/DATA_FORMATS.md).
///
/// Warps and transitions: entering a map whose location (overworld::
/// kLocations) differs from the last one shows its banner after the
/// transition, and, when the location has a preview whose conditions hold
/// (and its rule allows), plays the preview sequence full screen while the
/// map is hidden, between the two halves of the transition. Transitions:
/// fades to black or white, mosaic, wipes and a box (script::Transition).
///
/// DS1 (D-30 section 1): a warp fired from a cell bound to a door
/// (capsule/field/doors.h) first opens the door and walks the player in, then
/// closes it behind the hidden player before the transition; arriving on a
/// door cell shows that door open, hides the player until the transition
/// ends, walks it out the door's exit direction and closes the door.
///
/// This module implements capsule::script::world, the overworld side of the
/// script VM.
#pragma once

#include "capsule/field/field.h"
#include "capsule/script/data.h"

namespace capsule::script
{
struct Context;   // capsule/script/script.h
}

#include <cstdint>

/// The overworld runner.
namespace capsule::overworld
{

inline constexpr int kMaxParallel = 4;          ///< Parallel object scripts running at once.
inline constexpr uint8_t kTransitionFrames = 24; ///< Frames of each half of a transition.

/// Shows the first map: field::enter() with the walker, no transition; the
/// location's banner shows. C8: a darkness level a script set (the bank's
/// map-lifetime `map_darkness`, kept by a save) counts as this map's: a
/// loaded game starts as dark as it was saved.
/// @param map     index into map::kWorld.maps
/// @param x       cell column
/// @param y       cell row
/// @param facing  field::Direction
void start(uint16_t map, int x, int y, uint8_t facing);

/// D-36 §3.2 F4a: readies the runner for a game whose boot enters the field itself (no start()): update() then
/// resets nothing. Call once before the first update().
void attach();

/// Runs one frame (see the file comment). Call after hal::system::update()
/// and the pad, before gfx::sprites::update() and map::update().
/// @param intent  the player's input (ignored while a script or transition runs)
void update(const field::Intent& intent);

/// Moves the player to a map (the same one too) with a transition, as a warp
/// event or a script's `warp` does.
/// @param map         index into map::kWorld.maps
/// @param x           cell column
/// @param y           cell row
/// @param facing      field::Direction, or script::kKeepFacing
/// @param transition  script::Transition, or script::kTransitionDefault
void warp(uint16_t map, int x, int y, uint8_t facing, uint8_t transition);

/// Moves the player through a door (D-36 §3.2 F2): the door at a cell opens, the walker walks in, it closes, then
/// the warp goes on as warp() does. F2c: where no door is bound to the cell the walker still walks in (no animation).
/// @param map         index into map::kWorld.maps
/// @param x           cell column
/// @param y           cell row
/// @param facing      field::Direction, or script::kKeepFacing
/// @param transition  script::Transition, or script::kTransitionDefault
/// @param door_x      the door's cell column
/// @param door_y      its row
void warp_through_door(uint16_t map, int x, int y, uint8_t facing, uint8_t transition, int door_x, int door_y);

/// Moves the player to a map with the screen already covered (D-36 §3.2 F2c: a white-out): the destination loads at
/// once and fades in from black with the profile's fade. The fade rules do not apply.
/// @param map     index into map::kWorld.maps
/// @param x       cell column
/// @param y       cell row
/// @param facing  field::Direction, or script::kKeepFacing
void warp_arrive(uint16_t map, int x, int y, uint8_t facing);

/// How the walker leaves the cell it arrives on, once the map shows (D-36 §3.2 F2c).
enum class ArrivalExit : uint8_t
{
   None,   ///< It stands.
   Door,   ///< Out of a door: shown open with the walker hidden until the map shows, then a step out, the door closes.
   Step,   ///< One step forward (an arrival with no door to show).
};

/// Sets the arrival's exit, for the profile's arrive_with hook (the game's own load: the runner does not look at the
/// landing cell then). The runner's own load sets it from the cell's door.
/// @param exit  the exit
void set_arrival_exit(ArrivalExit exit);

/// @name D-36 §3.2 F4b: the warp slots (the script's `set_warp` / `warp to`, the field's dynamic warps)
/// The runner keeps the Next, Dynamic and Hole slots (script::WarpSlot); a game's save keeps them with warp_slot() /
/// set_warp_slot(). An unset Dynamic slot is the zero slot (map 0's warp 0, as the classic games' new save).
///@{

/// One warp slot (zero: unset; map 0's warp 0 by number).
struct WarpSlotData
{
   uint16_t map;   ///< Index into map::kWorld.maps.
   int16_t x;      ///< By cell: the column (negative: the map's centre); by number: kept as set.
   int16_t y;      ///< Its row.
   uint8_t warp;   ///< By number: the map's warp number (its cell: Warp::from_x / from_y).
   bool by_cell;   ///< The slot names a cell (else a warp number).
   bool set;       ///< Next and Hole: a warp is remembered (warp to takes Next's).
};

/// A warp slot.
/// @param slot  Next, Dynamic or Hole (the others: an unset slot)
/// @return it
WarpSlotData warp_slot(script::WarpSlot slot);

/// Sets a warp slot (a game's load).
/// @param slot  Next, Dynamic or Hole (the others are ignored)
/// @param data  its contents
void set_warp_slot(script::WarpSlot slot, const WarpSlotData& data);

/// Where a field warp goes: the destination's map, cell and warp (by number when known).
struct WarpTarget
{
   uint16_t map;   ///< Index into map::kWorld.maps.
   int16_t x;      ///< The landing column.
   int16_t y;      ///< Its row.
   uint8_t warp;   ///< The destination warp's number, unless by_cell.
   bool by_cell;   ///< The landing is a cell only (no warp number known).
};

/// Resolves a field warp: a dynamic warp through the Dynamic slot (by number: that warp's cell; by cell: the cell, or
/// the map's centre), any other its landing. A warp that lands on a warp leading somewhere dynamic records where it
/// came from in the Dynamic slot (the classic games' rule). The runner's own event stage calls it; a game whose
/// profile handles the field's warps (an "event" hook) calls it too.
/// @param event  the field's warp request
/// @param out    the destination
/// @return false when the destination is no map of the world
bool resolve_warp(const field::FieldEvent& event, WarpTarget& out);

///@}

/// Whether the warp is covered and counting its load frames (D-36 §3.2 F2c: the game's frame asks).
/// @return true from the first covered frame the load counts until the destination loads
bool warp_loading();

/// The step events (D-36 §3.2 F3: the profile's "step_events"), for a game that runs its own frame instead of
/// update(), once the field moved.
/// @param stepped        the walker finished a step this frame (its own)
/// @param forced_move    the step ended a jump, a slide or a push
/// @param controls_free  the field's controls were free when the field moved (else only the event is taken)
void step_events(bool stepped, bool forced_move, bool controls_free);

/// Starts a field script in the main context (D-36 §3.2 F3): the profile's start hook first.
/// @param script  its ID
/// @param object  its map object, or field::kNoObject
/// @param source  why it starts (a spotter's: its group stops spotting when it ends, with "spotters_stop")
void start_field_script(uint16_t script, uint8_t object, field::Source source);

/// The field script ended (D-36 §3.2 F3): the profile's end hook, then the spotters' sight. The runner's own frame
/// calls it; a game whose frame is its own does once it stopped the script.
void end_field_script();

/// The spotter whose script runs (D-36 §3.2 F3).
/// @return its local ID, or field::kNoObject
uint8_t field_script_spotter();

/// The main script context (D-36 §3.2 F3: the field's scripts run in it).
/// @return it
script::Context& main_context();

/// One frame of the warp under way (D-36 §3.2 F2), for a game that runs its own frame instead of update(): its
/// phases, hooks and fades as the field profile says. Nothing when no warp runs (transitioning() is false).
void step_warp();

/// Starts a script in the main context, as a field request does (F2: a party menu's field action, the game's
/// own menus): the field locks until it ends.
/// @param script  ScriptId
/// @param self    its object, or field::kNoObject
/// @return false when a script, a transition or a field request is under way (nothing starts)
bool run_script(uint16_t script, uint8_t self);

/// Whether run_script() would start a script now (C9: a caller that writes the script's inputs first, such as the
/// step effects' egg_member, checks this so it never overwrites them while another script still reads them).
/// @return false while a script, a transition or a field request is under way
bool can_run_script();

/// The shown map's darkness level (F2: the map's `darkness`, changed by a script's `darkness N;`).
/// @return 0 (lit) to map::kMaxDarkness
uint8_t darkness();

/// Whether the main field script runs.
/// @return true while it does
bool script_running();

/// Whether a warp transition (or preview) runs.
/// @return true while it does
bool transitioning();

/// Whether a location preview plays.
/// @return true while one does
bool previewing();

/// What the last field request was, for HUDs and tests.
/// @return its source (field::Source::NUM_SOURCES before any)
field::Source last_source();

/// Seconds left on the countdown timer.
/// @return seconds (0 when stopped)
int32_t timer_seconds();

/// Whether the location banner shows (sliding or held).
/// @return true while it does
bool banner_shown();

/// Ends any banner, transition, effect, timer and script (a scene change).
void reset();

} // namespace capsule::overworld
