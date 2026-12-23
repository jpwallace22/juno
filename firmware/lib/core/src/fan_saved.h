#pragma once
#include <optional>
#include <string>

#include "fan.h"

/// What the hub remembers about the fan (fan::Saved) as it's kept in flash and through restarts: JSON, so an
/// update that adds a field still reads the old copy.
namespace hub::fan {

/// `epoch`: when, Unix seconds (0 unknown), so the timer can count the time away.
std::string toJson(const Saved& s, uint32_t epoch);
struct Restored {
    Saved saved;
    uint32_t epoch = 0;
};
std::optional<Restored> fromJson(const std::string& json);

/// Whether `now` must reach flash at once: what a power cut would otherwise lose for good, because it can't be
/// measured (the lid, the direction, a press that may change them) or shows the cut itself. The rest can wait
/// a few seconds, so a run of speed presses is one write.
bool saveAtOnce(const Saved& stored, const Saved& now);
/// Whether anything changed worth a write. Not the time left (it's counted from the last write) nor Auto's
/// own changes of speed.
bool worthSaving(const Saved& stored, const Saved& now);

}  // namespace hub::fan
