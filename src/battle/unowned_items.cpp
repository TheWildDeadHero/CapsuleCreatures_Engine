/// @file
/// Unowned held items (capsule/battle/data/unowned_items.h): the one draw against a species' list, and the draws
/// start() makes for the unowned battlers. The table's weak default (no species lists items) is here too: without
/// a table no draw is made, so a battle's stream and its golden runs stay as they were.
#include "capsule/core/memory.h"
#include "internal.h"

namespace capsule::battle
{

CAPSULE_WEAK const UnownedItemData* unowned_item_data()
{
   return nullptr;   // no species lists unowned held items (the game's battle.cpp defines it when one does)
}

uint16_t roll_unowned_item(uint16_t species, rng::Stream& r)
{
   const UnownedItemData* w = unowned_item_data();
   if (w == nullptr || species >= detail::data().species_count)
   {
      return 0;
   }
   const uint16_t first = w->first[species];
   const uint16_t end = w->first[species + 1u];
   if (first == end)
   {
      return 0;   // the species lists no item: no draw
   }

   // One item with the whole share: held without a draw (a classic species whose two slots name one item)
   if (end - first == 1 && w->list[first].share >= w->out_of)
   {
      return w->list[first].item;
   }

   uint32_t roll = rng::below(r, w->out_of);
   if (detail::has_flag(w->flags, UNOWNED_EMPTY_FIRST))
   {
      // The share of no item lies before the items' shares: [0, empty) holds nothing
      uint32_t taken = 0;
      for (uint16_t k = first; k < end; ++k)
      {
         taken += w->list[k].share;
      }
      const uint32_t empty = w->out_of - taken;
      if (roll < empty)
      {
         return 0;
      }
      roll -= empty;
   }

   // The items' shares in the manifest's order: the draw falls into one, or past them all (no item)
   uint32_t below = 0;
   for (uint16_t k = first; k < end; ++k)
   {
      below += w->list[k].share;
      if (roll < below)
      {
         return w->list[k].item;
      }
   }
   return 0;
}

} // namespace capsule::battle

namespace capsule::battle::detail
{

void roll_unowned_items(State& s)
{
   if (unowned_item_data() == nullptr || has_flag(s.flags, SETUP_NO_UNOWNED_ITEMS))
   {
      return;
   }
   // Battlers in their State::battlers order (parties in setup order, members in party order): one draw each
   for (uint8_t i = 0; i < s.battler_count; ++i)
   {
      Battler& b = s.battlers[i];
      if (!has_flag(s.parties[b.party].flags, PARTY_UNOWNED) || b.item != 0)
      {
         continue;   // an owned creature, or one that already holds an item (a scripted encounter's)
      }
      b.item = roll_unowned_item(b.species, s.rng);
   }
}

} // namespace capsule::battle::detail
