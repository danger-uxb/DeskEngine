// DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
//
// Port of part 3 of the original world generator. Each method is named after
// the routine it ports (segment:offset in DESKADV.EXE) so it can be checked
// against the original line by line. Quirks of the original are kept on
// purpose, because changing any of them changes which world a seed makes.
#include "worldfill.h"
#include <algorithm>

namespace da {
namespace {

constexpr int kGoalPick = 9999;
constexpr uint32_t kHsDoor = 9, kHsLock = 12, kHsTeleporter = 13, kHsTravelTo = 3;

struct ItemEntry { int item; int ring; };

class Filler {
public:
    Filler(const GameData& d, GenSession& s, MsRand& r, World& w)
        : data(d), session(s), rng(r), world(w) {}

    bool run();

private:
    const GameData& data;
    GenSession& session;
    MsRand& rng;
    World& world;

    std::array<int16_t, 100> grid{};
    std::array<bool, 100> slot{};              // the original's per-cell zone pointer, set or not
    std::vector<int> chain;                    // 0x132
    std::vector<int> usedPuzzles;              // 0x140
    std::vector<int> usedZones;                // 0x14e
    std::vector<int> singleProviders;          // 0x15c
    std::vector<ItemEntry> pending;            // 0x178, items still to be found
    std::vector<ItemEntry> usedItems;          // 0x186, items and characters in use
    int fGives = -1, fNeeds = -1, fNpc = -1, fStep = -1, fType = -1;   // 0x10c8..0x10d0

    int nz() const { return int(data.zones.size()); }
    bool validZone(int z) const { return z >= 0 && z < nz(); }
    std::vector<Hotspot>& hs(int z) { return world.hotspots[z]; }
    int zoneType(int z) const { return int(data.zones[z].type); }
    int puzzleItem(int p) const { return data.puzzles[p].item; }
    int puzzleType(int p) const { return int(data.puzzles[p].type); }
    WorldCell& cellAt(int i) { return world.cells[i]; }

    static bool contains(const std::vector<int>& v, int x) { return std::find(v.begin(), v.end(), x) != v.end(); }

    // ---- bookkeeping lists ----------------------------------------------
    bool zoneUsed(int z) const { return contains(usedZones, z); }                   // 6bc0
    void markZone(int z) { usedZones.push_back(z); }                                 // 6c3a
    bool puzzleUsed(int p) const { return contains(usedPuzzles, p); }               // 9b4e
    bool itemUsed(int id) const {                                                     // 6998
        for (auto& e : usedItems) if (e.item == id) return true;
        return false;
    }
    void markItem(int ring, int id) {                                                 // 6b28
        if (!itemUsed(id)) usedItems.push_back({id, ring});
    }
    void unmarkItem(int id) {                                                         // 6aae
        for (size_t i = 0; i < usedItems.size(); ++i)
            if (usedItems[i].item == id) { usedItems.erase(usedItems.begin() + i); return; }
    }
    void addPending(int ring, int id) { pending.insert(pending.begin(), {id, ring}); }   // 69ea
    void removePending(int id) {                                                      // 6a34
        for (size_t i = 0; i < pending.size(); ++i)
            if (pending[i].item == id) { pending.erase(pending.begin() + i); return; }
    }

    void shuffle(std::vector<int>& v);                                               // 7daa

    // ---- zone queries, following doors into sub-rooms --------------------
    bool providesItem(int item, int z);         // 5642
    bool acceptsItem(int item, int z);          // 5566
    int pickNpc(int z);                         // 571e
    bool hasNpc(int npc, int z);                // 5842
    int acceptedItem(int item, int z);          // 593e
    int placeProvided(int item, int z);         // 5a14
    int placeNpc(int npc, int z);               // 5bdc
    bool zoneFree(int z);                       // 83bc
    void markZoneItems(int z);                  // 8482
    bool placeLock(int item, int ring, int z);  // 610a
    bool placeReward(int item, int ring, int z);// 6260

    // ---- zone roles -------------------------------------------------------
    int pickAcceptItem(int step, int z);                    // 7a28
    int pickPuzzle(int kind, int item);                     // 7b58
    int pickZone(int ring, int item, int step, int type);   // 7f0c
    bool fitGoal(int ring, int step, int z);                // 5dac
    bool fitTrade(int ring, int step, int z);               // 5f66
    bool fitObstacle(int ring, int step, int z);            // 6422
    bool fitFind(int ring, int item, int z);                // 6580
    bool fitTravelOrBlock(int ring, int z);                 // 67ec

    bool pickFindCell(int maxRing, int& y, int& x);         // 9b98
    bool placeFindsAndFill();                               // 9ebc

    void placeHotspotTiles(int z);                          // 1020:07ae

    void resetFields() { fStep = -1; fNpc = -1; fNeeds = -1; fGives = -1; }
};

void Filler::shuffle(std::vector<int>& v) {
    int n = int(v.size());
    if (n <= 0) return;
    std::vector<int> tmp(n, -1);
    for (int i = 0; i < n; ++i) {
        int r = rng.next() % n;
        if (tmp[r] == -1) { tmp[r] = v[i]; v[i] = -1; }
    }
    for (int i = n - 1; i >= 0; --i) {
        if (v[i] == -1) continue;
        for (;;) {
            int r = rng.next() % n;
            if (tmp[r] == -1) { tmp[r] = v[i]; v[i] = -1; break; }
        }
    }
    v = tmp;
}

bool Filler::providesItem(int item, int z) {
    if (!validZone(z)) return false;
    if (contains(std::vector<int>(data.zones[z].provides.begin(), data.zones[z].provides.end()), item)) return true;
    for (auto& h : hs(z))
        if (h.type == kHsDoor && h.arg >= 0 && providesItem(item, h.arg)) return true;
    return false;
}

bool Filler::acceptsItem(int item, int z) {
    if (!validZone(z)) return false;
    for (auto a : data.zones[z].accepts) if (a == item) return true;
    for (auto& h : hs(z))
        if (h.type == kHsDoor && h.arg >= 0 && acceptsItem(item, h.arg)) return true;
    return false;
}

int Filler::pickNpc(int z) {
    if (!validZone(z)) return -1;
    int result = -1;
    const auto& npcs = data.zones[z].npcs;
    if (!npcs.empty()) {
        std::vector<int> c;
        for (auto n : npcs) if (!itemUsed(n)) c.push_back(n);
        if (!c.empty()) result = c[rng.next() % int(c.size())];
    }
    if (result < 0) {
        for (auto& h : hs(z)) {
            if (h.type != kHsDoor) continue;
            if (h.arg >= 0) result = pickNpc(h.arg);
            if (result >= 0) return result;
        }
    }
    return result;
}

bool Filler::hasNpc(int npc, int z) {
    if (!validZone(z)) return false;
    const auto& npcs = data.zones[z].npcs;
    if (npc == -1) return !npcs.empty();
    for (auto n : npcs) if (n == npc) return true;
    for (auto& h : hs(z))
        if (h.type == kHsDoor && h.arg >= 0 && hasNpc(npc, h.arg)) return true;
    return false;
}

int Filler::acceptedItem(int item, int z) {
    if (!validZone(z)) return -1;
    for (auto a : data.zones[z].accepts) if (a == item) return item;
    for (auto& h : hs(z)) {
        if (h.type != kHsDoor) continue;
        int r = -1;
        if (h.arg >= 0) r = acceptedItem(item, h.arg);
        if (r >= 0) return r;
    }
    return -1;
}

int Filler::placeProvided(int item, int z) {
    if (!validZone(z)) return -1;
    int result = -1;
    for (auto p : data.zones[z].provides) {
        if (p != item) continue;
        std::vector<int> c;
        for (int i = 0; i < int(hs(z).size()); ++i) if (hs(z)[i].type == 0) c.push_back(i);
        if (!c.empty()) {
            Hotspot& h = hs(z)[c[rng.next() % int(c.size())]];
            if (h.type == 0) { result = p; h.arg = int16_t(p); h.enabled = 1; }
        }
        if (result >= 0) break;
    }
    if (result == -1) {
        for (auto& h : hs(z)) {
            if (h.type != kHsDoor) continue;
            if (h.arg >= 0) result = placeProvided(item, h.arg);
            if (result >= 0) break;
        }
    }
    return result;
}

int Filler::placeNpc(int npc, int z) {
    if (!validZone(z)) return -1;
    int result = -1;
    for (auto p : data.zones[z].npcs) {
        if (p != npc) continue;
        std::vector<int> c;
        for (int i = 0; i < int(hs(z).size()); ++i) if (hs(z)[i].type == 1) c.push_back(i);
        if (!c.empty()) {
            Hotspot& h = hs(z)[c[rng.next() % int(c.size())]];
            if (h.type == 1) { result = p; h.arg = int16_t(p); h.enabled = 1; fNpc = p; }
        }
        if (result >= 0) break;
    }
    if (result == -1) {
        for (auto& h : hs(z)) {
            if (h.type != kHsDoor) continue;
            if (h.arg >= 0) result = placeNpc(npc, h.arg);
            if (result >= 0) break;
        }
    }
    return result;
}

bool Filler::zoneFree(int z) {
    if (!validZone(z)) return false;
    bool ok = true;
    for (auto& h : hs(z)) {
        uint32_t t = h.type;
        if (t == 6 || t == 7 || t == 8) {
            if (h.arg >= 0 && itemUsed(h.arg)) ok = false;
        } else if (t == kHsDoor && h.arg >= 0) {
            ok = zoneFree(h.arg);
        }
        if (!ok) return false;
    }
    return ok;
}

void Filler::markZoneItems(int z) {
    if (!validZone(z)) return;
    for (auto& h : hs(z)) {
        uint32_t t = h.type;
        if (t == 6 || t == 7 || t == 8) {
            if (h.arg >= 0) markItem(-1, h.arg);
        } else if (t == kHsDoor && h.arg >= 0) {
            markZoneItems(h.arg);
        }
    }
}

bool Filler::placeLock(int item, int ring, int z) {
    if (z < 0) return false;
    bool accepted = false;
    for (auto a : data.zones[z].accepts) if (a == item) { accepted = true; break; }
    if (accepted) {
        for (auto& h : hs(z)) {
            if (h.type == kHsLock) {
                markItem(ring, item);
                fNeeds = item;
                h.arg = int16_t(item); h.enabled = 1;
                return true;
            }
        }
    }
    for (auto& h : hs(z))
        if (h.type == kHsDoor && placeLock(item, ring, h.arg)) return true;
    return false;
}

bool Filler::placeReward(int item, int ring, int z) {
    if (z < 0) return false;
    bool provided = false;
    for (auto p : data.zones[z].provides) if (p == item) { provided = true; break; }
    if (provided) {
        std::vector<int> c;
        for (int i = 0; i < int(hs(z).size()); ++i) if (hs(z)[i].type == 0) c.push_back(i);
        if (!c.empty()) {
            Hotspot& h = hs(z)[c[rng.next() % int(c.size())]];
            markItem(ring, item);
            fGives = item;
            h.arg = int16_t(item); h.enabled = 1;
            return true;
        }
    }
    for (auto& h : hs(z))
        if (h.type == kHsDoor && placeReward(item, ring, h.arg)) return true;
    return false;
}

int Filler::pickAcceptItem(int step, int z) {
    int result = -1;
    bool first = (step == 0);
    std::vector<int> c;
    for (auto a : data.zones[z].accepts) {
        if (itemUsed(a)) continue;
        if (first && (a == 0x21C || a == 0x21E || a == 0x21F)) continue;
        c.push_back(a);
    }
    if (!c.empty()) result = c[rng.next() % int(c.size())];
    if (result < 0) {
        for (auto& h : hs(z)) {
            if (h.type != kHsDoor) continue;
            result = validZone(h.arg) ? pickAcceptItem(step, h.arg) : -1;
            if (result >= 0) break;
        }
    }
    return result;
}

int Filler::pickPuzzle(int kind, int item) {
    std::vector<int> c;
    for (int u = 0; u < int(data.puzzles.size()); ++u) {
        int t = puzzleType(u);
        if (kind == 10) { if (t == 2 && !puzzleUsed(u)) c.push_back(u); }
        else if (kind == 15) { if (t == 1 && !puzzleUsed(u)) c.push_back(u); }
        else if (kind == 16) { if (t == 0 && !puzzleUsed(u)) c.push_back(u); }
        else if (kind == kGoalPick && t == 3) {
            bool recent = contains(session.recentGoals, u);
            if ((recent && session.forcedGoal < 0) || (u == 0x86 && session.gamesWon < 10)) continue;
            c.push_back(u);
        }
    }
    if (c.empty()) return -1;
    shuffle(c);
    for (int p : c) {
        if (puzzleUsed(p)) continue;
        int t = puzzleType(p);
        if (kind == 10 && t == 2 && puzzleItem(p) == item) return p;
        if (kind == 15 && t == 1 && puzzleItem(p) == item) return p;
        if (kind == 16 && t == 0 && puzzleItem(p) == item) return p;
        if (kind == kGoalPick && t == 3) return p;
    }
    return -1;
}

bool Filler::fitTravelOrBlock(int ring, int z) {
    const Zone& zn = data.zones[z];
    if (zn.accepts.empty() || !zoneFree(z)) return false;
    std::vector<int> c;
    for (auto a : zn.accepts) if (!itemUsed(a)) c.push_back(a);
    if (c.empty()) return false;
    int item = c[rng.next() % int(c.size())];
    if (zn.provides.size() == 1) {
        int p = zn.provides[0];
        if (contains(singleProviders, p)) return false;
        singleProviders.push_back(p);
    }
    addPending(zoneType(z) == 6 ? 5 : ring, item);
    markItem(ring, item);
    fNeeds = item;
    markZoneItems(z);
    return true;
}

bool Filler::fitGoal(int ring, int step, int z) {
    if (zoneType(z) != 10) return false;
    int item1 = puzzleItem(chain[step]);
    int item2 = puzzleItem(chain[step + 1]);
    if (!zoneFree(z)) return false;
    bool withNpc = false;
    int npc = pickNpc(z);
    if (npc >= 0) withNpc = hasNpc(npc, z);
    bool a = acceptsItem(item1, z);
    bool b = providesItem(item2, z);
    if (!a || !b) return false;
    if (!withNpc) {
        int r1 = acceptedItem(item1, z);
        int r2 = placeProvided(item2, z);
        if (r1 < 0 || r2 < 0) return false;
        fNpc = -1; fGives = item2; fNeeds = item1; fStep = step;
        markZoneItems(z);
        markItem(ring, item1);
        markItem(ring, item2);
    } else {
        if (placeNpc(npc, z) < 0) return false;
        fNpc = npc; fGives = item2; fNeeds = item1; fStep = step;
        markZoneItems(z);
    }
    return true;
}

bool Filler::fitTrade(int ring, int step, int z) {
    if (z < 0 || zoneType(z) != 16 || !zoneFree(z)) return false;
    int next = (step < int(chain.size()) - 1) ? chain[step + 1] : -1;
    int item1 = puzzleItem(chain[step]);
    int item2 = next >= 0 ? puzzleItem(next) : -1;
    int npc = pickNpc(z);
    if (npc < 0) return false;
    bool ok2 = true;
    bool a = acceptsItem(item1, z);
    if (item2 >= 0) ok2 = providesItem(item2, z);
    if (!a || !ok2 || placeNpc(npc, z) < 0) return false;
    fNpc = npc; fGives = item2; fNeeds = item1; fStep = step;
    markItem(ring, npc);
    markZoneItems(z);
    return true;
}

bool Filler::fitObstacle(int ring, int step, int z) {
    if (z < 0 || zoneType(z) != 15 || !data.zones[z].npcs.empty()) return false;
    int a = chain[step] >= 0 ? puzzleItem(chain[step]) : -1;
    int b = -1;
    if (step <= int(chain.size()) - 1 && chain[step + 1] >= 0) b = puzzleItem(chain[step + 1]);
    markItem(ring, a);
    markItem(ring, b);
    if (!zoneFree(z)) {
        unmarkItem(a);
        unmarkItem(a);          // the original removes the first item twice
        return false;
    }
    bool ok = placeLock(a, ring, z) && placeReward(b, ring, z);
    if (ok) { fStep = step; markZoneItems(z); }
    return ok;
}

bool Filler::fitFind(int ring, int item, int z) {
    if (z < 0 || !zoneFree(z)) return false;
    const Zone& zn = data.zones[z];
    if (!zn.accepts.empty() || !zn.npcs.empty()) return false;
    bool found = false;
    for (auto p : zn.provides) if (p == item) { found = true; break; }
    bool ok = false;
    if (!found) {
        for (auto& h : hs(z)) {
            if (h.type != kHsDoor) continue;
            if (h.arg >= 0) ok = fitFind(ring, item, h.arg);
            if (ok) break;
        }
    } else {
        uint32_t f = (item >= 0 && item < int(data.tiles.size())) ? data.tiles[item].flags : 0;
        uint32_t want = 0;
        if (f & 0x40) want = 2;
        else if (f & 0x00100000) want = 5;
        std::vector<int> c;
        for (int i = 0; i < int(hs(z).size()); ++i) if (hs(z)[i].type == want) c.push_back(i);
        if (!c.empty()) {
            ok = true;
            Hotspot& h = hs(z)[c[rng.next() % int(c.size())]];
            h.arg = int16_t(item); h.enabled = 1;
            markItem(ring, item);
            fGives = item;
        }
    }
    if (ok) markZoneItems(z);
    return ok;
}

int Filler::pickZone(int ring, int item, int step, int type) {
    std::vector<int> c;
    for (int z = 0; z < nz(); ++z) {
        int t = zoneType(z);
        switch (type) {
            case 1: case 2: case 3: case 4: case 5: case 6: case 7:
            case 10: case 11: case 15: case 16:
                if (t == type) c.push_back(z);
                break;
            case 17:
                if (t == 17 || t == 18) c.push_back(z);
                break;
            default: break;
        }
    }
    if (c.empty()) return -1;
    shuffle(c);
    for (int z : c) {
        if (zoneUsed(z) && (type != 10 || session.forcedGoal < 1)) continue;
        int t = zoneType(z);
        switch (type) {
            case 1:
                if (session.flagC40 == 0) { if (t == 1) return z; }
                else if (hs(z).empty()) return z;
                break;
            case 2: case 3: case 4: case 5: case 6: case 7:
                if (t == type && fitTravelOrBlock(ring, z)) return z;
                break;
            case 10: {
                if (t != 10 || !providesItem(item, z)) break;
                int it = pickAcceptItem(step, z);
                if (it < 0) break;
                int p = pickPuzzle(10, it);
                if (p < 0) break;
                chain[step] = p;
                if (fitGoal(ring, step, z)) { usedPuzzles.push_back(p); markItem(ring, it); return z; }
                chain[step] = -1;
                break;
            }
            case 11:
                if (t == 11) return z;
                break;
            case 15: case 16: {
                if (t != type || !providesItem(item, z)) break;
                int it = pickAcceptItem(step, z);
                if (it < 0) break;
                int p = pickPuzzle(type, it);
                if (p < 0) break;
                chain[step] = p;
                bool ok = (type == 15) ? fitObstacle(ring, step, z) : fitTrade(ring, step, z);
                if (ok) { usedPuzzles.push_back(p); markItem(ring, it); return z; }
                break;
            }
            case 17:
                if ((t == 17 || t == 18) && fitFind(ring, item, z)) return z;
                break;
        }
    }
    return -1;
}

bool Filler::pickFindCell(int maxRing, int& outY, int& outX) {
    struct P { int x, y; };
    std::vector<P> lonely, nearPuzzle, far;
    for (int y = 0; y < 10; ++y) {
        for (int x = 0; x < 10; ++x) {
            int v = grid[y * 10 + x];
            int r = ringAt(y, x);
            if (maxRing < r) {
                if (v == C_Road) far.push_back({x, y});
            } else if (v == C_Road || v == C_Behind) {
                auto at = [&](int yy, int xx) { return grid[yy * 10 + xx]; };
                bool l = x < 1 || at(y, x - 1) != C_Puzzle;
                bool rt = x > 8 || at(y, x + 1) != C_Puzzle;
                bool u = y < 1 || at(y - 1, x) != C_Puzzle;
                bool d = !(y < 9 && at(y + 1, x) == C_Puzzle);
                if (l && rt && u && d) lonely.push_back({x, y});
                else nearPuzzle.push_back({x, y});
            }
        }
    }
    P pick;
    if (lonely.empty() && nearPuzzle.empty()) {
        if (far.empty()) return false;
        pick = far[rng.next() % int(far.size())];
    } else if (!lonely.empty()) {
        pick = lonely[rng.next() % int(lonely.size())];
    } else {
        pick = nearPuzzle[rng.next() % int(nearPuzzle.size())];
    }
    outX = pick.x; outY = pick.y;
    return true;
}

bool Filler::placeFindsAndFill() {
    int r = rng.next() % 5;
    int extra = r == 2 ? 0x203 : r == 3 ? 0x1C6 : r == 4 ? 0x1B6 : 0x1C2;
    addPending(2, extra);
    addPending(1, 0x1BB);
    for (size_t k = 0; k < pending.size(); ++k) {
        ItemEntry e = pending[k];
        int y = 0, x = 0;
        if (!pickFindCell(e.ring, y, x)) return false;
        int z = pickZone(e.ring, e.item, -1, 17);
        if (z < 0) return false;
        int i = y * 10 + x;
        cellAt(i).type = 17;
        cellAt(i).givesItem = int16_t(fGives);
        slot[i] = true;
        cellAt(i).zone = int16_t(z);
        grid[i] = C_Puzzle;
        markZone(z);
    }
    pending.clear();
    singleProviders.clear();
    int teleCount = 0, teleY = 0, teleX = 0;
    for (int y = 0; y < 10; ++y) {
        for (int x = 0; x < 10; ++x) {
            int v = grid[y * 10 + x];
            if (v != C_Road && v != C_Behind && v != C_Island) continue;
            int ring = ringAt(y, x);
            session.flagC40 = (v == C_Island || ring < 2) ? 1 : 0;
            int z = pickZone(ring, -1, -1, 1);
            if (z < 0) continue;
            if (session.flagC40 == 0) {
                bool tele = false;
                for (auto& h : hs(z)) if (h.type == kHsTeleporter) tele = true;
                if (tele) { ++teleCount; teleY = y; teleX = x; }
            }
            WorldCell& c = cellAt(y * 10 + x);
            c.type = 1; slot[y * 10 + x] = true; c.zone = int16_t(z);
            c.needsItem = -1; c.step = -1; c.givesItem = -1; c.npc = -1;
            markZone(z);
        }
    }
    if (teleCount == 1) {
        // A lone teleporter has nowhere to go: swap that screen for a plain one.
        session.flagC40 = 1;
        int z = pickZone(ringAt(teleY, teleX), -1, -1, 1);
        if (z >= 0) {
            WorldCell& c = cellAt(teleY * 10 + teleX);
            c.type = 1; slot[teleY * 10 + teleX] = true; c.zone = int16_t(z);
            c.needsItem = -1; c.step = -1; c.givesItem = -1; c.npc = -1;
            markZone(z);
        }
    }
    return true;
}

void Filler::placeHotspotTiles(int z) { da::placeHotspotTiles(data, world, z); }

} // namespace

// 1020:07ae. The generator runs it on every world screen; the game runs it again
// on a room or travel destination when it is entered and not yet visited.
void placeHotspotTiles(const GameData& data, World& world, int z) {
    if (z < 0 || z >= int(data.zones.size()) || z >= int(world.hotspots.size())) return;
    const Zone& zn = data.zones[z];
    if (world.zoneTiles.size() < data.zones.size()) world.zoneTiles.resize(data.zones.size());
    auto& tiles = world.zoneTiles[z];
    if (tiles.empty()) tiles = zn.cells;
    auto put = [&](const Hotspot& h, uint16_t tile) {
        if (h.x >= zn.width || h.y >= zn.height) return;
        uint16_t& t = tiles[(size_t(h.y) * zn.width + h.x) * 3 + 1];
        if (t == kNoTile) t = tile;
    };
    for (auto& h : world.hotspots[z]) {
        uint32_t t = h.type;
        if (t == 11) {
            if (h.enabled == 1) { h.arg = 0x2B8; put(h, 0x2B8); }
        } else if (t < 12 && (t <= 2 || (t >= 5 && t <= 8)) && h.enabled == 1 && h.arg >= 0) {
            put(h, uint16_t(h.arg));
        }
    }
}

namespace {

bool Filler::run() {
    const WorldLayout& L = world.layout;
    grid = L.cell;
    const int n = L.puzzleCount;
    for (auto& c : world.cells) c = WorldCell{};
    world.hotspots.clear();
    for (auto& z : data.zones) world.hotspots.push_back(z.hotspots);

    // The previous world's zones (1010:87c3: read from the INI only when the goal
    // is random), avoided like the ones this world uses.
    usedZones.clear();
    if (session.forcedGoal < 0) usedZones = session.priorZones;
    const size_t prior = usedZones.size();                                          // local_40

    // Recent goals, as the preamble prepares them.
    if (session.recentGoals.empty()) session.recentGoals.push_back(0x86);
    if (session.recentGoals.size() > 10) session.recentGoals.erase(session.recentGoals.begin());

    chain.assign(n + 1, 0);
    int goal = session.forcedGoal >= 0 ? session.forcedGoal : pickPuzzle(kGoalPick, -1);
    if (goal < 0) return false;
    chain[n] = goal;
    world.goalItem = puzzleItem(goal);
    usedPuzzles.push_back(goal);
    world.goal = goal;
    session.recentGoals.push_back(goal);
    slot.fill(false);

    // Tunnels: a travel-start screen and its partner travel-end screen.
    for (int y = 0; y < 10; ++y) {
        for (int x = 0; x < 10; ++x) {
            int i = y * 10 + x;
            fNpc = -1; fNeeds = -1; fGives = -1;
            if (grid[i] != C_TunnelStart || slot[i]) continue;
            int z = pickZone(ringAt(y, x), -1, -1, 6);
            if (z < 0) continue;
            cellAt(i).zone = int16_t(z); cellAt(i).type = 6; cellAt(i).needsItem = int16_t(fNeeds);
            int partner = -1;
            for (auto& h : hs(z)) if (h.type == kHsTravelTo) { partner = h.arg; break; }
            if (partner < 0) continue;
            bool found = false; int py = 0, px = 0;
            for (int yy = 0; yy < 10 && !found; ++yy)          // left column
                if (grid[yy * 10] == C_TunnelExit && !slot[yy * 10]) { py = yy; px = 0; found = true; }
            for (int xx = 0; xx < 10 && !found; ++xx)          // top row
                if (grid[xx] == C_TunnelExit && !slot[xx]) { py = 0; px = xx; found = true; }
            for (int yy = 0; yy < 10 && !found; ++yy)          // right column
                if (grid[yy * 10 + 9] == C_TunnelExit && !slot[yy * 10 + 9]) { py = yy; px = 9; found = true; }
            for (int xx = 0; xx < 10 && !found; ++xx)          // bottom row
                if (grid[90 + xx] == C_TunnelExit && !slot[90 + xx]) { py = 9; px = xx; found = true; }
            if (!found) {
                removePending(fNeeds);
                slot[i] = false; grid[i] = C_Road;
                cellAt(i).zone = -1; cellAt(i).type = -1; cellAt(i).needsItem = -1;
            } else if (!zoneUsed(partner)) {
                int j = py * 10 + px;
                slot[j] = validZone(partner);
                cellAt(j).zone = int16_t(partner); cellAt(j).type = 7; cellAt(j).needsItem = int16_t(fNeeds);
                slot[i] = true;
                markZone(z);
                markZone(partner);
            }
        }
    }

    // The puzzle chain, built backwards from the goal.
    for (int s = n; s > 0; --s) {
        fStep = -1; fNpc = -1; fNeeds = -1; fGives = -1;
        int py = -1, px = -1;
        for (int y = 0; y < 10 && py < 0; ++y)
            for (int x = 0; x < 10; ++x)
                if (L.order[y * 10 + x] == s - 1) { py = y; px = x; break; }
        if (py < 0) return false;   // never happens with a valid layout
        int need = puzzleItem(chain[s]);
        int ring = ringAt(py, px);
        int z = -1;
        if (s == n) {
            z = pickZone(ring, need, s - 1, 10);
            if (z >= 0) fType = 10;
        } else {
            int t = (rng.next() & 1) ? 16 : 15;
            z = pickZone(ring, need, s - 1, t);
            if (z >= 0) fType = t;
            else {
                int other = (t == 16) ? 15 : 16;
                z = pickZone(ring, need, s - 1, other);
                if (z >= 0) fType = other;
            }
        }
        if (z < 0) return false;
        fStep = s - 1;
        markZone(z);
        WorldCell& c = cellAt(py * 10 + px);
        c.type = int16_t(fType); c.givesItem = int16_t(fGives); c.needsItem = int16_t(fNeeds);
        c.npc = int16_t(fNpc); c.step = int16_t(fStep);
        slot[py * 10 + px] = true;
        c.zone = int16_t(z);
    }

    // Town and blockades.
    for (int y = 0; y < 10; ++y) {
        for (int x = 0; x < 10; ++x) {
            int i = y * 10 + x;
            fStep = -1; fNpc = -1; fNeeds = -1; fGives = -1;
            int v = grid[i];
            if (v == 0 || v == C_Reserved || slot[i]) continue;
            int z = -1; bool special = false; int t = -1;
            switch (v) {
                case C_Town: t = 11; break;
                case C_BlockLeft: t = 5; break;
                case C_BlockRight: t = 4; break;
                case C_BlockTop: t = 2; break;
                case C_BlockBottom: t = 3; break;
                default: break;
            }
            if (t >= 0) {
                special = true;
                z = pickZone(ringAt(y, x), -1, -1, t);
                if (z >= 0) {
                    cellAt(i).type = int16_t(t);
                    if (t != 11) cellAt(i).needsItem = int16_t(fNeeds);
                }
            }
            if (z < 0) {
                if (special) {
                    z = pickZone(ringAt(y, x), -1, -1, 1);
                    if (z >= 0) {
                        slot[i] = true; cellAt(i).zone = int16_t(z); cellAt(i).type = 1;
                        cellAt(i).givesItem = -1; cellAt(i).needsItem = -1; cellAt(i).npc = -1;
                        markZone(z);
                    }
                }
            } else {
                slot[i] = true; cellAt(i).zone = int16_t(z); cellAt(i).givesItem = -1;
                if (cellAt(i).type != 11) markZone(z);
            }
        }
    }

    if (!placeFindsAndFill()) return false;
    world.zoneTiles.assign(data.zones.size(), {});
    for (auto& c : world.cells) if (c.zone >= 0) placeHotspotTiles(c.zone);
    world.chain = chain;
    world.par = (L.blockades + L.tunnels) * 2 + int(chain.size());               // 1010:9adc
    // 1010:9a8e: forget the previous world's zones, then 1020:06ca: keep the ones
    // that aren't plain screens (type 1). That list goes to the INI (1020:0380).
    if (prior > 0) usedZones.erase(usedZones.begin(), usedZones.begin() + long(std::min(prior, usedZones.size())));
    session.lastZones.clear();
    for (int z : usedZones) if (zoneType(z) != 1) session.lastZones.push_back(z);
    if (session.recentGoals.size() > 10) session.recentGoals.erase(session.recentGoals.begin());
    world.startX = L.startX; world.startY = L.startY;
    return true;
}

} // namespace

uint16_t World::tileAt(const GameData& d, int zone, int x, int y, int layer) const {
    if (zone < 0 || zone >= int(d.zones.size())) return kNoTile;
    const Zone& z = d.zones[zone];
    if (zone < int(zoneTiles.size()) && !zoneTiles[zone].empty()) {
        if (x < 0 || y < 0 || x >= z.width || y >= z.height || layer < 0 || layer > 2) return kNoTile;
        return zoneTiles[zone][(size_t(y) * z.width + x) * 3 + layer];
    }
    return z.tileAt(x, y, layer);
}

bool generateWorldOnce(const GameData& data, uint32_t seed, WorldSize size,
                       GenSession& session, World& out, MsRand& rng) {
    out = World{};
    out.seed = seed;
    out.layout = generateLayout(seed, size, rng);
    std::vector<int> recentBefore = session.recentGoals;
    Filler f(data, session, rng, out);
    out.ok = f.run();
    out.randState = rng.state();
    if (!out.ok) session.recentGoals = recentBefore;
    return out.ok;
}

World generateWorld(const GameData& data, uint32_t seed, WorldSize size, GenSession& session) {
    MsRand seq; seq.setState(seed);
    uint32_t s = seed;
    World w;
    for (int attempt = 1; attempt <= 1000; ++attempt) {
        MsRand rng;
        if (generateWorldOnce(data, s, size, session, w, rng)) { w.attempts = attempt; return w; }
        s = uint32_t(seq.next()) | (uint32_t(seq.next()) << 15);
    }
    return w;
}

} // namespace da
