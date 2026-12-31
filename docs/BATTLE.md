# Battle

The battle engine, its data and rulesets, the Starter sample's rules, the bag, item use, the save image and growth.

## Battles

`capsule::battle` (`include/capsule/battle/battle.h`) runs battles; what a
battle does that is content is data (`include/capsule/battle/data.h`), and
the formulas behind stats, experience, rewards and escape and the pipelines
of damage, speed, accuracy and critical hits are the game's ruleset
(`include/capsule/battle/ruleset.h`, `pipeline.h`). Following the spec
(C-08, D-18, D-20, D-22, D-23, P-13, P-18):

- **Generic core (P-13).** The engine names no franchise terms: it knows
  parties, members, presenters, traits, passives, categories and rewards;
  a game's words for them are its manifest's `terms` (the Starter sample
  says Rival, Temperament, Talent, Charm, Coins) and its message texts. A
  `Participant` brings party data (`PartyData`: members, presenters, AI
  flags, rank, `PARTY_NO_ESCAPE`), records (`monster::Party`), or both;
  `PARTY_UNOWNED` parties (creatures met without an owner) announce each
  creature (`appeared`), need a position per creature, are never replaced
  and are not written back. `can_escape()` refuses running when the setup
  has `SETUP_NO_ESCAPE` or a party on another side has `PARTY_NO_ESCAPE`.
  `tools/ci/check_principles.sh` rejects the franchise words in the battle,
  monster and text core, the battle bench, the tools and the neutral battle
  data (tests/data/battle_*, tests/data/effects, tests/bench, samples).
- **Messages.** The engine says the messages of `battlec.texts`
  `REQUIRED_MESSAGES` itself; every manifest gives them. The others
  (`OPTIONAL_MESSAGES`: super_effective, not_very_effective, hit_count, the
  confusion / flinch / protect texts, recoil, drained, healed, hp_full) are
  only named by data and logic (chart and tier messages, condition texts,
  effect `say`): a manifest may leave them out, and then cannot name them
  (the Starter leaves out hit_count, protected, protect_start and recoil).
- **Passive slots** (D-25 decision 6): structure `passive_slots` lists the
  slots per species, `[{"name", "rolled"}]` (default one rolled slot, at
  most 4 on the GBA and 8 elsewhere). A species names up to one passive per
  slot (an empty slot gives the first slot's passive), a member its slot by
  index or name, and the generation entry `passive_selector` `[0, "last"]`
  rolls among the rolled slots up to the species' last filled one. A slot
  that is not rolled (`"rolled": false`) is given only by data or logic: the
  classic sample's `hidden` slot is its manifest's choice, not the engine's
  shape. The PassiveSelector role keeps the slot in its low bits (enough for
  the slot count; the compiler checks the width).
- **Presenters** (who shows a party on screen): each party names up to two.
  A battle opens with `Phase::Intro`, one party per step: its presenters
  enter (`EventKind::Presenter` cues), speak their intro
  (`EventKind::PresenterText`; without one a party given as data says
  `party_challenge`), and those that leave after the intro go; the rest
  leave right before the party's first send-out unless they stay. When a
  party is defeated its returning presenters come back and say their defeat
  text; the winners say their victory text. The engine only queues cues;
  `battle::presenter_view` (`presenter_view.h`) plays them with sprites,
  the video blend and the sequence player (slide, fade, sequence, stay).
- **One State, driven in steps.** `start()` copies the parties in and
  refuses setups that could never finish (a party with nothing to send out
  or no position, an unowned party larger than its positions). Each
  `step()` runs one small unit of work (one party's intro, the opening send-outs, one battler's
  switch-in effects, one target's accuracy check, one effect or one hit of a
  move, one experience award, one level-up, one battler's end-of-turn
  effects, one replacement) and records what happened as presentation events
  in a 256-entry ring (text, HP, status, stages, faints, switches, weather,
  experience, levels). A move runs to its end before anything else; its
  experience is shown after it. The presentation plays events at its own
  pace; the engine never waits for it. `request()` / `choose()` take human
  choices (move and target, switch, run, replacements) and refuse invalid
  ones.
- **Formats are data.** Positions, sides, reach between positions (`all`,
  or `adjacent` for triples) and the screen layout; the Starter has 1 vs 1
  and 2 vs 2. A side's positions are split between its parties;
  `stands` say where each side's presenters stand.
- **The turn structure is data** (D-22 A11, E6b; `turn`,
  `capsule::battle::TurnRules`): the order brackets of running, switching,
  items and moves (`"move": "priority"` uses each move's priority, a number
  puts every move in one bracket; then speed, then the `tie` rule:
  `random_byte`, a byte drawn per battler each turn, or `position`), the
  end-of-turn phases in order (`weather`: countdown and residual damage;
  `battlers`: each battler's residual hooks, optionally only some sources
  and in their own order; `sides` / `field`: each condition's residual for
  each of its battlers or `"each": "once"`, then its countdown; `regen`: the
  resources' regeneration; `delayed`, E13b: each position's pending effect of
  effect `delay` counts down and lands, needed by logic that uses `delay`), the hook
  dispatch order of the sources (`effect_order`: status, volatile, side,
  field, weather, passive, item, each once) and the battle start
  (`switching`: send-outs foes first or in position order, switch-in hooks
  by speed or in send-out order). Every key is optional; the defaults are
  the engine's former fixed order, which the sample writes out.
- **Logic is effect code** (D-22 decision 1, D-23 section 1;
  `include/capsule/battle/effect.h`): every move, passive, held item,
  status, volatile, weather, side and field condition is an *owner* of one
  bytecode bank
  (`BattleData::effects`, compiled by `tools/effect_compiler.py`) with
  handlers for engine hooks (`switch_in`, `switch_out`, `faint`,
  `turn_start`, `before_move`, `used_move`, `before_accuracy`, `try_hit`,
  `before_damage`, `damaging_hit`, `after_hit`, `after_move`, `set_status`,
  `stage_change`, `update`, `residual`, `order`, the condition-own
  `try_start` / `start` / `already` / `end`, `side_residual`,
  `field_residual`; E13b: `try_switch`, which may refuse a battler's chosen
  switch or run (trapping; a forced switch does not ask; C5: the battler's
  own owners, then the `per_foe` handlers of each active foe's owners, so a
  foe can trap it; `is_trapped()` asks without texts, `choose()` says why
  once a turn), and `redirect`, which may retarget another battler's chosen
  single-target move (C5: `selected` / `selected_foe` moves, a target
  phase's single target too; value 255 in, `modify set BATTLER` claims it,
  the first valid claim in position order wins) and move phases
  (`use`, `target`, `try_hit`, `hit`, `after_move`; E13b: `land`, a pending
  effect's arrival). E13b's primitives: `stage ... silent` (no text),
  `reset_stages WHO` (every stage to 0, no texts, no stage_change hooks),
  `delay WHO amount turns` (the move's land phase on that position later),
  `reward amount` (the reward pool), `end_battle` (the battle ends, nobody
  wins; C5: the unit stops there and the experience earned is paid before the
  End event); refs `targeted_by` (the last move that reached a battler past
  protection and accuracy since it entered), `delayed_turns`,
  `human`, `unowned`, `gene(STAT)` and `species_field(NAME)`; the `crit` flag
  is set before the `before_damage` hooks run, and a typed `damage_hp` runs
  them too (C5: without the flag). C5: the type a move hits a target with
  (the `move_type` point) is worked out once per target and is what hooks,
  phases and point handlers read as `move.type`; an unstored record role
  cannot be written. The move skeleton stays engine code (before_move, costs,
  "used", use, targets, per target before_accuracy / accuracy / try_hit /
  hit, after_move); a phase that yields (each hit of a `repeat`ed `damage`)
  or asks (`ask`, `switch ... pass`) is suspended in `State::mv.run` and
  goes on in the next step, a human's answer coming through `request()`
  (`SwitchTarget`, `LearnMove`, `Choice`) and `choose()` with
  `ActionKind::Answer`. Hooks run the holder's owners in the manifest's
  dispatch order (`turn.effect_order`; the sample: its status, its
  volatiles, its side's and the field's conditions, the weather, then its
  passive and held item); a
  battler never re-enters a hook it runs (a berry fires once), and
  past `kMaxEffectDepth` nested runs a dispatch is skipped and
  `State::vm.faults` counts it. `src/battle/effect_host.cpp` implements the
  VM's host functions (reads, writes, record roles, draws on the battle
  stream, the primitives). Logic comes from the `.ceffect` sources the
  manifest names (`"effects": ["effects/moves.ceffect", ...]`, with owner
  `"texts"`, `"cues"` and `"tags"`); the manifest keeps only data. A
  damaging move without logic hits each target once; `on switch_in per_foe`
  marks a switch-in handler that also runs once per foe on the field. The
  legacy effect lists, hook handlers and modify fields (before E4c) are
  unknown keys. Point handlers (below) are part of their owner.
- **Stats are data** (D-20 C): the manifest's `stats` list names each
  permanent stat, its in-game label and the ruleset stat formula that
  computes it (`rules::stat(index, ...)`); one is the pool stat (hit points,
  `max_hp()`), one the order stat (turn order and escape), and at most one
  the odds stat (`"odds": true`, E9: the ruleset's optional `effect_odds`
  pipeline reads it for both battlers when effect logic rolls `odds(n, m[,
  by, on])`; see ["Starting a new game from the Starter sample"](#starting-a-new-game-from-the-starter-sample)). Up to 10 stats on
  the GBA and 32 elsewhere (`kMaxStats`; the compiler checks the target's
  limits, `--platform`); arrays hold `kMaxStats` and the count is read at run
  time. Traits may change the stats with the `trait` flag.
- **Stages are data** (D-22 A7, E6a): the manifest's `stages` records, in
  stage order (`STAGE_<NAME>` ids): a stat's stage, accuracy, evasion or the
  critical-hit stage, each with its label, its range (within +-15) and its
  table (`[num, den]` per stage; odds for the crit stage) or a ruleset
  formula of (value, stage). Stage changes clamp to the stage's range; the
  pipelines read them through `stage_scale(id, v, stage)` (the inputs
  `offense_stage_id`, `defense_stage_id`, `speed_stage_id`), `staged()` (the
  table every stat stage shares), `accuracy_staged()` and `crit_chance()` /
  `crit_out_of()`.
- **The type chart's tiers are data** (D-22 A6, E6a): `chart.tiers` (up to
  8: a Q8 factor, or decisive `zero` / `ko` with a message), the combine mode
  of a defender's types (`exponent`: the pipelines' `type_exp` with
  `pow2()`; `multiply`: one combined factor; `sequential`: each factor in
  turn; `type_scale(v)` applies whichever), `messages.above` / `below`,
  `types_per_species` and `added_types` (at most 3 types per battler), and
  the matchups (tier names or multipliers; the rest take `default`).
- **Categories are data**: up to four, each naming the attacker's and the
  defender's stat by name (none: a non-damaging category); damage and the
  self-hit (`rules.self_hit.category`) take their stats from it.
- **Pipelines** (D-20 D, P-14): damage, a self-hit (effect `self_hit`),
  speed, accuracy and critical hits are the ruleset's pipelines, lists of
  steps (`let` a value with an optional clamp, run a modifier `point` on it,
  `roll` a draw at exactly that position) compiled to straight-line C++
  (`rules::damage()` ... `rules::crit()`, `include/capsule/battle/pipeline.h`).
  The engine gathers the inputs (stats, stages, crit, spread, same type,
  type exponent, ...) and uses the outputs; the type chart's decisive tiers
  end a matchup before the pipeline, the first in type order winning (C-08h). The Starter's
  ruleset writes out its own steps (critical, same type, type chart, spread,
  weather, a 92-108 % roll last, status, passive / item) with Q8
  truncations and one draw (["Starter rules"](#starter-rules)).
- **Points**: a point (`offense`, `power`, `weather`, `damage`, `speed` in
  the sample) names its sources in order (user / target passive, item,
  status; the weather; E13b: the move's own handlers, each side condition on
  a battler's side and each volatile it has); `battle::run_point()` runs their
  handlers in that order, each seeing the value clamped to 16 bits, then the
  point's range clamps it; a point nobody handles costs a mask test. A point
  named `move_type` (E13b) is run by the engine on a hit's type before the
  chart, the same-type check and `type_scale()`; point handlers then read the
  type the hit has as `move.type` (hooks still read the move's own). Point handlers are
  the pure part of the effect language (`point power when move.type ==
  "Flame" { modify by 1.2; }`: reads, arithmetic, `if`, `modify by | add |
  set`; no writes, events or draws, so previews never draw), compiled to one
  generated `rules::point_handler()` switch. Statuses and weathers carry
  point handlers too (Scorch's damage, Shock's speed, Storm's type
  multipliers in the Starter), and so do moves (variable power, a type by
  weather or genes), volatiles and side conditions (screens; E13b).
- **Conditions are records** (D-22 A3-A5, D-23 section 2): `statuses`
  (at most 63), `volatiles` (32: a bit per battler, with up to 8 counters
  and 4 words in all, cleared at the end of the turn, on switch-out or on
  faint as the record says, handed on by a passing switch), `weathers`,
  `side_conditions` (turns and layers per side) and `field_conditions`
  (turns), plus `move_flags` (16; `move.has(flag)`) and `tags` (16). A
  record's declarative fields are templates the battle compiler expands
  into effect code in front of the condition's own `.ceffect` handlers
  (`tools/battlec/conditions.py`): residual damage (optionally escalating),
  lost turns (odds or a length), cure odds, thawing by a move flag or a
  type, immune types, durations, chains (`chain {den, cap, kept_by}`) and
  texts; the engine keeps only names, texts, owners and the volatiles'
  slots and clear rules. Each battler also keeps the last damage it took
  from a move (`taken.*`). The Starter's flinch and daze are such records.
- **AI (D-18)** decides at the start of each turn from that moment's state,
  before any human choice exists, with one draw for the turn that every
  estimate's damage roll scales;
  flags pick expected damage, avoiding moves with no effect, and status moves.
- **Progression is data** (D-22 A8 / A12, E6c; `capsule::battle::ProgressRules`).
  Experience is the ruleset's `exp_gain` (with the foe's party rank as
  `foe_rank`, clamped to `rules.rank_max`), shared by `exp_policy`:
  `share` `faced` (battlers that were on the field with the foe), `active`
  or `party`, `receivers` `human_side` or `opposing_sides` (AI parties too),
  `outsider` `never` or `owner_id` (1 for records whose owner_id is not
  `Setup::owner_id`). Level-ups recompute stats and learn the level's moves
  into free slots; with every slot taken `learn.on_full` skips the move,
  replaces the oldest (`replace_oldest`) or asks (`request`: step() returns
  Input, request() gives `RequestKind::LearnMove`, `State::learn.move` is the
  move, the answer is the slot to forget or `kKeepMoves`; AI parties keep
  their moves). `learn.default_moves` (`last_n_by_level` or `first_n`) picks
  the moves of creatures built without any. A move resource's maximum (PP)
  is its `max` formula of the move's base and the slot's raises (see
  Resources). `make_monster()` runs the
  `generation` list in order, which is its draw order: `random_range`
  ([lo, hi]; `"max"` = the role's width; `"last"` = the last trait or the
  species' last rolled passive slot; one draw up to 65536 values, two for a
  power of two above, none for a single value), `constant`, or `derived`
  (an expression over the record's single-element roles, 32-bit ones as
  `NAME_hi` / `NAME_lo`, generated as `rules::derive()`; a role the layout
  does not store is read through `battle::record_value()`). The defaults
  are neutral (D-22 decision 8): `learn.default_moves` and
  `exp_policy.share` have none and must be given, `learn.on_full` is
  `skip`, `exp_policy` gains go to the human side without an outsider bonus,
  and without a `generation` list nothing is drawn (every role keeps its
  default), then fills every persisted resource. The sample writes out the
  engine's former fixed rules (tests/data/battle_progress shows the others).
- **Resources** (D-25, `include/capsule/battle/data/resources.h`,
  `tools/battlec/resources.py`): every pool a battler spends or loses is a
  structure record of `resources`, in the order costs are paid. A `battler`
  resource has one pool per battler with a stat as its maximum; exactly one
  has `"empty": "faint"` on the pool stat: the hit points (`Battler::hp`).
  A `move` resource has one pool per move slot (`Battler::move_pool`): its
  `base` names the move field every move states (e.g. `pp`), its `max` a
  ruleset formula of (base, raises) (default the base) and `raises` the
  record role of each slot's raises. `persist` names the record role a pool
  is kept in between battles (else it is refilled every battle); the role
  must hold the pool's highest value (a battler pool's stat's analysed
  maximum, a move pool's max formula range or largest base), so a
  write-back never truncates a pool (the engine clamps and asserts too).
  `regen` (a number within int16, or a formula of (value, max)) runs in the
  turn's `regen` end-of-turn phase. A move's `cost` is
  `{resource: amount or formula}` (default: 1 of every move resource); a
  move whose cost cannot be paid is not selectable (player and AI; the AI's
  `save_resources` flag also prefers cheaper moves); a number cost no pool
  can ever reach is refused. A cost on the hit points needs more hit points
  than it takes: paying never faints the user (the move is not usable
  instead). `rules.fallback_move` runs, paying nothing and stating no cost,
  when no move can be paid. Effect logic reads and writes
  `holder.resource(NAME)` / `resource_max(NAME)` and `move.base(NAME)` /
  `move.cost(NAME)`, and has `restore WHO NAME [amount] [every_slot]` and
  `raise WHO NAME delta [every_slot]`. Battlers hold 4 battler resources
  (hit points included) and 2 move resources on the GBA, 8 and 4 elsewhere.
  ```json
  "resources": [{"name": "hp", "label": "HP", "scope": "battler", "stat": "hp", "empty": "faint",
                 "persist": "current_hp"},
                {"name": "pp", "label": "PP", "scope": "move", "base": "pp", "max": "pp_max", "raises": "pp_ups",
                 "persist": "pp"},
                {"name": "ep", "label": "EP", "scope": "battler", "stat": "ep", "regen": "ep_regen"}]
  ```
  `python3 tools/battle_resources.py path/to/battle.json` migrates a battle
  from before E8 (the hit points and PP as resources, the ruleset's `pp_max`
  slot as a named formula and the pp resource's max whenever the ruleset
  has it, `move_slots` 4, the message `no_pp` as `no_usable_move` (dropped
  when both are given), `lock ... no_pp` as `lock ... free`); it writes a
  battle's files all or none.
- **Rewards**: a victory adds the ruleset's `reward(reward_base, level)` for
  each defeated party given as data (its `reward` and its last member's
  level) to the pool effect logic may have added to (`reward`, E13b) and shows
  one `reward` message.
- **Deterministic.** All randomness comes from the battle's own stream,
  seeded in the setup (A-4): the same seed, parties and choices replay the
  same battle (the basis for link lockstep and recorded battles).
- At the end, human parties' records get their persisted resources (HP,
  PP) and raises (0 for a move learned in battle), status, experience,
  level, moves and held item back.

Deliberate differences from the spec: a battler slot is larger than the
spec's 60 B (it carries what level-ups need, so the battle never reads the
records or copies ROM tables until it ends); `kMaxPositions` is 6 (REF-17).

Not in this milestone: point handlers of field conditions (no point source
yet), global owners, AI scripts, battle animations,
link and recorded battles, SOS calls, parties joining, Battle Royal scoring,
stackable rule modules (REF-15), bosses, capture, the Bag, the move-forget
prompt, held-item effects beyond the hooks above.

### Creature records

`capsule::monster` (`include/capsule/monster/monster.h`): engine code reads
records by **role**. Engine roles come from a frozen, append-only registry
(species key, seed, owner ID, experience, level, moves, PP, PP raises, genes,
training, awakening, trait, passive selector, held item, current HP, status,
nickname, text language); IDs never move. PP, PP raises and current HP are
plain storage since E8: the battle reads them only where a resource names
them as its `persist` or `raises` role. A game adds **custom roles** (D-22
decision 2: gender, met data, ribbons, friendship, ...): fields the engine
stores and scripts read and write, but no engine code interprets. The game
picks the roles in its battle data's `monster_layout`; the battle compiler
packs them (bytes and larger fields byte-aligned) and emits the layout table
(offset, element width and count per engine role, the custom role table)
and its hash:

```json
"monster_layout": {"party_size": 6, "move_slots": 8,
                   "roles": ["species_key", "level", {"role": "pp", "width": 6}, {"role": "nickname", "count": 10},
                             {"custom": "gender", "width": 2}, {"custom": "ribbons", "width": 1, "count": 32},
                             {"custom": "friendship", "width": 8, "default": 50}, "..."]}
```

- A plain list is the same with 4 move slots and parties of 6 (record
  transfer fixtures); a battle's layout states both.
- A layout chooses an engine role's width up to the engine's maximum (the
  8- and 16-bit fields battlers keep, 32 for seed, owner ID, experience;
  species key and status are fixed) and the nickname's length (1-12); the
  compiler checks the data fits (32 moves need 6-bit moves: all bits set is
  "no move"). The per-stat roles hold one element per stat, moves / PP / PP
  raises one per move slot (`move_slots` 1-8; battlers hold 8 and the engine
  loops over the layout's). `party_size` is up to 6 on the GBA and 8
  elsewhere; party storage is that cap, formats' `party_max` and parties are
  checked against the layout.
- Custom roles (at most 32) have IDs 0x80 + their index; `battle_ids.h`
  names every role `ROLE_<NAME>`, `monster::find_custom(name_hash("gender"))`
  finds one by name, `monster::reset()` gives a new record their defaults
  (`make_monster()` does). Owner secret, owner name, friendship, form,
  capture device and "nicknamed" are custom roles now (A10): the registry
  keeps their IDs reserved, and a bare old name still compiles as the custom
  role of its old shape. A non-empty nickname names a battler.
- The hash folds the engine role IDs in order, a chosen width or count only
  where it differs from the registry, each custom role as (name hash, width,
  count) — one with a retired role's name and old shape folds that role's ID
  — and the party size where it is not 6; defaults are not folded. The
  sample keeps hash 0x62409274 and its 60-byte record.

A record is at most 100 bytes on the GBA and 256 elsewhere. A role a layout
leaves out reads as 0.

**The party part** (D-36 §3.1 G0): a role entry may give `"party": true` for a
field only party members hold (battle stats, a level or status a game keeps
only in its party). Those roles are packed after all the others, from the
next 32-bit word: the record's first `Layout::box_bytes` bytes are the box
part, what storage keeps; a layout without party roles has `box_bytes` equal
to the record's bytes and keeps its hash (each party role folds a tag into
the hash).

**A layout without battle data:** a game whose records are read by its own
code names a `capsule.record-layout/1` file in its `project.json`
(`"monster_layout": "data/layout.json"`: `schema`, `stats` (the stat names,
in the per-stat roles' order), `monster_layout`). `capsule_game()` compiles
it with `tools/layout_compiler.py` into the game's `kLayout`, checked against
the platform's limits and without the roles a battle needs; it replaces the
engine's empty default (`src/battle/layout_empty.cpp`). A game names either
`"battle"` or `"monster_layout"`, not both.

#### Record transfer (v2)

`include/capsule/monster/transfer.h` moves a record between games whose
layouts differ (trades, links, a save carried to another game).
`export_record()` writes the **canonical transfer record**, keyed by role and
stat instead of bit offset: a version byte, the engine role count and a
presence mask over the engine role IDs, the custom role keys and the stat
table (sorted 32-bit keys: FNV-1a of `"role:" + name` and of `"stat:" +` the
stat's `transfer` key), each present role's width and count, then the values
bit-packed at those widths (per-stat roles in stat table order, move roles
by slot). It is deterministic and layout-independent: the same values in
another role order give the same bytes. `import_record()` copies matching
roles and stats into the receiver's layout; values too wide are clamped to
the receiver's maximum (flag `kTransferNarrowed`; "no move" and the end code
stay all-ones), incoming roles, stats or non-empty elements without a place
are dropped (`kTransferDropped`), and the receiver's own get their defaults
(custom roles' `default`, "no move", end codes, 0, or the layout's
`transfer_defaults`; `kTransferDefaulted`). Games with the same transfer hash
(layout hash and stat keys) can send the raw record (`form_for()`). Nothing
allocates; `transfer_size()` / `kMaxTransferBytes` size the buffer.

```json
"monster_layout": {"party_size": 6, "roles": ["..."], "transfer_defaults": {"spa": {"stat_genes": 7}, "spd": 3}}
```

A game's table (`capsule::monster::kTransfer` for its `kLayout`) comes from
`capsule_transfer_table(battle.json out.cpp)` (cmake/parts/transfer.cmake;
`tools/record_transfer.py emit`); capsule_game() generates it for every game
with battle data (`generated/<name>/transfer.cpp`, linked only when the game
transfers records). The battle compiler checks the stat transfer keys too. `tools/record_transfer.py` is the same
format in Python (record dicts or bytes; `export` / `import` on the command
line) and is checked byte for byte against the C++ (tests/transfer_tests.cpp,
tests/data/transfer). Move indices, species keys and statuses are copied as
numbers: games with different tables remap them themselves.

### Battle data and rulesets

A game lists its battle data in `reference/project.json` (`"battle":
"data/battle.json"`). `tools/battle_compiler.py` compiles it with the
ruleset it names into `battle::kData`, the formula functions and the record
layout, plus `battle_ids.h` (constexpr indices: `SPECIES_...`, `MOVE_...`,
`PARTY_...`, `PRESENTER_...`, `CATEGORY_...`, `FORMAT_...`, `STAT_...`,
`STAGE_...`, `TIER_...`, `RESOURCE_...`, `ROLE_...`) for game code. CMake passes `--platform` so the data is checked against that
platform's limits (`tools/build_settings.py` `PLATFORM_LIMITS`).
The battle data is two manifests (D-23 section 2, E5s): `battle.json`
(`capsule.battle/1`) holds the content and names the ruleset and the
structure manifest; `structure.json` (`capsule.structure/1`, next to it) holds
the game's battle structure. Each file may only hold its own keys (the
compiler names the right file for a key in the wrong one; the lists are
`tools/battlec/manifest.py` `BATTLE_KEYS` / `STRUCTURE_KEYS`). A single-file
manifest from before the split is refused with the command that migrates
it, `python3 tools/battle_split.py path/to/battle.json` (it writes
`structure.json`, or `<name>.structure.json` for another file name, and
moves the structure keys there unchanged, so the compiled data stays the
same). The compiler's docstring describes every key; in short:

```json
{"schema": "capsule.battle/1", "ruleset": "ruleset.json", "structure": "structure.json",
 "types": [{"name": "Fire"}, {"name": "Cosmic"}],
 "moves": [{"name": "Fireball", "type": "Fire", "category": "elemental", "power": 70, "accuracy": 100,
            "cost": {"mp": 8}, "target": "selected"},
           {"name": "Strike", "type": "Cosmic", "category": "physical", "power": 20, "cost": {}}],
 "passives": [{"name": "Blaze Heart", "handlers": [{"point": "power", "code":
   "when move.type == Fire and holder.max_hp > 0 and holder.hp * 5 <= holder.max_hp * 2 { modify by 1.4; }"}]}],
 "species": [{"name": "Emberkit", "types": ["Fire"], "base": [45, 40, 50, 62, 58, 44, 42, 48, 61],
              "passives": ["Blaze Heart"], "growth": "steady", "exp_yield": 62,
              "learnset": [[1, "Strike"], [5, "Fireball"]]}],
 "traits": [{"name": "Even"}, {"name": "Fierce", "up": "attack", "down": "protection", "pct": [115, 88]}],
 "presenters": [{"name": "Coach", "sprite": "sprite:PRESENTER", "enter": {"style": "slide", "frames": 24},
                 "exit": {"style": "slide", "frames": 16}, "intro": "{party} wants to battle!"}],
 "parties": [{"name": "Novice Kit", "presenters": ["Coach"], "reward": 20, "rank": 1, "escape": false,
              "ai": ["damage"], "members": [{"species": "Emberkit", "level": 6}]}],
 "messages": {"used_move": "{user} used {move}!", "...": "..."},
 "effects": ["effects/moves.ceffect"]}
```

```json
{"schema": "capsule.structure/1",
 "monster_layout": {"party_size": 6, "move_slots": 8, "roles": ["species_key", "level", "..."]},
 "stats": [{"name": "hp", "label": "HP", "formula": "vital", "pool": true},
           {"name": "mp", "label": "MP", "formula": "reserve", "trait": false}, "...",
           {"name": "attack", "label": "Attack", "formula": "core"}, "...",
           {"name": "agility", "label": "Agility", "formula": "core", "order": true}],
 "resources": [{"name": "hp", "scope": "battler", "stat": "hp", "empty": "faint", "persist": "current_hp"},
               {"name": "mp", "scope": "battler", "stat": "mp", "persist": "current_mp"},
               {"name": "ep", "scope": "battler", "stat": "ep", "persist": "current_ep", "regen": "ep_regen"}],
 "stages": [{"name": "accuracy", "kind": "accuracy", "range": [-4, 4], "table": [[60, 100], "...", [140, 100]]},
            {"name": "evasion", "kind": "evasion", "label": "evasion", "range": [-4, 4]},
            {"name": "critical", "kind": "crit", "label": "focus", "range": [0, 3],
             "table": ["1/20", "1/10", "1/5", "3/10"]},
            {"stat": "attack", "range": [-4, 4], "table": [[40, 100], "...", [100, 100], "...", [200, 100]]},
            "..."],
 "chart": {"tiers": [{"name": "none", "decisive": "zero", "message": "no_effect"}, {"name": "weak", "q8": 154},
                     {"name": "normal", "q8": 256}, {"name": "strong", "q8": 448}],
           "combine": "multiply", "messages": {"above": "super_effective", "below": "not_very_effective"},
           "types_per_species": 2, "added_types": 1, "default": "normal",
           "matchups": {"Fire": {"Bio": "strong", "Fire": "weak"}}},
 "categories": [{"name": "physical", "offense": "attack", "defense": "defence"},
                {"name": "elemental", "offense": "magic", "defense": "protection"}, {"name": "status"}],
 "growth": {"brisk": "6*n*n + 24*n", "steady": "8*n*n + 32*n"},
 "learn": {"default_moves": "last_n_by_level"}, "exp_policy": {"share": "faced"},
 "formats": [{"name": "Single", "sides": [[0], [1]], "range": "all", "layout": [[64, 92], [176, 52]]}],
 "turn": {"brackets": {"run": 30, "switch": 20, "item": 25, "move": "priority"}, "tie": "random_byte",
          "end_of_turn": [{"run": "weather"}, {"run": "battlers"}, {"run": "sides"}, {"run": "field"},
                          {"run": "regen"}],
          "effect_order": ["status", "volatile", "side", "field", "weather", "passive", "item"]},
 "terms": {"party": "Rival", "passive": {"one": "Talent", "many": "Talents"}}}
```

A structure whose types decide physical or special (an older generation's
rule) states `"category_by_type": {"<type>": "<damaging category>", ...}`
for every type (E11): a damaging move then takes its type's category and
states none (or a non-damaging one, a status move); a move naming another
damaging category is refused (`tools/battlec/stats.py`
`compile_category_by_type()`). Its table also gives the category of a hit
whose type the ruleset's `move_type` point changed; a structure whose moves
state their categories can give that alone (C5): `"hit_category_by_type":
{"<type>": "<damaging category>", ...}` (every type) makes a damaging move
whose hit type is not its own type hit with that type's category (stats,
`move.category`, `taken.category`; e.g. a move whose type is chosen when it is used); both keys at
once are refused.

The structure manifest also holds `rules`, the condition records
(`statuses`, `volatiles`, `weathers`, `side_conditions`,
`field_conditions`), `move_flags`, `tags` and `generation`; the content
manifest also holds `items` and the names logic uses (`texts`, `cues`).

**Neutral defaults** (D-22 decision 8): a key a manifest may leave out
defaults to an identity or the engine's limit, never to a game's numbers:
`rules.stat_cap` 65535, `rules.level_max` 255, `rules.self_hit.power` 1, a
species' `exp_yield` 0, an escalating status's cap 255, no generation list,
the `turn` structure of the engine's former order. Some keys have no default
at all: `monster_layout.party_size`, a trait's `pct` when it names `up` or
`down`, `learn.default_moves`, `exp_policy.share`, `monster_layout.move_slots`
and, since E8, the resources: the faint resource (hit points) must be
declared, every move states each move resource's base, and a move resource
without `max` has its base as maximum. The pool stat stays a stat flag; the
faint resource names it.

A move's logic is `.ceffect` code in the sources `effects` lists (`move "Fireball" { hit { damage; if target.alive
and odds(10, 100) { inflict target Scorch quiet; } } }`; a damaging move without logic hits each target once).

Texts may write `{@concept}` or `{@concept:many}` (messages, status,
weather and presenter texts): the compiler expands the game's terms, so
nothing about terms reaches the ROM. A concept given only in its one form
gets its many form from the terms' plural rule (`"plural": "english"`, the
default: Ability -> Abilities, Status -> Statuses, EXP and Species stay;
`"same"`: the one form); `battle_compiler.plural_of()` is the rule the
studio shows. With the game's scripts manifest (`--scripts`, which
capsule_game() passes) the texts may also use its field placeholders
(`{player}`): `battle::format_text()` keeps them for the printer.
A presenter's entrance or exit may be a sequence (`capsule.sequence/1`, compiled into the battle data); it may
only move sprite slots 14-15 with sprite, wait, blend, sound and loop ops.

A ruleset (`capsule.ruleset/2`) gives the formula slots (`exp_gain`,
`reward`, `escape_odds`), named formulas (with declared `args`, called from
pipelines), the stat formulas (named; each stat names one), the points and
the five pipelines, as integer expressions (`+ - * / %`, comparisons, `min
max clamp abs isqrt if`; in pipelines also `staged`, `accuracy_staged`,
`crit_chance`, `crit_out_of` over the battle's tables, `mulq8`, `pow2`, and
`STAT_CAP` / `LEVEL_MAX` from the battle rules) with a declared range per
input and per result (the sample scales each stat by its own stage,
`stage_scale(offense_stage_id, offense_raw, offense_stage)`, and the type
chart by `type_scale(d)`, so it compiles with differing stat stages and in
every combine mode):

```json
{"schema": "capsule.ruleset/2",
 "constants": {"HP_FLAT": 10, "HP_START": 8, "HP_DIV": 22, "DAMAGE_LEVEL_BIAS": 5, "DEFENCE_PAD": 10,
               "DAMAGE_DIV": 50, "DAMAGE_FLAT": 1, "CRIT": 416, "ROLL_LOW": 92, "ROLL_SPAN": 17, "ROLL_DEN": 100},
 "inputs": {"level": [1, 50], "power": [1, 1023], "attack": [1, 700], "defense": [1, 700], "...": []},
 "formulas": {"damage_base": {"args": ["level", "power", "attack", "defense"],
   "expr": "attack * power * (level + DAMAGE_LEVEL_BIAS) / ((defense + DEFENCE_PAD) * DAMAGE_DIV) + DAMAGE_FLAT",
   "range": [1, 65535]}},
 "stat_formulas": {"vital": {"expr": "HP_FLAT + base / HP_START + level * (base + gene) / HP_DIV",
                             "range": [1, 700]}},
 "points": {"power": {"holder": "user", "sources": ["passive", "item"], "range": [1, 1023]}},
 "pipelines": {"damage": [{"let": "attack", "expr": "stage_scale(offense_stage_id, offense_raw, offense_stage)",
                           "range": [1, "STAT_CAP"]},
                          {"let": "defense",
                           "expr": "if(crit, defense_raw, stage_scale(defense_stage_id, defense_raw, defense_stage))",
                           "range": [1, "STAT_CAP"]},
                          {"let": "power", "expr": "move_power"}, {"point": "power", "on": "power"},
                          {"let": "d", "expr": "damage_base(level, power, attack, defense)", "range": [0, 65535]},
                          {"let": "d", "expr": "if(crit, mulq8(d, CRIT), d)", "range": [0, 65535]},
                          {"roll": "r", "span": "ROLL_SPAN"},
                          {"let": "damage", "expr": "max(d * (ROLL_LOW + r) / ROLL_DEN, 1)"}],
               "...": []}}
```

The compiler bounds every intermediate value over the input ranges and
fails the build if one can leave int32, a divisor's range holds 0, or isqrt
can see a negative value (P-18); the generated function clamps its result to
the declared range, and `ruleset_compiler.py <ruleset.json>` reports whether
the clamp can engage. The battle compiler then checks the ruleset against
the engine: every input range must cover the values the engine can pass
(genes, training and awakening up to what the layout's widths hold, levels
up to `level_max`, the data's base stats and yields, the speed pipeline's
speeds for `escape_odds`, ...), the stat formulas must declare ranges within
16 bits, and every pipeline is analysed over this battle's stats, moves and
tables (`ruleset_compiler.bind()`: a named formula's arguments must stay in
its declared ranges, outputs inside what the engine stores).
`ruleset_compiler.run_pipeline()` evaluates a pipeline in Python with a
point callback (the battle compiler's `point_runner()`, which runs the
handlers with `effect_compiler.run_pure`); the reference-ruleset repo's
pipeline tests reproduce every damage and preview grid
line of the WP-2 goldens with it.
It also keeps each step small: at most 8 effects per handler, 10 hits per
multi-hit move and 4 moves learned at one level, and each text may use only
the placeholders the engine fills for it (`{party}` and `{passive}` among them). Growth rates are expressions in `n` turned into tables
at build time (clamped, never decreasing). The engine itself contains no
game's formulas (P-13): the test and sandbox rulesets are invented.

### Unowned held items

A species may list the items a creature of it met without an owner holds (`tools/battlec/unowned_items.py`,
`capsule/battle/data/unowned_items.h`):

```json
{"name": "Tidepup", "...": "...",
 "unowned_items": [{"item": "Mana Drop", "chance": "50%"}, {"item": "Focus Lens", "chance": "5%"}]}
```

Each entry names a holdable item of the manifest (each item once) and its `chance`, written as every odds of the
battle manifest (`"1/20"`, `"5%"` or `[n, m]`); up to 4 entries, the chances adding up to at most 1 (the rest is the
chance of no item). When a battle starts (`battle::start()`), every battler of an unowned party (`PARTY_UNOWNED`)
that holds no item makes **one** draw from the battle's stream against its species' list and holds the item it falls
on for the battle (`Battler::item`: what item-taking and -giving effects read and change, and what a recruited
creature keeps). A creature that already holds an item (a scripted encounter's record) keeps it; a species whose one
item has the whole chance holds it without a draw; a species without a list draws nothing, so data without unowned held
items keeps every golden run's draws. Setup flag `SETUP_NO_UNOWNED_ITEMS` skips the draws of one battle;
`battle::roll_unowned_item(species, stream)` makes the same draw for a creature game code makes itself.

The structure's optional `unowned_item_roll` lays the draw out: `{"out_of": N, "empty": "last" | "first"}`. The draw
is 0 to `out_of` - 1 (by default the least common multiple of every chance's denominator, at most 65535; each chance
times `out_of` must be whole); the items take their shares in the list's order from 0 and the share of no item
comes after them (`"last"`, the default) or before them (`"first"`: a classic `draw < 45: nothing, < 95: the first
item, else the second` is `out_of` 100, `"first"`, chances 50% and 5%). The table (`unowned_item_data()`) is generated
only when a species lists items; without any the engine's weak default answers none and costs no ROM. The Starter's
Tidepup (Mana Drop 50%, Focus Lens 5%) and Glimmet (Remedy, always) list items under that classic draw; a bestiary's
`held_items` function shows them ([Data formats: Bestiary](DATA_FORMATS.md#bestiary-d-45)).

## Starting a new game from the Starter sample

`samples/starter/` is the engine's neutral sample game (D-25, E9): a complete battle data set with invented
content that a new game copies and then changes, and the engine's neutral reference fixture (its goldens are
recorded with the engine's default random generator). The studio's "Starter" template copies the same files.

| File | What it holds |
| --- | --- |
| `structure.json` | nine stats (`hp`, `mp`, `ep`, `attack`, `magic`, `defence`, `protection`, `intelligence`, `agility`); the resources `hp` (faints when empty), `mp` and `ep` (persisted in the custom roles `current_mp` / `current_ep` like the hit points; `ep` regenerates in the turn's `regen` phase); the categories physical (Attack vs Defence), elemental (Magic vs Protection) and status; nine types in a tiered `multiply` chart; four statuses, two volatiles, one weather; 8 move slots, party size 6; the terms Rival, Temperament, Talent, Charm, Coins |
| `ruleset.json` | stat formulas `vital` (HP), `reserve` (MP, EP: their own bases and growth) and `core`; `ep_regen`; the damage, speed, accuracy and crit pipelines with points for talents and charms; the `effect_odds` pipeline; the Starter's own numbers ("Starter rules") |
| `battle.json` | the nine types, 28 moves (each type a physical move paying EP, an elemental move paying MP and a status move paying MP; `Strike`, the free and weak fallback move), nine talents (two latent slots per species), three charms, six temperaments, nine creatures (one per type), a presenter, three rivals and the engine messages |
| `effects/*.ceffect` | the moves', talents', charms' and conditions' logic (secondary effects and statuses roll `odds()`) |
| `assets.json` | placeholder art, simple shapes only: a front / back sprite per creature, the presenter, the backdrop |
| `README.md` | the Starter rules table (every number and formula) and how to change them |

**Intelligence and effect odds.** `stats[].odds: true` names the stat (here Intelligence) that the ruleset's
optional `effect_odds` pipeline reads for both battlers (`user_stat`, `target_stat`, besides `effect_chance`,
`effect_out_of` and both levels). Effect logic asks for odds with `odds(n, m)` (the user against the target) or
`odds(n, m, by, on)`; the Starter scales them by `(2 * user_stat + 60) / (user_stat + target_stat + 60)` (see
"Starter rules"), then runs the points
`odds` (the user's talent and charm: Insight, Focus Lens) and `resist` (the target's: Stubborn). A ruleset without
`effect_odds` gets the plain odds, drawn exactly like `chance(n, m)`. `battle::effect_odds_preview()` gives the
odds without drawing (AI, editors).

To start a game from it (the toolkit's **New game** with the Starter template does steps 1 and 2, and adds a world
and a first scene, `src/game.cpp`, so the game builds at once: ["Building a game"](BUILDING.md#building-a-game)):

1. Copy `samples/starter/` into the game, e.g. as `data/` beside `reference/project.json`.
2. In `project.json`, name the copies by relative path: `"battle": "data/battle.json"`, `"assets":
   "data/assets.json"` (see `apps/starter_battle/reference/project.json`, which names the sample in place).
3. Rename and change what the game needs: stats, resources and costs (`resources`, each move's `cost`), types and
   the chart, the creatures, moves and logic; replace the shape art. `python3 tools/battle_compiler.py
   data/battle.json out.cpp --platform gba` checks the data against the GBA's limits.
4. Keep scenarios for the bench (`tests/bench/starter/*.json` are examples: each reproduces a golden transcript)
   and record the game's own expectations once its rules settle.

The sample's own checks: `starter_golden_tests` (transcripts and the odds grid in `tests/data/starter/golden`,
plus the resource and odds rules), `starter_sample_tests` (`tests/test_starter_sample.py`: the sample's contract,
every platform) and `bench_starter_*` (the bench `capsule_starter_bench`, default generator).

## Starter rules

The Starter's numbers and formulas are its own (C2, the developer's decision of 2026-10-19): no stage table, odds,
factor or formula shape of another game. Every rule is data in `samples/starter/` (ruleset constants, structure
records, effect logic), so a new game changes them there; the engine only runs the pipelines, points and formulas.
`samples/starter/README.md` has the same table with notes on changing it; `starter_golden_tests` checks the main
numbers directly (caps, stage tables, crit odds and factor, chart tiers, the roll, regen, escape, experience,
reward, the odds bound).

| Rule | Number or formula | Where | Why |
| --- | --- | --- | --- |
| Level cap | 50 | `structure.json` `rules.level_max` | a short game; the growth curves stay small (16 200 / 21 600 EXP) |
| Stat cap | 700 | `rules.stat_cap` | just above the highest HP the formula reaches (654); every stat formula stays within it |
| Staged stats | up to 1400 (`STAGED_CAP`: the stat cap x the top stage's x2) | `ruleset.json` `constants`, the `attack` / `defense` / `speed` lets, the `offense` point, the inputs `attack`, `defense`, `speed`, `foe_speed` | a staged stat is not clamped at the stat cap, so +3 and +4 still count at the top end (C4) |
| Genes | 0..15 per stat | `stat_genes` role, 4 bits | unchanged record layout |
| HP (`vital`) | `10 + base / 8 + level * (base + gene) / 22` (10..654) | `ruleset.json` `stat_formulas` | a small head start from the base, then linear growth: low levels are not one-hit |
| MP, EP (`reserve`) | `6 + level * (base + gene) / 30` (6..456) | `stat_formulas` | pools sized for 2-4 casts at low levels; no temperament |
| Attack .. Agility (`core`) | `(3 + base / 16 + level * (base + gene) / 36) * temperament / 100` (2..451) | `stat_formulas` | the same shape as HP with a smaller head start |
| Temperaments | raised stat x1.15, lowered stat x0.88 | `battle.json` `traits[].pct` | a slight net gain, so no temperament is a pure loss |
| Damage | `Attack * power * (level + 5) / ((Defence + 10) * 50) + 1` | `formulas.damage_base` | attack against padded defence: a low Defence does not multiply damage without bound |
| Damage order | base, crit, same type, chart, spread, weather point, roll, damage / guard points, at least 1 | `pipelines.damage` | the roll comes last so every factor is rolled together |
| Damage roll | 17 outcomes, x0.92 .. x1.08 (`ROLL_LOW` 92, `ROLL_SPAN` 17, `ROLL_DEN` 100) | `pipelines.damage` | a narrow roll, centred on x1 |
| Critical hit | x1.625 (`CRIT` 416 / 256); uses the target's Defence without its stages, the user's stages apply | `pipelines.damage` | a crit pierces the target's guard; boosts the user earned still count |
| Crit odds | stage 0..3: 1/20, 1/10, 1/5, 3/10 | `structure.json` `stages` (critical) | rare by default, a real choice at the top stage |
| Same type | x1.2 (`SAME_TYPE` 307 / 256) | `pipelines.damage` | a small bonus, so off-type moves stay useful |
| Spread | x0.7 (`SPREAD` 180 / 256) when a move hits more than one target | `pipelines.damage` | |
| Type chart | strong x1.75 (448), weak x0.6 (154), none x0 (decisive, "no effect"), `multiply` | `structure.json` `chart.tiers` | double strong x3.06, strong and weak x1.05, double weak x0.36 |
| Stat stages | -4..+4: x0.40, 0.55, 0.70, 0.85, 1, 1.25, 1.50, 1.75, 2.00 | `stages` (one shared table) | linear both ways: +25 % a stage up, -15 % a stage down |
| Accuracy | -4..+4: x0.6 .. x1.4, 10 % a stage, of accuracy stage minus evasion stage (clamped) | `stages` (accuracy, evasion) | |
| Self-hit | power 30, physical, the damage formula and roll without crit or chart | `rules.self_hit`, `pipelines.self_hit` | |
| Dazed | 1-3 moves; each move, 1 in 4 hits itself (power 30) | `volatiles`, `effects/conditions.ceffect` | |
| Messages | the engine's required keys, the optional `super_effective`, `not_very_effective`, `drained`, `healed`, `hp_full`, and its own `dazed`, `daze_hit`, `daze_end`, `became_dazed`, `already_dazed`, `staggered` | `battle.json` `messages` | a battle declares the messages its logic says itself (C4): neutral keys, no borrowed ones |
| Effect odds | `chance * (2 * user Int + 60) / (user Int + target Int + 60)`, then the `odds` / `resist` points | `pipelines.effect_odds` | equal Intelligence keeps the odds asked for; a clever user at most doubles them, a clever target drives them toward 0 |
| EP regen | `1 + (EP max - EP) / 16` each `regen` phase; MP does not regenerate | `formulas.ep_regen`, `resources` | small, and faster when the pool is nearly empty |
| Growth | brisk `6*n*n + 24*n`, steady `8*n*n + 32*n` (EXP to reach level n) | `structure.json` `growth` | quadratic: later levels cost more, but not steeply |
| Experience | `max(1, yield * foe level / 10 * (foe level + 10) / (own level + 10) * (4 + rank) / 4 / participants)` | `formulas.exp_gain` | the level difference counts: a stronger foe gives more, a weaker one less; a rival x1.25 |
| Reward | `base * (level + 8) / 2` (level: the rival's last creature) | `formulas.reward` | |
| Escape | out of 256: `96 + 128 * speed / (speed + foe speed) + 48 * failed attempts` | `formulas.escape_odds` | a share of the combined speed: never hopeless, never certain at first |
| Scorch | 1/12 of max HP a turn (21 / 256); the scorched battler's physical damage x0.7 | `statuses`, `conditions.ceffect` | |
| Blight | 1/10 of max HP a turn (26 / 256) | `statuses` | |
| Shock | loses 1 move in 5; speed x0.7 | `statuses`, `conditions.ceffect` | |
| Doze | 1-3 moves | `statuses` | |
| Storm | 5 turns; Lightning x1.3, Fire x0.7 | `weathers`, `conditions.ceffect` | |
| Talents | Blaze Heart Fire x1.4 at 2/5 HP or less; Quick Feet speed x1.3 at half HP or less; Thick Hide physical damage taken x0.75; Insight odds x1.5; Stubborn odds against it x0.5 | `effects/passives.ceffect` | |
| Charms | Focus Lens odds x1.25; Mana Drop +20 MP and Vigor Bar +20 EP at a quarter or less | `effects/items.ceffect` | |
| Bag (G2) | 4 pockets: Supplies 20 slots of up to 99 (as added), Orbs 8 of 99 (by index), Charms 16 of 9 (by name), Key 16 of 1 | `structure.json` `pockets` | the D-26 decision 2 pockets; the GBA holds 256 slots, the Starter uses 60 |
| Supplies | Tonic +20 HP (out of battle and, from G3, in battle), Mana Tea +15 MP, Spark Snack +15 EP, Remedy cures the status; a full pool, a fainted member or no status: no effect, nothing used | `battle.json` `items`, `effects/items.ceffect` (`use_field`) | small, cheap restores; the charms stay held items |
| Prices and shops | Tonic 30, Mana Tea 40, Spark Snack 25, Remedy 50, Orb 20 (its recruit use is G3's), Mana Drop / Vigor Bar 120, Focus Lens 200; Gate Pass is a key item; Corner Shop (supplies, Orb), Charm Stall (charms) | `items[].price`, `shops` | |
| AI | Scholar Wen adds `save_resources` (prefers cheaper moves); the other rivals do not | `battle.json` `parties[].ai` | the clever rival spends its MP carefully, the novice does not |
| Field rules (F1) | the lead is the first member with HP (no `lead` rule); the Ward charm (Charms pocket, 300 coins, used up) starts the timed field effect `ward`: 120 steps, started over when used again, survives a save, "The Ward charm's glow fades." when it ends; while it runs nothing below the lead's level is met; a lead with Quick Feet meets creatures half as often again (encounter rate x3/2); the encounter pipelines are the engine's defaults | `structure.json` `field_effects`, `battle.json` `items`, `effects/field.ceffect`, `effects/passives.ceffect` | a ward that is neither all nor nothing (strong creatures still come), a talent that only matters when it leads |

The pipeline has no target level, so the level difference enters damage only through the user's `level + 5` and
both battlers' stats; experience compares the two levels directly. All the arithmetic stays inside the ruleset
compiler's interval analysis (int32 everywhere; `damage_base` reaches 143 221 with a staged Attack of 1400 against
Defence 1, and the pipeline clamps it to 65 535).

## Inventory, item use and the save image (G2, D-26 section 2)

**Pockets and item fields** are manifest data (`tools/battlec/inventory.py`,
emitted as `capsule::inventory::kInventory` beside the battle tables;
`battle_ids.h` names `POCKET_<NAME>` and `SHOP_<NAME>`):

```json
"pockets": [{"name": "supplies", "label": "Supplies", "capacity": 20, "quantity_max": 99, "sort": "added"},
            {"name": "key", "label": "Key", "capacity": 16, "quantity_max": 1}]
"items": [{"name": "Tonic", "pocket": "supplies", "price": 30, "use": "both", "target": "member"},
          {"name": "Gate Pass", "pocket": "key", "key": true}]
"shops": [{"name": "Corner Shop", "items": ["Tonic", "Mana Tea"]}]
```

- `pockets` (structure.json): each a slice of the bag's slots (`capacity`
  distinct items of up to `quantity_max`, default 99), ordered by `sort`
  (`added`, `index`: item id, `name`: display name). At most 8 pockets and
  256 slots on the GBA (1 KB of slots), 16 and 1024 elsewhere
  (`build_settings` PLATFORM_LIMITS `max_pockets` / `max_bag_slots`).
- Item fields (battle.json): `pocket` (none: the item cannot go into the bag),
  `price`, `use` (`none` | `field` | `battle` | `both`), `target` (`none` |
  `member` | `move_slot` | `battler`, battler only for use `battle`), `key`
  (never consumed or sold), `consumed` and `holdable` (both default to not
  key). A use needs its effect logic hook (`on use_field` / `on use_battle`)
  and a hook of a use the item does not have is refused. A party member
  holds only holdable items. `shops`: what the script statement `shop`
  offers, at the items' prices (each needs a price and a pocket).

- **A pocket's rules** (D-36 §3.1 G1; all off by default): `"stacks": "many"`
  lets one item fill several slots (adding fills its slots up to
  `quantity_max`, then takes free ones; default `"one"`); `"close_up": false`
  keeps an emptied slot where it is (item 0) until `compact()`, a new item
  taking the first free slot (default `true`: the pocket packs at once);
  `"store": true` makes a container any item may go into, which no item
  names as its pocket (a PC's item storage).

**The bag** (`capsule/inventory/bag.h`, `src/inventory/bag.cpp`): fixed
`kMaxBagSlots` storage laid out at run time by `kInventory`; `add()` /
`remove()` are all or nothing (no pocket, a full pocket, past quantity_max),
`count()`, `room_for()`, `sort()` / `sort_all()`, `valid()`. No heap. G1:
`add_to()`, `remove_from()` (from a start slot, e.g. a menu's cursor, then in
order), `count_in()`, `room_in()` address any pocket or store; `compact()`,
`move()` (a player's reorder), `item_pocket()`, `accepts()`. The save image's
Bag section (version 2) keeps every slot in place; version 1 images load by
adding their entries.

**An inventory without battle data:** a game whose bag its own code uses
names a `capsule.inventory/1` file in its `project.json` (`"inventory":
"data/inventory.json"`: `schema`, `pockets` as above, `items` in id order with
`name`, `pocket`, `price`, `holdable`, `consumed`, `key`; no use: there is no
effect logic). `capsule_game()` compiles it with `tools/inventory_compiler.py`
into `kInventory` and `inventory_ids.h` (`POCKET_<NAME>`), checked against the
platform's limits; it replaces the engine's empty default
(`src/inventory/inventory_empty.cpp`). A game names either `"battle"` or
`"inventory"`, not both.

**Storage boxes without battle data** (D-36 §3.1 G4a): a project with a
`"monster_layout"` may declare `"storage": {"boxes": B, "slots": S}` in its
`project.json`. `capsule_game()` passes it to `tools/layout_compiler.py`
(`--storage B S --ids`), which adds `capsule::storage::kStorage` (named
"Box 1" ...) to the layout's source and writes `storage_ids.h` (`NUM_BOXES`,
`BOX_SIZE`, `STORAGE_BYTES`, `STORAGE_USED_BYTES`) for the game's
`storage::Buffer`. A storage slot keeps a record's **box part** (the roles not
marked `"party"`; the whole record in a layout without party roles), so
`read()` gives the party part as 0 for the game to fill, and the Boxes section
saves the box parts. The GBA holds 36 KB of boxed records
(`kMaxStorageBytes`).

**The dex** (D-36 §3.1 G3, `capsule/dex/dex.h`): a project declares its dex
in its `project.json` (`"dex": {"entries": N}`, 1 to 65535): two bit sets,
seen and caught, over entries 1 to N (the game numbers its species).
`capsule_game()` writes their source (`capsule_dex_source()`: `dex::data()`
and the sets in EWRAM); without it `data()` is nullptr and every query answers
0. `seen()`, `caught()`, `set_seen()`, `set_caught()` (caught does not imply
seen), `count(caught, first, last)`, `clear()` (a new game). The save image's
Dex section holds the entry count and both sets: an image from a build with
more entries drops the ones past this build's (`Notes::dropped_dex`), one with
fewer leaves the rest clear. The Dex statement's port defaults
(`src/script/script_dex.cpp`) count and read the sets; a regional list, a
completion rule and the national mode are the game's own (it replaces them).
A project with a **bestiary** (D-45, `"bestiary"`: [Bestiary](DATA_FORMATS.md#bestiary-d-45)) numbers the dex's
entries with it: `"dex"` may then leave its count out, and a count that differs is an error. The bestiary adds
the entries' parameters, any number of dexes (regional orders) and the habitat; its save parameters are the
image's Bestiary section.

**Item use out of battle** (`capsule/inventory/use.h`): a `FieldUse` scope
opens a field context (`capsule/battle/field_context.h`: the party member's
record as battler 0 of a one-battler State the game lends, its held item and
passive left out) and runs the item's `use_field` handlers with the battle's
own effect host, so `restore`, `raise` (PP-Up style through the resource's
`raises` role), `cure`, `text` and `say` work as in battle; `fail` is "no
effect" and nothing is consumed. The new primitive `teach WHO MOVE` offers a
move as a level-up does: into a free slot at once, else a move offer the
game answers (`UseResult::LearnOffer`, then `answer_learn(slot)`; the item
is consumed only when learned; the default learn question is
`script::items::learn_open()`); it fails when the move is known. The scope's
end writes the member back (persisted resources and raises, status, moves).
`use_battle` compiles now; the battle's Item action runs it from G3 on.
Evolution items run `transform` (G4, below).

**Scripts**: `give_item("Tonic", 2) -> var(ok);`, `take_item(...)`,
`count_item(...) -> var(n);` (an item name of the manifest's `battle`, or an
operand holding its id), `open_bag -> var(item);`, `shop "Corner Shop" money
var(coins);` and `time_of_day -> var(t);` (statements, not keywords: older
scripts may use the words). They go through `capsule::script::items` in
`capsule/script/port.h`; the engine's defaults (`src/script/script_items.cpp`)
use the bag given to `items::attach()` and the text box's choice menu.

**The save image** (`capsule/save/save.h`, `src/save/save.cpp`; D-26
decision 1): one engine image whose sections are sized from the manifests:
the bag (4 bytes per manifest slot, 2 per pocket), the party (a count, then
party_size records), the storage boxes (0 bytes until G3) and the script
banks (flags, variables, name slots); later the nursery, the game's block, the
clock, the plots, the statistics, the dex and (D-45) the bestiary's save
parameters (capsule/save/save.h lists each section's bytes). A 32-byte versioned header with the
record layout's hash and a shape hash (an image of another shape is
refused), one FNV-1a checksum over the whole image, two copies when two fit
(a write goes to the older one). `save::write()`, `save::read()` (nothing in
RAM changes unless the checksum holds) and `save::load()` (read, then the
script VM sees the new flags). The medium is `capsule/hal/save.h`: the GBA
cartridge's 64 KB flash (`src/hal/gba/save_gba.cpp`, or 32 KB SRAM with
`CAPSULE_SAVE_SRAM`), a desktop file `<game>.sav` in the working folder or
`$CAPSULE_SAVE_DIR` (`src/hal/sdl2/save_file.cpp`, compiled per game), RAM
elsewhere. `tools/save_layout.py` works out the same sizes at build time:
`capsule_game()` writes `generated/<game>/save_layout.txt` and fails the
build when the image is over the platform's budget (`max_save_bytes`: the
GBA's 64 KB); its `image()` writes the same bytes as the engine (the studio's
test saves; `tests/data/inventory/save_image.bin` is checked against both).

**Time of day** (`capsule/core/clock.h`, D-26 decision 3): a context value
the game supplies by defining `clock::time_of_day()` (the default,
`src/core/clock_default.cpp`, answers 0), so carts without a clock work.

**Sandbox**: `capsule_sandbox_party` (`apps/sandbox_party`): the Starter's
party and bag (pools and status per member, the four pockets, item use with
member and move-slot choice and a learn question, the shops, the save image
on the platform's medium). L / R change page; the Save page writes (A), reads
(START) and resets (SELECT).

## Recruit devices: what their logic reads and the recruit results (D-51)

A recruit device is an item whose `on use_battle` logic says `recruit WHO BONUS;` (G3: the structure's `recruit`
section, the ruleset pipeline `recruit_odds`). D-51 gives that logic more to read and the recruit more results;
every addition is optional (a game that uses none of them changes nothing: the battle data, the save image and the
ruleset stay as they were) and generic.

**What the battle is about** (`capsule::battle::Setup::context`, a `BattleContext`): the game fills it when it sets a
battle up, and effect logic reads it as field values named by the structure's `battle_context` section
(`tools/battlec/context.py`):

```json
"battle_context": {"encounter_methods": ["walk", "wade"], "map_kinds": ["meadow", "deep"],
                   "battle_kinds": ["roaming", "party"], "times_of_day": ["light", "dark"]}
```

| Read | Value | Names |
|---|---|---|
| `field.encounter_method` | `Setup::context.encounter_method`: the world's encounter method that started the battle | `encounter_methods`: the world's, in its order (the world's compile checks they match when it names its own) |
| `field.map_kind` | `Setup::context.map_kind`: the map's kind - 1 (`map::MapHeader::kind`, D-36 §3.2 F2) | `map_kinds`: the world's, in its order (checked the same way when the world names map kinds) |
| `field.battle_kind` | `Setup::context.kind`: the game's kind of battle | `battle_kinds` (battle_ids.h `BATTLE_KIND_<NAME>`) |
| `field.time_of_day` | `clock::time_of_day()` now (the game's clock port, D-26 decision 3) | `times_of_day` (default: the transformation's `time_of_day` context value's values) |

A value the battle does not have reads `none` (`field.map_kind == none`; the default context, and every field
context out of battle). Each list is optional; a name of a list the structure does not give is an error.

**The dex and species data**: `holder.caught` is 1 when the battler's species is in the dex's caught set
(`battle::species_caught()`, a link-time port: the engine library's `src/battle/caught_dex.cpp` reads
`capsule/dex/dex.h` at the bestiary's first entry of the species, else at the species index + 1; a program with the
battle modules alone answers never). `holder.base(STAT)` is a base stat of its species (its form's).
`holder.transforms_with(ITEM)` is 1 when one of its species' `item_use` transformation rules would hold now with
that item (growth::find() over its record: its own, else a fresh one of its species and level): the "transforms
with an item" a device may ask about. Record roles were readable before (`holder.role(NAME)`); a role against the
user's is plain arithmetic (`holder.role(mark) != other.role(mark) and holder.role(mark) != 0`: the other value of a
role whose 0 means none).

<a id="research-events"></a>**Research events** (D-52): the battle tells the build's research what happens through
the link-time port `battle::research_event(event, species, move)` (the engine library's
`src/battle/research_dex.cpp` raises the bestiary's research counters, `capsule::bestiary::raise_event()`; a
program with the battle modules alone links `src/battle/research_none.cpp`, which does nothing; a game may define
its own). `ResearchEvent::Seen`: a battler of a side opposing a human party's enters the field (the start's
send-outs and every later one); `Defeated`: such a battler faints (owned or unowned); `Recruited`: every recruit
check passed (the recruited battler's species); `Transformed`: `transform_battler()` (the species it was);
`FormChanged`: `set_form()`; `MoveUsed`: a battler of either side uses a move (its species and the move). The
"opposing" sides are the sides without a `Controller::Human` party; a battle without one has no foes. The calls
draw nothing from the battle's stream and change nothing of the State, so golden runs stay as they are.

**Recruit results**:

- `recruit WHO BONUS rate N;` (op `RecruitRate`) passes `recruit_odds` an addend to the recruit rate: the pipeline's
  input `rate_bonus` (-255 to 255, 0 for a plain `recruit`); the ruleset decides how it applies (the Starter:
  `max(0, recruit_rate + rate_bonus)`). A ruleset that does not read it ignores it.
- `keep_item;` (op `KeepItem`; an item's `use_battle` only) keeps the Item action's item in the bag: after a
  recruit that broke free (the logic goes on only then), `chance 1/2 { keep_item; }` gives salvage odds.
- `on recruited` (item-owned hook) runs after every check passed, before the record is placed: holder = the
  recruited battler, whose role reads and writes reach its new record (`holder.role(bond) = 100;`), other = the
  user; its restores and cures carry over into the record even where the rules keep hit points and status. Its
  events count in the recruit's budget.

`recruit_odds_preview(s, user, target, bonus, rate_bonus)` previews the odds with the addend. Tests:
`tests/recruit_context_tests.cpp` on `tests/data/recruit_context`, `tests/test_battle_recruit.py` ContextTests,
`tests/test_effect_compiler.py` CaptureReadTests; the Starter's Dusk and Care Orbs are the sandbox's
(`apps/starter_battle`: its battles take place in the evening, each scenario names its battle kind).

## Growth: transformations, forms and training values (G4, D-26 section 4)

Every rule, number and name is manifest data (`tools/battlec/growth.py`,
emitted as `capsule::growth::kGrowth` with the generated
`rules::growth_when()` and `rules::train_gain()`; `battle_ids.h` names
`TRIGGER_<NAME>`, `CONTEXT_<NAME>` (and `CONTEXT_<NAME>_<VALUE>`) and
`FORM_<NAME>`):

```json
"transformation": {"context_values": [{"name": "time_of_day", "values": ["day", "night"]},
                                      {"name": "game_version", "values": ["standard", "attack"]}],
                   "cancel": ["level_up"], "blocked": "held_item == still_stone && trigger != item_use",
                   "form_role": "form"},
"training": {"gain": "ev_gain", "stat_cap": 255, "total_cap": 510, "yields": {"hp": "ev_hp", "atk": "ev_atk"}}
"species": [{"name": "Puddlekit", "transforms": [
               {"into": "Puddlecrown", "when": "friendship >= 220 && time_of_day == day", "on": ["level_up"]},
               {"into": "Puddlemonk", "when": "friendship >= 220 && time_of_day == night", "on": ["level_up"]}]},
            {"name": "Strataknight", "forms": [
               {"name": "Attack", "base": [50, 180, 20, 180, 20, 150], "when": "game_version == attack"},
               {"name": "base", "when": "game_version == standard"}]}]
```

- **Rules** (`species[].transforms`: `into`, `when`, `on`, `takes_item`,
  `also`): the first whose triggers include the trigger and whose `when`
  holds wins. `when` is the ruleset expression language over the record's
  single-element roles (stored or unstored, through `battle::record_value()`;
  32-bit ones as `NAME_hi` / `NAME_lo`), per-stat roles as `ROLE.STAT`, the
  permanent stats as `stat.NAME`, the species' fields as `species.NAME`,
  `trigger`, `item` (item_use: the item used; trade: the held item; else 0;
  items by their lower-case identifier or `item.NAME`) and the context values
  (their value names are words). Triggers: `level_up`, `item_use`, `trade`,
  `after_battle`, `script`; without `on` a rule fires on every trigger its
  expression can hold for (worked out by the interval analysis; a rule that
  can never hold is an error). `takes_item` uses the held item up (a
  trade-with-item rule); `also` names a species made beside it into a free
  party slot (a copy without held item, nickname or status).
- **Context values**: `time_of_day` is the game's clock port
  (`capsule/core/clock.h`); every other one is the game's port function
  `growth::context_value(index)` (default: its manifest `default`;
  `src/growth/growth_port_default.cpp`, replaced at link time). Values are
  clamped to their declared ranges.
- **Cancelling**: by data (`blocked`: while it holds nothing changes) and by
  the player for the triggers `cancel` names (never `item_use`: the item's
  logic transforms or fails).
- **Forms** (`species[].forms`: `name`, `types`, `base`, `passives`, `front`,
  `back`, `when`, `on`; an entry named `base` with only `when` / `on` is the
  rule back to the species' own form): form 0 is the species itself; each
  form is a full species view the battle reads through
  `growth::species_view()`. The record's form is the custom role
  `transformation.form_role` (stored for forms chosen by rules; it may be
  derived and unstored for forms only data gives). In battle the effect
  primitive `form WHO NAME` changes a battler's form (types, passive when the
  form gives others, stats re-derived): battle only, the record keeps its
  own; in a field context (an item's use_field) the record takes it.
- **Training values** (`training`): each battler exp_policy shares a defeated
  foe's experience with gains, stat by stat, `rules::train_gain(yield, value,
  total, level)` of the foe species' yield field (a stat whose yield is 0
  gains nothing), capped by the total and then the stat cap; written back
  with the record; the battle's stats follow at the next level-up, a
  record's at once. Items change them with `train WHO STAT AMOUNT` (the caps
  apply; negative lowers).

**Trigger points**: once a battle is over the game looks at each member
(`growth::levelled_members(state, party)` says whose battlers levelled up:
their trigger is `level_up`, the others' `after_battle`); an item's
`use_field` logic runs `transform holder;` (the item_use rules with this
item; none holds: the logic fails, nothing is used up); `trade` after a
transfer import with the held item as the context's item; the script
statement `transform(<member>) -> var(v);` (0 nothing, 1 changed, 2 stopped)
through `capsule/script/growth_port.h` (defaults: a Change over the State
given to `script::growth::attach()`, the choice menu as the question, the
items port's learn question).

**A Change** (`capsule/growth/growth.h`) is a scope over a field context in
a State the game lends: it finds the rule (`Stage::Asking`, a
`EventKind::Transform` event `kTransformStart`), `go()` applies it (species,
its base form, types, passive, stats and resource maxima re-derived: the
hit points and pools gain what their maxima gained; the stored derived roles
that read the species or form re-derived, the others kept) and offers the
new species' moves of its level as a level-up does (`Stage::Learning`,
`answer_learn()`), `stop()` stops a cancellable one; the scope's end writes
the member back. `growth::find()` only looks.

**Sandbox**: `capsule_sandbox_party`'s Growth page (a level up with its
transformation, the after-battle form by the time of day, Glow Charm's form
toggle, Drill Notes' training) and Bloom Charm on the Bag page.

## Combination: breeding, fusion and synthesis (D-28)

A combination method (`structure.json` `combine_methods`) takes records, items
or both and gives one record: its inputs are checked slot by slot, ordered result
rules pick a species, the `on combine` effect logic builds the record and the
engine delivers it. The engine has no idea of breeding or fusion; every rule
and name is manifest data. `tools/battlec/combine.py` documents every key.

```json
{"name": "blend", "inputs": {"count": 2, "slots": [{"role": "first", "requires": "level >= 5 && !flag.blend_off"},
                                                   {"role": "second"}]},
 "odds": {"value": "if(first.passive == second.passive, 100, 50)"},
 "results": [{"recipe": ["any", {"when": "knows.tap && has_type.water"}], "result": "Sproutle",
              "chance": {"value": "first.level", "out_of": 64}},
             {"expression": "first.base", "when": "first.stat.speed > second.stat.speed"}]}
```

### Ingredients

A slot takes one record, or a quantity of one item from the bag:

```json
{"name": "brew", "inputs": {"count": 2, "slots": [
    {"role": "base", "afterwards": "changed"},
    {"role": "salve", "item": ["Salve", "Ether"], "quantity": "if(base.level > 10, 3, 1)"}]},
 "held_items": "bag",
 "results": [{"recipe": ["Sproutle", {"item": "Ether"}], "result": "Emberling"}]}
```

`item` names one item, a list of them or `"any"`; `quantity` (default 1) is a
number or an expression, never below 1. `count` starts at 1, so a method may
take a single record, or items alone. Slots that take the same item share what
the bag holds of it. When the bag holds too few the status is `NotEnough` and
the message `not_enough`.

A slot's `afterwards` replaces the method's for its own input:

| `afterwards` | What happens to the input |
| --- | --- |
| `kept` | It stays as it was |
| `consumed` | It leaves the party, the boxes or the bag |
| `changed` | A record stays, with the role writes the logic made to `input.ROLE` |

`held_items` says where the items go that consumed records hold: `lost` (the
default, they leave with their record), `bag`, or `result` (the result holds
the first one when it holds nothing, the others go into the bag). It needs the
layout's `held_item` role.

A combination happens as a whole or not at all: without room for the result or
for a held item nothing leaves, nothing changes and the message is `no_room`.

Expressions read which item was given as `ROLE.item` (`base.level > 10 &&
salve.item == item.Ether`; 0: the slot was left empty), the effect logic as
`field.combine_item(ROLE)`. `count`, `level_sum`, `same_species` and the others
over all inputs count records only. The fee and the quantities are worked out
from the inputs as they are given, before the logic changes them.

In scripts the inputs of `combine run` and `combine query` stay in slot order;
an item slot's is an item's name in quotes or its id:
`combine run brew (0, "Ether") -> var(v);`. `combine open` asks for an item
with the item menu, unless a required slot takes one item only.

A nursery holds records only, so its method has no item slots.

### Conditions

Every place that asks something reads the same things. Expressions over the
whole method (`odds`, `fee`, `level`, a rule's `when`, `chance` and
`expression`, a pick's `where`) write the slot's role first; conditions over
one record (a slot's `requires`, a recipe's `{"when": ...}`) leave it out.

| What | Over the method | Over one record |
| --- | --- | --- |
| Species, base stage, first type | `first.species`, `first.base`, `first.type` | `species`, `base`, `type` |
| Any of its types | `first.has_type.water` | `has_type.water` |
| A species field | `first.kin` | `species.kin` |
| A record role (level, gender, a game's own) | `first.level` | `level` |
| A per-stat role | `first.stat_genes.speed` | `stat_genes.speed` |
| An element of a list role | `first.marks.2` | `marks.2` |
| A permanent stat | `first.stat.speed` | `stat.speed` |
| A known move | `first.knows.tap` | `knows.tap` |
| The passive | `first.passive == passive.calm` | `passive == passive.calm` |
| The item given to an item slot | `first.item == item.Ether` | not there |
| Context values (time of day, the game's own) | `time_of_day == night` | the same |
| Script flags and variables | `flag.NAME`, `var.NAME` | the same |

A pick's `where` also reads the candidate (`cand.has_type.water`), the level
and the fee the result (`result.has_type.water`). `flag` and `var` cannot name
a slot. A flag or variable the scripts do not declare is an error of the
script compiler. Only the functions a game's data uses are generated.

### Recipes

A recipe matches when each input can be given its own matcher, in any order:
a species name, `{"FIELD": VALUE}`, `{"type": TYPE}` (the first type),
`{"item": ITEM}` (an item slot's input), `"any"` or `{"when": CONDITION}`.

### Chance

`"chance": {"value": EXPR, "out_of": N}` (100 by default) on a result rule: a
rule that matches comes true that many times, else the rules after it are
tried; 0 or less never, `out_of` or more always. The roll is made when the
records are combined, never by a preview: `combine::preview()` goes on past
the rule and sets `Preview::chance`, so a menu can say that the result may
differ. When only a chance could give a result the preview is Ok without a
species. Chances belong to result rules alone: odds, fees and requirements
stay the same however often they are previewed.

### Several results

By default the first result rule that matches gives the result. With
`result_chooser` a method offers every rule that matches, and one is picked:

```json
{"name": "litter", "result_chooser": "player",
 "tables": {"kin": {"key": "family", "cells": [["slime", "beast", "bird"]]}},
 "results": [{"recipe": ["Pixlet", "any"], "result": "Owlseer"},
             {"table": "kin", "pick": {"where": "cand.base_level <= level_sum", "order": "base_level",
                                       "choose": "every"}},
             {"expression": "a.species", "weight": "if(a.level >= 10, 1, 0)"}]}
```

| `result_chooser` | Who picks |
| --- | --- |
| `first` | Nobody: the first rule that matches (the default) |
| `player` | The player, in a menu |
| `random` | A draw, each result as often as its weight |
| `best` | The highest weight; the first of equal ones |

A pick that chooses `every` gives all members its `where` holds for, in its
`order`. A species is offered once, by the first rule that gives it, and at
most 16 results are (`combine::kMaxOptions`; the ones after them are left out).

`weight` (default 1) is a number or an expression that also reads the result
(`result.FIELD`, `result.level`). 0 or less leaves the result out, whoever
picks. A random pick is weighed before its draw, so its `result.*` reads 0.

`combine::preview()` lists the results (`Option`: species, level, fee, weight,
rule) without a draw: one whose rule has a chance is marked (`chance`), a random
pick shows its group. With several results left to choose from, the preview has no
species of its own and its fee is the highest one. A method that gives its first
match lists what it may give too.

A `Combination` makes its draws first. One of the player's then waits at
`Stage::Offered` (`result_count()`, `result_at()`, `choose_result()`), and only
the chosen result is built and given to the `on combine` logic. The nursery and a
game without menus use `choose_result_random()`, the weighted draw.

`combine open` shows the menu of the results before its question when nothing is
left to draw, so the player sees them before anything happens. When a chance or a
random pick is open it asks first, as the draws are made after yes; backing out of
the menu then only opens it again. In scripts:

| Statement | `v` |
| --- | --- |
| `combine options NAME (0, 1) -> var(v);` | How many results there are |
| `combine option NAME (0, 1) at 2 -> var(v);` | The second one's species + 1 (0: there is none; 65535: a random pick) |
| `combine fee NAME (0, 1) at 2 -> var(v);` | Its fee |
| `combine run NAME (0, 1) at 2 -> var(v);` | Combines for it without a menu (2: it is not there, or its chance failed) |

### Inherited lists

The `moves` section lets a result inherit moves. `lists` does the same for any
other list a creature stores, up to four per method:

```json
{"name": "blend", "inputs": {"count": 2, "slots": [{"role": "a"}, {"role": "b"}]},
 "lists": [{"role": "skill", "amounts": "skill_points", "limit": 2, "chooser": "player",
            "amount": "(entry.sum + result.level) / 2", "names": ["Blaze", "Frost", "Gale"]},
           {"role": "stat_genes", "from": "b", "limit": 3, "chooser": "random"}]}
```

| Key | Meaning |
| --- | --- |
| `role` | A stored custom or per-stat role of 2 to 16 elements, each of at most 16 bits |
| `entries` | `values`: the elements are values, 0 is an empty one (a custom role's default). `places`: each element is an amount of its own place (always so for a per-stat role) |
| `amounts` | Only for `values`: another custom role as long as this one, with an amount beside each value |
| `from` | The slot role of the only input it reads (default: every record of the combination, in order) |
| `limit` | How many entries carry over (default: as many as the role has) |
| `chooser` | `ordered` (the first ones, the default), `random` or `player` |
| `fill` | `true` (default): the result's own entries stay where nothing chosen takes their place. `false`: they are emptied |
| `amount` | How much of an entry carries over (default `entry.best`), at most what the role holds |
| `names` | What menus call the entries: `numbers`, `moves`, `passives`, `items`, `species`, `types`, or a list of texts (by default a per-stat role's stats, else numbers) |

`amount` reads what the method's other expressions read, the result
(`result.FIELD`, `result.level`) and the entry:

| Name | What it is |
| --- | --- |
| `entry.value` | The value, or the place counted from 0 |
| `entry.best` | The highest amount one of the inputs has of it (1 for a value without amounts) |
| `entry.sum` | The inputs' amounts added up |
| `entry.count` | How many inputs have it |
| `entry.own` | The result's own amount before it inherits |

An amount below 0 leaves a place out, one of 0 or less leaves a value out, so a
formula also decides what can be inherited: `if(entry.count > 1, entry.best, 0)`
offers only what both inputs have. A value is offered once, and at most 16 are.
A role may be in one list of a method only.

The lists are filled after the `on combine` logic and after the moves, in their
order, so they have the last word over what the logic wrote. A `Combination`
with a chooser of the player's stays at `Stage::Choosing`: `list()` is the list
that is open (`nullptr`: the moves), `candidate()`, `candidate_amount()` and
`choice_limit()` describe it, and `done_choosing()` or the last choice opens the
next one. A list with no more entries than its limit is not asked about.
`choose_random()` draws everything that is left, which is what the nursery and a
game without menus do. `combine open` and `combine run` show a menu per list,
with the amount after the name.

### Inputs from the boxes

A method with `"from_boxes": true` also takes records out of the storage boxes.
`combine open` lists them after the party's members, with the name of their
box. A script names a slot as `box N` (0: the first slot of the first box, then
box after box):

```
combine status fusion (0, box 3) -> var(v);
combine run fusion (box var(slot), box 1) -> var(v);
```

A consumed one leaves its box. The result goes where it always does: into the
place of the first consumed party member, else into the party, else into the
boxes; when both are full it takes the slot of a consumed boxed input. Without
`from_boxes` the statements refuse `box`, and `combine open` lists the party
only. A nursery's method does not take the key: a nursery holds its own records.

### Nurseries

A nursery holds records, checks its method while the player walks and keeps the
result until it is taken. A structure with one writes `"nursery"`; a game with
several writes `"nurseries"` instead, a list whose entries have a `name`:

```json
"nurseries": [
    {"name": "meadow", "slots": 2, "method": "nest", "check": "nest_check", "gain": true, "fee": true},
    {"name": "farm", "slots": 3, "method": "nest", "check": "farm_check", "odds_scale": 50,
     "gain": {"value": "held.base_level * count"},
     "fee": {"value": "100 * levels_gained + if(flag.member_card, 0, 50)"}}
]
```

| Key | What it says |
| --- | --- |
| `name` | Lower-case letters, digits and `_`, up to 24. The save finds the nursery by it |
| `slots` | The records it holds: at least what its method takes (at most 4 on the GBA, 8 elsewhere) |
| `method` | A combination method of kind `nursery`. Several nurseries may run the same one |
| `check` | The step effect that checks it. Several nurseries may share one: each draws on its own |
| `odds_scale` | A check succeeds with the method's odds out of this (default 100). A method without `odds` gives 1 |
| `gain` | The experience a held record gets per step: `false`, `true` (the ruleset's `nursery_gain` pipeline) or its own `value` |
| `fee` | What taking a record back costs: `false`, `true` (the `nursery_fee` pipeline) or its own `value` |

An own `value` is an expression over the held record (`held.level`,
`held.race`, ...), `level` (now, for a fee; when it was left, for the
experience), `levels_gained` (0 for the experience), `count` (the records held
there), `slot`, and `flag.`, `var.` and the context values. The one `nursery`
takes the same keys but `name`. A platform holds at most 4 nurseries on the GBA
and 8 elsewhere.

In C++ every function of `capsule/combine/nursery.h` takes the nursery last
(`NURSERY_FARM` in `battle_ids.h`; left out: the first one). In scripts a
statement names it with `in`; without it the first one is meant:

```
nursery deposit var(member) in farm -> var(ok);
nursery withdraw 0 in farm pay var(money) -> var(ok);
nursery take in farm -> var(ok);
```

A save keeps what each nursery holds under the nursery's name. A game that goes
from one nursery to several loads its older saves: the one nursery's records are
the first one's. After a nursery was renamed, removed or made smaller, its
records move to free slots, the first nursery's first; a save whose records do
not all fit is refused, and nothing is lost silently.

## Contacts and calls

A structure's `calls` section keeps creatures outside the party and the boxes
and gives the player ways to reach them. The engine knows no phones, letters or
whistles: a contact list, a call method and every number, condition and word in
them are the game's. The section names the lists, the methods and the scripts
its events start:

```json
"calls": {
    "lists": [
        {"name": "book", "label": "Book", "capacity": 20, "accepts": "callee.bond >= 50 && alike < 2"}
    ],
    "methods": [
        {"name": "ask", "label": "Ask", "list": "book",
         "requires": "callee.bond >= 20 && !flag.line_cut",
         "odds": {"value": "callee.bond + caller.level", "out_of": 255},
         "fee": {"value": "callee.level * 10"},
         "arrives": {"after": "200 - callee.level", "odds": {"value": 90}},
         "rest": 500,
         "changes": {"answered": [{"role": "bond", "value": "callee.bond + 2"}],
                     "unanswered": [{"role": "bond", "value": "callee.bond - 5"}]}},
        {"name": "knock", "label": "Knock", "list": "book", "direction": "incoming",
         "check": "call_check", "odds": {"value": "callee.bond", "out_of": 1000}}
    ],
    "scripts": {"ring": "call_rings", "arrive": "call_arrives", "lose": "call_lost"}
}
```

A contact is a whole creature record: what it is called for later is what it was
when it joined, with the changes its calls made.

| A list's key | What it says |
| --- | --- |
| `name` | Lower-case letters, digits and `_`, up to 24. Scripts and the save find the list by it |
| `label` | What menus show, up to 16 letters (default: the name) |
| `capacity` | The contacts it holds, up to 254. All lists together hold at most 128 on the GBA and 512 elsewhere |
| `accepts` | A condition on the creature that would join (`callee`). An egg never joins |

| A method's key | What it says |
| --- | --- |
| `name`, `label` | As a list's |
| `list` | The contact list it reaches |
| `direction` | `outgoing` (default): a script places the call. `incoming`: a contact calls |
| `check` | Incoming only: the step effect whose runs may make a contact call |
| `requires` | A condition: without it the contact can neither be called nor call |
| `odds` | `{"value", "out_of"}`: the chance that a call is answered, or that one comes (default: always; `out_of` 100) |
| `fee` | Outgoing only, `{"value"}`: what an answered call costs. An unanswered one is free |
| `arrives` | An answered contact sets out, is due `after` that many steps, and by its `odds` arrives or is lost |
| `rest` | The steps after a call, answered or not, until the contact takes part in another |
| `changes` | What a call writes into the contact's record: lists of `{"role", "value"}` for `answered`, `unanswered`, `arrived` and `lost`. The roles are the structure's own stored ones, of one value each |

Every value is a plain number or an expression of the ruleset language. It reads
`callee.` (the contact) and `caller.` (the party's first member that is not an
egg): the level, the species and its fields, the type, the stats, the moves and
the record's roles, as a combination's conditions read an ingredient's. Besides
those it reads `calls` (the answered calls with this contact), `contacts` (how
many the list holds), `alike` (how many of them are of the same species),
`coming` (how many are on their way), the context values, and `flag.` and
`var.`. Expressions draw nothing, so what a menu shows of a call stays true:
only `odds` are chances. An answered call counts before its changes are made,
and a later change reads the ones before it.

**Outgoing calls.** A script places the call. When the contact is free, the
condition holds and the money covers the fee, the odds are drawn. An answered
call takes the fee, counts, makes its changes and sends the contact on its way
when the method has `arrives`.

**Incoming calls.** Each run of the `check` step effect picks one of the contacts
that could call and draws the method's odds. A hit rings until a script answers
or ignores it. One call rings at a time, and a call that rings is not saved.

**Arrivals.** The way there and the rest count the player's steps. A contact that
arrived waits in its list until a script takes it into the party, its health and
other resources full. One that is lost stays a contact and can be called again.

**Events.** `ring`, `arrive` and `lose` start the game's scripts, one after the
other. They read which call it was from the variables `call_method` (0 for the
first method) and `call_contact` (the contact's place in its list, from 0),
which the engine declares.

In scripts, with `<c>` a contact's place from 0:

| Statement | Its value |
| --- | --- |
| `contact pick LIST -> var(v);` | A menu of the list: the contact picked + 1, or 0 |
| `contact count LIST -> var(v);` | The contacts it holds |
| `contact add LIST <member> -> var(v);` | A party member becomes a contact: 1, or 0 when it cannot (an egg, a refused one, no room, the last one that can battle) |
| `contact meet LIST <species> <level> -> var(v);` | A new creature becomes a contact: 1, or 0 |
| `contact drop LIST <c> -> var(v);` | It leaves for good: 1, or 0. The ones after it move up |
| `contact species LIST <c> -> var(v);`, `contact calls LIST <c> -> var(v);` | Its species index, its answered calls |
| `contact role LIST <c> ROLE -> var(v);` | A role of its record |
| `contact waiting LIST -> var(v);` | The first one that arrived + 1, or 0 |
| `contact take LIST -> var(v);` | That one joins the party: 1, or 0 |
| `contact status METHOD <c> -> var(v);` | 0 it can be called, 1 no such contact, 2 on its way, 3 arrived, 4 it rests, 5 the condition does not hold |
| `contact odds METHOD <c> -> var(v);`, `contact fee METHOD <c> -> var(v);` | What a call would have and cost |
| `contact call METHOD <c> [pay var(money)] -> var(v);` | Places the call: 0 not made, 1 answered, 2 not answered, 3 too little money. Without `pay` it is free |
| `contact ringing METHOD -> var(v);` | The contact that calls + 1, or 0 |
| `contact answer METHOD -> var(v);`, `contact ignore METHOD -> var(v);` | Ends the call that rings: 1 answered, 2 ignored, 0 none of this method |

In C++ the same is `capsule/call/call.h`, with `CALL_LIST_BOOK` and
`CALL_METHOD_ASK` in `battle_ids.h`. A game with its own menus replaces the
functions of `capsule/script/contact_port.h`.

The save image keeps the lists in a section of their own, by name, with each
contact's record, calls, rest and way. After a list was renamed, removed or made
smaller, its contacts move to free places, the first list's first; a save with
more contacts than the build holds is refused. A contact on its way by a method
that is gone is free again. A structure without `calls` generates, links and
saves nothing of it.
