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
    entry keys (number 1 first; an entry at most once)}. Default: one dex "all" of every entry.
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
    [map names of the world]}. Up to 65534.
  - ext: connector blocks (tools/connectors.py: the bestiary's own, the "bestiary" attach point, and each area's,
    "area"); load() takes them off.
  - functions: named results the engine computes, each of a function kind. The only kind is "habitat" (at most one):
    for every entry, the areas where its species appears in the world's encounter tables, each with the methods it
    appears by there (bits of the world's encounter_methods) and the conditions every one of its appearances there
    requires (bits of the world's encounter_conditions; 0 when any appearance needs none); then the overrides.
  - values: {entry key: {parameter name: value, function name: override}}; a parameter an entry leaves out takes
    its default (number 0 or its min, the first choice, no flags, empty text or list, no species or area). A habitat
    override is {"add": [areas], "remove": [areas], "hidden": true | false}: added areas (methods and conditions 0)
    cover what the tables do not hold (gifts, events, roaming), removed ones what they should not show, and a hidden
    habitat has no records (the game shows it as unknown).

A map of the world with encounter tables that is in no area is reported (a warning, the build goes on); a species
of the tables that no entry has is left out.

Outputs: OUT.cpp defines capsule::bestiary::data(); --ids writes bestiary_ids.h (namespace bestiary_ids:
BESTIARY_PARAM_<NAME>, BESTIARY_CHOICE_<PARAM>_<NAME>, BESTIARY_FLAG_<PARAM>_<NAME> (bit index), BESTIARY_DEX_<NAME>,
BESTIARY_AREA_<NAME>, BESTIARY_ENTRY_<KEY> and their NUM_ counts); --usage writes a usage record (bestiary.feature:
the counts; bestiary.bytes: rom, ram and save bytes). The summary line names the ROM, RAM and save bytes.

Editors call load() (the checked manifest), compile_bestiary() (everything, with the derived habitat per entry before
and after its override) and save_section_bytes() (the save section's size, tools/save_layout.py).
"""
from __future__ import annotations

import json
import sys
from collections.abc import Mapping, Sequence
from pathlib import Path
from typing import Any

sys.path.insert(0, str(Path(__file__).resolve().parent))
import connectors  # noqa: E402
import encounter_compiler as ec  # noqa: E402
import text_encoder  # noqa: E402
import usage  # noqa: E402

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
FUNCTION_KINDS = ("habitat",)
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
## Bytes of capsule::bestiary::Data and capsule::bestiary::Habitat together.
DATA_STRUCT_BYTES = 56
## Values per line in the emitted byte arrays.
BYTES_PER_LINE = 16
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

## A parsed JSON value.
Json = Any
## In-memory manifests replacing files (resolved Path -> parsed JSON), as editors pass them.
Sources = Mapping[Path, Json]

## Allowed keys per object.
KEYS = {
   "file": {"schema", "id", "entries", "dexes", "parameters", "areas", "functions", "values"},
   "entry": {"key", "species"},
   "dex": {"name", "entries"},
   "area": {"name", "maps"},
   "function": {"name", "kind"},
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
      listed = d.get("entries", ALL_ENTRIES)
      if listed == ALL_ENTRIES:
         out.append({"name": n, "entries": None})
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
      out.append({"name": n, "entries": nums})
   return out


def compile_functions(raw: Json, where: str) -> list[dict[str, Any]]:
   """!The functions.
   @param raw    the "functions" value, or None
   @param where  the file's name
   @return [{"name", "kind"}]
   """
   raw = [] if raw is None else raw
   if not isinstance(raw, list):
      raise ManifestError(f"{where}: functions is a list")
   out, names = [], set()
   for i, f in enumerate(raw):
      w = f"{where}: functions[{i}]"
      check_keys(f, "function", w)
      n = name_of(f, "name", w, names)
      kind = f.get("kind")
      if kind not in FUNCTION_KINDS:
         raise ManifestError(f"{w} ({n}): kind must be one of {', '.join(FUNCTION_KINDS)}")
      if any(o["kind"] == kind for o in out):
         raise ManifestError(f"{w} ({n}): a bestiary has at most one {kind} function")
      out.append({"name": n, "kind": kind})
   return out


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
   @return {"by_species": {species key: {area index: [methods, conditions]}}, "methods": names,
           "conditions": names, "unplaced": map names with tables in no area}
   """
   import map_compiler as mc
   try:
      w, _behaviors, classes, _tilesets, maps = mc.load_world(world_path, sources)
      enc = ec.compile_encounters(w, world_path, classes, maps, deps, sources)
   except (ec.ManifestError, mc.ManifestError) as e:
      raise ManifestError(f"world {world_path.name}: {e}") from None
   if deps is not None:
      deps.append(world_path)
   in_areas: dict[str, list[int]] = {}
   for k, a in enumerate(areas):
      for m in a["maps"]:
         in_areas.setdefault(m, []).append(k)
   found: dict[int, dict[int, list[int]]] = {}
   unplaced = []
   for map_name, refs in enc["refs"].items():
      if not refs:
         continue
      where = in_areas.get(map_name, [])
      if not where:
         unplaced.append(map_name)
         continue
      for _slot, method, table in refs:
         _rate_n, _rate_m, table_entries = enc["tables"][table]
         for sp, _lo, _hi, _w, required, _excluded, _mods in table_entries:
            key = ec.key_of("species", enc["species"][sp], "encounter species")
            for area in where:
               rec = found.setdefault(key, {}).get(area)
               if rec is None:
                  found[key][area] = [1 << method, required]
               else:
                  rec[0] |= 1 << method
                  rec[1] &= required   # every appearance there requires these
   return {"by_species": found, "methods": [m["name"] for m in enc["methods"]], "conditions": enc["conditions"],
           "unplaced": sorted(unplaced)}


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
           "overrides": per entry or None, "methods", "conditions"}), "warnings", "save_bytes"}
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
   for key, given in raw_values.items():
      ew = f"{where}: entry {key!r}"
      if not isinstance(given, dict):
         raise ManifestError(f"{ew}: values is an object of parameter values")
      e = by_key[key]
      for name, v in given.items():
         if habitat_fn is not None and name == habitat_fn["name"]:
            overrides[e] = compile_override(v, res, f"{ew} {name}")
            continue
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
      computed, records, hidden = [], [], []
      for k, e in enumerate(entries):
         found: dict[int, list[int]] = {}
         if e["species"] is not None:
            found = tables["by_species"].get(ec.key_of("species", e["species"], "entry species"), {})
         base = sorted((a, m, c) for a, (m, c) in found.items())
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
      if sum(len(r) for r in records) > MAX_RECORDS:
         raise ManifestError(f"{where}: {sum(len(r) for r in records)} habitat records; at most {MAX_RECORDS}")
      habitat = {"computed": computed, "records": records, "hidden": hidden, "overrides": overrides,
                 "methods": tables["methods"], "conditions": tables["conditions"]}
   elif any(o is not None for o in overrides):
      raise ManifestError(f"{where}: values give a habitat override, but the manifest declares no habitat function")

   result = {"file": where, "entries": entries, "dexes": dexes, "params": params, "areas": areas,
             "functions": functions, "species": entry_species, "values": values, "habitat": habitat,
             "warnings": warnings,
             "species_names": species.names if species is not None else []}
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
      L.append("/// The habitat function's result.")
      L.append("constexpr Habitat kHabitat = {kRecords, kFirst, kHidden};")
      habitat = "&kHabitat"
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
   L.append("/// The build's bestiary.")
   L.append(f"const Data kBestiary = {{{n}, {len(b['areas'])}, {len(b['params'])}, {len(b['dexes'])}, 0, {params}, "
            f"kDexes, kSpecies, kRom, kTexts, {save}, {lay['save_bytes']}u, {habitat}, {names}}};")
   L += ["", "} // namespace", "", "const capsule::bestiary::Data* capsule::bestiary::data()", "{",
         "   return &kBestiary;", "}", ""]
   return "\n".join(L)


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
   L += ["", "} // namespace bestiary_ids", ""]
   return "\n".join(L)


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
   for k, v in size.items():
      if v:
         usage.count(used, "bestiary.bytes", k, v)
   return used


def describe_record(b: Mapping[str, Any], rec: tuple[int, int, int]) -> str:
   """!One habitat record as text.
   @param b    compile_bestiary() result
   @param rec  (area, methods, conditions)
   @return "area (methods; requires conditions)"
   """
   area, methods, conds = rec
   h = b["habitat"]
   ms = [m for k, m in enumerate(h["methods"]) if methods >> k & 1]
   cs = [c for k, c in enumerate(h["conditions"]) if conds >> k & 1]
   text = b["areas"][area]["name"] + (f" ({', '.join(ms)}" if ms else " (added")
   return text + (f"; requires {', '.join(cs)})" if cs else ")")


def summary(b: Mapping[str, Any], size: Mapping[str, int]) -> str:
   """!One line describing the result (the build prints it: the memory report's line).
   @param b     compile_bestiary() result
   @param size  sizes() result
   @return text
   """
   recs = sum(len(r) for r in b["habitat"]["records"]) if b["habitat"] else 0
   return (f"bestiary: entries {len(b['entries'])}, dexes {len(b['dexes'])}, parameters {len(b['params'])}, "
           f"areas {len(b['areas'])}, habitat records {recs}; ROM {size['rom']} B, RAM {size['ram']} B, "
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
         shown = "hidden" if b["habitat"]["hidden"][k] else ", ".join(describe_record(b, r) for r in recs) or "none"
         print(f"  {k + 1:3} {e['key']}: {shown}")
   if "--ids" in opts:
      write_if_changed(Path(opts["--ids"]), ids)
   if "--usage" in opts:
      usage.write_record(opts["--usage"], usage.game_of(opts["--usage"]), USAGE_SOURCE, bestiary_usage(b, size))
   print(f"{src.name}: {summary(b, size)}")
   return EXIT_OK


if __name__ == "__main__":
   sys.exit(main(sys.argv))
