#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

/// A finger on one of the hub screen's graphs: which reading it's on, and what the screen writes there. No drawing here
/// (src/ui.h, GraphTouch); tested in test/test_dashboard. The phone does the same sums (JunoKit HubDay).
namespace hub::graph {

/// What a 24-hour graph's numbers are, as Day keeps them (sample.h).
enum class Shows { degrees, tenthsOfDegrees, percent, watts, tenthsOfSpeed };

/// The reading nearest `across` (0 the graph's left edge, 1 its right); -1 with none.
int pointAt(double across, size_t count);
/// The day under `across`, or the latest one past it; -1 with none yet. `length`: the whole month's days.
int dayAt(double across, int length, size_t days);

/// "58°", "86%", "148 W", "Speed 8"; a dash where there was no reading.
std::string reading(Shows shows, int16_t value);
/// "10.1 GB".
std::string data(double gb);

/// strftime's `f` of a time (Unix seconds), in the van's timezone or UTC, without a leading zero.
std::string timeText(const char* f, int64_t at, bool utc = false);
/// When a reading was, "5:11 AM": the graph is 24 hours wide and ends at `endsAt` (Unix time). Empty if that's 0: no clock.
std::string timeOf(int point, size_t count, int64_t endsAt);
/// Under the graph: "8 PM", or "Now" for 0 hours ago.
std::string hourAgo(int hours, int64_t endsAt);
/// "Dec 16": Starlink's days are UTC, whatever the hub's timezone. Empty if the month's start isn't known.
std::string dayOf(int day, int64_t startsAt);

}  // namespace hub::graph
