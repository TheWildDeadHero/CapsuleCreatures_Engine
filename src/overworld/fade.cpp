/// @file
/// The overworld's screen fade (D-36 §3.2 F2; capsule/overworld/fade.h).
#include "capsule/overworld/fade.h"

#include "capsule/core/memory.h"
#include "capsule/gfx/palette.h"

namespace capsule::overworld::fade
{

namespace
{

constexpr uint32_t kAllBanks = 0xFFFFFFFFu;               ///< Every BG and OBJ bank.
constexpr uint8_t kFull = gfx::palette::kFadeFull;         ///< The coefficient of the colour.

/// The fade under way.
struct Run
{
   Style style{};                ///< Its style.
   bool active = false;          ///< It runs.
   bool finishing = false;       ///< Stepped: its last step is held.
   uint8_t finished = 0;         ///< Stepped: calls held so far.
   bool obj_turn = false;        ///< Stepped, alternate: the next call is the sprites'.
   uint8_t delay = 0;            ///< Stepped: frames before each step.
   uint8_t waited = 0;           ///< Stepped: frames waited before the next step.
   uint8_t y = 0;                ///< The fade's position (0 the palettes to 16 the colour).
   uint8_t target = 0;           ///< Where it goes.
   uint8_t base = 0;             ///< Stepped, from_shown: the coefficient it blends from.
   uint8_t frames = 0;           ///< Linear: frames from end to end.
   uint8_t t = 0;                ///< Linear: frames into it.
   bool out = false;             ///< Toward the colour.
   hal::video::Color color = 0;  ///< Black or white.
   uint8_t coef = 0;             ///< The coefficient shown.
};

CAPSULE_EWRAM_BSS Run g{};   ///< The fade (D-42: EWRAM, the main loop's).

/// Shows a coefficient.
/// @param coef  0-16
void apply(uint8_t coef)
{
   g.coef = coef;
   gfx::palette::set_fade(kAllBanks, g.color, coef);
}

/// One linear call.
void step_linear()
{
   if (g.t < g.frames)
   {
      ++g.t;
   }
   const auto moved = static_cast<uint8_t>(kFull * g.t / g.frames);
   apply(g.out ? moved : static_cast<uint8_t>(kFull - moved));
   if (g.t >= g.frames)
   {
      g.active = false;
   }
}

/// One stepped call (the background banks' call delays, then shows; a step moves after the sprites' call).
void step_stepped()
{
   if (g.finishing)
   {
      if (g.finished == g.style.hold)
      {
         g.active = false;   // the last step was shown hold + 1 calls ago
         g.finishing = false;
      }
      else
      {
         ++g.finished;
      }
      return;
   }
   if (!g.obj_turn)
   {
      if (g.waited < g.delay)
      {
         ++g.waited;   // the delay is counted before each step
         return;
      }
      g.waited = 0;
      // From the coefficient shown when it began (from_shown), else from none
      apply(static_cast<uint8_t>(g.base + (kFull - g.base) * g.y / kFull));
   }
   if (g.style.alternate)
   {
      g.obj_turn = !g.obj_turn;
      if (g.obj_turn)
      {
         return;   // the sprites' call comes next; the step moves after it
      }
   }
   const uint8_t delta = g.style.delta;
   if (g.y == g.target)
   {
      g.finishing = true;
      g.finished = 0;
   }
   else if (g.y < g.target)
   {
      g.y = static_cast<uint8_t>(g.y + delta > g.target ? g.target : g.y + delta);
   }
   else
   {
      g.y = static_cast<uint8_t>(g.y < g.target + delta ? g.target : g.y - delta);
   }
}

}   // namespace

void begin(bool out, hal::video::Color color, uint8_t delay)
{
   begin(profile_style(), out, color, delay);
}

void begin(const Style& style, bool out, hal::video::Color color, uint8_t delay)
{
   const uint8_t shown = g.coef;
   g = Run{};
   g.style = style;
   g.active = true;
   g.out = out;
   g.color = color;
   if (style.kind == Kind::Linear)
   {
      g.frames = style.frames == 0 ? kDefaultFrames : style.frames;
      g.coef = out ? 0 : kFull;
      return;
   }
   g.delay = delay;
   g.waited = delay;   // the first step is not delayed
   g.base = out && style.from_shown ? shown : 0;
   g.y = out ? 0 : kFull;
   g.target = out ? kFull : 0;
   g.coef = out ? shown : kFull;
   if (style.first_at_once)
   {
      step_stepped();
   }
}

void step()
{
   if (!g.active)
   {
      return;
   }
   if (g.style.kind == Kind::Linear)
   {
      step_linear();
   }
   else
   {
      step_stepped();
   }
}

bool active()
{
   return g.active;
}

uint8_t coefficient()
{
   return g.coef;
}

void show(hal::video::Color color, uint8_t coef)
{
   g.active = false;
   g.color = color;
   apply(coef);
}

void reset(uint8_t shown)
{
   g = Run{};
   g.coef = shown;   // D-36 §3.2 F2c: what the screen shows (a fade-out from_shown starts there)
}

}   // namespace capsule::overworld::fade
