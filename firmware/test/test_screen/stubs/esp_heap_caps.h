#pragma once
#include <stdlib.h>
#define MALLOC_CAP_SPIRAM 0
/// LVGL's pool. The Mac's pointers are twice the hub's size, but the pages still fit in the hub's 256 KB.
static inline void* heap_caps_malloc(size_t n, int) { return malloc(n); }
