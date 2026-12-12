// DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
// C wrapper around the full world generator for the Python comparison harness.
#include <cstring>
#include "../src/worldfill.h"
using namespace da;
static GameData g;
extern "C" int wf_load(const char* path) { std::string e; return g.load(path, e) ? 1 : 0; }
// cells: 100 x 6 shorts (zone, type, step, needs, gives, npc); returns 1 on success, 0 on failure
extern "C" int wf_generate(uint32_t seed, int size, int16_t* cells, uint32_t* rs, int* goal, int* flagC40) {
    GenSession s; s.flagC40 = *flagC40;
    World w; MsRand r;
    int ok = generateWorldOnce(g, seed, WorldSize(size), s, w, r) ? 1 : 0;
    for (int i = 0; i < 100; ++i) {
        auto& c = w.cells[i];
        int16_t v[6] = {c.zone, c.type, c.step, c.needsItem, c.givesItem, c.npc};
        std::memcpy(cells + i * 6, v, sizeof v);
    }
    *rs = r.state(); *goal = w.goal; *flagC40 = s.flagC40;
    return ok;
}
// hotspot args after generating (flattened over zones in order); returns count
extern "C" int wf_hotspots(uint32_t seed, int size, int16_t* out, int cap) {
    GenSession s; World w; MsRand r;
    generateWorldOnce(g, seed, WorldSize(size), s, w, r);
    int n = 0;
    for (auto& z : w.hotspots) for (auto& h : z) { if (n < cap) out[n] = h.arg; ++n; }
    return n;
}
// all world zones' tiles after generation: for each cell with a zone, w*h*3 words (x-major rows)
static World lastWorld;
extern "C" int wf_gen_keep(uint32_t seed, int size) { GenSession s; MsRand r; return generateWorldOnce(g, seed, WorldSize(size), s, lastWorld, r); }
extern "C" int wf_tile(int zone, int x, int y, int layer) { return lastWorld.tileAt(g, zone, x, y, layer); }
// puzzle chain of the last kept world (wf_gen_keep): puzzle id per step; returns length
extern "C" int wf_chain(int16_t* out, int cap) {
    int n = int(lastWorld.chain.size());
    for (int i = 0; i < n && i < cap; ++i) out[i] = int16_t(lastWorld.chain[i]);
    return n;
}
