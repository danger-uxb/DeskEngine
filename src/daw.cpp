// DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
#include "daw.h"
#include <vector>
#include <fstream>
#include <cstring>
#include <map>

namespace da {
namespace {

struct Reader {
    const std::vector<uint8_t>& d;
    size_t p = 0;
    bool ok = true;
    explicit Reader(const std::vector<uint8_t>& data) : d(data) {}
    bool need(size_t n) { if (p + n > d.size()) ok = false; return ok; }
    uint8_t u8() { if (!need(1)) return 0; return d[p++]; }
    uint16_t u16() { if (!need(2)) return 0; uint16_t v = d[p] | (d[p + 1] << 8); p += 2; return v; }
    int16_t s16() { return static_cast<int16_t>(u16()); }
    uint32_t u32() { if (!need(4)) return 0; uint32_t v = d[p] | (d[p+1] << 8) | (d[p+2] << 16) | (uint32_t(d[p+3]) << 24); p += 4; return v; }
    std::string tag() { if (!need(4)) return {}; std::string s(reinterpret_cast<const char*>(&d[p]), 4); p += 4; return s; }
    std::string fixed(size_t n) {
        if (!need(n)) return {};
        std::string s(reinterpret_cast<const char*>(&d[p]), n); p += n;
        auto z = s.find('\0'); if (z != std::string::npos) s.resize(z);
        return s;
    }
    std::string lenString() { uint16_t n = u16(); if (!need(n)) return {}; std::string s(reinterpret_cast<const char*>(&d[p]), n); p += n; return s; }
};

} // namespace

bool GameData::load(const std::string& path, std::string& error) {
    std::ifstream f(path, std::ios::binary);
    if (!f) { error = "Cannot open " + path; return false; }
    std::vector<uint8_t> buf((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    Reader r(buf);

    std::map<uint16_t, std::string> zoneNames;
    std::map<uint16_t, std::map<uint16_t, std::string>> actionNames;
    std::vector<std::string> puzzleNames;

    while (r.ok) {
        std::string tag = r.tag();
        if (!r.ok) break;
        if (tag == "ENDF") break;
        if (tag == "VERS") { version = r.u32(); continue; }
        uint32_t size = r.u32();
        size_t start = r.p, end = start + size;
        if (end > buf.size()) { error = "Section " + tag + " runs past end of file"; return false; }

        if (tag == "STUP") {
            startupImage.assign(buf.begin() + start, buf.begin() + end);
        } else if (tag == "SNDS") {
            int16_t count = -r.s16();          // stored negated
            for (int i = 0; i < count && r.p < end; ++i) sounds.push_back(r.lenString());
        } else if (tag == "TILE") {
            size_t n = size / (4 + kTilePixels);
            tiles.resize(n);
            for (size_t i = 0; i < n; ++i) {
                tiles[i].flags = r.u32();
                std::memcpy(tiles[i].pixels.data(), &buf[r.p], kTilePixels);
                r.p += kTilePixels;
            }
        } else if (tag == "ZONE") {
            uint16_t count = r.u16();
            zones.resize(count);
            for (uint16_t i = 0; i < count; ++i) {
                size_t zs = r.p;
                if (r.tag() != "IZON") { error = "Bad zone record"; return false; }
                uint32_t zsize = r.u32();
                Zone& z = zones[i];
                z.id = i;
                z.width = r.u16(); z.height = r.u16();
                z.type = static_cast<ZoneType>(r.u16());
                r.u16();                                   // padding / unused
                z.cells.resize(size_t(z.width) * z.height * 3);
                for (auto& c : z.cells) c = r.u16();
                r.p = zs + zsize;
            }
        } else if (tag == "ZAUX" || tag == "ZAX2" || tag == "ZAX3" || tag == "ZAX4") {
            for (auto& z : zones) {
                size_t rs = r.p;
                r.tag();
                uint32_t rsize = r.u32();
                if (tag == "ZAUX") {
                    z.auxFlag = r.u16();
                    uint16_t nm = r.u16();
                    for (int k = 0; k < nm; ++k) { Monster m; m.character = r.u16(); m.x = r.u16(); m.y = r.u16(); z.monsters.push_back(m); }
                    uint16_t na = r.u16();
                    for (int k = 0; k < na; ++k) z.accepts.push_back(r.u16());
                    r.p = rs + rsize;
                } else if (tag == "ZAX2") {
                    uint16_t n = r.u16();
                    for (int k = 0; k < n; ++k) z.provides.push_back(r.u16());
                    r.p = rs + rsize;
                } else if (tag == "ZAX3") {
                    uint16_t n = r.u16();
                    for (int k = 0; k < n; ++k) z.npcs.push_back(r.u16());
                    r.p = rs + rsize;
                } else {
                    r.p = rs + 8 + rsize;                  // ZAX4: size excludes header; ignored by the original
                }
            }
        } else if (tag == "HTSP") {
            while (r.p < end) {
                uint16_t zi = r.u16();
                if (zi == 0xFFFF) break;
                uint16_t n = r.u16();
                for (int k = 0; k < n; ++k) {
                    Hotspot h; h.type = r.u32(); h.x = r.u16(); h.y = r.u16(); h.enabled = r.u16(); h.arg = r.s16();
                    // As the original's reader (1010:151e) sets them up, not as stored:
                    // the slots the generator fills start switched off, and types
                    // that aren't listed lose their stored argument.
                    switch (h.type) {
                        case 0: case 1: case 2: case 5: h.enabled = 0; break;
                        case 3: case 4: case 6: case 7: case 8: case 9: case 12: h.enabled = 1; break;
                        default: h.enabled = 1; h.arg = -1; break;
                    }
                    if (zi < zones.size()) zones[zi].hotspots.push_back(h);
                }
            }
        } else if (tag == "ACTN") {
            auto readOps = [&](std::vector<Op>& out) {
                uint16_t n = r.u16();
                for (int k = 0; k < n; ++k) {
                    Op o; o.opcode = r.u16();
                    for (auto& a : o.args) a = r.s16();
                    o.text = r.lenString();
                    out.push_back(std::move(o));
                }
            };
            while (r.p < end) {
                uint16_t zi = r.u16();
                if (zi == 0xFFFF) break;
                uint16_t n = r.u16();
                for (int k = 0; k < n; ++k) {
                    r.tag(); r.u32();                      // "IACT" + unused size
                    Action a;
                    readOps(a.conditions);
                    readOps(a.instructions);
                    if (zi < zones.size()) zones[zi].actions.push_back(std::move(a));
                }
            }
        } else if (tag == "PUZ2") {
            while (r.p < end) {
                uint16_t idx = r.u16();
                if (idx == 0xFFFF) break;
                r.tag();
                uint32_t psize = r.u32();
                size_t ps = r.p;
                Puzzle pz; pz.id = idx;
                pz.type = static_cast<PuzzleType>(static_cast<int32_t>(r.u32()));
                pz.itemClass = r.u32();
                pz.editorField = r.u16();
                for (auto& s : pz.strings) s = r.lenString();
                pz.item = r.u16();
                r.p = ps + psize;
                if (puzzles.size() <= idx) puzzles.resize(idx + 1);
                puzzles[idx] = std::move(pz);
            }
        } else if (tag == "CHAR") {
            while (r.p < end) {
                uint16_t idx = r.u16();
                if (idx == 0xFFFF) break;
                r.tag();
                uint32_t csize = r.u32();
                size_t cs = r.p;
                Character c; c.id = idx;
                c.name = r.fixed(16);
                c.raw.assign(buf.begin() + r.p, buf.begin() + cs + csize);
                c.frames.fill(-1);
                if (c.raw.size() >= 52) {                     // 1010:069c
                    auto w = [&](size_t o) { return uint16_t(c.raw[o] | (c.raw[o + 1] << 8)); };
                    c.kind = w(0); c.movement = w(2);
                    for (int i = 0; i < 24; ++i) c.frames[i] = int16_t(w(4 + 2 * i));
                }
                r.p = cs + csize;
                if (characters.size() <= idx) characters.resize(idx + 1);
                characters[idx] = std::move(c);
            }
        } else if (tag == "CHWP") {
            while (r.p < end) {
                uint16_t idx = r.u16();
                if (idx == 0xFFFF) break;
                int16_t a = r.s16(), b = r.s16();
                if (idx < characters.size()) { characters[idx].weaponOrSound = a; characters[idx].health = b; }
            }
        } else if (tag == "CAUX") {
            while (r.p < end) {
                uint16_t idx = r.u16();
                if (idx == 0xFFFF) break;
                int16_t a = r.s16();
                if (idx < characters.size()) characters[idx].damage = a;
            }
        } else if (tag == "TNAM") {
            while (r.p < end) {
                uint16_t t = r.u16();
                if (t == 0xFFFF) break;
                std::string n = r.fixed(16);
                if (t < tiles.size()) tiles[t].name = n;
            }
        } else if (tag == "ZNAM") {
            while (r.p < end) {
                uint16_t z = r.u16();
                if (z == 0xFFFF) break;
                zoneNames[z] = r.fixed(16);
            }
        } else if (tag == "PNAM") {
            uint16_t n = r.u16();
            for (int i = 0; i < n; ++i) puzzleNames.push_back(r.fixed(16));
        } else if (tag == "ANAM") {
            while (r.p < end) {
                uint16_t z = r.u16();
                if (z == 0xFFFF) break;
                while (true) {
                    uint16_t a = r.u16();
                    if (a == 0xFFFF || !r.ok) break;
                    actionNames[z][a] = r.fixed(16);
                }
            }
        }
        r.p = end;
    }
    if (zones.empty() || tiles.empty()) { error = "File does not look like a Desktop Adventures data file"; return false; }

    for (auto& z : zones) {
        auto it = zoneNames.find(z.id); if (it != zoneNames.end()) z.name = it->second;
        auto an = actionNames.find(z.id);
        if (an != actionNames.end())
            for (size_t k = 0; k < z.actions.size(); ++k) {
                auto n = an->second.find(uint16_t(k)); if (n != an->second.end()) z.actions[k].name = n->second;
            }
    }
    for (size_t i = 0; i < puzzles.size() && i < puzzleNames.size(); ++i) puzzles[i].name = puzzleNames[i];
    return true;
}

// String table of the NE executable: resource type 0x8006 (RT_STRING), one
// resource per block of 16 strings, block id = (string id >> 4) + 1; each string
// is a length byte and that many characters.
bool GameData::loadExeStrings(const std::string& exePath, std::string& error) {
    std::ifstream f(exePath, std::ios::binary);
    if (!f) { error = "Cannot open " + exePath; return false; }
    std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    auto r16 = [&](size_t p) -> uint32_t { return p + 1 < d.size() ? uint32_t(d[p] | (d[p + 1] << 8)) : 0; };
    if (d.size() < 0x40 || d[0] != 'M' || d[1] != 'Z') { error = "Not an executable"; return false; }
    const size_t ne = r16(0x3C) | (r16(0x3E) << 16);
    if (ne + 0x40 > d.size() || d[ne] != 'N' || d[ne + 1] != 'E') { error = "Not a 16-bit Windows (NE) executable"; return false; }
    size_t p = ne + r16(ne + 0x24);
    const uint32_t shift = r16(p); p += 2;
    for (int guard = 0; guard < 64 && p + 8 <= d.size(); ++guard) {
        const uint32_t type = r16(p);
        if (type == 0) break;
        const uint32_t count = r16(p + 2); p += 8;
        for (uint32_t i = 0; i < count && p + 12 <= d.size(); ++i, p += 12) {
            if (type != 0x8006) continue;
            const size_t off = size_t(r16(p)) << shift, len = size_t(r16(p + 2)) << shift;
            const int block = int(r16(p + 6) & 0x7FFF);
            size_t q = off;
            for (int k = 0; k < 16 && q < off + len && q < d.size(); ++k) {
                const size_t n = d[q];
                if (n && q + 1 + n <= d.size())
                    exeStrings[((block - 1) << 4) | k] = std::string(reinterpret_cast<const char*>(&d[q + 1]), n);
                q += 1 + n;
            }
        }
    }
    // The hidden joke's line isn't in the string table: it sits in code segment 4
    // (1018) at 0x9702, where 1018:4054 pushes it. Kept under id 0x9702.
    const size_t segTab = ne + r16(ne + 0x22), nSeg = r16(ne + 0x1C), segShift = r16(ne + 0x32);
    if (nSeg >= 4 && segTab + 32 <= d.size()) {
        const size_t q = (size_t(r16(segTab + 24)) << segShift) + 0x9702;
        std::string t;
        for (size_t k = q; k < d.size() && k < q + 80 && d[k] >= 0x20 && d[k] < 0x7F; ++k) t += char(d[k]);
        if (t.size() > 4) exeStrings[0x9702] = t;
    }
    if (exeStrings.empty()) { error = "No string table found"; return false; }
    return true;
}

// RT_GROUP_CURSOR (0x800c) names an RT_CURSOR (0x8001) for each id. Windows 3.x
// cursor data: hot spot (2 words), BITMAPINFOHEADER, 2 colours, then the XOR and
// AND masks, each bottom-up, 1 bit a pixel. Inverting pixels (AND 1, XOR 1) are
// drawn black.
bool GameData::loadExeCursors(const std::string& exePath) {
    std::ifstream f(exePath, std::ios::binary);
    if (!f) return false;
    std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    auto r16 = [&](size_t p) -> uint32_t { return p + 1 < d.size() ? uint32_t(d[p] | (d[p + 1] << 8)) : 0; };
    auto r32 = [&](size_t p) -> uint32_t { return r16(p) | (r16(p + 2) << 16); };
    if (d.size() < 0x40 || d[0] != 'M' || d[1] != 'Z') return false;
    const size_t ne = r32(0x3C);
    if (ne + 0x40 > d.size() || d[ne] != 'N' || d[ne + 1] != 'E') return false;
    size_t p = ne + r16(ne + 0x24);
    const uint32_t shift = r16(p); p += 2;
    std::map<std::pair<uint32_t, uint32_t>, std::pair<size_t, size_t>> res;
    for (int guard = 0; guard < 64 && p + 8 <= d.size(); ++guard) {
        const uint32_t type = r16(p);
        if (type == 0) break;
        const uint32_t count = r16(p + 2); p += 8;
        std::string tname;                                                      // a named type, such as WAVE
        if (!(type & 0x8000)) {
            const size_t q = ne + r16(ne + 0x24) + type;
            if (q < d.size() && q + 1 + d[q] <= d.size()) tname.assign(reinterpret_cast<const char*>(&d[q + 1]), d[q]);
        }
        for (uint32_t i = 0; i < count && p + 12 <= d.size(); ++i, p += 12) {
            const size_t off = size_t(r16(p)) << shift, len = size_t(r16(p + 2)) << shift;
            res[{type, r16(p + 6)}] = {off, len};
            if (tname == "WAVE" && (r16(p + 6) & 0x8000) && off + len <= d.size())
                exeWaves[int(r16(p + 6) & 0x7FFF)] = std::vector<uint8_t>(d.begin() + long(off), d.begin() + long(off + len));
        }
    }
    for (const auto& [key, loc] : res) {
        if (key.first != 0x800C) continue;
        const size_t g = loc.first;
        if (g + 6 + 14 > d.size() || r16(g + 4) < 1) continue;
        auto it = res.find({0x8001u, r16(g + 6 + 12) | 0x8000u});
        if (it == res.end()) continue;
        const size_t c = it->second.first;
        if (c + 4 + 40 > d.size() || r32(c + 4) != 40) continue;
        const int w = int(r32(c + 8)), h = int(r32(c + 12)) / 2;
        if (w <= 0 || w > 64 || h <= 0 || h > 64 || r16(c + 18) != 1) continue;
        const size_t stride = size_t((w + 31) / 32) * 4, xorBits = c + 4 + 40 + 8, andBits = xorBits + stride * h;
        if (andBits + stride * h > d.size()) continue;
        Cursor cur; cur.hotX = int(r16(c)); cur.hotY = int(r16(c + 2)); cur.w = w; cur.h = h;
        cur.argb.assign(size_t(w) * h, 0);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const size_t row = size_t(h - 1 - y) * stride;
                const bool a = (d[andBits + row + x / 8] >> (7 - x % 8)) & 1, b = (d[xorBits + row + x / 8] >> (7 - x % 8)) & 1;
                cur.argb[size_t(y) * w + x] = a && !b ? 0u : (!a && b ? 0xFFFFFFFFu : 0xFF000000u);
            }
        exeCursors[int(key.second & 0x7FFF)] = std::move(cur);
    }
    return !exeCursors.empty();
}

std::string GameData::exeString(int id) const {
    auto it = exeStrings.find(id);
    return it == exeStrings.end() ? std::string() : it->second;
}

} // namespace da
