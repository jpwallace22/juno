#pragma once
#include <string>

/// Reads the Starlink dish over the van Wi-Fi (local only): status every minute, the 15-minute
/// history every 15 minutes, and writes the summary into the state store.
namespace hub::dish {

void poll();             // call from loop(); does nothing while off Wi-Fi
std::string readNow();   // console "dish": fetch both now and describe
std::string describe();  // the stored summary

}  // namespace hub::dish
