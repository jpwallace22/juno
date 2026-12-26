#pragma once
#include <ArduinoJson.h>

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "usage.h"

/// What Starlink's account service answers (docs/DEVICES.md, "Starlink's account service"), and the saved sign-in it's
/// asked with. No network here; tested in test_usage. The sign-in is a secret: never in a log line or a message.
namespace hub::usage {

/// The billing month `now` (Unix time) falls in. Low-speed data isn't counted: it isn't part of the allowance.
/// Nothing, and why, if the answer isn't as expected.
std::optional<Month> readMonth(const std::string& json, int64_t now, std::string& why,
                               ArduinoJson::Allocator* memory = nullptr);

/// Which account and line to ask about.
struct Line {
    std::string account, line;
};
std::optional<Line> readLine(const std::string& json, ArduinoJson::Allocator* memory = nullptr);
/// The 15-minute access the saved sign-in is exchanged for; empty if there's none.
std::string readAccess(const std::string& json);

/// The part of a browser's starlink.com cookies that works on its own, as a Cookie header; empty if it isn't there whole.
/// (A long cookie is split: "…V1=chunks-2; …V1C1=…; …V1C2=…".)
std::string signInFrom(const std::string& cookies);
/// Starlink may answer with a newer sign-in: that one if it's whole, else empty.
std::string replacement(const std::vector<std::pair<std::string, std::string>>& setCookies);

}  // namespace hub::usage
