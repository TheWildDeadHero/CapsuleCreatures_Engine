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

}   // namespace capsule::overworld
