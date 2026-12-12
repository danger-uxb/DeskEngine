// DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
#include "savegame.h"
#include <cmath>
#include <algorithm>
#include <cstring>

namespace da {

namespace {

constexpr char kMagic[] = "INDYSAV44";                 // 1010:d7c8
constexpr int kHsDoorIn = 9;

struct Writer {
    std::vector<uint8_t> b;
    void w16(int v) { b.push_back(uint8_t(v & 0xFF)); b.push_back(uint8_t((v >> 8) & 0xFF)); }
    void w32(int64_t v) { w16(int(v & 0xFFFF)); w16(int((v >> 16) & 0xFFFF)); }
};

struct Reader {
    const std::vector<uint8_t>& b;
    size_t p = 0;
    bool bad = false;
    int r16() {
        if (p + 2 > b.size()) { bad = true; p = b.size(); return 0; }
        const int v = int16_t(b[p] | (b[p + 1] << 8)); p += 2; return v;
    }
    int32_t r32() { const int lo = r16() & 0xFFFF; const int hi = r16() & 0xFFFF; return int32_t(uint32_t(lo) | (uint32_t(hi) << 16)); }
};

} // namespace

bool SaveGame::canSave(const Play& p) {                                         // 1010:c3d4
    if (p.state_ == GameState::Map || p.showing() || p.zone_ < 0) return false;
    if (p.won_ != 0 || p.over_ != 0) return false;
    if (p.health96_ >= 100 && p.health98_ >= 3) return false;
    return true;
}

// 1010:2108: one zone's state. `full` (the cell visited) adds the tiles, the
// monsters and the actions.
static void writeZoneState(Writer& w, const GameData& d, int z, bool full,
                           const ZoneState& s, const std::vector<Hotspot>& hs) {
    const Zone& zn = d.zones[z];
    if (full) {
        w.w16(s.counter); w.w16(s.dice); w.w16(s.doorX); w.w16(s.doorY);
        // 1010:2189: `width` rows of `height` x 3 words (the same for the game's
        // square zones), rows 18 x 3 words apart.
        for (int row = 0; row < zn.width && row < 18; ++row)
            for (int i = 0; i < zn.height * 3 && i < 18 * 3; ++i) w.w16(s.grid[size_t(row) * 18 * 3 + size_t(i)]);
    }
    w.w16(s.visited ? 1 : 0);
    w.w16(int(hs.size()));
    for (const Hotspot& h : hs) { w.w16(h.enabled); w.w16(h.arg); }
    if (full) {
        w.w16(int(s.mon.size()));
        for (const MonsterState& m : s.mon) {
            const int16_t f[16] = {m.character, m.x, m.y, m.hits, m.on, m.chase, m.sx, m.sy, m.count, m.placed,
                                   m.flee, m.unused1a, m.sdx, m.sdy, m.shot, m.anim};
            for (int16_t v : f) w.w16(v);
        }
        w.w16(int(s.actionOff.size()));
        for (uint8_t off : s.actionOff) w.w16(off);
    }
}

// 1020:0a22: zone, flag, its state, then every room behind one of its doors.
static void writeZone(Writer& w, const GameData& d, const HotspotState& hot, const std::vector<ZoneState>& zs,
                      int z, bool full, int depth) {
    if (z < 0 || z >= int(d.zones.size()) || depth > 32) return;
    w.w16(z); w.w16(full ? 1 : 0);
    const auto& hs = hot[z];
    writeZoneState(w, d, z, full, zs[z], hs);
    for (const Hotspot& h : hs)
        if (int(h.type) == kHsDoorIn && h.arg >= 0) writeZone(w, d, hot, zs, h.arg, full, depth + 1);
}

std::vector<uint8_t> SaveGame::save(const Play& p, int64_t now) {               // 1010:c5d8
    const GameData& d = p.data_;
    const World& wd = p.world_;
    Writer w;
    w.b.insert(w.b.end(), kMagic, kMagic + 9);
    w.w32(int32_t(wd.seed));                                                    // doc +0x1ac
    w.w16(int(wd.chain.size()));                                                // doc +0x13a, +0x136
    for (int id : wd.chain) w.w16(id);
    for (int i = 0; i < 100; ++i) {                                             // doc +0x394, 22 bytes a cell
        const WorldCell& c = wd.cells[i];
        const CellState& cs = p.cells_[i];
        w.w16(cs.visited); w.w16(cs.used); w.w16(cs.solved);
        w.w16(c.zone); w.w16(c.step); w.w16(c.needsItem); w.w16(c.givesItem); w.w16(c.npc);
        w.w16(c.type);
    }
    for (int y = 0; y < 10; ++y)
        for (int x = 0; x < 10; ++x) {
            const WorldCell& c = wd.cells[y * 10 + x];
            if (c.zone < 0) continue;
            w.w16(y); w.w16(x);
            writeZone(w, d, wd.hotspots, p.zs_, c.zone, p.cells_[y * 10 + x].visited, 0);
        }
    w.w16(-1); w.w16(-1);
    w.w16(int(p.inv_.size()));                                                  // doc +0x80
    for (int t : p.inv_) w.w16(t);                                              // 1020:11f2: the tile's number
    w.w16(p.zone_);                                                             // 1010:bb18
    w.w16(p.mapX_); w.w16(p.mapY_);                                             // doc +0xc28 / +0xc2a
    w.w16(p.weapon_);                                                           // index of doc +0xc2e, or -1
    w.w16(p.hx_ * 32); w.w16(p.hy_ * 32);                                       // doc +0x10a2 / +0x10a4
    w.w16(p.health96_); w.w16(p.health98_); w.w16(p.difficulty);                // doc +0x1096 / 98 / 9a
    // 1010:ca11: difftime(start, now), so minus the seconds played. Loading sets
    // start = now - that (1010:d422), which puts the start ahead by the time
    // already played; the score's fabs() then counts down from there. Kept as is.
    // time_t is 32 bits; the difference goes through a double and comes back as
    // its low 32 bits (1008:8330).
    w.w32(int64_t(int32_t(p.startTime)) - int64_t(int32_t(now)));
    w.w16(wd.par);                                                              // doc +0x48
    int16_t sum = 0;
    for (int16_t v : p.schwing_) sum = int16_t(sum + v);
    w.w16(int(p.schwing_.size())); w.w16(sum);                                  // doc +0x172, the sum of +0x16a
    return w.b;
}

// 1020:0af0 / 1010:2108's reader: as written above.
static bool readZone(Reader& r, const GameData& d, World& w, std::vector<ZoneState>& zs,
                     std::vector<int>& saved, int depth) {
    const int z = r.r16();
    const bool full = r.r16() != 0;
    if (r.bad || z < 0 || z >= int(d.zones.size()) || depth > 32) return false;
    const Zone& zn = d.zones[z];
    ZoneState& s = zs[z];
    saved[z] = full ? 2 : std::max(saved[z], 1);
    if (full) {
        s.counter = int16_t(r.r16()); s.dice = int16_t(r.r16()); s.doorX = r.r16(); s.doorY = r.r16();
        for (int row = 0; row < zn.width && row < 18; ++row)
            for (int i = 0; i < zn.height * 3 && i < 18 * 3; ++i) s.grid[size_t(row) * 18 * 3 + size_t(i)] = uint16_t(r.r16());
    }
    s.visited = r.r16() != 0;
    const int nh = r.r16();
    auto& hs = w.hotspots[z];
    for (int i = 0; i < nh; ++i) {
        const int en = r.r16(), arg = r.r16();
        if (i < int(hs.size())) { hs[i].enabled = uint16_t(en); hs[i].arg = int16_t(arg); }
    }
    if (full) {
        const int nm = r.r16();
        if (nm < 0 || nm > 1000) return false;
        s.mon.assign(size_t(nm), MonsterState{});
        for (MonsterState& m : s.mon) {
            int16_t* f[16] = {&m.character, &m.x, &m.y, &m.hits, &m.on, &m.chase, &m.sx, &m.sy, &m.count, &m.placed,
                              &m.flee, &m.unused1a, &m.sdx, &m.sdy, &m.shot, &m.anim};
            for (int16_t* v : f) *v = int16_t(r.r16());
        }
        const int na = r.r16();
        if (na < 0 || na > 1000) return false;
        s.actionOff.assign(size_t(na), 0);
        for (auto& a : s.actionOff) a = uint8_t(r.r16() != 0);
    }
    for (const Hotspot& h : std::vector<Hotspot>(hs))
        if (int(h.type) == kHsDoorIn && h.arg >= 0 && !readZone(r, d, w, zs, saved, depth + 1)) return false;
    return !r.bad;
}

std::unique_ptr<Play> SaveGame::load(const GameData& d, const std::vector<uint8_t>& file, int64_t now,
                                     std::string& error) {                       // 1010:cb72
    if (file.size() < 9 || std::memcmp(file.data(), kMagic, 9) != 0) {
        error = d.exeString(0xe008);                                           // "This file is not a ... Saved World!"
        if (error.empty()) error = "This file is not a Desktop Adventures saved world.";
        return nullptr;
    }
    Reader r{file, 9};
    World w;
    w.seed = uint32_t(r.r32());
    const int n = r.r16();
    if (n < 0 || n > 200) { error = "The saved world's puzzle list is damaged."; return nullptr; }
    for (int i = 0; i < n; ++i) w.chain.push_back(r.r16());
    if (!w.chain.empty()) {
        w.goal = w.chain.back();                                                // doc +0x10d2 (1010:cf35)
        for (const Puzzle& pz : d.puzzles) if (pz.id == w.goal) { w.goalItem = pz.item; break; }
    }
    std::array<CellState, 100> cells{};
    for (int i = 0; i < 100; ++i) {
        cells[i].visited = r.r16() != 0; cells[i].used = r.r16() != 0; cells[i].solved = r.r16() != 0;
        WorldCell& c = w.cells[i];
        c.zone = int16_t(r.r16()); c.step = int16_t(r.r16()); c.needsItem = int16_t(r.r16());
        c.givesItem = int16_t(r.r16()); c.npc = int16_t(r.r16()); c.type = int16_t(r.r16());
        if (c.zone >= int(d.zones.size())) { error = "The saved world names a screen this game doesn't have."; return nullptr; }
    }
    for (auto& z : d.zones) w.hotspots.push_back(z.hotspots);
    std::vector<ZoneState> zs(d.zones.size());
    std::vector<int> saved(d.zones.size(), 0);       // 1 hotspots and visited, 2 the full record
    for (;;) {
        const int y = r.r16(), x = r.r16();
        if (r.bad) { error = "The saved world ends too early."; return nullptr; }
        if (y < 0 || x < 0) break;
        if (!readZone(r, d, w, zs, saved, 0)) { error = "A saved screen is damaged."; return nullptr; }
    }
    const int ni = r.r16();
    std::vector<int> inv;
    for (int i = 0; i < ni; ++i) inv.push_back(r.r16());
    const int zone = r.r16(), mx = r.r16(), my = r.r16(), weapon = r.r16();
    const int hxp = r.r16(), hyp = r.r16();
    const int dmg = r.r16(), level = r.r16(), diff = r.r16();
    const int32_t played = r.r32();
    w.par = r.r16();
    const int count = r.r16(), sum = r.r16();
    if (r.bad || zone < 0 || zone >= int(d.zones.size())) { error = "The saved world ends too early."; return nullptr; }

    // 1010:d533: unvisited screens get their items drawn, as a new world does.
    for (int i = 0; i < 100; ++i)
        if (w.cells[i].zone >= 0 && !cells[i].visited) placeHotspotTiles(d, w, w.cells[i].zone);
    w.ok = true;

    auto p = std::make_unique<Play>(d, w);
    for (size_t z = 0; z < zs.size(); ++z) {
        if (!saved[z]) continue;
        ZoneState& dst = p->zs_[z];
        const ZoneState& src = zs[z];
        dst.visited = src.visited;
        if (saved[z] < 2) continue;                     // no tiles, monsters or actions in this record
        dst.counter = src.counter; dst.dice = src.dice; dst.doorX = src.doorX; dst.doorY = src.doorY;
        const int rows = std::min<int>(d.zones[z].width, 18), cols = std::min<int>(d.zones[z].height * 3, 18 * 3);
        for (int row = 0; row < rows; ++row)
            std::copy(src.grid.begin() + row * 54, src.grid.begin() + row * 54 + cols, dst.grid.begin() + row * 54);
        dst.mon = src.mon;
        dst.actionOff = src.actionOff;
    }
    p->cells_ = cells;
    p->inv_ = inv;
    p->zone_ = zone; p->mapX_ = mx; p->mapY_ = my;
    p->weapon_ = weapon;
    p->hx_ = hxp / 32; p->hy_ = hyp / 32;
    p->health96_ = dmg; p->health98_ = level; p->difficulty = diff;
    p->startTime = int32_t(uint32_t(int32_t(now)) - uint32_t(played));         // 1010:d411, 32-bit time_t
    p->schwing_.clear();
    if (count > 0 && sum > 0) p->schwing_.assign(size_t(count), int16_t(sum / count));   // 1010:d484
    p->state_ = GameState::Standing;
    p->sub_ = 0; p->over_ = 0; p->won_ = 0;
    p->heroHidden_ = false;
    p->fdx_ = p->fdy_ = 0;
    p->setFrame(0);
    p->camera();
    p->sound(14);                                                               // 1020:0ed0: FLOURISH
    p->enterPending_ = true;                                                    // state 11: enter on the first tick
    return p;
}

} // namespace da
