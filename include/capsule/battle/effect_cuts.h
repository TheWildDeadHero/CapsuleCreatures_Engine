/// @file
/// D-53: the effect VM's cut points (docs/USAGE.md "Exclusion manifest"). A game's exclusion manifest may leave out
/// any effect op, read (Ref) or hook its battle data's logic does not use (the battle compiler refuses data that uses
/// one); cmake/exclude.cmake writes them into capsule/exclude_config.h as arrays in enum order, and the code that runs
/// an item asks these functions in an `if constexpr`, so an item left out has no code:
///
/// - an op: the VM's case for it (src/battle/effect_vm.cpp) faults with Fault::BadOpcode, a host primitive's
///   (src/battle/effect_host.cpp host_action(), battler_action()) fails the run; where ops share one body (Load and
///   Store, the jumps, Get and Set, the two-operand arithmetic, ...) the body drops when all of them are out (a
///   left-out one among kept ones runs the shared body, or gives 0, as no program has it);
/// - a read: the host's and the point handlers' reads of it give 0 (a write is dropped);
/// - a hook: its dispatch sites do not dispatch it (no owner handles it).
///
/// Without a manifest every function here is false, every cut point compiles to the code it guards and the engine is
/// what it was. Engine-internal: it needs the build's generated capsule/exclude_config.h (every engine target has it).
#pragma once

#include "capsule/battle/effect.h"
#include "capsule/exclude_config.h"

#include <initializer_list>

namespace capsule::battle::effect
{

static_assert(sizeof(exclude::kEffectOps) / sizeof(exclude::kEffectOps[0]) == kOpCount,
              "capsule/exclude_config.h's effect ops do not match the Op enum (cmake/exclude.cmake reads it)");
static_assert(sizeof(exclude::kEffectRefs) / sizeof(exclude::kEffectRefs[0]) == static_cast<int>(Ref::NUM_REFS),
              "capsule/exclude_config.h's effect reads do not match the Ref enum (cmake/exclude.cmake reads it)");
static_assert(sizeof(exclude::kEffectHooks) / sizeof(exclude::kEffectHooks[0]) == kHookCount,
              "capsule/exclude_config.h's effect hooks do not match the Hook enum (cmake/exclude.cmake reads it)");

/// Whether this build leaves an effect op out.
/// @param op  the op
/// @return true when the exclusion manifest lists it
constexpr bool op_cut(Op op)
{
   return exclude::kEffectOps[static_cast<int>(op)];
}

/// Whether this build leaves an effect read out.
/// @param ref  the read
/// @return true when the exclusion manifest lists it
constexpr bool ref_cut(Ref ref)
{
   return exclude::kEffectRefs[static_cast<int>(ref)];
}

/// Whether this build leaves an effect hook out.
/// @param hook  the hook
/// @return true when the exclusion manifest lists it
constexpr bool hook_cut(Hook hook)
{
   return exclude::kEffectHooks[static_cast<int>(hook)];
}

/// Whether this build keeps an effect hook (its dispatch sites read this in an `if constexpr`).
/// @param hook  the hook
/// @return true unless the exclusion manifest lists it
constexpr bool hook_kept(Hook hook)
{
   return !hook_cut(hook);
}

/// Whether this build leaves out every op of a list (a body several ops share drops when all of them are out).
/// @param ops  the ops
/// @return true when each is cut
constexpr bool all_cut(std::initializer_list<Op> ops)
{
   for (const Op op : ops)
   {
      if (!op_cut(op))
      {
         return false;
      }
   }
   return true;
}

/// Whether some op that decodes its immediates as @p imm is kept (the VM's decode of that kind drops otherwise).
/// @param imm  the immediates kind
/// @return true when a kept op uses it
constexpr bool imm_kept(Imm imm)
{
   for (int i = 0; i < kOpCount; ++i)
   {
      if (kOpInfo[i].imm == imm && !exclude::kEffectOps[i])
      {
         return true;
      }
   }
   return false;
}

} // namespace capsule::battle::effect
