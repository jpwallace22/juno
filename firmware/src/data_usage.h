#pragma once
#include <string>

/// How much data Space Beam has used this billing month: asks Starlink's account service with a saved sign-in while
/// Space Beam is online, and writes the answer into the state store (docs/HUB.md, "Data usage"). It has its own task,
/// so waiting for the internet never holds up a command.
namespace hub::usage {

void begin();
void poll();  // call from loop(): saves a newer sign-in when Starlink sent one
void askNow();
/// Console "sign-in <cookies>" (task hub:sign-in): saves a new one and tries it. What came of the saving, in words.
std::string signIn(const std::string& cookies);
std::string describe();

}  // namespace hub::usage
