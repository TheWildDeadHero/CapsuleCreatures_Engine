#!/usr/bin/env python3
"""!Tests for the contact lists and call methods (tools/battlec/call.py, structure `calls`): the section's checks,
tables, ids and storage, a structure without it, the Python mirrors, the save image's Contacts section
(tools/save_layout.py) and the script statements (run by CTest, or directly)."""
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
from battlec import call as bcall  # noqa: E402
from battlec.emit import emit, emit_ids  # noqa: E402

## A parsed JSON object.
JsonDict = dict[str, Any]

## The fixture: the lists book and desk, the methods ask, fetch, knock and signal.
FIXTURE = ROOT / "tests/data/calls/battle.json"
## Its scripts manifest.
FIXTURE_SCRIPTS = ROOT / "tests/data/calls/scripts.json"
## A game with combination methods and no contact lists.
WITHOUT = ROOT / "tests/data/combine/battle.json"
## A contact and the caller.
PUPKIN: JsonDict = {"species": "Pupkin", "level": 6, "bond": 70}
CUBE: JsonDict = {"species": "Cube", "level": 8}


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


def method(name: str, **parts: Any) -> Callable[[JsonDict], None]:
   """!An edit of a call method.
   @param name   the method
   @param parts  keys to set (None: taken out)
   @return the edit
   """
   def edit(d: JsonDict) -> None:
      """!Sets the keys.
      @param d  the view
      @return None
      """
      found = next(m for m in d["calls"]["methods"] if m["name"] == name)
      for key, value in parts.items():
         if value is None:
            found.pop(key, None)
         else:
            found[key] = value
   return edit


def contact_list(index: int, **parts: Any) -> Callable[[JsonDict], None]:
   """!An edit of a contact list.
   @param index  the list
   @param parts  keys to set
   @return the edit
   """
   return lambda d: d["calls"]["lists"][index].update(parts)


class SectionTests(unittest.TestCase):
   """!The section compiles, emits and refuses what the engine cannot do."""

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
      """!The lists one after the other in the storage, the methods, the ids and the storage's size.
      @return None
      """
      c = compile_with()
      calls = c["calls"]
      self.assertEqual([(one["name"], one["first"], one["capacity"]) for one in calls["lists"]],
                       [("book", 0, 3), ("desk", 3, 2)])
      self.assertEqual([(m["name"], m["list"], m["direction"], m["check_name"]) for m in calls["methods"]],
                       [("ask", 0, "outgoing", None), ("fetch", 0, "outgoing", None),
                        ("knock", 0, "incoming", "call_check"), ("signal", 1, "incoming", "call_check")])
      self.assertEqual(len({one["key"] for one in [*calls["lists"], *calls["methods"]]}), 6)
      ids = emit_ids("battle.json", c)
      for line in ("CALL_LIST_DESK = 1;", "NUM_CALL_LISTS = 2;", "CALL_METHOD_SIGNAL = 3;", "NUM_CALL_METHODS = 4;"):
         self.assertIn(line, ids)
      self.assertIn(f"g_records[5 * {c['layout']['bytes']}];", emit("battle.json", c))

   def test_without(self) -> None:
      """!A structure without the section emits nothing of it.
      @return None
      """
      c = compile_with(path=WITHOUT)
      self.assertIsNone(c["calls"])
      self.assertNotIn("capsule/call", emit("battle.json", c))
      self.assertNotIn("CALL_LIST", emit_ids("battle.json", c))
      self.assertNotIn("contacts", sl.sections_of(c))

   def test_beside_combinations(self) -> None:
      """!With combination methods the section's expressions follow theirs in the one list.
      @return None
      """
      plain = compile_with(path=WITHOUT)

      def add(d: JsonDict) -> None:
         """!Adds a list and a method.
         @param d  the view
         @return None
         """
         d["calls"] = {"lists": [{"name": "book", "capacity": 2}],
                       "methods": [{"name": "ask", "list": "book", "odds": {"value": "callee.bond"}}]}
      both = compile_with(add, WITHOUT)
      before = len(plain["combine"]["exprs"])
      self.assertEqual(len(both["combine"]["exprs"]), before + 1)
      self.assertEqual(both["calls"]["methods"][0]["odds"], before)
      self.assertEqual(both["combine"]["methods"], plain["combine"]["methods"])

   def test_list_checks(self) -> None:
      """!Names, capacities, the platform's limits, what `accepts` may read.
      @return None
      """
      self.refused("one or more contact lists", lambda d: d.update(calls={"lists": []}))
      self.refused("one or more contact lists", lambda d: d.update(calls={}))
      self.refused(r"lists\[1\].name.*there twice", contact_list(1, name="book"))
      self.refused(r"lists\[0\].name", contact_list(0, name="The Book"))
      self.refused(r"lists\[0\].label", contact_list(0, label=""))
      self.refused(r"lists\[0\].capacity", contact_list(0, capacity=0))
      self.refused(r"lists\[0\].capacity", contact_list(0, capacity=255))
      self.refused("unknown", contact_list(0, size=3))
      self.refused(r"lists\[0\].accepts", contact_list(0, accepts="callee.nothing"))
      self.refused("random|chance", contact_list(0, accepts="random(4)"))

      def many(d: JsonDict) -> None:
         """!Five lists.
         @param d  the view
         @return None
         """
         d["calls"]["lists"] += [{"name": f"l{k}", "capacity": 1} for k in range(3)]
      self.assertEqual(len(compile_with(many)["calls"]["lists"]), 5)
      self.refused("at most 4 on this platform", many, "gba")
      self.refused("127 contacts in all|129 contacts in all", contact_list(0, capacity=127), "gba")

   def test_method_checks(self) -> None:
      """!A method's list, direction, step effect, fee, odds, arrival and changes.
      @return None
      """
      self.refused("not a contact list .book, desk.", method("ask", list="attic"))
      self.refused(r"methods\[0\].direction", method("ask", direction="sideways"))
      self.refused(r"methods\[2\].check", method("knock", check=None))
      self.refused(r"methods\[2\].check", method("knock", check="nothing"))
      self.refused("only an incoming call is checked", method("ask", check="call_check"))
      self.refused("only an outgoing call has a fee", method("knock", fee={"value": 1}))
      self.refused(r"methods\[0\].fee.value", method("ask", fee={}))
      self.refused(r"methods\[0\].odds.value", method("ask", odds={"out_of": 10}))
      self.refused(r"methods\[0\].odds.out_of", method("ask", odds={"value": 1, "out_of": 0}))
      self.refused("arrived and lost need", method("fetch", arrives=None))
      self.refused(r"changes.answered\[0\].role", method("ask", changes={"answered": [{"role": "level", "value": 1}]}))
      self.refused(r"changes.answered\[0\].role", method("ask", changes={"answered": [{"role": "glow", "value": 1}]}))
      self.refused(r"changes.answered\[0\].value", method("ask", changes={"answered": [{"role": "bond"}]}))
      self.refused("unknown", method("ask", changes={"sometimes": []}))
      self.refused("ring", lambda d: d["calls"]["scripts"].update(ring=""))


class MirrorTests(unittest.TestCase):
   """!What the studio shows of a call (the numbers of tests/call_tests.cpp)."""

   def test_accepts(self) -> None:
      """!What joins the book.
      @return None
      """
      c = compile_with()
      self.assertTrue(bcall.accepts(c, "book", PUPKIN, CUBE))
      self.assertFalse(bcall.accepts(c, "book", PUPKIN, CUBE, {"alike": 2}))
      self.assertFalse(bcall.accepts(c, "book", {"species": "Wyrmling", "level": 6}))
      self.assertTrue(bcall.accepts(c, "desk", {"species": "Wyrmling", "level": 6}))
      with self.assertRaises(bc.ManifestError):
         bcall.accepts(c, "attic", PUPKIN)

   def test_preview(self) -> None:
      """!The odds, fee, rest, changes and the way there.
      @return None
      """
      c = compile_with()
      ask = bcall.call_preview(c, "ask", PUPKIN, CUBE, {"contacts": 1})
      self.assertTrue(ask["requires"])
      self.assertEqual((ask["odds"], ask["out_of"], ask["fee"], ask["rest"], ask["after"]), (78, 100, 60, 6, None))
      self.assertEqual(ask["changes"]["answered"], {"bond": 80, "mark": 80})
      self.assertEqual(ask["changes"]["unanswered"], {"bond": 10})
      self.assertFalse(bcall.call_preview(c, "ask", PUPKIN, CUBE, game={"flag.line_cut": 1})["requires"])
      self.assertEqual(bcall.call_preview(c, "ask", {**PUPKIN, "bond": 250}, CUBE, {"calls": 4})["changes"]["answered"],
                       {"bond": 255, "mark": 255})   # within what the role holds
      fetch = bcall.call_preview(c, 1, PUPKIN, CUBE)
      self.assertEqual((fetch["odds"], fetch["after"], fetch["arrive_odds"], fetch["arrive_out_of"], fetch["rest"]),
                       (None, 12, 1, 1, 30))


class SaveTests(unittest.TestCase):
   """!The save image's Contacts section."""

   def test_payload(self) -> None:
      """!The heads, then every contact; a list, a method or a place the structure does not have.
      @return None
      """
      c = compile_with()
      size = c["layout"]["bytes"]
      calls = c["calls"]
      self.assertEqual(sl.sections_of(c)["contacts"], sl.CONTACTS_HEAD_BYTES + 2 * sl.CONTACT_LIST_BYTES +
                       5 * (sl.CONTACT_BYTES + size))
      held = {"desk": [{"record": b"\x07" * size, "calls": 3, "rest": 9, "steps": 12, "state": "coming",
                        "method": "signal"}]}
      payload = sl.contacts_payload(c, held)
      heads = sl.CONTACTS_HEAD_BYTES + 2 * sl.CONTACT_LIST_BYTES
      self.assertEqual(payload[:heads], sl.u32(c["layout"]["record_hash"]) + sl.u16(size) + b"\x02" +
                       sl.u32(calls["lists"][0]["key"]) + b"\x00" + sl.u32(calls["lists"][1]["key"]) + b"\x01")
      self.assertEqual(payload[heads:], sl.u16(3) + sl.u16(9) + sl.u16(12) + b"\x01\x00" +
                       sl.u32(calls["methods"][3]["key"]) + b"\x07" * size)
      self.assertIn(payload, sl.image(c, {}, contacts=held))
      self.assertEqual(sl.contacts_payload(compile_with(path=WITHOUT)), b"")
      for wrong in ({"attic": []}, {"desk": [{"record": b""}] * 3}, {"desk": [{"record": b"", "method": "call"}]}):
         with self.assertRaises(bc.ManifestError):
            sl.contacts_payload(c, wrong)


class ScriptTests(unittest.TestCase):
   """!The contact statements and the events' scripts."""

   def compile(self, body: str, battle: Path = FIXTURE, events: str = "call_rings call_arrives call_lost"
               ) -> tuple[bytes, str]:
      """!Compiles one script over a battle.
      @param body    the script's statements
      @param battle  the battle manifest
      @param events  the scripts that are there besides
      @return (the code, the error messages)
      """
      with tempfile.TemporaryDirectory() as tmp:
         d = Path(tmp)
         others = "".join(f"script {name} {{\n}}\n" for name in ["orb_hatch", *events.split()])
         (d / "s.cscript").write_text("flag line_cut;\nvar charm : u8;\nvar v : u16;\n" + others + "script t {\n" +
                                      body + "\n}\n", encoding="utf-8")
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

   def test_bytes(self) -> None:
      """!The kind, the list or the method, the operands, the role, the money variable and the result.
      @return None
      """
      op = sc.OP["Contact"]
      const8, var16 = 0, bytes([1, 0])   # `var(v)` is the second variable
      role = compile_with()["layout"]["custom_ids"]["bond"]
      cases = {"contact count desk -> var(v);": ("count", 1, b"", b""),
               "contact drop desk 1 -> var(v);": ("drop", 1, bytes([const8, 1]), b""),
               "contact meet book 2 5 -> var(v);": ("meet", 0, bytes([const8, 2, const8, 5]), b""),
               "contact status fetch 1 -> var(v);": ("status", 1, bytes([const8, 1]), b""),
               "contact call ask 1 pay var(v) -> var(v);": ("call", 0, bytes([const8, 1]), var16),
               "contact call ask 1 -> var(v);": ("call", 0, bytes([const8, 1]), b"\xff\xff"),
               "contact role book 1 bond -> var(v);": ("role", 0, bytes([const8, 1, role]), b""),
               "contact answer signal -> var(v);": ("answer", 3, b"", b"")}
      for text, (kind, index, operands, money) in cases.items():
         with self.subTest(text):
            code, errors = self.compile(text)
            self.assertEqual(errors, "")
            self.assertIn(bytes([op, sc.CONTACT_KINDS.index(kind), index]) + operands + money + var16, code)

   def test_refused(self) -> None:
      """!Names that are none, a method the statement does not fit, a game without contact lists, a missing script.
      @return None
      """
      for text, pattern in (("contact count attic -> var(v);", "book, desk"),
                            ("contact call signal 0 -> var(v);", "signal"),
                            ("contact answer ask -> var(v);", "ask"),
                            ("contact role book 0 nothing -> var(v);", "nothing"),
                            ("contact count book;", "->")):
         with self.subTest(text):
            _code, errors = self.compile(text)
            self.assertIn(pattern, errors)
      _code, errors = self.compile("contact count book -> var(v);", WITHOUT, "")
      self.assertIn("contact list", errors)
      _code, errors = self.compile("", events="call_rings call_arrives")
      self.assertIn("call_lost", errors)


if __name__ == "__main__":
   unittest.main()
