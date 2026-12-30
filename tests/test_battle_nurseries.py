#!/usr/bin/env python3
"""!Tests for several nurseries and for combinations out of the storage boxes (tools/battlec/nursery.py, combine.py):
the `nurseries` list's checks, tables and ids, a nursery's own experience and fee expressions, the Python mirrors, the
save image's Nursery section with several (tools/save_layout.py), and the script statements that name a nursery or a
storage slot (run by CTest, or directly)."""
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
import save_layout as sl  # noqa: E402
import script_compiler as sc  # noqa: E402
from battlec import nursery as bn  # noqa: E402
from battlec.combine import FLAG_FROM_BOXES  # noqa: E402

## A parsed JSON object.
JsonDict = dict[str, Any]

## The fixture with three nurseries: meadow, farm, pond.
FIXTURE = ROOT / "tests/data/combine_nurseries/battle.json"
## Its scripts manifest.
FIXTURE_SCRIPTS = ROOT / "tests/data/combine_nurseries/scripts.json"
## The same game with the one `nursery`.
SINGLE = ROOT / "tests/data/combine/battle.json"
## A held record.
PUPKIN: JsonDict = {"species": "Pupkin", "level": 3}


def compile_with(edit: Callable[[JsonDict], None] | None = None, path: Path = FIXTURE,
                 platform: str = "headless") -> JsonDict:
   """!Compiles a battle manifest after an edit of its merged view, from memory.
   @param edit      callable(merged view), or None
   @param path      the manifest
   @param platform  the platform
   @return compiled
   """
   data = bc.view_of(path)
   if edit is not None:
      edit(data)
   return bc.compile_battle(path, None, bc.sources_of(path, data), platform=platform)


class SectionTests(unittest.TestCase):
   """!The `nurseries` list compiles, emits and refuses what the engine cannot do."""

   def refused(self, pattern: str, edit: Callable[[JsonDict], None], platform: str = "headless") -> None:
      """!Asserts a compile error.
      @param pattern   regex of the message
      @param edit      the edit
      @param platform  the platform
      @return None
      """
      with self.assertRaisesRegex(bc.ManifestError, pattern):
         compile_with(edit, platform=platform)

   def test_tables(self) -> None:
      """!The nurseries in order, their tables and ids; the one `nursery` is a list of one without a name of its own.
      @return None
      """
      c = compile_with()
      self.assertEqual([(n["name"], n["slots"], n["method_name"], n["check_name"], n["odds_scale"])
                        for n in c["combine"]["nurseries"]],
                       [("meadow", 3, "nest", "nest_check", 100), ("farm", 2, "nest", "farm_check", 20),
                        ("pond", 2, "spawn", "farm_check", 1)])
      self.assertEqual(len({n["key"] for n in c["combine"]["nurseries"]}), 3)
      ids = "\n".join(bn.nursery_ids(c))
      for line in ("NURSERY_SLOTS = 3;", "NURSERY_MEADOW = 0;", "NURSERY_POND = 2;", "NUM_NURSERIES = 3;"):
         self.assertIn(line, ids)
      one = compile_with(path=SINGLE)
      self.assertEqual([n["name"] for n in one["combine"]["nurseries"]], [bn.DEFAULT_NURSERY_NAME])
      self.assertNotIn("NUM_NURSERIES", "\n".join(bn.nursery_ids(one)))

   def test_list_checks(self) -> None:
      """!Both keys, an empty list, names that are none or taken, too many on a platform, a method no nursery runs.
      @return None
      """
      self.refused("not both", lambda d: d.update(nursery=dict(d["nurseries"][0])))
      self.refused("a list of one or more", lambda d: d.update(nurseries=[]))
      self.refused(r"nurseries\[1\].name", lambda d: d["nurseries"][1].update(name="The Farm"))
      self.refused("name of two nurseries", lambda d: d["nurseries"][1].update(name="meadow"))
      self.refused(r"nurseries\[2\].method", lambda d: d["nurseries"][2].update(method="fusion"))
      self.refused("'spawn' is a nursery method", lambda d: d["nurseries"].pop())
      self.refused("unknown", lambda d: d["nurseries"][0].update(fees=True))

      def many(d: JsonDict) -> None:
         """!Five nurseries.
         @param d  the view
         @return None
         """
         d["nurseries"] += [{**d["nurseries"][0], "name": f"n{k}"} for k in range(2)]

      self.assertEqual(len(compile_with(many)["combine"]["nurseries"]), 5)
      self.refused("at most 4", many, platform="gba")

   def test_own_values(self) -> None:
      """!A nursery's own expressions: what they read, and what they refuse.
      @return None
      """
      self.refused(r"farm|nurseries\[1\].fee.value", lambda d: d["nurseries"][1]["fee"].update(value="a.level"))
      self.refused("random|chance", lambda d: d["nurseries"][1]["fee"].update(value="random(4)"))
      self.refused(r"nurseries\[1\].gain", lambda d: d["nurseries"][1].update(gain="fast"))
      c = compile_with()
      self.assertEqual(bc.nursery_gain_of(c, 3, 0), 2)               # the pipelines
      self.assertEqual(bc.nursery_fee_of(c, 1, 4, 2), 10 + 5)
      farm = {"nursery": "farm", "record": PUPKIN}
      self.assertEqual(bc.nursery_gain_of(c, 3, 1, count=2, **farm), 2 * 2 + 1)     # held.base_level * count + slot
      self.assertEqual(bc.nursery_fee_of(c, 2, 5, 2, slot=1, **farm), 2 * 100 + 5 + 1 + 1000)
      self.assertEqual(bc.nursery_fee_of(c, 2, 5, 2, nursery="pond", record=PUPKIN), 0)

   def test_from_boxes(self) -> None:
      """!A method's `from_boxes`: its flag, true or false only, not for a nursery's method.
      @return None
      """
      c = compile_with()
      flags = {m["name"]: bool(m["flags"] & FLAG_FROM_BOXES) for m in c["combine"]["methods"]}
      self.assertEqual({n for n, on in flags.items() if on}, {"fusion", "echo"})

      def on(name: str, value: Any) -> Callable[[JsonDict], None]:
         """!An edit of a method's from_boxes.
         @param name   the method
         @param value  the value
         @return the edit
         """
         return lambda d: next(m for m in d["combine_methods"] if m["name"] == name).update(from_boxes=value)

      self.refused("from_boxes", on("fusion", "yes"))
      self.refused("from_boxes", on("nest", True))


class SaveTests(unittest.TestCase):
   """!The save image's Nursery section with several nurseries."""

   def test_payload(self) -> None:
      """!Its version, its most bytes, every head before the records; a nursery past the structure's is refused.
      @return None
      """
      c = compile_with()
      size = c["layout"]["bytes"]
      self.assertEqual(sl.section_version(c, "nursery"), sl.NURSERY_VERSION_SEVERAL)
      self.assertEqual(sl.section_version(compile_with(path=SINGLE), "nursery"), 1)
      slots, count = 3 + 2 + 2, 3
      heads = sl.NURSERIES_HEAD_BYTES + count * sl.NURSERY_ENTRY_BYTES
      self.assertEqual(sl.sections_of(c)["nursery"], heads + slots * (sl.NURSERY_SLOT_BYTES + size) + count * size)
      payload = sl.nursery_payload(c, {}, None, {1: ({1: (4, 300, b"\x01" * size)}, b"\x02" * size)})
      self.assertEqual(payload[6], count)
      farm = payload[sl.NURSERIES_HEAD_BYTES + sl.NURSERY_ENTRY_BYTES:][:sl.NURSERY_ENTRY_BYTES]
      self.assertEqual(farm, sl.u32(c["combine"]["nurseries"][1]["key"]) + bytes([2, 0b10, 1]))
      self.assertEqual(payload[heads:heads + sl.NURSERY_SLOT_BYTES], bytes([4]) + sl.u32(300))
      self.assertEqual(len(payload), heads + sl.NURSERY_SLOT_BYTES + 2 * size)
      with self.assertRaises(bc.ManifestError):
         sl.nursery_payload(c, {}, None, {3: ({}, None)})


class ScriptTests(unittest.TestCase):
   """!The statements that name a nursery or a storage slot."""

   def compile(self, body: str, battle: Path = FIXTURE) -> tuple[bytes, str]:
      """!Compiles one script over a battle.
      @param body    the script's statements
      @param battle  the battle manifest
      @return (the code, the error messages)
      """
      with tempfile.TemporaryDirectory() as tmp:
         d = Path(tmp)
         (d / "s.cscript").write_text("var v : u16;\nscript orb_hatch {\n}\nscript t {\n" + body + "\n}\n",
                                      encoding="utf-8")
         (d / "scripts.json").write_text(json.dumps({"schema": "capsule.scripts/1", "sources": ["s.cscript"],
                                                     "battle": str(battle)}), encoding="utf-8")
         try:
            result = sc.compile_file(d / "scripts.json")
         except sc.ScriptError as e:
            return b"", str(e)
         return bytes(result.result["code"]), " ".join(str(x) for x in result.errors())

   def test_fixture(self) -> None:
      """!The fixture's scripts compile.
      @return None
      """
      self.assertEqual([str(e) for e in sc.compile_file(FIXTURE_SCRIPTS).errors()], [])

   def test_nursery(self) -> None:
      """!The nursery's index follows the kind; without a name the bytes are those of a game with one nursery.
      @return None
      """
      op, count = sc.OP["Nursery"], sc.NURSERY_KINDS.index("count")
      code, errors = self.compile("nursery count in pond -> var(v);")
      self.assertEqual(errors, "")
      self.assertIn(bytes([op, count | sc.NURSERY_NAMED, 2]), code)
      plain, errors = self.compile("nursery count -> var(v);")
      self.assertEqual((plain, errors), self.compile("nursery count -> var(v);", SINGLE))
      self.assertIn(bytes([op, count]), plain)
      _code, errors = self.compile("nursery count in attic -> var(v);")
      self.assertIn("not a nursery of the battle manifest's structure (meadow, farm, pond)", errors)
      _code, errors = self.compile("nursery count in nursery -> var(v);", SINGLE)
      self.assertEqual(errors, "")

   def test_boxes(self) -> None:
      """!`box N`: the mask after the count; a method that takes nothing out of the boxes refuses it.
      @return None
      """
      op, status = sc.OP["Combine"], sc.COMBINE_KINDS.index("status")
      code, errors = self.compile("combine status fusion (0, box 3) -> var(v);")
      self.assertEqual(errors, "")
      self.assertIn(bytes([op, status, 0, 2 | sc.COMBINE_BOXES, 0b10, 0, 0, 0, 3]), code)
      _code, errors = self.compile("combine status synthesis (0, box 3) -> var(v);")
      self.assertIn("the method takes nothing out of the", errors)


if __name__ == "__main__":
   unittest.main()
