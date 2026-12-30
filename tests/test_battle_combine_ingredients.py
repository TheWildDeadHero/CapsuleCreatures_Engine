#!/usr/bin/env python3
"""!Tests for the combination's ingredients in the battle compiler (tools/battlec/combine.py): item slots, their
quantities, what happens to each input, one-record and item-only methods, held items, the Python preview on the
neutral fixture tests/data/combine_ingredients (the cases tests/combine_ingredient_tests.cpp runs in C++), the names
effect logic and scripts use, and the errors (run by CTest, or directly)."""
from __future__ import annotations

import json
import sys
import tempfile
import unittest
from collections.abc import Callable
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import battle_compiler as bc  # noqa: E402
import effect_compiler as ec  # noqa: E402
import script_compiler as sc  # noqa: E402
from battlec import combine as cb  # noqa: E402

## A parsed JSON object.
JsonDict = dict[str, Any]

## The neutral fixture.
FIXTURE = ROOT / "tests/data/combine_ingredients/battle.json"
## Levels the cases use (brew takes one reagent below 10, else three).
LOW, HIGH = 3, 20
## Its inputs.
PIX: JsonDict = {"species": "Pixlet", "level": LOW}
## See PIX.
PUP: JsonDict = {"species": "Pupkin", "level": HIGH}


def compile_with(edit: Callable[[JsonDict], None] | None = None) -> JsonDict:
   """!Compiles the fixture after an edit of its merged view, from memory.
   @param edit  callable(merged view), or None
   @return compiled
   """
   data = bc.view_of(FIXTURE)
   if edit is not None:
      edit(data)
   return bc.compile_battle(FIXTURE, None, bc.sources_of(FIXTURE, data), platform="headless")


def method(data: JsonDict, name: str) -> JsonDict:
   """!A method of a merged view.
   @param data  the view
   @param name  its name
   @return the entry
   """
   return next(m for m in data["combine_methods"] if m["name"] == name)


def slot(data: JsonDict, name: str, k: int) -> JsonDict:
   """!A slot of a method.
   @param data  the view
   @param name  the method's name
   @param k     input slot
   @return the entry
   """
   return method(data, name)["inputs"]["slots"][k]


def item(name: str, held: int | None = None) -> JsonDict:
   """!An item slot's input.
   @param name  the item
   @param held  how many there are, or None (enough)
   @return the input
   """
   return {"item": name} if held is None else {"item": name, "held": held}


class PreviewTests(unittest.TestCase):
   """!The Python preview gives what the C++ test checks."""

   @classmethod
   def setUpClass(cls) -> None:
      """!Compiles the fixture once.
      @return None
      """
      ## The compiled fixture.
      cls.c = compile_with()

   def look(self, name: str, *inputs: JsonDict) -> JsonDict:
      """!A preview.
      @param name    method
      @param inputs  records and items
      @return the preview
      """
      return cb.preview(self.c, name, list(inputs))

   def test_quantity(self) -> None:
      """!A quantity by expression, against what there is of the item; slots taking one item share it.
      @return None
      """
      p = self.look("brew", PIX, item("Ether", 1))
      self.assertEqual((p["status"], p["species"], p["quantities"], p["fee"]), ("ok", "Owlseer", [0, 1], 102))
      p = self.look("brew", PUP, item("Salve", 2))
      self.assertEqual((p["status"], p["slot"], p["quantities"]), ("not_enough", 1, [0, 3]))
      self.assertEqual(self.look("brew", PUP, item("Salve", 3))["species"], "Pupkin")
      self.assertEqual(self.look("twice", PIX, item("Salve", 3), item("Salve", 3))["slot"], 2)
      self.assertEqual(self.look("twice", PIX, item("Salve", 4), item("Salve", 4))["status"], "ok")

   def test_fit(self) -> None:
      """!Items a slot does not take, inputs of the other kind, recipes over items.
      @return None
      """
      p = self.look("brew", PUP, item("Glow Moss"))
      self.assertEqual((p["status"], p["slot"]), ("unfit", 1))
      self.assertEqual(self.look("brew", item("Salve"), PUP)["status"], "bad_input")
      self.assertEqual(self.look("brew", PUP, PIX)["status"], "bad_input")
      self.assertEqual(self.look("brew", PUP, item("Salve"), item("Glow Moss"))["species"], "Cube")
      self.assertEqual(self.look("brew", PUP, item("Salve"), item("Ether"))["status"], "refused")

   def test_counts(self) -> None:
      """!One record, and items alone (no count, no levels).
      @return None
      """
      self.assertEqual(self.look("solo", PIX)["species"], "Glimmerwing")
      p = self.look("distill", item("Warm Stone"), item("Salve"))
      self.assertEqual((p["species"], p["odds"], p["level"]), ("Cube", 10, 4))

   def test_moves(self) -> None:
      """!A source reading one record finds it behind an item slot.
      @return None
      """
      got = cb.move_candidates(self.c, "drill", "Pupkin", [item("Disc Tap"), {**PUP, "moves": ["Tap"]}])
      self.assertEqual(got, ["Tap"])


class NameTests(unittest.TestCase):
   """!What effect logic and scripts call the inputs."""

   def test_logic_names(self) -> None:
      """!Records are counted without the items; item slots have names of their own.
      @return None
      """
      names = compile_with()["names"]
      slots = {e["name"]: e["input"] for e in names["combine_slots"]}
      items = {e["name"]: e["input"] for e in names["combine_items"]}
      self.assertEqual((slots["student"], slots["drill.student"], slots["merge.heir"]), (0, 0, 2))
      self.assertNotIn("tool", slots)
      self.assertEqual((items["tool"], items["brew.extra"]), (0, 2))
      self.assertNotIn("student", items)

   def test_logic_errors(self) -> None:
      """!An unknown item slot, and a read outside a combine handler.
      @return None
      """
      structure = {"items": ["Salve"], "combine_methods": ["mix"], "combine_slots": [],
                   "combine_items": [{"name": "dust", "input": 1}, {"name": "odd", "input": None}]}

      def codes(text: str) -> list[str]:
         """!The diagnostics of some logic."""
         return [d.code for d in ec.Unit([("t.ceffect", text)], structure).diagnostics]
      self.assertEqual(codes('global "g" { on combine { if field.combine_item(dust) == "Salve" { fail; } } }'), [])
      self.assertIn("unknown-item-slot", codes('global "g" { on combine { let x = field.combine_item(odd); } }'))
      self.assertIn("combine-context", codes('global "g" { on steps { let x = field.combine_item(dust); } }'))

   def test_script(self) -> None:
      """!A combine statement names an item by name or id in an item slot only; methods without items keep their code.
      @return None
      """
      code, errors = self.build('combine run brew (0, "Ether") -> var(v);')
      self.assertEqual(errors, [])
      self.assertEqual(code, self.build("combine run brew (0, 2) -> var(v);")[0])
      self.assertIn(sc.COMBINE_ITEMS | 2, code)
      self.assertNotIn(sc.COMBINE_ITEMS | 1, self.build("combine run solo (0) -> var(v);")[0])
      errors = self.build('combine run brew ("Ether", 1) -> var(v);')[1]
      self.assertIn("is a party member, not an item", " ".join(errors))
      self.assertIn("is not an item", " ".join(self.build('combine run brew (0, "Dust") -> var(v);')[1]))

   def build(self, line: str) -> tuple[bytes, list[str]]:
      """!Compiles a script holding one statement over the fixture's methods.
      @param line  the statement
      @return (the bank's code, error messages)
      """
      with tempfile.TemporaryDirectory() as tmp:
         d = Path(tmp)
         # the fixture's eggs name their hatch script orb_hatch
         (d / "s.cscript").write_text(f"var v : u16;\nscript orb_hatch {{\n}}\nscript t {{\n{line}\n}}\n",
                                      encoding="utf-8")
         (d / "scripts.json").write_text(json.dumps({"schema": "capsule.scripts/1", "sources": ["s.cscript"],
                                                     "battle": str(FIXTURE)}), encoding="utf-8")
         comp = sc.compile_file(d / "scripts.json")
         errors = [x.message for x in comp.errors()]
         return b"" if errors else bytes(comp.result["code"]), errors


class ErrorTests(unittest.TestCase):
   """!What the compiler refuses."""

   def refused(self, words: str, edit: Callable[[JsonDict], None]) -> None:
      """!Checks that an edit is refused.
      @param words  part of the message
      @param edit   callable(merged view)
      @return None
      """
      with self.assertRaisesRegex(bc.ManifestError, words):
         compile_with(edit)

   def test_slots(self) -> None:
      """!Item slots' keys, items and quantities.
      @return None
      """
      self.refused("is not an item", lambda d: slot(d, "brew", 1).update(item="Dust"))
      self.refused("different items", lambda d: slot(d, "brew", 1).update(item=["Salve", "Salve"]))
      self.refused("different items", lambda d: slot(d, "brew", 1).update(item=[]))
      self.refused("an item has no record", lambda d: slot(d, "brew", 1).update(requires="level >= 2"))
      self.refused("only an item slot takes a quantity", lambda d: slot(d, "brew", 0).update(quantity=2))
      self.refused("quantity", lambda d: slot(d, "brew", 1).update(quantity=0))
      self.refused("quantity", lambda d: slot(d, "brew", 1).update(quantity=True))
      self.refused("afterwards: one of kept, consumed$", lambda d: slot(d, "brew", 1).update(afterwards="changed"))
      self.refused("afterwards: one of kept, consumed, changed",
                   lambda d: slot(d, "brew", 0).update(afterwards="eaten"))
      self.refused("inputs.count", lambda d: method(d, "solo")["inputs"].update(count=0))

   def test_items_are_no_records(self) -> None:
      """!Expressions, tables and move sources over an item slot; a nursery's method.
      @return None
      """
      self.refused("reagent.level", lambda d: method(d, "brew").update(level="reagent.level"))
      self.refused("not by an item slot", lambda d: method(d, "brew").update(
         tables={"t": {"key": "race", "inputs": [0, 1], "cells": []}}))
      self.refused("from: a slot role", lambda d: method(d, "drill")["moves"]["sources"][0].update({"from": "tool"}))
      self.refused("a nursery holds records only", lambda d: method(d, "nest")["inputs"]["slots"].__setitem__(
         1, {"role": "b", "item": "Salve"}))
      self.refused("contains 0", lambda d: method(d, "distill").update(level="4 / count"))
      self.refused("is not an item", lambda d: method(d, "brew")["results"][0].update(
         recipe=["Pixlet", {"item": "Dust"}]))

   def test_held_items(self) -> None:
      """!Where held items go.
      @return None
      """
      self.refused("held_items: one of", lambda d: method(d, "solo").update(held_items="box"))
      self.refused("a nursery has no bag", lambda d: method(d, "nest").update(held_items="bag"))
      self.refused("no held_item role", lambda d: d["monster_layout"]["roles"].remove("held_item"))

   def test_message_names(self) -> None:
      """!Only the messages of a method with item slots may name the item.
      @return None
      """
      def edit(d: JsonDict) -> None:
         """!Gives a method without items a message naming one."""
         d["messages"]["solo_done"] = "{user} took {item}."
         method(d, "solo")["messages"] = {"combined": "solo_done"}
      self.refused("{item} is not available", edit)


if __name__ == "__main__":
   unittest.main()
