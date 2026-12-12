// DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
// C wrapper around the script interpreter (src/play*.cpp) for tests/compare_script.py.
// Every case starts from a fresh Play built on the same generated world.
#include <memory>
#include "../src/play.h"
using namespace da;

static GameData g;
static World w;
static std::unique_ptr<Play> p;

extern "C" int sc_load(const char* path) { std::string e; return g.load(path, e) ? 1 : 0; }

extern "C" int sc_world(uint32_t seed, int size) {
    GenSession s;
    w = generateWorld(g, seed, WorldSize(size), s);
    return w.ok ? 1 : 0;
}

// Fresh play state for one case.
extern "C" void sc_reset() { p = std::make_unique<Play>(g, w); p->headless = true; }

// Put the hero in a zone. cellFlags: bit0 visited, bit1 used, bit2 solved (of map cell mx, my).
extern "C" void sc_setup(int zone, int mx, int my, int hx, int hy, int counter, int dice, int cellFlags,
                         int zoneVisited, int usedItem, uint32_t randState) {
    p->setZone(zone, mx, my);
    p->setHero(hx, hy);
    ZoneState& z = p->zoneStateRef(zone);
    z.counter = int16_t(counter); z.dice = int16_t(dice); z.visited = zoneVisited != 0;
    CellState& c = p->cellStateRef(mx, my);
    c.visited = cellFlags & 1; c.used = (cellFlags >> 1) & 1; c.solved = (cellFlags >> 2) & 1;
    p->setUsedItem(usedItem);
    p->rng().setState(randState);
}

extern "C" void sc_inventory(const int* items, int n) {
    auto& inv = p->inventoryRef(); inv.clear();
    for (int i = 0; i < n; ++i) inv.push_back(items[i]);
}

extern "C" void sc_arrival(int on) { p->setArrivalPass(on != 0); }
extern "C" uint32_t sc_run(int event, int x, int y, int dx, int dy) { return p->runEvent(event, x, y, dx, dy); }

extern "C" void sc_grid(int zone, uint16_t* out) {
    const auto& gr = p->zoneState(zone).grid;
    for (size_t i = 0; i < gr.size(); ++i) out[i] = gr[i];
}

extern "C" int sc_hotspots(int zone, int16_t* out) {      // enabled, arg pairs
    const auto& hs = p->hotspots(zone);
    for (size_t i = 0; i < hs.size(); ++i) { out[2 * i] = int16_t(hs[i].enabled); out[2 * i + 1] = hs[i].arg; }
    return int(hs.size());
}

extern "C" int sc_actions(int zone, uint8_t* out) {
    const auto& a = p->zoneState(zone).actionOff;
    for (size_t i = 0; i < a.size(); ++i) out[i] = a[i];
    return int(a.size());
}

extern "C" int sc_monsters(int zone, int16_t* out) {      // enabled flags
    const auto& m = p->zoneState(zone).mon;
    for (size_t i = 0; i < m.size(); ++i) out[i] = m[i].on;
    return int(m.size());
}

// counter, dice, hero x, y, hidden, won/lost, cell used, cell solved, rand lo, rand hi,
// pending zone, shown item, shown x, shown y, inventory size
extern "C" void sc_state(int mx, int my, int32_t* out) {
    const ZoneState& z = p->zoneState(p->zone());
    const CellState& c = p->cellState(mx, my);
    const uint32_t r = p->rng().state();
    out[0] = z.counter; out[1] = z.dice; out[2] = p->heroX(); out[3] = p->heroY();
    out[4] = p->heroHidden(); out[5] = p->over(); out[6] = c.used; out[7] = c.solved;
    out[8] = int32_t(r & 0xFFFF); out[9] = int32_t(r >> 16); out[10] = p->pendingZone();
    out[11] = p->state() == GameState::ItemShown ? p->shownItem() : -1;
    out[12] = p->shownX(); out[13] = p->shownY(); out[14] = int32_t(p->inventory().size());
}

extern "C" int sc_inv_get(int* out) {
    const auto& inv = p->inventory();
    for (size_t i = 0; i < inv.size(); ++i) out[i] = inv[i];
    return int(inv.size());
}

extern "C" int sc_calls(int* out) {      // op, tile pairs
    const auto& c = p->invCalls;
    for (size_t i = 0; i < c.size(); ++i) { out[2 * i] = c[i].first; out[2 * i + 1] = c[i].second; }
    return int(c.size());
}
