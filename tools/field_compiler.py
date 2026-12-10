#!/usr/bin/env python3
"""!D-36 §3.2 F1: a game's field profile, the order of the overworld runner's frame.

   field_compiler.py FIELD.json OUT.cpp [--hooks HOOKS.h] [--weak]

A project names a `capsule.field/1` file as `"field"` in its `capsule.project/1`; without one the engine's default
(src/overworld/field_default.json) runs. The file holds:

- `schema`: "capsule.field/1";
- `frame`: a list of items, run in order once per frame:
  - a **stage**, one of STAGES (capsule/overworld/stages.h);
  - a **hook**, `"hook:NAME"`: a function `void capsule::overworld::hooks::NAME()` the game defines;
  - `"end"`: the frame ends here (the last item of its list);
  - a **choice**, `{"first": [BRANCH, ...]}`: the first branch whose condition holds runs. A branch is
    `{"when": CONDITION, "do": [ITEM, ...]}`, or, last, `{"else": [ITEM, ...]}`. A condition is one of CONDITIONS,
    or `"hook_if:NAME"` (a game function `bool capsule::overworld::hooks::NAME()`), either one negated by a leading
    `!`;
- `editor` (optional): notes for the studio.

The output defines capsule::overworld::run_frame() as straight-line C++ (no table is walked at run time); each stage
and hook marks its name in the field's stage trace (capsule/overworld/trace.h) unless the stage marks its own
outcome. --hooks writes the hooks' declarations, which the game's definitions include; --weak makes the definition
weak (the engine's default, replaced by a game's own profile at link).
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from collections.abc import Sequence
from dataclasses import dataclass
from pathlib import Path
from typing import Any

## The file's schema.
SCHEMA = "capsule.field/1"
## Exit status: written.
EXIT_OK = 0
## Exit status: the file is not a valid profile.
EXIT_ERROR = 1
## The keys of the file.
FILE_KEYS = frozenset({"schema", "frame", "editor"})
## A hook's prefix.
HOOK_PREFIX = "hook:"
## A game condition's prefix.
HOOK_IF_PREFIX = "hook_if:"
## A negated condition's prefix.
NOT_PREFIX = "!"
## The item that ends the frame.
END = "end"
## A choice's key.
FIRST = "first"
## A hook's name: a C++ identifier in the engine's style.
HOOK_NAME = re.compile(r"^[a-z_][a-z0-9_]*$")
## The indent of the generated code.
INDENT = "   "
## The condition `release` needs on its path (the script that ended).
RELEASE_NEEDS = "script_running"


@dataclass(frozen=True)
class Stage:
   """!A stage of the engine's vocabulary."""

   ## Takes the frame's input (stage::field(intent)).
   takes_intent: bool = False
   ## Marks its own outcome in the trace (the generated code marks nothing for it).
   marks_itself: bool = False


## The engine's stages (capsule/overworld/stages.h, namespace stage).
STAGES: dict[str, Stage] = {
   "script_frame": Stage(),
   "timer": Stage(),
   "transition": Stage(),
   "text_layer": Stage(),
   "script": Stage(),
   "field_held": Stage(),
   "release": Stage(),
   "field": Stage(takes_intent=True),
   "take_event": Stage(marks_itself=True),
   "field_effects": Stage(),
   "parallel": Stage(),
   "screen": Stage(),
   "darkness": Stage(),
   "banner": Stage(),
   "timer_draw": Stage(),
}
## The engine's conditions (capsule/overworld/stages.h, namespace stage).
CONDITIONS = frozenset({"transitioning", "previewing", "script_running", "field_locked"})


class FieldError(Exception):
   """!A profile that does not read, or breaks a rule above."""


@dataclass
class Profile:
   """!A checked profile."""

   ## The frame's items, as read.
   frame: list[Any]
   ## The hooks it calls (name -> True for a condition, False for a stage), in first-use order.
   hooks: dict[str, bool]
   ## Some stage takes the frame's input.
   uses_intent: bool = False


def _hook_name(text: str, prefix: str, where: str) -> str:
   """!A hook's name after its prefix.
   @param text    the item or condition
   @param prefix  HOOK_PREFIX or HOOK_IF_PREFIX
   @param where   the item's place, for errors
   @return the name
   @throws FieldError when it is not an identifier"""
   name = text[len(prefix):]
   if not HOOK_NAME.match(name):
      raise FieldError(f"{where}: hook name {name!r} is not a lower-case identifier")
   return name


def _note_hook(profile: Profile, name: str, condition: bool, where: str) -> None:
   """!Records a hook, refusing a name used both as a stage hook and as a condition.
   @param profile    the profile under check
   @param name       the hook's name
   @param condition  it is a `hook_if:` condition
   @param where      its place, for errors
   @throws FieldError on a name used both ways
   @return None"""
   seen = profile.hooks.setdefault(name, condition)
   if seen != condition:
      raise FieldError(f"{where}: hook {name!r} is used both as a hook and as a condition")


def _check_condition(text: Any, profile: Profile, where: str) -> str:
   """!Checks a condition.
   @param text     the condition as read
   @param profile  the profile under check
   @param where    its place, for errors
   @return the condition without its negation
   @throws FieldError when it is unknown"""
   if not isinstance(text, str):
      raise FieldError(f"{where}: a condition is a string")
   bare = text[len(NOT_PREFIX):] if text.startswith(NOT_PREFIX) else text
   if bare.startswith(HOOK_IF_PREFIX):
      _note_hook(profile, _hook_name(bare, HOOK_IF_PREFIX, where), True, where)
   elif bare not in CONDITIONS:
      raise FieldError(f"{where}: unknown condition {bare!r} (one of {', '.join(sorted(CONDITIONS))}, "
                       f"or {HOOK_IF_PREFIX}NAME)")
   return bare


def _check_items(items: Any, profile: Profile, where: str, path: frozenset[str]) -> None:
   """!Checks a list of items.
   @param items    the list as read
   @param profile  the profile under check
   @param where    its place, for errors
   @param path     the conditions asserted (true) on the way here
   @throws FieldError on a rule broken
   @return None"""
   if not isinstance(items, list):
      raise FieldError(f"{where}: a list of items")
   for i, item in enumerate(items):
      here = f"{where}[{i}]"
      if isinstance(item, str):
         if item == END:
            if i != len(items) - 1:
               raise FieldError(f"{here}: \"end\" is the last item of its list")
         elif item.startswith(HOOK_PREFIX):
            _note_hook(profile, _hook_name(item, HOOK_PREFIX, here), False, here)
         elif item in STAGES:
            if item == "release" and RELEASE_NEEDS not in path:
               raise FieldError(f"{here}: \"release\" runs only inside a branch when \"{RELEASE_NEEDS}\"")
            profile.uses_intent = profile.uses_intent or STAGES[item].takes_intent
         else:
            raise FieldError(f"{here}: unknown stage {item!r}")
      elif isinstance(item, dict) and set(item) == {FIRST}:
         _check_choice(item[FIRST], profile, f"{here}.first", path)
      else:
         raise FieldError(f"{here}: a stage, \"hook:NAME\", \"end\" or {{\"first\": [...]}}")


def _check_choice(branches: Any, profile: Profile, where: str, path: frozenset[str]) -> None:
   """!Checks a choice's branches.
   @param branches  the list as read
   @param profile   the profile under check
   @param where     its place, for errors
   @param path      the conditions asserted on the way here
   @throws FieldError on a rule broken
   @return None"""
   if not isinstance(branches, list) or not branches:
      raise FieldError(f"{where}: a non-empty list of branches")
   for i, branch in enumerate(branches):
      here = f"{where}[{i}]"
      if isinstance(branch, dict) and set(branch) == {"else"}:
         if i != len(branches) - 1:
            raise FieldError(f"{here}: \"else\" is the last branch")
         _check_items(branch["else"], profile, f"{here}.else", path)
      elif isinstance(branch, dict) and set(branch) == {"when", "do"}:
         bare = _check_condition(branch["when"], profile, f"{here}.when")
         negated = branch["when"].startswith(NOT_PREFIX)
         _check_items(branch["do"], profile, f"{here}.do", path if negated else path | {bare})
      else:
         raise FieldError(f"{here}: {{\"when\": ..., \"do\": [...]}} or, last, {{\"else\": [...]}}")


def check_profile(data: Any, where: str) -> Profile:
   """!Checks a profile read from JSON.
   @param data   the file's contents
   @param where  the file, for errors
   @return the checked profile
   @throws FieldError on a rule broken"""
   if not isinstance(data, dict):
      raise FieldError(f"{where}: an object")
   unknown = set(data) - FILE_KEYS
   if unknown:
      raise FieldError(f"{where}: unknown keys {sorted(unknown)}")
   if data.get("schema") != SCHEMA:
      raise FieldError(f"{where}: schema is not {SCHEMA}")
   if "frame" not in data:
      raise FieldError(f"{where}: no \"frame\"")
   profile = Profile(frame=data["frame"], hooks={})
   _check_items(data["frame"], profile, f"{where}: frame", frozenset())
   return profile


def load(path: Path) -> Profile:
   """!Reads and checks a profile file.
   @param path  the capsule.field/1 file
   @return the checked profile
   @throws FieldError when it does not read or breaks a rule"""
   try:
      data = json.loads(path.read_text(encoding="utf-8"))
   except (OSError, json.JSONDecodeError) as err:
      raise FieldError(f"{path}: {err}") from err
   return check_profile(data, str(path))


def _condition_code(text: str) -> str:
   """!The C++ test of a condition.
   @param text  the condition as read
   @return its expression"""
   negated = text.startswith(NOT_PREFIX)
   bare = text[len(NOT_PREFIX):] if negated else text
   call = f"hooks::{bare[len(HOOK_IF_PREFIX):]}()" if bare.startswith(HOOK_IF_PREFIX) else f"stage::{bare}()"
   return f"!{call}" if negated else call


def _emit_items(items: list[Any], depth: int, out: list[str]) -> None:
   """!Writes a list of items.
   @param items  the checked items
   @param depth  the indent level
   @param out    the lines written so far
   @return None"""
   pad = INDENT * depth
   for item in items:
      if item == END:
         out.append(f"{pad}CAPSULE_FIELD_END_FRAME();")
         out.append(f"{pad}return;")
      elif isinstance(item, str) and item.startswith(HOOK_PREFIX):
         name = item[len(HOOK_PREFIX):]
         out.append(f"{pad}CAPSULE_FIELD_MARK(\"{name}\");")
         out.append(f"{pad}hooks::{name}();")
      elif isinstance(item, str):
         stage = STAGES[item]
         if not stage.marks_itself:
            out.append(f"{pad}CAPSULE_FIELD_MARK(\"{item}\");")
         out.append(f"{pad}stage::{item}({'intent' if stage.takes_intent else ''});")
      else:
         for i, branch in enumerate(item[FIRST]):
            if "else" in branch:
               out.append(f"{pad}else")
               body = branch["else"]
            else:
               keyword = "if" if i == 0 else "else if"
               out.append(f"{pad}{keyword} ({_condition_code(branch['when'])})")
               body = branch["do"]
            out.append(f"{pad}{{")
            if not body:
               out.append(f"{pad}{INDENT}// nothing")
            _emit_items(body, depth + 1, out)
            out.append(f"{pad}}}")


def emit_cpp(source: str, profile: Profile, weak: bool, hooks_header: str | None) -> str:
   """!The generated run_frame().
   @param source        the profile's file name (for the header comment)
   @param profile       the checked profile
   @param weak          make the definition weak (the engine's default)
   @param hooks_header  the hooks header's file name to include, or None
   @return the C++ source"""
   lines = [
      "/// @file",
      f"/// Generated by tools/field_compiler.py from {source} (capsule.field/1): the overworld runner's frame.",
      "/// Do not edit.",
      "#include \"capsule/overworld/stages.h\"",
      "#include \"capsule/overworld/trace.h\"",
   ]
   if hooks_header is not None:
      lines.append(f"#include \"{hooks_header}\"")
   lines += ["", "namespace capsule::overworld", "{", ""]
   attribute = "[[gnu::weak]] " if weak else ""
   lines.append(f"{attribute}void run_frame(const capsule::field::Intent& intent)")
   lines.append("{")
   if not profile.uses_intent:
      lines.append(f"{INDENT}(void)intent;   // no stage of this profile takes the input")
   _emit_items(profile.frame, 1, lines)
   lines.append(f"{INDENT}CAPSULE_FIELD_END_FRAME();")
   lines += ["}", "", "}   // namespace capsule::overworld", ""]
   return "\n".join(lines)


def emit_hooks(source: str, profile: Profile) -> str:
   """!The hooks' declarations.
   @param source   the profile's file name
   @param profile  the checked profile
   @return the header"""
   lines = [
      "/// @file",
      f"/// Generated by tools/field_compiler.py from {source} (capsule.field/1): the hooks the game defines.",
      "/// Do not edit.",
      "#pragma once",
      "",
      "namespace capsule::overworld::hooks",
      "{",
      "",
   ]
   for name, condition in profile.hooks.items():
      kind = "bool" if condition else "void"
      lines.append(f"{kind} {name}();   ///< {'A condition' if condition else 'A stage'} of the field's frame.")
   lines += ["", "}   // namespace capsule::overworld::hooks", ""]
   return "\n".join(lines)


def write_if_changed(path: Path, text: str) -> None:
   """!Writes a file only when its text changes (keeps the build's timestamps).
   @param path  the file
   @param text  its new contents
   @return None"""
   if path.exists() and path.read_text(encoding="utf-8") == text:
      return
   path.parent.mkdir(parents=True, exist_ok=True)
   path.write_text(text, encoding="utf-8")


def main(argv: Sequence[str] | None = None) -> int:
   """!The command line.
   @param argv  the arguments (default: sys.argv[1:])
   @return the exit status"""
   parser = argparse.ArgumentParser(description="Compiles a capsule.field/1 profile into the runner's frame.")
   parser.add_argument("field", type=Path, help="the capsule.field/1 file")
   parser.add_argument("out", type=Path, help="the generated run_frame() source")
   parser.add_argument("--hooks", type=Path, help="the generated hooks header")
   parser.add_argument("--weak", action="store_true", help="a weak definition (the engine's default)")
   args = parser.parse_args(argv)
   try:
      profile = load(args.field)
      if profile.hooks and args.hooks is None:
         raise FieldError(f"{args.field}: it names hooks ({', '.join(profile.hooks)}): pass --hooks")
   except FieldError as err:
      print(f"field_compiler: {err}", file=sys.stderr)
      return EXIT_ERROR
   hooks_name = args.hooks.name if args.hooks is not None else None
   write_if_changed(args.out, emit_cpp(args.field.name, profile, args.weak, hooks_name))
   if args.hooks is not None:
      write_if_changed(args.hooks, emit_hooks(args.field.name, profile))
   return EXIT_OK


if __name__ == "__main__":
   sys.exit(main())
