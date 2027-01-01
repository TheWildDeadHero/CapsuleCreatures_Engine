"""!What a battle is about (D-51): structure.json `battle_context`, the names effect logic reads the battle's context
by (`field.encounter_method == surf`, `field.map_kind == underwater`, `field.battle_kind == exhibition`,
`field.time_of_day == night`).

The section is {"encounter_methods", "map_kinds", "battle_kinds", "times_of_day"}, each a list of names (every key
optional; a list left out names nothing, so logic cannot compare that read with a name):
  - encounter_methods: the world's encounter_methods names, in the world's order (the game puts the method that started
    an unowned battle in capsule::battle::Setup::context; the world's compile, tools/encounter_compiler.py, checks that
    they match when the world names its own);
  - map_kinds: the world's map_kinds, in its order (Setup::context.map_kind is a map's kind - 1; checked by the
    world's compile the same way when the world names map kinds);
  - battle_kinds: the game's kinds of battle (an unowned battle, a party battle, a special zone's, ...; the game sets
    Setup::context.kind; battle_ids.h BATTLE_KIND_<NAME>);
  - times_of_day: the clock's periods (capsule/core/clock.h time_of_day()); default the values of the transformation's
    `time_of_day` context value (structure transformation.context_values), so a game names its periods once.

Nothing here is ROM data: the reads are the engine's (src/battle/effect_host.cpp), the names only the compilers'.
"""
from __future__ import annotations

import re
from collections.abc import Mapping, Sequence
from typing import Any

from .common import Json, ManifestError, check_keys, ident, register_keys

## Key of the section in structure.json.
CONTEXT_KEY = "battle_context"
## The section's lists, in the order the effect compiler's catalog names them.
LISTS = ("encounter_methods", "map_kinds", "battle_kinds", "times_of_day")
## The list of the clock's periods (defaulted from the transformation's time_of_day context value).
TIMES_OF_DAY = "times_of_day"
## The world's encounter method list the section's must match (tools/encounter_compiler.py).
ENCOUNTER_METHODS = "encounter_methods"
## The world's map kind list the section's must match (tools/map_compiler.py map_kinds).
MAP_KINDS = "map_kinds"
## The game's battle kinds (battle_ids.h BATTLE_KIND_<NAME>).
BATTLE_KINDS = "battle_kinds"
## Most names of each list: a context value is a byte, 255 (capsule::battle::kNone8) is none.
MAX_NAMES = {"encounter_methods": 16, "map_kinds": 254, "battle_kinds": 254, "times_of_day": 254}
## The growth context value whose values name the clock's periods (tools/battlec/growth.py TIME_OF_DAY).
TIME_OF_DAY_CONTEXT = "time_of_day"
## A name: a letter, then letters, digits, underscores or dashes (effect logic quotes the ones it must).
NAME = re.compile(r"[A-Za-z][A-Za-z0-9_\- ]*\Z")
## Prefix of the battle kinds' constants in battle_ids.h.
BATTLE_KIND_PREFIX = "BATTLE_KIND_"

register_keys({CONTEXT_KEY: set(LISTS)})


def names_of(src: Json, key: str, where: str) -> list[str]:
   """!One list of the section.
   @param src    the section
   @param key    the list's key
   @param where  location
   @return its names
   """
   raw = src.get(key, [])
   w = f"{where}.{key}"
   if not isinstance(raw, list) or len(raw) > MAX_NAMES[key]:
      raise ManifestError(f"{w}: a list of at most {MAX_NAMES[key]} names")
   for k, name in enumerate(raw):
      if not isinstance(name, str) or not NAME.match(name):
         raise ManifestError(f"{w}[{k}]: a name (a letter first), got {name!r}")
   if len(set(raw)) != len(raw):
      raise ManifestError(f"{w}: a name is given twice")
   return list(raw)


def compile_context(src: Json, contexts: Sequence[Mapping[str, Any]], where: str) -> dict[str, list[str]]:
   """!The structure's battle_context section.
   @param src       structure.json battle_context (None: no names but the clock's periods)
   @param contexts  the transformation's compiled context values (growth.compile_contexts(); their time_of_day's
                    values are the default periods)
   @param where     location (the structure manifest)
   @return {list key: names} for every key of LISTS
   """
   w = f"{where}: {CONTEXT_KEY}"
   if src is None:
      src = {}
   elif not isinstance(src, dict):
      raise ManifestError(f"{w}: an object of name lists ({', '.join(LISTS)})")
   check_keys(src, CONTEXT_KEY, w)
   out = {key: names_of(src, key, w) for key in LISTS}
   if TIMES_OF_DAY not in src:
      clock = next((cv for cv in contexts if cv["name"] == TIME_OF_DAY_CONTEXT), None)
      out[TIMES_OF_DAY] = list(clock["values"]) if clock is not None else []
   return out


def check_world(names: Mapping[str, Sequence[str]], world: Mapping[str, Sequence[str]], where: str) -> None:
   """!Checks the section's world lists against the world's (the world's compile calls this): each list both give is
   the world's, in its order. A world that names no map kinds (or no encounter methods of its own) leaves the
   structure's list unchecked: a battle template may name kinds before the game's world does.
   @param names  compile_context() result (or the raw section's lists)
   @param world  {"encounter_methods": the world's method names, or None when it names none, "map_kinds": its map
                 kinds, or None}
   @param where  location (messages)
   @return None
   @throws ManifestError naming the first difference
   """
   for key in (ENCOUNTER_METHODS, MAP_KINDS):
      given = list(names.get(key) or [])
      if world.get(key) is None:
         continue
      if given and given != list(world.get(key) or []):
         raise ManifestError(f"{where}: the battle structure's {CONTEXT_KEY}.{key} ({', '.join(given)}) must be the "
                             f"world's {key} in its order ({', '.join(world.get(key) or []) or 'none'})")


def context_ids(names: Mapping[str, Sequence[str]], src_name: str) -> list[str]:
   """!battle_ids.h constants: BATTLE_KIND_<NAME> and NUM_BATTLE_KINDS, for a structure that names battle kinds (the
   world's headers name its encounter methods and map kinds; the growth ids name the clock's periods).
   @param names     compile_context() result
   @param src_name  manifest name (messages)
   @return lines (none without battle kinds)
   """
   if not names.get(BATTLE_KINDS):
      return []
   lines = []
   seen = set()
   for i, name in enumerate(names.get(BATTLE_KINDS, [])):
      idn = f"{BATTLE_KIND_PREFIX}{ident(name)}"
      if idn in seen:
         raise ManifestError(f"{src_name}: two battle kinds give the identifier {idn}")
      seen.add(idn)
      lines.append(f"inline constexpr uint8_t {idn} = {i};")
   lines.append(f"inline constexpr int NUM_BATTLE_KINDS = {len(names.get(BATTLE_KINDS, []))};")
   lines.append("")
   return lines
