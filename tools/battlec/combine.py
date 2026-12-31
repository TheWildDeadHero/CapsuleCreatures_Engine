"""!Combination methods: structure.json `combine_methods`.

The engine has no idea of breeding, fusion or synthesis: N records go in, ordered result rules pick a species, the
`on combine` effect logic builds the result record and the engine delivers it. Every rule, table, number and name
is the manifest's. A method is {"name", "label", "kind", "inputs", "odds", "fee", "tables", "results", "level",
"moves", "afterwards", "delivery", "allow_eggs", "messages"}:

  - name: a lower-case identifier (effect logic `field.combine_method == NAME`, scripts `combine open NAME`, the ids
    header COMBINE_METHOD_<NAME>); label: what menus show (default the name);
  - kind: "immediate" (a script or menu combines records on the spot) or "nursery" (records left in a nursery,
    the result appears over steps: the nursery, structure `nursery` runs it; a script or menu cannot combine with it);
  - inputs: {"count": N or [min, max] (1 to the platform's max_combine_inputs; default 2), "slots": [SLOT] (one per
    input, max of them)}; a slot takes one record or a quantity of one item from the bag:
      {"role": NAME, "requires": EXPR, "afterwards": "kept" | "consumed" | "changed"}: a record; the role names the
      slot for the other rules: `NAME.level`, and for the logic: `input.NAME`; requires is a condition over that
      input's record (below), compiled as one more growth rule with the script trigger;
      {"role": NAME, "item": ITEM | [ITEM, ...] | "any", "quantity": N or EXPR (default 1; at least 1), "afterwards":
      "kept" | "consumed"}: an item; expressions read which one was given as NAME.item (words item.NAME; 0: left
      empty), the logic as `field.combine_item(NAME)`; slots taking one item share what the bag holds of it;
    a slot's afterwards (default: the method's) says what happens to its input: kept (it stays), consumed (it
    leaves), changed (a record that stays with the role writes the logic made to `input.NAME`); a method may take
    one record, or items alone; a nursery holds records only, so its method has no item slots;
  - odds (optional): {"value": EXPR}: the method's value through the ruleset pipeline combine_odds (0: the inputs
    are incompatible; an immediate method allows anything above 0; a nursery method's chance per check in the nursery);
  - fee (optional): {"value": EXPR} through the pipeline combine_fee (a script reads it and charges);
  - tables: {NAME: {"key": a species field (with value names or numbers) or "type" (the species' first type),
    "inputs": [i, j] (the two inputs keyed; default [0, 1]), "symmetric" (default true: a, b matches b, a),
    "cells": [[a, b, value], ...]}}: value is a group (a value of the key);
  - result_chooser: which result the method gives when several of its rules match: "first" (default: the first rule
    that matches wins, the ones after it are not tried), or every match is offered (a species once, by the first rule
    that gives it; at most MAX_OPTIONS) and "player" (a menu through the script port; a weighted draw without one),
    "random" (a draw by the weights) or "best" (the highest weight, the first of equal ones) picks one; a rule's
    "weight": N or EXPR (default 1; 0 or less: not offered) also reads result.* (0 for a random pick);
  - results: rules tried in order; each may have "when": EXPR and "chance":
    {"value": EXPR, "out_of": N (default 100)}: a rule that matches comes true value times in out_of (0 or less
    never, out_of or more always), else the next rules are tried; a preview goes on past it and says that a chance
    may change the result:
      {"recipe": [matcher, ...], "result": SPECIES}: exactly as many inputs as matchers, matched in any order
      (a multiset); a matcher is a species name, {"FIELD": VALUE}, {"type": TYPE} (the first type), {"item": ITEM}
      (an item slot's input), "any" (every input) or {"when": EXPR} (a condition over that input's record, below);
      {"table": NAME, "pick": EXPR or {"where": EXPR, "order": FIELD or "index", "choose": "first" | "last" |
      "random" | "every", "else": "none" | "first" | "last"}}: the table's cell for the inputs is a group; the species
      of the group (key value equal to the cell) for which where holds, the first / last by order, a random one or
      (a method that offers its results) every one by order;
      none: else's choice among the whole group, or the rule does not match;
      {"expression": EXPR}: the species EXPR gives (sp.NAME words; 0: no match);
    none matched: the combination is refused (messages.refused);
  - level: EXPR (default 1): the result's level (clamped to 1..level_max);
  - moves: {"sources": [{"kind": MOVE_SOURCES, "limit": N (0: no limit), "on": bool}], "limit": N (default the
    layout's move_slots), "chooser": "ordered" | "random" | "player" (a menu through the script port; random
    without one), "fill": bool (default true: the result's own moves fill the slots left)}; the sources:
    known (the inputs' moves), combine_moves (the result species' combine_moves list known by an input; "all":
    true takes the whole list), shared_level_up (moves of the result's learnset every input knows),
    teachable_known (the result's teachable moves an input knows); a source's "from": ROLE reads that one
    input only, its moves in move slot order (e.g. one parent's egg moves); "push": true (default
    false) keeps the result's own moves first and learns the chosen ones after them in order, each pushing the
    first move out when the slots are full (a known one skipped; the ordered chooser then takes every candidate);
  - lists: what the result inherits by choice besides its moves, at most MAX_LISTS, each from one stored role with
    several elements: {"role": R, "entries": "values" | "places", "amounts": R2, "from": ROLE, "limit": N, "chooser":
    "ordered" | "random" | "player", "fill": bool, "amount": EXPR, "names": NAMES}:
      entries: "values" (a custom role; the default for one): a list of values, 0 is empty, each counts once; "places"
      (a per-stat role, or a custom role of counters): one amount per place;
      amounts (values only): the custom role with as many elements that has an amount beside each value;
      from: the one slot's record it reads (default: every record given); limit: how many are taken (default the
      role's elements); chooser: as for the moves; fill (default true): the result's own entries stay in what is left
      over, false empties it;
      amount: how much of an entry carries over (default entry.best; clamped to what the role holds); it also reads
      result.*, result.level and entry.value (the value, or the place from 0), entry.best / entry.sum (the highest
      amount an input has, all of them added; 1 each without amounts), entry.count (how many inputs have it),
      entry.own (the result's own amount); a value with 0 or less and a place with less than 0 are not offered;
      names: what menus call the entries: "numbers", "moves", "passives", "items", "species", "types" (the value N is
      the N-th one) or a list of texts (default: a per-stat role's stats, else numbers);
    they are picked in order after the logic and the moves; at most MAX_CANDIDATES entries are offered of one;
  - afterwards: "kept" or "consumed" (consumed inputs leave the party, boxes or bag after the result is placed);
    a slot may say otherwise for its own input;
  - held_items: where the items that consumed records hold go: "lost" (default: they leave with their record), "bag",
    or "result" (the result holds the first one when it holds nothing, the others go into the bag); without room in
    the bag nothing is combined (messages.no_room); needs the layout's held_item role, and not for a nursery method;
  - delivery: "immediate" (the party, else the storage boxes) or "egg" (the result is an egg, structure
    `eggs`; tools/battlec/nursery.py);
  - cycle_steps (egg delivery only): the steps of one egg cycle (default 256): the egg's hatch counter starts at
    the result species' hatch cycles field times it;
  - allow_eggs: whether eggs may be inputs (the structure's egg role; default refused);
  - from_boxes: whether the scripts may take records out of the storage boxes too (default false: the party only): the
    input menu lists them after the party's, and `combine run NAME (box <slot>, ...)` names one; not for a nursery
    method;
  - messages: {moment: message key} for MOMENTS (the battle's messages; {user} is the result, or the input; {item}
    the item it is about, else the first one given); not_enough: the bag holds too few of an item slot's item.

Expressions (EXPR) are the ruleset language over: per input slot ROLE: ROLE.species (species index + 1; 0 for a
slot left empty), ROLE.base (its base stage: the transformation rules walked backwards, + 1), ROLE.type (its first
type), ROLE.has_type.NAME (1 when any of its types is NAME), ROLE.FIELD (a species field), ROLE.R (a single-value
record role R: ROLE.level, ROLE.gender, ...; 32-bit roles as R_hi / R_lo), ROLE.R.STAT (a per-stat role:
ROLE.stat_genes.power), ROLE.R.N (element N of a custom role holding a list), ROLE.stat.STAT (its permanent stat),
ROLE.knows.MOVE (1 when it knows the move), ROLE.passive (its passive, + 1; words passive.NAME); flag.NAME /
var.NAME (the scripts' flags and variables); of an item slot only ROLE.item; over the records (items do not
count): count, level_sum, level_avg, level_min, level_max, same_species; the
transformation's context values by name (time_of_day, a game's moon phase, ...); words sp.NAME (a species, index +
1), type.NAME, FIELD.VALUE (a field's value name), the context values' names, the ruleset constants. A pick's where
also reads cand.species / cand.base / cand.type / cand.has_type.NAME / cand.FIELD (the candidate species); the level
expression also result.species / result.base / result.type / result.has_type.NAME / result.FIELD (the result
species), a fee and a rule's weight those and result.level.

A condition over one input's record (a slot's requires, a matcher's when) is the growth `when` language
(tools/battlec/growth.py WhenScope: the record's roles, stat.STAT, species.FIELD, the context values) with the words
above without the slot's name: species, base, type, has_type.NAME, knows.MOVE, passive, flag.NAME, var.NAME.

Emitted as capsule::combine::kCombine (include/capsule/combine/data.h) with rules::combine_value() in the
generated battle.cpp; battle_ids.h COMBINE_METHOD_<NAME>. preview(), move_candidates() and combine_record() are the
Python mirrors (the studio's previews and the tests).
"""
from __future__ import annotations

import copy
import re
from collections.abc import Callable, Mapping, Sequence
from typing import Any

import ruleset_compiler as rc

from .common import NONE8, NONE16, PAIR, Json, ManifestError, check_keys, ident, integer, register_keys
from .field import (FLAG_RANGE, GAME_REF_KINDS, LEAD_TRIGGER, PASSIVE_INPUT, VAR_RANGE, move_word,
                    passive_word)
from .growth import MAX_RULES as MAX_GROWTH_RULES, WhenScope, compile_rule
from .layout import PER_STAT_ROLES, role_info, role_max_value
from .nursery import (DEFAULT_CYCLE_STEPS, MAX_CYCLE_STEPS, STAY_PARTS, STAY_RECORD, egg_initializer, nursery_rows)

## Key of the methods in structure.json.
COMBINE_KEY = "combine_methods"
## Method kinds in capsule::combine::MethodKind order.
KINDS = ["nursery", "immediate"]
## The kind that runs end to end in the combination.
IMMEDIATE = "immediate"
## Deliveries in capsule::combine::Delivery order.
DELIVERIES = ["immediate", "egg"]
## What happens to the inputs, in capsule::combine::Afterwards order.
AFTERWARDS = ["kept", "consumed"]
## What happens to a slot's input when it is a record that stays with the logic's role writes.
CHANGED = "changed"
## What happens to one slot's input, in capsule::combine::Afterwards order.
SLOT_AFTERWARDS = [*AFTERWARDS, CHANGED]
## What a slot takes, in capsule::combine::SlotKind order.
SLOT_KINDS = ["record", "item"]
## An item slot's (and an item matcher's) key: its item, items or "any"; the name expressions read it by.
ITEM_KEY = "item"
## An item slot's key: how many it takes.
QUANTITY_KEY = "quantity"
## A method's key: where the items consumed records hold go.
HELD_KEY = "held_items"
## Its choices in capsule::combine::HeldItems order.
HELD_ITEMS = ["lost", "bag", "result"]
## The record role an item held is in.
HELD_ROLE = "held_item"
## The most an item slot takes (16 bits).
MAX_QUANTITY = NONE16
## The most items one slot names.
MAX_SLOT_ITEMS = 32
## Not a record: an item slot's place among the records (capsule::combine::kNoRecord).
NO_RECORD = NONE8
## Move choosers in capsule::combine::Chooser order.
CHOOSERS = ["ordered", "random", "player"]
## Move sources in capsule::combine::MoveSource order.
MOVE_SOURCES = ["known", "combine_moves", "shared_level_up", "teachable_known"]
## Result rule kinds in capsule::combine::RuleKind order.
RULE_KINDS = ["recipe", "table", "expression"]
## A pick's choices in capsule::combine::PickChoose order.
PICK_CHOICES = ["first", "last", "random", "every"]
## The pick's choice that gives every member (only for a method that offers its results).
EVERY = "every"
## A method's key: which result it gives when several rules match.
RESULT_CHOOSER_KEY = "result_chooser"
## Its choices in capsule::combine::ResultChooser order (the default first).
RESULT_CHOOSERS = ["first", "player", "random", "best"]
## The choice that asks the player.
PLAYER = "player"
## A rule's key: the weight of its results.
WEIGHT_KEY = "weight"
## The highest weight of a result (16 bits; the engine clamps).
MAX_WEIGHT = NONE16
## Most results one combination offers (capsule::combine::kMaxOptions).
MAX_OPTIONS = 16
## A pick's fallbacks in capsule::combine::PickElse order.
PICK_ELSE = ["none", "first", "last"]
## A pick's order by the species index.
ORDER_INDEX = "index"
## A table key (and a matcher) of the species' first type.
TYPE_KEY = "type"
## Matcher kinds in capsule::combine::MatcherKind order.
MATCHER_KINDS = ["species", "field", "type", "any", "when", "item"]
## The matcher every input fits.
ANY_MATCHER = "any"
## The key of a matcher (and of a rule) holding a condition.
WHEN_KEY = "when"
## The key of a rule's chance.
CHANCE_KEY = "chance"
## What a chance is out of when its rule does not say.
DEFAULT_OUT_OF = 100
## The most a chance is out of (16 bits).
MAX_OUT_OF = NONE16
## Key kinds of a table in capsule::combine::KeyKind order.
KEY_KINDS = ["field", "type"]
## The moments a method's messages name (capsule::combine::Moment order).
MOMENTS = ["unfit", "incompatible", "refused", "no_room", "combined", "not_enough"]
## The aggregates of the inputs an expression reads (capsule::combine::Aggregate order).
AGGREGATES = ["level_sum", "level_avg", "level_min", "level_max", "same_species"]
## The input count's name in expressions.
COUNT_INPUT = "count"
## Parts of an input besides its roles (capsule::combine::Part order: species, base, type, then a field).
INPUT_PARTS = ["species", "base", "type"]
## The prefix of a pick's candidate.
CANDIDATE = "cand"
## The prefix of a fee's result.
RESULT = "result"
## The result's parts a fee reads.
RESULT_PARTS = ["species", "level"]
## Prefix of a species word (its index + 1).
SPECIES_WORD = "sp."
## Prefix of a type word (its index).
TYPE_WORD = "type."
## Prefix of "it has this type" (any of its types).
HAS_TYPE_PREFIX = "has_type."
## A dotted name in an expression's text (the names a scope adds only when they are read).
DOTTED_NAME = re.compile(r"[A-Za-z_]\w*(?:\.\w+)+")
## Default of the result's level.
DEFAULT_LEVEL = "1"
## Most methods (capsule::combine::kMaxMethods; ruleset_compiler MAX_COMBINE_METHODS).
MAX_METHODS = rc.MAX_COMBINE_METHODS
## Fewest inputs of a method.
MIN_INPUTS = 1
## The inputs of a method that does not say how many.
DEFAULT_COUNT = PAIR
## Most result rules of one method.
MAX_RULES = 32
## Most tables of one method.
MAX_TABLES = 8
## Most cells of one table.
MAX_CELLS = 1024
## Most move sources of one method (capsule::combine::kMaxMoveSources).
MAX_SOURCES = 4
## Most moves the sources gather (capsule::combine::kMaxCandidates).
MAX_CANDIDATES = 16
## Most combine moves of one species.
MAX_COMBINE_MOVES = 32
## Most combination expressions in all (16-bit ids, kNoExpr = none).
MAX_EXPRESSIONS = NONE16 - 1
## Longest label (letters).
MAX_LABEL_CHARS = 16
## A method's (and a slot role's) name.
NAME = re.compile(r"[a-z][a-z0-9_]*\Z")
## Names a slot role may not take (the aggregates and prefixes of the expressions).
RESERVED_ROLES = set(AGGREGATES) | {COUNT_INPUT, CANDIDATE, RESULT, "sp", "type"} | set(GAME_REF_KINDS)
## A method's key: the lists its result inherits by choice; a list's keys.
LISTS_KEY, LIST_ENTRIES_KEY, LIST_AMOUNTS_KEY, LIST_AMOUNT_KEY = "lists", "entries", "amounts", "amount"
## Most lists of one method (capsule::combine::kMaxLists).
MAX_LISTS = 4
## Fewest elements of a role a list uses: with one there is nothing to choose.
MIN_LIST_ELEMENTS = 2
## Most elements of a role a list uses (capsule::combine::kMaxListElements).
MAX_LIST_ELEMENTS = 16
## What a list's role holds, in capsule::combine::ListEntries order.
LIST_ENTRIES = ["values", "places"]
## What a list's entries are called, in capsule::combine::ListNames order ("texts": the manifest's own).
LIST_NAMES = ["numbers", "texts", "moves", "passives", "items", "species", "types"]
## The kind of names a manifest gives as a list instead of its word.
OWN_NAMES = "texts"
## Most names a list gives its values.
MAX_LIST_NAMES = 64
## Widest role a list uses, bits (Combination keeps the values and amounts in 16).
MAX_LIST_BITS = 16
## The method key letting the scripts take inputs out of the storage boxes.
FROM_BOXES_KEY = "from_boxes"
## The kind of expression (and the capsule::combine::ValueInputs member) of a nursery's own gain or fee.
STAY = "stay"
## The accessor kind of what the calls' expressions read of a call (tools/battlec/call.py CALL_PARTS).
CALL = "call"
## The prefix of what a list's amount reads about one entry, and its parts in capsule::combine::ListEntry order.
ENTRY, ENTRY_PARTS = "entry", ["value", "best", "sum", "count", "own"]
## ListData::flags: the result's own entries stay in what is left over; the entries have an amount.
LIST_FILL, LIST_HAS_AMOUNTS = 1, 2
## No role (capsule::monster::kNoRole).
NO_ROLE = 0xFF
## MethodData::flags: the result's own moves fill the slots the sources leave.
FLAG_FILL = 1
## MethodData::flags: eggs may be inputs (seam).
FLAG_ALLOW_EGGS = 2
## MethodData::flags: the result's own moves first, the chosen ones pushed after them.
FLAG_PUSH = 4
## MethodData::flags: the scripts may take inputs out of the storage boxes.
FLAG_FROM_BOXES = 8
## A move source's key naming the one slot role it reads.
FROM_KEY = "from"
## A method's moves key: push the chosen moves after the result's own ones.
PUSH_KEY = "push"
## MoveSourceData::from of a source reading every input (capsule::combine::kAnyInput).
ANY_INPUT = NONE8
## MoveSourceData::flags: the source is on.
SOURCE_ON = 1
## MoveSourceData::flags: combine_moves takes the whole list (not only the moves an input knows).
SOURCE_ALL = 2
## A rule, slot or method part without an expression (capsule::combine::kNoExpr).
NO_EXPR = NONE16
## The highest value the odds and fee expressions pass their pipelines (the engine clamps).
VALUE_MAX = rc.COMBINE_VALUE_MAX
## The battler of the first input in the `on combine` field context (capsule::battle::kFieldOther).
FIRST_INPUT_BATTLER = 1
## The preview statuses (capsule::combine::Status order).
STATUSES = ["ok", "wrong_count", "unfit", "incompatible", "refused", "not_immediate", "unsupported", "no_room",
            "bad_input", "not_enough"]

register_keys({
   "combine_method": {"name", "label", "kind", "inputs", "odds", "fee", "tables", "results", "level", "moves",
                      "afterwards", HELD_KEY, "delivery", "allow_eggs", FROM_BOXES_KEY, "messages", "cycle_steps",
                      RESULT_CHOOSER_KEY, LISTS_KEY},
   "combine_list": {"role", LIST_ENTRIES_KEY, LIST_AMOUNTS_KEY, FROM_KEY, "limit", "chooser", "fill", LIST_AMOUNT_KEY,
                    "names"},
   "combine_inputs": {"count", "slots"},
   "combine_slot": {"role", "requires", ITEM_KEY, QUANTITY_KEY, "afterwards"},
   "combine_value": {"value"},
   "combine_table": {"key", "inputs", "symmetric", "cells"},
   "combine_rule": {"recipe", "result", "table", "pick", "expression", WHEN_KEY, CHANCE_KEY, WEIGHT_KEY},
   "combine_chance": {"value", "out_of"},
   "combine_pick": {"where", "order", "choose", "else"},
   "combine_moves": {"sources", "limit", "chooser", "fill", "push"},
   "combine_source": {"kind", "limit", "on", "all", "from"},
   "combine_messages": set(MOMENTS),
})


# -- the methods' names (the effect logic's and the script compiler's view) ----------------------------------------

def method_records(src: Json, max_inputs: int, where: str) -> list[dict[str, Any]]:
   """!The methods' names, kinds, labels, input counts and slot roles, without their rules (what effect logic and the
   script compiler read before the battle compiles the rest).
   @param src         structure.json combine_methods (None: none)
   @param max_inputs  the platform's max_combine_inputs
   @param where       location (the structure manifest)
   @return [{"name", "label", "kind", "min", "max", "roles", "slots" (the slot dicts), "records" (per slot its place
           among the method's records, None for an item slot), "offers" (whether the player picks its result),
           "from_boxes" (whether the storage boxes give inputs too), "source"}]
   """
   if src is None:
      return []
   if not isinstance(src, list) or len(src) > MAX_METHODS:
      raise ManifestError(f"{where}: {COMBINE_KEY} must be a list of at most {MAX_METHODS} methods")
   out = []
   seen: set[str] = set()
   for i, m in enumerate(src):
      w = f"{where}: {COMBINE_KEY}[{i}]"
      check_keys(m, "combine_method", w)
      name = m.get("name")
      if not isinstance(name, str) or not NAME.fullmatch(name) or name in seen:
         raise ManifestError(f"{w}: needs a name of its own (a lower-case identifier)")
      seen.add(name)
      label = m.get("label", name)
      if not isinstance(label, str) or not 1 <= len(label) <= MAX_LABEL_CHARS:
         raise ManifestError(f"{w}.label: 1 to {MAX_LABEL_CHARS} letters")
      kind = m.get("kind", IMMEDIATE)
      if kind not in KINDS:
         raise ManifestError(f"{w}.kind: one of {', '.join(KINDS)}")
      inputs = m.get("inputs")
      check_keys(inputs, "combine_inputs", f"{w}.inputs")
      count = inputs.get("count", DEFAULT_COUNT)
      lo, hi = (count, count) if isinstance(count, int) and not isinstance(count, bool) else \
         tuple(count) if isinstance(count, list) and len(count) == PAIR else (None, None)
      if not (isinstance(lo, int) and isinstance(hi, int)) or not MIN_INPUTS <= lo <= hi <= max_inputs:
         raise ManifestError(f"{w}.inputs.count: N or [min, max], {MIN_INPUTS} to {max_inputs} (the platform's "
                             f"max_combine_inputs)")
      slots = inputs.get("slots")
      if not isinstance(slots, list) or len(slots) != hi:
         raise ManifestError(f"{w}.inputs.slots: one slot per input ({hi})")
      roles = []
      for k, sl in enumerate(slots):
         sw = f"{w}.inputs.slots[{k}]"
         check_keys(sl, "combine_slot", sw)
         role = sl.get("role")
         if not isinstance(role, str) or not NAME.fullmatch(role) or role in roles or role in RESERVED_ROLES:
            raise ManifestError(f"{sw}.role: a name of its own (a lower-case identifier; not "
                                f"{', '.join(sorted(RESERVED_ROLES))})")
         req = sl.get("requires")
         if req is not None and (not isinstance(req, str) or not req.strip()):
            raise ManifestError(f"{sw}.requires: an expression over the input's record (or leave it out)")
         check_slot_kind(sl, kind, sw)
         roles.append(role)
      out.append({"name": name, "label": label, "kind": kind, "min": lo, "max": hi, "roles": roles,
                  "slots": slots, "records": record_places(slots),
                  "offers": m.get(RESULT_CHOOSER_KEY) == PLAYER,
                  FROM_BOXES_KEY: m.get(FROM_BOXES_KEY) is True, "source": m})
   return out


def message_args(methods: Sequence[Mapping[str, Any]]) -> dict[str, set[str]]:
   """!The placeholder the messages of methods with item slots may use besides the usual ones: {item}.
   @param methods  method_records() result
   @return message key -> placeholder names
   """
   out: dict[str, set[str]] = {}
   for m in methods:
      messages = m["source"].get("messages")
      if None in m["records"] and isinstance(messages, dict):
         out.update({key: {ITEM_KEY} for key in messages.values() if isinstance(key, str)})
   return out


def fewest_records(methods: Sequence[Mapping[str, Any]]) -> int:
   """!The fewest records a combination of these methods is given (the pipelines' count input: at least 1, what the
   engine passes for items alone).
   @param methods  method_records() result
   @return 1 to DEFAULT_COUNT
   """
   least = [sum(place is not None for place in m["records"][:m["min"]]) for m in methods]
   return max(1, min([DEFAULT_COUNT, *least]))


def is_item_slot(slot: Mapping[str, Any]) -> bool:
   """!Whether a slot takes an item.
   @param slot  a manifest's slot
   @return false for a record's slot
   """
   return ITEM_KEY in slot


def record_places(slots: Sequence[Mapping[str, Any]]) -> list[int | None]:
   """!Each slot's place among the records (what the logic's `input.N` and the move sources count by).
   @param slots  the method's slots
   @return per slot its place, None for an item slot
   """
   out: list[int | None] = []
   for sl in slots:
      out.append(None if is_item_slot(sl) else sum(place is not None for place in out))
   return out


def check_slot_kind(slot: Mapping[str, Any], kind: str, where: str) -> None:
   """!Checks the keys only one kind of slot takes, without the items' names.
   @param slot   the slot
   @param kind   the method's kind
   @param where  location
   @return None
   @throws ManifestError for a key of the other kind, an unknown afterwards, or an item in a nursery's method
   """
   item = is_item_slot(slot)
   after = slot.get("afterwards", AFTERWARDS[0])
   if after not in (AFTERWARDS if item else SLOT_AFTERWARDS):
      raise ManifestError(f"{where}.afterwards: one of {', '.join(AFTERWARDS if item else SLOT_AFTERWARDS)}")
   if not item and QUANTITY_KEY in slot:
      raise ManifestError(f"{where}.{QUANTITY_KEY}: only an item slot takes a quantity")
   if item and slot.get("requires") is not None:
      raise ManifestError(f"{where}.requires: an item has no record (a slot's {ITEM_KEY} says which items it takes)")
   if item and kind != IMMEDIATE:
      raise ManifestError(f"{where}.{ITEM_KEY}: a nursery holds records only")


def expression_texts(src: Json) -> list[str]:
   """!Every expression the methods hold, in a fixed order (the flags and variables they read are numbered by it:
   field.game_refs(), for the battle data and the script bank alike). A malformed part is passed over: compiling
   the methods refuses it.
   @param src  structure.json combine_methods (None: none)
   @return the expressions
   """
   out: list[str] = []

   def add(value: Json) -> None:
      """!Adds an expression."""
      if isinstance(value, str):
         out.append(value)

   def part(value: Json, key: str) -> Json:
      """!A dict's entry (None for anything else)."""
      return value.get(key) if isinstance(value, dict) else None

   def items(value: Json) -> list[Any]:
      """!A list's entries (none for anything else)."""
      return value if isinstance(value, list) else []
   for m in items(src):
      for slot in items(part(part(m, "inputs"), "slots")):
         add(part(slot, "requires"))
         add(part(slot, QUANTITY_KEY))
      add(part(part(m, "odds"), "value"))
      add(part(part(m, "fee"), "value"))
      add(part(m, "level"))
      for rule in items(part(m, "results")):
         add(part(rule, WHEN_KEY))
         add(part(part(rule, CHANCE_KEY), "value"))
         add(part(rule, WEIGHT_KEY))
         for mt in items(part(rule, "recipe")):
            add(part(mt, WHEN_KEY))
         pick = part(rule, "pick")
         add(pick if isinstance(pick, str) else part(pick, "where"))
         add(part(rule, "expression"))
      for lst in items(part(m, LISTS_KEY)):
         add(part(lst, LIST_AMOUNT_KEY))
   return out


def slot_roles(methods: Sequence[Mapping[str, Any]]) -> dict[str, int | None]:
   """!The slot roles effect logic may name as `input.ROLE`: each role's place among the records (None when two methods
   give one name different places: the logic names it by index then). Item slots are no records: item_roles().
   @param methods  method_records() result
   @return role -> index or None
   """
   out: dict[str, int | None] = {}
   for m in methods:
      for role, k in zip(m["roles"], m["records"]):
         if k is None:
            continue
         if role in out and out[role] != k:
            out[role] = None
         else:
            out.setdefault(role, k)
   return out


def qualified_roles(methods: Sequence[Mapping[str, Any]]) -> dict[str, int]:
   """!The slot roles effect logic may name with their method, `input.METHOD.ROLE` (unambiguous when methods
   share a role name: a rename in one method follows only its own qualified reads).
   @param methods  method_records() result
   @return "METHOD.ROLE" -> input index
   """
   return {f"{m['name']}.{role}": k for m in methods for role, k in zip(m["roles"], m["records"]) if k is not None}


def item_roles(methods: Sequence[Mapping[str, Any]]) -> dict[str, int | None]:
   """!The item slots effect logic may name in `field.combine_item(ROLE)` or, with the method, `METHOD.ROLE`.
   @param methods  method_records() result
   @return role -> input slot (None: two methods give one name different slots)
   """
   out: dict[str, int | None] = {}
   qualified: dict[str, int | None] = {}
   for m in methods:
      for k, role in enumerate(m["roles"]):
         if m["records"][k] is not None:
            continue
         out[role] = k if out.get(role, k) == k else None
         qualified[f"{m['name']}.{role}"] = k
   return {**out, **qualified}


# -- the expression scope ---------------------------------------------------------------------------------------

def requirement_scope(when: WhenScope, species: Sequence[Mapping[str, Any]],
                      species_fields: Sequence[Mapping[str, Any]], types: Sequence[str], moves: Sequence[str],
                      passives: Sequence[str], refs: Sequence[tuple[str, str]]) -> WhenScope:
   """!What a condition over one input's record reads (a slot's requires, a matcher's when): the growth rules' scope
   with the moves, the passive, the game state, the species' index, base stage and types, and their words. A name the
   growth rules' scope holds already keeps its meaning.
   @param when            the growth rules' WhenScope (not changed)
   @param species         compiled species (key order)
   @param species_fields  compiled species fields
   @param types           the types' names
   @param moves           the moves' names
   @param passives        the passives' names
   @param refs            field.game_refs() result
   @return a scope of its own
   """
   out = copy.copy(when)
   out.ranges, out.access, out.constants = dict(when.ranges), dict(when.access), dict(when.constants)

   def add(name: str, rng: tuple[int, int], access: tuple[Any, ...]) -> None:
      """!Adds an input whose name is free."""
      if name not in out.ranges and name not in out.constants:
         out.ranges[name] = rng
         out.access[name] = access
   for k, m in enumerate(moves):
      add(move_word(m), FLAG_RANGE, ("knows", k))
   add(PASSIVE_INPUT, (0, len(passives)), ("passive",))
   for k, (kind, name) in enumerate(refs):
      add(f"{kind}.{name}", FLAG_RANGE if kind == GAME_REF_KINDS[0] else VAR_RANGE, ("game", k))
   n = len(species)
   for p, rng in zip(INPUT_PARTS, [(1, n), (1, n), (0, max(len(types) - 1, 0))]):
      add(p, rng, ("part", p))
   for k, t in enumerate(types):
      add(has_type_word(t), FLAG_RANGE, ("has_type", k))
   words = {passive_word(p): k + 1 for k, p in enumerate(passives)}
   words |= {SPECIES_WORD + ident(sp["name"]).lower(): k + 1 for k, sp in enumerate(species)}
   words |= {TYPE_WORD + ident(t).lower(): k for k, t in enumerate(types)}
   words |= {f"{f['name']}.{v}": k for f in species_fields for k, v in enumerate(f.get("values") or [])}
   for word, value in words.items():
      if word not in out.ranges:
         out.constants.setdefault(word, value)
   return out


def has_type_word(name: str) -> str:
   """!A type's "it has this type" input.
   @param name  the type's name
   @return "has_type." and its lower-case identifier
   """
   return HAS_TYPE_PREFIX + ident(name).lower()


def slot_names(record: WhenScope) -> dict[str, tuple[int, int]]:
   """!What an expression reads of one input besides its species: its roles, stats, moves, passive and types.
   @param record  requirement_scope() result
   @return the name without the slot's (level, stat_genes.power, knows.tap, ...) -> its range
   """
   return {nm: rng for nm, rng in record.ranges.items()
           if record.access[nm][0] in ("role", "stat", "knows", "passive", "has_type")}


class CombineScope:
   """!What one method's expressions read: the inputs by slot role, the aggregates, the context values and the words
   (the base scope; pick() and fee() add the candidate and the result)."""

   def __init__(self, roles: Sequence[str], lo: int, hi: int, when: WhenScope, species: Sequence[Mapping[str, Any]],
                species_fields: Sequence[Mapping[str, Any]], types: Sequence[str],
                contexts: Sequence[Mapping[str, Any]], level_max: int, where: str,
                record: WhenScope | None = None, records: Sequence[int | None] = (), item_count: int = 0) -> None:
      """!Builds the base scope.
      @param roles           the slot roles (input order)
      @param lo              fewest inputs
      @param hi              most inputs
      @param when            the growth rules' WhenScope (the record roles, their accessors, the words)
      @param species         compiled species (key order)
      @param species_fields  compiled species fields
      @param types           the types' names
      @param contexts        the transformation's context values
      @param level_max       highest level
      @param where           location
      @param record          requirement_scope() result (what the expressions read of one input's record), or None:
                             the growth rules' scope
      @param records         record_places() of the slots (none: every slot takes a record)
      @param item_count      the game's items (the highest item id)
      """
      ## The slot roles (input order).
      self.roles = list(roles)
      places = list(records) if records else list(range(len(roles)))
      ## The item slots' roles.
      self.item_roles = {role for role, place in zip(roles, places) if place is None}
      ## What one input's record holds.
      self.record = record if record is not None else when
      ## The types' "it has this type" words -> type index.
      self.type_words = {has_type_word(t): k for k, t in enumerate(types)}
      ## Input name -> (lo, hi).
      self.ranges: dict[str, tuple[int, int]] = {}
      ## Input name -> accessor: ("role", slot, rid, elem, shift, mask), ("part", slot, part), ("field", slot, k),
      ## ("count",), ("agg", k), ("context", k), ("cand", part or "field", k), ("result", part), ("stat", slot, k),
      ## ("knows", slot, move), ("passive", slot), ("has_type", slot, type), ("cand_type", type),
      ## ("result_type", type), ("game", ref), ("item", slot).
      self.access: dict[str, tuple[Any, ...]] = {}
      ## Words.
      self.constants: dict[str, int] = dict(when.constants)
      ## Where errors point.
      self.where = where
      n = len(species)
      for k, role in enumerate(roles):
         if role in self.item_roles:
            self._add(f"{role}.{ITEM_KEY}", (0, item_count), ("item", k))
            continue
         for rname, parts in when.roles.items():
            for nm, part in parts:
               if part is not None and part not in ("hi", "lo"):
                  continue   # one element of several: read_name() adds the ones an expression reads
               _kind, *found = when.access[nm]   # the role's id, element, shift and mask
               self._add(f"{role}.{nm}", when.ranges[nm], ("role", k, *found))
         for p, rng in zip(INPUT_PARTS, [(0, n), (0, n), (0, max(len(types) - 1, 0))]):
            self._add(f"{role}.{p}", rng, ("part", k, p))
         for fi, f in enumerate(species_fields):
            self._add(f"{role}.{f['name']}", (0, f["max"]), ("field", k, fi))
      least = sum(place is not None for place in places[:lo])
      most = sum(place is not None for place in places)
      self._add(COUNT_INPUT, (least, most), ("count",))
      levels = (0, level_max)
      for k, a in enumerate(AGGREGATES):
         rng = (0, level_max * most) if a == "level_sum" else (0, 1) if a == "same_species" else levels
         self._add(a, rng, ("agg", k))
      for k, cv in enumerate(contexts):
         self._add(cv["name"], cv["range"], ("context", k))
      # the words: species, types, field value names
      for i, sp in enumerate(species):
         self._word(SPECIES_WORD + ident(sp["name"]).lower(), i + 1)
      for i, t in enumerate(types):
         self._word(TYPE_WORD + ident(t).lower(), i)
      for f in species_fields:
         for i, v in enumerate(f.get("values") or []):
            self._word(f"{f['name']}.{v}", i)
      for word, value in self.record.constants.items():
         if word not in self.ranges:
            self.constants.setdefault(word, value)   # the passives' words
      ## The candidate's inputs (a pick's where).
      self.cand: dict[str, tuple[tuple[int, int], tuple[Any, ...]]] = {}
      for p, rng in zip(INPUT_PARTS, [(1, n), (1, n), (0, max(len(types) - 1, 0))]):
         self.cand[f"{CANDIDATE}.{p}"] = (rng, ("cand", p, 0))
      for fi, f in enumerate(species_fields):
         self.cand[f"{CANDIDATE}.{f['name']}"] = ((0, f["max"]), ("cand", "field", fi))
      ## The result's inputs (the level expression: its species, base stage, type and fields; a fee: its level too).
      self.result: dict[str, tuple[tuple[int, int], tuple[Any, ...]]] = {}
      for p, rng in zip(INPUT_PARTS, [(1, n), (1, n), (0, max(len(types) - 1, 0))]):
         self.result[f"{RESULT}.{p}"] = (rng, ("result", p, 0))
      for fi, f in enumerate(species_fields):
         self.result[f"{RESULT}.{f['name']}"] = ((0, f["max"]), ("result", "field", fi))
      ## The result's level (a fee only).
      self.result_level = {f"{RESULT}.level": ((1, level_max), ("result_level",))}
      ## A list's entry (its amount only): set_entry().
      self.entry: dict[str, tuple[tuple[int, int], tuple[Any, ...]]] = {}
      ## Most records the method takes.
      self.most_records = most

   def set_entry(self, values: tuple[int, int], top: int) -> None:
      """!Says what the entries of the list whose amount is compiled next are.
      @param values  the lowest and the highest value or place
      @param top     the highest amount a record has
      @return None
      """
      if ENTRY in self.roles:
         raise ManifestError(f"{self.where}: a method with {LISTS_KEY} has no slot role {ENTRY!r} (a list's amount "
                             f"reads {ENTRY}.*)")
      ranges = [values, (0, top), (0, top * self.most_records), (0, self.most_records), (0, top)]
      ## The entry inputs of this list, each with its range.
      self.entry = {f"{ENTRY}.{p}": (rng, (ENTRY, p)) for p, rng in zip(ENTRY_PARTS, ranges)}

   def _add(self, name: str, rng: tuple[int, int], access: tuple[Any, ...]) -> None:
      """!Adds one input (a second one of a name is an error: a role and a field of one name).
      @param name    input name
      @param rng     its range
      @param access  its accessor
      @return None
      """
      if name in self.access:
         raise ManifestError(f"{self.where}: {name!r} names two inputs (a record role and a species field, or a "
                             f"part); rename one")
      self.ranges[name] = rng
      self.access[name] = access

   def _word(self, word: str, value: int) -> None:
      """!Adds one word (an input of that name keeps it; another value for a word is an error).
      @param word   the word
      @param value  its value
      @return None
      """
      if word in self.ranges:
         return
      if word in self.constants and self.constants[word] != value:
         raise ManifestError(f"{self.where}: the word {word!r} names two values; rename one")
      self.constants[word] = value

   def read_name(self, name: str, kind: str) -> tuple[tuple[int, int], tuple[Any, ...]] | None:
      """!An input that only the expressions reading it hold (every slot has one per move, type, stat and element:
      too many to add them all): ROLE.stat.STAT, ROLE.R.STAT, ROLE.R.N, ROLE.knows.MOVE, ROLE.passive,
      ROLE.has_type.NAME, cand. / result.has_type.NAME, flag.NAME, var.NAME.
      @param name  a dotted name
      @param kind  view()'s kind
      @return (range, accessor), or None when it is none of them
      """
      head, tail = name.split(".", 1)
      if head in self.item_roles:
         return None
      if head in self.roles:
         if tail not in self.record.access:
            return None
         what, *found = self.record.access[tail]
         if what in ("role", "stat", "knows", "passive", "has_type"):
            return self.record.ranges[tail], (what, self.roles.index(head), *found)
         return None
      if head in GAME_REF_KINDS and self.record.access.get(name, ("",))[0] == "game":
         return self.record.ranges[name], self.record.access[name]
      if tail in self.type_words:
         if head == CANDIDATE and kind == "pick":
            return FLAG_RANGE, ("cand_type", self.type_words[tail])
         if head == RESULT and kind in ("level", "fee", ENTRY):
            return FLAG_RANGE, ("result_type", self.type_words[tail])
      return None

   def view(self, kind: str, text: str = "") -> tuple[dict[str, tuple[int, int]], dict[str, tuple[Any, ...]]]:
      """!The inputs of one kind of expression.
      @param kind  "base", "pick" (with the candidate), "level" (with the result), "fee" (with the result and its
                   level) or ENTRY (with those and a list's entry)
      @param text  the expression (read_name() adds the names only it reads)
      @return (ranges, accessors)
      """
      ranges, access = dict(self.ranges), dict(self.access)
      extra = self.cand if kind == "pick" else {**self.result, **self.result_level} if kind == "fee" else \
         self.result if kind == "level" else {**self.result, **self.result_level, **self.entry} if kind == ENTRY else {}
      for nm, (rng, acc) in extra.items():
         ranges[nm] = rng
         access[nm] = acc
      for name in DOTTED_NAME.findall(text):
         found = None if name in ranges or name in self.constants else self.read_name(name, kind)
         if found is not None:
            ranges[name], access[name] = found
      return ranges, access


class StayScope(CombineScope):
   """!What a nursery's own expressions read: the held record (STAY_RECORD), the context values and the words as a
   method over that one record has them, and the stay (nursery.STAY_PARTS)."""

   def __init__(self, combine: Mapping[str, Any], species: Sequence[Mapping[str, Any]],
                species_fields: Sequence[Mapping[str, Any]], types: Sequence[str], transform: Mapping[str, Any],
                level_max: int, max_slots: int, where: str) -> None:
      """!Builds the scope.
      @param combine         compile_combine() result (its scope: what is read of one record)
      @param species         compiled species (key order)
      @param species_fields  compiled species fields
      @param types           the types' names
      @param transform       compile_growth_rules() result
      @param level_max       highest level
      @param max_slots       most slots a nursery has
      @param where           location
      """
      super().__init__([STAY_RECORD], 1, 1, transform["scope"], species, species_fields, types,
                       transform["transformation"]["contexts"], level_max, where, combine["scope"])
      ranges = [(0, level_max), (0, level_max), (1, max_slots), (0, max_slots - 1)]
      for part, rng in zip(STAY_PARTS, ranges):
         self.ranges[part] = rng
         self.access[part] = (STAY, part)


def stay_compiler(combine: Mapping[str, Any], species: Sequence[Mapping[str, Any]],
                  species_fields: Sequence[Mapping[str, Any]], names: Mapping[str, Any], transform: Mapping[str, Any],
                  rules: Mapping[str, Any], max_slots: int, where: str) -> Callable[[str, str, str], int]:
   """!Makes what compiles the nurseries' own expressions (after the methods', in the same list).
   @param combine         compile_combine() result (its "exprs" appended to)
   @param species         compiled species (key order)
   @param species_fields  compiled species fields
   @param names           the battle's names
   @param transform       compile_growth_rules() result
   @param rules           compiled rules (level_max)
   @param max_slots       most slots a nursery has
   @param where           location
   @return (expression, owner, location) -> its id
   """
   def compile_value(text: str, owner: str, at: str) -> int:
      """!One expression."""
      scope = StayScope(combine, species, species_fields, names["types"], transform, rules["level_max"], max_slots,
                        where)
      return compile_expr(text, scope, STAY, combine["exprs"], owner, at)
   return compile_value


def cpp_access(acc: tuple[Any, ...]) -> str:
   """!The C++ of one input (inside namespace capsule::rules: `in` is combine::ValueInputs).
   @param acc  CombineScope accessor
   @return the expression
   """
   k = acc[0]
   if k == "role":
      _k, slot, rid, elem, shift, mask = acc
      get = f"combine::input_role(in, {slot}, monster::RoleId{{0x{rid:02X}}}, {elem})"
      return f"static_cast<int32_t>(({get} >> {shift}) & 0x{mask:X}u)" if mask else f"static_cast<int32_t>({get})"
   if k == "part":
      _k, slot, part = acc
      return f"combine::input_part(in, {slot}, combine::Part::{part.capitalize()})"
   if k == "field":
      _k, slot, field = acc
      return f"combine::input_field(in, {slot}, {field})"
   if k in ("stat", "knows", "has_type"):
      _k, slot, index = acc
      return f"combine::input_{k}(in, {slot}, {index})"
   if k == ITEM_KEY:
      return f"combine::input_item(in, {acc[1]})"
   if k == "passive":
      return f"combine::input_passive(in, {acc[1]})"
   if k in ("cand_type", "result_type"):
      return f"combine::{'candidate' if k == 'cand_type' else 'result'}_has_type(in, {acc[1]})"
   if k == "game":
      return f"rules::field_state({acc[1]})"
   if k == CALL:
      return "in.call.calls" if acc[1] == "calls" else f"call::list_part(in, call::ListPart::{camel(acc[1])})"
   if k in (ENTRY, STAY):
      return f"in.{k}.{acc[1]}"
   if k == "count":
      return "static_cast<int32_t>(in.count)"
   if k in ("agg", "context"):
      _k, index = acc
      return f"combine::aggregate(in, combine::Aggregate::{camel(AGGREGATES[index])})" if k == "agg" else \
         f"in.contexts[{index}]"
   if k in ("cand", "result"):
      _k, part, field = acc
      fn = "candidate_part" if k == "cand" else "result_part"
      return f"combine::{fn}(in, combine::Part::{'Field' if part == 'field' else part.capitalize()}, {field})"
   return "static_cast<int32_t>(in.result_level)"


def camel(name: str) -> str:
   """!CamelCase of a snake_case name.
   @param name  e.g. level_avg
   @return e.g. LevelAvg
   """
   return "".join(p.capitalize() for p in name.split("_"))


def compile_expr(text: Json, scope: CombineScope, kind: str, exprs: list[dict[str, Any]], owner: str,
                 where: str) -> int:
   """!One combination expression, appended to the expression list.
   @param text   the expression
   @param scope  the method's CombineScope
   @param kind   CombineScope.view()'s kind
   @param exprs  the expression list (appended to; an expression's id is its index)
   @param owner  what it belongs to (the C++ comment)
   @param where  location
   @return its id
   @throws ManifestError when it does not parse or can leave int32
   """
   if not isinstance(text, str) or not text.strip():
      raise ManifestError(f"{where}: an expression (the ruleset language)")
   ranges, access = scope.view(kind, text)
   try:
      tree = rc.parse(text, list(ranges), scope.constants, where)
      rng = rc.interval(tree, ranges, scope.constants, where, [])
   except rc.RulesetError as e:
      raise ManifestError(str(e))
   used = sorted(rc.used_inputs(tree))
   exprs.append({"tree": tree, "expr": text, "used": used, "range": rng, "owner": owner,
                 "names": {u: cpp_access(access[u]) for u in used}, "access": {u: access[u] for u in used},
                 "constants": scope.constants})
   if len(exprs) > MAX_EXPRESSIONS:
      raise ManifestError(f"{where}: more than {MAX_EXPRESSIONS} combination expressions")
   return len(exprs) - 1


# -- the sections ------------------------------------------------------------------------------------------------

def message_ids(src: Json, messages: Sequence[str | None], where: str) -> list[int]:
   """!A method's message keys at their ids.
   @param src       its messages ({moment: key} or None)
   @param messages  the battle's messages at their ids
   @param where     location
   @return MOMENTS order, NONE8 for none
   """
   src = {} if src is None else src
   check_keys(src, "combine_messages", where)
   known = [m for m in messages if m is not None]
   out = []
   for moment in MOMENTS:
      key = src.get(moment)
      if key is None:
         out.append(NONE8)
         continue
      if not isinstance(key, str) or key not in known:
         raise ManifestError(f"{where}.{moment}: {key!r} is not one of the battle's messages")
      out.append(list(messages).index(key))
   return out


def group_value(v: Json, key: str, fields: Mapping[str, Mapping[str, Any]], types: Sequence[str],
                where: str) -> int:
   """!A table key's value (a field value name or number, or a type name).
   @param v       the manifest's value
   @param key     the table's key (a field name or TYPE_KEY)
   @param fields  species fields by name
   @param types   the types' names
   @param where   location
   @return the number
   """
   if key == TYPE_KEY:
      if v not in types:
         raise ManifestError(f"{where}: {v!r} is not a type ({', '.join(types)})")
      return list(types).index(v)
   f = fields[key]
   if isinstance(v, str):
      if v not in (f.get("values") or []):
         raise ManifestError(f"{where}: {v!r} is not a value of {key!r} ({', '.join(f.get('values') or []) or 'none'})")
      return f["values"].index(v)
   return integer(v, 0, f["max"], where)


def compile_tables(src: Json, roles: Sequence[str], fields: Mapping[str, Mapping[str, Any]], types: Sequence[str],
                   where: str, records: Sequence[int | None] = ()) -> dict[str, dict[str, Any]]:
   """!A method's tables.
   @param src     its tables ({name: table} or None)
   @param roles   its slot roles
   @param fields  species fields by name
   @param types   the types' names
   @param where   location
   @param records record_places() of the slots (none: every slot takes a record)
   @return name -> {"key", "key_kind", "field", "inputs", "symmetric", "cells" [(a, b, value)]}
   """
   src = {} if src is None else src
   if not isinstance(src, dict) or len(src) > MAX_TABLES:
      raise ManifestError(f"{where}: {{name: table}}, at most {MAX_TABLES}")
   out = {}
   for name, t in src.items():
      w = f"{where}.{name}"
      if not NAME.fullmatch(str(name)):
         raise ManifestError(f"{w}: a table's name is a lower-case identifier")
      check_keys(t, "combine_table", w)
      key = t.get("key")
      if key != TYPE_KEY and key not in fields:
         raise ManifestError(f"{w}.key: a species field ({', '.join(fields) or 'none declared'}) or {TYPE_KEY!r}")
      inputs = t.get("inputs", [0, 1])
      if not (isinstance(inputs, list) and len(inputs) == PAIR and all(isinstance(i, int) and 0 <= i < len(roles)
                                                                        for i in inputs) and inputs[0] != inputs[1]):
         raise ManifestError(f"{w}.inputs: two different input slots (0 to {len(roles) - 1})")
      if records and any(records[i] is None for i in inputs):
         raise ManifestError(f"{w}.inputs: a table is keyed by records' species, not by an item slot")
      sym = t.get("symmetric", True)
      if not isinstance(sym, bool):
         raise ManifestError(f"{w}.symmetric: true or false")
      cells = t.get("cells", [])
      if not isinstance(cells, list) or len(cells) > MAX_CELLS:
         raise ManifestError(f"{w}.cells: a list of [a, b, value], at most {MAX_CELLS}")
      seen = set()
      rows = []
      for j, cell in enumerate(cells):
         cw = f"{w}.cells[{j}]"
         if not isinstance(cell, list) or len(cell) != PAIR + 1:
            raise ManifestError(f"{cw}: [a, b, value]")
         a, b, v = (group_value(x, key, fields, types, cw) for x in cell)
         pair = (min(a, b), max(a, b)) if sym else (a, b)
         if pair in seen:
            raise ManifestError(f"{cw}: the pair {cell[0]!r}, {cell[1]!r} is given twice")
         seen.add(pair)
         rows.append((a, b, v))
      out[name] = {"key": key, "key_kind": KEY_KINDS.index("type" if key == TYPE_KEY else "field"),
                   "field": NONE8 if key == TYPE_KEY else list(fields).index(key), "inputs": list(inputs),
                   "symmetric": sym, "cells": rows, "names": [list(c) for c in cells]}
   return out


def matcher(v: Json, species_index: Mapping[str, int], fields: Mapping[str, Mapping[str, Any]],
            types: Sequence[str], where: str, condition: Callable[[Json, str], int],
            items: Sequence[str] = ()) -> tuple[int, int, int]:
   """!A recipe matcher.
   @param v              a species name, "any", {FIELD: VALUE}, {"type": TYPE}, {"item": ITEM} or {"when": EXPR}
   @param species_index  species name -> index
   @param fields         species fields by name
   @param types          the types' names
   @param where          location
   @param condition      compiles a condition over the input's record (expression, location) to its growth rule
   @param items          the items' names
   @return (MATCHER_KINDS index, field index or NONE8, value)
   """
   if v == ANY_MATCHER and ANY_MATCHER not in species_index:
      return (MATCHER_KINDS.index(ANY_MATCHER), NONE8, 0)
   if isinstance(v, str):
      if v not in species_index:
         raise ManifestError(f"{where}: {v!r} is not a species")
      return (0, NONE8, species_index[v])
   if not isinstance(v, dict) or len(v) != 1:
      raise ManifestError(f"{where}: a species name, {ANY_MATCHER!r}, {{FIELD: VALUE}}, {{\"type\": TYPE}}, "
                          f"{{\"{ITEM_KEY}\": ITEM}} or {{\"{WHEN_KEY}\": EXPR}}")
   key, value = next(iter(v.items()))
   if key == WHEN_KEY and key not in fields:
      if not isinstance(value, str) or not value.strip():
         raise ManifestError(f"{where}.{WHEN_KEY}: an expression over the input's record")
      return (MATCHER_KINDS.index(WHEN_KEY), NONE8, condition(value, f"{where}.{WHEN_KEY}"))
   if key == ITEM_KEY and key not in fields:
      return (MATCHER_KINDS.index(ITEM_KEY), NONE8, item_id(value, items, f"{where}.{ITEM_KEY}"))
   if key == TYPE_KEY:
      return (MATCHER_KINDS.index("type"), NONE8, group_value(value, key, fields, types, where))
   if key not in fields:
      raise ManifestError(f"{where}: {key!r} is not a species field ({', '.join(fields) or 'none declared'})")
   return (MATCHER_KINDS.index("field"), list(fields).index(key), group_value(value, key, fields, types, where))


def item_id(name: Json, items: Sequence[str], where: str) -> int:
   """!An item's id.
   @param name   its name
   @param items  the items' names
   @param where  location
   @return the id (1 for the first item)
   @throws ManifestError for an unknown name
   """
   if not isinstance(name, str) or name not in items:
      raise ManifestError(f"{where}: {name!r} is not an item")
   return list(items).index(name) + 1


def compile_slot(slot: Mapping[str, Any], after: str, items: Sequence[str], where: str) -> dict[str, Any]:
   """!What a slot takes and what happens to it (its requirement and quantity apart: they are expressions).
   @param slot   the manifest's slot
   @param after  the method's afterwards
   @param items  the items' names
   @param where  location
   @return {"kind" (SLOT_KINDS), "items" (ids; none for any item or a record), "any" (any item), "afterwards"}
   """
   out: dict[str, Any] = {"kind": SLOT_KINDS[int(is_item_slot(slot))], "items": [], "any": False,
                          "afterwards": slot.get("afterwards", after)}
   if not is_item_slot(slot):
      return out
   given = slot[ITEM_KEY]
   if given == ANY_MATCHER and given not in items:
      out["any"] = True
      return out
   names = given if isinstance(given, list) else [given]
   if not 1 <= len(names) <= MAX_SLOT_ITEMS or len({str(n) for n in names}) != len(names):
      raise ManifestError(f"{where}.{ITEM_KEY}: an item, a list of 1 to {MAX_SLOT_ITEMS} different items or "
                          f"{ANY_MATCHER!r}")
   out["items"] = [item_id(n, items, f"{where}.{ITEM_KEY}") for n in names]
   return out


def compile_quantity(src: Json, scope: CombineScope, exprs: list[dict[str, Any]], owner: str, where: str) -> int:
   """!An item slot's quantity.
   @param src    a number, an expression over the method, or None (one)
   @param scope  the method's scope
   @param exprs  the expression list
   @param owner  the C++ comment
   @param where  location
   @return its expression's id, or NO_EXPR for one
   """
   if src is None or (src == 1 and not isinstance(src, bool)):
      return NO_EXPR
   if not isinstance(src, str):
      src = str(integer(src, 1, MAX_QUANTITY, where))
   return compile_expr(src, scope, "base", exprs, owner, where)


def compile_pick(src: Json, scope: CombineScope, fields: Mapping[str, Mapping[str, Any]],
                 exprs: list[dict[str, Any]], owner: str, where: str) -> dict[str, Any]:
   """!A table rule's pick.
   @param src     the pick (an expression or {where, order, choose, else})
   @param scope   the method's scope
   @param fields  species fields by name
   @param exprs   the expression list
   @param owner   the C++ comment
   @param where   location
   @return {"where" (expr id or NO_EXPR), "order" (field index or NONE8), "choose", "else"}
   """
   if src is None:
      src = {}
   if isinstance(src, str):
      src = {"where": src}
   check_keys(src, "combine_pick", where)
   cond = src.get("where")
   wid = NO_EXPR if cond is None else compile_expr(cond, scope, "pick", exprs, owner, f"{where}.where")
   order = src.get("order", ORDER_INDEX)
   if order != ORDER_INDEX and order not in fields:
      raise ManifestError(f"{where}.order: {ORDER_INDEX!r} or a species field ({', '.join(fields) or 'none'})")
   choose = src.get("choose", PICK_CHOICES[0])
   if choose not in PICK_CHOICES:
      raise ManifestError(f"{where}.choose: one of {', '.join(PICK_CHOICES)}")
   other = src.get("else", PICK_ELSE[0])
   if other not in PICK_ELSE:
      raise ManifestError(f"{where}.else: one of {', '.join(PICK_ELSE)}")
   return {"where": wid, "order": NONE8 if order == ORDER_INDEX else list(fields).index(order),
           "order_name": order, "choose": choose, "else": other}


def compile_chance(src: Json, scope: CombineScope, exprs: list[dict[str, Any]], owner: str,
                   where: str) -> tuple[int, int]:
   """!A result rule's chance.
   @param src    {"value": EXPR, "out_of": N}, or None (always)
   @param scope  the method's scope
   @param exprs  the expression list
   @param owner  the C++ comment
   @param where  location
   @return (its expression's id or NO_EXPR, what it is out of)
   """
   if src is None:
      return NO_EXPR, 1
   check_keys(src, "combine_chance", where)
   out_of = integer(src.get("out_of", DEFAULT_OUT_OF), 1, MAX_OUT_OF, f"{where}.out_of")
   return compile_expr(src.get("value"), scope, "base", exprs, owner, f"{where}.value"), out_of


def compile_weight(src: Json, scope: CombineScope, exprs: list[dict[str, Any]], owner: str, where: str) -> int:
   """!A result rule's weight.
   @param src    a whole number or an expression (which reads the result too), or None (1)
   @param scope  the method's scope
   @param exprs  the expression list
   @param owner  the C++ comment
   @param where  location
   @return its expression's id, or NO_EXPR
   """
   if src is None:
      return NO_EXPR
   if not isinstance(src, str):
      src = str(integer(src, 1, MAX_WEIGHT, where))
   return compile_expr(src, scope, "fee", exprs, owner, where)


def compile_moves(src: Json, move_slots: int, where: str, roles: Sequence[str] = (),
                  records: Sequence[int | None] = ()) -> dict[str, Any]:
   """!A method's move sources.
   @param src         its moves section (None: the result keeps its own moves)
   @param move_slots  the layout's move slots
   @param where       location
   @param roles       the method's slot roles (a source's `from`)
   @param records     record_places() of the slots (none: every slot takes a record)
   @return {"sources" [{"kind", "limit", "on", "all", "from" (a role or None), "from_slot"}], "limit", "chooser",
           "fill", "push"}
   """
   src = {} if src is None else src
   check_keys(src, "combine_moves", where)
   sources = src.get("sources", [])
   if not isinstance(sources, list) or len(sources) > MAX_SOURCES:
      raise ManifestError(f"{where}.sources: a list of at most {MAX_SOURCES} sources")
   places = {role: place for role, place in zip(roles, records or range(len(roles))) if place is not None}
   out = []
   kinds = set()
   for j, s in enumerate(sources):
      sw = f"{where}.sources[{j}]"
      check_keys(s, "combine_source", sw)
      kind = s.get("kind")
      if kind not in MOVE_SOURCES or kind in kinds:
         raise ManifestError(f"{sw}.kind: one of {', '.join(MOVE_SOURCES)} (each once)")
      kinds.add(kind)
      limit = integer(s.get("limit", 0), 0, MAX_CANDIDATES, f"{sw}.limit")
      on = s.get("on", True)
      every = s.get("all", False)
      if not isinstance(on, bool) or not isinstance(every, bool):
         raise ManifestError(f"{sw}: on / all are true or false")
      if every and kind != "combine_moves":
         raise ManifestError(f"{sw}.all: only combine_moves takes the whole list")
      # One input's moves only (its slot role), in its move slot order
      role = s.get(FROM_KEY)
      if role is not None and role not in places:
         raise ManifestError(f"{sw}.{FROM_KEY}: a slot role of the method ({', '.join(places) or 'none'})")
      if role is not None and every:
         raise ManifestError(f"{sw}: all takes the whole list; {FROM_KEY} reads one input's moves (not both)")
      out.append({"kind": kind, "limit": limit, "on": on, "all": every, "from": role,
                  "from_slot": places[role] if role is not None else ANY_INPUT})
   limit = integer(src.get("limit", move_slots), 1, move_slots, f"{where}.limit")
   chooser = src.get("chooser", CHOOSERS[0])
   if chooser not in CHOOSERS:
      raise ManifestError(f"{where}.chooser: one of {', '.join(CHOOSERS)}")
   fill = src.get("fill", True)
   push = src.get(PUSH_KEY, False)
   if not isinstance(fill, bool) or not isinstance(push, bool):
      raise ManifestError(f"{where}: fill / {PUSH_KEY} are true or false")
   return {"sources": out, "limit": limit, "chooser": chooser, "fill": fill, "push": push}


def list_counts(layout: Mapping[str, Any]) -> dict[str, int]:
   """!The roles a result can inherit as a list: stored per-stat and custom ones.
   @param layout  compiled layout
   @return role -> its elements
   """
   counts: dict[str, int] = {}
   for name in [*PER_STAT_ROLES, *layout["custom_ids"]]:
      info = role_info(layout, name)
      if info is None:
         continue
      _rid, bits, elements = info
      if MIN_LIST_ELEMENTS <= elements <= MAX_LIST_ELEMENTS and bits <= MAX_LIST_BITS:
         counts[name] = elements
   return counts


def list_roles(src: Json, layout: Mapping[str, Any], where: str) -> tuple[str, tuple[int, int], tuple[int, int] | None]:
   """!Checks the roles of one list.
   @param src     the list
   @param layout  compiled layout
   @param where   location
   @return (one of LIST_ENTRIES, (the role's id, its elements), (the amounts' id, the highest amount) or None)
   @throws ManifestError for a role that is no list, or amounts that do not lie beside it
   """
   custom = layout["custom_ids"]
   counts = list_counts(layout)
   role = src.get("role")
   if role not in counts:
      raise ManifestError(f"{where}.role: a stored per-stat or custom role of {MIN_LIST_ELEMENTS} to "
                          f"{MAX_LIST_ELEMENTS} elements of at most {MAX_LIST_BITS} bits "
                          f"({', '.join(counts) or 'the layout has none'})")
   rid, count = role_info(layout, role)[0], counts[role]
   entries = src.get(LIST_ENTRIES_KEY, LIST_ENTRIES[0] if role in custom else LIST_ENTRIES[1])
   if entries not in LIST_ENTRIES or (role not in custom and entries != LIST_ENTRIES[1]):
      raise ManifestError(f"{where}.{LIST_ENTRIES_KEY}: one of {', '.join(LIST_ENTRIES)} (a per-stat role: "
                          f"{LIST_ENTRIES[1]})")
   amounts = src.get(LIST_AMOUNTS_KEY)
   if amounts is None:
      return entries, (rid, count), None
   if entries != LIST_ENTRIES[0]:
      raise ManifestError(f"{where}.{LIST_AMOUNTS_KEY}: the places are amounts themselves; only a list of values has "
                          f"amounts beside it")
   if amounts == role or amounts not in custom or counts.get(amounts) != count:
      raise ManifestError(f"{where}.{LIST_AMOUNTS_KEY}: another custom role of {count} elements")
   return entries, (rid, count), (role_info(layout, amounts)[0], role_max_value(layout, amounts))


def list_names(src: Json, stats: Sequence[Mapping[str, Any]], places: int | None, enc: Any,
               where: str) -> tuple[str, list[str], list[Any]]:
   """!What the entries of a list are called.
   @param src     its names (None: the default)
   @param stats   compiled stats of a per-stat role's places, else none
   @param places  how many places it has, or None for a list of values
   @param enc     this compile's text encoders
   @param where   location
   @return (one of LIST_NAMES, the names, their texts' codes)
   """
   if src is None:
      return (OWN_NAMES, [st["name"] for st in stats], [st["label"] for st in stats]) if stats else \
         (LIST_NAMES[0], [], [])
   if isinstance(src, str) and src in LIST_NAMES and src != OWN_NAMES:
      return src, [], []
   if not isinstance(src, list) or not 1 <= len(src) <= MAX_LIST_NAMES or \
         any(not isinstance(x, str) or not 1 <= len(x) <= MAX_LABEL_CHARS for x in src):
      words = ", ".join(x for x in LIST_NAMES if x != OWN_NAMES)
      raise ManifestError(f"{where}: one of {words}, or a list of 1 to {MAX_LIST_NAMES} texts of at most "
                          f"{MAX_LABEL_CHARS} characters")
   if places is not None and len(src) != places:
      raise ManifestError(f"{where}: a name for each of the {places} places")
   return OWN_NAMES, list(src), [enc.text(text, f"{where}[{k}]") for k, text in enumerate(src)]


def compile_lists(src: Json, layout: Mapping[str, Any], rec: Mapping[str, Any], scope: CombineScope,
                  exprs: list[dict[str, Any]], stats: Sequence[Mapping[str, Any]], enc: Any,
                  where: str) -> list[dict[str, Any]]:
   """!The lists a method's result inherits by choice.
   @param src     its lists section (None: none)
   @param layout  compiled layout
   @param rec     the method (method_records())
   @param scope   its scope
   @param exprs   the expression list
   @param stats   compiled stats (a per-stat role's names)
   @param enc     this compile's text encoders
   @param where   location
   @return [{"role", "rid", "count", "entries", "amounts" (a role or None), "amounts_rid", "top" (the highest amount),
           "from", "from_slot", "limit", "chooser", "fill", "amount" (expression id), "name_kind", "names", "codes"}]
   """
   src = [] if src is None else src
   if not isinstance(src, list) or len(src) > MAX_LISTS:
      raise ManifestError(f"{where}: a list of at most {MAX_LISTS} lists")
   places = {role: place for role, place in zip(rec["roles"], rec["records"]) if place is not None}
   out: list[dict[str, Any]] = []
   used: set[str] = set()
   for k, s in enumerate(src):
      w = f"{where}[{k}]"
      check_keys(s, "combine_list", w)
      entries, (rid, count), beside = list_roles(s, layout, w)
      mine = {s["role"], s.get(LIST_AMOUNTS_KEY)} - {None}
      if mine & used:
         raise ManifestError(f"{w}: {', '.join(sorted(mine & used))} is in another list of the method already")
      used |= mine
      by_place = entries == LIST_ENTRIES[1]
      role_top = role_max_value(layout, s["role"])
      top = role_top if by_place else beside[1] if beside is not None else 1
      from_role = s.get(FROM_KEY)
      if from_role is not None and from_role not in places:
         raise ManifestError(f"{w}.{FROM_KEY}: a slot role of the method that takes a record "
                             f"({', '.join(places) or 'none'})")
      chooser, fill = s.get("chooser", CHOOSERS[0]), s.get("fill", True)
      if chooser not in CHOOSERS:
         raise ManifestError(f"{w}.chooser: one of {', '.join(CHOOSERS)}")
      if not isinstance(fill, bool):
         raise ManifestError(f"{w}.fill: true or false")
      amount = NO_EXPR
      if s.get(LIST_AMOUNT_KEY) is not None:
         scope.set_entry((0, count - 1) if by_place else (1, role_top), top)
         amount = compile_expr(s[LIST_AMOUNT_KEY], scope, ENTRY, exprs, f"{rec['name']} {s['role']} amount",
                               f"{w}.{LIST_AMOUNT_KEY}")
      kind, names, codes = list_names(s.get("names"), stats if s["role"] in PER_STAT_ROLES else [],
                                      count if by_place else None, enc, f"{w}.names")
      out.append({"role": s["role"], "rid": rid, "count": count, LIST_ENTRIES_KEY: entries,
                  LIST_AMOUNTS_KEY: s.get(LIST_AMOUNTS_KEY),
                  "amounts_rid": beside[0] if beside is not None else NO_ROLE,
                  "top": top, "from": from_role, "from_slot": places[from_role] if from_role is not None else ANY_INPUT,
                  "limit": integer(s.get("limit", count), 1, count, f"{w}.limit"), "chooser": chooser, "fill": fill,
                  LIST_AMOUNT_KEY: amount, "name_kind": kind, "names": names, "codes": codes})
   return out


def combine_moves_of(entries: Sequence[Json], species: Sequence[Mapping[str, Any]], moves: Sequence[str],
                     where: str) -> list[list[int]]:
   """!Each species' combine_moves (battle.json species[].combine_moves), in the compiled species' order.
   @param entries  the manifest's species
   @param species  compiled species (key order)
   @param moves    the moves' names
   @param where    location
   @return move indices per species
   """
   raw = {e.get("name"): (k, e) for k, e in enumerate(entries)}
   out = []
   for sp in species:
      k, e = raw[sp["name"]]
      lst = e.get("combine_moves", [])
      w = f"{where}: species[{k}] ({sp['name']}).combine_moves"
      if not isinstance(lst, list) or len(lst) > MAX_COMBINE_MOVES or len(set(map(str, lst))) != len(lst):
         raise ManifestError(f"{w}: a list of move names (each once), at most {MAX_COMBINE_MOVES}")
      for m in lst:
         if m not in moves:
            raise ManifestError(f"{w}: {m!r} is not a move")
      out.append([list(moves).index(m) for m in lst])
   return out


def base_stages(transform: Mapping[str, Any], count: int) -> list[int]:
   """!Each species' base stage: the transformation rules walked backwards (the first species, by index, that
   transforms into it, until none does).
   @param transform  compile_growth_rules() result
   @param count      species count
   @return species index per species
   """
   parent = [NONE16] * count
   for si, sg in enumerate(transform["species"]):
      for t in sg["transforms"]:
         if parent[t["into"]] == NONE16 and t["into"] != si:
            parent[t["into"]] = si
   out = []
   for si in range(count):
      cur, steps = si, 0
      while parent[cur] != NONE16 and steps < count:
         cur, steps = parent[cur], steps + 1
      out.append(cur)
   return out


def compile_combine(b: Mapping[str, Any], layout: Mapping[str, Any], species: Sequence[Mapping[str, Any]],
                    species_fields: Sequence[Mapping[str, Any]], names: Mapping[str, Any],
                    transform: Mapping[str, Any], rules: Mapping[str, Any], limits: Mapping[str, int],
                    messages: Sequence[str | None], enc: Any, swhere: str, where: str,
                    refs: Sequence[tuple[str, str]] = (),
                    stats: Sequence[Mapping[str, Any]] = ()) -> dict[str, Any]:
   """!The structure's combination methods with their rules (the slots' requirements and the recipes' conditions
   appended to the growth rules).
   @param b               the merged battle manifest
   @param layout          compiled layout
   @param species         compiled species (key order)
   @param species_fields  compiled species fields
   @param names           the battle's names (types, moves, passives)
   @param transform       compile_growth_rules() result (its scope and rule list; the field actions' words added)
   @param rules           compiled rules (level_max)
   @param limits          the platform's limits (max_combine_inputs)
   @param messages        the battle's messages at their ids
   @param enc             this compile's text encoders (the labels)
   @param swhere          location of the structure manifest
   @param where           location of battle.json
   @param refs            the flags and variables the expressions read (field.game_refs(), the bank's order)
   @param stats           compiled stats (what menus call a per-stat role's places)
   @return {"methods", "exprs", "combine_moves" (per species), "base" (per species), "slot_roles", "scope" (what a
           condition over one input reads, or None without methods)}
   """
   records = method_records(b.get(COMBINE_KEY), limits["max_combine_inputs"], swhere)
   entries = b.get("species", [])
   cmoves = combine_moves_of(entries, species, names["moves"], where)
   if not records:
      return {"methods": [], "exprs": [], "combine_moves": cmoves, "base": [], "slot_roles": {}, "scope": None}
   when = transform["scope"]
   contexts = transform["transformation"]["contexts"]
   fields = {f["name"]: f for f in species_fields}
   sindex = {sp["name"]: i for i, sp in enumerate(species)}
   types = names["types"]
   level_max = rules["level_max"]
   record = requirement_scope(when, species, species_fields, types, names["moves"], names["passives"], refs)
   exprs: list[dict[str, Any]] = []

   def add_condition(text: str, owner: str, at: str) -> int:
      """!A condition over one input's record, as one more growth rule."""
      rule = compile_rule(text, [LEAD_TRIGGER], record, at)
      rule["owner"] = owner
      rule["scope"] = record
      transform["rules"].append(rule)
      if len(transform["rules"]) > MAX_GROWTH_RULES:
         raise ManifestError(f"{at}: more than {MAX_GROWTH_RULES} conditions in all")
      return len(transform["rules"]) - 1
   methods = []
   for i, rec in enumerate(records):
      m = rec["source"]
      w = f"{swhere}: {COMBINE_KEY}[{i}] ({rec['name']})"
      scope = CombineScope(rec["roles"], rec["min"], rec["max"], when, species, species_fields, types, contexts,
                           level_max, w, record, rec["records"], len(names["items"]))
      after = m.get("afterwards", AFTERWARDS[0])
      if after not in AFTERWARDS:
         raise ManifestError(f"{w}.afterwards: one of {', '.join(AFTERWARDS)}")
      takes = [compile_slot(sl, after, names["items"], f"{w}.inputs.slots[{k}]") for k, sl in enumerate(rec["slots"])]
      slots = []
      for k, sl in enumerate(rec["slots"]):
         req = sl.get("requires")
         if req is None:
            slots.append(NO_EXPR)
            continue
         slots.append(add_condition(req, f"{COMBINE_KEY}:{rec['name']}.{rec['roles'][k]}",
                                    f"{w}.inputs.slots[{k}].requires"))
      for k, (sl, take) in enumerate(zip(rec["slots"], takes)):
         take["quantity"] = compile_quantity(sl.get(QUANTITY_KEY), scope, exprs,
                                             f"{rec['name']} {rec['roles'][k]} quantity",
                                             f"{w}.inputs.slots[{k}].{QUANTITY_KEY}")
      held = compile_held(m.get(HELD_KEY, HELD_ITEMS[0]), rec["kind"], layout, f"{w}.{HELD_KEY}")
      odds = fee = NO_EXPR
      if m.get("odds") is not None:
         check_keys(m["odds"], "combine_value", f"{w}.odds")
         odds = compile_expr(m["odds"].get("value"), scope, "base", exprs, f"{rec['name']} odds", f"{w}.odds.value")
      if m.get("fee") is not None:
         check_keys(m["fee"], "combine_value", f"{w}.fee")
         fee = compile_expr(m["fee"].get("value"), scope, "fee", exprs, f"{rec['name']} fee", f"{w}.fee.value")
      level = compile_expr(m.get("level", DEFAULT_LEVEL), scope, "level", exprs, f"{rec['name']} level",
                           f"{w}.level")
      tables = compile_tables(m.get("tables"), rec["roles"], fields, types, f"{w}.tables", rec["records"])
      results = m.get("results", [])
      if not isinstance(results, list) or not results or len(results) > MAX_RULES:
         raise ManifestError(f"{w}.results: 1 to {MAX_RULES} result rules")
      chooser = m.get(RESULT_CHOOSER_KEY, RESULT_CHOOSERS[0])
      if chooser not in RESULT_CHOOSERS:
         raise ManifestError(f"{w}.{RESULT_CHOOSER_KEY}: one of {', '.join(RESULT_CHOOSERS)}")
      offers = chooser != RESULT_CHOOSERS[0]
      rules_out = []
      for j, r in enumerate(results):
         rw = f"{w}.results[{j}]"
         check_keys(r, "combine_rule", rw)
         kinds = [k for k in RULE_KINDS if k in r]
         if len(kinds) != 1:
            raise ManifestError(f"{rw}: one of recipe (with result), table (with pick) or expression")
         kind = kinds[0]
         owner = f"{rec['name']} rule {j}"
         rule: dict[str, Any] = {"kind": kind, "when": NO_EXPR, "expr": NO_EXPR, "matchers": [], "table": None,
                                 "result": NONE16, "pick": None}
         if "when" in r:
            rule["when"] = compile_expr(r["when"], scope, "base", exprs, f"{owner} when", f"{rw}.when")
         rule["chance"], rule["out_of"] = compile_chance(r.get(CHANCE_KEY), scope, exprs, f"{owner} chance",
                                                         f"{rw}.{CHANCE_KEY}")
         if WEIGHT_KEY in r and not offers:
            raise ManifestError(f"{rw}.{WEIGHT_KEY}: only a method whose {RESULT_CHOOSER_KEY} is not "
                                f"{RESULT_CHOOSERS[0]!r} weighs its results")
         rule[WEIGHT_KEY] = compile_weight(r.get(WEIGHT_KEY), scope, exprs, f"{owner} weight", f"{rw}.{WEIGHT_KEY}")
         if kind == "recipe":
            lst = r["recipe"]
            if not isinstance(lst, list) or not rec["min"] <= len(lst) <= rec["max"]:
               raise ManifestError(f"{rw}.recipe: {rec['min']} to {rec['max']} matchers (one per input)")
            named = f"{COMBINE_KEY}:{rec['name']} rule {j}"
            rule["matchers"] = [matcher(x, sindex, fields, types, f"{rw}.recipe[{q}]",
                                        lambda text, at, who=named: add_condition(text, who, at), names["items"])
                                for q, x in enumerate(lst)]
            res = r.get("result")
            if res not in sindex:
               raise ManifestError(f"{rw}.result: a species")
            rule["result"] = sindex[res]
            rule["result_name"] = res
         elif kind == "table":
            if r["table"] not in tables:
               raise ManifestError(f"{rw}.table: one of the method's tables ({', '.join(tables) or 'none'})")
            rule["table"] = list(tables).index(r["table"])
            rule["table_name"] = r["table"]
            rule["pick"] = compile_pick(r.get("pick"), scope, fields, exprs, f"{owner} pick", f"{rw}.pick")
            if rule["pick"]["choose"] == EVERY and not offers:
               raise ManifestError(f"{rw}.pick.choose: {EVERY!r} needs a method whose {RESULT_CHOOSER_KEY} is not "
                                   f"{RESULT_CHOOSERS[0]!r}")
         else:
            rule["expr"] = compile_expr(r["expression"], scope, "base", exprs, f"{owner} expression",
                                        f"{rw}.expression")
         if kind != "recipe" and "result" in r:
            raise ManifestError(f"{rw}.result: only a recipe names its result")
         if kind != "table" and "pick" in r:
            raise ManifestError(f"{rw}.pick: only a table rule picks")
         rules_out.append(rule)
      delivery = m.get("delivery", DELIVERIES[0])
      if delivery not in DELIVERIES:
         raise ManifestError(f"{w}.delivery: one of {', '.join(DELIVERIES)}")
      eggs = m.get("allow_eggs", False)
      if not isinstance(eggs, bool):
         raise ManifestError(f"{w}.allow_eggs: true or false")
      # An egg delivery's cycle length (the hatch counter starts at the species' cycles times it)
      if "cycle_steps" in m and delivery != "egg":
         raise ManifestError(f"{w}.cycle_steps: only a method delivering eggs counts egg cycles")
      cycle = integer(m.get("cycle_steps", DEFAULT_CYCLE_STEPS), 1, MAX_CYCLE_STEPS, f"{w}.cycle_steps")
      moves = compile_moves(m.get("moves"), layout["move_slots"], f"{w}.moves", rec["roles"], rec["records"])
      lists = compile_lists(m.get(LISTS_KEY), layout, rec, scope, exprs, stats, enc, f"{w}.{LISTS_KEY}")
      boxes = m.get(FROM_BOXES_KEY, False)
      if not isinstance(boxes, bool):
         raise ManifestError(f"{w}.{FROM_BOXES_KEY}: true or false")
      if boxes and rec["kind"] == KINDS[0]:
         raise ManifestError(f"{w}.{FROM_BOXES_KEY}: a nursery method takes the records left in its nursery")
      flags = (FLAG_FILL if moves["fill"] else 0) | (FLAG_ALLOW_EGGS if eggs else 0) | \
         (FLAG_PUSH if moves["push"] else 0) | (FLAG_FROM_BOXES if boxes else 0)
      methods.append({**{k: rec[k] for k in ("name", "label", "kind", "min", "max", "roles", "records")},
                      "label_text": enc.text(rec["label"], f"{w}.label"),
                      "slots": slots, "takes": takes, HELD_KEY: held,
                      "requires": [sl.get("requires") for sl in rec["slots"]], "odds": odds, "fee": fee,
                      "level": level, "tables": tables, "rules": rules_out, "afterwards": after,
                      RESULT_CHOOSER_KEY: chooser,
                      "delivery": delivery, "allow_eggs": eggs, FROM_BOXES_KEY: boxes, "moves": moves,
                      LISTS_KEY: lists, "flags": flags,
                      "cycle_steps": cycle if delivery == "egg" else 0,
                      "messages": message_ids(m.get("messages"), messages, f"{w}.messages"),
                      "message_keys": dict(m.get("messages") or {})})
   return {"methods": methods, "exprs": exprs, "combine_moves": cmoves,
           "base": base_stages(transform, len(species)), "slot_roles": slot_roles(records), "scope": record}


def compile_held(value: Json, kind: str, layout: Mapping[str, Any], where: str) -> str:
   """!Where the items that consumed records hold go.
   @param value   the method's held_items
   @param kind    the method's kind
   @param layout  compiled layout
   @param where   location
   @return one of HELD_ITEMS
   @throws ManifestError for another word, a nursery method or a layout without held items
   """
   if value not in HELD_ITEMS:
      raise ManifestError(f"{where}: one of {', '.join(HELD_ITEMS)}")
   if value != HELD_ITEMS[0] and kind != IMMEDIATE:
      raise ManifestError(f"{where}: a nursery has no bag at hand; only {HELD_ITEMS[0]!r}")
   if value != HELD_ITEMS[0] and HELD_ROLE not in layout["roles"]:
      raise ManifestError(f"{where}: the monster layout has no {HELD_ROLE} role")
   return str(value)


def reads_fields(cb: Mapping[str, Any]) -> bool:
   """!Whether combination reads a species field at run time (rules::species_field_of() then needs the table).
   @param cb  compile_combine() result (with its "eggs")
   @return true for an expression, a matcher, a table's key, a pick's order or the eggs' hatch cycles reading one
   """
   if cb.get("eggs") is not None:
      return True   # the hatch counter starts at the species' cycles field
   field = MATCHER_KINDS.index("field")
   if any("field" in a[:PAIR] for e in cb["exprs"] for a in e["access"].values()):
      return True   # ("field", slot, k), ("cand" or "result", "field", k)
   return any(t["key"] != TYPE_KEY for m in cb["methods"] for t in m["tables"].values()) or \
      any(mt[0] == field for m in cb["methods"] for r in m["rules"] for mt in r["matchers"]) or \
      any(r["pick"] is not None and r["pick"]["order"] != NONE8 for m in cb["methods"] for r in m["rules"])


# -- C++ -------------------------------------------------------------------------------------------------------

def emit_combine(c: Mapping[str, Any]) -> list[str]:
   """!C++ of capsule::combine::kCombine (include/capsule/combine/data.h) and rules::combine_value() (in the generated
   battle.cpp; a battle without methods gets the empty tables).
   @param c  compile_battle() result
   @return lines
   """
   cb = c["combine"]
   L = ["namespace capsule::rules {", "",
        "/// A combination expression's value (generated from the combine methods).",
        "int32_t combine_value(int32_t expr, const combine::ValueInputs& in) {"]
   if not cb["exprs"]:
      L += ["    (void)expr;", "    (void)in;", "    return 0;   // no combination expressions", "}", ""]
   else:
      L.append("    switch (expr) {")
      for k, e in enumerate(cb["exprs"]):
         L.append(f"    case {k}:   // {e['owner']}: {e['expr']}")
         L.append(f"        return {rc.to_cpp(e['tree'], e['constants'], e['names'])};")
      L += ["    default:", "        (void)in;", "        return 0;", "    }", "}", ""]
   L += ["} // namespace capsule::rules", "", "namespace capsule::combine {", "", "namespace {", ""]
   methods = cb["methods"]
   # SlotData {requires (growth rule), quantity, first item, item count, kind, afterwards, record, reserved}
   L.append("const SlotData kSlots[] = {")
   slot_items: list[int] = []
   for m in methods:
      for k, (rid, take) in enumerate(zip(m["slots"], m["takes"])):
         place = m["records"][k]
         L.append(f"    {{0x{rid:04X}, 0x{take['quantity']:04X}, {len(slot_items)}, {len(take['items'])}, "
                  f"static_cast<SlotKind>({SLOT_KINDS.index(take['kind'])}), "
                  f"static_cast<Afterwards>({SLOT_AFTERWARDS.index(take['afterwards'])}), "
                  f"0x{NO_RECORD if place is None else place:02X}, 0}},   // {m['name']}.{m['roles'][k]}")
         slot_items += take["items"]
   if not methods:
      L.append("    {0xFFFF, 0xFFFF, 0, 0, SlotKind::Record, Afterwards::Kept, 0, 0},")
   L.append("};")
   L.append(f"const uint16_t kItems[] = {{{', '.join(str(x) for x in slot_items) or '0'}}};")
   # MatcherData {kind, field, value}
   matchers = [(m, r) for m in methods for r in m["rules"] if r["kind"] == "recipe"]
   L.append("const MatcherData kMatchers[] = {")
   for m, r in matchers:
      for kind, field, value in r["matchers"]:
         L.append(f"    {{static_cast<MatcherKind>({kind}), 0x{field:02X}, {value}}},   // {m['name']} "
                  f"-> {r['result_name']}")
   if not matchers:
      L.append("    {MatcherKind::Species, 0, 0},")
   L.append("};")
   # TableData {first cell, cell count, key kind, field, first input, second input, symmetric, reserved}
   # CellData {a, b, value, reserved}
   tables = [(m, name, t) for m in methods for name, t in m["tables"].items()]
   L.append("const CellData kCells[] = {")
   for m, name, t in tables:
      for a, b, v in t["cells"]:
         L.append(f"    {{{a}, {b}, {v}, 0}},   // {m['name']}.{name}")
   if not any(t["cells"] for _m, _n, t in tables):
      L.append("    {0, 0, 0, 0},")
   L.append("};")
   L.append("const TableData kTables[] = {")
   first_cell = 0
   for m, name, t in tables:
      L.append(f"    {{{first_cell}, {len(t['cells'])}, static_cast<KeyKind>({t['key_kind']}), 0x{t['field']:02X}, "
               f"{t['inputs'][0]}, {t['inputs'][1]}, {1 if t['symmetric'] else 0}, {{0, 0, 0}}}},   "
               f"// {m['name']}.{name}")
      first_cell += len(t["cells"])
   if not tables:
      L.append("    {0, 0, KeyKind::Field, 0, 0, 1, 1, {0, 0, 0}},")
   L.append("};")
   # RuleData {when, expr, first, result, chance, out of, kind, count, order, choose, else, reserved, weight}
   L.append("const RuleData kRules[] = {")
   first_matcher = 0
   first_table = 0
   for m in methods:
      for r in m["rules"]:
         first = 0
         count = 0
         order, choose, other = NONE8, 0, 0
         expr = r["expr"]
         if r["kind"] == "recipe":
            first, count = first_matcher, len(r["matchers"])
            first_matcher += count
         elif r["kind"] == "table":
            first = first_table + r["table"]
            p = r["pick"]
            expr, order = p["where"], p["order"]
            choose, other = PICK_CHOICES.index(p["choose"]), PICK_ELSE.index(p["else"])
         L.append(f"    {{0x{r['when']:04X}, 0x{expr:04X}, {first}, 0x{r['result']:04X}, "
                  f"0x{r['chance']:04X}, {r['out_of']}, static_cast<RuleKind>({RULE_KINDS.index(r['kind'])}), "
                  f"{count}, 0x{order:02X}, "
                  f"static_cast<PickChoose>({choose}), static_cast<PickElse>({other}), 0, 0x{r[WEIGHT_KEY]:04X}}},   "
                  f"// {m['name']} {r['kind']}")
      first_table += len(m["tables"])
   if not any(m["rules"] for m in methods):
      L.append("    {0xFFFF, 0xFFFF, 0, 0xFFFF, 0xFFFF, 1, RuleKind::Recipe, 0, 0xFF, PickChoose::First, "
               "PickElse::None, 0, 0xFFFF},")
   L.append("};")
   # the labels
   for k, m in enumerate(methods):
      L.append(f"const text::Code kLabel{k}[] = {{{', '.join(f'0x{x:02X}' for x in m['label_text'])}}};")
   # ListData {names, amount, name count, role, amounts, from, limit, chooser, entries, names' kind, flags}
   rows = []
   for m in methods:
      for q, l in enumerate(m[LISTS_KEY]):
         texts = "nullptr"
         if l["codes"]:
            texts = f"kNames{len(rows)}"
            for j, codes in enumerate(l["codes"]):
               L.append(f"const text::Code k{texts[1:]}Text{j}[] = {{{', '.join(f'0x{x:02X}' for x in codes)}}};")
            L.append(f"const text::Code* const {texts}[] = "
                     f"{{{', '.join(f'k{texts[1:]}Text{j}' for j in range(len(l['codes'])))}}};")
         amounts = l[LIST_AMOUNTS_KEY] is not None or l[LIST_ENTRIES_KEY] == LIST_ENTRIES[1]
         rows.append(f"    {{{texts}, 0x{l[LIST_AMOUNT_KEY]:04X}, {len(l['codes'])}, 0x{l['rid']:02X}, "
                     f"0x{l['amounts_rid']:02X}, 0x{l['from_slot']:02X}, {l['limit']}, "
                     f"static_cast<Chooser>({CHOOSERS.index(l['chooser'])}), "
                     f"static_cast<ListEntries>({LIST_ENTRIES.index(l[LIST_ENTRIES_KEY])}), "
                     f"static_cast<ListNames>({LIST_NAMES.index(l['name_kind'])}), "
                     f"{(LIST_FILL if l['fill'] else 0) | (LIST_HAS_AMOUNTS if amounts else 0)}}},   "
                     f"// {m['name']} list {q}: {l['role']}")
   if rows:
      L += ["const ListData kLists[] = {", *rows, "};"]
   # MethodData
   L.append("const MethodData kMethods[] = {")
   first_slot = first_rule = first_list = 0
   for k, m in enumerate(methods):
      mv = m["moves"]
      srcs = [f"{{static_cast<MoveSource>({MOVE_SOURCES.index(s['kind'])}), {s['limit']}, "
              f"{(SOURCE_ON if s['on'] else 0) | (SOURCE_ALL if s['all'] else 0)}, 0x{s['from_slot']:02X}}}"
              for s in mv["sources"]]
      srcs += [f"{{MoveSource::Known, 0, 0, 0x{ANY_INPUT:02X}}}"] * (MAX_SOURCES - len(srcs))
      msgs = ", ".join(f"0x{x:02X}" for x in m["messages"])
      L.append(f"    {{kLabel{k}, {first_slot}, {first_rule}, 0x{m['odds']:04X}, 0x{m['fee']:04X}, "
               f"0x{m['level']:04X}, {len(m['rules'])}, static_cast<MethodKind>({KINDS.index(m['kind'])}), "
               f"static_cast<Delivery>({DELIVERIES.index(m['delivery'])}), "
               f"static_cast<Afterwards>({AFTERWARDS.index(m['afterwards'])}), "
               f"static_cast<Chooser>({CHOOSERS.index(mv['chooser'])}), {m['min']}, {m['max']}, {mv['limit']}, "
               f"{len(mv['sources'])}, {m['flags']}, static_cast<HeldItems>({HELD_ITEMS.index(m[HELD_KEY])}), "
               f"static_cast<ResultChooser>({RESULT_CHOOSERS.index(m[RESULT_CHOOSER_KEY])}), "
               f"{{{', '.join(srcs)}}}, {{{msgs}}}, {m['cycle_steps']}, {first_list}, {len(m[LISTS_KEY])}}},   "
               f"// {m['name']}")
      first_slot += len(m["slots"])
      first_rule += len(m["rules"])
      first_list += len(m[LISTS_KEY])
   if not methods:
      L.append("    {nullptr, 0, 0, 0xFFFF, 0xFFFF, 0xFFFF, 0, MethodKind::Immediate, Delivery::Immediate, "
               "Afterwards::Kept, Chooser::Ordered, 2, 2, 1, 0, 0, HeldItems::Lost, ResultChooser::First, {}, {}, "
               "0, 0, 0},")
   L.append("};")
   # combine moves: offsets per species (count + 1), then the moves
   moves = cb["combine_moves"]
   offsets = [0]
   for lst in moves:
      offsets.append(offsets[-1] + len(lst))
   flat = [x for lst in moves for x in lst]
   L.append(f"const uint16_t kMoveFirst[] = {{{', '.join(str(x) for x in offsets)}}};")
   L.append(f"const uint16_t kMoves[] = {{{', '.join(str(x) for x in flat) or '0'}}};")
   base = cb["base"] or [0]
   L.append(f"const uint16_t kBase[] = {{{', '.join(str(x) for x in base)}}};")
   # The egg and nursery tables
   egg_lines, eggs = egg_initializer(cb.get("eggs"), cb.get("transfer_flags", 0))
   L += egg_lines
   nurseries = cb.get("nurseries") or []
   L += nursery_rows(nurseries)
   L += ["", "} // namespace", ""]
   L += [f"static_assert({len(methods)} <= kMaxMethods, \"more combination methods than the engine holds\");",
         "const CombineData kCombine = {",
         f"    kMethods, kSlots, kRules, kMatchers, kTables, kCells, kMoveFirst, kMoves, kBase, kItems, "
         f"{len(cb['base'])}, {len(methods)},",
         f"    {eggs},",
         f"    {'kNurseries, kNurseryOwn' if nurseries else 'nullptr, nullptr'}, {len(nurseries)},",
         f"    {'kLists' if rows else 'nullptr'}",
         "};", "", "} // namespace capsule::combine", ""]
   return L


def combine_ids(c: Mapping[str, Any]) -> list[str]:
   """!battle_ids.h COMBINE_METHOD_<NAME> (only with methods: the ids header of a battle without them stays as it
   was).
   @param c  compile_battle() result
   @return lines
   """
   methods = c["combine"]["methods"]
   if not methods:
      return []
   L = [f"inline constexpr uint8_t COMBINE_METHOD_{ident(m['name'])} = {k};   ///< Combination method {m['label']}."
        for k, m in enumerate(methods)]
   L.append(f"inline constexpr int NUM_COMBINE_METHODS = {len(methods)};")
   return L + [""]


# -- Python mirrors (tools, the studio's previews) ---------------------------------------------------------------

def method_of(c: Mapping[str, Any], name: str) -> tuple[int, Mapping[str, Any]]:
   """!A method by name.
   @param c     compile_battle() result
   @param name  its name
   @return (index, compiled method)
   @throws ManifestError for an unknown name
   """
   for k, m in enumerate(c["combine"]["methods"]):
      if m["name"] == name:
         return k, m
   raise ManifestError(f"no combination method {name!r} ({', '.join(m['name'] for m in c['combine']['methods'])})")


def record_values(c: Mapping[str, Any], record: Mapping[str, Any], context: Mapping[str, Any] | None = None,
                  game: Mapping[str, int] | None = None) -> dict[str, int]:
   """!What a condition over one input's record reads (requirement_scope()): its roles (stored or derived) and stats,
   the moves it knows, its passive, its species, base stage and types, the context values and the game state.
   @param c        compile_battle() result
   @param record   record dict ("species": name, roles)
   @param context  context value name -> value (absent: its default)
   @param game     "flag.NAME" / "var.NAME" -> value (absent: 0)
   @return input name -> value
   """
   from .field import field_action_values
   from .growth import species_index, when_values
   si = species_index(c, record)
   # A name the growth rules' scope holds keeps its meaning (requirement_scope())
   return {**species_values(c, si), **field_action_values(c, record, game, context),
           **when_values(c, record, LEAD_TRIGGER, context=context)}


def species_values(c: Mapping[str, Any], si: int) -> dict[str, int]:
   """!A species' parts: its index, base stage, first type and the types it has.
   @param c   compile_battle() result
   @param si  species index
   @return input name (INPUT_PARTS, has_type_word()) -> value
   """
   types = c["species"][si]["types"]
   return {**dict(zip(INPUT_PARTS, [si + 1, c["combine"]["base"][si] + 1, types[0]])),
           **{has_type_word(t): int(k in types) for k, t in enumerate(c["names"]["types"])}}


def given_item(c: Mapping[str, Any], given: Mapping[str, Any]) -> int:
   """!The item id of an item slot's input.
   @param c      compile_battle() result
   @param given  {"item": name or id, "held": how many there are (absent: enough)}
   @return the id (0: none)
   """
   item = given.get(ITEM_KEY)
   return item_id(item, c["names"]["items"], ITEM_KEY) if isinstance(item, str) else int(item or 0)


def input_values(c: Mapping[str, Any], method: Mapping[str, Any], records: Sequence[Mapping[str, Any]],
                 context: Mapping[str, Any] | None = None, game: Mapping[str, int] | None = None) -> dict[str, int]:
   """!Every base input of a method's expressions for some records (rules::combine_value()'s inputs).
   @param c        compile_battle() result
   @param method   compiled method
   @param records  the inputs (record dicts, an item slot's as given_item() takes it; slot order)
   @param context  context value name -> value (a number or one of its names); the others their defaults
   @param game     "flag.NAME" / "var.NAME" -> value (absent: 0)
   @return input name -> value
   """
   from .growth import species_index
   read = slot_names(c["combine"]["scope"])
   values: dict[str, int] = {}
   species = c["species"]
   fields = c.get("species_fields", [])
   levels = []
   kinds = []
   for k, role in enumerate(method["roles"]):
      rec = records[k] if k < len(records) else None
      if method["records"][k] is None:
         values[f"{role}.{ITEM_KEY}"] = given_item(c, rec) if rec is not None else 0
         continue
      rv = record_values(c, rec, context, game) if rec is not None else {}
      for nm in read:
         values[f"{role}.{nm}"] = int(rv.get(nm, 0))
      si = species_index(c, rec) if rec is not None else None
      values[f"{role}.species"] = 0 if si is None else si + 1
      values[f"{role}.base"] = 0 if si is None else c["combine"]["base"][si] + 1
      values[f"{role}.type"] = 0 if si is None else species[si]["types"][0]
      for f in fields:
         values[f"{role}.{f['name']}"] = 0 if si is None else species[si]["fields"][f["name"]]
      if rec is not None:
         levels.append(int(rv.get("level", 1)))
         kinds.append(si)
   values[COUNT_INPUT] = len(kinds)
   values["level_sum"] = sum(levels)
   values["level_avg"] = sum(levels) // len(levels) if levels else 0
   values["level_min"] = min(levels) if levels else 0
   values["level_max"] = max(levels) if levels else 0
   values["same_species"] = 1 if kinds and all(s == kinds[0] for s in kinds) else 0
   context = context or {}
   for cv in c["transform"]["transformation"]["contexts"]:
      v = context.get(cv["name"], cv["default"])
      v = cv["values"].index(v) if isinstance(v, str) else int(v)
      values[cv["name"]] = max(cv["range"][0], min(cv["range"][1], v))
   for kind, name in c["field"]["actions"]["refs"]:
      values[f"{kind}.{name}"] = int((game or {}).get(f"{kind}.{name}", 0))
   return values


def value_of(c: Mapping[str, Any], expr: int, values: Mapping[str, int]) -> int:
   """!A combination expression's value (rules::combine_value()).
   @param c       compile_battle() result
   @param expr    expression id
   @param values  input_values() (with cand.* / result.* where the expression reads them)
   @return its value
   """
   e = c["combine"]["exprs"][expr]
   return rc.evaluate(e["tree"], values, e["constants"])


def key_of(c: Mapping[str, Any], table: Mapping[str, Any], si: int) -> int:
   """!A species' value of a table's key.
   @param c      compile_battle() result
   @param table  compiled table
   @param si     species index
   @return its field value or its first type
   """
   sp = c["species"][si]
   return sp["types"][0] if table["key"] == TYPE_KEY else sp["fields"][table["key"]]


def candidate_values(c: Mapping[str, Any], si: int) -> dict[str, int]:
   """!A pick's candidate inputs for one species.
   @param c   compile_battle() result
   @param si  species index
   @return cand.* -> value
   """
   sp = c["species"][si]
   out = {f"{CANDIDATE}.{nm}": v for nm, v in species_values(c, si).items()}
   for f in c.get("species_fields", []):
      out[f"{CANDIDATE}.{f['name']}"] = sp["fields"][f["name"]]
   return out


def recipe_matches(c: Mapping[str, Any], matchers: Sequence[tuple[int, int, int]], kinds: Sequence[int | None],
                   records: Sequence[Mapping[str, int]] = (), items: Sequence[int] = ()) -> bool:
   """!Whether input species match a recipe's matchers in some order (a multiset; the engine's backtracking).
   @param c         compile_battle() result
   @param matchers  (kind, field, value) per matcher
   @param kinds     species index per input (None: an item)
   @param records   record_values() per input (the conditions read them)
   @param items     item id per input (0: a record)
   @return true when each input takes one matcher
   """
   from .growth import holds
   if len(matchers) != len(kinds):
      return False
   fields = c.get("species_fields", [])

   def fits(mt: tuple[int, int, int], k: int) -> bool:
      """!One matcher against one input."""
      kind, field, value = mt
      si = kinds[k]
      if MATCHER_KINDS[kind] == ANY_MATCHER:
         return True
      if si is None or MATCHER_KINDS[kind] == ITEM_KEY:
         return MATCHER_KINDS[kind] == ITEM_KEY and si is None and items[k] == value
      sp = c["species"][si]
      if MATCHER_KINDS[kind] == WHEN_KEY:
         return holds(c, value, records[k])
      if MATCHER_KINDS[kind] == "species":
         return si == value
      if MATCHER_KINDS[kind] == "type":
         return sp["types"][0] == value
      return sp["fields"][fields[field]["name"]] == value

   def place(k: int, used: int) -> bool:
      """!Places input k onward."""
      if k == len(kinds):
         return True
      return any(not used >> j & 1 and fits(mt, k) and place(k + 1, used | 1 << j)
                 for j, mt in enumerate(matchers))
   return place(0, 0)


def preview(c: Mapping[str, Any], name: str, records: Sequence[Mapping[str, Any]],
            context: Mapping[str, Any] | None = None, game: Mapping[str, int] | None = None) -> dict[str, Any]:
   """!What a combination would give, without its random parts (combine::preview()): the count, each slot's
   requirement, the odds, then the result rules in order; a random pick gives its group (and the highest fee
   over its candidates); a rule with a chance that is not sure is passed over, but its fee counts. A method that
   offers its results lists every match; which one comes is known only when one stands or the best is asked for.
   @param c        compile_battle() result
   @param name     the method's name
   @param records  the inputs (record dicts in slot order: "species" name, "level", roles; an item slot's:
                   {"item": name, "held": how many there are (absent: enough)})
   @param context  context values (input_values())
   @param game     the flags and variables (input_values())
   @return {"status" (STATUSES name), "slot" (the failing slot or None), "quantities" (per input how many its item
           slot takes, 0 for a record), "rule" (index or None), "species" (name or
           None), "group" (a random pick's group value or None), "level", "odds", "fee", "chance" (whether a rule
           with a chance may change the result), "chances" (those rules' indices), "options" (the results it may
           give, in order: option_of())}
   """
   from .growth import holds, species_index
   idx, m = method_of(c, name)
   out: dict[str, Any] = {"status": "ok", "slot": None, "quantities": [], "rule": None, "species": None,
                          "group": None, "level": 0, "odds": 0, "fee": 0, "chance": False, "chances": [], "options": []}
   # A nursery method and an egg delivery preview as any other (the nursery runs them; the result is an egg)
   if not m["min"] <= len(records) <= m["max"]:
      return {**out, "status": "wrong_count"}
   takes = m["takes"][:len(records)]
   for take, given in zip(takes, records):
      if (take["kind"] == ITEM_KEY) != (ITEM_KEY in given and "species" not in given):
         return {**out, "status": "bad_input"}
   items = [given_item(c, r) if take["kind"] == ITEM_KEY else 0 for take, r in zip(takes, records)]
   read = [record_values(c, r, context, game) if not item else {} for r, item in zip(records, items)]
   for k, rule in enumerate(m["slots"][:len(records)]):
      if takes[k]["kind"] == ITEM_KEY and not takes[k]["any"] and items[k] not in takes[k]["items"]:
         return {**out, "status": "unfit", "slot": k}
      if rule != NO_EXPR and not holds(c, rule, read[k]):
         return {**out, "status": "unfit", "slot": k}
   values = input_values(c, m, records, context, game)
   for k, (take, item) in enumerate(zip(takes, items)):
      want = 1 if take["quantity"] == NO_EXPR else value_of(c, take["quantity"], values)
      out["quantities"].append(max(1, min(MAX_QUANTITY, want)) if item else 0)
      # Slots taking one item share what there is of it
      needed = sum(q for q, i in zip(out["quantities"], items) if i == item)
      if item and needed > records[k].get("held", needed):
         return {**out, "status": "not_enough", "slot": k}
   odds = 1
   if m["odds"] != NO_EXPR:
      value = max(0, min(VALUE_MAX, value_of(c, m["odds"], values)))
      odds = run_pipeline(c, "combine_odds", idx, values, value, "odds")
   out["odds"] = odds
   if odds <= 0:
      return {**out, "status": "incompatible"}
   kinds = [species_index(c, r) if not item else None for r, item in zip(records, items)]
   names = [sp["name"] for sp in c["species"]]
   options: list[dict[str, Any]] = out["options"]
   offers = m[RESULT_CHOOSER_KEY] != RESULT_CHOOSERS[0]
   uncertain_fee = 0   # the highest fee of the matching rules whose chance is not sure
   for j, r in enumerate(m["rules"]):
      if r["when"] != NO_EXPR and value_of(c, r["when"], values) == 0:
         continue
      chance = r["out_of"] if r["chance"] == NO_EXPR else value_of(c, r["chance"], values)
      if chance <= 0:
         continue
      pool: list[int] = []
      got = rule_result(c, m, r, values, kinds, pool, read, items)
      if got is None:
         continue
      sure = chance >= r["out_of"]
      if offers:
         out["chances"] += [] if sure else [j]
         for one in [("species", si) for si in pool] if got[0] == EVERY else [got]:
            add_option(options, option_of(c, m, idx, j, values, one, pool, sure))
         continue
      level, fee = price(c, m, idx, values, got, pool)
      add_option(options, option_of(c, m, idx, j, values, got, pool, sure))
      if not sure:
         out["chance"] = True
         out["chances"].append(j)
         uncertain_fee = max(uncertain_fee, fee)
         continue
      out["level"], out["fee"] = level, max(fee, uncertain_fee)
      out["rule"] = j
      if got[0] == "random":
         out["group"] = got[1]
      else:
         out["species"] = names[got[1]]
      break
   else:
      if offers:
         return settle(c, m, values, out)
      if not out["chance"]:
         return {**out, "status": "refused"}
      # Only rules with a chance match: the draw gives one of them, or a refusal
      out["level"], out["fee"] = result_level(c, m, values, None), uncertain_fee
   return out


def result_level(c: Mapping[str, Any], m: Mapping[str, Any], values: Mapping[str, int], si: int | None) -> int:
   """!The level of a result.
   @param c       compile_battle() result
   @param m       compiled method
   @param values  input_values()
   @param si      the result species' index, or None (not known yet: its parts read 0)
   @return the level (1 to level_max)
   """
   rv = {k: 0 for k in input_scope_names(c, RESULT)} if si is None else result_values(c, si)
   return max(1, min(c["rules"]["level_max"], value_of(c, m["level"], {**values, **rv})))


def price(c: Mapping[str, Any], m: Mapping[str, Any], idx: int, values: Mapping[str, int], got: tuple[str, int],
          pool: Sequence[int]) -> tuple[int, int]:
   """!A matched result's level and fee.
   @param c       compile_battle() result
   @param m       compiled method
   @param idx     its index
   @param values  input_values()
   @param got     rule_result()
   @param pool    a random pick's candidates (species indices)
   @return (level, fee): a random pick's fee is the highest over its candidates (the most it can cost before the
           draw)
   """
   known = got[1] if got[0] != "random" else None
   level = result_level(c, m, values, known)
   if m["fee"] == NO_EXPR:
      return level, 0
   if known is not None:
      return level, fee_value(c, m, idx, values, result_values(c, known), level)
   return level, max((fee_value(c, m, idx, values, result_values(c, si), result_level(c, m, values, si))
                      for si in pool), default=0)


def fee_value(c: Mapping[str, Any], m: Mapping[str, Any], idx: int, values: Mapping[str, int],
              rv: Mapping[str, int], level: int) -> int:
   """!The fee of a known result (rules::combine_fee() over the method's fee expression).
   @param c       compile_battle() result
   @param m       compiled method
   @param idx     its index
   @param values  input_values()
   @param rv      result_values() of the result species
   @param level   the result's level
   @return the fee
   """
   fv = {**values, **rv, f"{RESULT}.level": level}
   return int(run_pipeline(c, "combine_fee", idx, values, max(0, min(VALUE_MAX, value_of(c, m["fee"], fv))),
                           "fee", level))


def input_scope_names(c: Mapping[str, Any], prefix: str) -> list[str]:
   """!The names of a species' parts under a prefix (cand or result).
   @param c       compile_battle() result
   @param prefix  CANDIDATE or RESULT
   @return the names (parts, types, then the species fields)
   """
   return [f"{prefix}.{p}" for p in INPUT_PARTS] + [f"{prefix}.{has_type_word(t)}" for t in c["names"]["types"]] + \
      [f"{prefix}.{f['name']}" for f in c.get("species_fields", [])]


def result_values(c: Mapping[str, Any], si: int) -> dict[str, int]:
   """!The result's inputs of the level and fee expressions for one species.
   @param c   compile_battle() result
   @param si  species index
   @return result.* -> value (the level apart)
   """
   return {k.replace(CANDIDATE, RESULT, 1): v for k, v in candidate_values(c, si).items()}


def run_pipeline(c: Mapping[str, Any], pipeline: str, method: int, values: Mapping[str, int], value: int,
                 output: str, result_level: int = 1) -> int:
   """!Runs a combination pipeline (rules::combine_odds() / combine_fee()).
   @param c             compile_battle() result
   @param pipeline      "combine_odds" or "combine_fee"
   @param method        method index
   @param values        input_values()
   @param value         the method's value (clamped)
   @param output        the pipeline's output name
   @param result_level  the result's level (the fee)
   @return the output
   """
   inputs = {"method": method, "count": max(1, values[COUNT_INPUT]), "level_min": max(1, values["level_min"]),
             "level_max": max(1, values["level_max"]), "level_avg": max(1, values["level_avg"]),
             "same_species": values["same_species"], "result_level": result_level, "value": value}
   wanted = rc.PIPELINES[pipeline]["inputs"]
   got = rc.run_pipeline(c["pipelines"], pipeline, {k: inputs[k] for k in wanted})
   return int(got["outputs"][output])


def group_members(c: Mapping[str, Any], table: Mapping[str, Any], group: int) -> list[int]:
   """!The species of a table's group (key value equal to the group), by index.
   @param c      compile_battle() result
   @param table  compiled table
   @param group  the group value
   @return species indices
   """
   return [si for si in range(len(c["species"])) if key_of(c, table, si) == group]


def rule_result(c: Mapping[str, Any], m: Mapping[str, Any], r: Mapping[str, Any], values: Mapping[str, int],
                kinds: Sequence[int | None], pool_out: list[int] | None = None,
                records: Sequence[Mapping[str, int]] = (), items: Sequence[int] = ()) -> tuple[str, int] | None:
   """!What one result rule gives.
   @param c         compile_battle() result
   @param m         compiled method
   @param r         compiled rule
   @param values    input_values()
   @param kinds     species index per input (None: an item)
   @param pool_out  receives a random pick's candidates (species indices), or None
   @param records   record_values() per input (a recipe's conditions read them)
   @param items     item id per input (0: a record)
   @return ("species", index), ("random", group) for a random pick, ("every", group) for one that gives every
           candidate (pool_out: by its order), or None (no match)
   """
   if r["kind"] == "recipe":
      return ("species", r["result"]) if recipe_matches(c, r["matchers"], kinds, records, items) else None
   if r["kind"] == "expression":
      v = value_of(c, r["expr"], values)
      return ("species", v - 1) if 1 <= v <= len(c["species"]) else None
   table = list(m["tables"].values())[r["table"]]
   a, b = (None if i >= len(kinds) or (si := kinds[i]) is None else key_of(c, table, si) for i in table["inputs"])
   cell = next((v for x, y, v in table["cells"] if (x, y) == (a, b) or (table["symmetric"] and (y, x) == (a, b))),
               None)
   if cell is None:
      return None
   p = r["pick"]
   group = group_members(c, table, cell)
   if not group:
      return None
   fields = c.get("species_fields", [])

   def order(si: int) -> tuple[int, int]:
      """!A candidate's order key."""
      return ((c["species"][si]["fields"][fields[p["order"]]["name"]] if p["order"] != NONE8 else si), si)
   group.sort(key=order)
   ok = [si for si in group if p["where"] == NO_EXPR or
         value_of(c, p["where"], {**values, **candidate_values(c, si)}) != 0]
   pool = ok
   choose = p["choose"]
   if not pool:
      if p["else"] == "none":
         return None
      pool, choose = group, p["else"]
   if choose == "random":
      if len(pool) > 1 and pool_out is not None:
         pool_out[:] = pool
      return ("random", cell) if len(pool) > 1 else ("species", pool[0])
   if choose == EVERY:
      if pool_out is not None:
         pool_out[:] = pool
      return (EVERY, cell)
   return ("species", pool[0] if choose == "first" else pool[-1])


def option_of(c: Mapping[str, Any], m: Mapping[str, Any], idx: int, rule: int, values: Mapping[str, int],
              got: tuple[str, int], pool: Sequence[int], sure: bool) -> dict[str, Any]:
   """!One result a combination may give (combine::Option).
   @param c       compile_battle() result
   @param m       compiled method
   @param idx     its index
   @param rule    the rule's index
   @param values  input_values()
   @param got     rule_result(), one species of an "every" pick at a time
   @param pool    a random pick's candidates (species indices)
   @param sure    whether it comes without a chance
   @return {"rule", "species" (name or None), "group" (a random pick's or None), "level", "fee", "weight", "chance"}
   """
   drawn = got[0] == "random"
   level, fee = price(c, m, idx, values, got, pool)
   expr = m["rules"][rule][WEIGHT_KEY]
   weight = 1
   if expr != NO_EXPR:
      # A random pick is weighed before its draw: the result reads 0
      rv = {k: 0 for k in input_scope_names(c, RESULT)} if drawn else result_values(c, got[1])
      rv[f"{RESULT}.level"] = 0 if drawn else level
      weight = max(0, min(MAX_WEIGHT, value_of(c, expr, {**values, **rv})))
   return {"rule": rule, "species": None if drawn else c["species"][got[1]]["name"],
           "group": got[1] if drawn else None, "level": level, "fee": fee, WEIGHT_KEY: weight, "chance": not sure}


def add_option(options: list[dict[str, Any]], option: dict[str, Any]) -> None:
   """!Adds a result to the ones offered: a species once, by the first rule that gives it (a sure rule takes the place
   of one with a chance), none with a weight of 0, at most MAX_OPTIONS.
   @param options  the results
   @param option   option_of()
   @return None
   """
   if option[WEIGHT_KEY] == 0:
      return
   for k, other in enumerate(options):
      if option["species"] is not None and other["species"] == option["species"]:
         if other["chance"] and not option["chance"]:
            options[k] = option
         return
   if len(options) < MAX_OPTIONS:
      options.append(option)


def settle(c: Mapping[str, Any], m: Mapping[str, Any], values: Mapping[str, int],
           out: dict[str, Any]) -> dict[str, Any]:
   """!What a method that offers its results gives, as far as it is known without a draw or a choice.
   @param c       compile_battle() result
   @param m       compiled method
   @param values  input_values()
   @param out     the preview with its options
   @return the preview
   """
   options = out["options"]
   if not options:
      return {**out, "status": "refused"}
   known = 0 if len(options) == 1 and not options[0]["chance"] else None
   if m[RESULT_CHOOSER_KEY] == "best":
      sure = [k for k, o in enumerate(options) if not o["chance"]]
      known = max(sure, key=lambda k: (options[k][WEIGHT_KEY], -k), default=None)
   may = options
   if known is None:
      out["level"] = result_level(c, m, values, None)
   else:
      best = options[known]
      out.update({k: best[k] for k in ("rule", "species", "group", "level", "fee")})
      # A heavier one with a chance may come instead
      may = [o for k, o in enumerate(options) if o["chance"] and (o[WEIGHT_KEY], -k) > (best[WEIGHT_KEY], -known)]
   out["chance"] = any(o["chance"] for o in may)
   out["fee"] = max([out["fee"], *(o["fee"] for o in may)])
   return out


def move_candidates(c: Mapping[str, Any], name: str, result: str, records: Sequence[Mapping[str, Any]]) -> list[str]:
   """!The moves a method's sources gather for a result (combine's candidate list, before the chooser).
   @param c        compile_battle() result
   @param name     the method's name
   @param result   the result species' name
   @param records  the inputs ("moves": move names or indices; items are passed over)
   @return move names in source order, each once
   """
   _idx, m = method_of(c, name)
   moves = c["names"]["moves"]
   si = [sp["name"] for sp in c["species"]].index(result)
   sp = c["species"][si]
   known = [[moves.index(x) if isinstance(x, str) else int(x) for x in (r.get("moves") or [])]
            for r, place in zip(records, m["records"]) if place is not None]
   out: list[int] = []
   for s in m["moves"]["sources"]:
      if not s["on"]:
         continue
      if s.get("from") is not None:
         # One input's moves in its slot order, those the source's list holds
         one = known[s["from_slot"]] if s["from_slot"] < len(known) else []
         listed = {"known": None, "combine_moves": c["combine"]["combine_moves"][si],
                   "shared_level_up": [mv for _lv, mv in sp["learnset"]],
                   "teachable_known": sp.get("teachable") or []}[s["kind"]]
         got = [x for x in one if listed is None or x in listed]
      elif s["kind"] == "known":
         got = [x for lst in known for x in lst]
      elif s["kind"] == "combine_moves":
         got = [x for x in c["combine"]["combine_moves"][si] if s["all"] or any(x in lst for lst in known)]
      elif s["kind"] == "shared_level_up":
         got = [mv for _lv, mv in sp["learnset"] if all(mv in lst for lst in known)]
      else:
         got = [x for x in (sp.get("teachable") or []) if any(x in lst for lst in known)]
      taken = 0
      for x in got:
         if x in out or len(out) >= MAX_CANDIDATES:
            continue
         if s["limit"] and taken >= s["limit"]:
            break
         out.append(x)
         taken += 1
   return [moves[x] for x in out]


def list_elements(c: Mapping[str, Any], role: str, value: Any, count: int) -> list[int]:
   """!A role's elements of a record dict.
   @param c      compile_battle() result
   @param role   the role
   @param value  what the record dict has for it: a list, a per-stat role's {stat: value}, or None
   @param count  how many elements it has
   @return count numbers (0 where nothing is given)
   """
   if isinstance(value, Mapping):
      value = [value.get(st["name"], 0) for st in c["stats"]]
   given = [int(x) for x in value or []] if role is not None else []
   return (given + [0] * count)[:count]


def list_name(c: Mapping[str, Any], entry_list: Mapping[str, Any], value: int) -> str:
   """!What a list's entry is called.
   @param c           compile_battle() result
   @param entry_list  the compiled list
   @param value       the value, or the place from 0
   @return its name (its number without one)
   """
   number = value + 1 if entry_list[LIST_ENTRIES_KEY] == LIST_ENTRIES[1] else value
   kind = entry_list["name_kind"]
   names = entry_list["names"] if kind == OWN_NAMES else [] if kind == LIST_NAMES[0] else \
      [sp["name"] for sp in c["species"]] if kind == "species" else c["names"][kind]
   return names[number - 1] if 1 <= number <= len(names) else str(number)


def list_candidates(c: Mapping[str, Any], name: str, result: str, records: Sequence[Mapping[str, Any]],
                    context: Mapping[str, Any] | None = None,
                    game: Mapping[str, int] | None = None) -> list[dict[str, Any]]:
   """!What each of a method's lists offers for a result (Combination's candidates before the chooser). The result's
   own entries are a new record's: a custom role's default, else 0 (what the logic writes is not known here).
   @param c        compile_battle() result
   @param name     the method's name
   @param result   the result species' name
   @param records  the inputs (a list's role: its elements, or {stat: value}; items are passed over)
   @param context  context values (input_values())
   @param game     the flags and variables (input_values())
   @return per list {"role", "limit", "chooser", "entries" [{"value", "name", "amount"}]}
   """
   _idx, m = method_of(c, name)
   si = [sp["name"] for sp in c["species"]].index(result)
   values = input_values(c, m, records, context, game)
   values = {**values, **result_values(c, si), f"{RESULT}.level": result_level(c, m, values, si)}
   given = [r for r, place in zip(records, m["records"]) if place is not None]
   defaults = {x["name"]: x["default"] for x in c["layout"]["custom"]}
   out = []
   for l in m[LISTS_KEY]:
      count, amounts, by_place = l["count"], l[LIST_AMOUNTS_KEY], l[LIST_ENTRIES_KEY] == LIST_ENTRIES[1]

      def held(rec: Mapping[str, Any], value: int, l: Mapping[str, Any] = l) -> int:
         """!What a record has of an entry."""
         have = list_elements(c, l["role"], rec.get(l["role"]), l["count"])
         if l[LIST_ENTRIES_KEY] == LIST_ENTRIES[1]:
            return have[value]
         beside = list_elements(c, l[LIST_AMOUNTS_KEY], rec.get(l[LIST_AMOUNTS_KEY]), l["count"]) \
            if l[LIST_AMOUNTS_KEY] is not None else [1] * l["count"]
         return max([a for v, a in zip(have, beside) if v == value], default=0)
      own = {role: [defaults.get(role, 0)] * count for role in (l["role"], amounts) if role is not None}
      read = [r for k, r in enumerate(given) if l["from"] is None or k == l["from_slot"]]
      entries: list[dict[str, Any]] = []
      seen: set[int] = set()
      for r in read:
         for value in range(count) if by_place else list_elements(c, l["role"], r.get(l["role"]), count):
            if value in seen or (value == 0 and not by_place) or len(entries) >= MAX_CANDIDATES:
               continue
            seen.add(value)
            got = [held(x, value) for x in read]
            parts = [value, max(got), sum(got), sum(a > 0 for a in got), held(own, value)]
            amount = parts[1] if l[LIST_AMOUNT_KEY] == NO_EXPR else \
               value_of(c, l[LIST_AMOUNT_KEY], {**values, **{f"{ENTRY}.{p}": v for p, v in zip(ENTRY_PARTS, parts)}})
            if amount >= (0 if by_place else 1):
               entries.append({"value": value, "name": list_name(c, l, value), "amount": min(amount, l["top"])})
      out.append({"role": l["role"], "limit": l["limit"], "chooser": l["chooser"], "entries": entries})
   return out
