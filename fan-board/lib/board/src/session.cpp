#include "session.h"

namespace board {

using fanlink::Ask;
using fanlink::Result;

namespace {
/// Takes as long whether the first byte is wrong or the last.
bool same(const std::array<uint8_t, 16>& a, const std::array<uint8_t, 16>& b) {
    uint8_t differs = 0;
    for (size_t i = 0; i < a.size(); i++) differs |= a[i] ^ b[i];
    return !differs;
}

Result toResult(Answer a) {
    switch (a) {
        case Answer::pressing: return Result::ok;
        case Answer::already: return Result::already;
        case Answer::busy: return Result::busy;
        default: return Result::refused;
    }
}
}  // namespace

fanlink::Tell Session::received(const uint8_t* d, size_t n) {
    fanlink::Tell t;
    const auto ask = fanlink::readAsk(d, n);
    if (!ask) return t.result = Result::unreadable, t;
    t.number = ask->number;
    if (ask->kind == Ask::Kind::hello) {
        in_ = here_ && !wrong_ && secret_ && same(*secret_, ask->secret);
        wrong_ = !in_;
        t.result = in_ ? Result::ok : Result::wrongSecret;
    } else if (!in_) {
        t.result = Result::signInFirst;
    } else if (ask->kind == Ask::Kind::timing) {
        const bool own = ask->step || ask->stepGap;
        set_({ask->tap, ask->power, ask->hold, ask->gap, own ? ask->step : ask->tap, own ? ask->stepGap : ask->gap});
    } else if (ask->kind == Ask::Kind::update) {
        update_();
    } else if (!ask->button || ask->button > fanlink::kButtons) {
        t.result = Result::refused;
    } else {
        t.result = toResult(press_(ask->number, Button(ask->button)));
    }
    return t;
}

}  // namespace board
