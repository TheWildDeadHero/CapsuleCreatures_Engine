#!/usr/bin/env python3
"""!Tests for the combination's conditions in the battle compiler (tools/battlec/combine.py): what the expressions,
the slot requirements and the recipe matchers read of an input and of the game state, rules with a chance, the
Python preview on the neutral fixture tests/data/combine_conditions (the same cases tests/combine_condition_tests.cpp
runs in C++), the flags' order the battle data and the script bank share, and the errors (run by CTest, or
directly)."""
from __future__ import annotations

import sys
import tempfile
import unittest
from collections.abc import Callable
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import battle_compiler as bc  # noqa: E402
import script_compiler as sc  # noqa: E402
from battlec import combine as cb  # noqa: E402
from battlec import emit  # noqa: E402

## A parsed JSON object.
JsonDict = dict[str, Any]

## The neutral fixture.
FIXTURE = ROOT / "tests/data/combine_conditions/battle.json"
## Its scripts (the flag and the variable the methods read).
FIXTURE_SCRIPTS = ROOT / "tests/data/combine_conditions/scripts.json"
## Levels the cases use.
LOW, HIGH = 3, 20
## The gate's flag and the tally's variable, as the methods name them.
GATE, TALLY = "flag.gate_open", "var.tally"
## The game state with the gate open.
OPEN = {GATE: 1, TALLY: 5}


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


def rec(name: str, level: int, **roles: Any) -> JsonDict:
   """!A record dict.
   @param name   species name
   @param level  level
   @param roles  other role values
   @return the record
   """
   return {"species": name, "level": level, **roles}


class PreviewTests(unittest.TestCase):
   """!The Python preview gives what the C++ test checks."""

   @classmethod
   def setUpClass(cls) -> None:
      """!Compiles the fixture once.
      @return None
      """
      ## The compiled fixture.
      cls.c = compile_with()

   def look(self, name: str, *records: JsonDict, game: JsonDict | None = None, **context: Any) -> JsonDict:
      """!A preview.
      @param name     method
      @param records  inputs
      @param game     flags and variables
      @param context  context values
      @return the preview
      """
      return cb.preview(self.c, name, list(records), context or None, game)

   def test_values(self) -> None:
      """!Odds from a flag and a variable; a fee from a stat, a gene, a mark and the result's types.
      @return None
      """
      a = rec("Pixlet", HIGH, moves=["Spark"], marks=[0, 2, 0])
      b = rec("Pupkin", HIGH, stat_genes={"power": 6})
      self.assertEqual(self.look("weigh", a, b)["status"], "incompatible")
      p = self.look("weigh", a, b, game=OPEN)
      power = cb.record_values(self.c, a)["stat.power"]
      self.assertEqual((p["odds"], p["rule"], p["species"], p["level"]), (15, 1, "Owlseer", 1))
      self.assertEqual(p["fee"], power + 6 * 1000 + 2 * 1000000)
      three = self.look("weigh", a, b, rec("Pupkin", LOW, moves=["Rush"]), game=OPEN)
      self.assertEqual((three["rule"], three["species"], three["level"]), (0, "Cube", 5))
      self.assertEqual(three["fee"], p["fee"] + 100000)
      self.assertEqual(self.look("weigh", a, b, rec("Pupkin", LOW, moves=["Tap"]), game=OPEN)["status"], "refused")

   def test_recipes(self) -> None:
      """!Recipe conditions in any order, reading the context; a pick by the candidate's types; a passive.
      @return None
      """
      a, b = rec("Pixlet", HIGH, moves=["Spark"]), rec("Pupkin", LOW)
      self.assertEqual(self.look("weigh", a, b, game=OPEN)["rule"], 1)
      self.assertEqual(self.look("weigh", b, a, game=OPEN)["rule"], 1)
      self.assertEqual(self.look("weigh", a, b, game=OPEN, moon_phase="new")["status"], "refused")
      low = rec("Pixlet", LOW, moves=["Spark"])
      self.assertEqual(self.look("weigh", low, b, game=OPEN)["status"], "refused")
      p = self.look("weigh", low, low, game=OPEN)
      self.assertEqual((p["rule"], p["species"]), (2, "Cube"))
      self.assertEqual(self.look("weigh", low, rec("Cube", LOW), game=OPEN)["status"], "refused")

   def test_requirements(self) -> None:
      """!Slot requirements reading the species, its type, a flag, a list element, a stat and the passive.
      @return None
      """
      b = rec("Pupkin", LOW, marks=[0, 0, 3])
      p = self.look("fit", rec("Pixlet", LOW), rec("Pupkin", LOW))
      self.assertEqual((p["status"], p["slot"]), ("unfit", 1))
      self.assertEqual(self.look("fit", rec("Pixlet", LOW), b)["species"], "Pupkin")
      self.assertEqual(self.look("fit", rec("Cube", LOW), b)["status"], "ok")
      self.assertEqual(self.look("fit", rec("Owlseer", LOW), b)["slot"], 0)
      self.assertEqual(self.look("fit", rec("Owlseer", LOW), b, game=OPEN)["status"], "ok")
      self.assertEqual(self.look("fit", rec("Pixlet", LOW), rec("Cube", LOW, marks=[0, 0, 3]))["slot"], 1)

   def test_chance(self) -> None:
      """!A preview passes an unsure rule over, says so and shows the most it can cost.
      @return None
      """
      p = self.look("luck", rec("Pixlet", LOW), rec("Pupkin", LOW))
      self.assertEqual((p["species"], p["rule"], p["chance"], p["chances"], p["fee"]), ("Cube", 1, True, [0], 1000))
      p = self.look("luck", rec("Pixlet", LOW), rec("Pixlet", LOW))
      self.assertEqual((p["species"], p["chance"], p["fee"]), ("Cube", False, 100))
      p = self.look("gamble", rec("Pixlet", 21), rec("Pupkin", LOW))
      self.assertEqual((p["status"], p["species"], p["rule"], p["chance"], p["level"], p["fee"]),
                       ("ok", None, None, True, 1, 1000))
      p = self.look("gamble", rec("Pixlet", 41), rec("Pupkin", LOW))
      self.assertEqual((p["species"], p["chance"]), ("Owlseer", False))
      self.assertEqual(self.look("gamble", rec("Pixlet", 1), rec("Pupkin", LOW))["status"], "refused")


class CompilerTests(unittest.TestCase):
   """!The tables, the shared game state order and the errors."""

   def refused(self, edit: Callable[[JsonDict], None], words: str) -> None:
      """!An edit the compiler refuses with a message holding some words.
      @param edit   callable(merged view)
      @param words  what the message holds
      @return None
      """
      with self.assertRaises(bc.ManifestError) as e:
         compile_with(edit)
      self.assertIn(words, str(e.exception))

   def test_game_state_order(self) -> None:
      """!The battle data and the script bank number the flags and variables alike, field actions first.
      @return None
      """
      c = compile_with()
      self.assertEqual(c["field"]["actions"]["refs"], [("flag", "gate_open"), ("var", "tally")])
      methods = sc.load_combine_methods(FIXTURE)
      self.assertEqual(cb.expression_texts([m["source"] for m in methods]),
                       cb.expression_texts(bc.view_of(FIXTURE)["combine_methods"]))
      with tempfile.TemporaryDirectory() as tmp:
         out = Path(tmp) / "bank.cpp"
         self.assertEqual(sc.main(["script_compiler.py", str(FIXTURE_SCRIPTS), str(out)]), 0)
         text = out.read_text(encoding="utf-8")
      self.assertLess(text.index("// flag.gate_open"), text.index("// var.tally"))

      def act(data: JsonDict) -> None:
         """!Adds a field action reading the variable."""
         data["field_actions"] = [{"name": "wave", "label": "Wave", "requires": "var.tally > 2", "script": "open_gate"}]
      self.assertEqual(compile_with(act)["field"]["actions"]["refs"], [("var", "tally"), ("flag", "gate_open")])

   def test_every_expression_is_listed(self) -> None:
      """!expression_texts() finds each place an expression stands in, and passes malformed parts over.
      @return None
      """
      src = [{"inputs": {"slots": [{"role": "a", "requires": "1"}, {"role": "b"}]}, "odds": {"value": "2"},
              "fee": {"value": "3"}, "level": "4",
              "results": [{"when": "5", "chance": {"value": "6"}, "recipe": ["any", {"when": "7"}, {"type": "X"}]},
                          {"pick": "8"}, {"pick": {"where": "9"}}, {"expression": "10"}]}]
      self.assertEqual(cb.expression_texts(src), [str(k) for k in range(1, 11)])
      for bad in (None, 3, [None], [{"inputs": 1, "odds": 2, "results": 3}], [{"results": [None, {"recipe": 4}]}]):
         self.assertEqual(cb.expression_texts(bad), [])

   def test_fields_only_combination_reads(self) -> None:
      """!The species field table is emitted when only combination reads it (no derived role, no logic).
      @return None
      """
      self.assertNotIn("no species field is read", emit.emit("battle.json", compile_with()))

   def test_names_stay_out_until_read(self) -> None:
      """!The per-move, per-type and per-stat names are added only to the expressions that read them.
      @return None
      """
      c = compile_with()
      scope = cb.CombineScope(["a", "b"], 2, 2, c["transform"]["scope"], c["species"], c["species_fields"],
                              c["names"]["types"], c["transform"]["transformation"]["contexts"], 50, "t",
                              c["combine"]["scope"])
      self.assertNotIn("a.knows.tap", scope.view("base")[0])
      self.assertIn("a.knows.tap", scope.view("base", "a.knows.tap + 1")[0])
      self.assertNotIn("cand.has_type.glow", scope.view("fee", "cand.has_type.glow")[0])
      self.assertIn("result.has_type.glow", scope.view("fee", "result.has_type.glow")[0])

   def test_errors(self) -> None:
      """!Unknown names, impossible conditions, a chance out of range, a slot named like the game state.
      @return None
      """
      def rule(name: str, j: int, **new: Any) -> Callable[[JsonDict], None]:
         """!An edit of one rule."""
         return lambda d: method(d, name)["results"][j].update(new)
      self.refused(rule("weigh", 1, when="a.knows.nothing"), "a.knows.nothing")
      self.refused(rule("weigh", 1, when="a.marks.3 == 1"), "a.marks.3")
      self.refused(rule("weigh", 1, recipe=["any", {"when": "level > 9000"}]), "can never hold")
      self.refused(rule("weigh", 1, recipe=["any", {"when": ""}]), "recipe[1].when")
      self.refused(rule("weigh", 1, recipe=["any", "anything"]), "is not a species")
      self.refused(rule("luck", 0, chance={"value": "5", "out_of": 0}), "out_of")
      self.refused(rule("luck", 0, chance={"out_of": 5}), "chance.value")
      self.refused(rule("luck", 0, chance={"value": "5", "odds": 5}), "odds")

      def flagged(data: JsonDict) -> None:
         """!Names a slot flag."""
         method(data, "luck")["inputs"]["slots"][0]["role"] = "flag"
      self.refused(flagged, "role")


if __name__ == "__main__":
   unittest.main()
