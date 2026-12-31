/// @file
/// The script port of the contacts (structure `calls`, capsule/call/call.h): the statements `contact KIND LIST ...`
/// and `contact KIND METHOD ...` (capsule/script/data.h Op::Contact; tools/script_compiler.py). The engine's defaults
/// (src/script/script_contact.cpp) work on capsule::call and the party the boxes port was given (boxes::attach()): the
/// contacts' menu goes through the text box's paged menu (script::menu). A game replaces the file's functions by
/// defining them (link time). A program without battle data, or a game without contact lists, links
/// src/script/script_contact_none.cpp (no contacts: every statement answers 0; weak: a game's own port wins).
#pragma once

#include "capsule/script/data.h"

#include <cstdint>

namespace capsule::script::contact
{

/// poll(): still running (the menu is open).
inline constexpr int16_t kContactRunning = -1;

/// Opens the menu of a list's contacts (Pick).
/// @param list  the contact list
void pick_open(uint8_t list);

/// Polls the running Pick (the VM calls it once per frame while it waits).
/// @return kContactRunning, else the contact + 1 (0: backed out, or no contact)
int16_t poll();

/// The statements that answer at once (every kind but Pick and Call).
/// @param kind   the statement
/// @param index  its contact list, or its call method (Status to Ignore)
/// @param arg    its operand: a contact's place, a party member (Add) or a species (Meet)
/// @param more   the level (Meet) or the record role's id (Role)
/// @return its value
int32_t query(ContactOp kind, uint8_t index, int32_t arg, int32_t more);

/// Call: an outgoing call when the money covers its fee.
/// @param method   the call method
/// @param contact  the contact's place in the method's list
/// @param money    the money variable's value (pays the fee), or a negative value: no fee is taken
/// @param[out] paid  the fee taken (0 unless the call was answered)
/// @return capsule::call::Answer
int32_t call(uint8_t method, int32_t contact, int32_t money, int32_t& paid);

} // namespace capsule::script::contact
