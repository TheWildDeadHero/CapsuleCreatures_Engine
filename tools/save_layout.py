"""!The engine save image's sizes from a game's manifests (D-26 decision 1, package G2; versioned sections C6): the
same sections as capsule/save/save.h (src/save/save.cpp), worked out at build time and checked against the
platform's save medium, and the same bytes (image(): the studio's test saves, the tests' older-shape images).

Sections (most bytes; each section carries its own shape, so a save survives manifest changes: save.h):
  - Bag (G1: version 2): 1 (pocket count), then per pocket 2 (its slot count) and 6 per slot (the item's stable key
    and count, in place; written: up to its last filled slot);
  - Party: 7 (record hash: the layout's without its party size, C7; record bytes, count), then party_size records
    of the layout's record bytes;
  - Boxes (G3): 10 (record hash, record bytes, box count, box size, current box), a bit per slot (low bit first),
    then every slot's box part (G4a; the whole record without party roles; written: the used ones);
    absent without storage boxes;
  - Script: 1 (sub-bank count), then per non-empty sub-bank 7 (index, shape hash, bytes) and its bytes
    (tools/save_shape.py); absent without script storage;
  - Nursery (B2): 9 (record hash, record bytes, slots, used bits, result waiting), then per slot 5 (its level when
    left, its gained experience) and its record (written: the used ones), then the waiting result's record;
    absent without a nursery. A structure with several nurseries writes version 2: 7 (record hash, record bytes, the
    nurseries), 7 per nursery (its key, slots, used bits, result waiting), then nursery by nursery the same slots and
    result;
  - Clock (M6a K1): 18 (the economy seconds, the latest RTC time seen, the last Wait, the Wait offset, the flags;
    M6a K4, version 2: the last time events day);
    absent unless the world declares a clock (--world);
  - Plots (M6a K2): 2 (record count), then 10 per plot place (the planting time, the crop, the watering bits, the
    cycle, the stages planted ahead, the modifier); absent unless the world declares plots the engine keeps
    (--world; "storage": "game" keeps none);
  - Stats (G2): 1 (stat count), then 8 per statistic the engine holds (its key, FNV-1a 32 of "stat:NAME", and its
    value); absent unless the scripts manifest has stats without a variable (--scripts);
  - Dex (G3): 2 (entry count), then the seen set and the caught set (one bit per entry, rounded up to bytes each);
    absent unless the project declares a dex (--dex N: project.json "dex": {"entries": N}).
  - Bestiary (D-45): 3 (entry count, save parameter count), 5 per save parameter (its key, its width byte), then
    each save parameter's value per entry (tools/bestiary_compiler.py save_section_bytes(), save_payload());
    absent unless the project's bestiary declares save parameters (--bestiary bestiary.json).
The image adds a 32-byte header and 12 bytes per section in its table (G2: format version 3, up to 12 sections;
version 2 images, up to 8, still read).

Media (C6, review4 finding 4): "gba" is the cartridge's 64 KB flash (4 KB sectors, each copy whole sectors),
"gba_sram" its 32 KB SRAM (byte units; CMake CAPSULE_GBA_SAVE_SRAM), every other platform its max_save_bytes in
byte units. The medium must keep two copies (a write cut short then leaves the older one), unless the game opts in
to one (project.json "save": {"single_copy": true}, --single-copy).

Copies (C7, final review): copy k lies at k * slot_bytes(), the medium split in MAX_COPIES slots of whole erase units,
so where a copy lies depends on the medium alone (an image of another size, written by an older build, is still
found). An image larger than its slot holds one copy (the whole medium): a build error unless --single-copy.

Script save shapes (C7): with --scripts, a game that keeps a save history must have recorded every non-empty
sub-bank's shape (tools/save_shape.py unrecorded()); the build fails otherwise.

Usage:
  save_layout.py battle.json [--scripts scripts.json] [--world world.json] [--dex N] [--bestiary bestiary.json]
                 [--platform P] [--single-copy] [--out report.txt]
prints (and writes) the report; exit status 1 when the image is over the medium, the medium keeps fewer than two
copies without --single-copy, a script save shape is not recorded in the game's save history, or a manifest is
invalid.
"""
from __future__ import annotations

import json
import sys
from collections.abc import Mapping, Sequence
from pathlib import Path
from typing import Any

sys.path.insert(0, str(Path(__file__).resolve().parent))
import battle_compiler as bc  # noqa: E402
import bestiary_compiler  # noqa: E402
import build_settings  # noqa: E402
import save_shape  # noqa: E402

## Header bytes (capsule::save::kHeaderBytes).
HEADER_BYTES = 32
## Bytes per section table entry (kSectionEntryBytes).
SECTION_ENTRY_BYTES = 12
## Bag: bytes of the pocket count (kBagHeadBytes; G1: version 2).
BAG_HEAD_BYTES = 1
## Bag: bytes of each pocket's slot count (kBagPocketBytes).
BAG_POCKET_BYTES = 2
## Bag: bytes per slot (kBagEntryBytes: item key 4, count 2).
BAG_ENTRY_BYTES = 6
## Bag version 1: bytes of the entry count (older images; bag_entries_payload()).
BAG_ENTRIES_HEAD_BYTES = 2
## The Bag section's version 1 (entries by item key; older images still load).
BAG_VERSION_ENTRIES = 1
## Party: bytes before the records (kPartyHeadBytes: record hash 4 (C7: the layout's record_hash, no party
## size), record bytes 2, count 1).
PARTY_HEAD_BYTES = 7
## Boxes: bytes before the used bits (kBoxesHeadBytes: record hash 4, record bytes 2, box count 1, box size 2,
## current box 1).
BOXES_HEAD_BYTES = 10
## Script: bytes of the sub-bank count (kScriptHeadBytes).
SCRIPT_HEAD_BYTES = 1
## Nursery (B2): the record hash (4), record bytes (2), slots, used bits, result waiting (capsule::save::
## kNurseryHeadBytes).
NURSERY_HEAD_BYTES = 9
## Several nurseries: the record hash (4), record bytes (2), their count (kNurseriesHeadBytes).
NURSERIES_HEAD_BYTES = 7
## Several nurseries: per nursery its key (4), slots, used bits, result waiting (kNurseryEntryBytes).
NURSERY_ENTRY_BYTES = 7
## The Nursery section's version with several nurseries (kNurseryVersionSeveral).
NURSERY_VERSION_SEVERAL = 2
## Nursery: per used slot its level (1) and gained experience (4) before its record (kNurserySlotBytes).
NURSERY_SLOT_BYTES = 5
## Script: bytes before each sub-bank's storage (kSubBankHeadBytes: index 1, hash 4, bytes 2).
SUB_BANK_HEAD_BYTES = 7
## Bits per byte of the storage's used bits (capsule::storage::kUsedBitsPerByte).
USED_BITS_PER_BYTE = 8
## Section names in id order (capsule::save::Section).
SECTIONS = ("bag", "party", "boxes", "script", "nursery", "game", "clock", "plots", "stats", "dex", "bestiary",
            "contacts")
## Each section's version (src/save/save.cpp k*Version).
SECTION_VERSIONS = {"bag": 2, "party": 1, "boxes": 1, "script": 1, "nursery": 1, "game": 1, "clock": 2, "plots": 1,
                    "stats": 1, "dex": 1, "bestiary": 1, "contacts": 1}
## M6a K1: the Clock section's bytes (capsule::save::kClockBytes).
CLOCK_BYTES = 18
## M6a K2: the Plots section's head (capsule::save::kPlotsHeadBytes: the record count).
PLOTS_HEAD_BYTES = 2
## M6a K2: a plot record's bytes in the image (capsule::plots::kRecordBytes).
PLOT_RECORD_BYTES = 10
## M6a K2: the plots' storage that keeps no engine records (world.json "plots" "storage").
PLOTS_GAME_STORAGE = "game"
## G2: the Stats section's head (capsule::save::kStatsHeadBytes: the stat count).
STATS_HEAD_BYTES = 1
## G2: bytes per statistic (kStatEntryBytes: its key 4, its value 4).
STAT_ENTRY_BYTES = 8
## G3: the Dex section's head (capsule::save::kDexHeadBytes: the entry count).
DEX_HEAD_BYTES = 2
## G3: its sets (kDexSets: seen, caught).
DEX_SETS = 2
## G3: entries per byte of a set (capsule::dex::kBitsPerByte).
DEX_BITS_PER_BYTE = 8
## Contacts: the record hash (4), record bytes (2), list count (1) (capsule::save::kContactsHeadBytes).
CONTACTS_HEAD_BYTES = 7
## Contacts: per list its key (4) and its contacts (1) (kContactListBytes).
CONTACT_LIST_BYTES = 5
## Contacts: per contact its calls, rest and steps (2 each), state, told (1 each) and method key (4), before its record
## (kContactBytes).
CONTACT_BYTES = 12
## A contact's states in capsule::call::State order.
CONTACT_STATES = ("idle", "coming", "arrived")
## N3: the Game section's head: the game's version of its block (2) and its bytes (4).
GAME_HEAD_BYTES = 6
## Copies the medium keeps at most.
MAX_COPIES = 2
## A variable's shape entry without a range (save_shape.var_entry(): name, offset, width, signed).
VAR_ENTRY_PLAIN = ("name", "offset", "width", "signed")
## Copies a game needs unless it opts in to one.
REQUIRED_COPIES = 2
## Save media by save platform: (the engine platform it compiles for, bytes, erase unit).
SAVE_MEDIA = {"gba": ("gba", 0x10000, 0x1000), "gba_sram": ("gba", 0x8000, 1)}
## Command-line words of an option with a value (the flag and its value).
OPTION_WORDS = 2
## Exit status of a command line that is not understood.
EXIT_USAGE = 2
## Exit status of an image over its budget, too few copies, or an invalid manifest.
EXIT_FAILED = 1


def compile_scripts(scripts: str | Path) -> Any:
   """!The scripts manifest compiled.
   @param scripts  the scripts manifest (capsule.scripts/1)
   @return the script_compiler.Compiler
   @throws bc.ManifestError when the scripts do not compile
   """
   import script_compiler as sc
   comp = sc.compile_file(scripts)
   if comp.errors():
      raise bc.ManifestError(f"{scripts}: the scripts do not compile ({comp.errors()[0].message})")
   return comp


def script_banks(scripts: str | Path | None) -> list[dict[str, Any]]:
   """!The scripts manifest's sub-banks (tools/save_shape.py shapes()).
   @param scripts  the scripts manifest (capsule.scripts/1), or None
   @return the sub-banks ([] without scripts)
   @throws bc.ManifestError when the scripts do not compile
   """
   if scripts is None:
      return []
   return save_shape.shapes(compile_scripts(scripts))


def slot_bytes(budget: int, unit: int) -> int:
   """!Bytes of one copy's slot (C7; capsule::save slot_bytes()): the medium split in MAX_COPIES whole erase units.
   @param budget  the medium's bytes
   @param unit    its erase unit
   @return bytes (copy k lies at k times them)
   """
   return budget // MAX_COPIES // unit * unit


def copies_of(size: int, budget: int, unit: int) -> int:
   """!Copies a medium keeps of an image (capsule::save::copy_count()).
   @param size    the image's most bytes
   @param budget  the medium's bytes
   @param unit    its erase unit
   @return MAX_COPIES when the image fits its slot, 1 when it fits the medium, else 0
   """
   need = (size + unit - 1) // unit * unit
   slot = slot_bytes(budget, unit)
   if slot and need <= slot:
      return MAX_COPIES
   return 1 if need <= budget else 0


def script_bytes(banks: Sequence[Mapping[str, Any]]) -> int:
   """!The Script section's size.
   @param banks  script_banks() result
   @return bytes (0 without script storage)
   """
   n = sum(SUB_BANK_HEAD_BYTES + b["bytes"] for b in banks if b["bytes"])
   return SCRIPT_HEAD_BYTES + n if n else 0


def sections_of(compiled: Mapping[str, Any], banks: Sequence[Mapping[str, Any]] = (),
                game_bytes: int = 0, clock: bool = False, plots: int = 0, stats: int = 0,
                dex: int = 0, bestiary: int = 0) -> dict[str, int]:
   """!The most bytes of each section of a compiled battle and its scripts.
   @param compiled    bc.compile_battle() result
   @param banks       script_banks() result
   @param game_bytes  N3: the game's block (capsule::save::game_block_bytes()), 0 without one
   @param clock       M6a K1: the world declares a clock
   @param plots       M6a K2: the world's plot places the engine keeps records for (0: none)
   @param stats       G2: the statistics the engine holds (held_stats(); 0: none)
   @param dex         G3: the project's dex entries (0: none)
   @param bestiary    D-45: the bestiary's save section bytes (bestiary_compiler.save_section_bytes(); 0: none)
   @return {section: bytes} in id order (0: no such section; "game" only with a game block, "clock" only with a
           clock, "plots" only with engine plot records, "stats" only with held statistics, "dex" only with a
           dex, "bestiary" only with save parameters, "contacts" only with contact lists)
   """
   inv = compiled["inventory"]
   lay = compiled["layout"]
   out = {"bag": BAG_HEAD_BYTES + len(inv.get("pockets", ())) * BAG_POCKET_BYTES + inv["slot_count"] * BAG_ENTRY_BYTES,
          "party": PARTY_HEAD_BYTES + lay["party_size"] * lay["bytes"],
          "boxes": boxes_bytes(compiled),
          "script": script_bytes(banks),
          "nursery": nursery_bytes(compiled)}
   if game_bytes:
      out["game"] = GAME_HEAD_BYTES + game_bytes
   if clock:
      out["clock"] = CLOCK_BYTES
   if plots:
      out["plots"] = PLOTS_HEAD_BYTES + plots * PLOT_RECORD_BYTES
   if stats:
      out["stats"] = STATS_HEAD_BYTES + stats * STAT_ENTRY_BYTES
   if dex:
      out["dex"] = DEX_HEAD_BYTES + DEX_SETS * dex_set_bytes(dex)
   if bestiary:
      out["bestiary"] = bestiary
   if compiled.get("calls"):
      out["contacts"] = contacts_bytes(compiled)
   return out


def dex_set_bytes(entries: int) -> int:
   """!G3: the bytes one dex set takes (capsule::dex::set_bytes()).
   @param entries  the dex's entries
   @return its bytes
   """
   return (entries + DEX_BITS_PER_BYTE - 1) // DEX_BITS_PER_BYTE


def held_stats(comp: Any) -> list[int]:
   """!G2: the save keys of the statistics the engine holds (a compiled scripts manifest's stats without a variable).
   @param comp  compile_scripts() result, or None
   @return their keys in the manifest's order
   """
   return [key for key, _most, flags in getattr(comp, "stat_table", []) if flags & STAT_HELD]


def world_has_clock(world: str | Path | None) -> bool:
   """!M6a K1: whether a world manifest declares a clock (its save then has the Clock section).
   @param world  world.json, or None
   @return true when it has a "clock"
   @throws OSError, json.JSONDecodeError for an unreadable manifest
   """
   if world is None:
      return False
   return "clock" in json.loads(Path(world).read_text(encoding="utf-8"))


def world_plot_places(world: str | Path | None) -> int:
   """!M6a K2: the plot places a world manifest declares records for (its save then has the Plots section).
   @param world  world.json, or None
   @return places (0: no plots, or "storage": "game")
   @throws OSError, json.JSONDecodeError for an unreadable manifest
   """
   if world is None:
      return 0
   plots = json.loads(Path(world).read_text(encoding="utf-8")).get("plots")
   if not isinstance(plots, dict) or plots.get("storage") == PLOTS_GAME_STORAGE:
      return 0
   places = plots.get("places", [])
   return len(places) if isinstance(places, list) else 0


def nursery_bytes(compiled: Mapping[str, Any]) -> int:
   """!The Nursery section's most bytes (B2): its head, every nursery's slots (level, experience, record) and result's
   record; 0 without a nursery.
   @param compiled  bc.compile_battle() result
   @return bytes
   """
   nurseries = compiled["combine"].get("nurseries") or []
   if not nurseries:
      return 0
   size = compiled["layout"]["bytes"]
   head = NURSERY_HEAD_BYTES if len(nurseries) == 1 else NURSERIES_HEAD_BYTES + len(nurseries) * NURSERY_ENTRY_BYTES
   return head + sum(n["slots"] * (NURSERY_SLOT_BYTES + size) + size for n in nurseries)


def contacts_bytes(compiled: Mapping[str, Any]) -> int:
   """!The Contacts section's most bytes: its head, the lists, then every place's contact with its record.
   @param compiled  bc.compile_battle() result
   @return bytes (0 without contact lists)
   """
   calls = compiled.get("calls")
   if not calls:
      return 0
   return CONTACTS_HEAD_BYTES + len(calls["lists"]) * CONTACT_LIST_BYTES + \
      calls["contacts"] * (CONTACT_BYTES + compiled["layout"]["bytes"])


def boxes_bytes(compiled: Mapping[str, Any]) -> int:
   """!The Boxes section's most bytes (G3): its head, the used bits, every slot's record; 0 without boxes.
   @param compiled  bc.compile_battle() result
   @return bytes
   """
   st = compiled.get("storage") or {"slots": 0}
   slots = st["slots"]
   if slots == 0:
      return 0
   return BOXES_HEAD_BYTES + bc.box_used_bytes(slots) + slots * compiled["layout"]["box_bytes"]


def image_bytes(sections: Mapping[str, int]) -> int:
   """!The whole image's most bytes.
   @param sections  sections_of() result
   @return bytes (header, table, sections)
   """
   return HEADER_BYTES + sum(SECTION_ENTRY_BYTES + size for size in sections.values() if size)


def medium(platform: str) -> tuple[str, int, int]:
   """!A save platform's medium.
   @param platform  "gba", "gba_sram" or a build_settings platform
   @return (engine platform, bytes, erase unit)
   @throws build_settings.SettingsError for an unknown platform
   """
   if platform in SAVE_MEDIA:
      return SAVE_MEDIA[platform]
   return platform, build_settings.platform_limits(platform)["max_save_bytes"], 1


def layout(battle: str | Path, scripts: str | Path | None = None, platform: str | None = None,
           single_copy: bool = False, world: str | Path | None = None, dex: int = 0,
           bestiary: str | Path | None = None) -> dict[str, Any]:
   """!The save image of a game for one save platform.
   @param battle       the battle manifest
   @param scripts      the scripts manifest, or None
   @param platform     a save platform (medium(); None: the GBA's flash)
   @param single_copy  the game opts in to one copy
   @param world        M6a K1: the world manifest (its clock; M6a K2: its plots), or None
   @param dex          G3: the project's dex entries (0: none)
   @param bestiary     D-45: the project's bestiary manifest (its save parameters), or None
   @return {"sections": {name: bytes}, "image": bytes, "budget": the medium's bytes, "unit": its erase unit,
           "slot": a copy's slot, "copies": copies it holds, "platform": name, "single_copy", "unrecorded": the
           script sub-banks whose save shape the game's save history lacks (C7), "ok": the image fits, enough
           copies do and every shape is recorded}
   @throws bc.ManifestError for an invalid manifest (bestiary_compiler.ManifestError for an invalid bestiary)
   """
   name = platform or build_settings.DEFAULT_PLATFORM
   engine, budget, unit = medium(name)
   compiled = bc.compile_battle(battle, platform=engine, scripts=scripts)
   comp = compile_scripts(scripts) if scripts is not None else None
   banks = save_shape.shapes(comp) if comp is not None else []
   unrecorded = save_shape.unrecorded(comp, comp.save_history) if comp is not None else []
   sections = sections_of(compiled, banks, clock=world_has_clock(world), plots=world_plot_places(world),
                          stats=len(held_stats(comp)), dex=dex,
                          bestiary=bestiary_compiler.save_section_bytes(bestiary_compiler.save_layout(bestiary))
                          if bestiary is not None else 0)
   size = image_bytes(sections)
   copies = copies_of(size, budget, unit)
   needed = 1 if single_copy else REQUIRED_COPIES
   return {"sections": sections, "image": size, "budget": budget, "unit": unit, "slot": slot_bytes(budget, unit),
           "copies": copies, "platform": name, "single_copy": single_copy, "unrecorded": unrecorded,
           "ok": size <= budget and copies >= needed and not unrecorded}


## "CCSV" as the header's first word (capsule::save::kMagic).
MAGIC = 0x56534343
## Image format version (kVersion; G2: up to 12 sections).
VERSION = 3
## G2: the version before (kVersionEightSections: up to 8 sections; such images still read).
VERSION_EIGHT_SECTIONS = 2
## G2: capsule::script::kStatHeld (a stat the engine holds).
STAT_HELD = 1
## Offset of the header's checksum field (the one header field its checksum leaves out).
CHECKSUM_OFFSET = 16
## Bytes of the checksum field.
CHECKSUM_BYTES = 4
## Reserved header bytes after the section count.
HEADER_RESERVED_BYTE = 1
## Reserved header bytes after the checksum.
HEADER_RESERVED_TAIL = 12
## Reserved bytes of a section table entry after its id and version.
ENTRY_RESERVED = 2
## FNV-1a 32 offset basis and prime (capsule::monster::kFnvOffsetBasis / kFnvPrime).
FNV_BASIS = 0x811C9DC5
## FNV-1a 32 prime.
FNV_PRIME = 0x01000193
## 32-bit mask.
U32_MASK = 0xFFFFFFFF
## Bytes of a 16-bit little-endian value.
U16_BYTES = 2
## Bytes of a 32-bit little-endian value.
U32_BYTES = 4


def fnv(data: bytes, h: int = FNV_BASIS) -> int:
   """!FNV-1a 32 of bytes.
   @param data  bytes
   @param h     hash so far
   @return the hash
   """
   for b in data:
      h = ((h ^ b) * FNV_PRIME) & U32_MASK
   return h


def u16(v: int) -> bytes:
   """!A 16-bit little-endian value.
   @param v  value
   @return 2 bytes
   """
   return v.to_bytes(U16_BYTES, "little")


def u32(v: int) -> bytes:
   """!A 32-bit little-endian value.
   @param v  value
   @return 4 bytes
   """
   return v.to_bytes(U32_BYTES, "little")


def pocket_order(compiled: Mapping[str, Any], pocket: int, slots: Sequence[tuple[int, int]]) -> list[tuple[int, int]]:
   """!A pocket's slots in the order the engine keeps them (capsule::inventory::add() and sort()): as given for
   "added", by item id for "index", by display name's codes (then id) for "name".
   @param compiled  bc.compile_battle() result
   @param pocket    pocket index
   @param slots     [(item id, count)]
   @return the ordered slots
   """
   rule = compiled["inventory"]["pockets"][pocket]["sort"]
   if rule == "index":
      return sorted(slots, key=lambda s: s[0])
   if rule == "name":
      return sorted(slots, key=lambda s: (compiled["items"][s[0]]["name"], s[0]))
   return list(slots)


def bag_payload(compiled: Mapping[str, Any], bag: Mapping[int, Sequence[tuple[int, int]]]) -> bytes:
   """!The Bag section (version 2, G1): per pocket its slots as they are, item key and count (key 0 for an empty
   slot a pocket keeps), its trailing empty slots left out; a pocket that closes up ordered by pocket_order().
   @param compiled  bc.compile_battle() result
   @param bag       {pocket index: [(item id, count)]} (item 0: an empty slot, in a pocket keeping them)
   @return the bytes
   """
   inv = compiled["inventory"]
   items = inv["items"]
   out = bytes([len(inv["pockets"])])
   for k, pocket in enumerate(inv["pockets"]):
      slots = list(bag.get(k, []))
      if pocket.get("close_up", True):
         slots = pocket_order(compiled, k, slots)
      while slots and slots[-1][0] == 0:
         slots.pop()
      out += u16(len(slots)) + b"".join(u32(items[i]["save_key"] if i else 0) + u16(n) for i, n in slots)
   return out


def bag_entries_payload(compiled: Mapping[str, Any], bag: Mapping[int, Sequence[tuple[int, int]]]) -> bytes:
   """!The Bag section as older builds wrote it (version 1: the entries pocket by pocket, each pocket ordered by
   pocket_order(), as item key and count); assemble() with versions={"bag": BAG_VERSION_ENTRIES}.
   @param compiled  bc.compile_battle() result
   @param bag       {pocket index: [(item id, count)]}
   @return the bytes
   """
   items = compiled["inventory"]["items"]
   entries = []
   for k in range(len(compiled["inventory"]["pockets"])):
      entries += pocket_order(compiled, k, bag.get(k, []))
   return u16(len(entries)) + b"".join(u32(items[i]["save_key"]) + u16(n) for i, n in entries)


def party_payload(compiled: Mapping[str, Any], party: Sequence[bytes]) -> bytes:
   """!The Party section.
   @param compiled  bc.compile_battle() result
   @param party     the members' records (the layout's record size; shorter is zero-padded)
   @return the bytes
   @throws bc.ManifestError for more members than the party holds
   """
   lay = compiled["layout"]
   if len(party) > lay["party_size"]:
      raise bc.ManifestError(f"{len(party)} party members: the party holds {lay['party_size']}")
   size = lay["bytes"]
   recs = b"".join(bytes(r[:size]) + bytes(size - min(size, len(r))) for r in party)
   return u32(lay["record_hash"]) + u16(size) + bytes([len(party)]) + recs


def boxes_payload(compiled: Mapping[str, Any], boxes: Mapping[int, bytes], current: int) -> bytes:
   """!The Boxes section's bytes (G3): the geometry, the used bits, the used slots' records in slot order.
   @param compiled  bc.compile_battle() result
   @param boxes     {storage slot: record bytes (the layout's box part, G4a; shorter is zero-padded)}
   @param current   the current box
   @return the bytes (empty without boxes)
   @throws bc.ManifestError for a slot past the boxes
   """
   st = compiled.get("storage") or {"slots": 0}
   slots = st["slots"]
   if slots == 0:
      return b""
   lay = compiled["layout"]
   size = lay["box_bytes"]   # G4a: a slot keeps the box part
   used = bytearray(bc.box_used_bytes(slots))
   for slot in boxes:
      if not 0 <= slot < slots:
         raise bc.ManifestError(f"storage slot {slot}: the boxes have {slots} slots")
      used[slot // USED_BITS_PER_BYTE] |= 1 << (slot % USED_BITS_PER_BYTE)
   recs = b"".join(bytes(boxes[s][:size]) + bytes(size - min(size, len(boxes[s]))) for s in sorted(boxes))
   head = u32(lay["record_hash"]) + u16(size) + bytes([st["box_count"]]) + u16(st["box_size"]) + bytes([current])
   return head + bytes(used) + recs


def nursery_payload(compiled: Mapping[str, Any], slots: Mapping[int, tuple[int, int, bytes]],
                    result: bytes | None = None,
                    others: Mapping[int, tuple[Mapping[int, tuple[int, int, bytes]], bytes | None]] | None = None
                    ) -> bytes:
   """!The Nursery section's bytes (B2): the head, each held slot's level, gained experience and record in slot
   order, then the waiting result's record; with several nurseries every one's head first.
   @param compiled  bc.compile_battle() result
   @param slots     the first nursery's {nursery slot: (level when left, experience gained, record bytes)}
   @param result    its waiting result's record bytes, or None
   @param others    {nursery index: (slots, result)} of the nurseries after the first, or None: empty
   @return the bytes (empty without a nursery)
   @throws bc.ManifestError for a nursery or a slot past the structure's
   """
   nurseries = compiled["combine"].get("nurseries") or []
   if not nurseries:
      return b""
   lay = compiled["layout"]
   size = lay["bytes"]
   held = {**(others or {}), 0: (slots, result)}
   for k in held:
      if not 0 <= k < len(nurseries):
         raise bc.ManifestError(f"nursery {k}: the structure has {len(nurseries)}")
   heads = b""
   body = b""
   for k, n in enumerate(nurseries):
      own, waiting = held.get(k, ({}, None))
      used = 0
      for slot in sorted(own):
         if not 0 <= slot < n["slots"]:
            raise bc.ManifestError(f"nursery slot {slot}: the nursery has {n['slots']} slots")
         level, gained, rec = own[slot]
         used |= 1 << slot
         body += bytes([level]) + u32(gained) + bytes(rec[:size]) + bytes(size - min(size, len(rec)))
      if waiting is not None:
         body += bytes(waiting[:size]) + bytes(size - min(size, len(waiting)))
      key = u32(n["key"]) if len(nurseries) > 1 else b""
      heads += key + bytes([n["slots"], used, 0 if waiting is None else 1])
   count = bytes([len(nurseries)]) if len(nurseries) > 1 else b""
   return u32(lay["record_hash"]) + u16(size) + count + heads + body


def contacts_payload(compiled: Mapping[str, Any], contacts: Mapping[str, Sequence[Mapping[str, Any]]] | None = None
                     ) -> bytes:
   """!The Contacts section's bytes: the head, each list's key and contacts, then every contact with its record.
   @param compiled  bc.compile_battle() result
   @param contacts  {contact list name: [{"record": bytes, "calls", "rest", "steps" (default 0), "state" (a
                    CONTACT_STATES name, default idle), "method" (a call method's name, default none)}]}, or None: empty
   @return the bytes (empty without contact lists)
   @throws bc.ManifestError for a list or method the structure does not have, or more contacts than a list holds
   """
   calls = compiled.get("calls")
   if not calls:
      return b""
   lay = compiled["layout"]
   size = lay["bytes"]
   for name in contacts or {}:
      bc.call_entry_of(compiled, bc.CALL_LISTS_KEY, name)
   heads = b""
   body = b""
   for one in calls["lists"]:
      held = (contacts or {}).get(one["name"], [])
      if len(held) > one["capacity"]:
         raise bc.ManifestError(f"contact list {one['name']}: {len(held)} contacts (it holds {one['capacity']})")
      heads += u32(one["key"]) + bytes([len(held)])
      for c in held:
         method = c.get("method")
         key = 0 if method is None else bc.call_entry_of(compiled, bc.CALL_METHODS_KEY, method)["key"]
         rec = bytes(c["record"][:size])
         body += u16(c.get("calls", 0)) + u16(c.get("rest", 0)) + u16(c.get("steps", 0))
         body += bytes([CONTACT_STATES.index(c.get("state", CONTACT_STATES[0])), 0]) + u32(key)
         body += rec + bytes(size - len(rec))
   return u32(lay["record_hash"]) + u16(size) + bytes([len(calls["lists"])]) + heads + body


def section_version(compiled: Mapping[str, Any], name: str) -> int:
   """!The version a build writes of a section (capsule::save version_of()).
   @param compiled  bc.compile_battle() result
   @param name      a SECTIONS name
   @return its version
   """
   if name == "nursery" and len(compiled["combine"].get("nurseries") or []) > 1:
      return NURSERY_VERSION_SEVERAL
   return SECTION_VERSIONS[name]


def script_payload(banks: Sequence[Mapping[str, Any]], data: Mapping[str, bytes] | None = None) -> bytes:
   """!The Script section: every non-empty sub-bank with its shape hash.
   @param banks  script_banks() result
   @param data   {sub-bank label: its bytes} (others zero), or None: all zero
   @return the bytes (empty without script storage)
   """
   parts = []
   for k, b in enumerate(banks):
      if not b["bytes"]:
         continue
      raw = bytes((data or {}).get(b["bank"], b""))[:b["bytes"]]
      parts.append(bytes([k]) + u32(b["hash"]) + u16(b["bytes"]) + raw + bytes(b["bytes"] - len(raw)))
   return bytes([len(parts)]) + b"".join(parts) if parts else b""


def script_values(banks: Sequence[Mapping[str, Any]], values: Mapping[str, int]) -> dict[str, bytes]:
   """!Variables' values as their sub-banks' bytes (F3: a test save's step effect counters), little-endian at their
   offsets as the script VM stores them; each value clamped to its variable's range.
   @param banks   script_banks() result
   @param values  {variable name: value}
   @return {sub-bank label: its bytes} for script_payload()'s data
   @throws KeyError for a name no variables' sub-bank holds
   """
   out: dict[str, bytearray] = {}
   left = dict(values)
   for b in banks:
      if b["kind"] != save_shape.VARS:
         continue
      for entry in b["entries"]:
         # [name, offset, width, signed] and, for a variable with its own range, [lo, hi] after them
         plain = len(VAR_ENTRY_PLAIN)
         name, offset, width, signed = entry[:plain]
         if name not in left:
            continue
         lo, hi = entry[plain:] if len(entry) > plain else save_shape.default_range(width)
         value = max(lo, min(hi, int(left.pop(name))))
         raw = out.setdefault(b["bank"], bytearray(b["bytes"]))
         raw[offset:offset + width] = value.to_bytes(width, "little", signed=bool(signed))
   if left:
      raise KeyError(f"no script variable {', '.join(sorted(left))}")
   return {k: bytes(v) for k, v in out.items()}


def stats_payload(values: Sequence[tuple[int, int]]) -> bytes:
   """!G2: the Stats section: the held statistics' keys and values.
   @param values  (key, value) per held stat, in the manifest's order (held_stats() keys)
   @return the bytes (empty without stats: no section)
   """
   return bytes([len(values)]) + b"".join(u32(k) + u32(v) for k, v in values) if values else b""


def dex_payload(entries: int, seen: Sequence[int], caught: Sequence[int]) -> bytes:
   """!G3: the Dex section: the entry count, then the seen and caught sets.
   @param entries  the dex's entries
   @param seen     the entries seen (1 to entries)
   @param caught   the entries caught
   @return the bytes
   """
   out = u16(entries)
   for marked in (seen, caught):
      bits = bytearray(dex_set_bytes(entries))
      for e in marked:
         bits[(e - 1) // DEX_BITS_PER_BYTE] |= 1 << ((e - 1) % DEX_BITS_PER_BYTE)
      out += bytes(bits)
   return out


def game_payload(block: bytes, version: int) -> bytes:
   """!N3: the Game section: the game's version of its block, its size and its bytes.
   @param block    the game's block
   @param version  its layout version
   @return the bytes (empty for an empty block: no section)
   """
   return u16(version) + u32(len(block)) + block if block else b""


def assemble(payloads: Mapping[str, bytes], sequence: int = 1, versions: Mapping[str, int] | None = None,
             format_version: int = VERSION) -> bytes:
   """!One copy of an image from its section bytes (an empty payload: no such section).
   @param payloads        {section name: bytes}, in any order (written in id order)
   @param sequence        the image's sequence number
   @param versions        {section name: version} where a payload is an older version's (G1: an older build's bag,
                          bag_entries_payload()), or None: this build's (SECTION_VERSIONS)
   @param format_version  the image's format version (G2: VERSION_EIGHT_SECTIONS for an older build's image)
   @return the bytes
   """
   present = [(k, name) for k, name in enumerate(SECTIONS) if payloads.get(name)]
   chosen = {**SECTION_VERSIONS, **(versions or {})}
   table = b"".join(bytes([k, chosen[name]]) + bytes(ENTRY_RESERVED) + u32(len(payloads[name])) +
                    u32(fnv(payloads[name])) for k, name in present)
   body = b"".join(payloads[name] for _k, name in present)
   head = u32(MAGIC) + u16(format_version) + bytes([len(present)]) + bytes(HEADER_RESERVED_BYTE) + u32(sequence)
   head += u32(len(table) + len(body))
   tail = bytes(HEADER_RESERVED_TAIL)
   checksum = fnv(table, fnv(tail, fnv(head)))
   return head + u32(checksum) + tail + table + body


def image(compiled: Mapping[str, Any], bag: Mapping[int, Sequence[tuple[int, int]]], sequence: int = 1,
          banks: Sequence[Mapping[str, Any]] = (), boxes: Mapping[int, bytes] | None = None, current_box: int = 0,
          party: Sequence[bytes] = (), values: Mapping[str, int] | None = None,
          nursery: Mapping[int, tuple[int, int, bytes]] | None = None, nursery_result: bytes | None = None,
          nurseries: Mapping[int, tuple[Mapping[int, tuple[int, int, bytes]], bytes | None]] | None = None,
          contacts: Mapping[str, Sequence[Mapping[str, Any]]] | None = None) -> bytes:
   """!One copy of the engine save image (capsule::save::write()) holding a bag, a party, the storage boxes and zero
   script banks: what a test save (the studio's Bag and Boxes pages) exports.
   @param compiled     bc.compile_battle() result
   @param bag          {pocket index: [(item id, count)]}
   @param sequence     the image's sequence number
   @param banks        the game's script sub-banks (script_banks(); written as zeros with their shape hashes)
   @param boxes        {storage slot: record bytes} (G3), or None: empty boxes
   @param current_box  the storage's current box
   @param party        the party's records
   @param values       {script variable name: value} written into the script banks (F3: step effect counters;
                       script_values()), or None: all zero
   @param nursery      the first nursery's {nursery slot: (level, gained, record bytes)} (B2), or None: empty
   @param nursery_result  its waiting result (B2: an egg's record), or None
   @param nurseries    the others' contents (nursery_payload() others), or None: empty
   @param contacts     the contact lists' contents (contacts_payload()), or None: empty
   @return the bytes
   """
   data = script_values(banks, values) if values else None
   return assemble({"bag": bag_payload(compiled, bag), "party": party_payload(compiled, party),
                    "boxes": boxes_payload(compiled, boxes or {}, current_box), "script": script_payload(banks, data),
                    "nursery": nursery_payload(compiled, nursery or {}, nursery_result, nurseries),
                    "contacts": contacts_payload(compiled, contacts)},
                   sequence, {"nursery": section_version(compiled, "nursery")})


def report(result: Mapping[str, Any], battle: str) -> str:
   """!The report text.
   @param result  layout() result
   @param battle  the battle manifest's name
   @return lines
   """
   lines = [f"save image of {battle} ({result['platform']}): {result['image']} B of {result['budget']} B "
            f"({result['copies']} copies{', single copy allowed' if result['single_copy'] else ''})"]
   lines += [f"  {name:7} {size} B" for name, size in result["sections"].items()]
   return "\n".join(lines) + "\n"


def main(argv: Sequence[str]) -> int:
   """!Command-line entry point; see the module docstring.
   @param argv  sys.argv
   @return process exit status
   """
   args = list(argv[1:])
   single = "--single-copy" in args
   if single:
      args.remove("--single-copy")
   opts: dict[str, str] = {}
   for flag in ("--scripts", "--platform", "--out", "--world", "--dex", "--bestiary"):
      if flag in args:
         i = args.index(flag)
         if i + 1 >= len(args):
            print(__doc__)
            return EXIT_USAGE
         opts[flag] = args[i + 1]
         del args[i:i + OPTION_WORDS]
   if len(args) != 1:
      print(__doc__)
      return EXIT_USAGE
   try:
      result = layout(args[0], opts.get("--scripts"), opts.get("--platform"), single, opts.get("--world"),
                      int(opts.get("--dex", "0")), opts.get("--bestiary"))
   except (ValueError, bc.ManifestError, bestiary_compiler.ManifestError, build_settings.SettingsError, OSError,
           json.JSONDecodeError) as e:
      print(f"error: {e}", file=sys.stderr)
      return EXIT_FAILED
   text = report(result, Path(args[0]).name)
   if "--out" in opts:
      Path(opts["--out"]).parent.mkdir(parents=True, exist_ok=True)
      Path(opts["--out"]).write_text(text, encoding="utf-8", newline="\n")
   print(text, end="")
   if result["image"] > result["budget"]:
      print(f"error: the save image is over the {result['platform']} medium", file=sys.stderr)
      return EXIT_FAILED
   if result["unrecorded"]:
      print(f"error: the save history lacks the save shape of {', '.join(result['unrecorded'])}: an older save of "
            f"this shape would find no remap once it changes. Record it (tools/save_shape.py record "
            f"{opts['--scripts']})", file=sys.stderr)
      return EXIT_FAILED
   if not result["ok"]:
      print(f"error: the {result['platform']} medium keeps {result['copies']} copy of the save image; a write cut "
            f"short would lose the save. Shrink the image (boxes, pockets) or opt in to one copy (project.json "
            f"\"save\": {{\"single_copy\": true}})", file=sys.stderr)
      return EXIT_FAILED
   return 0


if __name__ == "__main__":
   sys.exit(main(sys.argv))
