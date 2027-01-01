#!/usr/bin/env python3
"""!The exclusion manifest (D-36 §5, package 3; docs/USAGE.md "Exclusion manifest"): the engine modules and script
ops a game does not build, generated from its usage report and its own object files, and checked against them.

A game names its manifest in `capsule.project/1` (`"exclude": "reference/exclude.json"`):

    {"schema": "capsule.exclude/1", "game": "starter_battle", "generated_from": "usage/starter_battle.json",
     "modules": [{"name": "seq", "reason": "..."}], "script_ops": [{"name": "Nursery", "reason": "..."}],
     "effect_ops": [{"name": "TransformsWith", "reason": "..."}],
     "effect_refs": [{"name": "map_kind", "reason": "..."}], "effect_hooks": [{"name": "recruited", "reason": "..."}]}

`generate()` lists what can be excluded: an excludable module (EXCLUDABLE_MODULES) that no usage record names and
that none of the game's object files references (their undefined symbols, by mangled namespace, as the link
comparison reads them: this finds a game's own C++ that calls an engine module, which no compiler sees), a
generic script op the game's scripts do not emit, and (D-52) an effect VM item (EFFECT_LISTS: D-53: every op,
read and hook, each with a cut point in the engine) that none of the game's effect programs uses. `check()` compares
a manifest with the report and the objects:

- error: an excluded item the game uses, a module that cannot be excluded, an item listed twice;
- warning: an item this engine does not have (a stale exclusion);
- suggestion: an item nothing uses that the manifest does not exclude.

Run by tools/usage.py (`exclude`, `exclude-check`), by the script compiler (`--exclude`: an excluded op a script
emits is an error at that statement) and by the battle compiler (`--exclude`: an excluded effect item the battle
data's logic uses is an error naming it). A parent build that sets CAPSULE_EXCLUDE to the manifest compiles the excluded
modules out of the engine library (step 3B, cmake/exclude.cmake).
"""
from __future__ import annotations

import json
import re
import subprocess
from collections.abc import Iterable, Mapping, Sequence
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

import usage

## The manifest's schema.
SCHEMA = "capsule.exclude/1"
## D-53: the header whose enums are the effect VM's items (cmake/exclude.cmake reads the same).
EFFECT_HEADER = usage.ENGINE_SOURCES.parent / "include" / "capsule" / "battle" / "effect.h"
## One `enum class NAME : uint8_t { ... };` of the header (group 1: its body; NAME is filled in).
ENUM_BLOCK = r"enum class {name} : uint8_t\n\{{\n(.*?)\n\}};"
## An enum entry: a line of its own with three spaces, a CamelCase name and a comma (not the NUM_ count).
ENUM_ENTRY = re.compile(r"^   ([A-Z][A-Za-z0-9]*),", re.MULTILINE)
## The upper-case letters a CamelCase entry starts a word with (snake_case() puts an underscore before them).
WORD_START = re.compile(r"(?<!^)(?=[A-Z])")


def snake_case(name: str) -> str:
   """!An enum entry in the effect compiler's spelling of reads and hooks (MapKind -> map_kind, AiScore -> ai_score).
   @param name  the CamelCase entry
   @return its snake_case
   """
   return WORD_START.sub("_", name).lower()


def effect_enum(name: str, header: Path = EFFECT_HEADER) -> list[str]:
   """!The entries of one of effect.h's enums, in order (D-53).
   @param name    the enum (Op, Ref, Hook)
   @param header  effect.h
   @return the CamelCase entries ([] when the header does not read or has no such enum)
   """
   try:
      text = header.read_text(encoding="utf-8")
   except OSError:
      return []
   block = re.search(ENUM_BLOCK.format(name=name), text, re.DOTALL)
   return [] if block is None else ENUM_ENTRY.findall("\n" + block[1])


## D-52 / D-53: the effect VM items a game can exclude, by manifest list: (the usage category the battle compiler
## notes their uses under, every item in the effect compiler's spelling). D-53: every op, read and hook, read from
## effect.h's Op, Ref and Hook enums in their order (ops as the enum spells them, reads and hooks in snake_case);
## each has a cut point in the engine that reads capsule/exclude_config.h (cmake/exclude.cmake reads the same enums
## and writes kEffectOpDamage, kEffectRefMapKind, kEffectHookRecruited, ...; tests/test_usage_exclude.py compares
## these with the effect compiler's tables).
EFFECT_LISTS = {
   "effect_ops": ("effect.op", tuple(effect_enum("Op"))),
   "effect_refs": ("effect.ref", tuple(snake_case(n) for n in effect_enum("Ref"))),
   "effect_hooks": ("effect.hook", tuple(snake_case(n) for n in effect_enum("Hook"))),
}
## D-53: the ops nearly every effect program needs (End closes every program; constants, locals, jumps and reads are
## how any logic is written): they can be excluded, which only a game with no effect logic at all can do.
CORE_EFFECT_OPS = ("End", "Push8", "Push16", "Load", "Store", "Jmp", "Jz", "Get")
## What an effect list's items are called in the findings.
EFFECT_WORDS = {"effect_ops": "effect op", "effect_refs": "effect read", "effect_hooks": "effect hook"}
## The usage category every battle data compile records (tools/battle_compiler.py battle_usage()): a report with it
## compiled battle data, so its effect items can be judged.
BATTLE_CATEGORY = "battle.feature"
## An effect item's reason.
EFFECT_REASON = "no effect program uses it"
## The manifest's keys.
KEYS = frozenset({"schema", "game", "generated_from", "about", "modules", "script_ops", *EFFECT_LISTS})
## The item lists of a manifest.
ITEM_LISTS = ("modules", "script_ops", *EFFECT_LISTS)
## An item's keys.
ITEM_KEYS = frozenset({"name", "reason"})
## The engine modules a game can exclude (package 3: the modules the link comparison found linked but unused). Step 3B
## leaves them out of the library (cmake/exclude.cmake CAPSULE_EXCLUDABLE_MODULES, the same list) and cuts the
## always-compiled code that reaches them (capsule/exclude_config.h).
EXCLUDABLE_MODULES = ("combine", "growth", "monster", "seq", "storage")
## The script VM's manifest (its generic ops).
SCRIPT_VM = usage.ENGINE_SOURCES / "script" / "script_vm.json"
## The op kind the script VM declares for its own ops.
GENERIC_KIND = "generic"
## The usage category of the opcodes the scripts emit.
SCRIPT_OP_CATEGORY = "script.op"
## An excludable module's reason.
MODULE_REASON = "no compiler records it; the game's code does not call it"
## A script op's reason.
OP_REASON = "no script emits it"
## The nm kind of an undefined symbol (the references that pull an archive member into a link).
UNDEFINED = "U"
## A line of `nm -A -P -u`: the file (an object, or `archive[member]`), the symbol and its kind.
NM_LINE = re.compile(r"^(?P<file>.+?):\s+(?P<name>\S+)\s+(?P<kind>\S)\b")
## Object files per nm run (keeps the command line short).
NM_BATCH = 200
## The folder CMake writes a target's objects under; an object is shown from after it.
OBJECT_FOLDER = ".dir/"
## The manifest file's JSON indent.
JSON_INDENT = 1


class ExcludeError(Exception):
   """!A manifest that does not read, or an nm that does not run."""


@dataclass
class Findings:
   """!What check() found."""

   ## Excluded items the game uses, items that cannot be excluded, duplicates.
   errors: list[str] = field(default_factory=list)
   ## Items this engine does not have.
   warnings: list[str] = field(default_factory=list)
   ## Items nothing uses that the manifest does not exclude.
   suggestions: list[str] = field(default_factory=list)


def script_ops(path: Path = SCRIPT_VM) -> list[str]:
   """!The script VM's generic ops, in id order.
   @param path  script_vm.json
   @return their names
   @throws ExcludeError when it does not read
   """
   try:
      vm = json.loads(path.read_text(encoding="utf-8"))
   except (OSError, json.JSONDecodeError) as e:
      raise ExcludeError(f"{path}: {e}") from None
   ops = sorted((o for o in vm.get("ops", []) if o.get("kind") == GENERIC_KIND), key=lambda o: o["id"])
   return [o["name"] for o in ops]


def object_label(path: str) -> str:
   """!An object file as findings name it: its path below the target's CMake folder.
   @param path  the object (or `archive[member]`)
   @return the label
   """
   posix = path.replace("\\", "/")
   at = posix.find(OBJECT_FOLDER)
   return posix[at + len(OBJECT_FOLDER):] if at >= 0 else posix


def parse_references(text: str, modules: Iterable[str]) -> dict[str, dict[str, str]]:
   """!The engine modules an `nm -A -P -u` listing's objects reference.
   @param text     the listing
   @param modules  the engine's modules
   @return module -> object label -> the first symbol it references there
   """
   known = list(modules)
   refs: dict[str, dict[str, str]] = {}
   for line in text.splitlines():
      m = NM_LINE.match(line.strip())
      if m is None or m["kind"] != UNDEFINED:
         continue
      module = usage.symbol_module(m["name"], known)
      if module is not None:
         refs.setdefault(module, {}).setdefault(object_label(m["file"]), m["name"])
   return refs


def run_nm(nm: str, files: Sequence[str]) -> str | None:
   """!One nm run.
   @param nm     the nm
   @param files  the files it lists
   @return its listing, or None when it cannot read one of them
   @throws ExcludeError when nm does not start
   """
   try:
      done = subprocess.run([nm, "-A", "-P", "-u", *files], capture_output=True, text=True, check=False)
   except OSError as e:
      raise ExcludeError(f"{nm}: {e}") from None
   return done.stdout if done.returncode == 0 else None


def read_references(objects: Sequence[Path], nm: str, modules: Iterable[str],
                    unreadable: list[str] | None = None) -> dict[str, dict[str, str]]:
   """!Runs nm over the game's object files (or archives) and reads the engine modules they reference.
   @param objects     the files
   @param nm          the nm to run (a gcc-nm for link-time optimized objects)
   @param modules     the engine's modules
   @param unreadable  receives the files nm cannot read (such as an LLVM bitcode object in a macOS universal file,
                      which Xcode's nm refuses): their references are not seen, which the check warns about
   @return parse_references()'s result for the files it read
   @throws ExcludeError when nm does not start
   """
   text = []
   files = [str(p) for p in objects]
   for start in range(0, len(files), NM_BATCH):
      batch = files[start:start + NM_BATCH]
      listing = run_nm(nm, batch)
      if listing is not None:
         text.append(listing)
         continue
      # one file it cannot read fails the run: list the batch's files one at a time
      for one in batch:
         listing = run_nm(nm, [one])
         if listing is not None:
            text.append(listing)
         elif unreadable is not None:
            unreadable.append(object_label(one))
   return parse_references("".join(text), modules)


def unreadable_warning(unreadable: Sequence[str]) -> str:
   """!The warning about object files nm could not read.
   @param unreadable  read_references()'s list
   @return it
   """
   return (f"nm could not read {len(unreadable)} object file(s) (first: {unreadable[0]}): the engine modules they "
           f"reference are not seen, so an excluded module they use is not found and their modules may be suggested")


def used_ops(report: Mapping[str, Any]) -> dict[str, int] | None:
   """!The script ops a report's scripts emit.
   @param report  the usage report
   @return op -> times emitted, or None when the game compiles no scripts
   """
   counts = report.get("used", {}).get(SCRIPT_OP_CATEGORY)
   return None if counts is None else {k: v for k, v in counts.items() if v > 0}


def used_effect(report: Mapping[str, Any], key: str) -> dict[str, int] | None:
   """!The items of an effect list a report's effect programs use (D-52).
   @param report  the usage report
   @param key     an EFFECT_LISTS key
   @return name -> uses, or None when the game compiles no battle data
   """
   used = report.get("used", {})
   if BATTLE_CATEGORY not in used and not any(c in used for c, _names in EFFECT_LISTS.values()):
      return None
   counts = used.get(EFFECT_LISTS[key][0], {})
   return {k: v for k, v in counts.items() if v > 0}


def effect_names(manifest: Mapping[str, Any]) -> dict[str, list[str]]:
   """!The effect items a manifest excludes (D-52), by EFFECT_LISTS key.
   @param manifest  the manifest
   @return key -> names
   """
   return {key: names(manifest, key) for key in EFFECT_LISTS}


def generate(report: Mapping[str, Any], refs: Mapping[str, Mapping[str, str]], ops: Sequence[str],
             generated_from: str = "") -> dict[str, Any]:
   """!The manifest of everything the game can exclude.
   @param report          its usage report
   @param refs            parse_references() of its objects
   @param ops             the script VM's generic ops
   @param generated_from  the report's path, as the manifest names it
   @return the manifest
   """
   reported = report.get("modules", {})
   modules = [{"name": m, "reason": MODULE_REASON} for m in EXCLUDABLE_MODULES
              if m in reported and not reported[m].get("used") and m not in refs]
   emitted = used_ops(report)
   excluded_ops = [] if emitted is None else [{"name": o, "reason": OP_REASON} for o in ops if o not in emitted]
   out = {"schema": SCHEMA, "game": report.get("game", ""), "generated_from": generated_from,
          "modules": modules, "script_ops": excluded_ops}
   for key, (_category, excludable) in EFFECT_LISTS.items():
      used = used_effect(report, key)
      out[key] = [] if used is None else [{"name": n, "reason": EFFECT_REASON} for n in excludable if n not in used]
   return out


def validate(manifest: Any, where: str = "") -> dict[str, Any]:
   """!Checks a manifest's shape.
   @param manifest  the parsed file
   @param where     its path, for the messages
   @return it
   @throws ExcludeError when it is not a capsule.exclude/1 manifest
   """
   prefix = f"{where}: " if where else ""
   if not isinstance(manifest, dict) or manifest.get("schema") != SCHEMA:
      raise ExcludeError(f"{prefix}schema must be {SCHEMA}")
   unknown = sorted(set(manifest) - KEYS)
   if unknown:
      raise ExcludeError(f"{prefix}unknown key(s) {', '.join(unknown)}")
   for key in ITEM_LISTS:
      items = manifest.get(key, [])
      if not isinstance(items, list):
         raise ExcludeError(f"{prefix}{key} must be a list")
      for item in items:
         if not isinstance(item, dict) or not isinstance(item.get("name"), str) or set(item) - ITEM_KEYS:
            raise ExcludeError(f"{prefix}{key}: each item is {{\"name\": ..., \"reason\": ...}}")
   return manifest


def load(path: Path) -> dict[str, Any]:
   """!Reads a manifest.
   @param path  the file
   @return it
   @throws ExcludeError when it does not read or is not one
   """
   try:
      raw = json.loads(Path(path).read_text(encoding="utf-8"))
   except (OSError, json.JSONDecodeError) as e:
      raise ExcludeError(f"{path}: {e}") from None
   return validate(raw, str(path))


def names(manifest: Mapping[str, Any], key: str) -> list[str]:
   """!The names a manifest's list holds.
   @param manifest  the manifest
   @param key       one of ITEM_LISTS
   @return them, in order
   """
   return [item["name"] for item in manifest.get(key, [])]


def duplicates(items: Sequence[str]) -> list[str]:
   """!Names listed more than once.
   @param items  the names
   @return the repeated ones, sorted
   """
   return sorted({n for n in items if items.count(n) > 1})


def check(manifest: Mapping[str, Any], report: Mapping[str, Any], refs: Mapping[str, Mapping[str, str]],
          ops: Sequence[str], unreadable: Sequence[str] = ()) -> Findings:
   """!A manifest against a game's usage report and object files.
   @param manifest    the manifest
   @param report      the usage report
   @param refs        parse_references() of the game's objects
   @param ops         the script VM's generic ops
   @param unreadable  the objects nm could not read (a warning)
   @return the findings
   """
   found = Findings()
   if unreadable:
      found.warnings.append(unreadable_warning(unreadable))
   reported = report.get("modules", {})
   modules = names(manifest, "modules")
   excluded_ops = names(manifest, "script_ops")
   for key in ITEM_LISTS:
      found.errors += [f"{key}: {n} is listed more than once" for n in duplicates(names(manifest, key))]

   for module in dict.fromkeys(modules):
      if module not in reported:
         found.warnings.append(f"module {module}: this engine has no such module (a stale exclusion)")
      elif module not in EXCLUDABLE_MODULES:
         found.errors.append(f"module {module}: cannot be excluded (excludable: {', '.join(EXCLUDABLE_MODULES)})")
      else:
         if reported[module].get("used"):
            found.errors.append(f"module {module} is excluded but used: {', '.join(reported[module]['by'])} "
                                f"(the usage report)")
         for obj, symbol in sorted(refs.get(module, {}).items()):
            found.errors.append(f"module {module} is excluded but {obj} references it ({symbol})")
   for module in EXCLUDABLE_MODULES:
      if module in reported and not reported[module].get("used") and module not in refs and module not in modules:
         found.suggestions.append(f"module {module}: nothing uses it; it could be excluded")

   emitted = used_ops(report) or {}
   for op in dict.fromkeys(excluded_ops):
      if op not in ops:
         found.warnings.append(f"script op {op}: the script VM has no such op (a stale exclusion)")
      elif op in emitted:
         found.errors.append(f"script op {op} is excluded but the scripts emit it {emitted[op]} times")
   if used_ops(report) is not None:
      found.suggestions += [f"script op {op}: no script emits it; it could be excluded" for op in ops
                            if op not in emitted and op not in excluded_ops]
   check_effect(manifest, report, found)
   return found


def check_effect(manifest: Mapping[str, Any], report: Mapping[str, Any], found: Findings) -> None:
   """!The manifest's effect items against the report (D-52): an excluded one the effect programs use is an error,
   one the effect VM does not have a warning (a stale or misspelt exclusion), one nothing uses a suggestion.
   @param manifest  the manifest
   @param report    the usage report
   @param found     the findings to add to
   @return None
   """
   for key, (_category, excludable) in EFFECT_LISTS.items():
      word = EFFECT_WORDS[key]
      excluded = names(manifest, key)
      used = used_effect(report, key)
      for name in dict.fromkeys(excluded):
         if name not in excludable:
            found.warnings.append(f"{word} {name}: the effect VM has no such item (a stale exclusion)")
         elif used is not None and name in used:
            found.errors.append(f"{word} {name} is excluded but the effect programs use it {used[name]} times")
      if used is not None:
         found.suggestions += [f"{word} {name}: no effect program uses it; it could be excluded" for name in excludable
                               if name not in used and name not in excluded]


def findings_text(found: Findings) -> str:
   """!The findings as the build prints them.
   @param found  check()'s result
   @return the lines, with a summary line last
   """
   lines = [f"error: {e}" for e in found.errors] + [f"warning: {w}" for w in found.warnings]
   lines += [f"note: {s}" for s in found.suggestions]
   lines.append(f"exclude_check: {len(found.errors)} errors, {len(found.warnings)} warnings, "
                f"{len(found.suggestions)} suggestions")
   return "\n".join(lines) + "\n"


def manifest_text(manifest: Mapping[str, Any]) -> str:
   """!A manifest as written.
   @param manifest  the manifest
   @return its JSON text
   """
   return json.dumps(manifest, indent=JSON_INDENT, ensure_ascii=False) + "\n"
