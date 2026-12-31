/// @file
/// The bestiary sandbox's browser (D-45; simple shapes): what the sandbox shows and how its controls change it, with
/// no HAL, so the sandbox app (sandbox_bestiary.cpp, every target) and its headless smoke test
/// (tests/bestiary_sandbox_smoke.cpp) run the same code over the sandbox's bestiary (data/bestiary.json).
///
/// The browser holds a dex and a cursor in it: the cursor's entry is the one shown (its parameters, its habitat on
/// the area grid). Saving and loading go through the engine save image. D-51: the entry's seen and caught marks (the
/// dex's sets) decide what it shows (the bestiary's reveal rules), and each lit area carries the entry's spawn-rarity
/// tier there. D-52: sightings and defeats are research events (capsule::bestiary::raise_event(), as the battle
/// raises them): they raise the entry's counters (met, defeated), whose steps give research points and a level.
#pragma once

#include "capsule/bestiary/bestiary.h"
#include "capsule/save/save.h"

#include <cstdint>

namespace sandbox_bestiary
{

/// What a control does.
enum class Action : uint8_t
{
   Up,          ///< The previous number of the dex.
   Down,        ///< The next number.
   PrevDex,     ///< The previous dex (the cursor keeps its entry when the dex has it, else goes to number 1).
   NextDex,     ///< The next dex.
   Sighting,    ///< D-52: a sighting of the entry's species (its research's seen event: the met count + 1).
   Defeat,      ///< D-52: a defeat of one (the defeated event: the defeated count + 1).
   Save,        ///< Writes the save image.
   Load,        ///< Reads it back.
   Reset,       ///< Every save parameter to its default and every dex mark clear (a new game).
   Seen,        ///< D-51: toggles the entry's seen mark (capsule::dex).
   Caught,      ///< D-51: toggles its caught mark.
   NUM_ACTIONS  ///< Number of actions.
};

/// @name The area grid (each area one cell of kGridCols columns)
///@{
inline constexpr int kGridCols = 2;     ///< Columns of the grid.
inline constexpr int kGridRows = 2;     ///< Rows of the grid.
inline constexpr int kGridAreas = kGridCols * kGridRows;   ///< Areas the grid shows (the sandbox declares four).
///@}

/// The browser's state.
struct Browser
{
   uint8_t dex = 0;                                    ///< The dex shown (bestiary_ids.h BESTIARY_DEX_...).
   uint16_t number = 1;                                ///< The cursor: a number of that dex.
   capsule::save::Status last = capsule::save::Status::Empty;   ///< The last save or load.
   capsule::save::Notes notes = {};                    ///< What the last load migrated.
   uint32_t changes = 0;                               ///< Counts every change (the app redraws on one).
};

/// The cursor's entry.
/// @param b  the browser
/// @return its entry (capsule::bestiary::kNoEntry without a bestiary)
uint16_t entry(const Browser& b);

/// Starts on the first number of the first dex, every save parameter at its default.
/// @param b  the browser
void start(Browser& b);

/// Applies a control.
/// @param b  the browser
/// @param a  what it does
void act(Browser& b, Action a);

/// Whether the shown entry's habitat lists an area (a lit cell of the grid).
/// @param b     the browser
/// @param area  the area
/// @return true when it does
bool lit(const Browser& b, uint16_t area);

/// Whether the shown entry lives under a level of the world's worlds tree (its habitat rolled up by level: an area
/// in a subregion counts for its region and world; data/world.json: the valley's lowlands and highlands).
/// @param b      the browser
/// @param level  the kind of level
/// @param index  its index (world_ids.h)
/// @return true when an area of its habitat sits under it
bool lives_in(const Browser& b, capsule::bestiary::Level level, uint8_t index);

/// D-51: the shown entry's spawn-rarity tier in an area (its most common over the methods there).
/// @param b     the browser
/// @param area  the area
/// @return the tier (bestiary_ids.h BESTIARY_TIER_HABITAT_...), or capsule::bestiary::kNoTier (not there, added)
uint8_t tier(const Browser& b, uint16_t area);

/// D-51: whether the shown entry shows a parameter or function (the reveal rules over its marks and met count).
/// @param b        the browser
/// @param subject  bestiary_ids.h BESTIARY_PARAM_... or BESTIARY_FUNCTION_...
/// @return true when it does
bool shown(const Browser& b, uint8_t subject);

/// D-52: the shown entry's research points.
/// @param b  the browser
/// @return the points
uint32_t research_points(const Browser& b);

/// D-52: the shown entry's research level.
/// @param b  the browser
/// @return the level (0: none reached)
uint8_t research_level(const Browser& b);

} // namespace sandbox_bestiary
