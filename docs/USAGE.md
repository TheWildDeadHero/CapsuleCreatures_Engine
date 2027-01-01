# Usage reports

Every game build records what it uses: the compilers write **usage records**, one build step merges them into the
game's **usage report**, and a GBA link can be compared against the report to find code that is linked but that
nothing in the game's data uses. From the report and the game's own object files, the build writes the game's
**exclusion manifest** (`capsule.exclude/1`, D-36 §5, below) and checks the one the game keeps.

Nothing here changes what a game builds: the generated sources are the same with and without the records.

## In the build folder

| File | What it is |
|---|---|
| `usage/<game>/<compiler>.json` | one record per compiler run (`capsule.usage/1`), or per VM bank (`capsule.vm-usage/1`) |
| `usage/<game>.json` | the merged report (`capsule.usage-report/1`), target `capsule_<game>_usage` (part of the default build) |
| `capsule_<game>.map`, `capsule_<game>.nm` | GBA only: the linker map and the sized symbol listing beside the ROM |
| `usage/<game>.memory.json` | GBA only: the program's memory by owner (`capsule.usage-memory/1`), written at every link |
| `usage/<game>.exclude.json` | what the game can exclude (`capsule.exclude/1`), written after the report |
| `usage/<game>.exclude-check.txt` | the findings of the game's own manifest's check, when its project names one |

`capsule_game()` passes `--usage` to every compiler it runs and merges the records at the end of the calling folder,
so a caller that compiles more for a game after `capsule_game()` (its audio table, its VM banks) adds its records with
`capsule_usage_add(capsule_<game> <record>...)`. `capsule_usage_dir(<var> <game>)` gives the records' folder.
`capsule_script_bank()`, `capsule_anim_bank()`, `capsule_audio_table()` and `capsule_sequence()` take `USAGE <record>`.

## What each compiler records

| Compiler | Categories |
|---|---|
| `script_compiler.py` | `script.op` (opcodes emitted), `script.native` (natives called), `route.op` (move routes' steps) |
| `asset_compiler.py` | `asset.kind` (assets per kind) |
| `map_compiler.py` | `map.map`, `map.event` (event kinds), `map.object` (objects, pages, routes), `map.encounter` (methods), `map.feature` (tile animations, doors, step hooks, override sets, dark maps, vehicle classes, locations, draw order), `route.op` |
| `sequence_compiler.py` | `seq.op` |
| `audio_compiler.py` | `audio.kind` (manifest sections), `audio.voice` (voice kinds), `audio.command` (song commands) |
| `battle_compiler.py` | `battle.feature` (types, moves, species, items, formats, parties, ... and the sections present), `effect.op` (effect program instructions), `effect.ref` (the reads programs and point handlers make: `map_kind`, `hp`, ...), `effect.hook` (the hooks owners handle: `recruited`, `switch_in`, ...) |
| `bestiary_compiler.py` | `bestiary.feature` (entries, dexes, areas, the parameters by storage and kind, the functions), `bestiary.bytes` (rom, ram, save) |
| `script_bank.py`, `anim_bank.py` | their `capsule.vm-usage/1` records, merged as `vm.<vm>` (`vm.<vm>.<table>`) |

The route steps and effect instructions are counted by the shared compilers themselves (`usage.note()`), so every
compiler that runs them (scripts, maps, battle data) records them without code of its own.

## The report

```json
{"schema": "capsule.usage-report/1", "game": "starter_battle", "platform": "gba",
 "records": [{"file": "battle.json", "source": "battle"}, ...],
 "libraries": ["battle_kit", "test_kit"], "hal": ["src/hal/gba/hal_gba.cpp", ...],
 "modules": {"battle": {"used": true, "by": ["battle.feature", "effect.op"]}, "seq": {"used": false, "by": []}, ...},
 "used": {"effect.op": {"push": 40, ...}, ...}}
```

`modules` has one entry per folder of `src/`. A module is used when some category (or a single entry, such as the
script op `ItemGive` for the inventory) names it; `core`, `hal`, `gfx` and `input` always are. The mapping is
`CATEGORY_MODULES` and `NAME_MODULES` in `tools/usage.py`.

A game's own C++ that calls an engine module directly (a sandbox's scene code, a battle kit) is not seen by any
compiler: such a module shows as unused in the report and as linked in the comparison below. That is what the
comparison is for.

## Commands

    python3 tools/usage.py show build/usage/<game>.json [--json]
    python3 tools/usage.py linkmap build/usage/<game>.json capsule_<game>.nm [--json] [--out cmp.json]
    python3 tools/usage.py merge RECORD... --game NAME --out REPORT [--platform P] [--libraries L...] [--hal SRC...]

`linkmap` takes the linker map or the `.nm` listing. It sums the bytes each module links, by the symbols' mangled
namespaces (`capsule::<module>::`), and lists the modules that link code while the report says nothing uses them,
largest first (`capsule.usage-linkmap/1`). Prefer the `.nm` listing: with link-time optimization (the release builds)
the map keeps only global symbols, so most code there falls back to the merged objects it came from.

The studio has the same as `capsule-studio usage REPORT [--link FILE] [--json]`.

## GBA memory by owner

    python3 tools/usage.py memory capsule_<game>.nm [--project reference/project.json] [--stack-reserve BYTES]
                                  [--game NAME] [--out FILE] [--json] [--check] [--demangler arm-none-eabi-c++filt]

`memory` reads the sized symbol listing and sums each **owner**'s bytes in four columns: IWRAM code, IWRAM data,
EWRAM and ROM. An owner is a symbol's first two namespaces from its mangled name (`capsule::audio`, `pocket::battle`,
a game's own namespace); the engine's namespaces of another module count as that module (`capsule::rng` is
`capsule::core`), a linker veneer counts as its target's, and names outside every namespace (C code, the C library,
code in the global anonymous namespace) are `(global)`. The regions' totals come from the linker's `__iheap_start`
and `__sbss_end__` when the listing has them.

The checks: IWRAM (code and data) against 32 KB less the stack reserve, EWRAM against 256 KB, then the game's
budgets, the `"memory_budgets"` object of its `"build"` settings (`tools/build_settings.py`):

```json
"build": {"memory_budgets": {"iwram": 30720, "ewram": 262144,
                             "owners": {"capsule::audio": {"iwram_code": 16384},
                                        "pocket": {"ewram": 32768}}}}
```

Regions: `iwram` (code and data), `iwram_code`, `iwram_data`, `ewram`. An owner budget may name a namespace at any
depth and covers every symbol below it; `(global)` covers what is in no namespace. Each failed check names the owners that hold the most of its region and their
largest symbols (demangled with `--demangler`). `--check` exits 1 when one fails.

**At every GBA link.** `capsule_game()` links GBA programs through `tools/gba_link.py` (the target's linker
launcher). After a link that succeeds it prints the table and writes `usage/<game>.memory.json`; with
`CAPSULE_GBA_MEMORY_CHECKS` on, a passed budget fails the build and removes the program, so the next build links and
checks it again. When the link fails because the program does not fit, the launcher links once more beside it,
without `cmake/gba_memory.ld` and with `--noinhibit-exec`, into `capsule_<game>.does_not_fit.elf` (and its `.map`),
prints that program's table with the largest contributors and exits with the first link's failure. That program is
for measuring only; no ROM is made from it.

## Exclusion manifest

A game names the engine parts it does not build in `capsule.exclude/1`, kept in its repository and reviewed like any
manifest. Its project names it:

```json
{"schema": "capsule.project/1", "name": "starter_battle", "exclude": "reference/exclude.json", ...}
```

```json
{"schema": "capsule.exclude/1", "game": "starter_battle", "generated_from": "usage/starter_battle.json",
 "modules": [{"name": "seq", "reason": "no compiler records it; the game's code does not call it"}],
 "script_ops": [{"name": "Nursery", "reason": "no script emits it"}],
 "effect_ops": [{"name": "TransformsWith", "reason": "no effect program uses it"}],
 "effect_refs": [{"name": "map_kind", "reason": "no effect program uses it"}],
 "effect_hooks": [{"name": "hatch", "reason": "no effect program uses it"}]}
```

**Items:** engine `modules` (only those `EXCLUDABLE_MODULES` in `tools/usage_exclude.py` lists: `combine`, `growth`,
`monster`, `seq`, `storage`), the script VM's generic `script_ops` (`src/script/script_vm.json`) and (D-52, D-53)
the effect VM's items, `EFFECT_LISTS` there: **every** op, read and hook, in the effect compiler's spelling. The lists
are not written by hand: `tools/usage_exclude.py` and `cmake/exclude.cmake` both read the `Op`, `Ref` and `Hook` enums
of `include/capsule/battle/effect.h` (ops as the enum spells them, `Damage`; reads and hooks in snake_case, `map_kind`,
`switch_in`), and `tests/test_usage_exclude.py` checks they are the effect compiler's tables, that CMake reads the
same, and that every item has a cut point.

| List | Items | Cut point (`include/capsule/battle/effect_cuts.h`: `op_cut()`, `ref_cut()`, `hook_kept()`) |
|---|---|---|
| `effect_ops` | the 104 `Op` entries (`End`, `Push8`, ..., `Damage`, ..., `KeepItem`) | the VM's case for it (`src/battle/effect_vm.cpp` execute(), binary(), the primitive's decode and result) and the host's (`src/battle/effect_host.cpp` host_action(), battler_action()): a left-out VM op is a bad opcode (`Fault::BadOpcode`), a left-out primitive fails the run, and the code only it calls (`hit_once()`, `switch_out()`, `recruit_battler()`, ...) is not linked |
| `effect_refs` | the 67 `Ref` entries (`hp`, ..., `base_stat`) | the VM's own reads (the context registers), the host's (`battler_read()`, `context_read()`, `condition_read()`, host_get(), host_set(), the timed field effects) and the point handlers' (point_get()): a left-out read gives 0 and a write is dropped; `move_field` has no code in any build (it reads 0) |
| `effect_hooks` | the 39 `Hook` entries (`switch_in`, ..., `recruited`) | every place the engine dispatches it (`src/battle/*.cpp`, `src/combine/combine.cpp`, `src/inventory/use.cpp`): nothing is dispatched, as for an owner with no handler |

Where ops share one body (`Load` / `Store`, `Get` / `Set`, `RoleGet` / `RoleSet`, the jumps, `ForEach` / `Next`, the
two-operand arithmetic and comparisons, `Block` / `Text`) the body drops when all of them are out; with one of a pair
out only the other's code stays, and a left-out one among kept ones runs the shared body or gives 0 (no program has
it: the battle compiler refuses data that uses it). **Core ops:** `CORE_EFFECT_OPS` (`End`, `Push8`, `Push16`,
`Load`, `Store`, `Jmp`, `Jz`, `Get`) are in nearly every program (`End` closes each one): they are excludable like
the rest, which only a game without effect logic does; the studio marks them. Each item has a name and a reason. A
missing file excludes nothing.

**Generated, then reviewed.** After a game's report is merged, the build writes `usage/<game>.exclude.json`: every
excludable module that no record names **and that none of the game's own object files references** (their undefined
symbols, by mangled namespace; this is how a game's C++ that calls an engine module directly is seen, which no
compiler records), every script op its scripts do not emit (none for a game without scripts), and every effect
item its battle data's logic does not use (`effect.op`, `effect.ref` and `effect.hook` of the battle
compiler's record; none for a game without battle data). Copy it to the game's manifest, or take the lines you
want, and review the diff.

    python3 tools/usage.py exclude build/usage/<game>.json [--objects OBJ...] [--nm NM] [--out FILE]
    python3 tools/usage.py exclude-check MANIFEST build/usage/<game>.json [--objects OBJ...] [--nm NM] [--out FILE]

**Checked at every build** of a game whose project names a manifest (`usage/<game>.exclude-check.txt`):

| Finding | Level |
|---|---|
| an excluded module a record names or one of the game's objects references (the object and its first symbol) | error |
| an excluded script op the scripts emit (the script compiler's `--exclude` reports it at the statement first) | error |
| an excluded effect item the battle data's logic uses (the battle compiler's `--exclude` refuses the data first, naming it) | error |
| an effect item the effect VM does not have (CMake warns too and ignores it) | warning (a stale exclusion) |
| a module that cannot be excluded, an item listed twice | error |
| a module or op this engine does not have | warning (a stale exclusion) |
| an object file the nm cannot read (Xcode's nm refuses LTO bitcode in a universal file): its references are not seen | warning |
| an excludable item nothing uses that the manifest does not exclude | note (a suggestion) |

`capsule_game()` reads the game target's objects; a game that links a library of its own code adds it with
`capsule_usage_objects(capsule_<game> $<TARGET_FILE:lib>)`. The nm is the compiler's `gcc-nm` when it has one (it
reads link-time optimized objects), else `CMAKE_NM`.

**Compiling out (step 3B).** A parent build that builds one game sets `CAPSULE_EXCLUDE` to that game's manifest
before `add_subdirectory()` of the engine (an importer building one game does this). The engine library
then leaves out every excluded module's sources (`src/<module>/`, `cmake/exclude.cmake`), and the always-compiled code
that reaches them reads `capsule/exclude_config.h` (generated: `capsule::exclude::kSeq`, `kStorage`, ...) with
`if constexpr`:

| Cut point | With the module left out |
|---|---|
| the save codec's boxes section (`src/save/save.cpp`) | an empty storage: the bytes of a game without boxes |
| the overworld's location preview (`src/overworld/overworld.cpp`) | no preview plays |
| the party role port (`src/script/script_port_hal.cpp`) | a role reads 0, a write is dropped |
| the save codec's nursery section (`src/save/save.cpp`) | an empty nursery: the bytes of a game without one |
| the library's default script dispatch | written by `tools/script_vm.py dispatch --exclude` without the manifest's script ops (a game's own table, from its scripts, takes its place at link as before) |
| the effect VM's items (above) | `capsule::exclude::kEffectOpDamage`, `kEffectRefMapKind`, `kEffectHookRecruited`, ... (one per item, from the enums) and the arrays `kEffectOps`, `kEffectRefs`, `kEffectHooks` in enum order, read through `capsule/battle/effect_cuts.h` (which checks their length against the enums): their code is not built |

Without `CAPSULE_EXCLUDE` every constant is false, the cut points compile to the code they replaced, and the library
is the whole engine. The library serves one game:
`capsule_game()` refuses a game whose `"exclude"` is not that manifest. A link that still needs a left-out module
fails with an undefined reference in its namespace (`capsule::seq::...`): the game's code calls it where no record or
object scan saw it, or the engine has a new reference that needs a cut point. The ctest `exclude_build` (headless
builds) builds `tests/exclude_build` with all five modules and every effect item out (all 210: every cut point
compiles with its constant on): a game, and a program on the default dispatch.

**What it saves** (measured 2026-12-29 on a headless MinSizeRel x86-64 build of a game that plays the Starter's
battle data under the AI, every pair of its rival parties in each format with three seeds, with `seq` excluded):

| Manifest | Text | Saved |
|---|---|---|
| no effect lists (before D-52, and now) | 121 669 B | - |
| D-52: the four items it could exclude (`TransformsWith`, `encounter_method`, `map_kind`, `caught`) | 120 909 B (D-53: 120 905 B) | 760 B |
| D-53: every item the Starter's logic does not use (45 ops, 49 reads, 22 hooks: `apps/starter_battle/reference/exclude.json`) | 107 840 B | 13 829 B (11.4 %) |

Every build plays the same battles (the same events, hash compared). Without effect lists the program is the same
size as before D-53 (one store in `context_read()` is scheduled differently). GBA builds use the same header and plain
`if constexpr` (no exceptions, RTTI or heap) and are not measured yet.
