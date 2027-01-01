# Changelog

All notable changes to the CapsuleCreatures Engine. Versions are calendar
versions, `YYYY.MM.DD.MMMM` (the UTC date and the minutes since midnight).

## Unreleased

- **Flatpaks of a game** ([Flatpaks](docs/FLATPAK.md)): `tools/flatpak_game.py GAME --arch all` packs a game for Linux,
  for x86_64 and ARM64 computers: a file to hand out per processor type, and a repository with both under the game's
  one ID. The project's optional `"flatpak"` object gives the ID, title, summary, developer, licence and icon.
- Connectors of plugins written for plugin API 4 are taken (`tools/connectors.py`): the API adds panels to the
  editors, and connectors are as in API 3.
- **Scripts read more of a record** ([Scripts](docs/SCRIPTS.md)): `role_get(...) bits <first> <count> -> var(v);` reads
  part of a role (a 32-bit role is only readable in parts), `member <slot> owner -> var(v);` whose a creature is,
  `boxes find move <move> -> var(v);` whether a boxed one knows a move, `party forget <slot> <move slot>;` makes a
  member forget one, and `stat get <name> -> var(v);` reads a game statistic. A project without battle data may name
  its own record roles in scripts: the scripts manifest's `"record_layout"` names the project's layout file, and the
  build checks that it is the one the game is built with.
- **Fixed**: a polygon shape's points are checked: each must be `[x, y]` with whole numbers. A coordinate of `true`
  or `false` was drawn as 1 or 0, and other wrong points stopped the build with a Python error instead of naming the
  shape.
- **Worlds, regions and subregions** ([Data formats](docs/DATA_FORMATS.md#worlds-regions-and-subregions)): the
  world manifest's optional `"worlds"` tree puts every map in exactly one subregion of a region of a world, and each
  level gives its maps rules in four groups: field rules (`can_run`, `darkness`, `tags`, `escape_point`,
  `flight_menu`), encounters (`encounters`), battle rules (`rule_modules`) and presentation (`location`, `kind`,
  `transition`, `fade_rules`). A map's own value wins, then its subregion's, region's and world's; tags join unless
  a level replaces them; rule modules list world to map, each once; fade rules are tried nearest level first. The
  values resolve at build time (`tools/world_tree.py`; `--explain` shows where each comes from), so a world without
  a tree builds exactly as before. With one the ROM gains the per-map subregion index and the subregion / region /
  world tables (`capsule/map/world_tree.h`: `subregion_of()`, `region_of()`, `world_of()`, `current_*()`,
  `module_on()`), `world_ids.h` gains `WORLD_` / `REGION_` / `SUBREGION_` / `RULE_MODULE_` ids, the flight menu lists
  only the points its map's scope keeps, and scripts read the shown map's levels (`world_index`, `region_index`,
  `subregion_index`; `world(Name)`, `region(Name)`, `subregion(Name)`). The map sandbox's world has two regions.
- **Advanced configuration** in the world manifest (`"advanced"`, `tools/display_names.py`): with
  `"duplicate_display_names": true` two locations, or two worlds / regions / subregions, may show the same name;
  without it a repeated shown name is a build error naming both (internal names always stay unique). Levels gain an
  optional `"label"` (the name a player sees).
- **A map's own flight menu scope, warp transition and fade rules** (advanced configuration, worlds with a tree):
  map keys `flight_menu`, `transition` and `fade_rules` win over the map's levels as every other rule does; its fade
  rules are tried first for warps leaving it. The per-map tables are emitted only when a map gives its own.
- **The rule module cap is one setting**: `capsule::world_tree::kRuleModuleBits` (32) picks the mask type
  (`RuleModuleMask`), `tools/world_tree.py` reads it, and the generated tables `static_assert` against it.
- **Bestiary areas under the worlds tree**: each area sits under the nearest level holding all its maps (an area
  spanning two worlds is refused); the habitat rolls up by level (`bestiary::in_subregion()`, `in_region()`,
  `in_world()`, `area_place()`; scripts `dex in subregion|region|world <entry> <level> -> var(v);`), and a dex may be
  a level's (`"scope": {"region": NAME}`, `"entries": "habitat"`: every entry living there; `dex_scope()`). The
  bestiary sandbox's world has a tree and its page shows the regions an entry lives in.
- **Contacts and calls** ([Battle](docs/BATTLE.md#contacts-and-calls)): a structure's `"calls"` keeps creatures in
  contact lists outside the party and the boxes, and declares the ways to reach them. A list says how many it holds
  and what may join it. A call method is outgoing (a script places it) or incoming (a contact calls while the player
  walks), and says when it can be made, its odds, its fee, how long the contact rests, whether it sets out and arrives
  after some steps, and what each outcome writes into the contact's record: all expressions over the contact, the
  party's first member, the calls so far, the context values, flags and variables. `"scripts"` names what starts when
  a call rings and when a contact arrives or is lost. The engine names no device: that is the game's.
  - Scripts: the statement `contact` (`pick`, `count`, `add`, `meet`, `drop`, `species`, `calls`, `role`, `waiting`,
    `take`, `status`, `odds`, `fee`, `call`, `ringing`, `answer`, `ignore`). C++: `capsule/call/call.h`, and
    `capsule/script/contact_port.h` for a game's own menus.
  - Saves: a new Contacts section, only in games with contact lists; every other game's saves keep their bytes.
    Contacts whose list is gone or smaller move to free places and count in `Notes::moved_records`.
  - Platforms hold 4 lists, 16 methods and 128 contacts on the GBA, 8, 32 and 512 elsewhere. The storage is as large
    as the game's lists. ctest `call_tests`, `battle_calls_tests`.
- **Several nurseries** ([Battle](docs/BATTLE.md#nurseries)): a structure may name a list of `"nurseries"` instead of
  its one `"nursery"`, each with its own slots, method, step effect, odds scale, experience and fee. `"gain"` and
  `"fee"` may be the nursery's own expression (`{"value": ...}`) over the held record instead of the ruleset's
  pipeline, also in the one `"nursery"`. Several nurseries may share a method or a step effect. Script statements name
  one with `in NAME`; without it they mean the first. The functions of `capsule/combine/nursery.h` take the nursery as
  a last argument (default: the first one).
  - Saves: a game with several nurseries writes version 2 of the Nursery section, which finds each nursery by its name.
    Such a game loads older saves, and a game that goes back to one nursery loads version 2. Records whose nursery or
    slot is gone move to free slots and count in `Notes::moved_records`; without room the save is refused. A game with
    one nursery writes the same bytes as before.
  - Memory: the nurseries' states are reserved for `combine::kMaxNurseries` (4 on the GBA, 8 elsewhere): on the GBA
    524 bytes of EWRAM each, 2,096 instead of 524 in all.
- **Combination inputs from the boxes** ([Battle](docs/BATTLE.md#inputs-from-the-boxes)): a combination method with
  `"from_boxes": true` takes records out of the storage boxes: `combine open` lists them with their box, and the combine
  statements take `box N` as an input. With the party and the boxes full, the result takes a consumed boxed input's
  slot instead of being refused.
  - `combine::CombineData` holds the `nurseries`, `nursery_own` and `nursery_count` in place of `nursery`. A game that
    defines its own script ports adds `query_in()` and `withdraw_in()` (nursery), `run_given()` and `query_given()`
    (combination). Scripts that use neither compile to the same bytes. ctest `nurseries_tests`,
    `battle_nurseries_tests`, `combine_save_tests`, `combine_nurseries_save_tests`.
- **Choosable inheritance** ([Battle](docs/BATTLE.md#inherited-lists)): a combination method may name up to four
  `"lists"` its result inherits by choice, as it does its moves: any list a record stores. A list holds values (a
  custom role, with an amount beside each in another one) or one amount per place (a per-stat role such as
  `stat_genes`, or a custom role of counters), and says which input it reads (`"from"`), how many entries carry over
  (`"limit"`), who picks them (`"chooser"`: `ordered`, `random` or `player`), whether the result's own entries stay
  (`"fill"`) and how much of each carries over (`"amount"`, an expression that reads `entry.best`, `entry.sum`,
  `entry.count`, `entry.own` and `entry.value`). A `Combination` of the player's stays at `Stage::Choosing` list after
  list (`list()`, `candidate_amount()`, `choice_limit()`); the default script port shows a menu for each and the
  nursery draws. Existing data gives the same results and draws. `combine::MethodData` gains `first_list` and
  `list_count`, `CombineData` `lists`, `ValueInputs` `entry`. ctest `combine_list_tests`,
  `battle_combine_list_tests`.
- **Several combination results** ([Battle](docs/BATTLE.md#several-results)): `"result_chooser"` on a combination
  method offers every result rule that matches instead of the first: `player` (a menu), `random` (a draw by the rules'
  `"weight"`) or `best` (the highest weight). A table's pick may give `"every"` member. `combine::preview()` lists the
  results (`Option`, `Preview::options`); a `Combination` of the player's waits at the new `Stage::Offered` for
  `choose_result()`, before the record is built. `combine open` shows the results before its question when nothing is
  left to draw. Scripts: `combine options`, `combine option NAME (...) at N`, `combine fee ... at N` and
  `combine run ... at N`. Existing data gives the same results and draws. `combine::MethodData` gains
  `result_chooser`, `RuleData` a `weight` in its former padding. A game that defines its own script combination port
  adds `run_option()` and `query_option()`. ctest `combine_result_tests`, `battle_combine_result_tests`.
- **Combination ingredients** ([Battle](docs/BATTLE.md#ingredients)): a slot of a combination method takes a record
  or a quantity of an item from the bag (`"item"`, `"quantity"`), a method may take one input only, each slot may say
  what happens to its input (`"afterwards"`: `kept`, `consumed` or the new `changed`, which keeps the record with the
  logic's writes to it), and `"held_items"` sends what consumed records hold to the bag or the result. Recipes match
  `{"item": ITEM}`, expressions read `ROLE.item`, the logic `field.combine_item(ROLE)`, scripts write
  `combine run brew (0, "Ether") -> var(v);`; the message `not_enough` says that the bag holds too few. A combination
  without room for all of it changes nothing. Existing data gives the same results and draws. `combine::SlotData`
  grows to 12 bytes. A game that defines its own script combination port adds `attach_bag()`, `run_inputs()` and
  `query_inputs()`. ctest `combine_ingredient_tests`, `battle_combine_ingredient_tests`.
- **Combination conditions** ([Battle](docs/BATTLE.md#combination-breeding-fusion-and-synthesis-d-28)): every
  expression of a combination method reads the same things about its inputs: `ROLE.stat.STAT`, per-stat roles
  (`ROLE.stat_genes.STAT`), elements of list roles (`ROLE.marks.2`), `ROLE.knows.MOVE`, `ROLE.passive`,
  `ROLE.has_type.TYPE` (also `cand.` / `result.`), `flag.NAME` and `var.NAME`; a slot's `requires` reads the same
  without the role. Recipe matchers may be `"any"` or `{"when": CONDITION}`. A result rule may have a
  `"chance": {"value", "out_of"}`, rolled only when the records are combined; `combine::Preview::chance` says that one
  may change the result. Existing data gives the same results and draws. A slot may no longer be named `flag` or
  `var`. `combine::RuleData` grows to 20 bytes. ctest `combine_condition_tests`, `battle_combine_condition_tests`.
- **Fixed**: in a game where only combination rules read species fields, the generated species field table was left
  out and every field read as 0.
- **Bestiary research** ([Bestiary](docs/DATA_FORMATS.md#bestiary-d-45)): the `research` function kind names tasks,
  each a save counter of the entry that an event raises (`recruited`, `defeated`, `transformed`, `form_changed`,
  `move_used` with an optional move, `seen`; optionally for some entries only), with steps that give points; the
  points reach research levels (`bestiary::research_points()`, `research_level()`, `task_steps()`,
  `BESTIARY_TASK_*`), and a reveal rule may ask for one (`{"research_level": N}`). The battle raises the counters
  through its new port `battle::research_event()` ([Battle](docs/BATTLE.md#research-events): a foe seen or defeated,
  a recruit, a transformation or form change, a move used on either side); game code with
  `bestiary::raise_event()` / `raise_entry()`. Without a research function nothing is linked but a weak nullptr.
  Scripts: `dex raise <entry> <param> [<amount>] [-> var(v)];`, `dex research points|level <entry> -> var(v);`.
- **Scripts name the bestiary's ids**: the script compiler reads the project's bestiary (`--bestiary`, which
  `capsule_game()` passes; or the scripts manifest's `"bestiary"`), so the dex statements' operands may name
  entries, parameters, functions, areas and dexes (bare or as strings), and every `bestiary_ids.h` constant is a
  script constant; numbers keep working.
- The bestiary sandbox's A / B are a sighting and a defeat (research events), and its page shows the research
  points and level; ctest `research_battle_tests` covers the battle's events.
- **Bestiary**: spawn-rarity tiers on the habitat (`"tiers"`: named, each the least share of a table; every method
  of a record gets one, from the species' best share of the area's tables by that method; `bestiary::tier()`,
  `BESTIARY_TIER_*`), and the `reveal` function kind (which parameters and functions an entry shows once seen,
  once caught or past a save counter; `bestiary::shown()`, `BESTIARY_FUNCTION_*`). Scripts read them with
  `dex tier <entry> <area> <method>` and `dex shown <entry> <param>`. The bestiary sandbox shows both (Left / Right
  toggle the entry's seen and caught marks); the map sample's bestiary declares tiers.
- **Unowned held items** ([Battle](docs/BATTLE.md#unowned-held-items)): a species lists the items a creature of it
  met without an owner holds (`"unowned_items": [{"item", "chance"}]`, up to 4, holdable items); when a battle
  starts, each unowned battler that holds nothing makes one draw from the battle's stream and holds the item it
  falls on (what item-taking effects take, what a recruited creature keeps). The structure's `unowned_item_roll`
  lays the draw out (`out_of`, the empty share `last` or `first`: a classic 45 / 50 / 5 item roll); setup flag
  `SETUP_NO_UNOWNED_ITEMS` skips it, `battle::roll_unowned_item()` makes it for game code. The table is generated
  only when a species lists items: other data writes the same tables and draws the same as before. The Starter's
  Tidepup and Glimmet list items.
- **Bestiary**: the `held_items` function kind lists each entry's unowned held items with their chances
  (`bestiary::held_items()`, `held_item()`, `held_chance()`; the Dex statement's `dex held item` and
  `dex held chance`); the bestiary sandbox shows them (once caught, by its reveal rules: a reveal rule may name the
  held items function).

- **Recruit devices** ([BATTLE.md](docs/BATTLE.md#recruit-devices-what-their-logic-reads-and-the-recruit-results-d-51)):
  effect logic reads what the battle is about (`battle::Setup::context`: `field.encounter_method`,
  `field.map_kind`, `field.battle_kind`, named by the structure's new `battle_context` section, whose world lists
  the encounter compiler checks against the world) and the clock (`field.time_of_day`), whether the species is in
  the dex's caught set (`holder.caught`, the port `battle::species_caught()`), base stats (`holder.base(STAT)`) and
  whether an item would transform it (`holder.transforms_with(ITEM)`); `recruit WHO BONUS rate N` adds to the
  recruit rate (`recruit_odds`' new input `rate_bonus`), `keep_item` keeps the Item action's item and an item's
  `on recruited` handler acts on the recruited record before it is placed. The Starter's Dusk and Care Orbs and its
  battle kinds use them (`apps/starter_battle`); fixture `tests/data/recruit_context`.
- **Every effect item excludable** ([Usage](docs/USAGE.md#exclusion-manifest)): the exclusion manifest's
  `effect_ops`, `effect_refs` and `effect_hooks` take every op (104), read (67) and hook (39) of the effect VM, read
  from `capsule/battle/effect.h`'s enums by `tools/usage_exclude.py` and `cmake/exclude.cmake` (no hand-written
  lists); `capsule/exclude_config.h` gains a constant per item and the arrays `kEffectOps` / `kEffectRefs` /
  `kEffectHooks`, which the new `capsule/battle/effect_cuts.h` reads (`op_cut()`, `ref_cut()`, `hook_kept()`): the
  VM's cases, the host's primitives and reads, the point handlers' reads and every hook dispatch site compile out
  what a game leaves out (a left-out VM op is a bad opcode, a primitive fails the run, a read gives 0, a hook is not
  dispatched). The suggestion lists every unused item; `CORE_EFFECT_OPS` names the ops nearly every program needs.
  The Starter's manifest now leaves out its 116 unused items: played headless it is 13 829 B (11.4 %) smaller;
  without effect lists every program is the same size as before. `tests/exclude_build` leaves out all 210.
- **Exclusion manifest** ([Usage](docs/USAGE.md#exclusion-manifest)): effect VM items a game's battle logic does
  not use can be compiled out: `effect_ops` (RecruitRate, TransformsWith, KeepItem), `effect_refs`
  (`encounter_method`, `map_kind`, `battle_kind`, `time_of_day`, `caught`, `base_stat`) and `effect_hooks`
  (`recruited`). The battle compiler records the reads and hooks (`effect.ref`, `effect.hook`) beside the ops, the
  build's suggestion lists the unused ones, the check and the battle compiler's new `--exclude` refuse an excluded
  one the logic uses, and a build with `CAPSULE_EXCLUDE` writes `capsule::exclude::kEffectOp*` / `kEffectRef*` /
  `kEffectHook*` for the battle module's cut points. Without them every program is the same as before (the
  Starter's text is byte for byte the same); the Starter played headless with its four unused items out is 791 B
  smaller. Other effect ops have no cut point yet.
- **Connectors**: the purity check also reads `importlib.import_module(...)` and `__import__(...)` with a literal
  name, and refuses a connector that loads `cffi` or Qt at run time (a computed name, or through another
  module), checked after it is imported and after each hook.

## 2026.12.28.1297

- **Connectors**: the `bestiary` and `area` attach points (the bestiary's own `"ext"` and each area's); the
  bestiary compiler takes them off, and `capsule_game()` rebuilds the bestiary when `tools/connectors.py` changes.
  `c.block()` also takes its fields as a mapping, so a field may be called `title` or `help`.
- **Connectors**: decimal fields (`c.number(min, max)`), free-form JSON fields (`c.json()`, checked by the
  connector's own hooks) and the `battle` attach point (`battle.json`'s own `"ext"`, for game-wide settings);
  the battle compiler takes that block off.
- **Bestiary** (`capsule/bestiary/bestiary.h`, `capsule.bestiary/1`, [Bestiary](docs/DATA_FORMATS.md#bestiary-d-45)):
  a game's entries with the parameters its manifest declares (numbers, texts, choices, flags, species, areas and
  lists; constant or kept per game in the save image's new Bestiary section), any number of dexes with their own
  numbering, and the habitat: the areas where each entry's species appears in the world's encounter tables, with
  their methods and conditions, then per-entry overrides. Compiler `tools/bestiary_compiler.py` (run by
  `capsule_game()` for a project's `"bestiary"`; the bestiary gives the dex its count); the Dex statement reads it
  (`dex param`, `dex area`, `dex number`); sandbox `apps/sandbox_bestiary`; the map sample carries the Starter's
  bestiary.
- **Connectors** (`tools/connectors.py`, [Connectors](docs/CONNECTORS.md)): plugins (API 3) add typed data blocks
  to the project, world, maps, cells, layers, battle entries and assets, check them with hooks and write code or
  data the game links. `capsule_game()` runs them before the other compilers; the map, battle and asset compilers
  take the blocks off at the attach points. Sample `samples/plugins/party_moods`.
- **Battle script machine** (`capsule/battle/vm.h`): bytecode banks with labels and references, a game-supplied
  command table, waits on the presentation, and the **controller channel** (`capsule/battle/controller.h`): the
  logic emits commands, the presentation runs and acknowledges them through exec flags. Bank writer and reader
  `tools/script_bank.py`; sandbox `apps/sandbox_battle_vm`.
- **Animation scripts** (`capsule/anim/`): a bank format with generic commands (sprites, tasks, backgrounds,
  sound, waits) and game commands from a game's tables, and the player that runs them frame by frame
  ([Animation scripts](docs/ANIM_SCRIPT.md)); bank tool `tools/anim_bank.py`; sandbox and viewer
  `apps/sandbox_anim`.
- **VM extension manifests** (`capsule.vm-ext/1`, [VM extensions](docs/VM_EXT.md)): a game's opcodes for the
  battle script machine and the animation player declared as data, either as aliases of generic steps or as named
  natives with a reason; dispatch tables, usage and exclusion records generated by `tools/vm_ext.py`, with checks.
- **Scene kit:** affine sprite animations (`capsule/screen/affine.h`), per-scanline register tables with an HBlank
  transfer on the GBA and the same result on every other target (`capsule/screen/scanline.h`,
  `video::set_line_effect()` and a second table written by the HBlank interrupt), palette blends by range and
  by tag (`capsule/screen/blend.h`, `palette::blend_range()`), sprites drawn from several pieces, sprites created
  and animated at once, reserved palette banks, per-layer mosaic, and the OBJ window applied per pixel on the
  software renderer.
- **Raw random draws** (`capsule/core/random_raw.h`): one draw reduced with a remainder or a mask, for games whose
  reference draws that way.
- **Upgrading older games** (`tools/migrate_project.py`, `tools/migrations/`,
  [Versions and projects from older releases](docs/DATA_FORMATS.md#versions-and-projects-from-older-releases)):
  a game made with an older release is brought to this release's formats file by file, with the originals copied to
  `upgrade-backups/` first. No format changed since 2026.10.31.1347, so there are no steps yet.
- **Field scripts** ([Scripts](docs/SCRIPTS.md)): many new statements. Encounters with several sides, spotters that
  approach together, battle setup and outcomes; party and creature queries, giving creatures and eggs, storage box
  queries; positioned and scrolling menus over lists, name slots, counters, game text buffers; pictures, a game's own
  screens, props and draw order; map layouts, animations, camera, darkness fades, groups of metatiles; waits for
  sound and weather; clock, plots, dex and statistics; warps to a remembered place; saving; `|=` and `&=`. A game
  links only the statements its scripts use.
- **Clock** (`capsule/core/clock.h`, `capsule/hal/rtc.h`): time of day, weekdays, seasons and waiting, from the
  cartridge's real-time clock (not yet tried on hardware), the computer's clock, or play time without one; declared
  by the world's `"clock"`.
- **Plots** (`capsule/plots/plots.h`): crops that grow on the clock, with watering and yields; the world's `"plots"`.
- **Dex and statistics** (`capsule/dex/dex.h`, `capsule/stats/stats.h`): seen and caught records and named counters
  the engine keeps and saves.
- **Inventory and records without battle data**: `capsule.inventory/1` and `capsule.record-layout/1` files, pockets
  that keep emptied slots or hold several stacks of an item, storage boxes that keep only a record's box part, and a
  storage size set by the project.
- **Field profile** (`capsule.field/1`): the overworld's frame as data: the order of its stages, step events, fades
  and warp phases, with the game's own hooks. Without one, a game runs in the order it did before.
- **Build reports** ([Usage](docs/USAGE.md)): what each game's build uses, GBA memory by owner with budgets checked at
  every link, and an exclusion manifest (`capsule.exclude/1`) that leaves unused modules out of the build.
- **Sprites**: tiles are taken from a shared heap as they are shown, sprites of the same colors share a palette bank,
  and more copies of a sprite can be drawn without a slot of their own.
- **Saves**: the image is format version 3 with sections for the clock, plots, statistics, the dex and the bestiary;
  version 2 images and older Bag sections still load, and a game can migrate its own block
  (`save::migrate_game_block()`).
- **GBA memory**: about 7.5 KB of main-loop state and 4 KB of audio code leave IWRAM, and `abort()` no longer links
  the C library's signal and file handling.
- **For a game's own C++**: rebuild the game, as `map::Warp` grew from 8 to 12 bytes and the bag's slots are kept in
  place. `gfx::sprites::kTilesPerSlot` is gone (tiles come from the shared heap), and code that names
  `save::kVersion`, `save::kMaxSections` or the Bag section's sizes sees new values.
- Fixed: Dreamcast static libraries are archived inside the KallistiOS environment.

## 2026.10.31.1347: first public release

The first public release of the engine, licensed under the Mozilla Public
License 2.0.

### Targets

- Game Boy Advance ROMs (devkitARM and libgba, with the engine's own
  register-level platform layer), desktop programs for Linux, Windows and
  macOS (SDL2, linked statically), a headless build for tests, a big-endian
  check, and Dreamcast builds (KallistiOS; source only in this release).
- Every target outside the GBA runs the same software model of the GBA's
  video hardware, so all of them show the same picture.
- CMake presets for every target, VS Code tasks, and a ROM size check
  against the cartridge size a game names.
- Games outside the engine (such as the toolkit's New game) build with the
  same presets through the cache list `CAPSULE_GAMES`
  ([Building a game](docs/BUILDING.md#building-a-game)).

### Systems

- Core: fixed-point and strong types, saturating values, little-endian data
  access, random streams with a replaceable generator, no heap and no
  floating point in engine code.
- Graphics: palettes with fades, backgrounds, sprites, the VRAM upload queue,
  windows and blending; text with code pages, fonts, text layers and the
  text box; screens and their transitions.
- Overworld: tile maps with up to four layers and an attribute layer,
  elevations, movement modes, encounters, map events, map objects with move
  routes, locations with name banners, warp transitions, field actions,
  darkness, flight points and escape points.
- Scripts: a compiled script language with flags, variables, map triggers
  and placeholders; the sequence player for titles, cutscenes and credits.
- Battle: data-driven battles (1 vs 1, 2 vs 2, 3 vs 3) with the game's own
  ruleset, formulas, pipelines and effect logic; creature records and their
  transfer; recruiting and storage boxes; the bag, item use and the save
  image; growth (transformations, forms, training values); AI.
- Audio: songs, instruments, samples and sound effects on the GBA's sound
  hardware, with an integer model of it on the desktop and in tests.
- Input: logical actions with a button map per target.

### Samples and tools

- The **Starter** sample (`samples/starter`): a complete neutral battle game
  with its own creatures, moves, rules and simple-shape art, which new games
  copy. Its battle program, Starter Battle, has an About page with the
  credits.
- Sandboxes and test apps for every module, including the Map Sandbox.
- Starter Battle and the Map Sandbox are also sample projects (`sample.json`
  in their folders): the toolkit copies one into a folder of the user's as a
  game of its own, with its own copy of the Starter data, which builds with
  `CAPSULE_GAMES` ([Sample projects](docs/APPS.md#sample-projects)). A test
  keeps them copyable.
- Asset, map, script, battle, audio and sequence compilers in Python, and the
  battle bench for scripted battle scenarios.

### Documentation and checks

- The documentation is split into topic pages under `docs/`, indexed from the
  README.
- CI on every push: principles, style, code map, Doxygen, headless tests,
  Linux (GCC and Clang), macOS universal, Windows (MinGW-w64), big-endian,
  GBA and Dreamcast.
- `LICENSE` (MPL-2.0) and `THIRD_PARTY_NOTICES.md` with the notices of every
  part a build links.
