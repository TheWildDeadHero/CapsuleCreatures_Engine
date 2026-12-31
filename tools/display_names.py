#!/usr/bin/env python3
"""!Names the player sees, and the world's advanced configuration that lets them repeat.

Internal names (map names, location keys, the worlds tree's level names) are always unique: manifests, scripts and
the generated ids name things by them. The names a player sees are separate: a location's "name" (its banner) and
a world, region or subregion's "label" (tools/world_tree.py). By default two of one kind may not show the same text,
so a repeat is caught at build time; a game whose places really share a shown name (two floors both called
"Lighthouse") turns the check off in its world manifest's advanced configuration:

    "advanced": {"duplicate_display_names": true}

"advanced" (optional) holds settings most games never need; the studio keeps them in its collapsed "Advanced
configuration" sections. Its keys:
  - "duplicate_display_names" (bool, default false): shown names of one kind may repeat.

Used by tools/location_compiler.py (location names), tools/world_tree.py (level labels) and tools/map_compiler.py
(the block's checks).
"""
from __future__ import annotations

from collections.abc import Iterable, Mapping
from typing import Any

## The world manifest key of the advanced configuration.
ADVANCED_KEY = "advanced"
## The setting that lets shown names repeat.
DUPLICATES_KEY = "duplicate_display_names"
## Every advanced setting with its default.
DEFAULTS: dict[str, bool] = {DUPLICATES_KEY: False}


class AdvancedError(Exception):
   """!The advanced configuration is malformed; the message says how."""
   pass


def advanced(w: Mapping[str, Any]) -> dict[str, bool]:
   """!The world's advanced configuration, checked, with defaults filled in.
   @param w  the world manifest
   @return {setting: value} for every setting in DEFAULTS
   @throws AdvancedError on an unknown key or a value that is not true / false
   """
   raw = w.get(ADVANCED_KEY)
   out = dict(DEFAULTS)
   if raw is None:
      return out
   if not isinstance(raw, dict):
      raise AdvancedError(f"world {ADVANCED_KEY}: an object of settings ({', '.join(DEFAULTS)})")
   unknown = sorted(set(raw) - set(DEFAULTS))
   if unknown:
      raise AdvancedError(f"world {ADVANCED_KEY}: unknown setting(s) {', '.join(unknown)} "
                          f"(the settings: {', '.join(DEFAULTS)})")
   for key, value in raw.items():
      if not isinstance(value, bool):
         raise AdvancedError(f"world {ADVANCED_KEY} {key}: true or false")
      out[key] = value
   return out


def duplicates_allowed(w: Mapping[str, Any]) -> bool:
   """!Whether the world lets shown names repeat (no checks: a malformed block reads as the default).
   @param w  the world manifest
   @return the duplicate_display_names setting
   """
   raw = w.get(ADVANCED_KEY)
   return isinstance(raw, dict) and raw.get(DUPLICATES_KEY) is True


def repeated(owners: Iterable[tuple[str, str]], w: Mapping[str, Any]) -> str | None:
   """!The first shown name two owners share, unless the world allows repeats.
   @param owners  (owner as messages name it, its shown name) pairs, in manifest order
   @param w       the world manifest
   @return an error message naming both owners, or None
   """
   if duplicates_allowed(w):
      return None
   first: dict[str, str] = {}
   for owner, text in owners:
      if text in first:
         return (f"{owner} shows the same name {text!r} as {first[text]} (shown names repeat only with the world's "
                 f"\"{ADVANCED_KEY}\": {{\"{DUPLICATES_KEY}\": true}})")
      first[text] = owner
   return None
