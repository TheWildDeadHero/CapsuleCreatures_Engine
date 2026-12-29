"""!Unowned held items (species `unowned_items`, structure `unowned_item_roll`; capsule/battle/data/unowned_items.h).

A species may list the items a creature of it met without an owner holds:

    "unowned_items": [{"item": "Tonic", "chance": "50%"}, {"item": "Focus Lens", "chance": "5%"}]

Each entry is {"item": a holdable item of the battle manifest, "chance": odds ("1/20", "5%" or [n, m], as every odds
of the battle manifest: battlec.common.odds())}; up to MAX_UNOWNED_ITEMS entries, each item once, the chances summing to
at most 1 (what is left is the share of no item). When a battle starts, each battler of an unowned party
(PARTY_UNOWNED) that holds nothing makes **one** draw against its species' list: the draw falls into one item's share
(the entries in order, each taking its chance of the roll) or into the empty share. Classic games' 50% / 5% item
slots are this list; a species whose one item has the whole chance holds it without a draw.

The structure's optional `unowned_item_roll` says how that draw is laid out: {"out_of": N (the draw is 0 to N - 1; by
default the least common multiple of every chance's denominator, at most 65535), "empty": "last" (default: the
items' shares first, from 0) or "first" (the empty share first, then the items': a classic `roll < 45: none,
< 95: the first item, else the second` with out_of 100)}. Every chance times out_of must be a whole number.

compile_unowned_items() checks the species' lists against the items (battle_compiler.py); unowned_item_table() reads
them from a merged battle manifest without compiling it (the bestiary's `held_items` function,
tools/bestiary_compiler.py); emit_unowned_items() writes the generated table, only when a species lists items: without
any, the engine's weak default answers no table and a battle draws nothing.
"""
from __future__ import annotations

import math
from collections.abc import Mapping, Sequence
from fractions import Fraction
from typing import Any

from .common import U16_MAX, Json, ManifestError, check_keys, odds, register_keys

## Most unowned held items per species (capsule::battle::kMaxUnownedItems).
MAX_UNOWNED_ITEMS = 4
## A species' key listing them.
UNOWNED_ITEMS_KEY = "unowned_items"
## The structure's key laying out the draw.
ROLL_KEY = "unowned_item_roll"
## Where the empty share lies in the draw (index = capsule::battle::UNOWNED_EMPTY_FIRST bit value).
EMPTY_PLACES = ("last", "first")
## The default place of the empty share.
DEFAULT_EMPTY = "last"
## capsule::battle::UnownedItemFlag bit: the empty share comes first.
UNOWNED_EMPTY_FIRST = 0
## Largest draw (rng::below() takes up to 65536 outcomes; a share is 16 bits).
MAX_OUT_OF = U16_MAX

register_keys({"unowned_item": {"item", "chance"}, "unowned_item_roll": {"out_of", "empty"}})


def species_lists(species: Sequence[Json], item_names: Sequence[str],
                  where: str) -> dict[str, list[tuple[int, Fraction]]]:
   """!Every species' list as item indices and chances (checked; no draw layout yet).
   @param species     the manifest's species (raw)
   @param item_names  the manifest's item names (index + 1 is the item's id; 0 is none)
   @param where       location (battle.json)
   @return {species name: [(item id, chance)]} for the species that list items
   """
   out: dict[str, list[tuple[int, Fraction]]] = {}
   for i, sp in enumerate(species):
      if not isinstance(sp, dict) or sp.get(UNOWNED_ITEMS_KEY) is None:
         continue
      w = f"{where}: species[{i}] ({sp.get('name')}).{UNOWNED_ITEMS_KEY}"
      raw = sp[UNOWNED_ITEMS_KEY]
      if not isinstance(raw, list) or len(raw) > MAX_UNOWNED_ITEMS:
         raise ManifestError(f"{w}: a list of up to {MAX_UNOWNED_ITEMS} {{\"item\", \"chance\"}} entries")
      rows: list[tuple[int, Fraction]] = []
      for j, e in enumerate(raw):
         we = f"{w}[{j}]"
         check_keys(e, "unowned_item", we)
         item = e.get("item")
         if item not in item_names:
            raise ManifestError(f"{we}.item: an item of the manifest, got {item!r}")
         ident = item_names.index(item) + 1
         if any(r[0] == ident for r in rows):
            raise ManifestError(f"{we}.item: {item!r} is listed twice (give it once, with the chances added)")
         n, m = odds(e.get("chance"), f"{we}.chance")
         if n == 0:
            raise ManifestError(f"{we}.chance: above 0 (leave the item out instead)")
         rows.append((ident, Fraction(n, m)))
      if sum(c for _i, c in rows) > 1:
         raise ManifestError(f"{w}: the chances add up to more than 1")
      if rows:
         out[sp.get("name")] = rows
   return out


def roll_layout(raw: Json, lists: Mapping[str, Sequence[tuple[int, Fraction]]], where: str) -> tuple[int, bool]:
   """!The draw's outcomes and the place of the empty share.
   @param raw    the structure's unowned_item_roll (or None)
   @param lists  species_lists() result
   @param where  location (structure.json)
   @return (out_of, empty_first)
   """
   w = f"{where}: {ROLL_KEY}"
   raw = {} if raw is None else raw
   check_keys(raw, "unowned_item_roll", w)
   empty = raw.get("empty", DEFAULT_EMPTY)
   if empty not in EMPTY_PLACES:
      raise ManifestError(f"{w}.empty: one of {', '.join(EMPTY_PLACES)}, got {empty!r}")
   chances = [c for rows in lists.values() for _i, c in rows]
   if raw.get("out_of") is None:
      out_of = math.lcm(*(c.denominator for c in chances)) if chances else 1
      if out_of > MAX_OUT_OF:
         raise ManifestError(f"{w}: the chances need a draw of {out_of} outcomes (above {MAX_OUT_OF}); give "
                             "\"out_of\" with a value every chance divides")
   else:
      out_of = raw["out_of"]
      if not isinstance(out_of, int) or isinstance(out_of, bool) or not 1 <= out_of <= MAX_OUT_OF:
         raise ManifestError(f"{w}.out_of: an integer 1-{MAX_OUT_OF}, got {out_of!r}")
      for c in chances:
         if (c * out_of).denominator != 1:
            raise ManifestError(f"{w}.out_of: a chance of {c} is not a whole share of {out_of}")
   return out_of, EMPTY_PLACES.index(empty) == 1


def unowned_item_table(b: Mapping[str, Any], where: str = "battle",
                       swhere: str = "structure") -> dict[str, Any] | None:
   """!The unowned held items of a merged battle manifest (battlec.manifest.read_battle()), without a compile.
   @param b       the merged manifest
   @param where   location of the species (battle.json)
   @param swhere  location of the roll layout (structure.json)
   @return None when no species lists items, else {"out_of", "empty_first", "items": item names (id k at
           [k - 1]), "by_species": {species name: [(item id, share of out_of, chance)]}}
   """
   items = [e.get("name") for e in b.get("items", []) if isinstance(e, dict)]
   lists = species_lists(b.get("species", []), items, where)
   if not lists:
      roll_layout(b.get(ROLL_KEY), lists, swhere)   # the layout's own keys are checked all the same
      return None
   out_of, empty_first = roll_layout(b.get(ROLL_KEY), lists, swhere)
   by_species = {name: [(ident, int(c * out_of), c) for ident, c in rows] for name, rows in lists.items()}
   return {"out_of": out_of, "empty_first": empty_first, "items": items, "by_species": by_species}


def compile_unowned_items(b: Mapping[str, Any], species: Sequence[Mapping[str, Any]],
                          item_fields: Sequence[Mapping[str, Any] | None], where: str,
                          swhere: str) -> dict[str, Any] | None:
   """!The compiled unowned held items (BattleData's companion table kUnownedItems), per species in key order.
   @param b            the merged manifest
   @param species      compile_species() result (key order)
   @param item_fields  the items' bag fields per id (battlec/inventory.py; index 0 None): an unowned item must be
                       holdable
   @param where        location (battle.json)
   @param swhere       location (structure.json)
   @return None when no species lists items (no table, no draw), else {"out_of", "empty_first",
           "species": [[(item id, share)] per species]}
   """
   # a structure's layout without any species list is the game's rule waiting for content: no table, no draw
   table = unowned_item_table(b, where, swhere)
   if table is None:
      return None
   for name, rows in table["by_species"].items():
      for ident, _share, _c in rows:
         if not item_fields[ident]["holdable"]:
            raise ManifestError(f"{where}: species {name!r} {UNOWNED_ITEMS_KEY}: {table['items'][ident - 1]!r} "
                                "is not holdable")
   return {"out_of": table["out_of"], "empty_first": table["empty_first"],
           "species": [[(ident, share) for ident, share, _c in table["by_species"].get(sp["name"], [])]
                       for sp in species]}


def emit_unowned_items(w: Mapping[str, Any] | None) -> list[str]:
   """!C++ of the unowned held items (capsule::battle::unowned_item_data(), its tables): nothing without any.
   @param w  compile_unowned_items() result
   @return lines (namespace capsule::battle)
   """
   if w is None:
      return []
   first, rows = [0], []
   for items in w["species"]:
      rows += items
      first.append(len(rows))
   flags = 1 << UNOWNED_EMPTY_FIRST if w["empty_first"] else 0
   return ["namespace capsule::battle {", "", "namespace {", "",
           "/// Each species' first unowned held item (and the end).",
           f"const uint16_t kUnownedFirst[] = {{{', '.join(str(x) for x in first)}}};",
           "/// The unowned held items, species by species: {item, share of out_of}.",
           "const UnownedItem kUnownedList[] = {" + ", ".join(f"{{{i}, {s}}}" for i, s in rows) + "};",
           f"const UnownedItemData kUnownedItems = {{kUnownedFirst, kUnownedList, {w['out_of']}, 0x{flags:02X}, 0}};",
           "", "} // namespace", "",
           "const UnownedItemData* unowned_item_data()", "{", "   return &kUnownedItems;", "}", "",
           "} // namespace capsule::battle", ""]
