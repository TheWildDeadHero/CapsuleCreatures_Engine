# Unowned held items (capsule/battle/data/unowned_items.h): the C++ program on the Starter sample's data (Tidepup's and
# Glimmet's lists, the structure's draw) and the compiler's Python tests (tools/battlec/unowned_items.py). Included from
# CMakeLists.txt's test section.

# roll_unowned_item()'s draw, the draws battle::start() makes for unowned battlers, the setup flag that skips them.
add_executable(capsule_unowned_items_tests tests/unowned_items_tests.cpp)
target_link_libraries(capsule_unowned_items_tests PRIVATE capsule_starter_data)
add_test(NAME unowned_items_tests COMMAND capsule_unowned_items_tests)
add_test(NAME battle_unowned_items_tests
         COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tests/test_battle_unowned_items.py)
