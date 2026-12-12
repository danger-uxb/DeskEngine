// DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
#include "pixelscale.h"

namespace da {

namespace {

void scale2x(const std::vector<uint32_t>& in, int w, int h, std::vector<uint32_t>& out) {
    out.resize(size_t(w) * 2 * size_t(h) * 2);
    const int ow = w * 2;
    for (int y = 0; y < h; ++y) {
        const int ym = y > 0 ? y - 1 : y, yp = y < h - 1 ? y + 1 : y;
        for (int x = 0; x < w; ++x) {
            const int xm = x > 0 ? x - 1 : x, xp = x < w - 1 ? x + 1 : x;
            const uint32_t B = in[size_t(ym) * w + x], D = in[size_t(y) * w + xm], E = in[size_t(y) * w + x],
                           F = in[size_t(y) * w + xp], H = in[size_t(yp) * w + x];
            uint32_t e0 = E, e1 = E, e2 = E, e3 = E;
            if (B != H && D != F) {
                if (D == B) e0 = D;
                if (B == F) e1 = F;
                if (D == H) e2 = D;
                if (H == F) e3 = F;
            }
            uint32_t* o = &out[size_t(y) * 2 * ow + size_t(x) * 2];
            o[0] = e0; o[1] = e1; o[ow] = e2; o[ow + 1] = e3;
        }
    }
}

void scale3x(const std::vector<uint32_t>& in, int w, int h, std::vector<uint32_t>& out) {
    out.resize(size_t(w) * 3 * size_t(h) * 3);
    const int ow = w * 3;
    for (int y = 0; y < h; ++y) {
        const int ym = y > 0 ? y - 1 : y, yp = y < h - 1 ? y + 1 : y;
        for (int x = 0; x < w; ++x) {
            const int xm = x > 0 ? x - 1 : x, xp = x < w - 1 ? x + 1 : x;
            const uint32_t A = in[size_t(ym) * w + xm], B = in[size_t(ym) * w + x], C = in[size_t(ym) * w + xp],
                           D = in[size_t(y) * w + xm], E = in[size_t(y) * w + x], F = in[size_t(y) * w + xp],
                           G = in[size_t(yp) * w + xm], H = in[size_t(yp) * w + x], I = in[size_t(yp) * w + xp];
            uint32_t e[9] = {E, E, E, E, E, E, E, E, E};
            if (B != H && D != F) {
                e[0] = D == B ? D : E;
                e[1] = (D == B && E != C) || (B == F && E != A) ? B : E;
                e[2] = B == F ? F : E;
                e[3] = (D == B && E != G) || (D == H && E != A) ? D : E;
                e[5] = (B == F && E != I) || (H == F && E != C) ? F : E;
                e[6] = D == H ? D : E;
                e[7] = (D == H && E != I) || (H == F && E != G) ? H : E;
                e[8] = H == F ? F : E;
            }
            uint32_t* o = &out[size_t(y) * 3 * ow + size_t(x) * 3];
            for (int r = 0; r < 3; ++r)
                for (int c = 0; c < 3; ++c) o[size_t(r) * ow + c] = e[r * 3 + c];
        }
    }
}

} // namespace

void pixelScale(const std::vector<uint32_t>& in, int w, int h, int factor, std::vector<uint32_t>& out) {
    if (factor == 2) { scale2x(in, w, h, out); return; }
    if (factor == 3) { scale3x(in, w, h, out); return; }
    if (factor == 4) { std::vector<uint32_t> t; scale2x(in, w, h, t); scale2x(t, w * 2, h * 2, out); return; }
    out = in;
}

} // namespace da
