#pragma once
#include <string>

/// The crash report the chip saves to flash on every crash (core dump, docs/HUB.md, "Seeing what happened"):
/// the reason, the task, where it crashed and the calls that led there, and the fingerprint of the
/// firmware that crashed. A report stays until the next crash replaces it.
namespace hub::crashreport {

/// At boot, after log::begin(). `crashed`: this boot follows a crash or watchdog, so the report in flash
/// is this one's: it's logged (it reaches the server with the other lines, `task crash` decodes it).
/// Returns a short description for the crash notification ("LoadProhibited in loopTask"), or "".
std::string begin(bool crashed);

/// The report in flash, whatever its age, for the console ("crash").
std::string describe();

}  // namespace hub::crashreport
