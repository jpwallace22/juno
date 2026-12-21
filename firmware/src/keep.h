#pragma once
#include <cstdint>

/// Keeping the history, log and clock through a restart (docs/OBSERVABILITY-PLAN.md §3): the decision at
/// boot, with its guards (lib/core kept.h keepAtBoot): the "keep" switch, the restart-loop fail-safe, and
/// a believable last boot. Restores the clock if it keeps.
namespace hub::keep {

/// First thing at boot, after settings::begin() (the switch). Returns the last boot's length for
/// log::begin and history::begin to restore from, or -1: start fresh, as without keeping.
int64_t begin(bool powerCut, bool unplanned);
void logDecision();  // after log::begin(): what was decided and why
void poll();         // call from loop(): the kept clock each second; the fail-safe count clears after 5 min

}  // namespace hub::keep
