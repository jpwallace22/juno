#pragma once
#include <string>

/// Reads the Starlink dish over the van Wi-Fi (local only): status every minute, the 15-minute
/// history every 15 minutes, and writes the summary into the state store.
namespace hub::dish {

void run();              // the internet task only (internet.h): reads it when it's due
void askNow();           // console "dish": both, now. What it finds is printed when it's there
std::string describe();  // the stored summary

}  // namespace hub::dish
