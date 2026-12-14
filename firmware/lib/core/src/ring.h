#pragma once
#include <cstddef>

namespace hub {

/// Fixed-size ring buffer over storage allocated once by the caller (PSRAM on the hub).
/// Pushing past capacity overwrites the oldest entry, so it can never grow.
template <typename T>
class Ring {
public:
    void attach(T* storage, size_t capacity) {
        buf_ = storage;
        cap_ = capacity;
        head_ = filled_ = 0;
    }
    bool ready() const { return buf_ && cap_; }

    void push(const T& v) {
        if (!ready()) return;
        buf_[head_] = v;
        head_ = (head_ + 1) % cap_;
        if (filled_ < cap_) filled_++;
    }

    void clear() { head_ = filled_ = 0; }
    size_t count() const { return filled_; }
    size_t capacity() const { return cap_; }

    /// `back` 0 is the newest.
    bool at(size_t back, T& out) const {
        if (back >= filled_) return false;
        out = buf_[(head_ + cap_ - 1 - back) % cap_];
        return true;
    }

private:
    T* buf_ = nullptr;
    size_t cap_ = 0, head_ = 0, filled_ = 0;
};

}  // namespace hub
