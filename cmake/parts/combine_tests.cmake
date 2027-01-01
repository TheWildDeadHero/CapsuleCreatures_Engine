# Combination tests (B1, D-28 section 1): the C++ program on the neutral fixture tests/data/combine and the
# compiler's Python tests (tools/battlec/combine.py, the effect and script compilers' combine parts). Included from
# CMakeLists.txt's test section.

# Previews, the Combination scope, inheritance, moves, consumed and kept inputs (the field context, the boxes).
capsule_battle_test(combine_tests ${CAPSULE_ROOT}/tests/data/combine/battle.json
                    SOURCES tests/combine_tests.cpp
                    DIR combine)
add_test(NAME battle_combine_tests
         COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_battle_combine.py)

# One set of conditions everywhere: odds, fees, rules, picks, requirements and recipe conditions over stats, genes,
# list elements, types, moves, passives, flags and variables, and rules with a chance, on tests/data/combine_conditions
# with its script bank (the flags' references without a field action); the script VM is the test's stand-in.
add_custom_command(
   OUTPUT  ${CAPSULE_GENERATED_DIR}/combine_conditions_script.cpp
         ${CAPSULE_GENERATED_DIR}/combine_conditions_script_ids.h
   COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/script_compiler.py
         ${CAPSULE_ROOT}/tests/data/combine_conditions/scripts.json
         ${CAPSULE_GENERATED_DIR}/combine_conditions_script.cpp
         --ids ${CAPSULE_GENERATED_DIR}/combine_conditions_script_ids.h
         --depfile ${CAPSULE_GENERATED_DIR}/combine_conditions_script.d
   DEPENDS ${CAPSULE_TEXT_DEPENDS} ${CAPSULE_ROOT}/tools/script_compiler.py ${CAPSULE_ROOT}/tools/save_shape.py
         ${CAPSULE_BATTLE_COMPILER_DEPENDS} ${CAPSULE_ROOT}/tests/data/combine_conditions/scripts.json
   DEPFILE ${CAPSULE_GENERATED_DIR}/combine_conditions_script.d
   COMMENT "Compiling the combination conditions fixture's scripts")
capsule_battle_test(combine_condition_tests ${CAPSULE_ROOT}/tests/data/combine_conditions/battle.json
                    SOURCES tests/combine_condition_tests.cpp src/script/field_actions.cpp
                            ${CAPSULE_GENERATED_DIR}/combine_conditions_script.cpp
                            ${CAPSULE_GENERATED_DIR}/combine_conditions_script_ids.h
                    DIR combine_conditions)
target_include_directories(capsule_combine_condition_tests PRIVATE ${CAPSULE_GENERATED_DIR})
add_test(NAME battle_combine_condition_tests
         COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_battle_combine_conditions.py)

# Ingredients: item slots with quantities, what happens to each input, one-record and item-only methods, held items
# and the default combine port with a bag, on tests/data/combine_ingredients; the text box is the test's stand-in.
capsule_battle_test(combine_ingredient_tests ${CAPSULE_ROOT}/tests/data/combine_ingredients/battle.json
                    SOURCES tests/combine_ingredient_tests.cpp src/script/script_combine.cpp
                            src/script/script_menu.cpp
                    DIR combine_ingredients)
add_test(NAME battle_combine_ingredient_tests
         COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_battle_combine_ingredients.py)

# Several results: the options of a preview, the player's, a weighted draw's and the heaviest one, picks that give every
# member, chances and random picks among them, the nursery and the default combine port's menu of results, on
# tests/data/combine_results; the text box is the test's stand-in.
capsule_battle_test(combine_result_tests ${CAPSULE_ROOT}/tests/data/combine_results/battle.json
                    SOURCES tests/combine_result_tests.cpp src/script/script_combine.cpp
                            src/script/script_menu.cpp
                    DIR combine_results)
add_test(NAME battle_combine_result_tests
         COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_battle_combine_results.py)

# Lists: what the result inherits by choice besides its moves (values with amounts, a per-stat role's places), the
# formula, the choosers list after list, the nursery and the default combine port's menus, on tests/data/combine_lists;
# the text box is the test's stand-in.
capsule_battle_test(combine_list_tests ${CAPSULE_ROOT}/tests/data/combine_lists/battle.json
                    SOURCES tests/combine_list_tests.cpp src/script/script_combine.cpp
                            src/script/script_menu.cpp
                    DIR combine_lists)
add_test(NAME battle_combine_list_tests
         COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_battle_combine_lists.py)

# B2 (D-28 sections 2 and 3): eggs, the nursery, the egg cycle and the checks through a StepScope, the nursery
# port and the save image's Nursery section on the same fixture with its scripts (tests/data/combine/scripts.json:
# the step effects' counters, egg_member, the hatch script); the script VM's variables, the overworld runner and the
# text box are the test's stand-ins (tests/nursery_tests.cpp). The compiler sides in Python. C9: the default combine
# port (`combine open` draws after yes) and the encounter lead (eggs never lead) too.
add_custom_command(
   OUTPUT  ${CAPSULE_GENERATED_DIR}/combine_script.cpp ${CAPSULE_GENERATED_DIR}/combine_script_ids.h
   COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/script_compiler.py
         ${CAPSULE_ROOT}/tests/data/combine/scripts.json ${CAPSULE_GENERATED_DIR}/combine_script.cpp
         --ids ${CAPSULE_GENERATED_DIR}/combine_script_ids.h --depfile ${CAPSULE_GENERATED_DIR}/combine_script.d
   DEPENDS ${CAPSULE_TEXT_DEPENDS} ${CAPSULE_ROOT}/tools/script_compiler.py ${CAPSULE_ROOT}/tools/save_shape.py
         ${CAPSULE_BATTLE_COMPILER_DEPENDS} ${CAPSULE_ROOT}/tests/data/combine/scripts.json
   DEPFILE ${CAPSULE_GENERATED_DIR}/combine_script.d
   COMMENT "Compiling the combination fixture's scripts")
capsule_battle_test(nursery_tests ${CAPSULE_ROOT}/tests/data/combine/battle.json
                    SOURCES tests/nursery_tests.cpp src/battle/step_effects.cpp src/script/step_effects.cpp
                            src/script/field_effects.cpp src/script/script_nursery.cpp src/script/script_menu.cpp
                            src/script/script_combine.cpp
                            # C9: the encounter lead (eggs never lead) with what its rolls read
                            src/battle/encounter_lead.cpp src/encounter/encounter.cpp src/map/map.cpp
                            src/map/world_empty.cpp src/gfx/background.cpp src/gfx/palette.cpp
                            src/hal/common/vram_queue.cpp src/hal/soft/soft_video.cpp
                            src/inventory/use.cpp src/save/save.cpp src/hal/common/save_memory.cpp
                            ${CAPSULE_GENERATED_DIR}/combine_script.cpp ${CAPSULE_GENERATED_DIR}/combine_script_ids.h
                    DIR combine_nursery)
target_include_directories(capsule_nursery_tests PRIVATE ${CAPSULE_GENERATED_DIR})

# C7 / C8: the default party statements (src/script/script_party.cpp: give into the party, the boxes, nowhere; an
# egg; heal; the counts; the move search; the stash) on the combination fixture (boxes and eggs).
capsule_battle_test(script_party_defaults_tests ${CAPSULE_ROOT}/tests/data/combine/battle.json
                    SOURCES tests/script_party_defaults_tests.cpp src/script/script_party.cpp
                            src/script/script_party_find.cpp src/script/script_party_stash.cpp
                            src/script/script_party_stash_buffer.cpp src/script/script_boxes_find.cpp
                            src/script/script_boxes_store.cpp
                    DIR script_party_defaults)
add_test(NAME battle_nursery_tests
         COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_battle_nursery.py)

# C9 (the D-28 review): the Starter's Grove (two slots, same kin, the first held record's base stage as the egg) on
# the Starter's data library (cmake/parts/battle_tests.cmake capsule_starter_data).
add_executable(capsule_starter_grove_tests tests/starter_grove_tests.cpp)
target_link_libraries(capsule_starter_grove_tests PRIVATE capsule_starter_data)
add_test(NAME starter_grove_tests COMMAND capsule_starter_grove_tests)

# Several nurseries and inputs out of the storage boxes (tests/data/combine_nurseries: the combination fixture with
# three nurseries): each nursery apart, two on one step effect, the default nursery and combine ports. The script VM's
# variables, the overworld runner and the text box are the test's stand-ins.
add_custom_command(
   OUTPUT  ${CAPSULE_GENERATED_DIR}/nurseries_script.cpp ${CAPSULE_GENERATED_DIR}/nurseries_script_ids.h
   COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/script_compiler.py
         ${CAPSULE_ROOT}/tests/data/combine_nurseries/scripts.json ${CAPSULE_GENERATED_DIR}/nurseries_script.cpp
         --ids ${CAPSULE_GENERATED_DIR}/nurseries_script_ids.h
         --depfile ${CAPSULE_GENERATED_DIR}/nurseries_script.d
   DEPENDS ${CAPSULE_TEXT_DEPENDS} ${CAPSULE_ROOT}/tools/script_compiler.py ${CAPSULE_ROOT}/tools/save_shape.py
         ${CAPSULE_BATTLE_COMPILER_DEPENDS} ${CAPSULE_ROOT}/tests/data/combine_nurseries/scripts.json
   DEPFILE ${CAPSULE_GENERATED_DIR}/nurseries_script.d
   COMMENT "Compiling the nurseries fixture's scripts")
capsule_battle_test(nurseries_tests ${CAPSULE_ROOT}/tests/data/combine_nurseries/battle.json
                    SOURCES tests/nurseries_tests.cpp src/battle/step_effects.cpp src/script/step_effects.cpp
                            src/script/field_effects.cpp src/script/script_nursery.cpp src/script/script_menu.cpp
                            src/script/script_combine.cpp
                            ${CAPSULE_GENERATED_DIR}/nurseries_script.cpp
                            ${CAPSULE_GENERATED_DIR}/nurseries_script_ids.h
                    DIR combine_nurseries)
target_include_directories(capsule_nurseries_tests PRIVATE ${CAPSULE_GENERATED_DIR})
add_test(NAME battle_nurseries_tests
         COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_battle_nurseries.py)

# The Nursery section between builds with one nursery and with several: one source built on both fixtures, reading the
# images tests/nursery_images.py lays out.
foreach(fixture combine combine_nurseries)
   set(images ${CAPSULE_GENERATED_DIR}/${fixture}_images.h)
   set(battle ${CAPSULE_ROOT}/tests/data/${fixture}/battle.json)
   add_custom_command(
      OUTPUT  ${images}
      COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/nursery_images.py ${battle} ${images}
      DEPENDS ${CAPSULE_ROOT}/tests/nursery_images.py ${CAPSULE_ROOT}/tools/save_layout.py ${battle}
            ${CAPSULE_ROOT}/tests/data/${fixture}/structure.json ${CAPSULE_BATTLE_COMPILER_DEPENDS}
            ${CAPSULE_TEXT_DEPENDS}
      COMMENT "Laying out the ${fixture} fixture's nursery images")
   set(name ${fixture}_save_tests)
   capsule_battle_test(${name} ${battle}
                       SOURCES tests/nursery_save_tests.cpp src/save/save.cpp src/hal/common/save_memory.cpp
                               src/script/script_empty.cpp ${images}
                       DIR ${name})
   target_compile_definitions(capsule_${name} PRIVATE CAPSULE_NURSERY_IMAGES="${images}")
endforeach()

# Contact lists and calls (tests/data/calls: the combination fixture's species with the structure's `calls`): the
# lists, the outgoing and incoming methods, the events' scripts, the default contact port, and the save image's
# Contacts section with the images tests/calls_images.py lays out. The script VM's variables, the overworld runner and
# the text box are the test's stand-ins.
add_custom_command(
   OUTPUT  ${CAPSULE_GENERATED_DIR}/calls_script.cpp ${CAPSULE_GENERATED_DIR}/calls_script_ids.h
   COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/script_compiler.py
         ${CAPSULE_ROOT}/tests/data/calls/scripts.json ${CAPSULE_GENERATED_DIR}/calls_script.cpp
         --ids ${CAPSULE_GENERATED_DIR}/calls_script_ids.h --depfile ${CAPSULE_GENERATED_DIR}/calls_script.d
   DEPENDS ${CAPSULE_TEXT_DEPENDS} ${CAPSULE_ROOT}/tools/script_compiler.py ${CAPSULE_ROOT}/tools/save_shape.py
         ${CAPSULE_BATTLE_COMPILER_DEPENDS} ${CAPSULE_ROOT}/tests/data/calls/scripts.json
   DEPFILE ${CAPSULE_GENERATED_DIR}/calls_script.d
   COMMENT "Compiling the calls fixture's scripts")
add_custom_command(
   OUTPUT  ${CAPSULE_GENERATED_DIR}/calls_images.h
   COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/calls_images.py ${CAPSULE_ROOT}/tests/data/calls/battle.json
         ${CAPSULE_GENERATED_DIR}/calls_images.h
   DEPENDS ${CAPSULE_ROOT}/tests/calls_images.py ${CAPSULE_ROOT}/tools/save_layout.py
         ${CAPSULE_ROOT}/tests/data/calls/battle.json ${CAPSULE_ROOT}/tests/data/calls/structure.json
         ${CAPSULE_BATTLE_COMPILER_DEPENDS} ${CAPSULE_TEXT_DEPENDS}
   COMMENT "Laying out the calls fixture's save images")
capsule_battle_test(call_tests ${CAPSULE_ROOT}/tests/data/calls/battle.json
                    SOURCES tests/call_tests.cpp src/battle/step_effects.cpp src/script/step_effects.cpp
                            src/script/field_effects.cpp src/script/script_contact.cpp src/script/script_menu.cpp
                            src/script/script_boxes.cpp src/script/script_boxes_store.cpp
                            src/script/field_actions.cpp
                            src/save/save.cpp src/hal/common/save_memory.cpp
                            ${CAPSULE_GENERATED_DIR}/calls_script.cpp ${CAPSULE_GENERATED_DIR}/calls_script_ids.h
                            ${CAPSULE_GENERATED_DIR}/calls_images.h
                    DIR calls)
target_include_directories(capsule_call_tests PRIVATE ${CAPSULE_GENERATED_DIR})
add_test(NAME battle_calls_tests
         COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_battle_calls.py)
