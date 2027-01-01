/// @file
/// The engine's default bag statements (capsule/script/port.h namespace items, G2) over the bag given to attach(). N1:
/// give(), take() and count() are weak (CAPSULE_WEAK): a game with its own bag rules (pockets, stack limits) defines
/// them and keeps the default menus; so are C7's room() and pocket(), C30's in_pc() and D-36 §3.3 N1's pc_pocket().
/// Apart from the menus (src/script/script_items.cpp), so a game with its own does not link their state.
#include "capsule/core/memory.h"
#include "capsule/inventory/bag.h"
#include "capsule/inventory/data.h"
#include "capsule/script/port.h"

namespace capsule::script::items
{
namespace
{

CAPSULE_EWRAM_BSS inventory::Bag* g_bag;   ///< attach()'s bag.

} // namespace

void attach(inventory::Bag* bag)
{
   g_bag = bag;
}

inventory::Bag* bag()
{
   return g_bag;
}

CAPSULE_WEAK bool give(uint16_t item, int32_t n)
{
   return g_bag != nullptr && n > 0 && inventory::add(*g_bag, item, static_cast<uint32_t>(n));
}

CAPSULE_WEAK bool take(uint16_t item, int32_t n)
{
   return g_bag != nullptr && n > 0 && inventory::remove(*g_bag, item, static_cast<uint32_t>(n));
}

CAPSULE_WEAK int32_t count(uint16_t item)
{
   return g_bag != nullptr ? static_cast<int32_t>(inventory::count(*g_bag, item)) : 0;
}

CAPSULE_WEAK bool room(uint16_t item, int32_t n)
{
   return g_bag != nullptr && n >= 0 && inventory::room_for(*g_bag, item) >= static_cast<uint32_t>(n);
}

CAPSULE_WEAK int32_t pocket(uint16_t item)
{
   const inventory::ItemInfo* i = inventory::info(item);
   return i != nullptr ? i->pocket : inventory::kNoPocket;
}

CAPSULE_WEAK uint8_t pc_pocket()
{
   return inventory::kNoPocket;   // no PC storage
}

CAPSULE_WEAK bool in_pc(uint16_t item, int32_t n)
{
   const uint8_t pocket = pc_pocket();
   if (g_bag == nullptr || n < 0 || pocket >= inventory::kInventory.pocket_count)
   {
      return false;
   }
   int filled = 0;
   const inventory::BagSlot* slots = inventory::pocket_slots(*g_bag, pocket, filled);
   for (int i = 0; i < filled; ++i)
   {
      if (slots[i].item == item && slots[i].count >= n)
      {
         return true;
      }
   }
   return false;
}

} // namespace capsule::script::items
