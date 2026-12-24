#include "hold.h"

#include <algorithm>

namespace hub {

Hold::Step Hold::held(Millis now) {
    if (!down_ || now < next_) return {};
    const bool longer = now - from_ >= kLong;
    const Millis every = longer && kind_ == Kind::degrees ? 83 : 125;
    next_ = std::max(next_ + every, now + every / 2);  // on the beat, without catching up after a delay
    repeated_ = true;
    return {true, longer && kind_ == Kind::timer};
}

bool Hold::release() {
    const bool tap = down_ && !repeated_;
    down_ = false;
    return tap;
}

}  // namespace hub
