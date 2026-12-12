// DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
// C wrapper around milestone 6's logic for tests/compare_m6.py: the generator with
// the INI history, the INI lists, the score, the map's hints and the end of a game.
#include <cstring>
#include <memory>
#include "../src/ini.h"
#include "../src/play.h"
using namespace da;

static GameData g;
static World w;
static std::unique_ptr<Play> p;
static IniFile ini;

extern "C" int m6_load(const char* daw, const char* exe) {
    std::string e;
    if (!g.load(daw, e)) return 0;
    return g.loadExeStrings(exe, e) ? 1 : 0;
}

extern "C" int m6_puzzles() { return int(g.puzzles.size()); }

// The INI the generator reads: cleared, then set key by key.
extern "C" void m6_ini_clear() { ini = IniFile{}; }
extern "C" void m6_ini_set(const char* sec, const char* key, const char* val) { ini.set(sec, key, val); }
extern "C" int m6_ini_list(const char* name, int16_t* out, int cap) {
    std::vector<int> v = decodeIniList(ini, name);
    for (size_t i = 0; i < v.size() && int(i) < cap; ++i) out[i] = int16_t(v[i]);
    return int(v.size());
}
// encode a list: writes "key=value\n" lines into out; returns length
extern "C" int m6_encode(const char* name, const int16_t* list, int n, int32_t seed, int rand15, char* out, int cap) {
    std::vector<int> v(list, list + n);
    std::string s;
    for (auto& kv : encodeIniList(name, v, seed, rand15)) s += kv.first + "=" + kv.second + "\n";
    std::snprintf(out, size_t(cap), "%s", s.c_str());
    return int(s.size());
}

// One generator attempt with the INI's history, as the original's 1010:8524 reads
// it when the goal is random. Out: cells (100 x 6), par, rand state at 1020:06ca,
// the INI lines the original would write (zones first, then goals).
extern "C" int m6_gen(uint32_t seed, int size, int flagC40, int16_t* cells, int* par, uint32_t* rs, char* writes, int cap) {
    GenSession s; s.flagC40 = flagC40;
    s.priorZones = decodeIniList(ini, "Hawaii");
    s.recentGoals = decodeIniList(ini, "Wyoming");
    MsRand r;
    const int ok = generateWorldOnce(g, seed, WorldSize(size), s, w, r) ? 1 : 0;
    for (int i = 0; i < 100; ++i) {
        auto& c = w.cells[i];
        int16_t v[6] = {c.zone, c.type, c.step, c.needsItem, c.givesItem, c.npc};
        std::memcpy(cells + i * 6, v, sizeof v);
    }
    *par = w.par; *rs = r.state();
    std::string out;
    if (ok) {
        const int r1 = r.next();                                    // 1020:0380's rand()
        for (auto& kv : encodeIniList("Hawaii", s.lastZones, int32_t(seed), r1)) out += kv.first + "=" + kv.second + "\n";
        std::vector<int> goals = s.recentGoals;
        const int r2 = r.next();                                    // 1020:0000's rand()
        trimGoalList(goals);
        for (auto& kv : encodeIniList("Wyoming", goals, int32_t(seed), r2)) out += kv.first + "=" + kv.second + "\n";
    }
    std::snprintf(writes, size_t(cap), "%s", out.c_str());
    return ok;
}

// The score (1018:e514) for a par, start and end time and the sound-0 difficulty log.
extern "C" int m6_score(int par, int64_t start, int64_t now, const int16_t* log, int n) {
    World w2 = w; w2.par = par;
    Play q(g, w2);
    q.startTime = start; q.timeNow = now;
    q.schwingLogRef().assign(log, log + n);
    return q.computeScore();
}

// Map hint for cell (mx, my) of the last generated world with the given cell flags.
extern "C" int m6_hint(int mx, int my, int used, int solved, int* ids, int cap) {
    Play q(g, w);
    CellState& cs = q.cellStateRef(mx, my);
    cs.used = used != 0; cs.solved = solved != 0; cs.visited = true;
    std::vector<int> v;
    q.mapHint(mx, my, &v);
    for (size_t i = 0; i < v.size() && int(i) < cap; ++i) ids[i] = v[i];
    return int(v.size());
}

// The end of a game on the last world: hero in zone z at (hx, hy), games won,
// world start time and now, over = 1 / -1. Out: won flag, games won, score,
// sub-state, saved zone, zone now, sounds asked for.
extern "C" void m6_end(int z, int mx, int my, int hx, int hy, int won, int over, int64_t start, int64_t now,
                       const int16_t* log, int n, int difficulty, int32_t* out) {
    p = std::make_unique<Play>(g, w);
    p->headless = true;
    p->setZone(z, mx, my); p->setHero(hx, hy);
    p->gamesWon = won; p->startTime = start; p->timeNow = now; p->difficulty = difficulty;
    p->schwingLogRef().assign(log, log + n);
    p->setOver(over);
    p->sounds.clear();
    p->tick(0, 0, false);
    out[0] = p->won(); out[1] = p->gamesWon; out[2] = p->score(); out[3] = p->sub();
    out[4] = p->savedZone(); out[5] = p->zone(); out[6] = int(p->state());
    out[7] = int(p->sounds.size());
    for (size_t i = 0; i < p->sounds.size() && i < 8; ++i) out[8 + i] = p->sounds[i];
}

// ---- saved worlds (tests/compare_save.py)
#include <random>
#include "../src/savegame.h"
static std::vector<uint8_t> file;
// A game on world (seed, size) played at random for `ticks` ticks, as walk_test does.
extern "C" int m6_play(uint32_t seed, int size, int ticks, uint32_t rs) {
    GenSession s; w = generateWorld(g, seed, WorldSize(size), s);
    if (!w.ok) return 0;
    p = std::make_unique<Play>(g, w); p->headless = true; p->start();
    std::mt19937 r(rs);
    if (r() & 1) {
        std::vector<int> wpn;
        for (auto& c : g.characters) if (c.kind == 4 && c.frames[7] >= 0) wpn.push_back(c.frames[7]);
        p->inventoryRef().push_back(wpn[r() % wpn.size()]);
        p->useItem(int(p->inventory().size()) - 1, p->heroX(), p->heroY());
    }
    int dx = 0, dy = 0;
    for (int i = 0; i < ticks; ++i) {
        if (r() % 6 == 0) { int d = int(r() % 9); dx = d % 3 - 1; dy = d / 3 - 1; }
        for (int k = 0; k < 200 && (p->showing() || p->state() == GameState::ItemShown || p->state() == GameState::Map); ++k) {
            if (p->speech() || p->state() == GameState::ItemShown) p->confirm();
            else if (p->showing()) p->update(100000, false);
            else if (p->winScreen() || p->loseScreen()) p->testResume();
            else if (!p->mapChoose(int(r() % 10), int(r() % 10))) p->mapCancel();
        }
        if (!p->inventory().empty() && r() % 25 == 0)
            p->useItem(int(r() % p->inventory().size()), p->heroX() + int(r() % 3) - 1, p->heroY() + int(r() % 3) - 1);
        if (p->state() == GameState::Standing && r() % 15 == 0) p->confirm();
        p->tick(dx, dy, r() % 10 == 0);
        if (p->won() < 0) { p->setHealth(1, 1); p->setWon(0); }
    }
    for (int k = 0; k < 400 && !SaveGame::canSave(*p); ++k) {
        if (p->speech() || p->state() == GameState::ItemShown) p->confirm();
        else if (p->showing()) p->update(100000, false);
        else if (p->winScreen() || p->loseScreen()) { p->testResume(); p->setWon(0); }
        else if (p->mapOpen()) p->mapCancel();
        else p->tick(0, 0, false);
    }
    return SaveGame::canSave(*p) ? 1 : 0;
}
extern "C" int m6_save(int64_t now, uint8_t* out, int cap) {
    file = SaveGame::save(*p, now);
    std::memcpy(out, file.data(), std::min<size_t>(file.size(), size_t(cap)));
    return int(file.size());
}
extern "C" int m6_load_file(const uint8_t* in, int n, int64_t now) {
    std::string e;
    auto q = SaveGame::load(g, std::vector<uint8_t>(in, in + n), now, e);
    if (!q) return 0;
    p = std::move(q);
    return 1;
}

// ---- palette cycling (1018:8e40)
#include "../src/palette.h"
extern "C" void m6_cycle(uint32_t calls, uint32_t* out) {
    Palette base{}, cur{};
    for (int i = 0; i < 256; ++i) base[i] = Rgb{uint8_t(i), uint8_t(255 - i), uint8_t(i ^ 0x5A)};
    cyclePalette(base, calls, cur);
    for (int i = 0; i < 256; ++i) out[i] = uint32_t(cur[i].b) | (uint32_t(cur[i].g) << 8) | (uint32_t(cur[i].r) << 16);
}

// 1018:699c's direction for the mouse (milestone 7 fix).
extern "C" int m6_mouse(int x, int y, int hx, int hy) {
    int dx, dy;
    da::mouseDirection(x, y, hx, hy, dx, dy);
    return (dx + 1) * 3 + (dy + 1);
}
