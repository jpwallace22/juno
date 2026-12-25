#pragma once
#include <ArduinoJson.h>

#include <optional>

#include "sample.h"

/// A minute of history as it travels to the server and back (docs/MESSAGES.md, "History row"): an array, null for unknown.
/// Newer values go on the end, so rows from before them are shorter and still read.
namespace hub {

void writeRow(JsonArray row, const Sample& s, uint32_t minute);
/// Nothing if it isn't a row. `bootMinute`: the Unix minute the hub started, which Sample::upMin counts from.
std::optional<Sample> readRow(JsonArrayConst row, int64_t bootMinute);

}  // namespace hub
