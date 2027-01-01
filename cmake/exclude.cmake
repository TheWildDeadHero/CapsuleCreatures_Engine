# D-36 package 3 step 3B (docs/USAGE.md "Exclusion manifest"): compiling excluded engine modules out.
#
# A parent build sets CAPSULE_EXCLUDE to its game's capsule.exclude/1 manifest before add_subdirectory() of the
# engine (one game per build folder). The engine library then leaves out the excluded modules' sources, and the
# generated header capsule/exclude_config.h tells the always-compiled code that reaches them (its cut points) which
# are out, as `inline constexpr bool` constants used with `if constexpr`. Without a manifest every constant is false
# and the library is the whole engine.
#
# D-52: the manifest's effect VM items (effect_ops, effect_refs, effect_hooks) become constants of the same header
# (kEffectOpRecruitRate, kEffectRefMapKind, kEffectHookRecruited, ...) that the battle module's cut points read: an
# excluded op, read or hook costs no code. The battle compiler refuses battle data whose logic uses one.
#
# D-53: every effect VM item can be excluded: the lists are every entry of include/capsule/battle/effect.h's Op, Ref
# and Hook enums, read from the header here (and by tools/usage_exclude.py), and the header also gets them as arrays
# in enum order (kEffectOps, kEffectRefs, kEffectHooks) for capsule/battle/effect_cuts.h.

## The modules a game can exclude (tools/usage_exclude.py EXCLUDABLE_MODULES; tests/test_usage_exclude.py compares).
set(CAPSULE_EXCLUDABLE_MODULES combine growth monster seq storage)
## D-53: the header whose enums are the effect VM items (Op, Ref, Hook).
set(CAPSULE_EFFECT_HEADER ${CMAKE_CURRENT_LIST_DIR}/../include/capsule/battle/effect.h)

# The entries of one of effect.h's `enum class NAME : uint8_t` lists, in order (without the NUM_ count).
# @param header  effect.h
# @param enum    the enum's name (Op, Ref, Hook)
# @param out     the variable to set
function(capsule_exclude_effect_enum header enum out)
   file(READ ${header} text)
   string(REGEX MATCH "enum class ${enum} : uint8_t\n{\n[^}]*\n};" block "${text}")
   if(NOT block)
      message(FATAL_ERROR "cmake/exclude.cmake: ${header} has no enum class ${enum}")
   endif()
   # an entry is a line of its own: three spaces, a CamelCase name and a comma (comment lines start with ///)
   string(REGEX MATCHALL "\n   [A-Z][A-Za-z0-9]*," lines "${block}")
   set(names)
   foreach(line ${lines})
      string(REGEX REPLACE "[\n ,]" "" name "${line}")
      list(APPEND names ${name})
   endforeach()
   set(${out} ${names} PARENT_SCOPE)
endfunction()

## The manifest lists of the effect items, each one's enum, constant prefix in capsule/exclude_config.h, the array of
## its constants and the spelling its names take (the effect compiler's: ops as the enum, reads and hooks in
## snake_case; tools/usage_exclude.py EFFECT_LISTS).
set(CAPSULE_EXCLUDE_EFFECT_LISTS effect_ops effect_refs effect_hooks)
set(CAPSULE_EXCLUDE_EFFECT_ENUM_effect_ops Op)
set(CAPSULE_EXCLUDE_EFFECT_ENUM_effect_refs Ref)
set(CAPSULE_EXCLUDE_EFFECT_ENUM_effect_hooks Hook)
set(CAPSULE_EXCLUDE_EFFECT_PREFIX_effect_ops kEffectOp)
set(CAPSULE_EXCLUDE_EFFECT_PREFIX_effect_refs kEffectRef)
set(CAPSULE_EXCLUDE_EFFECT_PREFIX_effect_hooks kEffectHook)
set(CAPSULE_EXCLUDE_EFFECT_ARRAY_effect_ops kEffectOps)
set(CAPSULE_EXCLUDE_EFFECT_ARRAY_effect_refs kEffectRefs)
set(CAPSULE_EXCLUDE_EFFECT_ARRAY_effect_hooks kEffectHooks)
set(CAPSULE_EXCLUDE_EFFECT_SPELLING_effect_ops "^[A-Z][A-Za-z0-9]*$")
set(CAPSULE_EXCLUDE_EFFECT_SPELLING_effect_refs "^[a-z][a-z0-9_]*$")
set(CAPSULE_EXCLUDE_EFFECT_SPELLING_effect_hooks "^[a-z][a-z0-9_]*$")
## The excludable items of each list: every enum entry, in C++ spelling and enum order.
foreach(key ${CAPSULE_EXCLUDE_EFFECT_LISTS})
   capsule_exclude_effect_enum(${CAPSULE_EFFECT_HEADER} ${CAPSULE_EXCLUDE_EFFECT_ENUM_${key}}
                               CAPSULE_EXCLUDE_EFFECT_EXCLUDABLE_${key})
endforeach()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CAPSULE_EFFECT_HEADER})
set(CAPSULE_EXCLUDE "" CACHE FILEPATH
    "Engine: a capsule.exclude/1 manifest whose modules the library leaves out (one game per build folder)")

# Reads the manifest's modules.
# @param path  the manifest
# @param out   the variable to set (the excluded modules)
function(capsule_exclude_read path out)
   if(NOT EXISTS ${path})
      message(FATAL_ERROR "CAPSULE_EXCLUDE: ${path} does not exist")
   endif()
   file(READ ${path} json)
   string(JSON schema ERROR_VARIABLE err GET "${json}" schema)
   if(err OR NOT schema STREQUAL "capsule.exclude/1")
      message(FATAL_ERROR "CAPSULE_EXCLUDE: ${path} is not a capsule.exclude/1 manifest")
   endif()
   set(modules)
   string(JSON count ERROR_VARIABLE err LENGTH "${json}" modules)
   if(NOT err AND count GREATER 0)
      math(EXPR last "${count} - 1")
      foreach(i RANGE ${last})
         string(JSON name GET "${json}" modules ${i} name)
         if(name IN_LIST CAPSULE_EXCLUDABLE_MODULES)
            list(APPEND modules ${name})
         elseif(EXISTS ${CAPSULE_ROOT}/src/${name})
            message(FATAL_ERROR "CAPSULE_EXCLUDE: module ${name} cannot be excluded "
                                "(excludable: ${CAPSULE_EXCLUDABLE_MODULES})")
         else()
            message(WARNING "CAPSULE_EXCLUDE: this engine has no module ${name} (a stale exclusion)")
         endif()
      endforeach()
   endif()
   list(REMOVE_DUPLICATES modules)
   set(${out} ${modules} PARENT_SCOPE)
endfunction()

# Reads one of the manifest's effect lists (D-52): the names this engine can exclude, as their enum entries (D-53:
# every entry; a name it does not have is a warning: a stale or misspelt exclusion).
# @param path  the manifest
# @param key   the list (effect_ops, effect_refs or effect_hooks)
# @param out   the variable to set (the excluded items' enum entries)
function(capsule_exclude_read_effect path key out)
   file(READ ${path} json)
   set(names)
   string(JSON count ERROR_VARIABLE err LENGTH "${json}" ${key})
   if(NOT err AND count GREATER 0)
      math(EXPR last "${count} - 1")
      foreach(i RANGE ${last})
         string(JSON name GET "${json}" ${key} ${i} name)
         capsule_exclude_camel(${name} entry)
         if(name MATCHES "${CAPSULE_EXCLUDE_EFFECT_SPELLING_${key}}" AND
            entry IN_LIST CAPSULE_EXCLUDE_EFFECT_EXCLUDABLE_${key})
            list(APPEND names ${entry})
         else()
            message(WARNING "CAPSULE_EXCLUDE: ${key} ${name}: the effect VM has no such item (a stale exclusion; "
                            "the items are the ${CAPSULE_EXCLUDE_EFFECT_ENUM_${key}} entries of ${CAPSULE_EFFECT_HEADER})")
         endif()
      endforeach()
   endif()
   list(REMOVE_DUPLICATES names)
   set(${out} ${names} PARENT_SCOPE)
endfunction()

# An effect item's name as a constant's suffix: each word's first letter upper-case (map_kind -> MapKind, RecruitRate
# stays).
# @param name  the name
# @param out   the variable to set
function(capsule_exclude_camel name out)
   string(REPLACE "_" ";" words ${name})
   set(text)
   foreach(word ${words})
      string(SUBSTRING ${word} 0 1 first)
      string(SUBSTRING ${word} 1 -1 rest)
      string(TOUPPER ${first} first)
      string(APPEND text ${first}${rest})
   endforeach()
   set(${out} ${text} PARENT_SCOPE)
endfunction()

# Writes capsule/exclude_config.h (only when its text changes, so the sources that include it rebuild only then).
# @param dir      the include folder it goes in
# @param modules  the excluded modules
function(capsule_exclude_header dir modules)
   set(text "// Generated by the engine's cmake/exclude.cmake from CAPSULE_EXCLUDE: do not edit.\n")
   string(APPEND text "#pragma once\n\n")
   string(APPEND text "/// D-36 package 3: the engine modules this build leaves out (the cut points read these).\n")
   string(APPEND text "namespace capsule::exclude\n{\n")
   foreach(module ${CAPSULE_EXCLUDABLE_MODULES})
      # the constant's name: k + the module's name with its first letter upper-case (kSeq, kStorage)
      string(SUBSTRING ${module} 0 1 first)
      string(SUBSTRING ${module} 1 -1 rest)
      string(TOUPPER ${first} first)
      if(module IN_LIST modules)
         set(value true)
      else()
         set(value false)
      endif()
      string(APPEND text "inline constexpr bool k${first}${rest} = ${value};   ///< module ${module} is left out\n")
   endforeach()
   # D-52 / D-53: the effect VM items (CAPSULE_EXCLUDED_<list>: the caller's variables, as enum entries): a constant
   # per item, then the list's constants as an array in enum order (capsule/battle/effect_cuts.h checks its length)
   string(APPEND text "\n/// D-52 / D-53: the effect VM items this build leaves out (the effect cut points read these).\n")
   foreach(key ${CAPSULE_EXCLUDE_EFFECT_LISTS})
      set(prefix ${CAPSULE_EXCLUDE_EFFECT_PREFIX_${key}})
      set(entries)
      foreach(item ${CAPSULE_EXCLUDE_EFFECT_EXCLUDABLE_${key}})
         if(item IN_LIST CAPSULE_EXCLUDED_${key})
            set(value true)
         else()
            set(value false)
         endif()
         string(APPEND text "inline constexpr bool ${prefix}${item} = ${value};   ///< ${key} ${item} is left out\n")
         string(APPEND entries "   ${prefix}${item},\n")
      endforeach()
      string(APPEND text "/// The ${key} constants in effect::${CAPSULE_EXCLUDE_EFFECT_ENUM_${key}} order.\n"
                         "inline constexpr bool ${CAPSULE_EXCLUDE_EFFECT_ARRAY_${key}}[] = {\n${entries}};\n")
   endforeach()
   string(APPEND text "} // namespace capsule::exclude\n")
   file(CONFIGURE OUTPUT ${dir}/capsule/exclude_config.h CONTENT "${text}")
endfunction()

# Leaves the excluded modules' sources (src/<module>/) out of the engine library. Deferred to the end of the
# engine's folder, after every part has added its sources.
function(capsule_exclude_apply)
   if(NOT CAPSULE_EXCLUDED_MODULES)
      return()
   endif()
   get_target_property(sources capsule_engine SOURCES)
   set(kept)
   set(dropped 0)
   foreach(source ${sources})
      get_filename_component(full ${source} ABSOLUTE BASE_DIR ${CAPSULE_ROOT})
      set(out FALSE)
      foreach(module ${CAPSULE_EXCLUDED_MODULES})
         string(FIND "${full}" "${CAPSULE_ROOT}/src/${module}/" at)
         if(at EQUAL 0)
            set(out TRUE)
         endif()
      endforeach()
      if(out)
         math(EXPR dropped "${dropped} + 1")
      else()
         list(APPEND kept ${source})
      endif()
   endforeach()
   # the library's default script dispatch (every module op) without the manifest's script ops, whose handlers reach
   # the excluded modules (a game's own table, from its scripts' usage, takes its place at link as before)
   set(dispatch ${CMAKE_CURRENT_BINARY_DIR}/exclude_include/script_dispatch_excluded.cpp)
   add_custom_command(
      OUTPUT  ${dispatch}
      COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/script_vm.py dispatch --exclude ${CAPSULE_EXCLUDE}
            --out ${dispatch}
      DEPENDS ${CAPSULE_ROOT}/tools/script_vm.py ${CAPSULE_ROOT}/tools/vm_ext.py
            ${CAPSULE_ROOT}/src/script/script_vm.json ${CAPSULE_EXCLUDE}
      COMMENT "Writing the engine's script dispatch without the excluded ops"
      VERBATIM)
   list(REMOVE_ITEM kept src/script/script_dispatch_all.cpp)
   list(APPEND kept ${dispatch})
   set_source_files_properties(${dispatch} PROPERTIES INCLUDE_DIRECTORIES ${CAPSULE_ROOT}/src/script)
   set_property(TARGET capsule_engine PROPERTY SOURCES ${kept})
   message(STATUS "Engine: ${CAPSULE_EXCLUDE} leaves out ${CAPSULE_EXCLUDED_MODULES} (${dropped} sources)")
endfunction()

set(CAPSULE_EXCLUDED_MODULES)
foreach(key ${CAPSULE_EXCLUDE_EFFECT_LISTS})
   set(CAPSULE_EXCLUDED_${key})
endforeach()
if(CAPSULE_EXCLUDE)
   capsule_exclude_read(${CAPSULE_EXCLUDE} CAPSULE_EXCLUDED_MODULES)
   foreach(key ${CAPSULE_EXCLUDE_EFFECT_LISTS})
      capsule_exclude_read_effect(${CAPSULE_EXCLUDE} ${key} CAPSULE_EXCLUDED_${key})
      if(CAPSULE_EXCLUDED_${key})
         # D-53: a count (a game may leave out most of the effect VM); the header lists them
         list(LENGTH CAPSULE_EXCLUDED_${key} excluded)
         list(LENGTH CAPSULE_EXCLUDE_EFFECT_EXCLUDABLE_${key} all)
         message(STATUS "Engine: ${CAPSULE_EXCLUDE} leaves out ${excluded} of ${all} ${key}")
      endif()
   endforeach()
   set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CAPSULE_EXCLUDE})
endif()
# for capsule_game(), which a parent folder calls (this folder's variables are not visible there)
set_property(GLOBAL PROPERTY CAPSULE_EXCLUDED_MODULES "${CAPSULE_EXCLUDED_MODULES}")
capsule_exclude_header(${CMAKE_CURRENT_BINARY_DIR}/exclude_include "${CAPSULE_EXCLUDED_MODULES}")
target_include_directories(capsule_options INTERFACE ${CMAKE_CURRENT_BINARY_DIR}/exclude_include)
cmake_language(DEFER CALL capsule_exclude_apply)
