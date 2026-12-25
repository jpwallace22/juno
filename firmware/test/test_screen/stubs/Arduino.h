#pragma once
#include <cstddef>
#include <cstdint>
/// Only what src/console.h names.
struct Print {
    virtual ~Print() = default;
    virtual size_t write(uint8_t) = 0;
    virtual size_t write(const uint8_t*, size_t) = 0;
};
