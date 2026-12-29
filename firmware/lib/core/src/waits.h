#pragma once
#include "core_time.h"

/// How long things wait, for everything between the hub, the apps and the server (docs/MESSAGES.md).
namespace hub {

/// A press may take this long to reach the hub. Made longer ago than that, or ahead of the clock it was made by, it's
/// refused: it never runs late. Once taken, it isn't late, however long the device takes.
constexpr Millis kPressReach = 5 * kSecond;

constexpr bool isLate(Millis made, Millis now) {
    return now > made ? now - made > kPressReach : made - now > kPressReach;
}

}  // namespace hub
