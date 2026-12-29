/// @file
/// D-52: the engine library's port battle::research_event() (capsule/battle/battle.h): the bestiary's research
/// counters (capsule/bestiary/bestiary.h raise_event(): the species' first entry, every task of it that the event
/// raises). Without a research function raise_event() answers at once (research_data()'s weak default is nullptr).
/// Weak: a game with its own research rules defines its own.
#include "capsule/battle/battle.h"
#include "capsule/bestiary/bestiary.h"
#include "capsule/core/memory.h"

namespace capsule::battle
{

// the two enums name the same events in the same order
static_assert(static_cast<int>(ResearchEvent::NUM_EVENTS) == static_cast<int>(bestiary::TaskEvent::NUM_EVENTS));
static_assert(static_cast<int>(ResearchEvent::MoveUsed) == static_cast<int>(bestiary::TaskEvent::MoveUsed));
static_assert(static_cast<int>(ResearchEvent::Seen) == static_cast<int>(bestiary::TaskEvent::Seen));
static_assert(kNone16 == bestiary::kAnyMove);   // "no move" (an event other than MoveUsed) meets only any-move tasks

CAPSULE_WEAK void research_event(ResearchEvent event, uint16_t species, uint16_t move)
{
   bestiary::raise_event(static_cast<bestiary::TaskEvent>(event), species, move);
}

} // namespace capsule::battle
