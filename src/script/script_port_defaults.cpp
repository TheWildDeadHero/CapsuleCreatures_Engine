/// @file
/// The engine's defaults of the script port script ports (capsule/script/port.h): what imported event scripts need
/// beyond the engine's own statements. Every definition is weak (CAPSULE_WEAK): a game that has doors, weather,
/// fades, metatile changes, sound or marts defines its own, and keeps them.
///
/// - Message modes: ignored (every message types and is waited for as Message does).
/// - Locks: field::lock() / field::release() (every object; the field locks anyway while it runs a request).
/// - Removal: its template's hide flag is set and the object leaves the map (field::remove_object()): it stays
///   away until the flag clears, then comes back when the field next looks for objects.
/// - Visibility: field::set_object_visible(), field::show_walker() for the walker.
/// - Templates: Pos and Here move the template's cell (field::set_template_cell()); Movement names the game's own
///   numbering, which the engine does not know: nothing.
/// - Doors: the shown map's door animations (capsule/field/doors.h): Open / Close animate the door bound to the
///   cell, SetOpen / SetClosed draw it at once, door_busy() while one animates.
/// - Override sets: map::set_override_set() on the shown map, and the set's flag or variable written when it
///   persists (so it is applied again when the field enters its map).
/// - Spotter groups (C1b): the field's (field::spotters(), field::approach(), field::approaching()).
/// - Props and draw order (C2): the field's (field::place_prop() with the sprite asset, face_prop(), remove_prop(),
///   set_fixed_order()).
/// - Counter boxes (C5): src/script/script_counter.cpp (the text layer's banner).
/// - Game statistics held by the game's port (C6): nothing (only a manifest that declares such a port emits them).
/// - Weather, fades, metatiles, the respawn point, remembered warps, sound, marts and the busy state: nothing, and
///   nothing to wait for.
#include "capsule/script/port.h"

#include "capsule/core/memory.h"
#include "capsule/field/doors.h"
#include "capsule/field/field.h"
#include "capsule/map/map.h"
#include "capsule/script/script.h"
#include "capsule/stats/stats.h"

namespace capsule::script::port
{

CAPSULE_WEAK void message_mode(uint8_t flags)
{
   (void)flags;
}

} // namespace capsule::script::port

namespace capsule::script::world
{
CAPSULE_WEAK void lock(uint8_t self, bool all)
{
   (void)self;
   (void)all;
   field::lock();
}

CAPSULE_WEAK void release(uint8_t self, bool all)
{
   (void)self;
   (void)all;
   field::release();
}

CAPSULE_WEAK void remove(uint8_t obj)
{
   const map::Map* m = map::current();
   if (m != nullptr && obj < m->object_count && m->objects[obj].flag != map::kNoEventCondition)
   {
      set_flag(FlagId{m->objects[obj].flag}, true);   // it stays away until the flag clears
   }
   field::remove_object(obj);   // and comes back by the field's next look once it has
}

CAPSULE_WEAK void set_visible(uint8_t obj, bool on)
{
   if (obj == kObjectPlayer)
   {
      field::show_walker(on);
      return;
   }
   field::set_object_visible(obj, on);
}

CAPSULE_WEAK void set_template(uint8_t obj, TemplateOp kind, int32_t a, int32_t b)
{
   if (kind == TemplateOp::Pos)
   {
      field::set_template_cell(obj, a, b);
   }
   else if (kind == TemplateOp::Here)
   {
      const field::Object* o = field::object(obj);
      if (o != nullptr)
      {
         field::set_template_cell(obj, o->x, o->y);
      }
   }
}

CAPSULE_WEAK void door(DoorOp kind, int16_t x, int16_t y)
{
   switch (kind)
   {
   case DoorOp::Open:
      field::doors::open(x, y);
      break;
   case DoorOp::Close:
      field::doors::close(x, y);
      break;
   case DoorOp::SetOpen:
      field::doors::set_open(x, y);
      break;
   case DoorOp::SetClosed:
      field::doors::set_closed(x, y);
      break;
   default:
      break;   // Wait is the VM's (door_busy())
   }
}

CAPSULE_WEAK bool door_busy()
{
   return field::doors::busy();
}

CAPSULE_WEAK void override_set(uint16_t set, bool apply)
{
   if (set >= map::kWorld.override_set_count)
   {
      return;
   }
   const map::OverrideSet& s = map::kWorld.override_sets[set];
   if (s.persist == map::OverridePersist::Flag)
   {
      set_flag(static_cast<FlagId>(s.id), apply);
   }
   else if (s.persist == map::OverridePersist::Var)
   {
      set_var(static_cast<VarId>(s.id), apply ? s.value : 0);
   }
   map::set_override_set(set, apply);   // the shown map's: drawn now (another map's shows when it is entered)
}

CAPSULE_WEAK void weather(WeatherOp kind, int32_t value)
{
   (void)kind;
   (void)value;
}

CAPSULE_WEAK void fade(FadeOp kind, uint8_t speed, uint8_t flags)
{
   (void)kind;
   (void)speed;
   (void)flags;
}

CAPSULE_WEAK bool fading()
{
   return false;
}

CAPSULE_WEAK void set_metatile(int16_t x, int16_t y, int32_t tile, bool solid)
{
   (void)x;
   (void)y;
   (void)tile;
   (void)solid;
}

CAPSULE_WEAK void set_metatiles(int32_t behavior, int32_t tile, bool solid)
{
   (void)behavior;
   (void)tile;
   (void)solid;
}

CAPSULE_WEAK void flicker_metatile(const Flicker& f)
{
   // the last state: the second after an odd count of flips, the first after an even one (or none)
   constexpr int32_t kParity = 2;
   if (f.times > 0)
   {
      set_metatile(f.x, f.y, f.times % kParity != 0 ? f.second : f.first, f.solid);
   }
}

CAPSULE_WEAK void set_respawn(int32_t value)
{
   (void)value;
}

CAPSULE_WEAK int32_t respawn()
{
   return 0;
}

CAPSULE_WEAK int32_t player_id()
{
   return 0;
}

CAPSULE_WEAK void set_warp(WarpSlot slot, AssetKey map, int32_t x, int32_t y)
{
   (void)slot;
   (void)map;
   (void)x;
   (void)y;
}

CAPSULE_WEAK int32_t warp_map(WarpSlot slot)
{
   (void)slot;
   return kNoWarpMap;
}

CAPSULE_WEAK bool warp_to(WarpSlot slot, uint8_t transition)
{
   (void)slot;
   (void)transition;
   return false;
}

CAPSULE_WEAK uint8_t spotters(uint8_t* objects, uint16_t* scripts, uint8_t max)
{
   const field::SpotterGroup& group = field::spotters();
   uint8_t n = 0;
   for (uint8_t i = 0; i < group.count && n < max; ++i)
   {
      const field::Object* o = field::object(group.objects[i]);
      if (o == nullptr || o->script == field::kNoScript)
      {
         continue;   // gone since the group formed
      }
      objects[n] = group.objects[i];
      scripts[n] = o->script;
      ++n;
   }
   return n;
}

CAPSULE_WEAK bool approach(uint8_t obj)
{
   return field::approach(obj);
}

CAPSULE_WEAK bool approaching()
{
   return field::approaching();
}

CAPSULE_WEAK void place_prop(uint8_t id, AssetKey sprite, int32_t x, int32_t y, uint8_t elevation, uint8_t facing)
{
   const asset::Sprite* s = asset::sprite(sprite);
   if (s != nullptr)
   {
      field::place_prop(id, *s, static_cast<int16_t>(x), static_cast<int16_t>(y), elevation, facing);
   }
}

CAPSULE_WEAK void face_prop(uint8_t id, uint8_t facing)
{
   field::face_prop(id, facing);
}

CAPSULE_WEAK void remove_prop(uint8_t id)
{
   field::remove_prop(id);
}

CAPSULE_WEAK void set_order(uint8_t obj, bool fixed, uint8_t order)
{
   field::set_fixed_order(obj, fixed, order);
}

// G2: the engine holds the manifest's stats without a variable (capsule/stats/stats.h)
CAPSULE_WEAK void add_stat(uint8_t stat, int32_t amount)
{
   capsule::stats::add(stat, amount);
}

// N2: read as a signed 32-bit script value
CAPSULE_WEAK int32_t stat(uint8_t stat)
{
   constexpr uint32_t kMost = INT32_MAX;
   const uint32_t v = capsule::stats::get(stat);
   return static_cast<int32_t>(v < kMost ? v : kMost);
}

// C9: the engine has no visual field animations and draws its cell edits at once.
CAPSULE_WEAK void redraw_map()
{
}

CAPSULE_WEAK void animation_arg(uint8_t, int32_t)
{
}

CAPSULE_WEAK void animation_start(int32_t)
{
}

CAPSULE_WEAK bool animation_done(int32_t)
{
   return true;
}

// C12: the engine has no picture window and no game screens.
CAPSULE_WEAK void picture_show(int32_t, int32_t, int32_t)
{
}

CAPSULE_WEAK bool picture_hide()
{
   return false;
}

CAPSULE_WEAK bool picture_busy()
{
   return false;
}

CAPSULE_WEAK bool open_screen(int32_t)
{
   return false;
}

CAPSULE_WEAK bool screen_busy()
{
   return false;
}

} // namespace capsule::script::world

namespace capsule::script::audio
{

CAPSULE_WEAK void play(SoundOp kind, const int32_t* args, uint8_t argc)
{
   (void)kind;
   (void)args;
   (void)argc;
}

CAPSULE_WEAK bool playing(SoundWait kind)
{
   (void)kind;
   return false;
}

} // namespace capsule::script::audio

namespace capsule::script::items
{

CAPSULE_WEAK void mart_open(uint8_t kind, const uint8_t* items, uint16_t count)
{
   (void)kind;
   (void)items;
   (void)count;
}

CAPSULE_WEAK bool mart_poll()
{
   return false;
}

} // namespace capsule::script::items

namespace capsule::script::game
{

CAPSULE_WEAK bool state_busy()
{
   return false;
}

} // namespace capsule::script::game
