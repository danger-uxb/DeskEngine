// DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
// Internal stages of the layout generator, exposed for testing against the original.
#pragma once
#include <array>
#include <cstdint>
#include "worldgen.h"

namespace da::detail {

// Grid with out-of-range reads returning 0, matching the original's tolerance of
// reading the words just outside the 10x10 array (they were zero-initialised locals).
struct Grid {
    std::array<int16_t, 100>& g;
    int16_t get(int i) const { return (i >= 0 && i < 100) ? g[i] : 0; }
    void set(int i, int16_t v) { if (i >= 0 && i < 100) g[i] = v; }
};

void growRing(Grid g, MsRand& rng, int ring, int count, int maxBlockades, int maxTunnels,
              int& placed, int& blockades, int& tunnels);
void growEdge(Grid g, MsRand& rng, int count, int& placed);
void cutIslands(Grid g, MsRand& rng, int tunnels);
int islandDirection(Grid g, int y, int x);
int placePuzzles(Grid g, std::array<int16_t, 100>& order, MsRand& rng);

} // namespace da::detail
