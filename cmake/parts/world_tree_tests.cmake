# Worlds tree tests: the fixture tests/data/world_tree (two worlds, three regions, five subregions over blank maps)
# through tools/world_tree.py into capsule/map/world_tree.h's tables (tests/world_tree_tests.cpp), and the tree's
# checks, resolution and output in Python (tests/test_world_tree.py).
# Included from CMakeLists.txt's test section.

set(CAPSULE_WORLD_TREE_DATA ${CAPSULE_ROOT}/tests/data/world_tree)
add_custom_command(
   OUTPUT  ${CAPSULE_GENERATED_DIR}/world_tree_world.cpp ${CAPSULE_GENERATED_DIR}/world_tree_world_ids.h
   COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/map_compiler.py
         ${CAPSULE_WORLD_TREE_DATA}/world.json ${CAPSULE_GENERATED_DIR}/world_tree_world.cpp --debug-names
         --depfile ${CAPSULE_GENERATED_DIR}/world_tree_world.d
         --world-ids ${CAPSULE_GENERATED_DIR}/world_tree_world_ids.h
   DEPENDS ${CAPSULE_ROOT}/tools/map_compiler.py ${CAPSULE_ROOT}/tools/world_tree.py
         ${CAPSULE_ROOT}/tools/event_compiler.py ${CAPSULE_WORLD_TREE_DATA}/world.json
   DEPFILE ${CAPSULE_GENERATED_DIR}/world_tree_world.d
   COMMENT "Compiling the worlds tree fixture's world")
add_executable(capsule_world_tree_tests
   tests/world_tree_tests.cpp
   src/map/map.cpp
   src/gfx/background.cpp
   src/gfx/palette.cpp
   src/hal/soft/soft_video.cpp
   src/hal/common/vram_queue.cpp
   ${CAPSULE_GENERATED_DIR}/world_tree_world.cpp
   ${CAPSULE_GENERATED_DIR}/world_tree_world_ids.h)
target_include_directories(capsule_world_tree_tests PRIVATE include ${CAPSULE_GENERATED_DIR})
target_link_libraries(capsule_world_tree_tests PRIVATE capsule_options)
add_test(NAME world_tree_tests COMMAND capsule_world_tree_tests)
add_test(NAME world_tree_compiler_tests COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_world_tree.py)
