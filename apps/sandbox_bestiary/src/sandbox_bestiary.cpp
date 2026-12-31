/// @file
/// The bestiary's sandbox (D-45; simple shapes): the sandbox's bestiary (data/bestiary.json) browsed on the test
/// kit's console. Up / Down move through the shown dex, L / R change dex (two: national, every entry; valley, five
/// in its own order), A / B are a sighting and a defeat of the entry (D-52: research events raising its met and
/// defeated counters, shown with the research points and level they give), START writes the save image and SELECT
/// reads it back. The page shows the cursor's entry: its numbers, every parameter (category text, height, color
/// choice, marks flags, rival species, home area, sizes list, met) and its habitat, lit on a grid of the four areas
/// with each record's methods and conditions (from the sandbox world's encounter tables, then the manifest's
/// overrides: Glimmet added to the ridge, Starmote hidden, Voltmink's pond removed), and its held items (the held
/// function: the unowned held items of its species, from the Starter's battle data: item id and chance). D-51: LEFT /
/// RIGHT toggle the entry's seen and caught marks; the reveal rules decide what the page shows (category and habitat
/// once seen, the rest and the held items once caught, the sizes once caught and met twice, the color at research
/// level 1; "???" otherwise), and each
/// lit area's cell is filled with the entry's spawn-rarity tier there (C common, U uncommon, R rare; '#' an added
/// area).
///
/// Laid out like a game: the engine library, reference/project.json (the world for the habitat, the bestiary, debug
/// names), data/ (world, tileset, maps, encounter tables, bestiary; shapes only) and this scene code; the browser's
/// logic is browser.cpp, which the headless smoke test runs too. The world's worlds tree (one world, the lowlands and
/// the highlands) places the areas; the status row names the regions the entry lives in.
#include "browser.h"

#include "capsule/bestiary/bestiary.h"
#include "capsule/dex/dex.h"
#include "capsule/hal/system.h"
#include "capsule/map/world_tree.h"
#include "test_kit.h"

#include "bestiary_ids.h"
#include "encounter_ids.h"

#include <cstdint>

namespace
{

using namespace capsule;
using namespace capsule::testkit;
using hal::input::Key;
namespace bs = capsule::bestiary;
using sandbox_bestiary::Action;

constexpr auto kApp = text::encode("BESTIARY SANDBOX");                 ///< App title.
constexpr auto kHint1 = text::encode("U/D entry L/R dex A see B def");  ///< Controls, line 1.
constexpr auto kHint2 = text::encode("<seen >caught START/SEL save");    ///< Controls, line 2.

/// @name Layout (console cells)
///@{
constexpr int kDexRow = 1;          ///< The dex and the cursor's numbers.
constexpr int kListTop = 2;         ///< First row of the number list.
constexpr int kListRows = 8;        ///< Rows of the list.
constexpr int kListHalf = kListRows / 2;   ///< Rows above the cursor while the list scrolls.
constexpr int kNumberCol = 1;       ///< The list's numbers.
constexpr int kNumberDigits = 3;    ///< Their digits.
constexpr int kKeyCol = 5;          ///< The list's entry keys.
constexpr int kKeyCells = 11;       ///< Cells of a key in the list.
constexpr int kGridCol = 17;        ///< The area grid's first column.
constexpr int kGridTop = 2;         ///< Its first row.
constexpr int kCellCols = 6;        ///< Columns of one area's cell (and a gap).
constexpr int kCellRows = 3;        ///< Rows of one area's cell (the label, two rows of fill).
constexpr int kCellFill = 5;        ///< Fill columns of a cell.
constexpr int kRecordRow = 8;       ///< The habitat's records under the grid.
constexpr int kHeldRow = 10;        ///< The entry's held items (under the number list).
constexpr int kHeldCol = 5;         ///< Their first column.
constexpr int kHeldEnd = 16;        ///< The column they stop before (the habitat's records follow).
constexpr int kDetailTop = 11;      ///< First row of the entry's parameters.
constexpr int kValueCol = 9;        ///< Their values.
constexpr int kHalfCol = 15;        ///< The second column of a row with two values.
constexpr int kStatusRow = 17;      ///< The save status (and the regions the entry lives in).
constexpr int kRegionCells = 9;     ///< Most cells of a region's name on the status row.
constexpr int kNameCells = 12;      ///< Most cells of a debug name shown.
constexpr int kCountCol = 4;        ///< D-52: the met count (the research row: met, defeated, points, level).
constexpr int kDefeatCol = 9;       ///< D-52: the defeated label.
constexpr int kDefeatValueCol = 13; ///< D-52: the defeated count.
constexpr int kResearchCol = 18;    ///< D-52: the research label.
constexpr int kPointsCol = 22;      ///< D-52: the research points.
constexpr int kLevelCol = 26;       ///< D-52: the research level ("L" and its digit).
///@}

/// The color choice's names (bestiary_ids.h BESTIARY_CHOICE_COLOR_..., this sandbox's own table).
constexpr const char* kColorNames[] = {"green", "brown", "blue", "yellow", "white"};
static_assert(sizeof(kColorNames) / sizeof(kColorNames[0]) == bestiary_ids::BESTIARY_CHOICE_COLOR_WHITE + 1);
/// The marks flags' letters (bit order), '-' when clear.
constexpr char kMarkLetters[] = "fgy";
/// The world's encounter methods' letters (encounter_ids.h order: walk, swim, lure).
constexpr char kMethodLetters[] = "WSL";
/// The world's encounter conditions' letters (night, rain).
constexpr char kConditionLetters[] = "nr";
static_assert(sizeof(kMethodLetters) - 1 == encounter_ids::NUM_ENCOUNTER_METHODS);
static_assert(sizeof(kConditionLetters) - 1 == encounter_ids::NUM_ENCOUNTER_CONDITIONS);
static_assert(bestiary_ids::NUM_BESTIARY_AREAS == sandbox_bestiary::kGridAreas);
constexpr int kLetterBuffer = 8;    ///< Room for a run of letters and its end.
/// D-51: the habitat's tiers' letters (bestiary_ids.h BESTIARY_TIER_HABITAT_..., in order).
constexpr char kTierLetters[] = "CUR";
static_assert(sizeof(kTierLetters) - 1 == bestiary_ids::NUM_BESTIARY_TIERS);
constexpr int kFillChars = 2;          ///< D-51: a fill letter and its end.
constexpr char kAddedFill[] = "#";      ///< D-51: the fill of a lit area without a tier (the manifest adds it).
constexpr const char* kUnknown = "???"; ///< D-51: a value the reveal rules do not show yet.
constexpr int kMarkCol = kCols - 2;     ///< D-51: the seen / caught marks on the dex row (its last cells).

/// D-51: the fill letter of a lit area.
/// @param tier  the entry's tier there
/// @param out   kFillChars chars (out): the letter and its end
void tier_fill(uint8_t tier, char* out)
{
   out[0] = tier < bestiary_ids::NUM_BESTIARY_TIERS ? kTierLetters[tier] : kAddedFill[0];
   out[1] = '\0';
}

/// A debug name (the project sets "debug_names").
/// @param names  a Names table
/// @param i      its index
/// @return the name, or "?"
const char* name_of(const char* const* names, uint32_t i)
{
   return names != nullptr ? names[i] : "?";
}

/// Prints a debug name cut to a width.
/// @param ink    console ink
/// @param x      column
/// @param y      row
/// @param name   the name
/// @param cells  the most cells
/// @return the column after it
int put_name(Ink ink, int x, int y, const char* name, int cells)
{
   char cut[kNameCells + 1] = {};
   int n = 0;
   while (n < cells && n < kNameCells && name[n] != '\0')
   {
      cut[n] = name[n];
      ++n;
   }
   return put_ascii(ink, x, y, cut);
}

/// Letters for the set bits of a value.
/// @param out      kLetterBuffer chars (out)
/// @param bits     the value
/// @param letters  one letter per bit
/// @param n        bits
/// @param clear    the letter of a clear bit, or 0 to leave it out
void letters_of(char* out, uint32_t bits, const char* letters, int n, char clear)
{
   int k = 0;
   for (int i = 0; i < n && k < kLetterBuffer - 1; ++i)
   {
      if ((bits >> i & 1u) != 0)
      {
         out[k++] = letters[i];
      }
      else if (clear != 0)
      {
         out[k++] = clear;
      }
   }
   out[k] = '\0';
}

/// Draws the number list around the cursor.
/// @param b  the browser
void draw_list(const sandbox_bestiary::Browser& b)
{
   const bs::Names* names = bs::data()->names;
   const uint16_t size = bs::dex_size(b.dex);
   int first = b.number - kListHalf;
   first = first > size - kListRows + 1 ? size - kListRows + 1 : first;
   first = first < 1 ? 1 : first;
   for (int row = 0; row < kListRows; ++row)
   {
      const int number = first + row;
      if (number > size)
      {
         break;
      }
      const bool on = number == b.number;
      const uint16_t e = bs::entry_at(b.dex, static_cast<uint16_t>(number));
      put_ascii(on ? INK_TITLE : INK_DIM, 0, kListTop + row, on ? ">" : " ");
      put_uint(on ? INK_ON : INK_DIM, kNumberCol, kListTop + row, static_cast<uint32_t>(number), kNumberDigits);
      put_name(on ? INK_ON : INK_DIM, kKeyCol, kListTop + row, name_of(names ? names->entries : nullptr, e - 1u),
               kKeyCells);
   }
}

/// Draws the area grid (an area's cell lit when the entry's habitat lists it) and the records under it.
/// @param b  the browser
void draw_habitat(const sandbox_bestiary::Browser& b)
{
   const bs::Names* names = bs::data()->names;
   const uint16_t e = sandbox_bestiary::entry(b);
   const bool known = sandbox_bestiary::shown(b, bestiary_ids::BESTIARY_FUNCTION_HABITAT);   // D-51: the reveal
   for (int area = 0; area < sandbox_bestiary::kGridAreas; ++area)
   {
      const int x = kGridCol + (area % sandbox_bestiary::kGridCols) * kCellCols;
      const int y = kGridTop + (area / sandbox_bestiary::kGridCols) * kCellRows;
      const bool on = known && sandbox_bestiary::lit(b, static_cast<uint16_t>(area));
      char fill[kFillChars];
      tier_fill(sandbox_bestiary::tier(b, static_cast<uint16_t>(area)), fill);
      put_name(on ? INK_TITLE : INK_DIM, x, y, name_of(names ? names->areas : nullptr, area), kCellFill);
      for (int r = 1; r < kCellRows; ++r)
      {
         for (int c = 0; c < kCellFill; ++c)
         {
            put_ascii(on ? INK_ON : INK_OFF, x + c, y + r, on ? fill : ".");
         }
      }
   }
   if (!known)
   {
      put_ascii(INK_OFF, kGridCol, kRecordRow, "habitat ???");
      return;
   }
   if (bs::habitat_hidden(e))
   {
      put_ascii(INK_OFF, kGridCol, kRecordRow, "habitat hidden");
      return;
   }
   const bs::Span s = bs::habitat(e);
   int x = kGridCol;
   int y = kRecordRow;
   for (uint16_t i = 0; i < s.count && y < kDetailTop; ++i)
   {
      char ms[kLetterBuffer];
      char cs[kLetterBuffer];
      letters_of(ms, s.records[i].methods, kMethodLetters, encounter_ids::NUM_ENCOUNTER_METHODS, 0);
      letters_of(cs, s.records[i].conditions, kConditionLetters, encounter_ids::NUM_ENCOUNTER_CONDITIONS, 0);
      x = put_name(INK_DIM, x, y, name_of(names ? names->areas : nullptr, s.records[i].area), kCellFill);
      x = put_ascii(INK_ON, x + 1, y, ms[0] != '\0' ? ms : "+");   // '+': an area the manifest adds
      x = put_ascii(INK_OFF, x, y, cs);
      char ts[kFillChars];   // D-51: the record's most common tier
      tier_fill(bs::tier(e, s.records[i].area, bs::kAnyMethod), ts);
      put_ascii(INK_TITLE, x + 1, y, ts);
      x = kGridCol;
      ++y;
   }
   if (s.count == 0)
   {
      put_ascii(INK_OFF, kGridCol, kRecordRow, "no areas");
   }
}

/// Draws the regions of the world's worlds tree the entry lives in (its habitat rolled up by level): the first one's
/// name, "+" when there are more, "-" for none.
/// @param b  the browser
/// @param x  the first column on the status row
void draw_regions(const sandbox_bestiary::Browser& b, int x)
{
   namespace wt = capsule::world_tree;
   const wt::Tree* tree = wt::data();
   x = put_ascii(INK_DIM, x, kStatusRow, "in ");
   int found = 0;
   for (uint8_t r = 0; tree != nullptr && r < tree->region_count; ++r)
   {
      if (!sandbox_bestiary::lives_in(b, bs::Level::Region, r))
      {
         continue;
      }
      if (found++ == 0)
      {
         x = put_name(INK_ON, x, kStatusRow, wt::name_of(wt::Level::Region, r), kRegionCells);
      }
   }
   put_ascii(INK_DIM, x, kStatusRow, found == 0 ? "-" : found > 1 ? "+" : "");
}

/// Draws the entry's held items: each as its item id and its chance in percent ("1:50%"); "???" while the reveal
/// rules do not show them.
/// @param b  the browser
void draw_held(const sandbox_bestiary::Browser& b)
{
   constexpr uint32_t kPercentScale = 100;   // held_chance()'s scale: whole percents
   const uint16_t e = sandbox_bestiary::entry(b);
   const bs::HeldSpan s = bs::held_items(e);
   put_ascii(INK_DIM, 0, kHeldRow, "held");
   if (!sandbox_bestiary::shown(b, bestiary_ids::BESTIARY_FUNCTION_HELD))   // D-51: the reveal (once caught)
   {
      put_ascii(INK_OFF, kHeldCol, kHeldRow, kUnknown);
      return;
   }
   int x = kHeldCol;
   for (uint16_t k = 0; k < s.count && x < kHeldEnd; ++k)
   {
      x = put_uint(INK_ON, x, kHeldRow, s.items[k].item);
      x = put_ascii(INK_DIM, x, kHeldRow, ":");
      x = put_uint(INK_ON, x, kHeldRow, bs::held_chance(e, k, kPercentScale));
      x = put_ascii(INK_DIM, x, kHeldRow, "%") + 1;
   }
   if (s.count == 0)
   {
      put_ascii(INK_OFF, kHeldCol, kHeldRow, "nothing");
   }
}

/// Draws the entry's parameters.
/// @param b  the browser
void draw_details(const sandbox_bestiary::Browser& b)
{
   using namespace bestiary_ids;
   const bs::Names* names = bs::data()->names;
   const uint16_t e = sandbox_bestiary::entry(b);
   int y = kDetailTop;
   // D-51: a value the reveal rules do not show yet is "???"
   const auto hidden = [&b](uint8_t subject) { return !sandbox_bestiary::shown(b, subject); };
   put_ascii(INK_DIM, 0, y, "category");
   if (hidden(BESTIARY_PARAM_CATEGORY))
   {
      put_ascii(INK_OFF, kValueCol, y, kUnknown);
   }
   else
   {
      put(INK_ON, kValueCol, y, bs::text(e, BESTIARY_PARAM_CATEGORY));
   }
   ++y;
   put_ascii(INK_DIM, 0, y, "height");
   if (hidden(BESTIARY_PARAM_HEIGHT))
   {
      put_ascii(INK_OFF, kValueCol, y, kUnknown);
   }
   else
   {
      put_uint(INK_ON, kValueCol, y, static_cast<uint32_t>(bs::number(e, BESTIARY_PARAM_HEIGHT)));
   }
   put_ascii(INK_DIM, kHalfCol, y, "color");
   put_ascii(hidden(BESTIARY_PARAM_COLOR) ? INK_OFF : INK_ON, kHalfCol + kKeyCol + 1, y,
             hidden(BESTIARY_PARAM_COLOR) ? kUnknown : kColorNames[bs::choice(e, BESTIARY_PARAM_COLOR)]);
   ++y;
   char marks[kLetterBuffer];
   letters_of(marks, bs::flags(e, BESTIARY_PARAM_MARKS), kMarkLetters, sizeof(kMarkLetters) - 1, '-');
   put_ascii(INK_DIM, 0, y, "marks");
   put_ascii(hidden(BESTIARY_PARAM_MARKS) ? INK_OFF : INK_ON, kValueCol, y,
             hidden(BESTIARY_PARAM_MARKS) ? kUnknown : marks);
   put_ascii(INK_DIM, kHalfCol, y, "home");
   const auto home = static_cast<uint16_t>(bs::number(e, BESTIARY_PARAM_HOME));
   put_name(hidden(BESTIARY_PARAM_HOME) ? INK_OFF : INK_ON, kHalfCol + kKeyCol + 1, y,
            hidden(BESTIARY_PARAM_HOME) ? kUnknown
            : home == bs::kNoValue      ? "-"
                                        : name_of(names ? names->areas : nullptr, home),
            kCellFill + 1);
   ++y;
   // the rival is a species index: shown as its entry when the bestiary has one
   put_ascii(INK_DIM, 0, y, "rival");
   const auto rival = static_cast<uint16_t>(bs::number(e, BESTIARY_PARAM_RIVAL));
   const uint16_t rival_entry = bs::entry_of(rival);
   if (hidden(BESTIARY_PARAM_RIVAL))
   {
      put_ascii(INK_OFF, kValueCol, y, kUnknown);
   }
   else if (rival == bs::kNoValue)
   {
      put_ascii(INK_OFF, kValueCol, y, "-");
   }
   else if (rival_entry != bs::kNoEntry)
   {
      put_name(INK_ON, kValueCol, y, name_of(names ? names->entries : nullptr, rival_entry - 1u), kNameCells);
   }
   else
   {
      put_uint(INK_ON, put_ascii(INK_OFF, kValueCol, y, "species "), y, rival);
   }
   ++y;
   put_ascii(INK_DIM, 0, y, "sizes");
   int x = kValueCol;
   if (hidden(BESTIARY_PARAM_SIZES))
   {
      put_ascii(INK_OFF, x, y, kUnknown);
   }
   for (uint16_t i = 0; !hidden(BESTIARY_PARAM_SIZES) && i < bs::list_count(e, BESTIARY_PARAM_SIZES); ++i)
   {
      x = put_uint(INK_ON, x, y, static_cast<uint32_t>(bs::list_item(e, BESTIARY_PARAM_SIZES, i))) + 1;
   }
   ++y;
   // D-52: the research row: the counters the events raise, the points their steps give and the level
   put_ascii(INK_DIM, 0, y, "met");
   put_uint(INK_ON, kCountCol, y, static_cast<uint32_t>(bs::number(e, BESTIARY_PARAM_MET)));
   put_ascii(INK_DIM, kDefeatCol, y, "def");
   put_uint(INK_ON, kDefeatValueCol, y, static_cast<uint32_t>(bs::number(e, BESTIARY_PARAM_DEFEATED)));
   put_ascii(INK_DIM, kResearchCol, y, "res");
   put_uint(INK_ON, kPointsCol, y, sandbox_bestiary::research_points(b));
   const int x_level = put_ascii(INK_DIM, kLevelCol, y, "L");
   put_uint(INK_TITLE, x_level, y, sandbox_bestiary::research_level(b));
}

/// The save status's word.
/// @param st  the status
/// @return its text
const char* status_text(save::Status st)
{
   switch (st)
   {
   case save::Status::Ok:
      return "ok";
   case save::Status::Empty:
      return "empty";
   case save::Status::Corrupt:
      return "corrupt";
   case save::Status::OtherVersion:
      return "other version";
   case save::Status::OtherShape:
      return "other shape";
   case save::Status::NoRoom:
      return "no room";
   default:
      return "medium error";
   }
}

/// Draws the whole page.
/// @param b  the browser
void draw(const sandbox_bestiary::Browser& b)
{
   clear_console();
   title(kApp.codes, 0, 0, nullptr);
   if (bs::data() == nullptr)
   {
      put_ascii(INK_OFF, 0, kListTop, "no bestiary");
      return;
   }
   const bs::Names* names = bs::data()->names;
   const uint16_t e = sandbox_bestiary::entry(b);
   int x = put_ascii(INK_DIM, 0, kDexRow, "dex ");
   x = put_name(INK_ON, x, kDexRow, name_of(names ? names->dexes : nullptr, b.dex), kNameCells);
   x = put_uint(INK_ON, x + 1, kDexRow, b.number);
   x = put_ascii(INK_DIM, x, kDexRow, "/");
   x = put_uint(INK_DIM, x, kDexRow, bs::dex_size(b.dex));
   x = put_ascii(INK_DIM, x + 1, kDexRow, "entry ");
   put_uint(INK_ON, x, kDexRow, e);
   // D-51: the entry's dex marks (s seen, c caught)
   put_ascii(capsule::dex::seen(e) ? INK_ON : INK_OFF, kMarkCol, kDexRow, capsule::dex::seen(e) ? "s" : "-");
   put_ascii(capsule::dex::caught(e) ? INK_ON : INK_OFF, kMarkCol + 1, kDexRow, capsule::dex::caught(e) ? "c" : "-");
   draw_list(b);
   draw_habitat(b);
   draw_held(b);
   draw_details(b);
   x = put_ascii(INK_DIM, 0, kStatusRow, "save ");
   x = put_ascii(INK_ON, x, kStatusRow, status_text(b.last));
   x = put_ascii(INK_DIM, x + 1, kStatusRow, "dropped ");
   x = put_uint(INK_ON, x, kStatusRow, b.notes.dropped_bestiary);
   draw_regions(b, x + 1);
   controls(kHint1.codes, kHint2.codes);
}

/// The controls' actions.
/// @param pad  the pad
/// @param b    the browser
void input(const Pad& pad, sandbox_bestiary::Browser& b)
{
   /// A key and what it does.
   struct Binding
   {
      Key key;         ///< The key.
      Action action;   ///< What it does.
   };
   constexpr Binding kBindings[] = {{hal::input::KEY_UP, Action::Up},       {hal::input::KEY_DOWN, Action::Down},
                                    {hal::input::KEY_L, Action::PrevDex},   {hal::input::KEY_R, Action::NextDex},
                                    {hal::input::KEY_A, Action::Sighting},  {hal::input::KEY_B, Action::Defeat},
                                    {hal::input::KEY_START, Action::Save},  {hal::input::KEY_SELECT, Action::Load},
                                    {hal::input::KEY_LEFT, Action::Seen},   {hal::input::KEY_RIGHT, Action::Caught}};
   for (const Binding& k : kBindings)
   {
      if (pad.repeat(k.key))
      {
         sandbox_bestiary::act(b, k.action);
      }
   }
}

} // namespace

/// The sandbox: the console page, redrawn on every change.
/// @return 0
int main()
{
   hal::system::init();
   init_console();
   sandbox_bestiary::Browser b;
   sandbox_bestiary::start(b);
   uint32_t shown = b.changes;
   draw(b);
   Pad pad;
   while (hal::system::update())
   {
      pad.update();
      input(pad, b);
      if (b.changes != shown)
      {
         shown = b.changes;
         draw(b);
      }
   }
   return 0;
}
