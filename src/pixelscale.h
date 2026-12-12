// DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
//
// Pixel-art scaling: Scale2x and Scale3x (Andrea Mazzoleni's AdvMAME2x/3x, from
// the EPX family). They round off diagonal steps between flat colours and keep
// every edge sharp; 4x is Scale2x twice. Pixels are 32-bit, compared exactly.
#pragma once
#include <cstdint>
#include <vector>

namespace da {

// Scales w x h pixels by 2, 3 or 4 into `out` (resized); any other factor copies.
void pixelScale(const std::vector<uint32_t>& in, int w, int h, int factor, std::vector<uint32_t>& out);

} // namespace da
