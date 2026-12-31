/// @file
/// Contact lists and calls over the generated tables and storage (see capsule/call/call.h).
#include "capsule/call/call.h"

#include "capsule/battle/battle.h"
#include "capsule/battle/data.h"
#include "capsule/combine/combine.h"
#include "capsule/combine/eggs.h"
#include "capsule/combine/nursery.h"
#include "capsule/core/saturate.h"

namespace capsule::call
{

namespace
{

/// A contact without anything special.
constexpr ContactInfo kFresh = {0, 0, 0, State::Idle, kNone, kNothingToTell, 0};
/// No incoming call.
constexpr Ringing kSilent = {0, kNone, kNone, 0};
/// The value of a condition that holds.
constexpr int32_t kHolds = 1;

/// Whether a list holds a contact.
/// @param list     contact list
/// @param contact  its place
/// @return true when it does
bool held(uint8_t list, uint8_t contact)
{
   return list < list_count() && contact < count(list);
}

/// A contact's place among every list's.
/// @param list     contact list (one the build has)
/// @param contact  its place there
/// @return index into CallData::info
uint32_t place_of(uint8_t list, uint32_t contact)
{
   return kCalls.lists[list].first + contact;
}

/// A contact's info, to change.
/// @param list     contact list (one the build has)
/// @param contact  its place there
/// @return it
ContactInfo& info_of(uint8_t list, uint8_t contact)
{
   return kCalls.info[place_of(list, contact)];
}

/// A contact's record bytes.
/// @param list     contact list (one the build has)
/// @param contact  its place there
/// @return monster::kLayout.record_bytes bytes
uint8_t* bytes_of(uint8_t list, uint32_t contact)
{
   return kCalls.records + place_of(list, contact) * monster::kLayout.record_bytes;
}

/// The party member that calls (or is called).
/// @param party  the party, or nullptr
/// @return its first member that is not an egg, or nullptr
const monster::Record* caller_of(const monster::Party* party)
{
   for (int k = 0; party != nullptr && k < party->count && k < monster::kMaxPartySize; ++k)
   {
      if (!combine::is_egg(party->members[k]))
      {
         return &party->members[k];
      }
   }
   return nullptr;
}

/// One contact of a method as its expressions read it.
struct Line
{
   monster::Record callee;           ///< The contact's record.
   const monster::Record* caller;    ///< The party member, or nullptr.
   combine::Call parts;              ///< The call (what the expressions read besides).

   /// An expression's value.
   /// @param expr     its id, or combine::kNoExpr
   /// @param missing  the value of none
   /// @return it
   int32_t value(uint16_t expr, int32_t missing) const
   {
      return expr == combine::kNoExpr ? missing : combine::call_value(expr, callee, caller, parts);
   }
};

/// The line to a contact.
/// @param list     contact list
/// @param contact  its place (the list holds it)
/// @param party    the player's party, or nullptr
/// @return it
Line line_to(uint8_t list, uint8_t contact, const monster::Party* party)
{
   Line out{};
   record(list, contact, out.callee);
   out.caller = caller_of(party);
   out.parts = combine::Call{info_of(list, contact).calls, list};
   return out;
}

/// A number of steps as the contacts count them.
/// @param value  an expression's value
/// @return it within 16 bits
uint16_t steps_of(int32_t value)
{
   return static_cast<uint16_t>(clamp_to<int32_t>(value, 0, UINT16_MAX));
}

/// Draws a chance.
/// @param line    the call
/// @param expr    the odds, or combine::kNoExpr: always (nothing is drawn)
/// @param out_of  what they are out of
/// @param rng     the stream
/// @return true when it comes true
bool draw(const Line& line, uint16_t expr, uint16_t out_of, rng::Stream& rng)
{
   if (expr == combine::kNoExpr)
   {
      return true;
   }
   const int32_t value = line.value(expr, 0);
   return static_cast<int32_t>(rng::below(rng, out_of)) < value;
}

/// Makes a method's changes of one moment, each reading the ones before.
/// @param m       the method
/// @param moment  the moment
/// @param line    the call (its callee is changed)
void change(const MethodData& m, Moment moment, Line& line)
{
   const int k = static_cast<int>(moment);
   const uint16_t end = m.change_end[k];
   for (uint16_t j = k == 0 ? m.first_change : m.change_end[k - 1]; j < end; ++j)
   {
      const ChangeData& c = kCalls.changes[j];
      const auto value = static_cast<uint32_t>(line.value(c.value, 0));
      monster::set(line.callee, c.role, 0, value < c.top ? value : c.top);
   }
}

/// Settles a contact that is due: it arrived, or it is lost.
/// @param method   the method that called it
/// @param contact  its place
/// @param party    the player's party, or nullptr
/// @param rng      the draws' stream
void settle(uint8_t method, uint8_t contact, const monster::Party* party, rng::Stream& rng)
{
   const MethodData& m = kCalls.methods[method];
   Line line = line_to(m.list, contact, party);
   const bool here = draw(line, m.arrive_odds, m.arrive_out_of, rng);
   change(m, here ? Moment::Arrived : Moment::Lost, line);
   set_record(m.list, contact, line.callee);
   ContactInfo& one = info_of(m.list, contact);
   one.steps = 0;
   one.state = here ? State::Arrived : State::Idle;
   one.told = here ? kTellArrived : kTellLost;
   one.method = method;   // an idle contact keeps it until the lose script is told
}

/// Ends a call that was made: its changes, the rest and the way there.
/// @param method    the method
/// @param contact   the contact
/// @param line      the call as it was placed
/// @param answered  whether it was answered
/// @param party     the player's party, or nullptr
/// @param rng       the draws' stream
/// @return Answered or Unanswered
Answer finish(uint8_t method, uint8_t contact, Line& line, bool answered, const monster::Party* party,
              rng::Stream& rng)
{
   const MethodData& m = kCalls.methods[method];
   ContactInfo& one = info_of(m.list, contact);
   one.rest = steps_of(line.value(m.rest, 0));
   if (!answered)
   {
      change(m, Moment::Unanswered, line);
      set_record(m.list, contact, line.callee);
      return Answer::Unanswered;
   }
   one.calls = one.calls < UINT16_MAX ? static_cast<uint16_t>(one.calls + 1) : one.calls;
   line.parts.calls = one.calls;
   const uint16_t after = steps_of(line.value(m.after, 0));
   change(m, Moment::Answered, line);
   set_record(m.list, contact, line.callee);
   if ((m.flags & kArrives) != 0)
   {
      one.state = State::Coming;
      one.method = method;
      one.steps = after;
      one.told = kNothingToTell;
      if (after == 0)
      {
         settle(method, contact, party, rng);
      }
   }
   return Answer::Answered;
}

/// The contacts of a method that could take part in a call now.
/// @param method  the method
/// @param party   the player's party, or nullptr
/// @param nth     which one to find (from 0), or the list's capacity: only count
/// @param[out] found  that one's place
/// @return how many there are (up to the one asked for)
uint8_t ready_contacts(uint8_t method, const monster::Party* party, uint32_t nth, uint8_t& found)
{
   uint8_t n = 0;
   for (uint8_t k = 0; k < count(kCalls.methods[method].list); ++k)
   {
      if (standing(method, k, party) != Standing::Ready)
      {
         continue;
      }
      if (n++ == nth)
      {
         found = k;
         return n;
      }
   }
   return n;
}

/// Members of a party that are not eggs.
/// @param party  the party
/// @return how many
int hatched_members(const monster::Party& party)
{
   int n = 0;
   for (int k = 0; k < party.count; ++k)
   {
      n += combine::is_egg(party.members[k]) ? 0 : 1;
   }
   return n;
}

} // namespace

int32_t list_part(const combine::ValueInputs& in, ListPart part)
{
   const uint8_t list = in.call.list;
   if (part == ListPart::Contacts || in.recs[0] == nullptr)
   {
      return count(list);
   }
   const uint32_t species = monster::get(*in.recs[0], monster::Role::SpeciesKey);
   int32_t n = 0;
   for (uint8_t k = 0; k < count(list); ++k)
   {
      const bool counts = part == ListPart::Coming
                             ? info_of(list, k).state == State::Coming
                             : monster::get(monster::kLayout, bytes_of(list, k),
                                            monster::id_of(monster::Role::SpeciesKey), 0) == species;
      n += counts ? 1 : 0;
   }
   return n;
}

uint8_t list_count()
{
   return kCalls.list_count;
}

uint8_t method_count()
{
   return kCalls.method_count;
}

const MethodData* method_at(uint8_t method)
{
   return method < method_count() ? &kCalls.methods[method] : nullptr;
}

uint8_t capacity(uint8_t list)
{
   return list < list_count() ? kCalls.lists[list].capacity : uint8_t{0};
}

uint8_t count(uint8_t list)
{
   return list < list_count() ? kCalls.counts[list] : uint8_t{0};
}

void clear()
{
   for (uint8_t k = 0; k < list_count(); ++k)
   {
      kCalls.counts[k] = 0;
   }
   if (kCalls.ringing != nullptr)
   {
      *kCalls.ringing = kSilent;
   }
}

bool record(uint8_t list, uint8_t contact, monster::Record& out)
{
   if (!held(list, contact))
   {
      return false;
   }
   const uint8_t* from = bytes_of(list, contact);
   for (uint32_t b = 0; b < monster::kLayout.record_bytes; ++b)
   {
      out.bytes[b] = from[b];
   }
   return true;
}

bool set_record(uint8_t list, uint8_t contact, const monster::Record& rec)
{
   if (!held(list, contact))
   {
      return false;
   }
   uint8_t* to = bytes_of(list, contact);
   for (uint32_t b = 0; b < monster::kLayout.record_bytes; ++b)
   {
      to[b] = rec.bytes[b];
   }
   return true;
}

const ContactInfo* info(uint8_t list, uint8_t contact)
{
   return held(list, contact) ? &info_of(list, contact) : nullptr;
}

bool accepts(uint8_t list, const monster::Record& rec, const monster::Party* party)
{
   if (list >= list_count() || combine::is_egg(rec))
   {
      return false;
   }
   const uint16_t expr = kCalls.lists[list].accepts;
   const Line line{rec, caller_of(party), combine::Call{0, list}};
   return line.value(expr, kHolds) != 0;
}

Result add(uint8_t list, const monster::Record& rec, const monster::Party* party)
{
   if (list >= list_count())
   {
      return Result::NoList;
   }
   if (count(list) >= capacity(list))
   {
      return Result::Full;
   }
   if (!accepts(list, rec, party))
   {
      return Result::Refused;
   }
   const uint8_t at = kCalls.counts[list]++;
   set_record(list, at, rec);
   info_of(list, at) = kFresh;
   return Result::Ok;
}

Result add_member(uint8_t list, monster::Party& party, uint8_t member)
{
   if (member >= party.count || member >= monster::kMaxPartySize)
   {
      return Result::NoContact;
   }
   if (hatched_members(party) <= 1)
   {
      return Result::Refused;   // an egg is refused too: what stays must be able to battle
   }
   const monster::Record rec = party.members[member];
   const Result r = add(list, rec, &party);
   if (r != Result::Ok)
   {
      return r;
   }
   for (int j = member; j + 1 < party.count; ++j)
   {
      party.members[j] = party.members[j + 1];
   }
   --party.count;
   party.members[party.count] = monster::Record{};
   return Result::Ok;
}

Result drop(uint8_t list, uint8_t contact)
{
   if (!held(list, contact))
   {
      return Result::NoContact;
   }
   // the contacts after it move up, in order
   for (uint8_t k = contact; k + 1 < count(list); ++k)
   {
      const auto next = static_cast<uint8_t>(k + 1);
      monster::Record rec{};
      record(list, next, rec);
      set_record(list, k, rec);
      info_of(list, k) = info_of(list, next);
   }
   --kCalls.counts[list];
   // the call that rings follows its contact, or ends with it
   Ringing& ring = *kCalls.ringing;
   if (ring.active != 0 && kCalls.methods[ring.method].list == list)
   {
      if (ring.contact == contact)
      {
         ring = kSilent;
      }
      else if (ring.contact > contact)
      {
         --ring.contact;
      }
   }
   return Result::Ok;
}

Standing standing(uint8_t method, uint8_t contact, const monster::Party* party)
{
   const MethodData* m = method_at(method);
   if (m == nullptr || !held(m->list, contact))
   {
      return Standing::NoContact;
   }
   const ContactInfo& one = info_of(m->list, contact);
   if (one.state != State::Idle)
   {
      return one.state == State::Coming ? Standing::Coming : Standing::Arrived;
   }
   if (one.rest != 0)
   {
      return Standing::Resting;
   }
   if (m->requires_expr == combine::kNoExpr)
   {
      return Standing::Ready;
   }
   return line_to(m->list, contact, party).value(m->requires_expr, kHolds) != 0 ? Standing::Ready : Standing::Refused;
}

int32_t odds(uint8_t method, uint8_t contact, const monster::Party* party)
{
   const MethodData* m = method_at(method);
   if (m == nullptr || !held(m->list, contact))
   {
      return 0;
   }
   return clamp_to<int32_t>(line_to(m->list, contact, party).value(m->odds, m->out_of), 0, m->out_of);
}

int32_t fee(uint8_t method, uint8_t contact, const monster::Party* party)
{
   const MethodData* m = method_at(method);
   if (m == nullptr || !held(m->list, contact))
   {
      return 0;
   }
   return line_to(m->list, contact, party).value(m->fee, 0);
}

Answer place_call(uint8_t method, uint8_t contact, int32_t money, const monster::Party* party, rng::Stream& rng,
                  int32_t& paid)
{
   paid = 0;
   const MethodData* m = method_at(method);
   if (m == nullptr || m->direction != Direction::Outgoing || standing(method, contact, party) != Standing::Ready)
   {
      return Answer::NotMade;
   }
   Line line = line_to(m->list, contact, party);
   const int32_t price = line.value(m->fee, 0);
   if (money >= 0 && money < price)
   {
      return Answer::Poor;
   }
   const bool answered = draw(line, m->odds, m->out_of, rng);
   paid = answered && money >= 0 ? price : 0;
   return finish(method, contact, line, answered, party, rng);
}

uint8_t arrived(uint8_t list)
{
   for (uint8_t k = 0; k < count(list); ++k)
   {
      if (info_of(list, k).state == State::Arrived)
      {
         return k;
      }
   }
   return kNone;
}

Result take(uint8_t list, monster::Party& party)
{
   if (list >= list_count())
   {
      return Result::NoList;
   }
   const uint8_t contact = arrived(list);
   if (contact == kNone)
   {
      return Result::NoContact;
   }
   const int room = monster::kLayout.party_size < monster::kMaxPartySize ? monster::kLayout.party_size
                                                                         : monster::kMaxPartySize;
   if (party.count >= room)
   {
      return Result::Full;
   }
   monster::Record rec{};
   record(list, contact, rec);
   battle::grow_record(rec, 0);   // no experience: its resources are filled
   party.members[party.count++] = rec;
   drop(list, contact);
   return Result::Ok;
}

void walked(uint32_t steps, const monster::Party* party, rng::Stream& rng)
{
   for (uint8_t list = 0; steps != 0 && list < list_count(); ++list)
   {
      for (uint8_t k = 0; k < count(list); ++k)
      {
         ContactInfo& one = info_of(list, k);
         one.rest = static_cast<uint16_t>(one.rest > steps ? one.rest - steps : 0);
         if (one.state != State::Coming)
         {
            continue;
         }
         if (one.steps > steps)
         {
            one.steps = static_cast<uint16_t>(one.steps - steps);
            continue;
         }
         settle(one.method, k, party, rng);
      }
   }
}

bool check(uint8_t step_effect, const monster::Party* party, rng::Stream& rng)
{
   if (step_effect == kNoCheck || ringing() != nullptr)
   {
      return false;
   }
   for (uint8_t method = 0; method < method_count(); ++method)
   {
      const MethodData& m = kCalls.methods[method];
      if (m.direction != Direction::Incoming || m.check != step_effect)
      {
         continue;
      }
      uint8_t contact = kNone;
      const uint8_t ready = ready_contacts(method, party, kMaxCapacity, contact);
      if (ready == 0)
      {
         continue;
      }
      ready_contacts(method, party, rng::below(rng, ready), contact);
      if (draw(line_to(m.list, contact, party), m.odds, m.out_of, rng))
      {
         *kCalls.ringing = Ringing{1, method, contact, 0};
         return true;
      }
   }
   return false;
}

const Ringing* ringing()
{
   return kCalls.ringing != nullptr && kCalls.ringing->active != 0 ? kCalls.ringing : nullptr;
}

Answer answer(bool accept, const monster::Party* party, rng::Stream& rng)
{
   if (ringing() == nullptr)
   {
      return Answer::NotMade;
   }
   const Ringing ring = *kCalls.ringing;
   *kCalls.ringing = kSilent;
   Line line = line_to(kCalls.methods[ring.method].list, ring.contact, party);
   return finish(ring.method, ring.contact, line, accept, party, rng);
}

bool next_event(Notice& out)
{
   const Ringing* ring = ringing();
   if (ring != nullptr && ring->told == 0)
   {
      out = Notice{Event::Ring, ring->method, ring->contact};
      return true;
   }
   for (uint8_t list = 0; list < list_count(); ++list)
   {
      for (uint8_t k = 0; k < count(list); ++k)
      {
         const ContactInfo& one = info_of(list, k);
         if (one.told != kNothingToTell)
         {
            out = Notice{one.told == kTellArrived ? Event::Arrive : Event::Lose, one.method, k};
            return true;
         }
      }
   }
   return false;
}

void told(const Notice& notice)
{
   const MethodData* m = method_at(notice.method);
   if (m == nullptr)
   {
      return;
   }
   if (notice.event == Event::Ring)
   {
      kCalls.ringing->told = 1;
      return;
   }
   if (held(m->list, notice.contact))
   {
      info_of(m->list, notice.contact).told = kNothingToTell;
   }
}

} // namespace capsule::call
