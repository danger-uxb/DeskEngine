// DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
//
// World layout generator: a faithful port of the original engine's map
// layout and puzzle-site placement (parts 1 and 2 of generation).
// Part 3, filling the cells with real zones, is in worldfill.h.
#pragma once
#include <array>
#include <cstdint>
#include <string>

namespace da {

// Microsoft C runtime rand(): seed * 214013 + 2531011, returns 15 bits.
class MsRand {
public:
    void seed(uint32_t s) { state_ = s & 0xFFFF; }   // original srand() takes a 16-bit value
    void setState(uint32_t s) { state_ = s; }
    int next() { state_ = state_ * 0x343FD + 0x269EC3; return int((state_ >> 16) & 0x7FFF); }
    uint32_t state() const { return state_; }
private:
    uint32_t state_ = 1;
};

// Cell roles used while laying out the map (values as in the original).
enum Cell : int16_t {
    C_None        = 0,
    C_Road        = 1,
    C_TunnelStart = 0x65,   // 101
    C_TunnelExit  = 0x66,   // 102
    C_Island      = 0x68,   // 104
    C_Town        = 0xC9,   // 201
    C_Behind      = 300,    // behind a blockade
    C_BlockLeft   = 301,    // blockade, the blocked area lies to the left
    C_BlockRight  = 302,
    C_BlockTop    = 303,
    C_BlockBottom = 304,
    C_Reserved    = 305,    // kept free so a blocked area has one way in
    C_Puzzle      = 306,
};

enum class WorldSize { Small = 1, Medium = 2, Large = 3 };

struct WorldLayout {
    std::array<int16_t, 100> cell{};       // row-major, index = y*10 + x
    std::array<int16_t, 100> order{};      // puzzle number per cell, -1 = none
    int puzzleCount = 0;
    int startX = 0, startY = 0;
    int blockades = 0, tunnels = 0, placed = 0;
    int maxBlockades = 0, maxTunnels = 0;
    uint32_t seed = 0;
};

// The fixed distance-ring table from the original executable (1 = centre, 5 = edge).
int ringAt(int y, int x);

WorldLayout generateLayout(uint32_t seed, WorldSize size, MsRand& rng);

std::string describeCell(int16_t c);

} // namespace da
