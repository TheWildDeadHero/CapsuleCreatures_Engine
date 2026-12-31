/// @file
/// Worlds, regions and subregions: the world manifest's "worlds" tree (tools/world_tree.py). Every map is in one
/// subregion, every subregion in one region, every region in one world. The rules the levels give their maps are
/// resolved at build time into the maps' own data; what is left for the runtime is the tree itself (which level a
/// map is in), the fade rules a level (or, as advanced configuration, a map itself) scopes to warps leaving its
/// maps, the flight menu's scope (a subregion's, or a map's own) and the rule modules each map's battles load.
///
/// Generated with the world by tools/map_compiler.py only when the world has a tree; without one data() is the
/// engine's weak default (nullptr, src/map/map.cpp) and every query answers kNone (no world, no region, no
/// subregion), every fade rule lookup nothing, every flight point listed and no rule module on. Header only:
/// inline over data().
#pragma once

#include "capsule/core/pod.h"
#include "capsule/map/map.h"

#include <climits>
#include <cstdint>
#include <type_traits>

/// The world tree over the maps.
namespace capsule::world_tree
{

/// No world, region or subregion (a map outside the tree, a world without one).
inline constexpr uint8_t kNone = 0xFF;

/// The rule module cap: how many rule modules a world may name, one bit each in a map's mask (RULE_MODULE_<NAME>
/// in world_ids.h). This is the one setting: it picks RuleModuleMask below, tools/world_tree.py reads it from this
/// line for its build check, and the generated tables static_assert against it. To raise the cap, change it to 8,
/// 16, 32 or 64 and rebuild (each map's mask grows to the new width; worlds without rule modules pay nothing).
inline constexpr uint8_t kRuleModuleBits = 32;

/// A map's rule module mask: the smallest unsigned type of kRuleModuleBits bits.
using RuleModuleMask = std::conditional_t<
   kRuleModuleBits <= sizeof(uint8_t) * CHAR_BIT, uint8_t,
   std::conditional_t<kRuleModuleBits <= sizeof(uint16_t) * CHAR_BIT, uint16_t,
                      std::conditional_t<kRuleModuleBits <= sizeof(uint32_t) * CHAR_BIT, uint32_t, uint64_t>>>;

static_assert(sizeof(RuleModuleMask) * CHAR_BIT == kRuleModuleBits,
              "kRuleModuleBits must be 8, 16, 32 or 64 (the width of an unsigned type)");

/// Most rule modules (the cap; module_on_map() answers false past it).
inline constexpr uint8_t kMaxRuleModules = kRuleModuleBits;

/// A level of the tree.
enum class Level : uint8_t
{
   World,       ///< A world.
   Region,      ///< A region of a world.
   Subregion,   ///< A subregion of a region.
};

/// Which recorded flight points the flight menu lists when it opens on a map.
enum class FlightMenu : uint8_t
{
   All,         ///< Every recorded point (the default).
   World,       ///< Those whose map is in the same world.
   Region,      ///< Those in the same region.
   Subregion,   ///< Those in the same subregion.
};

/// One subregion (ROM).
struct Subregion
{
   uint8_t region;        ///< Its region's index.
   uint8_t flight_menu;   ///< Its maps' flight menu scope (FlightMenu).
};
CAPSULE_POD(Subregion, 2);

/// One region (ROM).
struct Region
{
   uint8_t world;   ///< Its world's index.
};
CAPSULE_POD(Region, 1);

/// A fade rule a level scopes to the warps leaving its maps (ROM); tried before the world's own fade rules.
struct ScopedFade
{
   Level level;         ///< The level it belongs to.
   uint8_t index;       ///< That level's index.
   map::FadeRule rule;  ///< The rule (kinds and colours as the world's).
};
CAPSULE_POD(ScopedFade, 6);

/// A fade rule a map gives itself, for the warps leaving it (ROM; advanced configuration); tried before its
/// levels' rules.
struct MapFade
{
   uint16_t map;        ///< The map's index (World::maps order).
   map::FadeRule rule;  ///< The rule.
};
CAPSULE_POD(MapFade, 6);

/// The tree (ROM).
struct Tree
{
   const uint8_t* map_subregions;       ///< Per map (World::maps order), its subregion.
   uint16_t map_count;                  ///< Entries of map_subregions (the world's maps).
   const Subregion* subregions;         ///< The subregions.
   uint8_t subregion_count;             ///< Subregions.
   const Region* regions;               ///< The regions.
   uint8_t region_count;                ///< Regions.
   uint8_t world_count;                 ///< Worlds.
   const ScopedFade* fades;             ///< The levels' fade rules, subregions' first, then regions', then worlds'.
   uint8_t fade_count;                  ///< Entries of fades.
   const RuleModuleMask* map_modules;   ///< Per map, its rule module mask, or nullptr (no rule modules).
   uint8_t module_count;                ///< Rule modules.
   const char* const* world_names;      ///< Debug names, or nullptr.
   const char* const* region_names;     ///< Debug names, or nullptr.
   const char* const* subregion_names;  ///< Debug names, or nullptr.
   const uint8_t* map_flight_menus;     ///< Per map, its flight menu scope (FlightMenu), or nullptr: no map gives
                                        ///< its own, so each map takes its subregion's.
   const MapFade* map_fades;            ///< The maps' own fade rules, or nullptr.
   uint8_t map_fade_count;              ///< Entries of map_fades.
};

/// The generated tree.
/// @return it, or nullptr (the world has no tree: the engine's weak default)
const Tree* data();

/// The subregion a map is in.
/// @param map  index into map::kWorld.maps
/// @return its index, or kNone
inline uint8_t subregion_of(uint16_t map)
{
   const Tree* t = data();
   return t != nullptr && map < t->map_count ? t->map_subregions[map] : kNone;
}

/// The region a subregion is in.
/// @param subregion  its index
/// @return the region's index, or kNone
inline uint8_t region_of_subregion(uint8_t subregion)
{
   const Tree* t = data();
   return t != nullptr && subregion < t->subregion_count ? t->subregions[subregion].region : kNone;
}

/// The world a region is in.
/// @param region  its index
/// @return the world's index, or kNone
inline uint8_t world_of_region(uint8_t region)
{
   const Tree* t = data();
   return t != nullptr && region < t->region_count ? t->regions[region].world : kNone;
}

/// The region a map is in.
/// @param map  index into map::kWorld.maps
/// @return its index, or kNone
inline uint8_t region_of(uint16_t map)
{
   return region_of_subregion(subregion_of(map));
}

/// The world a map is in.
/// @param map  index into map::kWorld.maps
/// @return its index, or kNone
inline uint8_t world_of(uint16_t map)
{
   return world_of_region(region_of(map));
}

/// The level of a given kind a map is in.
/// @param map    index into map::kWorld.maps
/// @param level  the kind of level
/// @return that level's index, or kNone
inline uint8_t level_of(uint16_t map, Level level)
{
   switch (level)
   {
   case Level::World:
      return world_of(map);
   case Level::Region:
      return region_of(map);
   case Level::Subregion:
      return subregion_of(map);
   }
   return kNone;
}

/// Whether a map is in a level (that subregion, a subregion of that region, a region of that world).
/// @param map    index into map::kWorld.maps
/// @param level  the kind of level
/// @param index  its index
/// @return true when it is
inline bool in_level(uint16_t map, Level level, uint8_t index)
{
   return index != kNone && level_of(map, level) == index;
}

/// The shown map's index.
/// @return it, or kNoMap's stand-in 0xFFFF when no map is shown
inline uint16_t shown_map()
{
   constexpr uint16_t kNoShownMap = 0xFFFF;
   const map::Map* m = map::current();
   return m != nullptr ? map::index_of(*m) : kNoShownMap;
}

/// The subregion of the shown map.
/// @return its index, or kNone
inline uint8_t current_subregion()
{
   return subregion_of(shown_map());
}

/// The region of the shown map.
/// @return its index, or kNone
inline uint8_t current_region()
{
   return region_of(shown_map());
}

/// The world of the shown map.
/// @return its index, or kNone
inline uint8_t current_world()
{
   return world_of(shown_map());
}

/// Whether a map's battles load a rule module.
/// @param map     index into map::kWorld.maps
/// @param module  RULE_MODULE_<NAME>
/// @return true when its rules name it
inline bool module_on_map(uint16_t map, uint8_t module)
{
   const Tree* t = data();
   if (t == nullptr || t->map_modules == nullptr || map >= t->map_count || module >= kMaxRuleModules)
   {
      return false;
   }
   return (t->map_modules[map] >> module & RuleModuleMask{1}) != 0;
}

/// Whether the shown map's battles load a rule module.
/// @param module  RULE_MODULE_<NAME>
/// @return true when its rules name it
inline bool module_on(uint8_t module)
{
   return module_on_map(shown_map(), module);
}

/// Whether a fade rule matches a warp's kinds.
/// @param rule       the rule
/// @param from_kind  the kind of the map left
/// @param to_kind    the kind of the map entered
/// @return true when both of its sides match (kAnyMapKind matches every kind)
inline bool fade_matches(const map::FadeRule& rule, uint8_t from_kind, uint8_t to_kind)
{
   const bool from_ok = rule.from == map::kAnyMapKind || rule.from == from_kind;
   const bool to_ok = rule.to == map::kAnyMapKind || rule.to == to_kind;
   return from_ok && to_ok;
}

/// The first fade rule of a warp's map that matches the warp: the map's own rules, then its levels' (nearest level
/// first).
/// @param from_map   index of the map left
/// @param from_kind  its kind (Map::kind)
/// @param to_kind    the kind of the map entered
/// @return the rule, or nullptr (then the world's own fade rules decide: map::fade_rule())
inline const map::FadeRule* fade_rule(uint16_t from_map, uint8_t from_kind, uint8_t to_kind)
{
   const Tree* t = data();
   if (t == nullptr)
   {
      return nullptr;
   }
   for (uint8_t i = 0; i < t->map_fade_count; ++i)
   {
      const MapFade& f = t->map_fades[i];
      if (f.map == from_map && fade_matches(f.rule, from_kind, to_kind))
      {
         return &f.rule;
      }
   }
   for (uint8_t i = 0; i < t->fade_count; ++i)
   {
      const ScopedFade& f = t->fades[i];
      if (fade_matches(f.rule, from_kind, to_kind) && in_level(from_map, f.level, f.index))
      {
         return &f.rule;
      }
   }
   return nullptr;
}

/// Whether the flight menu, opened on a map, lists a flight point landing on another map.
/// @param here    index of the map the menu opens on
/// @param target  index of the point's map
/// @return true when the map's flight menu scope holds the target (always without a tree)
inline bool flight_listed(uint16_t here, uint16_t target)
{
   const uint8_t sub = subregion_of(here);
   if (sub == kNone)
   {
      return true;
   }
   // the map's own scope when maps give their own (subregion_of() checked here < map_count), else its subregion's
   const Tree* t = data();
   const uint8_t scope = t->map_flight_menus != nullptr ? t->map_flight_menus[here] : t->subregions[sub].flight_menu;
   switch (static_cast<FlightMenu>(scope))
   {
   case FlightMenu::All:
      return true;
   case FlightMenu::World:
      return world_of(target) == world_of(here);
   case FlightMenu::Region:
      return region_of(target) == region_of(here);
   case FlightMenu::Subregion:
      return subregion_of(target) == sub;
   }
   return true;
}

/// A level's debug name.
/// @param level  the kind of level
/// @param index  its index
/// @return the name, or "" (no debug names, or no such level)
inline const char* name_of(Level level, uint8_t index)
{
   const Tree* t = data();
   if (t == nullptr)
   {
      return "";
   }
   const char* const* names = level == Level::World ? t->world_names
                            : level == Level::Region ? t->region_names : t->subregion_names;
   const uint8_t count = level == Level::World ? t->world_count
                       : level == Level::Region ? t->region_count : t->subregion_count;
   return names != nullptr && index < count ? names[index] : "";
}

} // namespace capsule::world_tree
