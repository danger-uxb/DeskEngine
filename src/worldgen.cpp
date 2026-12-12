// DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
//
// Port of the original layout generator. Function names in comments refer to
// addresses in the original executable's decompile (segment:offset) so the two
// can be compared side by side. Every rand() call is kept in the original order
// so that a given seed lays out the same map.
#include "worldgen.h"
#include "worldgen_detail.h"

namespace da {

static const int8_t kRing[100] = {
    5,5,5,5,5,5,5,5,5,5,
    5,4,4,4,4,4,4,4,4,5,
    5,4,3,3,3,3,3,3,4,5,
    5,4,3,2,2,2,2,3,4,5,
    5,4,3,2,1,1,2,3,4,5,
    5,4,3,2,1,1,2,3,4,5,
    5,4,3,2,2,2,2,3,4,5,
    5,4,3,3,3,3,3,3,4,5,
    5,4,4,4,4,4,4,4,4,5,
    5,5,5,5,5,5,5,5,5,5,
};

int ringAt(int y, int x) {
    if (y < 0 || y > 9 || x < 0 || x > 9) return 0;
    return kRing[y * 10 + x];
}

namespace detail {

inline bool isFree(int16_t v) { return v == 0 || v == C_Reserved; }

// 1010:6c5c - grow one distance ring outwards from the cells already placed.
void growRing(Grid g, MsRand& rng, int ring, int count, int maxBlockades, int maxTunnels,
              int& placed, int& blockades, int& tunnels) {
    int outer = 0, inner = 0, span = 0, odds = 0, chance = 0, tunnelOdds = 0;
    int outerY = 0, outerX = 0;
    // (iStack_22 / iStack_20 = far side, iStack_1e / iStack_1c = near side)
    int farY = 0, farX = 0, nearY = 0, nearX = 0;
    if (ring == 2)      { nearY = 3; nearX = 3; farY = 6; farX = 6; span = 4; odds = 9; chance = 2; tunnelOdds = 1; }
    else if (ring == 3) { farY = 7; farX = 7; span = 6; odds = 4; nearY = 2; nearX = 2; chance = 2; tunnelOdds = 3; }
    else if (ring == 4) { farY = 8; farX = 8; span = 8; odds = 5; nearY = 1; nearX = 1; chance = 1; tunnelOdds = 6; }
    (void)outer; (void)inner; (void)outerY; (void)outerX;

    int remaining = count;
    int tries = 0;
    int16_t lastSeen = 0;   // iStack_24: persists across iterations, as in the original

    for (;;) {
        int y, x;
        if ((rng.next() & 1) == 0) {
            y = (rng.next() & 1) ? nearY : farY;
            x = rng.next() % span + nearX;
        } else {
            x = (rng.next() & 1) ? nearX : farX;
            y = rng.next() % span + nearY;
        }
        ++tries;
        const int i = y * 10 + x;
        if (g.get(i) == 0) {
            const int16_t L = g.get(i - 1), R = g.get(i + 1), U = g.get(i - 10), D = g.get(i + 10);
            enum { PlaceRoad, NoPlace, Done } outcome = NoPlace;

            auto tryRoad = [&]() {
                if (L > 299 || R > 299 || U > 299 || D > 299) return NoPlace;
                g.set(i, C_Road);
                ++placed; --remaining;
                return Done;
            };
            auto behind = [&](bool horizontal) {   // extend an area behind a blockade
                if (horizontal) {
                    if (!isFree(L) || !isFree(R)) return NoPlace;
                    g.set(i, C_Behind); g.set(i - 1, C_Reserved); g.set(i + 1, C_Reserved);
                } else {
                    if (!isFree(U) || !isFree(D)) return NoPlace;
                    g.set(i, C_Behind); g.set(i - 10, C_Reserved); g.set(i + 10, C_Reserved);
                }
                ++placed; --remaining;
                return Done;
            };
            auto blockadeRoll = [&]() {
                return blockades < maxBlockades && (rng.next() % odds) < chance;
            };
            auto placedBlockade = [&]() { --remaining; ++blockades; placed += 2; return Done; };

            if (isFree(L)) {
                if (isFree(R)) {
                    if (isFree(U)) {
                        if (isFree(D)) {
                            outcome = NoPlace;                    // isolated cell: skip
                        } else {
                            lastSeen = D;
                            const int16_t s = D;
                            if (s == C_Town || s == C_Road || s == C_TunnelStart || s == C_Puzzle) {
                                // 72ae: maybe a top blockade, else road
                                if (!blockadeRoll()) outcome = tryRoad();
                                else if (ringAt(y + 1, x) >= ring) outcome = NoPlace;
                                else {
                                    g.set(i, C_BlockTop); g.set(i - 1, C_Reserved); g.set(i + 1, C_Reserved);
                                    g.set(i - 10, C_Behind); g.set(i - 11, C_Reserved); g.set(i - 9, C_Reserved);
                                    outcome = placedBlockade();
                                }
                            } else if (s == C_Behind || s == C_BlockTop) {
                                outcome = behind(true);
                            }
                        }
                    } else {
                        lastSeen = U;
                        const int16_t s = U;
                        if (s == C_Town || s == C_Road || s == C_TunnelStart || s == C_Puzzle) {
                            // 7170: maybe a bottom blockade, else road
                            if (!blockadeRoll()) outcome = tryRoad();
                            else if (ringAt(y - 1, x) >= ring) outcome = NoPlace;
                            else {
                                g.set(i, C_BlockBottom); g.set(i - 1, C_Reserved); g.set(i + 1, C_Reserved);
                                g.set(i + 10, C_Behind); g.set(i + 9, C_Reserved); g.set(i + 11, C_Reserved);
                                outcome = placedBlockade();
                            }
                        } else if (s == C_Behind || s == C_BlockBottom) {
                            outcome = behind(true);
                        }
                    }
                } else {
                    lastSeen = R;
                    const int16_t s = R;
                    if (s == C_Town || s == C_Road || s == C_TunnelStart || s == C_Puzzle) {
                        // 7036: maybe a left blockade, else road
                        if (blockadeRoll()) {
                            if (ringAt(y, x + 1) >= ring) outcome = NoPlace;
                            else if (isFree(U) && isFree(D)) {
                                g.set(i, C_BlockLeft); g.set(i - 10, C_Reserved); g.set(i + 10, C_Reserved);
                                g.set(i - 1, C_Behind); g.set(i - 11, C_Reserved); g.set(i + 9, C_Reserved);
                                outcome = placedBlockade();
                            } else outcome = tryRoad();
                        } else outcome = tryRoad();
                    } else if (s == C_Behind || s == C_BlockLeft) {
                        outcome = behind(false);
                    }
                }
            } else {
                lastSeen = L;
                const int16_t s = L;
                if (s == C_Town || s == C_Road || s == C_TunnelStart || s == C_Puzzle) {
                    // 6dee: maybe a right blockade, else road
                    if (blockadeRoll()) {
                        if (ringAt(y, x - 1) >= ring) outcome = NoPlace;
                        else if (isFree(U) && isFree(D)) {
                            g.set(i, C_BlockRight); g.set(i - 10, C_Reserved); g.set(i + 10, C_Reserved);
                            g.set(i + 1, C_Behind); g.set(i - 9, C_Reserved); g.set(i + 11, C_Reserved);
                            outcome = placedBlockade();
                        } else outcome = tryRoad();
                    } else outcome = tryRoad();
                } else if (s == C_Behind || s == C_BlockRight) {
                    outcome = behind(false);
                }
            }
            (void)outcome;

            // 73fe: some new road cells in rings 3 and 4 become tunnel starts
            if (g.get(i) == C_Road && tunnels < maxTunnels &&
                (rng.next() % 8) < tunnelOdds && lastSeen != C_TunnelStart && ring > 2) {
                g.set(i, C_TunnelStart);
                ++tunnels;
            }
        }
        if (remaining < 1 || tries > 0x90) return;
    }
}

// Part of 1010:8524 - grow the outer edge (ring 5) inwards-connected.
void growEdge(Grid g, MsRand& rng, int count, int& placed) {
    int remaining = count;
    int tries = 0;
    for (;;) {
        bool vertEdge = false, horizEdge = false;   // piStack_8 / plStack_6
        int dy = 0, dx = 0;                          // plStack_10 / puStack_e
        int y, x;
        if ((rng.next() & 1) == 0) {
            y = ((rng.next() & 1) == 0) ? 9 : 0;
            horizEdge = true;
            x = rng.next() % 10;
        } else {
            x = ((rng.next() & 1) == 0) ? 9 : 0;
            vertEdge = true;
            y = rng.next() % 10;
        }
        ++tries;
        const int i = y * 10 + x;
        if (g.get(i) == 0) {
            if (!vertEdge) {
                if (horizEdge) {
                    if (y == 0) { int16_t d = g.get(i + 10); if (d != 0 && d != C_Reserved) { dy = -1; dx = 0; } }
                    else if (y == 9) { int16_t u = g.get(i - 10); if (u != 0 && u != C_Reserved) { dy = 1; dx = 0; } }
                }
            } else if (x == 0) {
                int16_t r = g.get(i + 1); if (r != 0 && r != C_Reserved) { dx = -1; dy = 0; }
            } else if (x == 9) {
                int16_t l = g.get(i - 1); if (l != 0 && l != C_Reserved) { dx = 1; dy = 0; }
            }
            if (dx != 0 || dy != 0) {
                const int16_t v = g.get((y - dy) * 10 - dx + x);
                auto behindVertical = [&](bool ok) {
                    // 8bd2: neighbours above and below must be free or high-valued
                    if (ok && (y == 0 || g.get(i - 10) == 0 || g.get(i - 10) > 0x12F) &&
                              (y == 9 || g.get(i + 10) == 0 || g.get(i + 10) > 0x12F)) {
                        g.set(i, C_Behind);
                        if (y > 0) g.set(i - 10, C_Reserved);
                        if (y < 9) g.set(i + 10, C_Reserved);
                        ++placed; --remaining;
                    }
                };
                if (v == C_BlockLeft) {
                    behindVertical(dx == -1);
                } else if (v < C_BlockRight) {
                    if (v == C_Road || v == C_TunnelStart || v == C_Town) {
                        g.set(i, C_Road); ++placed; --remaining;
                    } else if (v == C_Behind) {
                        g.set(i, C_Behind);                 // extends the blocked area; does not count
                        if (dx == 0) {
                            if (x > 0) g.set(i - 1, C_Reserved);
                            if (x < 9) g.set(i + 1, C_Reserved);
                        } else if (dy == 0) {
                            if (y > 0) g.set(i - 10, C_Reserved);
                            if (y < 9) g.set(i + 10, C_Reserved);
                        }
                    }
                } else if (v == C_BlockRight) {
                    behindVertical(dx == 1);
                } else if (v == C_BlockTop) {
                    if (dy == -1 &&
                        (x == 0 || g.get(i - 1) == 0 || g.get(i - 1) > 0x12F) &&
                        (x == 9 || g.get(i + 1) == 0 || g.get(i + 1) > 0x12F)) {
                        g.set(i, C_Behind);
                        if (x > 0) g.set(i - 1, C_Reserved);
                        if (x <= 8) g.set(i + 1, C_Reserved);
                        ++placed; --remaining;
                    }
                } else if (v == C_BlockBottom) {
                    // The original tests the row (y) here where the column looks intended; kept as-is.
                    if (dy == 1 &&
                        (y == 0 || g.get(i - 1) == 0 || g.get(i - 1) > 0x12F) &&
                        (y == 9 || g.get(i + 1) == 0 || g.get(i + 1) > 0x12F)) {
                        g.set(i, C_Behind);
                        if (x > 0) g.set(i - 1, C_Reserved);
                        if (x < 9) g.set(i + 1, C_Reserved);
                        ++placed; --remaining;
                    }
                } else if (v == C_Puzzle) {
                    g.set(i, C_Road); ++placed; --remaining;
                }
            }
        }
        if (remaining < 1 || tries > 400) return;
    }
}

// 1010:7490 - cut tunnel islands along the map edges.
void cutIslands(Grid g, MsRand& rng, int tunnels) {
    int stripLen[4] = {0, 0, 0, 0};                  // persistent per-side locals in the original
    for (int t = 0; t < tunnels; ++t) {
        int fails = 0;
        for (;;) {
            bool placed = false;
            int side = rng.next() % 4;
            // For each side: cell on the edge and its inward neighbour.
            auto edgeCell = [&](int k) -> int {
                switch (side) { case 0: return k * 10 + 0; case 1: return k; case 2: return 90 + k; default: return k * 10 + 9; }
            };
            auto inwardCell = [&](int k) -> int {
                switch (side) { case 0: return k * 10 + 1; case 1: return 10 + k; case 2: return 80 + k; default: return k * 10 + 8; }
            };
            int run = 0, bestLen = 0, bestStart = 0;
            for (int k = 0; k < 10; ++k) {
                int16_t e = g.get(edgeCell(k)), n = g.get(inwardCell(k));
                if (e == 0 && (n == 0 || n == C_Reserved)) ++run;
                else { if (bestLen < run) { bestStart = k - run; bestLen = run; } run = 0; }
            }
            if (bestLen < run) { bestStart = 10 - run; bestLen = run; }

            const int minLen = (side == 0 || side == 1) ? 2 : 3;   // bottom and right need 4 (original quirk)
            if (bestLen > minLen) {
                int& n = stripLen[side];
                if (bestLen == 3 && (bestStart == 0 || bestStart == 7)) n = 2;
                if (bestLen != 3 || bestStart < 1 || bestStart > 6) {
                    if (bestLen > 3) n = bestLen - 2;
                    if (n > 4) n = 4;
                    int r = rng.next();
                    int start = bestStart;
                    if (start > 0 && n + start < 10) ++start;
                    if (r % 2 == 0) {
                        g.set(edgeCell(start + n - 1), C_TunnelExit);
                        for (int k = 0; k < n - 1; ++k) g.set(edgeCell(start + k), C_Island);
                    } else {
                        g.set(edgeCell(start), C_TunnelExit);
                        for (int k = 1; k < n; ++k) g.set(edgeCell(start + k), C_Island);
                    }
                    placed = true;
                }
            }
            if (placed) break;
            if (++fails > 200) break;
        }
    }
}

// 1010:3dc4 - which way an island runs from its tunnel exit.
int islandDirection(Grid g, int y, int x) {
    if (x > 0 && g.get(y * 10 + x - 1) == C_Island) return 1;    // left
    if (x < 9 && g.get(y * 10 + x + 1) == C_Island) return 3;    // right
    if (y > 0 && g.get(y * 10 + x - 10) == C_Island) return 2;   // up
    if (y < 9 && g.get(y * 10 + x + 10) == C_Island) return 4;   // down
    return 0;
}

// 1020:1426 - place puzzle sites and number them. Returns the count.
int placePuzzles(Grid g, std::array<int16_t, 100>& order, MsRand& rng) {
    int roads = 0, tunnelStarts = 0, blockades = 0;
    for (int i = 0; i < 100; ++i) {
        int16_t v = g.get(i);
        if (v == C_Island || v == C_Road || v == C_Behind) ++roads;
        else if (v == C_TunnelStart) ++tunnelStarts;
        else if (v > 300 && v - 301 < 4) ++blockades;
    }
    int target = (rng.next() % (roads / 5 + 1) + roads / 4) - blockades - tunnelStarts - 2;
    if (target < 4) target = 4;

    int n = 0;
    auto mark = [&](int i) { g.set(i, C_Puzzle); if (i >= 0 && i < 100) order[i] = int16_t(n); ++n; };

    // Behind every blockade (two cells deep when possible).
    for (int y = 0; y < 10; ++y)
        for (int x = 0; x < 10; ++x) {
            const int i = y * 10 + x;
            const int16_t v = g.get(i);
            if (v == C_BlockLeft) {
                if (g.get(i - 1) == C_Behind) { if (x < 2 || g.get(i - 2) != C_Behind) mark(i - 1); else mark(i - 2); }
            } else if (v == C_BlockRight) {
                if (g.get(i + 1) == C_Behind) { if (x < 8 && g.get(i + 2) == C_Behind) mark(i + 2); else mark(i + 1); }
            } else if (v == C_BlockTop) {
                if (g.get(i - 10) == C_Behind) { if (y * 10 < 11 || g.get(i - 20) != C_Behind) mark(i - 10); else mark(i - 20); }
            } else if (v == C_BlockBottom && g.get(i + 10) == C_Behind) {
                if (y * 10 < 0x50 && g.get(i + 20) == C_Behind) mark(i + 20); else mark(i + 10);
            }
        }

    // At the far end of every tunnel island.
    for (int y = 0; y < 10; ++y)
        for (int x = 0; x < 10; ++x) {
            if (g.get(y * 10 + x) != C_TunnelExit) continue;
            int dir = islandDirection(g, y, x);
            if (dir == 1) {
                int c = x - 1;
                for (;;) { if (c < 0) { c = 0; break; } if (g.get(y * 10 + c) != C_Island) { ++c; break; } --c; }
                mark(y * 10 + c);
            } else if (dir == 2) {
                int r = y - 1;
                for (;;) { if (r < 0) { r = 0; break; } if (g.get(r * 10 + x) != C_Island) { ++r; break; } --r; }
                mark(r * 10 + x);
            } else if (dir == 3) {
                int c = x + 1;
                for (;;) { if (c >= 10) { c = 9; break; } if (g.get(y * 10 + c) != C_Island) { --c; break; } ++c; }
                mark(y * 10 + c);
            } else if (dir == 4) {
                int r = y + 1;
                for (;;) { if (r >= 10) { r = 9; break; } if (g.get(r * 10 + x) != C_Island) { --r; break; } ++r; }
                mark(r * 10 + x);
            }
        }

    // Random cells, preferring the outer rings, never next to another site.
    int tries = 0;
    for (;;) {
        bool done = false;
        if (n >= target) done = true;
        if (tries > 200) done = true;
        int col, row;
        if (tries < 50) {
            col = rng.next() % 10;
            if (col >= 1 && col <= 8) row = ((rng.next() & 1) == 0) ? 9 : 0;
            else row = rng.next() % 10;
        } else {
            col = rng.next() % 10;
            row = rng.next() % 10;
        }
        if (n >= target) break;
        if (ringAt(row, col) > 2 || tries > 0x95) {
            const int i = row * 10 + col;
            const int16_t v = g.get(i);
            if (v == C_Road || v == C_Behind) {
                bool l = (col == 0) || g.get(i - 1) != C_Puzzle;
                bool r = (col == 9) || g.get(i + 1) != C_Puzzle;
                bool u = (row == 0) || g.get(i - 10) != C_Puzzle;
                bool d = (row == 9) || g.get(i + 10) != C_Puzzle;
                if (l && r && u && d) mark(i);
            }
            if (n >= target) break;
            ++tries;
        }
        if (done) break;
    }

    // The highest-numbered site is the goal: make sure it sits in ring 3 or further out.
    const int last = n - 1;
    int lastIdx = -1;
    for (int i = 0; i < 100 && lastIdx < 0; ++i)
        if (order[i] == last && kRing[i] < 3) lastIdx = i;
    if (lastIdx >= 0) {
        for (int i = 0; i < 100; ++i) {
            if (order[i] >= 0 && kRing[i] > 2 && order[i] != last) {
                int16_t t = order[i]; order[i] = int16_t(last); order[lastIdx] = t;
                break;
            }
        }
    }
    return n;
}

} // namespace detail

using namespace detail;

WorldLayout generateLayout(uint32_t seed, WorldSize size, MsRand& rng) {
    WorldLayout w;
    w.seed = seed;
    w.cell.fill(0);
    w.order.fill(-1);
    Grid g{w.cell};

    int32_t s = int32_t(seed);
    if (s < 0) s = -s;
    rng.seed(uint32_t(s));

    w.maxTunnels = rng.next() % 3;
    w.maxBlockades = rng.next() % 4;
    rng.next();                                   // value unused by the original
    w.startX = rng.next() % 2 + 4;
    w.startY = rng.next() % 2 + 4;

    int r2lo, r2hi, r3lo, r3hi, r4lo, r4hi, edgeLo, edgeHi;
    if (size == WorldSize::Small)      { r2lo = 5; r2hi = 8;  r3lo = 4; r3hi = 6;  r4lo = 1; r4hi = 1;  edgeLo = 1; edgeHi = 1; }
    else if (size == WorldSize::Large) { r2lo = 7; r2hi = 12; r3lo = 7; r3hi = 14; r4lo = 8; r4hi = 17; edgeLo = 5; edgeHi = 12; }
    else                               { r2lo = 6; r2hi = 12; r3lo = 6; r3hi = 12; r4lo = 6; r4hi = 11; edgeLo = 4; edgeHi = 11; }

    // 1010:8814: the whole 2x2 centre starts as road, then the town takes one of the four cells.
    g.set(44, C_Road); g.set(45, C_Road); g.set(54, C_Road); g.set(55, C_Road);
    w.placed = 4;
    g.set(w.startY * 10 + w.startX, C_Town);

    int c2 = rng.next() % (r2hi - r2lo + 1) + r2lo + w.maxBlockades + w.maxTunnels;
    if (c2 > 12) c2 = 12;
    growRing(g, rng, 2, c2, w.maxBlockades, w.maxTunnels, w.placed, w.blockades, w.tunnels);
    int c3 = r3lo + rng.next() % (r3hi - r3lo + 1);
    growRing(g, rng, 3, c3, w.maxBlockades, w.maxTunnels, w.placed, w.blockades, w.tunnels);
    int c4 = rng.next() % (r4hi - r4lo + 1) + r4lo;
    growRing(g, rng, 4, c4, w.maxBlockades, w.maxTunnels, w.placed, w.blockades, w.tunnels);
    int ce = rng.next() % (edgeHi - edgeLo + 1) + edgeLo;
    growEdge(g, rng, ce, w.placed);

    cutIslands(g, rng, w.tunnels);
    w.puzzleCount = placePuzzles(g, w.order, rng);
    return w;
}

std::string describeCell(int16_t c) {
    switch (c) {
        case C_None: return "empty";
        case C_Road: return "road";
        case C_TunnelStart: return "tunnel start";
        case C_TunnelExit: return "tunnel exit";
        case C_Island: return "island";
        case C_Town: return "town";
        case C_Behind: return "behind blockade";
        case C_BlockLeft: return "blockade (left)";
        case C_BlockRight: return "blockade (right)";
        case C_BlockTop: return "blockade (top)";
        case C_BlockBottom: return "blockade (bottom)";
        case C_Reserved: return "reserved";
        case C_Puzzle: return "puzzle site";
        default: return "?";
    }
}

} // namespace da
