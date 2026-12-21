# The overworld runner's sources (D-36 §3.2 F1): src/overworld/overworld.cpp and the engine's default field profile
# (src/overworld/field_default.json, compiled by tools/field_compiler.py into a weak run_frame(); a game's own
# "field" profile replaces it at link, capsule_game()). Included from CMakeLists.txt before the engine library.

set(CAPSULE_FIELD_COMPILER_DEPENDS ${CAPSULE_ROOT}/tools/field_compiler.py)
add_custom_command(
   OUTPUT  ${CAPSULE_GENERATED_DIR}/field_frame_default.cpp
   COMMAND Python3::Interpreter ${CAPSULE_ROOT}/tools/field_compiler.py
         ${CAPSULE_ROOT}/src/overworld/field_default.json ${CAPSULE_GENERATED_DIR}/field_frame_default.cpp --weak
   DEPENDS ${CAPSULE_FIELD_COMPILER_DEPENDS} ${CAPSULE_ROOT}/src/overworld/field_default.json
   COMMENT "Compiling the engine's default field profile")
## The runner and its default frame (the engine library and every test program that compiles the runner itself).
set(CAPSULE_OVERWORLD_SOURCES
   ${CAPSULE_ROOT}/src/overworld/overworld.cpp
   ${CAPSULE_ROOT}/src/overworld/fade.cpp
   ${CAPSULE_GENERATED_DIR}/field_frame_default.cpp)
