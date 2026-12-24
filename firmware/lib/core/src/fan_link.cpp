#include "fan_link.h"

namespace hub::fan {

LinkKeeper::Do LinkKeeper::next(Millis now, bool open, bool needed, bool watching, bool heard) {
    if (!needed) tries_ = 0;
    if (released(now)) {
        tries_ = 0, failedAt_ = 0;
        return open ? Do::close : needed ? Do::giveUp : Do::nothing;
    }
    if (open) {
        tries_ = 0, failedAt_ = 0;
        if (needed || watching || !usedAt_) usedAt_ = now;
        return now - usedAt_ > kLinger ? Do::close : Do::nothing;
    }
    if (!heard) return Do::nothing;
    if (needed) {
        if (tries_ >= kTries) return tries_ = 0, failedAt_ = 0, Do::giveUp;
        if (tries_ && now - failedAt_ < kBetween) return Do::nothing;
    } else if (!watching || (failedAt_ && now - failedAt_ < kWatchingRetry)) {
        return Do::nothing;
    }
    forRequest_ = needed, usedAt_ = now;
    return Do::open;
}

void LinkKeeper::failed(Millis now) {
    failedAt_ = now;
    if (forRequest_) tries_++;
}

}  // namespace hub::fan
