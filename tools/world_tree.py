#!/usr/bin/env python3
"""!Worlds, regions and subregions: the world manifest's "worlds" tree and the rules its levels give their maps.

    world_tree.py <world.json> [--explain]

Run alone it checks a world's tree and prints each map's place in it; --explain also prints every rule a map
resolves to and where each value comes from (the map itself, its subregion, its region or its world).

World manifest key (capsule.world/1, optional):

    "worlds": [
      {"name": "overworld", "label": "The Overworld", "rules": {...},
       "regions": [
         {"name": "north", "label": "North Coast", "rules": {...},
          "subregions": [
            {"name": "meadow", "label": "Green Meadow", "rules": {...}, "maps": ["meadow", "meadow_house"]}]}]}]

Every map of the world is in exactly one subregion once the world has a tree. Names are letters, digits and
underscores (a letter first), unique among the worlds, among all regions and among all subregions, so scripts,
the bestiary and the generated ids can name them alone. "label" (optional) is the name a player sees; two levels
of one kind may show the same label only when the world's advanced configuration allows repeated shown names
("advanced": {"duplicate_display_names": true}, tools/display_names.py).

"rules" (optional at every level) holds four groups, each optional:
  - "field": "can_run" (bool), "darkness" (0 to the world's darkest level), "tags" (the world's map_tags),
    "escape_point" (bool), "flight_menu" ("all" | "world" | "region" | "subregion": which recorded flight points
    the flight menu lists when opened on the level's maps: every one, or those in the same world, region or
    subregion; default "all").
  - "encounters": "encounters" (a capsule.encounters/1 file, relative to the world file).
  - "battle": "rule_modules" (names of the rule modules battles started on the level's maps load; game code asks
    capsule::world_tree::module_on()).
  - "presentation": "location" (one of the world's locations), "kind" (one of the world's map_kinds: the warps'
    fade colours and battles' map kind), "transition" (the warp transition of the level's warps that name none),
    "fade_rules" (as the world's fade_rules, for warps leaving the level's maps; tried before the world's).

How a map's value is found (resolve()):
  - one value (can_run, darkness, escape_point, flight_menu, encounters, location, kind, transition): the nearest
    level that gives it wins: the map, then its subregion, its region, its world;
  - a set (tags): every level's names join, world first; {"replace": [names]} at a level drops what the levels
    above gave (a map's own "tags" may take the same form);
  - an ordered list (rule_modules): world first, then region, subregion and the map's own "rule_modules", each
    module once (where it first appears); {"replace": [names]} starts over;
  - fade_rules: the map's own rules, then the subregion's, the region's, the world level's, then the world
    manifest's.

A map's own keys (advanced configuration, only with a tree): besides its usual can_run, darkness, tags,
escape_point, encounters, location and kind, a map may give its own "rule_modules", "flight_menu", "transition"
and "fade_rules", with the same values as a level's; its value wins as with every other rule. A map's fade rules
are tried first, for warps leaving that map; then its subregion's, region's and world's.

Resolution happens at build time: the compilers read every map as resolved (resolved_sources()), so a map's
inherited values are the same bytes as values the map gave itself. A world without "worlds" builds exactly as
before. The ROM gains, only with a tree, the per-map subregion index, the subregion -> region -> world tables, the
scoped fade rules, the per-map rule module masks and, when maps give their own, the per-map flight menu scopes and
fade rules (capsule/map/world_tree.h); world_ids.h gains WORLD_<NAME>, REGION_<NAME>, SUBREGION_<NAME> and
RULE_MODULE_<NAME>.

The rule module cap: capsule::world_tree::kRuleModuleBits in include/capsule/map/world_tree.h is the one setting.
It picks the mask type (RuleModuleMask), this tool reads it (rule_module_bits()) for its check, and the generated
tables static_assert against it. To raise the cap, change that value (8, 16, 32 or 64) and rebuild.

Checks (build errors): unknown keys, groups and rule keys; names that are missing, repeated or not identifiers;
labels repeated within a kind (unless the world allows it); unknown maps, tags, kinds, locations and transitions; a
map in no subregion or in two; values out of range; too many levels or rule modules.
"""
from __future__ import annotations

import copy
import json
import re
import sys
from collections.abc import Mapping, Sequence
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

sys.path.insert(0, str(Path(__file__).resolve().parent))
import display_names  # noqa: E402
import manifest_paths  # noqa: E402

## A parsed JSON value.
Json = Any
## In-memory manifests replacing files (resolved Path -> parsed JSON), as editors pass them.
Sources = Mapping[Path, Json]

## The world manifest key of the tree.
TREE_KEY = "worlds"
## A level's index when there is none (capsule::world_tree::kNone).
NONE = 0xFF
## Most worlds, regions and subregions (indices are bytes; NONE is reserved).
MAX_WORLDS = 255
## Most regions.
MAX_REGIONS = 255
## Most subregions.
MAX_SUBREGIONS = 255
## The runtime header holding the rule module cap (the one setting: kRuleModuleBits).
RUNTIME_HEADER = Path(__file__).resolve().parent.parent / "include" / "capsule" / "map" / "world_tree.h"
## How the header states the cap.
RULE_MODULE_BITS_LINE = re.compile(r"inline\s+constexpr\s+uint8_t\s+kRuleModuleBits\s*=\s*(\d+)\s*;")
## Mask widths the header's RuleModuleMask can take.
RULE_MODULE_WIDTHS = (8, 16, 32, 64)
## Bits a hex digit holds (the generated masks' width in digits).
BITS_PER_HEX_DIGIT = 4
## Most scoped fade rules (a byte count).
MAX_SCOPED_FADES = 255
## Most fade rules the maps give themselves (a byte count).
MAX_MAP_FADES = 255


def rule_module_bits(header: Path = RUNTIME_HEADER) -> int:
   """!The rule module cap: capsule::world_tree::kRuleModuleBits as the runtime header states it.
   @param header  the header (default: the engine's)
   @return the number of rule modules a world may name (the bits of a map's mask)
   @throws RuntimeError when the header does not state it as expected
   """
   found = RULE_MODULE_BITS_LINE.search(header.read_text(encoding="utf-8"))
   if found is None or int(found.group(1)) not in RULE_MODULE_WIDTHS:
      raise RuntimeError(f"{header.name}: kRuleModuleBits must be stated as one of "
                         f"{', '.join(map(str, RULE_MODULE_WIDTHS))}")
   return int(found.group(1))


## Most rule modules: the runtime header's kRuleModuleBits (change it there, not here).
MAX_RULE_MODULES = rule_module_bits()
## The levels, nearest first (a map's own values come before all of them).
LEVELS = ("subregion", "region", "world")
## What a value from the map itself is called in explanations.
MAP_SOURCE = "map"
## Allowed keys per object.
KEYS = {
   "world": {"name", "label", "rules", "regions"},
   "region": {"name", "label", "rules", "subregions"},
   "subregion": {"name", "label", "rules", "maps"},
   "replace": {"replace"},
}
## A level's name: a letter, then letters, digits or underscores.
NAME = re.compile(r"[A-Za-z][A-Za-z0-9_]*\Z")
## The flight menu scopes, in capsule::world_tree::FlightMenu order.
FLIGHT_MENUS = ("all", "world", "region", "subregion")
## The flight menu scope of a map no rule gives one.
DEFAULT_FLIGHT_MENU = "all"
## Exit status of a command line that is not understood.
EXIT_USAGE = 2
## How a property combines down the tree.
ONE, SET, LIST, RULES = "one", "set", "list", "rules"


@dataclass(frozen=True)
class Property:
   """!One rule a level may set for its maps."""

   ## Its rules group ("field", "encounters", "battle", "presentation").
   group: str
   ## How it combines: ONE (nearest wins), SET (join unless replaced), LIST (ordered, each once), RULES (scoped).
   combine: str
   ## The map manifest key a map gives its own value with.
   map_key: str
   ## One line for the docs and the studio.
   doc: str
   ## True: only the tree reads the map's own key (it goes into the tree's tables or the map's warps); the map
   ## compiler never sees it, and a world without a tree refuses it.
   tree_only: bool = False
   ## True: a map's own value is advanced configuration (the studio shows it for a map only in its collapsed
   ## "Advanced configuration" section).
   advanced: bool = False


## Every property, in the order the docs and the studio list them.
PROPERTIES: dict[str, Property] = {
   "can_run": Property("field", ONE, "can_run", "running allowed (default true)"),
   "darkness": Property("field", ONE, "darkness", "darkness level on entering (default 0)"),
   "tags": Property("field", SET, "tags", "the world's map tags the maps carry"),
   "escape_point": Property("field", ONE, "escape_point", "outdoors: warps from here record the escape point"),
   "flight_menu": Property("field", ONE, "flight_menu", "which recorded flight points the flight menu lists",
                           tree_only=True, advanced=True),
   "encounters": Property("encounters", ONE, "encounters", "the maps' encounter tables file"),
   "rule_modules": Property("battle", LIST, "rule_modules", "rule modules battles started here load",
                            tree_only=True),
   "location": Property("presentation", ONE, "location", "the location (name banner, preview)"),
   "kind": Property("presentation", ONE, "kind", "the map kind (fade colours, battles' map kind)"),
   "transition": Property("presentation", ONE, "transition", "the transition of warps that name none",
                          tree_only=True, advanced=True),
   "fade_rules": Property("presentation", RULES, "fade_rules", "fade rules for warps leaving the maps",
                          tree_only=True, advanced=True),
}
## The map manifest keys only the tree reads (a world without a tree refuses them on a map).
TREE_ONLY_MAP_KEYS = tuple(p.map_key for p in PROPERTIES.values() if p.tree_only)
## The rules groups, in order.
GROUPS = ("field", "encounters", "battle", "presentation")


class TreeError(Exception):
   """!A rule of the tree was broken; the message says where and how."""
   pass


@dataclass
class Level:
   """!One world, region or subregion."""

   ## "world", "region" or "subregion".
   kind: str
   ## Its name.
   name: str
   ## Its index among the levels of its kind.
   index: int
   ## Its rules, checked: {property: value} (SET / LIST values as ("join" | "replace", [names])).
   rules: dict[str, Any]
   ## The level above it (None for a world).
   parent: Level | None = None
   ## Its subregions' maps (subregions only), in the manifest's order.
   maps: list[str] = field(default_factory=list)
   ## The name a player sees (the manifest's "label"), or None.
   shown: str | None = None

   def label(self) -> str:
      """!How messages and explanations name it.
      @return e.g. "region 'north'"
      """
      return f"{self.kind} {self.name!r}"

   def chain(self) -> list[Level]:
      """!It and the levels above it, nearest first.
      @return [itself, its parent, ...]
      """
      out, at = [], self
      while at is not None:
         out.append(at)
         at = at.parent
      return out


@dataclass
class Tree:
   """!A checked tree."""

   ## The worlds, in order.
   worlds: list[Level]
   ## The regions, in tree order.
   regions: list[Level]
   ## The subregions, in tree order.
   subregions: list[Level]
   ## Map name -> its subregion.
   subregion_of: dict[str, Level]
   ## The rule module names, in first-use order (RULE_MODULE_<NAME> = index).
   modules: list[str]
   ## The world manifest's names rules refer to (world_lists()): a map's own rules are checked against them.
   lists: dict[str, Any] = field(default_factory=dict)
   ## The world manifest's map kinds (a map's own fade rules name them).
   kinds: list[str] = field(default_factory=list)

   def level(self, kind: str, name: str) -> Level | None:
      """!A level by kind and name.
      @param kind  "world", "region" or "subregion"
      @param name  its name
      @return it, or None
      """
      levels = {"world": self.worlds, "region": self.regions, "subregion": self.subregions}[kind]
      return next((lv for lv in levels if lv.name == name), None)


# -- reading -------------------------------------------------------------------------------------------------------

def check_keys(obj: Json, kind: str, where: str) -> None:
   """!Rejects unknown keys (and non-objects).
   @param obj    the object
   @param kind   key set name in KEYS
   @param where  location for error messages
   @return None
   """
   if not isinstance(obj, dict):
      raise TreeError(f"{where}: expected an object")
   unknown = sorted(set(obj) - KEYS[kind])
   if unknown:
      raise TreeError(f"{where}: unknown key(s) {', '.join(unknown)}")


def world_lists(w: Mapping[str, Any]) -> dict[str, Any]:
   """!The world manifest's names rules refer to (no checks beyond their shape).
   @param w  the world manifest
   @return {"tags", "kinds", "locations", "darkest"}
   """
   tags = w.get("map_tags", [])
   kinds = w.get("map_kinds", [])
   levels = w.get("darkness_levels")
   import map_compiler as mc
   darkest = len(levels) if isinstance(levels, list) else len(mc.DEFAULT_DARKNESS_LEVELS)
   locations = w.get("locations", {})
   return {"tags": list(tags) if isinstance(tags, list) else [],
           "kinds": list(kinds) if isinstance(kinds, list) else [],
           "locations": list(locations) if isinstance(locations, dict) else [], "darkest": darkest}


def names_value(raw: Json, allowed: Sequence[str] | None, what: str, where: str) -> tuple[str, list[str]]:
   """!A SET or LIST rule's value: a list of names (joined) or {"replace": [names]}.
   @param raw      the value
   @param allowed  the names it may use, or None (any identifier)
   @param what     what the names are, for messages
   @param where    location for messages
   @return ("join" | "replace", names)
   """
   mode = "join"
   if isinstance(raw, dict):
      check_keys(raw, "replace", where)
      raw, mode = raw.get("replace"), "replace"
   if not isinstance(raw, list) or not all(isinstance(n, str) and n for n in raw) or len(set(raw)) != len(raw):
      raise TreeError(f"{where}: a list of {what}, each once, or {{\"replace\": [...]}}")
   for n in raw:
      if allowed is not None and n not in allowed:
         raise TreeError(f"{where}: {n!r} is not one of the world's {what} ({', '.join(allowed) or 'none declared'})")
      if allowed is None and not NAME.match(n):
         raise TreeError(f"{where}: {n!r} is not a name (letters, digits and underscores, a letter first)")
   return mode, list(raw)


def check_rule(key: str, raw: Json, lists: Mapping[str, Any], w: Mapping[str, Any], where: str) -> Any:
   """!One rule's value, checked.
   @param key    the property
   @param raw    its value
   @param lists  world_lists()
   @param w      the world manifest (fade rules)
   @param where  location for messages
   @return the checked value
   """
   if key in ("can_run", "escape_point"):
      if not isinstance(raw, bool):
         raise TreeError(f"{where}: true or false")
      return raw
   if key == "darkness":
      if not isinstance(raw, int) or isinstance(raw, bool) or not 0 <= raw <= lists["darkest"]:
         raise TreeError(f"{where}: a level from 0 to the world's darkest, {lists['darkest']}")
      return raw
   if key == "tags":
      return names_value(raw, lists["tags"], "map_tags", where)
   if key == "rule_modules":
      return names_value(raw, None, "rule module names", where)
   if key == "flight_menu":
      if raw not in FLIGHT_MENUS:
         raise TreeError(f"{where}: one of {', '.join(FLIGHT_MENUS)}")
      return raw
   if key == "encounters":
      if not isinstance(raw, str) or not raw or manifest_paths.is_absolute_text(raw):
         raise TreeError(f"{where}: a capsule.encounters/1 file, relative to the world file")
      return raw
   if key == "location":
      if raw not in lists["locations"]:
         raise TreeError(f"{where}: {raw!r} is not one of the world's locations "
                         f"({', '.join(lists['locations']) or 'none declared'})")
      return raw
   if key == "kind":
      if raw not in lists["kinds"]:
         raise TreeError(f"{where}: {raw!r} is not one of the world's map_kinds "
                         f"({', '.join(lists['kinds']) or 'none declared'})")
      return raw
   if key == "transition":
      import event_compiler as evc
      if raw not in evc.TRANSITIONS:
         raise TreeError(f"{where}: one of {', '.join(evc.TRANSITIONS)}")
      return raw
   # fade_rules: the world's own form and checks
   import map_compiler as mc
   try:
      return mc.fade_rules({"map_kinds": w.get("map_kinds", []), "fade_rules": raw})
   except mc.ManifestError as e:
      raise TreeError(f"{where}: {str(e).replace('world fade rule', 'rule')}") from None


def check_rules(raw: Json, lists: Mapping[str, Any], w: Mapping[str, Any], where: str) -> dict[str, Any]:
   """!A level's "rules", checked.
   @param raw    the value (None: no rules)
   @param lists  world_lists()
   @param w      the world manifest
   @param where  location for messages
   @return {property: checked value}
   """
   if raw is None:
      return {}
   if not isinstance(raw, dict):
      raise TreeError(f"{where} rules: expected an object of groups ({', '.join(GROUPS)})")
   out = {}
   for group, body in raw.items():
      gw = f"{where} rules {group}"
      if group not in GROUPS:
         raise TreeError(f"{where} rules: unknown group {group!r} (the groups: {', '.join(GROUPS)})")
      if not isinstance(body, dict):
         raise TreeError(f"{gw}: expected an object")
      for key, value in body.items():
         prop = PROPERTIES.get(key)
         if prop is None or prop.group != group:
            known = [k for k, p in PROPERTIES.items() if p.group == group]
            raise TreeError(f"{gw}: unknown rule {key!r} (the {group} rules: {', '.join(known)})")
         out[key] = check_rule(key, value, lists, w, f"{gw} {key}")
   return out


def check_name(raw: Json, seen: dict[str, str], kind: str, where: str) -> str:
   """!A level's name, checked and recorded.
   @param raw   the name
   @param seen  names of that kind so far -> where
   @param kind  the level kind
   @param where location for messages
   @return the name
   """
   if not isinstance(raw, str) or not NAME.match(raw):
      raise TreeError(f"{where}: needs a name (letters, digits and underscores, a letter first)")
   if raw in seen:
      raise TreeError(f"{where}: another {kind} is named {raw!r} ({seen[raw]})")
   seen[raw] = where
   return raw


def check_label(raw: Json, where: str) -> str | None:
   """!A level's "label" (the name a player sees), checked.
   @param raw    the value (None: no label)
   @param where  location for messages
   @return the label, or None
   """
   if raw is None:
      return None
   if not isinstance(raw, str) or not raw.strip():
      raise TreeError(f"{where} label: a name to show (text, not empty)")
   return raw


def check_labels(levels: Sequence[Level], w: Mapping[str, Any]) -> None:
   """!Two levels of one kind show the same label only when the world allows repeated shown names.
   @param levels  the levels of one kind, in tree order
   @param w       the world manifest (its advanced configuration)
   @return None
   """
   error = display_names.repeated(((lv.label(), lv.shown) for lv in levels if lv.shown is not None), w)
   if error is not None:
      raise TreeError(f"world {TREE_KEY}: {error}")


def load_tree(w: Mapping[str, Any], map_names: Sequence[str]) -> Tree | None:
   """!The world manifest's tree, checked.
   @param w          the world manifest (stripped)
   @param map_names  the world's map names, in order
   @return the tree, or None when the world has none
   """
   raw = w.get(TREE_KEY)
   if raw is None:
      return None
   if not isinstance(raw, list) or not raw:
      raise TreeError(f"world {TREE_KEY}: a list of one or more worlds")
   lists = world_lists(w)
   worlds, regions, subregions = [], [], []
   names: dict[str, dict[str, str]] = {"world": {}, "region": {}, "subregion": {}}
   subregion_of: dict[str, Level] = {}
   for i, wr in enumerate(raw):
      ww = f"world {TREE_KEY} {i}"
      check_keys(wr, "world", ww)
      world = Level("world", check_name(wr.get("name"), names["world"], "world", ww), len(worlds), {})
      ww = world.label()
      world.shown = check_label(wr.get("label"), ww)
      world.rules = check_rules(wr.get("rules"), lists, w, ww)
      worlds.append(world)
      rs = wr.get("regions")
      if not isinstance(rs, list) or not rs:
         raise TreeError(f"{ww}: regions lists one or more regions")
      for j, rr in enumerate(rs):
         rw = f"{ww} region {j}"
         check_keys(rr, "region", rw)
         region = Level("region", check_name(rr.get("name"), names["region"], "region", rw), len(regions), {},
                        world)
         rw = region.label()
         region.shown = check_label(rr.get("label"), rw)
         region.rules = check_rules(rr.get("rules"), lists, w, rw)
         regions.append(region)
         ss = rr.get("subregions")
         if not isinstance(ss, list) or not ss:
            raise TreeError(f"{rw}: subregions lists one or more subregions")
         for k, sr in enumerate(ss):
            sw = f"{rw} subregion {k}"
            check_keys(sr, "subregion", sw)
            sub = Level("subregion", check_name(sr.get("name"), names["subregion"], "subregion", sw),
                        len(subregions), {}, region)
            sw = sub.label()
            sub.shown = check_label(sr.get("label"), sw)
            sub.rules = check_rules(sr.get("rules"), lists, w, sw)
            maps = sr.get("maps", [])
            if not isinstance(maps, list) or not all(isinstance(m, str) for m in maps):
               raise TreeError(f"{sw}: maps lists map names")
            for m in maps:
               if m not in map_names:
                  raise TreeError(f"{sw}: unknown map {m!r}")
               if m in subregion_of:
                  raise TreeError(f"{sw}: map {m!r} is already in {subregion_of[m].label()} (a map is in exactly "
                                  "one subregion)")
               subregion_of[m] = sub
            sub.maps = list(maps)
            subregions.append(sub)
   for kind, levels, most in (("worlds", worlds, MAX_WORLDS), ("regions", regions, MAX_REGIONS),
                              ("subregions", subregions, MAX_SUBREGIONS)):
      if len(levels) > most:
         raise TreeError(f"world {TREE_KEY}: {len(levels)} {kind}; at most {most}")
      check_labels(levels, w)
   missing = [m for m in map_names if m not in subregion_of]
   if missing:
      raise TreeError(f"world {TREE_KEY}: map(s) {', '.join(repr(m) for m in missing)} are in no subregion (with a "
                      "tree, every map is in exactly one)")
   modules: list[str] = []
   for lv in worlds + regions + subregions:
      for n in lv.rules.get("rule_modules", ("join", []))[1]:
         if n not in modules:
            modules.append(n)
   kinds = lists["kinds"]
   return Tree(worlds, regions, subregions, subregion_of, modules, lists, kinds)


def map_modules(m: Mapping[str, Any], where: str) -> tuple[str, list[str]] | None:
   """!A map manifest's own "rule_modules", checked.
   @param m      the map manifest
   @param where  location for messages
   @return ("join" | "replace", names), or None without the key
   """
   if m.get("rule_modules") is None:
      return None
   return names_value(m["rule_modules"], None, "rule module names", f"{where} rule_modules")


def map_own(tree: Tree, key: str, raw: Json, where: str) -> Any:
   """!A map's own value of a property only the tree reads ("rule_modules", "flight_menu", "transition",
   "fade_rules"), checked as a level's would be.
   @param tree   load_tree() result (the world's lists)
   @param key    the property
   @param raw    the map's value
   @param where  location for messages (the map)
   @return the checked value (rule_modules: ("join" | "replace", names); fade_rules: checked rules)
   """
   if key == "rule_modules":
      if isinstance(raw, tuple):   # checked already (resolved_sources(), map_module_masks())
         return raw
      return names_value(raw, None, "rule module names", f"{where} rule_modules")
   return check_rule(key, raw, tree.lists, {"map_kinds": tree.kinds}, f"{where} {key}")


# -- resolving ------------------------------------------------------------------------------------------------------

def own_names(own: Json) -> tuple[str, list[Any]] | None:
   """!A map's own SET / LIST value as resolve() combines it (no checks: the map compiler checks the result).
   @param own  the map's value: a list (joined), {"replace": list}, or a ("join" | "replace", names) pair
   @return ("join" | "replace", names), or None when it has none of those forms
   """
   if isinstance(own, tuple):
      return own
   if isinstance(own, list):
      return "join", list(own)
   if isinstance(own, dict) and set(own) == KEYS["replace"] and isinstance(own["replace"], list):
      return "replace", list(own["replace"])
   return None


def resolve(tree: Tree, name: str, m: Mapping[str, Any]) -> dict[str, tuple[Any, str]]:
   """!Every rule one map resolves to, with where each value comes from.
   @param tree  load_tree() result
   @param name  the map's name
   @param m     its manifest (stripped)
   @return {property: (value, source)}: source "map" or a level's label(); SET / LIST values are lists; a ONE
           value no level gives is left out; fade_rules: [(rule, source), ...] nearest first
   """
   chain = tree.subregion_of[name].chain()   # subregion, region, world
   out: dict[str, tuple[Any, str]] = {}
   for key, prop in PROPERTIES.items():
      own = m.get(prop.map_key)
      if own is not None and prop.tree_only:   # the map compiler never sees these: checked here
         own = map_own(tree, key, own, f"map {name!r}")
      if prop.combine == ONE:
         if own is not None:
            out[key] = (own, MAP_SOURCE)
            continue
         for lv in chain:
            if key in lv.rules:
               out[key] = (lv.rules[key], lv.label())
               break
      elif prop.combine in (SET, LIST):
         steps = [(lv.rules[key], lv.label()) for lv in reversed(chain) if key in lv.rules]
         if own is not None:
            mine = own_names(own)
            if mine is None:   # not a list of names: the map compiler's checks report it
               continue
            steps.append((mine, MAP_SOURCE))
         names: list[str] = []
         sources: list[str] = []
         for (mode, items), src in steps:
            if mode == "replace":
               names, sources = [], []
            for n in items:
               if n not in names:
                  names.append(n)
                  if src not in sources:
                     sources.append(src)
         if steps:
            out[key] = (names, ", ".join(sources) if sources else steps[-1][1])
      else:   # RULES: the map's own first, then the nearest level's
         rules = [(r, MAP_SOURCE) for r in own or []]
         rules += [(r, lv.label()) for lv in chain for r in lv.rules.get(key, [])]
         if rules:
            out[key] = (rules, ", ".join(dict.fromkeys(src for _r, src in rules)))
   return out


def resolved_map(tree: Tree, name: str, m: Mapping[str, Any], map_path: Path, world_path: Path) -> dict[str, Any]:
   """!A map manifest as the compilers read it: the values its levels give filled in.
   @param tree        load_tree() result
   @param name        the map's name
   @param m           its manifest (as read; not changed)
   @param map_path    its file (resolved)
   @param world_path  the world file (resolved): tree-level files are relative to it
   @return a new manifest (the same when nothing is inherited)
   """
   values = resolve(tree, name, m)
   out = copy.deepcopy(dict(m))
   for key, (value, src) in values.items():
      prop = PROPERTIES[key]
      if prop.tree_only:   # the tree's tables (or the warps below) hold it, not the map's own data
         continue
      if prop.combine in (SET, LIST):
         if value or prop.map_key in out:
            out[prop.map_key] = list(value)
         continue
      if src == MAP_SOURCE:
         continue
      if key == "encounters":   # relative to the world file there, to the map file here
         value = manifest_paths.relative_to_folder((world_path.parent / value).resolve(), map_path.parent)
      out[prop.map_key] = value
   for key in TREE_ONLY_MAP_KEYS:   # the map compiler refuses these keys on a map: the tree resolved them
      out.pop(key, None)
   transition = values.get("transition")
   if transition is not None:   # warps that name none take the map's own transition, else its level's
      events = out.get("events")
      if isinstance(events, dict) and isinstance(events.get("warps"), list):
         for wp in events["warps"]:
            if isinstance(wp, dict) and wp.get("transition") is None:
               wp["transition"] = transition[0]
   return out


def resolved_sources(w: Mapping[str, Any], world_path: str | Path, map_paths: Mapping[str, Path],
                     sources: Sources | None, load: Any) -> tuple[Tree | None, Sources | None]:
   """!The in-memory manifests the compilers read a world's maps through, with the tree's values filled in.
   @param w           the world manifest (stripped)
   @param world_path  the world file
   @param map_paths   {map name: resolved Path}, world order
   @param sources     in-memory manifests given (an editor's unsaved documents), or None
   @param load        load_json(path, where, sources) of the calling compiler (stripped manifests)
   @return (the tree or None, sources): without a tree the sources given, unchanged
   """
   tree = load_tree(w, list(map_paths))
   if tree is None:
      return None, sources
   world_path = Path(world_path).resolve()
   out = dict(sources or {})
   for name, p in map_paths.items():
      m = load(p, f"map {name!r}", sources)
      if not isinstance(m, dict):
         continue
      mods = map_modules(m, f"map {name!r}")
      if mods is not None:
         m = dict(m)
         m["rule_modules"] = mods
      out[Path(p).resolve()] = resolved_map(tree, name, m, Path(p).resolve(), world_path)
   return tree, out


def map_module_masks(tree: Tree, maps: Mapping[str, Mapping[str, Any]]) -> list[int]:
   """!Each map's rule module mask (bit n: RULE_MODULE n), world order.
   @param tree  load_tree() result (its modules gain the maps' own names)
   @param maps  {map name: manifest as read}, world order
   @return masks
   """
   masks = []
   for name, m in maps.items():
      own = map_modules(m, f"map {name!r}")
      mm = dict(m)
      if own is not None:
         mm["rule_modules"] = own
      value = resolve(tree, name, mm).get("rule_modules", ([], ""))[0]
      for n in value:
         if n not in tree.modules:
            tree.modules.append(n)
      if len(tree.modules) > MAX_RULE_MODULES:
         raise TreeError(f"world {TREE_KEY}: {len(tree.modules)} rule modules; at most {MAX_RULE_MODULES}")
      masks.append(sum(1 << tree.modules.index(n) for n in value))
   return masks


def map_flight_menus(tree: Tree, maps: Mapping[str, Mapping[str, Any]]) -> dict[str, int] | None:
   """!Each map's flight menu scope, when any map gives its own (else the subregions' scopes are enough).
   @param tree  load_tree() result
   @param maps  {map name: manifest as read}, world order
   @return {map name: capsule::world_tree::FlightMenu number}, or None when no map has its own "flight_menu"
   """
   if not any(m.get("flight_menu") is not None for m in maps.values()):
      return None
   out = {}
   for name, m in maps.items():
      value = resolve(tree, name, m).get("flight_menu")
      out[name] = FLIGHT_MENUS.index(value[0] if value is not None else DEFAULT_FLIGHT_MENU)
   return out


def map_fades(tree: Tree, maps: Mapping[str, Mapping[str, Any]]) -> dict[str, list[dict[str, Any]]]:
   """!The fade rules maps give themselves (tried before their levels' for warps leaving the map).
   @param tree  load_tree() result
   @param maps  {map name: manifest as read}, world order
   @return {map name: checked rules}, only maps with rules of their own
   """
   out = {}
   for name, m in maps.items():
      if m.get("fade_rules") is not None:
         rules = map_own(tree, "fade_rules", m["fade_rules"], f"map {name!r}")
         if rules:
            out[name] = rules
   count = sum(len(rules) for rules in out.values())
   if count > MAX_MAP_FADES:
      raise TreeError(f"world {TREE_KEY}: the maps give {count} fade rules of their own; at most {MAX_MAP_FADES}")
   return out


# -- bestiary areas ---------------------------------------------------------------------------------------------------

def place(tree: Tree, maps: Sequence[str], where: str) -> Level | None:
   """!Where a group of maps sits: the nearest level holding all of them (a bestiary area's place).
   @param tree   load_tree() result
   @param maps   map names
   @param where  location for messages
   @return the level, or None for no maps
   @throws TreeError when the maps span worlds
   """
   chains = [tree.subregion_of[m].chain() for m in maps if m in tree.subregion_of]
   if not chains:
      return None
   for depth in range(len(LEVELS)):
      first = chains[0][depth]
      if all(c[depth] is first for c in chains):
         return first
   worlds = sorted({c[-1].name for c in chains})
   raise TreeError(f"{where}: its maps span the worlds {', '.join(worlds)} (an area stays in one world)")


def within(level: Level, kind: str, index: int) -> bool:
   """!Whether a level is a given level or under it.
   @param level  the level
   @param kind   "world", "region" or "subregion"
   @param index  that level's index
   @return True when it or one above it is that level
   """
   return any(lv.kind == kind and lv.index == index for lv in level.chain())


# -- output -----------------------------------------------------------------------------------------------------------

def scoped_fades(tree: Tree) -> list[tuple[Level, dict[str, Any]]]:
   """!The tree's fade rules in the order the runtime tries them: every subregion's, every region's, every world's.
   @param tree  load_tree() result
   @return [(level, rule)]
   """
   out = [(lv, r) for levels in (tree.subregions, tree.regions, tree.worlds) for lv in levels
          for r in lv.rules.get("fade_rules", [])]
   if len(out) > MAX_SCOPED_FADES:
      raise TreeError(f"world {TREE_KEY}: {len(out)} fade rules in the tree; at most {MAX_SCOPED_FADES}")
   return out


def flight_menu_of(sub: Level) -> int:
   """!A subregion's flight menu scope (capsule::world_tree::FlightMenu).
   @param sub  the subregion
   @return the scope's number
   """
   for lv in sub.chain():
      if "flight_menu" in lv.rules:
         return FLIGHT_MENUS.index(lv.rules["flight_menu"])
   return FLIGHT_MENUS.index(DEFAULT_FLIGHT_MENU)


def fade_initializer(r: Mapping[str, Any]) -> str:
   """!A checked fade rule as a map::FadeRule initializer.
   @param r  the rule (map_compiler.fade_rules() form)
   @return e.g. "{255, 1, true, false}"
   """
   return f"{{{r['from']}, {r['to']}, {str(r['white_out']).lower()}, {str(r['white_in']).lower()}}}"


def emit(tree: Tree, map_names: Sequence[str], masks: Sequence[int], debug_names: bool,
         flight_menus: Mapping[str, int] | None = None,
         own_fades: Mapping[str, Sequence[Mapping[str, Any]]] | None = None) -> list[str]:
   """!The tree's ROM tables and capsule::world_tree::data() (appended to the generated world).
   @param tree          load_tree() result
   @param map_names     the compiled maps' names, in World::maps order
   @param masks         map_module_masks(), the same order
   @param debug_names   also emit the levels' names
   @param flight_menus  map_flight_menus() (each map's scope when maps give their own), or None
   @param own_fades     map_fades() (the maps' own fade rules), or None
   @return source lines
   """
   L = ["namespace capsule::world_tree {", "namespace {", ""]
   L.append("const uint8_t kMapSubregions[] = {")
   L.extend(f"    {tree.subregion_of[n].index},   // {n}" for n in map_names)
   L.append("};")
   L.append("const Subregion kSubregions[] = {")
   L.extend(f"    {{{s.parent.index}, {flight_menu_of(s)}}},   // {s.name}" for s in tree.subregions)
   L.append("};")
   L.append("const Region kRegions[] = {")
   L.extend(f"    {{{r.parent.index}}},   // {r.name}" for r in tree.regions)
   L.append("};")
   fades = scoped_fades(tree)
   fade_sym = "nullptr"
   if fades:
      fade_sym = "kFades"
      L.append("const ScopedFade kFades[] = {")
      L.extend(f"    {{Level::{lv.kind.capitalize()}, {lv.index}, {fade_initializer(r)}}},   "
               f"// {lv.name}: {r['text']}" for lv, r in fades)
      L.append("};")
   module_sym = "nullptr"
   if any(masks):
      module_sym = "kMapModules"
      digits = MAX_RULE_MODULES // BITS_PER_HEX_DIGIT
      # the cap is the runtime header's: a header changed since this was generated stops the build here
      L.append(f"static_assert(kRuleModuleBits == {MAX_RULE_MODULES}, \"regenerate: the rule module cap changed\");")
      L.append(f"static_assert(kMaxRuleModules >= {len(tree.modules)}, \"more rule modules than the cap\");")
      L.append("const RuleModuleMask kMapModules[] = {")
      L.extend(f"    0x{mask:0{digits}X},   // {n}" for n, mask in zip(map_names, masks))
      L.append("};")
   flight_sym = "nullptr"
   if flight_menus is not None:   # only when a map gives its own scope: else the subregions' are enough
      flight_sym = "kMapFlightMenus"
      L.append("const uint8_t kMapFlightMenus[] = {")
      L.extend(f"    {flight_menus.get(n, FLIGHT_MENUS.index(DEFAULT_FLIGHT_MENU))},   // {n}" for n in map_names)
      L.append("};")
   map_fade_rows = [(i, n, r) for i, n in enumerate(map_names) for r in (own_fades or {}).get(n, [])]
   map_fade_sym = "nullptr"
   if map_fade_rows:
      map_fade_sym = "kMapFades"
      L.append("const MapFade kMapFades[] = {")
      L.extend(f"    {{{i}, {fade_initializer(r)}}},   // {n}: {r['text']}" for i, n, r in map_fade_rows)
      L.append("};")
   world_names, region_names, subregion_names = "nullptr", "nullptr", "nullptr"
   if debug_names:
      world_names, region_names, subregion_names = "kWorldNames", "kRegionNames", "kSubregionNames"
      for sym, levels in zip((world_names, region_names, subregion_names),
                             (tree.worlds, tree.regions, tree.subregions)):
         L.append(f"const char* const {sym}[] = {{")
         L.extend(f'    "{lv.name}",' for lv in levels)
         L.append("};")
   L += [f"const Tree kTree = {{kMapSubregions, {len(map_names)}, kSubregions, {len(tree.subregions)}, kRegions, "
         f"{len(tree.regions)}, {len(tree.worlds)}, {fade_sym}, {len(fades)}, {module_sym}, "
         f"{len(tree.modules) if any(masks) else 0}, {world_names}, {region_names}, {subregion_names}, "
         f"{flight_sym}, {map_fade_sym}, {len(map_fade_rows)}}};",
         "", "} // namespace", "",
         "// Strong: replaces the engine's weak default (no tree).",
         "const Tree* data()", "{", "   return &kTree;", "}", "", "} // namespace capsule::world_tree", ""]
   return L


def emit_ids(tree: Tree) -> list[str]:
   """!The tree's world_ids.h lines (inside namespace world_ids).
   @param tree  load_tree() result (after map_module_masks())
   @return lines
   """
   import event_compiler as evc
   L = [""]
   for prefix, levels in (("WORLD", tree.worlds), ("REGION", tree.regions), ("SUBREGION", tree.subregions)):
      L.extend(f"inline constexpr uint8_t {prefix}_{evc.id_name(lv.name)} = {lv.index};   ///< {lv.label()}"
               for lv in levels)
   L.extend(f"inline constexpr uint8_t RULE_MODULE_{evc.id_name(n)} = {i};   ///< rule module {n}"
            for i, n in enumerate(tree.modules))
   L.append(f"inline constexpr uint8_t NUM_WORLDS = {len(tree.worlds)};")
   L.append(f"inline constexpr uint8_t NUM_REGIONS = {len(tree.regions)};")
   L.append(f"inline constexpr uint8_t NUM_SUBREGIONS = {len(tree.subregions)};")
   return L


def tree_levels(w: Mapping[str, Any]) -> list[dict[str, Any]]:
   """!Every level object of the manifest's tree, worlds first, then regions, then subregions (no checks).
   @param w  the world manifest
   @return the level objects (empty without a tree)
   """
   raw = w.get(TREE_KEY)
   worlds = [x for x in raw if isinstance(x, dict)] if isinstance(raw, list) else []
   regions = [r for x in worlds for r in (x.get("regions") if isinstance(x.get("regions"), list) else [])
              if isinstance(r, dict)]
   subregions = [s for r in regions for s in (r.get("subregions") if isinstance(r.get("subregions"), list) else [])
                 if isinstance(s, dict)]
   return worlds + regions + subregions


def script_names(w: Mapping[str, Any]) -> dict[str, dict[str, int]]:
   """!The names scripts give the levels (`world(Name)`, `region(Name)`, `subregion(Name)`), from the manifest's
   tree alone (no map checks).
   @param w  the world manifest
   @return {"world": {name: index}, "region": {...}, "subregion": {...}} (empty without a tree)
   """
   out: dict[str, dict[str, int]] = {"world": {}, "region": {}, "subregion": {}}
   raw = w.get(TREE_KEY)
   if not isinstance(raw, list):
      return out
   for wr in raw:
      if not isinstance(wr, dict):
         continue
      out["world"].setdefault(str(wr.get("name")), len(out["world"]))
      for rr in wr.get("regions", []) if isinstance(wr.get("regions"), list) else []:
         if not isinstance(rr, dict):
            continue
         out["region"].setdefault(str(rr.get("name")), len(out["region"]))
         for sr in rr.get("subregions", []) if isinstance(rr.get("subregions"), list) else []:
            if isinstance(sr, dict):
               out["subregion"].setdefault(str(sr.get("name")), len(out["subregion"]))
   return out


def explain(world_path: str | Path, sources: Sources | None = None) -> dict[str, Any]:
   """!Every map's place and resolved rules with their sources (the studio's Regions tab, --explain).
   @param world_path  the world file
   @param sources     in-memory manifests, or None
   @return {"tree": Tree or None, "maps": {map: {"subregion", "region", "world", "rules": {property: (value,
           source)}}}}
   """
   import map_compiler as mc
   import connectors
   world_path = Path(world_path).resolve()
   w = connectors.without_ext(mc.load_json(world_path, "world", sources), "world")
   map_paths = {n: (world_path.parent / rel).resolve() for n, rel in (w.get("maps") or {}).items()}
   tree = load_tree(w, list(map_paths))
   out: dict[str, Any] = {"tree": tree, "maps": {}}
   if tree is None:
      return out
   for name, p in map_paths.items():
      m = mc.load_json(p, f"map {name!r}", sources)
      m = dict(m) if isinstance(m, dict) else {}
      mods = map_modules(m, f"map {name!r}")
      if mods is not None:
         m["rule_modules"] = mods
      sub = tree.subregion_of[name]
      out["maps"][name] = {"subregion": sub.name, "region": sub.parent.name, "world": sub.parent.parent.name,
                           "shown": [lv.shown for lv in reversed(sub.chain())],
                           "rules": resolve(tree, name, m)}
   return out


def main(argv: Sequence[str]) -> int:
   """!Command-line entry point; see the module docstring.
   @param argv  sys.argv
   @return process exit status
   """
   args = list(argv[1:])
   full = "--explain" in args
   if full:
      args.remove("--explain")
   if len(args) != 1:
      print(__doc__)
      return EXIT_USAGE
   import map_compiler as mc
   try:
      result = explain(args[0])
   except (TreeError, mc.ManifestError) as e:
      print(f"{args[0]}: error: {e}", file=sys.stderr)
      return 1
   tree = result["tree"]
   if tree is None:
      print(f"{args[0]}: no worlds tree")
      return 0
   print(f"{args[0]}: {len(tree.worlds)} worlds, {len(tree.regions)} regions, {len(tree.subregions)} subregions")
   for name, info in result["maps"].items():
      print(f"  {name}: {info['world']} / {info['region']} / {info['subregion']}")
      if full and any(info["shown"]):
         print(f"    shown as: {' / '.join(text or '-' for text in info['shown'])}")
      if full:
         for key, (value, src) in info["rules"].items():
            shown = [r["text"] for r, _s in value] if key == "fade_rules" else value
            print(f"    {PROPERTIES[key].group}.{key} = {json.dumps(shown)}   ({src})")
   return 0


if __name__ == "__main__":
   sys.exit(main(sys.argv))
