#include "log.h"

#include <Arduino.h>
#include <esp_attr.h>

#include <cstdarg>
#include <cstdio>
#include <mutex>

#include "console.h"
#include "kept.h"
#include "ring.h"
#include "uptime.h"

namespace hub::log {

namespace {
constexpr size_t kCapacity = 2000;  // ~1.5 days of a busy hub; the server keeps them far longer
Ring<Line> queue;
std::mutex mu;
uint32_t nextId = 1;
uint32_t lostBefore = 0;  // pushed out before this boot, not told yet

// Kept through a restart (kept.h): the lines, where the ring stands, and what the server already has.
constexpr uint32_t kLogMagic = 0x4C4F4731;  // "LOG1"
EXT_RAM_NOINIT_ATTR Line keptLines[kCapacity];
EXT_RAM_NOINIT_ATTR KeptRing keptRing;

void keepPosition() {  // after every change (under mu)
    keptRing.capacity = uint32_t(queue.capacity());
    keptRing.head = uint32_t(queue.head());
    keptRing.filled = uint32_t(queue.count());
    seal(keptRing, kLogMagic);
}

void add(Level level, const char* fmt, va_list args) {
    Line l{};
    vsnprintf(l.text, sizeof l.text, fmt, args);
    console.printf("%s%s\n", level == Level::error ? "ERROR " : level == Level::warn ? "warning: " : "", l.text);
    std::lock_guard<std::mutex> lock(mu);
    if (!queue.ready()) return;
    l.id = nextId++;
    l.upS = int32_t(nowMs() / kSecond);
    l.level = level;
    queue.push(l);
    keepPosition();
}
}  // namespace

bool begin(int64_t lastBootS) {
    std::lock_guard<std::mutex> lock(mu);
    size_t carried = 0;
    if (lastBootS >= 0 && valid(keptRing, kLogMagic, kCapacity) &&
        adoptKept(queue, keptLines, keptRing, [](const Line& l) { return l.id; })) {
        // Keep what the server never got, oldest first, renumbered from 1 and shifted to before this boot.
        const uint32_t sentUpTo = keptRing.sentUpTo;
        const int32_t shift = int32_t(lastBootS + 1);
        const size_t have = queue.count();
        auto* unsent = static_cast<Line*>(ps_malloc(have * sizeof(Line)));
        if (unsent) {
            for (size_t back = have; back-- > 0;) {
                Line l;
                if (!queue.at(back, l) || l.id <= sentUpTo) continue;
                if (!carried) lostBefore = l.id - sentUpTo - 1;
                unsent[carried++] = l;
            }
            queue.clear();
            for (size_t i = 0; i < carried; i++) {
                unsent[i].id = nextId++;
                unsent[i].upS -= shift;
                queue.push(unsent[i]);
            }
            free(unsent);
        } else {
            queue.clear();
        }
    } else {
        queue.attach(keptLines, kCapacity);
    }
    keptRing.sentUpTo = 0;
    keepPosition();
    if (carried) console.printf("log: %u line(s) from before the restart, not yet on the server\n", unsigned(carried));
    return true;
}

uint32_t lost(uint32_t upTo) {
    std::lock_guard<std::mutex> lock(mu);
    uint32_t n = lostBefore;
    lostBefore = 0;
    if (Line oldest; queue.count() && queue.at(queue.count() - 1, oldest) && oldest.id > upTo + 1)
        n += oldest.id - upTo - 1;
    return n;
}

void sent(uint32_t id) {
    std::lock_guard<std::mutex> lock(mu);
    if (id <= keptRing.sentUpTo) return;
    keptRing.sentUpTo = id;
    keepPosition();
}

#define HUB_LOG(level)     \
    va_list args;          \
    va_start(args, fmt);   \
    add(level, fmt, args); \
    va_end(args);

void info(const char* fmt, ...) { HUB_LOG(Level::info) }
void warn(const char* fmt, ...) { HUB_LOG(Level::warn) }
void error(const char* fmt, ...){HUB_LOG(Level::error)}

size_t count() {
    std::lock_guard<std::mutex> lock(mu);
    return queue.count();
}

bool at(size_t back, Line& out) {
    std::lock_guard<std::mutex> lock(mu);
    return queue.at(back, out);
}

const char* levelName(Level l) { return l == Level::error ? "error" : l == Level::warn ? "warn" : "info"; }

}  // namespace hub::log
