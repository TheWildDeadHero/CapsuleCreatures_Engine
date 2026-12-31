/// @file
/// Contact lists and calls (capsule/call/call.h) on tests/data/calls: what joins a list and leaves it, the outgoing
/// methods (ask: odds, a fee, a rest, changes either way; fetch: the contact sets out, arrives or is lost), the
/// incoming ones (knock: a condition and odds a script variable sets; signal: the other list's, on the same step
/// effect), the scripts the events start, the default script port and its menu, the save image's Contacts section.
/// The script VM's variables, the overworld runner and the text box are stand-ins defined here.
#include "capsule/battle/battle.h"
#include "capsule/battle/data.h"
#include "capsule/battle/step_effects.h"
#include "capsule/call/call.h"
#include "capsule/combine/eggs.h"
#include "capsule/hal/save.h"
#include "capsule/overworld/overworld.h"
#include "capsule/save/save.h"
#include "capsule/script/contact_port.h"
#include "capsule/script/menu.h"
#include "capsule/script/port.h"
#include "capsule/script/script.h"
#include "capsule/script/step_effects.h"

#include "battle_ids.h"
#include "calls_images.h"
#include "calls_script_ids.h"

#include <cstdio>
#include <cstdlib>

namespace capsule::hal::system
{
/// Test build: report and abort.
/// @param expr  failed condition
/// @param file  file
/// @param line  line
[[noreturn]] void assert_failed(const char* expr, const char* file, int line)
{
   std::printf("ASSERT %s:%d: %s\n", file, line, expr);
   std::abort();
}
} // namespace capsule::hal::system

namespace
{

using namespace capsule;

/// Variables the stand-in script VM keeps.
constexpr int kStandInSlots = 32;
/// ScriptId the stand-in runner reports when it started none.
constexpr uint16_t kNoneStarted = 0xFFFF;

int32_t g_vars[kStandInSlots] = {};   ///< The stand-in variables.
bool g_flag = false;                  ///< The stand-in flag (every one: the fixture has flag.line_cut only).
uint16_t g_started = kNoneStarted;    ///< The script the stand-in runner started last.
int g_scripts = 0;                    ///< Scripts it started.
bool g_runner_busy = false;           ///< The stand-in runner refuses to start a script.
bool g_busy_after_start = false;      ///< A started script keeps running (the runner stays busy).
int16_t g_choice = -1;                ///< The stand-in menu's answer (an option, or -1: waiting).
/// The option texts of the last menu the stand-in opened.
text::Code g_options[script::kMaxChoices][script::menu::kOptionCodes] = {};
uint8_t g_option_count = 0;             ///< Their count.

} // namespace

/// @name Stand-ins: the script VM's variables, the overworld runner's script start, the text box
///@{
namespace capsule::script
{
/// save::load() calls it after a load.
void bump_state()
{
}
int32_t var(VarId v)
{
   return g_vars[static_cast<uint16_t>(v) % kStandInSlots];
}
bool flag(FlagId)
{
   return g_flag;
}
// never called here: a linker that keeps unused functions needs it (the flight menu's)
void set_flag(FlagId, bool on)
{
   g_flag = on;
}
void set_var(VarId v, int32_t value)
{
   // the bank's declared range, as the VM clamps
   const VarInfo& info = kBank.vars[static_cast<uint16_t>(v)];
   g_vars[static_cast<uint16_t>(v) % kStandInSlots] = value < info.min ? info.min : (value > info.max ? info.max
                                                                                                     : value);
}
namespace port
{
void message(const text::Code*)
{
}
bool message_busy()
{
   return false;
}
void close_message()
{
}
bool button()
{
   return true;
}
void yesno_open()
{
}
int8_t yesno_poll()
{
   return 0;
}
void choice_open(const text::Code* const* options, uint8_t count, uint8_t cancel)
{
   (void)cancel;
   g_option_count = count < script::kMaxChoices ? count : static_cast<uint8_t>(script::kMaxChoices);
   for (uint8_t k = 0; k < g_option_count; ++k)
   {
      int c = 0;
      for (; options[k][c] != text::kCodeEnd && c < script::menu::kOptionCodes - 1; ++c)
      {
         g_options[k][c] = options[k][c];
      }
      g_options[k][c] = text::kCodeEnd;
   }
}
int16_t choice_poll()
{
   return g_choice;
}
int16_t menu_open(const MenuRequest&)
{
   return 0;
}
int16_t menu_poll()
{
   return 0;
}
} // namespace port
} // namespace capsule::script

namespace capsule::overworld
{
bool can_run_script()
{
   return !g_runner_busy;
}
bool run_script(uint16_t script, uint8_t self)
{
   (void)self;
   if (g_runner_busy)
   {
      return false;
   }
   g_started = script;
   ++g_scripts;
   g_runner_busy = g_busy_after_start;
   return true;
}
} // namespace capsule::overworld
///@}

namespace
{

using namespace battle_ids;
using namespace script_ids;

int g_failures = 0;   ///< Failed checks.
int g_checks = 0;     ///< Checks run.

/// Records one check.
/// @param cond  condition that must hold
#define CHECK(cond)                                                                                                    \
   do                                                                                                                  \
   {                                                                                                                   \
      ++g_checks;                                                                                                      \
      if (!(cond))                                                                                                     \
      {                                                                                                                \
         ++g_failures;                                                                                                 \
         std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                                   \
      }                                                                                                                \
   } while (0)

/// @name The fixture's numbers (tests/data/calls)
///@{
constexpr uint8_t kBookPlaces = 3;       ///< The book's places.
constexpr uint8_t kDeskPlaces = 2;       ///< The desk's.
constexpr uint32_t kBond = 70;           ///< A fresh record's bond.
constexpr uint32_t kAskBond = 10;        ///< ask, answered: the bond rises by this for each call so far.
constexpr uint32_t kAskLoss = 60;        ///< ask, unanswered: it falls by this.
constexpr uint16_t kAskRest = 5;         ///< ask: the rest, plus the contacts held.
constexpr int32_t kAskPerLevel = 10;     ///< ask: the fee per level, plus the calls so far.
constexpr uint16_t kFetchAfter = 20;     ///< fetch: the steps there, less the caller's level.
constexpr uint32_t kFetchBond = 10;      ///< fetch, answered: the bond falls by this for each one on its way.
constexpr uint32_t kFetchGain = 5;       ///< fetch, arrived: it rises by this.
constexpr uint32_t kFetchBondMin = 50;   ///< fetch: only one with more arrives.
constexpr uint16_t kFetchRest = 30;      ///< fetch: the rest.
constexpr uint32_t kIgnoredMark = 200;   ///< knock, ignored: the mark.
constexpr uint16_t kKnockRest = 12;      ///< knock: the rest.
constexpr int32_t kSureCharm = 50;       ///< var.charm with which knock always comes.
constexpr uint32_t kCheckEvery = 8;      ///< The call_check step effect's steps.
constexpr auto kBondRole = static_cast<monster::RoleId>(battle_ids::ROLE_BOND);   ///< The role ask and fetch change.
constexpr auto kMarkRole = static_cast<monster::RoleId>(battle_ids::ROLE_MARK);   ///< The role ask and knock change.
///@}
/// @name The test's own numbers
///@{
constexpr uint32_t kRecordSeed = 91;    ///< Seed of the stream records are made from.
constexpr uint32_t kTestSeed = 5150;    ///< Seed of the checks' stream.
constexpr uint8_t kLevel = 6;           ///< The contacts' level (knock asks for 5).
constexpr uint8_t kLowLevel = 3;        ///< One that cannot knock.
constexpr uint8_t kCallerLevel = 8;     ///< The caller's level.
constexpr int32_t kRich = 5000;         ///< Money that covers a fee.
constexpr int32_t kPoor = 3;            ///< Money that does not.
constexpr uint32_t kFull = 100;         ///< A bond with which ask is always answered.
constexpr int kDraws = 400;             ///< Calls placed to see both answers.
constexpr uint32_t kLongWalk = 70000;   ///< More steps than a contact's counters hold.
///@}

battle::State g_state;          ///< The State lent to the step effects.
monster::Party g_party{};       ///< The party.
rng::Stream g_rng{kTestSeed};   ///< The draws.

/// A variable's place in the stand-in VM.
/// @param v  the variable
/// @return index into g_vars
constexpr int place(script::VarId v)
{
   return static_cast<int>(v);
}

/// A fresh record.
/// @param species  species index
/// @param level    level
/// @return the record
monster::Record make(uint16_t species, uint8_t level = kLevel)
{
   monster::Record rec{};
   rng::Stream r{kRecordSeed + species};
   CHECK(battle::make_monster(rec, species, level, r));
   return rec;
}

/// A record's species.
/// @param rec  the record
/// @return its species index
uint16_t species_of(const monster::Record& rec)
{
   return battle::find_species(AssetKey{monster::get(rec, monster::Role::SpeciesKey)});
}

/// Whether a text equals an ASCII string.
/// @param codes  the text
/// @param ascii  the string
/// @return true when they match
bool says(const text::Code* codes, const char* ascii)
{
   int k = 0;
   for (; ascii[k] != '\0'; ++k)
   {
      if (codes[k] != static_cast<text::Code>(ascii[k]))
      {
         return false;
      }
   }
   return codes[k] == text::kCodeEnd;
}

/// A party of a caller, and everything else as a new game has it.
void start()
{
   call::clear();
   g_party = monster::Party{};
   g_party.members[0] = make(SPECIES_CUBE, kCallerLevel);
   g_party.count = 1;
   g_vars[place(VAR_CHARM)] = 0;
   g_flag = false;
   g_started = kNoneStarted;
   g_scripts = 0;
   g_runner_busy = false;
   g_busy_after_start = false;
}

/// Puts a creature at the book's end.
/// @param species  its species
/// @param bond     its bond
/// @param level    its level
/// @return its place
uint8_t meet(uint16_t species, uint32_t bond = kBond, uint8_t level = kLevel)
{
   monster::Record rec = make(species, level);
   monster::set(rec, kBondRole, 0, bond);
   CHECK(call::add(CALL_LIST_BOOK, rec, &g_party) == call::Result::Ok);
   return static_cast<uint8_t>(call::count(CALL_LIST_BOOK) - 1);
}

/// A role of a contact in the book.
/// @param contact  its place
/// @param role     the role
/// @return its value
uint32_t role_of(uint8_t contact, monster::RoleId role)
{
   monster::Record rec{};
   CHECK(call::record(CALL_LIST_BOOK, contact, rec));
   return monster::get(rec, role, 0);
}

/// What joins a list, what does not, and what a contact is there.
void test_lists()
{
   start();
   CHECK(call::list_count() == NUM_CALL_LISTS && call::method_count() == NUM_CALL_METHODS);
   CHECK(call::capacity(CALL_LIST_BOOK) == kBookPlaces && call::capacity(CALL_LIST_DESK) == kDeskPlaces);
   CHECK(call::capacity(NUM_CALL_LISTS) == 0 && call::count(NUM_CALL_LISTS) == 0);
   CHECK(call::method_at(CALL_METHOD_ASK) != nullptr && call::method_at(NUM_CALL_METHODS) == nullptr);
   const monster::Record pupkin = make(SPECIES_PUPKIN);
   CHECK(call::add(NUM_CALL_LISTS, pupkin, &g_party) == call::Result::NoList);
   // the book takes no wyrm, and two of a species at most; the desk takes both
   CHECK(call::add(CALL_LIST_BOOK, make(SPECIES_WYRMLING), &g_party) == call::Result::Refused);
   CHECK(call::add(CALL_LIST_DESK, make(SPECIES_WYRMLING), &g_party) == call::Result::Ok);
   CHECK(meet(SPECIES_PUPKIN) == 0 && meet(SPECIES_PUPKIN) == 1);
   CHECK(call::add(CALL_LIST_BOOK, pupkin, &g_party) == call::Result::Refused);
   CHECK(call::accepts(CALL_LIST_DESK, pupkin, nullptr) && !call::accepts(NUM_CALL_LISTS, pupkin, nullptr));
   CHECK(meet(SPECIES_IMPLET) == kBookPlaces - 1);
   CHECK(call::add(CALL_LIST_BOOK, make(SPECIES_CUBE), &g_party) == call::Result::Full);
   const call::ContactInfo* one = call::info(CALL_LIST_BOOK, 0);
   CHECK(one != nullptr && one->calls == 0 && one->rest == 0 && one->state == call::State::Idle);
   CHECK(call::info(CALL_LIST_BOOK, kBookPlaces) == nullptr);
   // a contact leaves: the ones after it move up
   CHECK(call::drop(CALL_LIST_BOOK, kBookPlaces) == call::Result::NoContact);
   CHECK(call::drop(CALL_LIST_BOOK, 0) == call::Result::Ok && call::count(CALL_LIST_BOOK) == kBookPlaces - 1);
   monster::Record rec{};
   CHECK(call::record(CALL_LIST_BOOK, 1, rec) && species_of(rec) == SPECIES_IMPLET);
   CHECK(!call::record(CALL_LIST_BOOK, kBookPlaces - 1, rec));
   CHECK(call::count(CALL_LIST_DESK) == 1);
   call::clear();
   CHECK(call::count(CALL_LIST_BOOK) == 0 && call::count(CALL_LIST_DESK) == 0);
}

/// A party member becomes a contact: never an egg, never the last one that can battle.
void test_members()
{
   start();
   CHECK(call::add_member(CALL_LIST_DESK, g_party, 0) == call::Result::Refused && g_party.count == 1);
   monster::Record egg = make(SPECIES_IMPLET);
   CHECK(combine::make_egg(egg, 1));
   g_party.members[1] = egg;
   g_party.members[2] = make(SPECIES_PUPKIN);
   g_party.count = 3;
   CHECK(call::add_member(CALL_LIST_DESK, g_party, 1) == call::Result::Refused);
   CHECK(call::add_member(CALL_LIST_DESK, g_party, g_party.count) == call::Result::NoContact);
   CHECK(call::add_member(CALL_LIST_DESK, g_party, 0) == call::Result::Ok && g_party.count == 2);
   CHECK(combine::is_egg(g_party.members[0]) && species_of(g_party.members[1]) == SPECIES_PUPKIN);
   CHECK(call::add_member(CALL_LIST_DESK, g_party, 1) == call::Result::Refused);   // an egg would stay alone
   monster::Record rec{};
   CHECK(call::record(CALL_LIST_DESK, 0, rec) && species_of(rec) == SPECIES_CUBE);
}

/// ask: what a call would be, an answered one, its rest and changes, one that cannot be paid, both answers.
void test_ask()
{
   start();
   const uint8_t who = meet(SPECIES_PUPKIN, kFull);
   int32_t paid = -1;
   CHECK(call::standing(CALL_METHOD_ASK, who, &g_party) == call::Standing::Ready);
   CHECK(call::standing(CALL_METHOD_ASK, who + 1, &g_party) == call::Standing::NoContact);
   CHECK(call::standing(NUM_CALL_METHODS, who, &g_party) == call::Standing::NoContact);
   CHECK(call::odds(CALL_METHOD_ASK, who, &g_party) == static_cast<int32_t>(kFull));   // no more than all
   const int32_t fee = kLevel * kAskPerLevel;
   CHECK(call::fee(CALL_METHOD_ASK, who, &g_party) == fee);
   CHECK(call::place_call(CALL_METHOD_ASK, who, kPoor, &g_party, g_rng, paid) == call::Answer::Poor && paid == 0);
   CHECK(call::info(CALL_LIST_BOOK, who)->rest == 0);   // not made: nothing changed
   CHECK(call::place_call(CALL_METHOD_ASK, who, kRich, &g_party, g_rng, paid) == call::Answer::Answered);
   CHECK(paid == fee && call::info(CALL_LIST_BOOK, who)->calls == 1);
   CHECK(call::info(CALL_LIST_BOOK, who)->rest == kAskRest + 1);
   // the changes count this call, and the second one reads the first
   CHECK(role_of(who, kBondRole) == kFull + kAskBond && role_of(who, kMarkRole) == kFull + kAskBond);
   CHECK(call::fee(CALL_METHOD_ASK, who, &g_party) == fee + 1);
   CHECK(call::standing(CALL_METHOD_ASK, who, &g_party) == call::Standing::Resting);
   CHECK(call::place_call(CALL_METHOD_ASK, who, kRich, &g_party, g_rng, paid) == call::Answer::NotMade && paid == 0);
   call::walked(kAskRest, &g_party, g_rng);
   CHECK(call::standing(CALL_METHOD_ASK, who, &g_party) == call::Standing::Resting);
   call::walked(1, &g_party, g_rng);
   CHECK(call::standing(CALL_METHOD_ASK, who, &g_party) == call::Standing::Ready);
   // no fee is asked for: a negative amount
   CHECK(call::place_call(CALL_METHOD_ASK, who, -1, &g_party, g_rng, paid) == call::Answer::Answered && paid == 0);
   CHECK(role_of(who, kBondRole) == kFull + kAskBond + 2 * kAskBond);
}

/// ask's condition and its odds: a flag, the contact's own bond; an unanswered call costs nothing.
void test_odds()
{
   start();
   const uint8_t who = meet(SPECIES_PUPKIN);
   g_flag = true;
   CHECK(call::standing(CALL_METHOD_ASK, who, &g_party) == call::Standing::Refused);
   g_flag = false;
   CHECK(call::odds(CALL_METHOD_ASK, who, &g_party) == static_cast<int32_t>(kBond) + kCallerLevel);
   CHECK(call::odds(CALL_METHOD_ASK, who, nullptr) == static_cast<int32_t>(kBond));   // no party: no caller
   int answered = 0;
   for (int k = 0; k < kDraws; ++k)
   {
      start();
      meet(SPECIES_PUPKIN);
      int32_t paid = 0;
      const call::Answer a = call::place_call(CALL_METHOD_ASK, 0, kRich, &g_party, g_rng, paid);
      CHECK(a == call::Answer::Answered || a == call::Answer::Unanswered);
      CHECK((paid != 0) == (a == call::Answer::Answered));
      CHECK(call::info(CALL_LIST_BOOK, 0)->rest == kAskRest + 1);
      CHECK(role_of(0, kBondRole) == (a == call::Answer::Answered ? kBond + kAskBond : kBond - kAskLoss));
      answered += a == call::Answer::Answered ? 1 : 0;
   }
   constexpr int kLeast = kDraws * 7 / 10;   // 78 in 100
   constexpr int kMost = kDraws * 86 / 100;
   CHECK(answered > kLeast && answered < kMost);
   // too low a bond: the condition
   call::clear();
   meet(SPECIES_PUPKIN, kBond - kAskLoss);
   CHECK(call::standing(CALL_METHOD_ASK, 0, &g_party) == call::Standing::Refused);
}

/// fetch: the contact is on its way, arrives and joins the party; another is lost and stays a contact.
void test_fetch()
{
   start();
   const uint8_t near = meet(SPECIES_PUPKIN);
   const uint8_t away = meet(SPECIES_IMPLET, kFetchBondMin + kFetchBond);
   int32_t paid = 0;
   CHECK(call::place_call(CALL_METHOD_FETCH, near, -1, &g_party, g_rng, paid) == call::Answer::Answered);
   CHECK(call::standing(CALL_METHOD_ASK, near, &g_party) == call::Standing::Coming);
   CHECK(call::info(CALL_LIST_BOOK, near)->steps == kFetchAfter - kCallerLevel);
   CHECK(role_of(near, kBondRole) == kBond);   // nobody was on the way yet
   CHECK(call::place_call(CALL_METHOD_FETCH, away, -1, &g_party, g_rng, paid) == call::Answer::Answered);
   CHECK(role_of(away, kBondRole) == kFetchBondMin);
   call::Notice notice{};
   call::walked(kFetchAfter - kCallerLevel - 1, &g_party, g_rng);
   CHECK(!call::next_event(notice) && call::arrived(CALL_LIST_BOOK) == call::kNone);
   call::walked(1, &g_party, g_rng);
   CHECK(call::arrived(CALL_LIST_BOOK) == near && role_of(near, kBondRole) == kBond + kFetchGain);
   CHECK(call::standing(CALL_METHOD_ASK, near, &g_party) == call::Standing::Arrived);
   CHECK(call::info(CALL_LIST_BOOK, away)->state == call::State::Idle && role_of(away, kBondRole) == 0);
   CHECK(call::next_event(notice) && notice.event == call::Event::Arrive && notice.contact == near);
   call::told(notice);
   CHECK(call::next_event(notice) && notice.event == call::Event::Lose && notice.contact == away);
   CHECK(notice.method == CALL_METHOD_FETCH);
   call::told(notice);
   CHECK(!call::next_event(notice));
   // into the party, its health full; a full party has no room
   monster::Record hurt{};
   CHECK(call::record(CALL_LIST_BOOK, near, hurt));
   const uint32_t health = monster::get(hurt, monster::Role::CurrentHp);
   monster::set(hurt, monster::Role::CurrentHp, 0, 1);
   CHECK(health > 1 && call::set_record(CALL_LIST_BOOK, near, hurt));
   g_party.count = monster::kLayout.party_size;
   CHECK(call::take(CALL_LIST_BOOK, g_party) == call::Result::Full);
   g_party.count = 1;
   CHECK(call::take(CALL_LIST_BOOK, g_party) == call::Result::Ok && g_party.count == 2);
   CHECK(species_of(g_party.members[1]) == SPECIES_PUPKIN && call::count(CALL_LIST_BOOK) == 1);
   CHECK(monster::get(g_party.members[1], monster::Role::CurrentHp) == health);
   CHECK(call::take(CALL_LIST_BOOK, g_party) == call::Result::NoContact);
   CHECK(call::take(NUM_CALL_LISTS, g_party) == call::Result::NoList);
   // more steps than the counters hold
   call::walked(kLongWalk, &g_party, g_rng);
   CHECK(call::info(CALL_LIST_BOOK, 0)->rest == 0);
}

/// The incoming methods: who can call, one call at a time, answered and ignored, a call whose contact leaves.
void test_incoming()
{
   start();
   int32_t paid = 0;
   meet(SPECIES_IMPLET, kBond, kLowLevel);
   const uint8_t who = meet(SPECIES_PUPKIN);
   CHECK(call::place_call(CALL_METHOD_KNOCK, who, -1, &g_party, g_rng, paid) == call::Answer::NotMade);
   CHECK(!call::check(STEP_EFFECT_CALL_CHECK, &g_party, g_rng) && call::ringing() == nullptr);   // odds of 0
   CHECK(call::answer(true, &g_party, g_rng) == call::Answer::NotMade);
   g_vars[place(VAR_CHARM)] = kSureCharm;
   CHECK(!call::check(STEP_EFFECT_EGG_CYCLE, &g_party, g_rng) && !call::check(call::kNoCheck, &g_party, g_rng));
   CHECK(call::check(STEP_EFFECT_CALL_CHECK, &g_party, g_rng));
   const call::Ringing* ring = call::ringing();
   CHECK(ring != nullptr && ring->method == CALL_METHOD_KNOCK && ring->contact == who);   // the only one that may
   CHECK(!call::check(STEP_EFFECT_CALL_CHECK, &g_party, g_rng));   // one at a time
   // the call follows its contact when another one leaves
   CHECK(call::drop(CALL_LIST_BOOK, 0) == call::Result::Ok && call::ringing()->contact == 0);
   CHECK(call::answer(true, &g_party, g_rng) == call::Answer::Answered && call::ringing() == nullptr);
   CHECK(role_of(0, kMarkRole) == 1 && call::info(CALL_LIST_BOOK, 0)->rest == kKnockRest);
   CHECK(!call::check(STEP_EFFECT_CALL_CHECK, &g_party, g_rng));   // it rests
   call::walked(kKnockRest, &g_party, g_rng);
   CHECK(call::check(STEP_EFFECT_CALL_CHECK, &g_party, g_rng));
   CHECK(call::answer(false, &g_party, g_rng) == call::Answer::Unanswered);
   CHECK(role_of(0, kMarkRole) == kIgnoredMark && call::info(CALL_LIST_BOOK, 0)->calls == 1);
   call::walked(kKnockRest, &g_party, g_rng);
   CHECK(call::check(STEP_EFFECT_CALL_CHECK, &g_party, g_rng));
   CHECK(call::drop(CALL_LIST_BOOK, 0) == call::Result::Ok && call::ringing() == nullptr);
   // the desk's method on the same step effect: always, and the contact is there at once
   CHECK(call::add(CALL_LIST_DESK, make(SPECIES_WYRMLING), &g_party) == call::Result::Ok);
   CHECK(call::check(STEP_EFFECT_CALL_CHECK, &g_party, g_rng) && call::ringing()->method == CALL_METHOD_SIGNAL);
   CHECK(call::answer(true, &g_party, g_rng) == call::Answer::Answered && call::arrived(CALL_LIST_DESK) == 0);
}

/// Walking: a run of the step effect makes a call ring and starts the ring script, once; the arrival's follows.
void test_steps()
{
   namespace se = script::step_effects;
   start();
   g_vars[place(VAR_CHARM)] = kSureCharm;
   meet(SPECIES_IMPLET, kBond, kLowLevel);
   const uint8_t who = meet(SPECIES_PUPKIN);
   battle::StepScope scope(g_state, g_party, g_rng);
   battle::StepEvent ev{};
   const auto walk = [&ev](uint32_t steps)
   {
      se::walked(steps);
      while (battle::step_next(ev))
      {
      }
   };
   walk(kCheckEvery - 1);
   CHECK(call::ringing() == nullptr && g_scripts == 0);
   g_runner_busy = true;   // another script runs: the call rings, its script waits
   walk(1);
   CHECK(call::ringing() != nullptr && g_scripts == 0);
   g_runner_busy = false;
   walk(0);
   CHECK(g_scripts == 1 && g_started == static_cast<uint16_t>(SCRIPT_CALL_RINGS));
   CHECK(g_vars[place(VAR_CALL_METHOD)] == CALL_METHOD_KNOCK && g_vars[place(VAR_CALL_CONTACT)] == who);
   walk(1);
   CHECK(g_scripts == 1);   // told once
   CHECK(call::answer(false, &g_party, g_rng) == call::Answer::Unanswered);
   g_vars[place(VAR_CHARM)] = 0;
   // the way of a contact counts the steps walked; two events start their scripts one after the other
   int32_t paid = 0;
   CHECK(call::place_call(CALL_METHOD_FETCH, 0, -1, &g_party, g_rng, paid) == call::Answer::Answered);
   call::walked(kKnockRest, &g_party, g_rng);
   CHECK(call::arrived(CALL_LIST_BOOK) == 0);
   monster::Record weak{};
   CHECK(call::record(CALL_LIST_BOOK, who, weak));
   monster::set(weak, kBondRole, 0, 1);
   CHECK(call::set_record(CALL_LIST_BOOK, who, weak));
   CHECK(call::place_call(CALL_METHOD_FETCH, who, -1, &g_party, g_rng, paid) == call::Answer::Answered);
   call::walked(kFetchAfter, &g_party, g_rng);
   g_busy_after_start = true;
   walk(0);
   CHECK(g_scripts == 2 && g_started == static_cast<uint16_t>(SCRIPT_CALL_ARRIVES) && g_vars[place(VAR_CALL_CONTACT)] == 0);
   walk(0);
   CHECK(g_scripts == 2 && g_vars[place(VAR_CALL_CONTACT)] == 0);   // the first one still reads its variables
   g_runner_busy = false;
   walk(0);
   CHECK(g_scripts == 3 && g_started == static_cast<uint16_t>(SCRIPT_CALL_LOST) && g_vars[place(VAR_CALL_CONTACT)] == who);
}

/// The default script port: every statement, and the menu of a list's contacts.
void test_port()
{
   namespace cp = script::contact;
   using Op = script::ContactOp;
   start();
   script::boxes::attach(nullptr, &g_party);
   CHECK(cp::query(Op::Meet, CALL_LIST_BOOK, SPECIES_PUPKIN, kLevel) == 1);
   CHECK(cp::query(Op::Meet, CALL_LIST_BOOK, SPECIES_WYRMLING, kLevel) == 0);
   CHECK(cp::query(Op::Meet, CALL_LIST_BOOK, -1, kLevel) == 0);
   CHECK(cp::query(Op::Add, CALL_LIST_BOOK, 0, 0) == 0);   // the last one stays
   g_party.members[1] = make(SPECIES_IMPLET);
   g_party.count = 2;
   CHECK(cp::query(Op::Add, CALL_LIST_BOOK, 1, 0) == 1 && g_party.count == 1);
   CHECK(cp::query(Op::Count, CALL_LIST_BOOK, 0, 0) == 2);
   CHECK(cp::query(Op::Species, CALL_LIST_BOOK, 1, 0) == SPECIES_IMPLET);
   CHECK(cp::query(Op::Role, CALL_LIST_BOOK, 1, battle_ids::ROLE_BOND) == static_cast<int32_t>(kBond));
   CHECK(cp::query(Op::Role, CALL_LIST_BOOK, -1, battle_ids::ROLE_BOND) == 0);
   CHECK(cp::query(Op::Status, CALL_METHOD_ASK, 0, 0) == static_cast<int32_t>(call::Standing::Ready));
   CHECK(cp::query(Op::Odds, CALL_METHOD_ASK, 0, 0) == static_cast<int32_t>(kBond) + kCallerLevel);
   CHECK(cp::query(Op::Fee, CALL_METHOD_ASK, 0, 0) == kLevel * kAskPerLevel);
   // the menu: a species' name, or the nickname
   monster::Record named{};
   CHECK(call::record(CALL_LIST_BOOK, 1, named));
   monster::set(named, monster::Role::Nickname, 0, 'Z');
   monster::set(named, monster::Role::Nickname, 1, text::kCodeEnd);
   CHECK(call::set_record(CALL_LIST_BOOK, 1, named));
   g_choice = -1;
   cp::pick_open(CALL_LIST_BOOK);
   CHECK(g_option_count == 2 && cp::poll() == cp::kContactRunning);
   CHECK(says(g_options[0], "Pupkin") && says(g_options[1], "Z"));
   g_choice = 1;
   CHECK(cp::poll() == 2);
   cp::pick_open(CALL_LIST_DESK);   // nobody there
   CHECK(cp::poll() == 0);
   // calls
   int32_t paid = 0;
   CHECK(cp::call(CALL_METHOD_ASK, 0, kPoor, paid) == static_cast<int32_t>(call::Answer::Poor) && paid == 0);
   CHECK(cp::call(CALL_METHOD_FETCH, 0, -1, paid) == static_cast<int32_t>(call::Answer::Answered));
   CHECK(cp::query(Op::Calls, CALL_LIST_BOOK, 0, 0) == 1 && cp::query(Op::Waiting, CALL_LIST_BOOK, 0, 0) == 0);
   call::walked(kFetchAfter, &g_party, g_rng);
   CHECK(cp::query(Op::Waiting, CALL_LIST_BOOK, 0, 0) == 1 && cp::query(Op::Take, CALL_LIST_BOOK, 0, 0) == 1);
   CHECK(g_party.count == 2 && cp::query(Op::Take, CALL_LIST_BOOK, 0, 0) == 0);
   g_vars[place(VAR_CHARM)] = kSureCharm;
   CHECK(call::check(STEP_EFFECT_CALL_CHECK, &g_party, g_rng));
   CHECK(cp::query(Op::Ringing, CALL_METHOD_KNOCK, 0, 0) == 1 && cp::query(Op::Ringing, CALL_METHOD_SIGNAL, 0, 0) == 0);
   CHECK(cp::query(Op::Answer, CALL_METHOD_SIGNAL, 0, 0) == 0 && call::ringing() != nullptr);
   CHECK(cp::query(Op::Answer, CALL_METHOD_KNOCK, 0, 0) == static_cast<int32_t>(call::Answer::Answered));
   CHECK(cp::query(Op::Drop, CALL_LIST_BOOK, 0, 0) == 1 && cp::query(Op::Drop, CALL_LIST_BOOK, 0, 0) == 0);
}

/// Writes an image over the medium.
/// @param bytes  the image
/// @param size   its bytes
/// @return true when it was written
bool put_image(const uint8_t* bytes, uint32_t size)
{
   namespace medium = capsule::hal::save;
   const bool ok = medium::begin(true) && medium::erase(0, medium::capacity()) && medium::program(0, bytes, size) &&
                   medium::commit();
   medium::end();
   return ok;
}

/// The save image: the build's own contacts come back; what another build wrote finds its place or is refused.
void test_save()
{
   start();
   CHECK(call::add(CALL_LIST_DESK, make(SPECIES_WYRMLING), &g_party) == call::Result::Ok);
   meet(SPECIES_IMPLET);
   const uint8_t who = meet(SPECIES_PUPKIN);
   int32_t paid = 0;
   CHECK(call::place_call(CALL_METHOD_FETCH, who, -1, &g_party, g_rng, paid) == call::Answer::Answered);
   monster::Record before{};
   CHECK(call::record(CALL_LIST_BOOK, who, before));
   const call::ContactInfo was = *call::info(CALL_LIST_BOOK, who);
   const save::Sources src{nullptr, nullptr, nullptr, nullptr};
   CHECK(save::section_size(save::Section::Contacts) == kContactsMost);
   CHECK(save::write(src) == save::Status::Ok);
   call::clear();
   save::Notes notes{};
   CHECK(save::read(src, &notes) == save::Status::Ok && notes.moved_records == 0);
   CHECK(call::count(CALL_LIST_BOOK) == 2 && call::count(CALL_LIST_DESK) == 1);
   monster::Record after{};
   CHECK(call::record(CALL_LIST_BOOK, who, after));
   bool same = true;
   for (uint32_t k = 0; k < monster::kLayout.record_bytes; ++k)
   {
      same = same && before.bytes[k] == after.bytes[k];
   }
   CHECK(same);
   const call::ContactInfo& now = *call::info(CALL_LIST_BOOK, who);
   CHECK(now.calls == was.calls && now.rest == was.rest && now.steps == was.steps && now.state == was.state);
   CHECK(now.method == CALL_METHOD_FETCH && now.told == was.told);
   for (const ImageCase& c : kCases)
   {
      start();
      meet(SPECIES_CUBE);
      CHECK(put_image(c.bytes, c.size));
      notes = save::Notes{};
      const save::Status got = save::read(src, &notes);
      const bool as_said = got == (c.loads ? save::Status::Ok : save::Status::OtherShape) &&
                           call::count(CALL_LIST_BOOK) == c.book && call::count(CALL_LIST_DESK) == c.desk &&
                           (!c.loads || notes.moved_records == c.moved);
      CHECK(as_said);
      if (!as_said)
      {
         std::printf("  image: %s\n", c.name);
      }
      for (uint8_t k = 0; k < c.held_count; ++k)
      {
         const Held& h = c.held[k];
         monster::Record rec{};
         const call::ContactInfo* one = call::info(h.list, h.place);
         CHECK(call::record(h.list, h.place, rec) && rec.bytes[0] == h.byte);
         CHECK(one != nullptr && one->state == static_cast<call::State>(h.state) && one->method == h.method);
      }
   }
}

} // namespace

/// Runs the checks.
/// @return process exit status
int main()
{
   test_lists();
   test_members();
   test_ask();
   test_odds();
   test_fetch();
   test_incoming();
   test_steps();
   test_port();
   test_save();
   std::printf("call_tests: %d checks, %d failures\n", g_checks, g_failures);
   return g_failures == 0 ? 0 : 1;
}
