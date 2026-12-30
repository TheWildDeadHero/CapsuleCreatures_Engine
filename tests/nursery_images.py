"""!Save images whose Nursery section another build wrote, as a C++ header (tests/nursery_save_tests.cpp): sections of
one nursery and of several, in another order, with more slots or with nurseries this build does not have.

    nursery_images.py <battle.json> <out.h>

The sections are laid out here byte by byte (capsule/save/save.h Nursery), not by tools/save_layout.py, so a mistake
there does not hide one in the engine. A record is one byte repeated (the engine moves records without reading them).
"""
from __future__ import annotations

import sys
from pathlib import Path
from typing import Any, NamedTuple

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))
import battle_compiler as bc  # noqa: E402
import save_layout as sl  # noqa: E402
from battlec.layout import name_hash  # noqa: E402
from battlec.nursery import NURSERY_KEY_PREFIX  # noqa: E402

## The versions of the Nursery section: one nursery, several.
ONE, SEVERAL = 1, 2
## Bytes of a line of the arrays.
ROW = 16
## Slots no build's nursery has.
MANY_SLOTS = 8


class Home(NamedTuple):
   """!A nursery of an image."""

   ## Its name.
   name: str
   ## Its slots.
   slots: int
   ## {slot: record byte}; the level is 1 more than the byte, the experience gained 1000 times it.
   held: dict[int, int]
   ## The waiting result's record byte, or None.
   result: int | None = None


class Case(NamedTuple):
   """!An image and what a build makes of it."""

   ## What it is.
   name: str
   ## The section's version.
   version: int
   ## Its nurseries.
   homes: list[Home]
   ## {(nursery, slot): record byte} after loading, or None: refused.
   held: dict[tuple[int, int], int] | None = None
   ## {nursery: the waiting result's record byte} after loading.
   results: dict[int, int] = {}
   ## Records (and results) counted as moved.
   moved: int = 0


def section(case: Case, compiled: dict[str, Any]) -> bytes:
   """!A case's Nursery section.
   @param case      the case
   @param compiled  bc.compile_battle() result
   @return its bytes
   """
   lay = compiled["layout"]
   out = sl.u32(lay["record_hash"]) + sl.u16(lay["bytes"])
   if case.version == SEVERAL:
      out += bytes([len(case.homes)])
   for h in case.homes:
      if case.version == SEVERAL:
         out += sl.u32(name_hash(NURSERY_KEY_PREFIX + h.name))
      out += bytes([h.slots, sum(1 << s for s in h.held), int(h.result is not None)])
   for h in case.homes:
      for slot in sorted(h.held):
         out += bytes([h.held[slot] + 1]) + sl.u32(h.held[slot] * 1000) + bytes([h.held[slot]]) * lay["bytes"]
      if h.result is not None:
         out += bytes([h.result]) * lay["bytes"]
   return out


def cases_of_several() -> list[Case]:
   """!The cases of tests/data/combine_nurseries: meadow (3 slots), farm (2), pond (2).
   @return them
   """
   return [
      Case("one nursery", ONE, [Home("", 3, {0: 10, 2: 12}, 20)], {(0, 0): 10, (0, 2): 12}, {0: 20}),
      Case("one nursery, more slots", ONE, [Home("", 4, {0: 10, 1: 11, 3: 13})],
           {(0, 0): 10, (0, 1): 11, (0, 2): 13}, moved=1),
      Case("one nursery, past the first one", ONE, [Home("", 5, {0: 1, 1: 2, 2: 3, 3: 4, 4: 5})],
           {(0, 0): 1, (0, 1): 2, (0, 2): 3, (1, 0): 4, (1, 1): 5}, moved=2),
      Case("another order", SEVERAL, [Home("pond", 2, {1: 7}, 21), Home("meadow", 3, {0: 8}), Home("farm", 2, {}, 22)],
           {(2, 1): 7, (0, 0): 8}, {2: 21, 1: 22}),
      # the farm's record keeps its slot although the attic's come first; the attic's result waits in the first
      # nursery without one
      Case("a nursery that is gone", SEVERAL,
           [Home("attic", 2, {0: 30, 1: 31}, 23), Home("meadow", 3, {0: 1, 1: 2, 2: 3}, 24), Home("farm", 2, {0: 4})],
           {(0, 0): 1, (0, 1): 2, (0, 2): 3, (1, 0): 4, (1, 1): 30, (2, 0): 31}, {0: 24, 1: 23}, 3),
      Case("too many records", ONE, [Home("", MANY_SLOTS, {k: k for k in range(MANY_SLOTS)})]),
      Case("too many results", SEVERAL, [Home(n, 2, {}, 1) for n in ("meadow", "farm", "pond", "attic")]),
      Case("too many nurseries", SEVERAL, [Home(f"n{k}", 1, {}) for k in range(9)]),
      Case("too many slots", ONE, [Home("", 9, {})]),
   ]


def cases_of_one() -> list[Case]:
   """!The cases of tests/data/combine: one nursery of 3 slots.
   @return them
   """
   return [
      Case("one nursery", ONE, [Home("", 3, {1: 5}, 6)], {(0, 1): 5}, {0: 6}),
      Case("several nurseries", SEVERAL, [Home("farm", 2, {0: 7, 1: 8}, 9), Home("nursery", 3, {1: 5})],
           {(0, 1): 5, (0, 0): 7, (0, 2): 8}, {0: 9}, 3),
      Case("several nurseries, two results", SEVERAL, [Home("farm", 2, {}, 9), Home("nursery", 3, {}, 5)]),
      Case("several nurseries, too many records", SEVERAL, [Home("farm", 2, {0: 7, 1: 8}),
                                                            Home("nursery", 3, {0: 4, 1: 5})]),
   ]


def emit(compiled: dict[str, Any]) -> str:
   """!The header.
   @param compiled  bc.compile_battle() result
   @return its text
   """
   cases = cases_of_several() if len(compiled["combine"]["nurseries"]) > 1 else cases_of_one()
   lines = ["// Generated by tests/nursery_images.py. Do not edit.", ""]
   table = []
   for k, case in enumerate(cases):
      raw = sl.assemble({"nursery": section(case, compiled)}, versions={"nursery": case.version})
      lines.append(f"const uint8_t kImage{k}[] = {{")
      lines += ["   " + ", ".join(str(b) for b in raw[at:at + ROW]) + "," for at in range(0, len(raw), ROW)]
      lines.append("};")
      held = [f"{{{n}, {slot}, {byte}}}" for (n, slot), byte in sorted((case.held or {}).items())]
      results = [f"{{{n}, 0, {byte}}}" for n, byte in sorted(case.results.items())]
      lines.append(f"const Held kHeld{k}[] = {{{', '.join(held + results) or '{0, 0, 0}'}}};")
      table.append(f"   {{\"{case.name}\", kImage{k}, sizeof(kImage{k}), kHeld{k}, {len(held)}, {len(results)}, "
                   f"{case.moved}, {'false' if case.held is None else 'true'}}},")
   return "\n".join([*lines, "const ImageCase kCases[] = {", *table, "};", ""])


def main(argv: list[str]) -> int:
   """!Command-line entry point.
   @param argv  sys.argv
   @return process exit status
   """
   battle, out = Path(argv[1]), Path(argv[2])
   out.write_text(emit(bc.compile_battle(battle)), encoding="utf-8", newline="\n")
   return 0


if __name__ == "__main__":
   sys.exit(main(sys.argv))
