#!/usr/bin/env python3
"""!Tests for a combination's several results in the battle compiler (tools/battlec/combine.py): the result chooser,
weights, picks that give every member, the options of the Python preview on the neutral fixture
tests/data/combine_results (the cases tests/combine_result_tests.cpp runs in C++), the script statements about one of
the results, and the errors (run by CTest, or directly)."""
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
import script_compiler as sc  # noqa: E402
from battlec import combine as cb  # noqa: E402

## A parsed JSON object.
JsonDict = dict[str, Any]

## The neutral fixture.
FIXTURE = ROOT / "tests/data/combine_results/battle.json"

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


def rec(species: str, level: int) -> JsonDict:
   """!An input's record.
   @param species  its species
   @param level    its level
   @return the record
   """
   return {"species": species, "level": level}


class PreviewTests(unittest.TestCase):
   """!The Python preview gives what the C++ test checks."""

   @classmethod
   def setUpClass(cls) -> None:
      """!Compiles the fixture once.
      @return None
      """
      ## The compiled fixture.
      cls.c = compile_with()

   def look(self, name: str, a: JsonDict, b: JsonDict) -> tuple[JsonDict, list[str | None]]:
      """!A preview.
      @param name  method
      @param a     the first input
      @param b     the second one
      @return (the preview, its options' species)
      """
      p = cb.preview(self.c, name, [a, b])
      return p, [o["species"] for o in p["options"]]

   def test_player(self) -> None:
      """!Every match is listed once, in order; a weight of 0 leaves one out; one alone is the result.
      @return None
      """
      p, names = self.look("litter", rec("Pixlet", 6), rec("Pupkin", 6))
      self.assertEqual((p["status"], p["species"], p["rule"], p["fee"]), ("ok", None, None, 120))
      self.assertEqual(names, ["Owlseer", "Glimmerwing"])
      p, names = self.look("litter", rec("Pixlet", 20), rec("Pupkin", 20))
      self.assertEqual(names, ["Owlseer", "Glimmerwing", "Faelord", "Pixlet"])
      self.assertEqual([o["rule"] for o in p["options"]], [0, 1, 1, 2])
      p, names = self.look("litter", rec("Pupkin", 3), rec("Pupkin", 3))
      self.assertEqual((p["species"], names, p["fee"]), ("Scaledrake", ["Scaledrake"], 240))
      p, names = self.look("litter", rec("Wyrmling", 3), rec("Wyrmling", 3))
      self.assertEqual((p["status"], names), ("refused", []))

   def test_draws(self) -> None:
      """!A chance is marked, a random pick gives its group.
      @return None
      """
      p, names = self.look("surprise", rec("Pixlet", 6), rec("Pupkin", 25))
      self.assertEqual((names, p["chance"], p["chances"]), (["Faelord", None, "Pixlet"], True, [0]))
      self.assertEqual([o["chance"] for o in p["options"]], [True, False, False])
      self.assertEqual(p["options"][1]["group"], 2)
      p, names = self.look("surprise", rec("Pixlet", 6), rec("Pupkin", 50))
      self.assertEqual((p["chance"], p["options"][0]["chance"]), (False, False))

   def test_weights(self) -> None:
      """!A draw's shares; the heaviest one is known unless a heavier one has a chance.
      @return None
      """
      p, names = self.look("lots", rec("Pixlet", 6), rec("Pupkin", 6))
      self.assertEqual((p["species"], names), (None, ["Owlseer", "Cube", "Pixlet"]))
      self.assertEqual([o["weight"] for o in p["options"]], [3, 1, 3])
      p, names = self.look("prime", rec("Pixlet", 15), rec("Pupkin", 25))
      self.assertEqual((p["species"], p["chance"], p["fee"]), ("Glimmerwing", True, 24))
      p, names = self.look("prime", rec("Pixlet", 1), rec("Pupkin", 1))
      self.assertEqual((p["status"], p["species"], p["chance"], names), ("ok", None, True, ["Scaledrake"]))

   def test_first(self) -> None:
      """!A method that gives its first match lists it, and the ones a chance could give before it.
      @return None
      """
      def edit(d: JsonDict) -> None:
         """!surprise without a choice."""
         del method(d, "surprise")["result_chooser"]
      p = cb.preview(compile_with(edit), "surprise", [rec("Pixlet", 6), rec("Pupkin", 25)])
      self.assertEqual([(o["species"], o["group"], o["chance"]) for o in p["options"]],
                       [("Faelord", None, True), (None, 2, False)])
      self.assertEqual((p["group"], p["chance"]), (2, True))

   def test_limit(self) -> None:
      """!No more than MAX_OPTIONS are offered.
      @return None
      """
      options: list[JsonDict] = []
      for k in range(cb.MAX_OPTIONS + 1):
         cb.add_option(options, {"species": f"s{k}", "weight": 1, "chance": False})
      self.assertEqual(len(options), cb.MAX_OPTIONS)


class ScriptTests(unittest.TestCase):
   """!The statements about one of several results."""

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

   def test_statements(self) -> None:
      """!`at` is marked on the member count; it needs a kind and a method that know results.
      @return None
      """
      for line in ("combine run litter (0, 1) at 2 -> var(v);", "combine option litter (0, 1) at var(v) -> var(v);",
                   "combine fee prime (0, 1) at 1 -> var(v);"):
         code, errors = self.build(line)
         self.assertEqual(errors, [])
         self.assertIn(sc.COMBINE_AT | 2, code)
      code, errors = self.build("combine options litter (0, 1) -> var(v);")
      self.assertEqual(errors, [])
      self.assertNotIn(sc.COMBINE_AT | 2, code)
      self.assertIn("does not let the player pick", " ".join(self.build("combine run lots (0, 1) at 1 -> var(v);")[1]))
      self.assertIn("needs at <n>", " ".join(self.build("combine option litter (0, 1) -> var(v);")[1]))
      self.assertTrue(self.build("combine status litter (0, 1) at 1 -> var(v);")[1])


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

   def test_errors(self) -> None:
      """!Unknown choosers, and weights or every-picks without a choice.
      @return None
      """
      self.refused("result_chooser: one of first, player, random, best",
                   lambda d: method(d, "lots").update(result_chooser="anyone"))
      self.refused("weighs its results", lambda d: method(d, "lots").pop("result_chooser"))
      self.refused("'every' needs a method", lambda d: method(d, "litter").update(
         result_chooser="first", results=method(d, "litter")["results"][1:2]))
      self.refused("weight", lambda d: method(d, "lots")["results"][0].update(weight=0))
      self.refused("weight", lambda d: method(d, "lots")["results"][0].update(weight=True))
      self.refused("weight", lambda d: method(d, "lots")["results"][0].update(weight="cand.species"))


if __name__ == "__main__":
   unittest.main()
