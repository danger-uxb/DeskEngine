// DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
// Plays a generated world's puzzle chain through the real game code: for each
// step the hero is put next to the screen's character or lock, talks or bumps,
// uses the item the step needs, and takes what he is given. Prints what was said
// and what changed, and checks each step ends with the reward in the inventory.
//
// usage: scenario <DESKTOP.DAW> <seed> [size 1-3]
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <vector>
#include "../src/play.h"
#include "../src/savegame.h"
#include <ctime>
using namespace da;

static GameData g;

static std::string name(int t) { return t >= 0 && t < int(g.tiles.size()) ? g.tiles[t].name : "-"; }

// Plays back whatever is queued: speech is printed and closed, waits pass, items are taken.
// The solver plays the puzzles, not for survival: Indy's health is topped up as it goes.
static void settle(Play& p) {
    p.setHealth(1, 1);
    for (int i = 0; i < 2000; ++i) {
        if (p.speech()) {
            std::string t = p.speech()->text;
            for (auto& c : t) if (c == '\r' || c == '\n') c = ' ';
            std::printf("      says: \"%.150s%s\"\n", t.c_str(), t.size() > 150 ? "..." : "");
            p.confirm();
            continue;
        }
        if (p.showing()) { p.update(100000, false); continue; }
        if (p.state() == GameState::ItemShown) {
            std::printf("      shown: %s\n", name(p.shownItem()).c_str());
            p.confirm();
            continue;
        }
        break;
    }
}

// Finds a tile on the object layer of a zone.
static bool find(const Play& p, int z, int tile, int& x, int& y) {
    const Zone& zn = g.zones[z];
    for (y = 0; y < zn.height; ++y)
        for (x = 0; x < zn.width; ++x)
            if (p.tileAt(z, x, y, 1) == tile) return true;
    return false;
}

static bool isEnemy(const Play& p, int x, int y) {
    const uint16_t t = p.tileAt(p.zone(), x, y, 1);
    return t != kNoTile && t < g.tiles.size() && (g.tiles[t].flags & 0x20000);
}

// A monster stands in the way at (x, y): take a weapon in hand (the machete, if the
// hero has none) and strike at it from a free cell beside it until it is dead or
// has moved off. Health is topped up; the solver doesn't play for survival.
static int kills = 0;
static bool clearCell(Play& p, int x, int y) {
    if (!isEnemy(p, x, y)) return p.tileAt(p.zone(), x, y, 1) == kNoTile;
    if (p.weapon() < 0) {
        p.inventoryRef().push_back(438);                                         // MacheteWeapon's item
        p.useItem(int(p.inventory().size()) - 1, p.heroX(), p.heroY());
        p.inventoryRef().pop_back();
        std::printf("   takes up a machete\n");
    }
    const int d[4][2] = {{0, 1}, {0, -1}, {1, 0}, {-1, 0}};
    for (int round = 0; round < 60 && isEnemy(p, x, y); ++round) {
        const auto& mons = p.zoneState(p.zone()).mon;
        int alive = 0;
        for (auto& m : mons) if (m.character >= 0) ++alive;
        bool placed = false;
        for (auto& v : d) {
            const int hx = x + v[0], hy = y + v[1];
            if (hx < 0 || hy < 0 || hx >= g.zones[p.zone()].width || hy >= g.zones[p.zone()].height) continue;
            if (p.tileAt(p.zone(), hx, hy, 1) != kNoTile) continue;
            p.setHero(hx, hy); p.setFacing(-v[0], -v[1]); placed = true; break;
        }
        if (!placed) return false;
        p.setHealth(1, 1);
        p.confirm();                                                            // Space: strike
        for (int k = 0; k < 5; ++k) { p.tick(0, 0, false); settle(p); }
        int after = 0;
        for (auto& m : p.zoneState(p.zone()).mon) if (m.character >= 0) ++after;
        kills += alive - after;
    }
    p.setHealth(1, 1);
    const bool clear = p.tileAt(p.zone(), x, y, 1) == kNoTile;
    std::printf("   fought at %d,%d: %s\n", x, y, clear ? "clear" : "still blocked");
    return clear;
}

// Puts the hero on a free cell next to (x, y) and returns the direction towards it.
static bool standBy(Play& p, int z, int x, int y, int& dx, int& dy) {
    const int d[8][2] = {{0, 1}, {0, -1}, {1, 0}, {-1, 0}, {1, 1}, {-1, 1}, {1, -1}, {-1, -1}};
    for (auto& v : d) {
        int hx = x + v[0], hy = y + v[1];
        if (hx < 0 || hy < 0 || hx >= g.zones[z].width || hy >= g.zones[z].height) continue;
        if (p.tileAt(z, hx, hy, 1) != kNoTile) { if (std::getenv("SCEN_DEBUG")) std::printf("      %d,%d holds %d\n", hx, hy, p.tileAt(z, hx, hy, 1)); continue; }
        p.setHero(hx, hy); dx = -v[0]; dy = -v[1];
        return true;
    }
    return false;
}


// Walks the hero through doors from the current zone to zone z (shortest chain of doors).
static bool goTo(Play& p, int z) {
    std::vector<int> rooms{p.zone()}, from{-1};
    for (size_t k = 0; k < rooms.size(); ++k)
        for (auto& h : p.hotspots(rooms[k]))
            if (h.type == 9 && h.arg >= 0 && std::find(rooms.begin(), rooms.end(), h.arg) == rooms.end()) {
                rooms.push_back(h.arg); from.push_back(int(k));
            }
    auto it = std::find(rooms.begin(), rooms.end(), z);
    if (it == rooms.end()) return false;
    std::vector<int> path;
    for (int k = int(it - rooms.begin()); k > 0; k = from[k]) path.insert(path.begin(), rooms[k]);
    for (int next : path) {
        bool moved = false;
        for (int attempt = 0; attempt < 2 && !moved; ++attempt) {
        if (attempt == 1) {
            // Blocked: step on each walk-on trigger in this screen, as a player exploring would.
            for (auto& a : g.zones[p.zone()].actions)
                for (auto& op : a.conditions)
                    if (op.opcode == 1) {
                        p.setHero(op.args[0], op.args[1]);
                        for (int i = 0; i < 3; ++i) { p.tick(0, 0, false); settle(p); }
                    }
        }
        for (auto& h : p.hotspots(p.zone()))
            if (h.type == 9 && h.arg == next) {
                const int d[4][2] = {{0, 1}, {0, -1}, {1, 0}, {-1, 0}};
                for (auto& v : d) {
                    int hx = h.x + v[0], hy = h.y + v[1];
                    if (hx < 0 || hy < 0 || hx >= g.zones[p.zone()].width || hy >= g.zones[p.zone()].height) continue;
                    if (isEnemy(p, hx, hy)) clearCell(p, hx, hy);
                    if (p.tileAt(p.zone(), hx, hy, 1) != kNoTile) continue;
                    p.setHero(hx, hy);
                    p.tick(-v[0], -v[1], false); settle(p);
                    for (int i = 0; i < 40 && p.zone() != next; ++i) { p.update(1000, false); settle(p); }
                    if (p.zone() == next) { moved = true; break; }
                }
                if (moved) break;
            }
        }
        std::printf("   door to zone %d: %s\n", next, moved ? "through" : "BLOCKED");
        if (!moved) return false;
    }
    return true;
}

int main(int argc, char** argv) {
    if (argc < 3) { std::fprintf(stderr, "usage: scenario DESKTOP.DAW seed [size]\n"); return 2; }
    std::string err;
    if (!g.load(argv[1], err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
    GenSession s;
    World w = generateWorld(g, uint32_t(std::atoi(argv[2])), WorldSize(argc > 3 ? std::atoi(argv[3]) : 2), s);
    if (!w.ok) { std::printf("no world\n"); return 1; }
    Play p(g, w);
    p.start();
    int fails = 0;

    // Brody first.
    std::printf("town: Brody\n");
    {
        int bx, by;
        const int office = [&] { for (auto& h : p.hotspots(p.zone())) if (h.type == 9 && h.x == 11 && h.y == 4) return int(h.arg); return -1; }();
        p.tick(0, -1, false); settle(p);                                  // through the door
        if (p.zone() == office && find(p, office, 0x31A, bx, by)) {
            int dx, dy; standBy(p, office, bx, by, dx, dy);
            p.tick(dx, dy, false); settle(p);
        }
    }
    std::printf("   inventory:");
    for (int t : p.inventory()) std::printf(" [%s]", name(t).c_str());
    std::printf("\n");

    // Each puzzle step in order.
    for (int step = 0; step + 1 <= int(w.chain.size()); ++step) {
        int ci = -1;
        for (int i = 0; i < 100; ++i) if (w.cells[i].step == step) ci = i;
        if (ci < 0) continue;
        const WorldCell& c = w.cells[ci];
        const int mx = ci % 10, my = ci / 10;
        std::printf("step %d at %d,%d (zone %d, type %d): needs %s, gives %s\n", step, mx, my, c.zone, c.type,
                    name(c.needsItem).c_str(), name(c.givesItem).c_str());
        p.startAt(mx, my, 0, 0);
        settle(p);
        // Hand the hero the item, as if he had won it on the previous step.
        bool held = false;
        for (int t : p.inventory()) if (t == c.needsItem) held = true;
        if (!held) { std::printf("   (needed item not held; adding it)\n"); p.inventoryRef().push_back(c.needsItem); }
        int tx = -1, ty = -1;
        int npcZone = -1;
        if (c.npc >= 0) {
            std::vector<int> rooms{c.zone};
            for (size_t k = 0; k < rooms.size() && npcZone < 0; ++k) {
                int fx, fy;
                if (find(p, rooms[k], c.npc, fx, fy)) { npcZone = rooms[k]; tx = fx; ty = fy; break; }
                for (auto& h : p.hotspots(rooms[k]))
                    if (h.type == 9 && h.arg >= 0 && std::find(rooms.begin(), rooms.end(), h.arg) == rooms.end()) rooms.push_back(h.arg);
            }
            if (npcZone >= 0 && npcZone != p.zone() && !goTo(p, npcZone)) npcZone = -1;
            if (npcZone < 0) tx = ty = -1;
        }
        if (npcZone >= 0) {
            int dx, dy; standBy(p, npcZone, tx, ty, dx, dy);
            std::printf("   talking to %s (hero %d,%d, state %d, zone %d)\n", name(c.npc).c_str(), p.heroX(), p.heroY(), int(p.state()), p.zone());
            p.tick(dx, dy, false); settle(p);
        } else {
            // a lock, or wherever a use-item script waits; follows doors into rooms
            std::vector<int> todo{c.zone};
            for (size_t k = 0; k < todo.size() && tx < 0; ++k) {
                const int z = todo[k];
                for (auto& h : p.hotspots(z)) if (h.type == 12) { tx = h.x; ty = h.y; }
                for (int pass = 0; pass < 2 && tx < 0; ++pass)
                    for (auto& a : g.zones[z].actions)
                        for (auto& op : a.conditions)
                            if (op.opcode == 3 && tx < 0 && op.args[4] == (pass == 0 ? c.needsItem : -1)) { tx = op.args[0]; ty = op.args[1]; }
                if (tx >= 0) {
                    if (z != c.zone) goTo(p, z);
                    int dx, dy; standBy(p, z, tx, ty, dx, dy);
                    break;
                }
                for (auto& h : p.hotspots(z))
                    if (h.type == 9 && h.arg >= 0 && std::find(todo.begin(), todo.end(), h.arg) == todo.end()) todo.push_back(h.arg);
            }
        }
        if (tx < 0) { std::printf("   no character, lock or script target found\n"); ++fails; continue; }
        int slot = -1;
        for (size_t i = 0; i < p.inventory().size(); ++i) if (p.inventory()[i] == c.needsItem) slot = int(i);
        std::printf("   using %s on %d,%d\n", name(c.needsItem).c_str(), tx, ty);
        if (std::getenv("SCEN_DEBUG")) std::printf("      map %d,%d zone %d hero %d,%d obj %d slot %d state %d showing %d\n", p.mapX(), p.mapY(), p.zone(), p.heroX(), p.heroY(), p.tileAt(p.zone(), tx, ty, 1), slot, int(p.state()), p.showing());
        p.useItem(slot, tx, ty);
        std::printf("   -> %s\n", eventName(p.event()));
        settle(p);
        for (int i = 0; i < 6; ++i) { p.tick(0, 0, false); settle(p); }       // stand: walk-on scripts
        // If the reward was left lying about (a chest opened, say), walk over and pick it up.
        std::vector<int> rooms{p.zone()};
        bool picked = false;
        for (size_t k = 0; k < rooms.size() && !picked; ++k) {
          const int z = rooms[k];
          for (auto& h : p.hotspots(z))
            if (h.type == 9 && h.arg >= 0 && std::find(rooms.begin(), rooms.end(), h.arg) == rooms.end()) rooms.push_back(h.arg);
          for (auto& h : p.hotspots(z))
            if (h.type == 0 && h.arg == c.givesItem && (z != p.zone() || p.tileAt(z, h.x, h.y, 1) == c.givesItem)) {
                int dx, dy;
                if (z != p.zone() && !goTo(p, z)) continue;
                if (!standBy(p, z, h.x, h.y, dx, dy)) continue;
                picked = true;
                const int cover = p.tileAt(z, h.x, h.y, 1);
                if (cover != kNoTile && cover != c.givesItem && (g.tiles[cover].flags & 0x8)) {
                    // hidden under a block: push it off from each side in turn (Shift held)
                    const int d[4][2] = {{0, 1}, {0, -1}, {1, 0}, {-1, 0}};
                    for (auto& v : d) {
                        const int sx = h.x - v[0], sy = h.y - v[1];
                        if (sx < 0 || sy < 0 || sx >= g.zones[z].width || sy >= g.zones[z].height) continue;
                        if (p.tileAt(z, sx, sy, 1) != kNoTile) continue;
                        p.setHero(sx, sy);
                        p.tick(v[0], v[1], true); settle(p);
                        p.tick(0, 0, true); settle(p);
                        if (p.tileAt(z, h.x, h.y, 1) != cover) { std::printf("   pushed the %d block off it\n", cover); break; }
                        // can't push: face the block, then back away with Shift held to pull it
                        p.setHero(sx, sy);
                        p.tick(v[0], v[1], false); settle(p);
                        p.tick(-v[0], -v[1], true); settle(p);
                        p.tick(0, 0, true); settle(p);
                        if (p.tileAt(z, h.x, h.y, 1) != cover) { std::printf("   pulled the %d block off it\n", cover); break; }
                    }
                    if (p.state() == GameState::ItemShown || [&] { for (int t : p.inventory()) if (t == c.givesItem) return true; return false; }()) { settle(p); break; }
                    standBy(p, z, h.x, h.y, dx, dy);
                }
                std::printf("   picking up %s at %d,%d\n", name(c.givesItem).c_str(), h.x, h.y);
                if (const char* sp = std::getenv("SCEN_SAVE"))                  // a saved world one step from the end
                    if (c.type == 10) {                                       // the goal screen
                      if (!SaveGame::canSave(p)) std::printf("   can't save: state %d showing %d won %d\n", int(p.state()), p.showing(), p.won());
                      else {
                        p.startTime = int64_t(std::time(nullptr)) - 600;
                        const auto b = SaveGame::save(p, int64_t(std::time(nullptr)));
                        if (FILE* f = std::fopen(sp, "wb")) { std::fwrite(b.data(), 1, b.size(), f); std::fclose(f); }
                        std::printf("   saved to %s: zone %d, hero %d,%d, the pendant %d,%d away\n", sp, p.zone(), p.heroX(), p.heroY(), dx, dy);
                      }
                    }
                p.tick(dx, dy, false); settle(p);
                for (int i = 0; i < 6; ++i) { p.tick(0, 0, false); settle(p); }
                break;
            }
        }
        bool got = c.givesItem < 0;
        for (int t : p.inventory()) if (t == c.givesItem) got = true;
        const CellState& cs = p.cellState(mx, my);
        std::printf("   used %d solved %d, reward %s; inventory:", cs.used, cs.solved, got ? "taken" : "MISSING");
        for (int t : p.inventory()) std::printf(" [%s]", name(t).c_str());
        std::printf("%s\n", p.won() ? (p.won() > 0 ? "  GAME WON" : "  GAME LOST") : "");
        if (!got && step + 1 < int(w.chain.size())) ++fails;
    }
    if (kills) std::printf("monsters killed on the way: %d\n", kills);
    std::printf("%s\n", fails ? "SOME STEPS FAILED" : "all steps gave their rewards");
    return fails ? 1 : 0;
}
