/// @file
/// The contact script port of a program without contact lists (capsule/script/contact_port.h): every statement answers
/// 0 at once. Its definitions are weak (CAPSULE_WEAK): a game that defines its own port keeps it (capsule_game() links
/// this file for every game whose structure has no `calls`).
#include "capsule/script/contact_port.h"

#include "capsule/core/memory.h"

namespace capsule::script::contact
{

CAPSULE_WEAK void pick_open(uint8_t list)
{
   (void)list;
}

CAPSULE_WEAK int16_t poll()
{
   return 0;
}

CAPSULE_WEAK int32_t query(ContactOp kind, uint8_t index, int32_t arg, int32_t more)
{
   (void)kind;
   (void)index;
   (void)arg;
   (void)more;
   return 0;
}

CAPSULE_WEAK int32_t call(uint8_t method, int32_t contact, int32_t money, int32_t& paid)
{
   (void)method;
   (void)contact;
   (void)money;
   paid = 0;
   return 0;
}

} // namespace capsule::script::contact
