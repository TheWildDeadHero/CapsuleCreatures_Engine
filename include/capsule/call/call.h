/// @file
/// Creatures kept as contacts and called (structure `calls`, tools/battlec/call.py; the tables: capsule/call/data.h).
///
/// - A contact list holds whole records in order, without gaps: add() puts one at the end, drop() closes the gap, so a
///   contact's place may change when another one leaves. A list may ask something of what joins (its `accepts`); an egg
///   never joins.
/// - place_call() is an outgoing call: the contact must be free (standing()), the method's `requires` must hold and the
///   money must cover its fee; then its odds say whether it is answered. An answered call counts (ContactInfo::calls),
///   is paid for, makes the method's `answered` changes and, with `arrives`, sends the contact on its way; one that is
///   not answered makes the `unanswered` changes. Either way the contact rests.
/// - check() is one run of a step effect: it draws the incoming methods it checks. One call rings at a time (ringing());
///   answer() ends it, as an answered or an ignored call.
/// - walked() counts the walker's steps: rests end, and a contact on its way that is due arrives or is lost by its
///   method's odds. One that arrived waits in its list until take() moves it into the party.
/// - next_event() hands out what the game's scripts are told (Event), one at a time.
///
/// The expressions read the contact (`callee`) and the party's first member that is not an egg (`caller`). Nothing here
/// allocates: the storage is the generated tables'. The save image keeps the lists as its Contacts section
/// (capsule/save/save.h); scripts reach them through capsule/script/contact_port.h.
#pragma once

#include "capsule/call/data.h"
#include "capsule/core/random.h"
#include "capsule/monster/monster.h"

#include <cstdint>

namespace capsule::call
{

/// What a change to a contact list says.
enum class Result : uint8_t
{
   Ok,            ///< Done.
   NoList,        ///< The build has no such list.
   NoContact,     ///< No such contact, party member or arrived contact.
   Full,          ///< The list (or the party) has no room.
   Refused,       ///< An egg, a creature the list does not accept, or the party's last member that is not an egg.
   NUM_RESULTS    ///< Number of results.
};

/// How a contact stands for a method (tools/battlec/call.py STANDINGS; the script statement's variable).
enum class Standing : uint8_t
{
   Ready,           ///< A call may be made.
   NoContact,       ///< No such method or contact.
   Coming,          ///< It is on its way.
   Arrived,         ///< It arrived and waits.
   Resting,         ///< It rests after its last call.
   Refused,         ///< The method's `requires` does not hold.
   NUM_STANDINGS    ///< Number of answers.
};

/// How a call went (the script statement's variable).
enum class Answer : uint8_t
{
   NotMade,        ///< It was not made (standing() is not Ready, or an incoming method).
   Answered,       ///< Answered.
   Unanswered,     ///< Not answered (or ignored).
   Poor,           ///< Not made: the money does not cover the fee.
   NUM_ANSWERS     ///< Number of answers.
};

/// What a script is told about.
struct Notice
{
   Event event;        ///< What happened.
   uint8_t method;     ///< The method.
   uint8_t contact;    ///< The contact (its place in the method's list).
};

/// The build's contact lists.
/// @return how many
uint8_t list_count();

/// The build's call methods.
/// @return how many
uint8_t method_count();

/// A call method.
/// @param method  its index
/// @return it, or nullptr
const MethodData* method_at(uint8_t method);

/// The contacts a list has room for.
/// @param list  contact list
/// @return places (0 for no such list)
uint8_t capacity(uint8_t list);

/// The contacts a list holds.
/// @param list  contact list
/// @return how many (its places from 0 on)
uint8_t count(uint8_t list);

/// Empties every list (a new game).
void clear();

/// A contact's record.
/// @param list      contact list
/// @param contact   its place
/// @param[out] out  the record (unchanged without one)
/// @return false when there is no such contact
bool record(uint8_t list, uint8_t contact, monster::Record& out);

/// Writes a contact's record back (a game's own changes).
/// @param list     contact list
/// @param contact  its place
/// @param rec      the record
/// @return false when there is no such contact
bool set_record(uint8_t list, uint8_t contact, const monster::Record& rec);

/// What a contact is besides its record.
/// @param list     contact list
/// @param contact  its place
/// @return it, or nullptr
const ContactInfo* info(uint8_t list, uint8_t contact);

/// Whether a creature may join a list (its room aside).
/// @param list   contact list
/// @param rec    the creature
/// @param party  the player's party (the caller), or nullptr
/// @return true when it is no egg and meets the list's `accepts`
bool accepts(uint8_t list, const monster::Record& rec, const monster::Party* party);

/// Puts a creature at a list's end.
/// @param list   contact list
/// @param rec    the creature
/// @param party  the player's party (the caller), or nullptr
/// @return Ok, NoList, Full or Refused
Result add(uint8_t list, const monster::Record& rec, const monster::Party* party);

/// Moves a party member to a list's end.
/// @param list    contact list
/// @param party   the party (the member leaves it; the others move up)
/// @param member  party slot
/// @return Ok, NoList, NoContact, Full or Refused (the party's last member that is not an egg too)
Result add_member(uint8_t list, monster::Party& party, uint8_t member);

/// Takes a contact out of its list for good (the ones after it move up).
/// @param list     contact list
/// @param contact  its place
/// @return Ok or NoContact
Result drop(uint8_t list, uint8_t contact);

/// Whether a contact can be called with a method.
/// @param method   call method
/// @param contact  its place in the method's list
/// @param party    the player's party, or nullptr
/// @return Ready or why not
Standing standing(uint8_t method, uint8_t contact, const monster::Party* party);

/// The odds a call would have (no draw).
/// @param method   call method
/// @param contact  its place in the method's list
/// @param party    the player's party, or nullptr
/// @return the odds, kept within the method's out_of (all of it: always; 0 without such a contact)
int32_t odds(uint8_t method, uint8_t contact, const monster::Party* party);

/// What an answered call would cost.
/// @param method   call method
/// @param contact  its place in the method's list
/// @param party    the player's party, or nullptr
/// @return the fee
int32_t fee(uint8_t method, uint8_t contact, const monster::Party* party);

/// Places an outgoing call.
/// @param method     call method
/// @param contact    its place in the method's list
/// @param money      what the player has, or a negative value: no fee is taken
/// @param party      the player's party, or nullptr
/// @param rng        the draws' stream
/// @param[out] paid  the fee taken (0 unless it was answered)
/// @return how it went
Answer place_call(uint8_t method, uint8_t contact, int32_t money, const monster::Party* party, rng::Stream& rng,
                  int32_t& paid);

/// The first contact of a list that arrived.
/// @param list  contact list
/// @return its place, or kNone
uint8_t arrived(uint8_t list);

/// Moves the first contact that arrived into the party (its resources full).
/// @param list   contact list
/// @param party  the party
/// @return Ok, NoList, NoContact or Full (the party)
Result take(uint8_t list, monster::Party& party);

/// Counts the walker's steps: see the file comment.
/// @param steps  steps walked
/// @param party  the player's party, or nullptr
/// @param rng    the draws' stream
void walked(uint32_t steps, const monster::Party* party, rng::Stream& rng);

/// One run of a step effect: draws the incoming methods it checks, in order, until one rings.
/// @param step_effect  the step effect that ran
/// @param party        the player's party, or nullptr
/// @param rng          the draws' stream
/// @return true when a call rings now that did not before
bool check(uint8_t step_effect, const monster::Party* party, rng::Stream& rng);

/// The incoming call that rings.
/// @return it, or nullptr
const Ringing* ringing();

/// Ends the incoming call that rings.
/// @param accept  answered (else ignored)
/// @param party   the player's party, or nullptr
/// @param rng     the draws' stream
/// @return Answered, Unanswered or NotMade (none rings)
Answer answer(bool accept, const monster::Party* party, rng::Stream& rng);

/// The next thing to tell the game's scripts (each once: told() marks it).
/// @param[out] out  it
/// @return false when there is none
bool next_event(Notice& out);

/// Marks what next_event() handed out as told.
/// @param notice  it
void told(const Notice& notice);

} // namespace capsule::call
