/// @file
/// The build's contact lists and call methods (structure `calls`; tools/battlec/call.py, compiled into kCalls with the
/// battle data). A contact list holds whole creature records outside the party and the boxes; a call method is a rule
/// for reaching one of them. What a contact is to the player (a phone number, a pen friend, a summoning mark) is the
/// game's: every name, condition, chance and price is manifest data. What runs them is capsule/call/call.h.
///
/// The contacts' storage is sized from the manifest and generated with the tables (EWRAM on the GBA), so a game pays
/// for the contacts it declares, and one without the section for none: it links the engine's empty default
/// (src/call/call_empty.cpp).
#pragma once

#include "capsule/combine/data.h"
#include "capsule/core/pod.h"
#include "capsule/monster/monster.h"
#include "capsule/text/encode.h"

#include <cstdint>

namespace capsule::call
{

/// @name Engine maxima per platform (tools/build_settings.py PLATFORM_LIMITS max_call_lists / max_call_methods /
/// max_contacts): what a manifest may ask for
///@{
#if defined(CAPSULE_PLATFORM_GBA)
inline constexpr int kMaxLists = 4;        ///< Contact lists.
inline constexpr int kMaxMethods = 16;     ///< Call methods.
inline constexpr int kMaxContacts = 128;   ///< Contacts of every list together.
#else
inline constexpr int kMaxLists = 8;        ///< Contact lists.
inline constexpr int kMaxMethods = 32;     ///< Call methods.
inline constexpr int kMaxContacts = 512;   ///< Contacts of every list together.
#endif
///@}

/// Most contacts of one list on any platform (a place is a byte; tools/battlec/call.py MAX_CAPACITY).
inline constexpr int kMaxCapacity = 254;
/// No contact, list, method or step effect.
inline constexpr uint8_t kNone = 0xFF;
/// MethodData::check without a step effect (an outgoing method; tools/battlec/call.py NO_CHECK).
inline constexpr uint8_t kNoCheck = 0xFF;
/// Bytes that keep ListData a multiple of its alignment.
inline constexpr int kListPad = 3;
/// Bytes that keep MethodData a multiple of its alignment.
inline constexpr int kMethodPad = 2;

/// Who calls (tools/battlec/call.py DIRECTIONS).
enum class Direction : uint8_t
{
   Outgoing,         ///< The player: a script places the call.
   Incoming,         ///< The contact: the method's step effect draws it.
   NUM_DIRECTIONS    ///< Number of directions.
};

/// When a call changes its contact (tools/battlec/call.py MOMENTS).
enum class Moment : uint8_t
{
   Answered,      ///< The call was answered.
   Unanswered,    ///< It was not (an incoming one: ignored).
   Arrived,       ///< The contact arrived.
   Lost,          ///< It set out and did not arrive.
   NUM_MOMENTS    ///< Number of moments.
};
/// Number of moments.
inline constexpr int kMomentCount = static_cast<int>(Moment::NUM_MOMENTS);

/// What starts one of the game's scripts (tools/battlec/call.py EVENTS; capsule::script::Bank::call_scripts).
enum class Event : uint8_t
{
   Ring,          ///< An incoming call rings.
   Arrive,        ///< A contact arrived.
   Lose,          ///< A contact was lost.
   NUM_EVENTS     ///< Number of events.
};

/// Where a contact is.
enum class State : uint8_t
{
   Idle,          ///< In its list, free to be called.
   Coming,        ///< On its way (ContactInfo::steps are left).
   Arrived,       ///< It arrived and waits to be taken into the party.
   NUM_STATES     ///< Number of states.
};

/// What an expression reads of a contact's list (tools/battlec/call.py CALL_PARTS after `calls`).
enum class ListPart : uint8_t
{
   Contacts,          ///< The contacts it holds.
   Alike,             ///< Those of the callee's species.
   Coming,            ///< Those on their way.
   NUM_LIST_PARTS     ///< Number of parts.
};

/// ContactInfo::told: nothing to tell.
inline constexpr uint8_t kNothingToTell = 0;
/// ContactInfo::told: the arrive script has not started yet.
inline constexpr uint8_t kTellArrived = 1;
/// ContactInfo::told: the lose script has not started yet.
inline constexpr uint8_t kTellLost = 2;

/// MethodData::flags: an answered contact sets out (the method's `arrives`).
inline constexpr uint8_t kArrives = 1;

/// A contact list.
struct ListData
{
   const text::Code* label;      ///< What menus show.
   uint32_t key;                 ///< The key of its name (the save image finds it by it).
   uint16_t accepts;             ///< What a creature must meet to join (rules::combine_value() id), or kNoExpr.
   uint16_t first;               ///< Its first place in CallData::records and info.
   uint8_t capacity;             ///< Contacts it holds (1 to kMaxCapacity).
   uint8_t reserved[kListPad];   ///< 0.
};

/// One change a call makes to its contact's record.
struct ChangeData
{
   uint32_t top;           ///< The most the role holds.
   uint16_t value;         ///< Its new value (rules::combine_value() id).
   monster::RoleId role;   ///< A stored custom role of one element.
   uint8_t reserved;       ///< 0.
};
CAPSULE_POD(ChangeData, 8);

/// A call method. Its expressions are rules::combine_value() ids over combine::call_value()'s inputs.
struct MethodData
{
   const text::Code* label;               ///< What menus show.
   uint32_t key;                          ///< The key of its name (the save image finds a call under way by it).
   uint16_t requires_expr;                ///< What must hold for a call, or kNoExpr (nothing).
   uint16_t odds;                         ///< Its chance to be answered (incoming: to come), or kNoExpr (always).
   uint16_t out_of;                       ///< What the odds are out of.
   uint16_t fee;                          ///< What an answered call costs, or kNoExpr (nothing).
   uint16_t after;                        ///< Steps until the contact is due, or kNoExpr (0).
   uint16_t arrive_odds;                  ///< Its chance to arrive, or kNoExpr (always).
   uint16_t arrive_out_of;                ///< What those odds are out of.
   uint16_t rest;                         ///< Steps the contact rests after a call, or kNoExpr (0).
   uint16_t first_change;                 ///< The first of its changes.
   uint16_t change_end[kMomentCount];     ///< Per moment: past its last change (the next moment's first).
   uint8_t list;                          ///< The contact list it reaches.
   Direction direction;                   ///< Who calls.
   uint8_t check;                         ///< Incoming: the step effect whose runs draw it, or kNoCheck.
   uint8_t flags;                         ///< kArrives.
   uint8_t reserved[kMethodPad];          ///< 0.
};

/// What a contact is besides its record.
struct ContactInfo
{
   uint16_t calls;     ///< Its answered calls so far (stops at the top).
   uint16_t rest;      ///< Steps until it takes part in a call again.
   uint16_t steps;     ///< Coming: steps left until it is due.
   State state;        ///< Where it is.
   uint8_t method;     ///< Coming, Arrived: the method that called it (else kNone).
   uint8_t told;       ///< kNothingToTell, kTellArrived or kTellLost.
   uint8_t reserved;   ///< 0.
};
CAPSULE_POD(ContactInfo, 10);

/// The incoming call that rings (never saved: a loaded game starts without one).
struct Ringing
{
   uint8_t active;     ///< 1: one rings.
   uint8_t method;     ///< Its method.
   uint8_t contact;    ///< Its contact (the place in the method's list).
   uint8_t told;       ///< 1: the ring script started.
};
CAPSULE_POD(Ringing, 4);

/// The game's contact lists and call methods, and the contacts' storage.
struct CallData
{
   const ListData* lists;        ///< list_count lists.
   const MethodData* methods;    ///< method_count methods (nullptr without one).
   const ChangeData* changes;    ///< The methods' changes (nullptr without one).
   uint8_t* records;             ///< The contacts' records (monster::kLayout.record_bytes each).
   ContactInfo* info;            ///< What each contact is besides.
   uint8_t* counts;              ///< Per list: the contacts it holds (its first places).
   Ringing* ringing;             ///< The incoming call that rings.
   uint16_t contacts;            ///< Places of every list together.
   uint8_t list_count;           ///< Contact lists (<= kMaxLists).
   uint8_t method_count;         ///< Call methods (<= kMaxMethods).
};

/// The build's tables (generated with the battle data; the default has none).
extern const CallData kCalls;

/// What the generated expressions read of a contact's list (counted when one reads it: src/call/call.cpp).
/// @param in    the inputs (the callee is input 0; ValueInputs::call names the list)
/// @param part  what
/// @return the count
int32_t list_part(const combine::ValueInputs& in, ListPart part);

} // namespace capsule::call
