/// @file
/// The overworld runner (see capsule/overworld/overworld.h) and the
/// overworld side of the script VM (capsule::script::world).
#include "capsule/overworld/overworld.h"

#include "capsule/core/assert.h"
#include "capsule/core/memory.h"
#include "capsule/core/saturate.h"
#include "capsule/encounter/encounter.h"
#include "capsule/exclude_config.h"
#include "capsule/field/doors.h"
#include "capsule/field/field.h"
#include "capsule/script/field_actions.h"
#include "capsule/script/field_effects.h"
#include "capsule/script/step_effects.h"
#include "capsule/gfx/background.h"
#include "capsule/gfx/palette.h"
#include "capsule/gfx/sprites.h"
#include "capsule/hal/input.h"
#include "capsule/hal/video.h"
#include "capsule/map/map.h"
#include "capsule/map/world_tree.h"
#include "capsule/overworld/fade.h"
#include "capsule/overworld/locations.h"
#include "capsule/overworld/stages.h"
#include "capsule/overworld/trace.h"
#include "capsule/script/port.h"
#include "capsule/script/script.h"
#include "capsule/seq/presenter.h"
#include "capsule/seq/sequence.h"
#include "capsule/text/placeholder.h"
#include "capsule/text/text_layer.h"

namespace capsule::overworld
{
namespace
{

namespace video = hal::video;
using script::Transition;

constexpr uint16_t kNoMap = 0xFFFF;              ///< shown_map(): no map shown.
constexpr unsigned kAllBanks = 0xFFFFFFFFu;      ///< Palette fade mask of every BG and OBJ bank.
constexpr uint8_t kNoFade = 0xFF;                ///< State::fade_coef before any fade was set.
constexpr int kByteOfBitShift = 3;               ///< Visited bits: location to its byte (loc / 8).
constexpr int kBitInByteMask = 7;                ///< Visited bits: location's bit in its byte (loc & 7).
constexpr int32_t kStepsMask = 0x7FFFFFFF;       ///< Query::Steps: the step count as a non-negative int32_t.
constexpr int32_t kMaxShakePower = 0xFF;          ///< C9: largest shake power (8 bits).
constexpr int32_t kMaxShakeFrames = 0xFFFF;       ///< C9: longest shake (16-bit frames).

/// @name Banner
///@{
constexpr int kBannerPadCells = 4;      ///< Cells added to the name: the frame and a blank cell on each side.
constexpr int kBannerMinCells = 8;      ///< Narrowest banner.
constexpr int kBannerMaxCells = 30;     ///< Widest banner (the screen's width in cells).
constexpr uint8_t kBannerRows = 3;      ///< Banner height, cells.
constexpr int kFrameCells = 2;          ///< Cells the frame takes from the banner's width.
constexpr uint8_t kBannerNone = 0;      ///< Banner::phase: no banner.
constexpr uint8_t kBannerIn = 1;        ///< Banner::phase: sliding in.
constexpr uint8_t kBannerShown = 2;     ///< Banner::phase: shown.
constexpr uint8_t kBannerOut = 3;       ///< Banner::phase: sliding out.
///@}

/// @name Transitions and screen effects
///@{
constexpr int kLevelCovered = gfx::palette::kFadeFull;   ///< show_transition() level of a covered screen.
constexpr int kMaxTint = gfx::palette::kFadeFull;   ///< Strongest tint (the full fade coefficient).
constexpr int kMaxMosaic = 15;                ///< Largest mosaic step (at kLevelCovered).
constexpr uint8_t kAllLayersNoEffects = 0x1F;   ///< Window mask: every layer, color effects off.
/// @name Darkness (F2; C8: each level's lit box and brightness are the world's map::World::darkness_levels)
///@{
constexpr uint8_t kLayerBg0 = 0x01;   ///< Blend mask bit of BG0 (the text layer under the map plan).
constexpr int kCellHalf = map::kMetatilePixels / kHalf;   ///< The walker's cell centre, pixels.
///@}
constexpr uint8_t kFullDarken = 16;           ///< set_blend_brightness(): darkens to black.
constexpr video::Color kBlack = video::rgb5(0, 0, 0);      ///< Fade target of Fade and Mosaic.
constexpr video::Color kWhite = video::rgb5(31, 31, 31);   ///< Fade target of White.
constexpr int kShakePhaseBit = 2;             ///< Frame counter bit that flips the shake's side (every 2 frames).
///@}

/// @name Countdown timer
///@{
constexpr int kSecondsPerMinute = 60;   ///< Seconds per minute.
constexpr int kDecimalBase = 10;        ///< Digits are decimal.
constexpr int kTimerCodes = 8;          ///< Codes of the drawn timer ("mm:ss" and kCodeEnd, with room).
constexpr uint8_t kTimerRightCol = 29;  ///< Column the timer ends at (right aligned).
///@}

/// What a warp transition is doing.
enum class Phase : uint8_t
{
   None,      ///< No transition.
   Out,       ///< Covering the old map.
   Covered,   ///< D-36 §3.2 F2: covered, waiting for the profile's load (covered_until, load_frames).
   Preview,   ///< Playing the location preview (the map is hidden).
   In,        ///< Uncovering the new map.
   DoorOpen,  ///< DS1: the warp's door opens.
   DoorEnter, ///< DS1: the walker walks into it.
   DoorClose, ///< DS1: it closes behind the hidden walker.
   DoorExit,  ///< DS1: the walker walks out of the door it arrived at.
   DoorShut,  ///< DS1: that door closes.
};

/// DS1: a door cell's column when the warp has no door.
constexpr int16_t kNoDoorCell = -32768;

/// A warp transition.
struct Trans
{
   Phase phase;            ///< What it is doing.
   Transition kind;        ///< How it looks.
   uint8_t t;              ///< Frames into the half.
   uint8_t facing;         ///< Facing on arrival (script::kKeepFacing: as now).
   uint16_t map;           ///< Destination map index.
   int16_t x;              ///< Landing column.
   int16_t y;              ///< Landing row.
   uint8_t banner;         ///< Location whose banner shows when it ends, or map::kNoLocation.
   hal::input::KeyBits held;   ///< Keys held on the preview's last frame (a press needs a release first).
   int16_t door_x;         ///< DS1: the door it leaves through (its anchor), or kNoDoorCell.
   int16_t door_y;         ///< Its row.
   bool exit_door;         ///< DS1: the landing cell is a door (the walker walks out once the map shows).
   bool stepped;           ///< D-36 §3.2 F2: the fades are the profile's stepped fade (overworld::fade).
   bool white_in;          ///< D-36 §3.2 F2: arriving fades in from white (a fade rule).
   Transition in_kind;     ///< D-36 §3.2 F2: how the arrival uncovers (the kind, or a fade rule's colour).
   bool slow;              ///< D-36 §3.2 F2: the arrival fades in slowly (the profile's fade_in).
   bool game_exit;         ///< D-36 §3.2 F2: the game's own exit runs (the profile's exit_hook).
   uint8_t covered;        ///< D-36 §3.2 F2: frames covered so far (load_frames).
   uint8_t slow_coef;      ///< D-36 §3.2 F2: the slow fade-in's coefficient.
   bool exit_step;         ///< D-36 §3.2 F2c: the walker steps out (forward, no door) once the map shows.
};

/// D-36 §3.2 F2c: how a warp starts.
enum class Start : uint8_t
{
   Leave,     ///< The old map is covered first (a door, then the leaving transition).
   Covered,   ///< The screen is covered already: the destination loads at once (warp_arrive()).
};

/// The name banner.
struct Banner
{
   uint8_t phase;          ///< 0 none, 1 sliding in, 2 shown, 3 sliding out.
   uint16_t t;             ///< Frames into the phase.
   uint8_t style;          ///< Banner style index.
   uint8_t rows;           ///< Height, cells.
};

/// Screen effects of scripts.
struct Screen
{
   video::Color tint;      ///< Tint color.
   uint8_t tint_from;      ///< Tint strength at the start of the change (0-16).
   uint8_t tint_to;        ///< Tint strength at its end.
   uint16_t tint_frames;   ///< Frames of the change.
   uint16_t tint_t;        ///< Frames into it.
   video::Color flash;     ///< Flash color.
   uint16_t flash_frames;  ///< Frames of the flash.
   uint16_t flash_t;       ///< Frames left of it.
   uint8_t shake;          ///< Shake power, pixels.
   uint16_t shake_t;       ///< Frames left of the shake.
   int32_t pan_x;          ///< Camera pan offset, pixels.
   int32_t pan_y;          ///< Its row offset.
   int32_t pan_tx;         ///< Where the pan goes.
   int32_t pan_ty;         ///< Its row.
   uint8_t pan_speed;      ///< 1-4.
};

/// D-36 §3.2 F3: the step events of one frame (namespace step, in the profile's order).
struct StepRun
{
   bool has;               ///< One was taken.
   bool controls_free;     ///< The field's controls were free (else only the event, and frame_trigger, run).
   bool stepped;           ///< The walker finished a step this frame.
   bool forced_move;       ///< It ended a jump, a slide or a push.
   bool no_step_cell;      ///< The walker's cell is one of the profile's no_step_on kinds.
   bool taken;             ///< A check took the frame.
   bool on_frame;          ///< on_frame found a trigger (its script starts with the event's turn).
   uint16_t frame_script;  ///< Its script.
};

/// Runner state.
struct State
{
   script::Context main;                         ///< The field script.
   script::Context parallel[kMaxParallel];       ///< Parallel object scripts.
   uint8_t parallel_obj[kMaxParallel];           ///< Their objects (field::kNoObject: free).
   uint16_t parallel_script[kMaxParallel];       ///< Their scripts.
   Trans trans;                                  ///< The warp transition.
   Banner banner;                                ///< The name banner.
   Screen screen;                                ///< Screen effects.
   int32_t timer_frames;                         ///< Countdown frames left (0: stopped).
   int32_t timer_shown;                          ///< Seconds drawn, or -1.
   bool timer_on;                                ///< The timer runs.
   bool timer_drawn;                             ///< The timer's text is on BG0.
   uint32_t fade_mask;                           ///< Palette fade last set: banks.
   video::Color fade_color;                      ///< Its target.
   uint8_t fade_coef;                            ///< Its coefficient (kNoFade: none set yet).
   field::Source last;                           ///< The last request's source.
   uint8_t frame;                                ///< Frame counter.
   bool ready;                                   ///< reset() has run (it sets the fields that are not 0).
   uint32_t steps_seen;                          ///< The walker's steps the field effects counted (F1).
   uint8_t darkness;                             ///< F2: the shown map's darkness level (0: lit).
   bool dark_shown;                              ///< F2: the darkness's window and blend are set.
   StepRun step;                                 ///< D-36 §3.2 F3: the frame's step events.
   uint8_t spotter;                              ///< D-36 §3.2 F3: the spotter whose script runs (has_spotter).
   bool has_spotter;                             ///< D-36 §3.2 F3: a spotter's script runs (BSS: false at boot).
   bool script_was_running;                      ///< D-36 §3.2 F3: the main script ran at the last script stage.
   /// D-36 §3.2 F4b: the warp slots, by script::WarpSlot (the runner keeps Next, Dynamic and Hole)
   WarpSlotData warp_slots[static_cast<size_t>(script::WarpSlot::NUM_WARP_SLOTS)];
};
CAPSULE_EWRAM_BSS State g{};   ///< The runner (D-42: EWRAM, the main loop's).
/// D-36 §3.2 F3: the field's event the step events took this frame (outside State: FieldEvent's defaults are not
/// zero, which the EWRAM BSS section does not allow).
field::FieldEvent g_step_event{};
/// The location preview's player (about 1 KB, used only while a preview
/// plays): EWRAM, as battle::presenter_view keeps its own. A build that leaves the sequence module out (D-36
/// package 3) uses it only in discarded statements, so it is not emitted.
CAPSULE_EWRAM_BSS seq::Player g_preview;

/// The location of a map.
/// @param map  map index
/// @return location index, or map::kNoLocation
uint8_t location_of(uint16_t map)
{
   if (map >= map::kWorld.map_count)
   {
      return map::kNoLocation;
   }
   const uint8_t loc = map::kWorld.maps[map].location;
   return loc < kLocations.location_count ? loc : map::kNoLocation;
}

/// The shown map's index.
/// @return it, or 0xFFFF without a map
uint16_t shown_map()
{
   const map::Map* m = map::current();
   return m != nullptr ? map::index_of(*m) : kNoMap;
}

/// Whether a location was visited.
/// @param loc  location
/// @return true once marked
bool visited(uint8_t loc)
{
   return kLocations.visited != nullptr &&
          ((kLocations.visited[loc >> kByteOfBitShift] >> (loc & kBitInByteMask)) & 1) != 0;
}

/// Marks a location visited.
/// @param loc  location
void mark_visited(uint8_t loc)
{
   if (kLocations.visited != nullptr)
   {
      kLocations.visited[loc >> kByteOfBitShift] =
         static_cast<uint8_t>(kLocations.visited[loc >> kByteOfBitShift] | (1u << (loc & kBitInByteMask)));
   }
}

/// The preview to play on entering a location, if any.
/// @param loc  location
/// @return the sequence, or nullptr
const seq::Sequence* preview_of(uint8_t loc)
{
   if constexpr (exclude::kSeq)
   {
      return nullptr;   // D-36 package 3: no sequence module, no previews (the check refuses a game that has them)
   }
   const Location& l = kLocations.locations[loc];
   if (l.preview_count == 0 || (l.rule == PreviewRule::FirstVisit && visited(loc)))
   {
      return nullptr;
   }
   const uint32_t cond = encounter::conditions();
   for (int k = l.preview_count; k > 0; --k)
   {   // the last that holds wins
      const Preview& p = kLocations.previews[l.preview_first + k - 1];
      if ((p.conditions & cond) == p.conditions)
      {
         return p.sequence;
      }
   }
   return nullptr;
}

/// @name Banner
///@{

/// Closes the banner at once.
void hide_banner()
{
   if (g.banner.phase != kBannerNone)
   {
      text::layer::close_banner();
   }
   g.banner = Banner{};
   gfx::background::set_position(0, 0, 0);
   g.timer_shown = -1;   // redraw the timer
}

/// Shows a location's banner (sliding in).
/// @param loc  location
void show_banner(uint8_t loc)
{
   hide_banner();
   if (loc >= kLocations.location_count)
   {
      return;
   }
   const Location& l = kLocations.locations[loc];
   if (l.banner == kNoBanner || l.banner >= kLocations.style_count)
   {
      return;
   }
   if (gfx::background::is_reserved(0))
   {
      return;
   }   // the map uses BG0: no banner
   const BannerStyle& s = kLocations.styles[l.banner];
   // Cells, not codes: a field placeholder ({player}, D-22 decision 6) takes its text's width.
   const int len = text::line_cells(l.name);
   // The name and its padding, kept between the narrowest and widest banner.
   const auto w =
      static_cast<uint8_t>(len + kBannerPadCells > kBannerMaxCells
                              ? kBannerMaxCells
                              : (len + kBannerPadCells < kBannerMinCells ? kBannerMinCells : len + kBannerPadCells));
   g.banner.rows = kBannerRows;
   text::layer::open_banner(0, 0, w, g.banner.rows, s.frame, s.colors);
   text::layer::print(text::layer::kBannerTarget, static_cast<uint8_t>((w - kFrameCells) / kHalf), 0,
                      text::layer::Align::Center, false, l.name);
   g.banner.phase = kBannerIn;
   g.banner.style = l.banner;
   g.banner.t = 0;
   gfx::background::set_position(0, 0, static_cast<int16_t>(g.banner.rows * kTilePixels));   // starts above the screen
}

/// Advances the banner.
void update_banner()
{
   if (g.banner.phase == kBannerNone)
   {
      return;
   }
   if (!text::layer::banner_open())
   {   // a message box closed it (text::layer::open_box())
      g.banner = Banner{};
      gfx::background::set_position(0, 0, 0);
      g.timer_shown = -1;
      return;
   }
   const BannerStyle& s = kLocations.styles[g.banner.style];
   const int h = g.banner.rows * kTilePixels;
   ++g.banner.t;
   if (g.banner.phase == kBannerIn)
   {
      gfx::background::set_position(0, 0, static_cast<int16_t>(h - h * g.banner.t / s.slide));
      if (g.banner.t >= s.slide)
      {
         g.banner.phase = kBannerShown;
         g.banner.t = 0;
      }
   }
   else if (g.banner.phase == kBannerShown)
   {
      if (g.banner.t >= s.frames)
      {
         g.banner.phase = kBannerOut;
         g.banner.t = 0;
      }
   }
   else
   {
      gfx::background::set_position(0, 0, static_cast<int16_t>(h * g.banner.t / s.slide));
      if (g.banner.t >= s.slide)
      {
         hide_banner();
      }
   }
}

///@}

/// @name Screen effects
///@{

/// Banks the screen effects fade: every bank but the text styles' (from
/// text::layer::kFirstTextBank, or the map plan's first UI bank when that is
/// higher: banks below it are the map's), so text keeps its colors, as RMXP's
/// screen tone leaves its windows.
/// @return bank mask (bits 0-15 BG, 16-31 OBJ)
uint32_t effect_mask()
{
   const uint8_t ui = gfx::background::first_ui_bank();
   const uint8_t first = ui > text::layer::kFirstTextBank ? ui : text::layer::kFirstTextBank;
   uint32_t mask = kAllBanks;
   for (uint8_t b = first; b < gfx::palette::kBanks; ++b)
   {
      mask &= ~(1u << b);
   }
   return mask;
}

/// Sets the palette fade when it changes (a fade rewrites all 512 colors).
/// @param mask   banks
/// @param color  target
/// @param coef   0-16
void apply_fade(uint32_t mask, video::Color color, uint8_t coef)
{
   if (coef == 0)
   {   // no fade: one state, whatever the mask and color
      mask = 0;
      color = 0;
   }
   if (g.fade_coef == coef && g.fade_mask == mask && g.fade_color == color)
   {
      return;
   }
   g.fade_mask = mask;
   g.fade_color = color;
   g.fade_coef = coef;
   gfx::palette::set_fade(mask == 0 ? kAllBanks : mask, color, coef);
}

/// The palette fade the screen effects ask for.
/// @param[out] color  target color
/// @return coefficient 0-16
uint8_t effect_fade(video::Color& color)
{
   const Screen& s = g.screen;
   if (s.flash_t > 0)
   {
      color = s.flash;
      return static_cast<uint8_t>(gfx::palette::kFadeFull * s.flash_t / (s.flash_frames == 0 ? 1 : s.flash_frames));
   }
   color = s.tint;
   if (s.tint_frames == 0 || s.tint_t >= s.tint_frames)
   {
      return s.tint_to;
   }
   return static_cast<uint8_t>(s.tint_from + (int{s.tint_to} - s.tint_from) * s.tint_t / s.tint_frames);
}

/// Shows a transition at a level (0 = clear, 16 = covered).
/// @param kind   the transition
/// @param level  0-16
/// @param out    covering (else uncovering)
void show_transition(Transition kind, int level, bool out)
{
   video::Color fx = kBlack;
   uint8_t coef = effect_fade(fx);
   // Screen effects (tint, flash) leave the text banks alone; fades to black
   // or white cover everything.
   uint32_t mask = effect_mask();
   video::set_mosaic(0);
   video::set_windows(false, false, false);
   video::set_blend(video::BlendMode::Off, 0, 0);
   switch (kind)
   {
   case Transition::Fade:
   case Transition::White:
   case Transition::Mosaic:
      fx = kind == Transition::White ? kWhite : kBlack;
      coef = static_cast<uint8_t>(level);
      mask = kAllBanks;
      if (kind == Transition::Mosaic)
      {
         video::set_mosaic(static_cast<uint8_t>(1 + level * kMaxMosaic / kLevelCovered));
      }
      break;
   case Transition::WipeH:
   case Transition::WipeV:
   case Transition::Box:
   {
      int x0 = 0;
      int y0 = 0;
      int x1 = video::kScreenWidth;
      int y1 = video::kScreenHeight;
      if (kind == Transition::Box)
      {
         // A centred box that shrinks to nothing as the level rises.
         const int hw = video::kScreenWidth / kHalf * (kLevelCovered - level) / kLevelCovered;
         const int hh = video::kScreenHeight / kHalf * (kLevelCovered - level) / kLevelCovered;
         x0 = video::kScreenWidth / kHalf - hw;
         x1 = video::kScreenWidth / kHalf + hw;
         y0 = video::kScreenHeight / kHalf - hh;
         y1 = video::kScreenHeight / kHalf + hh;
      }
      else if (kind == Transition::WipeH)
      {
         if (out)
         {
            x0 = video::kScreenWidth * level / kLevelCovered;
         }
         else
         {
            x1 = video::kScreenWidth * (kLevelCovered - level) / kLevelCovered;
         }
      }
      else
      {
         if (out)
         {
            y0 = video::kScreenHeight * level / kLevelCovered;
         }
         else
         {
            y1 = video::kScreenHeight * (kLevelCovered - level) / kLevelCovered;
         }
      }
      if (level > 0)
      {
         // Inside window 0 the screen shows as is; outside, darkened to black.
         video::set_window_rect(0, static_cast<uint8_t>(x0), static_cast<uint8_t>(y0), static_cast<uint8_t>(x1),
                                static_cast<uint8_t>(y1));
         video::set_window_masks(kAllLayersNoEffects, kAllLayersNoEffects, video::kLayerAll, video::kLayerAll);
         video::set_windows(true, false, false);
         video::set_blend(video::BlendMode::Darken, video::kLayerAll, 0);
         video::set_blend_brightness(kFullDarken);
      }
      break;
   }
   default:
      break;
   }
   apply_fade(mask, fx, coef);
}

/// Advances the screen effects (outside transitions).
void update_screen()
{
   Screen& s = g.screen;
   if (s.tint_t < s.tint_frames)
   {
      ++s.tint_t;
   }
   if (s.flash_t > 0)
   {
      --s.flash_t;
   }
   video::Color c = 0;
   const uint8_t coef = effect_fade(c);
   apply_fade(effect_mask(), c, coef);
   // Camera pan towards its target, then the shake on top.
   // Pan speeds are route speed levels (route::kSpeedHalf moves on odd frames).
   const int step =
      s.pan_speed == route::kSpeedHalf
         ? (g.frame & 1)
         : (s.pan_speed == route::kSpeedDouble ? route::kSpeedDoublePixels
                                               : (s.pan_speed == route::kMaxSpeed ? route::kMaxSpeedPixels : 1));
   auto approach = [step](int32_t& v, int32_t to)
   {
      if (v < to)
      {
         v = v + step > to ? to : v + step;
      }
      else if (v > to)
      {
         v = v - step < to ? to : v - step;
      }
   };
   approach(s.pan_x, s.pan_tx);
   approach(s.pan_y, s.pan_ty);
   int32_t shake = 0;
   if (s.shake_t > 0)
   {
      --s.shake_t;
      shake = (g.frame & kShakePhaseBit) != 0 ? s.shake : -int32_t{s.shake};
      if (s.shake_t == 0)
      {
         shake = 0;
      }
   }
   field::set_camera_offset(s.pan_x + shake, s.pan_y);
}

/// Whether the timer may draw on BG0 now: the map leaves BG0 free, and no
/// banner, text box or typing uses it (printing would erase or finish them).
/// @return true when it may
bool timer_may_draw()
{
   return g.banner.phase == kBannerNone && !gfx::background::is_reserved(0) && gfx::background::map_plan() &&
          !text::layer::box_open() && !text::layer::busy();
}

/// Counts the timer down; it keeps counting through transitions and previews.
void tick_timer()
{
   if (g.timer_on && g.timer_frames > 0)
   {
      --g.timer_frames;
   }
}

/// Draws the countdown timer (m:ss) at the top right of BG0 when its seconds
/// change, or clears it once stopped; both wait while BG0 is busy.
void update_timer()
{
   if (!timer_may_draw())
   {
      return;
   }
   if (!g.timer_on)
   {
      if (g.timer_drawn)
      {
         text::layer::clear(0, 0, 1);
         g.timer_drawn = false;
      }
      return;
   }
   const int32_t secs = (g.timer_frames + kFramesPerSecond - 1) / kFramesPerSecond;   // rounded up
   if (secs == g.timer_shown)
   {
      return;
   }
   g.timer_shown = secs;
   const int32_t m = secs / kSecondsPerMinute;
   const int32_t sec = secs % kSecondsPerMinute;
   text::Code codes[kTimerCodes] = {};
   int n = 0;
   if (m >= kDecimalBase)
   {
      codes[n++] = static_cast<text::Code>('0' + m / kDecimalBase);
   }
   codes[n++] = static_cast<text::Code>('0' + m % kDecimalBase);
   codes[n++] = ':';
   codes[n++] = static_cast<text::Code>('0' + sec / kDecimalBase);
   codes[n++] = static_cast<text::Code>('0' + sec % kDecimalBase);
   codes[n] = text::kCodeEnd;
   text::layer::clear(0, 0, 1);
   text::layer::print(0, kTimerRightCol, 0, text::layer::Align::Right, false, codes);
   g.timer_drawn = true;
}

///@}

/// @name Transitions
///@{

/// F2: shows the darkness level: a lit box (window 0) around the walker, the map's layers and the sprites darkened
/// outside it (the Darken blend; BG0 stays bright when it is the text layer). Level 0 turns both off (once).
/// Register writes only, on every target (the soft video model has windows and blends); not during transitions,
/// which set their own.
void apply_darkness()
{
   if (g.darkness == 0 || g.darkness > map::kWorld.darkness_level_count || map::kWorld.darkness_levels == nullptr)
   {
      if (g.dark_shown)
      {
         video::set_windows(false, false, false);
         video::set_blend(video::BlendMode::Off, 0, 0);
         g.dark_shown = false;
      }
      return;
   }
   const field::Walker& w = field::walker();
   const int cx = static_cast<int>(w.px - map::camera_x()) + kCellHalf;
   const int cy = static_cast<int>(w.py - map::camera_y()) + kCellHalf;
   const map::DarknessLevel& level = map::kWorld.darkness_levels[g.darkness - 1];   // level n is entry n - 1
   const int half = level.lit_half;
   const auto clip = [](int v, int hi) { return static_cast<uint8_t>(v < 0 ? 0 : (v > hi ? hi : v)); };
   video::set_window_rect(0, clip(cx - half, video::kScreenWidth), clip(cy - half, video::kScreenHeight),
                          clip(cx + half, video::kScreenWidth), clip(cy + half, video::kScreenHeight));
   video::set_window_masks(kAllLayersNoEffects, kAllLayersNoEffects, video::kLayerAll, video::kLayerAll);
   video::set_windows(true, false, false);
   const uint8_t first = gfx::background::is_reserved(0) ? video::kLayerAll
                                                          : static_cast<uint8_t>(video::kLayerAll & ~kLayerBg0);
   video::set_blend(video::BlendMode::Darken, first, 0);
   video::set_blend_brightness(level.brightness);
   g.dark_shown = true;
}

/// F2: the darkness level a map starts with: its own, or (C8) the level a script set on it, kept in the bank's
/// map-lifetime darkness variable (cleared when the walker goes to another map; kept by a save, so a loaded game
/// starts as dark as it was saved; also what the map's on_transition / on_load scripts set while it loaded).
/// @param map  map index
void enter_darkness(uint16_t map)
{
   uint8_t level = map < map::kWorld.map_count ? map::kWorld.maps[map].darkness : 0;
   const uint16_t kept = script::kBank.darkness_var;
   if (kept != script::kNoVar && script::var(script::VarId{kept}) > 0)
   {
      level = static_cast<uint8_t>(script::var(script::VarId{kept}) - 1);   // the variable holds level + 1
   }
   const uint8_t darkest = map::kWorld.darkness_level_count;
   g.darkness = level > darkest ? darkest : level;
   g.dark_shown = false;   // the transition left windows and blend as it wanted
}

/// Shows the destination map (the field enters it) and starts uncovering.
void arrive()
{
   Trans& t = g.trans;
   if (profile::warp().arrive_by_game)
   {
      profile::warp_arrive_game();   // D-36 §3.2 F2: the game loads the destination and places the walker itself
   }
   else
   {
      const uint8_t facing = t.facing < field::NUM_DIRECTIONS ? t.facing : field::walker().facing;
      field::enter(t.map, t.x, t.y, facing);
      enter_darkness(t.map);
      field::reload_walker_sprite();
      // DS1: arriving on a door: it shows open, the walker hidden behind it until the map shows
      t.exit_door = field::doors::set_open(t.x, t.y);
      if (t.exit_door)
      {
         field::show_walker(false);
      }
   }
   profile::warp_arrived();
   t.game_exit = profile::warp_exit_running();
   t.phase = t.kind == Transition::None ? Phase::None : Phase::In;
   t.t = kTransitionFrames;
   if (t.phase != Phase::In)
   {
      return;
   }
   if (!t.stepped)
   {
      show_transition(t.in_kind, kLevelCovered, false);
      return;
   }
   const video::Color color = t.white_in ? kWhite : kBlack;
   t.slow = profile::warp_slow_fade_in();
   if (t.slow)
   {
      t.slow_coef = gfx::palette::kFadeFull;   // the game's slow fade-in, stepped by the warp
      fade::show(color, t.slow_coef);
   }
   else
   {
      fade::begin(false, color, 0);
   }
}

/// The old map is covered: preview or arrive.
void swap()
{
   Trans& t = g.trans;
   const uint8_t from = location_of(shown_map());
   const uint8_t to = location_of(t.map);
   t.banner = map::kNoLocation;
   const seq::Sequence* pv = nullptr;
   if (to != map::kNoLocation && to != from)
   {
      t.banner = to;
      pv = preview_of(to);
      mark_visited(to);
   }
   if constexpr (!exclude::kSeq)   // the cut point of the sequence module (D-36 package 3)
   {
      if (pv != nullptr)
      {
         field::leave();   // the map and its objects go; the next enter() still clears its map flags
         video::set_mosaic(0);
         video::set_windows(false, false, false);
         seq::presenter::reset();
         t.held = hal::input::held();   // a key still held from the warp is not a press
         seq::start(g_preview, *pv);
         t.phase = Phase::Preview;
         return;
      }
   }
   arrive();
}

/// The warp is over (after its exit walk, if any): the banner shows when the location changed.
void end_warp()
{
   Trans& t = g.trans;
   t.phase = Phase::None;
   if (t.banner != map::kNoLocation)
   {
      show_banner(t.banner);
   }
}

/// Ends the transition (and shows the banner when the location changed).
void finish()
{
   Trans& t = g.trans;
   if (t.stepped)
   {
      g.fade_coef = kNoFade;   // D-36 §3.2 F2: the fade module set the palettes; the next effect sets them again
   }
   else
   {
      show_transition(Transition::None, 0, false);
   }
   apply_darkness();   // F2: no lit frame between the transition and the dark map
   if (t.exit_door)
   {   // DS1: the walker shows and walks out of the door it arrived at; the door closes after it
      const asset::Door* d = field::doors::at(t.x, t.y);
      const bool down = profile::warp().exit_door_down || d == nullptr;   // F2c: a game's door exit with no door
      field::show_walker(true);
      field::move_walker(down ? static_cast<uint8_t>(field::DIR_DOWN) : d->exit, 1);
      t.phase = Phase::DoorExit;
      return;
   }
   if (t.exit_step)
   {   // D-36 §3.2 F2c: the game's load asked for one step forward (an arrival without a door to show)
      field::move_walker(field::walker().facing, 1);
      t.phase = Phase::DoorExit;
      return;
   }
   t.phase = Phase::None;
   if (t.banner != map::kNoLocation)
   {
      show_banner(t.banner);
   }
}

/// DS1: the direction from the walker's cell to a neighbouring cell.
/// @param x  the cell's column
/// @param y  its row
/// @return a field::Direction, or field::kNoDirection (the walker stands on it, or it is not a neighbour)
uint8_t toward(int x, int y)
{
   const field::Walker& w = field::walker();
   for (uint8_t d = 0; d < field::NUM_DIRECTIONS; ++d)
   {
      if (w.x + field::dx_of(d) == x && w.y + field::dy_of(d) == y)
      {
         return d;
      }
   }
   return field::kNoDirection;
}

/// D-36 §3.2 F2: the leaving fade starts (the profile's leave hooks; a stepped fade begins at once).
void start_out()
{
   Trans& t = g.trans;
   t.phase = Phase::Out;
   t.t = 0;
   profile::warp_leave();
   if (t.stepped)
   {
      fade::begin(true, t.kind == Transition::White ? kWhite : kBlack, 0);
   }
}

/// D-36 §3.2 F2: one covered frame: the profile's covered_until conditions, then load_frames frames (their
/// on_load_frame hooks), then the destination (with load_frames 0 and no condition: at once, as before).
void cover()
{
   Trans& t = g.trans;
   if (t.covered == 0 && !profile::warp_covered_ready())
   {
      return;
   }
   if (t.covered < UINT8_MAX)
   {
      ++t.covered;
   }
   profile::warp_load_frame(t.covered);
   if (t.covered >= profile::warp().load_frames)
   {
      swap();
   }
}

/// D-36 §3.2 F2: one frame of a stepped fade-in (or the profile's slow fade-in); the warp ends once it is done.
void update_fade_in()
{
   Trans& t = g.trans;
   bool done = !fade::active();   // seen before this frame's fade call
   if (t.slow)
   {
      const uint8_t step = profile::warp().slow_fade_step;
      t.slow_coef = static_cast<uint8_t>(t.slow_coef > step ? t.slow_coef - step : 0);
      fade::show(t.white_in ? kWhite : kBlack, t.slow_coef);
      done = t.slow_coef == 0;
   }
   else if (!done && !profile::warp().frame_steps_fade)
   {
      fade::step();
   }
   if (done)
   {
      finish();
   }
}

/// DS1: one frame of a door phase of the warp (the field runs on: the doors animate in field::update()).
void update_door()
{
   Trans& t = g.trans;
   field::update(field::Intent{});
   switch (t.phase)
   {
   case Phase::DoorOpen:
      CAPSULE_FIELD_MARK("warp_door_open");
      if (!field::doors::busy())
      {
         // D-36 §3.2 F2: the profile's door_enter (walk_up), else toward the door's cell
         const uint8_t d = profile::warp().door_walk_up ? static_cast<uint8_t>(field::DIR_UP) : toward(t.door_x, t.door_y);
         if (d != field::kNoDirection)
         {
            field::move_walker(d, 1);
         }
         t.phase = Phase::DoorEnter;
      }
      break;
   case Phase::DoorEnter:
      CAPSULE_FIELD_MARK("warp_door_enter");
      if (!field::walker_moving())
      {
         field::show_walker(false);
         field::doors::close(t.door_x, t.door_y);
         t.phase = Phase::DoorClose;
      }
      break;
   case Phase::DoorClose:
      CAPSULE_FIELD_MARK("warp_door_close");
      if (!field::doors::busy())
      {
         t.door_x = kNoDoorCell;
         start_out();
         if (t.kind == Transition::None)
         {
            swap();
            if (t.phase == Phase::None)
            {
               finish();
            }
         }
      }
      break;
   case Phase::DoorExit:
      CAPSULE_FIELD_MARK("warp_exit_walk");
      if (!field::walker_moving())
      {
         if (t.exit_step)
         {
            t.exit_step = false;   // F2c: no door to close
            end_warp();
            break;
         }
         t.exit_door = false;
         field::doors::close(t.x, t.y);
         t.phase = Phase::DoorShut;
      }
      break;
   case Phase::DoorShut:
      CAPSULE_FIELD_MARK("warp_exit_close");
      if (!field::doors::busy())
      {
         end_warp();
      }
      break;
   default:
      break;
   }
}

/// Whether a phase is one of the door phases (update_door() runs the field in them; they are Phase's last).
/// @param phase  the phase
/// @return true for DoorOpen to DoorShut
bool door_phase(Phase phase)
{
   return phase >= Phase::DoorOpen;
}

/// Advances the transition one frame.
void update_transition()
{
   Trans& t = g.trans;
   if (profile::warp().field_runs && !door_phase(t.phase))
   {
      field::update(field::Intent{});   // D-36 §3.2 F2c: the field runs idle under the fades, as at the doors
   }
   switch (t.phase)
   {
   case Phase::Out:
      CAPSULE_FIELD_MARK("warp_out");
      if (t.stepped)
      {
         // The covered check sees the fade done before this frame's fade call (D-36 §3.2 F2)
         if (fade::active())
         {
            if (!profile::warp().frame_steps_fade)
            {
               fade::step();
            }
            break;
         }
      }
      else
      {
         ++t.t;
         show_transition(t.kind, kLevelCovered * t.t / kTransitionFrames, true);
         if (t.t < kTransitionFrames)
         {
            break;
         }
      }
      t.phase = Phase::Covered;
      t.covered = 0;
      cover();
      break;
   case Phase::Covered:
      CAPSULE_FIELD_MARK("warp_covered");
      cover();
      break;
   case Phase::Preview:
      CAPSULE_FIELD_MARK("warp_preview");
      if constexpr (!exclude::kSeq)   // never entered without the sequence module (D-36 package 3)
      {
         const hal::input::KeyBits now = hal::input::held();
         const auto pressed = static_cast<hal::input::KeyBits>(now & ~t.held);
         t.held = now;
         const seq::Status st = seq::step(g_preview, now, pressed);
         seq::presenter::frame();
         if (st == seq::Status::Exited)
         {
            seq::presenter::reset();
            text::layer::reset();
            g.fade_coef = kNoFade;   // the preview set fades of its own
            arrive();
            if (t.phase == Phase::None)
            {
               finish();
            }
         }
      }
      break;
   case Phase::In:
      CAPSULE_FIELD_MARK("warp_in");
      if (t.game_exit)
      {
         if (!profile::warp_exit_running())
         {
            finish();   // D-36 §3.2 F2: the game's own exit ends the warp
         }
         break;
      }
      if (t.stepped)
      {
         update_fade_in();
         break;
      }
      if (t.t > 0)
      {
         --t.t;
      }
      show_transition(t.in_kind, kLevelCovered * t.t / kTransitionFrames, false);
      if (t.t == 0)
      {
         finish();
      }
      break;
   case Phase::DoorOpen:
   case Phase::DoorEnter:
   case Phase::DoorClose:
   case Phase::DoorExit:
   case Phase::DoorShut:
      update_door();
      break;
   case Phase::None:
      break;
   }
}

///@}

/// Starts the main field script.
/// @param s     script ID
/// @param self  its object, or field::kNoObject
void run_main(uint16_t s, uint8_t self)
{
   hide_banner();   // the original games close the name popup when a script starts
   script::start(g.main, script::ScriptId{s}, self);
}

/// F1: runs the timed field effects down by the walker's new steps and the minute clock
/// (capsule/script/field_effects.h); F3: counts the same steps into the step effects (capsule/script/step_effects.h:
/// the game's battle side runs the ones that are due).
void count_field_effects()
{
   const uint32_t steps = field::walker().steps;
   // the walker's count only grows; anything else (a new game's walker) counts nothing
   const uint32_t walked = steps >= g.steps_seen ? steps - g.steps_seen : 0;
   script::field_effects::walked(walked);
   script::step_effects::walked(walked);
   g.steps_seen = steps;
   script::field_effects::tick();
}

/// F1: the expiry script of the next timed field effect that ended (effects without a message end quietly).
/// @param[out] out  its ScriptId
/// @return false when none waits
bool expired_message(uint16_t& out)
{
   uint8_t fx = 0;
   while (script::field_effects::take_expired(&fx))
   {
      const script::FieldEffectInfo* info = script::field_effects::info(fx);
      if (info != nullptr && info->expiry_script != script::kNoExpiryScript)
      {
         out = info->expiry_script;
         return true;
      }
   }
   return false;
}

/// Keeps the parallel contexts in step with the Parallel objects' pages.
void update_parallel()
{
   const uint8_t n = field::object_count();
   for (int k = 0; k < kMaxParallel; ++k)
   {   // stop those whose page changed
      if (g.parallel_obj[k] == field::kNoObject)
      {
         continue;
      }
      const uint8_t obj = g.parallel_obj[k];
      if (obj >= n || field::parallel_script(obj) != g.parallel_script[k])
      {
         script::stop(g.parallel[k]);
         g.parallel_obj[k] = field::kNoObject;
      }
   }
   for (uint8_t i = 0; i < n; ++i)
   {
      const uint16_t s = field::parallel_script(i);
      if (s == field::kNoScript)
      {
         continue;
      }
      int slot = -1;
      int free = -1;
      for (int k = 0; k < kMaxParallel; ++k)
      {
         if (g.parallel_obj[k] == i)
         {
            slot = k;
         }
         if (g.parallel_obj[k] == field::kNoObject && free < 0)
         {
            free = k;
         }
      }
      if (slot < 0)
      {
         ENGINE_ASSERT(free >= 0 && "more Parallel objects than kMaxParallel");
         if (free < 0)
         {
            continue;
         }
         slot = free;
         g.parallel_obj[slot] = i;
         g.parallel_script[slot] = s;
      }
      if (!script::running(g.parallel[slot]))
      {
         script::start(g.parallel[slot], script::ScriptId{s}, i);
      }
      script::update(g.parallel[slot]);
   }
}

/// Clears the parallel contexts.
void clear_parallel()
{
   for (int k = 0; k < kMaxParallel; ++k)
   {
      script::stop(g.parallel[k]);
      g.parallel_obj[k] = field::kNoObject;
   }
}

/// Starts a transition.
/// F2: a warp from a map with an escape point to one without records it: the cell one step back from the walker
/// (where it came from), facing away from the warp.
/// @param to  the destination map
void record_escape(uint16_t to)
{
   const uint16_t from = shown_map();
   if (from >= map::kWorld.map_count || to >= map::kWorld.map_count ||
       (map::kWorld.maps[from].flags & map::kMapEscapePoint) == 0 ||
       (map::kWorld.maps[to].flags & map::kMapEscapePoint) != 0)
   {
      return;
   }
   const field::Walker& w = field::walker();
   const uint8_t back = w.facing == field::DIR_DOWN ? field::DIR_UP
                        : w.facing == field::DIR_UP  ? field::DIR_DOWN
                        : w.facing == field::DIR_LEFT ? field::DIR_RIGHT
                                                      : field::DIR_LEFT;
   script::actions::record_escape(map::key_of(from), static_cast<int16_t>(w.x + field::dx_of(back)),
                                  static_cast<int16_t>(w.y + field::dy_of(back)), back);
}

/// @param map         destination map
/// @param x           column
/// @param y           row
/// @param facing      facing, or kKeepFacing
/// @param transition  Transition, or kTransitionDefault
/// @param door_x      DS1: the cell of the warp the walker takes (a door there opens first), or kNoDoorCell
/// @param door_y      its row
/// @param walk_in_always  D-36 §3.2 F2c: the walker walks in where no door is bound to the door cell (a game's)
/// @param start           F2c: Start::Covered loads the destination at once (the screen is covered already)
void begin(uint16_t map, int x, int y, uint8_t facing, uint8_t transition, int16_t door_x = kNoDoorCell,
           int16_t door_y = 0, bool walk_in_always = false, Start start = Start::Leave)
{
   ENGINE_ASSERT(map < map::kWorld.map_count);
   if (map >= map::kWorld.map_count)
   {
      return;
   }
   hide_banner();
   clear_parallel();
   g.main.self = script::kNoSelf;   // the old map's local IDs mean nothing on the new one
   record_escape(map);
   Trans& t = g.trans;
   uint8_t kind = transition == script::kTransitionDefault ? kLocations.default_transition : transition;
   if (kind >= static_cast<uint8_t>(Transition::NUM_TRANSITIONS))
   {
      kind = static_cast<uint8_t>(Transition::Fade);
   }
   t.kind = static_cast<Transition>(kind);
   // D-36 §3.2 F2: the world's fade rules may turn a black fade white, leaving or arriving (F2c: never a white
   // one black; a warp that starts covered fades in from black, as the screen it arrives on is)
   const bool white = t.kind == Transition::White;
   t.white_in = white;
   t.in_kind = t.kind;
   const uint16_t from = shown_map();
   const uint8_t from_kind = from == kNoMap ? map::kNoMapKind : map::kWorld.maps[from].kind;
   // the world tree's levels scope fade rules to the warps leaving their maps (nearest level first); then the world's
   const map::FadeRule* rule = from == kNoMap ? nullptr
                             : world_tree::fade_rule(from, from_kind, map::kWorld.maps[map].kind);
   if (rule == nullptr)
   {
      rule = map::fade_rule(from_kind, map::kWorld.maps[map].kind);
   }
   if (start == Start::Covered)
   {
      t.kind = Transition::Fade;
      t.white_in = false;
      t.in_kind = Transition::Fade;
   }
   else if (rule != nullptr && (t.kind == Transition::Fade || white))
   {
      t.kind = white || rule->white_out ? Transition::White : Transition::Fade;
      t.white_in = white || rule->white_in;
      t.in_kind = t.white_in ? Transition::White : Transition::Fade;
   }
   t.stepped = fade::profile_style().kind == fade::Kind::Stepped &&
      (t.kind == Transition::Fade || t.kind == Transition::White);
   t.slow = false;
   t.game_exit = false;
   t.covered = 0;
   t.map = map;
   t.x = static_cast<int16_t>(x);
   t.y = static_cast<int16_t>(y);
   t.facing = facing;
   t.t = 0;
   t.exit_door = false;
   t.exit_step = false;
   t.door_x = kNoDoorCell;
   g.screen.pan_x = g.screen.pan_tx = 0;
   g.screen.pan_y = g.screen.pan_ty = 0;
   if (start == Start::Covered)
   {   // F2c: the game covered the screen: the destination loads now
      swap();
      if (t.phase == Phase::None)
      {
         finish();
      }
      return;
   }
   const bool opened = door_x != kNoDoorCell && field::doors::open(door_x, door_y);
   if (opened || (door_x != kNoDoorCell && walk_in_always))
   {   // DS1: the door opens, the walker walks in, it closes; then the transition (F2c: a game's door warp walks
      // in even where no door is bound to the cell, without its animation)
      t.door_x = door_x;
      t.door_y = door_y;
      t.phase = Phase::DoorOpen;
      return;
   }
   if (t.kind == Transition::None)
   {
      swap();
      if (t.phase == Phase::None)
      {
         finish();
      }
      return;
   }
   start_out();
}

}   // namespace

void start(uint16_t map, int x, int y, uint8_t facing)
{
   reset();
   // C8: the darkness a script set (kept by a save) belongs to the map play starts on: entering it from a shown map
   // clears the map lifetime, so it is put back unless the map's own scripts set another one while it loaded
   const uint16_t dark_var = script::kBank.darkness_var;
   const int32_t kept = dark_var != script::kNoVar ? script::var(script::VarId{dark_var}) : 0;
   field::enter(map, x, y, facing);
   if (kept > 0 && script::var(script::VarId{dark_var}) == 0)
   {
      script::set_var(script::VarId{dark_var}, kept);
   }
   enter_darkness(map);
   const uint8_t loc = location_of(map);
   if (loc != map::kNoLocation)
   {
      mark_visited(loc);
      show_banner(loc);
   }
}

void reset()
{
   hide_banner();
   clear_parallel();
   if (script::running(g.main))
   {
      field::release();
   }
   script::stop(g.main);
   if (g.timer_drawn && !gfx::background::is_reserved(0) && gfx::background::map_plan())
   {
      text::layer::clear(0, 0, 1);
   }
   g.timer_drawn = false;
   g.fade_coef = kNoFade;   // the fade below is set for certain
   g.ready = true;
   g.trans.phase = Phase::None;
   g.screen = Screen{};
   g.screen.pan_speed = route::kDefaultSpeed;
   g.timer_on = false;
   g.timer_frames = 0;
   g.timer_shown = -1;
   g.last = field::Source::NUM_SOURCES;
   video::set_mosaic(0);
   video::set_windows(false, false, false);
   video::set_blend(video::BlendMode::Off, 0, 0);
   field::set_camera_offset(0, 0);
   apply_fade(kAllBanks, 0, 0);
   // F1: the timed field effects count from here (the walker's steps so far, the minute clock read again; C8: an
   // expiry not reported yet is forgotten); F3 / C8: so are the step effects due but not run yet (their counters
   // stay: they are the bank's variables)
   g.steps_seen = field::walker().steps;
   script::field_effects::reset_clock();
   script::step_effects::clear_due();
}

void attach()
{
   g.ready = true;   // the game's boot entered the field: update() resets nothing
}

void update(const field::Intent& intent)
{
   if (!g.ready)
   {
      reset();
   }   // update() before start()
   ++g.frame;
   run_frame(intent);   // the game's field profile (capsule.field/1), else the engine's default order
}

// D-36 §3.2 F1: the stages a field profile orders (capsule/overworld/stages.h), each as update() ran it before
namespace stage
{

void script_frame()
{
   capsule::script::frame();
}

void timer()
{
   tick_timer();
}

void transition()
{
   update_transition();
}

void text_layer()
{
   text::layer::update();
}

void sprites()
{
   capsule::gfx::sprites::update();
}

void map()
{
   capsule::map::update();
}

void script()
{
   bool running = capsule::script::update(g.main);
   if (running && profile::script_stop())
   {
      running = false;   // D-36 §3.2 F4a: the profile's stop condition (a game's native ended the script)
   }
   if (!running)
   {
      capsule::script::stop(g.main);   // F4a: an ended script leaves a clear context
   }
   if (g.script_was_running && !running)
   {
      end_field_script();   // D-36 §3.2 F3: the profile's end hook, the spotters' sight
   }
   g.script_was_running = running;
}

void field_held()
{
   capsule::field::update(capsule::field::Intent{});   // the walker stands; objects' scripted walks go on
}

void release()
{
   capsule::field::release();
}

void field(const capsule::field::Intent& intent)
{
   // D-36 §3.2 F3: the step the field takes is the step events' input; F4a: so is the lock before it moves (the
   // profile's intent hook reads the game's own input first)
   const capsule::field::Intent input = profile::field_intent(intent);
   g.step.controls_free = !capsule::field::locked();
   const uint32_t steps = capsule::field::walker().steps;
   const capsule::field::Motion before = capsule::field::walker().motion;
   capsule::field::update(input);
   g.step.stepped = capsule::field::walker().steps != steps;
   g.step.forced_move = before == capsule::field::Motion::Jumping || before == capsule::field::Motion::Sliding ||
                        before == capsule::field::Motion::Pushed;
}

void take_event()
{
   profile::step_events();   // D-36 §3.2 F3 (by default: event, expiry, trigger); F4a: the field stage noted the lock
}

void field_effects()
{
   count_field_effects();
}

}   // namespace stage

namespace
{
void centre_of(const map::Map& m, int16_t& x, int16_t& y);   // D-36 §3.2 F4b: below, with the warp slots
}   // namespace

namespace step
{

void begin(uint32_t no_step_kinds)
{
   StepRun& r = g.step;
   g_step_event = capsule::field::FieldEvent{};
   r.has = capsule::field::take_event(&g_step_event);
   r.taken = false;
   r.on_frame = false;
   r.frame_script = 0;
   r.no_step_cell = false;
   const map::Map* m = map::current();
   if (m != nullptr && no_step_kinds != 0)
   {
      const capsule::field::Walker& w = capsule::field::walker();
      const auto kind = static_cast<unsigned>(map::behavior(map::cell_at(*m, w.x, w.y)).kind);
      r.no_step_cell = (no_step_kinds >> kind & 1u) != 0;
   }
}

bool locked()
{
   return !g.step.controls_free;
}

bool spotter()
{
   StepRun& r = g.step;
   if (r.has && g_step_event.source == capsule::field::Source::Spotter)
   {
      r.taken = true;
   }
   return r.has && g_step_event.source == capsule::field::Source::Spotter;
}

bool on_frame()
{
   StepRun& r = g.step;
   capsule::script::ScriptId id{};
   if (!r.taken && !capsule::script::running(g.main) && capsule::script::poll_triggers(id))
   {
      r.on_frame = true;
      r.frame_script = static_cast<uint16_t>(id);
      r.taken = true;
      return true;
   }
   return false;
}

bool stepping()
{
   const StepRun& r = g.step;
   return r.stepped && !r.taken && !r.no_step_cell;
}

Info info()
{
   return Info{g.step.forced_move, g.step.has};
}

bool step_script(uint16_t id)
{
   StepRun& r = g.step;
   if (r.has || id == kNoScript)
   {
      return false;
   }
   capsule::field::lock();
   start_field_script(id, capsule::field::kNoObject, capsule::field::Source::StepHook);
   r.taken = true;
   return true;
}

bool checking()
{
   const StepRun& r = g.step;
   return !r.has && !r.taken && !r.no_step_cell;
}

bool stepped()
{
   return g.step.stepped;
}

bool has_event()
{
   return g.step.has;
}

const capsule::field::FieldEvent& field_event()
{
   return g_step_event;
}

Taken event()
{
   StepRun& r = g.step;
   if (!r.has)
   {
      return frame_script() ? Taken::FrameScript : Taken::None;
   }
   r.taken = true;
   g.last = g_step_event.source;
   if (g_step_event.what == capsule::field::Request::Warp)
   {
      // D-36 §3.2 F4b: a dynamic warp through the Dynamic slot, which a warp leading back records
      const capsule::field::FieldEvent& e = g_step_event;
      WarpTarget to{};
      if (!resolve_warp(e, to))
      {
         capsule::field::release();   // nowhere to go
         return Taken::None;
      }
      centre_of(map::kWorld.maps[to.map], to.x, to.y);
      capsule::overworld::begin(to.map, to.x, to.y, capsule::script::kKeepFacing, e.transition, e.at_x,
                                e.at_y);   // the warp (not step::begin)
      return Taken::Warp;
   }
   if (g_step_event.what == capsule::field::Request::Script)
   {
      start_field_script(g_step_event.script, g_step_event.object, g_step_event.source);
      return Taken::Script;
   }
   return Taken::None;
}

bool frame_script()
{
   StepRun& r = g.step;
   if (!r.on_frame || capsule::script::running(g.main))
   {
      return false;
   }
   capsule::field::lock();
   start_field_script(r.frame_script, capsule::field::kNoObject, capsule::field::Source::Trigger);
   return true;
}

bool expiry()
{
   StepRun& r = g.step;
   uint16_t script = capsule::script::kNoExpiryScript;
   if (!r.taken && !capsule::field::has_event() && !capsule::field::locked() && expired_message(script))
   {
      capsule::field::lock();   // F1: a timed field effect ended: its expiry message, as a trigger's script runs
      start_field_script(script, capsule::field::kNoObject, capsule::field::Source::Trigger);
      r.taken = true;
      return true;
   }
   return false;
}

bool trigger()
{
   StepRun& r = g.step;
   capsule::script::ScriptId fired{};
   if (!r.taken && !capsule::field::has_event() && !capsule::field::locked() &&
       capsule::script::poll_triggers(fired))
   {
      capsule::field::lock();
      start_field_script(static_cast<uint16_t>(fired), capsule::field::kNoObject, capsule::field::Source::Trigger);
      r.taken = true;
      return true;
   }
   return false;
}

bool frame_trigger()
{
   capsule::script::ScriptId fired{};
   if (!capsule::script::running(g.main) && !capsule::field::has_event() && capsule::script::poll_triggers(fired))
   {
      capsule::field::lock();
      start_field_script(static_cast<uint16_t>(fired), capsule::field::kNoObject, capsule::field::Source::Trigger);
      g.step.taken = true;
      return true;
   }
   return false;
}

}   // namespace step

namespace stage
{

void parallel()
{
   update_parallel();
}

void screen()
{
   update_screen();
}

void darkness()
{
   apply_darkness();
}

void banner()
{
   update_banner();
}

void timer_draw()
{
   update_timer();
}

void fade()
{
   capsule::overworld::fade::step();
}

bool transitioning()
{
   return g.trans.phase != Phase::None;
}

bool previewing()
{
   return g.trans.phase == Phase::Preview;
}

bool script_running()
{
   return capsule::script::running(g.main);
}

bool field_locked()
{
   return capsule::field::locked();
}

}   // namespace stage

void warp(uint16_t map, int x, int y, uint8_t facing, uint8_t transition)
{
   begin(map, x, y, facing, transition);
}

void warp_through_door(uint16_t map, int x, int y, uint8_t facing, uint8_t transition, int door_x, int door_y)
{
   begin(map, x, y, facing, transition, static_cast<int16_t>(door_x), static_cast<int16_t>(door_y), true);
}

namespace
{

constexpr int kHalf = 2;   ///< F4b: a map's centre is half its chunk grid.

/// Whether the runner keeps a warp slot (F4b).
/// @param slot  the slot
/// @return true for Next, Dynamic and Hole
bool kept_slot(script::WarpSlot slot)
{
   return slot == script::WarpSlot::Next || slot == script::WarpSlot::Dynamic || slot == script::WarpSlot::Hole;
}

/// A slot's storage.
/// @param slot  a slot below NUM_WARP_SLOTS
/// @return it
WarpSlotData& slot_of(script::WarpSlot slot)
{
   return g.warp_slots[static_cast<size_t>(slot)];
}

/// The map's centre for a cell of -1 (F4b: no layout size is known: its chunk grid's middle).
/// @param m  the map
/// @param x  the column (negative: the centre's)
/// @param y  the row (negative: the centre's)
void centre_of(const map::Map& m, int16_t& x, int16_t& y)
{
   if (x < 0)
   {
      x = static_cast<int16_t>(m.grid_x0 * map::kChunkMetatiles + m.grid_w * map::kChunkMetatiles / kHalf);
   }
   if (y < 0)
   {
      y = static_cast<int16_t>(m.grid_y0 * map::kChunkMetatiles + m.grid_h * map::kChunkMetatiles / kHalf);
   }
}

/// Whether a map's warp fires (it has an event: a "none" warp is a landing only), whatever its level.
/// @param m  the map
/// @param i  its warp number
/// @return true when it does
bool fires(const map::Map& m, int i)
{
   const map::Warp& w = m.warps[i];
   for (int level = 0; level < map::kElevationLevels; ++level)
   {
      const auto at = static_cast<uint8_t>(level);
      for (const map::Event* e = map::find_event(m, w.from_x, w.from_y, map::EventKind::Warp, at); e != nullptr;
           e = map::find_event(m, w.from_x, w.from_y, map::EventKind::Warp, at, e))
      {
         if (e->target == i)
         {
            return true;
         }
      }
   }
   return false;
}

/// The number of the first warp on a cell that fires (the map's order, as the classic games look them up).
/// @param m  the map
/// @param x  column
/// @param y  row
/// @return a Map::warps index, or -1
int firing_warp_at(const map::Map& m, int x, int y)
{
   for (int i = 0; i < m.warp_count; ++i)
   {
      if (m.warps[i].from_x == x && m.warps[i].from_y == y && fires(m, i))
      {
         return i;
      }
   }
   return -1;
}

/// A script's or a slot's warp (F4b): the profile's starting hook, then the door or the plain warp.
/// @param s  the warp (its cell resolved but for a centre the hook may set)
void start_slot_warp(WarpStart& s)
{
   profile::warp_starting(s);
   const map::Map& to = map::kWorld.maps[s.map];
   centre_of(to, s.x, s.y);
   if (s.door)
   {
      warp_through_door(s.map, s.x, s.y, s.facing, s.transition, s.door_x, s.door_y);
   }
   else
   {
      warp(s.map, s.x, s.y, s.facing, s.transition);
   }
}

/// A script's warp to a map, or a Next / Hole slot's (F4b): the door the walker enters for Transition::Door.
/// @param map         the destination's index
/// @param x           column (negative: the centre)
/// @param y           row
/// @param facing      field::Direction, or script::kKeepFacing
/// @param transition  script::Transition, or script::kTransitionDefault
/// @param from        why
void script_warp(uint16_t map, int16_t x, int16_t y, uint8_t facing, uint8_t transition, WarpFrom from)
{
   WarpStart s{map, x, y, 0, true, transition, facing, from, false, 0, 0};
   const map::Map* here = map::current();
   if (transition == static_cast<uint8_t>(Transition::Door) && here != nullptr)
   {
      // the door the walker enters: up from its cell for a profile that walks up into doors, else the one it faces
      const field::Walker& w = field::walker();
      const uint8_t toward = profile::warp().door_walk_up ? static_cast<uint8_t>(field::DIR_UP) : w.facing;
      const int dx = w.x + field::dx_of(toward);
      const int dy = w.y + field::dy_of(toward);
      bool warp_cell = false;
      for (uint8_t i = 0; i < here->warp_count && !warp_cell; ++i)
      {
         warp_cell = here->warps[i].from_x == dx && here->warps[i].from_y == dy;
      }
      if (warp_cell && field::doors::at(dx, dy) != nullptr)
      {
         s.door = true;
         s.door_x = static_cast<int16_t>(dx);
         s.door_y = static_cast<int16_t>(dy);
      }
   }
   start_slot_warp(s);
}

}   // namespace

WarpSlotData warp_slot(script::WarpSlot slot)
{
   return kept_slot(slot) ? slot_of(slot) : WarpSlotData{};
}

void set_warp_slot(script::WarpSlot slot, const WarpSlotData& data)
{
   if (kept_slot(slot))
   {
      slot_of(slot) = data;
   }
}

bool resolve_warp(const field::FieldEvent& event, WarpTarget& out)
{
   if (event.map == map::kDynamicWarp)
   {
      // the Dynamic slot: by cell (a negative one: the game's centre, or the runner's), else by its warp number
      const WarpSlotData& d = slot_of(script::WarpSlot::Dynamic);
      if (d.map >= map::kWorld.map_count)
      {
         return false;
      }
      const map::Map& to = map::kWorld.maps[d.map];
      out = WarpTarget{d.map, d.x, d.y, d.warp, d.by_cell};
      if (!d.by_cell)
      {
         if (d.warp >= to.warp_count)
         {
            return false;
         }
         out.x = to.warps[d.warp].from_x;
         out.y = to.warps[d.warp].from_y;
      }
      return true;
   }
   if (event.map >= map::kWorld.map_count)
   {
      return false;
   }
   out = WarpTarget{event.map, static_cast<int16_t>(event.x), static_cast<int16_t>(event.y), 0, true};
   const map::Map* here = map::current();
   const int source = here != nullptr ? firing_warp_at(*here, event.at_x, event.at_y) : -1;
   if (source < 0)
   {
      return true;   // no warp of the shown map took it: the landing is a cell
   }
   // the warp it names on the destination (by number); one that leads somewhere dynamic records where this one is
   const map::Warp& from = here->warps[source];
   out.warp = from.warp;
   out.by_cell = false;
   const map::Map& to = map::kWorld.maps[event.map];
   if (from.warp < to.warp_count && to.warps[from.warp].map == map::kDynamicWarp)
   {
      WarpSlotData& d = slot_of(script::WarpSlot::Dynamic);
      d.map = map::index_of(*here);
      d.warp = static_cast<uint8_t>(source);
      d.by_cell = false;   // the classic games' rule: the cell stays as it was
   }
   return true;
}

void warp_arrive(uint16_t map, int x, int y, uint8_t facing)
{
   begin(map, x, y, facing, static_cast<uint8_t>(Transition::Fade), kNoDoorCell, 0, false, Start::Covered);
}

void set_arrival_exit(ArrivalExit exit)
{
   Trans& t = g.trans;
   t.exit_door = exit == ArrivalExit::Door;
   t.exit_step = exit == ArrivalExit::Step;
   if (t.exit_door)
   {
      static_cast<void>(field::doors::set_open(t.x, t.y));   // shown open where a door is bound to the cell
      field::show_walker(false);   // hidden behind it until the map shows
   }
}

bool warp_loading()
{
   return g.trans.phase == Phase::Covered && g.trans.covered > 0;
}

void step_events(bool stepped, bool forced_move, bool controls_free)
{
   g.step.stepped = stepped;
   g.step.forced_move = forced_move;
   g.step.controls_free = controls_free;
   profile::step_events();
}

void start_field_script(uint16_t script, uint8_t object, field::Source source)
{
   profile::script_starting(ScriptStart{script, object, source});
   run_main(script, object);
   g.has_spotter = source == field::Source::Spotter && object != field::kNoObject;
   g.spotter = object;
   g.script_was_running = true;
}

void end_field_script()
{
   profile::script_ended();
   if (profile::spotters_stop() && g.has_spotter)
   {
      // The spotters the script was started for stop spotting until they spawn again: the whole group when it
      // was the group's first (C1b), else the one
      const field::SpotterGroup& group = field::spotters();
      if (group.count > 0 && group.objects[0] == g.spotter)
      {
         for (uint8_t i = 0; i < group.count; ++i)
         {
            field::stop_sight(group.objects[i]);
         }
      }
      else
      {
         field::stop_sight(g.spotter);
      }
   }
   g.has_spotter = false;
   g.script_was_running = false;
}

uint8_t field_script_spotter()
{
   return g.has_spotter ? g.spotter : field::kNoObject;
}

script::Context& main_context()
{
   return g.main;
}

void step_warp()
{
   if (g.trans.phase != Phase::None)
   {
      update_transition();
   }
}

bool can_run_script()
{
   return !script::running(g.main) && g.trans.phase == Phase::None && !field::has_event();
}

bool run_script(uint16_t script, uint8_t self)
{
   if (!can_run_script())
   {
      return false;
   }
   field::lock();
   run_main(script, self);
   return true;
}

uint8_t darkness()
{
   return g.darkness;
}

bool script_running()
{
   return script::running(g.main);
}

bool transitioning()
{
   return g.trans.phase != Phase::None;
}

bool previewing()
{
   return g.trans.phase == Phase::Preview;
}

field::Source last_source()
{
   return g.last;
}

int32_t timer_seconds()
{
   return g.timer_on ? (g.timer_frames + kFramesPerSecond - 1) / kFramesPerSecond : 0;
}

bool banner_shown()
{
   return g.banner.phase != kBannerNone;
}

}   // namespace capsule::overworld

namespace capsule::script::world
{
namespace
{

/// The cell of an object or the walker.
/// @param obj    local ID, or kObjectPlayer
/// @param[out] x  column
/// @param[out] y  row
/// @return false when there is no such (shown) object
bool cell_of(uint8_t obj, int& x, int& y)
{
   if (obj == kObjectPlayer)
   {
      x = field::walker().x;
      y = field::walker().y;
      return true;
   }
   const field::Object* o = field::object(obj);
   if (o == nullptr || !o->active)
   {
      return false;
   }
   x = o->x;
   y = o->y;
   return true;
}

}   // namespace

bool move(uint8_t obj, uint8_t dir, uint16_t steps)
{
   if (obj == kObjectPlayer)
   {
      field::move_walker(dir, steps);
      return true;
   }
   return field::move_object(obj, dir, steps);
}

bool path_clear(uint8_t obj, uint8_t dir, uint16_t steps)
{
   return obj == kObjectPlayer ? field::walker_path_clear(dir, steps) : field::object_path_clear(obj, dir, steps);
}

bool moving(uint8_t obj)
{
   return obj == kObjectPlayer ? field::walker_moving() : field::object_moving(obj);
}

void face(uint8_t obj, uint8_t dir)
{
   if (obj == kObjectPlayer)
   {
      field::face_walker(dir);
   }
   else
   {
      field::face_object(obj, dir);
   }
}

void face_toward(uint8_t obj, uint8_t other)
{
   int x = 0;
   int y = 0;
   int ox = 0;
   int oy = 0;
   if (!cell_of(obj, x, y) || !cell_of(other, ox, oy) || (x == ox && y == oy))
   {
      return;
   }
   const int dx = ox - x;
   const int dy = oy - y;
   const int adx = dx < 0 ? -dx : dx;
   const int ady = dy < 0 ? -dy : dy;
   uint8_t d = field::DIR_DOWN;
   if (adx >= ady)
   {
      d = dx < 0 ? field::DIR_LEFT : field::DIR_RIGHT;
   }
   else
   {
      d = dy < 0 ? field::DIR_UP : field::DIR_DOWN;
   }
   face(obj, d);
}

void show(uint8_t obj, bool on)
{
   field::show_object(obj, on);
}

bool route(uint8_t obj, const uint8_t* code, uint16_t len, bool from_script)
{
   if (len < route::kMinRouteBytes)
   {
      return false;
   }
   if (obj == kObjectPlayer)
   {
      field::route_walker(code);
      return true;
   }
   return field::route_object(obj, code, from_script);
}

bool routes_busy()
{
   return field::routes_busy();
}

bool self_switch(uint8_t obj, uint8_t letter)
{
   return field::self_switch(obj, letter);
}

void set_self_switch(uint8_t obj, uint8_t letter, bool on)
{
   field::set_self_switch(obj, letter, on);
}

int32_t query(Query q, uint8_t obj)
{
   int x = 0;
   int y = 0;
   switch (q)
   {
   case Query::PosX:
   case Query::PosY:
      if (!cell_of(obj, x, y))
      {
         return 0;
      }
      return q == Query::PosX ? x : y;
   case Query::Facing:
      if (obj == kObjectPlayer)
      {
         return field::walker().facing;
      }
      return field::object(obj) != nullptr ? field::object(obj)->facing : 0;
   case Query::MapIndex:
   {
      const map::Map* m = map::current();
      return m != nullptr ? map::index_of(*m) : 0;
   }
   case Query::Steps:
      return static_cast<int32_t>(field::walker().steps & overworld::kStepsMask);
   case Query::Timer:
      return overworld::timer_seconds();
   case Query::Respawn:   // C18: the game's numbering, through its port
      return respawn();
   case Query::Vehicle:   // C18: the class `vehicle N;` set
      return field::walker().vehicle_class;
   case Query::DynamicWarpMap:   // C26: the game's remembered dynamic warp, through its port
      return warp_map(WarpSlot::Dynamic);
   case Query::PlayerId:   // C30: the game's player id number, through its port
      return player_id();
   case Query::WorldIndex:   // the shown map's world, region and subregion (capsule/map/world_tree.h; 255: none)
      return world_tree::current_world();
   case Query::RegionIndex:
      return world_tree::current_region();
   case Query::SubregionIndex:
      return world_tree::current_subregion();
   case Query::NUM_QUERIES:
      break;
   }
   return 0;
}

// I4: weak (CAPSULE_WEAK), so a game that runs its own warp sequence (an imported game's doors and fades) keeps
// its own warp() and warping() and the rest of this port. D-36 §3.2 F4b: the map's centre for a cell of -1, a door
// warp through the door the walker enters, the profile's warp "starting" hook
CAPSULE_WEAK void warp(AssetKey map, int16_t x, int16_t y, uint8_t facing, uint8_t transition)
{
   const map::Map* m = map::find(map);
   if (m == nullptr)
   {
      return;   // a map the build does not have: no warp
   }
   overworld::script_warp(map::index_of(*m), x, y, facing, transition, overworld::WarpFrom::Script);
}

// D-36 §3.2 F4c: the script's release and map edits are the runner's, with the profile's hooks for a game's part
// (these replace the script's weak defaults)

void release(uint8_t self, bool all)
{
   (void)self;
   (void)all;
   overworld::profile::script_release();   // a game's own step first (its message box closes)
   field::release();
}

void set_metatile(int16_t x, int16_t y, int32_t tile, bool solid)
{
   const map::Map* m = map::current();
   if (m == nullptr)
   {
      return;
   }
   map::MapCell cell = map::cell_at(*m, x, y);
   map::MetatileId layers[map::kMaxLayers];
   for (map::MetatileId& id : layers)
   {
      id = map::kNoMetatile;
   }
   const overworld::Translated t = overworld::profile::cell_metatile(x, y, tile, solid, cell, layers);
   if (t == overworld::Translated::Refused)
   {
      return;
   }
   if (t == overworld::Translated::Default)
   {
      // the engine's meaning: a metatile of the world on each layer the cell draws; solid: its collision
      constexpr map::MapCell kSolid = map::MapCell{1} << map::kCellCollisionShift;
      for (int l = 0; l < map::kMaxLayers; ++l)
      {
         layers[l] = map::metatile_at(*m, l, x, y) != map::kNoMetatile ? static_cast<map::MetatileId>(tile)
                                                                         : map::kNoMetatile;
      }
      cell = (cell & ~map::kCellCollisionMask) | (solid ? kSolid : map::MapCell{0});
   }
   map::set_cell(x, y, cell, layers);   // the data only: the script redraws the view (or the map loads)
}

void set_template(uint8_t obj, TemplateOp kind, int32_t a, int32_t b)
{
   if (kind == TemplateOp::Pos)
   {
      field::set_template_cell(obj, a, b);
      return;
   }
   if (kind == TemplateOp::Here)
   {
      const field::Object* o = field::object(obj);
      if (o != nullptr)
      {
         field::set_template_cell(obj, o->x, o->y);
      }
      return;
   }
   map::Movement movement = map::Movement::Static;
   uint8_t arg = 0;
   uint8_t flags = 0;
   uint8_t facing = field::NUM_DIRECTIONS;
   const overworld::Translated t = overworld::profile::template_movement(a, movement, arg, flags, facing);
   if (t == overworld::Translated::Default)
   {
      if (a < 0 || a >= static_cast<int32_t>(map::Movement::NUM_MOVEMENTS))
      {
         return;   // the engine's meaning: a map::Movement, with no argument
      }
      movement = static_cast<map::Movement>(a);
   }
   else if (t == overworld::Translated::Refused)
   {
      return;
   }
   field::set_template_movement(obj, movement, arg, flags, facing);
}

// D-36 §3.2 F4b: the warp slots are the runner's (overworld::warp_slot()); these replace the script's weak defaults

void set_warp(WarpSlot slot, AssetKey map, int32_t x, int32_t y)
{
   const map::Map* m = map::find(map);
   if (m == nullptr)
   {
      return;
   }
   const uint16_t index = map::index_of(*m);
   const auto cx = static_cast<int16_t>(x);
   const auto cy = static_cast<int16_t>(y);
   overworld::WarpSlotData d = overworld::warp_slot(slot);
   if (slot == WarpSlot::Hole)
   {
      d.map = index;   // the hole falls to the walker's cell on it
      d.set = true;
   }
   else if (slot == WarpSlot::Next)
   {
      d = overworld::WarpSlotData{index, cx, cy, 0, true, true};
   }
   else
   {
      d.map = index;   // the Dynamic slot by cell (its warp number stays; the escape and dive slots are not kept)
      d.x = cx;
      d.y = cy;
      d.by_cell = true;
      d.set = true;
   }
   overworld::set_warp_slot(slot, d);
}

int32_t warp_map(WarpSlot slot)
{
   const overworld::WarpSlotData d = overworld::warp_slot(slot);
   return slot == WarpSlot::Dynamic && d.map < map::kWorld.map_count ? int32_t{d.map} : kNoWarpMap;
}

bool warp_to(WarpSlot slot, uint8_t transition)
{
   overworld::WarpSlotData d = overworld::warp_slot(slot);
   if ((slot != WarpSlot::Hole && slot != WarpSlot::Next) || !d.set || d.map >= map::kWorld.map_count)
   {
      return false;   // nothing remembered (the dynamic, dive and escape slots are not warped to)
   }
   const auto fall = static_cast<uint8_t>(Transition::Fall);
   if (slot == WarpSlot::Hole)
   {
      // a hole is a fall at the walker's cell, whatever the command's transition
      const field::Walker& w = field::walker();
      overworld::script_warp(d.map, static_cast<int16_t>(w.x), static_cast<int16_t>(w.y), kKeepFacing, fall,
                             overworld::WarpFrom::Hole);
      return true;
   }
   d.set = false;   // the Next slot is taken
   overworld::set_warp_slot(slot, d);
   if (transition == fall)
   {
      overworld::WarpStart s{d.map, d.x, d.y, d.warp, d.by_cell, transition, kKeepFacing,
                             overworld::WarpFrom::NextFall, false, 0, 0};
      overworld::start_slot_warp(s);
   }
   else
   {
      overworld::script_warp(d.map, d.x, d.y, kKeepFacing, transition, overworld::WarpFrom::Next);
   }
   return true;
}

CAPSULE_WEAK bool warping()
{
   return overworld::transitioning();
}

CAPSULE_WEAK void set_darkness(uint8_t level)
{
   const uint8_t darkest = map::kWorld.darkness_level_count;
   overworld::g.darkness = level > darkest ? darkest : level;
   // C8: kept (level + 1) in the map-lifetime variable a save keeps; the next map clears it
   if (kBank.darkness_var != kNoVar)
   {
      set_var(VarId{kBank.darkness_var}, int32_t{overworld::g.darkness} + 1);
   }
}

bool escape(uint8_t transition)
{
   AssetKey to{};
   int16_t x = 0;
   int16_t y = 0;
   uint8_t facing = 0;
   if (!actions::escape_point(to, x, y, facing))
   {
      return false;
   }
   // C8: the recorded key resolves through the world; a map the build no longer has is no escape point
   const map::Map* m = map::find(to);
   if (m == nullptr)
   {
      return false;
   }
   overworld::begin(map::index_of(*m), x, y, facing, transition);
   return true;
}

void place(uint8_t obj, int16_t x, int16_t y, uint8_t facing)
{
   if (obj == kObjectPlayer)
   {
      field::place(x, y, facing < field::NUM_DIRECTIONS ? facing : static_cast<uint8_t>(field::walker().facing));
      return;
   }
   field::place_object(obj, x, y,
                       facing < field::NUM_DIRECTIONS ? facing : static_cast<uint8_t>(field::NUM_DIRECTIONS));
}

void scroll(uint8_t dir, int16_t cells, uint8_t speed)
{
   auto& s = overworld::g.screen;
   s.pan_speed = speed >= 1 && speed <= route::kMaxSpeed ? speed : route::kDefaultSpeed;
   if (dir >= field::NUM_DIRECTIONS)
   {
      s.pan_tx = 0;
      s.pan_ty = 0;
      return;
   }
   s.pan_tx += field::dx_of(dir) * int32_t{cells} * map::kMetatilePixels;
   s.pan_ty += field::dy_of(dir) * int32_t{cells} * map::kMetatilePixels;
}

bool scrolling()
{
   const auto& s = overworld::g.screen;
   return s.pan_x != s.pan_tx || s.pan_y != s.pan_ty;
}

void tint(hal::video::Color color, uint8_t strength, uint16_t frames)
{
   auto& s = overworld::g.screen;
   const int now = (s.tint_frames == 0 || s.tint_t >= s.tint_frames)
                      ? s.tint_to
                      : s.tint_from + (int{s.tint_to} - s.tint_from) * s.tint_t / s.tint_frames;
   s.tint_from = static_cast<uint8_t>(now);   // changes continue from the strength shown
   if (strength > 0)
   {
      s.tint = color;
   }   // `tint off` fades the shown color out
   s.tint_to = strength > overworld::kMaxTint ? uint8_t{overworld::kMaxTint} : strength;
   s.tint_frames = frames;
   s.tint_t = 0;
}

void flash(hal::video::Color color, uint16_t frames)
{
   auto& s = overworld::g.screen;
   s.flash = color;
   s.flash_frames = frames == 0 ? uint16_t{1} : frames;
   s.flash_t = s.flash_frames;
}

void shake(uint8_t power, uint16_t frames)
{
   auto& s = overworld::g.screen;
   s.shake = power;
   s.shake_t = frames;
}

// C9: the scene defaults. Weak (CAPSULE_WEAK), so a game with its own camera, layouts or darkness keeps them.
CAPSULE_WEAK void fade_darkness(uint8_t level)
{
   set_darkness(level);   // no gradual change in the engine: at once
}

CAPSULE_WEAK bool darkness_fading()
{
   return false;
}

CAPSULE_WEAK void set_layout(int32_t n)
{
   map::set_layout(n >= 1 && n <= map::kWorld.map_count ? &map::kWorld.maps[n - 1] : nullptr);
}

// C12: the location banner a map shows on arrival (none for a map without a location).
CAPSULE_WEAK void show_map_banner()
{
   const uint8_t loc = overworld::location_of(overworld::shown_map());
   if (loc != map::kNoLocation)
   {
      overworld::show_banner(loc);
   }
}

CAPSULE_WEAK void camera_detach()
{
   field::spawn_camera();
}

CAPSULE_WEAK void camera_attach()
{
   field::remove_camera();
}

CAPSULE_WEAK void camera_shake(int32_t vertical, int32_t horizontal, int32_t count, int32_t delay, bool sound)
{
   (void)sound;   // the engine's shake has no sound of its own
   const int32_t power = vertical > horizontal ? vertical : horizontal;
   const int32_t frames = count * delay;
   shake(static_cast<uint8_t>(clamp_to<int32_t>(power, 0, overworld::kMaxShakePower)),
         static_cast<uint16_t>(clamp_to<int32_t>(frames, 0, overworld::kMaxShakeFrames)));
}

void timer_start(int32_t seconds)
{
   auto& st = overworld::g;
   st.timer_on = true;
   st.timer_frames = seconds * kFramesPerSecond;
   st.timer_shown = -1;
}

void timer_stop()
{
   auto& st = overworld::g;
   st.timer_on = false;   // update_timer() clears its text once BG0 is free
   st.timer_frames = 0;
}

void encounters(bool on)
{
   field::set_encounters(on);
}

}   // namespace capsule::script::world

namespace capsule::script::actions
{

// Strong over field_actions.cpp's weak default: the shown map's flight menu scope (the world tree's flight_menu
// rule; every point without a tree, or for a point whose map is not in the world)
bool flight_listed(const FlightPointInfo& point)
{
   const map::Map* target = map::find(point.map);
   const map::Map* here = map::current();
   if (target == nullptr || here == nullptr)
   {
      return true;
   }
   return world_tree::flight_listed(map::index_of(*here), map::index_of(*target));
}

} // namespace capsule::script::actions
