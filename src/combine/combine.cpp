/// @file
/// Combination (D-28 section 1, package B1): the expressions' inputs, the checks and result rules, the preview and
/// the Combination scope (see capsule/combine/combine.h). The `on combine` hook's Inherit op is the battle side's
/// (src/battle/combine_battle.cpp).
#include "capsule/combine/combine.h"

#include "capsule/battle/data.h"
#include "capsule/battle/effect.h"
#include "capsule/battle/effect_cuts.h"
#include "capsule/battle/field_context.h"
#include "capsule/battle/pipeline.h"
#include "capsule/battle/ruleset.h"
#include "capsule/combine/eggs.h"
#include "capsule/combine/nursery.h"
#include "capsule/core/saturate.h"
#include "capsule/growth/growth.h"

namespace capsule::combine
{

namespace
{

using monster::Role;

/// The highest value the odds and fee expressions pass their pipelines (ruleset_compiler COMBINE_VALUE_MAX).
constexpr int32_t kValueMax = (int32_t{1} << 24) - 1;
/// Index of the result in its party.
constexpr uint8_t kResult = 0;
/// A pick's passes: the members its where holds for, then its fallback over the whole group.
constexpr int kPickPasses = 2;
/// The fewest records and the lowest level the odds and fee pipelines are given (a method over items alone has none).
constexpr int32_t kPipelineLeast = 1;
/// The highest weight of a result (Option::weight).
constexpr int32_t kMaxWeight = UINT16_MAX;
/// The most an item slot takes, and the most of an item an ingredient counts.
constexpr int32_t kMaxQuantity = UINT16_MAX;

/// Which kinds of method an evaluation takes (B2).
enum class Mode : uint8_t
{
   Preview,   ///< Either kind (no draw).
   Combine,   ///< An immediate method over party and storage records.
   Nursery,   ///< The nursery method over the nursery's records.
};

/// What a result rule gave.
struct Picked
{
   bool matched;       ///< The rule matched.
   bool random;        ///< A random pick without a stream: group says which group.
   uint16_t species;   ///< The species (matched, not random).
   uint16_t group;     ///< The group of a random pick, or of one that gives every member.
   bool every;         ///< It gives every member of the group its where holds for.
};

/// A record's species.
/// @param rec  the record
/// @return its species index, or kNoSpecies
uint16_t species_of(const monster::Record& rec)
{
   const uint16_t sp = battle::find_species(AssetKey{monster::get(rec, Role::SpeciesKey)});
   return sp == battle::kNone16 ? kNoSpecies : sp;
}

/// A record's level.
/// @param rec  the record
/// @return its level
int32_t level_of(const monster::Record& rec)
{
   return static_cast<int32_t>(battle::record_value(rec, monster::id_of(Role::Level)));
}

/// A record's move in a slot.
/// @param rec   the record
/// @param slot  move slot
/// @return the move, or monster::kNoMove
uint16_t move_of(const monster::Record& rec, int slot)
{
   const uint32_t v = monster::get(rec, Role::Moves, slot);
   return v >= battle::kData.move_count ? monster::kNoMove : static_cast<uint16_t>(v);
}

/// A species' value of a table's key.
/// @param t        the table
/// @param species  species index
/// @return its field value or its first type
int32_t key_of(const TableData& t, uint16_t species)
{
   if (t.key == KeyKind::Type)
   {
      return battle::kData.species[species].types[0];
   }
   return rules::species_field_of(static_cast<int32_t>(species), t.field);
}

/// Fills the expressions' inputs.
/// @param in       written
/// @param inputs   the inputs
/// @param count    how many
/// @param ctx      the context values (kept: in.contexts points at them)
void fill(ValueInputs& in, const Ingredient* inputs, uint8_t count, const growth::Context& ctx)
{
   in = ValueInputs{};
   in.given = count;
   in.contexts = ctx.values;
   in.candidate = kNoSpecies;
   for (uint8_t k = 0; k < kMaxInputs; ++k)
   {
      in.species[k] = kNoSpecies;
      if (k >= count)
      {
         continue;
      }
      in.items[k] = inputs[k].item;
      in.recs[k] = inputs[k].record;
      if (in.recs[k] != nullptr)
      {
         in.species[k] = species_of(*in.recs[k]);
         ++in.count;
      }
   }
}

/// Whether an input meets its slot's requirement (a growth rule over its record, the script trigger).
/// @param rule  the requirement (kNoRequirement: none)
/// @param rec   the input
/// @param ctx   the context
/// @return true when it does
bool fits(uint16_t rule, const monster::Record& rec, const growth::Context& ctx)
{
   if (rule == kNoRequirement)
   {
      return true;
   }
   uint16_t stats[battle::kMaxStats] = {};
   battle::record_stats(rec, stats);
   const growth::WhenInputs w = {&rec, &ctx, stats, species_of(rec)};
   return rules::growth_when(rule, w);
}

/// Whether one matcher takes an input.
/// @param mt   the matcher
/// @param in   the inputs
/// @param k    which input
/// @param ctx  the context (a condition reads it)
/// @return true when it does
bool takes(const MatcherData& mt, const ValueInputs& in, int k, const growth::Context& ctx)
{
   if (mt.kind == MatcherKind::Any)
   {
      return true;
   }
   if (in.recs[k] == nullptr || mt.kind == MatcherKind::Item)
   {
      return mt.kind == MatcherKind::Item && in.items[k] == mt.value;   // an item fits by its id alone
   }
   const uint16_t species = in.species[k];
   switch (mt.kind)
   {
   case MatcherKind::Species:
      return species == mt.value;
   case MatcherKind::Type:
      return battle::kData.species[species].types[0] == mt.value;
   case MatcherKind::When:
      return fits(mt.value, *in.recs[k], ctx);
   default:
      return rules::species_field_of(static_cast<int32_t>(species), mt.field) == mt.value;
   }
}

/// Places inputs k onward on the recipe's free matchers (a multiset: any order; at most kMaxInputs deep).
/// @param fitting  per matcher: a bit per input it takes
/// @param n        the matchers (= the inputs)
/// @param k        the next input
/// @param used     bit per matcher taken
/// @return true when every input took one
bool place_inputs(const uint32_t* fitting, int n, int k, uint32_t used)
{
   if (k == n)
   {
      return true;
   }
   for (int j = 0; j < n; ++j)
   {
      if (((used >> j) & 1u) == 0 && ((fitting[j] >> k) & 1u) != 0 && place_inputs(fitting, n, k + 1, used | 1u << j))
      {
         return true;
      }
   }
   return false;
}

/// Whether the inputs fit a recipe: one matcher each, in any order.
/// @param r    the recipe rule
/// @param in   the inputs
/// @param ctx  the context
/// @return true when they do
bool recipe_matches(const RuleData& r, const ValueInputs& in, const growth::Context& ctx)
{
   if (r.count != in.given)
   {
      return false;
   }
   // Each matcher against each input once (a condition reads the whole record), then the arrangement
   uint32_t fitting[kMaxInputs] = {};
   for (int j = 0; j < r.count; ++j)
   {
      for (int k = 0; k < in.given; ++k)
      {
         fitting[j] |= takes(kCombine.matchers[r.first + j], in, k, ctx) ? 1u << k : 0u;
      }
      if (fitting[j] == 0)
      {
         return false;   // no input for this matcher
      }
   }
   return place_inputs(fitting, r.count, 0, 0);
}

/// A pick's order key of a species.
/// @param r        the rule
/// @param species  species index
/// @return the field it orders by, or the index
int32_t order_of(const RuleData& r, uint16_t species)
{
   return r.order == kNoField ? static_cast<int32_t>(species) : rules::species_field_of(species, r.order);
}

/// Whether a is before b in a pick's order (the order key, then the index).
/// @param r  the rule
/// @param a  species
/// @param b  species
/// @return true when a comes first
bool before(const RuleData& r, uint16_t a, uint16_t b)
{
   const int32_t ka = order_of(r, a);
   const int32_t kb = order_of(r, b);
   return ka != kb ? ka < kb : a < b;
}

/// A table rule's pick: the group's members (key value = the cell) for which where holds, the first / last by the
/// order or a random one; none: the fallback over the whole group.
/// @param r      the rule
/// @param t      its table
/// @param group  the cell's group
/// @param in     the inputs (the candidate is set while where runs)
/// @param rng    the stream, or nullptr (a preview: a random choice among several gives the group)
/// @return what it gave
Picked pick(const RuleData& r, const TableData& t, uint16_t group, ValueInputs& in, rng::Stream* rng)
{
   const Picked none{false, false, kNoSpecies, kNoGroup, false};
   const uint16_t n = battle::kData.species_count;
   // two passes at most: the members where holds for, then (none of them) the fallback over the whole group
   for (int pass = 0; pass < kPickPasses; ++pass)
   {
      const bool all = pass == 1;
      if (all && r.otherwise == PickElse::None)
      {
         return none;
      }
      const PickChoose choose = all ? (r.otherwise == PickElse::First ? PickChoose::First : PickChoose::Last)
                                    : r.choose;
      uint16_t best = kNoSpecies;
      uint16_t hits = 0;
      for (uint16_t sp = 0; sp < n; ++sp)
      {
         if (key_of(t, sp) != group)
         {
            continue;
         }
         in.candidate = sp;
         if (!all && r.expr != kNoExpr && rules::combine_value(r.expr, in) == 0)
         {
            continue;
         }
         ++hits;
         if (best == kNoSpecies || (choose == PickChoose::First && before(r, sp, best)) ||
             (choose == PickChoose::Last && before(r, best, sp)))
         {
            best = sp;
         }
      }
      in.candidate = kNoSpecies;
      if (hits == 0)
      {
         continue;
      }
      if (choose == PickChoose::Every)
      {
         return Picked{true, false, kNoSpecies, group, true};
      }
      if (choose != PickChoose::Random || hits == 1)
      {
         return Picked{true, false, best, kNoGroup, false};
      }
      if (rng == nullptr)
      {
         return Picked{true, true, kNoSpecies, group, false};
      }
      // the k-th member (index order) of the ones where holds for
      uint16_t k = static_cast<uint16_t>(rng::below(*rng, hits));
      for (uint16_t sp = 0; sp < n; ++sp)
      {
         if (key_of(t, sp) != group)
         {
            continue;
         }
         in.candidate = sp;
         const bool ok = r.expr == kNoExpr || rules::combine_value(r.expr, in) != 0;
         in.candidate = kNoSpecies;
         if (ok && k-- == 0)
         {
            return Picked{true, false, sp, kNoGroup, false};
         }
      }
   }
   return none;
}

/// What one result rule gives.
/// @param r    the rule
/// @param in   the inputs
/// @param ctx  the context
/// @param rng  the stream, or nullptr (a preview)
/// @return what it gave
Picked rule_result(const RuleData& r, ValueInputs& in, const growth::Context& ctx, rng::Stream* rng)
{
   const Picked none{false, false, kNoSpecies, kNoGroup, false};
   switch (r.kind)
   {
   case RuleKind::Recipe:
      if (!recipe_matches(r, in, ctx))
      {
         return none;
      }
      return Picked{true, false, r.result, kNoGroup, false};
   case RuleKind::Expression:
   {
      const int32_t v = rules::combine_value(r.expr, in);
      if (v < 1 || v > battle::kData.species_count)
      {
         return none;
      }
      return Picked{true, false, static_cast<uint16_t>(v - 1), kNoGroup, false};
   }
   default:
      break;
   }
   const TableData& t = kCombine.tables[r.first];
   if (in.species[t.first_input] == kNoSpecies || in.species[t.second_input] == kNoSpecies)
   {
      return none;
   }
   const int32_t a = key_of(t, in.species[t.first_input]);
   const int32_t b = key_of(t, in.species[t.second_input]);
   for (uint16_t c = 0; c < t.cell_count; ++c)
   {
      const CellData& cell = kCombine.cells[t.first_cell + c];
      if ((cell.a == a && cell.b == b) || (t.symmetric != 0 && cell.a == b && cell.b == a))
      {
         return pick(r, t, cell.value, in, rng);
      }
   }
   return none;
}

/// A pipeline context out of battle (no battlers; a preview's rolls fixed at 0).
/// @param rng  the stream, or nullptr
/// @return the context
battle::PipelineCtx pipeline_ctx(rng::Stream* rng)
{
   return battle::PipelineCtx{nullptr, rng, battle::kBench, battle::kBench, battle::kNone16,
                              rng == nullptr ? int16_t{0} : battle::kNoFixedRoll, 0, battle::kNone8, battle::kNone8,
                              battle::kNoDraw};
}

/// A method's value (the odds or fee expression) within what its pipeline takes.
/// @param expr  the expression
/// @param in    the inputs
/// @return the value
int32_t value_of(uint16_t expr, const ValueInputs& in)
{
   return clamp_to<int32_t>(rules::combine_value(expr, in), 0, kValueMax);
}

/// An aggregate as the pipelines take it (at least 1: a method over items alone has no levels).
/// @param in  the inputs
/// @param a   a level aggregate
/// @return its value
int32_t pipeline_level(const ValueInputs& in, Aggregate a)
{
   const int32_t v = aggregate(in, a);
   return v > kPipelineLeast ? v : kPipelineLeast;
}

/// The record count as the pipelines take it (at least 1).
/// @param in  the inputs
/// @return the count
int32_t pipeline_count(const ValueInputs& in)
{
   return in.count > kPipelineLeast ? int32_t{in.count} : kPipelineLeast;
}

/// The fee of a result.
/// @param method  method index
/// @param m       the method
/// @param in      the inputs (its result set here)
/// @param species the result's species
/// @param level   its level
/// @return the fee (0 without a fee expression)
int32_t fee_for(uint8_t method, const MethodData& m, ValueInputs& in, uint16_t species, uint8_t level)
{
   if (m.fee == kNoExpr || species == kNoSpecies)
   {
      return 0;
   }
   in.result_species = static_cast<uint16_t>(species + 1);
   in.result_level = level;
   battle::PipelineCtx c = pipeline_ctx(nullptr);
   const battle::CombineFeeInputs fi{method, pipeline_count(in), pipeline_level(in, Aggregate::LevelMin),
                                     pipeline_level(in, Aggregate::LevelMax),
                                     pipeline_level(in, Aggregate::LevelAvg), level, value_of(m.fee, in)};
   return rules::combine_fee(c, fi);
}

/// The highest fee over a random pick's candidates (C9: what a preview shows before the draw: the most it can cost).
/// @param method  method index
/// @param m       the method
/// @param r       the table rule whose pick is random
/// @param group   its group
/// @param in      the inputs (the candidate and the result change while it runs, and are cleared after)
/// @return the fee (0 without a fee expression)
int32_t highest_fee(uint8_t method, const MethodData& m, const RuleData& r, uint16_t group, ValueInputs& in)
{
   if (m.fee == kNoExpr || r.kind != RuleKind::Table)
   {
      return 0;
   }
   const TableData& t = kCombine.tables[r.first];
   const int32_t top = battle::kData.rules.level_max;
   int32_t best = 0;
   for (uint16_t sp = 0; sp < battle::kData.species_count; ++sp)
   {
      if (key_of(t, sp) != group)
      {
         continue;
      }
      // the candidates the pick's where holds for (the ones a draw can give)
      in.candidate = sp;
      const bool ok = r.expr == kNoExpr || rules::combine_value(r.expr, in) != 0;
      in.candidate = kNoSpecies;
      if (!ok)
      {
         continue;
      }
      in.result_species = static_cast<uint16_t>(sp + 1);
      const auto level = static_cast<uint8_t>(clamp_to<int32_t>(rules::combine_value(m.level, in), 1, top));
      const int32_t fee = fee_for(method, m, in, sp, level);
      best = fee > best ? fee : best;
   }
   in.result_species = 0;
   in.result_level = 0;
   return best;
}

/// A matched result's level and fee (a random pick's fee: the highest over its candidates).
struct Priced
{
   uint8_t level;   ///< The result's level.
   int32_t fee;     ///< Its fee.
};

/// Works out a matched result's level and fee.
/// @param method  method index
/// @param m       the method
/// @param r       the rule that matched
/// @param got     what it gave
/// @param in      the inputs (the result is set while it runs, and cleared after)
/// @return the level and the fee
Priced price(uint8_t method, const MethodData& m, const RuleData& r, const Picked& got, ValueInputs& in)
{
   const int32_t top = battle::kData.rules.level_max;
   Priced out{0, 0};
   // the level expression reads the result (0 while a random pick's species is not drawn)
   in.result_species = got.random ? uint16_t{0} : static_cast<uint16_t>(got.species + 1);
   out.level = static_cast<uint8_t>(clamp_to<int32_t>(rules::combine_value(m.level, in), 1, top));
   // C9: a random pick (a preview) shows the highest fee over its candidates
   out.fee = got.random ? highest_fee(method, m, r, got.group, in) : fee_for(method, m, in, got.species, out.level);
   in.result_species = 0;
   in.result_level = 0;
   return out;
}

/// How a result rule's chance stands.
enum class Chance : uint8_t
{
   Never,       ///< It is 0 or less: the rule is passed over.
   Always,      ///< No chance, or one that always comes true (no draw).
   Uncertain,   ///< Only a draw tells.
};

/// A result rule's chance for some inputs.
/// @param r           the rule
/// @param in          the inputs
/// @param[out] value  how many times in RuleData::out_of (Uncertain)
/// @return how it stands
Chance chance_of(const RuleData& r, const ValueInputs& in, uint32_t& value)
{
   value = 0;
   if (r.chance == kNoExpr)
   {
      return Chance::Always;
   }
   const int32_t v = rules::combine_value(r.chance, in);
   if (v <= 0)
   {
      return Chance::Never;
   }
   value = static_cast<uint32_t>(v);
   return value >= r.out_of ? Chance::Always : Chance::Uncertain;
}

/// How many of its item each item slot takes, and whether there are that many (slots taking one item share what there
/// is of it).
/// @param m                the method
/// @param inputs           the inputs
/// @param in               their values
/// @param[out] quantities  per input: how many its slot takes (0: a record)
/// @return the first input there is too little of, or kNone
uint8_t take_quantities(const MethodData& m, const Ingredient* inputs, const ValueInputs& in, uint16_t* quantities)
{
   for (uint8_t k = 0; k < in.given; ++k)
   {
      const SlotData& slot = kCombine.slots[m.first_slot + k];
      quantities[k] = 0;
      if (slot.kind != SlotKind::Item)
      {
         continue;
      }
      const int32_t want = slot.quantity == kNoExpr ? 1 : rules::combine_value(slot.quantity, in);
      quantities[k] = static_cast<uint16_t>(clamp_to<int32_t>(want, 1, kMaxQuantity));
      uint32_t needed = 0;
      for (uint8_t j = 0; j <= k; ++j)
      {
         needed += in.items[j] == in.items[k] ? quantities[j] : 0u;
      }
      if (needed > inputs[k].held)
      {
         return k;
      }
   }
   return kNone;
}

/// Adds a result to the ones offered. A species is offered once, by the first rule that gives it; a rule that is sure
/// takes the place of one with a chance.
/// @param options  the results (kMaxOptions)
/// @param count    how many there are (moved)
/// @param option   the result
void add_option(Option* options, uint8_t& count, const Option& option)
{
   for (uint8_t k = 0; k < count && option.species != kNoSpecies; ++k)
   {
      if (options[k].species == option.species)
      {
         options[k] = options[k].chance && !option.chance ? option : options[k];
         return;
      }
   }
   if (count < kMaxOptions)
   {
      options[count++] = option;
   }
}

/// What a rule gave as an option.
/// @param got     what it gave
/// @param rule    the rule's place among the method's
/// @param weight  its weight
/// @param p       its level and fee
/// @param chance  whether it may not come
/// @return the option
Option option_of(const Picked& got, uint8_t rule, uint16_t weight, const Priced& p, bool chance)
{
   return Option{got.random ? kNoSpecies : got.species, got.random ? got.group : kNoGroup, weight, rule, p.level,
                 chance, p.fee};
}

/// A result's weight.
/// @param r    the rule
/// @param got  what it gave (a random pick: the result reads 0)
/// @param p    its level and fee
/// @param in   the inputs (the result is set while it runs, and cleared after)
/// @return the weight (0: it is not offered)
uint16_t weight_of(const RuleData& r, const Picked& got, const Priced& p, ValueInputs& in)
{
   if (r.weight == kNoExpr)
   {
      return 1;
   }
   in.result_species = got.random ? uint16_t{0} : static_cast<uint16_t>(got.species + 1);
   in.result_level = got.random ? uint8_t{0} : p.level;
   const int32_t weight = rules::combine_value(r.weight, in);
   in.result_species = 0;
   in.result_level = 0;
   return static_cast<uint16_t>(clamp_to<int32_t>(weight, 0, kMaxWeight));
}

/// The next member a pick that gives every one gives.
/// @param r      the rule
/// @param group  its group
/// @param in     the inputs (the candidate is set while where runs)
/// @param last   the member before it, or kNoSpecies
/// @return the species, or kNoSpecies after the last one
uint16_t next_member(const RuleData& r, uint16_t group, ValueInputs& in, uint16_t last)
{
   const TableData& t = kCombine.tables[r.first];
   uint16_t next = kNoSpecies;
   for (uint16_t sp = 0; sp < battle::kData.species_count; ++sp)
   {
      if (key_of(t, sp) != group || (last != kNoSpecies && !before(r, last, sp)) ||
          (next != kNoSpecies && !before(r, sp, next)))
      {
         continue;
      }
      in.candidate = sp;
      next = r.expr == kNoExpr || rules::combine_value(r.expr, in) != 0 ? sp : next;
   }
   in.candidate = kNoSpecies;
   return next;
}

/// Offers what a matching rule gives.
/// @param method   method index
/// @param m        the method
/// @param rule     the rule's place among the method's
/// @param seen     what it gives without a draw
/// @param in       the inputs
/// @param ctx      the context
/// @param rng      the stream (a random pick with a weight draws from it), or nullptr (a preview)
/// @param chance   whether it may not come
/// @param options  the results (kMaxOptions)
/// @param count    how many there are (moved)
void offer(uint8_t method, const MethodData& m, uint8_t rule, const Picked& seen, ValueInputs& in,
           const growth::Context& ctx, rng::Stream* rng, bool chance, Option* options, uint8_t& count)
{
   const RuleData& r = kCombine.rules[m.first_rule + rule];
   if (!seen.every)
   {
      Priced p = price(method, m, r, seen, in);
      const uint16_t weight = weight_of(r, seen, p, in);
      if (weight == 0)
      {
         return;
      }
      Picked got = seen;
      if (seen.random && rng != nullptr)
      {
         got = rule_result(r, in, ctx, rng);
         p = price(method, m, r, got, in);
      }
      add_option(options, count, option_of(got, rule, weight, p, chance));
      return;
   }
   for (uint16_t sp = next_member(r, seen.group, in, kNoSpecies); sp != kNoSpecies;
        sp = next_member(r, seen.group, in, sp))
   {
      const Picked got{true, false, sp, kNoGroup, false};
      const Priced p = price(method, m, r, got, in);
      const uint16_t weight = weight_of(r, got, p, in);
      if (weight > 0)
      {
         add_option(options, count, option_of(got, rule, weight, p, chance));
      }
   }
}

/// Makes an option the result.
/// @param out     the preview
/// @param option  the option
void take_option(Preview& out, const Option& option)
{
   out.rule = option.rule;
   out.level = option.level;
   out.species = option.species;
   out.group = option.group;
   out.fee = option.fee;
}

/// The option with the highest weight.
/// @param options  the results
/// @param count    how many
/// @return the first of the highest that are sure, or kNone when none is
uint8_t heaviest(const Option* options, uint8_t count)
{
   uint8_t best = kNone;
   for (uint8_t k = 0; k < count; ++k)
   {
      if (!options[k].chance && (best == kNone || options[k].weight > options[best].weight))
      {
         best = k;
      }
   }
   return best;
}

/// A weighted draw among options.
/// @param options  the results (none with a weight of 0)
/// @param count    how many (at least 1)
/// @param rng      the stream (one draw when there are several)
/// @return its place
uint8_t draw_option(const Option* options, uint8_t count, rng::Stream& rng)
{
   if (count <= 1)
   {
      return 0;
   }
   uint32_t total = 0;
   for (uint8_t k = 0; k < count; ++k)
   {
      total += options[k].weight;
   }
   uint32_t at = rng::below(rng, total);
   uint8_t k = 0;
   while (at >= options[k].weight)
   {
      at -= options[k].weight;
      ++k;
   }
   return k;
}

/// Works out what a method that offers its results gives, as far as it is known.
/// @param m        the method
/// @param in       the inputs
/// @param options  the results (out.options of them)
/// @param rng      the stream (a weighted draw), or nullptr (a preview)
/// @param out      the preview (its odds and options set)
void settle(const MethodData& m, ValueInputs& in, const Option* options, rng::Stream* rng, Preview& out)
{
   if (out.options == 0)
   {
      out.status = Status::Refused;
      return;
   }
   out.status = Status::Ok;
   uint8_t known = out.options == 1 && !options[0].chance ? uint8_t{0} : kNone;
   if (m.result_chooser == ResultChooser::Best)
   {
      known = heaviest(options, out.options);
   }
   else if (m.result_chooser == ResultChooser::Random && rng != nullptr)
   {
      known = draw_option(options, out.options, *rng);
   }
   if (known != kNone)
   {
      take_option(out, options[known]);
   }
   else
   {
      const int32_t top = battle::kData.rules.level_max;
      out.level = static_cast<uint8_t>(clamp_to<int32_t>(rules::combine_value(m.level, in), 1, top));
   }
   // what may come instead: every option while none is known, else a heavier one that has a chance
   for (uint8_t k = 0; k < out.options; ++k)
   {
      const Option& o = options[k];
      const bool heavier = known != kNone && o.chance &&
                           (o.weight > options[known].weight || (o.weight == options[known].weight && k < known));
      if (known == kNone || heavier)
      {
         out.chance = out.chance || o.chance;
         out.fee = o.fee > out.fee ? o.fee : out.fee;
      }
   }
}

/// Runs a method's checks and result rules. A rule with a chance draws only once it matches, so a refusal the
/// preview already shows makes no draw.
/// @param method  method index
/// @param inputs  the inputs
/// @param count   how many
/// @param rng     the stream (random picks draw from it), or nullptr (a preview)
/// @param mode    which kinds it takes (B2)
/// @param[out] quantities  how many each item slot takes (kMaxInputs)
/// @param[out] options     the results it may give (kMaxOptions; Preview::options of them)
/// @return what it gives
Preview evaluate(uint8_t method, const Ingredient* inputs, uint8_t count, rng::Stream* rng, Mode mode,
                 uint16_t* quantities, Option* options)
{
   Preview out{Status::BadInput, kNone, kNone, 0, kNoSpecies, kNoGroup, 0, 0, false, 0};
   const MethodData* m = method_at(method);
   if (m == nullptr)
   {
      return out;
   }
   // B2: a nursery method runs in the nursery only, an immediate one outside it (a preview takes either)
   const bool nursery_kind = m->kind == MethodKind::Nursery;
   if ((mode == Mode::Combine && nursery_kind) || (mode == Mode::Nursery && !nursery_kind))
   {
      out.status = Status::NotImmediate;
      return out;
   }
   if (count < m->min_inputs || count > m->max_inputs || count > kMaxInputs)
   {
      out.status = Status::WrongCount;
      return out;
   }
   for (uint8_t k = 0; k < count; ++k)
   {
      const bool item = kCombine.slots[m->first_slot + k].kind == SlotKind::Item;
      const monster::Record* rec = inputs[k].record;
      if (item != (rec == nullptr) || (item ? inputs[k].item == 0 : species_of(*rec) == kNoSpecies))
      {
         return out;   // BadInput: nothing there, or an item for a record's slot (or a record for an item's)
      }
   }
   const growth::Context ctx = growth::make_context(growth::Trigger::Script);
   for (uint8_t k = 0; k < count; ++k)
   {
      const SlotData& slot = kCombine.slots[m->first_slot + k];
      const monster::Record* rec = inputs[k].record;
      // B2: an egg is unfit unless the method takes eggs
      const bool egg_refused = rec != nullptr && is_egg(*rec) && (m->flags & kAllowEggs) == 0;
      if (egg_refused || (rec != nullptr ? !fits(slot.requirement, *rec, ctx) : !slot_takes(slot, inputs[k].item)))
      {
         out.status = Status::Unfit;
         out.slot = k;
         return out;
      }
   }
   ValueInputs in{};
   fill(in, inputs, count, ctx);
   out.slot = take_quantities(*m, inputs, in, quantities);
   if (out.slot != kNone)
   {
      out.status = Status::NotEnough;
      return out;
   }
   out.odds = 1;
   if (m->odds != kNoExpr)
   {
      battle::PipelineCtx c = pipeline_ctx(nullptr);
      const battle::CombineOddsInputs oi{method, pipeline_count(in), pipeline_level(in, Aggregate::LevelMin),
                                         pipeline_level(in, Aggregate::LevelMax),
                                         pipeline_level(in, Aggregate::LevelAvg),
                                         aggregate(in, Aggregate::SameSpecies), value_of(m->odds, in)};
      out.odds = rules::combine_odds(c, oi);
   }
   if (out.odds <= 0)
   {
      out.status = Status::Incompatible;
      return out;
   }
   const bool offers = m->result_chooser != ResultChooser::First;   // every match, not only the first
   int32_t uncertain_fee = 0;   // a preview: the highest fee of the matching rules whose chance is not drawn yet
   for (uint8_t j = 0; j < m->rule_count; ++j)
   {
      const RuleData& r = kCombine.rules[m->first_rule + j];
      if (r.when != kNoExpr && rules::combine_value(r.when, in) == 0)
      {
         continue;
      }
      uint32_t value = 0;
      const Chance chance = chance_of(r, in, value);
      if (chance == Chance::Never)
      {
         continue;
      }
      if (offers)
      {
         const Picked seen = rule_result(r, in, ctx, nullptr);
         const bool open = chance == Chance::Uncertain && rng == nullptr;   // a preview: it may not come
         if (seen.matched && (chance == Chance::Always || open || rng::chance(*rng, value, r.out_of)))
         {
            offer(method, *m, j, seen, in, ctx, rng, open, options, out.options);
         }
         continue;
      }
      if (chance == Chance::Uncertain)
      {
         const Picked could = rule_result(r, in, ctx, nullptr);
         if (!could.matched)
         {
            continue;
         }
         if (rng == nullptr)
         {
            // a preview goes on to what comes without luck, and says that a chance may change it
            const Priced p = price(method, *m, r, could, in);
            uncertain_fee = p.fee > uncertain_fee ? p.fee : uncertain_fee;
            out.chance = true;
            add_option(options, out.options, option_of(could, j, 1, p, true));
            continue;
         }
         if (!rng::chance(*rng, value, r.out_of))
         {
            continue;
         }
      }
      const Picked got = rule_result(r, in, ctx, rng);
      if (!got.matched)
      {
         continue;
      }
      out.status = Status::Ok;
      const Option result = option_of(got, j, 1, price(method, *m, r, got, in), false);
      add_option(options, out.options, result);
      take_option(out, result);
      out.fee = out.fee > uncertain_fee ? out.fee : uncertain_fee;
      return out;
   }
   if (offers)
   {
      settle(*m, in, options, rng, out);
      return out;
   }
   if (out.chance)
   {
      // only rules with a chance match: the draw gives one of them, or a refusal
      const int32_t top = battle::kData.rules.level_max;
      out.status = Status::Ok;
      out.level = static_cast<uint8_t>(clamp_to<int32_t>(rules::combine_value(m->level, in), 1, top));
      out.fee = uncertain_fee;
      return out;
   }
   out.status = Status::Refused;
   return out;
}

/// Whether any input of a party knows a move.
/// @param inputs  the inputs
/// @param move    the move
/// @param every   true: every input must know it
/// @return true when they do
bool known(const monster::Party& inputs, uint16_t move, bool every)
{
   int found = 0;
   for (int k = 0; k < inputs.count; ++k)
   {
      bool has = false;
      for (int slot = 0; slot < battle::move_slots(); ++slot)
      {
         has = has || move_of(inputs.members[k], slot) == move;
      }
      found += has ? 1 : 0;
   }
   return every ? found == inputs.count && found > 0 : found > 0;
}

/// Whether a species has a type (any of its types).
/// @param species  species index (kNoSpecies: none)
/// @param type     the type's index
/// @return 1 or 0
int32_t species_has_type(uint16_t species, int32_t type)
{
   if (species >= battle::kData.species_count)
   {
      return 0;
   }
   for (const uint8_t t : battle::kData.species[species].types)
   {
      if (t != battle::kNone8 && t == type)
      {
         return 1;
      }
   }
   return 0;
}

/// Whether a slot holds an input with a known species.
/// @param in    the inputs
/// @param slot  input slot
/// @return true when it does
bool has_input(const ValueInputs& in, int slot)
{
   return slot >= 0 && slot < kMaxInputs && in.recs[slot] != nullptr && in.species[slot] != kNoSpecies;
}

/// Writes over the record in a used storage slot.
/// @param boxes  the boxes
/// @param slot   its slot
/// @param rec    the record
void rewrite(storage::Storage& boxes, uint16_t slot, const monster::Record& rec)
{
   storage::release(boxes, slot);   // put() takes a free slot only
   storage::put(boxes, slot, rec);
}

/// Records as ingredients.
/// @param inputs    the records
/// @param count     how many (at most kMaxInputs)
/// @param[out] out  the ingredients (kMaxInputs)
void as_ingredients(const monster::Record* const* inputs, uint8_t count, Ingredient* out)
{
   for (uint8_t k = 0; k < count; ++k)
   {
      out[k] = Ingredient{inputs[k], 0, 0};
   }
}

/// The fee of a known result for some ingredients (fee_of()).
/// @param method   method index
/// @param inputs   the inputs
/// @param count    how many (at most kMaxInputs)
/// @param species  the result's species
/// @param level    its level
/// @return the fee (0 without a fee expression)
int32_t known_fee(uint8_t method, const Ingredient* inputs, uint8_t count, uint16_t species, uint8_t level)
{
   const growth::Context ctx = growth::make_context(growth::Trigger::Script);
   ValueInputs in{};
   fill(in, inputs, count, ctx);
   return fee_for(method, *method_at(method), in, species, level);
}

/// What a record has of a list's entry.
/// @param list   the list
/// @param rec    the record
/// @param value  Values: the value; Places: the place
/// @return its amount (the highest one where the record lists a value twice; a list without amounts: 1; 0: none)
int32_t amount_in(const ListData& list, const monster::Record& rec, uint32_t value)
{
   if (list.entries == ListEntries::Places)
   {
      return static_cast<int32_t>(monster::get(rec, list.role, static_cast<int>(value)));
   }
   int32_t best = 0;
   for (int e = 0; e < monster::count(list.role); ++e)
   {
      if (monster::get(rec, list.role, e) == value)
      {
         const int32_t amount =
            list.amounts != monster::kNoRole ? static_cast<int32_t>(monster::get(rec, list.amounts, e)) : 1;
         best = amount > best ? amount : best;
      }
   }
   return best;
}

/// What a list's amount reads about one entry.
/// @param list    the list
/// @param inputs  the input records
/// @param result  the result before it inherits
/// @param value   Values: the value; Places: the place
/// @return the entry over the records the list reads
ListEntry entry_of(const ListData& list, const monster::Party& inputs, const monster::Record& result, uint32_t value)
{
   ListEntry out{static_cast<int32_t>(value), 0, 0, 0, amount_in(list, result, value)};
   for (uint8_t r = 0; r < inputs.count; ++r)
   {
      if (list.from != kAnyInput && list.from != r)
      {
         continue;
      }
      const int32_t amount = amount_in(list, inputs.members[r], value);
      out.best = amount > out.best ? amount : out.best;
      out.sum += amount;
      out.count += amount > 0 ? 1 : 0;
   }
   return out;
}

} // namespace

// -- what the generated expressions read --------------------------------------------------------------------

uint32_t input_role(const ValueInputs& in, int slot, monster::RoleId role, int element)
{
   if (slot < 0 || slot >= kMaxInputs || in.recs[slot] == nullptr)
   {
      return 0;
   }
   return battle::record_value(*in.recs[slot], role, element);
}

int32_t input_part(const ValueInputs& in, int slot, Part part)
{
   if (!has_input(in, slot))
   {
      return 0;
   }
   const uint16_t sp = in.species[slot];
   switch (part)
   {
   case Part::Species:
      return sp + 1;
   case Part::Base:
      return (sp < kCombine.species_count ? kCombine.base[sp] : sp) + 1;
   case Part::Type:
      return battle::kData.species[sp].types[0];
   default:
      return 0;
   }
}

int32_t input_field(const ValueInputs& in, int slot, int field)
{
   if (!has_input(in, slot))
   {
      return 0;
   }
   return rules::species_field_of(in.species[slot], field);
}

int32_t input_stat(const ValueInputs& in, int slot, int stat)
{
   if (!has_input(in, slot) || stat < 0 || stat >= battle::kMaxStats)
   {
      return 0;
   }
   uint16_t stats[battle::kMaxStats] = {};
   battle::record_stats(*in.recs[slot], stats);
   return stats[stat];
}

int32_t input_knows(const ValueInputs& in, int slot, int32_t move)
{
   if (!has_input(in, slot))
   {
      return 0;
   }
   return rules::member_knows(growth::WhenInputs{in.recs[slot], nullptr, nullptr, in.species[slot]}, move);
}

int32_t input_passive(const ValueInputs& in, int slot)
{
   if (!has_input(in, slot))
   {
      return 0;
   }
   return rules::member_passive(growth::WhenInputs{in.recs[slot], nullptr, nullptr, in.species[slot]});
}

int32_t input_item(const ValueInputs& in, int slot)
{
   return slot >= 0 && slot < kMaxInputs ? in.items[slot] : 0;
}

int32_t input_has_type(const ValueInputs& in, int slot, int type)
{
   return has_input(in, slot) ? species_has_type(in.species[slot], type) : 0;
}

int32_t candidate_has_type(const ValueInputs& in, int type)
{
   return species_has_type(in.candidate, type);
}

int32_t result_has_type(const ValueInputs& in, int type)
{
   return in.result_species > 0 ? species_has_type(static_cast<uint16_t>(in.result_species - 1), type) : 0;
}

int32_t aggregate(const ValueInputs& in, Aggregate a)
{
   int32_t sum = 0;
   int32_t lo = 0;
   int32_t hi = 0;
   bool same = in.count > 0;
   int first = kNone;   // the first record's slot (items do not count)
   for (int k = 0; k < kMaxInputs; ++k)
   {
      if (in.recs[k] == nullptr)
      {
         continue;
      }
      first = first == kNone ? k : first;
      const int32_t lv = level_of(*in.recs[k]);
      sum += lv;
      lo = k == first || lv < lo ? lv : lo;
      hi = lv > hi ? lv : hi;
      same = same && in.species[k] == in.species[first];
   }
   switch (a)
   {
   case Aggregate::LevelSum:
      return sum;
   case Aggregate::LevelAvg:
      return in.count > 0 ? sum / in.count : 0;
   case Aggregate::LevelMin:
      return lo;
   case Aggregate::LevelMax:
      return hi;
   default:
      return same ? 1 : 0;
   }
}

int32_t result_part(const ValueInputs& in, Part part, int field)
{
   ValueInputs view = in;
   view.candidate = in.result_species > 0 ? static_cast<uint16_t>(in.result_species - 1) : kNoSpecies;
   return candidate_part(view, part, field);
}

int32_t candidate_part(const ValueInputs& in, Part part, int field)
{
   const uint16_t sp = in.candidate;
   if (sp == kNoSpecies || sp >= battle::kData.species_count)
   {
      return 0;
   }
   switch (part)
   {
   case Part::Species:
      return sp + 1;
   case Part::Base:
      return (sp < kCombine.species_count ? kCombine.base[sp] : sp) + 1;
   case Part::Type:
      return battle::kData.species[sp].types[0];
   default:
      return rules::species_field_of(sp, field);
   }
}

// -- the methods ----------------------------------------------------------------------------------------------

uint8_t method_count()
{
   return kCombine.method_count;
}

const MethodData* method_at(uint8_t method)
{
   return method < kCombine.method_count ? &kCombine.methods[method] : nullptr;
}

const SlotData* slot_at(uint8_t method, uint8_t slot)
{
   const MethodData* m = method_at(method);
   return m != nullptr && slot < m->max_inputs ? &kCombine.slots[m->first_slot + slot] : nullptr;
}

bool slot_takes(const SlotData& slot, uint16_t item)
{
   if (slot.kind != SlotKind::Item || item == 0)
   {
      return false;
   }
   bool listed = slot.item_count == 0;   // any item
   for (uint16_t k = 0; k < slot.item_count && !listed; ++k)
   {
      listed = kCombine.items[slot.first_item + k] == item;
   }
   return listed;
}

Ingredient ingredient_of(const inventory::Bag* bag, uint16_t item)
{
   const uint32_t held = bag != nullptr ? inventory::count(*bag, item) : 0;
   return Ingredient{nullptr, item, static_cast<uint16_t>(held < kMaxQuantity ? held : kMaxQuantity)};
}

Preview preview(uint8_t method, const Ingredient* inputs, uint8_t count, uint16_t* quantities, Option* options)
{
   uint16_t own_quantities[kMaxInputs] = {};
   Option own_options[kMaxOptions] = {};
   return evaluate(method, inputs, count, nullptr, Mode::Preview, quantities != nullptr ? quantities : own_quantities,
                   options != nullptr ? options : own_options);
}

Preview preview(uint8_t method, const monster::Record* const* inputs, uint8_t count)
{
   Ingredient all[kMaxInputs] = {};
   as_ingredients(inputs, count < kMaxInputs ? count : static_cast<uint8_t>(kMaxInputs), all);
   return preview(method, all, count);
}

int32_t fee_of(uint8_t method, const monster::Record* const* inputs, uint8_t count, uint16_t species, uint8_t level)
{
   if (method_at(method) == nullptr || count > kMaxInputs)
   {
      return 0;
   }
   Ingredient all[kMaxInputs] = {};
   as_ingredients(inputs, count, all);
   return known_fee(method, all, count, species, level);
}

int32_t stay_value(uint16_t expr, const monster::Record& rec, const Stay& stay)
{
   const growth::Context ctx = growth::make_context(growth::Trigger::Script);
   const Ingredient held{&rec, 0, 0};
   ValueInputs in{};
   fill(in, &held, 1, ctx);
   in.stay = stay;
   return value_of(expr, in);
}

int32_t call_value(uint16_t expr, const monster::Record& callee, const monster::Record* caller, const Call& call)
{
   const growth::Context ctx = growth::make_context(growth::Trigger::Script);
   const Ingredient records[] = {{&callee, 0, 0}, {caller, 0, 0}};
   constexpr uint8_t kBoth = sizeof(records) / sizeof(records[0]);
   ValueInputs in{};
   fill(in, records, caller != nullptr ? kBoth : uint8_t{1}, ctx);   // the caller comes last: it may be missing
   in.call = call;
   return value_of(expr, in);
}

// -- Combination ----------------------------------------------------------------------------------------------

Combination::Combination(battle::State& s, monster::Party& party, storage::Storage* boxes, uint8_t method,
                         const InputRef* inputs, uint8_t count, rng::Stream& rng, inventory::Bag* bag)
   : m_state(s), m_party(party), m_boxes(boxes), m_rng(rng), m_result_party{}, m_bag(bag), m_inputs{}, m_refs{},
     m_quantities{}, m_candidates{}, m_amounts{}, m_order{},
     m_result{Status::BadInput, kNone, kNone, 0, kNoSpecies, kNoGroup, 0, 0, false, 0}, m_options{},
     m_placed{From::Party, 0, 0}, m_method(method), m_count(0), m_list(kMoveList), m_candidate_count(0),
     m_chosen_count(0), m_stage(Stage::Refused)
{
   const MethodData* m = method_at(method);
   bool from_nursery = false;
   if (m == nullptr || inputs == nullptr || count > kMaxInputs || !take_inputs(inputs, count, from_nursery))
   {
      return;
   }
   Ingredient given[kMaxInputs] = {};
   ingredients(given);
   m_result = evaluate(method, given, count, &m_rng, from_nursery ? Mode::Nursery : Mode::Combine, m_quantities,
                       m_options);
   if (m_result.status != Status::Ok)
   {
      refuse(m_result.status, m_result.slot);
      return;
   }
   if (m_result.species == kNoSpecies)
   {
      m_stage = Stage::Offered;   // the draws are made, so only the player's choice is open (choose_result())
      return;
   }
   build();
}

void Combination::ingredients(Ingredient* given) const
{
   uint8_t records = 0;
   for (uint8_t k = 0; k < m_count; ++k)
   {
      given[k] = m_refs[k].from == From::Bag ? ingredient_of(m_bag, m_refs[k].index)
                                             : Ingredient{&m_inputs.members[records++], 0, 0};
   }
}

const Option& Combination::result_at(uint8_t k) const
{
   const auto last = static_cast<uint8_t>(m_result.options > 0 ? m_result.options - 1 : 0);
   return m_options[k < last ? k : last];
}

uint8_t Combination::find_result(const Option& seen) const
{
   for (uint8_t k = 0; k < m_result.options; ++k)
   {
      const Option& o = m_options[k];
      if (seen.species != kNoSpecies ? o.species == seen.species : o.rule == seen.rule)
      {
         return k;
      }
   }
   return kNone;
}

bool Combination::choose_result(uint8_t k)
{
   if (m_stage != Stage::Offered || k >= m_result.options)
   {
      return false;
   }
   take_option(m_result, m_options[k]);
   m_stage = Stage::Refused;   // until it is built
   build();
   return true;
}

void Combination::choose_result_random()
{
   if (m_stage == Stage::Offered)
   {
      choose_result(draw_option(m_options, m_result.options, m_rng));
   }
}

void Combination::build()
{
   Ingredient given[kMaxInputs] = {};
   ingredients(given);
   // the result record at its level, then the game's `on combine` logic over it and the inputs
   monster::Record& result = m_result_party.members[kResult];
   if (!battle::make_monster(result, m_result.species, m_result.level, m_rng))
   {
      m_result.status = Status::BadInput;
      return;
   }
   m_result_party.count = 1;
   // the fee is the inputs' as they were given: the logic may change their copies
   const int32_t fee = known_fee(m_method, given, m_count, m_result.species, m_result.level);
   const Status logic = run_logic();
   if (logic != Status::Ok)
   {
      refuse(logic);
      return;
   }
   battle::fill_resources(result);   // its stats may follow what it inherited
   m_result.fee = fee;
   pick_lists(kMoveList, false);
}

void Combination::pick_lists(uint8_t first, bool random)
{
   const MethodData& m = *method_at(m_method);
   for (uint8_t k = first; k <= m.list_count; ++k)
   {
      m_list = k;
      m_candidate_count = 0;
      m_chosen_count = 0;
      if (!(k == kMoveList ? pick_moves(random) : pick_list(random)))
      {
         m_stage = Stage::Choosing;   // the player picks (choose() / done_choosing() / choose_random())
         return;
      }
   }
   m_stage = Stage::Ready;
}

bool Combination::pick_moves(bool random)
{
   const MethodData& m = *method_at(m_method);
   // the sources' candidates, then the chooser
   gather_moves();
   if (m.source_count == 0)
   {
      return true;   // the result keeps its own moves
   }
   if (m_candidate_count <= move_limit() || m.chooser == Chooser::Ordered)
   {
      // C9: pushed moves are all learned in order (the last ones stay), else the first ones up to the limit
      const bool every = (m.flags & kPushMoves) != 0;
      for (uint8_t k = 0; k < m_candidate_count && (every || m_chosen_count < move_limit()); ++k)
      {
         m_order[m_chosen_count++] = k;
      }
   }
   else if (m.chooser == Chooser::Random || random)
   {
      draw_candidates();
   }
   else
   {
      return false;
   }
   apply_moves();
   return true;
}

bool Combination::pick_list(bool random)
{
   const ListData& l = *list();
   gather_list(l);
   if (m_candidate_count <= choice_limit() || l.chooser == Chooser::Ordered)
   {
      for (uint8_t k = 0; k < m_candidate_count && m_chosen_count < choice_limit(); ++k)
      {
         m_order[m_chosen_count++] = k;
      }
   }
   else if (l.chooser == Chooser::Random || random)
   {
      draw_candidates();
   }
   else
   {
      return false;
   }
   apply_list(l);
   return true;
}

bool Combination::take_inputs(const InputRef* inputs, uint8_t count, bool& nursery)
{
   // one record given twice is refused (an item may fill several slots); B2: nursery records only for a nursery's
   // method, which takes nothing else
   nursery = count > 0 && inputs[0].from == From::Nursery;
   for (uint8_t k = 0; k < count; ++k)
   {
      const InputRef& ref = inputs[k];
      if (nursery != (ref.from == From::Nursery))
      {
         return false;
      }
      m_refs[k] = ref;
      if (ref.from == From::Bag)
      {
         continue;
      }
      for (uint8_t j = 0; j < k; ++j)
      {
         if (inputs[j].from == ref.from && inputs[j].index == ref.index)
         {
            return false;
         }
      }
      if (m_inputs.count >= monster::kMaxPartySize)
      {
         return false;
      }
      monster::Record& copy = m_inputs.members[m_inputs.count];
      const monster::Record* held = nullptr;
      if (ref.from == From::Storage)
      {
         if (m_boxes == nullptr || !storage::read(*m_boxes, ref.index, copy))
         {
            return false;
         }
      }
      else
      {
         held = ref.from == From::Party ? (ref.index < m_party.count ? &m_party.members[ref.index] : nullptr)
              : nursery::record(nursery::ref_slot(ref.index), nursery::ref_nursery(ref.index));
         if (held == nullptr)
         {
            return false;
         }
         copy = *held;
      }
      ++m_inputs.count;
   }
   m_count = count;
   return true;
}

Status Combination::run_logic()
{
   if (!battle::field_open(m_state, m_result_party, kResult) || !battle::field_add_party(m_state, m_inputs))
   {
      // C9: the `on combine` logic must run: a context that cannot open refuses (it is never skipped)
      battle::field_detach(m_state);
      return Status::BadInput;
   }
   uint16_t items[kMaxInputs] = {};
   for (uint8_t k = 0; k < m_count; ++k)
   {
      items[k] = m_refs[k].from == From::Bag ? m_refs[k].index : uint16_t{0};
   }
   const auto records = static_cast<uint8_t>(m_inputs.count);
   const battle::CombineScope scope(records, items, m_count);
   m_state.rng = m_rng;
   const battle::effect::Bank& bank = battle::kData.effects;
   bool refused = false;
   for (uint16_t k = 0; k < bank.owner_count && !refused; ++k)
   {
      const battle::effect::Owner& o = bank.owners[k];
      // D-53: a build that leaves the hook out runs no combine handler (capsule/battle/effect_cuts.h)
      if (!battle::effect::hook_kept(battle::effect::Hook::Combine) || o.kind != battle::effect::OwnerKind::Global ||
          !battle::effect::has_hook(o, battle::effect::Hook::Combine))
      {
         continue;
      }
      const battle::effect::Status st = battle::field_hook(m_state, k, battle::effect::Hook::Combine, m_method,
                                                           battle::kBench, records);
      refused = st == battle::effect::Status::Failed || st == battle::effect::Status::Blocked;
   }
   m_rng = m_state.rng;
   // the hook wrote the records (role writes, inherit); the battlers' own changes are not kept
   battle::field_detach(m_state);
   return refused ? Status::Refused : Status::Ok;
}

void Combination::refuse(Status status, uint8_t slot)
{
   m_result.status = status;
   m_result.slot = slot;
   m_stage = Stage::Refused;
   Moment moment = Moment::Refused;
   switch (status)
   {
   case Status::Unfit:
      moment = Moment::Unfit;
      break;
   case Status::NotEnough:
      moment = Moment::NotEnough;
      break;
   case Status::Incompatible:
      moment = Moment::Incompatible;
      break;
   case Status::Refused:
      break;
   default:
      return;   // a bad call has no message of the method's
   }
   // the message names the input it is about, else the first record
   const monster::Record* about = slot != kNone ? input(slot) : nullptr;
   const uint16_t item = slot != kNone && about == nullptr ? m_refs[slot].index : uint16_t{0};
   say(moment, about != nullptr ? about : first_record(), item);
}

void Combination::say(Moment moment, const monster::Record* about, uint16_t item)
{
   const MethodData* m = method_at(m_method);
   const uint8_t msg = m != nullptr ? m->messages[static_cast<int>(moment)] : kNoMessage;
   if (msg == kNoMessage)
   {
      return;
   }
   for (uint8_t k = 0; k < m_count && item == 0; ++k)
   {
      item = m_refs[k].from == From::Bag ? m_refs[k].index : uint16_t{0};
   }
   battle::field_say(m_state, msg, about, item);
}

const monster::Record* Combination::input(uint8_t slot) const
{
   const SlotData* data = slot < m_count ? slot_at(m_method, slot) : nullptr;
   return data != nullptr && data->record < m_inputs.count ? &m_inputs.members[data->record] : nullptr;
}

const monster::Record* Combination::first_record() const
{
   return m_inputs.count > 0 ? &m_inputs.members[0] : nullptr;
}

Afterwards Combination::afterwards(uint8_t slot) const
{
   const SlotData* data = slot_at(m_method, slot);
   return data != nullptr ? data->afterwards : Afterwards::Kept;
}

uint16_t Combination::candidate(uint8_t k) const
{
   return k < m_candidate_count ? m_candidates[k] : monster::kNoMove;
}

bool Combination::chosen(uint8_t k) const
{
   for (uint8_t j = 0; j < m_chosen_count; ++j)
   {
      if (m_order[j] == k)
      {
         return true;
      }
   }
   return false;
}

uint8_t Combination::move_limit() const
{
   const MethodData* m = method_at(m_method);
   const int slots = battle::move_slots();
   return static_cast<uint8_t>(m != nullptr && m->move_limit < slots ? m->move_limit : slots);
}

const ListData* Combination::list() const
{
   return m_list == kMoveList ? nullptr
                              : &kCombine.lists[method_at(m_method)->first_list + m_list - kFirstList];
}

uint16_t Combination::candidate_amount(uint8_t k) const
{
   return m_list != kMoveList && k < m_candidate_count ? m_amounts[k] : uint16_t{0};
}

uint8_t Combination::choice_limit() const
{
   const ListData* l = list();
   if (l == nullptr)
   {
      return move_limit();
   }
   const int count = monster::count(l->role);
   return static_cast<uint8_t>(l->limit < count ? l->limit : count);
}

bool Combination::choose(uint8_t k)
{
   if (m_stage != Stage::Choosing || k >= m_candidate_count || chosen(k))
   {
      return false;
   }
   m_order[m_chosen_count++] = k;
   if (m_chosen_count >= choice_limit() || m_chosen_count >= m_candidate_count)
   {
      done_choosing();
   }
   return true;
}

void Combination::done_choosing()
{
   if (m_stage == Stage::Choosing)
   {
      apply_choice();
      pick_lists(static_cast<uint8_t>(m_list + 1), false);
   }
}

void Combination::apply_choice()
{
   const ListData* l = list();
   if (l == nullptr)
   {
      apply_moves();
   }
   else
   {
      apply_list(*l);
   }
}

void Combination::choose_random()
{
   if (m_stage != Stage::Choosing)
   {
      return;
   }
   draw_candidates();
   apply_choice();
   pick_lists(static_cast<uint8_t>(m_list + 1), true);
}

void Combination::draw_candidates()
{
   // the candidates not chosen yet, shuffled in place (a partial Fisher-Yates), until the limit
   uint8_t rest[kMaxCandidates] = {};
   uint8_t n = 0;
   for (uint8_t k = 0; k < m_candidate_count; ++k)
   {
      if (!chosen(k))
      {
         rest[n++] = k;
      }
   }
   for (uint8_t j = 0; j < n && m_chosen_count < choice_limit(); ++j)
   {
      const auto pickk = static_cast<uint8_t>(j + rng::below(m_rng, static_cast<uint32_t>(n - j)));
      const uint8_t taken = rest[pickk];
      rest[pickk] = rest[j];
      rest[j] = taken;
      m_order[m_chosen_count++] = taken;
   }
}

void Combination::gather_list(const ListData& list)
{
   const growth::Context ctx = growth::make_context(growth::Trigger::Script);
   Ingredient given[kMaxInputs] = {};
   ingredients(given);
   ValueInputs in{};
   fill(in, given, m_count, ctx);
   in.result_species = static_cast<uint16_t>(m_result.species + 1);
   in.result_level = m_result.level;

   const bool places = list.entries == ListEntries::Places;
   const int elements = monster::count(list.role);
   const auto top = static_cast<int32_t>(list.amounts != monster::kNoRole ? monster::max_value(list.amounts)
                                         : places                         ? monster::max_value(list.role)
                                                                          : 1);
   // the least amount that is offered: a place may inherit a 0, a listed value with none is not inherited
   const int32_t least = places ? 0 : 1;
   for (uint8_t r = 0; r < m_inputs.count; ++r)
   {
      if (list.from != kAnyInput && list.from != r)
      {
         continue;
      }
      for (int e = 0; e < elements && m_candidate_count < kMaxCandidates; ++e)
      {
         const uint32_t value = places ? static_cast<uint32_t>(e) : monster::get(m_inputs.members[r], list.role, e);
         bool skip = !places && value == 0;   // an empty element
         for (uint8_t k = 0; k < m_candidate_count; ++k)
         {
            skip = skip || m_candidates[k] == value;
         }
         if (skip)
         {
            continue;
         }
         in.entry = entry_of(list, m_inputs, m_result_party.members[kResult], value);
         const int32_t amount = list.amount != kNoExpr ? rules::combine_value(list.amount, in) : in.entry.best;
         if (amount >= least)
         {
            m_amounts[m_candidate_count] = static_cast<uint16_t>(amount < top ? amount : top);
            m_candidates[m_candidate_count++] = static_cast<uint16_t>(value);
         }
      }
   }
}

void Combination::apply_list(const ListData& list)
{
   monster::Record& result = m_result_party.members[kResult];
   const int elements = monster::count(list.role);
   const bool fill_own = (list.flags & kListFill) != 0;
   if (list.entries == ListEntries::Places)
   {
      for (int e = 0; e < elements && !fill_own; ++e)
      {
         monster::set(result, list.role, e, 0);
      }
      for (uint8_t k = 0; k < m_chosen_count; ++k)
      {
         monster::set(result, list.role, m_candidates[m_order[k]], m_amounts[m_order[k]]);
      }
   }
   else
   {
      // the chosen values first, then the result's own ones that fit and are not among them
      uint32_t values[kMaxListElements] = {};
      uint32_t amounts[kMaxListElements] = {};
      int n = 0;
      for (uint8_t k = 0; k < m_chosen_count && n < elements; ++k)
      {
         values[n] = m_candidates[m_order[k]];
         amounts[n++] = m_amounts[m_order[k]];
      }
      for (int e = 0; e < elements && n < elements && fill_own; ++e)
      {
         const uint32_t own = monster::get(result, list.role, e);
         bool skip = own == 0;
         for (int k = 0; k < n; ++k)
         {
            skip = skip || values[k] == own;
         }
         if (!skip)
         {
            values[n] = own;
            amounts[n++] = monster::get(result, list.amounts, e);
         }
      }
      for (int e = 0; e < elements; ++e)
      {
         monster::set(result, list.role, e, values[e]);
         monster::set(result, list.amounts, e, amounts[e]);   // nothing without such a role
      }
   }
   battle::fill_resources(result);   // its stats may follow the list
}

void Combination::gather_moves()
{
   const MethodData& m = *method_at(m_method);
   const uint16_t sp = m_result.species;
   m_candidate_count = 0;
   for (uint8_t s = 0; s < m.source_count && s < kMaxMoveSources; ++s)
   {
      const MoveSourceData& src = m.sources[s];
      if ((src.flags & kSourceOn) == 0)
      {
         continue;
      }
      uint8_t taken = 0;
      // adds one move unless it is there already, the source's limit or the list is full
      auto add = [this, &src, &taken](uint16_t move)
      {
         if (move == monster::kNoMove || m_candidate_count >= kMaxCandidates || (src.limit != 0 && taken >= src.limit))
         {
            return;
         }
         for (uint8_t k = 0; k < m_candidate_count; ++k)
         {
            if (m_candidates[k] == move)
            {
               return;
            }
         }
         m_candidates[m_candidate_count++] = move;
         ++taken;
      };
      if (src.from != kAnyInput)
      {
         gather_from(src, sp, add);   // C9: one input's moves, in its slot order
         continue;
      }
      switch (src.kind)
      {
      case MoveSource::Known:
         for (int k = 0; k < m_inputs.count; ++k)
         {
            for (int slot = 0; slot < battle::move_slots(); ++slot)
            {
               add(move_of(m_inputs.members[k], slot));
            }
         }
         break;
      case MoveSource::CombineMoves:
         for (uint16_t j = kCombine.move_first[sp]; sp < kCombine.species_count && j < kCombine.move_first[sp + 1];
              ++j)
         {
            const uint16_t mv = kCombine.moves[j];
            if ((src.flags & kSourceAll) != 0 || known(m_inputs, mv, false))
            {
               add(mv);
            }
         }
         break;
      case MoveSource::SharedLevelUp:
      {
         const battle::SpeciesData& d = battle::kData.species[sp];
         for (int j = 0; j < d.learn_count; ++j)
         {
            if (known(m_inputs, d.learnset[j].move, true))
            {
               add(d.learnset[j].move);
            }
         }
         break;
      }
      default:
         // the result's teachable moves (sorted, BattleData::teach_moves) an input knows
         if (battle::kData.teach_first != nullptr)
         {
            for (uint16_t j = battle::kData.teach_first[sp]; j < battle::kData.teach_first[sp + 1]; ++j)
            {
               if (known(m_inputs, battle::kData.teach_moves[j], false))
               {
                  add(battle::kData.teach_moves[j]);
               }
            }
         }
         break;
      }
   }
}

template <typename Add>
void Combination::gather_from(const MoveSourceData& src, uint16_t sp, Add& add) const
{
   if (src.from >= m_inputs.count)
   {
      return;
   }
   const monster::Record& input = m_inputs.members[src.from];
   for (int slot = 0; slot < battle::move_slots(); ++slot)
   {
      const uint16_t mv = move_of(input, slot);
      if (mv == monster::kNoMove)
      {
         continue;
      }
      // the input's move counts when the source's list has it (Known: every move of the input)
      bool listed = src.kind == MoveSource::Known;
      if (src.kind == MoveSource::CombineMoves && sp < kCombine.species_count)
      {
         for (uint16_t j = kCombine.move_first[sp]; j < kCombine.move_first[sp + 1] && !listed; ++j)
         {
            listed = kCombine.moves[j] == mv;
         }
      }
      else if (src.kind == MoveSource::SharedLevelUp)
      {
         const battle::SpeciesData& d = battle::kData.species[sp];
         for (int j = 0; j < d.learn_count && !listed; ++j)
         {
            listed = d.learnset[j].move == mv;
         }
      }
      else if (src.kind == MoveSource::TeachableKnown && battle::kData.teach_first != nullptr)
      {
         for (uint16_t j = battle::kData.teach_first[sp]; j < battle::kData.teach_first[sp + 1] && !listed; ++j)
         {
            listed = battle::kData.teach_moves[j] == mv;
         }
      }
      if (listed)
      {
         add(mv);
      }
   }
}

void Combination::apply_moves()
{
   const MethodData& m = *method_at(m_method);
   monster::Record& result = m_result_party.members[kResult];
   const int slots = battle::move_slots();
   uint16_t moves[monster::kMaxMoveSlots] = {};
   int n = 0;
   if ((m.flags & kPushMoves) != 0)
   {
      push_moves(moves, n);
   }
   for (uint8_t k = 0; k < m_chosen_count && n < slots && (m.flags & kPushMoves) == 0; ++k)
   {
      moves[n++] = m_candidates[m_order[k]];
   }
   // the result's own moves fill the slots left (those it does not have already)
   for (int slot = 0; slot < slots && n < slots && (m.flags & kFillMoves) != 0; ++slot)
   {
      const uint16_t own = move_of(result, slot);
      bool dup = own == monster::kNoMove;
      for (int k = 0; k < n; ++k)
      {
         dup = dup || moves[k] == own;
      }
      if (!dup)
      {
         moves[n++] = own;
      }
   }
   for (int slot = 0; slot < slots; ++slot)
   {
      monster::set(result, Role::Moves, slot, slot < n ? moves[slot] : monster::kNoMove);
   }
   battle::fill_resources(result);   // the new moves' pools full
}

void Combination::push_moves(uint16_t* moves, int& n) const
{
   const monster::Record& result = m_result_party.members[kResult];
   const int slots = battle::move_slots();
   for (int slot = 0; slot < slots; ++slot)
   {
      const uint16_t own = move_of(result, slot);
      if (own != monster::kNoMove)
      {
         moves[n++] = own;
      }
   }
   for (uint8_t k = 0; k < m_chosen_count; ++k)
   {
      const uint16_t mv = m_candidates[m_order[k]];
      bool dup = false;
      for (int j = 0; j < n; ++j)
      {
         dup = dup || moves[j] == mv;
      }
      if (dup || slots == 0)
      {
         continue;   // a move it knows already is not learned again
      }
      if (n >= slots)
      {
         // full: the first move goes, the others move up, the new one takes the last slot
         for (int j = 0; j + 1 < slots; ++j)
         {
            moves[j] = moves[j + 1];
         }
         n = slots - 1;
      }
      moves[n++] = mv;
   }
}

uint8_t Combination::missing_item() const
{
   for (uint8_t k = 0; k < m_count; ++k)
   {
      uint32_t needed = 0;
      for (uint8_t j = 0; j <= k && m_refs[k].from == From::Bag; ++j)
      {
         needed += m_refs[j].from == From::Bag && m_refs[j].index == m_refs[k].index ? m_quantities[j] : 0u;
      }
      if (needed > 0 && (m_bag == nullptr || inventory::count(*m_bag, m_refs[k].index) < needed))
      {
         return k;
      }
   }
   return kNone;
}

bool Combination::pass_held_items(monster::Record& result)
{
   const HeldItems where = method_at(m_method)->held_items;
   if (where == HeldItems::Lost || !monster::has(Role::HeldItem))
   {
      return true;
   }
   uint16_t bagged[kMaxInputs] = {};
   uint8_t count = 0;
   uint32_t kept = where == HeldItems::Result ? monster::get(result, Role::HeldItem) : 0;
   bool result_free = where == HeldItems::Result && kept == 0;
   for (uint8_t k = 0; k < m_count; ++k)
   {
      const monster::Record* rec = input(k);
      const uint32_t item = rec != nullptr && afterwards(k) == Afterwards::Consumed ?
                               monster::get(*rec, Role::HeldItem) : 0;
      if (item == 0)
      {
         continue;
      }
      if (result_free)
      {
         kept = item;
         result_free = false;
         continue;
      }
      if (m_bag == nullptr || !inventory::add(*m_bag, static_cast<uint16_t>(item), 1))
      {
         // no room: the ones added already leave again
         while (count > 0)
         {
            inventory::remove(*m_bag, bagged[--count], 1);
         }
         return false;
      }
      bagged[count++] = static_cast<uint16_t>(item);
   }
   if (where == HeldItems::Result)
   {
      monster::set(result, Role::HeldItem, kept);
   }
   return true;
}

void Combination::settle_inputs(uint8_t at, InputRef& placed)
{
   uint32_t leaving = 0;   // a bit per party slot whose member leaves
   for (uint8_t k = 0; k < m_count; ++k)
   {
      const InputRef& ref = m_refs[k];
      const Afterwards after = afterwards(k);
      if (after == Afterwards::Changed && input(k) != nullptr)
      {
         if (ref.from == From::Party)
         {
            m_party.members[ref.index] = *input(k);
         }
         else if (ref.from == From::Storage)
         {
            rewrite(*m_boxes, ref.index, *input(k));
         }
      }
      if (after != Afterwards::Consumed)
      {
         continue;
      }
      if (ref.from == From::Bag)
      {
         inventory::remove(*m_bag, ref.index, m_quantities[k]);
      }
      else if (ref.from == From::Storage)
      {
         if (placed.from != From::Storage || placed.index != ref.index)
         {
            storage::release(*m_boxes, ref.index);   // (else the result took its slot)
         }
      }
      else if (ref.from == From::Party && ref.index != at)
      {
         leaving |= 1u << ref.index;
      }
   }
   // party slots from the highest down, so the lower ones keep their place
   for (int idx = m_party.count - 1; idx >= 0; --idx)
   {
      if (((leaving >> idx) & 1u) == 0)
      {
         continue;
      }
      for (int j = idx; j + 1 < m_party.count; ++j)
      {
         m_party.members[j] = m_party.members[j + 1];
      }
      --m_party.count;
      if (placed.from == From::Party && placed.index > idx)
      {
         --placed.index;   // the result moved down with the members after it
      }
   }
}

Status Combination::place()
{
   if (m_stage != Stage::Ready)
   {
      return Status::Refused;
   }
   const MethodData& m = *method_at(m_method);
   monster::Record& result = m_result_party.members[kResult];
   if (m.delivery == Delivery::Egg && !is_egg(result))
   {
      make_egg(result, m.cycle_steps);   // B2: it arrives as an egg
   }
   const uint8_t missing = missing_item();
   if (missing != kNone)
   {
      say(Moment::NotEnough, first_record(), m_refs[missing].index);   // the bag changed since the check
      return Status::NotEnough;
   }
   // where it goes: a consumed party input's slot (replaced at once: placed before anything leaves), else the
   // party's end, else the boxes
   uint8_t at = kNone;
   for (uint8_t k = 0; k < m_count && at == kNone; ++k)
   {
      at = m_refs[k].from == From::Party && afterwards(k) == Afterwards::Consumed ?
              static_cast<uint8_t>(m_refs[k].index) : kNone;
   }
   const int room = monster::kLayout.party_size < monster::kMaxPartySize ? monster::kLayout.party_size
                                                                        : monster::kMaxPartySize;
   const bool in_party = at != kNone || m_party.count < room;
   InputRef placed{From::Party, 0, at != kNone ? uint16_t{at} : static_cast<uint16_t>(m_party.count)};
   bool reused = false;   // full boxes: a consumed input out of them gives its slot
   if (!in_party)
   {
      placed = InputRef{From::Storage, 0, m_boxes != nullptr ? storage::deposit(*m_boxes, result) : storage::kNoSlot};
      for (uint8_t k = 0; k < m_count && placed.index == storage::kNoSlot; ++k)
      {
         reused = m_refs[k].from == From::Storage && afterwards(k) == Afterwards::Consumed;
         placed.index = reused ? m_refs[k].index : placed.index;
      }
   }
   // nothing changes unless the result and the held items both have a place
   if (placed.index == storage::kNoSlot || !pass_held_items(result))
   {
      if (!in_party && placed.index != storage::kNoSlot && !reused)
      {
         storage::release(*m_boxes, placed.index);
      }
      say(Moment::NoRoom, &result);
      return Status::NoRoom;
   }
   // written now: its held item may have come just before
   if (in_party)
   {
      m_party.members[placed.index] = result;
      m_party.count += at == kNone ? 1 : 0;
   }
   else
   {
      rewrite(*m_boxes, placed.index, result);
   }
   settle_inputs(at, placed);
   m_placed = placed;
   m_stage = Stage::Placed;
   say(Moment::Combined, &result);
   return Status::Ok;
}

} // namespace capsule::combine

namespace capsule::rules
{

int32_t member_part(const growth::WhenInputs& in, combine::Part part)
{
   combine::ValueInputs one{};
   one.recs[0] = in.rec;
   one.species[0] = in.species;
   one.count = 1;
   one.given = 1;
   return combine::input_part(one, 0, part);
}

int32_t member_has_type(const growth::WhenInputs& in, int32_t type)
{
   return combine::species_has_type(in.species, type);
}

} // namespace capsule::rules
