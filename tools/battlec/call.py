"""!Creatures kept as contacts and called: structure.json `calls`.

The engine has no idea of phones, letters or whistles: a contact list holds whole creature records outside the party
and the boxes, and a call method is a rule for reaching one of them. Every name, number and condition is the
manifest's. The section is {"lists": [LIST], "methods": [METHOD], "scripts": {EVENT: SCRIPT}}.

A LIST is {"name", "label", "capacity", "accepts"}:
  - name: a lower-case identifier (script statements, the ids header CALL_LIST_<NAME>; it keys the save image's
    Contacts section); label: what menus show (default the name);
  - capacity: how many contacts it holds (1 to MAX_CAPACITY; every list together at most the platform's max_contacts);
  - accepts (optional): EXPR; a creature joins only when it is not 0 (default: every creature). An egg never joins.

A METHOD is {"name", "label", "list", "direction", "check", "requires", "odds", "fee", "arrives", "rest", "changes"}:
  - list: the contact list it reaches; name and label as a list's (CALL_METHOD_<NAME>);
  - direction: "outgoing" (default: a script places the call) or "incoming" (a contact calls: each run of the step
    effect `check` picks one contact that may call at random and draws its odds; a hit rings until a script answers or
    ignores it, one call at a time);
  - requires (optional): EXPR; a contact can be called (or can call) only when it is not 0;
  - odds (optional): {"value": EXPR, "out_of": N (default DEFAULT_OUT_OF)}: the chance that an outgoing call is
    answered, or that an incoming one comes (default: always);
  - fee (optional, outgoing only): {"value": EXPR}: what an answered call costs (the script statement takes it from a
    money variable);
  - arrives (optional): {"after": EXPR (default 0), "odds": {"value", "out_of"}}: an answered contact sets out and is
    due after so many steps; then its odds say whether it arrives (default: always) or is lost. One that arrived waits
    in its list until a script takes it into the party; a lost one stays a contact;
  - rest (optional): EXPR: steps after a call (answered or not) until the contact takes part in another one;
  - changes (optional): {MOMENT: [{"role": ROLE, "value": EXPR}]}: what a call writes into the contact's record, for
    MOMENTS: answered, unanswered (an incoming call: ignored), arrived, lost. The role is a stored custom role of one
    element; its new value is kept within what it holds; the changes are made in order, each reading the ones before.

EVENTs name the game's scripts the overworld runner starts: ring (an incoming call rings), arrive and lose (a contact
arrived or was lost). They read the implicit variables CALL_METHOD_VAR (the method's index) and CALL_CONTACT_VAR (the
contact's place in its list, from 0).

EXPR is the ruleset language (or a plain number) over: `callee.` and `caller.` and what a combination's slot reads of
its record (callee.species, callee.type, callee.level, callee.stat.NAME, callee.knows.MOVE, a species field, a role);
the callee is the contact (accepts: the creature that would join), the caller the party's first member that is not an
egg (every part 0 without one); CALL_PARTS: calls (the answered calls with this contact so far), contacts (how many
the list holds), alike (how many of those are of the callee's species), coming (how many of those are on their way);
the context values, flag.NAME and var.NAME. No expression draws a chance: only the odds do.

Emitted as capsule::call::kCalls (include/capsule/call/data.h) with the contacts' storage, sized from the manifest; a
structure without the section emits nothing (the engine's empty default). contact_value() and call_preview() are the
Python mirrors (the studio's previews and the tests).
"""
from __future__ import annotations

import re
from collections.abc import Mapping, Sequence
from typing import Any

import ruleset_compiler as rc

from .combine import CALL, CombineScope, base_stages, compile_expr, input_values, requirement_scope, value_of
from .common import U16_MAX, Json, ManifestError, check_keys, ident, integer, register_keys
from .layout import name_hash
from .nursery import single_custom_role, step_index

## Key of the section in structure.json.
CALLS_KEY = "calls"
## Its key of the contact lists.
LISTS_KEY = "lists"
## Its key of the call methods.
METHODS_KEY = "methods"
## Its key of the game's scripts.
SCRIPTS_KEY = "scripts"
## What a list's save key hashes before its name.
LIST_KEY_PREFIX = "call_list:"
## What a method's save key hashes before its name.
METHOD_KEY_PREFIX = "call_method:"
## A list's or a method's name.
NAME = re.compile(r"[a-z][a-z0-9_]*\Z")
## Longest name (letters).
MAX_NAME_CHARS = 24
## Longest label (letters).
MAX_LABEL_CHARS = 16
## Most contacts of one list (a place is a byte; capsule::call::kMaxCapacity).
MAX_CAPACITY = 254
## Directions in capsule::call::Direction order.
DIRECTIONS = ["outgoing", "incoming"]
## The direction of a call a contact makes.
INCOMING = "incoming"
## The moments a call may change a contact at, in capsule::call::Moment order.
MOMENTS = ["answered", "unanswered", "arrived", "lost"]
## The events that start a script, in capsule::call::Event order.
EVENTS = ["ring", "arrive", "lose"]
## The implicit script variable holding an event's method index.
CALL_METHOD_VAR = "call_method"
## The implicit script variable holding an event's contact (its place in its list, from 0).
CALL_CONTACT_VAR = "call_contact"
## The record that is called (or calls), and the party member that calls (or is called): the input slots 0 and 1.
RECORDS = ["callee", "caller"]
## What an expression reads of the call besides the records: combine::Call::calls, then capsule::call::ListPart.
CALL_PARTS = ["calls", "contacts", "alike", "coming"]
## Odds are out of this by default (percent).
DEFAULT_OUT_OF = 100
## No expression (capsule::combine::kNoExpr).
NO_EXPR = 0xFFFF
## No step effect (capsule::call::kNoCheck).
NO_CHECK = 0xFF
## MethodData::flags: an answered contact sets out.
FLAG_ARRIVES = 1
## How a call stands (call_preview(); capsule::call::Standing order).
STANDINGS = ["ready", "no_contact", "coming", "arrived", "resting", "refused"]
## The value of a missing "requires" or "accepts": it holds.
HOLDS = 1

register_keys({
   CALLS_KEY: {LISTS_KEY, METHODS_KEY, SCRIPTS_KEY},
   "call_list": {"name", "label", "capacity", "accepts"},
   "call_method": {"name", "label", "list", "direction", "check", "requires", "odds", "fee", "arrives", "rest",
                   "changes"},
   "call_odds": {"value", "out_of"},
   "call_fee": {"value"},
   "call_arrives": {"after", "odds"},
   "call_changes": set(MOMENTS),
   "call_change": {"role", "value"},
   "call_scripts": set(EVENTS),
})


class CallScope(CombineScope):
   """!What the calls' expressions read: the two records (RECORDS), the context values and the words as a combination
   method over them has them, and the call (CALL_PARTS)."""

   def __init__(self, combine: Mapping[str, Any], species: Sequence[Mapping[str, Any]],
                species_fields: Sequence[Mapping[str, Any]], types: Sequence[str], transform: Mapping[str, Any],
                level_max: int, most: int, where: str) -> None:
      """!Builds the scope.
      @param combine         compile_combine() result (its scope: what is read of one record)
      @param species         compiled species (key order)
      @param species_fields  compiled species fields
      @param types           the types' names
      @param transform       compile_growth_rules() result
      @param level_max       highest level
      @param most            the most contacts a list holds
      @param where           location
      """
      super().__init__(RECORDS, 1, len(RECORDS), transform["scope"], species, species_fields, types,
                       transform["transformation"]["contexts"], level_max, where, combine["scope"])
      for part, top in zip(CALL_PARTS, [U16_MAX, most, most, most]):
         self._add(part, (0, top), (CALL, part))


def _entries(value: Json) -> list[Any]:
   """!A list's entries.
   @param value  any manifest value
   @return them (none for anything else)
   """
   return value if isinstance(value, list) else []


def _part(value: Json, key: str) -> Json:
   """!An object's entry.
   @param value  any manifest value
   @param key    the key
   @return it (None for anything that is no object)
   """
   return value.get(key) if isinstance(value, dict) else None


def call_texts(b: Mapping[str, Any]) -> list[str]:
   """!Every expression of the calls, in a fixed order (after nursery.nursery_texts(): the flags and variables they read
   are numbered by it, for the battle data and the script bank alike). A malformed part is passed over: compiling the
   section refuses it.
   @param b  the merged battle manifest
   @return the expressions
   """
   src = b.get(CALLS_KEY)
   found = [_part(one, "accepts") for one in _entries(_part(src, LISTS_KEY))]
   for m in _entries(_part(src, METHODS_KEY)):
      arrives = _part(m, "arrives")
      found += [_part(m, "requires"), _part(_part(m, "odds"), "value"), _part(_part(m, "fee"), "value"),
                _part(arrives, "after"), _part(_part(arrives, "odds"), "value"), _part(m, "rest")]
      for moment in MOMENTS:
         found += [_part(change, "value") for change in _entries(_part(_part(m, "changes"), moment))]
   return [text for text in found if isinstance(text, str)]


def call_names(b: Mapping[str, Any], swhere: str = "") -> dict[str, Any]:
   """!The names of the section (the script compiler reads them without compiling the battle).
   @param b       the merged battle manifest
   @param swhere  location of the structure manifest
   @return {"lists": names, "methods": [{"name", "list" (index), "incoming"}], "scripts": {event: script},
           "texts": call_texts()}
   @throws ManifestError when a part that names something is malformed
   """
   src = b.get(CALLS_KEY)
   if src is None:
      return {"lists": [], "methods": [], "scripts": {}, "texts": []}
   w = f"{swhere}: {CALLS_KEY}"
   check_keys(src, CALLS_KEY, w)
   lists = _named(src, LISTS_KEY, "call_list", w)
   if not lists:
      raise ManifestError(f"{w}.{LISTS_KEY}: a list of one or more contact lists")
   methods = []
   for k, m in enumerate(_named(src, METHODS_KEY, "call_method", w)):
      at = f"{w}.{METHODS_KEY}[{k}]"
      if m.get("list") not in [one["name"] for one in lists]:
         raise ManifestError(f"{at}.list: {m.get('list')!r} is not a contact list "
                             f"({', '.join(one['name'] for one in lists)})")
      direction = m.get("direction", DIRECTIONS[0])
      if direction not in DIRECTIONS:
         raise ManifestError(f"{at}.direction: one of {', '.join(DIRECTIONS)}")
      methods.append({"name": m["name"], "list": [one["name"] for one in lists].index(m["list"]),
                      "incoming": direction == INCOMING})
   scripts = src.get(SCRIPTS_KEY, {})
   check_keys(scripts, "call_scripts", f"{w}.{SCRIPTS_KEY}")
   for event, script in scripts.items():
      if not isinstance(script, str) or not script:
         raise ManifestError(f"{w}.{SCRIPTS_KEY}.{event}: a script name (or leave it out)")
   return {"lists": [one["name"] for one in lists], "methods": methods, "scripts": dict(scripts),
           "texts": call_texts(b)}


def _named(src: Mapping[str, Any], key: str, kind: str, where: str) -> list[Mapping[str, Any]]:
   """!The entries of one of the section's lists, their keys, names and labels checked.
   @param src    the section
   @param key    LISTS_KEY or METHODS_KEY
   @param kind   the entries' key set (register_keys())
   @param where  location of the section
   @return the entries as the manifest has them
   """
   entries = src.get(key, [])
   if not isinstance(entries, list):
      raise ManifestError(f"{where}.{key}: a list")
   names: set[str] = set()
   for k, entry in enumerate(entries):
      at = f"{where}.{key}[{k}]"
      check_keys(entry, kind, at)
      name = entry.get("name")
      if not isinstance(name, str) or len(name) > MAX_NAME_CHARS or not NAME.match(name):
         raise ManifestError(f"{at}.name: 1 to {MAX_NAME_CHARS} lower-case letters, digits and _ (a letter first)")
      if name in names:
         raise ManifestError(f"{at}.name: {name!r} is there twice")
      names.add(name)
      label = entry.get("label", name[:MAX_LABEL_CHARS])
      if not isinstance(label, str) or not 1 <= len(label) <= MAX_LABEL_CHARS:
         raise ManifestError(f"{at}.label: 1 to {MAX_LABEL_CHARS} letters")
   return entries


class _Section:
   """!Compiles the section's expressions, odds and changes (what every list and method shares)."""

   def __init__(self, scope: CallScope, combine: Mapping[str, Any], layout: Mapping[str, Any]) -> None:
      """!Keeps what the parts read.
      @param scope    what the expressions read
      @param combine  compile_combine() result (its "exprs" appended to)
      @param layout   compiled layout (the changes' roles)
      """
      ## What the expressions read.
      self.scope = scope
      ## The expressions, shared with the combination methods.
      self.exprs = combine["exprs"]
      ## The compiled layout.
      self.layout = layout

   def value(self, text: Json, owner: str, where: str) -> int:
      """!One expression (a plain number stands for itself).
      @param text   the manifest's value, or None
      @param owner  what it belongs to
      @param where  location
      @return its id, or NO_EXPR for None
      """
      if text is None:
         return NO_EXPR
      if isinstance(text, int) and not isinstance(text, bool):
         text = str(text)
      return compile_expr(text, self.scope, CALL, self.exprs, owner, where)

   def odds(self, src: Json, owner: str, where: str) -> tuple[int, int]:
      """!A chance.
      @param src    {"value", "out_of"}, or None: always
      @param owner  what it belongs to
      @param where  location
      @return (the value's expression or NO_EXPR, what it is out of)
      """
      if src is None:
         return NO_EXPR, DEFAULT_OUT_OF
      check_keys(src, "call_odds", where)
      if src.get("value") is None:
         raise ManifestError(f"{where}.value: an expression (the ruleset language) or a number")
      return (self.value(src["value"], owner, f"{where}.value"),
              integer(src.get("out_of", DEFAULT_OUT_OF), 1, U16_MAX, f"{where}.out_of"))

   def changes(self, src: Json, owner: str, where: str) -> list[list[dict[str, Any]]]:
      """!What a method's calls write.
      @param src    {moment: [{"role", "value"}]}, or None
      @param owner  the method
      @param where  location
      @return per MOMENTS entry [{"role" (id), "role_name", "top" (the most it holds), "value" (expression)}]
      """
      src = {} if src is None else src
      check_keys(src, "call_changes", where)
      out = []
      for moment in MOMENTS:
         rows = src.get(moment, [])
         at = f"{where}.{moment}"
         if not isinstance(rows, list):
            raise ManifestError(f"{at}: a list of changes")
         made = []
         for k, row in enumerate(rows):
            check_keys(row, "call_change", f"{at}[{k}]")
            role, top = single_custom_role(self.layout, row.get("role"), f"{at}[{k}].role")
            if row.get("value") is None:
               raise ManifestError(f"{at}[{k}].value: an expression (the ruleset language) or a number")
            made.append({"role": role, "role_name": row["role"], "top": top,
                         "value": self.value(row["value"], f"{owner} {moment} {row['role']}", f"{at}[{k}].value")})
         out.append(made)
      return out


def compile_calls(b: Mapping[str, Any], layout: Mapping[str, Any], species: Sequence[Mapping[str, Any]],
                  species_fields: Sequence[Mapping[str, Any]], names: Mapping[str, Any], transform: Mapping[str, Any],
                  rules: Mapping[str, Any], limits: Mapping[str, int], combine: dict[str, Any],
                  step_effects: Sequence[Mapping[str, Any]], refs: Sequence[tuple[str, str]], enc: Any,
                  swhere: str) -> dict[str, Any] | None:
   """!The structure's contact lists and call methods (their expressions after the combination methods' and the
   nurseries', in the same list).
   @param b               the merged battle manifest
   @param layout          compiled layout
   @param species         compiled species (key order)
   @param species_fields  compiled species fields
   @param names           the battle's names (types, moves, passives)
   @param transform       compile_growth_rules() result
   @param rules           compiled rules (level_max)
   @param limits          the platform's limits (max_call_lists, max_call_methods, max_contacts)
   @param combine         compile_combine() result (its "exprs" appended to; without methods its "scope" and "base"
                          are made here)
   @param step_effects    compiled step effects
   @param refs            the flags and variables the expressions read (field.game_refs())
   @param enc             this compile's text encoders (the labels)
   @param swhere          location of the structure manifest
   @return {"lists", "methods", "scripts", "contacts" (places of every list), "record_bytes"}, or None without the
           section
   """
   known = call_names(b, swhere)
   if not known["lists"]:
      return None
   src = b[CALLS_KEY]
   w = f"{swhere}: {CALLS_KEY}"
   for key, limit in ((LISTS_KEY, "max_call_lists"), (METHODS_KEY, "max_call_methods")):
      if len(known[key]) > limits[limit]:
         raise ManifestError(f"{w}.{key}: {len(known[key])} (at most {limits[limit]} on this platform)")
   if combine["scope"] is None:
      combine["scope"] = requirement_scope(transform["scope"], species, species_fields, names["types"], names["moves"],
                                           names["passives"], refs)
      combine["base"] = base_stages(transform, len(species))
   scope = CallScope(combine, species, species_fields, names["types"], transform, rules["level_max"], MAX_CAPACITY, w)
   section = _Section(scope, combine, layout)
   lists: list[dict[str, Any]] = []
   first = 0
   for k, one in enumerate(src[LISTS_KEY]):
      at = f"{w}.{LISTS_KEY}[{k}]"
      capacity = integer(one.get("capacity"), 1, MAX_CAPACITY, f"{at}.capacity")
      label = one.get("label", one["name"][:MAX_LABEL_CHARS])
      lists.append({"name": one["name"], "label": label, "label_text": enc.text(label, f"{at}.label"),
                    "key": name_hash(LIST_KEY_PREFIX + one["name"]), "first": first, "capacity": capacity,
                    "accepts": section.value(one.get("accepts"), f"{one['name']} accepts", f"{at}.accepts")})
      first += capacity
   if first > limits["max_contacts"]:
      raise ManifestError(f"{w}.{LISTS_KEY}: {first} contacts in all (at most {limits['max_contacts']} on this "
                          "platform)")
   methods = [compile_method(m, known["methods"][k]["list"], section, step_effects, enc, f"{w}.{METHODS_KEY}[{k}]")
              for k, m in enumerate(src.get(METHODS_KEY, []))]
   for key, entries in ((LISTS_KEY, lists), (METHODS_KEY, methods)):
      if len({e["key"] for e in entries}) != len(entries):
         raise ManifestError(f"{w}.{key}: two names have the same save key; rename one")
   return {"lists": lists, "methods": methods, "scripts": known["scripts"], "contacts": first,
           "record_bytes": layout["bytes"]}


def compile_method(m: Mapping[str, Any], list_index: int, section: _Section,
                   step_effects: Sequence[Mapping[str, Any]], enc: Any, where: str) -> dict[str, Any]:
   """!One call method.
   @param m             the manifest's method (its names checked: call_names())
   @param list_index    its contact list
   @param section       what compiles its parts
   @param step_effects  compiled step effects
   @param enc           this compile's text encoders
   @param where         location
   @return {"name", "label", "label_text", "key", "list", "direction", "check" (index or NO_CHECK), "check_name",
           "requires", "odds", "out_of", "fee", "after", "arrive_odds", "arrive_out_of", "rest", "changes", "flags"}
   """
   name = m["name"]
   label = m.get("label", name[:MAX_LABEL_CHARS])
   direction = m.get("direction", DIRECTIONS[0])
   check = NO_CHECK
   if direction == INCOMING:
      check = step_index(step_effects, m.get("check"), f"{where}.check")
      if m.get("fee") is not None:
         raise ManifestError(f"{where}.fee: only an outgoing call has a fee")
   elif m.get("check") is not None:
      raise ManifestError(f"{where}.check: only an incoming call is checked by a step effect")
   fee = NO_EXPR
   if m.get("fee") is not None:
      check_keys(m["fee"], "call_fee", f"{where}.fee")
      if m["fee"].get("value") is None:
         raise ManifestError(f"{where}.fee.value: an expression (the ruleset language) or a number")
      fee = section.value(m["fee"]["value"], f"{name} fee", f"{where}.fee.value")
   odds, out_of = section.odds(m.get("odds"), f"{name} odds", f"{where}.odds")
   arrives = m.get("arrives")
   after, arrive_odds, arrive_out_of = NO_EXPR, NO_EXPR, DEFAULT_OUT_OF
   if arrives is not None:
      check_keys(arrives, "call_arrives", f"{where}.arrives")
      after = section.value(arrives.get("after"), f"{name} arrives after", f"{where}.arrives.after")
      arrive_odds, arrive_out_of = section.odds(arrives.get("odds"), f"{name} arrives odds", f"{where}.arrives.odds")
   changes = section.changes(m.get("changes"), name, f"{where}.changes")
   if arrives is None and any(changes[MOMENTS.index(moment)] for moment in ("arrived", "lost")):
      raise ManifestError(f"{where}.changes: arrived and lost need the method's arrives")
   return {"name": name, "label": label, "label_text": enc.text(label, f"{where}.label"),
           "key": name_hash(METHOD_KEY_PREFIX + name), "list": list_index, "direction": direction, "check": check,
           "check_name": m.get("check"),
           "requires": section.value(m.get("requires"), f"{name} requires", f"{where}.requires"),
           "odds": odds, "out_of": out_of, "fee": fee, "after": after, "arrive_odds": arrive_odds,
           "arrive_out_of": arrive_out_of, "rest": section.value(m.get("rest"), f"{name} rest", f"{where}.rest"),
           "changes": changes, "flags": 0 if arrives is None else FLAG_ARRIVES}


# -- C++ ----------------------------------------------------------------------------------------------------------

def emit_calls(calls: Mapping[str, Any] | None) -> list[str]:
   """!The C++ of capsule::call::kCalls and the contacts' storage (its own namespace, after the battle's tables).
   @param calls  compile_calls() result
   @return lines (none without the section: the engine's empty default is linked)
   """
   if calls is None:
      return []

   def codes(label: Sequence[int]) -> str:
      """!A text's codes as a brace list."""
      return "{" + ", ".join(f"0x{x:02X}" for x in label) + "}"
   lists, methods = calls["lists"], calls["methods"]
   L = ["", "namespace capsule::call {", "", "namespace {", ""]
   L += [f"const text::Code kListLabel{k}[] = {codes(one['label_text'])};" for k, one in enumerate(lists)]
   L += [f"const text::Code kMethodLabel{k}[] = {codes(m['label_text'])};" for k, m in enumerate(methods)]
   # ListData {label, key, accepts, first, capacity, reserved}
   L.append("const ListData kLists[] = {")
   L += [f"    {{kListLabel{k}, 0x{one['key']:08X}u, 0x{one['accepts']:04X}, {one['first']}, {one['capacity']}, "
         f"{{0, 0, 0}}}},   // {one['name']}" for k, one in enumerate(lists)]
   L.append("};")
   # ChangeData {value, role, reserved}: every method's, moment by moment
   changes = [(m, moment, c) for m in methods for moment, rows in zip(MOMENTS, m["changes"]) for c in rows]
   if changes:
      L.append("const ChangeData kChanges[] = {")
      L += [f"    {{0x{c['top']:08X}u, 0x{c['value']:04X}, 0x{c['role']:02X}, 0}},   "
            f"// {m['name']} {moment}: {c['role_name']}" for m, moment, c in changes]
      L.append("};")
   # MethodData
   if methods:
      L.append("const MethodData kMethods[] = {")
      at = 0
      for k, m in enumerate(methods):
         ends = []
         first = at
         for rows in m["changes"]:
            at += len(rows)
            ends.append(str(at))
         L.append(f"    {{kMethodLabel{k}, 0x{m['key']:08X}u, 0x{m['requires']:04X}, 0x{m['odds']:04X}, {m['out_of']}, "
                  f"0x{m['fee']:04X}, 0x{m['after']:04X}, 0x{m['arrive_odds']:04X}, {m['arrive_out_of']}, "
                  f"0x{m['rest']:04X}, {first}, {{{', '.join(ends)}}}, {m['list']}, "
                  f"static_cast<Direction>({DIRECTIONS.index(m['direction'])}), 0x{m['check']:02X}, {m['flags']}, "
                  f"{{0, 0}}}},   // {m['name']}")
      L.append("};")
   L += [f"CAPSULE_EWRAM_BSS uint8_t g_records[{calls['contacts']} * {calls['record_bytes']}];",
         f"CAPSULE_EWRAM_BSS ContactInfo g_info[{calls['contacts']}];",
         f"CAPSULE_EWRAM_BSS uint8_t g_counts[{len(lists)}];",
         "CAPSULE_EWRAM_BSS Ringing g_ringing;",
         "", "} // namespace", "",
         f"static_assert({len(lists)} <= kMaxLists && {len(methods)} <= kMaxMethods && "
         f"{calls['contacts']} <= kMaxContacts,",
         "              \"more contact lists, call methods or contacts than the engine holds\");",
         "const CallData kCalls = {",
         f"    kLists, {'kMethods' if methods else 'nullptr'}, {'kChanges' if changes else 'nullptr'}, g_records, "
         f"g_info, g_counts, &g_ringing, {calls['contacts']}, {len(lists)}, {len(methods)}",
         "};", "", "} // namespace capsule::call", ""]
   return L


def call_ids(calls: Mapping[str, Any] | None) -> list[str]:
   """!battle_ids.h CALL_LIST_<NAME> and CALL_METHOD_<NAME> (nothing without the section).
   @param calls  compile_calls() result
   @return lines
   """
   if calls is None:
      return []
   L = [f"inline constexpr uint8_t CALL_LIST_{ident(one['name'])} = {k};   ///< Contact list {one['name']} "
        f"({one['capacity']} contacts)." for k, one in enumerate(calls["lists"])]
   L.append(f"inline constexpr int NUM_CALL_LISTS = {len(calls['lists'])};")
   L += [f"inline constexpr uint8_t CALL_METHOD_{ident(m['name'])} = {k};   ///< Call method {m['name']}."
         for k, m in enumerate(calls["methods"])]
   L.append(f"inline constexpr int NUM_CALL_METHODS = {len(calls['methods'])};")
   return [*L, ""]


# -- Python mirrors -----------------------------------------------------------------------------------------------

def entry_of(c: Mapping[str, Any], key: str, which: int | str) -> Mapping[str, Any]:
   """!A compiled contact list or call method.
   @param c      compile_battle() result
   @param key    LISTS_KEY or METHODS_KEY
   @param which  its index or name
   @return it
   @throws ManifestError for one the structure does not have
   """
   entries = (c.get("calls") or {}).get(key, [])
   for k, entry in enumerate(entries):
      if which in (k, entry["name"]):
         return entry
   raise ManifestError(f"{CALLS_KEY}.{key}: no {which!r} ({', '.join(e['name'] for e in entries) or 'none declared'})")


def contact_value(c: Mapping[str, Any], expr: int, parts: Mapping[str, int], callee: Mapping[str, Any],
                  caller: Mapping[str, Any] | None = None, context: Mapping[str, Any] | None = None,
                  game: Mapping[str, int] | None = None) -> int:
   """!One of the calls' expressions (combine::call_value()).
   @param c        compile_battle() result
   @param expr     the expression's id (not NO_EXPR)
   @param parts    CALL_PARTS' values (absent: 0)
   @param callee   the contact's record dict
   @param caller   the party member's record dict, or None
   @param context  context value name -> value
   @param game     "flag.NAME" / "var.NAME" -> value
   @return its value (0 to COMBINE_VALUE_MAX)
   """
   records = [callee] if caller is None else [callee, caller]
   values = input_values(c, {"roles": RECORDS, "records": list(range(len(RECORDS)))}, records, context, game)
   values.update({part: int(parts.get(part, 0)) for part in CALL_PARTS})
   return max(0, min(rc.COMBINE_VALUE_MAX, value_of(c, expr, values)))


def accepts(c: Mapping[str, Any], which: int | str, record: Mapping[str, Any],
            caller: Mapping[str, Any] | None = None, parts: Mapping[str, int] | None = None,
            context: Mapping[str, Any] | None = None, game: Mapping[str, int] | None = None) -> bool:
   """!Whether a contact list takes a creature (call::accepts(), its room aside).
   @param c        compile_battle() result
   @param which    the list's index or name
   @param record   the creature's record dict
   @param caller   the party member's record dict, or None
   @param parts    CALL_PARTS' values
   @param context  context values
   @param game     flags and variables
   @return true when it does
   """
   expr = entry_of(c, LISTS_KEY, which)["accepts"]
   return expr == NO_EXPR or contact_value(c, expr, parts or {}, record, caller, context, game) != 0


def call_preview(c: Mapping[str, Any], which: int | str, callee: Mapping[str, Any],
                 caller: Mapping[str, Any] | None = None, parts: Mapping[str, int] | None = None,
                 context: Mapping[str, Any] | None = None, game: Mapping[str, int] | None = None) -> dict[str, Any]:
   """!What a call would be, before any draw: whether it may be made, its chances, price, times and changes.
   @param c        compile_battle() result
   @param which    the method's index or name
   @param callee   the contact's record dict
   @param caller   the party member's record dict, or None
   @param parts    CALL_PARTS' values before the call
   @param context  context values
   @param game     flags and variables
   @return {"requires" (bool), "odds" (None: always), "out_of", "fee", "after" (None: it does not set out),
           "arrive_odds" (None: always), "arrive_out_of", "rest", "changes": {moment: {role: its new value}}}
   """
   m = entry_of(c, METHODS_KEY, which)
   before = dict(parts or {})
   # an answered call counts before anything it changes
   answered = {**before, "calls": min(U16_MAX, before.get("calls", 0) + 1)}

   def value(expr: int, read: Mapping[str, int], missing: int | None, top: int = rc.COMBINE_VALUE_MAX,
             record: Mapping[str, Any] = callee) -> int | None:
      """!An expression, or what stands for a missing one."""
      return missing if expr == NO_EXPR else min(top, contact_value(c, expr, read, record, caller, context, game))
   changes: dict[str, dict[str, int]] = {}
   for moment, rows in zip(MOMENTS, m["changes"]):
      record = dict(callee)
      for row in rows:
         read = before if moment == "unanswered" else answered
         record[row["role_name"]] = value(row["value"], read, 0, row["top"], record)
      changes[moment] = {row["role_name"]: record[row["role_name"]] for row in rows}
   arrives = bool(m["flags"] & FLAG_ARRIVES)
   return {"requires": value(m["requires"], before, HOLDS) != 0, "odds": value(m["odds"], before, None),
           "out_of": m["out_of"], "fee": value(m["fee"], before, 0),
           "after": value(m["after"], answered, 0, U16_MAX) if arrives else None,
           "arrive_odds": value(m["arrive_odds"], answered, None), "arrive_out_of": m["arrive_out_of"],
           "rest": value(m["rest"], before, 0, U16_MAX), "changes": changes}
