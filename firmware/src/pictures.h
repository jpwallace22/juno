#pragma once
// Generated from design/pictures by `task pictures`. Edit the SVGs, not this file.
#include <cstddef>
#include <cstdint>

/// The Level page's drawings, packed as runs: how many pixels, their RGB565 colour, their alpha (0-255).
/// level_page.cpp makes an image of one.
namespace hub::pictures {
struct Packed {
    uint16_t w, h;
    const uint16_t* runs;
    size_t count;  // of runs, three numbers each
};
extern const Packed fire;
extern const Packed lampFront;
extern const Packed lampSide;
extern const Packed lampTop;
extern const Packed sceneryEnds;
extern const Packed sceneryHead;
extern const Packed vanFront;
extern const Packed vanSide;
extern const Packed vanTop;
}  // namespace hub::pictures
