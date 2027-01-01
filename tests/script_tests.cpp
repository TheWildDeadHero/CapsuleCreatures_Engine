/// @file
/// Tests for the script VM, flags, variables and map triggers (B-1, B-2)
/// against tests/data/scripts (compiled by tools/script_compiler.py), with a
/// recording port and test natives.
#include "capsule/asset/asset.h"
#include "capsule/core/clock.h"
#include "capsule/core/random.h"
#include "capsule/script/battle_port.h"
#include "capsule/script/combine_port.h"
#include "capsule/script/contact_port.h"
#include "capsule/script/nursery_port.h"
#include "capsule/script/field_actions.h"
#include "capsule/script/field_effects.h"
#include "capsule/script/growth_port.h"
#include "capsule/script/menu.h"
#include "capsule/script/port.h"
#include "capsule/script/script.h"
#include "capsule/stats/stats.h"

#include "test_script_ids.h"

#include "../src/script/script_dispatch.h"

#include <cstdio>
#include <string>
#include <cstdlib>
#include <cstring>

namespace capsule::hal::system
{
/// Test build: report and abort.
/// @param expr  failed condition
/// @param file  file
/// @param line  line
[[noreturn]] void assert_failed(const char* expr, const char* file, int line)
{
   std::printf("ASSERT %s:%d: %s\n", file, line, expr);
   std::abort();
}
} // namespace capsule::hal::system

namespace
{

using namespace capsule;
using namespace script_ids;

/// What the test port saw and will answer.
struct Port
{
   char last[64];          ///< Last message, as ASCII.
   int messages;           ///< Messages shown.
   int typing;             ///< Frames the current message keeps typing.
   int buttons;            ///< Button presses queued.
   bool box;               ///< Box open.
   int8_t yesno;           ///< Answer to give.
   int16_t choice;         ///< Answer to give.
   uint8_t choice_count;   ///< Options of the last menu.
   uint8_t choice_cancel;  ///< Cancel of the last menu.
   char option0[16];       ///< First option of the last menu.
   int slow_calls;         ///< Calls of the slow native.
   int ticks;              ///< port::tick() calls.
   script::port::MenuRequest menu;   ///< C3: the last positioned menu (its texts not kept).
   char menu_option1[16];  ///< C3: its second option.
   int menus;              ///< C3: menu_open() calls.
   int16_t menu_answer;    ///< C3: menu_poll()'s next answer (given once; kMenuWaiting: none).
   int16_t menu_at_once;   ///< C3: menu_open()'s answer.
};
Port g_port{};   ///< The test port.

} // namespace

namespace capsule::script::port
{

/// Records the message.
/// @param codes  text
void message(const text::Code* codes)
{
   int n = 0;
   while (codes[n] != text::kCodeEnd && n < 63)
   {
      g_port.last[n] = static_cast<char>(codes[n]);
      ++n;
   }
   g_port.last[n] = '\0';
   ++g_port.messages;
   g_port.typing = 2;
   g_port.box = true;
}
/// Types for two frames.
/// @return true while typing
bool message_busy()
{
   return g_port.typing > 0;
}
/// Closes.
void close_message()
{
   g_port.box = false;
}
/// One queued press.
/// @return true when one was queued
bool button()
{
   if (g_port.buttons == 0)
   {
      return false;
   }
   --g_port.buttons;
   return true;
}
/// Opens (nothing to draw).
void yesno_open()
{
}
/// The queued answer.
/// @return it
int8_t yesno_poll()
{
   return g_port.yesno;
}
/// Records the menu.
/// @param options  options
/// @param count    count
/// @param cancel   cancel index
void choice_open(const text::Code* const* options, uint8_t count, uint8_t cancel)
{
   g_port.choice_count = count;
   g_port.choice_cancel = cancel;
   int n = 0;
   while (options[0][n] != text::kCodeEnd && n < 15)
   {
      g_port.option0[n] = static_cast<char>(options[0][n]);
      ++n;
   }
   g_port.option0[n] = '\0';
}
/// C3: records a positioned menu.
/// @param r  the request
/// @return the queued at-once answer
int16_t menu_open(const MenuRequest& r)
{
   g_port.menu = r;
   g_port.menu.items = nullptr;
   ++g_port.menus;
   int n = 0;
   while (r.count > 1 && r.items[1][n] != text::kCodeEnd && n < 15)
   {
      g_port.menu_option1[n] = static_cast<char>(r.items[1][n]);
      ++n;
   }
   g_port.menu_option1[n] = '\0';
   return g_port.menu_at_once;
}
constexpr int8_t kStubSavePolls = 3;   ///< C25: the save dialog's frames after its first.
int8_t g_save_at_once = kSaveWaiting;   ///< C25: save_open()'s answer.
int g_save_polls = 0;                   ///< C25: save_poll() calls.
/// C25: opens the stub save dialog.
/// @return g_save_at_once
int8_t save_open()
{
   g_save_polls = 0;
   return g_save_at_once;
}
/// C25: saved after kStubSavePolls frames.
/// @return kSaveWaiting, then 1
int8_t save_poll()
{
   return ++g_save_polls < kStubSavePolls ? kSaveWaiting : int8_t{1};
}
/// C3: the queued answer, once.
/// @return it
int16_t menu_poll()
{
   const int16_t a = g_port.menu_answer;
   g_port.menu_answer = kMenuWaiting;
   return a;
}
/// The queued answer.
/// @return it
int16_t choice_poll()
{
   return g_port.choice;
}
/// Advances typing; counts frames.
void tick()
{
   ++g_port.ticks;
   if (g_port.typing > 0)
   {
      --g_port.typing;
   }
}

/// Message modes (ignored).
/// @param flags  the kMessage... bits
void message_mode(uint8_t flags)
{
   (void)flags;
}

/// Box position (ignored).
/// @param pos  position
void message_position(uint8_t pos)
{
   (void)pos;
}
/// Number entry: answers 42.
/// @param digits  digits
void number_open(uint8_t digits)
{
   (void)digits;
}
/// The number answer.
/// @return 42
int32_t number_poll()
{
   return 42;
}
/// Key input: A.
/// @return 1
int8_t key_poll()
{
   return 1;
}

} // namespace capsule::script::port

namespace
{

/// The test world's call log (C29: the port statements' log outgrew 256 bytes).
constexpr size_t kWorldLogBytes = 512;

/// What the test world saw.
struct World
{
   char log[kWorldLogBytes];   ///< Calls, as text.
   int walking;       ///< Frames the current walk keeps going.
   bool missing;      ///< Object 9 does not exist.
   bool blocked;      ///< path_clear() says a step is blocked.
   uint32_t self;     ///< Self switches (bit obj * 4 + letter).
   int group;         ///< C1b: spotters in the group world::spotters() reports (kGroup's first ones).
   int approach;      ///< C1b: frames the current walk-up keeps going.
};
World g_world{};   ///< The test world.

/// Appends to the log.
/// @param text  what happened
void log(const char* text)
{
   std::strncat(g_world.log, text, sizeof g_world.log - std::strlen(g_world.log) - 1);
}

/// An object as text ("P" for the player).
/// @param obj  local ID or kObjectPlayer
/// @return text
const char* obj_name(uint8_t obj)
{
   static char buf[8];
   if (obj == capsule::script::kObjectPlayer)
   {
      return "P";
   }
   std::snprintf(buf, sizeof buf, "%u", obj);
   return buf;
}

} // namespace

namespace capsule::script::world
{

/// Records a walk of three frames; object 9 is missing.
/// @param obj    object
/// @param dir    direction
/// @param steps  cells
/// @return false for object 9
bool move(uint8_t obj, uint8_t dir, uint16_t steps)
{
   char b[32];
   std::snprintf(b, sizeof b, "move %s %u %u;", obj_name(obj), dir, steps);
   log(b);
   if (obj == 9)
   {
      return false;
   }
   g_world.walking = 3;
   return true;
}
/// Records the check of a walk.
/// @param obj    object
/// @param dir    direction
/// @param steps  cells
/// @return false when the world is blocked
bool path_clear(uint8_t obj, uint8_t dir, uint16_t steps)
{
   char b[32];
   std::snprintf(b, sizeof b, "clear %s %u %u;", obj_name(obj), dir, steps);
   log(b);
   return !g_world.blocked;
}
/// Counts down the walk.
/// @param obj  object
/// @return true while walking
bool moving(uint8_t obj)
{
   (void)obj;
   return g_world.walking-- > 0;
}
/// Records a turn.
/// @param obj  object
/// @param dir  direction
void face(uint8_t obj, uint8_t dir)
{
   char b[32];
   std::snprintf(b, sizeof b, "face %s %u;", obj_name(obj), dir);
   log(b);
}
/// Records a turn towards another.
/// @param obj    object
/// @param other  the other
void face_toward(uint8_t obj, uint8_t other)
{
   char b[32];
   std::snprintf(b, sizeof b, "toward %s ", obj_name(obj));
   log(b);
   std::snprintf(b, sizeof b, "%s;", obj_name(other));
   log(b);
}
/// Records showing or hiding.
/// @param obj  object
/// @param on   shown
void show(uint8_t obj, bool on)
{
   char b[32];
   std::snprintf(b, sizeof b, "%s %s;", on ? "show" : "hide", obj_name(obj));
   log(b);
}

/// Records a route (its length).
/// @param obj          object
/// @param code         route
/// @param len          bytes
/// @param from_script  from a script
/// @return true
bool route(uint8_t obj, const uint8_t* code, uint16_t len, bool from_script)
{
   char b[40];
   std::snprintf(b, sizeof b, "route %s %u %u;", obj_name(obj), len, code[0]);
   log(b);
   (void)from_script;
   g_world.walking = 2;
   return true;
}
/// Counts down the walk.
/// @return true while walking
bool routes_busy()
{
   return g_world.walking-- > 0;
}
/// Self switches: bit per object and letter.
/// @param obj     object
/// @param letter  letter
/// @return its state
bool self_switch(uint8_t obj, uint8_t letter)
{
   return ((g_world.self >> (obj * 4 + letter)) & 1) != 0;
}
/// Sets a self switch.
/// @param obj     object
/// @param letter  letter
/// @param on      set
void set_self_switch(uint8_t obj, uint8_t letter, bool on)
{
   const uint32_t bit = 1u << (obj * 4 + letter);
   g_world.self = on ? (g_world.self | bit) : (g_world.self & ~bit);
}

/// C19: the text the stub's text_buffer() answers ("Built").
constexpr text::Code kStubBuffer[] = {'B', 'u', 'i', 'l', 't', text::kCodeEnd};
constexpr int kStubBufferCodes = 5;         ///< C19: its codes before kCodeEnd.
constexpr int32_t kStubBufferIndex = 4;     ///< C19: the buffer the test script names.
int32_t g_buffer_asked = -1;                ///< C19: text_buffer()'s last index.

} // namespace capsule::script::world

namespace capsule::script::dex
{

/// C21: the stub's records: seen 40 regional / 90 all, caught 30 / 70, species 25 caught, complete 1 regional,
/// national mode once enabled.
constexpr int32_t kRegionalSeen = 40;   ///< The regional list's seen.
constexpr int32_t kAllCaught = 70;      ///< Every species' caught.
constexpr int32_t kStubCaughtSpecies = 25;   ///< The one species caught.
bool g_national = false;                ///< enable_national() ran.

/// @param caught  caught, else seen
/// @param regional  the regional list
/// @return the stub's count
int32_t count(bool caught, bool regional)
{
   constexpr int32_t kRegionalCaught = 30;
   constexpr int32_t kAllSeen = 90;
   if (caught)
   {
      return regional ? kRegionalCaught : kAllCaught;
   }
   return regional ? kRegionalSeen : kAllSeen;
}

/// @param caught  caught, else seen
/// @param id  the species
/// @return 1 for kStubCaughtSpecies caught
int32_t species(bool caught, int32_t id)
{
   return caught && id == kStubCaughtSpecies ? 1 : 0;
}

/// @param regional  the regional rule
/// @return 1 regional
int32_t complete(bool regional)
{
   return regional ? 1 : 0;
}

/// @return 1 once enabled
int32_t national()
{
   return g_national ? 1 : 0;
}

/// Turns the stub's national mode on.
void enable_national()
{
   g_national = true;
}

/// D-45: the stub's bestiary answers.
constexpr int32_t kParamScale = 10;   ///< param() answers entry * 10 + id.
constexpr int32_t kAreaEntry = 2;     ///< in_area() answers 1 for this entry ...
constexpr int32_t kAreaArea = 1;      ///< ... in this area.

/// @param entry  the entry
/// @param id     the parameter
/// @return entry * kParamScale + id
int32_t param(int32_t entry, int32_t id)
{
   return entry * kParamScale + id;
}

/// @param entry  the entry
/// @param area   the area
/// @return 1 for kAreaEntry in kAreaArea
int32_t in_area(int32_t entry, int32_t area)
{
   return entry == kAreaEntry && area == kAreaArea ? 1 : 0;
}

/// in_level()'s stub answer: entry * kLevelEntryScale + level * kLevelKindScale + index.
constexpr int32_t kLevelEntryScale = 16;
constexpr int32_t kLevelKindScale = 4;

/// @param entry  the entry
/// @param level  the kind of level
/// @param index  the level's index
/// @return entry * kLevelEntryScale + level * kLevelKindScale + index
int32_t in_level(int32_t entry, int32_t level, int32_t index)
{
   return entry * kLevelEntryScale + level * kLevelKindScale + index;
}

/// @param dex    the dex
/// @param entry  the entry
/// @return dex + entry
int32_t number(int32_t dex, int32_t entry)
{
   return dex + entry;
}

/// D-51: the stub's tier.
/// @param entry   the entry
/// @param area    the area
/// @param method  the method
/// @return entry * 100 + area * 10 + method
int32_t tier(int32_t entry, int32_t area, int32_t method)
{
   return (entry * kParamScale + area) * kParamScale + method;
}

/// D-51: the stub's reveal.
/// @param entry    the entry
/// @param subject  the parameter or function
/// @return entry + subject
int32_t shown(int32_t entry, int32_t subject)
{
   return entry + subject;
}

/// The stub's held item.
/// @param entry  the entry
/// @param k      the item's index
/// @return none (the stub's bestiary lists no held items)
int32_t held_item(int32_t entry, int32_t k)
{
   (void)entry;
   (void)k;
   return 0;
}

/// The stub's held item chance.
/// @param entry  the entry
/// @param k      the item's index
/// @return 0
int32_t held_chance(int32_t entry, int32_t k)
{
   (void)entry;
   (void)k;
   return 0;
}

/// D-52: the stub's raise: what the last raise without a result asked.
int32_t g_raised = 0;
constexpr int32_t kAmountScale = 100;   ///< raise() answers entry * 10 + id + amount * 100.

/// D-52: the stub's raise.
/// @param entry   the entry
/// @param id      the parameter
/// @param amount  the amount
/// @return entry * kParamScale + id + amount * kAmountScale (kept in g_raised too)
int32_t raise(int32_t entry, int32_t id, int32_t amount)
{
   g_raised = entry * kParamScale + id + amount * kAmountScale;
   return g_raised;
}

/// D-52: the stub's research points.
/// @param entry  the entry
/// @return entry * kParamScale
int32_t research_points(int32_t entry)
{
   return entry * kParamScale;
}

/// D-52: the stub's research level.
/// @param entry  the entry
/// @return entry + 1
int32_t research_level(int32_t entry)
{
   return entry + 1;
}

} // namespace capsule::script::dex

namespace capsule::script::world
{

/// C19: the game's text buffers (one: kStubBuffer).
/// @param index  the buffer
/// @return its codes
const text::Code* text_buffer(int32_t index)
{
   g_buffer_asked = index;
   return kStubBuffer;
}

constexpr int32_t kStubRespawn = 15;   ///< C18: the respawn the stub's query answers.
constexpr int32_t kStubWarpMap = 6;    ///< C26: the dynamic warp's map the stub's query answers.
constexpr int32_t kStubVehicle = 2;    ///< C18: the vehicle class the stub's query answers.
constexpr int32_t kStubPlayerId = 987;   ///< C30: the player id the stub's query answers (within var(v16)'s range).

/// Queries: x = 10 + obj, y = 20 + obj, facing 3, map 7, steps 99, C18: respawn 15, vehicle 2, timer 5.
/// @param q    query
/// @param obj  object
/// @return the value
int32_t query(Query q, uint8_t obj)
{
   switch (q)
   {
   case Query::PosX:
      return obj == kObjectPlayer ? 1 : 10 + obj;
   case Query::PosY:
      return obj == kObjectPlayer ? 2 : 20 + obj;
   case Query::Facing:
      return 3;
   case Query::MapIndex:
      return 7;
   case Query::Steps:
      return 99;
   case Query::Respawn:
      return kStubRespawn;
   case Query::DynamicWarpMap:
      return kStubWarpMap;
   case Query::Vehicle:
      return kStubVehicle;
   case Query::PlayerId:
      return kStubPlayerId;
   default:
      return 5;
   }
}
/// Records a warp; it takes two frames.
/// @param map         key
/// @param x           column
/// @param y           row
/// @param facing      facing
/// @param transition  transition
void warp(AssetKey map, int16_t x, int16_t y, uint8_t facing, uint8_t transition)
{
   char b[64];
   std::snprintf(b, sizeof b, "warp %08X %d %d %u %u;", static_cast<unsigned>(map), x, y, facing, transition);
   log(b);
   g_world.walking = 2;
}
/// Counts down the warp.
/// @return true while it runs
bool warping()
{
   return g_world.walking-- > 0;
}
/// Records a place.
/// @param obj     object
/// @param x       column
/// @param y       row
/// @param facing  facing
void place(uint8_t obj, int16_t x, int16_t y, uint8_t facing)
{
   char b[40];
   std::snprintf(b, sizeof b, "place %s %d %d %u;", obj_name(obj), x, y, facing);
   log(b);
}
/// Records a scroll.
/// @param dir    direction
/// @param cells  cells
/// @param speed  speed
void scroll(uint8_t dir, int16_t cells, uint8_t speed)
{
   char b[40];
   std::snprintf(b, sizeof b, "scroll %u %d %u;", dir, cells, speed);
   log(b);
}
/// Never scrolling.
/// @return false
bool scrolling()
{
   return false;
}
/// Records a tint.
/// @param color     color
/// @param strength  strength
/// @param frames    frames
void tint(hal::video::Color color, uint8_t strength, uint16_t frames)
{
   char b[40];
   std::snprintf(b, sizeof b, "tint %04X %u %u;", color, strength, frames);
   log(b);
}
/// Records a flash.
/// @param color   color
/// @param frames  frames
void flash(hal::video::Color color, uint16_t frames)
{
   char b[40];
   std::snprintf(b, sizeof b, "flash %04X %u;", color, frames);
   log(b);
}
/// Records a shake.
/// @param power   power
/// @param frames  frames
void shake(uint8_t power, uint16_t frames)
{
   char b[40];
   std::snprintf(b, sizeof b, "shake %u %u;", power, frames);
   log(b);
}
/// Records the timer.
/// @param seconds  seconds
void timer_start(int32_t seconds)
{
   char b[40];
   std::snprintf(b, sizeof b, "timer %d;", static_cast<int>(seconds));
   log(b);
}
/// Records the timer stop.
void timer_stop()
{
   log("timer stop;");
}
/// Records encounters on / off.
/// @param on  on
void encounters(bool on)
{
   log(on ? "enc on;" : "enc off;");
}
/// Records a vehicle class change.
/// @param vehicle  the class
void set_vehicle(uint8_t vehicle)
{
   char b[24];
   std::snprintf(b, sizeof b, "vehicle %u;", static_cast<unsigned>(vehicle));
   log(b);
}
/// Records a darkness level.
/// @param level  the level
void set_darkness(uint8_t level)
{
   char b[24];
   std::snprintf(b, sizeof b, "darkness %u;", static_cast<unsigned>(level));
   log(b);
}
/// C9: frames an animation runs in the stub (animation_done() turns true after this many polls).
constexpr int kStubAnimationPolls = 2;
int g_animation_polls = 0;   ///< C9: animation_done() calls since the start.

/// C9: records a redraw.
void redraw_map()
{
   log("redraw;");
}

/// C9: records a layout.
/// @param n  the map
void set_layout(int32_t n)
{
   char b[24];
   std::snprintf(b, sizeof b, "layout %d;", static_cast<int>(n));
   log(b);
}

/// C9: records an animation argument.
/// @param index  the argument
/// @param value  its value
void animation_arg(uint8_t index, int32_t value)
{
   char b[24];
   std::snprintf(b, sizeof b, "arg %u %d;", static_cast<unsigned>(index), static_cast<int>(value));
   log(b);
}

/// C9: records an animation's start.
/// @param id  the animation
void animation_start(int32_t id)
{
   char b[24];
   std::snprintf(b, sizeof b, "anim %d;", static_cast<int>(id));
   log(b);
   g_animation_polls = 0;
}

/// C9: the animation ends after kStubAnimationPolls polls.
/// @param id  the animation
/// @return true when it has
bool animation_done(int32_t id)
{
   (void)id;
   return ++g_animation_polls > kStubAnimationPolls;
}

/// C9: records the camera's detach.
void camera_detach()
{
   log("detach;");
}

/// C9: records the camera's attach.
void camera_attach()
{
   log("attach;");
}

/// C9: records a shake.
/// @param vertical    pixels
/// @param horizontal  pixels
/// @param count       shakes
/// @param delay       frames between them
/// @param sound       C26: with its sound (else logged as "quiet")
void camera_shake(int32_t vertical, int32_t horizontal, int32_t count, int32_t delay, bool sound)
{
   char b[40];
   std::snprintf(b, sizeof b, "shake %d %d %d %d%s;", static_cast<int>(vertical), static_cast<int>(horizontal),
                 static_cast<int>(count), static_cast<int>(delay), sound ? "" : " quiet");
   log(b);
}

/// C9: records a darkness change (the stub's ends at once).
/// @param level  the level
void fade_darkness(uint8_t level)
{
   char b[24];
   std::snprintf(b, sizeof b, "darkfade %u;", static_cast<unsigned>(level));
   log(b);
}

/// C9: the stub's changes end at once.
/// @return false
bool darkness_fading()
{
   return false;
}

/// M6a K1: the stub clock's values: kStubClockBase + the kind; a Wait of kStubWaitHours is done.
constexpr int32_t kStubClockBase = 40;
constexpr int32_t kStubWaitHours = 5;
int g_clock_resets = 0;   ///< M6a K1: clock_reset() calls.

/// M6a K1: kStubClockBase + the kind.
/// @param kind  which
/// @return it
int32_t clock_value(ClockOp kind)
{
   return kStubClockBase + static_cast<int32_t>(kind);
}

/// M6a K1: done for kStubWaitHours.
/// @param hours  the hours
/// @return whether done
bool clock_wait(int32_t hours)
{
   return hours == kStubWaitHours;
}

/// M6a K1: counts the resets.
void clock_reset()
{
   ++g_clock_resets;
}

constexpr int32_t kStubEventDays = 3;   ///< M6a K4: the stub's days passed.
int g_clock_events = 0;                 ///< M6a K4: clock_events() calls.

/// M6a K4: counts the calls; kStubEventDays.
/// @return the days passed
int32_t clock_events()
{
   ++g_clock_events;
   return kStubEventDays;
}

/// M6a K2: the stub plots' log ("kind id crop;" per call) and answers: kStubPlotBase + the kind.
constexpr std::size_t kPlotLogBytes = 96;   ///< M6a K2: the log's room.
char g_plot_log[kPlotLogBytes] = {};   ///< M6a K2: the plot calls, in order.
constexpr int32_t kStubPlotBase = 60;        ///< M6a K2: the stub's answers start here.

/// M6a K2: logs the call; kStubPlotBase + the kind.
/// @param kind  which
/// @param id    the plot
/// @param crop  the crop
/// @return the answer
int32_t plot_op(PlotOp kind, int32_t id, int32_t crop)
{
   const std::size_t at = std::strlen(g_plot_log);
   std::snprintf(g_plot_log + at, sizeof(g_plot_log) - at, "%d %d %d;", static_cast<int>(kind), static_cast<int>(id),
                 static_cast<int>(crop));
   return kStubPlotBase + static_cast<int32_t>(kind);
}

/// C12: polls a picture's close holds the script in the stub, and a screen's (screen 0 holds nothing).
constexpr int kStubPicturePolls = 2;
constexpr int kStubScreenPolls = 3;
int g_picture_polls = 0;   ///< C12: picture_busy() calls since the hide.
int g_screen_polls = 0;    ///< C12: screen_busy() calls since the open.

/// C12: records the map banner.
void show_map_banner()
{
   log("banner;");
}

/// C12: records a picture.
/// @param species  the species
/// @param x        column
/// @param y        row
void picture_show(int32_t species, int32_t x, int32_t y)
{
   char b[32];
   std::snprintf(b, sizeof b, "pic %d %d %d;", static_cast<int>(species), static_cast<int>(x), static_cast<int>(y));
   log(b);
}

/// C12: records the hide; its close holds the script.
/// @return true
bool picture_hide()
{
   log("hide;");
   g_picture_polls = 0;
   return true;
}

/// C12: the close ends after kStubPicturePolls polls.
/// @return true while it runs
bool picture_busy()
{
   return ++g_picture_polls <= kStubPicturePolls;
}

/// C12: records a screen; every screen but 0 holds the script.
/// @param screen  the screen
/// @return whether it holds the script
bool open_screen(int32_t screen)
{
   char b[24];
   std::snprintf(b, sizeof b, "screen %d;", static_cast<int>(screen));
   log(b);
   g_screen_polls = 0;
   return screen != 0;
}

/// C12: the screen closes after kStubScreenPolls polls.
/// @return true while it holds the script
bool screen_busy()
{
   return ++g_screen_polls <= kStubScreenPolls;
}

/// Records an escape: the stub warps only when the bank holds a recorded escape point.
/// @param transition  the transition
/// @return whether it warped
bool escape(uint8_t transition)
{
   AssetKey to{};
   int16_t x = 0;
   int16_t y = 0;
   uint8_t facing = 0;
   if (!actions::escape_point(to, x, y, facing))
   {
      log("escape none;");
      return false;
   }
   char b[48];
   std::snprintf(b, sizeof b, "escape %08X %d %d %u;", static_cast<unsigned>(to), x, y,
                 static_cast<unsigned>(transition));
   log(b);
   g_world.walking = 2;
   return true;
}

/// @name script port stubs: each records its call
///@{

/// Records a lock.
/// @param self  the context's object
/// @param all   every object
void lock(uint8_t self, bool all)
{
   (void)self;
   log(all ? "lockall;" : "lock;");
}
/// Records a release.
/// @param self  the context's object
/// @param all   every object
void release(uint8_t self, bool all)
{
   (void)self;
   log(all ? "releaseall;" : "release;");
}
/// Records a removal.
/// @param obj  object
void remove(uint8_t obj)
{
   char b[24];
   std::snprintf(b, sizeof b, "remove %s;", obj_name(obj));
   log(b);
}
/// Records a visibility change.
/// @param obj  object
/// @param on   shown
void set_visible(uint8_t obj, bool on)
{
   char b[24];
   std::snprintf(b, sizeof b, "visible %s %d;", obj_name(obj), on ? 1 : 0);
   log(b);
}
/// Records a template change.
/// @param obj   object
/// @param kind  kind
/// @param a     first value
/// @param b     second value
void set_template(uint8_t obj, TemplateOp kind, int32_t a, int32_t b)
{
   char t[40];
   std::snprintf(t, sizeof t, "template %s %u %d %d;", obj_name(obj), static_cast<unsigned>(kind),
                 static_cast<int>(a), static_cast<int>(b));
   log(t);
}
/// Records a door.
/// @param kind  kind
/// @param x     column
/// @param y     row
void door(DoorOp kind, int16_t x, int16_t y)
{
   char b[32];
   std::snprintf(b, sizeof b, "door %u %d %d;", static_cast<unsigned>(kind), x, y);
   log(b);
}
/// No door runs.
/// @return false
bool door_busy()
{
   return false;
}
/// Records the weather.
/// @param kind   kind
/// @param value  value
void weather(WeatherOp kind, int32_t value)
{
   char b[32];
   std::snprintf(b, sizeof b, "weather %u %d;", static_cast<unsigned>(kind), static_cast<int>(value));
   log(b);
}
/// Records a fade (it runs for two polls).
/// @param kind   kind
/// @param speed  speed
/// @param flags  flags
void fade(FadeOp kind, uint8_t speed, uint8_t flags)
{
   char b[32];
   std::snprintf(b, sizeof b, "fade %u %u %u;", static_cast<unsigned>(kind), static_cast<unsigned>(speed),
                 static_cast<unsigned>(flags));
   log(b);
   g_world.walking = 2;
}
/// The fade runs while the walk counter does.
/// @return true while it runs
bool fading()
{
   return g_world.walking-- > 0;
}
/// Records a metatile change.
/// @param x      column
/// @param y      row
/// @param tile   metatile
/// @param solid  collision
void set_metatile(int16_t x, int16_t y, int32_t tile, bool solid)
{
   char b[40];
   std::snprintf(b, sizeof b, "metatile %d %d %d %d;", x, y, static_cast<int>(tile), solid ? 1 : 0);
   log(b);
}
/// C27: records a change by behavior.
/// @param behavior  the behavior
/// @param tile      metatile
/// @param solid     collision
void set_metatiles(int32_t behavior, int32_t tile, bool solid)
{
   char b[40];
   std::snprintf(b, sizeof b, "metatiles %d %d %d;", static_cast<int>(behavior), static_cast<int>(tile), solid ? 1 : 0);
   log(b);
}
/// C27: records a flicker.
/// @param f  the flicker
void flicker_metatile(const Flicker& f)
{
   char b[64];
   std::snprintf(b, sizeof b, "flicker %d %d %d %d %d %d %d;", f.x, f.y, static_cast<int>(f.first),
                 static_cast<int>(f.second), static_cast<int>(f.times), static_cast<int>(f.frames), f.solid ? 1 : 0);
   log(b);
}
/// Records the respawn point.
/// @param value  value
void set_respawn(int32_t value)
{
   char b[24];
   std::snprintf(b, sizeof b, "respawn %d;", static_cast<int>(value));
   log(b);
}
/// Records a remembered warp.
/// @param slot  slot
/// @param map   map
/// @param x     column
/// @param y     row
void set_warp(WarpSlot slot, AssetKey map, int32_t x, int32_t y)
{
   char b[48];
   std::snprintf(b, sizeof b, "setwarp %u %08X %d %d;", static_cast<unsigned>(slot), static_cast<unsigned>(map),
                 static_cast<int>(x), static_cast<int>(y));
   log(b);
}
/// C29: records a warp to a slot; the escape slot remembers nothing (the script goes on), the others take two frames.
/// @param slot        WarpSlot
/// @param transition  transition
/// @return whether a warp started
bool warp_to(WarpSlot slot, uint8_t transition)
{
   char b[32];
   std::snprintf(b, sizeof b, "warpto %u %u;", static_cast<unsigned>(slot), static_cast<unsigned>(transition));
   log(b);
   if (slot == WarpSlot::Escape)
   {
      return false;
   }
   g_world.walking = 2;
   return true;
}
/// C1b: the test's spotter group: objects 7, 4 and 5 with scripts spotter_one, spotter_none, spotter_two.
/// @param objects  receives the local IDs
/// @param scripts  receives their scripts
/// @param max      the arrays' size
/// @return g_world.group of them
uint8_t spotters(uint8_t* objects, uint16_t* scripts, uint8_t max)
{
   constexpr uint8_t kObjects[] = {7, 4, 5};
   const uint16_t kScripts[] = {raw(SCRIPT_SPOTTER_ONE), raw(SCRIPT_SPOTTER_NONE), raw(SCRIPT_SPOTTER_TWO)};
   uint8_t n = 0;
   for (; n < g_world.group && n < max && n < sizeof kObjects; ++n)
   {
      objects[n] = kObjects[n];
      scripts[n] = kScripts[n];
   }
   return n;
}
/// C1b: records a walk-up of two frames.
/// @param obj  local ID
/// @return true
bool approach(uint8_t obj)
{
   char b[24];
   std::snprintf(b, sizeof b, "approach %u;", static_cast<unsigned>(obj));
   log(b);
   g_world.approach = 2;
   return true;
}
/// C1b: counts down the walk-up.
/// @return true while it walks
bool approaching()
{
   return g_world.approach-- > 0;
}
/// C2: records a prop placed.
/// @param id         its number
/// @param sprite     its sprite's key
/// @param x          column
/// @param y          row
/// @param elevation  level
/// @param facing     direction
void place_prop(uint8_t id, AssetKey sprite, int32_t x, int32_t y, uint8_t elevation, uint8_t facing)
{
   char b[64];
   std::snprintf(b, sizeof b, "prop %u %08X %d,%d e%u f%u;", static_cast<unsigned>(id),
                 static_cast<unsigned>(sprite), static_cast<int>(x), static_cast<int>(y),
                 static_cast<unsigned>(elevation), static_cast<unsigned>(facing));
   log(b);
}
/// C2: records a prop turned.
/// @param id      its number
/// @param facing  direction
void face_prop(uint8_t id, uint8_t facing)
{
   char b[32];
   std::snprintf(b, sizeof b, "propface %u f%u;", static_cast<unsigned>(id), static_cast<unsigned>(facing));
   log(b);
}
/// C2: records a prop removed.
/// @param id  its number
void remove_prop(uint8_t id)
{
   char b[24];
   std::snprintf(b, sizeof b, "propgone %u;", static_cast<unsigned>(id));
   log(b);
}
/// C2: records an object's draw order.
/// @param obj    the object
/// @param fixed  fixed
/// @param order  its order
void set_order(uint8_t obj, bool fixed, uint8_t order)
{
   char b[32];
   std::snprintf(b, sizeof b, "order %u %s %u;", static_cast<unsigned>(obj), fixed ? "fix" : "rule",
                 static_cast<unsigned>(order));
   log(b);
}
/// C5: records a counter box's call (its label as ASCII on show).
/// @param op     the kind
/// @param box    the box
/// @param value  its variable's value
/// @param x      cell
/// @param y      cell
/// @param label  its label, or nullptr
void counter(script::CounterOp op, uint8_t box, int32_t value, uint8_t x, uint8_t y, const text::Code* label)
{
   char name[16] = {};
   for (int i = 0; label != nullptr && label[i] != text::kCodeEnd && i < 15; ++i)
   {
      name[i] = static_cast<char>(label[i]);
   }
   char b[48];
   std::snprintf(b, sizeof b, "counter %u %u %d %u,%u %s;", static_cast<unsigned>(op), static_cast<unsigned>(box),
                 static_cast<int>(value), static_cast<unsigned>(x), static_cast<unsigned>(y), name);
   log(b);
}
/// C6: records a game statistic the port holds.
/// @param stat    the statistic
/// @param amount  what is added
void add_stat(uint8_t stat, int32_t amount)
{
   char b[32];
   std::snprintf(b, sizeof b, "stat %u %d;", static_cast<unsigned>(stat), static_cast<int>(amount));
   log(b);
}
constexpr int32_t kStubStat = 70;   ///< N2: the stub's statistics: this, and the stat's index.

/// N2: a game statistic the port holds.
/// @param stat  the statistic
/// @return kStubStat + its index
int32_t stat(uint8_t stat)
{
   return kStubStat + stat;
}
/// Records an override set's apply or clear.
/// @param set    the set
/// @param apply  applied
void override_set(uint16_t set, bool apply)
{
   char b[32];
   std::snprintf(b, sizeof b, "override %u %d;", static_cast<unsigned>(set), apply ? 1 : 0);
   log(b);
}
///@}

} // namespace capsule::script::world

namespace capsule::script::audio
{

/// Records a sound.
/// @param kind  kind
/// @param args  operands
/// @param argc  how many
void play(SoundOp kind, const int32_t* args, uint8_t argc)
{
   char b[40];
   std::snprintf(b, sizeof b, "sound %u %u %d;", static_cast<unsigned>(kind), static_cast<unsigned>(argc),
                 argc > 0 ? static_cast<int>(args[0]) : -1);
   log(b);
}
/// No sound plays.
/// @param kind  kind
/// @return false
bool playing(SoundWait kind)
{
   (void)kind;
   return false;
}

} // namespace capsule::script::audio

/// D-36 package 2 C1: the battle port's stub (records each request; a battle runs kBattlePolls frames and is won).
namespace capsule::script::battles
{

/// Frames a stub battle runs.
constexpr int kBattlePolls = 2;
/// The stub's encounter music for every party.
constexpr int32_t kStubMusic = 42;

Request g_battle_last{};   ///< The last request.
int g_battle_starts = 0;   ///< Battles started.
int g_battle_left = 0;     ///< Frames the running battle has left.

bool start(const Request& r)
{
   g_battle_last = r;
   ++g_battle_starts;
   g_battle_left = kBattlePolls;
   return true;
}

bool busy()
{
   return g_battle_left-- > 0;
}

battle::Outcome outcome()
{
   return battle::Outcome::Victory;
}

constexpr int32_t kStubOutcomeCode = 4;   ///< C10: the stub game's own number for the last outcome.
/// C10: the last prepared opponent's fields in g_prepared (C22: its flags).
enum Prepared : uint8_t
{
   kPreparedSpecies,   ///< Its species.
   kPreparedLevel,     ///< Its level.
   kPreparedItem,      ///< Its held item.
   kPreparedFlags,     ///< C22: its kPrepare... bits.
   kPreparedFields     ///< Number of fields.
};
int32_t g_prepared[kPreparedFields] = {};   ///< C10: the last prepared opponent.
constexpr int32_t kStubRollMethod = 3;      ///< C22: the one method whose roll starts an encounter.
int32_t g_rolled = -1;                      ///< C22: the last method rolled.

/// C10: the stub game's outcome number.
/// @return kStubOutcomeCode
int32_t outcome_code()
{
   return kStubOutcomeCode;
}

/// C10: records the prepared opponent.
/// @param species  species
/// @param level    level
/// @param item     held item
/// @param flags    C22: kPrepare... bits
void prepare(int32_t species, int32_t level, int32_t item, uint8_t flags)
{
   g_prepared[kPreparedSpecies] = species;
   g_prepared[kPreparedLevel] = level;
   g_prepared[kPreparedItem] = item;
   g_prepared[kPreparedFlags] = flags;
}

/// C22: records the method; only kStubRollMethod starts an encounter.
/// @param method  the method
/// @return true for kStubRollMethod
bool roll(int32_t method)
{
   g_rolled = method;
   return method == kStubRollMethod;
}

/// C10: the stub's current side's rematch is due but not registered.
/// @return true
bool rematch_due()
{
   return true;
}

/// C10: not registered.
/// @return false
bool rematch_ready()
{
   return false;
}

int32_t encounter_music(uint16_t party)
{
   (void)party;
   return kStubMusic;
}

} // namespace capsule::script::battles

namespace
{
/// One party record element the test port holds.
struct RoleCell
{
   uint8_t slot;      ///< Party slot.
   uint8_t role;      ///< Role ID.
   uint8_t element;   ///< Element.
   int32_t value;     ///< Its value.
};
constexpr int kRoleCells = 32;    ///< Elements the test party holds.
constexpr int kPartySlots = 3;    ///< Slots of the test party (the layout's party_size).
RoleCell g_roles[kRoleCells];     ///< Written elements.
int g_role_count = 0;             ///< Used cells.
int g_role_gets = 0;              ///< role_get() calls.

/// The cell of an element, made when @p make.
/// @param slot     party slot
/// @param role     role
/// @param element  element
/// @param make     add it when missing
/// @return the cell, or nullptr
RoleCell* role_cell(uint8_t slot, uint8_t role, uint8_t element, bool make)
{
   for (int i = 0; i < g_role_count; ++i)
   {
      if (g_roles[i].slot == slot && g_roles[i].role == role && g_roles[i].element == element)
      {
         return &g_roles[i];
      }
   }
   if (!make || g_role_count >= kRoleCells || slot >= kPartySlots)
   {
      return nullptr;
   }
   g_roles[g_role_count] = RoleCell{slot, role, element, 0};
   return &g_roles[g_role_count++];
}

constexpr int32_t kStubPartyCount = 3;     ///< C7: the stub party's members.
constexpr int32_t kStubHatched = 2;        ///< C7: its hatched members.
constexpr uint16_t kStubKnownMove = 33;    ///< C7: the move its second member knows.
constexpr int32_t kStubKnowerSlot = 1;     ///< C7: that member.
constexpr int32_t kStubKnowerSpecies = 25; ///< C7: its species.
char g_party_log[64] = {};                 ///< C7: the party statements called, in order.

/// C7: appends to the party log.
/// @param what  the call
void party_log(const char* what)
{
   std::strncat(g_party_log, what, sizeof g_party_log - std::strlen(g_party_log) - 1);
}
} // namespace

namespace capsule::script::party
{

/// A written element, or 0.
/// @param slot     party slot
/// @param role     role
/// @param element  element
/// @return value
int32_t role_get(uint8_t slot, uint8_t role, uint8_t element)
{
   ++g_role_gets;
   const RoleCell* c = role_cell(slot, role, element, false);
   return c != nullptr ? c->value : 0;
}

/// Records an element (slots past the party's are ignored).
/// @param slot     party slot
/// @param role     role
/// @param element  element
/// @param value    value
void role_set(uint8_t slot, uint8_t role, uint8_t element, int32_t value)
{
   if (RoleCell* c = role_cell(slot, role, element, true))
   {
      c->value = value;
   }
}

/// C7: records the heal.
void heal()
{
   party_log("heal;");
}

/// C7: records the stash.
void stash()
{
   party_log("stash;");
}

/// C7: records the restore.
void restore()
{
   party_log("restore;");
}

/// C7: the stub's counts.
/// @param hatched  eggs left out
/// @return how many
int32_t count(bool hatched)
{
   party_log(hatched ? "hatched;" : "count;");
   return hatched ? kStubHatched : kStubPartyCount;
}

/// C8: records a give; the stub's party is full, so it goes to the boxes.
/// @param species  the species
/// @param level    its level
/// @param item     its held item
/// @return kGivenBoxes
int32_t give(uint16_t species, uint8_t level, uint16_t item)
{
   char b[32];
   std::snprintf(b, sizeof b, "give %u %u %u;", static_cast<unsigned>(species), static_cast<unsigned>(level),
                 static_cast<unsigned>(item));
   party_log(b);
   return script::kGivenBoxes;
}

/// N2: what role_bits() answers: its first bit and count.
constexpr int32_t kStubBitsScale = 10;

/// N2: the bits asked for, whatever the role.
/// @param first  the first bit
/// @param count  how many
/// @return first * kStubBitsScale + count
int32_t role_bits(uint8_t, uint8_t, uint8_t, uint8_t first, uint8_t count)
{
   return first * kStubBitsScale + count;
}

/// N2: records a forgotten move.
/// @param slot       the member
/// @param move_slot  the move slot
void forget_move(int32_t slot, int32_t move_slot)
{
   char b[24];
   std::snprintf(b, sizeof b, "forget %d %d;", static_cast<int>(slot), static_cast<int>(move_slot));
   party_log(b);
}

/// C8: records an egg; it joins the party.
/// @param species  the species
/// @return kGivenParty
int32_t give_egg(uint16_t species)
{
   char b[16];
   std::snprintf(b, sizeof b, "egg %u;", static_cast<unsigned>(species));
   party_log(b);
   return script::kGivenParty;
}

/// C13: the stub party: the lead is slot kStubLead, kStubAlive members live, a member of type kStubType, and
/// member_field() answers slot * kStubFieldScale + the field.
constexpr int32_t kStubLead = 1;
constexpr int32_t kStubAlive = 3;
constexpr int32_t kStubType = 9;
constexpr int32_t kStubFieldScale = 10;

/// C13: the stub's lead.
/// @return kStubLead
int32_t lead()
{
   return kStubLead;
}

/// C13: kStubAlive members live, one fewer when a slot is left out.
/// @param except  the slot left out, or kNoMember
/// @return how many
int32_t count_alive(int32_t except)
{
   return except == script::kNoMember ? kStubAlive : kStubAlive - 1;
}

/// C13: a member has kStubType.
/// @param type  the type
/// @return whether it is kStubType
bool has_type(int32_t type)
{
   return type == kStubType;
}

/// C13: slot * kStubFieldScale + the field.
/// @param slot   the slot
/// @param field  the field
/// @return it
int32_t member_field(int32_t slot, script::MemberField field)
{
   return slot * kStubFieldScale + static_cast<int32_t>(field);
}

/// C7: the second member knows kStubKnownMove.
/// @param move     the move
/// @param slot     its member, or the party's size
/// @param species  its species
/// @return true when one knows it
bool find_move(uint16_t move, int32_t& slot, int32_t& species)
{
   if (move != kStubKnownMove)
   {
      slot = kPartySlots;
      return false;
   }
   slot = kStubKnowerSlot;
   species = kStubKnowerSpecies;
   return true;
}

constexpr int32_t kStubDataScale = 100;   ///< C15: member_data() answers slot * kStubDataScale + the id.
constexpr int32_t kStubFoundSpecies = 25; ///< C15: find_species() finds this one ...
constexpr int32_t kStubFoundSlot = 4;     ///< ... in this slot.

/// C15: slot * kStubDataScale + the id.
/// @param slot  the slot
/// @param id    the field's id
/// @return it
int32_t member_data(int32_t slot, int32_t id)
{
   return slot * kStubDataScale + id;
}

/// C15: kStubFoundSpecies is in kStubFoundSlot, no other.
/// @param species  the species
/// @return its slot, or kPartySlots
int32_t find_species(int32_t species)
{
   return species == kStubFoundSpecies ? kStubFoundSlot : kPartySlots;
}

} // namespace capsule::script::party

namespace capsule::script::game
{

/// add(a, b) returns a + b; slow(n) waits until called n times.
/// @param id      native
/// @param args    arguments
/// @param argc    argument count
/// @param result  result
/// @return Done or Wait
NativeStatus native(uint16_t id, const int32_t* args, uint8_t argc, int32_t& result)
{
   if (id == NATIVE_ADD && argc == 2)
   {
      result = args[0] + args[1];
      return NativeStatus::Done;
   }
   if (id == NATIVE_SLOW && argc == 1)
   {
      return ++g_port.slow_calls < args[0] ? NativeStatus::Wait : NativeStatus::Done;
   }
   std::printf("unexpected native %u\n", id);
   std::abort();
}

/// The stub game is never busy.
/// @return false
bool state_busy()
{
   return false;
}

/// C4: the last kind the stub named, its id, count and whether one was given.
struct NameCall
{
   uint8_t kind;      ///< The kind.
   int32_t id;        ///< The id.
   int32_t count;     ///< The count.
   bool counted;      ///< A count was given.
};
NameCall g_name_call{};   ///< The last call.

/// C4: names every kind "Cup" and records the call.
/// @return codes written
int name_text(uint8_t kind, int32_t id, int32_t count, bool counted, text::Code* out, int capacity)
{
   static constexpr text::Code kCup[] = {'C', 'u', 'p'};
   g_name_call = NameCall{kind, id, count, counted};
   int n = 0;
   for (; n < capacity && n < static_cast<int>(sizeof(kCup) / sizeof(kCup[0])); ++n)
   {
      out[n] = kCup[n];
   }
   return n;
}

} // namespace capsule::script::game

namespace
{
constexpr int kStubItems = 16;        ///< Item ids the items stub counts.
constexpr int kBagPolls = 2;          ///< bag_poll() calls before the stub's bag menu answers.
constexpr int32_t kBagChoice = 5;     ///< The item the stub's bag menu answers.
constexpr uint8_t kStubTime = 2;      ///< The stub's time of day.
int32_t g_items[kStubItems] = {};     ///< Counts per item id.
int g_bag_polls = 0;                  ///< bag_poll() calls since bag_open().
constexpr int32_t kStubRoom = 99;     ///< C7: the most of one item the stub's bag holds.
constexpr uint16_t kItemsPerPocket = 4; ///< C7: item ids per stub pocket.
constexpr int32_t kPocketItem = 9;    ///< C7: the item test.cscript's item_pocket asks about.
constexpr int32_t kStubPcCount = 5;   ///< C30: how many of each item the stub's PC holds.
constexpr int32_t kDecimalBase = 10;  ///< C30: the player id's ones digit (test.cscript's `%= 10`).
} // namespace

namespace capsule::script::items
{

/// @param b  ignored (the stub counts by id)
void attach(inventory::Bag* b)
{
   (void)b;
}

/// @return nullptr (no bag)
inventory::Bag* bag()
{
   return nullptr;
}

/// @param item  id
/// @param n     count
/// @return true for an id the stub counts
bool give(uint16_t item, int32_t n)
{
   if (item >= kStubItems || n <= 0)
   {
      return false;
   }
   g_items[item] += n;
   return true;
}

/// @param item  id
/// @param n     count
/// @return true when the stub holds that many
bool take(uint16_t item, int32_t n)
{
   if (item >= kStubItems || n <= 0 || g_items[item] < n)
   {
      return false;
   }
   g_items[item] -= n;
   return true;
}

/// @param item  id
/// @return its count
int32_t count(uint16_t item)
{
   return item < kStubItems ? g_items[item] : 0;
}

/// C7: room for kStubRoom of each item the stub counts.
/// @param item  id
/// @param n     how many more
/// @return true when they fit
bool room(uint16_t item, int32_t n)
{
   return item < kStubItems && n >= 0 && g_items[item] + n <= kStubRoom;
}

/// C7: the stub's pockets: kItemsPerPocket ids each.
/// @param item  id
/// @return its pocket
int32_t pocket(uint16_t item)
{
   return item / kItemsPerPocket;
}

/// C30: the stub's PC holds kStubPcCount of each item it counts.
/// @param item  id
/// @param n     how many
/// @return true when it holds n
bool in_pc(uint16_t item, int32_t n)
{
   return item < kStubItems && n <= kStubPcCount;
}

/// Starts the stub menu.
void bag_open()
{
   g_bag_polls = 0;
}

/// @return -1 for kBagPolls calls, then kBagChoice
int32_t bag_poll()
{
   return ++g_bag_polls <= kBagPolls ? -1 : kBagChoice;
}

/// @param shop   ignored
/// @param money  ignored
void shop_open(uint8_t shop, VarId money)
{
   (void)shop;
   (void)money;
}

/// @return false (closed at once)
bool shop_poll()
{
   return false;
}

/// @param member  ignored
/// @param move    ignored
void learn_open(uint8_t member, uint16_t move)
{
   (void)member;
   (void)move;
}

/// @return 0 (forget the first move)
int16_t learn_poll()
{
   return 0;
}

/// Records a mart (it closes at once).
/// @param kind   kind
/// @param items  items
/// @param count  how many
void mart_open(uint8_t kind, const uint8_t* items, uint16_t count)
{
   (void)items;
   char b[24];
   std::snprintf(b, sizeof b, "mart %u %u;", static_cast<unsigned>(kind), static_cast<unsigned>(count));
   log(b);
}

/// The mart closes at once.
/// @return false
bool mart_poll()
{
   return false;
}

} // namespace capsule::script::items

namespace
{
constexpr int32_t kStubMembers = 3;   ///< Party members the boxes stub may deposit.
constexpr int kBoxPolls = 1;          ///< poll() calls before the stub's boxes menu answers.
constexpr int32_t kBoxChoice = 2;     ///< The box (+ 1) the stub's boxes menu answers.
int32_t g_boxed = 0;                  ///< Records the stub holds.
int g_box_polls = 0;                  ///< poll() calls since open().
constexpr int32_t kStubBoxedHatched = 4;   ///< C16: the boxed records the stub's hatched() answers.
constexpr int32_t kStubFree = 9;           ///< C16: the free slots the stub's free() answers.
constexpr int32_t kStubCurrent = 3;        ///< C16: the box the stub's current() answers.
} // namespace

namespace capsule::script::boxes
{

/// @param st     ignored (the stub only counts)
/// @param party  ignored
void attach(storage::Storage* st, monster::Party* party)
{
   (void)st;
   (void)party;
}

/// @return nullptr (no storage)
storage::Storage* attached()
{
   return nullptr;
}

/// @return the records the stub holds
int32_t count()
{
   return g_boxed;
}

/// @return kStubBoxedHatched
int32_t hatched()
{
   return kStubBoxedHatched;
}

/// @return kStubFree
int32_t free()
{
   return kStubFree;
}

/// @return kStubCurrent
int32_t current()
{
   return kStubCurrent;
}

/// N2: a boxed record knows kStubKnownMove.
/// @param move  the move
/// @return whether it is that one
bool find_move(uint16_t move)
{
   return move == kStubKnownMove;
}

/// @param member  a member below kStubMembers goes in
/// @return true when it did
bool deposit(int32_t member)
{
   if (member < 0 || member >= kStubMembers)
   {
      return false;
   }
   ++g_boxed;
   return true;
}

/// @param slot  a slot below the records held comes out
/// @return true when it did
bool withdraw(int32_t slot)
{
   if (slot < 0 || slot >= g_boxed)
   {
      return false;
   }
   --g_boxed;
   return true;
}

/// Starts the stub menu.
void open()
{
   g_box_polls = 0;
}

/// @return -1 for kBoxPolls calls, then kBoxChoice
int32_t poll()
{
   return ++g_box_polls <= kBoxPolls ? -1 : kBoxChoice;
}

} // namespace capsule::script::boxes

/// The growth port's stub (the statement `transform(<member>) -> var(v)`).
namespace capsule::script::growth
{

namespace
{

constexpr int kGrowPolls = 1;   ///< transform_poll() calls before the stub answers.
uint8_t g_grow_slot = 0;        ///< The member transform_open() was given.
int g_grow_polls = 0;           ///< transform_poll() calls since it opened.

} // namespace

/// @param slot  the member (1 changes, any other is stopped)
void transform_open(uint8_t slot)
{
   g_grow_slot = slot;
   g_grow_polls = 0;
}

/// @return kTransformRunning for kGrowPolls calls, then member 1's kTransformChanged or kTransformStopped
int16_t transform_poll()
{
   if (++g_grow_polls <= kGrowPolls)
   {
      return kTransformRunning;
   }
   return g_grow_slot == 1 ? kTransformChanged : kTransformStopped;
}

} // namespace capsule::script::growth

/// The combine port's stub (the statements `combine open|run|preview|status|fee NAME ... -> var(v)`).
namespace capsule::script::combine
{

namespace
{

constexpr int kCombinePolls = 1;      ///< poll() calls before the stub answers.
constexpr int32_t kKindScale = 100;   ///< query(): kind * this + the members' sum + 1.
uint8_t g_combine_slots[kMaxCombineMembers] = {};   ///< The members run() was given.
uint16_t g_combine_inputs[kMaxCombineMembers] = {};   ///< The members and items run_inputs() was given.
uint8_t g_combine_count = 0;         ///< How many.
uint8_t g_combine_method = 0xFF;     ///< The method open() / run() was given.
bool g_combine_ran = false;          ///< run() (true) or open() (false) started the running statement.
int g_combine_polls = 0;             ///< poll() calls since it started.
uint8_t g_combine_option = 0;        ///< The result run_option() was given.
uint8_t g_combine_boxes = 0;         ///< The storage inputs run_given() was given.

} // namespace

/// @param lent   unused
/// @param party  unused
/// @param boxes  unused
/// @param rng    unused
void attach(battle::State* lent, monster::Party* party, storage::Storage* boxes, rng::Stream* rng)
{
   (void)lent;
   (void)party;
   (void)boxes;
   (void)rng;
}

/// @param on  unused
void set_menus(bool on)
{
   (void)on;
}

/// @param method  the method
void open(uint8_t method)
{
   g_combine_method = method;
   g_combine_ran = false;
   g_combine_polls = 0;
}

/// @param method  the method
/// @param slots   the members
/// @param count   how many
void run(uint8_t method, const uint8_t* slots, uint8_t count)
{
   g_combine_method = method;
   g_combine_count = count;
   for (uint8_t k = 0; k < count && k < kMaxCombineMembers; ++k)
   {
      g_combine_slots[k] = slots[k];
   }
   g_combine_ran = true;
   g_combine_polls = 0;
}

/// @param bag  unused
void attach_bag(inventory::Bag* bag)
{
   (void)bag;
}

/// @param method  the method
/// @param inputs  the members and items
/// @param count   how many
void run_inputs(uint8_t method, const uint16_t* inputs, uint8_t count)
{
   run(method, nullptr, 0);
   g_combine_count = count;
   for (uint8_t k = 0; k < count && k < kMaxCombineMembers; ++k)
   {
      g_combine_inputs[k] = inputs[k];
   }
}

/// @param method  the method
/// @param inputs  the members and items
/// @param count   how many
/// @param option  the result named
void run_option(uint8_t method, const uint16_t* inputs, uint8_t count, uint8_t option)
{
   run_inputs(method, inputs, count);
   g_combine_option = option;
}

/// @return kCombineRunning for kCombinePolls calls, then kCombineDone (run) or kCombineBack (open)
int16_t poll()
{
   if (++g_combine_polls <= kCombinePolls)
   {
      return kCombineRunning;
   }
   return g_combine_ran ? kCombineDone : kCombineBack;
}

/// @param kind    the query
/// @param method  the method (0 expected)
/// @param slots   the members
/// @param count   how many
/// @return kind * kKindScale + method + the members' sum + 1
int32_t query(CombineOp kind, uint8_t method, const uint8_t* slots, uint8_t count)
{
   int32_t sum = 0;
   for (uint8_t k = 0; k < count; ++k)
   {
      sum += slots[k];
   }
   return static_cast<int32_t>(kind) * kKindScale + method + sum + 1;
}

/// @param kind    the query
/// @param method  the method
/// @param inputs  the members and items
/// @param count   how many
/// @return query()'s sum over them
int32_t query_inputs(CombineOp kind, uint8_t method, const uint16_t* inputs, uint8_t count)
{
   int32_t sum = 0;
   for (uint8_t k = 0; k < count; ++k)
   {
      sum += inputs[k];
   }
   return static_cast<int32_t>(kind) * kKindScale + method + sum + 1;
}

/// @param kind    the query
/// @param method  unused
/// @param inputs  unused
/// @param count   how many
/// @param option  the result named
/// @return kind * kKindScale + the members' count + the result
int32_t query_option(CombineOp kind, uint8_t method, const uint16_t* inputs, uint8_t count, uint8_t option)
{
   (void)method;
   (void)inputs;
   return static_cast<int32_t>(kind) * kKindScale + count + option;
}

/// @param method  the method
/// @param given   the inputs (the mask kept in g_combine_boxes)
void run_given(uint8_t method, const Given& given)
{
   run_option(method, given.inputs, given.count, given.option);
   g_combine_boxes = given.boxes;
}

/// @param kind    the query
/// @param method  the method
/// @param given   the inputs
/// @return query_inputs()'s sum and the mask
int32_t query_given(CombineOp kind, uint8_t method, const Given& given)
{
   return query_inputs(kind, method, given.inputs, given.count) + given.boxes;
}

} // namespace capsule::script::combine

/// The nursery port's stub (the statement `nursery name <member> -> var(v)`, the only one a script bank without a
/// nursery may use).
namespace capsule::script::nursery
{

namespace
{

constexpr int kNamePolls = 1;      ///< poll() calls before the stub answers.
uint8_t g_name_member = 0xFF;      ///< The member name_open() was given.
int g_name_polls = 0;              ///< poll() calls since it opened.
constexpr int32_t kNurseryScale = 200;    ///< query_in(): the nursery times this, and ten times the kind.
constexpr int32_t kNurseryKind = 10;      ///< See kNurseryScale.

} // namespace

/// @param party  unused
void attach(monster::Party* party)
{
   (void)party;
}

/// The party menu (not used by the fixture).
void pick_open()
{
   g_name_polls = 0;
}

/// @param member  the member
void name_open(uint8_t member)
{
   g_name_member = member;
   g_name_polls = 0;
}

/// @return kNurseryRunning for kNamePolls calls, then 1 (named)
int16_t poll()
{
   return ++g_name_polls <= kNamePolls ? kNurseryRunning : int16_t{1};
}

/// @param kind  unused
/// @param arg   unused
/// @return 0
int32_t query(NurseryOp kind, int32_t arg)
{
   (void)kind;
   (void)arg;
   return 0;
}

/// @param slot   unused
/// @param money  unused
/// @param paid   0
/// @return 0
int32_t withdraw(int32_t slot, int32_t money, int32_t& paid)
{
   (void)slot;
   (void)money;
   paid = 0;
   return 0;
}

/// @param nursery  the nursery
/// @param kind     the statement
/// @param arg      its operand
/// @return nursery * kNurseryScale + kind * kNurseryKind + the operand
int32_t query_in(uint8_t nursery, NurseryOp kind, int32_t arg)
{
   return nursery * kNurseryScale + static_cast<int32_t>(kind) * kNurseryKind + arg;
}

/// @param nursery  unused
/// @param slot     unused
/// @param money    unused
/// @param paid     0
/// @return 0
int32_t withdraw_in(uint8_t nursery, int32_t slot, int32_t money, int32_t& paid)
{
   (void)nursery;
   return withdraw(slot, money, paid);
}

} // namespace capsule::script::nursery

/// The contact port's stub (the fixture's battle has no contact lists: test_contact_bytes() runs the op from its bytes).
namespace capsule::script::contact
{

constexpr int32_t kKindScale = 50;       ///< query(): the kind times this, ...
constexpr int32_t kIndexScale = 15;      ///< ... the list or method times this, ...
constexpr int32_t kArgScale = 10;        ///< ... the operand times this, plus the second one.
constexpr int32_t kStubFee = 30;         ///< What call() takes when there is money for it.
constexpr int16_t kStubPicked = 2;       ///< What the menu answers.

namespace
{

uint8_t g_pick_list = 0xFF;    ///< The list pick_open() was given.
bool g_pick_waited = false;    ///< poll() answers its second call.

} // namespace

/// @param list  kept
void pick_open(uint8_t list)
{
   g_pick_list = list;
   g_pick_waited = false;
}

/// @return kContactRunning once, then kStubPicked
int16_t poll()
{
   const bool waited = g_pick_waited;
   g_pick_waited = true;
   return waited ? kStubPicked : kContactRunning;
}

/// @param kind   the statement
/// @param index  its list or method
/// @param arg    its operand
/// @param more   its second operand
/// @return all four, each at its scale
int32_t query(ContactOp kind, uint8_t index, int32_t arg, int32_t more)
{
   return static_cast<int32_t>(kind) * kKindScale + index * kIndexScale + arg * kArgScale + more;
}

/// @param method     the method
/// @param contact    the contact
/// @param money      the money
/// @param[out] paid  kStubFee when the money covers it, else 0
/// @return method * kIndexScale + contact * kArgScale
int32_t call(uint8_t method, int32_t contact, int32_t money, int32_t& paid)
{
   paid = money >= kStubFee ? kStubFee : 0;
   return method * kIndexScale + contact * kArgScale;
}

} // namespace capsule::script::contact

namespace capsule::clock
{

/// @return kStubTime
uint8_t time_of_day()
{
   return kStubTime;
}

uint32_t g_minutes = 0;   ///< The stub minute clock (F1: test_field_effects moves it).

/// @return g_minutes
uint32_t minutes()
{
   return g_minutes;
}

} // namespace capsule::clock

namespace
{

int g_failures = 0;   ///< Failed checks.
int g_checks = 0;     ///< Checks run.

/// Records one check.
/// @param cond  condition that must hold
#define CHECK(cond)                                                                                                    \
   do                                                                                                                  \
   {                                                                                                                   \
      ++g_checks;                                                                                                      \
      if (!(cond))                                                                                                     \
      {                                                                                                                \
         ++g_failures;                                                                                                 \
         std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                                   \
      }                                                                                                                \
   }                                                                                                                   \
   while (false)

/// One frame of one context: frame(), then update().
/// @param c  context
/// @return update()'s result
bool step(script::Context& c)
{
   script::frame();
   return script::update(c);
}

/// Runs a context to its end (at most @p frames frames).
/// @param c       context
/// @param frames  frame limit
/// @return frames it took
int run(script::Context& c, int frames = 100)
{
   int n = 0;
   while (step(c) && n < frames)
   {
      ++n;
   }
   return n;
}

void test_flow()
{
   script::clear_all();
   script::Context c{};
   script::start(c, SCRIPT_FLOW);
   CHECK(run(c) == 0);   // never waits: done in one update
   CHECK(script::var(VAR_V8) == 7);
   CHECK(script::flag(FLAG_F_PERM));
   CHECK(script::var(VAR_V16) == 1000);   // 70 + 2000 saturates at the declared 1000 (P-18)
   CHECK(script::var(VAR_OUT) == 123456);
   CHECK(script::flag(FLAG_F_DAILY));     // when not game(other): this build is "base"
}

void test_vars_and_banks()
{
   script::clear_all();
   CHECK(script::var(VAR_VMIN) == 5);   // a range above 0 starts at its minimum
   script::set_var(VAR_VMIN, 200);
   CHECK(script::var(VAR_VMIN) == 10);
   script::add_var(VAR_VMIN, -100);
   CHECK(script::var(VAR_VMIN) == 5);
   script::set_var(VAR_V8, 300);
   CHECK(script::var(VAR_V8) == 255);
   script::set_var(VAR_OUT, -5);
   CHECK(script::var(VAR_OUT) == 0);
   script::add_var(VAR_OUT, 0x7FFFFFFF);
   script::add_var(VAR_OUT, 10);
   CHECK(script::var(VAR_OUT) == 0x7FFFFFFF);
   script::set_flag(FLAG_F_PERM, true);
   script::set_flag(FLAG_F_DAILY, true);
   script::set_flag(FLAG_F_AREA, true);
   script::set_flag(FLAG_F_MAP, true);
   script::set_var(VAR_ANSWER, 3);
   CHECK(script::lifetime_of(FLAG_F_AREA) == script::Lifetime::Area);
   script::change_map(1, 1);   // same area: only the map bank clears
   CHECK(!script::flag(FLAG_F_MAP) && script::flag(FLAG_F_AREA) && script::var(VAR_ANSWER) == 0);
   script::change_map(1, 2);
   CHECK(!script::flag(FLAG_F_AREA) && script::flag(FLAG_F_DAILY));
   script::new_day();
   CHECK(!script::flag(FLAG_F_DAILY) && script::flag(FLAG_F_PERM));
   CHECK(script::save_size() == script_ids::kScriptSaveBytes);
}

void test_talk()
{
   script::clear_all();
   g_port = Port{};
   g_port.yesno = -1;
   g_port.choice = -1;
   script::Context c{};
   script::start(c, SCRIPT_TALK);
   step(c);
   CHECK(g_port.messages == 1 && std::strcmp(g_port.last, "Hello") == 0 && c.wait == script::Wait::Typing);
   step(c);
   step(c);
   step(c);
   CHECK(c.wait == script::Wait::Button);   // typed; waits for a press
   g_port.buttons = 1;
   step(c);
   CHECK(c.wait == script::Wait::YesNo);
   g_port.yesno = 1;
   step(c);
   CHECK(script::var(VAR_ANSWER) == 1);
   CHECK(g_port.messages == 2 && std::strcmp(g_port.last, "From an asset.") == 0);   // text:key
   for (int i = 0; i < 4; ++i)
   {
      step(c);
   }
   g_port.buttons = 1;
   step(c);
   CHECK(c.wait == script::Wait::Choice && g_port.choice_count == 3 && g_port.choice_cancel == 2);
   CHECK(std::strcmp(g_port.option0, "One") == 0);
   g_port.choice = 1;
   step(c);
   CHECK(script::var(VAR_ANSWER) == 1 && !g_port.box && !script::running(c));
}

void test_natives_and_delay()
{
   script::clear_all();
   g_port = Port{};
   script::set_var(VAR_V8, 5);
   script::Context c{};
   script::start(c, SCRIPT_NATIVES);
   CHECK(step(c));
   CHECK(script::var(VAR_OUT) == 7 && c.wait == script::Wait::Native);
   const int frames = run(c);
   CHECK(g_port.slow_calls == 3);
   CHECK(frames == 3);   // slow done on its 3rd call; delay 2 resumes two updates later
   CHECK(script::var(VAR_OUT) == 8);
}

void test_call_table()
{
   script::clear_all();
   script::Context c{};
   script::set_var(VAR_V8, 1);
   script::start(c, SCRIPT_TABLE);
   run(c);
   CHECK(script::var(VAR_OUT) == 11);
   script::set_var(VAR_V8, 0);
   script::start(c, SCRIPT_TABLE);
   run(c);
   CHECK(script::var(VAR_OUT) == 10);
   script::start(c, SCRIPT_DEEP1);   // depth 3 of the fixture's stack_depth 4
   run(c);
   CHECK(script::var(VAR_OUT) == 3);
}

void test_ops_cap()
{
   script::clear_all();
   script::Context c{};
   script::start(c, SCRIPT_SPIN);
   CHECK(step(c));   // still running: yielded at the instruction cap
   const int32_t after_one = script::var(VAR_V16);
   CHECK(after_one > 0 && after_one < script::kOpsPerFrame);
   step(c);
   CHECK(script::var(VAR_V16) > after_one);
   script::stop(c);
   CHECK(!script::running(c));
}

void test_triggers()
{
   script::clear_all();
   script::ScriptId fired{};
   script::enter_map(asset::key_v1("map:FIELD"));
   CHECK(script::flag(FLAG_F_MAP));   // on_load ran
   script::set_var(VAR_ANSWER, 9);
   CHECK(script::poll_triggers(fired) && fired == SCRIPT_FIRE);
   CHECK(script::poll_triggers(fired));   // still true: fires again, as the reference games' polling
   script::Context c{};
   script::start(c, fired);
   run(c);
   CHECK(!script::flag(FLAG_F_MAP) && script::var(VAR_ANSWER) == 0);
   CHECK(!script::poll_triggers(fired));   // false now
   script::set_var(VAR_V8, 4);             // not a dependency: stays quiet without re-checking
   CHECK(!script::poll_triggers(fired));
   script::set_flag(FLAG_F_MAP, true);
   CHECK(script::poll_triggers(fired));
   script::enter_map(asset::key_v1("map:SMALL"));   // no scripts: nothing armed
   CHECK(!script::poll_triggers(fired));
}

void test_two_contexts()
{
   script::clear_all();
   g_port = Port{};
   script::Context a{};
   script::Context b{};
   script::Context idle{};
   script::start(a, SCRIPT_SPIN);
   script::start(b, SCRIPT_SPIN);
   script::frame();
   script::update(a);
   script::update(b);
   script::update(idle);
   CHECK(g_port.ticks == 1);   // the port advances once per frame, however many contexts run
   CHECK(script::running(a) && script::running(b) && !script::running(idle));
}

/// Map object commands: self resolves to the context's object, moves wait
/// until the world says the walk is over, missing objects do not wait.
void test_objects()
{
   script::clear_all();
   g_world = World{};
   script::set_var(VAR_V8, 5);
   script::Context c{};
   script::start(c, SCRIPT_OBJECTS, 7);
   CHECK(c.self == 7);
   CHECK(step(c) && c.wait == script::Wait::Object);
   CHECK(std::strcmp(g_world.log, "toward 7 P;move 7 2 2;") == 0);
   const int frames = run(c);
   CHECK(frames == 7);   // waits three frames per walk; the second walk ends with the script
   CHECK(std::strcmp(g_world.log, "toward 7 P;move 7 2 2;move P 1 1;toward P 7;face 3 3;hide 3;show 5;"
                                  "move 9 0 0;") == 0);
   // Without an object of its own, self commands do nothing.
   g_world = World{};
   script::start(c, SCRIPT_OBJECTS);
   CHECK(c.self == script::kNoSelf);
   run(c);
   CHECK(std::strcmp(g_world.log, "move P 1 1;face 3 3;hide 3;show 5;move 9 0 0;") == 0);
}

/// `move ... checked`: the world's check first; a clear path walks (waits, ok = 1), a blocked one does not move
/// (ok = 0, no wait).
void test_checked_move()
{
   script::clear_all();
   g_world = World{};
   script::Context c{};
   script::start(c, SCRIPT_CHECKED_WALK);
   CHECK(step(c) && c.wait == script::Wait::Object);
   CHECK(std::strcmp(g_world.log, "clear P 1 2;move P 1 2;") == 0 && script::var(VAR_WALK_OK) == 1);
   run(c);
   g_world = World{};
   g_world.blocked = true;
   script::start(c, SCRIPT_CHECKED_WALK);
   run(c);
   CHECK(!script::running(c) && std::strcmp(g_world.log, "clear P 1 2;") == 0 && script::var(VAR_WALK_OK) == 0);
}

/// Eventing commands: routes, self switches, queries, variable ops,
/// entry, screen effects and the warp, against the recording world.
void test_eventing()
{
   script::clear_all();
   g_world = World{};
   g_port = Port{};
   script::Context c{};
   script::start(c, SCRIPT_EVENTING, 3);
   const int frames = run(c, 50);
   CHECK(!script::running(c) && frames > 3);
   CHECK(std::strncmp(g_world.log, "route 3 8 2;route 2 5 1;", 24) == 0);   // skip flag; repeat flag
   CHECK((g_world.self >> (3 * 4 + 1)) & 1);
   CHECK(script::var(VAR_OUT) == 13 * 3);           // pos_x(self) = 10 + 3, then *= 3
   CHECK(script::var(VAR_V16) == 2 + 99);           // pos_y(player) + steps
   CHECK(script::var(VAR_V8) == 3);                 // 7 % 4
   CHECK(script::var(VAR_NUM) == 42 && script::var(VAR_KEY) == 1);
   CHECK(script::var(VAR_ANSWER) == 0);             // self is gone after the warp
   CHECK(std::strstr(g_world.log, "place P 4 5 1;scroll 3 2 2;tint 001F 8 30;flash 7C00 10;shake 2 20;"
                                  "timer 90;timer stop;enc off;vehicle 1;vehicle 0;warp ") != nullptr);
   CHECK(std::strstr(g_world.log, " 1 2 0 6;") != nullptr);   // x 1, y 2, down, box
}

/// `darkness`, the world's flight points (`flight record` sets the implicit flag, `flight
/// visit` warps with its transition, `flight menu` lists the recorded ones and warps to the one picked) and
/// `escape` (nothing recorded: no warp, 0; recorded: the warp, 1), against the recording world.
void test_f2()
{
   namespace act = script::actions;
   script::clear_all();
   g_world = World{};
   g_port = Port{};
   CHECK(act::flight_count() == 2 && !act::recorded(FLIGHT_POINT_HOME));
   const script::FlightPointInfo* gate = act::flight_point(FLIGHT_POINT_TOWN_GATE);
   CHECK(gate != nullptr && gate->x == 2 && gate->y == 0 && gate->facing == 0);
   script::Context c{};
   script::start(c, SCRIPT_F2);
   run(c, 50);
   CHECK(!script::running(c) && act::recorded(FLIGHT_POINT_HOME) && !act::recorded(FLIGHT_POINT_TOWN_GATE));
   char want[96];
   std::snprintf(want, sizeof want, "darkness 2;warp %08X 2 0 0 4;warp %08X 1 1 0 255;escape none;",
                 static_cast<unsigned>(gate->map), static_cast<unsigned>(act::flight_point(FLIGHT_POINT_HOME)->map));
   CHECK(std::strcmp(g_world.log, want) == 0);
   CHECK(std::strcmp(g_port.option0, "Home") == 0 && g_port.choice_count == 1);   // only the recorded one
   CHECK(script::var(VAR_OUT) == 1 && script::var(VAR_ANSWER) == 0);
   // a recorded escape point: the warp, 1
   g_world = World{};
   // The map's asset key in both halves of the key (a key over 2^31 included)
   act::record_escape(AssetKey{0xC0DE1234u}, 5, -6, 1);
   script::start(c, SCRIPT_FIELD_ACTION_ESCAPE);
   run(c, 50);
   CHECK(std::strcmp(g_world.log, "escape C0DE1234 5 -6 1;") == 0 && script::var(VAR_ANSWER) == 1);
}

/// Field placeholders: the bank's table, placeholder_text()
/// for each binding, name slots (cut, cleared by clear_all(), saved), and the
/// message bytes the port gets (FD 80+ placeholders, FA, FB, terms expanded).
void test_placeholders()
{
   script::clear_all();
   g_port = Port{};
   g_role_count = 0;
   constexpr uint8_t kPlaceholders = 10;   // hero, count, town, lead, met and C4's str:1-str:5
   CHECK(script::kBank.placeholder_count == kPlaceholders);
   CHECK(script::placeholder(PLACEHOLDER_LEAD) != nullptr && script::placeholder(kPlaceholders) == nullptr);
   CHECK(script::placeholder(PLACEHOLDER_HERO)->kind == script::PlaceholderKind::Name);
   CHECK(script::placeholder(PLACEHOLDER_LEAD)->kind == script::PlaceholderKind::Record);
   CHECK(script::placeholder(PLACEHOLDER_LEAD)->param == 2);   // party slot
   text::Code out[text::kMaxPlaceholderCodes];
   CHECK(script::placeholder_text(PLACEHOLDER_HERO, out, text::kMaxPlaceholderCodes) == 0);   // empty slot
   const text::Code name[] = {'R', 'o', 'w', 'a', 'n', 'n', 'a', text::kCodeEnd};
   script::set_name(PLACEHOLDER_HERO, name);
   CHECK(script::placeholder_text(PLACEHOLDER_HERO, out, text::kMaxPlaceholderCodes) == 5);   // cut at 5
   CHECK(std::memcmp(out, "Rowan", 5) == 0);
   CHECK(script::placeholder_text(PLACEHOLDER_HERO, out, 2) == 2);   // the caller's capacity
   script::set_var(VAR_V16, 907);
   CHECK(script::placeholder_text(PLACEHOLDER_COUNT, out, text::kMaxPlaceholderCodes) == 3);
   CHECK(std::memcmp(out, "907", 3) == 0);
   script::set_var(VAR_V16, 0);
   CHECK(script::placeholder_text(PLACEHOLDER_COUNT, out, text::kMaxPlaceholderCodes) == 1 && out[0] == '0');
   CHECK(script::placeholder_text(PLACEHOLDER_TOWN, out, text::kMaxPlaceholderCodes) == 10);
   CHECK(std::memcmp(out, "Elm Hollow", 10) == 0);
   CHECK(script::placeholder_text(PLACEHOLDER_LEAD, out, text::kMaxPlaceholderCodes) == 0);   // no nickname
   // record bindings read the party through party::role_get(): a text role's codes, a number in decimal
   CHECK(script::placeholder(PLACEHOLDER_LEAD)->index == ROLE_NICKNAME && script::placeholder(PLACEHOLDER_LEAD)->text == 8);
   CHECK(script::placeholder(PLACEHOLDER_MET)->index == ROLE_MET_LEVEL && script::placeholder(PLACEHOLDER_MET)->text == 0);
   const char* nick = "Blobby";
   for (int i = 0; nick[i] != '\0'; ++i)
   {
      script::party::role_set(2, ROLE_NICKNAME, static_cast<uint8_t>(i), nick[i]);
   }
   CHECK(script::placeholder_text(PLACEHOLDER_LEAD, out, text::kMaxPlaceholderCodes) == 6);
   CHECK(std::memcmp(out, "Blobby", 6) == 0);
   script::party::role_set(1, ROLE_MET_LEVEL, 0, 105);
   CHECK(script::placeholder_text(PLACEHOLDER_MET, out, text::kMaxPlaceholderCodes) == 3);
   CHECK(std::memcmp(out, "105", 3) == 0);
   CHECK(script::placeholder_text(kPlaceholders, out, text::kMaxPlaceholderCodes) == 0);
   constexpr uint32_t kNameBytes = 6 + 5 * (8 + 1);   // hero's 5 codes and C4's five 8-code slots, a length each
   CHECK(script::save_size() == kScriptSaveBytes && script::kBank.name_bytes == kNameBytes);
   script::clear_all();
   CHECK(script::placeholder_text(PLACEHOLDER_HERO, out, text::kMaxPlaceholderCodes) == 0);
   // The message as the port receives it.
   script::Context c{};
   script::start(c, SCRIPT_GREET);
   step(c);
   const char expected[] = {'H', 'i', ' ', '\xFD', '\x80', '!', ' ', '\xFD', '\x81', ' ', 'i', 'n', ' ',
                            '\xFD', '\x82', '.', '\xFA', '\xFB', '\xFD', '\x83', ' ', 'E', 'l', 'm', ' ',
                            'H', 'o', 'l', 'l', 'o', 'w', 's', '\0'};
   CHECK(g_port.messages == 1 && std::memcmp(g_port.last, expected, sizeof expected) == 0);
   script::stop(c);
}

/// role_get / role_set: custom and engine roles by name, ID and constant, through the port.
void test_records()
{
   script::clear_all();
   g_role_count = 0;
   g_role_gets = 0;
   script::party::role_set(2, ROLE_LEVEL, 0, 33);
   script::party::role_set(0, ROLE_NICKNAME, 7, 'z');
   script::Context c{};
   script::start(c, SCRIPT_RECORDS);
   CHECK(run(c) == 0);   // never waits
   CHECK(g_role_gets == 4);
   CHECK(script::var(VAR_MET) == 42);
   CHECK(role_cell(0, ROLE_MET_LEVEL, 0, false) != nullptr && role_cell(0, ROLE_MET_LEVEL, 0, false)->value == 42);
   CHECK(role_cell(1, ROLE_RIBBONS, 31, false) != nullptr && script::var(VAR_V8) == 1);
   CHECK(script::var(VAR_V16) == 33);   // an engine role (level) of slot 2
   const RoleCell* gender = role_cell(1, ROLE_GENDER, 0, false);   // slot var(v8) = 1
   CHECK(gender != nullptr && gender->value == 3);
   CHECK(role_cell(0, ROLE_RIBBONS, 0, false) != nullptr && role_cell(0, ROLE_RIBBONS, 0, false)->value == 1);
   CHECK(role_cell(0, ROLE_RIBBONS, 1, false) != nullptr && role_cell(0, ROLE_RIBBONS, 1, false)->value == 1);
   CHECK(script::var(VAR_ANSWER) == 'z');
   CHECK(ROLE_RIBBONS == 129 && ROLE_GENDER == 0x80 && ROLE_LEVEL == 5);
}

/// The bag statements: give / take / count through the items port, the bag menu waits, the time of day.
void test_bag()
{
   script::clear_all();
   script::Context c{};
   script::start(c, SCRIPT_BAG);
   CHECK(run(c) == kBagPolls + 1);   // the frame that opens the bag menu, then one per poll while it is open
   CHECK(script::var(VAR_BAG_OK) == 1 && script::var(VAR_V8) == 2 && script::var(VAR_ANSWER) == 1);
   CHECK(g_items[3] == 1 && g_items[2] == 1);   // took one of three's two; gave one of id var(v8) = 2
   CHECK(script::var(VAR_V16) == kStubTime && script::var(VAR_MET) == kBagChoice);
}

/// The box statements through the stub boxes port: a deposit, the count, a withdrawal of slot var(v8) = 1 (the
/// stub holds one record, at slot 0: it fails), a deposit the stub refuses, the boxes menu after one poll.
void test_boxes()
{
   script::clear_all();
   g_boxed = 0;
   script::Context c{};
   script::start(c, SCRIPT_BOXES);
   CHECK(run(c) == kBoxPolls + 1);   // the frame that opens the boxes menu, then one per poll while it is open
   CHECK(script::var(VAR_BAG_OK) == 1 && script::var(VAR_V8) == 1 && script::var(VAR_ANSWER) == 0);
   CHECK(g_boxed == 1 && script::var(VAR_MET) == kBoxChoice);
}

/// The transform statement through the stub growth port: member 1 changes, member 0 is stopped; each waits
/// one poll.
void test_transform()
{
   script::clear_all();
   script::Context c{};
   script::start(c, SCRIPT_GROW);
   CHECK(run(c) == 2 * (script::growth::kGrowPolls + 1));   // each statement: its opening frame, then one per poll
   CHECK(script::var(VAR_V8) == script::growth::kTransformChanged);
   CHECK(script::var(VAR_ANSWER) == script::growth::kTransformStopped);
}

/// The combine statements through the stub combine port: the queries' operands (kind, method, members), run's
/// members (one an operand read from a variable) and the waits of run and open.
void test_combine()
{
   namespace cp = script::combine;
   script::clear_all();
   script::Context c{};
   script::start(c, SCRIPT_MIX);
   CHECK(run(c) == 2 * (cp::kCombinePolls + 1));   // run and open: their opening frame, then one per poll
   constexpr int32_t kPreview = 0 + 1 + 1;   // CombineOp::Preview * 100, members 0 + 1, + 1
   CHECK(script::var(VAR_V8) == static_cast<int32_t>(script::CombineOp::Preview) * cp::kKindScale + kPreview);
   CHECK(script::var(VAR_V16) == static_cast<int32_t>(script::CombineOp::Status) * cp::kKindScale + kPreview);
   CHECK(script::var(VAR_BAG_OK) == 0xFF);   // Fee * 100 + 2 is clamped to the u8 variable
   CHECK(cp::g_combine_method == 0 && cp::g_combine_count == 2 && cp::g_combine_slots[0] == 1);
   CHECK(cp::g_combine_slots[1] == script::var(VAR_V8) || cp::g_combine_slots[1] == monster::kMaxPartySize);
   CHECK(script::var(VAR_ANSWER) == cp::kCombineDone && script::var(VAR_OUT) == cp::kCombineBack);
}

/// The combine statements about one of several results: how many, `at` a constant and `at` a variable.
void test_combine_results()
{
   namespace cp = script::combine;
   script::clear_all();
   script::Context c{};
   script::start(c, SCRIPT_MIX_RESULTS);
   CHECK(run(c) == cp::kCombinePolls + 1);
   constexpr int32_t kMembers = 2;
   constexpr int32_t kNamed = 2;   // at 2
   CHECK(script::var(VAR_V16) == static_cast<int32_t>(script::CombineOp::Options) * cp::kKindScale + kMembers);
   const int32_t option = static_cast<int32_t>(script::CombineOp::Option) * cp::kKindScale + kMembers + kNamed;
   CHECK(script::var(VAR_V8) == (option < UINT8_MAX ? option : UINT8_MAX));
   CHECK(cp::g_combine_option == script::var(VAR_V8) && cp::g_combine_count == kMembers);
   CHECK(cp::g_combine_inputs[0] == 1 && cp::g_combine_inputs[1] == 0);
   CHECK(script::var(VAR_ANSWER) == cp::kCombineDone);
}

/// The contact statements from their bytes (the fixture's battle has no contact lists): what the port gets, the money
/// a call takes, the menu's wait, where the script goes on.
void test_contact_bytes()
{
   namespace sd = script::detail;
   namespace cp = script::contact;
   using Kind = script::ContactOp;
   constexpr uint8_t kIndex = 2;       // the list or the method
   constexpr uint8_t kContact = 1;
   constexpr uint8_t kFive = 5;        // a level, a role's id
   constexpr uint8_t kNoMoney = 0xFF;
   constexpr int32_t kMoney = 100;
   const auto v16 = static_cast<uint8_t>(VAR_V16);
   const auto answer = static_cast<uint8_t>(VAR_ANSWER);
   const auto sum = [](Kind kind, int32_t arg, int32_t more)
   {
      return static_cast<int32_t>(kind) * cp::kKindScale + kIndex * cp::kIndexScale + arg * cp::kArgScale + more;
   };
   script::clear_all();
   script::Context c{};
   script::start(c, SCRIPT_MIX_RESULTS);
   const auto run = [&c](const uint8_t* bytes, uint32_t size)
   {
      const sd::Outcome out = sd::op_contact(c, script::Op::Contact, bytes, bytes);
      CHECK(c.stack[0].pc == size);
      return out;
   };
   // contact count LIST -> var(V16): no operand
   const uint8_t count[] = {static_cast<uint8_t>(Kind::Count), kIndex, v16, 0};
   CHECK(run(count, sizeof(count)) == sd::Outcome::Continue && script::var(VAR_V16) == sum(Kind::Count, 0, 0));
   // contact fee METHOD CONTACT -> var(V16)
   const uint8_t fee[] = {static_cast<uint8_t>(Kind::Fee), kIndex, script::kOpConst8, kContact, v16, 0};
   CHECK(run(fee, sizeof(fee)) == sd::Outcome::Continue && script::var(VAR_V16) == sum(Kind::Fee, kContact, 0));
   // contact meet LIST SPECIES LEVEL -> var(V16)
   const uint8_t meet[] = {static_cast<uint8_t>(Kind::Meet), kIndex, script::kOpConst8, kContact, script::kOpConst8,
                           kFive, v16, 0};
   CHECK(run(meet, sizeof(meet)) == sd::Outcome::Continue);
   CHECK(script::var(VAR_V16) == sum(Kind::Meet, kContact, kFive));
   // contact role LIST CONTACT ROLE -> var(V16): the role is one byte
   const uint8_t role[] = {static_cast<uint8_t>(Kind::Role), kIndex, script::kOpConst8, kContact, kFive, v16, 0};
   CHECK(run(role, sizeof(role)) == sd::Outcome::Continue);
   CHECK(script::var(VAR_V16) == sum(Kind::Role, kContact, kFive));
   // contact call METHOD CONTACT pay var(V16) -> var(ANSWER)
   script::set_var(VAR_V16, kMoney);
   const uint8_t paid[] = {static_cast<uint8_t>(Kind::Call), 0, script::kOpConst8, kContact, v16, 0, answer, 0};
   CHECK(run(paid, sizeof(paid)) == sd::Outcome::Continue && script::var(VAR_V16) == kMoney - cp::kStubFee);
   CHECK(script::var(VAR_ANSWER) == kContact * cp::kArgScale);
   // without a money variable nothing is taken
   const uint8_t free[] = {static_cast<uint8_t>(Kind::Call), 0, script::kOpConst8, 0, kNoMoney, kNoMoney, answer, 0};
   CHECK(run(free, sizeof(free)) == sd::Outcome::Continue && script::var(VAR_V16) == kMoney - cp::kStubFee);
   CHECK(script::var(VAR_ANSWER) == 0);
   // contact pick LIST -> var(ANSWER): waits for the menu
   const uint8_t pick[] = {static_cast<uint8_t>(Kind::Pick), kIndex, answer, 0};
   CHECK(run(pick, sizeof(pick)) == sd::Outcome::Waiting && c.wait == script::Wait::Contact);
   CHECK(cp::g_pick_list == kIndex && sd::poll_contact(c) && !sd::poll_contact(c));
   CHECK(script::var(VAR_ANSWER) == cp::kStubPicked);
   script::stop(c);
}

/// The statements that name a nursery and the storage slots of a combine statement, from their bytes (the fixture's
/// scripts have neither a nursery nor boxed inputs): what the port gets, the result, where the script goes on.
void test_named_nursery_bytes()
{
   namespace sd = script::detail;
   namespace cp = script::combine;
   namespace np = script::nursery;
   constexpr uint8_t kPlace = 2;       // the nursery named
   constexpr uint8_t kSlot = 1;
   constexpr uint8_t kMember = 1;
   constexpr uint8_t kStored = 6;      // a storage slot
   constexpr uint8_t kBoxedMask = 1u << 1;   // the second input
   const auto v16 = static_cast<uint8_t>(VAR_V16);
   const auto answer = static_cast<uint8_t>(VAR_ANSWER);
   const auto kind_of = [](script::NurseryOp op, uint8_t bits)
   {
      return static_cast<uint8_t>(static_cast<uint8_t>(op) | bits);
   };
   script::clear_all();
   script::Context c{};
   script::start(c, SCRIPT_MIX_RESULTS);
   // nursery fee SLOT in PLACE -> var(V16)
   const uint8_t fee[] = {kind_of(script::NurseryOp::Fee, script::kNurseryNamed), kPlace, script::kOpConst8, kSlot,
                          v16, 0};
   CHECK(sd::op_nursery(c, script::Op::Nursery, fee, fee) == sd::Outcome::Continue);
   const int32_t in_place = kPlace * np::kNurseryScale +
                            static_cast<int32_t>(script::NurseryOp::Fee) * np::kNurseryKind + kSlot;
   CHECK(script::var(VAR_V16) == in_place && c.stack[0].pc == sizeof(fee));
   // the same without a name: the port's query for the first nursery
   const uint8_t first[] = {kind_of(script::NurseryOp::Fee, 0), script::kOpConst8, kSlot, v16, 0};
   CHECK(sd::op_nursery(c, script::Op::Nursery, first, first) == sd::Outcome::Continue);
   CHECK(script::var(VAR_V16) == 0 && c.stack[0].pc == sizeof(first));
   // nursery withdraw SLOT in PLACE -> var(V16): the money variable's bytes stay where they were
   constexpr uint8_t kNone = 0xFF;
   const uint8_t back[] = {kind_of(script::NurseryOp::Withdraw, script::kNurseryNamed), kPlace, script::kOpConst8,
                           kSlot, kNone, kNone, v16, 0};
   CHECK(sd::op_nursery(c, script::Op::Nursery, back, back) == sd::Outcome::Continue);
   CHECK(c.stack[0].pc == sizeof(back));
   // combine status 0 (MEMBER, box STORED) -> var(V16)
   const uint8_t status[] = {static_cast<uint8_t>(script::CombineOp::Status), 0, 2 | script::kCombineBoxes, kBoxedMask,
                             script::kOpConst8, kMember, script::kOpConst8, kStored, v16, 0};
   CHECK(sd::op_combine(c, script::Op::Combine, status, status) == sd::Outcome::Continue);
   CHECK(script::var(VAR_V16) == static_cast<int32_t>(script::CombineOp::Status) * cp::kKindScale + kMember + kStored +
                                    1 + kBoxedMask);
   CHECK(c.stack[0].pc == sizeof(status));
   // combine run 0 (MEMBER, box STORED) at 1 -> var(ANSWER)
   const uint8_t run_bytes[] = {static_cast<uint8_t>(script::CombineOp::Run), 0,
                                2 | script::kCombineBoxes | script::kCombineAt, kBoxedMask, script::kOpConst8, kMember,
                                script::kOpConst8, kStored, script::kOpConst8, 1, answer, 0};
   CHECK(sd::op_combine(c, script::Op::Combine, run_bytes, run_bytes) == sd::Outcome::Waiting);
   CHECK(c.wait == script::Wait::Combine && c.stack[0].pc == sizeof(run_bytes));
   CHECK(cp::g_combine_boxes == kBoxedMask && cp::g_combine_option == 1 && cp::g_combine_inputs[1] == kStored);
}

/// D-36 package 2 C1: an encounter (sides A and B, their texts, the encounter music, the player facing the side's
/// object, a party battle through the stub port, the beaten flags, the after-script), the same party once beaten
/// (Continue: back after its Set), and the unowned and scripted battles.
void test_encounter()
{
   namespace bp = script::battles;
   script::clear_all();
   g_world = World{};
   bp::g_battle_starts = 0;
   script::Context c{};
   script::start(c, SCRIPT_FIGHT, 7);
   run(c);
   CHECK(bp::g_battle_starts == 1 && bp::g_battle_last.kind == script::BattleKind::Party);
   CHECK(bp::g_battle_last.a.party == 12 && bp::g_battle_last.a.object == 7);
   CHECK(bp::g_battle_last.b.party == 13 && bp::g_battle_last.b.object == 3);
   CHECK(bp::g_battle_last.bits == 0);   // side B's Set gave no mode bits (the last Set's bits stand)
   CHECK(std::strcmp(g_port.last, "Hey!") == 0 && script::var(VAR_V16) == 3);
   CHECK(std::strcmp(g_world.log, "sound 0 2 42;toward P 7;") == 0);
   CHECK(script::var(VAR_ANSWER) == static_cast<int32_t>(battle::Outcome::Victory));
   CHECK(script::flag(FLAG_F_BEATEN_A) && script::flag(FLAG_F_BEATEN_B) && script::var(VAR_BAG_OK) == 2);
   CHECK(script::var(VAR_OUT) == 7);   // the after-script ran, not the statement after the Set
   CHECK(script::var(VAR_WALK_OK) == 0);   // the game's mode number: side B's Set (mode 0) was the last
   // Beaten: Continue goes on after the Set, no battle
   script::start(c, SCRIPT_FIGHT, 7);
   run(c);
   CHECK(bp::g_battle_starts == 1 && script::var(VAR_OUT) == 99);
   // Unowned and scripted battles
   script::start(c, SCRIPT_LONE_BATTLE);
   const int frames = run(c);
   CHECK(frames == 2 * (bp::kBattlePolls + 1));   // each battle: its starting frame, then one per poll
   CHECK(bp::g_battle_starts == 3 && bp::g_battle_last.kind == script::BattleKind::Scripted);
   CHECK(bp::g_battle_last.number == 3);
}

/// C2: props reach the world port with their sprite's key, cell (a variable's too), level and facing; the order
/// statement fixes or resets an object's draw order.
void test_props()
{
   script::clear_all();
   g_world = World{};
   script::Context c{};
   script::start(c, SCRIPT_PROPS, 6);
   run(c);
   char want[160];
   std::snprintf(want, sizeof want, "prop 4 %08X 12,9 e3 f2;propface 4 f1;propgone 4;order 255 fix 83;order 6 rule 0;",
                 static_cast<unsigned>(asset::key_v1("sprite:PROP_TEST")));
   CHECK(std::strcmp(g_world.log, want) == 0);
}

/// C3: positioned menus: the request carries the statement's fields and the list's texts; the VM waits until the
/// port answers; an at-once answer goes on without waiting.
void test_menus()
{
   namespace port = script::port;
   script::clear_all();
   g_port.menus = 0;
   g_port.menu_at_once = port::kMenuWaiting;
   g_port.menu_answer = port::kMenuWaiting;
   script::Context c{};
   script::start(c, SCRIPT_MENUS);
   run(c);
   const port::MenuRequest& m = g_port.menu;
   CHECK(g_port.menus == 1 && c.wait == script::Wait::Menu);
   CHECK(m.count == 3 && m.x == 17 && m.y == 6 && m.cursor == 1 && m.columns == 1 && m.rows == 0 && m.delay == 2);
   CHECK(m.cancel == 127 && m.back && m.fade_wait && m.style == AssetKey{});
   CHECK(std::strcmp(g_port.menu_option1, "Green") == 0);
   g_port.menu_answer = 2;
   run(c);
   CHECK(script::var(VAR_ANSWER) == 2 && g_port.menus == 2 && c.wait == script::Wait::Menu);
   // the grid: the port's place, Back does nothing, the port's delay
   CHECK(m.x == port::kMenuPortPlace && m.y == port::kMenuPortPlace && m.columns == 3 && !m.back);
   CHECK(m.cancel == 127 && !m.fade_wait && m.delay == script::kMenuStyleDelay);
   g_port.menu_answer = 1;
   run(c);
   CHECK(script::var(VAR_V8) == 1 && g_port.menus == 3);
   // the scrolling list: two rows, a style; no cancel: Back does nothing
   CHECK(m.rows == 2 && !m.back && m.cancel == script::kNoCancel);
   CHECK(m.style == asset::key_v1("text_box:MENU_STYLE"));
   g_port.menu_answer = 0;
   run(c);
   CHECK(script::var(VAR_V16) == 0 && c.depth == 0);
   // answered at once: no wait
   g_port.menu_at_once = 1;
   script::start(c, SCRIPT_MENUS);
   CHECK(run(c) == 0);
   CHECK(script::var(VAR_ANSWER) == 1 && script::var(VAR_V8) == 1 && script::var(VAR_V16) == 1);
   g_port.menu_at_once = port::kMenuWaiting;
}

/// C20: a menu's shown entries: the port gets only Red and Blue, the bottom-right anchor, all three to size by; its
/// second option answers Blue's list index; a mask showing nothing answers cancel without opening.
void test_menus_shown()
{
   namespace port = script::port;
   constexpr int16_t kSecondShown = 1;   // the port's answer: the second shown option ...
   constexpr int32_t kBlue = 2;          // ... is the list's third entry
   constexpr int32_t kCancel = 127;      // the statements' cancel
   script::clear_all();
   g_port.menus = 0;
   g_port.menu_at_once = port::kMenuWaiting;
   g_port.menu_answer = port::kMenuWaiting;
   script::Context c{};
   script::start(c, SCRIPT_MENUS_SHOWN);
   run(c);
   const port::MenuRequest& m = g_port.menu;
   CHECK(g_port.menus == 1 && c.wait == script::Wait::Menu);
   CHECK(m.count == 2 && m.anchor_end && m.x == 20 && m.y == 12);
   CHECK(m.sizing_count == 3);   // wide: every entry sizes the window
   CHECK(m.cursor == 1);         // default 2 (Blue) is the second shown option
   CHECK(std::strcmp(g_port.menu_option1, "Blue") == 0);
   g_port.menu_answer = kSecondShown;
   run(c);
   CHECK(script::var(VAR_ANSWER) == kBlue);
   CHECK(g_port.menus == 1 && script::var(VAR_V8) == kCancel && c.depth == 0);
}

/// C5: counter boxes: show (its cells, its label: the manifest's or its name), update and hide, each with its
/// variable's value at the call.
void test_counters()
{
   script::clear_all();
   g_world = World{};
   script::Context c{};
   script::start(c, SCRIPT_COUNTERS);
   CHECK(run(c) == 0);
   char want[160];
   std::snprintf(want, sizeof want, "counter 0 %u 250 20,1 Gold;counter 1 %u 75 0,0 ;counter 2 %u 75 0,0 ;"
                 "counter 0 %u 0 0,0 tokens;", COUNTER_GOLD, COUNTER_GOLD, COUNTER_GOLD, COUNTER_TOKENS);
   CHECK(std::strcmp(g_world.log, want) == 0);
}

constexpr int32_t kV16Max = 1000;   ///< C6: v16's declared maximum (test.cscript).

/// C7: the party statements: heal, stash, restore and the counts reach the port in order; the move search sets the
/// slot (the party's size when none knows it) and the species only when one does.
void test_party()
{
   script::clear_all();
   g_party_log[0] = '\0';
   script::Context c{};
   script::start(c, SCRIPT_PARTY_OPS);
   CHECK(run(c) == 0);
   CHECK(std::strcmp(g_party_log, "heal;stash;restore;count;hatched;") == 0);
   CHECK(script::var(VAR_ANSWER) == kStubPartyCount && script::var(VAR_V8) == kStubHatched);
   script::start(c, SCRIPT_PARTY_FIND);
   CHECK(run(c) == 0);
   CHECK(script::var(VAR_V16) == kPartySlots);   // none knows move 34; v8 kept its 7 then
   CHECK(script::var(VAR_ANSWER) == kStubKnowerSlot && script::var(VAR_V8) == kStubKnowerSpecies);
}

/// C10: battle prepare keeps the opponent (the item 0 without one); battle outcome reads the game's own number; the
/// rematch queries ask about the current side; `battle rematch` alone is still a rematch battle.
void test_battle_setup()
{
   constexpr int32_t kSpecies = 4;    // test.cscript's battle_setup: battle prepare 4 5;
   constexpr int32_t kLevel = 5;
   constexpr int32_t kScripted = 2;   // battle scripted 2;
   namespace battles = script::battles;
   script::clear_all();
   script::Context c{};
   script::start(c, SCRIPT_BATTLE_SETUP);
   run(c);
   CHECK(battles::g_prepared[battles::kPreparedSpecies] == kSpecies
         && battles::g_prepared[battles::kPreparedLevel] == kLevel);
   CHECK(battles::g_prepared[battles::kPreparedItem] == 0 && battles::g_prepared[battles::kPreparedFlags] == 0);
   CHECK(script::var(VAR_V8) == battles::kStubOutcomeCode);
   CHECK(script::var(VAR_V16) == 1 && script::var(VAR_ANSWER) == 0);
   CHECK(battles::g_battle_last.kind == script::BattleKind::Scripted && battles::g_battle_last.number == kScripted);
}

/// C9: the scene statements reach the world port in order; animation wait waits until the port says it ended.
void test_scenes()
{
   script::clear_all();
   g_world = World{};
   script::Context c{};
   script::start(c, SCRIPT_SCENES);
   // the animation wait polls at once, then each frame: the stub says it ended at its kStubAnimationPolls + 1st
   // poll; the darkness fade ends at once in the stub, so it does not wait
   CHECK(run(c) == script::world::kStubAnimationPolls);
   CHECK(std::strcmp(g_world.log, "redraw;layout 2;arg 1 7;anim 5;detach;shake 2 3 4 5;shake 2 0 50 5 quiet;attach;darkfade 1;") == 0);
}

/// C12: the banner, the picture and the screens reach the world port in order; the hide and a screen that holds the
/// script wait until the port says they ended, screen 0 goes on at once.
void test_pictures_screens()
{
   script::clear_all();
   g_world = World{};
   script::Context c{};
   script::start(c, SCRIPT_PICTURES_SCREENS);
   // each wait holds the frame it starts in (its port call answered then), then the stub's busy polls
   CHECK(run(c) == (1 + script::world::kStubPicturePolls) + (1 + script::world::kStubScreenPolls));
   CHECK(std::strcmp(g_world.log, "banner;pic 25 1 2;hide;screen 0;screen 3;") == 0);
}

/// C8: party give with constants and an item, with a variable species and no item (0), and an egg; each result
/// into its variable.
void test_party_give()
{
   script::clear_all();
   g_party_log[0] = '\0';
   script::Context c{};
   script::start(c, SCRIPT_PARTY_GIVE);
   CHECK(run(c) == 0);
   CHECK(std::strcmp(g_party_log, "give 4 5 7;give 6 9 0;egg 3;") == 0);
   CHECK(script::var(VAR_ANSWER) == script::kGivenBoxes && script::var(VAR_V8) == script::kGivenBoxes);
   CHECK(script::var(VAR_V16) == script::kGivenParty);
}

/// M6a K1: each clock value into its variable, a Wait's answer, a reset through the port.
void test_clock_ops()
{
   script::clear_all();
   script::world::g_clock_resets = 0;
   script::Context c{};
   script::start(c, SCRIPT_CLOCK_OPS);
   CHECK(run(c) == 0);
   using script::ClockOp;
   const int32_t base = script::world::kStubClockBase;
   CHECK(script::var(VAR_ANSWER) == base + static_cast<int32_t>(ClockOp::Hour));
   CHECK(script::var(VAR_V8) == base + static_cast<int32_t>(ClockOp::Weekday));
   CHECK(script::var(VAR_V16) == base + static_cast<int32_t>(ClockOp::Season));
   CHECK(script::var(VAR_M_MOVES) == base + static_cast<int32_t>(ClockOp::Days));
   CHECK(script::var(VAR_M_TYPE) == 1);
   CHECK(script::world::g_clock_resets == 1);
}

/// M6a K4: `clock events;` and `clock events -> var(days);` each run the port once; the second keeps its answer.
void test_clock_events()
{
   script::clear_all();
   script::world::g_clock_events = 0;
   script::Context c{};
   script::start(c, SCRIPT_CLOCK_EVENTS);
   CHECK(run(c) == 0);
   CHECK(script::world::g_clock_events == 2);
   CHECK(script::var(VAR_M_SPECIES) == script::world::kStubEventDays);
}

/// M6a K2: each plot kind through the port, its plot and crop; the answers into their variables.
void test_plot_ops()
{
   script::clear_all();
   script::world::g_plot_log[0] = '\0';
   script::set_var(VAR_V8, 3);
   script::Context c{};
   script::start(c, SCRIPT_PLOT_OPS);
   CHECK(run(c) == 0);
   CHECK(std::strcmp(script::world::g_plot_log, "0 3 2;1 3 0;3 3 0;4 3 0;5 3 0;6 3 0;2 3 0;") == 0);
   using script::PlotOp;
   const int32_t base = script::world::kStubPlotBase;
   CHECK(script::var(VAR_ANSWER) == base + static_cast<int32_t>(PlotOp::Pick));
   CHECK(script::var(VAR_V16) == base + static_cast<int32_t>(PlotOp::Stage));
   CHECK(script::var(VAR_M_MOVES) == base + static_cast<int32_t>(PlotOp::Crop));
   CHECK(script::var(VAR_M_TYPE) == base + static_cast<int32_t>(PlotOp::Yield));
}

/// M6a K3: a crop's item through the port; `plot at` resolves its object first (none: kNoPlot, no port call).
void test_plot_kinds()
{
   script::clear_all();
   script::world::g_plot_log[0] = '\0';
   script::Context c{};
   script::start(c, SCRIPT_PLOT_KINDS);
   CHECK(run(c) == 0);
   CHECK(std::strcmp(script::world::g_plot_log, "7 4 0;8 2 0;") == 0);
   using script::PlotOp;
   const int32_t base = script::world::kStubPlotBase;
   CHECK(script::var(VAR_ANSWER) == base + static_cast<int32_t>(PlotOp::Item));
   CHECK(script::var(VAR_V16) == base + static_cast<int32_t>(PlotOp::At));
   CHECK(script::var(VAR_M_SPECIES) == script::kNoPlot);   // no self: no object, no plot
}

/// C25: `|=` and `&=`; `save` waits while the port's dialog runs, then answers; an answer at once does not wait.
void test_save_game()
{
   constexpr int32_t kOred = 7;    // 5 |= 2
   constexpr int32_t kAnded = 2;   // 6 &= 3
   script::clear_all();
   script::Context c{};
   script::start(c, SCRIPT_SAVE_GAME);
   CHECK(run(c) == script::port::kStubSavePolls);   // waits a frame per poll until the one that answers
   CHECK(script::var(VAR_V8) == kOred && script::var(VAR_V16) == kAnded && script::var(VAR_ANSWER) == 1);
   script::port::g_save_at_once = 0;
   script::start(c, SCRIPT_SAVE_GAME);
   CHECK(run(c) == 0 && script::var(VAR_ANSWER) == 0);
   script::port::g_save_at_once = script::port::kSaveWaiting;
}

/// C23: `plot <id> visit` reaches the port and answers nothing; watered and changing answer.
void test_plot_hooks()
{
   script::clear_all();
   script::world::g_plot_log[0] = '\0';
   script::Context c{};
   script::start(c, SCRIPT_PLOT_HOOKS);
   CHECK(run(c) == 0);
   CHECK(std::strcmp(script::world::g_plot_log, "11 3 0;9 3 0;10 3 0;") == 0);
   using script::PlotOp;
   const int32_t base = script::world::kStubPlotBase;
   CHECK(script::var(VAR_ANSWER) == base + static_cast<int32_t>(PlotOp::Watered));
   CHECK(script::var(VAR_V16) == base + static_cast<int32_t>(PlotOp::Changing));
}

/// C13: the lead, the living members (all, one left out), a member's moves, a type, the lead's species.
void test_party_members()
{
   script::clear_all();
   script::Context c{};
   script::start(c, SCRIPT_PARTY_MEMBERS);
   CHECK(run(c) == 0);
   CHECK(script::var(VAR_ANSWER) == script::party::kStubLead);
   CHECK(script::var(VAR_V8) == script::party::kStubAlive && script::var(VAR_V16) == script::party::kStubAlive - 1);
   constexpr int32_t kMovesSlot = 2;
   CHECK(script::var(VAR_M_MOVES) ==
         kMovesSlot * script::party::kStubFieldScale + static_cast<int32_t>(script::MemberField::Moves));
   CHECK(script::var(VAR_M_TYPE) == 1);
   CHECK(script::var(VAR_M_SPECIES) ==
         script::party::kStubLead * script::party::kStubFieldScale + static_cast<int32_t>(script::MemberField::Species));
}

/// C15: a member's game field by id, and the species search (found, not found).
void test_member_data()
{
   script::clear_all();
   script::Context c{};
   script::start(c, SCRIPT_MEMBER_DATA);
   CHECK(run(c) == 0);
   constexpr int32_t kSlot = 2;
   constexpr int32_t kId = 7;
   CHECK(script::var(VAR_ANSWER) == kSlot * script::party::kStubDataScale + kId);
   CHECK(script::var(VAR_V8) == script::party::kStubFoundSlot);
   CHECK(script::var(VAR_V16) == kPartySlots);
}

/// C21: the dex statement's kinds through the stubbed port.
void test_dex_queries()
{
   script::clear_all();
   script::dex::g_national = false;
   script::Context c{};
   script::start(c, SCRIPT_DEX_QUERIES);
   CHECK(run(c) == 0);
   CHECK(script::var(VAR_V8) == script::dex::kRegionalSeen);
   CHECK(script::var(VAR_V16) == script::dex::kAllCaught);
   CHECK(script::var(VAR_ANSWER) == 1);
   CHECK(script::var(VAR_NUM) == 1);
   CHECK(script::dex::g_national && script::var(VAR_OUT) == 1);
}

/// D-45: `dex param`, `dex area` and `dex number` pass their two operands to the port and store its answer; D-51:
/// `dex tier` its three, `dex shown` its two.
void test_bestiary_queries()
{
   script::clear_all();
   script::Context c{};
   script::start(c, SCRIPT_BESTIARY_QUERIES);
   CHECK(run(c) == 0);
   CHECK(script::var(VAR_V16) == 3 * script::dex::kParamScale + 9);   // dex param 3 9
   CHECK(script::var(VAR_ANSWER) == 1);                              // dex area 2 1
   CHECK(script::var(VAR_NUM) == 3);                                 // dex number 1 2
   CHECK(script::var(VAR_V8) == (2 * script::dex::kParamScale + 1) * script::dex::kParamScale + 3);   // dex tier 2 1 3
   CHECK(script::var(VAR_OUT) == 4 + 5);                             // dex shown 4 5
   constexpr int32_t kRegionAnswer = 3 * script::dex::kLevelEntryScale +   // dex in region 3 1
                                     script::dex::kLevelRegion * script::dex::kLevelKindScale + 1;
   CHECK(script::var(VAR_MET) == kRegionAnswer);
}

/// D-52: `dex raise` passes its three operands (the amount 1 when left out) and stores the new value when it has a
/// result; `dex research points|level` pass the entry; the bestiary's names (tests/data/bestiary) are its ids.
void test_bestiary_research()
{
   script::clear_all();
   script::Context c{};
   script::start(c, SCRIPT_BESTIARY_RESEARCH);
   CHECK(run(c) == 0);
   constexpr int32_t kEntryTidepup = 3;    // the fixture bestiary's tidepup, height, habitat, valley, glimmet
   constexpr int32_t kParamHeight = 1;
   constexpr int32_t kHabitatSubject = 0x80;
   constexpr int32_t kValley = 1;
   constexpr int32_t kGlimmet = 6;
   constexpr int32_t kAmount = 5;
   CHECK(script::var(VAR_V16) == 3 * script::dex::kParamScale + 9 + script::dex::kAmountScale);   // dex raise 3 9
   CHECK(script::dex::g_raised == 2 * script::dex::kParamScale + 4 + kAmount * script::dex::kAmountScale);
   CHECK(script::var(VAR_V8) == 6 * script::dex::kParamScale);   // dex research points 6
   CHECK(script::var(VAR_NUM) == 7 + 1);                         // dex research level 7
   CHECK(script::var(VAR_ANSWER) == kEntryTidepup * script::dex::kParamScale + kParamHeight);
   CHECK(script::var(VAR_OUT) == 1 + kHabitatSubject);            // sproutle (entry 1), the habitat function
   CHECK(script::var(VAR_MET) == kValley + kGlimmet);
}

/// C22: `battle prepare ... event` passes kPrepareEvent; `encounters roll` answers the port's roll; `encounters on`
/// still turns step encounters on.
void test_battle_events()
{
   constexpr int32_t kItem = 6;            // test.cscript's battle_events: battle prepare 4 5 item 6 event;
   constexpr int32_t kOtherMethod = 1;     // encounters roll 1
   namespace battles = script::battles;
   script::clear_all();
   g_world = World{};
   script::Context c{};
   script::start(c, SCRIPT_BATTLE_EVENTS);
   CHECK(run(c) == 0);
   CHECK(battles::g_prepared[battles::kPreparedItem] == kItem
         && battles::g_prepared[battles::kPreparedFlags] == script::kPrepareEvent);
   CHECK(script::var(VAR_V8) == 1 && script::var(VAR_V16) == 0 && battles::g_rolled == kOtherMethod);
   CHECK(std::strcmp(g_world.log, "enc on;") == 0);
}

/// C19: `buffer(4)` as a name slot's text and as a message's.
void test_text_buffers()
{
   script::clear_all();
   g_port = Port{};
   script::world::g_buffer_asked = -1;
   script::Context c{};
   script::start(c, SCRIPT_TEXT_BUFFERS);
   run(c);
   CHECK(script::world::g_buffer_asked == script::world::kStubBufferIndex);
   CHECK(std::strcmp(g_port.last, "Built") == 0);
   text::Code out[text::kMaxPlaceholderCodes] = {};
   const int n = script::placeholder_text(PLACEHOLDER_STR_1, out, text::kMaxPlaceholderCodes);
   CHECK(n == script::world::kStubBufferCodes && out[0] == 'B');
}

/// C18: the respawn and vehicle queries; C26: the dynamic warp's map.
void test_respawn_vehicle()
{
   script::clear_all();
   script::Context c{};
   script::start(c, SCRIPT_RESPAWN_VEHICLE);
   CHECK(run(c) == 0);
   CHECK(script::var(VAR_V8) == script::world::kStubRespawn);
   CHECK(script::var(VAR_V16) == script::world::kStubVehicle);
   CHECK(script::var(VAR_ANSWER) == script::world::kStubWarpMap);
}

/// C16: the storage queries: the hatched records, the free slots, the current box.
void test_boxes_queries()
{
   script::clear_all();
   script::Context c{};
   script::start(c, SCRIPT_BOXES_QUERIES);
   CHECK(run(c) == 0);
   CHECK(script::var(VAR_V8) == kStubBoxedHatched);
   CHECK(script::var(VAR_V16) == kStubFree);
   CHECK(script::var(VAR_ANSWER) == kStubCurrent);
}

/// D-36 §3.3 N2: a role's bits, a held statistic and one bound to a variable, the boxes' move search (found, not
/// found), a member's owner, a forgotten move.
void test_record_queries()
{
   script::clear_all();
   g_party_log[0] = '\0';
   script::Context c{};
   script::start(c, SCRIPT_RECORD_QUERIES);
   CHECK(run(c) == 0);
   constexpr int32_t kFirst = 16;
   constexpr int32_t kCount = 8;
   CHECK(script::var(VAR_V8) == kFirst * script::party::kStubBitsScale + kCount);
   CHECK(script::var(VAR_V16) == script::world::kStubStat + STAT_VISITS);
   CHECK(script::var(VAR_ANSWER) == 1);
   CHECK(std::strcmp(g_party_log, "forget 2 1;") == 0);
   script::start(c, SCRIPT_RECORD_ANSWERS);
   CHECK(run(c) == 0);
   constexpr int32_t kSteps = 41;   // what the script gives the variable `steps` is bound to
   CHECK(script::var(VAR_ANSWER) == kSteps);
   CHECK(script::var(VAR_V8) ==
         script::party::kStubFieldScale + static_cast<int32_t>(script::MemberField::Owner));
   CHECK(script::var(VAR_V16) == 0);
}

/// C7: the item queries: room for 5 more (1) and for 200 more (0) of an item, an item's pocket.
void test_item_queries()
{
   script::clear_all();
   script::Context c{};
   script::start(c, SCRIPT_ITEM_QUERIES);
   CHECK(run(c) == 0);
   CHECK(script::var(VAR_V8) == 1 && script::var(VAR_ANSWER) == 0);
   CHECK(script::var(VAR_V16) == kPocketItem / kItemsPerPocket);
}

/// C30: the player id query and the PC item query (2 held: yes; 9: no).
void test_story_queries()
{
   script::clear_all();
   script::Context c{};
   script::start(c, SCRIPT_STORY_QUERIES);
   CHECK(run(c) == 0);
   CHECK(script::var(VAR_V16) == script::world::kStubPlayerId % kDecimalBase);
   CHECK(script::var(VAR_V8) == 1 && script::var(VAR_ANSWER) == 0);
}

/// C6: game statistics: one bound to a variable is added there, kept in its range (no port call); one the port holds
/// reaches world::add_stat() with 1 by default or the operand's value.
void test_stats()
{
   script::clear_all();
   g_world = World{};
   script::Context c{};
   script::start(c, SCRIPT_STATS);
   CHECK(run(c) == 0);
   CHECK(script::var(VAR_V16) == kV16Max);
   char want[64];
   std::snprintf(want, sizeof want, "stat %u 1;stat %u 3;", STAT_VISITS, STAT_VISITS);
   CHECK(std::strcmp(g_world.log, want) == 0);
   // G2: the engine's counters (this test's port replaces add_stat(), so the statement did not reach them): a stat
   // bound to a variable is not held; a held one stays within 0 and its max (wins: 999; visits: 32 bits)
   constexpr uint32_t kWinsMax = 999;          // the manifest's max of wins
   constexpr int32_t kPastMax = 1000;          // more than it holds
   constexpr uint32_t kSome = 7;               // a value within it
   constexpr uint32_t kNearTop = 0xFFFFFFFEu;  // one below a 32-bit counter's most
   CHECK(stats::count() == 3 && !stats::held(STAT_STEPS) && stats::held(STAT_VISITS) && stats::held(STAT_WINS));
   CHECK(stats::get(STAT_VISITS) == 0 && stats::get(STAT_WINS) == 0);
   stats::add(STAT_WINS, kPastMax);
   CHECK(stats::get(STAT_WINS) == kWinsMax);
   stats::add(STAT_WINS, -kPastMax);
   CHECK(stats::get(STAT_WINS) == 0);
   stats::set(STAT_WINS, kWinsMax + 1);
   CHECK(stats::get(STAT_WINS) == kWinsMax);
   stats::set(STAT_VISITS, kNearTop);
   stats::add(STAT_VISITS, kPastMax);
   CHECK(stats::get(STAT_VISITS) == UINT32_MAX);
   stats::set(STAT_STEPS, kSome);   // not held: left alone, and the variable keeps its value
   CHECK(stats::get(STAT_STEPS) == 0 && script::var(VAR_V16) == kV16Max);
   stats::add(STAT_VISITS + stats::count(), 1);   // no such stat: nothing
   script::clear_all();
   CHECK(stats::get(STAT_VISITS) == 0 && stats::get(STAT_WINS) == 0);
}

/// C4: name slots: a text asset, a list entry by index, a number, a kind through game::name_text() (a game's own kind
/// with a count), an inline text; each cut to the slot's eight characters.
void test_names()
{
   script::clear_all();
   script::Context c{};
   text::Code out[text::kMaxPlaceholderCodes] = {};
   auto slot = [&out](uint8_t placeholder)
   {
      const int n = script::placeholder_text(placeholder, out, text::kMaxPlaceholderCodes);
      std::string s;
      for (int i = 0; i < n; ++i)
      {
         s += static_cast<char>(out[i]);
      }
      return s;
   };
   script::start(c, SCRIPT_NAMES);
   CHECK(run(c) == 0);
   CHECK(slot(PLACEHOLDER_STR_1) == "Blue" && slot(PLACEHOLDER_STR_2) == "Green");
   CHECK(slot(PLACEHOLDER_STR_3) == "12345678" && slot(PLACEHOLDER_STR_4) == "Cup");
   CHECK(slot(PLACEHOLDER_STR_5) == "A long i");
   CHECK(script::game::g_name_call.kind == NAME_KIND_TROPHY && script::game::g_name_call.id == 7);
   CHECK(script::game::g_name_call.counted && script::game::g_name_call.count == 1);
   CHECK(NAME_KIND_ITEM == 0 && NAME_KIND_TROPHY == script::kFirstGameNameKind);
}

/// C1b: a spotter group: Load fills a side per spotter whose script reaches a Set (its object the spotter, no
/// then-script, the statements before the Set run), Approach walks each up, Next steps through the filled sides
/// and back to A; the battle takes both; a later Set of side A starts a new encounter.
void test_spotter_group()
{
   namespace bp = script::battles;
   script::clear_all();
   g_world = World{};
   g_world.group = 3;
   bp::g_battle_starts = 0;
   script::Context c{};
   script::start(c, SCRIPT_SPOT_GROUP, 7);
   run(c);
   CHECK(script::var(VAR_V8) == 2 && script::var(VAR_V16) == 4 && script::var(VAR_BAG_OK) == 1);
   CHECK(script::var(VAR_OUT) == 0);   // no then-script and no statement after a Set ran
   CHECK(std::strcmp(g_world.log, "approach 7;approach 5;") == 0);
   CHECK(std::strcmp(g_port.last, "Two!") == 0);
   CHECK(bp::g_battle_starts == 1 && bp::g_battle_last.kind == script::BattleKind::Party);
   CHECK(bp::g_battle_last.a.party == 21 && bp::g_battle_last.a.object == 7);
   CHECK(bp::g_battle_last.b.party == 22 && bp::g_battle_last.b.object == 5);
   CHECK(bp::g_battle_last.c.party == bp::kNoParty);
   CHECK(bp::g_battle_last.bits == 0);
   CHECK(script::var(VAR_ANSWER) == 0 && bp::encounter_current_side() == script::kEncounterSideA);
   CHECK(bp::encounter_mode() == 2);   // side A's mode
   // A new encounter on side A: side B of the group goes
   script::start(c, SCRIPT_SPOT_SINGLE, 6);
   run(c);
   CHECK(bp::g_battle_starts == 2 && bp::g_battle_last.a.party == 30 && bp::g_battle_last.b.party == bp::kNoParty);
   // An empty group loads nothing: the battle has no side
   g_world.group = 0;
   script::start(c, SCRIPT_SPOT_GROUP, 7);
   run(c);
   CHECK(script::var(VAR_V8) == 0 && bp::g_battle_last.a.party == bp::kNoParty);
}

/// F1: the timed field effects of tests/data/battle_stats3 (ward by steps, refused while it runs;
/// glow by minutes, added up, not saved; lure by steps, started over): their implicit variables and expiry scripts,
/// the statements, the stack rules, steps, minutes and the expiry reports.
void test_field_effects()
{
   namespace fx = script::field_effects;
   script::clear_all();
   CHECK(fx::count() == 3);
   const script::FieldEffectInfo* ward = fx::info(0);
   CHECK(ward != nullptr && ward->var == raw(VAR_FIELD_EFFECT_WARD) &&
         ward->expiry_script == raw(SCRIPT_FIELD_EFFECT_END_WARD) && ward->unit == script::FieldEffectUnit::Steps &&
         ward->stack == script::FieldEffectStack::Refuse && (ward->flags & script::kFieldEffectPersists) != 0);
   const script::FieldEffectInfo* glow = fx::info(1);
   CHECK(glow != nullptr && glow->expiry_script == script::kNoExpiryScript &&
         glow->unit == script::FieldEffectUnit::Minutes && (glow->flags & script::kFieldEffectPersists) == 0);
   CHECK(fx::info(3) == nullptr && !fx::start(3, 1));
   // the statements: ward starts, the second start is refused; active / remaining; glow adds
   script::Context c{};
   script::start(c, SCRIPT_FX);
   run(c);
   CHECK(script::var(VAR_BAG_OK) == 1 && script::var(VAR_ANSWER) == 0);
   CHECK(script::var(VAR_V8) == 1 && script::var(VAR_V16) == 3);
   CHECK(fx::remaining(1) == 5 && fx::start(1, 7) && fx::remaining(1) == 12);
   CHECK(!fx::start(2, 0) && fx::start(2, 4) && fx::start(2, 2) && fx::remaining(2) == 2);   // lure starts over
   CHECK(script::var(VAR_FIELD_EFFECT_LURE) == 2);   // its implicit variable holds it
   // steps: lure ends first (reported once), then ward; glow does not count steps
   uint8_t which = 0xFF;
   fx::walked(2);
   CHECK(fx::remaining(0) == 1 && !fx::active(2) && fx::remaining(1) == 12);
   CHECK(fx::take_expired(&which) && which == 2 && !fx::take_expired(&which));
   fx::walked(5);
   CHECK(!fx::active(0) && fx::take_expired(&which) && which == 0);
   CHECK(fx::start(0, 3));   // a ward that ended starts again
   // minutes: the first tick reads the clock, the next ones count; a clock that wraps still counts forward
   clock::g_minutes = 0xFFFFFFFEu;
   fx::reset_clock();
   fx::tick();
   CHECK(fx::remaining(1) == 12);
   clock::g_minutes = 3;   // five minutes later, past the wrap
   fx::tick();
   CHECK(fx::remaining(1) == 7 && fx::remaining(0) == 3);
   clock::g_minutes = 20;
   fx::tick();
   CHECK(!fx::active(1) && fx::take_expired(&which) && which == 1);
   // stop: no report
   fx::stop(0);
   CHECK(!fx::active(0) && !fx::take_expired(&which));
}

} // namespace

/// A paged menu's entry text: "E" and the entry's number (two digits).
/// @param index  entry
/// @param out    codes
void paged_entry(int index, text::Code* out)
{
   out[0] = 'E';
   out[1] = static_cast<text::Code>('0' + index / 10);
   out[2] = static_cast<text::Code>('0' + index % 10);
   out[3] = text::kCodeEnd;
}

/// review4 finding 12: a list longer than a menu goes page by page (script::kMaxChoices - 1 entries and "More..."),
/// the last page wraps to the first, Back answers kBack; a short list shows whole.
void test_paged_menu()
{
   script::menu::Paged m{};
   constexpr int kTotal = 20;
   script::menu::open(m, kTotal, paged_entry);
   CHECK(g_port.choice_count == script::kMaxChoices && std::strcmp(g_port.option0, "E00") == 0);
   g_port.choice = script::kMaxChoices - 1;   // "More..."
   CHECK(script::menu::poll(m) == script::menu::kWaiting && std::strcmp(g_port.option0, "E07") == 0);
   g_port.choice = 2;
   CHECK(script::menu::poll(m) == 9);
   script::menu::open(m, kTotal, paged_entry);
   g_port.choice = script::kMaxChoices - 1;
   CHECK(script::menu::poll(m) == script::menu::kWaiting);
   CHECK(script::menu::poll(m) == script::menu::kWaiting && std::strcmp(g_port.option0, "E14") == 0);
   CHECK(g_port.choice_count == kTotal - 2 * (script::kMaxChoices - 1) + 1);   // six entries and "More..."
   g_port.choice = static_cast<int16_t>(g_port.choice_count - 1);
   CHECK(script::menu::poll(m) == script::menu::kWaiting && std::strcmp(g_port.option0, "E00") == 0);   // wrapped
   g_port.choice = static_cast<int16_t>(g_port.choice_cancel);
   CHECK(script::menu::poll(m) == script::menu::kBack && script::menu::poll(m) == script::menu::kBack);
   script::menu::open(m, script::kMaxChoices, paged_entry);
   CHECK(g_port.choice_count == script::kMaxChoices);   // fits: no "More..."
   g_port.choice = script::kMaxChoices - 1;
   CHECK(script::menu::poll(m) == script::kMaxChoices - 1);
   g_port.choice = 0;
}


/// The statements imported event scripts need, against the recording world: locks, a message that does
/// not wait, a route waited for by kObjectLast, removal, visibility, templates, doors, weather, fades, metatiles,
/// the respawn point, the dynamic warp, sound, marts, the busy state; a loose call that recurses past the stack goes
/// on as a jump; the map scripts script port added (on_resume: every entry; on_warp_into: the first whose condition holds).
void test_port_statements()
{
   script::clear_all();
   g_world = World{};
   g_port = Port{};
   script::Context c{};
   script::start(c, SCRIPT_PORTS);
   run(c, 200);
   CHECK(!script::running(c));
   char want[kWorldLogBytes];
   std::snprintf(want, sizeof want,
                 "lockall;route 2 5 0;remove 2;visible 2 0;template 2 0 3 4;door 0 1 2;weather 0 3;fade 0 0 0;"
                 "metatile 1 2 5 1;metatiles 7 8 1;flicker 3 4 10 11 5 6 1;respawn 4;setwarp 1 %08X 1 2;"
                 "warpto 3 9;warpto 4 255;sound 6 1 9;sound 9 0 -1;sound 10 3 9;weather 3 0;mart 0 2;releaseall;",
                 static_cast<unsigned>(asset::key_v1("map:TOWN")));
   CHECK(std::strcmp(g_world.log, want) == 0);
   if (std::strcmp(g_world.log, want) != 0)
   {
      std::printf("  got  %s\n  want %s\n", g_world.log, want);
   }
   CHECK(script::var(VAR_OUT) == 7);    // the loose call returned
   CHECK(script::var(VAR_V8) == 30);    // the loop went on as jumps once the stack was full
   // the map scripts script port added
   script::set_var(VAR_V8, 0);
   script::set_var(VAR_ANSWER, 0);
   CHECK(script::run_map_scripts(asset::key_v1("map:TOWN"), script::TriggerKind::OnResume));
   CHECK(script::var(VAR_ANSWER) == 5);
   CHECK(script::run_map_scripts(asset::key_v1("map:TOWN"), script::TriggerKind::OnWarpInto));
   CHECK(script::var(VAR_ANSWER) == 6 && script::var(VAR_OUT) == 7);   // only the first entry ran
   script::set_var(VAR_V8, 1);
   CHECK(!script::run_map_scripts(asset::key_v1("map:TOWN"), script::TriggerKind::OnWarpInto));
   CHECK(!script::run_map_scripts(asset::key_v1("map:SMALL"), script::TriggerKind::OnResume));
   CHECK(!script::immediate());
}

int main()
{
   test_flow();
   test_vars_and_banks();
   test_talk();
   test_natives_and_delay();
   test_call_table();
   test_ops_cap();
   test_triggers();
   test_two_contexts();
   test_objects();
   test_checked_move();
   test_eventing();
   test_placeholders();
   test_records();
   test_bag();
   test_boxes();
   test_transform();
   test_combine();
   test_combine_results();
   test_named_nursery_bytes();
   test_contact_bytes();
   test_encounter();
   test_spotter_group();
   test_counters();
   test_stats();
   test_party();
   test_scenes();
   test_pictures_screens();
   test_battle_setup();
   test_party_give();
   test_party_members();
   test_member_data();
   test_boxes_queries();
   test_record_queries();
   test_respawn_vehicle();
   test_text_buffers();
   test_dex_queries();
   test_bestiary_queries();
   test_bestiary_research();
   test_battle_events();
   test_clock_ops();
   test_clock_events();
   test_plot_ops();
   test_plot_kinds();
   test_plot_hooks();
   test_save_game();
   test_item_queries();
   test_story_queries();
   test_names();
   test_menus();
   test_menus_shown();
   test_props();
   test_field_effects();
   test_f2();
   test_paged_menu();
   test_port_statements();
   std::printf("script tests: %d checks, %d failures\n", g_checks, g_failures);
   return g_failures == 0 ? 0 : 1;
}
