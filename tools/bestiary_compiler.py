#!/usr/bin/env python3
"""!Compile a game's bestiary (capsule.bestiary/1, D-45) into its ROM tables (capsule::bestiary::data(),
include/capsule/bestiary/bestiary.h) and the ids its code uses.

    bestiary_compiler.py BESTIARY.json OUT.cpp [--ids IDS.h] [--world WORLD.json] [--battle BATTLE.json]
                         [--dex N] [--code-page PAGE.json] [--debug-names] [--depfile OUT.d]
                         [--usage usage/GAME/bestiary.json]

Run alone (no OUT.cpp: `bestiary_compiler.py BESTIARY.json [--world ...] [--battle ...]`), it checks the manifest,
prints its summary and the habitat of every entry.

A project names its bestiary as `"bestiary"` in its capsule.project/1 (relative to the project file); capsule_game()
passes the project's world (`"maps"`), battle manifest (`"battle"`), dex count (`"dex": {"entries": N}`, which must
then equal the bestiary's entries) and code page. The engine fixes no field: the manifest declares them all.

Manifest keys:
  - schema: "capsule.bestiary/1"; editor (optional): the studio's notes.
  - entries: the bestiary's entries, numbered 1 to N in this order (the dex's numbering: the seen and caught sets are
    over them): {"key": a unique name (bestiary_ids.h BESTIARY_ENTRY_<KEY>), "species": a species of the battle
    manifest (optional; one species may fill several entries, e.g. forms)}.
  - dexes: 1 to 32 numberings over the entries, each {"name", "entries": "all" (every entry in order) or a list of
    entry keys (number 1 first; an entry at most once), "scope" (optional, with the world's worlds tree): {"world" |
    "region" | "subregion": a level's name}: the dex is that level's (capsule::bestiary::dex_scope()); with it,
    "entries": "habitat" numbers, in entry order, every entry whose habitat lists an area under that level}. Default:
    one dex "all" of every entry.
  - parameters: up to 64 fields every entry has, each {"name", "kind", "storage": "rom" (default) | "save",
    "default", ...} by kind:
      number   "bits" 1-32 (default from the range, else 16), "min", "max" (default 0 and 2^bits - 1; a negative min
               stores it signed); a value must fit both;
      text     "max" characters (1-255; the game's code page, no markup); ROM only;
      choice   "choices": names (a value is a name; read as its index);
      flags    "flags": up to 32 names (a value is a list of names; read as bits);
      species  a species of the battle manifest (read as its index; none: 0xFFFF);
      area     one of the manifest's areas (read as its index; none: 0xFFFF);
      list     "of": one of the kinds above but text, with that kind's keys, and "length": the most items
               (1-255, default 255); ROM only.
    A save parameter (number, choice, flags, species or area) starts each new game at its default and is kept in the
    save image's Bestiary section; its values are play's, so the manifest gives none.
  - areas: named groups of maps (e.g. a region map's sections; a map may be in several), each {"name", "maps":
    [map names of the world]}. Up to 65534. With the world's worlds tree (tools/world_tree.py) each area sits under
    the nearest level holding all its maps: its subregion, else their region, else their world (an area spanning two
    worlds is refused); capsule::bestiary::area_place() and the habitat queries in_subregion() / in_region() /
    in_world() read it.
  - ext: connector blocks (tools/connectors.py: the bestiary's own, the "bestiary" attach point, and each area's,
    "area"); load() takes them off.
  - functions: named results the engine computes, each of a function kind (at most one of each kind):
      habitat     for every entry, the areas where its species appears in the world's encounter tables, each with
                  the methods it appears by there (bits of the world's encounter_methods) and the conditions every
                  one of its appearances there requires (bits of the world's encounter_conditions; 0 when any
                  appearance needs none); then the overrides. D-51: optional "tiers", spawn-rarity tiers from the
                  most common to the rarest, each {"name", "min": the least share of a table, "20%", "1/5", 0.2 or
                  0}, mins falling: each method of a record gets the first tier whose min the species' share reaches
                  (a share below every min: the last tier). The share is its weight over the table's
                  (table_shares(): its best over the condition sets the table's entries require; modifiers left
                  out), the best of the area's tables (maps and slots) of that method. An added area's record has no
                  tier.
      reveal      D-51: which parameters and functions (the subjects) an entry shows: "rules", each {"params":
                  [names of parameters or functions], "when": "seen" | "caught" | {"param": a save number
                  parameter, "at_least": N} | D-52 {"research_level": N, "research": the research function
                  (optional)} or a list of them (all must hold)}. A subject is shown when one rule naming it
                  holds; one no rule names is always shown. "seen" holds for a caught entry too. It takes no
                  per-entry value.
      research    D-52: "tasks", each {"name", "event": one of TASK_EVENTS, "counter": a save number parameter,
                  "steps": the counter's values, rising (1 and up, within the counter's max), "points": N per step
                  or one number per step, "move": a battle manifest move (move_used only; default: any move),
                  "entries": entry keys (default: every entry)}, and "levels": the points each research level
                  needs, rising (both may be empty: a research being written). The engine adds one to an entry's
                  counter for each event of a task of the entry (capsule::bestiary::raise_event()); an entry's
                  points are its tasks' reached steps', its level the levels its points reach. Two tasks of one
                  entry never share a counter. It takes no per-entry value.
      held_items  for every entry, the unowned held items of its species (the battle manifest's species
                  `unowned_items`, tools/battlec/unowned_items.py): each item with its share of the battle's draw (the
                  structure's unowned_item_roll out_of); an entry without a species, or whose species lists none, has
                  none. Its values take no override.
  - values: {entry key: {parameter name: value, function name: override}}; a parameter an entry leaves out takes
    its default (number 0 or its min, the first choice, no flags, empty text or list, no species or area). A habitat
    override is {"add": [areas], "remove": [areas], "hidden": true | false}: added areas (methods and conditions 0)
    cover what the tables do not hold (gifts, events, roaming), removed ones what they should not show, and a hidden
    habitat has no records (the game shows it as unknown).

A map of the world with encounter tables that is in no area is reported (a warning, the build goes on); a species
of the tables that no entry has is left out.

Outputs: OUT.cpp defines capsule::bestiary::data() (and, with a held_items function,
capsule::bestiary::held_items_data(); D-52 with a research function, capsule::bestiary::research_data()); --ids
writes bestiary_ids.h (namespace bestiary_ids:
BESTIARY_PARAM_<NAME>, BESTIARY_CHOICE_<PARAM>_<NAME>, BESTIARY_FLAG_<PARAM>_<NAME> (bit index), BESTIARY_DEX_<NAME>,
BESTIARY_AREA_<NAME>, BESTIARY_ENTRY_<KEY>, D-51 BESTIARY_FUNCTION_<NAME> (0x80 + its index: the reveal's subject id
of a function), BESTIARY_TIER_<HABITAT>_<NAME>, D-52 BESTIARY_TASK_<NAME> and NUM_BESTIARY_RESEARCH_LEVELS, and
their NUM_ counts); --usage writes a usage record (bestiary.feature:
the counts; bestiary.bytes: rom, ram and save bytes). The summary line names the ROM, RAM and save bytes.

Editors call load() (the checked manifest), compile_bestiary() (everything, with the derived habitat per entry before
and after its override, and the held items per entry), describe_held(), save_section_bytes() (the save section's
size, tools/save_layout.py), reveal_shown() and D-52 research_points(), research_level() and task_steps() (previews
from given counters).
"""
from __future__ import annotations

import json
import sys
from collections.abc import Mapping, Sequence
from fractions import Fraction
from pathlib import Path
from typing import Any

sys.path.insert(0, str(Path(__file__).resolve().parent))
import connectors  # noqa: E402
import encounter_compiler as ec  # noqa: E402
import text_encoder  # noqa: E402
import usage  # noqa: E402
import world_tree as wt  # noqa: E402

## The manifest's schema.
SCHEMA = "capsule.bestiary/1"
## Parameter kinds, in capsule::bestiary::Kind order.
KINDS = ("number", "text", "choice", "flags", "species", "area")
## The kind word of a list parameter (its items' kind is "of").
LIST_KIND = "list"
## Storages, in capsule::bestiary::Storage order.
STORAGES = ("rom", "save")
## The kinds a save parameter may have (a value of up to 4 bytes).
SAVE_KINDS = ("number", "choice", "flags", "species", "area")
## The function kinds the engine provides.
FUNCTION_KINDS = ("habitat", "reveal", "held_items", "research")
## The habitat function's kind.
HABITAT_KIND = "habitat"
## D-51: the reveal function's kind (which parameters an entry shows, by its dex state and save counters).
REVEAL_KIND = "reveal"
## The function kind listing an entry's unowned held items (its records come from the battle manifest).
HELD_ITEMS_KIND = "held_items"
## D-52: the research function's kind (tasks whose counters events raise, steps giving points, levels).
RESEARCH_KIND = "research"
## D-52: what raises a research task's counter, in capsule::bestiary::TaskEvent order.
TASK_EVENTS = ("recruited", "defeated", "transformed", "form_changed", "move_used", "seen")
## D-52: the task event a move filters.
MOVE_EVENT = "move_used"
## D-52: most research tasks (an 8-bit task index; kNoTask stays free).
MAX_TASKS = 254
## D-52: most steps of one task (an 8-bit count).
MAX_STEPS = 255
## D-52: most points of one step (16 bits).
MAX_STEP_POINTS = 0xFFFF
## D-52: most research levels (an 8-bit count).
MAX_LEVELS = 255
## D-52: most points a level may need (32 bits).
MAX_LEVEL_POINTS = 0xFFFFFFFF
## D-52: most steps and task entries in all (16-bit offsets).
MAX_RESEARCH_RECORDS = 0xFFFF
## D-52: a task's move when every move raises it (capsule::bestiary::kAnyMove).
ANY_MOVE = 0xFFFF
## D-52: bytes of capsule::bestiary::Research.
RESEARCH_STRUCT_BYTES = 20
## D-52: bytes of one capsule::bestiary::ResearchTask.
RESEARCH_TASK_BYTES = 12
## D-52: bytes of one capsule::bestiary::ResearchStep.
RESEARCH_STEP_BYTES = 8
## D-51: most spawn-rarity tiers of a habitat function (8-bit tier indices; kNoTier stays free).
MAX_TIERS = 32
## D-51: a habitat record's method without a tier (capsule::bestiary::kNoTier: an added area, or no tiers).
NO_TIER = 0xFF
## D-51: most tier values in all (16-bit offsets per entry).
MAX_TIER_VALUES = 0xFFFF
## D-51: the reveal conditions' words, in capsule::bestiary::RevealWhen order (the last is a save counter's
## {"param", "at_least"}).
REVEAL_WHENS = ("seen", "caught", "at_least", "research_level")
## D-51: the reveal conditions written as a word.
REVEAL_WORDS = ("seen", "caught")
## D-52: the reveal condition asking a research level ({"research_level": N, "research": the function, optional}).
RESEARCH_LEVEL = "research_level"
## D-51: a function's id in the reveal's subject space (bestiary_ids.h BESTIARY_FUNCTION_<NAME>): this plus its
## index, above every parameter id (capsule::bestiary::kFunctionSubject).
FUNCTION_SUBJECT = 0x80
## D-51: most reveal rule records (one per subject a rule names) and conditions in all (16-bit offsets).
MAX_REVEAL_RECORDS = 0xFFFF
## D-51: most conditions of one rule (an 8-bit count).
MAX_REVEAL_CONDITIONS = 255
## Bytes of one capsule::bestiary::HeldItem (item, share).
HELD_ITEM_BYTES = 4
## Bytes of capsule::bestiary::HeldItems.
HELD_ITEMS_STRUCT_BYTES = 12
## A percentage's denominator (describe_held()).
PERCENT = 100
## Decimal steps a percentage is shown with before it is shown as a fraction (two decimals).
DECIMAL_STEPS = 100
## The dex word for every entry in order.
ALL_ENTRIES = "all"
## The default dex's name (a manifest without "dexes").
DEFAULT_DEX = "all"
## Most entries (capsule::bestiary::kMaxEntries, the dex's u16 count).
MAX_ENTRIES = 0xFFFF
## Most parameters (an 8-bit id).
MAX_PARAMS = 64
## Most dexes.
MAX_DEXES = 32
## Most areas (16-bit ids; 0xFFFF is "none").
MAX_AREAS = 0xFFFE
## Most choices of a choice parameter (16-bit values; 0xFFFF stays free).
MAX_CHOICES = 0xFFFE
## Most flags of a flags parameter (a 32-bit value).
MAX_FLAGS = 32
## Most flags of a save flags parameter (capsule::bestiary::set() keeps values within an int32 range).
MAX_SAVE_FLAGS = 31
## Most bits of a number.
MAX_NUMBER_BITS = 32
## A number's bits when neither bits nor a range is given.
DEFAULT_NUMBER_BITS = 16
## Highest value a read returns (capsule::bestiary::number() answers an int32).
INT32_MAX = 0x7FFFFFFF
## Lowest value a read returns.
INT32_MIN = -0x80000000
## Most characters of a text parameter.
MAX_TEXT = 255
## Most items of a list.
MAX_LIST = 255
## Most habitat records in all (16-bit offsets per entry).
MAX_RECORDS = 0xFFFF
## A species or area value naming none (capsule::bestiary::kNoValue).
NO_VALUE = 0xFFFF
## Bytes of a species or area value.
INDEX_BYTES = 2
## Value widths in bytes a column may have (1, 2 or 4).
WIDTHS = (1, 2, 4)
## Bits per byte.
BYTE_BITS = 8
## Most choices one byte holds.
BYTE_VALUES = 256
## Largest offset a 16-bit column holds.
U16_MAX = 0xFFFF
## Bytes of a 16-bit value.
U16_BYTES = 2
## Bytes of a 32-bit value.
U32_BYTES = 4
## capsule::bestiary::kFlagSigned.
FLAG_SIGNED = 0x01
## capsule::bestiary::kFlagList.
FLAG_LIST = 0x02
## The save section's width byte: the value was signed (capsule::bestiary::kSaveSigned).
SAVE_SIGNED = 0x80
## The Bestiary save section's head: the entry count (2) and the parameter count (1) (capsule::save::
## kBestiaryHeadBytes).
SAVE_HEAD_BYTES = 3
## Per save parameter: its key (4) and its width byte (1) (capsule::save::kBestiaryParamBytes).
SAVE_PARAM_BYTES = 5
## FNV-1a 32 offset basis.
FNV_BASIS = 0x811C9DC5
## FNV-1a 32 prime.
FNV_PRIME = 0x01000193
## 32-bit mask.
U32_MASK = 0xFFFFFFFF
## Prefix of a parameter's save key text ("bestiary:NAME").
KEY_PREFIX = "bestiary:"
## Bytes of one capsule::bestiary::Param (the summary's ROM count).
PARAM_STRUCT_BYTES = 32
## Bytes of one capsule::bestiary::Dex.
DEX_STRUCT_BYTES = 12
## Bytes of one capsule::bestiary::Record.
RECORD_BYTES = 8
## Bytes of capsule::bestiary::Data and capsule::bestiary::Habitat together (D-51: with their tiers and reveal
## pointers).
DATA_STRUCT_BYTES = 64
## D-51: bytes of capsule::bestiary::Tiers.
TIERS_STRUCT_BYTES = 12
## D-51: bytes of capsule::bestiary::Reveal.
REVEAL_STRUCT_BYTES = 12
## D-51: bytes of one capsule::bestiary::RevealRule.
REVEAL_RULE_BYTES = 4
## D-51: bytes of one capsule::bestiary::RevealTest.
REVEAL_TEST_BYTES = 8
## Values per line in the emitted byte arrays.
BYTES_PER_LINE = 16
## D-51: in habitat_from_tables()'s found records [methods, conditions, shares], the best shares by method.
FOUND_SHARES = 2
## Exit status: done.
EXIT_OK = 0
## Exit status: the manifest is not valid.
EXIT_ERROR = 1
## Exit status: a command line that is not understood.
EXIT_USAGE = 2
## This compiler's name in usage records.
USAGE_SOURCE = "bestiary"
## Options with a value.
VALUE_OPTIONS = ("--ids", "--world", "--battle", "--dex", "--code-page", "--depfile", "--usage")
## Command-line words of an option with a value.
OPTION_WORDS = 2
## D-52: words of one bestiary_ids.h constant line ("inline constexpr TYPE NAME = VALUE;", script_names()).
ID_LINE_WORDS = 6
## D-52: where the name and the value are among its words.
ID_NAME_WORD, ID_VALUE_WORD = 3, 5
## D-52: the words a constant line starts with.
ID_LINE_START = ["inline", "constexpr"]

## A parsed JSON value.
Json = Any
## In-memory manifests replacing files (resolved Path -> parsed JSON), as editors pass them.
Sources = Mapping[Path, Json]

## The worlds tree's levels a dex may be scoped to (capsule::bestiary::Level order).
SCOPE_LEVELS = ("world", "region", "subregion")
## A scoped dex's "entries" word: every entry whose habitat lists an area under its level.
SCOPE_ENTRIES = "habitat"
## A level index that names none (capsule::bestiary::kNoLevel).
NO_LEVEL = 0xFF
## Allowed keys per object.
KEYS = {
   "file": {"schema", "id", "entries", "dexes", "parameters", "areas", "functions", "values"},
   "entry": {"key", "species"},
   "dex": {"name", "entries", "scope"},
   "area": {"name", "maps"},
   "function": {"name", "kind"},
   "held_items": {"name", "kind"},
   "habitat": {"name", "kind", "tiers"},
   "tier": {"name", "min"},
   "reveal": {"name", "kind", "rules"},
   "reveal_rule": {"params", "when"},
   "at_least": {"param", "at_least"},
   "research_level": {"research_level", "research"},
   "research": {"name", "kind", "tasks", "levels"},
   "task": {"name", "event", "move", "counter", "steps", "points", "entries"},
   "override": {"add", "remove", "hidden"},
   "number": {"name", "kind", "storage", "default", "bits", "min", "max"},
   "text": {"name", "kind", "storage", "default", "max"},
   "choice": {"name", "kind", "storage", "default", "choices"},
   "flags": {"name", "kind", "storage", "default", "flags"},
   "species": {"name", "kind", "storage", "default"},
   "area_param": {"name", "kind", "storage", "default"},
   "list": {"name", "kind", "storage", "default", "of", "length", "bits", "min", "max", "choices", "flags"},
}


class ManifestError(Exception):
   """!A bestiary rule was broken; the message names the file and the entry, parameter or area."""
   pass


def check_keys(obj: Json, kind: str, where: str) -> None:
   """!Checks an object's keys.
   @param obj    the value
   @param kind   KEYS entry
   @param where  location
   @return None
   @throws ManifestError when it is no object or has an unknown key
   """
   if not isinstance(obj, dict):
      raise ManifestError(f"{where}: expected an object")
   unknown = sorted(set(obj) - KEYS[kind])
   if unknown:
      raise ManifestError(f"{where}: unknown key(s) {', '.join(unknown)} (allowed: {', '.join(sorted(KEYS[kind]))})")


def name_of(obj: Mapping[str, Any], key: str, where: str, seen: set[str]) -> str:
   """!A unique, non-empty name.
   @param obj    the object
   @param key    its name key
   @param where  location
   @param seen   names so far (the name is added)
   @return the name
   """
   n = obj.get(key)
   if not isinstance(n, str) or not n.strip():
      raise ManifestError(f"{where}: needs a {key}")
   if n in seen:
      raise ManifestError(f"{where}: {key} {n!r} given twice")
   seen.add(n)
   return n


def integer(v: Json, lo: int, hi: int, where: str) -> int:
   """!An integer in a range.
   @param v      the value
   @param lo     lowest
   @param hi     highest
   @param where  location
   @return it
   """
   if not isinstance(v, int) or isinstance(v, bool) or not lo <= v <= hi:
      raise ManifestError(f"{where}: expected an integer {lo} to {hi}, got {v!r}")
   return v


def save_key(name: str) -> int:
   """!A parameter's save key: FNV-1a 32 of "bestiary:NAME" (capsule::bestiary::Param::key).
   @param name  the parameter's name
   @return the key
   """
   h = FNV_BASIS
   for b in (KEY_PREFIX + name).encode("utf-8"):
      h = ((h ^ b) * FNV_PRIME) & U32_MASK
   return h


def width_of(lo: int, hi: int) -> int:
   """!The bytes a column of values in [lo, hi] needs.
   @param lo  lowest value
   @param hi  highest value
   @return 1, 2 or 4
   """
   for w in WIDTHS:
      bits = w * BYTE_BITS
      if (lo >= 0 and hi < 1 << bits) or (lo >= -(1 << (bits - 1)) and hi < 1 << (bits - 1)):
         return w
   return WIDTHS[-1]


# -- loading ------------------------------------------------------------------------------------------------------

def load(path: str | Path, sources: Sources | None = None) -> dict[str, Any]:
   """!Reads a bestiary manifest and checks its outline (schema, keys, the entries' keys); compile_bestiary() checks
   the rest.
   @param path     the capsule.bestiary/1 file
   @param sources  in-memory manifests replacing files (editors), or None
   @return the stripped manifest, without its connector blocks (the bestiary's and its areas' "ext": D-10 §4,
           tools/connectors.py checks them)
   @throws ManifestError when it is not one
   """
   path = Path(path).resolve()
   try:
      data = ec.load_json(path, path.name, sources)
   except ec.ManifestError as e:
      raise ManifestError(str(e)) from None
   data = connectors.without_ext(data, "bestiary")
   check_keys(data, "file", path.name)
   if data.get("schema") != SCHEMA:
      raise ManifestError(f"{path.name}: schema must be {SCHEMA!r}")
   return data


def compile_entries(raw: Json, where: str) -> list[dict[str, Any]]:
   """!The entries.
   @param raw    the "entries" value
   @param where  the file's name
   @return [{"key", "species" (name or None)}] in number order
   """
   if not isinstance(raw, list) or not 1 <= len(raw) <= MAX_ENTRIES:
      raise ManifestError(f"{where}: entries lists 1 to {MAX_ENTRIES} entries")
   out, keys = [], set()
   for i, e in enumerate(raw):
      w = f"{where}: entries[{i}]"
      check_keys(e, "entry", w)
      key = name_of(e, "key", w, keys)
      sp = e.get("species")
      if sp is not None and (not isinstance(sp, str) or not sp.strip()):
         raise ManifestError(f"{w} ({key}): species names a species of the battle manifest")
      out.append({"key": key, "species": sp})
   return out


def compile_areas(raw: Json, where: str, world_maps: Sequence[str] | None) -> list[dict[str, Any]]:
   """!The areas.
   @param raw         the "areas" value, or None
   @param where       the file's name
   @param world_maps  the world's map names, or None (no world: the maps are not checked)
   @return [{"name", "maps"}]
   """
   raw = [] if raw is None else raw
   if not isinstance(raw, list) or len(raw) > MAX_AREAS:
      raise ManifestError(f"{where}: areas lists up to {MAX_AREAS} areas")
   out, names = [], set()
   for i, a in enumerate(raw):
      w = f"{where}: areas[{i}]"
      check_keys(a, "area", w)
      n = name_of(a, "name", w, names)
      maps = a.get("maps", [])
      if not isinstance(maps, list) or not all(isinstance(m, str) for m in maps) or len(set(maps)) != len(maps):
         raise ManifestError(f"{w} ({n}): maps lists the world's map names, each once")
      if world_maps is not None:
         for m in maps:
            if m not in world_maps:
               raise ManifestError(f"{w} ({n}): unknown map {m!r} (the world's: {', '.join(world_maps)})")
      out.append({"name": n, "maps": list(maps)})
   return out


def compile_dexes(raw: Json, entries: Sequence[Mapping[str, Any]], where: str) -> list[dict[str, Any]]:
   """!The dexes.
   @param raw      the "dexes" value, or None
   @param entries  compile_entries() result
   @param where    the file's name
   @return [{"name", "entries": entry numbers in dex order, or None (every entry in order)}]
   """
   raw = [{"name": DEFAULT_DEX, "entries": ALL_ENTRIES}] if raw is None else raw
   if not isinstance(raw, list) or not 1 <= len(raw) <= MAX_DEXES:
      raise ManifestError(f"{where}: dexes lists 1 to {MAX_DEXES} dexes")
   number = {e["key"]: k + 1 for k, e in enumerate(entries)}
   out, names = [], set()
   for i, d in enumerate(raw):
      w = f"{where}: dexes[{i}]"
      check_keys(d, "dex", w)
      n = name_of(d, "name", w, names)
      scope = d.get("scope")
      if scope is not None and (not isinstance(scope, dict) or len(scope) != 1 or
                                next(iter(scope)) not in SCOPE_LEVELS or
                                not isinstance(next(iter(scope.values())), str)):
         raise ManifestError(f"{w} ({n}): scope is {{\"world\" | \"region\" | \"subregion\": a level's name}}")
      scope = None if scope is None else next(iter(scope.items()))
      listed = d.get("entries", ALL_ENTRIES)
      if listed == ALL_ENTRIES:
         out.append({"name": n, "entries": None, "scope": scope})
         continue
      if listed == SCOPE_ENTRIES:
         if scope is None:
            raise ManifestError(f"{w} ({n}): entries \"{SCOPE_ENTRIES}\" needs a scope")
         out.append({"name": n, "entries": SCOPE_ENTRIES, "scope": scope})   # filled from the habitat
         continue
      if not isinstance(listed, list) or not listed:
         raise ManifestError(f"{w} ({n}): entries is \"all\" or a list of entry keys")
      nums, seen = [], set()
      for k in listed:
         if k not in number:
            raise ManifestError(f"{w} ({n}): unknown entry {k!r}")
         if k in seen:
            raise ManifestError(f"{w} ({n}): entry {k!r} listed twice")
         seen.add(k)
         nums.append(number[k])
      out.append({"name": n, "entries": nums, "scope": scope})
   return out


def compile_functions(raw: Json, where: str) -> list[dict[str, Any]]:
   """!The functions (their outline; a reveal function's rules are resolved by compile_reveal()).
   @param raw    the "functions" value, or None
   @param where  the file's name
   @return [{"name", "kind"}, with a habitat's "tiers" (compile_tiers()), a reveal's raw "rules" and a research's raw
           "tasks" and "levels"]
   """
   raw = [] if raw is None else raw
   if not isinstance(raw, list):
      raise ManifestError(f"{where}: functions is a list")
   out, names = [], set()
   for i, f in enumerate(raw):
      w = f"{where}: functions[{i}]"
      if not isinstance(f, dict):
         raise ManifestError(f"{w}: expected an object")
      n = name_of(f, "name", w, names)
      kind = f.get("kind")
      if kind not in FUNCTION_KINDS:
         raise ManifestError(f"{w} ({n}): kind must be one of {', '.join(FUNCTION_KINDS)}")
      check_keys(f, kind if kind in KEYS else "function", w)   # each kind's own keys
      if any(o["kind"] == kind for o in out):
         raise ManifestError(f"{w} ({n}): a bestiary has at most one {kind} function")
      fn: dict[str, Any] = {"name": n, "kind": kind}
      if kind == HABITAT_KIND:   # D-51: its spawn-rarity tiers (none: no tiers)
         fn["tiers"] = compile_tiers(f.get("tiers"), f"{w} ({n}) tiers")
      if kind == REVEAL_KIND:    # D-51: resolved once the parameters are known
         fn["rules"] = f.get("rules")
      if kind == RESEARCH_KIND:  # D-52: resolved once the parameters, entries and moves are known
         fn["tasks"] = f.get("tasks")
         fn["levels"] = f.get("levels")
      out.append(fn)
   return out


def compile_tiers(raw: Json, where: str) -> list[dict[str, Any]]:
   """!D-51: a habitat function's spawn-rarity tiers, most common first.
   @param raw    the "tiers" value, or None
   @param where  location
   @return [{"name", "min": Fraction (the least share of a table the tier needs), "text": the manifest's min}]
   """
   if raw is None:
      return []
   if not isinstance(raw, list) or not 1 <= len(raw) <= MAX_TIERS:
      raise ManifestError(f"{where}: lists 1 to {MAX_TIERS} tiers, most common first")
   out: list[dict[str, Any]] = []
   names: set[str] = set()
   for i, t in enumerate(raw):
      w = f"{where}[{i}]"
      check_keys(t, "tier", w)
      n = name_of(t, "name", w, names)
      if "min" not in t:
         raise ManifestError(f"{w} ({n}): needs a min (the least share of a table, e.g. \"20%\", \"1/5\", 0.2 or 0)")
      try:
         least = ec.fraction(t["min"], f"{w} ({n}) min")
      except ec.ManifestError as e:
         raise ManifestError(str(e)) from None
      if least > 1:
         raise ManifestError(f"{w} ({n}): min {t['min']!r} is above the whole table (1, \"100%\")")
      if out and least >= out[-1]["min"]:
         raise ManifestError(f"{w} ({n}): min must be below the tier before's ({out[-1]['name']}); tiers go from "
                             "the most common to the rarest")
      out.append({"name": n, "min": least, "text": t["min"]})
   return out


def tier_of(share: Fraction, tiers: Sequence[Mapping[str, Any]]) -> int:
   """!D-51: the tier a share of a table falls in: the first (most common) whose min it reaches; a share below every
   min takes the last (rarest) tier.
   @param share  the species' share of a table
   @param tiers  compile_tiers() result (not empty)
   @return the tier's index
   """
   for k, t in enumerate(tiers):
      if share >= t["min"]:
         return k
   return len(tiers) - 1


def compile_reveal(fn: Mapping[str, Any], functions: Sequence[Mapping[str, Any]],
                   params: Sequence[Mapping[str, Any]], where: str) -> list[dict[str, Any]]:
   """!D-51: a reveal function's rules: which parameters and functions (the subjects) an entry shows, and when.
   @param fn         compile_functions() entry of the reveal function
   @param functions  compile_functions() result
   @param params     compile_parameters() result
   @param where      the file's name
   @return [{"params": subject names, "subjects": their ids (a parameter's index, or FUNCTION_SUBJECT + a function's
           index), "when": [(REVEAL_WHENS index, save parameter index or 0, least value or 0)] (all must hold)}]
   """
   w0 = f"{where}: function {fn['name']!r} rules"
   raw = fn["rules"]
   if not isinstance(raw, list):
      raise ManifestError(f"{w0}: a list of {{\"params\": [names], \"when\": ...}}")
   by_param = {p["name"]: k for k, p in enumerate(params)}
   by_fn = {f["name"]: k for k, f in enumerate(functions) if f["kind"] != REVEAL_KIND}
   out: list[dict[str, Any]] = []
   for i, r in enumerate(raw):
      w = f"{w0}[{i}]"
      check_keys(r, "reveal_rule", w)
      names = r.get("params")
      if not isinstance(names, list) or not names or not all(isinstance(n, str) for n in names) or \
            len(set(names)) != len(names):
         raise ManifestError(f"{w}: params lists the parameters and functions it shows, each once")
      subjects = []
      for n in names:
         if n in by_param:
            subjects.append(by_param[n])
         elif n in by_fn:
            subjects.append(FUNCTION_SUBJECT + by_fn[n])
         else:
            known = ", ".join(list(by_param) + list(by_fn)) or "the manifest declares none"
            raise ManifestError(f"{w}: unknown parameter or function {n!r} ({known})")
      when = r.get("when")
      if when is None:
         raise ManifestError(f"{w}: needs a when: \"seen\", \"caught\", {{\"param\": counter, \"at_least\": N}} "
                             "or a list of them (all must hold)")
      conds = when if isinstance(when, list) else [when]
      if not 1 <= len(conds) <= MAX_REVEAL_CONDITIONS:
         raise ManifestError(f"{w}: when lists 1 to {MAX_REVEAL_CONDITIONS} conditions")
      tests = []
      for j, c in enumerate(conds):
         cw = f"{w} when[{j}]"
         if c in REVEAL_WORDS:
            tests.append((REVEAL_WHENS.index(c), 0, 0))
            continue
         if not isinstance(c, dict):
            raise ManifestError(f"{cw}: \"seen\", \"caught\", {{\"param\": counter, \"at_least\": N}} or "
                                f"{{\"research_level\": N}}, got {c!r}")
         if RESEARCH_LEVEL in c:   # D-52: the entry's research level
            tests.append(reveal_research_test(c, functions, cw))
            continue
         check_keys(c, "at_least", cw)
         pn = c.get("param")
         if pn not in by_param or params[by_param[pn]]["storage"] != "save" or \
               params[by_param[pn]]["kind"] != "number":
            counters = ", ".join(p["name"] for p in params if p["storage"] == "save" and p["kind"] == "number")
            raise ManifestError(f"{cw}: param names a save number parameter (a counter: "
                                f"{counters or 'the manifest declares none'}), got {pn!r}")
         least = integer(c.get("at_least"), INT32_MIN, INT32_MAX, f"{cw} at_least")
         tests.append((REVEAL_WHENS.index("at_least"), by_param[pn], least))
      out.append({"params": list(names), "subjects": subjects, "when": tests})
   if sum(len(r["subjects"]) for r in out) > MAX_REVEAL_RECORDS or \
         sum(len(r["subjects"]) * len(r["when"]) for r in out) > MAX_REVEAL_RECORDS:
      raise ManifestError(f"{w0}: too many rules (at most {MAX_REVEAL_RECORDS} rule records and conditions)")
   return out


def reveal_research_test(c: Mapping[str, Any], functions: Sequence[Mapping[str, Any]], where: str) -> \
      tuple[int, int, int]:
   """!D-52: a reveal condition asking the entry's research level: {"research_level": N, "research": the research
   function's name (optional: there is at most one)}.
   @param c          the condition
   @param functions  compile_functions() result
   @param where      location
   @return (REVEAL_WHENS index, 0, the least level)
   """
   check_keys(c, RESEARCH_LEVEL, where)
   research = next((f["name"] for f in functions if f["kind"] == RESEARCH_KIND), None)
   if research is None:
      raise ManifestError(f"{where}: research_level asks the research function's level, but the manifest declares "
                          "no research function")
   named = c.get("research", research)
   if named != research:
      raise ManifestError(f"{where}: research names the research function ({research!r}), got {named!r}")
   least = integer(c.get(RESEARCH_LEVEL), 0, MAX_LEVELS, f"{where} research_level")
   return (REVEAL_WHENS.index(RESEARCH_LEVEL), 0, least)


def reveal_shown(rules: Sequence[Mapping[str, Any]], subject: int, seen: bool, caught: bool,
                 counters: Mapping[int, int] | None = None, research_level: int = 0) -> bool:
   """!D-51: whether an entry shows a subject (capsule::bestiary::shown(), for editors' previews): a subject no rule
   names is always shown; else shown when every condition of one of the rules naming it holds.
   @param rules           compile_reveal() result
   @param subject         a parameter's index, or FUNCTION_SUBJECT + a function's index
   @param seen            the entry was seen (or caught)
   @param caught          the entry was caught
   @param counters        the entry's save parameter values by parameter index (absent: 0)
   @param research_level  D-52: the entry's research level (research_level())
   @return True when it is shown
   """
   named = False
   for r in rules:
      if subject not in r["subjects"]:
         continue
      named = True
      if all(reveal_holds(t, seen, caught, counters or {}, research_level) for t in r["when"]):
         return True
   return not named


def reveal_holds(test: tuple[int, int, int], seen: bool, caught: bool, counters: Mapping[int, int],
                 research_level: int = 0) -> bool:
   """!D-51: whether one reveal condition holds.
   @param test            (REVEAL_WHENS index, save parameter, least value)
   @param seen            the entry was seen (or caught)
   @param caught          the entry was caught
   @param counters        the entry's save parameter values by parameter index
   @param research_level  D-52: the entry's research level
   @return True when it does
   """
   kind, param, least = test
   if REVEAL_WHENS[kind] == "seen":
      return seen or caught
   if REVEAL_WHENS[kind] == "caught":
      return caught
   if REVEAL_WHENS[kind] == RESEARCH_LEVEL:
      return research_level >= least
   return counters.get(param, 0) >= least


# -- research -----------------------------------------------------------------------------------------------------

def compile_research(fn: Mapping[str, Any], params: Sequence[Mapping[str, Any]],
                     entries: Sequence[Mapping[str, Any]], moves: Sequence[str] | None, where: str) -> dict[str, Any]:
   """!D-52: a research function's tasks and levels. Each task names an event, a save number parameter of the entry
   (its counter: the event adds one to it, kept within its range), the steps (the counter's least values, rising)
   and the points each step gives once reached; optionally the move a move_used task counts and the entries it is
   one of (default: every entry). Two tasks of one entry never share a counter (one event would raise it twice).
   The levels are the points each research level needs, rising.
   @param fn       compile_functions() entry of the research function
   @param params   compile_parameters() result
   @param entries  compile_entries() result
   @param moves    the battle manifest's move names (index order), or None (no battle manifest)
   @param where    the file's name
   @return {"name", "tasks": [{"name", "event" (TASK_EVENTS index), "move" (index or None: any), "move_name",
           "counter" (parameter index), "counter_name", "steps": [(least, points)], "entries": entry indices (0 =
           entry 1) or None (every entry), "entry_keys"}], "levels": [points]}
   """
   w0 = f"{where}: function {fn['name']!r}"
   raw = [] if fn["tasks"] is None else fn["tasks"]
   if not isinstance(raw, list) or len(raw) > MAX_TASKS:
      raise ManifestError(f"{w0}: tasks lists up to {MAX_TASKS} tasks, each {{\"name\", \"event\", \"counter\", "
                          "\"steps\", \"points\"}")
   by_param = {p["name"]: k for k, p in enumerate(params)}
   by_entry = {e["key"]: k for k, e in enumerate(entries)}
   counters = [p["name"] for p in params if p["storage"] == "save" and p["kind"] == "number" and not p["list"]]
   tasks: list[dict[str, Any]] = []
   names: set[str] = set()
   for i, raw_task in enumerate(raw):
      w = f"{w0} tasks[{i}]"
      check_keys(raw_task, "task", w)
      n = name_of(raw_task, "name", w, names)
      w = f"{w0} task {n!r}"
      event = raw_task.get("event")
      if event not in TASK_EVENTS:
         raise ManifestError(f"{w}: event is one of {', '.join(TASK_EVENTS)}, got {event!r}")
      cn = raw_task.get("counter")
      if cn not in counters:
         raise ManifestError(f"{w}: counter names a save number parameter of the entry ("
                             f"{', '.join(counters) or 'the manifest declares none'}), got {cn!r}")
      counter = params[by_param[cn]]
      move = None
      mn = raw_task.get("move")
      if mn is not None:
         if event != MOVE_EVENT:
            raise ManifestError(f"{w}: move filters a {MOVE_EVENT} task only")
         if moves is None:
            raise ManifestError(f"{w}: move names a move of the battle manifest, but the project names none "
                                "(\"battle\")")
         if mn not in moves:
            raise ManifestError(f"{w}: unknown move {mn!r} (not in the battle manifest)")
         move = moves.index(mn)
      steps = raw_task.get("steps")
      if not isinstance(steps, list) or not 1 <= len(steps) <= MAX_STEPS:
         raise ManifestError(f"{w}: steps lists 1 to {MAX_STEPS} counter values, rising")
      least = [integer(s, 1, counter["max"], f"{w} steps[{k}] (counter {cn!r} reaches {counter['max']})")
               for k, s in enumerate(steps)]
      if any(b <= a for a, b in zip(least, least[1:])):
         raise ManifestError(f"{w}: steps must rise (each above the one before)")
      pts = raw_task.get("points")
      if isinstance(pts, list):
         if len(pts) != len(least):
            raise ManifestError(f"{w}: points is a number or one number per step ({len(least)})")
         points = [integer(x, 0, MAX_STEP_POINTS, f"{w} points[{k}]") for k, x in enumerate(pts)]
      else:
         points = [integer(pts, 0, MAX_STEP_POINTS, f"{w} points")] * len(least)
      keys = raw_task.get("entries")
      chosen = None
      if keys is not None:
         if not isinstance(keys, list) or not keys or len(set(map(str, keys))) != len(keys):
            raise ManifestError(f"{w}: entries lists entry keys, each once (leave it out for every entry)")
         for k in keys:
            if k not in by_entry:
               raise ManifestError(f"{w}: unknown entry {k!r}")
         chosen = sorted(by_entry[k] for k in keys)
      tasks.append({"name": n, "event": TASK_EVENTS.index(event), "move": move, "move_name": mn,
                    "counter": by_param[cn], "counter_name": cn, "steps": list(zip(least, points)),
                    "entries": chosen, "entry_keys": [entries[k]["key"] for k in chosen] if chosen else None})
   # one counter per task of an entry: one event raises it once
   for a, x in enumerate(tasks):
      for y in tasks[a + 1:]:
         if x["counter"] != y["counter"]:
            continue
         both = set(range(len(entries))) if x["entries"] is None else set(x["entries"])
         both &= set(range(len(entries))) if y["entries"] is None else set(y["entries"])
         if both:
            raise ManifestError(f"{w0}: tasks {x['name']!r} and {y['name']!r} share the counter "
                                f"{x['counter_name']!r} on entry {entries[min(both)]['key']!r}; give each task its "
                                "own counter")
   if sum(len(x["steps"]) for x in tasks) > MAX_RESEARCH_RECORDS or \
         sum(len(x["entries"] or ()) for x in tasks) > MAX_RESEARCH_RECORDS:
      raise ManifestError(f"{w0}: too many steps or task entries (at most {MAX_RESEARCH_RECORDS} of each)")
   raw_levels = [] if fn["levels"] is None else fn["levels"]
   if not isinstance(raw_levels, list) or len(raw_levels) > MAX_LEVELS:
      raise ManifestError(f"{w0}: levels lists the points of each research level (up to {MAX_LEVELS}), rising")
   levels = [integer(x, 1, MAX_LEVEL_POINTS, f"{w0} levels[{k}]") for k, x in enumerate(raw_levels)]
   if any(b <= a for a, b in zip(levels, levels[1:])):
      raise ManifestError(f"{w0}: levels must rise (each needs more points than the one before)")
   return {"name": fn["name"], "tasks": tasks, "levels": levels}


def task_steps(research: Mapping[str, Any], task: int, entry: int, counters: Mapping[int, int]) -> int:
   """!D-52: the steps of a task an entry has reached (capsule::bestiary::task_steps(), for editors' previews).
   @param research  compile_research() result
   @param task      the task's index
   @param entry     the entry's index (0 = entry 1)
   @param counters  the entry's save parameter values by parameter index (absent: 0)
   @return 0 to the task's step count (0: not one of the entry's tasks)
   """
   x = research["tasks"][task]
   if x["entries"] is not None and entry not in x["entries"]:
      return 0
   value = counters.get(x["counter"], 0)
   reached = 0
   while reached < len(x["steps"]) and value >= x["steps"][reached][0]:
      reached += 1
   return reached


def research_points(research: Mapping[str, Any], entry: int, counters: Mapping[int, int]) -> int:
   """!D-52: an entry's research points (capsule::bestiary::research_points()).
   @param research  compile_research() result
   @param entry     the entry's index (0 = entry 1)
   @param counters  the entry's save parameter values by parameter index (absent: 0)
   @return the points of every step its tasks reached
   """
   return sum(sum(points for _least, points in x["steps"][:task_steps(research, k, entry, counters)])
              for k, x in enumerate(research["tasks"]))


def research_level(research: Mapping[str, Any], points: int) -> int:
   """!D-52: the research level some points reach (capsule::bestiary::research_level()).
   @param research  compile_research() result
   @param points    research_points()
   @return 0 to the level count
   """
   return sum(1 for need in research["levels"] if points >= need)


def battle_move_names(battle_path: Path | None, deps: list[Path] | None, sources: Sources | None) -> list[str] | None:
   """!D-52: the battle manifest's move names (their indices: battle_ids.h MOVE_...).
   @param battle_path  the battle manifest (resolved), or None
   @param deps         read files list, or None
   @param sources      in-memory manifests, or None
   @return the names in index order, or None (no battle manifest)
   """
   if battle_path is None:
      return None
   from battlec.common import ManifestError as BattleManifestError
   from battlec.manifest import read_battle
   try:
      merged, _structure = read_battle(battle_path, sources, deps)
   except BattleManifestError as e:
      raise ManifestError(f"battle {battle_path.name}: {e}") from None
   return [str(m.get("name")) for m in merged.get("moves", []) if isinstance(m, dict)]


# -- parameters ---------------------------------------------------------------------------------------------------

def named_list(raw: Json, key: str, most: int, where: str) -> list[str]:
   """!A list of unique names (choices, flags).
   @param raw    the value
   @param key    its key (for messages)
   @param most   most names
   @param where  location
   @return the names
   """
   if not isinstance(raw, list) or not 1 <= len(raw) <= most or \
         not all(isinstance(n, str) and n.strip() for n in raw) or len(set(raw)) != len(raw):
      raise ManifestError(f"{where}: {key} lists 1 to {most} unique names")
   return list(raw)


def compile_item_kind(p: Mapping[str, Any], kind: str, where: str) -> dict[str, Any]:
   """!The value rules of one kind (a scalar parameter, or a list's items).
   @param p      the parameter's object
   @param kind   its (items') kind
   @param where  location
   @return {"kind", "bytes", "signed", "min", "max", and "choices" / "flags"}
   """
   if kind == "number":
      bits = p.get("bits")
      if bits is not None:
         bits = integer(bits, 1, MAX_NUMBER_BITS, f"{where} bits")
      lo = p.get("min", 0)
      lo = integer(lo, INT32_MIN, INT32_MAX, f"{where} min")
      if bits is None:
         bits = DEFAULT_NUMBER_BITS if "max" not in p else MAX_NUMBER_BITS
      signed = lo < 0
      top = (1 << (bits - 1)) - 1 if signed else (1 << bits) - 1
      bottom = -(1 << (bits - 1)) if signed else 0
      hi = p.get("max", min(top, INT32_MAX))
      hi = integer(hi, lo, INT32_MAX, f"{where} max")
      if lo < bottom or hi > top:
         raise ManifestError(f"{where}: [{lo}, {hi}] does not fit {bits} {'signed ' if signed else ''}bits")
      return {"kind": kind, "bytes": width_of(lo, hi), "signed": signed, "min": lo, "max": hi}
   if kind == "choice":
      choices = named_list(p.get("choices"), "choices", MAX_CHOICES, where)
      return {"kind": kind, "bytes": 1 if len(choices) <= BYTE_VALUES else U16_BYTES, "signed": False, "min": 0,
              "max": len(choices) - 1, "choices": choices}
   if kind == "flags":
      flags = named_list(p.get("flags"), "flags", MAX_FLAGS, where)
      top = (1 << len(flags)) - 1
      return {"kind": kind, "bytes": width_of(0, top), "signed": False, "min": 0, "max": min(top, INT32_MAX),
              "flags": flags}
   # species and area: a 16-bit index, 0xFFFF none
   return {"kind": kind, "bytes": INDEX_BYTES, "signed": False, "min": 0, "max": NO_VALUE}


def compile_parameters(raw: Json, where: str) -> list[dict[str, Any]]:
   """!The parameters (their rules; their values come with compile_values()).
   @param raw    the "parameters" value, or None
   @param where  the file's name
   @return [{"name", "kind", "storage", "list" (bool), "max_items", "text_max", rules..., "raw_default"}]
   """
   raw = [] if raw is None else raw
   if not isinstance(raw, list) or len(raw) > MAX_PARAMS:
      raise ManifestError(f"{where}: parameters lists up to {MAX_PARAMS} parameters")
   out, names, keys = [], set(), {}
   for i, p in enumerate(raw):
      w = f"{where}: parameters[{i}]"
      if not isinstance(p, dict):
         raise ManifestError(f"{w}: expected an object")
      kind = p.get("kind")
      if kind not in KINDS and kind != LIST_KIND:
         raise ManifestError(f"{w}: kind must be one of {', '.join(KINDS + (LIST_KIND,))}")
      check_keys(p, "area_param" if kind == "area" else kind, w)
      n = name_of(p, "name", w, names)
      w = f"{where}: parameter {n!r}"
      storage = p.get("storage", STORAGES[0])
      if storage not in STORAGES:
         raise ManifestError(f"{w}: storage must be one of {', '.join(STORAGES)}")
      param: dict[str, Any] = {"name": n, "storage": storage, "list": kind == LIST_KIND,
                               "raw_default": p.get("default"), "key": save_key(n)}
      if kind == LIST_KIND:
         of = p.get("of")
         if of not in KINDS or of == "text":
            raise ManifestError(f"{w}: of names the items' kind: one of {', '.join(k for k in KINDS if k != 'text')}")
         if storage != STORAGES[0]:
            raise ManifestError(f"{w}: a list is ROM data (storage \"rom\")")
         param.update(compile_item_kind(p, of, w))
         param["max_items"] = integer(p.get("length", MAX_LIST), 1, MAX_LIST, f"{w} length")
      elif kind == "text":
         if storage != STORAGES[0]:
            raise ManifestError(f"{w}: a text is ROM data (storage \"rom\")")
         param.update({"kind": kind, "bytes": U16_BYTES, "signed": False, "min": 0, "max": 0})
         param["text_max"] = integer(p.get("max", MAX_TEXT), 1, MAX_TEXT, f"{w} max")
      else:
         if storage == "save" and kind not in SAVE_KINDS:
            raise ManifestError(f"{w}: a save parameter is one of {', '.join(SAVE_KINDS)}")
         param.update(compile_item_kind(p, kind, w))
         if storage == "save" and kind == "flags" and len(param["flags"]) > MAX_SAVE_FLAGS:
            raise ManifestError(f"{w}: a save parameter holds up to {MAX_SAVE_FLAGS} flags (a write keeps the value "
                                "within the int32 range)")
      if storage == "save":
         other = keys.setdefault(param["key"], n)
         if other != n:
            raise ManifestError(f"{w}: its save key equals parameter {other!r}'s; rename one")
      out.append(param)
   return out


class Resolver:
   """!Turns manifest values into numbers: species and areas by name, texts into codes."""

   def __init__(self, species: ec.Species | None, areas: Sequence[Mapping[str, Any]],
                codepage: text_encoder.CodePage) -> None:
      """!Keeps what values name.
      @param species   the battle manifest's species, or None (no battle manifest)
      @param areas     compile_areas() result
      @param codepage  the game's code page
      """
      ## The battle manifest's species, or None.
      self.species = species
      ## Area name -> index.
      self.areas = {a["name"]: k for k, a in enumerate(areas)}
      ## The code page texts are encoded with.
      self.codepage = codepage

   def species_index(self, name: Json, where: str) -> int:
      """!A species' index.
      @param name   its name
      @param where  location
      @return the index
      """
      if self.species is None:
         raise ManifestError(f"{where}: names a species, but the project names no battle manifest (\"battle\")")
      try:
         return self.species.index(name, where)
      except ec.ManifestError as e:
         raise ManifestError(str(e)) from None

   def area_index(self, name: Json, where: str) -> int:
      """!An area's index.
      @param name   its name
      @param where  location
      @return the index
      """
      if name not in self.areas:
         known = ", ".join(self.areas) if self.areas else "the manifest declares none"
         raise ManifestError(f"{where}: unknown area {name!r} ({known})")
      return self.areas[name]

   def scalar(self, p: Mapping[str, Any], v: Json, where: str) -> int:
      """!One value of a scalar kind.
      @param p      compile_parameters() entry
      @param v      the value
      @param where  location
      @return its number
      """
      kind = p["kind"]
      if kind == "number":
         return integer(v, p["min"], p["max"], where)
      if kind == "choice":
         if v not in p["choices"]:
            raise ManifestError(f"{where}: unknown choice {v!r} ({', '.join(p['choices'])})")
         return p["choices"].index(v)
      if kind == "flags":
         if not isinstance(v, list) or len(set(map(str, v))) != len(v):
            raise ManifestError(f"{where}: a list of flag names, each once")
         mask = 0
         for f in v:
            if f not in p["flags"]:
               raise ManifestError(f"{where}: unknown flag {f!r} ({', '.join(p['flags'])})")
            mask |= 1 << p["flags"].index(f)
         return mask
      if kind == "species":
         return self.species_index(v, where)
      return self.area_index(v, where)

   def default(self, p: Mapping[str, Any], where: str) -> Any:
      """!A parameter's default (the value of an entry that gives none).
      @param p      compile_parameters() entry
      @param where  location
      @return a number, a code list (text) or a list of numbers (list)
      """
      raw = p["raw_default"]
      if p["list"]:
         return [] if raw is None else self.value(p, raw, f"{where} default")
      if p["kind"] == "text":
         return self.text(p, "" if raw is None else raw, f"{where} default")
      if raw is None:
         if p["kind"] in ("species", "area"):
            return NO_VALUE
         if p["kind"] == "number":
            return p["min"] if p["min"] > 0 else min(0, p["max"]) if p["max"] < 0 else 0
         return 0
      return self.scalar(p, raw, f"{where} default")

   def text(self, p: Mapping[str, Any], v: Json, where: str) -> list[int]:
      """!A text value's codes.
      @param p      compile_parameters() entry
      @param v      the text
      @param where  location
      @return its codes, ending with the end code
      """
      if not isinstance(v, str):
         raise ManifestError(f"{where}: expected a text")
      try:
         codes = text_encoder.encode(v, where, codepage=self.codepage, markup=False)
      except text_encoder.TextError as e:
         raise ManifestError(str(e)) from None
      if len(codes) - 1 > p["text_max"]:
         raise ManifestError(f"{where}: {len(codes) - 1} characters; at most {p['text_max']}")
      return codes

   def value(self, p: Mapping[str, Any], v: Json, where: str) -> Any:
      """!One value of a parameter.
      @param p      compile_parameters() entry
      @param v      the value
      @param where  location
      @return a number, a code list (text) or a list of numbers (list)
      """
      if p["list"]:
         if not isinstance(v, list) or len(v) > p["max_items"]:
            raise ManifestError(f"{where}: a list of up to {p['max_items']} values")
         return [self.scalar(p, x, f"{where}[{k}]") for k, x in enumerate(v)]
      if p["kind"] == "text":
         return self.text(p, v, where)
      return self.scalar(p, v, where)


def compile_override(raw: Json, areas: Resolver, where: str) -> dict[str, Any]:
   """!A habitat override.
   @param raw    the entry's value for the habitat function
   @param areas  the resolver (area names)
   @param where  location
   @return {"add": [area indices], "remove": [area indices], "hidden": bool}
   """
   check_keys(raw, "override", where)
   out: dict[str, Any] = {}
   for key in ("add", "remove"):
      names = raw.get(key, [])
      if not isinstance(names, list):
         raise ManifestError(f"{where} {key}: a list of area names")
      out[key] = [areas.area_index(n, f"{where} {key}") for n in names]
   both = set(out["add"]) & set(out["remove"])
   if both:
      raise ManifestError(f"{where}: an area is both added and removed")
   hidden = raw.get("hidden", False)
   if not isinstance(hidden, bool):
      raise ManifestError(f"{where} hidden: true or false")
   out["hidden"] = hidden
   return out


# -- habitat ------------------------------------------------------------------------------------------------------

def habitat_from_tables(world_path: Path, areas: Sequence[Mapping[str, Any]], deps: list[Path] | None,
                        sources: Sources | None) -> dict[str, Any]:
   """!The habitat the world's encounter tables give, per species and area.
   @param world_path  the world manifest (resolved)
   @param areas       compile_areas() result
   @param deps        read files list, or None
   @param sources     in-memory manifests, or None
   @return {"by_species": {species key: {area index: [methods, conditions, {method: best share}]}}, "methods":
           names, "conditions": names, "unplaced": map names with tables in no area}
   """
   import map_compiler as mc
   try:
      w, _behaviors, classes, _tilesets, maps = mc.load_world(world_path, sources)
      # the worlds tree's levels may give maps their encounter tables: read the maps as resolved
      _tree, resolved = wt.resolved_sources(w, world_path, maps, sources, mc.load_json)
      enc = ec.compile_encounters(w, world_path, classes, maps, deps, resolved)
   except (ec.ManifestError, mc.ManifestError, wt.TreeError) as e:
      raise ManifestError(f"world {world_path.name}: {e}") from None
   if deps is not None:
      deps.append(world_path)
   in_areas: dict[str, list[int]] = {}
   for k, a in enumerate(areas):
      for m in a["maps"]:
         in_areas.setdefault(m, []).append(k)
   found: dict[int, dict[int, list[Any]]] = {}
   unplaced = []
   shares_of: dict[int, dict[int, Fraction]] = {}   # table index -> species index -> its best share (D-51)
   for map_name, refs in enc["refs"].items():
      if not refs:
         continue
      where = in_areas.get(map_name, [])
      if not where:
         unplaced.append(map_name)
         continue
      for _slot, method, table in refs:
         _rate_n, _rate_m, table_entries = enc["tables"][table]
         if table not in shares_of:
            shares_of[table] = table_shares(table_entries)
         for sp, _lo, _hi, _w, required, _excluded, _mods in table_entries:
            key = ec.key_of("species", enc["species"][sp], "encounter species")
            share = shares_of[table][sp]
            for area in where:
               rec = found.setdefault(key, {}).get(area)
               if rec is None:
                  found[key][area] = [1 << method, required, {method: share}]
               else:
                  rec[0] |= 1 << method
                  rec[1] &= required   # every appearance there requires these
                  best = rec[FOUND_SHARES]
                  best[method] = max(best.get(method, share), share)   # the best of the area's tables
   return {"by_species": found, "methods": [m["name"] for m in enc["methods"]], "conditions": enc["conditions"],
           "unplaced": sorted(unplaced)}


def table_shares(table_entries: Sequence[tuple[Any, ...]]) -> dict[int, Fraction]:
   """!D-51: each species' share of one encounter table (its spawn rarity there), from the base weights. A table's
   entries may need conditions, so a species' share is its best one over the condition sets the table's entries
   require, each taken as the only conditions active: its weight among the entries that can then appear (those whose
   requires are within the set and whose excludes are not) over their total. Modifiers are left out.
   @param table_entries  the table's compiled entries (species, lo, hi, weight, required, excluded, modifiers)
   @return species index -> share (0 to 1)
   """
   out: dict[int, Fraction] = {}
   for _sp, _lo, _hi, _w, active, _exc, _mods in table_entries:
      total, mine = 0, {}
      for sp, _l, _h, weight, required, excluded, _m in table_entries:
         if required & ~active or excluded & active:
            continue   # cannot appear when only `active` holds
         total += weight
         mine[sp] = mine.get(sp, 0) + weight
      for sp, weight in mine.items():
         share = Fraction(weight, total)
         if sp not in out or share > out[sp]:
            out[sp] = share
   return out


def compile_places(world_path: Path, areas: Sequence[Mapping[str, Any]], dexes: list[dict[str, Any]],
                   habitat: Mapping[str, Any] | None, entry_count: int, where: str,
                   sources: Sources | None) -> dict[str, Any] | None:
   """!Where the areas and the scoped dexes sit in the world's worlds tree; fills the dexes whose entries are
   "habitat" (every entry with a record under the dex's level, in entry order).
   @param world_path   the world manifest (resolved)
   @param areas        compile_areas() result
   @param dexes        compile_dexes() result (scoped "habitat" entries filled in place)
   @param habitat      the habitat result, or None
   @param entry_count  the entries
   @param where        the file's name
   @param sources      in-memory manifests, or None
   @return None without a tree (a scope is refused then), else {"areas": per area {"subregion", "region", "world"
           (indices or NO_LEVEL), "label"} or None (no maps), "dexes": per dex (level index in SCOPE_LEVELS, its
           index) or None, "names": {level: [names]}}
   """
   import map_compiler as mc
   try:
      w, _behaviors, _classes, _tilesets, maps = mc.load_world(world_path, sources)
      tree = wt.load_tree(w, list(maps))
   except (mc.ManifestError, wt.TreeError) as e:
      raise ManifestError(f"world {world_path.name}: {e}") from None
   if tree is None:
      scoped = [d["name"] for d in dexes if d["scope"] is not None]
      if scoped:
         raise ManifestError(f"{where}: dex {scoped[0]!r} has a scope, but the world has no worlds tree")
      return None
   out_areas: list[dict[str, Any] | None] = []
   for a in areas:
      try:
         level = wt.place(tree, a["maps"], f"{where}: area {a['name']!r}")
      except wt.TreeError as e:
         raise ManifestError(str(e)) from None
      if level is None:
         out_areas.append(None)
         continue
      chain = {lv.kind: lv.index for lv in level.chain()}
      out_areas.append({"subregion": chain.get("subregion", NO_LEVEL), "region": chain.get("region", NO_LEVEL),
                        "world": chain["world"], "label": level.label()})
   out_dexes: list[tuple[int, int] | None] = []
   for d in dexes:
      if d["scope"] is None:
         out_dexes.append(None)
         continue
      kind, name = d["scope"]
      level = tree.level(kind, name)
      if level is None:
         raise ManifestError(f"{where}: dex {d['name']!r} scope: no {kind} {name!r} in the world's worlds tree")
      out_dexes.append((SCOPE_LEVELS.index(kind), level.index))
      if d["entries"] == SCOPE_ENTRIES:
         if habitat is None:
            raise ManifestError(f"{where}: dex {d['name']!r}: entries \"{SCOPE_ENTRIES}\" needs the habitat function")
         d["entries"] = [k + 1 for k in range(entry_count)
                         if any(out_areas[a] is not None and out_areas[a][kind] == level.index
                                for a, _m, _c in habitat["records"][k])]
         if not d["entries"]:
            raise ManifestError(f"{where}: dex {d['name']!r}: no entry's habitat lists an area under {kind} {name!r}")
   return {"areas": out_areas, "dexes": out_dexes,
           "names": {"world": [lv.name for lv in tree.worlds], "region": [lv.name for lv in tree.regions],
                     "subregion": [lv.name for lv in tree.subregions]}}


def world_map_names(world_path: Path, sources: Sources | None) -> list[str]:
   """!The world's map names (no compiling).
   @param world_path  the world manifest
   @param sources     in-memory manifests, or None
   @return names in the world's order
   """
   import map_compiler as mc
   try:
      _w, _behaviors, _classes, _tilesets, maps = mc.load_world(world_path, sources)
      return list(maps)
   except mc.ManifestError as e:
      raise ManifestError(f"world {world_path.name}: {e}") from None


def world_battle(world_path: Path, sources: Sources | None) -> Path | None:
   """!The battle manifest a world names.
   @param world_path  the world manifest
   @param sources     in-memory manifests, or None
   @return its path, or None
   """
   try:
      w = ec.load_json(world_path, f"world {world_path.name}", sources)
   except ec.ManifestError as e:
      raise ManifestError(str(e)) from None
   rel = w.get("battle") if isinstance(w, dict) else None
   return (world_path.parent / rel).resolve() if isinstance(rel, str) else None


def method_bits(methods: int) -> list[int]:
   """!D-51: the methods of a record's method mask, in bit order.
   @param methods  the mask
   @return the set bits' indices
   """
   return [b for b in range(methods.bit_length()) if methods >> b & 1]
# -- held items ---------------------------------------------------------------------------------------------------

def held_items_of(battle_path: Path | None, entries: Sequence[Mapping[str, Any]], fn_name: str, where: str,
                  deps: list[Path] | None, sources: Sources | None) -> dict[str, Any]:
   """!The held_items function's result: each entry's unowned held items, from its species' `unowned_items`.
   @param battle_path  the battle manifest (resolved), or None
   @param entries      compile_entries() result
   @param fn_name      the function's name (messages)
   @param where        the file's name
   @param deps         read files list, or None
   @param sources      in-memory manifests, or None
   @return {"out_of": the draw's outcomes (1 when no species lists items), "items": the battle's item names (id k at
           [k - 1]), "records": per entry [(item id, share of out_of)], "chances": per entry [Fraction]}
   """
   if battle_path is None:
      raise ManifestError(f"{where}: the {fn_name!r} function reads the battle manifest's species, but the project "
                          "names no battle manifest (\"battle\")")
   from battlec.common import ManifestError as BattleManifestError
   from battlec.manifest import read_battle
   from battlec.unowned_items import unowned_item_table
   try:
      merged, _structure = read_battle(battle_path, sources, deps)
      table = unowned_item_table(merged, battle_path.name, "structure")
   except BattleManifestError as e:
      raise ManifestError(f"{where}: {fn_name!r}: {e}") from None
   if table is None:
      items = [e.get("name") for e in merged.get("items", []) if isinstance(e, dict)]
      return {"out_of": 1, "items": items, "records": [[] for _e in entries], "chances": [[] for _e in entries]}
   by_key = {ec.key_of("species", name, "species"): rows for name, rows in table["by_species"].items()}
   records, chances = [], []
   for e in entries:
      rows = by_key.get(ec.key_of("species", e["species"], "entry species"), []) if e["species"] is not None else []
      records.append([(ident, share) for ident, share, _c in rows])
      chances.append([c for _i, _s, c in rows])
   if sum(len(r) for r in records) > MAX_RECORDS:
      raise ManifestError(f"{where}: {sum(len(r) for r in records)} held item records; at most {MAX_RECORDS}")
   return {"out_of": table["out_of"], "items": table["items"], "records": records, "chances": chances}


# -- compiling ----------------------------------------------------------------------------------------------------

def compile_bestiary(path: str | Path, world: str | Path | None = None, battle: str | Path | None = None,
                     codepage: text_encoder.CodePage = text_encoder.DEFAULT, dex_entries: int | None = None,
                     sources: Sources | None = None, deps: list[Path] | None = None) -> dict[str, Any]:
   """!Compiles a bestiary (what the studio's Bestiary page shows and the emitters write).
   @param path         the capsule.bestiary/1 file
   @param world        the project's world (its encounter tables give the habitat), or None
   @param battle       the project's battle manifest (species names), or None: the world's
   @param codepage     the game's code page (text parameters)
   @param dex_entries  the project's dex count ("dex": {"entries": N}), which must equal the entries, or None
   @param sources      in-memory manifests replacing files, or None
   @param deps         list read files are appended to, or None
   @return {"file", "entries", "dexes", "params", "areas", "functions", "species" (index per entry or NO_VALUE),
           "values" (per parameter, per entry), "habitat" (None, or {"computed": per entry [(area, methods,
           conditions)] from the tables, "records": per entry after its override, "hidden": per entry,
           "overrides": per entry or None, "methods", "conditions", D-51: "shares": per entry, per record, the best
           share (Fraction) of each of its methods in bit order (an added area: ()), "tiers": likewise their tier
           indices (() without tiers), "tier_names", "computed_shares" and "computed_tiers" (the same for the
           computed records)}), "reveal" (None, or {"name", "rules": compile_reveal()}), "held_items" (None, or
           held_items_of()), "research" (D-52: None, or compile_research()),
           "warnings", "save_bytes"}
   @throws ManifestError naming the file and the entry, parameter or area
   """
   path = Path(path).resolve()
   where = path.name
   data = load(path, sources)
   if deps is not None:
      deps.append(path)
   world_path = Path(world).resolve() if world is not None else None
   entries = compile_entries(data.get("entries"), where)
   if dex_entries is not None and dex_entries != len(entries):
      raise ManifestError(f"{where}: the project's dex has {dex_entries} entries but the bestiary has "
                          f"{len(entries)}; leave \"dex\" out of project.json (the bestiary gives it) or make them "
                          "agree")
   areas = compile_areas(data.get("areas"), where,
                         world_map_names(world_path, sources) if world_path is not None else None)
   dexes = compile_dexes(data.get("dexes"), entries, where)
   functions = compile_functions(data.get("functions"), where)
   params = compile_parameters(data.get("parameters"), where)
   fn_names = {f["name"] for f in functions}
   clash = sorted(fn_names & {p["name"] for p in params})
   if clash:
      raise ManifestError(f"{where}: {', '.join(clash)} is both a parameter and a function")

   # the species: the project's battle manifest, else the world's
   battle_path = Path(battle).resolve() if battle is not None else None
   if battle_path is None and world_path is not None:
      battle_path = world_battle(world_path, sources)
   species = None
   if battle_path is not None:
      try:
         species = ec.load_species(battle_path, deps, sources)
      except ec.ManifestError as e:
         raise ManifestError(f"{where}: {e}") from None
   res = Resolver(species, areas, codepage)
   entry_species = [res.species_index(e["species"], f"{where}: entry {e['key']!r} species")
                    if e["species"] is not None else NO_VALUE for e in entries]

   # values: each entry's, or the parameter's default
   raw_values = data.get("values", {})
   if not isinstance(raw_values, dict):
      raise ManifestError(f"{where}: values maps entry keys to their values")
   by_key = {e["key"]: k for k, e in enumerate(entries)}
   for k in raw_values:
      if k not in by_key:
         raise ManifestError(f"{where}: values: unknown entry {k!r}")
   by_param = {p["name"]: p for p in params}
   defaults = [res.default(p, f"{where}: parameter {p['name']!r}") for p in params]
   values = [[d] * len(entries) for d in defaults]
   overrides: list[dict[str, Any] | None] = [None] * len(entries)
   habitat_fn = next((f for f in functions if f["kind"] == "habitat"), None)
   held_fn = next((f for f in functions if f["kind"] == HELD_ITEMS_KIND), None)
   for key, given in raw_values.items():
      ew = f"{where}: entry {key!r}"
      if not isinstance(given, dict):
         raise ManifestError(f"{ew}: values is an object of parameter values")
      e = by_key[key]
      for name, v in given.items():
         if habitat_fn is not None and name == habitat_fn["name"]:
            overrides[e] = compile_override(v, res, f"{ew} {name}")
            continue
         if held_fn is not None and name == held_fn["name"]:
            raise ManifestError(f"{ew}: {name!r} is the held_items function: its items come from the battle "
                                "manifest's species (unowned_items), an entry gives no value for it")
         if name in fn_names and name not in by_param:
            raise ManifestError(f"{ew}: {name!r} is a function that takes no per-entry value")
         if name not in by_param:
            known = ", ".join(list(by_param) + sorted(fn_names)) or "the manifest declares none"
            raise ManifestError(f"{ew}: unknown parameter {name!r} ({known})")
         p = by_param[name]
         if p["storage"] == "save":
            raise ManifestError(f"{ew}: {name!r} is a save parameter: its values come from play (its start is its "
                                "\"default\")")
         values[params.index(p)][e] = res.value(p, v, f"{ew} {name}")

   warnings: list[str] = []
   habitat = None
   if habitat_fn is not None:
      if world_path is None:
         raise ManifestError(f"{where}: the {habitat_fn['name']!r} function reads the world's encounter tables, but "
                             "the project names no world (\"maps\")")
      tables = habitat_from_tables(world_path, areas, deps, sources)
      for m in tables["unplaced"]:
         warnings.append(f"{where}: warning: map {m!r} has encounter tables but is in no area (its species are left "
                         "out of the habitat)")
      tiers = habitat_fn["tiers"]
      computed, records, hidden, shares, rec_tiers, computed_shares, computed_tiers = [], [], [], [], [], [], []
      for k, e in enumerate(entries):
         found: dict[int, list[Any]] = {}
         if e["species"] is not None:
            found = tables["by_species"].get(ec.key_of("species", e["species"], "entry species"), {})
         base = sorted((a, m, c) for a, (m, c, _s) in found.items())
         computed.append(base)
         o = overrides[k]
         rec = dict((a, (m, c)) for a, m, c in base)
         if o is not None:
            for a in o["remove"]:
               rec.pop(a, None)
            for a in o["add"]:
               rec.setdefault(a, (0, 0))
            if o["hidden"]:
               rec = {}
         records.append(sorted((a, m, c) for a, (m, c) in rec.items()))
         hidden.append(o is not None and o["hidden"])
         # D-51: per record, the best share and the tier of each of its methods (in bit order; an added area none)
         shares.append([tuple(found[a][FOUND_SHARES][b] for b in method_bits(m)) if m else ()
                        for a, m, _c in records[-1]])
         rec_tiers.append([tuple(tier_of(x, tiers) for x in xs) if tiers else () for xs in shares[-1]])
         # the same for the computed records (editors show the tiers of an area the override takes out too)
         computed_shares.append([tuple(found[a][FOUND_SHARES][b] for b in method_bits(m)) for a, m, _c in base])
         computed_tiers.append([tuple(tier_of(x, tiers) for x in xs) if tiers else () for xs in computed_shares[-1]])
      if sum(len(r) for r in records) > MAX_RECORDS:
         raise ManifestError(f"{where}: {sum(len(r) for r in records)} habitat records; at most {MAX_RECORDS}")
      if sum(len(t) for ts in rec_tiers for t in ts) > MAX_TIER_VALUES:
         raise ManifestError(f"{where}: {sum(len(t) for ts in rec_tiers for t in ts)} habitat tier values; at most "
                             f"{MAX_TIER_VALUES}")
      habitat = {"computed": computed, "records": records, "hidden": hidden, "overrides": overrides,
                 "methods": tables["methods"], "conditions": tables["conditions"], "shares": shares,
                 "tiers": rec_tiers, "tier_names": [t["name"] for t in tiers], "computed_shares": computed_shares,
                 "computed_tiers": computed_tiers}
   elif any(o is not None for o in overrides):
      raise ManifestError(f"{where}: values give a habitat override, but the manifest declares no habitat function")

   # D-51: the reveal rules (which parameters and functions an entry shows, by its dex state and counters)
   reveal_fn = next((f for f in functions if f["kind"] == REVEAL_KIND), None)
   reveal = None
   if reveal_fn is not None:
      reveal = {"name": reveal_fn["name"], "rules": compile_reveal(reveal_fn, functions, params, where)}

   held = None
   if held_fn is not None:
      held = held_items_of(battle_path, entries, held_fn["name"], where, deps, sources)

   # D-52: the research tasks (counters events raise) and levels
   research_fn = next((f for f in functions if f["kind"] == RESEARCH_KIND), None)
   research = None
   if research_fn is not None:
      moves = battle_move_names(battle_path, deps, sources) if any(
         isinstance(x, dict) and x.get("move") is not None
         for x in (research_fn["tasks"] if isinstance(research_fn["tasks"], list) else [])) else None
      research = compile_research(research_fn, params, entries, moves, where)

   places = compile_places(world_path, areas, dexes, habitat, len(entries), where, sources) \
      if world_path is not None else None

   result = {"file": where, "entries": entries, "dexes": dexes, "params": params, "areas": areas,
             "functions": functions, "species": entry_species, "values": values, "habitat": habitat,
             "reveal": reveal, "held_items": held, "research": research, "warnings": warnings,
             "species_names": species.names if species is not None else [], "places": places}
   result["save_bytes"] = save_bytes(result)
   return result


# -- layout -------------------------------------------------------------------------------------------------------

def save_params(b: Mapping[str, Any]) -> list[dict[str, Any]]:
   """!The save parameters, in declaration order.
   @param b  compile_bestiary() (or save_layout()) result
   @return their compile_parameters() entries
   """
   return [p for p in b["params"] if p["storage"] == "save"]


def save_bytes(b: Mapping[str, Any]) -> int:
   """!The RAM the save parameters take (their columns).
   @param b  compile_bestiary() (or save_layout()) result
   @return bytes
   """
   return sum(p["bytes"] for p in save_params(b)) * len(b["entries"])


def save_section_bytes(b: Mapping[str, Any]) -> int:
   """!The save image's Bestiary section (capsule::save::section_size(Section::Bestiary)).
   @param b  compile_bestiary() (or save_layout()) result
   @return bytes (0: no save parameter, no section)
   """
   ps = save_params(b)
   return SAVE_HEAD_BYTES + len(ps) * SAVE_PARAM_BYTES + save_bytes(b) if ps else 0


def save_layout(path: str | Path) -> dict[str, Any]:
   """!What the save section needs, from the manifest alone (no world or battle manifest: tools/save_layout.py).
   @param path  the capsule.bestiary/1 file
   @return {"entries", "params"} (compile_entries(), compile_parameters())
   """
   data = load(path)
   where = Path(path).name
   return {"entries": compile_entries(data.get("entries"), where),
           "params": compile_parameters(data.get("parameters"), where)}


def le(v: int, n: int) -> bytes:
   """!A little-endian value (two's complement for a negative one).
   @param v  the value
   @param n  bytes
   @return its bytes
   """
   return (v & ((1 << (n * BYTE_BITS)) - 1)).to_bytes(n, "little")


def save_payload(b: Mapping[str, Any], values: Mapping[str, Sequence[int]] | None = None) -> bytes:
   """!The Bestiary section's bytes (capsule::save::write(); the tests' and the studio's test saves).
   @param b       compile_bestiary() (or save_layout()) result
   @param values  {save parameter name: a value per entry}, or None: every parameter's default
   @return the bytes (empty: no save parameter)
   """
   ps = save_params(b)
   if not ps:
      return b""
   n = len(b["entries"])
   out = bytearray(le(n, U16_BYTES) + bytes([len(ps)]))
   for p in ps:
      out += le(p["key"], U32_BYTES) + bytes([p["bytes"] | (SAVE_SIGNED if p["signed"] else 0)])
   for p in ps:
      given = (values or {}).get(p["name"])
      start = p["raw_default"] if p["raw_default"] is not None else 0
      for e in range(n):
         out += le(given[e] if given is not None else start, p["bytes"])
   return bytes(out)


class Rom:
   """!The ROM byte blob being laid out (columns, then list items)."""

   def __init__(self) -> None:
      """!Starts empty."""
      ## The bytes.
      self.data = bytearray()

   def column(self, vals: Sequence[int], width: int) -> int:
      """!Appends a column of values.
      @param vals   the values
      @param width  bytes each
      @return its offset
      """
      at = len(self.data)
      for v in vals:
         self.data += le(v, width)
      return at


def layout(b: Mapping[str, Any]) -> dict[str, Any]:
   """!Lays out the ROM and save columns.
   @param b  compile_bestiary() result
   @return {"rom": bytes, "texts": codes, "params": [{"offset", "items", "bytes", "item_bytes", "flags", "initial"}],
           "save_bytes"}
   """
   rom, texts, text_at = Rom(), [], {}
   out, save_at = [], 0
   n = len(b["entries"])
   # the texts first, each stored once (the column's width follows their size)
   for p, vals in zip(b["params"], b["values"]):
      if p["kind"] == "text" and not p["list"]:
         for codes in vals:
            key = tuple(codes)
            if key not in text_at:
               text_at[key] = len(texts)
               texts.extend(codes)
   if not texts:
      texts = [text_encoder.CODE_END]
   text_width = U16_BYTES if len(texts) <= U16_MAX else U32_BYTES
   for p, vals in zip(b["params"], b["values"]):
      lay = {"items": 0, "item_bytes": 0, "flags": FLAG_SIGNED if p["signed"] else 0, "initial": 0}
      if p["storage"] == "save":
         lay.update(offset=save_at, bytes=p["bytes"], initial=vals[0])
         save_at += p["bytes"] * n
      elif p["list"]:
         starts, total = [], 0
         for v in vals:
            starts.append(total)
            total += len(v)
         starts.append(total)
         width = U16_BYTES if total <= U16_MAX else U32_BYTES
         lay.update(offset=rom.column(starts, width), bytes=width, item_bytes=p["bytes"])
         lay["flags"] |= FLAG_LIST
         lay["items"] = rom.column([x for v in vals for x in v], p["bytes"])
      elif p["kind"] == "text":
         lay.update(offset=rom.column([text_at[tuple(c)] for c in vals], text_width), bytes=text_width)
      else:
         lay.update(offset=rom.column(vals, p["bytes"]), bytes=p["bytes"])
      out.append(lay)
   return {"rom": bytes(rom.data), "texts": texts, "params": out, "save_bytes": save_at}


def sizes(b: Mapping[str, Any], lay: Mapping[str, Any]) -> dict[str, int]:
   """!The bytes the build's bestiary takes.
   @param b    compile_bestiary() result
   @param lay  layout() result
   @return {"rom", "ram", "save"} (ram: the save parameters' columns; save: the image's Bestiary section)
   """
   n = len(b["entries"])
   rom = DATA_STRUCT_BYTES + len(lay["rom"]) + len(lay["texts"]) + len(b["params"]) * PARAM_STRUCT_BYTES
   rom += n * U16_BYTES   # the species column
   for d in b["dexes"]:
      rom += DEX_STRUCT_BYTES + (0 if d["entries"] is None else (len(d["entries"]) + n) * U16_BYTES)
   h = b["habitat"]
   if h is not None:
      rom += sum(len(r) for r in h["records"]) * RECORD_BYTES + (n + 1) * U16_BYTES + (n + BYTE_BITS - 1) // BYTE_BITS
      if h["tier_names"]:   # D-51: the tiers, one byte per record method, and each entry's first
         rom += TIERS_STRUCT_BYTES + sum(len(t) for ts in h["tiers"] for t in ts) + (n + 1) * U16_BYTES
   r = b.get("reveal")
   if r is not None:   # D-51: one rule record per subject, its conditions each
      rom += REVEAL_STRUCT_BYTES + sum(len(x["subjects"]) * (REVEAL_RULE_BYTES + len(x["when"]) * REVEAL_TEST_BYTES)
                                       for x in r["rules"])
   held = b.get("held_items")
   if held is not None:
      rom += HELD_ITEMS_STRUCT_BYTES + sum(len(r) for r in held["records"]) * HELD_ITEM_BYTES + (n + 1) * U16_BYTES
   research = b.get("research")
   if research is not None:   # D-52: the tasks, their steps and entries, the levels
      rom += RESEARCH_STRUCT_BYTES + len(research["tasks"]) * RESEARCH_TASK_BYTES
      rom += sum(len(x["steps"]) * RESEARCH_STEP_BYTES + len(x["entries"] or ()) * U16_BYTES
                 for x in research["tasks"])
      rom += len(research["levels"]) * U32_BYTES
   return {"rom": rom, "ram": lay["save_bytes"], "save": save_section_bytes(b)}


# -- output -------------------------------------------------------------------------------------------------------

def cint(v: int) -> str:
   """!An int32 as a C++ literal (the lowest one as an expression: its literal alone would be a wider type).
   @param v  the value
   @return the literal
   """
   return f"({INT32_MIN + 1} - 1)" if v == INT32_MIN else str(v)


def byte_lines(vals: Sequence[int], fmt: str = "0x{:02X}") -> list[str]:
   """!Array initializer lines.
   @param vals  values
   @param fmt   format of one value
   @return lines
   """
   return ["    " + ", ".join(fmt.format(v) for v in vals[i:i + BYTES_PER_LINE]) + ","
           for i in range(0, len(vals), BYTES_PER_LINE)]


def emit_cpp(b: Mapping[str, Any], debug_names: bool = False) -> str:
   """!The C++ source defining capsule::bestiary::data().
   @param b            compile_bestiary() result
   @param debug_names  also emit the names (capsule::bestiary::Names)
   @return source
   """
   lay = layout(b)
   n = len(b["entries"])
   kind_names = ("Number", "Text", "Choice", "Flags", "Species", "Area")
   L = [f"// Generated by tools/bestiary_compiler.py from {b['file']}. Do not edit.",
        "#include \"capsule/bestiary/bestiary.h\"", "#include \"capsule/core/memory.h\"", "",
        "namespace", "{", "", "using namespace capsule::bestiary;", ""]
   L.append("/// The ROM parameters' columns and list items.")
   L.append("constexpr uint8_t kRom[] = {")
   L += byte_lines(list(lay["rom"]) or [0])
   L.append("};")
   L.append("/// The text parameters' texts.")
   L.append("constexpr capsule::text::Code kTexts[] = {")
   L += byte_lines(lay["texts"])
   L.append("};")
   L.append("/// Each entry's species index.")
   L.append("constexpr uint16_t kSpecies[] = {")
   L += byte_lines(b["species"], "0x{:04X}")
   L.append("};")
   if b["params"]:
      L.append("/// The parameters.")
      L.append("constexpr Param kParams[] = {")
      for p, pl in zip(b["params"], lay["params"]):
         L.append(f"    {{0x{p['key']:08X}u, {pl['offset']}u, {pl['items']}u, {cint(p['min'])}, {cint(p['max'])}, "
                  f"{cint(pl['initial'])}, Kind::{kind_names[KINDS.index(p['kind'])]}, "
                  f"Storage::{'Save' if p['storage'] == 'save' else 'Rom'}, {pl['bytes']}, {pl['item_bytes']}, "
                  f"0x{pl['flags']:02X}, {{0, 0, 0}}}},   // {p['name']}")
      L.append("};")
   for k, d in enumerate(b["dexes"]):
      if d["entries"] is None:
         continue
      numbers = [0] * n
      for num, e in enumerate(d["entries"], 1):
         numbers[e - 1] = num
      L.append(f"/// Dex {d['name']!r}: its entries by number, and each entry's number.")
      L.append(f"constexpr uint16_t kDex{k}Entries[] = {{")
      L += byte_lines(d["entries"], "{}")
      L.append("};")
      L.append(f"constexpr uint16_t kDex{k}Numbers[] = {{")
      L += byte_lines(numbers, "{}")
      L.append("};")
   L.append("/// The dexes.")
   L.append("constexpr Dex kDexes[] = {")
   for k, d in enumerate(b["dexes"]):
      if d["entries"] is None:
         L.append(f"    {{{n}, nullptr, nullptr}},   // {d['name']}")
      else:
         L.append(f"    {{{len(d['entries'])}, kDex{k}Entries, kDex{k}Numbers}},   // {d['name']}")
   L.append("};")
   habitat = "nullptr"
   h = b["habitat"]
   if h is not None:
      recs = [r for rs in h["records"] for r in rs]
      first, total = [], 0
      for rs in h["records"]:
         first.append(total)
         total += len(rs)
      first.append(total)
      hidden = [0] * ((n + BYTE_BITS - 1) // BYTE_BITS)
      for e, hid in enumerate(h["hidden"]):
         if hid:
            hidden[e // BYTE_BITS] |= 1 << (e % BYTE_BITS)
      L.append("/// The habitat's records, entry by entry.")
      L.append("constexpr Record kRecords[] = {")
      L += [f"    {{{a}, 0x{m:04X}, 0x{c:08X}u}},   // {b['areas'][a]['name']}" for a, m, c in recs] or \
         ["    {0, 0, 0},"]
      L.append("};")
      L.append("/// Each entry's first record (and the end).")
      L.append("constexpr uint16_t kFirst[] = {")
      L += byte_lines(first, "{}")
      L.append("};")
      L.append("/// The hidden habitats.")
      L.append("constexpr uint8_t kHidden[] = {")
      L += byte_lines(hidden)
      L.append("};")
      tiers = "nullptr"
      if h["tier_names"]:   # D-51: each record method's tier, record by record, and each entry's first
         values, starts = [], []
         for ts in h["tiers"]:
            starts.append(len(values))
            values += [x for t in ts for x in t]
         starts.append(len(values))
         L.append("/// The habitat's spawn-rarity tiers: one per method of each record, record by record.")
         L.append("constexpr uint8_t kTierValues[] = {")
         L += byte_lines(values or [NO_TIER])
         L.append("};")
         L.append("/// Each entry's first tier value (and the end).")
         L.append("constexpr uint16_t kTierFirst[] = {")
         L += byte_lines(starts, "{}")
         L.append("};")
         L.append("/// The tiers (" + ", ".join(h["tier_names"]) + ").")
         L.append(f"constexpr Tiers kTiers = {{kTierValues, kTierFirst, {len(h['tier_names'])}, {{0, 0, 0}}}};")
         tiers = "&kTiers"
      L.append("/// The habitat function's result.")
      L.append(f"constexpr Habitat kHabitat = {{kRecords, kFirst, kHidden, {tiers}}};")
      habitat = "&kHabitat"
   reveal = "nullptr"
   if b.get("reveal") is not None:   # D-51: a rule record per subject a rule names, then the rules' conditions
      rule_lines, test_lines = [], []
      for x in b["reveal"]["rules"]:
         for subject in x["subjects"]:
            rule_lines.append(f"    {{{subject}, {len(x['when'])}, {len(test_lines)}}},")
            for kind, param, least in x["when"]:
               test_lines.append(f"    {{{cint(least)}, RevealWhen::{REVEAL_WHENS[kind].title().replace('_', '')}, "
                                 f"{param}, {{0, 0}}}},")
      L.append("/// The reveal's rules: per subject, its conditions (all must hold).")
      L.append("constexpr RevealRule kRevealRules[] = {")
      L += rule_lines or ["    {0, 0, 0},"]
      L.append("};")
      L.append("/// The rules' conditions.")
      L.append("constexpr RevealTest kRevealTests[] = {")
      L += test_lines or ["    {0, RevealWhen::Seen, 0, {0, 0}},"]
      L.append("};")
      L.append(f"/// The reveal function {b['reveal']['name']!r}.")
      L.append(f"constexpr Reveal kReveal = {{kRevealRules, kRevealTests, {len(rule_lines)}, 0}};")
      reveal = "&kReveal"
   save = "nullptr"
   if lay["save_bytes"]:
      L.append("/// The save parameters' columns (sized by the build).")
      L.append(f"CAPSULE_EWRAM_BSS uint8_t g_save[{lay['save_bytes']}];")
      save = "g_save"
   names = "nullptr"
   if debug_names:
      def strs(sym: str, items: Sequence[str]) -> None:
         """!A string array (one empty string when there are none)."""
         L.append(f"const char* const {sym}[] = {{")
         L.extend("    " + json.dumps(s) + "," for s in items or [""])
         L.append("};")
      strs("kEntryNames", [e["key"] for e in b["entries"]])
      strs("kParamNames", [p["name"] for p in b["params"]])
      strs("kDexNames", [d["name"] for d in b["dexes"]])
      strs("kAreaNames", [a["name"] for a in b["areas"]])
      L.append("/// The debug names.")
      L.append("constexpr Names kNames = {kEntryNames, kParamNames, kDexNames, kAreaNames};")
      names = "&kNames"
   params = "kParams" if b["params"] else "nullptr"
   held = b.get("held_items")
   if held is not None:
      L += emit_held_items(held)
   research = b.get("research")
   if research is not None:
      L += emit_research(research, b["params"])
   L.append("/// The build's bestiary.")
   L.append(f"const Data kBestiary = {{{n}, {len(b['areas'])}, {len(b['params'])}, {len(b['dexes'])}, 0, {params}, "
            f"kDexes, kSpecies, kRom, kTexts, {save}, {lay['save_bytes']}u, {habitat}, {reveal}, {names}}};")
   L += ["", "} // namespace", "", "const capsule::bestiary::Data* capsule::bestiary::data()", "{",
         "   return &kBestiary;", "}", ""]
   if held is not None:
      L += ["const capsule::bestiary::HeldItems* capsule::bestiary::held_items_data()", "{",
            "   return &kHeldItems;", "}", ""]
   if research is not None:
      L += ["const capsule::bestiary::Research* capsule::bestiary::research_data()", "{",
            "   return &kResearch;", "}", ""]
   places = b.get("places")
   if places is not None:   # only with the world's worlds tree: a bestiary without one is the same text as before
      L += emit_places(places)
   return "\n".join(L)


def emit_places(places: Mapping[str, Any]) -> list[str]:
   """!Where the areas and dexes sit in the worlds tree (capsule::bestiary::places_data(), after data()).
   @param places  compile_bestiary()'s "places"
   @return lines
   """
   L = ["namespace", "{", "",
        "/// Each area's subregion, region and world (0xFF: none; an area spanning levels sits under the nearest one "
        "holding all its maps).", "constexpr AreaPlace kAreaPlaces[] = {"]
   for a in places["areas"]:
      if a is None:
         L.append(f"    {{{NO_LEVEL}, {NO_LEVEL}, {NO_LEVEL}}},   // no maps")
      else:
         L.append(f"    {{{a['subregion']}, {a['region']}, {a['world']}}},   // {a['label']}")
   if not places["areas"]:
      L.append(f"    {{{NO_LEVEL}, {NO_LEVEL}, {NO_LEVEL}}},")
   L.append("};")
   L.append("/// Each dex's scope ({level, index}; kNoLevel: the whole bestiary).")
   L.append("constexpr DexScope kDexScopes[] = {")
   L.extend(f"    {{{NO_LEVEL}, {NO_LEVEL}}}," if sc is None else
            f"    {{{sc[0]}, {sc[1]}}},   // {SCOPE_LEVELS[sc[0]]} {places['names'][SCOPE_LEVELS[sc[0]]][sc[1]]}"
            for sc in places["dexes"])
   L.append("};")
   L.append("/// The places.")
   L.append(f"constexpr Places kPlaces = {{kAreaPlaces, kDexScopes, {len(places['areas'])}, {len(places['dexes'])}}};")
   L += ["", "} // namespace", "", "const capsule::bestiary::Places* capsule::bestiary::places_data()", "{",
         "   return &kPlaces;", "}", ""]
   return L


def emit_held_items(held: Mapping[str, Any]) -> list[str]:
   """!The held_items function's tables (capsule::bestiary::held_items_data(), defined after data()).
   @param held  compile_bestiary()'s "held_items"
   @return lines (in the anonymous namespace)
   """
   first, total = [], 0
   for rows in held["records"]:
      first.append(total)
      total += len(rows)
   first.append(total)
   rows = [r for rs in held["records"] for r in rs]
   L = ["/// The held items' records, entry by entry: {item, share of out_of}."]
   L.append("constexpr HeldItem kHeldList[] = {")
   L += [f"    {{{i}, {s}}},   // {held['items'][i - 1]}" for i, s in rows] or ["    {0, 0},"]
   L.append("};")
   L.append("/// Each entry's first held item (and the end).")
   L.append("constexpr uint16_t kHeldFirst[] = {")
   L += byte_lines(first, "{}")
   L.append("};")
   L.append("/// The held_items function's result.")
   L.append(f"constexpr HeldItems kHeldItems = {{kHeldList, kHeldFirst, {held['out_of']}, 0}};")
   return L


def emit_research(research: Mapping[str, Any], params: Sequence[Mapping[str, Any]]) -> list[str]:
   """!D-52: the research function's tables (capsule::bestiary::research_data(), defined after data()).
   @param research  compile_bestiary()'s "research"
   @param params    compile_parameters() result (the counters' names in comments)
   @return lines (in the anonymous namespace)
   """
   event_names = ("Recruited", "Defeated", "Transformed", "FormChanged", "MoveUsed", "Seen")
   task_lines, step_lines, entry_values = [], [], []
   for x in research["tasks"]:
      move = ANY_MOVE if x["move"] is None else x["move"]
      chosen = x["entries"] or []
      task_lines.append(f"    {{0x{move:04X}, {len(step_lines)}, {len(entry_values)}, {len(chosen)}, "
                        f"TaskEvent::{event_names[x['event']]}, {x['counter']}, {len(x['steps'])}, {{0}}}},   "
                        f"// {x['name']}: {params[x['counter']]['name']}")
      step_lines += [f"    {{{least}, {points}, 0}}," for least, points in x["steps"]]
      entry_values += [e + 1 for e in chosen]   # entries count from 1
   L = ["/// The research's tasks: {move, first step, first entry, entries, event, counter, steps}."]
   L.append("constexpr ResearchTask kResearchTasks[] = {")
   L += task_lines or ["    {0xFFFF, 0, 0, 0, TaskEvent::Seen, 0, 0, {0}},"]   # none (task_count 0)
   L.append("};")
   L.append("/// Their steps: {the counter's least value, the points}.")
   L.append("constexpr ResearchStep kResearchSteps[] = {")
   L += step_lines or ["    {0, 0, 0},"]
   L.append("};")
   L.append("/// The entries of the tasks that name some.")
   L.append("constexpr uint16_t kResearchEntries[] = {")
   L += byte_lines(entry_values or [0], "{}")
   L.append("};")
   L.append("/// The points each research level needs.")
   L.append("constexpr uint32_t kResearchLevels[] = {")
   L += byte_lines(research["levels"] or [0], "{}u")
   L.append("};")
   L.append(f"/// The research function {research['name']!r}.")
   L.append(f"constexpr Research kResearch = {{kResearchTasks, kResearchSteps, kResearchEntries, kResearchLevels, "
            f"{len(research['tasks'])}, {len(research['levels'])}, 0}};")
   return L


def emit_ids(b: Mapping[str, Any]) -> str:
   """!bestiary_ids.h.
   @param b  compile_bestiary() result
   @return header text
   """
   L = [f"// Generated by tools/bestiary_compiler.py from {b['file']}. Do not edit.", "#pragma once", "",
        "#include <cstdint>", "", "/// The build's bestiary: its parameters, choices, flags, dexes, areas and entries.",
        "namespace bestiary_ids {", ""]
   seen: dict[str, str] = {}

   def put(name: str, ctype: str, value: int, what: str) -> None:
      """!One constant (two names giving one identifier are refused)."""
      if name in seen:
         raise ManifestError(f"{b['file']}: {what} and {seen[name]} both give the identifier {name}")
      seen[name] = what
      L.append(f"inline constexpr {ctype} {name} = {value};")

   for k, p in enumerate(b["params"]):
      put(f"BESTIARY_PARAM_{ec.ident(p['name'])}", "uint8_t", k, f"parameter {p['name']!r}")
   L.append(f"inline constexpr int NUM_BESTIARY_PARAMS = {len(b['params'])};")
   L.append("")
   for p in b["params"]:
      for k, c in enumerate(p.get("choices", [])):
         put(f"BESTIARY_CHOICE_{ec.ident(p['name'])}_{ec.ident(c)}", "uint16_t", k, f"choice {p['name']}.{c}")
      for k, f in enumerate(p.get("flags", [])):
         put(f"BESTIARY_FLAG_{ec.ident(p['name'])}_{ec.ident(f)}", "uint8_t", k, f"flag {p['name']}.{f}")
   for k, d in enumerate(b["dexes"]):
      put(f"BESTIARY_DEX_{ec.ident(d['name'])}", "uint8_t", k, f"dex {d['name']!r}")
   L.append(f"inline constexpr int NUM_BESTIARY_DEXES = {len(b['dexes'])};")
   L.append("")
   for k, a in enumerate(b["areas"]):
      put(f"BESTIARY_AREA_{ec.ident(a['name'])}", "uint16_t", k, f"area {a['name']!r}")
   L.append(f"inline constexpr int NUM_BESTIARY_AREAS = {len(b['areas'])};")
   L.append("")
   for k, e in enumerate(b["entries"]):
      put(f"BESTIARY_ENTRY_{ec.ident(e['key'])}", "uint16_t", k + 1, f"entry {e['key']!r}")
   L.append(f"inline constexpr int NUM_BESTIARY_ENTRIES = {len(b['entries'])};")
   L.append("")
   # D-51: the functions' ids in the reveal's subject space, and the habitat's tiers
   for k, f in enumerate(b["functions"]):
      put(f"BESTIARY_FUNCTION_{ec.ident(f['name'])}", "uint8_t", FUNCTION_SUBJECT + k, f"function {f['name']!r}")
   h = b["habitat"]
   fn = next((f["name"] for f in b["functions"] if f["kind"] == HABITAT_KIND), None)
   for k, t in enumerate(h["tier_names"] if h is not None else []):
      put(f"BESTIARY_TIER_{ec.ident(fn)}_{ec.ident(t)}", "uint8_t", k, f"tier {fn}.{t}")
   L.append(f"inline constexpr int NUM_BESTIARY_TIERS = {len(h['tier_names']) if h is not None else 0};")
   research = b.get("research")   # D-52: the research's tasks (their index) and levels
   for k, x in enumerate(research["tasks"] if research is not None else []):
      put(f"BESTIARY_TASK_{ec.ident(x['name'])}", "uint8_t", k, f"task {x['name']!r}")
   L.append(f"inline constexpr int NUM_BESTIARY_TASKS = {len(research['tasks']) if research is not None else 0};")
   L.append(f"inline constexpr int NUM_BESTIARY_RESEARCH_LEVELS = "
            f"{len(research['levels']) if research is not None else 0};")
   L += ["", "} // namespace bestiary_ids", ""]
   return "\n".join(L)


def script_names(path: str | Path, sources: Sources | None = None) -> dict[str, Any]:
   """!D-52: the names scripts may give a bestiary's ids (tools/script_compiler.py), from the manifest alone (no world
   or battle manifest): its entries, parameters, functions, areas, dexes, tiers and tasks, and every bestiary_ids.h
   constant.
   @param path     the capsule.bestiary/1 file
   @param sources  in-memory manifests, or None
   @return {"entries": {key: entry number}, "params": {name: id}, "save_params": names of the save parameters,
           "functions": {name: subject id (FUNCTION_SUBJECT + index)}, "areas": {name: id}, "dexes": {name: id},
           "tiers": {name: index}, "tasks": {name: index}, "ids": {bestiary_ids.h name: value}}
   @throws ManifestError when the manifest's outline is not valid
   """
   data = load(path, sources)
   where = Path(path).name
   entries = compile_entries(data.get("entries"), where)
   params = compile_parameters(data.get("parameters"), where)
   functions = compile_functions(data.get("functions"), where)
   habitat = next((f for f in functions if f["kind"] == HABITAT_KIND), None)
   research = next((f for f in functions if f["kind"] == RESEARCH_KIND), None)
   tasks = [x.get("name") for x in research["tasks"] if isinstance(x, dict)] \
      if research is not None and isinstance(research["tasks"], list) else []
   levels = research["levels"] if research is not None and isinstance(research["levels"], list) else []
   outline = {"file": where, "entries": entries, "params": params, "functions": functions,
              "dexes": compile_dexes(data.get("dexes"), entries, where),
              "areas": compile_areas(data.get("areas"), where, None),
              "habitat": {"tier_names": [x["name"] for x in habitat["tiers"]]} if habitat is not None else None,
              "research": {"tasks": [{"name": str(n)} for n in tasks], "levels": levels} if research else None}
   ids = {}
   for line in emit_ids(outline).splitlines():   # "inline constexpr TYPE NAME = VALUE;"
      words = line.rstrip(";").split()
      if len(words) == ID_LINE_WORDS and words[:len(ID_LINE_START)] == ID_LINE_START:
         ids[words[ID_NAME_WORD]] = int(words[ID_VALUE_WORD])
   return {"entries": {e["key"]: k + 1 for k, e in enumerate(entries)},
           "params": {p["name"]: k for k, p in enumerate(params)},
           "save_params": [p["name"] for p in params if p["storage"] == "save"],
           "functions": {f["name"]: FUNCTION_SUBJECT + k for k, f in enumerate(functions)},
           "areas": {a["name"]: k for k, a in enumerate(outline["areas"])},
           "dexes": {d["name"]: k for k, d in enumerate(outline["dexes"])},
           "tiers": {n: k for k, n in enumerate(outline["habitat"]["tier_names"] if habitat is not None else [])},
           "tasks": {str(n): k for k, n in enumerate(tasks)}, "ids": ids}


def bestiary_usage(b: Mapping[str, Any], size: Mapping[str, int]) -> dict[str, dict[str, int]]:
   """!What a compiled bestiary uses (a usage record's categories, tools/usage.py).
   @param b     compile_bestiary() result
   @param size  sizes() result
   @return category -> name -> count
   """
   used: dict[str, dict[str, int]] = {}
   usage.count(used, "bestiary.feature", "entries", len(b["entries"]))
   usage.count(used, "bestiary.feature", "dexes", len(b["dexes"]))
   usage.count(used, "bestiary.feature", "areas", len(b["areas"]))
   for p in b["params"]:
      usage.count(used, "bestiary.feature", f"{p['storage']}_{LIST_KIND if p['list'] else p['kind']}")
   for f in b["functions"]:
      usage.count(used, "bestiary.feature", f["kind"])
   if b["habitat"] is not None and b["habitat"]["tier_names"]:   # D-51
      usage.count(used, "bestiary.feature", "tiers", len(b["habitat"]["tier_names"]))
   if b.get("reveal") is not None:
      usage.count(used, "bestiary.feature", "reveal_rules", len(b["reveal"]["rules"]))
   if b.get("research") is not None:   # D-52
      usage.count(used, "bestiary.feature", "research_tasks", len(b["research"]["tasks"]))
   for k, v in size.items():
      if v:
         usage.count(used, "bestiary.bytes", k, v)
   return used


def describe_record(b: Mapping[str, Any], rec: tuple[int, int, int], tiers: Sequence[int] = ()) -> str:
   """!One habitat record as text.
   @param b      compile_bestiary() result
   @param rec    (area, methods, conditions)
   @param tiers  D-51: the record's tier per method in bit order (the habitat's "tiers"), or () for none
   @return "area (methods; requires conditions)", each method with its tier ("walk: common")
   """
   area, methods, conds = rec
   h = b["habitat"]
   ms = [m for k, m in enumerate(h["methods"]) if methods >> k & 1]
   if tiers:
      ms = [f"{m}: {h['tier_names'][t]}" for m, t in zip(ms, tiers)]
   cs = [c for k, c in enumerate(h["conditions"]) if conds >> k & 1]
   text = b["areas"][area]["name"] + (f" ({', '.join(ms)}" if ms else " (added")
   return text + (f"; requires {', '.join(cs)})" if cs else ")")


def describe_held(b: Mapping[str, Any], entry: int) -> str:
   """!An entry's unowned held items as text.
   @param b      compile_bestiary() result (with a held_items function)
   @param entry  the entry's index (0 = entry 1)
   @return "item 50%, item 5%" (empty: none)
   """
   h = b["held_items"]
   return ", ".join(f"{h['items'][i - 1]} {chance_text(c)}"
                    for (i, _s), c in zip(h["records"][entry], h["chances"][entry]))


def chance_text(c: Any) -> str:
   """!A chance as a percentage (exact, else as a fraction).
   @param c  a Fraction
   @return "50%", "12.5%" or "1/3"
   """
   pct = c * PERCENT
   if pct.denominator == 1:
      return f"{pct.numerator}%"
   if (pct * DECIMAL_STEPS).denominator == 1:
      return f"{float(pct):g}%"
   return f"{c.numerator}/{c.denominator}"


def summary(b: Mapping[str, Any], size: Mapping[str, int]) -> str:
   """!One line describing the result (the build prints it: the memory report's line).
   @param b     compile_bestiary() result
   @param size  sizes() result
   @return text
   """
   recs = sum(len(r) for r in b["habitat"]["records"]) if b["habitat"] else 0
   held = b.get("held_items")
   held_text = f", held items {sum(len(r) for r in held['records'])}" if held is not None else ""
   research = b.get("research")
   held_text += f", research tasks {len(research['tasks'])}" if research is not None else ""
   return (f"bestiary: entries {len(b['entries'])}, dexes {len(b['dexes'])}, parameters {len(b['params'])}, "
           f"areas {len(b['areas'])}, habitat records {recs}{held_text}; ROM {size['rom']} B, RAM {size['ram']} B, "
           f"save {size['save']} B")


def write_if_changed(path: Path, text: str) -> None:
   """!Writes a file only when its text changes.
   @param path  the file
   @param text  its text
   @return None
   """
   if not path.exists() or path.read_text(encoding="utf-8") != text:
      path.parent.mkdir(parents=True, exist_ok=True)
      path.write_text(text, encoding="utf-8", newline="\n")


def main(argv: Sequence[str]) -> int:
   """!Command-line entry point; see the module docstring.
   @param argv  sys.argv
   @return exit status
   """
   args = list(argv[1:])
   debug_names = "--debug-names" in args
   if debug_names:
      args.remove("--debug-names")
   opts: dict[str, str] = {}
   for flag in VALUE_OPTIONS:
      if flag in args:
         i = args.index(flag)
         if i + 1 >= len(args):
            print(__doc__)
            return EXIT_USAGE
         opts[flag] = args[i + 1]
         del args[i:i + OPTION_WORDS]
   if len(args) not in (1, OPTION_WORDS) or any(a.startswith("--") for a in args):
      print(__doc__)
      return EXIT_USAGE
   src = Path(args[0]).resolve()
   deps: list[Path] = []
   try:
      dex = int(opts["--dex"]) if "--dex" in opts else None
      codepage = text_encoder.load(opts.get("--code-page"))
      b = compile_bestiary(src, opts.get("--world"), opts.get("--battle"), codepage, dex, deps=deps)
      cpp = emit_cpp(b, debug_names)
      ids = emit_ids(b)
   except (ManifestError, text_encoder.TextError, ValueError) as e:
      print(f"{src}: error: {e}", file=sys.stderr)
      return EXIT_ERROR
   for w in b["warnings"]:
      print(w, file=sys.stderr)
   size = sizes(b, layout(b))
   if len(args) == OPTION_WORDS:
      out = Path(args[1])
      write_if_changed(out, cpp)
      if "--depfile" in opts:
         def esc(p: Path) -> str:
            """!A path as a Make depfile writes it (forward slashes, spaces escaped)."""
            return str(p).replace("\\", "/").replace(" ", "\\ ")
         write_if_changed(Path(opts["--depfile"]),
                          f"{esc(out)}: " + " ".join(esc(p) for p in sorted(set(deps))) + "\n")
   else:
      for k, e in enumerate(b["entries"]):
         if b["habitat"] is None:
            break
         recs = b["habitat"]["records"][k]
         ts = b["habitat"]["tiers"][k]
         shown = "hidden" if b["habitat"]["hidden"][k] else \
            ", ".join(describe_record(b, r, t) for r, t in zip(recs, ts)) or "none"
         print(f"  {k + 1:3} {e['key']}: {shown}")
      for k, e in enumerate(b["entries"]):
         if b["held_items"] is None:
            break
         print(f"  {k + 1:3} {e['key']} holds: {describe_held(b, k) or 'nothing'}")
   if "--ids" in opts:
      write_if_changed(Path(opts["--ids"]), ids)
   if "--usage" in opts:
      usage.write_record(opts["--usage"], usage.game_of(opts["--usage"]), USAGE_SOURCE, bestiary_usage(b, size))
   print(f"{src.name}: {summary(b, size)}")
   return EXIT_OK


if __name__ == "__main__":
   sys.exit(main(sys.argv))
