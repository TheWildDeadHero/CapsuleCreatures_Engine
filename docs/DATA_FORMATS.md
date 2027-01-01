# Data and manifest formats

The manifests a game's data is written in: sprite frames, worlds, maps, tilesets, encounters, field rules, map events, objects, locations and the bestiary.

## Versions and projects from older releases

Every manifest names its format and version in `"schema"`
(`"capsule.map/2"`). When a release changes a format, it raises that
version and ships an upgrade step from the previous release's version
(`tools/migrations/steps/`, one module per kind). A project made with any
older release is upgraded file by file from each file's own version, so a
project needs no record of the release that made it:

```sh
./migrate path/to/game --check   # lists what would change (exit 3 when an upgrade is pending)
./migrate path/to/game           # copies the changed files to upgrade-backups/<UTC time>/, then upgrades
```

(`engine/tools/migrate_project.py` under the umbrella's launcher; the
Studio offers the same upgrade when it opens an outdated project.) Every
changed and added file is written all or nothing; a file that cannot be
upgraded stops the whole upgrade. Steps are written when a release is made:
the release workflow refuses to publish a raised version without its step,
and lists every format change in the release notes. The first public
release, 2026.10.31.1347, is the oldest a project can be upgraded from.

The C++ a game adds (`"sources"` in `project.json`) is not upgraded; the
release notes list the engine headers that changed since the previous
release.

## Sprite frames from images

Besides shape lists, a sprite frame can be a PNG file (path relative to the
manifest, exactly the sprite's size). `"palette": "auto"` picks up to 15
colors from the sprite's images (exact when they use 15 or fewer, a
median-cut reduction otherwise); with an explicit palette, pixels map to the
nearest entry. Alpha below 128 is transparent. An animation either shows
every frame for `"period"` display frames or gives one value per frame in
`"durations"`:

```json
{"key": "sprite:BALL", "kind": "sprite", "width": 32, "height": 32, "palette": "auto",
 "frames": [{"image": "frames/ball/ball_0.png"}, {"image": "frames/ball/ball_1.png"}],
 "animations": [{"frames": [0, 1, 0], "durations": [6, 12, 6]}]}
```

The compiler writes a dependency file, so editing an image rebuilds the
assets. PNGs are read with the engine's own reader (no imaging library); it
takes 8-bit and palette images, not 16-bit or interlaced ones. The scene
editor in capsule-studio writes frames in this form.

## Overworld maps

`capsule::map` (`include/capsule/map/map.h`) holds compiled maps and draws
them; `capsule::field` (`include/capsule/field/field.h`) moves a walker on
them. Both follow the design spec (C-03a/b/c, A-9, E-7):

- **Layers and cells (C-01b).** A map has up to four tile layers, each on
  its own background (BG0-BG3, chosen per map) with its own draw priority,
  plus one attribute layer. A metatile is 16x16 pixels of graphics only (one
  layer of 2x2 tiles) and can be painted on any tile layer, the way RPG
  Maker XP layers work; a chunk is 8x8 metatiles. A map is a sparse set of
  chunks; per cell it stores one metatile id per tile layer and a 32-bit
  attribute cell: behavior, environment tag, collision, elevation, the
  encounter flag and the encounter slot. Outside the chunks, and on
  unpainted cells, a border pattern (one per tile layer) shows; it is
  always impassable and anchored to world coordinates.
- **Draw order.** Lower priority numbers are in front; on a tie the lower
  BG is. Sprites take a priority per elevation (the world's `elevations`)
  and cover tile layers of the same or a higher priority number, so
  a canopy layer at a lower number covers the walker. Only tile layers
  exist so far; parallax and other layer contents come later.
- **Terrain classes are data.** The world manifest names them and says what
  each does: solid, passable only by some vehicle classes (water: swim),
  slide (ice), ledge (jump in one direction), push (forced step).
- **Rendering.** The map owns the backgrounds its layers name, character
  blocks 0-1 (1,024 tiles) and palette banks 0-12; block 2 and banks 13-15
  stay free for text and HUDs. While a map is shown, `gfx::background` runs
  the **map plan**: the map's BGs are reserved, and BG0, when the map leaves
  it free, moves to character block 2 and screen block 31, so text and the
  engine's text box (and `script_port_hal.cpp`) show over the map. Text
  styles whose bank the map uses (maps with 13 palettes) print in style 0's
  bank. The text box borrowing a map layer (C-01c) comes later. Each layer's
  32x32 screen is a ring around the camera; moving redraws
  only the metatile rows and columns that came into view. Tile animations
  swap runs of tiles in VRAM on their period, staggered by the compiler.
- **Movement.** Cell by cell at the speeds of the walker's vehicle class
  (on foot by default walking 1 and running 2 pixels per frame); a new
  direction turns first. Collision, elevation and terrain decide each step;
  ledges jump two cells with an arc.
- **Field rules are data (D-22 decision 5).** The world's `elevations` give
  each of the 16 levels the levels it meets (`"all"`, `"same"` or a list;
  two levels meet when either names the other), what arriving does
  (`"take"` the level, or `"keep"` the mover's, as on bridges) and a sprite
  priority. Without them the default rule applies: 0 meets every level
  (stairs), 15 meets every level and keeps the mover's (bridges), 1-14 meet
  themselves. The world's `vehicle_classes` are movement modes: walking and
  running speeds, whether the class may run, the sprite animation its set
  starts at and the behaviors it may enter. `field::set_vehicle()` and the
  script statement `vehicle NAME;` change the walker's class; a map with
  `"can_run": false` forbids running. The compiler's
  `compile_elevations()`, `default_elevations()` and
  `compile_vehicle_classes()` work in-process for editors.

One deliberate difference from the spec: the chunk directory entry is 20
bytes with natural alignment (it also points at the chunk's tile layers)
instead of a packed record, so the GBA reads it with aligned loads.

Not in this milestone: map connections,
per-chunk palette and tile streaming (C-02c; maps use fixed palettes for
now), ZX0 compression. Encounters: see Encounters below.

### World, tileset and map manifests

A game lists its world in `reference/project.json` (`"maps":
"data/world.json"`, plus `"debug_names": true` for sandboxes);
`tools/map_compiler.py` compiles it at build time with a dependency file, so
editing a tileset, map or sheet image rebuilds the tables.

```json
{"schema": "capsule.world/1",
 "vehicle_classes": ["foot", {"name": "swim", "speeds": {"walk": 2, "run": 2}, "can_run": false,
                              "first_animation": 12, "passable": ["water"]}],
 "behaviors": [{"name": "normal"}, {"name": "water", "passable": ["swim"]},
               {"name": "ice", "slide": true}, {"name": "ledge_down", "ledge": "down"}],
 "elevations": [{"name": "any", "meets": "all"}, {"name": "low"}, ...,
                {"name": "bridge", "meets": "all", "on_arrive": "keep", "priority": 2}],
 "tilesets": {"outdoor": "tilesets/outdoor.json"}, "maps": {"meadow": "maps/meadow.json"},
 "start": {"map": "meadow", "x": 16, "y": 11, "facing": "down"}}
```

The world may also organise its maps in `"map_groups"`, a tree of groups
(`{"name", "maps", "groups"}`, each map in at most one group) that editors
show as folders. The compiler checks it; the runtime does not use it yet.
The worlds tree below replaces it for games that want rules per level
(the studio converts one into the other).

### Worlds, regions and subregions

`"worlds"` (optional, `tools/world_tree.py`) puts every map of the world
in exactly one **subregion**, every subregion in one **region**, every
region in one **world**, and lets each level give its maps **rules** in
four groups. A map's own value wins, then its subregion's, its region's,
its world's:

```json
"worlds": [
  {"name": "mainland",
   "rules": {"field": {"tags": ["quiet"]}, "battle": {"rule_modules": ["standard"]}},
   "regions": [
     {"name": "north",
      "rules": {"field": {"can_run": false, "flight_menu": "region"}},
      "subregions": [
        {"name": "village", "rules": {"presentation": {"kind": "town", "location": "village"}},
         "maps": ["village", "village_shop"]},
        {"name": "fields", "rules": {"field": {"tags": ["wet"]}, "encounters": {"encounters": "encounters/fields.json"}},
         "maps": ["meadow", "lake"]}]},
     {"name": "south",
      "rules": {"field": {"darkness": 2, "tags": {"replace": ["dark"]}},
                "presentation": {"kind": "cave", "fade_rules": [{"to": "town", "out": "white"}]}},
      "subregions": [{"name": "cavern", "maps": ["cavern"]}]}]}]
```

| Group | Rule | Map key it fills | Combines |
| --- | --- | --- | --- |
| field | `can_run` | `can_run` | nearest wins |
| field | `darkness` | `darkness` | nearest wins |
| field | `tags` | `tags` | joined, world first; `{"replace": [...]}` drops what the levels above gave (a map's own `tags` may use it too) |
| field | `escape_point` | `escape_point` | nearest wins |
| field | `flight_menu` | `flight_menu` (advanced) | nearest wins: `all` (default), `world`, `region`, `subregion`: which recorded flight points the flight menu lists when opened on the maps |
| encounters | `encounters` | `encounters` | nearest wins (the file is relative to the world file) |
| battle | `rule_modules` | `rule_modules` | ordered world -> map, each module once; `{"replace": [...]}` starts over |
| presentation | `location` | `location` | nearest wins |
| presentation | `kind` | `kind` | nearest wins (warp fades and battles' `field.map_kind`) |
| presentation | `transition` | `transition` (advanced) | nearest wins: the transition of the maps' warps that name none |
| presentation | `fade_rules` | `fade_rules` (advanced) | the map's own, then the subregion's, the region's, the world level's, then the world manifest's; each for warps leaving the map (the level's maps) |

A map's `rule_modules`, `flight_menu`, `transition` and `fade_rules` need
the tree (a world without one refuses them). The last three are
**advanced configuration**: most games set them on levels, and the studio
shows a map's own only in its collapsed "Advanced configuration" section.
Fade rules always belong to the map being left.

**Shown names.** A level may have a `"label"`: the name a player sees
(`{"name": "north", "label": "North Shore", ...}`). Names stay internal and
unique; labels, like the locations' banner names, may not repeat within a
kind unless the world's **advanced configuration** allows it:

```json
"advanced": {"duplicate_display_names": true}
```

(`tools/display_names.py`). Without it a repeated label or location name is
a build error naming both.

Resolution happens at build time: every compiler reads the maps as
resolved, so an inherited value is the same bytes as a map's own (a world
whose maps hold the values themselves builds the same tables). Without
`"worlds"` the world builds exactly as before. With it the generated world
also holds `capsule::world_tree::data()` (`include/capsule/map/world_tree.h`):
the per-map subregion index, the subregion -> region -> world tables, the
scoped fade rules, the per-map rule module masks and, only when maps give
their own, the per-map flight menu scopes and fade rules; `world_ids.h` gains
`WORLD_<NAME>`, `REGION_<NAME>`, `SUBREGION_<NAME>`, `RULE_MODULE_<NAME>`
and their counts. At run time `world_tree::subregion_of()`, `region_of()`,
`world_of()`, `current_subregion()` / `current_region()` / `current_world()`
(the shown map's) and `module_on()` answer; scripts read the shown map's
levels with the `world_index`, `region_index` and `subregion_index` queries
and name levels as `world(Name)`, `region(Name)`, `subregion(Name)`.
Names are letters, digits and underscores, unique per kind of level.

Checks (build errors): a map in no subregion or in two, unknown maps,
groups, rule keys and level keys, values outside the world's lists
(tags, kinds, locations, transitions) or ranges, repeated names, repeated
labels (unless allowed), more than 255 levels of a kind or more rule
modules than the cap, a map's tree-only keys without a tree.
`tools/world_tree.py world.json --explain` prints every map's place, its
levels' labels and each resolved value with where it comes from.

**The rule module cap** is 32, set once by `kRuleModuleBits` in
`include/capsule/map/world_tree.h`: it picks the mask type
(`RuleModuleMask`), `tools/world_tree.py` reads it for its check, and the
generated tables `static_assert` against it. To raise it, change that one
value to 64 (or lower it to 8 or 16) and rebuild.

Tilesets (`capsule.tileset/2`) have sheets of 8x8 tiles (drawn from shapes,
or PNG images with their palette picked automatically and an optional
transparent color), metatiles (`{"name", "tiles": [4 tile references]}`,
references are `"sheet:index"` with `h` / `v` flips) and animations. Maps
(`capsule.map/2`) list the tilesets they draw from (`"tilesets"`), their
tile layers (`{"bg", "priority", "purpose"}`), a dictionary of the
`"tileset/metatile"` names they use, a dictionary of the world behaviors
their cells use, the border (`"size"` and one pattern per layer) and the
chunks: `"cells"` are 8x8 attribute cells (`null` = unpainted, or `behavior
| env << 8 | collision << 16 | elevation << 18 | encounter << 22 | slot <<
23`) and `"layers"` holds 8x8 dictionary indices (or `null`) per tile layer.
A map may be blank (no metatiles, chunks or border; blank cells show the
backdrop and are impassable). The compiler deduplicates tiles with flips and
checks the limits (1,024 tiles, 13 palettes, 4,095 metatiles, 32 tile
animations and 256 behaviors per map). The map and tileset editors in
capsule-studio read and write these files.

Imported graphics (I2) whose tilemap entries already name VRAM tiles and
palette banks use **fixed-placement tilesets**: `"place": {"sheet", "tile",
"tiles", "palette", "palettes"}` loads the sheet's tiles at VRAM tile
`tile` and the tileset's `"palettes"` (16 colors each) at bank `palette`;
its sheets are indexed PNGs read as they are (`"indexed": true`), its
metatiles are raw entries (`{"name", "entries": [4 x tile | flips |
bank << 12]}`) and its animations name `"at"` (a tile of its place). A map
drawing from fixed tilesets loads all of its `"tilesets"` at their places
(no renumbering, places may not overlap); `"metatiles": "all"` is every
metatile of the map's tilesets in order. Any animation may give a
`"phase"` (frames into its period at map entry); a behavior may give
`"walls"`, the sides of its cell a step may not leave or enter through.
Maps sharing tilesets or cells share their compiled arrays.

### Encounters

`capsule::encounter` (`include/capsule/encounter/encounter.h`, ROM layout in
`data.h`; design C-03c/d/e, D-12) rolls encounters from tables the map
compiler builds (`tools/encounter_compiler.py`, run as part of it):

- **Slots.** An encounter cell (the encounter flag) also has a **slot**
  (0-15, bits 23-26 of the attribute cell); a map has one table per slot
  and **method**.
- **Methods are data.** The world names them (`"encounter_methods"`): step
  methods roll when the walker arrives on an encounter cell while in one of
  their vehicle classes (walking, swimming); script methods (one per tool or
  interaction, ...) roll when game code calls `encounter::roll_at()`.
  Default: one step method, `step`.
- **Tables** are weighted pools (C-03d): a rate (P-5 odds that a trigger
  starts an encounter) and up to 64 entries, each a species (from the
  battle manifest the world names, `"battle"`), a level range, a weight,
  the **conditions** it requires or excludes and weight multipliers while
  conditions are active (Q8, truncating). Condition names come from the
  world (`"encounter_conditions"`, up to 32); game code sets their bits
  with `encounter::set_conditions()`.
- **Sharing (C-03e).** The world may name a file of shared tables
  (`"encounter_tables"`) that maps use by name; identical tables are stored
  once in the global bank, whoever wrote them.
- **Field.** Arriving on an encounter cell rolls the first step method that
  applies (on `rng::gameplay`); when an encounter starts, the walker stops
  there (no slide or push) until the game takes it with
  `field::take_encounter()`. `field::set_encounters(false)` turns rolls off.
- `encounter_ids.h` (generated next to the world) names the methods and
  conditions for game code: `ENCOUNTER_METHOD_SURF`,
  `ENCOUNTER_CONDITION_NIGHT`, ...

```json
{"schema": "capsule.encounters/1",
 "tables": [
   {"slot": 0, "method": "walk", "rate": "1/10", "entries": [
     {"species": "Sproutle", "levels": [3, 5], "weight": 40, "excludes": ["night"]},
     {"species": "Duskowl", "levels": 4, "weight": 30, "requires": ["night"]},
     {"species": "Voltmink", "levels": [4, 6], "weight": 10, "modifiers": [{"when": "rain", "multiply": 3}]}]},
   {"slot": 1, "method": "swim", "table": "pond"}]}
```

A map names its file with `"encounters"` (relative to the map file).
`tools/encounter_compiler.py <world.json>` checks a world's encounters on
its own; capsule-studio's encounter editor and the map editor's Encounters
tab edit them. Not built yet: encounter modifier sets (genes, traits),
hidden nodes (a rare-catch spot on a few cells), ambushes, chains, swarms' triggers.

**The battle's context** (D-51): a battle structure may name the world's encounter methods and map kinds in its
`"battle_context"` section (`{"encounter_methods": [...], "map_kinds": [...], "battle_kinds": [...],
"times_of_day": [...]}`, `tools/battlec/context.py`) so that effect logic compares `field.encounter_method` and
`field.map_kind` with names; the encounter compiler checks that each list the structure gives is the world's, in
its order, when the world names its own (a world without map kinds leaves a template's list unchecked) (`ENCOUNTER_METHOD_<NAME>` and the map kinds then number the game's `battle::Setup::context` too: a map's
kind - 1). See [BATTLE.md](BATTLE.md#recruit-devices-what-their-logic-reads-and-the-recruit-results-d-51).

### Encounter leads and timed field effects (F1, D-27 sections 1 and 2)

The tables, methods and conditions above stay as they are; a game layers
its rules on top of them (every rule is manifest data, effect logic or
ruleset):

- **The lead** (`battle::lead_of()`, `include/capsule/battle/encounter_lead.h`):
  the structure's `"lead": {"when": EXPR}` (a growth-style expression over a
  member's record: its roles, stats, species fields) names the first member
  for which it holds; without it, the first member with hit points.
- **Lead rules.** `battle::LeadScope scope(state, party);` attaches them to
  every roll (`encounter::set_rules()`; the scope gives the rolls back when
  it ends). A roll then runs the `encounter` hook (value = the method) on
  the lead in a field context: the game's `global` owners, the lead's
  passive, its held item. Their primitives change the plan, each operand
  interval-checked by the effect compiler: `encounter_rate N D` (the odds x
  N / D), `encounter_levels LO HI` (the entry's bounds moved),
  `encounter_level_bias N`, `encounter_skip_below LEVEL`,
  `encounter_type TYPE N D` / `encounter_field FIELD V N D` (with odds N in
  D the pick keeps to that type's / that species field value's entries);
  `block` stops the roll. Then the ruleset pipelines `encounter_rate`
  (inputs rate_n, rate_m, rate_scale (Q8), lead_level, method; outputs sure,
  chance, out_of) and `encounter_level` (min_level, max_level, lead_level,
  level_bias, method; output level) decide the odds and the level; both are
  optional (the defaults draw exactly what the tables draw on their own) and
  refuse point steps. `battle::last_encounter()` traces each roll (odds,
  lead, pick, why it ended) for debug lines.
- **The creature.** After `field::take_encounter()`,
  `battle::make_encounter(r, wild, rng::gameplay)` makes the record and runs
  the `encounter_made` hook (holder = the lead, target = the creature: e.g.
  `target.role(trait) = holder.role(trait);`; value = its level):
  `encounter_reroll` picks again (at most 3 times), `block` means no
  encounter.
- **Timed field effects** (`include/capsule/script/field_effects.h`): the
  structure's `"field_effects"` [{name, label, unit `steps` | `minutes`,
  stack `refresh` | `add` | `refuse`, expiry message, persists}]. Item
  `use_field` logic starts one (`field_effect start NAME N;`: refused, the run
  fails and the item stays), encounter hooks and other logic read it
  (`field.effect_active(NAME)`, `field.effect_remaining(NAME)`), scripts use
  `field_effect start NAME N [-> var(ok)];`, `field_effect active NAME ->
  var(v);`, `field_effect remaining NAME -> var(v);`. The script compiler
  keeps each in an implicit permanent u16 variable `field_effect_<name>`
  (so the save image's Script section holds it under the save shape and
  remap rules; record the shape: `tools/save_shape.py record scripts.json`)
  and gives an effect with an expiry message the script
  `field_effect_end_<name>`. The overworld runner counts the walker's steps
  and `clock::minutes()` (the game's port, default: never moves) and runs
  the expiry script when an effect ends; a loaded save stops the effects
  that do not persist.
- A ward that keeps weaker creatures away is pure data: an item whose `use_field` starts the
  effect, and a global rule `on encounter { if field.effect_active(ward) {
  encounter_skip_below holder.level; } }` (the Starter's `effects/field.ceffect`).

### Field actions, darkness, flight points and the escape point (F2, D-27 section 3)

Moves used outside battle (crossing water, clearing a bush, lighting a dark
cave, flying, escaping) are data: the engine provides the dispatch and a few
generic mechanisms, every rule and name is manifest data and script.

- **Field actions** (structure.json `"field_actions"`,
  `tools/battlec/field.py`): {name, label, `requires`, `target`, `ask`
  (default true), `prompt` (default "Use LABEL?"), `script`}. `requires` is
  the growth `when` language over a party member (roles, `stat.NAME`,
  `species.NAME`) plus `knows.MOVE` (the move's lower-case identifier),
  `passive` (`passive == passive.NAME`) and the game state `flag.NAME` /
  `var.NAME` (flags and variables of the scripts manifest: a badge, a story
  step); it compiles to one more growth rule each
  (`kFieldRules.first_action_rule` + the action's index) and the battle
  data reads the game state through the script bank's references
  (`rules::field_state()`). The member that uses an action is the first in
  party order its requirement holds for. `target` is `{"behavior": NAME}`
  (a world behavior), `{"object": KIND}` (a world `object_kinds` name a map
  object's `"kind"` gives), `{"tag": TAG}` (a menu action on maps carrying a
  world `map_tags` name) or none (a menu action anywhere). The script
  compiler resolves the targets against the world, the script, the flags and
  variables, gives an asking action the implicit script
  `field_action_ask_<name>` (the prompt as yes / no, then the script) and
  every action the implicit variable `field_action_member` (u8, map: the
  member's party slot).
- **Dispatch** (`capsule/battle/field_actions.h`): a `battle::ActionScope
  scope(party);` attaches the dispatcher to the field
  (`field::set_action_rules()`). Pressing A facing an object of a kind
  without a script of its own, or a cell whose behavior the walker cannot
  enter as it is (water on foot), asks it: the first action on that target
  a member may use runs (`field::Source::Action`; the object is the
  script's `self`, so `hide self;` clears a bush). `battle::menu_actions()`
  lists the menu actions usable on the shown map, `battle::start_action()`
  writes the member and gives the script for `overworld::run_script()`.
  Scripts ask `field_action available NAME -> var(v);` (the member + 1, 0
  for none).
- **Vehicle classes** (exists, wired): a world vehicle class with
  `"dismount": true` that steps onto a cell only class 0 enters becomes
  class 0 (leaving the water); a wade script is `vehicle swim;` and one
  scripted step.
- **Objects** (exist, wired): `hide self;` / `move self DIR;` from the
  action's script.
- **Darkness** (new): a map's `"darkness"` (0 lit to 4) on entering, a
  script's `darkness N;` until the next map. The overworld runner draws a lit
  box around the walker (window 0) and darkens the map layers and sprites
  outside it with the Darken blend; BG0 stays bright when it is the text
  layer. Register writes only (WIN0H / WIN0V / WININ / WINOUT / BLDCNT /
  BLDY each frame of a dark map), the same on every target: the soft video
  model of the desktop, headless and Dreamcast builds has windows and
  blends; the GBA build's code grows by the runner's apply_darkness() and
  the statement (see the package report for the sizes).
- **Flight points** (new): the world's `"flight_points"` [{name, label,
  map, x, y, facing}] each get an implicit permanent flag `flight_<name>`
  (so a save keeps them); scripts `flight record NAME;`, `flight visit NAME
  [transition];`, `flight menu -> var(v);` (the port's paged menu of the
  recorded ones; v = 1 when it flew; with the worlds tree, only those its
  map's `flight_menu` rule keeps: the same world, region or subregion).
- **The escape point** (new): a map with `"escape_point": true` is
  outdoors; a warp from it to a map without records where the walker stood
  (one step back, facing away) in the implicit permanent variables
  `escape_map` / `escape_x` / `escape_y` / `escape_facing`; scripts `escape
  [transition] [-> var(ok)];` warp back there.
- The Starter's actions (D-27 decision 3, each asking): `wade` (Tide Slam or
  Torrent, on water: swim), `clear` (Vine Lash or Spore Burst, on a bush
  object: it goes), `light` (Mend Light or Prism Beam, a menu action on dark
  maps: `darkness 0;`). The private reference-ruleset repository (not part of this release; see
  [Tools and CI](TOOLS_AND_CI.md#the-reference-ruleset-repository-e11)) has the classic ruleset's set.

### Map events (B-3)

A map's `"events"` hold its warps, triggers and signs; `"area"` names its
area root (B-2: the outdoor map whose area an interior is in). The world
names the scripts manifest they draw scripts, flags and variables from
(`"scripts"`; the game's project.json must name the same file) and the step
dispatcher's hooks (`"step_hooks"`). `tools/event_compiler.py` documents
every key; the map compiler calls it.

```json
"area": "town",
"events": {
  "warps":    [{"at": [4, 9], "to": "house", "warp": 0},
               {"at": [0, 12], "to": "route1", "warp": 0, "trigger": "press", "direction": "left"}],
  "triggers": [{"at": [5, 9], "script": "rival_stops_you", "var": "rival_state", "value": 0}],
  "signs":    [{"at": [3, 3], "script": "town_sign", "facing": "up"},
               {"at": [12, 10], "script": "hidden_potion", "flag": "found_potion"}]
}
```

- Records are bucketed per chunk: the chunk directory names each chunk's
  first event and count, and an event (12 B) holds its chunk-local cell, so
  a step looks at one chunk's events (`map::find_event()`). Warps (8 B)
  hold their landing cell, resolved by the compiler. An event on elevation 0
  matches any level.
- **Field.** Arriving on a cell checks, in the original games' order, a trigger (with a
  variable condition, only while the variable holds its value), a step warp,
  the step hooks that are due, then the encounter roll; pressing A
  checks a sign on the faced cell (its facing rule, its flag clear);
  pressing a press warp's direction while standing on it warps. The first
  that fires stops the walker until the game takes it with
  `field::take_event()`: run its script, or call `field::warp()`.
- `field::enter(map, x, y, facing)` shows a map with the walker (counters
  kept), clears the map bank and, across areas, the area bank
  (`script::change_map()`), and runs the map's load scripts
  (`script::enter_map()`).
- **Step hooks:** every period-th step (a power of two; the compiler spreads
  phases) `field::game::step_hook(id)` runs in game code and may ask for a
  script. `world_ids.h` (generated with the world) names the hooks
  (`STEP_HOOK_...`) and the map indices (`MAP_...`).

Not built yet: weather and other coord-event kinds, secret bases and
counters (interacting across a counter tile).

### Map objects (B-21, pages D-17)

A map's `"objects"` (at most 15: sprite slots 1-15, the walker has slot 0)
are its NPCs, spotters (opponents who walk up to the player) and pickups. `tools/object_compiler.py` documents
every key.

```json
"objects": [
  {"name": "guard", "at": [8, 4], "sprite": "sprite:NPC_GUARD", "facing": "down",
   "script": "guard_talk", "flag": "guard_gone",
   "pages": [{"when": {"flag": "badge_1"}, "movement": "wander", "range": [2, 2], "script": "guard_after"}]},
  {"name": "youngster", "at": [12, 9], "sprite": "sprite:YOUNGSTER", "facing": "left",
   "movement": "look_around", "script": "youngster_battle",
   "spotter": {"sight": 4, "until": "beat_youngster"}}
]
```

- **Records** (ROM): a 32 B template per object (sprite key, cell,
  scripts and flags as 16-bit IDs, movement, range, sight, trigger, speed,
  frequency, options, its route and pages) and 28 B pages.
  `world_ids.h` names local IDs `OBJ_<MAP>_<NAME>`.
- **Spawning:** `field::enter()` spawns the map's objects whose hide flag is
  clear, each with its active page (see Eventing below).
- **Movement** (the classic handheld games' set plus RPG Maker XP's): `static`, `look_around`
  (random turns), `wander` (random steps in its range box), `pace_vertical`
  / `pace_horizontal`, `approach` (steps toward the walker) and `custom` (its
  move route). Random choices use `rng::gameplay`. `schedule` waits for the
  world clock (C-05).
- **Collision:** objects block the walker and each other, on the cell they
  stand on and, while moving, the one they leave (`Blocked::Object`), unless
  they have the `through` option.
- **Talking:** A on a standing object with a script turns it to the walker
  and requests the script (`Source::Object`, `FieldEvent::object`); objects
  come before signs.
- **Spotters (E-8):** while the walker stands, a spotter whose sight is on
  (its until flag, which every spotter needs, clear) that faces it within its sight, with every cell
  between passable and free, spots it, waits 30 frames, walks up, and its
  script is requested (`Source::Spotter`). The first in local-ID order
  wins; there is no "!" emote yet.
- **Spotter groups (C1b, REF-14):** a world with `"spotters": {"script",
  "positions", "order"}` collects every spotter that sees the standing
  walker, nearest first (`"order": "local"`: local-ID order), while their
  positions fit (`"positions"` 1-3, default 1; a spotter with
  `"pair": true` fills two; the game's `field::game::spot_positions()` may
  allow fewer); the others spot the walker again later. The world's script is
  requested at once (`Source::Spotter`, the first spotter as its object) and
  the field walks no one up: the script reads the group (`encounter load;`)
  and walks each spotter up (`encounter approach;`, `encounter next`).
- **Locking:** once a script is requested, objects stop moving on their own
  until the script ends (`field::release()`; the overworld runner calls it,
  and `field::lock()` for the scripts it starts itself); scripted walks and
  move routes still run. Scripts start with the object as `self`.
- **Scripts:** `move <obj> <dir> [steps];` (through anything, as the original games'
  scripted movement; waits until it stands), `face <obj> <dir>|player|self;`,
  `hide <obj>;`, `show <obj>;`, with `<obj>` = `self`, `player` or a local
  ID (the list index, as a number or a script constant). The overworld
  runner implements `script::world` (`capsule/script/port.h`).
- **Order on entering a map:** the map's on_transition and on_load scripts
  run first, then the objects spawn, so load scripts change objects
  through their hide and page flags (as the original games do).
- **After a script:** pages are chosen again (so a beaten spotter gets its
  new line at once) and Static objects turn back to their facing. Over a map
  whose layers use BG0 there is no text box.

Not built yet: schedules (C-05 world clock), the "!" emote, the battle
formats of several spotters (triple, Battle Royal: spec 08), the cheap per-chunk spotter
candidate list of E-8 (15 objects are scanned), and objects that are not
16 pixels wide on the cell grid.

### Eventing (D-17)

RPG Maker XP's eventing, on top of the classic handheld games' scripts (design: D-17).

- **Pages:** an object's `"pages"` replace fields of its base record while
  their conditions hold: `when` {`flag` set, `var` >= `value` (or ==
  with `"equal": true`), `self` switch A-D on}, all of which must hold. The
  last page whose conditions hold wins (as RMXP); none means the base
  record. A page sets only the fields it names (sprite, script, movement,
  range, facing, trigger, speed, frequency, options, route) or hides the
  object (`"hidden": true`). Pages are chosen when the object spawns and
  again whenever a flag, variable or self switch changes.
- **Self switches:** four per object (A-D), kept in the world's RAM
  (`World::self_switches`, permanent like flags); only objects whose scripts or
  pages use them (or that ask with `"self_switches": true`) get bits.
  Scripts: `set self(A);`, `clear self(B);`, `if self(A) { ... }`.
- **Triggers:** `action` (A, the default), `player_touch` (the walker
  bumps into it, or steps onto it when it has `through`), `event_touch`
  (it bumps into the walker, or the walker into it), `autorun` (its script
  runs at once, with the player locked, until a page change stops it) and
  `parallel` (its script runs beside the player in a context of its own,
  up to `overworld::kMaxParallel`, restarted when it ends).
- **Move routes** (`tools/route_compiler.py`): an object's `"route"`
  `{"steps": [...], "repeat": true, "skip": false}` with `movement:
  "custom"`, or a script's `route <obj> [repeat] [skip] [nowait] { steps; }`
  and `wait_moves;`. Steps: `up`/`down`/`left`/`right [n]`, `random`,
  `toward`, `away`, `forward`, `backward`, `jump dx dy`, `wait n`, `face
  <dir>`, `turn right|left|around|random`, `set`/`clear FLAG`, `speed n`
  (1-4), `frequency n` (1-5), `walk_anim`/`step_anim`/`direction_fix`/
  `through`/`on_top on|off`, `sprite sprite:NAME`, `show`, `hide`. `skip`
  skips a step that is blocked instead of waiting; a repeating route
  needs a step that takes time. Routes respect collision unless `through`.
- **Speed, frequency and options** per object: speed 1-4 (2 is the
  walker's walking pace), frequency 1-5 (how often it moves on its own),
  `walk_anim`, `step_anim`, `direction_fix`, `through`, `on_top`.
- **Commands:** `input_number N -> var(v);` (N digits in the text box: Left /
  Right pick a digit, Up / Down change it, A enters, B gives 0), `wait_key -> var(v);`, `msg_pos bottom|middle|top;`,
  variable `*=`, `/=` and `%=`, conditions on `pos_x(obj)`, `pos_y(obj)`,
  `facing(obj)`, `map_index`, `steps` and `timer` (and, with the world's worlds tree, `world_index`,
  `region_index` and `subregion_index`, compared with `world(Name)`, `region(Name)`, `subregion(Name)`; 255 when
  the shown map is in none), `warp MAP x y [dir]
  [transition];`, `place <obj> x y [dir];`, `scroll <dir> N [speed S];` /
  `scroll back;` (pans the camera), `tint r g b strength [frames];` / `tint
  off [frames];`, `flash r g b frames;`, `shake power frames;`, `timer
  start SECONDS;` / `timer stop;` (shown at the top right while no
  message is up; it counts through transitions) and `encounters
  on|off;`. Screen effects leave the text box's colors alone.

Not built yet (D-17): audio commands, pictures and battle animations,
weather (B-22), shops, name input and menu / save calls, panoramas and fog.
Parallel scripts should not show messages (nothing stops them yet).

### Locations, banners and transitions (D-17)

`world.json` names **locations** and each map says which it belongs to
(`"location": "park"`); maps of one location share its name, so walking
between them shows nothing. `tools/location_compiler.py` documents every
key.

```json
"transition": "fade",
"banner_styles": {"box": {"ink": "#f8f8f8", "shadow": "#303030", "fill": "#284878",
                          "border": "#f8f8f8", "frames": 120, "slide": 8},
                  "sign": {"frame": "banners/sign.png", "ink": "#302010", "shadow": "#c8a070",
                           "fill": "#e8c890", "frames": 120, "slide": 8}},
"locations": {"cave": {"name": "Echo Cave", "banner": "box",
                       "preview": {"show": "first", "sequences": [{"sequence": "sequences/cave_preview.json"}]}}}
```

- **Name banners**: entering a map of another
  location slides its name in at the top left in its banner style (a
  bordered box, or a 24x24 frame image cut into 8x8 corners and edges),
  holds it `frames` frames and slides it out. Banners use the text layer
  (BG0, palette bank 13); the game's HUD steps aside while one shows,
  and a message box closes it.
- **Location previews**: a
  location may play a sequence (C-02) full screen between the two halves
  of the transition, `always` or on the `first` visit (visits are kept in
  RAM, `Locations::visited`), each sequence with its own conditions.
- **Warp transitions:** a warp's `"transition"` (or a script's `warp`)
  picks `none`, `fade` (black), `white`, `mosaic`, `wipe_h`, `wipe_v` or
  `box`; without one the world's `"transition"` is used.
- **The overworld runner** (`capsule/overworld/overworld.h`) plays all of
  this: a game's overworld scene calls `overworld::start()` once and
  `overworld::update(intent)` each frame, and takes encounters with
  `field::take_encounter()`.

### The field profile (D-36 §3.2)

A project may name a **field profile**, `"field": "reference/field.json"` in its `capsule.project/1`: the order of
the overworld runner's frame (`tools/field_compiler.py` documents every rule). Without one the runner keeps its own
order, the engine's default profile (`src/overworld/field_default.json`).

```json
{"schema": "capsule.field/1",
 "frame": ["timer",
           {"first": [{"when": "hook_if:paused", "do": ["hook:paused_frame", "end"]},
                      {"when": "transitioning", "do": ["transition", "text_layer", "end"]},
                      {"when": "script_running", "do": ["script"]},
                      {"else": ["hook:before_field", "field", "take_event"]}]},
           "field_effects", "script_frame", "text_layer"]}
```

- **Items**, run in order each frame: a **stage** of the engine (`script_frame`, `timer`, `transition`,
  `text_layer`, `script`, `field_held`, `release`, `field`, `take_event`, `field_effects`, `parallel`, `screen`,
  `darkness`, `banner`, `timer_draw`, `fade`: `capsule/overworld/stages.h`), a **hook** (`"hook:NAME"`, a function of the
  game's), `"end"` (the frame ends: the last item of its list) or a **choice** (`{"first": [...]}`: the first branch
  whose `when` holds runs, else the last branch's `else`).
- **Conditions:** `transitioning`, `previewing`, `script_running`, `field_locked`, or `"hook_if:NAME"` (a game
  function answering true or false); a leading `!` negates one. `release` runs only inside a branch when
  `script_running`.
- **Hooks** are declared in the generated `field_hooks.h` (namespace `capsule::overworld::hooks`) and defined by the
  game's own code: a hook it does not define is a link error.
- The compiler writes `run_frame()` as straight-line C++ (no table at run time); each stage and hook marks its name
  in the field's stage trace (`capsule/overworld/trace.h`).
- **The fade** (`"fade"`, D-36 §3.2 F2; `capsule/overworld/fade.h`): `{"style": "linear", "frames": N}` (the
  runner's own: even steps) or `{"style": "stepped", "delta": N, "alternate": B, "hold": N, "from_shown": B,
  "first_at_once": B}` (a handheld palette fade: steps of `delta`, two calls a step with `alternate`, the last step
  held `hold` calls, a fade-out from the coefficient shown with `from_shown`, the first call at once with
  `first_at_once`). A stepped style makes the warps' fade and white transitions use it, and makes the script fade op
  the runner's: the game then defines no `world::fade()` of its own. A `fade` stage in the frame steps it; without
  one the warp steps it.
- **The warp** (`"warp"`, D-36 §3.2 F2), every key optional (the runner's own warp without them):
  - `door_enter`: `"toward"` (the door's cell) or `"walk_up"`; `exit_door`: `"door_data"` (the door's exit
    direction) or `"walk_down"`;
  - `leave`: hooks run as the leaving fade starts; `covered_until`: `hook_if:` conditions the covered screen waits
    for, besides the fade; `load_frames`: frames covered before the destination loads; `on_load_frame`:
    `{"N": "hook:NAME"}` for covered frame N;
  - `arrive_with`: `"engine"` or a hook that loads the destination itself; `arrive`: hooks once it shows;
  - `fade_in`: `{"when": "hook_if:NAME", "step": N}`, a slow fade-in of N a frame; `exit_hook`: a `hook_if:` the
    warp waits for instead of its fade-in (the game's own exit: a spin, a fall); `field_runs`: true runs the field
    (idle) in every phase of the warp, not only at its doors (D-36 §3.2 F2c: a handheld's field tasks under the fade).
  - `starting` (D-36 §3.2 F4b): `"hook_warp:NAME"`, `void NAME(overworld::WarpStart&)`, told each warp a script
    (`warp`, `warpdoor`: through the door the walker enters, a bound door at a warp's cell) or a warp slot (`warp to
    next`, `warp to next fall`, `warp to hole`) starts, before it starts: the game's music and sounds. It may change
    the transition, the facing and a centre cell (-1: else the map's chunk grid's middle).
- **The warp slots** (D-36 §3.2 F4b) are the runner's: `set_warp` remembers Next (a cell), Dynamic (a cell; its warp
  number stays) and Hole (a map); `warp to next` takes Next once, `warp to hole` falls at the walker's cell.
  `overworld::warp_slot()` / `set_warp_slot()` keep them in a game's save (an unset Dynamic slot is map 0's warp 0,
  by number). A field warp to `"dynamic"` lands through the Dynamic slot (by number: that warp's own cell, a map's
  `Warp::from_x` / `from_y`); a warp that lands on a warp leading somewhere dynamic records itself there, by number
  (`overworld::resolve_warp()`, which a game handling the field's warps calls too).
  - The warp's phases mark themselves in the stage trace (`warp_out`, `warp_covered`, `warp_preview`, `warp_in`,
    `warp_door_open`, `warp_door_enter`, `warp_door_close`, `warp_exit_walk`, `warp_exit_close`).
- **A game whose frame is its own** can still run the profile's warp: `overworld::warp()` or
  `overworld::warp_through_door()` to start one, `overworld::step_warp()` once a frame. D-36 §3.2 F2c:
  `warp_through_door()` walks in even where no door is bound to the cell; `overworld::warp_arrive()` starts one
  with the screen already covered (it loads at once and fades in from black); the game's own load
  (`arrive_with`) names how the walker leaves the landing cell with `overworld::set_arrival_exit()` (a door or one
  step forward); `overworld::warp_loading()` says when the covered frames count.
- **The fade rules** only ever turn a warp's fade white (D-36 §3.2 F2c): a white transition stays white.
- **The step events** (D-36 §3.2 F3, optional `"step_events"`): the checks the `take_event` stage (or a game's own
  frame, `overworld::step_events(stepped, forced_move, controls_free)`) makes after the field moved:
  `{"order": [...], "no_step_on": [KIND, ...]}`. The field's event is taken first; the first check that takes the
  frame wins; while the field's controls are locked only `event` and `frame_trigger` run. The items:
  - `"spotter"`: the event is a spotter's (it takes the frame);
  - `"on_frame"`: an on-frame trigger fires (no script running); its script starts at `event`'s turn when no event
    was taken;
  - `{"on_step": "hook_script:NAME"}`: a finished step, on a cell whose behaviour kind is not in `no_step_on`:
    `uint16_t NAME(const overworld::step::Info&)` (a forced move; an event waits) names a script or
    `step::kNoScript`. The script starts (the field locked) when no event waits;
  - `{"check": "hook:NAME"}`: nothing took the frame, no event waits, not a `no_step_on` cell:
    `void NAME(bool stepped)` (an encounter check);
  - `"event"`, or `{"event": "hook_event:NAME"}` (`void NAME(const field::FieldEvent&)`: the game handles it),
    exactly once;
  - `"expiry"`, `"trigger"`: a timed field effect's message, an on-frame trigger, when nothing took the frame and
    the field is free;
  - `"frame_trigger"`: an on-frame trigger whenever no script runs and no event waits.

  Without the key the order is `event`, `expiry`, `trigger` (the runner's before F3). `no_step_on` names kinds of
  `slide`, `ledge`, `push`, `counter`.
- **The field scripts** (D-36 §3.2 F3, optional `"scripts"`): `start` (`"hook_start:NAME"`:
  `void NAME(const overworld::ScriptStart&)` before a field script starts in the main context), `end`
  (`"hook:NAME"` once it ended), `spotters_stop` (true: a spotter's script ended stops its group's sight until it
  spawns again). A game's own frame starts scripts with `overworld::start_field_script()`, runs them in
  `overworld::main_context()` and calls `overworld::end_field_script()` once one stopped.
  D-36 §3.2 F4a: `stop` (`"hook_if:NAME"`, asked after the VM's frame while the script still runs: true stops it,
  and it ends as any script does: the end hook, the spotters' sight).
- **The field's input** (D-36 §3.2 F4a, optional `"intent"`): `"hook_intent:NAME"`,
  `field::Intent NAME(const field::Intent& given)`: the walker's input the `field` stage takes (without one,
  `update()`'s). The field stage also notes the field's lock before the field moves: the step events' locked branch
  is that lock. A game whose boot enters the field itself calls `overworld::attach()` once before its first
  `update()` (nothing is reset). The stages `sprites` and `map` are the engine's own sprite and map frames, for a
  profile whose frame draws them itself (the default's `text_layer` draws through the map's).
- **The script's release and map edits** (D-36 §3.2 F4c): the runner's `release` runs the scripts' `release` hook
  (`"hook:NAME"`: a game's own message box closing) before the field's release. `"field_cells"` translates a game's
  ids: `metatile` (`"hook_metatile:NAME"`, `bool NAME(int x, int y, int32_t tile, bool solid, map::MapCell& cell,
  map::MetatileId* layers)`: given the cell's place, the shown cell and no metatiles, it gives the edited cell and a metatile per tile
  layer; false: no edit) and `movement` (`"hook_movement:NAME"`, `bool NAME(int32_t type, map::Movement&, uint8_t&
  arg, uint8_t& flags, uint8_t& facing)`; false: no change). Without a hook, `setmetatile`'s tile is a metatile of the
  world on each layer the cell draws (`solid`: its collision, the behaviour kept) and a template's movement type a
  `map::Movement`. An edit changes the map's data only (`map::set_cell()`): the script redraws the view.
- **Parts** (D-36 §3.2 F4a, optional `"parts"`): `{"NAME": [ITEM, ...]}`, lists of items (no `"end"`, no part)
  the frame runs with the item `"part:NAME"`. The game's host may also run one on its own,
  `capsule::overworld::parts::NAME(intent)` (declared in the hooks header): a screen whose open fade runs over the
  field calls the field's part from inside the screen's frame. A part's items mark the stage trace as the frame's do.

## Bestiary (D-45)

`capsule::bestiary` (`include/capsule/bestiary/bestiary.h`) holds a game's **entries**, the **parameters** its
manifest declares for every entry, any number of **dexes** (each its own numbering over the entries) and the
**functions** the engine computes for them: the **habitat**, the areas where an entry's species appears in the
world's encounter tables, and the **held items**, the unowned held items of its species. The engine fixes no field: a monster game's category, height,
weight or flavour texts are its manifest's parameters. A project names its bestiary in its `capsule.project/1`
(`"bestiary": "data/bestiary.json"`, relative to the game's folder); without one nothing of the module is linked
but its weak `data()` (nullptr) and the save image's few lines for an absent section: no table, no RAM.

```json
{"schema": "capsule.bestiary/1",
 "entries": [{"key": "sproutle", "species": "Sproutle"}, {"key": "duskowl", "species": "Duskowl"},
             {"key": "sproutle_bloom", "species": "Sproutle"}],
 "dexes": [{"name": "national", "entries": "all"},
           {"name": "valley", "entries": ["duskowl", "sproutle"]}],
 "parameters": [
   {"name": "category", "kind": "text", "max": 12},
   {"name": "height", "kind": "number", "bits": 16},
   {"name": "temper", "kind": "number", "min": -8, "max": 7},
   {"name": "color", "kind": "choice", "choices": ["green", "brown"]},
   {"name": "marks", "kind": "flags", "flags": ["footprint"]},
   {"name": "rival", "kind": "species"},
   {"name": "home", "kind": "area"},
   {"name": "sizes", "kind": "list", "of": "number", "bits": 8, "length": 4},
   {"name": "defeated", "kind": "number", "bits": 16, "storage": "save"},
   {"name": "strikes", "kind": "number", "bits": 8, "storage": "save"}],
 "areas": [{"name": "meadow", "maps": ["meadow_east", "meadow_west"]}, {"name": "pond", "maps": ["pond"]},
           {"name": "ridge", "maps": []}],
 "functions": [
   {"name": "habitat", "kind": "habitat",
    "tiers": [{"name": "common", "min": "60%"}, {"name": "uncommon", "min": "3/10"}, {"name": "rare", "min": 0}]},
   {"name": "reveal", "kind": "reveal",
    "rules": [{"params": ["category", "habitat"], "when": "seen"},
              {"params": ["sizes"], "when": ["caught", {"param": "defeated", "at_least": 3}]},
              {"params": ["color"], "when": {"research_level": 2}}]},
   {"name": "research", "kind": "research",
    "tasks": [{"name": "defeats", "event": "defeated", "counter": "defeated", "steps": [1, 3, 10], "points": 10},
              {"name": "strikes", "event": "move_used", "move": "Strike", "counter": "strikes", "steps": [1, 5],
               "points": [20, 30], "entries": ["sproutle"]}],
    "levels": [10, 30, 60]}],
 "values": {"sproutle": {"category": "Seed", "height": 7, "color": "green", "sizes": [3, 5],
                         "habitat": {"add": ["ridge"], "remove": [], "hidden": false}}}}
```

- **Entries** are numbered 1 to N in their order: the bestiary's base numbering and the dex's (its seen and caught
  sets, `capsule/dex/dex.h`, are over the same entries). `key` names an entry (unique; `BESTIARY_ENTRY_<KEY>`),
  `species` a species of the battle manifest the project names (`"battle"`, else the world's): one species may
  fill several entries (forms), and an entry may have none. The project's `"dex"` may leave its count out (the
  bestiary gives it); a different count is a configure error (`capsule_game()`).
- **Dexes:** 1 to 32, each `{"name", "entries": "all" | [entry keys]}`, its own numbering 1 to M (an entry at most
  once). Default: one dex `all`. `"all"` stores no table. With the world's [worlds tree](#worlds-regions-and-subregions)
  a dex may be a level's (a regional dex): `"scope": {"region": "north"}` (or `"world"`, `"subregion"`;
  `bestiary::dex_scope()`), and then `"entries": "habitat"` numbers, in entry order, every entry whose habitat lists
  an area under that level.
- **Parameters** (up to 64) by kind:

  | Kind | Keys | Value | Read as |
  |---|---|---|---|
  | `number` | `bits` (1-32), `min`, `max` (default 0 to 2^bits - 1; a negative `min` makes it signed) | an integer in the range | the integer (1, 2 or 4 bytes, from the range) |
  | `text` | `max` (1-255 characters) | a text in the game's code page (no markup) | its codes, ending with FF |
  | `choice` | `choices`: names | a name | its index (`BESTIARY_CHOICE_<PARAM>_<NAME>`) |
  | `flags` | `flags`: up to 32 names | a list of names | the bits (`BESTIARY_FLAG_<PARAM>_<NAME>`: the bit's index) |
  | `species` | – | a species name | its index in the battle manifest (none: 0xFFFF) |
  | `area` | – | an area name | its index (`BESTIARY_AREA_<NAME>`; none: 0xFFFF) |
  | `list` | `of`: any kind but text, with that kind's keys; `length` (1-255) | a list of the item kind's values | its count and items |

  `default` is the value of an entry that gives none (else 0 or the range's nearest, the first choice, no flags,
  an empty text or list, no species or area). `storage`: `"rom"` (the default: constant data) or `"save"` (number,
  choice, flags, species or area; at most 31 flags): a per-game value, starting at its `default` in a new game
  (`bestiary::clear()`), kept in RAM (EWRAM, sized by the build) and in the save image's **Bestiary** section;
  its values come from play, so `values` gives none. Texts and lists are ROM data; a list of texts is not supported
  yet.
- **Areas:** named groups of the world's maps (a region map's sections: a map may be in several, an area may have
  none, for one only the overrides fill), up to 65534. A map that is not in the world is an error.
- **Functions:** `{"name", "kind", ...}`, at most one of each kind: `habitat`, `reveal`, `held_items` and (D-52)
  `research`. The
  **habitat**, for each entry, lists the areas
  where the entry's species appears in the world's encounter tables, one record per area: the **methods** it
  appears by there (bit i: the world's `encounter_methods` i) and the **conditions** every one of its appearances
  there requires (bit i: `encounter_conditions` i; 0 as soon as one appearance needs none; `excludes` and
  modifiers are not recorded). Then the entry's **override** (`values` under the function's name): `add` areas
  (methods and conditions 0: gifts, events, roaming), `remove` areas, `hidden: true` (no records; the game shows
  the habitat as unknown). A map with encounter tables in no area is reported as a warning (its species are left
  out); a species of the tables that no entry has is left out. Without a world (`"maps"`) the habitat is refused.
  The **held items** (`held_items`) list, for each entry, the **unowned held items** of its species (the battle
  manifest's species `unowned_items`, [Battle: unowned held items](BATTLE.md#unowned-held-items)): each item with its
  share of the battle's draw of `out_of` outcomes (the structure's `unowned_item_roll`), in the species' order; an
  entry without a species or whose species lists none has none. It reads the battle manifest (the project's
  `"battle"`, else the world's; without one it is refused) and takes no value in `values`.
- **Spawn-rarity tiers** (D-51): the habitat's optional `"tiers"`, 1 to 32 `{"name", "min"}` from the most common to
  the rarest, `min` the least **share** of a table the tier needs (`"20%"`, `"1/5"`, `0.2` or `0`, as encounter
  rates are written; 0 to 1, each below the one before). Each method of a record gets the first tier whose `min`
  the species' share reaches; a share below every `min` gets the last tier (give the last `min: 0` to make that
  plain). The **share** of a species in one table is its weight over the table's, from the base weights: a table's
  entries may need conditions, so it is its best share over the condition sets the table's entries `require`, each
  taken as the only conditions active (the entries that can then appear: their `requires` within the set, their
  `excludes` outside it); modifiers are left out. Where several tables of an area hold it by one method (maps,
  slots), the best share counts. An area the override adds has no tier (`kNoTier`, 255). Ids:
  `BESTIARY_TIER_<HABITAT>_<NAME>` (its index; 0 the most common) and `NUM_BESTIARY_TIERS`. Without tiers the
  records and their layout are as before (one null pointer more).
- **Reveal** (D-51): which parameters and functions (the **subjects**) an entry shows, from its dex state and its
  save counters: `"rules"`, each `{"params": [parameter or function names], "when": W}` where `W` is `"seen"` (the
  entry was seen or caught, `capsule/dex/dex.h`), `"caught"`, `{"param": a save number parameter, "at_least": N}`,
  D-52 `{"research_level": N}` (the entry's research level at least N, 0-255; `"research"` may name the research
  function, the only one: a manifest without one refuses the condition), or a list of these (all must hold). A subject is shown when one rule naming it holds (rules naming one subject
  are alternatives); a subject no rule names is always shown. The reveal function is not a subject itself (the
  habitat and held items functions are). Ids: a parameter's `BESTIARY_PARAM_*`; a function's
  `BESTIARY_FUNCTION_<NAME>` = 0x80 + its index (above every parameter id: one subject space).
- **Research** (D-52): **tasks**, each a save counter of the entry that the engine raises on an **event**, with
  **steps** that give **points**; the points reach **research levels**, which a reveal rule may ask for (research
  unlocks what an entry shows). `"tasks"` (up to 254), each `{"name", "event", "counter", "steps", "points", "move",
  "entries"}`:

  | Key | Value |
  |---|---|
  | `event` | `recruited` (recruited: every check passed), `defeated` (a creature of the species on a side opposing the player's fainted: owned or unowned), `transformed` (a creature of the species became another species: counted for the one it was), `form_changed` (it changed its form), `move_used` (it used a move, on either side), `seen` (a creature of the species on a side opposing the player's entered the field: at the start or sent in later) |
  | `counter` | a save number parameter of the entry (not a list): the event adds one, kept within its range (it stops at its `max`) |
  | `steps` | 1-255 counter values, rising, each 1 to the counter's `max`: a step is reached when the counter is at least it |
  | `points` | N (0-65535) per step, or one number per step |
  | `move` | `move_used` only: a move of the battle manifest (default: every move) |
  | `entries` | entry keys the task is one of (default: every entry) |

  `"levels"`: up to 255 point counts, rising (both lists may be empty or left out while the research is written) (level n needs `levels[n - 1]` points; below the first, level 0). An
  entry's **points** are the points of every reached step of its tasks; its **level** the levels its points reach.
  Two tasks of one entry never share a counter (an event would raise it twice; tasks of different entries may). The
  "player's side" is every side with a human-controlled party (`battle::Controller::Human`); a battle without one has
  no foes (no `defeated`, no `seen`). The events are counted per species: the counters of the species' first entry
  (`entry_of()`, as `holder.caught` reads), so forms in other entries count only where game code raises them itself
  (`raise_entry()`). It takes no value in `values`. Ids: `BESTIARY_TASK_<NAME>` (its index),
  `NUM_BESTIARY_TASKS` and `NUM_BESTIARY_RESEARCH_LEVELS` (0 without a research function).
- **Values:** `{entry key: {parameter or function name: value}}`. Unknown entries, parameters, choices, flags,
  species and areas are errors; every message names the file and the entry or parameter.
- **Connector blocks:** the bestiary's own `"ext"` and each area's (the `bestiary` and `area` attach points,
  [Connectors](CONNECTORS.md)); the compiler takes them off before it checks the keys.

**Build.** `capsule_game()` runs `tools/bestiary_compiler.py` (standard library only; also a checker on its own:
`bestiary_compiler.py BESTIARY.json --world WORLD.json` prints each entry's habitat) with the project's world,
battle manifest, dex count, code page and `debug_names`. It writes `generated/<game>/bestiary.cpp`
(`bestiary::data()`) and `bestiary_ids.h` (namespace `bestiary_ids`: `BESTIARY_PARAM_*`, `BESTIARY_CHOICE_*`,
`BESTIARY_FLAG_*`, `BESTIARY_DEX_*`, `BESTIARY_AREA_*`, `BESTIARY_ENTRY_*`, `BESTIARY_FUNCTION_*`, `BESTIARY_TIER_*`,
`BESTIARY_TASK_*` and their `NUM_` counts), prints a line
with the ROM, RAM and save bytes, and records them in its usage record (`bestiary.feature`, `bestiary.bytes`).
`tools/save_layout.py --bestiary` adds the save section to the image's size. The studio calls `load()`,
`compile_bestiary()` (its result keeps each entry's `computed` habitat before the override beside the `records`
after it; per record the `shares` and `tiers` of its methods; the `reveal` rules; the `research`'s tasks and
levels), `reveal_shown()` (an entry's subject by a given state, D-52 with a research level, for previews),
`research_points()`, `research_level()` and `task_steps()` (from given counter values), `script_names()` (what the
script compiler resolves) and `save_section_bytes()`.

**ROM layout.** One byte blob holds every ROM parameter's column (a scalar's value per entry, little-endian; a
text's offset into the text blob, identical texts stored once; a list's item offsets per entry, then its items);
one table of parameter descriptions (`Param`: kind, storage, widths, range, save key); per dex with a list its
entries by number and each entry's number; the entries' species; the habitat as one packed list of `Record`s
(area, methods, conditions: 8 bytes) with each entry's first record (16 bits) and a hidden bit per entry. With
tiers, `Tiers`: one byte per method of each record (in bit order; none for an added area), record by record, and
each entry's first (16 bits). With a reveal, `Reveal`: one `RevealRule` (subject, condition count, first: 4 bytes)
per subject a rule names, and the rules' `RevealTest`s (what, the counter, the least value: 8 bytes).
A `held_items` function adds its own table (`HeldItems`, `held_items_data()`, only then: a weak default answers
nullptr): the items as one list of `HeldItem`s (item, share: 4 bytes) with each entry's first one (16 bits) and the
draw's `out_of`. A `research` function likewise (`Research`, `research_data()`, weak default nullptr): its
`ResearchTask`s (move, first step, first entry, entry count, event, counter, step count: 12 bytes), their
`ResearchStep`s (least value, points: 8 bytes), the entries of the tasks that name some (16 bits each, rising) and
the levels' points (32 bits each).

**Run time** (`capsule/bestiary/bestiary.h`, inline over `data()`): `entries()`, `valid()`, `species(entry)`,
`entry_of(species)`; `number()` (number, choice, flags, species, area; ROM or save), `choice()`, `flags()`, `flag()`,
`text()`, `list_count()`, `list_item()`, `param()`; save parameters `set()` (kept within the range), `add()`,
`clear()`; `dex_count()`, `dex_size(dex)`, `number_in(dex, entry)` (0: absent), `entry_at(dex, number)`;
`habitat(entry)` (a `Span` of `Record`s), `habitat_hidden()`, `record_in(entry, area)`, `in_area()`;
`held_items(entry)` (a `HeldSpan` of `HeldItem`s), `held_item(entry, k)` (0: none), `held_chance(entry, k, scale)`
(the share scaled, by default to `kChanceScale` = 10000, hundredths of a percent); D-51 `tier_count()`,
`tier(entry, area, method)` (`kAnyMethod`: the record's most common; `kNoTier`: none) and `shown(entry, subject)`
(the dex's seen and caught sets and the entry's save values); D-52 `task_count()`, `task_applies(task, entry)`,
`task_steps(entry, task)`, `task_points(entry, task)`, `research_points(entry)`, `research_level(entry)`,
`raise_entry(entry, event, move)` and `raise_event(event, species, move)` (the species' first entry; both answer the
counters raised, 0 at once without a research function). The battle raises the events through its port
`battle::research_event()` ([Battle](BATTLE.md#research-events)); game code raises them itself for what happens
elsewhere (a sighting in the field, a gift) with `raise_event()`, or any counter with `add()`.

**Save image.** The Bestiary section (version 1, present when the bestiary has save parameters): the entry count
(2), the save parameter count (1), per parameter its key (FNV-1a 32 of `bestiary:NAME`) and width byte (its bytes,
0x80 when signed), then each parameter's values entry by entry. Loading matches parameters by key: a value of an
entry or parameter the build lacks is dropped (`Notes::dropped_bestiary` counts the non-zero ones), a value past the
build's range is kept within it, and what the image lacks starts at its default; a width other than 1, 2 or 4 is
refused (`OtherShape`). The GBA reads it through the 2 KB built-in stage with the other small sections.

**Areas in the worlds tree.** With the world's [worlds tree](#worlds-regions-and-subregions) each area sits under
the nearest level holding all its maps: its subregion, else (maps in several subregions of one region) the region,
else the world; an area whose maps span two worlds is refused, one without maps sits nowhere. The bestiary then also
emits `places_data()` (`Places`: each area's `AreaPlace {subregion, region, world}`, 0xFF for none, and each dex's
`DexScope`; the weak default answers nullptr), and the habitat rolls up by level: `area_place(area)`,
`area_in(area, level, index)`, `in_level(entry, level, index)`, `in_subregion(entry, s)`, `in_region(entry, r)`,
`in_world(entry, w)` (an area under a subregion counts for its region and world). Without a tree nothing changes.

**Scripts** (through the Dex statement's port, `capsule::script::dex`, defaults over the bestiary in
`src/script/script_dex.cpp`): `dex in subregion|region|world <entry> <level> -> var(v);` (1 when the entry's habitat
lists an area under that level; the level as `region(north)` or a number; port `in_level()`); `dex param <entry> <param> -> var(v);` (a number, choice, flags, species or area
value), `dex area <entry> <area> -> var(v);` (1 when the habitat lists the area), `dex number <dex> <entry> ->
var(v);` (0 when absent), `dex held item <entry> <k> -> var(v);` (the entry's k-th unowned held item, from 0; 0: none)
and `dex held chance <entry> <k> -> var(v);` (its chance in hundredths of a percent); D-51 `dex tier <entry> <area>
<method> -> var(v);` (method -1: the most common; 255: none) and `dex shown <entry> <param or function> -> var(v);`
(1 or 0); D-52 `dex raise <entry> <param> [<amount>] [-> var(v)];` (adds to a save parameter of the entry, kept in
its range; amount 1 by default; v its new value), `dex research points <entry> -> var(v);` and `dex research level
<entry> -> var(v);`. D-52: the script compiler reads the project's bestiary (`capsule_game()` passes it as
`--bestiary`; a scripts manifest may name one as `"bestiary"`, and editors pass it to `compile_file()`): a bestiary
operand may then name an entry, a parameter (a parameter or function for `dex shown`, a save parameter for `dex
raise`), an area or a dex by its manifest name, bare or as a string (`dex param tidepup height -> var(v);`, `dex
area "tidepup" "pond" -> var(v);`), and every `bestiary_ids.h` constant (`BESTIARY_TIER_HABITAT_RARE`,
`BESTIARY_TASK_DEFEATS`, ...) is a constant in any operand; numbers, variables and script constants stay valid. The
method of `dex tier` and the index of `dex held` take numbers.

The bestiary's sandbox is `apps/sandbox_bestiary` ([Apps](APPS.md#bestiary-sandbox)); the map sample
(`apps/sandbox_map`) carries the Starter's bestiary (`data/bestiary.json`).
