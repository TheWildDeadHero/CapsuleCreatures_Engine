# D-45: the bestiary (include/capsule/bestiary/bestiary.h, tools/bestiary_compiler.py; capsule_game() compiles a
# project's "bestiary"): the compiler's tests, the runtime tests on the engine library's headless HAL (reads, dexes,
# habitat records, save parameters across a save and load) over the fixture tests/data/bestiary, the sandbox's
# headless smoke test (its browser, apps/sandbox_bestiary/src/browser.cpp, over the sandbox's own bestiary) and the
# sandbox app (apps/sandbox_bestiary). Included from CMakeLists.txt after the engine library and the tests.

# capsule_bestiary_source(<manifest> <world> <out_dir>): compiles a bestiary for a test program (as capsule_game()
# does, with the world for the habitat and debug names) into <out_dir>/bestiary.cpp and <out_dir>/bestiary_ids.h.
function(capsule_bestiary_source manifest world out_dir)
   add_custom_command(
      OUTPUT  ${out_dir}/bestiary.cpp ${out_dir}/bestiary_ids.h
      COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/bestiary_compiler.py ${manifest} ${out_dir}/bestiary.cpp
            --ids ${out_dir}/bestiary_ids.h --world ${world} --debug-names --depfile ${out_dir}/bestiary.d
      DEPENDS ${CAPSULE_ROOT}/tools/bestiary_compiler.py ${CAPSULE_ROOT}/tools/encounter_compiler.py
            ${CAPSULE_ROOT}/tools/connectors.py ${CAPSULE_ROOT}/tools/battlec/unowned_items.py
            ${CAPSULE_ROOT}/tools/map_compiler.py ${CAPSULE_TEXT_DEPENDS} ${manifest}
      DEPFILE ${out_dir}/bestiary.d
      COMMENT "Compiling the bestiary ${manifest}")
endfunction()

if(CAPSULE_ENGINE_TESTS AND CAPSULE_PLATFORM MATCHES "^(desktop|headless)$")
   add_test(NAME bestiary_compiler_tests
            COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_bestiary_compiler.py)
endif()

if(CAPSULE_ENGINE_TESTS AND CAPSULE_PLATFORM STREQUAL "headless")
   # the runtime over the fixture, its older images written by tests/test_bestiary_compiler.py (--record)
   set(fixture_out ${CAPSULE_GENERATED_DIR}/bestiary)
   capsule_bestiary_source(${CAPSULE_ROOT}/tests/data/bestiary/bestiary.json
                           ${CAPSULE_ROOT}/tests/data/bestiary/world.json ${fixture_out})
   add_executable(capsule_bestiary_tests ${CAPSULE_ROOT}/tests/bestiary_tests.cpp ${fixture_out}/bestiary.cpp
                  ${fixture_out}/bestiary_ids.h)
   target_include_directories(capsule_bestiary_tests PRIVATE ${fixture_out})
   target_link_libraries(capsule_bestiary_tests PRIVATE capsule_engine)
   add_test(NAME bestiary_tests COMMAND capsule_bestiary_tests ${CAPSULE_ROOT}/tests/data/bestiary)

   # the sandbox's browser, headless, over the sandbox's own bestiary and world
   set(smoke_out ${CAPSULE_GENERATED_DIR}/sandbox_bestiary_smoke)
   capsule_bestiary_source(${CAPSULE_ROOT}/apps/sandbox_bestiary/data/bestiary.json
                           ${CAPSULE_ROOT}/apps/sandbox_bestiary/data/world.json ${smoke_out})
   add_executable(capsule_bestiary_sandbox_smoke ${CAPSULE_ROOT}/tests/bestiary_sandbox_smoke.cpp
                  ${CAPSULE_ROOT}/apps/sandbox_bestiary/src/browser.cpp ${smoke_out}/bestiary.cpp
                  ${smoke_out}/bestiary_ids.h)
   target_include_directories(capsule_bestiary_sandbox_smoke PRIVATE ${smoke_out}
                              ${CAPSULE_ROOT}/apps/sandbox_bestiary/src)
   target_link_libraries(capsule_bestiary_sandbox_smoke PRIVATE capsule_engine)
   add_test(NAME bestiary_sandbox_smoke COMMAND capsule_bestiary_sandbox_smoke)
endif()

if(NOT CAPSULE_PLATFORM STREQUAL "headless" AND CAPSULE_ENGINE_TESTS AND CAPSULE_TEST_APPS)
   # The bestiary's sandbox (simple shapes): two dexes, an entry's parameters and habitat, its save parameter.
   capsule_game(${CAPSULE_ROOT}/apps/sandbox_bestiary)
endif()
