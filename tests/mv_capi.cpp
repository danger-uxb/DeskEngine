// DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
// C wrapper around the movement helpers (src/play.*) for the Python comparison harness.
#include "../src/play.h"
using namespace da;
static GameData g;
extern "C" int mv_load(const char* path) { std::string e; return g.load(path, e) ? 1 : 0; }
extern "C" int mv_edge(int z, int x, int y) { return edgeCode(g.zones[z], x, y); }
extern "C" int mv_hotspot(int z, int x, int y) { return hotspotAt(g.zones[z].hotspots, x, y); }
extern "C" int mv_slide(int z, int x, int y, int dx, int dy, int flag, int odd) {
    const Zone& zn = g.zones[z];
    return slideDir(zn.width, zn.height, x, y, dx, dy, flag != 0, odd != 0, [&](int ax, int ay) {
        uint16_t t = zn.tileAt(ax, ay, 1); return t == kNoTile ? -1 : int(t); });
}
// hero frame tile for a step (frames[i], or frames[1] when that frame is missing)
extern "C" int mv_frame(int ch, int anim, int dx, int dy) {
    const auto& c = g.characters[ch];
    int i = walkFrameIndex(anim, dx, dy);
    return (i >= 0 && i < 24 && c.frames[i] >= 0) ? c.frames[i] : c.frames[1];
}
extern "C" void mv_camera(int w, int hx, int hy, int* cx, int* cy) { cameraFor(w, hx, hy, *cx, *cy); }
// Random walk through a generated world. Fills ev[0..12] with event counts and
// returns the number of ticks that broke an invariant (hero outside the zone,
// no zone, no frame). Prints the first few problems.
#include <cstdio>
#include <random>
extern "C" int mv_walk(uint32_t seed, int size, int ticks, uint32_t rs, int* ev, int* zonesSeen) {
    GenSession s; World w = generateWorld(g, seed, WorldSize(size), s);
    if (!w.ok) return -1;
    Play p(g, w); p.start();
    std::mt19937 r(rs);
    // Half the walks carry a weapon from the start (any of the game's weapons), so
    // there are fights; the hero strikes now and then while standing.
    if (seed & 1) {
        std::vector<int> wpn;
        for (auto& c : g.characters) if (c.kind == 4 && c.frames[7] >= 0) wpn.push_back(c.frames[7]);
        if (!wpn.empty()) {
            p.inventoryRef().push_back(wpn[r() % wpn.size()]);
            p.useItem(int(p.inventory().size()) - 1, p.heroX(), p.heroY());
        }
    }
    int bad = 0, dx = 0, dy = 0;
    std::vector<int> seen(g.zones.size(), 0);
    for (int i = 0; i < ticks; ++i) {
        if (r() % 6 == 0) { int d = int(r() % 9); dx = d % 3 - 1; dy = d / 3 - 1; }
        bool drag = r() % 10 == 0;
        // Answer whatever the game is waiting for, as a player would: close speech,
        // let waits pass, take shown items, pick a screen (or close) on the teleporter map.
        for (int k = 0; k < 200 && (p.showing() || p.state() == GameState::ItemShown || p.state() == GameState::Map); ++k) {
            if (p.speech() || p.state() == GameState::ItemShown) p.confirm();
            else if (p.showing()) p.update(100000, false);
            else if (!p.mapChoose(int(r() % 10), int(r() % 10))) p.mapCancel();
        }
        // Now and then try an inventory item on a cell next to the hero.
        if (!p.inventory().empty() && r() % 25 == 0)
            p.useItem(int(r() % p.inventory().size()), p.heroX() + int(r() % 3) - 1, p.heroY() + int(r() % 3) - 1);
        if (p.state() == GameState::Standing && r() % 15 == 0) p.confirm();   // Space: strike if armed
        p.tick(dx, dy, drag);
        ev[int(p.event())]++;
        int z = p.zone();
        bool ok = z >= 0 && z < int(g.zones.size()) && p.heroX() >= 0 && p.heroY() >= 0 &&
                  p.heroX() < g.zones[z].width && p.heroY() < g.zones[z].height && p.heroTile() >= 0;
        // Health stays in the original's range; every monster in play stands inside its zone.
        ok = ok && p.healthLevel() >= 1 && p.healthLevel() <= 3 && p.healthDamage() >= -100 && p.healthDamage() <= 100;
        if (ok)
            for (const MonsterState& m : p.zoneState(z).mon)
                if (m.character >= 0 && m.on && (m.x < 0 || m.y < 0 || m.x >= g.zones[z].width || m.y >= g.zones[z].height)) ok = false;
        if (p.winScreen() || p.loseScreen()) p.testResume();                   // back from the end screens
        if (p.won() < 0) { p.setHealth(1, 1); p.setWon(0); }                   // lost: carry on healthy
        if (ok) seen[z] = 1;
        if (!ok && ++bad <= 3)
            std::printf("seed %u tick %d: zone %d hero %d,%d tile %d event %s health %d/%d\n", seed, i, z, p.heroX(), p.heroY(),
                        p.heroTile(), eventName(p.event()), p.healthLevel(), p.healthDamage());
    }
    int n = 0; for (int v : seen) n += v;
    *zonesSeen = n;
    return bad;
}
