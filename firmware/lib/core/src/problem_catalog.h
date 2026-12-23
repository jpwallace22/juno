#pragma once
#include "problems.h"

/// Every notification the hub can raise (docs/NOTIFICATIONS.md §4): one entry each. Adding or editing a
/// notification happens here and nowhere else (the server and Juno only carry what the hub sends).
namespace hub {

/// `resetReason`: why this boot happened (an unplanned one is a problem itself).
/// `crash`: what the crash report says ("LoadProhibited in loopTask"), shown in the crash notification;
/// empty: the restart reason is shown instead. `fan`: the van has a roof fan (settings).
void addProblemCatalog(ProblemTracker& t, const char* resetReason, const char* crash = "", bool fan = false);

}  // namespace hub
