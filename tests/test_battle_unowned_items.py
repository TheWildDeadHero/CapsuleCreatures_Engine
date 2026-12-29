#!/usr/bin/env python3
"""!Tests for the unowned held items of the battle compiler (tools/battlec/unowned_items.py): species
`unowned_items`, the structure's `unowned_item_roll`, the emitted table (only when a species lists items) and the
usage record, on the neutral fixture tests/data/inventory and the Starter sample (run by CTest, or directly)."""
from __future__ import annotations

import sys
import unittest
from collections.abc import Callable
from fractions import Fraction
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import battle_compiler as bc  # noqa: E402

## A parsed JSON object.
JsonDict = dict[str, Any]

## The neutral inventory fixture (species Blob and Cube; Badge is a key item, not holdable).
FIXTURE = ROOT / "tests/data/inventory/battle.json"
## The Starter sample (Tidepup and Glimmet list unowned items).
STARTER = ROOT / "samples/starter/battle.json"


def compile_with(edit: Callable[[JsonDict], None]) -> JsonDict:
   """!Compiles the fixture after an edit of its merged view, from memory.
   @param edit  callable(merged view)
   @return compiled
   """
   data = bc.view_of(FIXTURE)
   edit(data)
   return bc.compile_battle(FIXTURE, None, bc.sources_of(FIXTURE, data))


def species(data: JsonDict, name: str) -> JsonDict:
   """!A species of a merged view.
   @param data  the view
   @param name  its name
   @return the entry
   """
   return next(sp for sp in data["species"] if sp["name"] == name)


def listing(*rows: tuple[str, Any]) -> list[JsonDict]:
   """!A unowned_items list.
   @param rows  (item, chance) pairs
   @return the list
   """
   return [{"item": item, "chance": chance} for item, chance in rows]


class UnownedItemTests(unittest.TestCase):
   """!Species' unowned held items."""

   def test_without_lists(self) -> None:
      """!No species lists items: no table and nothing emitted (the engine's weak default answers)."""
      c = bc.compile_battle(FIXTURE)
      self.assertIsNone(c["unowned_items"])
      cpp = bc.emit("battle.json", c)
      self.assertNotIn("unowned_item_data", cpp)
      self.assertNotIn("unowned_items", bc.battle_usage(c)["battle.feature"])

   def test_default_layout(self) -> None:
      """!The draw is the chances' least common multiple; the items' shares come first, in the list's order."""
      c = compile_with(lambda d: species(d, "Blob").update(
         unowned_items=listing(("Salve", "50%"), ("Charm", "1/20"), ("Ether", [1, 3]))))
      w = c["unowned_items"]
      self.assertEqual(w["out_of"], 60)
      self.assertFalse(w["empty_first"])
      items = c["names"]["items"]
      blob = [k for k, sp in enumerate(c["species"]) if sp["name"] == "Blob"][0]
      self.assertEqual(w["species"][blob], [(items.index("Salve") + 1, 30), (items.index("Charm") + 1, 3),
                                            (items.index("Ether") + 1, 20)])
      self.assertTrue(all(not rows for k, rows in enumerate(w["species"]) if k != blob))
      cpp = bc.emit("battle.json", c)
      self.assertIn("const UnownedItemData* unowned_item_data()", cpp)
      self.assertIn(", 60, 0x00, 0};", cpp)
      self.assertEqual(bc.battle_usage(c)["battle.feature"]["unowned_items"], 1)

   def test_roll_setting(self) -> None:
      """!The structure's out_of and empty place; a chance that is no whole share of out_of is refused."""
      def edit(d: JsonDict) -> None:
         """!Cube lists one item, the draw is 100 with the empty share first."""
         species(d, "Cube")["unowned_items"] = listing(("Salve", "5%"))
         d["unowned_item_roll"] = {"out_of": 100, "empty": "first"}
      c = compile_with(edit)
      self.assertEqual((c["unowned_items"]["out_of"], c["unowned_items"]["empty_first"]), (100, True))
      self.assertIn(", 100, 0x01, 0};", bc.emit("battle.json", c))
      with self.assertRaisesRegex(bc.ManifestError, "whole share"):
         compile_with(lambda d: (edit(d), d["unowned_item_roll"].update(out_of=30)))
      with self.assertRaisesRegex(bc.ManifestError, "empty"):
         compile_with(lambda d: (edit(d), d["unowned_item_roll"].update(empty="middle")))
      # a layout without any species list: no table (the structure's rule waits for content)
      self.assertIsNone(compile_with(lambda d: d.update(unowned_item_roll={"out_of": 100}))["unowned_items"])
      with self.assertRaisesRegex(bc.ManifestError, "out_of"):
         compile_with(lambda d: d.update(unowned_item_roll={"out_of": 0}))

   def test_refusals(self) -> None:
      """!Unknown, twice-listed or non-holdable items, more than the most entries, chances above 1 or of 0."""
      cases = {
         "an item of the manifest": listing(("Nothing", "5%")),
         "listed twice": listing(("Salve", "5%"), ("Salve", "5%")),
         "not holdable": listing(("Badge", "5%")),
         "up to 4": listing(*((name, "1%") for name in ("Salve", "Ether", "Point Up", "Charm", "Loose Stone"))),
         "more than 1": listing(("Salve", "60%"), ("Ether", "50%")),
         "above 0": listing(("Salve", "0%")),
         "unknown key": [{"item": "Salve", "chance": "5%", "odds": 1}],
      }
      for message, rows in cases.items():
         with self.subTest(message), self.assertRaisesRegex(bc.ManifestError, message):
            compile_with(lambda d, rows=rows: species(d, "Blob").update(unowned_items=rows))
      with self.assertRaisesRegex(bc.ManifestError, "outcomes"):
         compile_with(lambda d: species(d, "Blob").update(
            unowned_items=listing(("Salve", [1, 65521]), ("Ether", [1, 65519]))))

   def test_table_without_compile(self) -> None:
      """!unowned_item_table() reads a merged manifest (the bestiary's held_items function)."""
      t = bc.unowned_item_table(bc.view_of(STARTER))
      self.assertEqual((t["out_of"], t["empty_first"]), (100, True))
      lens = t["items"].index("Focus Lens") + 1
      self.assertEqual(t["by_species"]["Tidepup"][1], (lens, 5, Fraction(1, 20)))
      self.assertEqual(t["by_species"]["Glimmet"][0][1:], (100, Fraction(1)))
      self.assertIsNone(bc.unowned_item_table(bc.view_of(FIXTURE)))

   def test_starter(self) -> None:
      """!The Starter's lists compile into the table its C++ test reads (tests/unowned_items_tests.cpp)."""
      c = bc.compile_battle(STARTER)
      cpp = bc.emit("battle.json", c)
      self.assertIn("const UnownedItem kUnownedList[] = {", cpp)
      self.assertIn(", 100, 0x01, 0};", cpp)


if __name__ == "__main__":
   unittest.main()
