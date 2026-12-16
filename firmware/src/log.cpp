#include "log.h"

#include <Arduino.h>

#include <cstdarg>
#include <cstdio>
#include <mutex>

#include "console.h"
#include "ring.h"
#include "uptime.h"

namespace hub::log {

namespace {
constexpr size_t kCapacity = 2000;  // ~1.5 days of a busy hub; the server keeps 14 days
Ring<Line> queue;
std::mutex mu;
uint32_t nextId = 1;

void add(Level level, const char* fmt, va_list args) {
    Line l{};
    vsnprintf(l.text, sizeof l.text, fmt, args);
    console.printf("%s%s\n", level == Level::error ? "ERROR " : level == Level::warn ? "warning: " : "", l.text);
    std::lock_guard<std::mutex> lock(mu);
    if (!queue.ready()) return;
    l.id = nextId++;
    l.upS = uint32_t(nowMs() / kSecond);
    l.level = level;
    queue.push(l);
}
}  // namespace

bool begin() {
    auto* storage = static_cast<Line*>(ps_malloc(kCapacity * sizeof(Line)));
    if (!storage) return false;
    std::lock_guard<std::mutex> lock(mu);
    queue.attach(storage, kCapacity);
    return true;
}

#define HUB_LOG(level)          \
    va_list args;               \
    va_start(args, fmt);        \
    add(level, fmt, args);      \
    va_end(args);

void info(const char* fmt, ...) { HUB_LOG(Level::info) }
void warn(const char* fmt, ...) { HUB_LOG(Level::warn) }
void error(const char* fmt, ...) { HUB_LOG(Level::error) }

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
