#pragma once
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <string>

/// A command's id in the log. Every line about one starts "cmd <8 characters>: ", here, on the server and in the
/// apps, so `task trace` can follow a tap to the device and back (docs/HUB.md, "Seeing what happened").
namespace hub {

/// The first 8 letters and digits, in lower case.
inline std::string shortId(const std::string& id) {
    std::string out;
    for (const char c : id)
        if (std::isalnum(uint8_t(c)) && out.size() < 8) out += char(std::tolower(uint8_t(c)));
    return out.empty() ? "no-id" : out;
}

/// For a command that starts here (the screen, the console): 4 digits of this boot, then a count.
inline std::string madeId(const char* boot, uint32_t n) {
    char out[9];
    snprintf(out, sizeof out, "%.4s%04x", boot, unsigned(n & 0xFFFF));
    return out;
}

}  // namespace hub
