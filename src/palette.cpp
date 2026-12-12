// DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
#include "palette.h"
#include <fstream>
#include <utility>
#include <vector>

namespace da {

static uint16_t rd16(const std::vector<uint8_t>& d, size_t p) { return p + 1 < d.size() ? uint16_t(d[p] | (d[p + 1] << 8)) : 0; }
static uint32_t rd32(const std::vector<uint8_t>& d, size_t p) { return p + 3 < d.size() ? uint32_t(rd16(d, p) | (uint32_t(rd16(d, p + 2)) << 16)) : 0; }

bool loadPaletteFromExe(const std::string& exePath, Palette& out, std::string& error) {
    std::ifstream f(exePath, std::ios::binary);
    if (!f) { error = "Cannot open " + exePath; return false; }
    std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (d.size() < 0x40 || d[0] != 'M' || d[1] != 'Z') { error = "Not an executable: " + exePath; return false; }
    uint32_t ne = rd32(d, 0x3C);
    if (ne + 0x40 > d.size() || d[ne] != 'N' || d[ne + 1] != 'E') { error = "Not a 16-bit Windows (NE) executable"; return false; }

    uint16_t autoSeg   = rd16(d, ne + 0x0E);       // 1-based index of the automatic data segment
    uint16_t segCount  = rd16(d, ne + 0x1C);
    uint16_t segTable  = rd16(d, ne + 0x22);
    uint16_t alignShift = rd16(d, ne + 0x32);
    if (autoSeg == 0 || autoSeg > segCount) { error = "No data segment found"; return false; }

    size_t entry = ne + segTable + (autoSeg - 1) * 8;
    size_t segOffset = size_t(rd16(d, entry)) << alignShift;
    size_t pal = segOffset + 0x16;
    if (pal + 1024 > d.size()) { error = "Palette lies outside the file"; return false; }

    for (int i = 0; i < 256; ++i) {
        out[i].b = d[pal + i * 4 + 0];
        out[i].g = d[pal + i * 4 + 1];
        out[i].r = d[pal + i * 4 + 2];
    }
    // Sanity check: the original palette has a bright yellow-orange title gradient and is far from uniform.
    int distinct = 0;
    for (int i = 1; i < 256; ++i) if (out[i].r != out[i - 1].r || out[i].g != out[i - 1].g || out[i].b != out[i - 1].b) ++distinct;
    if (distinct < 100) { error = "Palette data does not look right (wrong executable version?)"; return false; }
    return true;
}

void cyclePalette(const Palette& base, uint32_t calls, Palette& out) {      // 1018:8e40
    out = base;
    auto up = [&](int first, int n, uint32_t steps) {                       // new[i + 1] = old[i], new[first] = old[last]
        const uint32_t s = steps % uint32_t(n);
        for (int i = 0; i < n; ++i) out[first + int((uint32_t(i) + s) % uint32_t(n))] = base[first + i];
    };
    up(160, 8, calls);
    up(224, 5, calls);
    up(229, 9, calls);
    const uint32_t odd = calls / 2;                                         // view +0x50: calls made on odd counts
    const uint32_t s = odd % 6;                                             // 238-243: new[i] = old[i + 1]
    for (int i = 0; i < 6; ++i) out[238 + i] = base[238 + int((uint32_t(i) + s) % 6)];
    if (odd & 1) std::swap(out[244], out[245]);
}

} // namespace da
