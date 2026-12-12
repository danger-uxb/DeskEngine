// DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
// Prints generated world layouts as text, for checking the generator without a window.
// Usage: layout_dump [seed] [size 1-3] [count]
#include <cstdio>
#include <cstdlib>
#include "../src/worldgen.h"

int main(int argc, char** argv) {
    uint32_t seed = argc > 1 ? uint32_t(std::strtoul(argv[1], nullptr, 10)) : 1;
    int size = argc > 2 ? std::atoi(argv[2]) : 2;
    int count = argc > 3 ? std::atoi(argv[3]) : 1;
    for (int k = 0; k < count; ++k, ++seed) {
        da::MsRand rng;
        auto w = da::generateLayout(seed, da::WorldSize(size), rng);
        std::printf("seed %u size %d: puzzles %d blockades %d (max %d) tunnels %d (max %d) start %d,%d\n",
                    seed, size, w.puzzleCount, w.blockades, w.maxBlockades, w.tunnels, w.maxTunnels, w.startX, w.startY);
        for (int y = 0; y < 10; ++y) {
            for (int x = 0; x < 10; ++x) {
                int16_t c = w.cell[y * 10 + x];
                int16_t o = w.order[y * 10 + x];
                char ch = '.';
                switch (c) {
                    case da::C_Road: ch = 'o'; break;
                    case da::C_Town: ch = 'T'; break;
                    case da::C_Behind: ch = 'b'; break;
                    case da::C_BlockLeft: ch = '<'; break;
                    case da::C_BlockRight: ch = '>'; break;
                    case da::C_BlockTop: ch = '^'; break;
                    case da::C_BlockBottom: ch = 'v'; break;
                    case da::C_TunnelStart: ch = 'S'; break;
                    case da::C_TunnelExit: ch = 'E'; break;
                    case da::C_Island: ch = 'i'; break;
                    case da::C_Reserved: ch = ' '; break;
                    case da::C_Puzzle: ch = 'P'; break;
                }
                if (o >= 0) std::printf("%2d ", o + 1); else std::printf(" %c ", ch);
            }
            std::printf("\n");
        }
        std::printf("\n");
    }
    return 0;
}
