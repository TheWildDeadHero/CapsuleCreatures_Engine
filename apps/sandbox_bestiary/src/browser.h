/// @file
/// The bestiary sandbox's browser (D-45; simple shapes): what the sandbox shows and how its controls change it, with
/// no HAL, so the sandbox app (sandbox_bestiary.cpp, every target) and its headless smoke test
/// (tests/bestiary_sandbox_smoke.cpp) run the same code over the sandbox's bestiary (data/bestiary.json).
///
/// The browser holds a dex and a cursor in it: the cursor's entry is the one shown (its parameters, its habitat on
/// the area grid). Bumping changes the entry's save parameter (met); saving and loading go through the engine save
/// image.
#pragma once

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
   Bump,        ///< The entry's met count + 1 (a save parameter).
   Unbump,      ///< Its met count - 1.
   Save,        ///< Writes the save image.
   Load,        ///< Reads it back.
   Reset,       ///< Every save parameter to its default (a new game).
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

} // namespace sandbox_bestiary
