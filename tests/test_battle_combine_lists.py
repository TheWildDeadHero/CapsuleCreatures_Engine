#!/usr/bin/env python3
"""!Tests for the lists a combination's result inherits by choice in the battle compiler (tools/battlec/combine.py):
the compiled lists, the candidates of the Python preview on the neutral fixture tests/data/combine_lists (the cases
tests/combine_list_tests.cpp runs in C++) and the errors (run by CTest, or directly)."""
from __future__ import annotations

import sys
import unittest
from collections.abc import Callable
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import battle_compiler as bc  # noqa: E402
from battlec import combine as cb  # noqa: E402

## A parsed JSON object.
JsonDict = dict[str, Any]

## The neutral fixture.
FIXTURE = ROOT / "tests/data/combine_lists/battle.json"

## The inputs of the C++ test: their skills overlap in Frost (2).
FIRST = {"species": "Pixlet", "level": 10, "skill": [1, 2, 0], "skill_points": [30, 100, 0]}
SECOND = {"species": "Pupkin", "level": 10, "skill": [2, 9, 0], "skill_points": [100, 30, 0]}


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


class CandidateTests(unittest.TestCase):
   """!The Python preview's candidates are what the C++ test checks."""

   @classmethod
   def setUpClass(cls) -> None:
      """!Compiles the fixture once.
      @return None
      """
      ## The compiled fixture.
      cls.c = compile_with()

   def look(self, name: str, *records: JsonDict) -> list[list[tuple[str, int]]]:
      """!The candidates of a method's lists for a Pixlet.
      @param name     method
      @param records  the inputs
      @return per list its (name, amount) pairs
      """
      return [[(e["name"], e["amount"]) for e in x["entries"]]
              for x in cb.list_candidates(self.c, name, "Pixlet", list(records))]

   def test_values(self) -> None:
      """!Each value once, in the inputs' order; the formula, its cap, the names, a single input's loss.
      @return None
      """
      skills, colours = self.look("blend", FIRST, SECOND)
      self.assertEqual(skills, [("Blaze", 20), ("Frost", 105), ("9", 20)])
      self.assertEqual([name for name, _amount in colours], ["Red", "Blue", "Green", "White"])
      top = {"species": "Pixlet", "level": 10, "skill": [3], "skill_points": [127]}
      self.assertEqual(self.look("blend", top, top)[0], [("Gale", 127)])
      one = {**FIRST, "skill": [1, 3, 2], "skill_points": [30, 4, 100]}
      self.assertEqual(self.look("train", one), [[("1", 20), ("2", 90)]])
      moves = [m["name"] for m in bc.view_of(FIXTURE)["moves"]]
      self.assertEqual(self.look("study", FIRST, {**SECOND, "skill": [3, 2, 4]}), [[(moves[2], 1), (moves[3], 1)]])

   def test_places(self) -> None:
      """!A per-stat role by its stats' names from one input; counters both have, the others left out.
      @return None
      """
      genes, colours = self.look("traits", {**FIRST, "affinity": [4, 1, 1, 1]},
                                 {**SECOND, "stat_genes": {"vigor": 15, "pace": 3}, "affinity": [1, 0, 1, 1]})
      self.assertEqual(genes[0], ("vigor", 15))
      self.assertEqual(dict(genes)["pace"], 3)
      self.assertEqual(colours, [("1", 5), ("3", 2), ("4", 2)])

   def test_defaults(self) -> None:
      """!A list with its role alone: every entry, in order, the result's own kept, no formula.
      @return None
      """
      c = compile_with(lambda d: method(d, "study").update(lists=[{"role": "skill"}, {"role": "stat_genes"}]))
      first, second = cb.method_of(c, "study")[1]["lists"]
      self.assertEqual((first["entries"], first["limit"], first["chooser"], first["fill"], first["from"]),
                       ("values", 3, "ordered", True, None))
      self.assertEqual((second["entries"], second["limit"], second["amount"]), ("places", 5, cb.NO_EXPR))
      self.assertEqual(cb.method_of(compile_with(lambda d: method(d, "study").pop("lists")), "study")[1]["lists"], [])


class ErrorTests(unittest.TestCase):
   """!What the compiler refuses."""

   def refused(self, words: str, *lists: JsonDict, name: str = "study") -> None:
      """!Checks that a method's lists are refused.
      @param words  part of the message
      @param lists  the lists
      @param name   the method
      @return None
      """
      with self.assertRaisesRegex(bc.ManifestError, words):
         compile_with(lambda d: method(d, name).update(lists=list(lists)))

   def test_roles(self) -> None:
      """!Roles that are no list, amounts that do not lie beside one, one role twice.
      @return None
      """
      self.refused(r"lists\[0\].role: a stored per-stat or custom role", {"role": "species"})
      self.refused(r"lists\[0\].role", {})
      self.refused("another custom role of 3 elements", {"role": "skill", "amounts": "affinity"})
      self.refused("another custom role of 3 elements", {"role": "skill", "amounts": "skill"})
      self.refused("the places are amounts themselves",
                   {"role": "skill", "entries": "places", "amounts": "skill_points"})
      self.refused("entries: one of", {"role": "stat_genes", "entries": "values"})
      self.refused("entries: one of", {"role": "skill", "entries": "all"})
      self.refused("skill is in another list", {"role": "skill"}, {"role": "skill"})
      self.refused("skill_points is in another list", {"role": "skill", "amounts": "skill_points"},
                   {"role": "skill_points"})
      self.refused("at most 4 lists", *[{"role": "skill"}] * (cb.MAX_LISTS + 1))

   def test_settings(self) -> None:
      """!The other keys' values, and an entry where there is none.
      @return None
      """
      self.refused("from: a slot role", {"role": "skill", "from": "c"})
      self.refused("limit", {"role": "skill", "limit": 4})
      self.refused("limit", {"role": "skill", "limit": 0})
      self.refused("chooser: one of", {"role": "skill", "chooser": "best"})
      self.refused("fill: true or false", {"role": "skill", "fill": 1})
      self.refused("names: one of", {"role": "skill", "names": "texts"})
      self.refused("a name for each of the 4 places", {"role": "affinity", "entries": "places", "names": ["Red"]})
      self.refused("amount", {"role": "skill", "amount": "entry.most"})
      self.refused("colour", {"role": "skill", "colour": 1})
      with self.assertRaisesRegex(bc.ManifestError, "entry"):
         compile_with(lambda d: method(d, "study").update(level="entry.best"))


if __name__ == "__main__":
   unittest.main()
