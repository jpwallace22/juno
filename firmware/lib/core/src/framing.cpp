#include "framing.h"

#include <algorithm>

namespace hub::framing {

std::vector<std::vector<uint8_t>> split(uint8_t number, const std::string& message, size_t maxChunk) {
    std::vector<std::vector<uint8_t>> chunks;
    if (maxChunk <= kHeader || message.size() > kMaxMessage) return chunks;
    const size_t per = maxChunk - kHeader;
    const size_t count = message.empty() ? 1 : (message.size() + per - 1) / per;
    if (count > 255) return chunks;
    chunks.reserve(count);
    for (size_t i = 0; i < count; i++) {
        const size_t start = i * per, len = std::min(per, message.size() - std::min(start, message.size()));
        std::vector<uint8_t> c;
        c.reserve(kHeader + len);
        c.push_back(number);
        c.push_back(uint8_t(i));
        c.push_back(uint8_t(count));
        c.insert(c.end(), message.begin() + start, message.begin() + start + len);
        chunks.push_back(std::move(c));
    }
    return chunks;
}

Reassembler::Result Reassembler::add(const uint8_t* chunk, size_t n, std::string& out) {
    if (n < kHeader || chunk[2] == 0 || chunk[1] >= chunk[2]) {
        active_ = false;
        buf_.clear();
        return Result::dropped;
    }
    const uint8_t number = chunk[0], index = chunk[1], count = chunk[2];
    if (index == 0) {
        // A new message, which replaces any incomplete one.
        active_ = true;
        number_ = number;
        count_ = count;
        next_ = 0;
        buf_.clear();
    } else if (!active_ || number != number_ || index != next_ || count != count_) {
        active_ = false;
        buf_.clear();
        return Result::dropped;
    }
    if (buf_.size() + (n - kHeader) > kMaxMessage) {
        active_ = false;
        buf_.clear();
        return Result::dropped;
    }
    buf_.append(reinterpret_cast<const char*>(chunk + kHeader), n - kHeader);
    if (++next_ < count_) return Result::incomplete;
    active_ = false;
    out.swap(buf_);
    buf_.clear();
    return Result::done;
}

}  // namespace hub::framing
