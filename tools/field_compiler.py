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
- `parts` (optional, D-36 §3.2 F4a): `{"NAME": [ITEM, ...]}`, lists of items (no `"end"`, no part) the frame runs
  with the item `"part:NAME"`, and the game's host may run on its own (capsule::overworld::parts::NAME(intent),
  declared in the hooks header: a screen's open fade runs the field's part under it);
- `fade` (optional, D-36 §3.2 F2): the screen fade's style (capsule/overworld/fade.h): `{"style": "linear",
  "frames": N}` or `{"style": "stepped", "delta": N, "alternate": B, "hold": N, "from_shown": B, "first_at_once":
  B}`. A profile with one also makes the script fade op the runner's (capsule::script::world::fade() and fading()
  are defined here, so the game defines neither);
- `warp` (optional, D-36 §3.2 F2): the warp's phases, every key optional (WARP_KEYS; without one the runner's own
  warp): `door_enter` ("toward" | "walk_up"), `leave` (hooks run as the leaving fade starts), `covered_until`
  (`hook_if:` conditions the covered screen waits for, besides the fade), `load_frames` (frames covered before the
  load), `on_load_frame` ({"N": hook}), `arrive_with` ("engine" | a hook: the game loads the destination),
  `arrive` (hooks once it shows), `fade_in` ({"when": `hook_if:`, "step": N}: a slow fade-in), `exit_door`
  ("door_data" | "walk_down"), `exit_hook` (a `hook_if:` the warp waits for at its end: the game's own exit),
  `starting` (D-36 §3.2 F4b: `"hook_warp:NAME"`, `void NAME(capsule::overworld::WarpStart&)`, told each warp a script
  or a warp slot starts, before it starts: the game's music and sounds; it may change the transition and facing);
- `step_events` (optional, D-36 §3.2 F3): the checks after the field moved, in order (STEP_ITEMS; without one the
  runner's `event`, `expiry`, `trigger`): `spotter` (a spotter's event takes the frame), `on_frame` (an on-frame
  trigger takes it), `{"on_step": "hook_script:NAME"}` (a finished step: `uint16_t NAME(const step::Info&)` may
  name a script, started when no event waits), `{"check": "hook:NAME"}` (`void NAME(bool stepped)` when nothing
  took the frame: an encounter check), `event` or `{"event": "hook_event:NAME"}` (the field's event, the runner's
  or `void NAME(const field::FieldEvent&)`'s; else the on-frame script starts), `expiry`, `trigger`,
  `frame_trigger` (an on-frame trigger whenever no script runs and no event waits, whatever came first, also with
  the controls locked); `no_step_on` (behaviour kinds where a step is not one: no on_step, no check);
- `scripts` (optional, D-36 §3.2 F3): `start` (`"hook_start:NAME"`, `void NAME(const ScriptStart&)` before a
  field script starts), `end` (`"hook:NAME"` once it ended), `spotters_stop` (a spotter's script ended: its group
  stops spotting until it spawns again), `release` (D-36 §3.2 F4c: `"hook:NAME"`, run as a script releases the field,
  before the release: a game's own message box closing), `stop` (D-36 §3.2 F4a: `"hook_if:NAME"`, asked after the
  VM's frame while the script still runs: true stops it, and it ends as any script does);
- `field_cells` (optional, D-36 §3.2 F4c): the script's map edits, a game's ids translated: `metatile`
  (`"hook_metatile:NAME"`, `bool NAME(int x, int y, int32_t tile, bool solid, map::MapCell& cell,
  map::MetatileId* layers)`: the game's tile at a cell as the cell, given the shown one, and its layers, given none;
  false: no edit) and `movement`
  (`"hook_movement:NAME"`, `bool NAME(int32_t type, map::Movement&, uint8_t& arg, uint8_t& flags, uint8_t& facing)`;
  false: no change). Without one, the tile is a metatile of the world on each layer the cell draws (`solid`: its
  collision) and the type a `map::Movement`;
- `intent` (optional, D-36 §3.2 F4a): `"hook_intent:NAME"`, `capsule::field::Intent NAME(const capsule::field::
  Intent& given)`: the walker's input the field stage takes (without one, update()'s intent). The field stage also
  notes the field's lock before it moves: the step events' locked branch;
- `editor` (optional): notes for the studio.

The output defines capsule::overworld::run_frame() as straight-line C++ (no table is walked at run time); each stage
and hook marks its name in the field's stage trace (capsule/overworld/trace.h) unless the stage marks its own
outcome. It also defines the profile's fade style and warp functions (capsule/overworld/stages.h namespace profile,
capsule/overworld/fade.h profile_style()). --hooks writes the hooks' declarations, which the game's definitions
include; --weak makes the definitions weak (the engine's default, replaced by a game's own profile at link).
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
FILE_KEYS = frozenset({"schema", "frame", "parts", "fade", "warp", "step_events", "scripts", "intent", "field_cells",
                       "editor"})
## The fade styles (capsule::overworld::fade::Kind).
FADE_STYLES = ("linear", "stepped")
## A linear fade's keys.
LINEAR_KEYS = frozenset({"style", "frames"})
## A stepped fade's keys.
STEPPED_KEYS = frozenset({"style", "delta", "alternate", "hold", "from_shown", "first_at_once"})
## A fade coefficient's largest value (the colour: capsule::gfx::palette::kFadeFull).
FADE_FULL = 16
## Largest frame count, hold and step (the generated fields are u8).
U8_LIMIT = 255
## The warp's keys.
WARP_KEYS = frozenset({"door_enter", "leave", "covered_until", "load_frames", "on_load_frame", "arrive_with",
                       "arrive", "fade_in", "exit_door", "exit_hook", "field_runs", "starting"})
## The warp's choices: key -> (the default, the other).
WARP_CHOICES = {"door_enter": ("toward", "walk_up"), "exit_door": ("door_data", "walk_down")}
## arrive_with's default (the runner loads the destination).
ARRIVE_ENGINE = "engine"
## D-36 §3.2 F3: the step events' keys.
STEP_KEYS = frozenset({"order", "no_step_on"})
## The step events' plain items.
STEP_ITEMS = ("spotter", "on_frame", "event", "expiry", "trigger", "frame_trigger")
## The step events' items with a hook: key -> the hook's kind (TYPED_HOOKS).
STEP_HOOK_ITEMS = {"on_step": "step_script", "check": "check", "event": "event"}
## The step events without the key (the runner's order before F3).
STEP_DEFAULT = ["event", "expiry", "trigger"]
## The items that also run while the field's controls are locked.
STEP_LOCKED_ITEMS = ("event", "frame_trigger")
## The trace's names of the step items that take the frame.
STEP_MARKS = {"spotter": "spotter", "on_frame": "on_frame", "expiry": "expiry", "trigger": "trigger",
              "frame_trigger": "trigger"}
## The trace's names of what "event" did (step::Taken).
EVENT_MARKS = {"Warp": "event_warp", "Script": "event_script", "FrameScript": "frame_script"}
## The generated step_events()'s indents: its body, inside its locked branch.
BODY_DEPTH, LOCKED_DEPTH = 1, 2
## The behaviour kinds (capsule::map::BehaviorKind, in order).
BEHAVIOR_KINDS = ("none", "slide", "ledge", "push", "counter")
## The scripts' keys.
SCRIPT_KEYS = frozenset({"start", "end", "stop", "release", "spotters_stop"})
## D-36 §3.2 F4c: the "field_cells" keys (the script's map edits: a game's ids translated).
CELL_KEYS = frozenset({"metatile", "movement"})
## The typed hooks: kind -> (prefix, C++ return type, parameters, description).
TYPED_HOOKS = {
   "step_script": ("hook_script:", "uint16_t", "const capsule::overworld::step::Info& step",
                   "A finished step: the script to start (step::kNoScript: none)."),
   "check": ("hook:", "void", "bool stepped", "A check when nothing took the frame (an encounter check)."),
   "event": ("hook_event:", "void", "const capsule::field::FieldEvent& event", "The field's event, the game's."),
   "script_start": ("hook_start:", "void", "const capsule::overworld::ScriptStart& start",
                    "A field script is about to start."),
   "script_end": ("hook:", "void", "", "A field script ended."),
   "intent": ("hook_intent:", "capsule::field::Intent", "const capsule::field::Intent& given",
              "The walker's input the field stage takes (given: update()'s)."),
   "warp_start": ("hook_warp:", "void", "capsule::overworld::WarpStart& warp",
                  "A script's or a slot's warp is about to start (its transition and facing may change)."),
   "metatile": ("hook_metatile:", "bool",
                "int x, int y, int32_t tile, bool solid, capsule::map::MapCell& cell, "
                "capsule::map::MetatileId* layers",
                "A script's setmetatile: the game's tile as the cell (in: the shown one) and its layers (in: none); "
                "false: no edit."),
   "movement": ("hook_movement:", "bool",
                "int32_t type, capsule::map::Movement& movement, uint8_t& arg, uint8_t& flags, uint8_t& facing",
                "A script's template movement: the game's movement type as the engine's; false: no change."),
}
## A hook's prefix.
HOOK_PREFIX = "hook:"
## A game condition's prefix.
HOOK_IF_PREFIX = "hook_if:"
## A negated condition's prefix.
NOT_PREFIX = "!"
## The item that ends the frame.
END = "end"
## D-36 §3.2 F4a: a part's prefix (a frame item that runs the part).
PART_PREFIX = "part:"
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
   "fade": Stage(),
   "sprites": Stage(),
   "map": Stage(),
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
   ## The frame has a "fade" stage.
   steps_fade: bool = False
   ## The fade style (None: the engine's linear default).
   fade: dict[str, Any] | None = None
   ## The warp, normalized (every key present).
   warp: dict[str, Any] | None = None
   ## D-36 §3.2 F3: the step events: (item, hook name or None), in order.
   steps: list[tuple[str, str | None]] | None = None
   ## The behaviour kinds a step is not one on.
   no_step_on: list[str] | None = None
   ## The scripts: start and end hook names (None: none), spotters_stop.
   scripts: dict[str, Any] | None = None
   ## D-36 §3.2 F4c: the map edits' hooks (metatile, movement: a name or None).
   cells: dict[str, str | None] | None = None
   ## The typed hooks (name -> kind of TYPED_HOOKS), in first-use order.
   typed: dict[str, str] | None = None
   ## D-36 §3.2 F4a: the intent hook's name, or None (the field stage takes update()'s intent).
   intent: str | None = None
   ## D-36 §3.2 F4a: the parts (name -> items), in the file's order.
   parts: dict[str, list[Any]] | None = None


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
   if profile.typed and name in profile.typed:
      raise FieldError(f"{where}: hook {name!r} is already used as another kind of hook")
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


def _check_items(items: Any, profile: Profile, where: str, path: frozenset[str], in_part: bool = False) -> None:
   """!Checks a list of items.
   @param items    the list as read
   @param profile  the profile under check
   @param where    its place, for errors
   @param path     the conditions asserted (true) on the way here
   @param in_part  the items are a part's (no "end", no part)
   @throws FieldError on a rule broken
   @return None"""
   if not isinstance(items, list):
      raise FieldError(f"{where}: a list of items")
   for i, item in enumerate(items):
      here = f"{where}[{i}]"
      if isinstance(item, str):
         if item == END:
            if in_part:
               raise FieldError(f"{here}: a part does not end the frame")
            if i != len(items) - 1:
               raise FieldError(f"{here}: \"end\" is the last item of its list")
         elif item.startswith(HOOK_PREFIX):
            _note_hook(profile, _hook_name(item, HOOK_PREFIX, here), False, here)
         elif item.startswith(PART_PREFIX):
            name = _hook_name(item, PART_PREFIX, here)
            if in_part:
               raise FieldError(f"{here}: a part runs no part")
            if name not in (profile.parts or {}):
               raise FieldError(f"{here}: no part {name!r} in \"parts\"")
            profile.uses_intent = True   # the part is given the frame's input
         elif item in STAGES:
            if item == "release" and RELEASE_NEEDS not in path:
               raise FieldError(f"{here}: \"release\" runs only inside a branch when \"{RELEASE_NEEDS}\"")
            profile.uses_intent = profile.uses_intent or STAGES[item].takes_intent
            profile.steps_fade = profile.steps_fade or item == "fade"
         else:
            raise FieldError(f"{here}: unknown stage {item!r}")
      elif isinstance(item, dict) and set(item) == {FIRST}:
         _check_choice(item[FIRST], profile, f"{here}.first", path, in_part)
      else:
         raise FieldError(f"{here}: a stage, \"hook:NAME\", \"part:NAME\", \"end\" or {{\"first\": [...]}}")


def _check_choice(branches: Any, profile: Profile, where: str, path: frozenset[str], in_part: bool) -> None:
   """!Checks a choice's branches.
   @param branches  the list as read
   @param profile   the profile under check
   @param where     its place, for errors
   @param path      the conditions asserted on the way here
   @param in_part   a part's choice
   @throws FieldError on a rule broken
   @return None"""
   if not isinstance(branches, list) or not branches:
      raise FieldError(f"{where}: a non-empty list of branches")
   for i, branch in enumerate(branches):
      here = f"{where}[{i}]"
      if isinstance(branch, dict) and set(branch) == {"else"}:
         if i != len(branches) - 1:
            raise FieldError(f"{here}: \"else\" is the last branch")
         _check_items(branch["else"], profile, f"{here}.else", path, in_part)
      elif isinstance(branch, dict) and set(branch) == {"when", "do"}:
         bare = _check_condition(branch["when"], profile, f"{here}.when")
         negated = branch["when"].startswith(NOT_PREFIX)
         _check_items(branch["do"], profile, f"{here}.do", path if negated else path | {bare}, in_part)
      else:
         raise FieldError(f"{here}: {{\"when\": ..., \"do\": [...]}} or, last, {{\"else\": [...]}}")


def _check_parts(raw: Any, profile: Profile, where: str) -> None:
   """!Checks the parts (D-36 §3.2 F4a): lists of items the frame runs with "part:NAME", and the game's host may run
   on its own (a screen's open fade runs the field's part under it).
   @param raw      as read ({} without one)
   @param profile  the profile under check
   @param where    its place, for errors
   @throws FieldError on a rule broken
   @return None"""
   if not isinstance(raw, dict):
      raise FieldError(f"{where}: an object of named lists of items")
   profile.parts = {}
   for name, items in raw.items():
      here = f"{where}.{name}"
      if not HOOK_NAME.match(name):
         raise FieldError(f"{here}: part name {name!r} is not a lower-case identifier")
      _check_items(items, profile, here, frozenset(), in_part=True)
      profile.parts[name] = items


def _takes_intent(items: list[Any]) -> bool:
   """!Whether checked items give the frame's input to a stage or a part.
   @param items  the items
   @return true when one does"""
   for item in items:
      if isinstance(item, str) and (item.startswith(PART_PREFIX) or (item in STAGES and STAGES[item].takes_intent)):
         return True
      if isinstance(item, dict) and any(_takes_intent(b.get("do", b.get("else", []))) for b in item[FIRST]):
         return True
   return False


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
   _check_parts(data.get("parts", {}), profile, f"{where}: parts")
   _check_items(data["frame"], profile, f"{where}: frame", frozenset())
   if "fade" in data:
      profile.fade = _check_fade(data["fade"], f"{where}: fade")
   profile.typed = {}
   profile.warp = _check_warp(data.get("warp", {}), profile, f"{where}: warp")
   _check_steps(data.get("step_events", {"order": STEP_DEFAULT}), profile, f"{where}: step_events")
   _check_scripts(data.get("scripts", {}), profile, f"{where}: scripts")
   _check_cells(data.get("field_cells", {}), profile, f"{where}: field_cells")   # D-36 §3.2 F4c
   if "intent" in data:   # D-36 §3.2 F4a
      profile.intent = _typed_hook(data["intent"], "intent", profile, f"{where}: intent")
   return profile


def _typed_hook(text: Any, kind: str, profile: Profile, where: str) -> str:
   """!A typed hook (D-36 §3.2 F3).
   @param text     as read: TYPED_HOOKS[kind]'s prefix, then the name
   @param kind     a key of TYPED_HOOKS
   @param profile  the profile under check
   @param where    its place, for errors
   @return the hook's name
   @throws FieldError when it does not read, or the name is used as another kind of hook"""
   prefix = TYPED_HOOKS[kind][0]
   if not isinstance(text, str) or not text.startswith(prefix):
      raise FieldError(f"{where}: \"{prefix}NAME\"")
   name = _hook_name(text, prefix, where)
   assert profile.typed is not None
   if name in profile.hooks or profile.typed.setdefault(name, kind) != kind:
      raise FieldError(f"{where}: hook {name!r} is already used as another kind of hook")
   return name


def _check_steps(raw: Any, profile: Profile, where: str) -> None:
   """!Checks the step events (D-36 §3.2 F3).
   @param raw      as read
   @param profile  the profile under check (its steps and typed hooks)
   @param where    its place, for errors
   @throws FieldError on a rule broken
   @return None"""
   if not isinstance(raw, dict) or set(raw) - STEP_KEYS or "order" not in raw:
      raise FieldError(f"{where}: {{\"order\": [...], \"no_step_on\": [...]}}")
   order = raw["order"]
   if not isinstance(order, list) or not order:
      raise FieldError(f"{where}.order: a non-empty list")
   steps: list[tuple[str, str | None]] = []
   for i, item in enumerate(order):
      here = f"{where}.order[{i}]"
      if isinstance(item, str) and item in STEP_ITEMS:
         steps.append((item, None))
      elif isinstance(item, dict) and len(item) == 1 and next(iter(item)) in STEP_HOOK_ITEMS:
         key = next(iter(item))
         steps.append((key, _typed_hook(item[key], STEP_HOOK_ITEMS[key], profile, here)))
      else:
         raise FieldError(f"{here}: one of {', '.join(STEP_ITEMS)}, or {{\"on_step\" | \"check\" | \"event\": "
                          "HOOK}")
   names = [item for item, _ in steps]
   for item in set(names):
      if names.count(item) > 1 and item not in STEP_HOOK_ITEMS.keys() - {"event"}:
         raise FieldError(f"{where}.order: {item!r} more than once")
   if names.count("event") != 1:
      raise FieldError(f"{where}.order: \"event\" exactly once (the field's event is taken there)")
   kinds = raw.get("no_step_on", [])
   if not isinstance(kinds, list) or any(k not in BEHAVIOR_KINDS[1:] for k in kinds):
      raise FieldError(f"{where}.no_step_on: a list of {', '.join(BEHAVIOR_KINDS[1:])}")
   profile.steps = steps
   profile.no_step_on = sorted(set(kinds), key=BEHAVIOR_KINDS.index)


def _check_scripts(raw: Any, profile: Profile, where: str) -> None:
   """!Checks the field scripts' hooks (D-36 §3.2 F3).
   @param raw      as read ({} without one)
   @param profile  the profile under check
   @param where    its place, for errors
   @throws FieldError on a rule broken
   @return None"""
   if not isinstance(raw, dict) or set(raw) - SCRIPT_KEYS:
      raise FieldError(f"{where}: an object of {', '.join(sorted(SCRIPT_KEYS))}")
   profile.scripts = {
      "start": None if "start" not in raw else _typed_hook(raw["start"], "script_start", profile, f"{where}.start"),
      "end": None if "end" not in raw else _typed_hook(raw["end"], "script_end", profile, f"{where}.end"),
      "stop": None if "stop" not in raw else _warp_hook(raw["stop"], profile, True, f"{where}.stop"),   # F4a
      "release": None if "release" not in raw else _warp_hook(raw["release"], profile, False,   # F4c
                                                              f"{where}.release"),
      "spotters_stop": _flag(raw.get("spotters_stop", False), f"{where}.spotters_stop"),
   }


def _check_cells(raw: Any, profile: Profile, where: str) -> None:
   """!Checks the script's map edits' hooks (D-36 §3.2 F4c).
   @param raw      as read ({} without one)
   @param profile  the profile under check
   @param where    its place, for errors
   @throws FieldError on a rule broken
   @return None"""
   if not isinstance(raw, dict) or set(raw) - CELL_KEYS:
      raise FieldError(f"{where}: an object of {', '.join(sorted(CELL_KEYS))}")
   profile.cells = {key: None if key not in raw else _typed_hook(raw[key], key, profile, f"{where}.{key}")
                    for key in sorted(CELL_KEYS)}


def _number(value: Any, low: int, high: int, where: str) -> int:
   """!A whole number in a range.
   @param value  as read
   @param low    smallest
   @param high   largest
   @param where  its place, for errors
   @return it
   @throws FieldError otherwise"""
   if isinstance(value, bool) or not isinstance(value, int) or not low <= value <= high:
      raise FieldError(f"{where}: a whole number from {low} to {high}")
   return value


def _flag(value: Any, where: str) -> bool:
   """!A true / false value.
   @param value  as read
   @param where  its place, for errors
   @return it
   @throws FieldError otherwise"""
   if not isinstance(value, bool):
      raise FieldError(f"{where}: true or false")
   return value


def _check_fade(raw: Any, where: str) -> dict[str, Any]:
   """!Checks the fade style.
   @param raw    as read
   @param where  its place, for errors
   @return {"style", "frames", "delta", "alternate", "hold", "from_shown", "first_at_once"}
   @throws FieldError on a rule broken"""
   if not isinstance(raw, dict) or raw.get("style") not in FADE_STYLES:
      raise FieldError(f"{where}: an object whose style is one of {', '.join(FADE_STYLES)}")
   allowed = LINEAR_KEYS if raw["style"] == FADE_STYLES[0] else STEPPED_KEYS
   unknown = set(raw) - allowed
   if unknown:
      raise FieldError(f"{where}: unknown keys {sorted(unknown)} for a {raw['style']} fade")
   out = {"style": raw["style"], "frames": 0, "delta": 0, "alternate": False, "hold": 0, "from_shown": False,
          "first_at_once": False}
   if raw["style"] == FADE_STYLES[0]:
      out["frames"] = _number(raw.get("frames", 0), 0, U8_LIMIT, f"{where}.frames")
      return out
   if "delta" not in raw:
      raise FieldError(f"{where}: a stepped fade needs \"delta\"")
   out["delta"] = _number(raw["delta"], 1, FADE_FULL, f"{where}.delta")
   out["hold"] = _number(raw.get("hold", 0), 0, U8_LIMIT, f"{where}.hold")
   for key in ("alternate", "from_shown", "first_at_once"):
      out[key] = _flag(raw.get(key, False), f"{where}.{key}")
   return out


def _warp_hook(text: Any, profile: Profile, condition: bool, where: str) -> str:
   """!A hook the warp names.
   @param text       as read: "hook:NAME", or "hook_if:NAME" for a condition
   @param profile    the profile under check
   @param condition  a condition is wanted
   @param where      its place, for errors
   @return the hook's name
   @throws FieldError otherwise"""
   prefix = HOOK_IF_PREFIX if condition else HOOK_PREFIX
   if not isinstance(text, str) or not text.startswith(prefix):
      raise FieldError(f"{where}: \"{prefix}NAME\"")
   name = _hook_name(text, prefix, where)
   _note_hook(profile, name, condition, where)
   return name


def _check_warp(raw: Any, profile: Profile, where: str) -> dict[str, Any]:
   """!Checks the warp's phases.
   @param raw      as read ({} without one)
   @param profile  the profile under check (its hooks)
   @param where    its place, for errors
   @return every key of WARP_KEYS, normalized (hooks by name)
   @throws FieldError on a rule broken"""
   if not isinstance(raw, dict):
      raise FieldError(f"{where}: an object")
   unknown = set(raw) - WARP_KEYS
   if unknown:
      raise FieldError(f"{where}: unknown keys {sorted(unknown)}")
   out: dict[str, Any] = {}
   for key, (default, other) in WARP_CHOICES.items():
      value = raw.get(key, default)
      if value not in (default, other):
         raise FieldError(f"{where}.{key}: \"{default}\" or \"{other}\"")
      out[key] = value
   for key, condition in (("leave", False), ("covered_until", True), ("arrive", False)):
      items = raw.get(key, [])
      if not isinstance(items, list):
         raise FieldError(f"{where}.{key}: a list")
      out[key] = [_warp_hook(h, profile, condition, f"{where}.{key}[{i}]") for i, h in enumerate(items)]
   out["load_frames"] = _number(raw.get("load_frames", 0), 0, U8_LIMIT, f"{where}.load_frames")
   frames = raw.get("on_load_frame", {})
   if not isinstance(frames, dict):
      raise FieldError(f"{where}.on_load_frame: an object of frame numbers")
   out["on_load_frame"] = {}
   for key, hook in frames.items():
      here = f"{where}.on_load_frame[{key}]"
      if not key.isdigit() or not 1 <= int(key) <= out["load_frames"]:
         raise FieldError(f"{here}: a covered frame, 1 to load_frames ({out['load_frames']})")
      out["on_load_frame"][int(key)] = _warp_hook(hook, profile, False, here)
   arrive_with = raw.get("arrive_with", ARRIVE_ENGINE)
   out["arrive_with"] = None if arrive_with == ARRIVE_ENGINE else \
      _warp_hook(arrive_with, profile, False, f"{where}.arrive_with")
   fade_in = raw.get("fade_in")
   out["fade_in"] = None
   if fade_in is not None:
      if not isinstance(fade_in, dict) or set(fade_in) != {"when", "step"}:
         raise FieldError(f"{where}.fade_in: {{\"when\": \"hook_if:NAME\", \"step\": N}}")
      out["fade_in"] = (_warp_hook(fade_in["when"], profile, True, f"{where}.fade_in.when"),
                        _number(fade_in["step"], 1, FADE_FULL, f"{where}.fade_in.step"))
   exit_hook = raw.get("exit_hook")
   out["exit_hook"] = None if exit_hook is None else _warp_hook(exit_hook, profile, True, f"{where}.exit_hook")
   out["field_runs"] = _flag(raw.get("field_runs", False), f"{where}.field_runs")   # F2c: the field runs idle
   starting = raw.get("starting")   # F4b: a script's or a slot's warp is about to start
   out["starting"] = None if starting is None else _typed_hook(starting, "warp_start", profile, f"{where}.starting")
   return out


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
      elif isinstance(item, str) and item.startswith(PART_PREFIX):
         out.append(f"{pad}parts::{item[len(PART_PREFIX):]}(intent);   // its items mark themselves")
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
      "#include \"capsule/map/map.h\"",
      "#include \"capsule/overworld/fade.h\"",
      "#include \"capsule/overworld/stages.h\"",
      "#include \"capsule/overworld/trace.h\"",
   ]
   if profile.fade is not None:
      lines.append("#include \"capsule/script/port.h\"")
   if hooks_header is not None:
      lines.append(f"#include \"{hooks_header}\"")
   lines += ["", "namespace capsule::overworld", "{", ""]
   attribute = "[[gnu::weak]] " if weak else ""
   _emit_parts(profile, attribute, lines)
   lines.append(f"{attribute}void run_frame(const capsule::field::Intent& intent)")
   lines.append("{")
   if not profile.uses_intent:
      lines.append(f"{INDENT}(void)intent;   // no stage of this profile takes the input")
   _emit_items(profile.frame, 1, lines)
   lines.append(f"{INDENT}CAPSULE_FIELD_END_FRAME();")
   lines += ["}", ""]
   _emit_fade(profile, attribute, lines)
   _emit_warp(profile, attribute, lines)
   _emit_steps(profile, attribute, lines)
   _emit_scripts(profile, attribute, lines)
   lines += ["}   // namespace capsule::overworld", ""]
   if profile.fade is not None:
      _emit_script_fade(lines)
   return "\n".join(lines)


def _emit_parts(profile: Profile, attribute: str, out: list[str]) -> None:
   """!The parts (namespace parts; D-36 §3.2 F4a), before the frame that runs them.
   @param profile    the checked profile
   @param attribute  the definitions' attribute
   @param out        the lines written so far
   @return None"""
   if not profile.parts:
      return
   out += ["namespace parts", "{", ""]
   for name, items in profile.parts.items():
      out += [f"{attribute}void {name}(const capsule::field::Intent& intent)", "{"]
      if not _takes_intent(items):
         out.append(f"{INDENT}(void)intent;   // no stage of this part takes the input")
      _emit_items(items, 1, out)
      out += ["}", ""]
   out += ["}   // namespace parts", ""]


def _cpp_bool(value: bool) -> str:
   """!A C++ boolean literal.
   @param value  the value
   @return "true" or "false"
   """
   return "true" if value else "false"


def _emit_fade(profile: Profile, attribute: str, out: list[str]) -> None:
   """!The fade style (fade::profile_style()).
   @param profile    the checked profile
   @param attribute  the definitions' attribute ("[[gnu::weak]] " or "")
   @param out        the lines written so far
   @return None"""
   f = profile.fade or {"style": FADE_STYLES[0], "frames": 0, "delta": 0, "alternate": False, "hold": 0,
                        "from_shown": False, "first_at_once": False}
   kind = "Linear" if f["style"] == FADE_STYLES[0] else "Stepped"
   out += [f"{attribute}const fade::Style& fade::profile_style()", "{",
           f"{INDENT}static constexpr Style kStyle{{Kind::{kind}, {f['frames']}, {f['delta']}, "
           f"{_cpp_bool(f['alternate'])}, {f['hold']}, {_cpp_bool(f['from_shown'])}, "
           f"{_cpp_bool(f['first_at_once'])}}};",
           f"{INDENT}return kStyle;", "}", ""]


def _emit_calls(names: Sequence[str]) -> list[str]:
   """!Calls of stage hooks, each marked in the trace.
   @param names  the hooks
   @return the lines (indented once)"""
   lines: list[str] = []
   for name in names:
      lines += [f"{INDENT}CAPSULE_FIELD_MARK(\"{name}\");", f"{INDENT}hooks::{name}();"]
   return lines


def _emit_warp(profile: Profile, attribute: str, out: list[str]) -> None:
   """!The warp's choices and hook bridges (namespace profile).
   @param profile    the checked profile
   @param attribute  the definitions' attribute
   @param out        the lines written so far
   @return None"""
   w = profile.warp
   assert w is not None
   slow = w["fade_in"]
   out += [f"{attribute}const profile::Warp& profile::warp()", "{",
           f"{INDENT}static constexpr Warp kWarp{{{_cpp_bool(w['door_enter'] != WARP_CHOICES['door_enter'][0])}, "
           f"{_cpp_bool(w['exit_door'] != WARP_CHOICES['exit_door'][0])}, {_cpp_bool(w['arrive_with'] is not None)}, "
           f"{_cpp_bool(profile.steps_fade)}, {_cpp_bool(w['field_runs'])}, {w['load_frames']}, "
           f"{slow[1] if slow else 0}}};",
           f"{INDENT}return kWarp;", "}", ""]
   out += [f"{attribute}void profile::warp_leave()", "{"] + _emit_calls(w["leave"]) + ["}", ""]
   ready = " && ".join(f"hooks::{n}()" for n in w["covered_until"]) or "true"
   out += [f"{attribute}bool profile::warp_covered_ready()", "{", f"{INDENT}return {ready};", "}", ""]
   out += [f"{attribute}void profile::warp_load_frame(uint8_t frame)", "{"]
   if not w["on_load_frame"]:
      out.append(f"{INDENT}(void)frame;")
   for n, name in sorted(w["on_load_frame"].items()):
      inner = INDENT + INDENT   # inside the if
      out += [f"{INDENT}if (frame == {n})", f"{INDENT}{{", f"{inner}CAPSULE_FIELD_MARK(\"{name}\");",
              f"{inner}hooks::{name}();", f"{INDENT}}}"]
   out += ["}", ""]
   out += [f"{attribute}void profile::warp_arrive_game()", "{"] + \
      _emit_calls([w["arrive_with"]] if w["arrive_with"] else []) + ["}", ""]
   out += [f"{attribute}void profile::warp_arrived()", "{"] + _emit_calls(w["arrive"]) + ["}", ""]
   slow_test = f"hooks::{slow[0]}()" if slow else "false"
   out += [f"{attribute}bool profile::warp_slow_fade_in()", "{", f"{INDENT}return {slow_test};", "}", ""]
   exit_test = f"hooks::{w['exit_hook']}()" if w["exit_hook"] else "false"
   out += [f"{attribute}bool profile::warp_exit_running()", "{", f"{INDENT}return {exit_test};", "}", ""]
   out += [f"{attribute}void profile::warp_starting(WarpStart& warp)", "{",   # D-36 §3.2 F4b
           f"{INDENT}hooks::{w['starting']}(warp);" if w["starting"] else f"{INDENT}(void)warp;", "}", ""]


def _emit_marked(call: str, mark: str, pad: str, out: list[str]) -> None:
   """!A step call whose outcome the trace marks (the generated code is compiled with the game's trace).
   @param call  the call, returning true when it took the frame
   @param mark  the trace's name
   @param pad   the indent
   @param out   the lines written so far
   @return None"""
   out += [f"{pad}if ({call})", f"{pad}{{", f"{pad}{INDENT}CAPSULE_FIELD_MARK(\"{mark}\");", f"{pad}}}"]


def _emit_step_item(item: str, hook: str | None, out: list[str], depth: int) -> None:
   """!One step events item.
   @param item   the item (STEP_ITEMS, or a key of STEP_HOOK_ITEMS)
   @param hook   its hook, or None
   @param out    the lines written so far
   @param depth  the indent
   @return None"""
   pad = INDENT * depth
   inner = pad + INDENT
   if item == "on_step":
      out += [f"{pad}if (step::stepping())", f"{pad}{{", f"{inner}CAPSULE_FIELD_MARK(\"{hook}\");"]
      _emit_marked(f"step::step_script(hooks::{hook}(step::info()))", "step_script", inner, out)
      out.append(f"{pad}}}")
   elif item == "check":
      out += [f"{pad}if (step::checking())", f"{pad}{{", f"{inner}CAPSULE_FIELD_MARK(\"{hook}\");",
              f"{inner}hooks::{hook}(step::stepped());", f"{pad}}}"]
   elif item == "event" and hook is not None:
      out += [f"{pad}if (step::has_event())", f"{pad}{{", f"{inner}CAPSULE_FIELD_MARK(\"{hook}\");",
              f"{inner}hooks::{hook}(step::field_event());", f"{pad}}}"]
      out += [f"{pad}else if (step::frame_script())", f"{pad}{{", f"{inner}CAPSULE_FIELD_MARK(\"frame_script\");",
              f"{pad}}}"]
   elif item == "event":
      out += [f"{pad}switch (step::event())", f"{pad}{{"]
      for taken, mark in EVENT_MARKS.items():
         out += [f"{pad}case step::Taken::{taken}:", f"{inner}CAPSULE_FIELD_MARK(\"{mark}\");", f"{inner}break;"]
      out += [f"{pad}case step::Taken::None:", f"{inner}break;", f"{pad}}}"]
   else:
      _emit_marked(f"step::{item}()", STEP_MARKS[item], pad, out)


def _emit_steps(profile: Profile, attribute: str, out: list[str]) -> None:
   """!The step events (profile::step_events(); D-36 §3.2 F3).
   @param profile    the checked profile
   @param attribute  the definitions' attribute
   @param out        the lines written so far
   @return None"""
   assert profile.steps is not None and profile.no_step_on is not None
   kinds = " | ".join(f"(1u << static_cast<unsigned>(capsule::map::BehaviorKind::{k.capitalize()}))"
                      for k in profile.no_step_on) or "0u"
   out += [f"{attribute}void profile::step_events()", "{", f"{INDENT}step::begin({kinds});",
           f"{INDENT}if (step::locked())", f"{INDENT}{{"]   # the controls are locked: the event (a spotter's)
   for item, hook in profile.steps:
      if item in STEP_LOCKED_ITEMS:
         _emit_step_item(item, hook, out, LOCKED_DEPTH)
   out += [f"{INDENT}{INDENT}return;", f"{INDENT}}}"]
   for item, hook in profile.steps:
      _emit_step_item(item, hook, out, BODY_DEPTH)
   out += ["}", ""]


def _emit_scripts(profile: Profile, attribute: str, out: list[str]) -> None:
   """!The field scripts' hooks (namespace profile; D-36 §3.2 F3).
   @param profile    the checked profile
   @param attribute  the definitions' attribute
   @param out        the lines written so far
   @return None"""
   sc = profile.scripts
   assert sc is not None
   out += [f"{attribute}bool profile::spotters_stop()", "{", f"{INDENT}return {_cpp_bool(sc['spotters_stop'])};",
           "}", ""]
   out += [f"{attribute}void profile::script_starting(const ScriptStart& start)", "{"]
   out += [f"{INDENT}hooks::{sc['start']}(start);"] if sc["start"] else [f"{INDENT}(void)start;"]
   out += ["}", ""]
   out += [f"{attribute}void profile::script_ended()", "{"]
   out += ([f"{INDENT}CAPSULE_FIELD_MARK(\"{sc['end']}\");", f"{INDENT}hooks::{sc['end']}();"]
           if sc["end"] else [])
   out += ["}", ""]
   out += [f"{attribute}void profile::script_release()", "{",   # D-36 §3.2 F4c
           f"{INDENT}hooks::{sc['release']}();" if sc["release"] else f"{INDENT}// no release hook", "}", ""]
   cells = profile.cells or {}
   done = "capsule::overworld::Translated::Done"
   refused = "capsule::overworld::Translated::Refused"
   default = f"{INDENT}return capsule::overworld::Translated::Default;"
   out += [f"{attribute}capsule::overworld::Translated profile::cell_metatile(int x, int y, int32_t tile, bool solid, "
           "capsule::map::MapCell& cell, capsule::map::MetatileId* layers)", "{"]
   out += ([f"{INDENT}return hooks::{cells['metatile']}(x, y, tile, solid, cell, layers) ? {done} : {refused};"]
           if cells.get("metatile") else
           [f"{INDENT}(void)x;", f"{INDENT}(void)y;", f"{INDENT}(void)tile;", f"{INDENT}(void)solid;",
            f"{INDENT}(void)cell;", f"{INDENT}(void)layers;", default])
   out += ["}", ""]
   out += [f"{attribute}capsule::overworld::Translated profile::template_movement(int32_t type, "
           "capsule::map::Movement& movement, uint8_t& arg, uint8_t& flags, uint8_t& facing)", "{"]
   out += ([f"{INDENT}return hooks::{cells['movement']}(type, movement, arg, flags, facing) ? {done} : {refused};"]
           if cells.get("movement") else
           [f"{INDENT}(void)type;", f"{INDENT}(void)movement;", f"{INDENT}(void)arg;", f"{INDENT}(void)flags;",
            f"{INDENT}(void)facing;", default])
   out += ["}", ""]
   stop_test = f"hooks::{sc['stop']}()" if sc["stop"] else "false"   # D-36 §3.2 F4a
   out += [f"{attribute}bool profile::script_stop()", "{", f"{INDENT}return {stop_test};", "}", ""]
   out += [f"{attribute}capsule::field::Intent profile::field_intent(const capsule::field::Intent& given)", "{",
           f"{INDENT}return {f'hooks::{profile.intent}(given)' if profile.intent else 'given'};", "}", ""]


def _emit_script_fade(out: list[str]) -> None:
   """!The script fade op through the runner's fade (a profile with a fade style).
   @param out  the lines written so far
   @return None"""
   out += ["/// The script fade op (fadescreen, fadescreenspeed): the runner's fade in the profile's style.",
           "void capsule::script::world::fade(FadeOp kind, uint8_t speed, uint8_t flags)", "{",
           f"{INDENT}(void)flags;",
           f"{INDENT}const bool out = kind == FadeOp::ToBlack || kind == FadeOp::ToWhite;",
           f"{INDENT}const bool white = kind == FadeOp::ToWhite || kind == FadeOp::FromWhite;",
           f"{INDENT}capsule::overworld::fade::begin(out, white ? capsule::overworld::fade::kWhite : "
           "capsule::overworld::fade::kBlack, speed);",
           "}", "",
           "/// The script's wait for the fade.",
           "bool capsule::script::world::fading()", "{",
           f"{INDENT}return capsule::overworld::fade::active();", "}", ""]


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
      "#include \"capsule/overworld/stages.h\"",
      "",
      "namespace capsule::overworld::hooks",
      "{",
      "",
   ]
   for name, condition in profile.hooks.items():
      kind = "bool" if condition else "void"
      lines.append(f"{kind} {name}();   ///< {'A condition' if condition else 'A stage'} of the field's frame.")
   for name, typed in (profile.typed or {}).items():   # D-36 §3.2 F3
      _prefix, result, params, what = TYPED_HOOKS[typed]
      lines.append(f"{result} {name}({params});   ///< {what}")
   lines += ["", "}   // namespace capsule::overworld::hooks", ""]
   if profile.parts:   # D-36 §3.2 F4a: the parts a game's host may run on its own
      lines += ["namespace capsule::overworld::parts", "{", ""]
      lines += [f"void {name}(const capsule::field::Intent& intent);   ///< The profile's part {name!r}."
                for name in profile.parts]
      lines += ["", "}   // namespace capsule::overworld::parts", ""]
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
      named = [*profile.hooks, *(profile.typed or {}), *(f"part {n}" for n in profile.parts or {})]
      if named and args.hooks is None:
         raise FieldError(f"{args.field}: it names hooks ({', '.join(named)}): pass --hooks")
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
