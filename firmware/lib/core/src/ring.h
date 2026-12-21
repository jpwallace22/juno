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

    /// Takes over storage that already holds entries (kept through a restart): its position as it was.
    void adopt(T* storage, size_t capacity, size_t head, size_t filled) {
        buf_ = storage;
        cap_ = capacity;
        head_ = capacity ? head % capacity : 0;
        filled_ = filled <= capacity ? filled : capacity;
    }
    size_t head() const { return head_; }
    /// Changes every entry in place (oldest to newest order doesn't matter): shifting kept times.
    template <typename F>
    void forEach(F f) {
        for (size_t i = 0; i < filled_; i++) f(buf_[(head_ + cap_ - filled_ + i) % cap_]);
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
