#!/usr/bin/env python3
"""Tests for tools/world_tree.py: the worlds tree's checks, how its rules resolve for each map (one value, joined
sets, ordered lists, scoped fade rules), what the compilers read (resolved maps, rebased encounter files, warp
transitions), the ROM tables and ids, a bestiary area's place, and the script compiler's level names and queries.
The fixture is tests/data/world_tree."""
from __future__ import annotations

import copy
import json
import sys
import tempfile
import unittest
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))

import display_names  # noqa: E402
import event_compiler as evc  # noqa: E402
import location_compiler as lc  # noqa: E402
import map_compiler as mc  # noqa: E402
import script_compiler as sc  # noqa: E402
import world_tree as wt  # noqa: E402

## The fixture's world.
FIXTURE = ROOT / "tests" / "data" / "world_tree" / "world.json"


def fixture() -> dict[str, Any]:
   """The fixture's world manifest (a fresh copy).
   @return the parsed manifest
   """
   return json.loads(FIXTURE.read_text(encoding="utf-8"))


def small_world(**rules: Any) -> dict[str, Any]:
   """A world of two maps in one subregion, the subregion's rules given.
   @param rules  the subregion's rules
   @return the manifest
   """
   return {"maps": {"a": "a.json", "b": "b.json"}, "map_tags": ["dark", "wet"], "map_kinds": ["town"],
           "locations": {"park": {}},
           "worlds": [{"name": "w", "regions": [{"name": "r", "subregions": [
              {"name": "s", "rules": rules, "maps": ["a", "b"]}]}]}]}


class Checks(unittest.TestCase):
   """The tree's build errors."""

   def refused(self, w: dict[str, Any], words: str) -> None:
      """Asserts the tree is refused with a message naming words.
      @param w      the world manifest
      @param words  text the message holds
      """
      with self.assertRaises(wt.TreeError) as e:
         wt.load_tree(w, list(w["maps"]))
      self.assertIn(words, str(e.exception))

   def test_fixture_loads(self) -> None:
      """The fixture's tree: its levels in order, every map placed."""
      w = fixture()
      tree = wt.load_tree(w, list(w["maps"]))
      self.assertEqual([lv.name for lv in tree.worlds], ["mainland", "islands"])
      self.assertEqual([lv.name for lv in tree.regions], ["north", "south", "isles"])
      self.assertEqual([lv.name for lv in tree.subregions], ["village", "fields", "cavern", "isle", "reef"])
      self.assertEqual(tree.subregion_of["lake"].name, "fields")

   def test_no_tree(self) -> None:
      """Without "worlds": no tree, and the sources given come back unchanged."""
      w = {"maps": {"a": "a.json"}}
      self.assertIsNone(wt.load_tree(w, ["a"]))
      given = {Path("/x"): {}}
      self.assertIs(wt.resolved_sources(w, "world.json", {"a": Path("a.json")}, given, mc.load_json)[1], given)

   def test_map_in_two_subregions(self) -> None:
      """A map is in exactly one subregion."""
      w = small_world()
      w["worlds"][0]["regions"][0]["subregions"].append({"name": "t", "maps": ["a"]})
      self.refused(w, "already in subregion 's'")

   def test_map_in_none(self) -> None:
      """Every map is in a subregion."""
      w = small_world()
      w["worlds"][0]["regions"][0]["subregions"][0]["maps"] = ["a"]
      self.refused(w, "'b' are in no subregion")

   def test_unknown_map(self) -> None:
      """A subregion names only the world's maps."""
      w = small_world()
      w["worlds"][0]["regions"][0]["subregions"][0]["maps"].append("c")
      self.refused(w, "unknown map 'c'")

   def test_unknown_names_and_keys(self) -> None:
      """Unknown groups, rule keys, a rule in the wrong group, level keys."""
      self.refused(small_world(weather={"rain": True}), "unknown group 'weather'")
      self.refused(small_world(field={"music": "town"}), "unknown rule 'music'")
      self.refused(small_world(field={"location": "park"}), "unknown rule 'location'")
      w = small_world()
      w["worlds"][0]["colour"] = "red"
      self.refused(w, "unknown key(s) colour")

   def test_bad_values(self) -> None:
      """Values are checked against the world's lists and ranges."""
      self.refused(small_world(field={"tags": ["foggy"]}), "'foggy' is not one of the world's map_tags")
      self.refused(small_world(field={"can_run": "no"}), "true or false")
      self.refused(small_world(field={"darkness": 99}), "darkest")
      self.refused(small_world(field={"flight_menu": "galaxy"}), "one of all, world, region, subregion")
      self.refused(small_world(presentation={"kind": "castle"}), "not one of the world's map_kinds")
      self.refused(small_world(presentation={"location": "moon"}), "not one of the world's locations")
      self.refused(small_world(presentation={"transition": "spin"}), "one of none, fade")
      self.refused(small_world(presentation={"fade_rules": [{"to": "castle"}]}), "map_kinds")
      self.refused(small_world(encounters={"encounters": "/abs/enc.json"}), "relative to the world file")
      self.refused(small_world(battle={"rule_modules": ["two words"]}), "is not a name")

   def test_names(self) -> None:
      """Names are identifiers, unique per kind of level."""
      w = small_world()
      w["worlds"][0]["regions"][0]["subregions"][0]["name"] = "9lives"
      self.refused(w, "needs a name")
      w = small_world()
      w["worlds"][0]["regions"].append({"name": "r", "subregions": [{"name": "t"}]})
      self.refused(w, "another region is named 'r'")

   def test_labels(self) -> None:
      """Labels (the names a player sees) repeat within a kind only when the advanced configuration allows it;
      internal names stay unique either way."""
      w = fixture()
      tree = wt.load_tree(w, list(w["maps"]))
      self.assertEqual(tree.level("subregion", "reef").shown, "Coast")
      self.assertIsNone(tree.level("subregion", "village").shown)
      del w["advanced"]
      self.refused(w, "subregion 'reef' shows the same name 'Coast' as subregion 'isle'")
      w = fixture()
      w["worlds"][1]["label"] = "The Mainland"   # another kind's label may match: only one kind is compared
      w["worlds"][0]["regions"][0]["subregions"][0]["label"] = "North Shore"
      del w["advanced"]
      w["worlds"][0]["regions"][0]["subregions"][1]["label"] = "Fields"
      w["worlds"][1]["regions"][0]["subregions"][1]["label"] = "Reef"
      self.refused(w, "world 'islands' shows the same name 'The Mainland' as world 'mainland'")
      del w["worlds"][1]["label"]
      self.assertIsNotNone(wt.load_tree(w, list(w["maps"])))
      w["worlds"][0]["label"] = "  "
      self.refused(w, "label: a name to show")

   def test_advanced_block(self) -> None:
      """The advanced configuration's settings are checked; the world compiler refuses a malformed block."""
      self.assertEqual(display_names.advanced({}), {"duplicate_display_names": False})
      self.assertTrue(display_names.duplicates_allowed(fixture()))
      for bad, words in (({"advanced": []}, "an object of settings"),
                         ({"advanced": {"colour": True}}, "unknown setting(s) colour"),
                         ({"advanced": {"duplicate_display_names": "yes"}}, "true or false")):
         with self.assertRaises(display_names.AdvancedError) as e:
            display_names.advanced(bad)
         self.assertIn(words, str(e.exception))
      w = fixture()
      w["advanced"] = {"duplicate_display_names": 1}
      with self.assertRaises(mc.ManifestError) as e:
         mc.compile_world(FIXTURE, sources={FIXTURE.resolve(): w})
      self.assertIn("duplicate_display_names: true or false", str(e.exception))

   def test_location_names(self) -> None:
      """Two locations showing the same banner name: refused unless the world allows it; the keys differ."""
      w = {"locations": {"hall_1f": {"name": "Hall"}, "hall_2f": {"name": "Hall"}}}
      with self.assertRaises(lc.LocationError) as e:
         lc.compile_locations(w, FIXTURE.parent, {}, [], [])
      self.assertIn("location 'hall_2f' shows the same name 'Hall' as location 'hall_1f'", str(e.exception))
      w["advanced"] = {"duplicate_display_names": True}
      locs = lc.compile_locations(w, FIXTURE.parent, {}, [], [])
      self.assertEqual([loc["name"] for loc in locs["locations"]], ["hall_1f", "hall_2f"])

   def test_map_own_advanced_keys(self) -> None:
      """A map's own flight_menu, transition and fade_rules are checked as a level's; without a tree refused."""
      w = small_world()
      tree = wt.load_tree(w, list(w["maps"]))
      for key, value, words in (("flight_menu", "galaxy", "one of all, world, region, subregion"),
                                ("transition", "spin", "one of none, fade"),
                                ("fade_rules", [{"to": "castle"}], "map_kinds")):
         with self.assertRaises(wt.TreeError) as e:
            wt.resolve(tree, "a", {key: value})
         self.assertIn(f"map 'a' {key}", str(e.exception))
      w = fixture()
      del w["worlds"]
      lake = FIXTURE.parent / "maps" / "lake.json"
      m = json.loads(lake.read_text(encoding="utf-8"))
      del m["rule_modules"]
      for key in ("flight_menu", "transition", "fade_rules"):
         with self.assertRaises(mc.ManifestError) as e:
            mc.compile_world(FIXTURE, sources={FIXTURE.resolve(): w, lake.resolve(): m})
         self.assertIn(f"{key} needs the world's worlds tree", str(e.exception))
         del m[key]

   def test_rule_module_cap(self) -> None:
      """The cap is the runtime header's kRuleModuleBits (one setting): read from the header, any mask width."""
      self.assertEqual(wt.MAX_RULE_MODULES, wt.rule_module_bits())
      text = wt.RUNTIME_HEADER.read_text(encoding="utf-8")
      with tempfile.TemporaryDirectory() as folder:
         header = Path(folder) / "world_tree.h"
         header.write_text(text.replace("kRuleModuleBits = 32;", "kRuleModuleBits = 16;"), encoding="utf-8")
         self.assertEqual(wt.rule_module_bits(header), 16)
         header.write_text(text.replace("kRuleModuleBits = 32;", "kRuleModuleBits = 12;"), encoding="utf-8")
         with self.assertRaises(RuntimeError):
            wt.rule_module_bits(header)
      w = small_world(battle={"rule_modules": [f"m{i}" for i in range(wt.MAX_RULE_MODULES + 1)]})
      tree = wt.load_tree(w, list(w["maps"]))
      with self.assertRaises(wt.TreeError) as e:
         wt.map_module_masks(tree, {"a": {}, "b": {}})
      self.assertIn(f"at most {wt.MAX_RULE_MODULES}", str(e.exception))


class Resolution(unittest.TestCase):
   """How a map's values come from its levels."""

   @classmethod
   def setUpClass(cls) -> None:
      """Explains the fixture once."""
      cls.maps = wt.explain(FIXTURE)["maps"]

   def value(self, name: str, key: str) -> Any:
      """A map's resolved value.
      @param name  the map
      @param key   the property
      @return its value (None when nothing gives it)
      """
      got = self.maps[name]["rules"].get(key)
      return None if got is None else got[0]

   def test_nearest_wins(self) -> None:
      """One value: the map, then its subregion, region, world."""
      self.assertEqual(self.maps["village"]["rules"]["can_run"], (False, "region 'north'"))
      self.assertEqual(self.maps["lake"]["rules"]["can_run"], (True, "map"))
      self.assertEqual(self.value("village", "kind"), "town")       # its subregion's over its world's
      self.assertEqual(self.value("meadow", "kind"), "outside")     # its world's
      self.assertEqual(self.value("reef", "darkness"), 1)           # its own
      self.assertEqual(self.value("reef", "flight_menu"), "subregion")
      self.assertEqual(self.value("isle", "flight_menu"), "world")
      self.assertIsNone(self.value("cavern", "flight_menu"))

   def test_sets_join_unless_replaced(self) -> None:
      """Tags join world first; a replace drops what came before; the map may replace too."""
      self.assertEqual(self.value("village", "tags"), ["quiet"])
      self.assertEqual(self.value("meadow", "tags"), ["quiet", "wet"])
      self.assertEqual(self.value("lake", "tags"), ["quiet", "wet"])   # its own "wet" once
      self.assertEqual(self.value("cavern", "tags"), [])                # the region's [dark], then the map's []

   def test_ordered_lists(self) -> None:
      """Rule modules world -> map, each once where it first appears."""
      self.assertEqual(self.value("village", "rule_modules"), ["standard", "weather"])
      self.assertEqual(self.value("lake", "rule_modules"), ["standard", "weather", "fishing"])
      self.assertEqual(self.value("cavern", "rule_modules"), ["underground"])
      self.assertIsNone(self.value("isle", "rule_modules"))

   def test_fade_rules_nearest_first(self) -> None:
      """The region's fade rules before the world's."""
      rules = self.value("cavern", "fade_rules")
      self.assertEqual([(r["text"], src) for r, src in rules],
                       [("any -> town", "region 'south'"), ("town -> outside", "world 'mainland'")])

   def test_map_own_advanced_values(self) -> None:
      """The lake's own flight menu scope, transition and fade rule win over its levels'; its fade rule first."""
      self.assertEqual(self.maps["lake"]["rules"]["flight_menu"], ("all", "map"))
      self.assertEqual(self.value("meadow", "flight_menu"), "region")
      self.assertEqual(self.maps["lake"]["rules"]["transition"], ("wipe_v", "map"))
      rules = self.value("lake", "fade_rules")
      self.assertEqual([(r["text"], src) for r, src in rules],
                       [("any -> town", "map"), ("town -> outside", "world 'mainland'")])
      self.assertEqual(self.maps["isle"]["shown"], ["The Islands", None, "Coast"])

   def test_place(self) -> None:
      """The levels each map is in."""
      self.assertEqual((self.maps["lake"]["world"], self.maps["lake"]["region"], self.maps["lake"]["subregion"]),
                       ("mainland", "north", "fields"))


class Compiled(unittest.TestCase):
   """What the compilers make of the fixture."""

   @classmethod
   def setUpClass(cls) -> None:
      """Compiles the fixture once."""
      cls.world = mc.compile_world(FIXTURE)

   def test_maps_read_resolved(self) -> None:
      """The map compiler reads the inherited values as the maps' own."""
      maps = {mp["name"]: mp for mp in self.world["maps"]}
      self.assertEqual(maps["cavern"]["darkness"], 2)
      self.assertEqual(maps["reef"]["darkness"], 1)

   def test_warp_transitions(self) -> None:
      """The village's warps that name none take its subregion's transition; one that names its own keeps it; the
      meadow (no rule) keeps the world's default."""
      events = self.world["events"]["events"]
      self.assertEqual(events["village"]["transitions"],
                       [evc.TRANSITIONS.index("white"), evc.TRANSITIONS.index("mosaic")])
      self.assertEqual(events["meadow"]["transitions"], [evc.TRANSITION_DEFAULT])
      self.assertEqual(events["lake"]["transitions"], [evc.TRANSITIONS.index("wipe_v")])   # the lake's own

   def test_rom_tables(self) -> None:
      """The tree's tables follow the generated world; only with a tree."""
      text = mc.emit("world.json", self.world, debug_names=True)
      self.assertIn('#include "capsule/map/world_tree.h"', text)
      self.assertIn("const Tree kTree = {kMapSubregions, 6, kSubregions, 5, kRegions, 3, 2, kFades, 2, kMapModules, 4,",
                    text)
      self.assertIn("{Level::Region, 1, {255, 1, true, false}},   // south: any -> town", text)
      self.assertIn("0x0000000B,   // lake", text)   # standard | weather | fishing
      self.assertIn("const RuleModuleMask kMapModules[] = {", text)
      self.assertIn("static_assert(kRuleModuleBits == 32,", text)
      self.assertIn("const uint8_t kMapFlightMenus[] = {", text)   # the lake gives its own scope
      self.assertIn("    0,   // lake", text)
      self.assertIn("    2,   // meadow", text)                     # its region's
      self.assertIn("{2, {255, 1, true, true}},   // lake: any -> town", text)
      self.assertIn("kMapFlightMenus, kMapFades, 1};", text)

   def test_no_own_values_no_tables(self) -> None:
      """Without a map's own flight menu or fade rules the per-map tables are not emitted."""
      lake = FIXTURE.parent / "maps" / "lake.json"
      m = json.loads(lake.read_text(encoding="utf-8"))
      del m["flight_menu"], m["fade_rules"]
      text = mc.emit("world.json", mc.compile_world(FIXTURE, sources={lake.resolve(): m}))
      self.assertNotIn("kMapFlightMenus", text)
      self.assertNotIn("kMapFades", text)
      self.assertIn("nullptr, nullptr, nullptr, nullptr, nullptr, 0};", text)

   def test_ids(self) -> None:
      """world_ids.h gains the levels and the rule modules."""
      lines = wt.emit_ids(self.world["tree"])
      self.assertIn("inline constexpr uint8_t SUBREGION_FIELDS = 1;   ///< subregion 'fields'", lines)
      self.assertIn("inline constexpr uint8_t RULE_MODULE_FISHING = 3;   ///< rule module fishing", lines)
      self.assertIn("inline constexpr uint8_t NUM_WORLDS = 2;", lines)

   def test_without_tree_same_text(self) -> None:
      """The same world without its tree emits no tree and no tree header."""
      w = fixture()
      del w["worlds"]
      lake = FIXTURE.parent / "maps" / "lake.json"
      with self.assertRaises(mc.ManifestError) as e:   # a map's own tree-only keys (the lake's) need a tree
         mc.compile_world(FIXTURE, sources={FIXTURE.resolve(): w})
      self.assertIn("needs the world's worlds tree", str(e.exception))
      m = json.loads(lake.read_text(encoding="utf-8"))
      for key in wt.TREE_ONLY_MAP_KEYS:
         del m[key]
      cavern = FIXTURE.parent / "maps" / "cavern.json"   # its {"replace": []} tags: a tree's form
      c = json.loads(cavern.read_text(encoding="utf-8"))
      c["tags"] = []
      text = mc.emit("world.json", mc.compile_world(FIXTURE, sources={FIXTURE.resolve(): w, lake.resolve(): m,
                                                                      cavern.resolve(): c}))
      self.assertNotIn("world_tree", text)


class Files(unittest.TestCase):
   """A level's encounter file is rebased to each map's folder."""

   def test_encounters_rebased(self) -> None:
      """The subregion's file, relative to the world file, becomes relative to the map's file."""
      w = small_world(encounters={"encounters": "encounters/shared.json"})
      tree = wt.load_tree(w, list(w["maps"]))
      world_path = Path("/game/data/world.json")
      out = wt.resolved_map(tree, "a", {"schema": "capsule.map/2"}, Path("/game/data/maps/a.json"), world_path)
      self.assertEqual(out["encounters"], "../encounters/shared.json")
      own = wt.resolved_map(tree, "a", {"encounters": "mine.json"}, Path("/game/data/maps/a.json"), world_path)
      self.assertEqual(own["encounters"], "mine.json")

   def test_manifest_unchanged(self) -> None:
      """Resolving never changes the map manifest it reads."""
      w = small_world(field={"tags": ["dark"]})
      tree = wt.load_tree(w, list(w["maps"]))
      m = {"tags": ["wet"], "events": {"warps": [{"at": [0, 0], "to": "b"}]}}
      before = copy.deepcopy(m)
      out = wt.resolved_map(tree, "a", m, Path("/g/a.json"), Path("/g/world.json"))
      self.assertEqual(m, before)
      self.assertEqual(out["tags"], ["dark", "wet"])


class Areas(unittest.TestCase):
   """A group of maps sits under the nearest level holding all of them (bestiary areas)."""

   def test_place(self) -> None:
      """One subregion; two subregions of a region; two regions of a world; two worlds refused."""
      w = fixture()
      tree = wt.load_tree(w, list(w["maps"]))
      self.assertEqual(wt.place(tree, ["meadow", "lake"], "area").label(), "subregion 'fields'")
      self.assertEqual(wt.place(tree, ["village", "lake"], "area").label(), "region 'north'")
      self.assertEqual(wt.place(tree, ["village", "cavern"], "area").label(), "world 'mainland'")
      self.assertIsNone(wt.place(tree, [], "area"))
      with self.assertRaises(wt.TreeError) as e:
         wt.place(tree, ["village", "isle"], "area 'coast'")
      self.assertIn("span the worlds islands, mainland", str(e.exception))
      self.assertTrue(wt.within(tree.subregion_of["lake"], "region", 0))
      self.assertFalse(wt.within(tree.subregion_of["lake"], "region", 1))


class Scripts(unittest.TestCase):
   """`world(Name)`, `region(Name)`, `subregion(Name)` and the world_index / region_index / subregion_index queries."""

   def compiled(self, body: str, tree: dict[str, Any] | None) -> sc.Compiler:
      """Compiles one script with a world's tree names (or no world).
      @param body  statements
      @param tree  script_names() of the world, or None for no world
      @return the Compiler
      """
      m = {"schema": "capsule.scripts/1", "sources": ["main.cscript"]}
      comp = sc.Compiler(m, sources={"main.cscript": f"var v : u16;\nscript s {{ {body} }}"})
      comp.world_field = {"maps": [], "tree": tree} if tree is not None else None
      return comp.run()

   def test_level_refs(self) -> None:
      """A level's name is its index, the number its query answers."""
      names = wt.script_names(fixture())
      self.assertEqual(names["region"], {"north": 0, "south": 1, "isles": 2})
      comp = self.compiled("if subregion_index == subregion(reef) { var(v) = region(south); }", names)
      self.assertEqual([d.message for d in comp.errors()], [])
      plain = self.compiled("if subregion_index == 4 { var(v) = 1; }", names)
      o, n, _ = comp.result["scripts"][0]
      po, pn, _ = plain.result["scripts"][0]
      self.assertEqual(comp.result["code"][o:o + n], plain.result["code"][po:po + pn])

   def test_refusals(self) -> None:
      """An unknown level, and a level without a world."""
      names = wt.script_names(fixture())
      self.assertTrue(self.compiled("var(v) = world(moon);", names).errors())
      self.assertTrue(self.compiled("var(v) = region(north);", None).errors())

   def test_queries(self) -> None:
      """The three queries take no object."""
      for word in ("world_index", "region_index", "subregion_index"):
         self.assertIn(word, sc.QUERIES)
         self.assertFalse(sc.QUERIES[word])

   def test_world_field(self) -> None:
      """load_world_field() names the tree's levels and sees a level's escape point and darkness."""
      field = sc.load_world_field(FIXTURE)
      self.assertEqual(field["tree"]["world"], {"mainland": 0, "islands": 1})
      self.assertTrue(field["escape"])
      self.assertTrue(field["dark"])


if __name__ == "__main__":
   unittest.main()
