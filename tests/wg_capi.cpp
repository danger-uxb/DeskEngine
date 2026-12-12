// DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
// C wrapper around the generator stages so a Python harness can compare them
// with the original routines running in a CPU emulator.
#include <cstring>
#include "../src/worldgen_detail.h"

using namespace da;
using namespace da::detail;

static void load(std::array<int16_t, 100>& a, const int16_t* p) { std::memcpy(a.data(), p, 200); }
static void save(const std::array<int16_t, 100>& a, int16_t* p) { std::memcpy(p, a.data(), 200); }

extern "C" {
void wg_grow_ring(int16_t* grid, uint32_t* rs, int ring, int count, int maxB, int maxT, int* placed, int* blockades, int* tunnels) {
    std::array<int16_t, 100> a; load(a, grid); MsRand r; r.setState(*rs);
    growRing(Grid{a}, r, ring, count, maxB, maxT, *placed, *blockades, *tunnels);
    save(a, grid); *rs = r.state();
}
void wg_grow_edge(int16_t* grid, uint32_t* rs, int count, int* placed) {
    std::array<int16_t, 100> a; load(a, grid); MsRand r; r.setState(*rs);
    growEdge(Grid{a}, r, count, *placed);
    save(a, grid); *rs = r.state();
}
void wg_cut_islands(int16_t* grid, uint32_t* rs, int tunnels) {
    std::array<int16_t, 100> a; load(a, grid); MsRand r; r.setState(*rs);
    cutIslands(Grid{a}, r, tunnels);
    save(a, grid); *rs = r.state();
}
int wg_place_puzzles(int16_t* grid, int16_t* order, uint32_t* rs) {
    std::array<int16_t, 100> a, o; load(a, grid); load(o, order); MsRand r; r.setState(*rs);
    int n = placePuzzles(Grid{a}, o, r);
    save(a, grid); save(o, order); *rs = r.state();
    return n;
}
}
extern "C" int wg_generate(uint32_t seed, int size, int16_t* cells, uint32_t* rs) {
    MsRand r; WorldLayout w = generateLayout(seed, WorldSize(size), r);
    for (int i = 0; i < 100; ++i) cells[i] = int16_t(w.cell[i]);
    *rs = r.state(); return w.puzzleCount;
}
