# One build for every platform (P-8):
#   desktop    SDL2 HAL on Linux, macOS and Windows (MinGW-w64), plus the tests
#              (presets desktop-* on Linux/macOS, windows-* on Windows)
#   headless   engine core + tests on the software video model, no SDL and no
#              apps; for CI and cross-compiled big-endian checks (P-19)
#              (preset headless, big-endian-check)
#   gba        devkitARM + libgba ROMs, selected by cmake/toolchains/gba-devkitarm.cmake
#              (presets gba-debug / gba-release)
#   dreamcast  KallistiOS ELF + selfboot CDI, selected by cmake/toolchains/dreamcast-kos.cmake
#              (presets dc-debug / dc-release)
cmake_minimum_required(VERSION 3.24)

# macOS: universal binaries (Apple silicon + Intel) by default, runnable back to
# macOS 10.15. Must be set before project(); a -D on the command line wins.
# Ignored for the GBA toolchain (its CMAKE_SYSTEM_NAME is Generic).
if(CMAKE_HOST_APPLE)
   set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "macOS architectures to build")
   set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "Minimum macOS version")
endif()

project(capsule_engine LANGUAGES C CXX)

# The engine checkout (this file's folder). Every engine path below is built from it, so the engine also works as a
# subproject (add_subdirectory) of another repository: the reference-ruleset repo or a game's tree.
set(CAPSULE_ROOT ${CMAKE_CURRENT_SOURCE_DIR})
# The engine's own tests, test apps and sample apps; off when the engine is a subproject.
option(CAPSULE_ENGINE_TESTS "Build the engine's own tests and apps" ${PROJECT_IS_TOP_LEVEL})

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT DEFINED CAPSULE_PLATFORM)
   set(CAPSULE_PLATFORM desktop)
endif()
set(CAPSULE_PLATFORMS desktop headless gba dreamcast)
if(NOT CAPSULE_PLATFORM IN_LIST CAPSULE_PLATFORMS)
   message(FATAL_ERROR "CAPSULE_PLATFORM must be one of ${CAPSULE_PLATFORMS}, got '${CAPSULE_PLATFORM}'")
endif()
message(STATUS "Capsule platform: ${CAPSULE_PLATFORM}")
option(CAPSULE_TEST_APPS "Build the per-system test apps (apps/test_*)" ON)
# The GBA cartridge's save medium: 64 KB flash (default) or 32 KB SRAM (the save image's budget follows it:
# tools/save_layout.py --platform gba_sram, capsule::save::kSaveBudget, src/hal/gba/save_gba.cpp).
option(CAPSULE_GBA_SAVE_SRAM "GBA: save to the cartridge's 32 KB SRAM instead of its 64 KB flash" OFF)
# Every GBA link fails when EWRAM (.ewram + .sbss) passes 256 KB or IWRAM leaves less stack than this
# below __sp_usr (cmake/gba_memory.ld), and prints both regions' use (cmake/gba_memory_report.cmake). The stack holds
# the deepest call chain plus what the interrupt handlers push (they switch to their own 160 B stack first).
set(CAPSULE_GBA_STACK_RESERVE 2048 CACHE STRING "GBA: bytes of IWRAM the link keeps free for the user stack")
# OFF only to measure a program that does not fit (the report then says by how much); never for a ROM that runs.
option(CAPSULE_GBA_MEMORY_CHECKS "GBA: fail the link past EWRAM's end or below the stack reserve" ON)
# Every ROM is checked against its game's cartridge target, "rom": {"cart_mb": 8 | 16 | 32} in project.json
# (cmake/gba_rom_size.cmake); a game that names none gets the GBA's whole ROM window.
set(CAPSULE_GBA_ROM_WINDOW_MB 32)
# On Windows a desktop game is a GUI program (no console window) in every build type but Debug; it still writes
# its log lines to the console it was started from (src/hal/sdl2/hal_sdl2.cpp). ON keeps a console window always.
option(CAPSULE_WINDOWS_CONSOLE "Windows: desktop games open a console window in every build type" OFF)

# API reference: `cmake --build --preset <any> --target docs` writes
# build/docs/html/index.html. Doxyfile fails on any undocumented item, which
# is the project's documentation rule (README, "Conventions").
find_package(Doxygen 1.9.8 QUIET)
if(DOXYGEN_FOUND)
   add_custom_target(docs
      COMMAND Doxygen::doxygen ${CAPSULE_ROOT}/Doxyfile
      WORKING_DIRECTORY ${CAPSULE_ROOT}
      COMMENT "Building the API reference (build/docs/html)"
      VERBATIM)
endif()

# The engine's generators and checks are Python 3.10 or later (3.10 type syntax at import). GLOBAL: the imported
# Python3::Interpreter target the engine's functions run is visible in a parent repository's directories too (the
# engine as a subproject); Python3_EXECUTABLE goes to the parent with the other variables (end of this file).
find_package(Python3 3.10 COMPONENTS Interpreter GLOBAL)
if(NOT Python3_Interpreter_FOUND)
   message(FATAL_ERROR "CapsuleCreatures needs Python 3.10 or later for its build tools, and CMake found none. "
                       "Install it (the toolkit's ./setup does), or name it with -DPython3_EXECUTABLE=<path>.")
endif()
# The build host's Python runs the tools and the Python tests; a cross build's emulator (big-endian-check: qemu)
# runs only the built programs, never that interpreter.
set_property(TARGET Python3::Interpreter PROPERTY CROSSCOMPILING_EMULATOR "")
if(CAPSULE_PLATFORM STREQUAL "desktop")
   if(WIN32 AND NOT MINGW)
      message(FATAL_ERROR "Windows builds use MinGW-w64 (GCC). Use the windows-* presets from an MSYS2 UCRT64 shell.")
   endif()
   include(cmake/sdl2.cmake)   # pinned SDL2, built static with the project
endif()

# P-8 / P-10: no RTTI, no exceptions, dead code stripped. The engine is
# single-threaded (the GBA has no threads; the host HALs run one loop), so
# function-local statics need no guard: -fno-threadsafe-statics drops the
# __cxa_guard calls (the GBA toolchain file sets it too).
add_library(capsule_options INTERFACE)
# C++20 for everything built with the engine's options, in a parent repository's directories too (the battle data
# libraries and modules of cmake/capsule_battle.cmake link these options, not capsule_engine).
target_compile_features(capsule_options INTERFACE cxx_std_20)
target_compile_options(capsule_options INTERFACE
   -Wall -Wextra -Wpedantic -Wshadow
   -fno-rtti -fno-exceptions
   $<$<COMPILE_LANGUAGE:CXX>:-fno-threadsafe-statics>
   -ffunction-sections -fdata-sections
   # Assert messages show repo-relative paths, not the build machine's.
   -fmacro-prefix-map=${CAPSULE_ROOT}/=)
if(CAPSULE_PLATFORM STREQUAL "gba" AND CAPSULE_GBA_SAVE_SRAM)
   target_compile_definitions(capsule_options INTERFACE CAPSULE_SAVE_SRAM)
endif()
# Dead-code stripping: Apple's linker spells it -dead_strip.
target_link_options(capsule_options INTERFACE
   $<IF:$<PLATFORM_ID:Darwin>,LINKER:-dead_strip,LINKER:--gc-sections>)
# MinGW: link the C++ runtime and pthreads statically, so executables run
# without MinGW DLLs next to them.
if(MINGW)
   target_link_options(capsule_options INTERFACE -static)
endif()
if(CAPSULE_PLATFORM STREQUAL "gba")
   set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)   # P-10: LTO on every GBA build
endif()

# Runtime build settings (A-2, A-5). Each game sets them in the "build" object
# of its reference/project.json (tools/build_settings.py checks them; the
# studio edits them). A non-empty cache variable overrides every game's value.
# Pairs: project.json key, cache variable.
set(CAPSULE_BUILD_SETTINGS
   vram_must_land_slots CAPSULE_VRAM_MUST_LAND_SLOTS
   vram_streaming_slots CAPSULE_VRAM_STREAMING_SLOTS
   vram_budget_cycles   CAPSULE_VRAM_BUDGET_CYCLES
   gba_waitcnt          CAPSULE_GBA_WAITCNT
   screen_arena_bytes   CAPSULE_SCREEN_ARENA_BYTES)
set(CAPSULE_VRAM_MUST_LAND_SLOTS "" CACHE STRING "VRAM queue: must-land slots for every game (power of two; default 32)")
set(CAPSULE_VRAM_STREAMING_SLOTS "" CACHE STRING "VRAM queue: streaming slots for every game (power of two; default 64)")
set(CAPSULE_VRAM_BUDGET_CYCLES "" CACHE STRING "VRAM queue: cycles per VBlank for every game (default 83776 - 16384)")
set(CAPSULE_GBA_WAITCNT "" CACHE STRING "GBA: WAITCNT for every game (default 0x4014: prefetch, ROM 3/1)")
set(CAPSULE_SCREEN_ARENA_BYTES "" CACHE STRING "Screens: bytes of the screen arena for every game (default 32768)")
# D-36 package 3: CAPSULE_EXCLUDE, the modules this build folder's library leaves out (capsule/exclude_config.h)
include(cmake/exclude.cmake)
# Cache overrides as tools/build_settings.py --set arguments, and as compile
# definitions for the tests that build the queue themselves.
set(CAPSULE_BUILD_SETTING_ARGS)
set(CAPSULE_BUILD_SETTING_TEST_DEFS)
set(_pairs ${CAPSULE_BUILD_SETTINGS})
while(_pairs)
   list(POP_FRONT _pairs _key _var)
   if(NOT "${${_var}}" STREQUAL "")
      list(APPEND CAPSULE_BUILD_SETTING_ARGS --set ${_key}=${${_var}})
      list(APPEND CAPSULE_BUILD_SETTING_TEST_DEFS ${_var}=${${_var}})
   endif()
endwhile()
if(CAPSULE_PLATFORM STREQUAL "gba")
   target_compile_definitions(capsule_options INTERFACE CAPSULE_PLATFORM_GBA=1)
endif()

# Text (C-2): every compiler that writes text encodes it with
# tools/text_encoder.py and a code page; without one, the engine's ASCII page.
set(CAPSULE_TEXT_DEPENDS ${CAPSULE_ROOT}/tools/text_encoder.py ${CAPSULE_ROOT}/assets/text/ascii.codepage.json)
# The compilers that read records with attach points take the connector blocks off with tools/connectors.py (D-10
# section 4); every compiler step lists CAPSULE_TEXT_DEPENDS, so it reruns when that module changes too.
list(APPEND CAPSULE_TEXT_DEPENDS ${CAPSULE_ROOT}/tools/connectors.py)

# P-1: the default font is compiled from its asset at build time.
set(CAPSULE_GENERATED_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)
add_custom_command(
   OUTPUT  ${CAPSULE_GENERATED_DIR}/default_font.cpp
   COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/font_compiler.py
         ${CAPSULE_ROOT}/assets/fonts/default_8x8.txt
         ${CAPSULE_GENERATED_DIR}/default_font.cpp kDefaultFont
   DEPENDS ${CAPSULE_ROOT}/tools/font_compiler.py ${CAPSULE_TEXT_DEPENDS}
         ${CAPSULE_ROOT}/assets/fonts/default_8x8.txt
   COMMENT "Compiling default font")

# B-11: each build compiles its own input target.
function(capsule_input_map target symbol out)
   add_custom_command(
      OUTPUT  ${out}
      COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/input_compiler.py
            ${CAPSULE_ROOT}/assets/input/default_input.json ${target} ${out} ${symbol}
      DEPENDS ${CAPSULE_ROOT}/tools/input_compiler.py
            ${CAPSULE_ROOT}/assets/input/default_input.json
      COMMENT "Compiling input map (${target}) as ${symbol}")
endfunction()
if(CAPSULE_PLATFORM STREQUAL "gba")
   capsule_input_map(gba kInputMap ${CAPSULE_GENERATED_DIR}/input_map.cpp)
elseif(CAPSULE_PLATFORM STREQUAL "dreamcast")
   capsule_input_map(dreamcast kInputMap ${CAPSULE_GENERATED_DIR}/input_map.cpp)
else()
   capsule_input_map(snes_layout kInputMap ${CAPSULE_GENERATED_DIR}/input_map.cpp)
endif()

# Sequence manifests (title flows, cutscenes, credits) compile to ROM tables.
# capsule_sequence(<manifest> <symbol> <out> [<code page>] [USAGE <record>]): the code page checks text on bg3;
# USAGE writes the sequence's usage record (tools/usage.py).
function(capsule_sequence manifest symbol out)
   cmake_parse_arguments(PARSE_ARGV 3 arg "" "USAGE" "")
   set(page_args)
   set(page_depends)
   if(arg_UNPARSED_ARGUMENTS)
      list(GET arg_UNPARSED_ARGUMENTS 0 page)
      set(page_args --code-page ${page})
      set(page_depends ${page})
   endif()
   set(outputs ${out})
   set(usage_args)
   if(arg_USAGE)
      list(APPEND outputs ${arg_USAGE})
      set(usage_args --usage ${arg_USAGE})
   endif()
   add_custom_command(
      OUTPUT  ${outputs}
      COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/sequence_compiler.py
            ${manifest} ${out} --symbol ${symbol} ${page_args} ${usage_args}
      DEPENDS ${CAPSULE_ROOT}/tools/sequence_compiler.py ${CAPSULE_ROOT}/tools/usage.py ${CAPSULE_TEXT_DEPENDS}
            ${manifest} ${page_depends}
      COMMENT "Compiling sequence ${manifest} as ${symbol}")
endfunction()

# Test manifests (tests/data/sequences): used by the sequence tests and the
# sequence test app. <name>.json -> generated/seq_<name>.inc, symbol kSeq<Name>.
set(CAPSULE_TEST_SEQUENCES title_timeout title_song_end credits_map credits_showcase cutscene)
set(CAPSULE_TEST_SEQUENCE_INCS)
foreach(name ${CAPSULE_TEST_SEQUENCES})
   string(REPLACE "_" ";" parts ${name})
   set(symbol kSeq)
   foreach(part ${parts})
      string(SUBSTRING ${part} 0 1 first)
      string(SUBSTRING ${part} 1 -1 rest)
      string(TOUPPER ${first} first)
      string(APPEND symbol ${first}${rest})
   endforeach()
   capsule_sequence(${CAPSULE_ROOT}/tests/data/sequences/${name}.json ${symbol}
                    ${CAPSULE_GENERATED_DIR}/seq_${name}.inc)
   list(APPEND CAPSULE_TEST_SEQUENCE_INCS ${CAPSULE_GENERATED_DIR}/seq_${name}.inc)
endforeach()

# Per-subsystem fragments (cmake/parts): the source lists a package owns, so
# that package edits its fragment instead of this file.
include(cmake/parts/rng.cmake)      # CAPSULE_RNG_SOURCES, CAPSULE_TEST_RNG_SOURCES
include(cmake/parts/battle.cmake)   # CAPSULE_BATTLE_SOURCES, CAPSULE_BATTLE_COMPILER_DEPENDS
include(cmake/parts/inventory.cmake)   # CAPSULE_INVENTORY_SOURCES (bag, item use, save image)
include(cmake/parts/growth.cmake)   # CAPSULE_GROWTH_SOURCES, capsule_growth_defaults()
include(cmake/parts/overworld.cmake)   # CAPSULE_OVERWORLD_SOURCES (the runner and its default field profile)
include(cmake/capsule_battle.cmake)  # capsule_battle_data(), capsule_battle_library(), capsule_battle_test()

# Engine core + this platform's HAL.
add_library(capsule_engine STATIC
   src/asset/asset.cpp
   src/asset/asset_table_empty.cpp
   ${CAPSULE_BATTLE_SOURCES}
   ${CAPSULE_INVENTORY_SOURCES}
   ${CAPSULE_GROWTH_SOURCES}
   src/battle/battle_empty.cpp
   src/battle/layout_empty.cpp
   src/battle/encounter_lead.cpp
   src/battle/field_actions.cpp
   src/battle/step_effects.cpp
   src/battle/presenter_view.cpp
   # D-51: effect `holder.caught` over the dex's caught set (the bestiary's entries)
   src/battle/caught_dex.cpp
   # D-52: the battle's research events raise the bestiary's research counters
   src/battle/research_dex.cpp
   ${CAPSULE_RNG_SOURCES}
   src/encounter/encounter.cpp
   src/field/doors.cpp
   src/field/field.cpp
   src/field/field_game_default.cpp
   src/field/field_route_default.cpp
   src/field/field_spot_default.cpp
   src/field/field_props.cpp
   src/gfx/background.cpp
   src/gfx/palette.cpp
   src/gfx/sprites.cpp
   src/hal/common/seed.cpp
   src/input/input.cpp
   src/map/map.cpp
   src/map/world_empty.cpp
   src/monster/monster.cpp
   ${CAPSULE_OVERWORLD_SOURCES}
   src/overworld/locations_empty.cpp
   src/script/script.cpp
   src/script/script_dispatch_all.cpp
   src/script/script_battle_none.cpp
   src/script/field_effects.cpp
   src/script/field_actions.cpp
   src/script/step_effects.cpp
   src/script/script_empty.cpp
   src/script/script_game_default.cpp
   src/script/script_port_defaults.cpp
   src/script/script_counter.cpp
   src/script/script_party.cpp
   src/script/script_party_find.cpp
   src/script/script_boxes_find.cpp
   # M6a K1: the clocks (capsule/core/clock.h) and the script Clock statements over them
   src/core/clock.cpp
   src/script/script_clock.cpp
   src/hal/common/rtc_calendar.cpp
   # M6a K2: the plots (capsule/plots/plots.h) and the script Plot statements over them
   src/plots/plots.cpp
   src/script/script_plot.cpp
   # D-36 §3.1 G3: the Dex statement's port over the engine's records (capsule/dex/dex.h)
   src/script/script_dex.cpp
   src/script/script_party_stash.cpp
   src/script/script_party_stash_buffer.cpp
   src/script/script_port_hal.cpp
   src/text/font.cpp
   src/text/print.cpp
   src/text/text_layer.cpp
   src/text/window.cpp
   src/seq/sequence.cpp
   src/seq/sequence_port_hal.cpp
   src/seq/sequence_game_default.cpp
   ${CAPSULE_GENERATED_DIR}/default_font.cpp
   ${CAPSULE_GENERATED_DIR}/input_map.cpp)
target_include_directories(capsule_engine PUBLIC include)
target_link_libraries(capsule_engine PUBLIC capsule_options)
# The engine's headers are C++20 (consteval, ...): every target that links the engine, a parent repository's
# games included, compiles as C++20 or later.
target_compile_features(capsule_engine PUBLIC cxx_std_20)

if(CAPSULE_PLATFORM STREQUAL "gba")
   add_library(libgba STATIC IMPORTED GLOBAL)   # global: games of a parent repository link it too
   set_target_properties(libgba PROPERTIES IMPORTED_LOCATION ${LIBGBA}/lib/libgba.a)
   target_include_directories(libgba SYSTEM INTERFACE ${LIBGBA}/include)
   target_link_libraries(capsule_engine PUBLIC libgba)
   target_sources(capsule_engine PRIVATE src/hal/gba/save_gba.cpp)   # the cartridge's flash (or SRAM)
   target_sources(capsule_engine PRIVATE src/hal/gba/rtc_gba.cpp)    # M6a K1: the cartridge's real-time clock
else()
   # Every other platform runs the software GBA video model (src/hal/soft).
   target_sources(capsule_engine PRIVATE src/hal/soft/soft_video.cpp)
   # The save medium in RAM, the default a desktop game's file backend (CAPSULE_RUNTIME_SOURCES) replaces
   target_sources(capsule_engine PRIVATE src/hal/common/save_memory.cpp)
   if(CAPSULE_PLATFORM STREQUAL "desktop")
      target_sources(capsule_engine PRIVATE src/hal/sdl2/hal_sdl2.cpp src/hal/common/rtc_host.cpp)
      target_link_libraries(capsule_engine PRIVATE SDL2::SDL2-static)
   elseif(CAPSULE_PLATFORM STREQUAL "dreamcast")
      target_sources(capsule_engine PRIVATE src/hal/dc/hal_dc.cpp src/hal/common/rtc_host.cpp)
   else()
      target_sources(capsule_engine PRIVATE src/hal/headless/hal_headless.cpp src/hal/headless/rtc_headless.cpp)
   endif()
endif()
# The sources that read build settings are compiled per game, with that game's
# settings (capsule_game()). Headless builds no games: the library has them.
# Absolute, so a parent repository's games compile them too (capsule_game() runs in the caller's directory).
set(CAPSULE_RUNTIME_SOURCES ${CAPSULE_ROOT}/src/hal/common/vram_queue.cpp
                            ${CAPSULE_ROOT}/src/screen/arena_storage.cpp)   # screen_arena_bytes
if(CAPSULE_PLATFORM STREQUAL "gba")
   list(APPEND CAPSULE_RUNTIME_SOURCES ${CAPSULE_ROOT}/src/hal/gba/hal_gba.cpp)
elseif(CAPSULE_PLATFORM STREQUAL "desktop")
   # The save file, named after the game (capsule_game() passes CAPSULE_GAME_NAME)
   list(APPEND CAPSULE_RUNTIME_SOURCES ${CAPSULE_ROOT}/src/hal/sdl2/save_file.cpp)
endif()
if(CAPSULE_PLATFORM STREQUAL "headless")
   target_sources(capsule_engine PRIVATE ${CAPSULE_RUNTIME_SOURCES})
   target_compile_definitions(capsule_engine PRIVATE ${CAPSULE_BUILD_SETTING_TEST_DEFS})
endif()

# Record transfer v2 (include/capsule/monster/transfer.h): its source and capsule_transfer_table(), which
# capsule_game() uses for every game with battle data; its tests are added at the end (capsule_transfer_tests()).
include(cmake/parts/transfer.cmake)
include(cmake/usage.cmake)   # D-36 usage reports: capsule_usage_dir(), capsule_usage_add(), capsule_usage_report()

# Apps are laid out like games (layers): the engine (this library), a
# reference manifest and data.
#   apps/<app>/reference/project.json  capsule.project/1: name, ROM header,
#                                      sources, helper libraries, asset
#                                      manifest, sequences, text
#   apps/<app>/data/                   the app's assets (capsule.assets/1)
#   apps/<app>/src/                    its scene code
# capsule_game(<dir>) builds capsule_<name>: a desktop executable; on GBA
# capsule_<name>.elf + header-fixed .gba + linker map + symbol listing (.nm); on Dreamcast
# capsule_<name>.elf + selfboot .cdi when mkdcdisc is installed. Generated
# files go to generated/<name>/ (asset table as assets.cpp, each sequence as
# seq_<file name>.inc); each compiler's usage record to usage/<name>/ in the build folder and the merged usage
# report to usage/<name>.json (target capsule_<name>_usage, cmake/usage.cmake). Not built headless.
# Text: "text": {"language": "en", "code_pages": {"en": "<page>.codepage.json"},
# "fonts": {"en": "<font>.txt" or [base font, extra glyph files...]}} (paths
# relative to the app). With a language, every compiler gets its code page and
# the game compiles its own kDefaultFont (font.cpp, which replaces the engine's
# at link time; default font: the engine's); without one, the ASCII page.
function(capsule_project_get out json)
   string(JSON value ERROR_VARIABLE err GET "${json}" ${ARGN})
   if(err)
      set(value "")
   endif()
   set(${out} "${value}" PARENT_SCOPE)
endfunction()

# D-36 §3.1 G3: writes the source of a build's dex (capsule/dex/dex.h data(): <entries> entries, the seen and caught
# sets in EWRAM) to <out>, replacing the engine's default (none). capsule_game() calls it for a project.json's
# "dex": {"entries": N}; a program built without capsule_game() (a target's headless smokes) may call it itself.
function(capsule_dex_source out entries)
   if(NOT entries MATCHES "^[0-9]+$" OR entries LESS 1 OR entries GREATER 65535)
      message(FATAL_ERROR "dex: entries must be 1 to 65535 (got \"${entries}\")")
   endif()
   set(text "// Generated by capsule_dex_source() (CMakeLists.txt) from a project's \"dex\". Do not edit.
#include \"capsule/core/memory.h\"
#include \"capsule/dex/dex.h\"

namespace
{

constexpr uint16_t kEntries = ${entries};   ///< The project's dex entries.
CAPSULE_EWRAM_BSS uint8_t g_seen[capsule::dex::set_bytes(kEntries)];     ///< Seen.
CAPSULE_EWRAM_BSS uint8_t g_caught[capsule::dex::set_bytes(kEntries)];   ///< Caught.
const capsule::dex::Data kDex = {kEntries, g_seen, g_caught};           ///< The build's dex.

} // namespace

const capsule::dex::Data* capsule::dex::data()
{
   return &kDex;
}
")
   # written only when it changes, so the source is compiled again only then
   set(old "")
   if(EXISTS ${out})
      file(READ ${out} old)
   endif()
   if(NOT old STREQUAL text)
      file(WRITE ${out} "${text}")
   endif()
endfunction()

# Whether a game's battle structure declares combination methods, eggs or a nursery, and contact lists (capsule_game()
# links the empty script ports without them). <dir>: the game's folder; <battle>: its battle manifest (relative to
# dir; empty: none); <out_combine> / <out_eggs> / <out_calls>: TRUE or FALSE.
function(capsule_battle_parts dir battle out_combine out_eggs out_calls)
   set(combine FALSE)
   set(eggs FALSE)
   set(calls FALSE)
   if(battle)
      file(READ ${dir}/${battle} battle_json)
      string(JSON structure ERROR_VARIABLE err GET "${battle_json}" structure)
      if(err)
         set(structure structure.json)
      endif()
      get_filename_component(battle_dir ${dir}/${battle} DIRECTORY)
      if(EXISTS ${battle_dir}/${structure})
         # once per file (several games share the Starter's structure; Ninja refuses a file listed twice)
         get_filename_component(structure_path ${battle_dir}/${structure} ABSOLUTE)
         get_property(watched DIRECTORY PROPERTY CMAKE_CONFIGURE_DEPENDS)
         if(NOT structure_path IN_LIST watched)
            set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${structure_path})
         endif()
         file(READ ${structure_path} structure_json)
         string(JSON n ERROR_VARIABLE err LENGTH "${structure_json}" combine_methods)
         if(NOT err AND n GREATER 0)
            set(combine TRUE)
         endif()
         foreach(key eggs nursery nurseries)
            string(JSON kind ERROR_VARIABLE err TYPE "${structure_json}" ${key})
            if(NOT err AND kind MATCHES "OBJECT|ARRAY")
               set(eggs TRUE)
            endif()
         endforeach()
         string(JSON kind ERROR_VARIABLE err TYPE "${structure_json}" calls)
         if(NOT err AND kind STREQUAL "OBJECT")
            set(calls TRUE)
         endif()
      endif()
   endif()
   set(${out_combine} ${combine} PARENT_SCOPE)
   set(${out_eggs} ${eggs} PARENT_SCOPE)
   set(${out_calls} ${calls} PARENT_SCOPE)
endfunction()

function(capsule_game dir)
   set(manifest ${dir}/reference/project.json)
   file(READ ${manifest} json)
   set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${manifest})
   capsule_project_get(schema "${json}" schema)
   if(NOT schema STREQUAL "capsule.project/1")
      message(FATAL_ERROR "${manifest}: schema must be capsule.project/1")
   endif()
   capsule_project_get(name "${json}" name)
   capsule_project_get(rom_title "${json}" rom title)
   capsule_project_get(rom_code "${json}" rom code)
   capsule_project_get(rom_maker "${json}" rom maker)
   # The cartridge the ROM must fit (MB); without one, the GBA's whole 32 MB ROM window
   capsule_project_get(rom_cart_mb "${json}" rom cart_mb)
   if(NOT rom_cart_mb)
      set(rom_cart_mb ${CAPSULE_GBA_ROM_WINDOW_MB})
   endif()
   set(target capsule_${name})
   # Generated files of the game, in the binary folder of the directory that builds it.
   set(gen ${CMAKE_CURRENT_BINARY_DIR}/generated/${name})
   # D-36: each compiler's usage record (cmake/usage.cmake); the report is merged at the end of the caller's folder
   capsule_usage_dir(usage ${name})

   set(sources)
   string(JSON n LENGTH "${json}" sources)
   math(EXPR last "${n} - 1")
   foreach(i RANGE ${last})
      string(JSON src GET "${json}" sources ${i})
      list(APPEND sources ${dir}/${src})
   endforeach()
   add_executable(${target} ${sources})
   target_link_libraries(${target} PRIVATE capsule_engine)
   target_include_directories(${target} PRIVATE ${gen})
   set_property(TARGET ${target} PROPERTY CAPSULE_USAGE_RECORDS)
   # D-36 package 3: the game's own objects, read for its references to engine modules (capsule_usage_objects() adds
   # more), and its exclusion manifest (capsule.exclude/1, tools/usage_exclude.py), when the project names one
   set_property(TARGET ${target} PROPERTY CAPSULE_USAGE_OBJECTS $<TARGET_OBJECTS:${target}>)
   capsule_project_get(exclude "${json}" exclude)
   set(exclude_args)
   set(exclude_file)
   if(exclude)
      set(exclude_file ${dir}/${exclude})
      set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${exclude_file})
      set_property(TARGET ${target} PROPERTY CAPSULE_EXCLUDE ${exclude_file})
      set(exclude_args --exclude ${exclude_file})
   endif()
   # step 3B: the library leaves out what CAPSULE_EXCLUDE lists, so the game must be the one that manifest is for
   if(CAPSULE_EXCLUDE)
      get_filename_component(library_manifest ${CAPSULE_EXCLUDE} REALPATH)
      get_filename_component(game_manifest "${exclude_file}" REALPATH)
      if(NOT exclude_file OR NOT library_manifest STREQUAL game_manifest)
         get_property(left_out GLOBAL PROPERTY CAPSULE_EXCLUDED_MODULES)
         if(NOT exclude_file)
            set(exclude_file "no manifest")
         endif()
         message(FATAL_ERROR "capsule_game(${dir}): this build folder's engine library leaves out ${left_out} "
                             "(CAPSULE_EXCLUDE ${CAPSULE_EXCLUDE}), but the game's project names ${exclude_file}; "
                             "every game of the build folder names the library's manifest")
      endif()
   endif()
   # (EVAL: a deferred call's arguments are expanded when it runs, so the names are put in now)
   cmake_language(EVAL CODE "cmake_language(DEFER CALL capsule_usage_report [[${target}]] [[${name}]])")
   if(CAPSULE_PLATFORM STREQUAL "desktop" AND WIN32 AND NOT CAPSULE_WINDOWS_CONSOLE)
      # the GUI subsystem; MinGW's start-up code still calls the game's plain main()
      target_link_options(${target} PRIVATE $<$<NOT:$<CONFIG:Debug>>:-mwindows>)
   endif()

   # Build settings (A-2, A-5): the game's "build" object, checked by
   # tools/build_settings.py; cache variables override it.
   set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CAPSULE_ROOT}/tools/build_settings.py)
   execute_process(
      COMMAND ${Python3_EXECUTABLE} ${CAPSULE_ROOT}/tools/build_settings.py ${manifest} --cmake
            ${CAPSULE_BUILD_SETTING_ARGS}
      OUTPUT_VARIABLE settings_defs ERROR_VARIABLE settings_err RESULT_VARIABLE settings_rc)
   if(NOT settings_rc EQUAL 0)
      message(FATAL_ERROR "${settings_err}")
   endif()
   add_library(${target}_runtime OBJECT ${CAPSULE_RUNTIME_SOURCES})
   target_link_libraries(${target}_runtime PRIVATE capsule_engine)
   target_compile_definitions(${target}_runtime PRIVATE ${settings_defs} CAPSULE_GAME_NAME="${name}")
   target_compile_definitions(${target} PRIVATE ${settings_defs})
   target_link_libraries(${target} PRIVATE ${target}_runtime)

   # Text (C-2): the game's language selects its code page and font.
   set(page)
   set(page_args)
   capsule_project_get(language "${json}" text language)
   if(language)
      capsule_project_get(page "${json}" text code_pages ${language})
      if(NOT page)
         message(FATAL_ERROR "${manifest}: text.code_pages names no code page for the language '${language}'")
      endif()
      set(page ${dir}/${page})
      set(page_args --code-page ${page})
      set(fonts)
      string(JSON font_type ERROR_VARIABLE err TYPE "${json}" text fonts ${language})
      if(err)
         set(fonts ${CAPSULE_ROOT}/assets/fonts/default_8x8.txt)
      elseif(font_type STREQUAL "ARRAY")
         string(JSON n LENGTH "${json}" text fonts ${language})
         math(EXPR last "${n} - 1")
         foreach(i RANGE ${last})
            string(JSON font GET "${json}" text fonts ${language} ${i})
            list(APPEND fonts ${dir}/${font})
         endforeach()
      else()
         string(JSON font GET "${json}" text fonts ${language})
         set(fonts ${dir}/${font})
      endif()
      # The first file is the font; the others add glyphs (font_compiler.py --glyphs).
      list(GET fonts 0 font_args)
      set(more_fonts)
      list(LENGTH fonts font_count)
      if(font_count GREATER 1)   # list(SUBLIST) refuses a begin past the end (a game with the default font)
         list(SUBLIST fonts 1 -1 more_fonts)
      endif()
      foreach(more ${more_fonts})
         list(APPEND font_args --glyphs ${more})
      endforeach()
      add_custom_command(
         OUTPUT  ${gen}/font.cpp
         COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/font_compiler.py ${font_args}
               ${gen}/font.cpp kDefaultFont ${page_args}
         DEPENDS ${CAPSULE_ROOT}/tools/font_compiler.py ${CAPSULE_TEXT_DEPENDS} ${fonts} ${page}
         COMMENT "Compiling the font of ${name} (${language})")
      target_sources(${target} PRIVATE ${gen}/font.cpp)
   endif()

   string(JSON n ERROR_VARIABLE err LENGTH "${json}" libraries)
   if(NOT err AND n GREATER 0)
      math(EXPR last "${n} - 1")
      foreach(i RANGE ${last})
         string(JSON lib GET "${json}" libraries ${i})
         target_link_libraries(${target} PRIVATE capsule_${lib})
         set_property(TARGET ${target} APPEND PROPERTY CAPSULE_USAGE_LIBRARIES ${lib})
         # the kit's code calls engine modules no compiler records (D-36 package 3: read by the exclusion step)
         set_property(TARGET ${target} APPEND PROPERTY CAPSULE_USAGE_OBJECTS $<TARGET_FILE:capsule_${lib}>)
      endforeach()
   endif()

   # Field placeholders: the game's scripts manifest declares them; text assets and battle
   # texts may then use them ({player}: FD 80-FE, resolved when the text prints).
   capsule_project_get(game_scripts "${json}" scripts)
   set(field_args)
   set(field_depends)
   if(game_scripts)
      set(field_args --scripts ${dir}/${game_scripts})
      set(field_depends ${dir}/${game_scripts} ${CAPSULE_ROOT}/tools/script_compiler.py)
   endif()

   capsule_project_get(assets "${json}" assets)
   if(assets)
      add_custom_command(
         OUTPUT  ${gen}/assets.cpp ${usage}/assets.json
         COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/asset_compiler.py ${dir}/${assets} ${gen}/assets.cpp
               --depfile ${gen}/assets.d ${page_args} ${field_args} --usage ${usage}/assets.json
         DEPENDS ${CAPSULE_ROOT}/tools/asset_compiler.py ${CAPSULE_ROOT}/tools/sequence_compiler.py
               ${CAPSULE_ROOT}/tools/usage.py
               ${CAPSULE_ROOT}/tools/bitmap.py ${CAPSULE_TEXT_DEPENDS} ${dir}/${assets} ${page} ${field_depends}
         DEPFILE ${gen}/assets.d   # image frames the manifest reads
         COMMENT "Compiling assets of ${name}")
      target_sources(${target} PRIVATE ${gen}/assets.cpp)
      capsule_usage_add(${target} ${usage}/assets.json)
   endif()

   # D-36 §3.1 G3 and D-45: the project's dex count ("dex": {"entries": N}) and its bestiary ("bestiary": a
   # capsule.bestiary/1 file). A bestiary numbers the dex's entries, so it gives the count when "dex" leaves it out;
   # a different count is an error. Read here, at configure time: the dex's sets and the save layout are sized by it.
   capsule_project_get(dex_entries "${json}" dex entries)
   capsule_project_get(bestiary "${json}" bestiary)
   if(bestiary)
      set(bestiary_file ${dir}/${bestiary})
      if(NOT EXISTS ${bestiary_file})
         message(FATAL_ERROR "${manifest}: \"bestiary\" names ${bestiary}, which does not exist")
      endif()
      set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${bestiary_file})
      file(READ ${bestiary_file} bestiary_json)
      string(JSON bestiary_entries ERROR_VARIABLE err LENGTH "${bestiary_json}" entries)
      if(err OR bestiary_entries LESS 1)
         message(FATAL_ERROR "${bestiary_file}: entries must list the bestiary's entries")
      endif()
      if(dex_entries AND NOT dex_entries EQUAL bestiary_entries)
         message(FATAL_ERROR "${manifest}: \"dex\" has ${dex_entries} entries but its bestiary ${bestiary} has "
                             "${bestiary_entries}; leave \"entries\" out of \"dex\" (the bestiary gives it) or "
                             "make them agree")
      endif()
      set(dex_entries ${bestiary_entries})
   endif()

   # Maps: a capsule.world/1 manifest with its tilesets, maps and encounter tables (C-03).
   # encounter_ids.h names the world's encounter methods and conditions for the app's code.
   capsule_project_get(world "${json}" maps)
   if(world)
      set(world_args)
      capsule_project_get(debug_names "${json}" debug_names)
      if(debug_names)
         list(APPEND world_args --debug-names)
      endif()
      capsule_project_get(world_scripts "${json}" scripts)
      if(world_scripts)
         list(APPEND world_args --scripts ${dir}/${world_scripts})
      endif()
      add_custom_command(
         OUTPUT  ${gen}/world.cpp ${gen}/encounter_ids.h ${gen}/world_ids.h ${usage}/world.json
         COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/map_compiler.py ${dir}/${world} ${gen}/world.cpp
               --depfile ${gen}/world.d --ids ${gen}/encounter_ids.h --world-ids ${gen}/world_ids.h ${world_args}
               ${page_args} --usage ${usage}/world.json
         DEPENDS ${CAPSULE_ROOT}/tools/map_compiler.py ${CAPSULE_ROOT}/tools/encounter_compiler.py
               ${CAPSULE_ROOT}/tools/usage.py
               ${CAPSULE_ROOT}/tools/event_compiler.py ${CAPSULE_ROOT}/tools/object_compiler.py
               ${CAPSULE_ROOT}/tools/route_compiler.py ${CAPSULE_ROOT}/tools/location_compiler.py
               ${CAPSULE_ROOT}/tools/script_compiler.py
               ${CAPSULE_ROOT}/tools/asset_compiler.py
               ${CAPSULE_ROOT}/tools/bitmap.py ${CAPSULE_ROOT}/tools/sequence_compiler.py
               ${CAPSULE_TEXT_DEPENDS} ${dir}/${world} ${page}
         DEPFILE ${gen}/world.d   # tilesets, maps, sheet images and encounter files the world reads
         COMMENT "Compiling maps of ${name}")
      target_sources(${target} PRIVATE ${gen}/world.cpp ${gen}/encounter_ids.h ${gen}/world_ids.h)
      capsule_usage_add(${target} ${usage}/world.json)
   endif()

   # Battle data: a capsule.battle/1 manifest with its structure manifest and ruleset (C-08),
   # checked against this platform's engine limits (stats, record bytes), and its record transfer table
   # (kTransfer, the record transfer; nothing is linked from it unless the game calls monster::export_record() / import_record()).
   capsule_project_get(battle "${json}" battle)
   if(battle)
      add_custom_command(
         OUTPUT  ${gen}/battle.cpp ${gen}/battle_ids.h ${usage}/battle.json
         COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/battle_compiler.py ${dir}/${battle} ${gen}/battle.cpp
               --ids ${gen}/battle_ids.h --depfile ${gen}/battle.d --platform ${CAPSULE_PLATFORM} ${page_args}
               ${field_args} --usage ${usage}/battle.json ${exclude_args}
         DEPENDS ${CAPSULE_BATTLE_COMPILER_DEPENDS} ${CAPSULE_ROOT}/tools/usage.py ${CAPSULE_TEXT_DEPENDS}
               ${CAPSULE_ROOT}/tools/usage_exclude.py ${exclude_file}
               ${dir}/${battle} ${page} ${field_depends}
         DEPFILE ${gen}/battle.d   # the structure manifest and the ruleset the manifest names
         COMMENT "Compiling battle data of ${name}")
      capsule_transfer_table(${dir}/${battle} ${gen}/transfer.cpp)
      target_sources(${target} PRIVATE ${gen}/battle.cpp ${gen}/battle_ids.h ${gen}/transfer.cpp)
      capsule_usage_add(${target} ${usage}/battle.json)
      # The engine save image's sizes (bag, party, boxes, script banks) against this platform's budget
      # (tools/save_layout.py; the build fails when the image is over it, or when the medium keeps fewer than two
      # copies unless project.json opts in with "save": {"single_copy": true}; the GBA's SRAM is its own medium)
      set(save_args)
      set(save_platform ${CAPSULE_PLATFORM})
      if(CAPSULE_PLATFORM STREQUAL "gba" AND CAPSULE_GBA_SAVE_SRAM)
         set(save_platform gba_sram)
      endif()
      capsule_project_get(single_copy "${json}" save single_copy)
      if(single_copy)
         list(APPEND save_args --single-copy)
      endif()
      set(save_depends ${gen}/battle.cpp)   # its depfile names the battle's inputs
      if(game_scripts)
         list(APPEND save_args --scripts ${dir}/${game_scripts})
         list(APPEND save_depends ${gen}/scripts.cpp)   # likewise the scripts' sources
      endif()
      if(world)   # M6a K1: a world that declares a clock adds the Clock section (M6a K2: plots, the Plots section)
         list(APPEND save_args --world ${dir}/${world})
         list(APPEND save_depends ${dir}/${world})
      endif()
      if(dex_entries)   # G3: a project's dex adds the Dex section
         list(APPEND save_args --dex ${dex_entries})
      endif()
      if(bestiary)   # D-45: a bestiary's save parameters add the Bestiary section
         list(APPEND save_args --bestiary ${bestiary_file})
         list(APPEND save_depends ${bestiary_file})
      endif()
      add_custom_command(
         OUTPUT  ${gen}/save_layout.txt
         COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/save_layout.py ${dir}/${battle} ${save_args}
               --platform ${save_platform} --out ${gen}/save_layout.txt
         DEPENDS ${CAPSULE_ROOT}/tools/save_layout.py ${save_depends} ${field_depends}
         COMMENT "Sizing the save image of ${name}")
      target_sources(${target} PRIVATE ${gen}/save_layout.txt)
   endif()

   # D-36 §3.1 G0: a project's own record layout (capsule.record-layout/1, tools/layout_compiler.py) for records its
   # own code reads, in a game without battle data; it defines kLayout in place of the engine's empty default
   # (src/battle/layout_empty.cpp). A game with battle data takes its layout from its structure manifest.
   capsule_project_get(monster_layout "${json}" monster_layout)
   # D-36 §3.1 G4a: a project's storage boxes without battle data ("storage": {"boxes": B, "slots": S}), each slot one
   # record's box part: kStorage with the layout, and storage_ids.h (the sizes of the game's storage::Buffer)
   capsule_project_get(storage_boxes "${json}" storage boxes)
   capsule_project_get(storage_slots "${json}" storage slots)
   if((storage_boxes OR storage_slots) AND NOT monster_layout)
      message(FATAL_ERROR "${dir}: project.json's \"storage\" keeps records: it needs \"monster_layout\" (and "
                          "\"boxes\" and \"slots\")")
   endif()
   if(monster_layout)
      if(battle)
         message(FATAL_ERROR "${dir}: project.json names both \"battle\" (whose structure manifest gives the record "
                             "layout) and \"monster_layout\"")
      endif()
      set(layout_outputs ${gen}/layout.cpp)
      set(layout_args)
      if(storage_boxes OR storage_slots)
         if(NOT storage_boxes OR NOT storage_slots)
            message(FATAL_ERROR "${dir}: project.json's \"storage\" needs both \"boxes\" and \"slots\"")
         endif()
         list(APPEND layout_outputs ${gen}/storage_ids.h)
         set(layout_args --storage ${storage_boxes} ${storage_slots} --ids ${gen}/storage_ids.h)
      endif()
      add_custom_command(
         OUTPUT  ${layout_outputs}
         COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/layout_compiler.py ${dir}/${monster_layout}
               ${gen}/layout.cpp --platform ${CAPSULE_PLATFORM} ${layout_args}
         DEPENDS ${CAPSULE_ROOT}/tools/layout_compiler.py ${CAPSULE_ROOT}/tools/battlec/layout.py
               ${CAPSULE_ROOT}/tools/battlec/storage.py ${CAPSULE_ROOT}/tools/battlec/common.py
               ${CAPSULE_ROOT}/tools/build_settings.py ${dir}/${monster_layout}
         COMMENT "Compiling the record layout of ${name}")
      target_sources(${target} PRIVATE ${layout_outputs})
   endif()

   # D-36 §3.1 G1: a project's own inventory (capsule.inventory/1, tools/inventory_compiler.py: pockets, stores and
   # items) for a bag its own code uses, in a game without battle data; it defines kInventory in place of the engine's
   # empty default (src/inventory/inventory_empty.cpp) and writes the pockets' indices (inventory_ids.h)
   capsule_project_get(inventory "${json}" inventory)
   if(inventory)
      if(battle)
         message(FATAL_ERROR "${dir}: project.json names both \"battle\" (whose manifests give the pockets and "
                             "items) and \"inventory\"")
      endif()
      add_custom_command(
         OUTPUT  ${gen}/inventory.cpp ${gen}/inventory_ids.h
         COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/inventory_compiler.py ${dir}/${inventory}
               ${gen}/inventory.cpp --ids ${gen}/inventory_ids.h --platform ${CAPSULE_PLATFORM} ${page_args}
         DEPENDS ${CAPSULE_ROOT}/tools/inventory_compiler.py ${CAPSULE_ROOT}/tools/battlec/inventory.py
               ${CAPSULE_ROOT}/tools/battlec/common.py ${CAPSULE_ROOT}/tools/build_settings.py
               ${CAPSULE_TEXT_DEPENDS} ${dir}/${inventory} ${page}
         COMMENT "Compiling the inventory of ${name}")
      target_sources(${target} PRIVATE ${gen}/inventory.cpp ${gen}/inventory_ids.h)
   endif()

   # D-36 §3.2 F1: the project's field profile (capsule.field/1, tools/field_compiler.py): its run_frame() replaces
   # the engine's default (cmake/parts/overworld.cmake) at link; field_hooks.h declares the hooks the game defines
   capsule_project_get(field_profile "${json}" field)
   if(field_profile)
      add_custom_command(
         OUTPUT  ${gen}/field_frame.cpp ${gen}/field_hooks.h
         COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/field_compiler.py ${dir}/${field_profile}
               ${gen}/field_frame.cpp --hooks ${gen}/field_hooks.h
         DEPENDS ${CAPSULE_FIELD_COMPILER_DEPENDS} ${dir}/${field_profile}
         COMMENT "Compiling the field profile of ${name}")
      target_sources(${target} PRIVATE ${gen}/field_frame.cpp ${gen}/field_hooks.h)
   endif()

   # D-36 §3.1 G3: the project's dex ("dex": {"entries": N}, or its bestiary's entries): its seen and caught sets
   # (capsule/dex/dex.h), saved in the image's Dex section; without it the engine's default (none, src/save/save.cpp)
   if(dex_entries)
      capsule_dex_source(${gen}/dex.cpp ${dex_entries})
      target_sources(${target} PRIVATE ${gen}/dex.cpp)
   endif()

   # D-45: the project's bestiary (tools/bestiary_compiler.py): its parameters, dexes and habitat (from the world's
   # encounter tables; its held items from the battle manifest's species) as capsule::bestiary::data(), replacing
   # the engine's default (none, src/save/save.cpp), and bestiary_ids.h for the game's code; its save parameters are
   # the image's Bestiary section. The compiler's summary line names the ROM, RAM and save bytes, and its usage record
   # holds them (bestiary.bytes).
   if(bestiary)
      set(bestiary_args --dex ${dex_entries})
      if(world)
         list(APPEND bestiary_args --world ${dir}/${world})
      endif()
      if(battle)
         list(APPEND bestiary_args --battle ${dir}/${battle})
      endif()
      capsule_project_get(debug_names "${json}" debug_names)
      if(debug_names)
         list(APPEND bestiary_args --debug-names)
      endif()
      add_custom_command(
         OUTPUT  ${gen}/bestiary.cpp ${gen}/bestiary_ids.h ${usage}/bestiary.json
         COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/bestiary_compiler.py ${bestiary_file} ${gen}/bestiary.cpp
               --ids ${gen}/bestiary_ids.h --depfile ${gen}/bestiary.d ${bestiary_args} ${page_args}
               --usage ${usage}/bestiary.json
         DEPENDS ${CAPSULE_ROOT}/tools/bestiary_compiler.py ${CAPSULE_ROOT}/tools/encounter_compiler.py
               ${CAPSULE_ROOT}/tools/connectors.py
               ${CAPSULE_ROOT}/tools/map_compiler.py ${CAPSULE_ROOT}/tools/usage.py ${CAPSULE_TEXT_DEPENDS}
               ${CAPSULE_ROOT}/tools/battlec/unowned_items.py   # the held_items function reads the species' lists
               ${bestiary_file} ${page}
         DEPFILE ${gen}/bestiary.d   # the world, its maps and encounter files, the battle manifest
         COMMENT "Compiling the bestiary of ${name}")
      target_sources(${target} PRIVATE ${gen}/bestiary.cpp ${gen}/bestiary_ids.h)
      capsule_usage_add(${target} ${usage}/bestiary.json)
   endif()

   # A game whose structure has no combination methods (or no eggs and nursery, or no contacts), or no battle data,
   # links the statements' empty ports (src/script/script_combine_none.cpp, script_nursery_none.cpp,
   # script_contact_none.cpp) instead of the engine library's defaults, which keep their state in EWRAM (the configure
   # step reads the structure manifest and runs again when it changes). Their definitions are weak (CAPSULE_WEAK), so a
   # game that defines its own combine, nursery or contact port (replacing the functions,
   # capsule/script/combine_port.h) keeps it: no duplicate symbol
   capsule_battle_parts(${dir} "${battle}" has_combine has_eggs has_calls)
   if(NOT has_combine)
      target_sources(${target} PRIVATE ${CAPSULE_ROOT}/src/script/script_combine_none.cpp)
   endif()
   if(NOT has_eggs)
      target_sources(${target} PRIVATE ${CAPSULE_ROOT}/src/script/script_nursery_none.cpp)
   endif()
   if(NOT has_calls)
      target_sources(${target} PRIVATE ${CAPSULE_ROOT}/src/script/script_contact_none.cpp)
   endif()

   # Scripts: a capsule.scripts/1 manifest with its .cscript sources (B-1, B-2, B-4).
   # script_ids.h names the scripts, flags, variables and natives for the app's code.
   capsule_project_get(scripts "${json}" scripts)
   if(scripts)
      set(script_args)
      capsule_project_get(debug_names "${json}" debug_names)
      if(debug_names)
         list(APPEND script_args --debug-names)
      endif()
      set(script_data_depends)
      if(bestiary)   # D-52: the dex statements may name the bestiary's ids
         list(APPEND script_args --bestiary ${bestiary_file})
         set(script_data_depends ${bestiary_file} ${CAPSULE_ROOT}/tools/bestiary_compiler.py)
      endif()
      if(monster_layout)   # D-36 §3.3 N2: role_get / role_set may name the project's own record roles
         list(APPEND script_args --record-layout ${dir}/${monster_layout})
         list(APPEND script_data_depends ${dir}/${monster_layout} ${CAPSULE_ROOT}/tools/layout_compiler.py)
      endif()
      add_custom_command(
         OUTPUT  ${gen}/scripts.cpp ${gen}/script_ids.h ${usage}/scripts.json
         COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/script_compiler.py ${dir}/${scripts}
               ${gen}/scripts.cpp --ids ${gen}/script_ids.h --depfile ${gen}/scripts.d ${script_args} ${page_args}
               --usage ${usage}/scripts.json ${exclude_args}
         DEPENDS ${CAPSULE_ROOT}/tools/script_compiler.py ${CAPSULE_ROOT}/tools/route_compiler.py
               ${CAPSULE_ROOT}/tools/usage.py ${CAPSULE_ROOT}/tools/usage_exclude.py ${exclude_file}
               ${CAPSULE_ROOT}/tools/asset_compiler.py
               ${CAPSULE_ROOT}/tools/sequence_compiler.py ${CAPSULE_TEXT_DEPENDS} ${dir}/${scripts} ${page}
               ${script_data_depends}
         DEPFILE ${gen}/scripts.d   # the sources the manifest names
         COMMENT "Compiling scripts of ${name}")
      target_sources(${target} PRIVATE ${gen}/scripts.cpp ${gen}/script_ids.h)
      capsule_usage_add(${target} ${usage}/scripts.json)
      # D-36 package 2: the game's module dispatch, with only the module ops its scripts use (the engine's
      # src/script/script_dispatch_all.cpp, every op, is then not linked, and neither are the modules no script
      # reaches)
      add_custom_command(
         OUTPUT  ${gen}/script_dispatch.cpp
         COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/script_vm.py dispatch --usage ${usage}/scripts.json
               --out ${gen}/script_dispatch.cpp
         DEPENDS ${CAPSULE_ROOT}/tools/script_vm.py ${CAPSULE_ROOT}/tools/vm_ext.py
               ${CAPSULE_ROOT}/src/script/script_vm.json ${usage}/scripts.json
         COMMENT "Writing the script dispatch of ${name}"
         VERBATIM)
      target_sources(${target} PRIVATE ${gen}/script_dispatch.cpp)
      set_source_files_properties(${gen}/script_dispatch.cpp PROPERTIES INCLUDE_DIRECTORIES ${CAPSULE_ROOT}/src/script)
   endif()

   # Connectors (D-10 section 4): the project data of the game's plugins ("plugins" in project.json), checked
   # against each connector's schema and compiled by its hooks (tools/connectors.py). Every game runs it: a block a
   # compiler leaves for it, of a plugin the game does not load, fails here. The C++ sources the plugins write
   # (generated/<name>/ext/<plugin id>/) compile through ext/connectors.cpp; the game includes their headers as
   # "ext/<plugin id>/<file>".
   add_custom_command(
      OUTPUT  ${gen}/ext/connectors.cpp
      COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/connectors.py build ${manifest} --out-dir ${gen}/ext
            --depfile ${gen}/ext.d
      DEPENDS ${CAPSULE_ROOT}/tools/connectors.py ${CAPSULE_ROOT}/tools/sequence_compiler.py
            ${CAPSULE_BATTLE_COMPILER_DEPENDS} ${manifest}
      DEPFILE ${gen}/ext.d   # the manifests with blocks and the plugins' files
      COMMENT "Checking the connector data of ${name}")
   target_sources(${target} PRIVATE ${gen}/ext/connectors.cpp)

   string(JSON n ERROR_VARIABLE err LENGTH "${json}" sequences)
   if(NOT err AND n GREATER 0)
      math(EXPR last "${n} - 1")
      foreach(i RANGE ${last})
         string(JSON symbol MEMBER "${json}" sequences ${i})
         string(JSON seq GET "${json}" sequences ${symbol})
         get_filename_component(seq_path ${dir}/${seq} ABSOLUTE)
         get_filename_component(seq_name ${seq_path} NAME_WE)
         capsule_sequence(${seq_path} ${symbol} ${gen}/seq_${seq_name}.inc ${page}
                          USAGE ${usage}/seq_${seq_name}.json)
         target_sources(${target} PRIVATE ${gen}/seq_${seq_name}.inc)
         capsule_usage_add(${target} ${usage}/seq_${seq_name}.json)
      endforeach()
   endif()

   if(CAPSULE_PLATFORM STREQUAL "gba")
      target_link_options(${target} PRIVATE -Wl,-Map,$<TARGET_FILE_DIR:${target}>/${target}.map)
      # The memory checks (an input script after gba_cart.ld: the link fails past EWRAM's end or below the
      # stack reserve) and the memory report after the link
      if(CAPSULE_GBA_MEMORY_CHECKS)
         target_link_options(${target} PRIVATE -Wl,--defsym=__capsule_stack_reserve=${CAPSULE_GBA_STACK_RESERVE}
                             ${CAPSULE_ROOT}/cmake/gba_memory.ld)
         set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS ${CAPSULE_ROOT}/cmake/gba_memory.ld)
      endif()
      # D-42: the link runs through tools/gba_link.py. It prints the program's memory by owner and writes
      # usage/<name>.memory.json; with the memory checks on, a passed budget ("build": {"memory_budgets"}) fails
      # the build, and a program that does not fit is measured by a second link that names what holds the memory.
      string(REGEX MATCH "\\.exe$" exe "${CMAKE_NM}")   # the toolchain's c++filt beside its nm
      string(REGEX REPLACE "nm(\\.exe)?$" "c++filt${exe}" demangler "${CMAKE_NM}")
      set(launcher ${Python3_EXECUTABLE} ${CAPSULE_ROOT}/tools/gba_link.py --nm ${CMAKE_NM} --project ${manifest}
          --stack-reserve ${CAPSULE_GBA_STACK_RESERVE} --game ${name}
          --out ${CMAKE_BINARY_DIR}/usage/${name}.memory.json --memory-script ${CAPSULE_ROOT}/cmake/gba_memory.ld)
      if(EXISTS "${demangler}")
         list(APPEND launcher --demangler ${demangler})
      endif()
      if(CAPSULE_GBA_MEMORY_CHECKS)
         list(APPEND launcher --check)
      endif()
      list(APPEND launcher --)
      set_target_properties(${target} PROPERTIES C_LINKER_LAUNCHER "${launcher}" CXX_LINKER_LAUNCHER "${launcher}")
      set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS ${manifest})
      add_custom_command(TARGET ${target} POST_BUILD
         COMMAND ${CMAKE_COMMAND} -DNM=${CMAKE_NM} -DELF=$<TARGET_FILE:${target}>
                 -DRESERVE=${CAPSULE_GBA_STACK_RESERVE} -P ${CAPSULE_ROOT}/cmake/gba_memory_report.cmake
         VERBATIM)
      # D-36: the sized symbols beside the map, for `tools/usage.py linkmap usage/<name>.json <listing>`
      add_custom_command(TARGET ${target} POST_BUILD
         COMMAND ${CMAKE_COMMAND} -DNM=${CMAKE_NM} -DELF=$<TARGET_FILE:${target}>
                 -DOUT=$<TARGET_FILE_DIR:${target}>/${target}.nm -P ${CAPSULE_ROOT}/cmake/nm_listing.cmake
         VERBATIM)
      set(rom $<TARGET_FILE_DIR:${target}>/${target}.gba)
      add_custom_command(TARGET ${target} POST_BUILD
         COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:${target}> ${rom}
         COMMAND ${CAPSULE_GBAFIX} ${rom} "-t${rom_title}" -c${rom_code} -m${rom_maker}
         # The build fails when the ROM outgrows its cartridge target (cmake/gba_rom_size.cmake)
         COMMAND ${CMAKE_COMMAND} -DROM=${rom} -DCART_MB=${rom_cart_mb} -P ${CAPSULE_ROOT}/cmake/gba_rom_size.cmake
         COMMENT "Building ROM ${target}.gba"
         VERBATIM)
   elseif(CAPSULE_PLATFORM STREQUAL "dreamcast" AND CAPSULE_MKDCDISC)
      # Selfboot disc image (IP.BIN and 1ST_READ.BIN scrambling done by mkdcdisc).
      add_custom_command(TARGET ${target} POST_BUILD
         COMMAND ${CAPSULE_MKDCDISC} -e $<TARGET_FILE:${target}>
               -o $<TARGET_FILE_DIR:${target}>/${target}.cdi
         COMMENT "Building disc image ${target}.cdi"
         VERBATIM)
   endif()
endfunction()
if(CAPSULE_PLATFORM STREQUAL "gba" AND NOT CAPSULE_GBAFIX)
   message(FATAL_ERROR "gbafix not found under ${DEVKITPRO}/tools/bin. Install devkitPro's gba-dev group.")
endif()
if(CAPSULE_PLATFORM STREQUAL "dreamcast" AND NOT CAPSULE_MKDCDISC)
   message(WARNING "mkdcdisc not found: Dreamcast builds produce .elf only (no .cdi). "
               "tools/setup/setup_kallistios.sh installs it.")
endif()
if(NOT CAPSULE_PLATFORM STREQUAL "headless")
   # Helper library shared by the test and sandbox apps (on-screen console).
   add_library(capsule_test_kit STATIC apps/common/test_kit.cpp)
   target_include_directories(capsule_test_kit PUBLIC apps/common)
   target_link_libraries(capsule_test_kit PUBLIC capsule_engine)
   # The battle sandbox kit (apps/common/battle_kit.h): the Starter's sandbox and a parent repository's (the
   # reference repo's sandbox_battle) are it with their own configuration; it reads the game's kData and assets.
   add_library(capsule_battle_kit STATIC apps/common/battle_kit.cpp)
   target_include_directories(capsule_battle_kit PUBLIC apps/common)
   target_link_libraries(capsule_battle_kit PUBLIC capsule_test_kit capsule_engine)

   if(CAPSULE_ENGINE_TESTS)
      capsule_game(${CAPSULE_ROOT}/apps/hello)
      capsule_game(${CAPSULE_ROOT}/apps/input_viewer)
   endif()
   # Test apps (one per engine system) and module sandboxes (one per gameplay
   # module); see README "Test apps" and "Conventions". The battle module's
   # sandbox is apps/starter_battle (the Starter sample played); the classic
   # sample's sandbox_battle lives in the reference-ruleset repo.
   if(CAPSULE_ENGINE_TESTS AND CAPSULE_TEST_APPS)
      foreach(app test_video test_vram test_script test_text test_sequence sandbox_sequence sandbox_map test_battle)
         capsule_game(${CAPSULE_ROOT}/apps/${app})
      endforeach()
      # The Starter sample played: samples/starter's battle data and art.
      capsule_game(${CAPSULE_ROOT}/apps/starter_battle)
      # The inventory's sandbox: the Starter's party and bag, item use, shops, the save image.
      capsule_game(${CAPSULE_ROOT}/apps/sandbox_party)
   endif()
endif()

# Tests run on the build machine (or under CMAKE_CROSSCOMPILING_EMULATOR, e.g.
# QEMU for the big-endian check): desktop and headless configurations.
if(CAPSULE_ENGINE_TESTS AND CAPSULE_PLATFORM MATCHES "^(desktop|headless)$")
   enable_testing()
   add_executable(capsule_static_checks tests/static_checks.cpp)
   target_include_directories(capsule_static_checks PRIVATE include)
   target_link_libraries(capsule_static_checks PRIVATE capsule_options)
   add_test(NAME static_checks COMMAND capsule_static_checks)
   # The default random generator (tests/random_tests.cpp, cmake/parts/rng.cmake).
   capsule_rng_test(random_default_tests)

   # Input logic against every target's map; no HAL linked.
   capsule_input_map(gba         kTestInputMapGba  ${CAPSULE_GENERATED_DIR}/test_input_map_gba.cpp)
   capsule_input_map(snes_layout kTestInputMapSnes ${CAPSULE_GENERATED_DIR}/test_input_map_snes.cpp)
   capsule_input_map(dreamcast   kTestInputMapDreamcast ${CAPSULE_GENERATED_DIR}/test_input_map_dreamcast.cpp)
   add_executable(capsule_input_tests
      tests/input_tests.cpp
      src/input/input.cpp
      ${CAPSULE_GENERATED_DIR}/test_input_map_gba.cpp
      ${CAPSULE_GENERATED_DIR}/test_input_map_snes.cpp
      ${CAPSULE_GENERATED_DIR}/test_input_map_dreamcast.cpp)
   target_include_directories(capsule_input_tests PRIVATE include)
   target_link_libraries(capsule_input_tests PRIVATE capsule_options)
   add_test(NAME input_tests COMMAND capsule_input_tests)
   add_test(NAME input_compiler_tests
            COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_input_compiler.py)

   # Software GBA video model (shared by desktop, Dreamcast, headless).
   add_executable(capsule_soft_video_tests tests/soft_video_tests.cpp src/hal/soft/soft_video.cpp
      src/hal/common/vram_queue.cpp)
   target_include_directories(capsule_soft_video_tests PRIVATE include)
   target_link_libraries(capsule_soft_video_tests PRIVATE capsule_options)
   add_test(NAME soft_video_tests COMMAND capsule_soft_video_tests)

   # VRAM upload queue (A-5) and random seeding (A-4) on the software video model.
   add_executable(capsule_vram_tests
      tests/vram_tests.cpp
      ${CAPSULE_TEST_RNG_SOURCES}
      src/gfx/palette.cpp
      src/hal/common/seed.cpp
      src/hal/common/vram_queue.cpp
      src/hal/soft/soft_video.cpp)
   target_include_directories(capsule_vram_tests PRIVATE include)
   target_link_libraries(capsule_vram_tests PRIVATE capsule_options)
   add_test(NAME vram_tests COMMAND capsule_vram_tests)

   # Sequence player against the test manifests, with a mock port; no HAL linked.
   add_executable(capsule_sequence_tests
      tests/sequence_tests.cpp
      src/seq/sequence.cpp
      ${CAPSULE_TEST_SEQUENCE_INCS})
   target_include_directories(capsule_sequence_tests PRIVATE include ${CAPSULE_GENERATED_DIR})
   target_link_libraries(capsule_sequence_tests PRIVATE capsule_options)
   add_test(NAME sequence_tests COMMAND capsule_sequence_tests)
   add_test(NAME sequence_compiler_tests
            COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_sequence_compiler.py)

   # Asset table and graphics modules against a compiled test manifest, drawn
   # with the software video model.
   add_custom_command(
      OUTPUT  ${CAPSULE_GENERATED_DIR}/test_assets.cpp
      COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/asset_compiler.py
            ${CAPSULE_ROOT}/tests/data/assets/test_assets.json ${CAPSULE_GENERATED_DIR}/test_assets.cpp
            --depfile ${CAPSULE_GENERATED_DIR}/test_assets.d
      DEPENDS ${CAPSULE_TEXT_DEPENDS}
            ${CAPSULE_ROOT}/tools/asset_compiler.py ${CAPSULE_ROOT}/tools/sequence_compiler.py
            ${CAPSULE_ROOT}/tools/bitmap.py ${CAPSULE_ROOT}/tests/data/assets/test_assets.json
      DEPFILE ${CAPSULE_GENERATED_DIR}/test_assets.d
      COMMENT "Compiling test assets")
   add_executable(capsule_asset_tests
      tests/asset_tests.cpp
      src/asset/asset.cpp
      src/gfx/background.cpp
      src/gfx/palette.cpp
      src/gfx/sprites.cpp
      src/text/font.cpp
      src/text/print.cpp
      src/text/text_layer.cpp
      src/hal/soft/soft_video.cpp
      src/hal/common/vram_queue.cpp
      ${CAPSULE_GENERATED_DIR}/default_font.cpp
      ${CAPSULE_GENERATED_DIR}/test_assets.cpp)
   target_include_directories(capsule_asset_tests PRIVATE include)
   target_link_libraries(capsule_asset_tests PRIVATE capsule_options)
   add_test(NAME asset_tests COMMAND capsule_asset_tests)
   add_test(NAME asset_compiler_tests
            COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_asset_compiler.py)
   add_test(NAME bitmap_tests
            COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_bitmap.py)
   # The audio author tools (MIDI -> song, WAV -> sample, DPCM)
   add_test(NAME midi_song_tests
            COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_midi_song.py)
   add_test(NAME wav_sample_tests
            COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_wav_sample.py)
   # D-41: upgrading projects made with an older release (tools/migrations, tools/migrate_project.py)
   add_test(NAME project_upgrade_tests
            COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_project_upgrade.py)

   # Map renderer, field movement and map events against a compiled test world
   # (with the scripts its events run).
   add_custom_command(
      OUTPUT  ${CAPSULE_GENERATED_DIR}/test_world.cpp ${CAPSULE_GENERATED_DIR}/test_encounter_ids.h
            ${CAPSULE_GENERATED_DIR}/test_world_ids.h
      COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/map_compiler.py
            ${CAPSULE_ROOT}/tests/data/maps/world.json ${CAPSULE_GENERATED_DIR}/test_world.cpp
            --depfile ${CAPSULE_GENERATED_DIR}/test_world.d --ids ${CAPSULE_GENERATED_DIR}/test_encounter_ids.h
            --world-ids ${CAPSULE_GENERATED_DIR}/test_world_ids.h
            --scripts ${CAPSULE_ROOT}/tests/data/maps/scripts/scripts.json --debug-names
      DEPENDS ${CAPSULE_TEXT_DEPENDS}
            ${CAPSULE_ROOT}/tools/map_compiler.py ${CAPSULE_ROOT}/tools/encounter_compiler.py
            ${CAPSULE_ROOT}/tools/event_compiler.py ${CAPSULE_ROOT}/tools/object_compiler.py
               ${CAPSULE_ROOT}/tools/route_compiler.py ${CAPSULE_ROOT}/tools/location_compiler.py
               ${CAPSULE_ROOT}/tools/script_compiler.py
            ${CAPSULE_ROOT}/tools/asset_compiler.py
            ${CAPSULE_ROOT}/tools/bitmap.py ${CAPSULE_ROOT}/tests/data/maps/world.json
      DEPFILE ${CAPSULE_GENERATED_DIR}/test_world.d
      COMMENT "Compiling test world")
   add_custom_command(
      OUTPUT  ${CAPSULE_GENERATED_DIR}/test_map_scripts.cpp ${CAPSULE_GENERATED_DIR}/test_map_script_ids.h
      COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/script_compiler.py
            ${CAPSULE_ROOT}/tests/data/maps/scripts/scripts.json ${CAPSULE_GENERATED_DIR}/test_map_scripts.cpp
            --ids ${CAPSULE_GENERATED_DIR}/test_map_script_ids.h
            --depfile ${CAPSULE_GENERATED_DIR}/test_map_scripts.d
      DEPENDS ${CAPSULE_TEXT_DEPENDS}
            ${CAPSULE_ROOT}/tools/script_compiler.py ${CAPSULE_ROOT}/tools/route_compiler.py
               ${CAPSULE_ROOT}/tools/asset_compiler.py
            ${CAPSULE_ROOT}/tools/sequence_compiler.py ${CAPSULE_ROOT}/tests/data/maps/scripts/scripts.json
      DEPFILE ${CAPSULE_GENERATED_DIR}/test_map_scripts.d
      COMMENT "Compiling test world scripts")
   set(CAPSULE_MAP_TESTS_SOURCES
      tests/map_tests.cpp
      src/asset/asset.cpp
      ${CAPSULE_TEST_RNG_SOURCES}
      src/encounter/encounter.cpp
      src/field/doors.cpp
      src/field/field.cpp
      src/field/field_route_default.cpp
      src/field/field_spot_default.cpp
      src/field/field_props.cpp
      src/gfx/background.cpp
      src/gfx/palette.cpp
      src/gfx/sprites.cpp
      src/map/map.cpp
      ${CAPSULE_OVERWORLD_SOURCES}
      src/script/script.cpp
      src/script/script_dispatch_all.cpp
      src/script/script_battle_none.cpp
      src/script/field_actions.cpp
      src/script/script_port_defaults.cpp
      src/script/script_counter.cpp
      ${CAPSULE_SCRIPT_ITEMS_SOURCES}
      src/seq/sequence.cpp
      src/seq/sequence_port_hal.cpp
      src/seq/sequence_game_default.cpp
      src/text/font.cpp
      src/text/print.cpp
      src/text/text_layer.cpp
      src/hal/soft/soft_video.cpp
      src/hal/common/vram_queue.cpp
      ${CAPSULE_GENERATED_DIR}/test_assets.cpp
      ${CAPSULE_GENERATED_DIR}/test_world.cpp
      ${CAPSULE_GENERATED_DIR}/default_font.cpp
      ${CAPSULE_GENERATED_DIR}/test_encounter_ids.h
      ${CAPSULE_GENERATED_DIR}/test_world_ids.h
      ${CAPSULE_GENERATED_DIR}/test_map_scripts.cpp
      ${CAPSULE_GENERATED_DIR}/test_map_script_ids.h)
   add_executable(capsule_map_tests ${CAPSULE_MAP_TESTS_SOURCES})
   target_include_directories(capsule_map_tests PRIVATE include ${CAPSULE_GENERATED_DIR})
   target_link_libraries(capsule_map_tests PRIVATE capsule_options)
   # D-36 §3.2 F0: the same program with the field's stage trace compiled in (capsule/overworld/trace.h); its
   # recorded stages are compared with tests/data/overworld_trace_expected.txt
   add_executable(capsule_overworld_trace_tests ${CAPSULE_MAP_TESTS_SOURCES})
   target_include_directories(capsule_overworld_trace_tests PRIVATE include ${CAPSULE_GENERATED_DIR})
   target_link_libraries(capsule_overworld_trace_tests PRIVATE capsule_options)
   target_compile_definitions(capsule_overworld_trace_tests PRIVATE CAPSULE_FIELD_TRACE)
   add_test(NAME overworld_trace_tests
            COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/field_trace.py check
                    ${CAPSULE_ROOT}/tests/data/overworld_trace_expected.txt -- $<TARGET_FILE:capsule_overworld_trace_tests>)
   add_test(NAME field_trace_tool_tests COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_field_trace.py)
   # D-36 §3.2 F1: a game's field profile (tests/data/field_profiles/reordered.json) in place of the default frame, on
   # the same world; its hooks are tests/field_profile_tests.cpp's; the trace shows the profile's order
   add_custom_command(
      OUTPUT  ${CAPSULE_GENERATED_DIR}/field_profiles/reordered_frame.cpp
              ${CAPSULE_GENERATED_DIR}/field_profiles/reordered_hooks.h
      COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/field_compiler.py
            ${CAPSULE_ROOT}/tests/data/field_profiles/reordered.json
            ${CAPSULE_GENERATED_DIR}/field_profiles/reordered_frame.cpp
            --hooks ${CAPSULE_GENERATED_DIR}/field_profiles/reordered_hooks.h
      DEPENDS ${CAPSULE_FIELD_COMPILER_DEPENDS} ${CAPSULE_ROOT}/tests/data/field_profiles/reordered.json
      COMMENT "Compiling the test field profile")
   # The engine library (this platform's ports) with the runner compiled here too, so its own marks are traced, and
   # the VRAM queue (a game's runtime source); the test world's sources as the map tests compile them
   add_executable(capsule_field_profile_tests tests/field_profile_tests.cpp ${CAPSULE_ROOT}/src/overworld/overworld.cpp
      ${CAPSULE_ROOT}/src/hal/common/vram_queue.cpp
      ${CAPSULE_GENERATED_DIR}/test_assets.cpp ${CAPSULE_GENERATED_DIR}/test_world.cpp
      ${CAPSULE_GENERATED_DIR}/test_world_ids.h ${CAPSULE_GENERATED_DIR}/test_map_scripts.cpp
      ${CAPSULE_GENERATED_DIR}/test_map_script_ids.h
      ${CAPSULE_GENERATED_DIR}/field_profiles/reordered_frame.cpp
      ${CAPSULE_GENERATED_DIR}/field_profiles/reordered_hooks.h)
   target_include_directories(capsule_field_profile_tests PRIVATE include ${CAPSULE_GENERATED_DIR}
      ${CAPSULE_GENERATED_DIR}/field_profiles)
   target_link_libraries(capsule_field_profile_tests PRIVATE capsule_engine)
   target_compile_definitions(capsule_field_profile_tests PRIVATE CAPSULE_FIELD_TRACE)
   add_test(NAME field_profile_tests
            COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/field_trace.py check
                    ${CAPSULE_ROOT}/tests/data/field_profiles/reordered_trace_expected.txt
                    -- $<TARGET_FILE:capsule_field_profile_tests>)
   add_test(NAME field_compiler_tests COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_field_compiler.py)
   # D-36 §3.2 F2: the profile's fade and warp (tests/data/field_profiles/warps.json) on the same world, its hooks
   # tests/field_warp_tests.cpp's; the fade styles call by call; the trace shows the warp's phases and hooks
   add_custom_command(
      OUTPUT  ${CAPSULE_GENERATED_DIR}/field_profiles/warps_frame.cpp
              ${CAPSULE_GENERATED_DIR}/field_profiles/warps_hooks.h
      COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/field_compiler.py
            ${CAPSULE_ROOT}/tests/data/field_profiles/warps.json
            ${CAPSULE_GENERATED_DIR}/field_profiles/warps_frame.cpp
            --hooks ${CAPSULE_GENERATED_DIR}/field_profiles/warps_hooks.h
      DEPENDS ${CAPSULE_FIELD_COMPILER_DEPENDS} ${CAPSULE_ROOT}/tests/data/field_profiles/warps.json
      COMMENT "Compiling the test warp profile")
   add_executable(capsule_field_warp_tests tests/field_warp_tests.cpp ${CAPSULE_ROOT}/src/overworld/overworld.cpp
      ${CAPSULE_ROOT}/src/overworld/fade.cpp ${CAPSULE_ROOT}/src/hal/common/vram_queue.cpp
      ${CAPSULE_GENERATED_DIR}/test_assets.cpp ${CAPSULE_GENERATED_DIR}/test_world.cpp
      ${CAPSULE_GENERATED_DIR}/test_world_ids.h ${CAPSULE_GENERATED_DIR}/test_map_scripts.cpp
      ${CAPSULE_GENERATED_DIR}/test_map_script_ids.h
      ${CAPSULE_GENERATED_DIR}/field_profiles/warps_frame.cpp
      ${CAPSULE_GENERATED_DIR}/field_profiles/warps_hooks.h)
   target_include_directories(capsule_field_warp_tests PRIVATE include ${CAPSULE_GENERATED_DIR}
      ${CAPSULE_GENERATED_DIR}/field_profiles)
   target_link_libraries(capsule_field_warp_tests PRIVATE capsule_engine)
   target_compile_definitions(capsule_field_warp_tests PRIVATE CAPSULE_FIELD_TRACE)
   add_test(NAME field_warp_tests
            COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/field_trace.py check
                    ${CAPSULE_ROOT}/tests/data/field_profiles/warps_trace_expected.txt
                    -- $<TARGET_FILE:capsule_field_warp_tests>)
   # D-36 §3.2 F3: the step events and the field scripts' hooks (tests/data/field_profiles/steps.json), driven as a
   # game's own frame drives them
   add_custom_command(
      OUTPUT  ${CAPSULE_GENERATED_DIR}/field_profiles/steps_frame.cpp
              ${CAPSULE_GENERATED_DIR}/field_profiles/steps_hooks.h
      COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/field_compiler.py
            ${CAPSULE_ROOT}/tests/data/field_profiles/steps.json
            ${CAPSULE_GENERATED_DIR}/field_profiles/steps_frame.cpp
            --hooks ${CAPSULE_GENERATED_DIR}/field_profiles/steps_hooks.h
      DEPENDS ${CAPSULE_FIELD_COMPILER_DEPENDS} ${CAPSULE_ROOT}/tests/data/field_profiles/steps.json
      COMMENT "Compiling the test step events profile")
   add_executable(capsule_field_step_tests tests/field_step_tests.cpp ${CAPSULE_ROOT}/src/overworld/overworld.cpp
      ${CAPSULE_ROOT}/src/overworld/fade.cpp ${CAPSULE_ROOT}/src/hal/common/vram_queue.cpp
      ${CAPSULE_GENERATED_DIR}/test_assets.cpp ${CAPSULE_GENERATED_DIR}/test_world.cpp
      ${CAPSULE_GENERATED_DIR}/test_world_ids.h ${CAPSULE_GENERATED_DIR}/test_map_scripts.cpp
      ${CAPSULE_GENERATED_DIR}/test_map_script_ids.h
      ${CAPSULE_GENERATED_DIR}/field_profiles/steps_frame.cpp
      ${CAPSULE_GENERATED_DIR}/field_profiles/steps_hooks.h)
   target_include_directories(capsule_field_step_tests PRIVATE include ${CAPSULE_GENERATED_DIR}
      ${CAPSULE_GENERATED_DIR}/field_profiles)
   target_link_libraries(capsule_field_step_tests PRIVATE capsule_engine)
   add_test(NAME field_step_tests COMMAND capsule_field_step_tests)
   add_test(NAME map_tests COMMAND capsule_map_tests)
   add_test(NAME map_compiler_tests
            COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_map_compiler.py)
   add_test(NAME encounter_compiler_tests
            COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_encounter_compiler.py)
   # Connectors (D-10 section 4): attach points, schemas, the compilers' ids, hooks, outputs (tools/connectors.py)
   add_test(NAME connectors_tests
            COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_connectors.py)

   # Battle engine, creature records and goldens (cmake/parts/battle_tests.cmake).
   include(cmake/parts/battle_tests.cmake)
   # The bag, item use out of battle and the save image (cmake/parts/inventory_tests.cmake).
   include(cmake/parts/inventory_tests.cmake)
   # Transformation rules, forms and training values (cmake/parts/growth_tests.cmake).
   include(cmake/parts/growth_tests.cmake)
   # The Item action, recruitment and the storage boxes (cmake/parts/recruit_tests.cmake).
   include(cmake/parts/recruit_tests.cmake)
   # Unowned held items: the draws at a battle's start (cmake/parts/unowned_items_tests.cmake).
   include(cmake/parts/unowned_items_tests.cmake)
   # The save image's migrations, cut writes and failing reads (cmake/parts/save_tests.cmake).
   include(cmake/parts/save_tests.cmake)
   # F1: the lead rule, the encounter hooks and pipelines, the timed field effects (cmake/parts/field_tests.cmake).
   include(cmake/parts/field_tests.cmake)
   # Doors, override sets, direction grids, the draw order, animation targets (cmake/parts/doors_overrides_tests.cmake).
   include(cmake/parts/doors_overrides_tests.cmake)
   include(cmake/parts/map_view_tests.cmake)   # cell edits, layouts, ledges, the camera mover, window lines
   include(cmake/parts/world_tree_tests.cmake)   # worlds, regions, subregions and their rules
   include(cmake/parts/cell_interactions_tests.cmake)   # the world's cell interaction rules
   include(cmake/parts/frame_draw_tests.cmake)   # the per-frame gameplay draw
   # A review's engine findings: VM options, triggers, objects, text box styles (cmake/parts/field_options_tests.cmake).
   include(cmake/parts/field_options_tests.cmake)
   # Combination methods, previews, the Combination scope (cmake/parts/combine_tests.cmake).
   include(cmake/parts/combine_tests.cmake)
   # Presenter view on its neutral data set (tests/data/battle_presenters): the shared blend while presenters fade
   # (RA1).
   add_executable(capsule_presenter_view_tests
      tests/presenter_view_tests.cpp
      src/asset/asset.cpp
      src/battle/presenter_view.cpp
      src/gfx/background.cpp
      src/gfx/palette.cpp
      src/gfx/sprites.cpp
      src/seq/sequence.cpp
      src/seq/sequence_port_hal.cpp
      src/seq/sequence_game_default.cpp
      src/text/font.cpp
      src/text/print.cpp
      src/text/text_layer.cpp
      src/hal/soft/soft_video.cpp
      src/hal/common/vram_queue.cpp
      ${CAPSULE_GENERATED_DIR}/default_font.cpp)
   target_link_libraries(capsule_presenter_view_tests PRIVATE capsule_presenter_data)
   add_test(NAME presenter_view_tests COMMAND capsule_presenter_view_tests)

   # Script VM, flags and variables against the compiled test scripts (B-1, B-2).
   add_custom_command(
      OUTPUT  ${CAPSULE_GENERATED_DIR}/test_script.cpp ${CAPSULE_GENERATED_DIR}/test_script_ids.h
      COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/script_compiler.py
            ${CAPSULE_ROOT}/tests/data/scripts/scripts.json ${CAPSULE_GENERATED_DIR}/test_script.cpp
            --ids ${CAPSULE_GENERATED_DIR}/test_script_ids.h --depfile ${CAPSULE_GENERATED_DIR}/test_script.d
            --debug-names
      DEPENDS ${CAPSULE_TEXT_DEPENDS}
            ${CAPSULE_ROOT}/tools/script_compiler.py ${CAPSULE_ROOT}/tools/route_compiler.py
               ${CAPSULE_ROOT}/tools/asset_compiler.py
            ${CAPSULE_ROOT}/tools/sequence_compiler.py ${CAPSULE_ROOT}/tests/data/scripts/scripts.json
            ${CAPSULE_ROOT}/tests/data/scripts/assets.json
      DEPFILE ${CAPSULE_GENERATED_DIR}/test_script.d
      COMMENT "Compiling test scripts")
   add_custom_command(
      OUTPUT  ${CAPSULE_GENERATED_DIR}/test_script_assets.cpp
      COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/asset_compiler.py
            ${CAPSULE_ROOT}/tests/data/scripts/assets.json ${CAPSULE_GENERATED_DIR}/test_script_assets.cpp
      DEPENDS ${CAPSULE_TEXT_DEPENDS}
            ${CAPSULE_ROOT}/tools/asset_compiler.py ${CAPSULE_ROOT}/tests/data/scripts/assets.json
      COMMENT "Compiling test script assets")
   add_executable(capsule_script_tests
      tests/script_tests.cpp
      src/script/script_menu.cpp
      # The weak empty ports a game without methods or eggs links: the test's own port stubs replace them
      src/script/script_combine_none.cpp
      src/script/script_nursery_none.cpp
      src/script/script_contact_none.cpp
      src/asset/asset.cpp
      ${CAPSULE_TEST_RNG_SOURCES}
      src/script/script.cpp
      src/script/script_dispatch_all.cpp
      src/script/script_battle_none.cpp
      src/script/field_effects.cpp
      src/script/field_actions.cpp
      ${CAPSULE_GENERATED_DIR}/test_script.cpp
      ${CAPSULE_GENERATED_DIR}/test_script_ids.h
      ${CAPSULE_GENERATED_DIR}/test_script_assets.cpp)
   target_include_directories(capsule_script_tests PRIVATE include ${CAPSULE_GENERATED_DIR})
   target_link_libraries(capsule_script_tests PRIVATE capsule_options)
   add_test(NAME script_tests COMMAND capsule_script_tests)
   # The engine's script port with the real text layer: the box after a preview or a map plan change (RA1).
   add_executable(capsule_script_port_tests
      tests/script_port_tests.cpp
      src/asset/asset.cpp
      src/asset/asset_table_empty.cpp
      src/battle/battle_empty.cpp
      src/battle/layout_empty.cpp
      # the roll battle_empty.cpp draws with and the streams it reads (lld and ld64 need them even when unused)
      src/battle/pipeline_roll.cpp
      ${CAPSULE_TEST_RNG_SOURCES}
      src/gfx/background.cpp
      src/gfx/palette.cpp
      src/gfx/sprites.cpp
      src/monster/monster.cpp
      src/script/script_port_hal.cpp
      src/script/script_counter.cpp
      src/text/font.cpp
      src/text/print.cpp
      src/text/text_layer.cpp
      src/hal/soft/soft_video.cpp
      src/hal/common/vram_queue.cpp
      ${CAPSULE_GENERATED_DIR}/default_font.cpp)
   target_include_directories(capsule_script_port_tests PRIVATE include)
   target_link_libraries(capsule_script_port_tests PRIVATE capsule_options)
   add_test(NAME script_port_tests COMMAND capsule_script_port_tests)
   # Proportional text windows (capsule/text/window.h) on the software video model.
   add_executable(capsule_text_window_tests
      tests/text_window_tests.cpp
      src/text/window.cpp
      src/text/print.cpp
      src/hal/soft/soft_video.cpp
      src/hal/common/vram_queue.cpp)
   target_include_directories(capsule_text_window_tests PRIVATE include)
   target_link_libraries(capsule_text_window_tests PRIVATE capsule_options)
   add_test(NAME text_window_tests COMMAND capsule_text_window_tests)
   add_test(NAME script_compiler_tests
            COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_script_compiler.py)
   add_test(NAME event_compiler_tests
            COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_event_compiler.py)
   add_test(NAME object_compiler_tests
            COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_object_compiler.py)
   add_test(NAME location_compiler_tests
            COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_location_compiler.py)
   add_test(NAME build_settings_tests
            COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_build_settings.py)
   if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")   # Flatpaks are built on Linux only
      add_test(NAME flatpak_game_tests
               COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_flatpak_game.py)
   endif()
   # Text (C-2): code pages and fonts; the snapshot of every generated source.
   add_test(NAME text_encoder_tests
            COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_text_encoder.py)
   add_test(NAME font_compiler_tests
            COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_font_compiler.py)
   add_test(NAME text_route_tools_tests   # controls, proportional fonts, text tables, route steps
            COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_text_route_tools.py)
   add_test(NAME generated_snapshot_tests
            COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_generated_snapshot.py)
   # D-36: usage records, reports and the link comparison (tools/usage.py), each compiler's --usage
   add_test(NAME usage_tests COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_usage.py)
   # D-42: the GBA memory by owner, the memory budgets and the link launcher (tools/usage_memory.py, gba_link.py)
   add_test(NAME usage_memory_tests COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_usage_memory.py)
   # D-36 package 3: the exclusion manifest (tools/usage_exclude.py) and the script compiler's --exclude
   add_test(NAME usage_exclude_tests COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_usage_exclude.py)
   # D-36 §3.1 G0: the party part of a record layout and the layout-only compile (tools/layout_compiler.py)
   add_test(NAME layout_compiler_tests COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_layout_compiler.py)
   # D-36 §3.1 G1: the pockets' rules, stores and the inventory-only compile (tools/inventory_compiler.py)
   add_test(NAME inventory_compiler_tests COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_inventory_compiler.py)
   # step 3B: a headless build of the engine with every excludable module left out (tests/exclude_build): its game
   # reaches the code with cut points, so the link fails if one is missing; it builds on the host, so only the
   # headless configuration runs it (one more engine library build)
   if(CAPSULE_PLATFORM STREQUAL "headless")
      add_test(NAME exclude_build
               COMMAND ${CMAKE_CTEST_COMMAND} --build-and-test ${CAPSULE_ROOT}/tests/exclude_build
                       ${CMAKE_BINARY_DIR}/exclude_build --build-generator ${CMAKE_GENERATOR}
                       --build-options -DCAPSULE_PLATFORM=headless -DCAPSULE_ENGINE_DIR=${CAPSULE_ROOT}
                                       -DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}
                                       -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
                                       -DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER})
      set_tests_properties(exclude_build PROPERTIES TIMEOUT 1800)
   endif()
   # D-36 package 2: the field script VM's opcode table (src/script/script_vm.json, tools/script_vm.py)
   add_test(NAME script_vm_tests COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_script_vm.py)
   # RP: the sample projects (apps/*/sample.json) stay copyable: paths out of an app lead only to the files
   # its shared templates list, and its libraries are ones every game may link (docs/APPS.md, Sample projects).
   add_test(NAME sample_project_tests
            COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_sample_projects.py)

   # Code style (project rules: 3-space indents, braces on their own line, names, annotations, no magic numbers).
   add_test(NAME style_check
            COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/ci/check_style.py
                    ${CAPSULE_ROOT}/src ${CAPSULE_ROOT}/include ${CAPSULE_ROOT}/apps
                    ${CAPSULE_ROOT}/tests ${CAPSULE_ROOT}/tools ${CAPSULE_ROOT}/cmake
                    ${CAPSULE_ROOT}/CMakeLists.txt)
   add_test(NAME style_check_tests
            COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_check_style.py)

   # Code map (project instruction: track code structure and locations): CODE_MAP.md must match the code.
   add_test(NAME code_map_check
            COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/ci/code_map.py check --root ${CAPSULE_ROOT})
   add_test(NAME code_map_tests
            COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_code_map.py)

   # Tests that build the VRAM queue themselves use the cache overrides, if any.
   foreach(t capsule_soft_video_tests capsule_vram_tests capsule_asset_tests capsule_map_tests
             capsule_presenter_view_tests capsule_script_port_tests)
      target_compile_definitions(${t} PRIVATE ${CAPSULE_BUILD_SETTING_TEST_DEFS})
   endforeach()
endif()

# Fragments that add to the targets above (empty until their packages fill them).
include(cmake/parts/effect.cmake)   # effect VM
include(cmake/parts/bench.cmake)    # battle test bench (apps/battle_bench)
include(cmake/parts/ui.cmake)       # the ui module (menus, lists, key repeat, scroll arrows), its tests, sandbox
include(cmake/parts/clock.cmake)    # M6a K1: the clocks and the real-time clock HAL, their tests
include(cmake/parts/plots.cmake)    # M6a K2: the plots, their tests
include(cmake/parts/bestiary.cmake)   # D-45: the bestiary: its compiler and runtime tests, smoke test, sandbox
include(cmake/parts/screen.cmake)   # full-screen scenes (layers, sprites, tasks, fades, field return)
include(cmake/parts/vm_ext.cmake)      # VM extension manifests, generated dispatch, checks
include(cmake/parts/anim.cmake)     # the scene kit's animation-script player, its tests, viewer, sandbox
include(cmake/parts/audio.cmake)       # the audio core, its compiler and tests
include(cmake/parts/audio_hal.cmake)   # audio backends, output model, audio_render, test/sandbox apps (after audio.cmake)
include(cmake/parts/battle_vm.cmake)   # the battle script machine, the controller channel, their tests, sandbox
capsule_transfer_tests()            # record transfer v2 tests (cmake/parts/transfer.cmake)

# RG: games outside the engine, built with the engine's own presets (the umbrella's `./build PRESET --game
# <folder>` passes the folder and turns CAPSULE_ENGINE_TESTS off, so only the engine library and the game build).
# Each entry is a game folder laid out like the apps (reference/project.json, data/, src/), e.g. one the Studio's
# New game made; a relative folder is taken from the engine's folder. Not built headless, like every game.
set(CAPSULE_GAMES "" CACHE STRING "Game folders (each with reference/project.json) to build beside the engine")
if(NOT CAPSULE_PLATFORM STREQUAL "headless")
   foreach(game_folder ${CAPSULE_GAMES})
      file(TO_CMAKE_PATH "${game_folder}" game_folder)   # Windows folders come with backslashes (build.cmd)
      get_filename_component(game_folder ${game_folder} ABSOLUTE BASE_DIR ${CAPSULE_ROOT})
      if(NOT EXISTS ${game_folder}/reference/project.json)
         message(FATAL_ERROR "CAPSULE_GAMES: ${game_folder} has no reference/project.json")
      endif()
      capsule_game(${game_folder})
   endforeach()
endif()

# A parent repository (the engine as a subproject) calls the engine's functions (capsule_game(),
# capsule_battle_test(), capsule_battle_bench(), capsule_rng(), ...) in its own directory: hand it the variables
# they read.
if(NOT PROJECT_IS_TOP_LEVEL)
   foreach(var CAPSULE_ROOT CAPSULE_PLATFORM CAPSULE_GENERATED_DIR CAPSULE_TEXT_DEPENDS
               CAPSULE_BATTLE_SOURCES CAPSULE_BATTLE_COMPILER_DEPENDS
               CAPSULE_RNG_STREAM_SOURCES CAPSULE_RNG_DEFAULT_SOURCE CAPSULE_RNG_SOURCES CAPSULE_TEST_RNG_SOURCES
               CAPSULE_RUNTIME_SOURCES CAPSULE_BUILD_SETTING_ARGS CAPSULE_BUILD_SETTING_TEST_DEFS
               CAPSULE_TRANSFER_DEPENDS CAPSULE_EFFECT_COMPILER_DEPENDS
               CAPSULE_BENCH_SOURCES CAPSULE_BENCH_TOOL CAPSULE_BENCH_HOST_FUNCTIONS
               CAPSULE_INVENTORY_SOURCES CAPSULE_SCRIPT_ITEMS_SOURCES CAPSULE_GROWTH_SOURCES
               CAPSULE_GROWTH_DEFAULT_SOURCES
               CAPSULE_AUDIO_HOOK_SOURCES CAPSULE_AUDIO_MODEL_SOURCES CAPSULE_AUDIO_HEADLESS_SOURCES
               CAPSULE_GBA_ROM_WINDOW_MB Python3_EXECUTABLE)
      set(${var} "${${var}}" PARENT_SCOPE)
   endforeach()
   # P-10: the parent's games are LTO builds on the GBA too.
   if(CAPSULE_PLATFORM STREQUAL "gba")
      set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON PARENT_SCOPE)
   endif()
endif()
