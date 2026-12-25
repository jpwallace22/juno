#pragma once
#include <ArduinoJson.h>

#include <optional>

#include "fan.h"

/// The fan as the server, phone and watch see it (docs/MESSAGES.md, "Snapshot" and "Commands"). Examples both ways:
/// test/fixtures/fan.json, which the server's and Juno's tests read too.
namespace hub::fan {

/// The snapshot's `fan` card, and the `fan` of a command's ack.
void write(JsonObject o, const View& v);

/// A command's `fan`: a state to be in, never a button. `why` when there's no request in it.
struct Command {
    std::optional<Request> request;
    const char* why = "";
};
Command readCommand(JsonVariantConst v);
/// The same, written: how a request from the hub's own screen reads in the log.
void write(JsonObject o, const Request& q);

}  // namespace hub::fan
