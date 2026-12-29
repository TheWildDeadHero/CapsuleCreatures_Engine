# The battle's Item action, recruitment and the storage boxes (G3, D-26 section 3): the C++ program on the neutral
# fixture tests/data/recruit and the compilers' Python tests (tools/battlec/recruit.py, storage.py, the AI's item
# rules, the save image's Boxes section). Included from CMakeLists.txt's test section.

# The Item action, recruits into the party and the boxes, refusals, the AI's item rules, the storage module and the
# Boxes section of the save image (RAM medium, empty script bank).
capsule_battle_test(recruit_tests ${CAPSULE_ROOT}/tests/data/recruit/battle.json
                    SOURCES tests/recruit_tests.cpp src/save/save.cpp src/hal/common/save_memory.cpp
                            src/script/script_empty.cpp
                    DIR recruit)
add_test(NAME battle_recruit_tests
         COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_battle_recruit.py)

# D-51: the recruit devices' reads (the battle context, the clock, the dex, base stats, transformation rules, roles)
# and results (the rate addend, keep_item, `on recruited`) on tests/data/recruit_context; the dex through the engine
# library's port (src/battle/caught_dex.cpp) over the test's own dex::data().
capsule_battle_test(recruit_context_tests ${CAPSULE_ROOT}/tests/data/recruit_context/battle.json
                    SOURCES tests/recruit_context_tests.cpp src/battle/caught_dex.cpp src/save/save.cpp
                            src/hal/common/save_memory.cpp src/script/script_empty.cpp
                    DIR recruit_context)

# D-52: the battle's research events (battle::research_event(): Seen, MoveUsed, Defeated, Recruited, Transformed, and
# no foes without a human party) on the recruit fixture; the program defines the port itself and records its calls.
capsule_battle_test(research_battle_tests ${CAPSULE_ROOT}/tests/data/recruit/battle.json
                    SOURCES tests/research_battle_tests.cpp DIR research_battle)
