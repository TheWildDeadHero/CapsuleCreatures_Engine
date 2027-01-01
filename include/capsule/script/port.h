/// @file
/// What the script VM needs from the rest of the game (B-1).
///
/// - namespace port: presentation and input for messages and menus. The
///   engine's port (src/script/script_port_hal.cpp) uses the text box
///   (capsule/text/text_layer.h) and the pad; tests link their own.
/// - namespace party: the player's party records for role_get / role_set and
///   record placeholders. The engine's port reads and
///   writes the party given to party::attach(); tests link their own.
/// - namespace items: the bag the bag statements reach, the bag and shop
///   menus and the learn question of a move-teaching item; the engine's
///   defaults (src/script/script_items.cpp, script_items_bag.cpp) use the attached bag and the
///   text box's choice menu; tests link their own.
/// - namespace boxes: the storage boxes and party the box statements move
///   records between, and the boxes menu; the engine's defaults
///   (src/script/script_boxes.cpp, script_boxes_store.cpp) use the attached storage and party.
/// - namespace game: natives, the game's own actions (give an item, start a
///   battle, play a cutscene, ...). The engine's default
///   (src/script/script_game_default.cpp) knows none; a game builds its own
///   file defining game::native() instead of that one.
/// - What imported event scripts need beyond those: message modes,
///   object locks, removal, visibility and templates, doors, weather, fades,
///   metatiles, the respawn point, remembered warps (world), sound (audio),
///   marts (items) and the game's busy state (game). Their engine defaults
///   (src/script/script_port_defaults.cpp) are weak (CAPSULE_WEAK): the field
///   ones act through capsule::field, the rest do nothing at once; a game that
///   has them defines its own.
#pragma once

#include "capsule/core/types.h"
#include "capsule/hal/video.h"
#include "capsule/inventory/bag.h"
#include "capsule/monster/monster.h"
#include "capsule/script/data.h"
#include "capsule/storage/storage.h"
#include "capsule/text/encode.h"

#include <cstdint>

/// Presentation for the script VM.
namespace capsule::script::port
{

/// Shows text in the message box (opening it if closed), typed.
/// @param codes  encoded text ending with kCodeEnd
void message(const text::Code* codes);
/// Whether the message is still typing, or waits at a prompt or page break
/// (capsule/text/encode.h FA, FB). The VM calls it once per frame while it
/// waits for the message; a port goes on past a prompt or page break when
/// Accept or Back is pressed (the engine's port: text::layer::resume()).
/// @return true while typing or waiting there
bool message_busy();
/// Closes the message box.
void close_message();
/// Whether Accept or Back was pressed this frame (and consumes the press).
/// @return true once per press
bool button();
/// Opens a yes / no question under the current message.
void yesno_open();
/// The yes / no answer.
/// @return -1 while waiting, 0 = no (or Back), 1 = yes
int8_t yesno_poll();
/// Opens a menu.
/// @param options  @p count encoded option texts
/// @param count    1 to kMaxChoices
/// @param cancel   index Back selects, or kNoCancel
void choice_open(const text::Code* const* options, uint8_t count, uint8_t cancel);
/// The menu answer.
/// @return -1 while waiting, else the chosen index
int16_t choice_poll();

/// C3: menu_open() / menu_poll(): no answer yet.
inline constexpr int16_t kMenuWaiting = -1;
/// C3: MenuRequest::x / y: the port's place (the request had no kMenuAt).
inline constexpr uint8_t kMenuPortPlace = 0xFF;

/// C3: a positioned menu (the Menu op's request; the texts are the VM's for the call only: a port keeps a copy).
struct MenuRequest
{
   const text::Code* const* items;   ///< The options' texts.
   uint8_t count;                    ///< Options (1 to kMaxMenuItems).
   uint8_t x;                        ///< Its frame's left cell, or kMenuPortPlace.
   uint8_t y;                        ///< Its frame's top cell, or kMenuPortPlace.
   uint8_t cursor;                   ///< The option the cursor starts on.
   uint8_t columns;                  ///< Grid columns (1: a column).
   uint8_t rows;                     ///< Rows shown (0: every row; fewer than the rows: a scrolling list).
   uint8_t delay;                    ///< Frames before input, or kMenuStyleDelay (the port's).
   uint8_t cancel;                   ///< The answer for Back (with back) and for a menu that cannot open.
   bool back;                        ///< Back answers cancel (else it does nothing).
   bool fade_wait;                   ///< Input waits while the screen fades.
   bool anchor_end;                  ///< C20: x and y are the frame's bottom-right cell (a window growing from it).
   const text::Code* const* sizing;  ///< C20: the texts whose widest sizes the window (items, or with kMenuWidthAll
                                     ///< every list entry).
   uint8_t sizing_count;             ///< C20: their number.
   AssetKey style;                   ///< A text box style (asset::TextBox) for the port, or AssetKey{} (its own).
};

/// C3: opens a positioned menu.
/// @param request  what it shows and how it answers
/// @return kMenuWaiting while it waits for input, or an answer at once (the menu answered in its first frame, or
///         could not open: request.cancel)
int16_t menu_open(const MenuRequest& request);

/// C3: one frame of the menu menu_open() opened (the VM calls it once per frame while it waits).
/// @return kMenuWaiting while waiting, else the chosen option's index or the cancel value
int16_t menu_poll();

/// C25: save_open() / save_poll(): no answer yet.
inline constexpr int8_t kSaveWaiting = -1;

/// C25: asks the game to save (`save -> var(v);`): its save dialog, from its first frame. The default answers 0 at
/// once, as the engine has no save dialog; an app or a game that has one defines save_open() and save_poll().
/// @return kSaveWaiting while the dialog runs, or the answer at once: 1 saved, 0 not (declined, or failed)
int8_t save_open();

/// C25: one frame of the dialog save_open() opened (the VM calls it once per frame while it waits).
/// @return kSaveWaiting while it runs, else 1 saved or 0 not
int8_t save_poll();
/// Sets where the box shows from the next message on.
/// @param pos  0 bottom, 1 middle, 2 top
void message_position(uint8_t pos);
/// Opens a number entry (Up / Down change the digit, Left / Right pick it, A answers, B answers 0).
/// @param digits  1-9
void number_open(uint8_t digits);
/// The number entry's answer.
/// @return -1 while waiting, else the number
int32_t number_poll();
/// A key pressed since the last tick().
/// @return -1 while none was, else 1 A, 2 B, 3 Select, 4 Start, 5 Right, 6 Left, 7 Up, 8 Down, 9 R, 10 L
int8_t key_poll();
/// Advances the port one frame (input edges, cursor); called by
/// script::frame() once per frame, before any context runs.
void tick();

/// How the next message() types (MessageEx; the default: kMessage... bits clear, typed and waited for). The VM
/// calls it before each message() of a MessageEx and with 0 after it.
/// @param flags  kMessageInstant, kMessageAutoScroll (kMessageNoWait is the VM's)
void message_mode(uint8_t flags);

} // namespace capsule::script::port

/// The overworld for the object commands (B-21); the field module
/// (src/field/field.cpp) implements it, tests link their own.
namespace capsule::script::world
{

/// Starts a walk through anything (the reference games' scripted walk).
/// @param obj    local ID, or kObjectPlayer
/// @param dir    direction 0-3 (down, up, left, right)
/// @param steps  cells (0: just turns)
/// @return false when there is no such (shown) object
bool move(uint8_t obj, uint8_t dir, uint16_t steps);

/// Whether a walk would take every step by the field's movement rules (the `move ... checked` statement;
/// nothing moves): the walker's terrain, elevation, vehicle class (one that dismounts may step onto land) and the
/// objects in the way, or an object's (field::object_path_clear()).
/// @param obj    local ID, or kObjectPlayer
/// @param dir    direction 0-3 (down, up, left, right)
/// @param steps  cells
/// @return false when a step is blocked, or there is no such (shown) object
bool path_clear(uint8_t obj, uint8_t dir, uint16_t steps);

/// Whether a walk is still under way.
/// @param obj  local ID, or kObjectPlayer
/// @return true while it walks
bool moving(uint8_t obj);

/// Turns an object or the walker.
/// @param obj  local ID, or kObjectPlayer
/// @param dir  direction 0-3
void face(uint8_t obj, uint8_t dir);

/// Turns an object or the walker towards another.
/// @param obj    local ID, or kObjectPlayer
/// @param other  local ID, or kObjectPlayer
void face_toward(uint8_t obj, uint8_t other);

/// Shows or hides a map object.
/// @param obj  local ID
/// @param on   show it
void show(uint8_t obj, bool on);

/// Starts a move route (capsule/script/route.h), replacing one in progress.
/// @param obj   local ID, or kObjectPlayer
/// @param code  the route (flags byte, steps, End); stays valid (ROM)
/// @param len   its bytes
/// @param from_script  started by a script (wait_moves waits for it unless it repeats)
/// @return false when there is no such (shown) object
bool route(uint8_t obj, const uint8_t* code, uint16_t len, bool from_script);

/// Whether a route started by a script (not repeating) still runs.
/// @return true while one does
bool routes_busy();

/// A self switch of an object of the shown map.
/// @param obj     local ID
/// @param letter  0-3 (A-D)
/// @return its state (false for an object without self switches)
bool self_switch(uint8_t obj, uint8_t letter);

/// Sets a self switch (asserts for an object the compiler gave none).
/// @param obj     local ID
/// @param letter  0-3
/// @param on      set
void set_self_switch(uint8_t obj, uint8_t letter, bool on);

/// A game value.
/// @param q    what
/// @param obj  local ID or kObjectPlayer, for the per-object queries
/// @return its value
int32_t query(Query q, uint8_t obj);

/// Moves the player to a map (the same one too) with a transition.
/// @param map         the map's asset key
/// @param x           cell column
/// @param y           cell row
/// @param facing      direction, or kKeepFacing
/// @param transition  Transition, or kTransitionDefault
void warp(AssetKey map, int16_t x, int16_t y, uint8_t facing, uint8_t transition);

/// Whether a warp is still under way.
/// @return true until the new map is shown
bool warping();

/// Puts an object or the player on a cell at once.
/// @param obj     local ID or kObjectPlayer
/// @param x       column
/// @param y       row
/// @param facing  direction, or kKeepFacing
void place(uint8_t obj, int16_t x, int16_t y, uint8_t facing);

/// Pans the camera (dir 0-3), or back to the player (dir 4).
/// @param dir    direction or 4
/// @param cells  cells
/// @param speed  1-4 (as route speeds)
void scroll(uint8_t dir, int16_t cells, uint8_t speed);

/// Whether the camera is still panning.
/// @return true while it is
bool scrolling();

/// Tints the screen towards a color.
/// @param color     the color
/// @param strength  0 (off) to 16 (the color)
/// @param frames    frames to get there (0: at once)
void tint(hal::video::Color color, uint8_t strength, uint16_t frames);

/// Flashes the screen with a color, fading back over frames.
/// @param color   the color
/// @param frames  1-65535
void flash(hal::video::Color color, uint16_t frames);

/// Shakes the screen.
/// @param power   pixels
/// @param frames  frames
void shake(uint8_t power, uint16_t frames);

/// Starts the countdown timer (shown on screen).
/// @param seconds  1-5999
void timer_start(int32_t seconds);

/// Stops the countdown timer.
void timer_stop();

/// Turns encounters on or off.
/// @param on  on
void encounters(bool on);

/// Changes the walker's vehicle class (implemented by capsule::field).
/// @param vehicle  vehicle class (the compiler checks it against the world)
void set_vehicle(uint8_t vehicle);

/// Sets the shown map's darkness level until the next map (implemented by capsule::overworld; weak, so a game with
/// its own darkness keeps it).
/// @param level  0 (lit) to map::kMaxDarkness
void set_darkness(uint8_t level);

/// C9: changes the darkness level gradually (DarknessFade; the default, capsule::overworld: set_darkness() at once).
/// @param level  0 (lit) to map::kMaxDarkness
void fade_darkness(uint8_t level);

/// C9: whether a darkness change still runs (the default: never).
/// @return true while it does
bool darkness_fading();

/// C9: redraws the shown view after cell changes (MapView Redraw; the default does nothing: the engine draws its
/// cell edits at once).
void redraw_map();

/// C9: shows the shown map with another map's terrain (MapView Layout; the default, capsule::overworld:
/// map::set_layout() with kWorld map n - 1, 0 its own).
/// @param n  the map, 1 on, or 0
void set_layout(int32_t n);

/// C9: sets an argument the next visual field animations read (Animation Arg; the default keeps nothing: the engine
/// has no visual field animations).
/// @param index  the argument
/// @param value  its value
void animation_arg(uint8_t index, int32_t value);

/// C9: starts a visual field animation (Animation Start; the default runs nothing).
/// @param id  the game's animation
void animation_start(int32_t id);

/// C9: whether a visual field animation has ended (Animation Wait polls it; the default: always).
/// @param id  the game's animation
/// @return true when it has
bool animation_done(int32_t id);

/// C9: the camera follows an invisible mover on the walker's cell (Camera Detach; the default, capsule::overworld:
/// field::spawn_camera()).
void camera_detach();

/// C9: the camera follows the walker again (Camera Attach; the default: field::remove_camera()).
void camera_attach();

/// C9: shakes the view (Camera Shake; the default, capsule::overworld: shake() by the larger offset for count x
/// delay frames).
/// @param vertical    pixels up and down
/// @param horizontal  pixels left and right
/// @param count       shakes
/// @param delay       frames between them
/// @param sound       C26: the shake's sound plays (`silent`: none)
void camera_shake(int32_t vertical, int32_t horizontal, int32_t count, int32_t delay, bool sound);

/// M6a K1: a clock value (Clock Hour / Weekday / Season / Days; the engine library's default:
/// capsule/core/clock.h, src/script/script_clock.cpp; a program without it: 0, src/script/script_clock_none.cpp).
/// @param kind  which
/// @return it
int32_t clock_value(ClockOp kind);

/// M6a K1: Wait (Clock Wait: clock::wait()).
/// @param hours  hours to add
/// @return true when done
bool clock_wait(int32_t hours);

/// M6a K1: the world clock back to the real-time clock (Clock Reset: clock::reset_wait()).
void clock_reset();

/// M6a K2: a plot operation (Plot; the engine library's default: capsule/plots/plots.h, src/script/script_plot.cpp;
/// a program without it: nothing, 0, src/script/script_plot_none.cpp).
/// @param kind  which
/// @param id    the plot
/// @param crop  Plant: the crop (index + 1)
/// @return Pick: the items picked; Stage / Crop / Yield: the value; the others: 0
int32_t plot_op(PlotOp kind, int32_t id, int32_t crop);

/// M6a K4: the time events' day (Clock Events; the engine library's default: clock::events(); a game with its own
/// clock runs its time events here; a program without the engine library: 0).
/// @return the days passed since they last ran
int32_t clock_events();

/// C12: shows the shown map's name banner (MapView Banner; the default, capsule::overworld: the location banner a map
/// shows on arrival, when the map has a location).
void show_map_banner();

/// C12: shows a creature's picture in a framed window (Picture Show; the default shows nothing: the engine has no
/// picture window yet).
/// @param species  the species
/// @param x        the window's cell column
/// @param y        its cell row
void picture_show(int32_t species, int32_t x, int32_t y);

/// C12: hides the picture (Picture Hide; the default: nothing to hide).
/// @return true when its close holds the script (then picture_busy() is polled from the next frame)
bool picture_hide();

/// C12: whether the picture's close still runs (polled once a frame while the script waits; the default: never).
/// @return true while it does
bool picture_busy();

/// C12: opens one of the game's screens (Screen; the game numbers them; the default opens nothing).
/// @param screen  the game's screen
/// @return true when it holds the script until the field is back (then screen_busy() is polled from the next frame)
bool open_screen(int32_t screen);

/// C12: whether the screen opened last still holds the script (polled once a frame; the default: never).
/// @return true while it does
bool screen_busy();

/// Warps to the recorded escape point (capsule/script/field_actions.h escape_point(); implemented by
/// capsule::overworld), as `warp` does.
/// @param transition  Transition, or kTransitionDefault
/// @return false when none is recorded (nothing happens)
bool escape(uint8_t transition);

/// @name the script ports
///@{

/// Stops the objects' own movement (lock / lock all; the default: field::lock()).
/// @param self  the context's object (kNoSelf: none)
/// @param all   every object (lockall), else all but the walker's partner in talk
void lock(uint8_t self, bool all);

/// Lets the objects move on their own again (the default: field::release()).
/// @param self  the context's object
/// @param all   every object
void release(uint8_t self, bool all);

/// Removes a map object from the shown map until its hide flag clears (the default: hides it and sets its
/// template's hide flag, so it stays away).
/// @param obj  local ID
void remove(uint8_t obj);

/// Shows or hides an object's sprite where it stands; it still blocks (the default: field::set_object_visible()).
/// @param obj  local ID, or kObjectPlayer
/// @param on   shown
void set_visible(uint8_t obj, bool on);

/// Changes an object's template on the shown map until the next map (the default: field::set_template_cell() for
/// Pos and Here; Movement does nothing).
/// @param obj   local ID
/// @param kind  TemplateOp
/// @param a     Pos: column; Movement: the game's movement number
/// @param b     Pos: row
void set_template(uint8_t obj, TemplateOp kind, int32_t a, int32_t b);

/// A door's animation on a cell (the default plays the door bound to the cell, capsule/field/doors.h).
/// @param kind  DoorOp (not Wait)
/// @param x     column
/// @param y     row
void door(DoorOp kind, int16_t x, int16_t y);

/// Whether a door animation runs.
/// @return true while one does (the default: field::doors::busy())
bool door_busy();

/// Applies or clears a cell override set (the default: map::set_override_set() on the shown
/// map, the set's flag or variable written when it persists).
/// @param set    index into map::kWorld.override_sets
/// @param apply  apply it (else clear it)
void override_set(uint16_t set, bool apply);

/// The weather (the default: nothing).
/// @param kind   WeatherOp
/// @param value  Set: the game's weather number
void weather(WeatherOp kind, int32_t value);

/// Fades the screen (the default: nothing).
/// @param kind   FadeOp
/// @param speed  frames per step (0: the default)
/// @param flags  kFadeSwap
void fade(FadeOp kind, uint8_t speed, uint8_t flags);

/// Whether a fade runs.
/// @return true while one does (the default: false)
bool fading();

/// Changes a cell of the shown map until the next map (the default: nothing).
/// @param x       column
/// @param y       row
/// @param tile    the game's metatile number
/// @param solid   collision on
void set_metatile(int16_t x, int16_t y, int32_t tile, bool solid);

/// C27: changes every cell of the shown map with a behavior until the next map, without drawing (`set_metatiles`; the
/// default: nothing, as set_metatile()'s). A game decides which cells the map covers (its border too).
/// @param behavior  the world's behavior index
/// @param tile      the game's metatile number
/// @param solid     collision on
void set_metatiles(int32_t behavior, int32_t tile, bool solid);

/// C27: a cell flipped between two metatiles in the background (`flicker_metatile`).
struct Flicker
{
   int16_t x = 0;        ///< Column.
   int16_t y = 0;        ///< Row.
   int32_t first = 0;    ///< The metatile it starts from (the second shows at the first flip).
   int32_t second = 0;   ///< The other metatile.
   int32_t times = 0;    ///< Flips: an odd count ends on the second.
   int32_t frames = 0;   ///< Frames between flips.
   bool solid = false;   ///< Collision on.
};

/// C27: starts a flicker (the view drawn at each flip); the script goes on at once. The default shows the last state at
/// once through set_metatile(), as the engine runs no field tasks for it.
/// @param f  the flicker
void flicker_metatile(const Flicker& f);

/// Sets the respawn point (the default: nothing).
/// @param value  the game's numbering
void set_respawn(int32_t value);

/// C18: the respawn point (the `respawn` query; the default answers 0, as the engine keeps none of its own).
/// @return the game's numbering, 0 for none
int32_t respawn();

/// C30: the player's id number (the `player_id` query; the default answers 0, as the engine keeps none of its own).
/// @return the game's id
int32_t player_id();

/// C19: a text the game builds at run time (a `buffer(N)` text: kTextBuffer). The default (src/script/script.cpp)
/// answers the empty text, as the engine keeps no buffers of its own.
/// @param index  the game's buffer number
/// @return its codes, kCodeEnd-terminated (never null)
const text::Code* text_buffer(int32_t index);

/// Remembers a warp destination (the default: nothing).
/// @param slot  WarpSlot
/// @param map   the map's asset key
/// @param x     column (or the game's warp number)
/// @param y     row
void set_warp(WarpSlot slot, AssetKey map, int32_t x, int32_t y);

/// C26: the `dynamic_warp_map` query's answer: none remembered.
inline constexpr int32_t kNoWarpMap = 0xFFFF;

/// C26: the map a remembered warp leads to (the `dynamic_warp_map` query). The default answers kNoWarpMap, as the
/// engine keeps no warp slots of its own (set_warp() is the game's).
/// @param slot  WarpSlot
/// @return the map's index (world_ids.h MAP_...), or kNoWarpMap
int32_t warp_map(WarpSlot slot);

/// C29: moves the player to the destination a slot remembers (`warp to <slot>`), with a transition; the game picks
/// the cell where the slot keeps none (a hole's: the player's). The VM then waits while warping(). The default
/// answers false, as the engine keeps no warp slots of its own (set_warp() is the game's).
/// @param slot        WarpSlot
/// @param transition  Transition, or kTransitionDefault
/// @return true when a warp started; false: nothing remembered, the script goes on
bool warp_to(WarpSlot slot, uint8_t transition);

/// C1b: the spotter group the field last formed (the spotters that saw the walker together, in approach order;
/// encounter load reads it; the default: field::spotters()).
/// @param objects  receives up to max local IDs
/// @param scripts  receives their scripts (the objects' active pages')
/// @param max      the arrays' size
/// @return how many it wrote
uint8_t spotters(uint8_t* objects, uint16_t* scripts, uint8_t max);

/// C1b: walks an object up to the walker as a spotter does (encounter approach; the default: field::approach()).
/// @param obj  local ID
/// @return false when it cannot (no such object, or another walk-up runs): nothing to wait for
bool approach(uint8_t obj);

/// C1b: whether approach()'s walk-up still runs.
/// @return true while it does (the default: field::approaching())
bool approaching();

/// C2: places a prop (the default: field::place_prop() with the sprite asset; nothing for a key that names none).
/// @param id         the script's number for it
/// @param sprite     its sprite's asset key
/// @param x          its cell's column
/// @param y          row
/// @param elevation  its level
/// @param facing     direction (0 down, 1 up, 2 left, 3 right)
void place_prop(uint8_t id, AssetKey sprite, int32_t x, int32_t y, uint8_t elevation, uint8_t facing);

/// C2: turns a prop (the default: field::face_prop()).
/// @param id      its number
/// @param facing  direction
void face_prop(uint8_t id, uint8_t facing);

/// C2: removes a prop (the default: field::remove_prop()).
/// @param id  its number
void remove_prop(uint8_t id);

/// C2: fixes an object's draw order among the sprites, or gives it back to the world's rule (the default:
/// field::set_fixed_order()).
/// @param obj    local ID, or kObjectPlayer
/// @param fixed  fixed (else the world's rule)
/// @param order  the sub-priority while fixed (0 front)
void set_order(uint8_t obj, bool fixed, uint8_t order);

/// C5: shows, updates or hides a counter box (the default: the value in the text layer's banner, its label before
/// it; a game's port draws its own boxes).
/// @param op     Show, Update or Hide
/// @param box    the scripts manifest's counters index (script_ids.h COUNTER_...)
/// @param value  its variable's value now
/// @param x      Show: its left cell
/// @param y      Show: its top cell
/// @param label  Show: its label (the manifest's, or its name), else nullptr
void counter(CounterOp op, uint8_t box, int32_t value, uint8_t x, uint8_t y, const text::Code* label);

/// C6: adds to a game statistic without a variable (a stat bound to a variable is added there by the VM and never
/// reaches the port). G2: the default adds to the engine's counter (capsule/stats/stats.h add(): within 0 and the
/// stat's max); a game whose manifest says "stats_port": true may replace it and keep its own rules.
/// @param stat    the scripts manifest's stats index (script_ids.h STAT_...)
/// @param amount  what to add (the game keeps its own cap)
void add_stat(uint8_t stat, int32_t amount);

/// D-36 §3.3 N2: a game statistic's value (StatGet; weak: the default reads the engine's counter,
/// capsule::stats::get(), at most INT32_MAX).
/// @param stat  the manifest's stat (script_ids.h STAT_...)
/// @return its value
int32_t stat(uint8_t stat);
///@}

} // namespace capsule::script::world

/// Sound for the script VM (the default: silence; src/script/script_port_defaults.cpp).
namespace capsule::script::audio
{

/// Plays music, a sound effect, a fanfare or a cry.
/// @param kind  SoundOp
/// @param args  the operands (the game's numbering)
/// @param argc  how many
void play(SoundOp kind, const int32_t* args, uint8_t argc);

/// Whether a sound still plays.
/// @param kind  SoundWait
/// @return true while it does (the default: false)
bool playing(SoundWait kind);

} // namespace capsule::script::audio

/// The player's party records (RoleGet, RoleSet, record placeholders).
namespace capsule::script::party
{

/// Reads an element of a party record's role.
/// @param slot     party slot
/// @param role     the role (monster::RoleId: an engine role or a custom role of the layout)
/// @param element  element index
/// @return its value (values above INT32_MAX read as INT32_MAX); 0 for an empty slot or a role the layout
///         does not hold
int32_t role_get(uint8_t slot, uint8_t role, uint8_t element);

/// D-36 §3.3 N2: some bits of an element of a party record's role (RoleBits): role_get() stops at INT32_MAX, so a role
/// of 32 bits (a seed, an owner's id) is read in parts.
/// @param slot     party slot
/// @param role     the role
/// @param element  element index
/// @param first    the lowest bit read
/// @param count    how many bits (1 to 31)
/// @return their value; 0 for an empty slot or a role the layout does not hold
int32_t role_bits(uint8_t slot, uint8_t role, uint8_t element, uint8_t first, uint8_t count);

/// Writes an element of a party record's role (truncated to the role's width; negative values write 0).
/// Does nothing for an empty slot or a role the layout does not hold.
/// @param slot     party slot
/// @param role     the role
/// @param element  element index
/// @param value    new value
void role_set(uint8_t slot, uint8_t role, uint8_t element, int32_t value);

/// Gives the engine's port (src/script/script_port_hal.cpp) the party role_get() and role_set() reach
/// (a game calls it once its party exists; ports linked by tests ignore it).
/// @param records  the party, or nullptr (every role reads 0)
void attach(monster::Party* records);

/// C7: heals the party (Party Heal): every member's resources full, its status cleared (the default:
/// battle::fill_resources() and primary_status 0 for each member of the party boxes::attach() gave; every party
/// default works on that party).
void heal();

/// @name D-36 §3.3 N1: the record reads
/// What the default searches (count(), find_move(), lead(), count_alive(), find_species(), member_field();
/// src/script/script_party_find.cpp) read of a party. The defaults (src/script/script_party.cpp) ask the battle data
/// and the egg rules; a game whose records mean something else defines the five and keeps the searches.
///@{

/// record_species()'s answer for a species the game does not know.
inline constexpr uint16_t kNoRecordSpecies = 0xFFFF;

/// Whether a party slot holds a member (the default: a slot below the party's count).
/// @param p     the party
/// @param slot  the slot, below monster::kMaxPartySize
/// @return true when it does
bool record_used(const monster::Party& p, int32_t slot);

/// Whether a record is an egg (the default: combine::is_egg()).
/// @param rec  the record
/// @return true for an egg
bool record_egg(const monster::Record& rec);

/// The species scripts see in a record (the default: the species_key role's species index, an egg's too).
/// @param rec  the record
/// @return it, or kNoRecordSpecies
uint16_t record_species(const monster::Record& rec);

/// Whose a record is (`member <slot> owner`; the default: the player's, as the engine keeps no player's name).
/// @param rec  the record
/// @return it
MemberOwner record_owner(const monster::Record& rec);

/// The value an empty move slot holds (the default: monster::kNoMove).
/// @return it
uint16_t empty_move();
///@}

/// D-36 §3.3 N1: where stash() keeps its copy (the default: a buffer of its own,
/// src/script/script_party_stash_buffer.cpp, linked only when the game keeps the default).
/// @param writing  stash() is about to write it (else restore() is about to read it)
/// @return the copy, or nullptr when there is none to read
monster::Party* stash_party(bool writing);

/// C7: keeps a copy of the party (Party Stash; the default: in stash_party()).
void stash();

/// C7: puts the stashed party back (Party Restore; the default: nothing before a stash).
void restore();

/// C7: counts the party's members (Party Count).
/// @param hatched  leave eggs out (the default: record_egg())
/// @return how many
int32_t count(bool hatched);

/// C7: finds the first hatched member knowing a move (Party Find).
/// @param move     move index
/// @param slot     its slot, or the party's size (monster::kLayout.party_size) when none knows it
/// @param species  its species (the default: record_species()), set when one is found
/// @return true when one knows it
bool find_move(uint16_t move, int32_t& slot, int32_t& species);

/// C8: gives a new creature (Party Give): the party when it has room, else the boxes. The default builds it with
/// battle::make_monster() (the gameplay stream) and sets its held item.
/// @param species  species index
/// @param level    its level
/// @param item     its held item (0: none)
/// @return kGivenParty, kGivenBoxes or kGivenNone
int32_t give(uint16_t species, uint8_t level, uint16_t item);

/// C8: gives a new egg (Party GiveEgg; the default: built at level 1, then combine::make_egg() with the first
/// egg-delivering method's cycle steps; kGivenNone without eggs).
/// @param species  species index
/// @return kGivenParty, kGivenBoxes or kGivenNone
int32_t give_egg(uint16_t species);

/// C13: the lead: the first hatched member (Party Lead).
/// @return its slot, 0 when every member is an egg or the party is empty
int32_t lead();

/// C13: counts the hatched members with hit points (Party CountAlive; the default reads the CurrentHp role).
/// @param except  a slot left out, or kNoMember
/// @return how many
int32_t count_alive(int32_t except);

/// C13: whether a hatched member's species has a type (Party HasType; the default: the battle data's species types,
/// in the engine's type numbers).
/// @param type  the type
/// @return true when one has it
bool has_type(int32_t type);

/// C13: one member's data (Member).
/// @param slot   its party slot
/// @param field  what: its species (the default: record_species()), 1 for an egg, its
///               known moves, its friendship (the default: the layout's custom role `friendship`, 0 without one)
/// @return it, 0 for an empty slot
int32_t member_field(int32_t slot, MemberField field);

/// D-36 §3.3 N2: a member forgets the move in a slot (Party Forget): the later ones move up, each with its points and
/// raises (the default: the Moves, Pp and PpUps roles), and the last slot is empty.
/// @param slot       its party slot (nothing for an unused one)
/// @param move_slot  the move slot (nothing past the last)
void forget_move(int32_t slot, int32_t move_slot);

/// C15: a field of a party member's record by the game's id (Member Data: `member <slot> data <id>`). The engine
/// library's default reads id as a monster role id (capsule/monster/monster.h RoleId, element 0); a game whose
/// records are its own answers its own ids.
/// @param slot  its party slot
/// @param id    the field's id
/// @return it, 0 for an empty slot or an unknown field
int32_t member_data(int32_t slot, int32_t id);

/// C15: the first party member of a species (`party find species`; an egg is none).
/// @param species  the species
/// @return its slot, or the party's size (monster::kLayout.party_size) when none is
int32_t find_species(int32_t species);

} // namespace capsule::script::party

/// The bag, shops and move teaching from scripts. The engine's defaults work on the bag given to attach()
/// (src/script/script_items_bag.cpp) and show the menus in the text box through the port's choice menu
/// (src/script/script_items.cpp); a game replaces any of them by defining it (link time). give(), take() and count()
/// are weak, so a game with its own bag rules defines those three and keeps the default menus.
namespace capsule::script::items
{

/// Gives the defaults the bag scripts give to and take from (a game calls it once its bag exists).
/// @param bag  the bag, or nullptr (every give and take fails, every count is 0)
void attach(inventory::Bag* bag);

/// The attached bag.
/// @return it, or nullptr
inventory::Bag* bag();

/// Puts items into the bag (ItemGive).
/// @param item  item id
/// @param n     how many
/// @return true if the bag took all of them
bool give(uint16_t item, int32_t n);

/// Takes items from the bag (ItemTake).
/// @param item  item id
/// @param n     how many
/// @return true if the bag held that many (they are gone)
bool take(uint16_t item, int32_t n);

/// How many of an item the bag holds (ItemCount).
/// @param item  item id
/// @return the count
int32_t count(uint16_t item);

/// C7: whether the bag takes more of an item (ItemQuery Room; the default: inventory::room_for()).
/// @param item  item id
/// @param n     how many
/// @return true when n more fit
bool room(uint16_t item, int32_t n);

/// C7: an item's pocket (ItemQuery Pocket; the default: its inventory data's pocket, inventory::kNoPocket for none).
/// @param item  item id
/// @return the pocket
int32_t pocket(uint16_t item);

/// D-36 §3.3 N1: the attached bag's pocket that is the player's PC item storage (a store: kPocketStore in
/// capsule/inventory/data.h).
/// @return its index (the default: inventory::kNoPocket, no PC storage)
uint8_t pc_pocket();

/// C30: whether the player's PC item storage holds n of an item (ItemQuery Pc). The default looks for one slot of
/// pc_pocket() holding that many (not the slots' total), and answers false without one.
/// @param item  item id
/// @param n     how many
/// @return true when it holds n
bool in_pc(uint16_t item, int32_t n);

/// Opens the bag menu (BagOpen).
void bag_open();

/// Polls the bag menu.
/// @return -1 while it is open, else the chosen item (0: none)
int32_t bag_poll();

/// Opens a shop list (Shop): the shop's items at their prices, paid from a script variable.
/// @param shop   shop index (battle_ids.h SHOP_...)
/// @param money  the variable holding the money
void shop_open(uint8_t shop, VarId money);

/// Polls the shop list.
/// @return true while it is open
bool shop_poll();

/// Asks which move a party member forgets for a move a used item teaches (a field use's learn offer,
/// capsule/inventory/use.h).
/// @param member  party slot
/// @param move    the offered move
void learn_open(uint8_t member, uint16_t move);

/// Polls the learn question.
/// @return -1 while it is open, else the move slot to forget or battle::kKeepMoves (0xFF) to keep every move
int16_t learn_poll();

/// Opens a mart list (Mart; the default: nothing, it closes at once).
/// @param kind   the game's mart kind (0: items)
/// @param items  @p count little-endian 16-bit item numbers (in the bytecode: unaligned)
/// @param count  items
void mart_open(uint8_t kind, const uint8_t* items, uint16_t count);

/// Polls the mart list.
/// @return true while it is open
bool mart_poll();

} // namespace capsule::script::items

/// The storage boxes for the script VM's box statements; the engine's defaults
/// (src/script/script_boxes.cpp) move records between the attached party and storage and show the boxes in the
/// text box's choice menu; tests link their own.
namespace capsule::script::boxes
{

/// Gives the defaults the storage and the party the box statements move records between (a game calls it once
/// they exist).
/// @param st     the storage boxes, or nullptr (every move fails, every count is 0)
/// @param party  the party, or nullptr
void attach(storage::Storage* st, monster::Party* party);

/// C7: the party attach() gave (the default party statements' party too).
/// @return it, or nullptr
monster::Party* party();

/// The attached storage.
/// @return it, or nullptr
storage::Storage* attached();

/// D-36 §3.3 N1, N2: whether a storage slot holds a record, which the queries below ask (the default: storage::used();
/// a game whose code writes its slots in place, without the storage's used marks, answers from the slot itself).
/// @param st    the storage
/// @param slot  the slot
/// @return true when it does
bool slot_used(const storage::Storage& st, int slot);

/// Records the boxes hold (BoxCount; C16: weak, as the queries below).
/// @return the count
int32_t count();

/// C16: the boxed records that are not eggs (Boxes Hatched). The engine library's default reads the attached
/// storage (src/script/script_boxes_find.cpp, through party::record_egg()); a program without records' meanings
/// counts every one (src/script/script_party_none.cpp).
/// @return the count, 0 without storage
int32_t hatched();

/// D-36 §3.3 N2: whether a boxed record that is not an egg knows a move (Boxes FindMove;
/// src/script/script_boxes_find.cpp).
/// @param move  the move
/// @return true when one does
bool find_move(uint16_t move);

/// C16: the free slots of the boxes (Boxes Free; src/script/script_boxes_store.cpp).
/// @return the count, 0 without storage
int32_t free();

/// C16: the current box, the one a deposit tries first (Boxes Current; src/script/script_boxes_store.cpp).
/// @return it, 0 without storage
int32_t current();

/// Moves a party member into the first free slot (BoxDeposit; the party keeps at least one member).
/// @param member  party member index
/// @return true if it went
bool deposit(int32_t member);

/// Moves a boxed record to the end of the party (BoxWithdraw).
/// @param slot  storage slot
/// @return true if it came (a free party slot and a used storage slot)
bool withdraw(int32_t slot);

/// Opens the boxes menu (BoxesOpen).
void open();

/// Polls the boxes menu.
/// @return -1 while it is open, else the chosen box + 1 (0: none)
int32_t poll();

} // namespace capsule::script::boxes

/// C21: the species records (the Dex statement). G3: the defaults (src/script/script_dex.cpp) answer from the
/// engine's records (capsule/dex/dex.h: every entry for both counts, the id as the entry); "regional", "complete"
/// and the national mode are the game's own rules (0 and nothing by default). D-45: param(), in_area(), number(),
/// held_item() and held_chance() answer from the project's bestiary (capsule/bestiary/bestiary.h; 0 without one);
/// D-51: tier() and shown() too; D-52: raise(), research_points() and research_level().
namespace capsule::script::dex
{

/// The species seen or caught.
/// @param caught    caught (else seen)
/// @param regional  only the game's regional list (else every species)
/// @return the count
int32_t count(bool caught, bool regional);

/// Whether one species was seen or caught.
/// @param caught   caught (else seen)
/// @param id       the species id
/// @return 1 or 0
int32_t species(bool caught, int32_t id);

/// Whether the game's completion rule holds.
/// @param regional  the regional list's rule (else the whole dex's)
/// @return 1 or 0
int32_t complete(bool regional);

/// Whether national mode is on.
/// @return 1 or 0
int32_t national();

/// Turns national mode on.
void enable_national();

/// D-45: a bestiary entry's parameter (`dex param`; default: capsule::bestiary::number(), a number, choice, flags,
/// species or area parameter, ROM or save).
/// @param entry  the bestiary entry (1 to its entries)
/// @param id     the parameter (bestiary_ids.h BESTIARY_PARAM_...)
/// @return its value, or 0 (no such entry or parameter)
int32_t param(int32_t entry, int32_t id);

/// D-45: whether a bestiary entry's habitat lists an area (`dex area`; default: capsule::bestiary::in_area()).
/// @param entry  the bestiary entry
/// @param area   the area (bestiary_ids.h BESTIARY_AREA_...)
/// @return 1 or 0
int32_t in_area(int32_t entry, int32_t area);

/// in_level()'s kinds of level (capsule::bestiary::Level's numbers).
inline constexpr int32_t kLevelWorld = 0;       ///< A world.
inline constexpr int32_t kLevelRegion = 1;      ///< A region.
inline constexpr int32_t kLevelSubregion = 2;   ///< A subregion.
inline constexpr int32_t kLevelKinds = 3;       ///< Kinds of level.

/// Whether a bestiary entry's habitat lists an area under a level of the worlds tree (`dex in subregion|region|world`;
/// default: capsule::bestiary::in_level()).
/// @param entry  the bestiary entry
/// @param level  the kind of level (kLevelWorld, kLevelRegion, kLevelSubregion)
/// @param index  its index (world_ids.h WORLD_... / REGION_... / SUBREGION_...)
/// @return 1 or 0
int32_t in_level(int32_t entry, int32_t level, int32_t index);

/// One of a bestiary entry's unowned held items (`dex held item`; default: capsule::bestiary::held_item()).
/// @param entry  the bestiary entry
/// @param k      the item's index in its list (0 first)
/// @return the item id, or 0 (none: no such item, or the bestiary declares no held_items function)
int32_t held_item(int32_t entry, int32_t k);

/// The chance of one of a bestiary entry's unowned held items (`dex held chance`; default:
/// capsule::bestiary::held_chance()).
/// @param entry  the bestiary entry
/// @param k      the item's index in its list
/// @return hundredths of a percent (10000: always; 0: no such item)
int32_t held_chance(int32_t entry, int32_t k);

/// D-45: a bestiary entry's number in a dex (`dex number`; default: capsule::bestiary::number_in()).
/// @param dex    the dex (bestiary_ids.h BESTIARY_DEX_...)
/// @param entry  the bestiary entry
/// @return its number, or 0 (not in that dex)
int32_t number(int32_t dex, int32_t entry);

/// D-51: a bestiary entry's spawn-rarity tier in an area by a method (`dex tier`; default:
/// capsule::bestiary::tier()).
/// @param entry   the bestiary entry
/// @param area    the area (bestiary_ids.h BESTIARY_AREA_...)
/// @param method  the encounter method (encounter_ids.h), or -1: the record's most common tier
/// @return the tier (bestiary_ids.h BESTIARY_TIER_...), or 255 (none)
int32_t tier(int32_t entry, int32_t area, int32_t method);

/// D-51: whether a bestiary entry shows a parameter or function by the reveal rules (`dex shown`; default:
/// capsule::bestiary::shown()).
/// @param entry    the bestiary entry
/// @param subject  the parameter (BESTIARY_PARAM_...) or function (BESTIARY_FUNCTION_...)
/// @return 1 or 0
int32_t shown(int32_t entry, int32_t subject);

/// D-52: adds to a bestiary entry's save parameter, kept within its range (`dex raise`; default:
/// capsule::bestiary::add(): a research counter the game raises itself).
/// @param entry   the bestiary entry
/// @param id      the save parameter (BESTIARY_PARAM_...)
/// @param amount  what to add (negative: take away)
/// @return its new value, or 0 (no such entry, or not a save parameter)
int32_t raise(int32_t entry, int32_t id, int32_t amount);

/// D-52: a bestiary entry's research points (`dex research points`; default: capsule::bestiary::research_points()).
/// @param entry  the bestiary entry
/// @return the points (0: no research function)
int32_t research_points(int32_t entry);

/// D-52: a bestiary entry's research level (`dex research level`; default: capsule::bestiary::research_level()).
/// @param entry  the bestiary entry
/// @return the level (0: none reached, or no research function)
int32_t research_level(int32_t entry);

} // namespace capsule::script::dex

/// The game's natives.
namespace capsule::script::game
{

/// Result of a native call.
enum class NativeStatus : uint8_t
{
   Done,              ///< Finished; the result is used.
   Wait,              ///< Not finished: called again next frame with the same arguments.
   NUM_NATIVE_STATUS  ///< Number of results.
};

/// Runs a native (IDs from script_ids.h, NATIVE_...).
/// @param id      the native
/// @param args    @p argc arguments, already evaluated
/// @param argc    0 to kMaxNativeArgs
/// @param result  result value (written when Done)
/// @return Done or Wait
NativeStatus native(uint16_t id, const int32_t* args, uint8_t argc, int32_t& result);

/// Whether the game is busy with something a native started over frames (WaitState; the default: false).
/// @return true while it is
bool state_busy();

/// C4: the name of a kind's id for the Name op (a script's `name <slot> = <kind> <id> [count <n>];`). The engine's
/// default (src/script/script_names.cpp) names the engine's kinds (NameKind: the battle data's items, species and
/// moves, the party's nicknames) and nothing for a game's own (kFirstGameNameKind on); a game with its own tables or
/// kinds defines it.
/// @param kind      NameKind, or kFirstGameNameKind + the scripts manifest's name_kinds index (script_ids.h
///                  NAME_KIND_...)
/// @param id        the id (an item, a species, a party slot, ...)
/// @param count     the count, for a plural (1 without one)
/// @param counted   the statement gave a count
/// @param out       where the codes go (no kCodeEnd)
/// @param capacity  most codes (a name slot's: text::kMaxPlaceholderCodes)
/// @return codes written, 0 to @p capacity (0: no name)
int name_text(uint8_t kind, int32_t id, int32_t count, bool counted, text::Code* out, int capacity);

} // namespace capsule::script::game
