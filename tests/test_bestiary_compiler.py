#!/usr/bin/env python3
"""!The bestiary compiler (tools/bestiary_compiler.py, D-45) on its fixture (tests/data/bestiary): every parameter kind,
the dexes, the dex count agreement, the habitat from the fixture world's encounter tables and its overrides (D-51: its
spawn-rarity tiers from the tables' shares, and the reveal function's rules), unknown names, the map-in-no-area
warning, the save section's size and bytes, the error messages (they name the file and the entry), the ids, the
command line and the held_items function. The older save images tests/bestiary_tests.cpp loads are written here
(`--record` rewrites them; ctest compares them).
"""
from __future__ import annotations

import copy
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))

import bestiary_compiler as bc  # noqa: E402
import save_layout as sl  # noqa: E402

## The fixture's folder.
DATA = ROOT / "tests" / "data" / "bestiary"
## The fixture's bestiary and world.
MANIFEST = DATA / "bestiary.json"
WORLD = DATA / "world.json"
## A variant's path (never on disk: passed as an in-memory source).
VARIANT = DATA / "variant.json"
## The Starter's battle manifest (the fixture world's species).
BATTLE = ROOT / "samples" / "starter" / "battle.json"
## Rewrite the recorded images instead of comparing them.
RECORD = "--record" in sys.argv
if RECORD:
   sys.argv.remove("--record")

JsonDict = dict[str, Any]


def fixture() -> JsonDict:
   """!The fixture manifest, parsed.
   @return a fresh copy
   """
   return json.loads(MANIFEST.read_text(encoding="utf-8"))


def compile_variant(data: JsonDict, **kw: Any) -> dict[str, Any]:
   """!Compiles an edited manifest (with the fixture's world unless kw says otherwise).
   @param data  the manifest
   @param kw    compile_bestiary() keywords
   @return its result
   """
   kw.setdefault("world", WORLD)
   return bc.compile_bestiary(VARIANT, sources={VARIANT.resolve(): data}, **kw)


def param(data: JsonDict, name: str) -> JsonDict:
   """!One of a manifest's parameters.
   @param data  the manifest
   @param name  its name
   @return it (editable)
   """
   return next(p for p in data["parameters"] if p["name"] == name)


def entry_of(b: dict[str, Any], key: str) -> int:
   """!An entry's index (its number - 1).
   @param b    compile result
   @param key  its key
   @return the index
   """
   return [e["key"] for e in b["entries"]].index(key)


def value(b: dict[str, Any], name: str, key: str) -> Any:
   """!An entry's compiled value.
   @param b     compile result
   @param name  the parameter
   @param key   the entry
   @return the value
   """
   k = [p["name"] for p in b["params"]].index(name)
   return b["values"][k][entry_of(b, key)]


class FixtureTests(unittest.TestCase):
   """!The fixture compiled."""

   @classmethod
   def setUpClass(cls) -> None:
      """!Compiles it once."""
      cls.b = bc.compile_bestiary(MANIFEST, world=WORLD)

   def test_entries_and_species(self) -> None:
      """!Entries in order, a species twice (a form), species indices from the battle manifest."""
      b = self.b
      self.assertEqual([e["key"] for e in b["entries"]][:2], ["sproutle", "duskowl"])
      self.assertEqual(b["species"][0], b["species"][entry_of(b, "sproutle_bloom")])
      self.assertEqual(b["species_names"][b["species"][1]], "Duskowl")

   def test_dexes(self) -> None:
      """!"all" keeps every entry in order (no table); a list numbers its entries 1 to M."""
      national, valley = self.b["dexes"]
      self.assertIsNone(national["entries"])
      self.assertEqual(valley["entries"], [2, 1, 3])

   def test_kinds(self) -> None:
      """!Every kind's value and default; widths follow the ranges."""
      b = self.b
      codes = value(b, "category", "sproutle")
      self.assertEqual(bytes(codes[:-1]), b"Seed")
      self.assertEqual(value(b, "category", "voltmink"), [0xFF])   # the default: an empty text
      self.assertEqual(value(b, "height", "duskowl"), 12)
      self.assertEqual(value(b, "weight", "duskowl"), 10)          # the declared default
      self.assertEqual(value(b, "color", "tidepup"), 2)
      self.assertEqual(value(b, "marks", "duskowl"), 0b11)
      self.assertEqual(value(b, "rival", "sproutle"), b["species"][1])
      self.assertEqual(value(b, "rival", "duskowl"), bc.NO_VALUE)
      self.assertEqual(value(b, "home", "tidepup"), 1)
      self.assertEqual(value(b, "home", "duskowl"), bc.NO_VALUE)
      self.assertEqual(value(b, "sizes", "sproutle"), [3, 5, 7])
      by = {p["name"]: p for p in b["params"]}
      self.assertEqual((by["height"]["bytes"], by["color"]["bytes"], by["marks"]["bytes"]), (2, 1, 1))
      self.assertEqual((by["temper"]["bytes"], by["temper"]["signed"]), (1, True))
      self.assertEqual(by["sizes"]["bytes"], 1)

   def test_habitat(self) -> None:
      """!Areas from the tables: methods merged, conditions every appearance requires; then the overrides."""
      b = self.b
      h = b["habitat"]
      walk, swim, lure = (1 << k for k in range(3))
      night, rain = 1, 2
      meadow, pond, heights, cave = range(4)
      self.assertEqual(h["records"][entry_of(b, "sproutle")], [(meadow, walk, 0)])
      # Duskowl: night in the east, night and rain in the west: night; the cave at night too
      self.assertEqual(h["records"][entry_of(b, "duskowl")], [(meadow, walk, night), (cave, walk, night)])
      # Tidepup: swimming needs nothing, the lure needs rain: nothing every time
      self.assertEqual(h["records"][entry_of(b, "tidepup")], [(pond, swim | lure, 0)])
      # Voltmink: the tables put it in the pond too; its override removes it
      self.assertEqual(h["computed"][entry_of(b, "voltmink")], [(meadow, walk, rain), (pond, lure, rain)])
      self.assertEqual(h["records"][entry_of(b, "voltmink")], [(meadow, walk, rain)])
      self.assertEqual(h["records"][entry_of(b, "glimmet")], [(heights, 0, 0)])   # added
      self.assertTrue(h["hidden"][entry_of(b, "clodbun")])
      self.assertEqual(h["computed"][entry_of(b, "clodbun")], [(cave, walk, 0)])   # what hiding hides
      self.assertEqual(h["records"][entry_of(b, "clodbun")], [])
      self.assertEqual(h["methods"], ["walk", "swim", "lure"])
      self.assertEqual(h["conditions"], ["night", "rain"])

   def test_map_in_no_area_warns(self) -> None:
      """!A map with tables in no area: a warning naming the file and the map; its species are left out. The house
      (no tables) in no area is no warning."""
      self.assertEqual(self.b["warnings"], [])
      d = fixture()
      d["areas"].pop()   # the cave
      b = compile_variant(d)
      self.assertEqual(len(b["warnings"]), 1)
      self.assertIn("variant.json: warning: map 'cave'", b["warnings"][0])
      self.assertEqual(b["habitat"]["computed"][entry_of(b, "clodbun")], [])   # the cave was its only map

   def test_save_section(self) -> None:
      """!The section: head 3, 5 per save parameter, then every entry's values (defeated 2 bytes, temper 1, D-52 the
      research's sightings and strikes 1 each)."""
      n = len(self.b["entries"])
      self.assertEqual(bc.save_section_bytes(self.b), 3 + 4 * 5 + n * (2 + 1 + 1 + 1))
      self.assertEqual(self.b["save_bytes"], n * 5)
      layout = bc.save_layout(MANIFEST)   # the manifest alone gives the same
      self.assertEqual(bc.save_section_bytes(layout), bc.save_section_bytes(self.b))
      payload = bc.save_payload(self.b)
      self.assertEqual(len(payload), bc.save_section_bytes(self.b))
      self.assertEqual(payload[-1 - 2 * n], 0xFF)   # temper's default -1, one byte (then sightings and strikes)

   def test_save_layout_tool(self) -> None:
      """!tools/save_layout.py adds the Bestiary section when the project names a bestiary."""
      r = sl.layout(BATTLE, bestiary=MANIFEST)
      self.assertEqual(r["sections"]["bestiary"], bc.save_section_bytes(self.b))
      self.assertNotIn("bestiary", sl.layout(BATTLE)["sections"])
      self.assertEqual(sl.SECTIONS.index("bestiary"), len(sl.SECTIONS) - 1)

   def test_emitters(self) -> None:
      """!The source defines data(); the ids name parameters, choices, flags, dexes, areas and entries."""
      cpp = bc.emit_cpp(self.b, debug_names=True)
      self.assertIn("const capsule::bestiary::Data* capsule::bestiary::data()", cpp)
      self.assertIn("CAPSULE_EWRAM_BSS uint8_t g_save[35];", cpp)
      self.assertIn("kEntryNames", cpp)
      self.assertNotIn("kEntryNames", bc.emit_cpp(self.b))
      ids = bc.emit_ids(self.b)
      for name in ("BESTIARY_PARAM_TEMPER = 9", "BESTIARY_CHOICE_COLOR_BLUE = 2", "BESTIARY_FLAG_MARKS_GLOWS = 1",
                   "BESTIARY_DEX_VALLEY = 1", "BESTIARY_AREA_HEIGHTS = 2", "BESTIARY_AREA_CAVE = 3",
                   "BESTIARY_ENTRY_CLODBUN = 7", "NUM_BESTIARY_ENTRIES = 7"):
         self.assertIn(name, ids)

   def test_sizes_and_usage(self) -> None:
      """!The summary names the ROM, RAM and save bytes; the usage record holds them."""
      size = bc.sizes(self.b, bc.layout(self.b))
      self.assertEqual(size["ram"], 35)
      self.assertEqual(size["save"], 58)
      self.assertIn("ROM", bc.summary(self.b, size))
      used = bc.bestiary_usage(self.b, size)
      self.assertEqual(used["bestiary.bytes"]["save"], 58)
      self.assertEqual(used["bestiary.feature"]["habitat"], 1)
      self.assertEqual(used["bestiary.feature"]["save_number"], 4)


class KindTests(unittest.TestCase):
   """!Each kind's rules."""

   def check_error(self, data: JsonDict, *words: str, **kw: Any) -> None:
      """!Compiling fails with a message holding the file's name and every word.
      @param data   the manifest
      @param words  what the message says
      @param kw     compile_bestiary() keywords
      """
      with self.assertRaises(bc.ManifestError) as cm:
         compile_variant(data, **kw)
      text = str(cm.exception)
      self.assertIn("variant.json", text)
      for w in words:
         self.assertIn(w, text)

   def test_number(self) -> None:
      """!A value past the range, a range past the bits; a negative min makes it signed; bits alone give the range."""
      d = fixture()
      d["values"]["sproutle"]["weight"] = 10000
      self.check_error(d, "entry 'sproutle'", "weight", "1 to 9999")
      d = fixture()
      param(d, "height")["max"] = 70000
      self.check_error(d, "parameter 'height'", "16 bits")
      d = fixture()
      param(d, "height").update(bits=4, min=-8, max=7)
      d["values"]["sproutle"]["height"] = -8
      d["values"]["duskowl"]["height"] = 7
      b = compile_variant(d)
      self.assertEqual(value(b, "height", "sproutle"), -8)
      d = fixture()
      param(d, "height").update(bits=40)
      self.check_error(d, "bits", "1 to 32")

   def test_text(self) -> None:
      """!At most max characters; a character the code page lacks; text is ROM only."""
      d = fixture()
      d["values"]["duskowl"]["category"] = "Night Owl Cat"
      self.check_error(d, "entry 'duskowl'", "13 characters", "at most 12")
      d = fixture()
      d["values"]["duskowl"]["category"] = "Owl\u2603"
      self.check_error(d, "entry 'duskowl'")
      d = fixture()
      param(d, "category")["storage"] = "save"
      self.check_error(d, "parameter 'category'", "ROM data")

   def test_choice_flags_species_area(self) -> None:
      """!Unknown names of each kind name the entry and list what is known."""
      for name, bad, word in (("color", "red", "unknown choice 'red'"), ("marks", ["stripes"], "unknown flag"),
                              ("rival", "Nobody", "unknown species"), ("home", "volcano", "unknown area 'volcano'")):
         with self.subTest(name=name):
            d = fixture()
            d["values"]["sproutle"][name] = bad
            self.check_error(d, "entry 'sproutle'", word)

   def test_species_needs_battle(self) -> None:
      """!Without a battle manifest (no world names one either) a species is refused."""
      d = fixture()
      d["functions"] = []
      for v in d["values"].values():
         v.pop("habitat", None)
      for e in d["entries"]:
         e.pop("species")
      self.check_error(d, "no battle manifest", world=None)
      d["parameters"] = [p for p in d["parameters"] if p["kind"] != "species"]
      d["values"]["sproutle"].pop("rival")
      b = compile_variant(d, world=None)   # without species and the habitat, no world or battle is needed
      self.assertEqual(b["species"], [bc.NO_VALUE] * len(d["entries"]))

   def test_list(self) -> None:
      """!At most length items; items follow their kind; a list of texts and a saved list are refused."""
      d = fixture()
      d["values"]["sproutle"]["sizes"] = [1, 2, 3, 4]
      self.check_error(d, "entry 'sproutle'", "up to 3 values")
      d = fixture()
      d["values"]["sproutle"]["sizes"] = [300]
      self.check_error(d, "sizes[0]", "0 to 255")
      d = fixture()
      d["parameters"].append({"name": "notes", "kind": "list", "of": "text"})
      self.check_error(d, "parameter 'notes'", "items' kind")
      d = fixture()
      d["parameters"].append({"name": "areas_seen", "kind": "list", "of": "area", "storage": "save"})
      self.check_error(d, "parameter 'areas_seen'", "ROM data")
      d = fixture()
      d["parameters"].append({"name": "haunts", "kind": "list", "of": "area", "length": 2})
      d["values"]["duskowl"]["haunts"] = ["pond", "meadow"]
      self.assertEqual(value(compile_variant(d), "haunts", "duskowl"), [1, 0])

   def test_save_parameters(self) -> None:
      """!A save parameter's values come from play; its kinds are scalars; its flags fit a write's range."""
      d = fixture()
      d["values"]["sproutle"]["defeated"] = 3
      self.check_error(d, "entry 'sproutle'", "save parameter")
      d = fixture()
      d["parameters"].append({"name": "seen_marks", "kind": "flags", "storage": "save",
                              "flags": [f"f{k}" for k in range(32)]})
      self.check_error(d, "parameter 'seen_marks'", "31 flags")
      d = fixture()
      d["parameters"] = [p for p in d["parameters"] if p.get("storage") != "save"]
      d["functions"] = d["functions"][:1]   # the reveal function counts defeats, the research's tasks count
      b = compile_variant(d)
      self.assertEqual(bc.save_section_bytes(b), 0)
      self.assertEqual(bc.save_payload(b), b"")
      self.assertNotIn("g_save", bc.emit_cpp(b))


class NameTests(unittest.TestCase):
   """!Unknown and repeated names, and the outline."""

   def check_error(self, data: JsonDict, *words: str, **kw: Any) -> None:
      """!Compiling fails with a message holding the file's name and every word.
      @param data   the manifest
      @param words  what the message says
      @param kw     compile_bestiary() keywords
      """
      KindTests.check_error(self, data, *words, **kw)   # type: ignore[arg-type]

   def test_unknown_names(self) -> None:
      """!An unknown parameter, entry, key, kind, function kind or map."""
      d = fixture()
      d["values"]["sproutle"]["shine"] = 1
      self.check_error(d, "entry 'sproutle'", "unknown parameter 'shine'")
      d = fixture()
      d["values"]["nobody"] = {}
      self.check_error(d, "unknown entry 'nobody'")
      d = fixture()
      param(d, "height")["unit"] = "cm"
      self.check_error(d, "parameters[1]", "unknown key(s) unit")
      d = fixture()
      param(d, "height")["kind"] = "real"
      self.check_error(d, "kind must be one of")
      d = fixture()
      d["functions"][0]["kind"] = "census"
      self.check_error(d, "functions[0]", "habitat, reveal")
      d = fixture()
      d["areas"][1]["maps"] = ["lake"]
      self.check_error(d, "areas[1] (pond)", "unknown map 'lake'")
      d = fixture()
      d["schema"] = "capsule.bestiary/2"
      self.check_error(d, "schema")

   def test_repeated_names(self) -> None:
      """!Entries, parameters, areas and dexes are unique; a dex lists an entry once."""
      for edit, words in (
            (lambda d: d["entries"].append({"key": "duskowl"}), ("entries[7]", "'duskowl' given twice")),
            (lambda d: d["parameters"].append({"name": "color", "kind": "number"}), ("'color' given twice",)),
            (lambda d: d["areas"].append({"name": "pond"}), ("'pond' given twice",)),
            (lambda d: d["dexes"][1]["entries"].append("sproutle"), ("dexes[1] (valley)", "listed twice")),
            (lambda d: d["dexes"][1]["entries"].append("ghost"), ("unknown entry 'ghost'",)),
            (lambda d: d["functions"].append({"name": "range", "kind": "habitat"}), ("at most one habitat",))):
         with self.subTest(words=words):
            d = fixture()
            edit(d)
            self.check_error(d, *words)

   def test_default_dex(self) -> None:
      """!Without "dexes" one dex numbers every entry."""
      d = fixture()
      del d["dexes"]
      b = compile_variant(d)
      self.assertEqual(b["dexes"], [{"name": "all", "entries": None, "scope": None}])

   def test_dex_count_agreement(self) -> None:
      """!The project's dex count must equal the entries."""
      d = fixture()
      self.check_error(d, "dex has 19 entries", "bestiary has 7", dex_entries=19)
      self.assertEqual(len(compile_variant(d, dex_entries=7)["entries"]), 7)

   def test_identifiers(self) -> None:
      """!Two names giving one identifier are refused."""
      d = fixture()
      d["areas"].append({"name": "Heights!"})
      b = compile_variant(d)
      with self.assertRaises(bc.ManifestError) as cm:
         bc.emit_ids(b)
      self.assertIn("BESTIARY_AREA_HEIGHTS", str(cm.exception))


class OverrideTests(unittest.TestCase):
   """!The habitat's overrides."""

   def check_error(self, data: JsonDict, *words: str, **kw: Any) -> None:
      """!Compiling fails with a message holding the file's name and every word.
      @param data   the manifest
      @param words  what the message says
      @param kw     compile_bestiary() keywords
      """
      KindTests.check_error(self, data, *words, **kw)   # type: ignore[arg-type]

   def test_override_errors(self) -> None:
      """!An unknown area, an area added and removed, a bad key, an override without the function."""
      d = fixture()
      d["values"]["glimmet"]["habitat"] = {"add": ["moon"]}
      self.check_error(d, "entry 'glimmet' habitat add", "unknown area 'moon'")
      d = fixture()
      d["values"]["glimmet"]["habitat"] = {"add": ["pond"], "remove": ["pond"]}
      self.check_error(d, "entry 'glimmet'", "added and removed")
      d = fixture()
      d["values"]["glimmet"]["habitat"] = {"only": ["pond"]}
      self.check_error(d, "entry 'glimmet' habitat", "unknown key(s) only")
      d = fixture()
      d["functions"] = []
      self.check_error(d, "entry 'voltmink'", "unknown parameter 'habitat'")

   def test_added_and_hidden(self) -> None:
      """!Adding a listed area keeps its methods; hiding drops every record."""
      d = fixture()
      d["values"]["sproutle"]["habitat"] = {"add": ["meadow", "pond"]}
      d["values"]["duskowl"]["habitat"] = {"hidden": True}
      b = compile_variant(d)
      self.assertEqual(b["habitat"]["records"][0], [(0, 1, 0), (1, 0, 0)])
      self.assertEqual(b["habitat"]["records"][1], [])

   def test_habitat_needs_world(self) -> None:
      """!The habitat function reads the world: without one it is refused."""
      KindTests.check_error(self, fixture(), "names no world", world=None, battle=BATTLE)   # type: ignore[arg-type]

   def test_area_maps_need_no_world_without_habitat(self) -> None:
      """!Without the habitat function, areas are names only (an area parameter's values); maps are not checked."""
      d = fixture()
      d["functions"] = []
      for v in d["values"].values():
         v.pop("habitat", None)
      b = compile_variant(d, world=None, battle=BATTLE)
      self.assertIsNone(b["habitat"])
      self.assertEqual(b["warnings"], [])


class TierTests(unittest.TestCase):
   """!D-51: spawn-rarity tiers on the habitat's records."""

   def check_error(self, data: JsonDict, *words: str, **kw: Any) -> None:
      """!Compiling fails with a message holding the file's name and every word.
      @param data   the manifest
      @param words  what the message says
      @param kw     compile_bestiary() keywords
      """
      KindTests.check_error(self, data, *words, **kw)   # type: ignore[arg-type]

   def test_shares(self) -> None:
      """!A share is the best over the condition sets the table's entries require (each the only ones active)."""
      #  meadow_west: Sproutle 50, Voltmink 20 (rain), Duskowl 30 (night and rain)
      sp, volt, dusk = 0, 1, 2
      table = ((sp, 1, 1, 50, 0, 0, ()), (volt, 1, 1, 20, 2, 0, ()), (dusk, 1, 1, 30, 3, 0, ()))
      shares = bc.table_shares(table)
      self.assertEqual(shares[sp], 1)                       # nothing active: it alone
      self.assertEqual(shares[volt], bc.Fraction(20, 70))   # rain: Sproutle and Voltmink
      self.assertEqual(shares[dusk], bc.Fraction(30, 100))  # night and rain: all three
      # an exclusion leaves the species out where its condition is active
      table = ((sp, 1, 1, 60, 0, 1, ()), (dusk, 1, 1, 40, 1, 0, ()))
      self.assertEqual(bc.table_shares(table), {sp: 1, dusk: 1})
      # one species twice in a table: its weights add up
      table = ((sp, 1, 1, 1, 0, 0, ()), (sp, 2, 2, 1, 0, 0, ()), (dusk, 1, 1, 2, 0, 0, ()))
      self.assertEqual(bc.table_shares(table)[sp], bc.Fraction(1, 2))

   def test_fixture_tiers(self) -> None:
      """!The fixture's tiers (common 60%, uncommon 3/10, rare 0) on its records, method by method."""
      b = bc.compile_bestiary(MANIFEST, world=WORLD)
      h = b["habitat"]
      common, uncommon, rare = range(3)
      self.assertEqual(h["tier_names"], ["common", "uncommon", "rare"])
      self.assertEqual(h["tiers"][entry_of(b, "sproutle")], [(common,)])
      # Duskowl: the meadow's best table (the east, alone at night) and the cave (half at night)
      self.assertEqual(h["shares"][entry_of(b, "duskowl")], [(1,), (bc.Fraction(1, 2),)])
      self.assertEqual(h["tiers"][entry_of(b, "duskowl")], [(common,), (uncommon,)])
      # Tidepup: swim alone, the lure 3 of 4 in the rain: one tier per method
      self.assertEqual(h["tiers"][entry_of(b, "tidepup")], [(common, common)])
      self.assertEqual(h["tiers"][entry_of(b, "voltmink")], [(rare,)])   # 2/7: below 3/10
      self.assertEqual(h["tiers"][entry_of(b, "glimmet")], [()])         # added: no tier
      self.assertEqual(h["tiers"][entry_of(b, "clodbun")], [])           # hidden
      self.assertEqual(h["computed_tiers"][entry_of(b, "clodbun")], [(common,)])        # what hiding hides
      self.assertEqual(h["computed_tiers"][entry_of(b, "voltmink")], [(rare,), (rare,)])   # the pond (1 of 4) taken out
      cpp = bc.emit_cpp(b)
      self.assertIn("constexpr Tiers kTiers = {kTierValues, kTierFirst, 3,", cpp)
      self.assertIn("kHabitat = {kRecords, kFirst, kHidden, &kTiers};", cpp)
      ids = bc.emit_ids(b)
      for name in ("BESTIARY_TIER_HABITAT_COMMON = 0", "BESTIARY_TIER_HABITAT_RARE = 2", "NUM_BESTIARY_TIERS = 3",
                   "BESTIARY_FUNCTION_HABITAT = 128", "BESTIARY_FUNCTION_REVEAL = 129"):
         self.assertIn(name, ids)
      used = bc.bestiary_usage(b, bc.sizes(b, bc.layout(b)))
      self.assertEqual(used["bestiary.feature"]["tiers"], 3)

   def test_no_tiers(self) -> None:
      """!Without tiers the records have none and the ROM holds no tier table (the size falls by exactly it)."""
      d = fixture()
      d["functions"][0].pop("tiers")
      b = compile_variant(d)
      self.assertEqual(b["habitat"]["tier_names"], [])
      self.assertEqual(b["habitat"]["tiers"][entry_of(b, "tidepup")], [()])
      self.assertEqual(len(b["habitat"]["shares"][entry_of(b, "tidepup")][0]), 2)   # shares are still computed
      cpp = bc.emit_cpp(b)
      self.assertNotIn("kTiers", cpp)
      self.assertIn("kHabitat = {kRecords, kFirst, kHidden, nullptr};", cpp)
      self.assertIn("NUM_BESTIARY_TIERS = 0", bc.emit_ids(b))
      with_tiers = bc.compile_bestiary(MANIFEST, world=WORLD)
      n = len(b["entries"])
      values = sum(len(t) for ts in with_tiers["habitat"]["tiers"] for t in ts)
      self.assertEqual(bc.sizes(with_tiers, bc.layout(with_tiers))["rom"] - bc.sizes(b, bc.layout(b))["rom"],
                       bc.TIERS_STRUCT_BYTES + values + (n + 1) * 2)

   def test_tier_of(self) -> None:
      """!The first tier whose min the share reaches; below every min, the last."""
      tiers = bc.compile_tiers([{"name": "a", "min": "50%"}, {"name": "b", "min": 0.25}], "t")
      self.assertEqual([bc.tier_of(bc.Fraction(x, 100), tiers) for x in (100, 50, 49, 25, 10)], [0, 0, 1, 1, 1])
      self.assertEqual(bc.compile_tiers(None, "t"), [])

   def test_tier_errors(self) -> None:
      """!Mins must fall, stay within the table and parse; names are unique; keys known."""
      for tiers, words in (([{"name": "a", "min": "10%"}, {"name": "b", "min": "20%"}], ("(b)", "below")),
                           ([{"name": "a", "min": "3/2"}], ("above the whole table",)),
                           ([{"name": "a"}], ("needs a min",)),
                           ([{"name": "a", "min": "often"}], ("expected a number",)),
                           ([{"name": "a", "min": 1}, {"name": "a", "min": 0}], ("given twice",)),
                           ([{"name": "a", "min": 1, "odds": 2}], ("unknown key(s) odds",)),
                           ([], ("1 to 32 tiers",))):
         d = fixture()
         d["functions"][0]["tiers"] = tiers
         with self.subTest(tiers=tiers):
            self.check_error(d, "tiers", *words)


class RevealTests(unittest.TestCase):
   """!D-51: the reveal function's rules."""

   def check_error(self, data: JsonDict, *words: str, **kw: Any) -> None:
      """!Compiling fails with a message holding the file's name and every word.
      @param data   the manifest
      @param words  what the message says
      @param kw     compile_bestiary() keywords
      """
      KindTests.check_error(self, data, *words, **kw)   # type: ignore[arg-type]

   def test_rules(self) -> None:
      """!The fixture's rules: subjects as ids (functions from 0x80), conditions as (kind, param, least)."""
      b = bc.compile_bestiary(MANIFEST, world=WORLD)
      rules = b["reveal"]["rules"]
      ids = {p["name"]: k for k, p in enumerate(b["params"])}
      self.assertEqual(rules[0]["subjects"], [ids["category"], bc.FUNCTION_SUBJECT])
      self.assertEqual(rules[0]["when"], [(0, 0, 0)])
      self.assertEqual(rules[2]["when"], [(1, 0, 0), (2, ids["defeated"], 3)])
      cpp = bc.emit_cpp(b)
      self.assertIn("RevealWhen::AtLeast", cpp)
      self.assertIn("constexpr Reveal kReveal = {kRevealRules, kRevealTests, 7, 0};", cpp)
      size = bc.sizes(b, bc.layout(b))
      self.assertEqual(bc.bestiary_usage(b, size)["bestiary.feature"]["reveal_rules"], 5)

   def test_shown(self) -> None:
      """!reveal_shown(): unnamed always; seen covers caught; rules for one subject are alternatives."""
      b = bc.compile_bestiary(MANIFEST, world=WORLD)
      rules = b["reveal"]["rules"]
      ids = {p["name"]: k for k, p in enumerate(b["params"])}
      d = ids["defeated"]
      self.assertTrue(bc.reveal_shown(rules, ids["marks"], False, False))      # no rule names it
      self.assertFalse(bc.reveal_shown(rules, ids["category"], False, False))
      self.assertTrue(bc.reveal_shown(rules, ids["category"], True, False))
      self.assertTrue(bc.reveal_shown(rules, ids["category"], False, True))    # caught counts as seen
      self.assertFalse(bc.reveal_shown(rules, bc.FUNCTION_SUBJECT, False, False))   # the habitat
      self.assertFalse(bc.reveal_shown(rules, ids["height"], True, False))
      self.assertFalse(bc.reveal_shown(rules, ids["sizes"], True, True, {d: 2}))
      self.assertTrue(bc.reveal_shown(rules, ids["sizes"], True, True, {d: 3}))
      self.assertTrue(bc.reveal_shown(rules, ids["sizes"], False, False, {d: 10}))   # the second rule

   def test_reveal_errors(self) -> None:
      """!Unknown names, a counter that is not a save number, itself as a subject, a bad when, two reveals."""
      cases = (
         ([{"params": ["moon"], "when": "seen"}], ("unknown parameter or function 'moon'",)),
         ([{"params": ["reveal"], "when": "seen"}], ("unknown parameter or function 'reveal'",)),
         ([{"params": ["height"], "when": {"param": "height", "at_least": 1}}], ("save number parameter",)),
         ([{"params": ["height"], "when": {"param": "defeated", "at_least": "x"}}], ("at_least",)),
         ([{"params": ["height"], "when": "heard"}], ("\"seen\", \"caught\"",)),
         ([{"params": ["height"]}], ("needs a when",)),
         ([{"params": [], "when": "seen"}], ("params lists",)),
         ([{"params": ["height"], "when": [], "x": 1}], ("unknown key(s) x",)),
         ([{"params": ["height"], "when": []}], ("1 to 255 conditions",)),
         ({"params": ["height"]}, ("a list of",)),
      )
      for rules, words in cases:
         d = fixture()
         d["functions"][1]["rules"] = rules
         with self.subTest(rules=rules):
            self.check_error(d, "function 'reveal' rules", *words)
      d = fixture()
      d["functions"].append({"name": "reveal2", "kind": "reveal", "rules": []})
      self.check_error(d, "at most one reveal function")
      d = fixture()
      d["values"]["sproutle"]["reveal"] = 1
      self.check_error(d, "'reveal' is a function that takes no per-entry value")
      d = fixture()
      d["functions"][1]["tiers"] = []
      self.check_error(d, "unknown key(s) tiers")

   def test_no_reveal(self) -> None:
      """!Without a reveal function: Data::reveal is nullptr."""
      d = fixture()
      d["functions"] = [f for f in d["functions"] if f["kind"] != "reveal"]
      b = compile_variant(d)
      self.assertIsNone(b["reveal"])
      self.assertIn("&kHabitat, nullptr, nullptr};", bc.emit_cpp(b))


class ResearchTests(unittest.TestCase):
   """!D-52: the research function: tasks (an event, a counter, steps, points, a move, entries) and levels."""

   def check_error(self, data: JsonDict, *words: str, **kw: Any) -> None:
      """!Compiling fails with a message holding the file's name and every word.
      @param data   the manifest
      @param words  what the message says
      @param kw     compile_bestiary() keywords
      """
      KindTests.check_error(self, data, *words, **kw)   # type: ignore[arg-type]

   def test_fixture(self) -> None:
      """!The fixture's three tasks: their events, counters, steps and points, the move, the entries; the levels."""
      b = bc.compile_bestiary(MANIFEST, world=WORLD)
      r = b["research"]
      ids = {p["name"]: k for k, p in enumerate(b["params"])}
      defeats, sightings, strikes = r["tasks"]
      self.assertEqual((defeats["event"], defeats["counter"], defeats["move"], defeats["entries"]),
                       (bc.TASK_EVENTS.index("defeated"), ids["defeated"], None, None))
      self.assertEqual(defeats["steps"], [(1, 10), (3, 10), (10, 10)])
      self.assertEqual(sightings["steps"], [(2, 5), (5, 15)])
      self.assertEqual((strikes["move"], strikes["move_name"]), (0, "Strike"))   # the Starter's first move
      self.assertEqual(strikes["entries"], [entry_of(b, "sproutle"), entry_of(b, "duskowl")])
      self.assertEqual(r["levels"], [10, 30, 60])
      ids_h = bc.emit_ids(b)
      for name in ("BESTIARY_TASK_STRIKES = 2", "NUM_BESTIARY_TASKS = 3", "NUM_BESTIARY_RESEARCH_LEVELS = 3",
                   "BESTIARY_FUNCTION_RESEARCH = 130"):
         self.assertIn(name, ids_h)
      cpp = bc.emit_cpp(b)
      self.assertIn("{0x0000, 5, 0, 2, TaskEvent::MoveUsed, 11, 1, {0}},", cpp)
      self.assertIn("capsule::bestiary::research_data()", cpp)
      self.assertIn("{2, RevealWhen::ResearchLevel, 0, {0, 0}},", cpp)
      size = bc.sizes(b, bc.layout(b))
      self.assertEqual(bc.bestiary_usage(b, size)["bestiary.feature"]["research_tasks"], 3)
      self.assertIn(", research tasks 3;", bc.summary(b, size))

   def test_points_and_levels(self) -> None:
      """!task_steps(), research_points() and research_level() as the engine counts them; a task of other entries
      gives nothing; the research level in a reveal rule."""
      b = bc.compile_bestiary(MANIFEST, world=WORLD)
      r = b["research"]
      ids = {p["name"]: k for k, p in enumerate(b["params"])}
      counters = {ids["defeated"]: 3, ids["sightings"]: 4, ids["strikes"]: 1}
      sproutle, tidepup = entry_of(b, "sproutle"), entry_of(b, "tidepup")
      self.assertEqual(bc.task_steps(r, 0, sproutle, counters), 2)
      self.assertEqual(bc.task_steps(r, 1, sproutle, counters), 1)
      self.assertEqual(bc.task_steps(r, 2, tidepup, counters), 0)   # not one of tidepup's tasks
      self.assertEqual(bc.research_points(r, sproutle, counters), 20 + 5 + 20)
      self.assertEqual(bc.research_points(r, tidepup, counters), 25)
      self.assertEqual(bc.research_points(r, sproutle, {}), 0)
      self.assertEqual([bc.research_level(r, n) for n in (0, 9, 10, 45, 60, 1000)], [0, 0, 1, 2, 3, 3])
      rules = b["reveal"]["rules"]
      self.assertFalse(bc.reveal_shown(rules, ids["color"], True, True, research_level=1))
      self.assertTrue(bc.reveal_shown(rules, ids["color"], False, False, research_level=2))

   def test_shared_counters(self) -> None:
      """!Two tasks share a counter only on different entries."""
      d = fixture()
      tasks = d["functions"][2]["tasks"]
      tasks.append({"name": "again", "event": "recruited", "counter": "strikes", "steps": [1], "points": 1,
                    "entries": ["tidepup"]})
      b = compile_variant(d)
      self.assertEqual(b["research"]["tasks"][3]["entries"], [entry_of(b, "tidepup")])
      tasks[3]["entries"] = ["duskowl"]
      self.check_error(d, "share the counter 'strikes' on entry 'duskowl'")
      del tasks[3]["entries"]
      self.check_error(d, "share the counter 'strikes'")

   def test_errors(self) -> None:
      """!A bad event, counter, move, steps, points, entries or levels; one research function; no values."""
      base = {"name": "t", "event": "seen", "counter": "sightings", "steps": [1, 2], "points": 1}
      cases = (
         ({"event": "heard"}, "event is one of"),
         ({"counter": "height"}, "counter names a save number parameter"),
         ({"counter": "temper", "steps": [1]}, None),   # a signed counter is a number too
         ({"move": "Strike"}, "move filters a move_used task only"),
         ({"event": "move_used", "move": "Nothing"}, "unknown move 'Nothing'"),
         ({"steps": [2, 2]}, "steps must rise"),
         ({"steps": [0]}, "steps[0]"),
         ({"steps": [300]}, "reaches 255"),
         ({"steps": []}, "steps lists 1 to 255"),
         ({"points": [1]}, "one number per step (2)"),
         ({"points": -1}, "points"),
         ({"entries": ["nobody"]}, "unknown entry 'nobody'"),
         ({"entries": []}, "entries lists entry keys"),
         ({"x": 1}, "unknown key(s) x"),
      )
      for change, words in cases:
         d = fixture()
         d["functions"][2]["tasks"] = [{**base, **change}]
         with self.subTest(change=change):
            if words is None:
               compile_variant(d)
            else:
               self.check_error(d, "function 'research'", words)
      for levels, words in (({}, "levels lists"), ([10, 10], "levels must rise"), ([0], "levels[0]")):
         d = fixture()
         d["functions"][2]["levels"] = levels
         with self.subTest(levels=levels):
            self.check_error(d, "function 'research'", words)
      d = fixture()
      d["functions"][2]["tasks"] = {}
      self.check_error(d, "tasks lists up to")
      d = fixture()   # no tasks and no levels yet: a research being written (level 0, nothing raised)
      d["functions"][2] = {"name": "research", "kind": "research"}
      d["functions"][1]["rules"].pop()
      b = compile_variant(d)
      self.assertEqual((b["research"]["tasks"], b["research"]["levels"]), ([], []))
      self.assertIn("{kResearchTasks, kResearchSteps, kResearchEntries, kResearchLevels, 0, 0, 0}", bc.emit_cpp(b))
      d = fixture()
      d["functions"][2]["tasks"].append(dict(d["functions"][2]["tasks"][0]))
      self.check_error(d, "name 'defeats' given twice")
      d = fixture()
      d["functions"].append({"name": "research2", "kind": "research"})
      self.check_error(d, "at most one research function")
      d = fixture()
      d["values"]["sproutle"]["research"] = 1
      self.check_error(d, "'research' is a function that takes no per-entry value")

   def test_reveal_conditions(self) -> None:
      """!research_level needs a research function; its optional name must be it; a level is 0 to 255."""
      d = fixture()
      d["functions"][1]["rules"][-1]["when"] = {"research_level": 1, "research": "research"}
      compile_variant(d)
      d["functions"][1]["rules"][-1]["when"] = {"research_level": 1, "research": "habitat"}
      self.check_error(d, "research names the research function")
      d["functions"][1]["rules"][-1]["when"] = {"research_level": 300}
      self.check_error(d, "research_level")
      d["functions"][1]["rules"][-1]["when"] = {"research_level": 1, "at_least": 2}
      self.check_error(d, "unknown key(s) at_least")
      d = fixture()
      d["functions"].pop()   # the research function
      self.check_error(d, "declares no research function")

   def test_without_research(self) -> None:
      """!Without a research function: no table, no research_data(), the ids count none."""
      d = fixture()
      d["functions"].pop()
      d["functions"][1]["rules"].pop()   # the research level rule
      b = compile_variant(d)
      self.assertIsNone(b["research"])
      self.assertNotIn("research_data", bc.emit_cpp(b))
      self.assertIn("NUM_BESTIARY_TASKS = 0;", bc.emit_ids(b))
      plain = bc.sizes(b, bc.layout(b))["rom"]
      full = bc.compile_bestiary(MANIFEST, world=WORLD)
      r = full["research"]
      grown = bc.sizes(full, bc.layout(full))["rom"] - plain
      self.assertEqual(grown, bc.RESEARCH_STRUCT_BYTES + 3 * bc.RESEARCH_TASK_BYTES + 6 * bc.RESEARCH_STEP_BYTES +
                       2 * bc.U16_BYTES + len(r["levels"]) * bc.U32_BYTES + bc.REVEAL_RULE_BYTES +
                       bc.REVEAL_TEST_BYTES)

   def test_script_names(self) -> None:
      """!script_names(): the manifest's names and every bestiary_ids.h constant, from the manifest alone."""
      n = bc.script_names(MANIFEST)
      self.assertEqual(n["entries"]["glimmet"], 6)
      self.assertEqual(n["params"]["strikes"], 11)
      self.assertEqual(n["save_params"], ["defeated", "temper", "sightings", "strikes"])
      self.assertEqual(n["functions"]["research"], bc.FUNCTION_SUBJECT + 2)
      self.assertEqual((n["areas"]["cave"], n["dexes"]["valley"], n["tiers"]["rare"], n["tasks"]["sightings"]),
                       (3, 1, 2, 1))
      b = bc.compile_bestiary(MANIFEST, world=WORLD)
      for line in bc.emit_ids(b).splitlines():
         words = line.rstrip(";").split()
         if words[:2] == ["inline", "constexpr"]:
            self.assertEqual(n["ids"][words[3]], int(words[5]))


class CommandLineTests(unittest.TestCase):
   """!The command line."""

   def run_tool(self, *args: str) -> subprocess.CompletedProcess[str]:
      """!Runs the compiler.
      @param args  its arguments
      @return the run
      """
      return subprocess.run([sys.executable, str(ROOT / "tools" / "bestiary_compiler.py"), *args],
                            capture_output=True, text=True)

   def test_build(self) -> None:
      """!Writes the source, the ids, the depfile and the usage record; prints the warning and the summary."""
      with tempfile.TemporaryDirectory() as tmp:
         out = Path(tmp)
         r = self.run_tool(str(MANIFEST), str(out / "bestiary.cpp"), "--world", str(WORLD), "--ids",
                           str(out / "ids.h"), "--depfile", str(out / "b.d"), "--usage",
                           str(out / "game" / "bestiary.json"), "--dex", "7")
         self.assertEqual(r.returncode, 0, r.stderr)
         self.assertEqual(r.stderr, "")
         self.assertIn("ROM", r.stdout)
         self.assertIn("encounters", (out / "b.d").read_text(encoding="utf-8"))
         rec = json.loads((out / "game" / "bestiary.json").read_text(encoding="utf-8"))
         self.assertEqual(rec["game"], "game")
         self.assertTrue((out / "ids.h").exists())

   def test_check_alone(self) -> None:
      """!Without an output it prints each entry's habitat."""
      r = self.run_tool(str(MANIFEST), "--world", str(WORLD))
      self.assertEqual(r.returncode, 0, r.stderr)
      self.assertIn("clodbun: hidden", r.stdout)
      self.assertIn("duskowl: meadow (walk: common; requires night), cave (walk: uncommon; requires night)", r.stdout)

   def test_errors(self) -> None:
      """!An error names the file; a bad command line prints the usage."""
      r = self.run_tool(str(MANIFEST), "--world", str(WORLD), "--dex", "3")
      self.assertEqual(r.returncode, bc.EXIT_ERROR)
      self.assertIn("bestiary.json: error:", r.stderr)
      self.assertEqual(self.run_tool().returncode, bc.EXIT_USAGE)


## The older images' save parameters: (name, key, width byte, values per entry). The build has defeated (2 bytes)
## and temper (1 signed byte) over 7 entries.
MORE = 9
OLD_DEFEATED_WIDTH = 4
PAST_RANGE = 70000
REMOVED_KEY = 0x12345678


def older_images() -> dict[str, bytes]:
   """!The images tests/bestiary_tests.cpp loads (tests/data/bestiary/*.bin).
   @return {file name: bytes}
   """
   def section(n: int, params: list[tuple[int, int, list[int]]]) -> bytes:
      """!A Bestiary section of n entries."""
      out = bytearray(bc.le(n, 2) + bytes([len(params)]))
      for key, width, _vals in params:
         out += bc.le(key, 4) + bytes([width])
      for _key, width, vals in params:
         for v in vals:
            out += bc.le(v, width & 0x0F)
      return bytes(out)

   defeated, temper = bc.save_key("defeated"), bc.save_key("temper")
   # a build with more entries, defeated 4 bytes wide (one value past today's range), a removed parameter
   more = section(MORE, [(defeated, OLD_DEFEATED_WIDTH, [5, 0, PAST_RANGE, 0, 0, 0, 0, 3, 0]),
                         (temper, 0x81, [0, -5 & 0xFF, 7, 0, 0, 0, 0, 0, 0]),
                         (REMOVED_KEY, 1, [7, 0, 0, 0, 0, 0, 0, 0, 0])])
   # a build with fewer entries and without temper
   fewer = section(3, [(defeated, 2, [1, 2, 3])])
   # a width no build writes: refused
   bad = section(1, [(defeated, 3, [1])])
   return {"more_entries.bin": sl.assemble({"bestiary": more}), "fewer_entries.bin": sl.assemble({"bestiary": fewer}),
           "bad_width.bin": sl.assemble({"bestiary": bad})}


class ImageTests(unittest.TestCase):
   """!The images the C++ test loads."""

   def test_images(self) -> None:
      """!The writer makes the recorded bytes (--record rewrites them)."""
      for name, data in older_images().items():
         path = DATA / name
         if RECORD:
            path.write_bytes(data)
         with self.subTest(name=name):
            self.assertEqual(path.read_bytes(), data)

   def test_payload_matches_the_section(self) -> None:
      """!save_payload() writes what the engine writes: the head, the keys and widths, the values."""
      b = bc.compile_bestiary(MANIFEST, world=WORLD)
      p = bc.save_payload(b, {"defeated": [1, 2, 3, 4, 5, 6, 7]})
      self.assertEqual(p[:3], bytes([7, 0, 4]))
      self.assertEqual(p[3:7], bc.le(bc.save_key("defeated"), 4))
      self.assertEqual(p[7], 2)
      self.assertEqual(p[12], 1 | bc.SAVE_SIGNED)
      values = 3 + 4 * 5   # the head and four parameters' keys and widths
      self.assertEqual(p[values:values + 2], bytes([1, 0]))


class HeldItemTests(unittest.TestCase):
   """!The held_items function: each entry's unowned held items, from its species' `unowned_items` (the Starter's
   Tidepup and Glimmet list them, under the structure's draw of 100)."""

   def held(self) -> dict[str, Any]:
      """!The fixture with a held_items function.
      @return its compile result
      """
      data = fixture()
      data["functions"].append({"name": "held", "kind": "held_items"})
      return compile_variant(data)

   def test_records(self) -> None:
      """!Tidepup's two items in its list's order with their shares, Glimmet's one, none for the others."""
      b = self.held()
      h = b["held_items"]
      self.assertEqual(h["out_of"], 100)
      tidepup = h["records"][entry_of(b, "tidepup")]
      self.assertEqual([h["items"][i - 1] for i, _s in tidepup], ["Mana Drop", "Focus Lens"])
      self.assertEqual([s for _i, s in tidepup], [50, 5])
      self.assertEqual(len(h["records"][entry_of(b, "glimmet")]), 1)
      self.assertEqual(h["records"][entry_of(b, "sproutle")], [])
      self.assertEqual(bc.describe_held(b, entry_of(b, "tidepup")), "Mana Drop 50%, Focus Lens 5%")
      self.assertEqual(bc.describe_held(b, entry_of(b, "duskowl")), "")

   def test_emitted(self) -> None:
      """!The tables and held_items_data() only with the function; its size, summary and usage."""
      b = self.held()
      cpp = bc.emit_cpp(b)
      self.assertIn("constexpr HeldItems kHeldItems = {kHeldList, kHeldFirst, 100, 0};", cpp)
      self.assertIn("capsule::bestiary::held_items_data()", cpp)
      plain = bc.compile_bestiary(MANIFEST, world=WORLD)
      self.assertIsNone(plain["held_items"])
      self.assertNotIn("held_items_data", bc.emit_cpp(plain))
      grown = bc.sizes(b, bc.layout(b))["rom"] - bc.sizes(plain, bc.layout(plain))["rom"]
      records = sum(len(r) for r in b["held_items"]["records"])
      self.assertEqual(grown, bc.HELD_ITEMS_STRUCT_BYTES + records * bc.HELD_ITEM_BYTES +
                       (len(b["entries"]) + 1) * bc.U16_BYTES)
      self.assertIn(", held items 3,", bc.summary(b, bc.sizes(b, bc.layout(b))))
      self.assertEqual(bc.bestiary_usage(b, bc.sizes(b, bc.layout(b)))["bestiary.feature"]["held_items"], 1)

   def test_refusals(self) -> None:
      """!At most one held_items function, no value for it, and it needs a battle manifest."""
      data = fixture()
      data["functions"] += [{"name": "held", "kind": "held_items"}, {"name": "held2", "kind": "held_items"}]
      with self.assertRaisesRegex(bc.ManifestError, "at most one held_items"):
         compile_variant(data)
      data = fixture()
      data["functions"].append({"name": "held", "kind": "held_items"})
      data["values"].setdefault("tidepup", {})["held"] = ["Tonic"]
      with self.assertRaisesRegex(bc.ManifestError, "gives no value"):
         compile_variant(data)
      data = fixture()
      data["functions"] = [{"name": "held", "kind": "held_items"}]
      for values in data["values"].values():
         values.pop("habitat", None)
      with self.assertRaisesRegex(bc.ManifestError, "no battle manifest"):
         compile_variant(data, world=None)

   def test_with_reveal(self) -> None:
      """!A reveal rule may name the held items function (a subject above the parameters); its own keys only."""
      data = fixture()
      data["functions"].append({"name": "held", "kind": "held_items"})
      held_index = len(data["functions"]) - 1
      data["functions"][1]["rules"].append({"params": ["held"], "when": "caught"})
      b = compile_variant(data)
      rules = b["reveal"]["rules"]
      subject = bc.FUNCTION_SUBJECT + held_index
      self.assertEqual(rules[-1]["subjects"], [subject])
      self.assertFalse(bc.reveal_shown(rules, subject, seen=True, caught=False))
      self.assertTrue(bc.reveal_shown(rules, subject, seen=True, caught=True))
      self.assertIn(f"BESTIARY_FUNCTION_HELD = {subject}", bc.emit_ids(b))
      data = fixture()
      data["functions"].append({"name": "held", "kind": "held_items", "tiers": []})
      with self.assertRaisesRegex(bc.ManifestError, "unknown key"):
         compile_variant(data)

   def test_without_lists(self) -> None:
      """!A battle manifest whose species list no items: every entry holds nothing."""
      import battle_compiler as battle
      view = battle.view_of(BATTLE)
      for sp in view["species"]:
         sp.pop("unowned_items", None)
      view.pop("unowned_item_roll", None)
      data = fixture()
      data["functions"].append({"name": "held", "kind": "held_items"})
      sources = {VARIANT.resolve(): data, **battle.sources_of(BATTLE, view)}
      b = bc.compile_bestiary(VARIANT, world=WORLD, sources=sources)
      self.assertEqual(b["held_items"]["out_of"], 1)
      self.assertTrue(all(r == [] for r in b["held_items"]["records"]))


def world_with_tree(spanning: bool = False) -> JsonDict:
   """!The fixture's world with a worlds tree: the lowlands (the two meadows apart, the pond with the house) and the
   caves; spanning: the cave in a second world.
   @param spanning  put the cave in another world
   @return the world manifest
   """
   w = json.loads(WORLD.read_text(encoding="utf-8"))
   lowlands = {"name": "lowlands", "subregions": [{"name": "meadows", "maps": ["meadow_east"]},
                                                  {"name": "west", "maps": ["meadow_west"]},
                                                  {"name": "waters", "maps": ["pond", "house"]}]}
   under = {"name": "under", "subregions": [{"name": "caves", "maps": ["cave"]}]}
   w["worlds"] = [{"name": "valley", "regions": [lowlands] + ([] if spanning else [under])}]
   if spanning:
      w["worlds"].append({"name": "deep", "regions": [under]})
   return w


class PlacesTests(unittest.TestCase):
   """!Areas under the world's worlds tree; scoped dexes."""

   def compiled(self, data: JsonDict, world: JsonDict) -> dict[str, Any]:
      """!Compiles a manifest over an edited world.
      @param data   the manifest
      @param world  the world manifest
      @return the result
      """
      return bc.compile_bestiary(VARIANT, world=WORLD, sources={VARIANT.resolve(): data, WORLD.resolve(): world})

   def test_no_tree_no_places(self) -> None:
      """!Without a tree: no places, and the emitted text names none."""
      b = compile_variant(fixture())
      self.assertIsNone(b["places"])
      self.assertNotIn("places_data", bc.emit_cpp(b))

   def test_area_places(self) -> None:
      """!An area in one subregion sits under it; across two subregions under their region; no maps: nowhere."""
      b = self.compiled(fixture(), world_with_tree())
      places = b["places"]["areas"]
      self.assertEqual([p["label"] if p else None for p in places],
                       ["region 'lowlands'", "subregion 'waters'", None, "subregion 'caves'"])
      self.assertEqual((places[0]["subregion"], places[0]["region"], places[0]["world"]), (bc.NO_LEVEL, 0, 0))
      self.assertEqual((places[3]["subregion"], places[3]["region"], places[3]["world"]), (3, 1, 0))
      text = bc.emit_cpp(b)
      self.assertIn("{255, 0, 0},   // region 'lowlands'", text)
      self.assertIn("const capsule::bestiary::Places* capsule::bestiary::places_data()", text)

   def test_spanning_worlds(self) -> None:
      """!An area whose maps are in two worlds is refused."""
      data = fixture()
      data["areas"].append({"name": "everywhere", "maps": ["pond", "cave"]})
      with self.assertRaisesRegex(bc.ManifestError, "span the worlds"):
         self.compiled(data, world_with_tree(spanning=True))

   def test_scoped_dex(self) -> None:
      """!A dex scoped to a region; "habitat" numbers the entries found under it, in entry order."""
      data = fixture()
      data["dexes"].append({"name": "lowland", "scope": {"region": "lowlands"}, "entries": "habitat"})
      b = self.compiled(data, world_with_tree())
      self.assertEqual(b["places"]["dexes"], [None, None, (bc.SCOPE_LEVELS.index("region"), 0)])
      lowland = b["dexes"][-1]["entries"]
      under = [k + 1 for k, recs in enumerate(b["habitat"]["records"])
               if any(b["places"]["areas"][a] is not None and b["places"]["areas"][a]["region"] == 0
                      for a, _m, _c in recs)]
      self.assertEqual(lowland, under)
      self.assertTrue(lowland)
      self.assertIn("{1, 0},   // region lowlands", bc.emit_cpp(b))

   def test_scope_refusals(self) -> None:
      """!A scope naming no level, a scope without a tree, "habitat" without a scope."""
      data = fixture()
      data["dexes"].append({"name": "x", "scope": {"region": "moon"}, "entries": "all"})
      with self.assertRaisesRegex(bc.ManifestError, "no region 'moon'"):
         self.compiled(data, world_with_tree())
      with self.assertRaisesRegex(bc.ManifestError, "no worlds tree"):
         compile_variant(data)
      data = fixture()
      data["dexes"].append({"name": "x", "entries": "habitat"})
      with self.assertRaisesRegex(bc.ManifestError, "needs a scope"):
         compile_variant(data)
      data = fixture()
      data["dexes"].append({"name": "x", "scope": "lowlands"})
      with self.assertRaisesRegex(bc.ManifestError, "scope is"):
         compile_variant(data)


if __name__ == "__main__":
   unittest.main()
