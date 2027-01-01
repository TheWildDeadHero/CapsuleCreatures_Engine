#!/usr/bin/env python3
"""!Tests for tools/usage_exclude.py (D-36 package 3, the exclusion manifest): the engine modules an nm listing's
objects reference, the manifest generated from a report and those references, its check (errors, stale items,
suggestions), its shape, the command line, and the script compiler's --exclude (small invented reports and listings;
the test script app's scripts); D-52: the effect VM items (generated, checked, the CMake lists) and the battle
compiler's --exclude and effect usage (the Starter sample); D-53: the lists are every Op, Ref and Hook of effect.h
(read the same way by cmake/exclude.cmake), each item has a cut point, the samples' manifests match their usage."""
from __future__ import annotations

import io
import json
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from typing import Any

## The engine's root.
ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))

import battle_compiler  # noqa: E402
import script_compiler  # noqa: E402
import usage  # noqa: E402
import usage_exclude as ux  # noqa: E402

## D-53: the enum of each effect list (capsule/battle/effect.h).
EFFECT_ENUMS = {"effect_ops": "Op", "effect_refs": "Ref", "effect_hooks": "Hook"}
## D-53: the reads with no code in any build (nothing to cut: they read 0).
NO_CODE_REFS = ("MoveField",)
## The script test app's scripts.
TEST_SCRIPTS = ROOT / "apps" / "test_script" / "data" / "scripts.json"
## An `nm -A -P -u` listing: a game object referencing capsule::seq::start() and capsule::rng::next() (the core's), a
## second referencing capsule::growth::find(int) twice, a defined symbol (not a reference) and a C function.
LISTING = """\
build/CMakeFiles/capsule_demo.dir/src/game.cpp.o: _ZN7capsule3seq5startEv U
build/CMakeFiles/capsule_demo.dir/src/game.cpp.o: _ZN7capsule3rng4nextEv U
build/CMakeFiles/capsule_demo.dir/src/scene.cpp.o: _ZN7capsule6growth4findEi U
build/CMakeFiles/capsule_demo.dir/src/scene.cpp.o: _ZN7capsule6growth4findEi U
build/CMakeFiles/capsule_demo.dir/src/scene.cpp.o: _ZN7capsule7storage3putEv T 0 4
build/CMakeFiles/capsule_demo.dir/src/scene.cpp.o: memcpy U
"""
## The Starter sample's battle data (its logic reads time_of_day, battle_kind and base_stat, emits RecruitRate and
## KeepItem and handles recruited; it uses none of TransformsWith, encounter_method, map_kind and caught).
STARTER = ROOT / "samples" / "starter" / "battle.json"
## The script VM's ops of the invented game.
OPS = ["End", "Msg", "Nursery", "ItemGive"]


def report(script_ops: dict[str, int] | None = None) -> dict[str, Any]:
   """!An invented usage report: storage used, seq / growth / combine / monster unused.
   @param script_ops  the scripts' opcodes (script.op), or None for a game without scripts
   @return it
   """
   modules = {m: {"used": False, "by": []} for m in ux.EXCLUDABLE_MODULES}
   modules["storage"] = {"used": True, "by": ["battle.feature"]}
   modules["core"] = {"used": True, "by": ["base"]}
   used = {} if script_ops is None else {ux.SCRIPT_OP_CATEGORY: script_ops}
   return {"schema": usage.REPORT_SCHEMA, "game": "demo", "modules": modules, "used": used}


def refs() -> dict[str, dict[str, str]]:
   """!LISTING's references.
   @return parse_references()'s result
   """
   return ux.parse_references(LISTING, list(report()["modules"]))


class ExcludeTests(unittest.TestCase):
   """!parse_references(), generate(), check(), validate() and the command line."""

   def test_references(self) -> None:
      """!Undefined engine symbols, by module and object; defined symbols and C functions are not references."""
      self.assertEqual(refs(), {"seq": {"src/game.cpp.o": "_ZN7capsule3seq5startEv"},
                                "core": {"src/game.cpp.o": "_ZN7capsule3rng4nextEv"},
                                "growth": {"src/scene.cpp.o": "_ZN7capsule6growth4findEi"}})

   def test_generate(self) -> None:
      """!Unused modules no object references, and the ops no script emits."""
      manifest = ux.generate(report({"End": 3, "Msg": 2, "Nursery": 0}), refs(), OPS, "usage/demo.json")
      self.assertEqual(ux.names(manifest, "modules"), ["combine", "monster"])
      self.assertEqual(ux.names(manifest, "script_ops"), ["Nursery", "ItemGive"])
      self.assertEqual(manifest["modules"][0]["reason"], ux.MODULE_REASON)
      self.assertEqual(ux.validate(json.loads(ux.manifest_text(manifest))), manifest)
      # a game without scripts excludes no ops
      self.assertEqual(ux.generate(report(), {}, OPS)["script_ops"], [])

   def test_check(self) -> None:
      """!Errors, stale items and suggestions."""
      manifest = {"schema": ux.SCHEMA,
                  "modules": [{"name": n} for n in ("seq", "storage", "core", "combine", "combine", "lost")],
                  "script_ops": [{"name": n} for n in ("Msg", "Gone")]}
      found = ux.check(manifest, report({"End": 1, "Msg": 2}), refs(), OPS)
      self.assertEqual(found.errors, [
         "modules: combine is listed more than once",
         "module seq is excluded but src/game.cpp.o references it (_ZN7capsule3seq5startEv)",
         "module storage is excluded but used: battle.feature (the usage report)",
         f"module core: cannot be excluded (excludable: {', '.join(ux.EXCLUDABLE_MODULES)})",
         "script op Msg is excluded but the scripts emit it 2 times"])
      self.assertEqual(found.warnings, ["module lost: this engine has no such module (a stale exclusion)",
                                        "script op Gone: the script VM has no such op (a stale exclusion)"])
      self.assertEqual(found.suggestions, ["module monster: nothing uses it; it could be excluded",
                                           "script op Nursery: no script emits it; it could be excluded",
                                           "script op ItemGive: no script emits it; it could be excluded"])
      self.assertTrue(ux.findings_text(found).endswith("exclude_check: 5 errors, 2 warnings, 3 suggestions\n"))
      # the generated manifest passes its own check
      clean = ux.generate(report({"End": 1}), refs(), OPS)
      self.assertEqual(ux.check(clean, report({"End": 1}), refs(), OPS).errors, [])

   def test_unreadable(self) -> None:
      """!An object nm cannot read (Xcode's nm and LTO bitcode) is listed, the others are read, and the check warns."""
      game, bad = "build/CMakeFiles/capsule_demo.dir/src/game.cpp.o", "build/CMakeFiles/capsule_demo.dir/src/bad.o"

      def fake_nm(nm: str, files: list[str]) -> str | None:
         """!Lists LISTING's lines of the files given, refusing a run that includes bad.o."""
         given = [f.replace("\\", "/") for f in files]   # str(Path) uses backslashes on Windows
         if bad in given:
            return None
         return "".join(line + "\n" for line in LISTING.splitlines() if line.split(":")[0] in given)

      real = ux.run_nm
      ux.run_nm = fake_nm
      try:
         unreadable: list[str] = []
         found = ux.read_references([Path(game), Path(bad)], "nm", list(report()["modules"]), unreadable)
      finally:
         ux.run_nm = real
      self.assertEqual(unreadable, ["src/bad.o"])
      self.assertEqual(sorted(found), ["core", "seq"])
      warnings = ux.check({"schema": ux.SCHEMA}, report(), found, OPS, unreadable).warnings
      self.assertEqual(len(warnings), 1)
      self.assertIn("could not read 1 object file(s) (first: src/bad.o)", warnings[0])

   def test_effect_items(self) -> None:
      """!D-52: a game with battle data excludes the effect items its programs do not use; the check refuses an
      excluded one they use, warns about one this engine cannot exclude and suggests the rest; a game without
      battle data judges none."""
      battle = report()
      battle["used"] = {ux.BATTLE_CATEGORY: {"species": 3}, "effect.op": {"RecruitRate": 2, "Push8": 9},
                        "effect.ref": {"map_kind": 1, "hp": 4}, "effect.hook": {"recruited": 1}}
      manifest = ux.generate(battle, {}, OPS)
      # D-53: every item but the used ones, in enum order
      all_ops, all_refs, all_hooks = (ux.EFFECT_LISTS[key][1] for key in ("effect_ops", "effect_refs", "effect_hooks"))
      self.assertEqual(ux.names(manifest, "effect_ops"), [o for o in all_ops if o not in ("RecruitRate", "Push8")])
      self.assertEqual(ux.names(manifest, "effect_refs"), [r for r in all_refs if r not in ("map_kind", "hp")])
      self.assertEqual(ux.names(manifest, "effect_hooks"), [h for h in all_hooks if h != "recruited"])
      self.assertEqual(manifest["effect_ops"][0]["reason"], ux.EFFECT_REASON)
      self.assertEqual(ux.validate(json.loads(ux.manifest_text(manifest))), manifest)
      self.assertEqual(ux.check(manifest, battle, {}, OPS).errors, [])
      for key in ux.EFFECT_LISTS:   # a game without battle data judges none
         self.assertEqual(ux.generate(report(), {}, OPS)[key], [])
      bad = {"schema": ux.SCHEMA, "effect_ops": [{"name": "RecruitRate"}, {"name": "NoSuchOp"}],
             "effect_refs": [{"name": "caught"}, {"name": "caught"}], "effect_hooks": [{"name": "recruited"}]}
      found = ux.check(bad, battle, {}, OPS)
      self.assertEqual(found.errors, ["effect_refs: caught is listed more than once",
                                      "effect op RecruitRate is excluded but the effect programs use it 2 times",
                                      "effect hook recruited is excluded but the effect programs use it 1 times"])
      self.assertEqual(len(found.warnings), 1)
      self.assertIn("effect op NoSuchOp: the effect VM has no such item (a stale exclusion)", found.warnings[0])
      self.assertIn("effect read battle_kind: no effect program uses it; it could be excluded", found.suggestions)
      for listed in ("map_kind", "caught"):   # used, or already excluded
         self.assertNotIn(f"effect read {listed}: no effect program uses it; it could be excluded", found.suggestions)

   def test_effect_lists(self) -> None:
      """!D-53: EFFECT_LISTS are every entry of effect.h's Op, Ref and Hook enums, in order, in the effect compiler's
      spelling (its tables: OPS, REFS, HOOKS); the core ops are ops."""
      ec = battle_compiler.ec
      self.assertEqual(ux.EFFECT_LISTS["effect_ops"][1], tuple(name for name, *_rest in ec.OPS))
      self.assertEqual(ux.EFFECT_LISTS["effect_refs"][1], tuple(ec.REFS))
      self.assertEqual(ux.EFFECT_LISTS["effect_hooks"][1], tuple(h["name"] for h in ec.HOOKS))
      for key, enum in EFFECT_ENUMS.items():
         self.assertEqual(len(ux.EFFECT_LISTS[key][1]), len(ux.effect_enum(enum)), key)
         self.assertGreater(len(ux.EFFECT_LISTS[key][1]), 0, key)
      self.assertTrue(set(ux.CORE_EFFECT_OPS) <= set(ux.EFFECT_LISTS["effect_ops"][1]))
      self.assertEqual(ux.snake_case("FieldEffectActive"), "field_effect_active")
      self.assertEqual(ux.effect_enum("NoSuchEnum"), [])

   def test_cmake_effect_lists(self) -> None:
      """!D-53: cmake/exclude.cmake reads the same enums (its capsule_exclude_effect_enum(), run by cmake -P) and has
      no hand-written list."""
      text = (ROOT / "cmake" / "exclude.cmake").read_text(encoding="utf-8")
      self.assertIsNone(re.search(r"^set\(CAPSULE_EXCLUDABLE_EFFECT_", text, re.MULTILINE))
      cmake = shutil.which("cmake")
      if cmake is None:
         self.skipTest("no cmake")
      start = text.index("function(capsule_exclude_effect_enum")
      function = text[start:text.index("endfunction()", start) + len("endfunction()")]
      header = ROOT / "include" / "capsule" / "battle" / "effect.h"
      calls = "".join(f'capsule_exclude_effect_enum("{header.as_posix()}" {enum} names)\n'
                      f'message(STATUS "{enum}=${{names}}")\n' for enum in EFFECT_ENUMS.values())
      with tempfile.TemporaryDirectory() as tmp:
         script = Path(tmp) / "enums.cmake"
         script.write_text(function + "\n" + calls, encoding="utf-8")
         done = subprocess.run([cmake, "-P", str(script)], capture_output=True, text=True, check=False)
      self.assertEqual(done.returncode, 0, done.stderr)
      read = dict(line.split("-- ", 1)[1].split("=", 1) for line in done.stdout.splitlines() if "=" in line)
      for key, enum in EFFECT_ENUMS.items():
         self.assertEqual(read[enum].split(";"), ux.effect_enum(enum), enum)

   def test_every_item_has_a_cut_point(self) -> None:
      """!D-53: every effect op, read and hook is named by a cut point in the engine's sources (op_cut() / all_cut(),
      ref_cut(), hook_kept(): capsule/battle/effect_cuts.h); MoveField has no code in any build."""
      text = "".join(p.read_text(encoding="utf-8") for p in sorted((ROOT / "src").rglob("*.[ch]*")))
      ops = set(re.findall(r"op_cut\((?:effect::)?Op::(\w+)\)", text))
      for group in re.findall(r"all_cut\(\{([^}]*)\}\)", text):
         ops |= set(re.findall(r"Op::(\w+)", group))
      refs = set(re.findall(r"ref_cut\((?:effect::)?Ref::(\w+)\)", text))
      hooks = set(re.findall(r"hook_kept\((?:battle::)?(?:effect::)?Hook::(\w+)\)", text))
      self.assertEqual([o for o in ux.effect_enum("Op") if o not in ops], [])
      self.assertEqual([r for r in ux.effect_enum("Ref") if r not in refs], list(NO_CODE_REFS))
      self.assertEqual([h for h in ux.effect_enum("Hook") if h not in hooks], [])

   def test_sample_manifests(self) -> None:
      """!D-53: the exclusion fixture leaves every effect item out; the Starter's manifest leaves out exactly the effect
      items its battle data's logic does not use (its check stays clean, and it shows the cut)."""
      fixture = ux.load(ROOT / "tests" / "exclude_build" / "game" / "reference" / "exclude.json")
      for key, (_category, items) in ux.EFFECT_LISTS.items():
         self.assertEqual(tuple(ux.names(fixture, key)), items, key)
      with usage.collecting() as shared:
         c = battle_compiler.compile_battle(STARTER, [])
      used = usage.merge_records([battle_compiler.battle_usage(c), shared.used])
      starter = ux.load(ROOT / "apps" / "starter_battle" / "reference" / "exclude.json")
      generated = ux.generate({"used": used}, {}, OPS)
      for key in ux.EFFECT_LISTS:
         self.assertEqual(ux.names(starter, key), ux.names(generated, key), key)
      self.assertEqual(ux.check(starter, {"used": used}, {}, OPS).errors, [])

   def test_cmake_list(self) -> None:
      """!cmake/exclude.cmake's CAPSULE_EXCLUDABLE_MODULES is EXCLUDABLE_MODULES (step 3B compiles them out)."""
      text = (ROOT / "cmake" / "exclude.cmake").read_text(encoding="utf-8")
      found = re.search(r"^set\(CAPSULE_EXCLUDABLE_MODULES ([^)]*)\)", text, re.MULTILINE)
      self.assertIsNotNone(found)
      self.assertEqual(tuple(found[1].split()), ux.EXCLUDABLE_MODULES)

   def test_validate(self) -> None:
      """!The schema, the keys and the items' shape."""
      for bad in ({"schema": "x"}, {"schema": ux.SCHEMA, "extra": 1}, {"schema": ux.SCHEMA, "modules": "seq"},
                  {"schema": ux.SCHEMA, "modules": ["seq"]}, {"schema": ux.SCHEMA, "script_ops": [{"op": "End"}]}):
         with self.assertRaises(ux.ExcludeError):
            ux.validate(bad)

   def test_command_line(self) -> None:
      """!`exclude` writes the manifest; `exclude-check` fails on an error and writes the findings."""
      with tempfile.TemporaryDirectory() as tmp:
         folder = Path(tmp) / "usage"
         folder.mkdir()
         path = folder / "demo.json"
         path.write_text(json.dumps(report({"End": 1, "Message": 1})), encoding="utf-8")
         out, findings = folder / "demo.exclude.json", folder / "demo.exclude-check.txt"
         with redirect_stdout(io.StringIO()):
            self.assertEqual(usage.main(["exclude", str(path), "--out", str(out)]), 0)
            written = ux.load(out)
            self.assertEqual(written["generated_from"], "usage/demo.json")
            self.assertIn("monster", ux.names(written, "modules"))
            self.assertEqual(usage.main(["exclude-check", str(out), str(path), "--out", str(findings)]), 0)
            written["script_ops"].append({"name": "Message"})
            out.write_text(ux.manifest_text(written), encoding="utf-8")
            self.assertEqual(usage.main(["exclude-check", str(out), str(path), "--out", str(findings)]), 1)
         self.assertIn("error: script op Message is excluded", findings.read_text(encoding="utf-8"))


class CompilerTests(unittest.TestCase):
   """!The script compiler's --exclude."""

   def test_excluded_op(self) -> None:
      """!An excluded op the scripts emit is an error at the statement; without it the compile is clean."""
      clean = script_compiler.compile_file(TEST_SCRIPTS)
      self.assertEqual(clean.errors(), [])
      emitted = sorted(n for n, c in clean.op_counts.items() if c > 0)
      op = "Message" if "Message" in emitted else emitted[0]
      comp = script_compiler.compile_file(TEST_SCRIPTS, excluded_ops=[op])
      errors = comp.errors()
      self.assertTrue(errors)
      self.assertTrue(all(op in e.message and e.line > 0 for e in errors))
      self.assertEqual(len({(e.file, e.line) for e in errors}), len(errors))   # once per statement

   def test_battle_usage_and_exclude(self) -> None:
      """!D-52: the battle compiler records the reads and hooks of the Starter's logic, and its --exclude refuses an
      excluded effect item the logic uses (naming it), accepts the ones it does not use and a bad manifest fails."""
      with usage.collecting() as shared:
         c = battle_compiler.compile_battle(STARTER, [])
      used = usage.merge_records([battle_compiler.battle_usage(c), shared.used])
      self.assertTrue({"time_of_day", "battle_kind", "base_stat"} <= set(used["effect.ref"]))
      self.assertNotIn("map_kind", used["effect.ref"])
      self.assertIn("recruited", used["effect.hook"])
      generated = ux.names(ux.generate({"used": used}, {}, OPS), "effect_ops")
      self.assertIn("TransformsWith", generated)
      self.assertNotIn("RecruitRate", generated)
      self.assertEqual([o for o in generated if o in used["effect.op"]], [])   # D-53: every op it does not use
      with tempfile.TemporaryDirectory() as tmp:
         manifest = Path(tmp) / "exclude.json"
         out = Path(tmp) / "battle.cpp"
         unused = {"schema": ux.SCHEMA, "effect_ops": [{"name": "TransformsWith"}],
                   "effect_refs": [{"name": "map_kind"}, {"name": "caught"}]}
         manifest.write_text(json.dumps(unused), encoding="utf-8")
         with redirect_stdout(io.StringIO()), redirect_stderr(io.StringIO()) as err:
            status = battle_compiler.main(["x", str(STARTER), str(out), "--exclude", str(manifest)])
         self.assertEqual(status, 0, err.getvalue())
         used_ones = {"schema": ux.SCHEMA, "effect_ops": [{"name": "RecruitRate"}],
                      "effect_hooks": [{"name": "recruited"}]}
         manifest.write_text(json.dumps(used_ones), encoding="utf-8")
         with redirect_stdout(io.StringIO()), redirect_stderr(io.StringIO()) as err:
            status = battle_compiler.main(["x", str(STARTER), str(out), "--exclude", str(manifest)])
         self.assertEqual(status, 1)
         self.assertIn("effect op RecruitRate is used 1 time(s)", err.getvalue())
         self.assertIn("effect hook recruited is used", err.getvalue())
         manifest.write_text("{}", encoding="utf-8")
         with redirect_stdout(io.StringIO()), redirect_stderr(io.StringIO()) as err:
            status = battle_compiler.main(["x", str(STARTER), str(out), "--exclude", str(manifest)])
         self.assertEqual(status, 1)
         self.assertIn(ux.SCHEMA, err.getvalue())

   def test_option(self) -> None:
      """!--exclude reads the manifest; a bad one fails the compile."""
      with tempfile.TemporaryDirectory() as tmp:
         manifest = Path(tmp) / "exclude.json"
         manifest.write_text(json.dumps({"schema": ux.SCHEMA, "script_ops": [{"name": "End"}]}), encoding="utf-8")
         out = Path(tmp) / "scripts.cpp"
         with redirect_stdout(io.StringIO()), redirect_stderr(io.StringIO()) as err:
            status = script_compiler.main(["x", str(TEST_SCRIPTS), str(out), "--exclude", str(manifest)])
         self.assertEqual(status, 1)
         self.assertIn("script op End is excluded", err.getvalue())
         manifest.write_text("{}", encoding="utf-8")
         with redirect_stdout(io.StringIO()), redirect_stderr(io.StringIO()) as err:
            status = script_compiler.main(["x", str(TEST_SCRIPTS), str(out), "--exclude", str(manifest)])
         self.assertEqual(status, 1)
         self.assertIn(ux.SCHEMA, err.getvalue())


if __name__ == "__main__":
   unittest.main()
