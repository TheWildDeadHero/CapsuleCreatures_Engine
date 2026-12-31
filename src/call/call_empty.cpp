/// @file
/// The engine's default call tables (capsule/call/data.h): no contact lists. A build whose structure has `calls` links
/// its generated tables (tools/battlec/call.py, in the generated battle.cpp) instead, which define this file's symbol
/// and so keep it out of the link.
#include "capsule/call/data.h"

namespace capsule::call
{

const CallData kCalls = {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, 0, 0, 0};

} // namespace capsule::call
