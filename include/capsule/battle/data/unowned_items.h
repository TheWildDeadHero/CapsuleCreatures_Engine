/// @file
/// Unowned held items: the items a creature met without an owner holds (species `unowned_items`, structure
/// `unowned_item_roll`; tools/battlec/unowned_items.py, docs/BATTLE.md "Unowned held items").
///
/// A species lists up to kMaxUnownedItems items, each with its share of one draw. When a battle starts
/// (battle::start()), every battler of an unowned party (PARTY_UNOWNED) that holds no item makes one draw against its
/// species' list with the battle's stream: the draw, 0 to UnownedItemData::out_of - 1, falls into an item's share (the
/// items in order, each [its first value, the next one's)) or into the share of no item, which lies after the items'
/// shares, or before them with UNOWNED_EMPTY_FIRST. The item becomes the battler's held item (Battler::item), which the
/// item-taking and -giving effects then read and change, and which a recruited creature keeps (Role::HeldItem). A
/// species whose one item has the whole share holds it without a draw; a species without a list draws nothing. Setup
/// flag SETUP_NO_UNOWNED_ITEMS skips the draws of one battle.
///
/// The table is generated only when a species lists items (unowned_item_data(), a strong definition in the game's
/// battle.cpp); without any the engine's weak default answers nullptr, so a game without unowned held items has no
/// table and a battle draws nothing (golden runs keep their draws).
///
/// Part of the battle data (capsule/battle/data.h, which includes every part).
#pragma once

#include "capsule/battle/data/common.h"
#include "capsule/core/pod.h"

#include <cstdint>

namespace capsule::battle
{

/// Most unowned held items per species (tools/battlec/unowned_items.py MAX_UNOWNED_ITEMS).
inline constexpr int kMaxUnownedItems = 4;

/// UnownedItemData::flags bits (P-9 bit positions).
enum UnownedItemFlag : uint8_t
{
   UNOWNED_EMPTY_FIRST,   ///< The share of no item comes first in the draw (unowned_item_roll "empty": "first").
   NUM_UNOWNED_ITEM_FLAGS ///< Number of flags.
};

/// One unowned held item of a species (ROM).
struct UnownedItem
{
   uint16_t item;    ///< The item (an item id, 1 and up).
   uint16_t share;   ///< Its share of the draw (1 to UnownedItemData::out_of).
};
CAPSULE_POD(UnownedItem, 4);

/// The species' unowned held items (ROM; generated only when a species lists any).
struct UnownedItemData
{
   const uint16_t* first;    ///< species_count + 1 offsets: species k's items are list[first[k]] to
                             ///< list[first[k + 1] - 1], in the manifest's order.
   const UnownedItem* list;     ///< Every species' items, species by species.
   uint16_t out_of;          ///< The draw's outcomes (structure unowned_item_roll "out_of"; by default the least common
                             ///< multiple of the chances' denominators).
   uint8_t flags;            ///< UnownedItemFlag bits.
   uint8_t reserved;         ///< Padding; 0.
};

/// The build's unowned held items (link time: the game's generated battle.cpp defines it when a species lists any; the
/// engine's weak default, src/battle/unowned_items.cpp, answers nullptr).
/// @return the table, or nullptr: no species has unowned held items
const UnownedItemData* unowned_item_data();

} // namespace capsule::battle
