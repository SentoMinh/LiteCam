#pragma once
#include "Common.h"

// The first address is the logical top row; a decoded bottom-up buffer has a negative stride.
inline HRESULT fitFrame(const BYTE* input, int w, int h, int stride, bool rgba, int rot, bool mirror,
                        uint32_t* output, int ow, int oh) {
    if (!input || !output || w <= 0 || h <= 0 || w > 16384 || h > 16384 ||
        !validRotation(rot) || std::abs(static_cast<long long>(stride)) < 4ll*w) return E_INVALIDARG;
    if (w == ow && h == oh && rot == 0 && !mirror && !rgba) {
        for (int y = 0; y < h; ++y) std::memcpy(output + y*w, input + ptrdiff_t(y)*stride, size_t(w)*4);
        return S_OK;
    }
    const bool swapped = rot == 90 || rot == 270;
    const int rw = swapped ? h : w, rh = swapped ? w : h;
    const int dw = std::max(1, std::min(ow, oh*rw/rh));
    const int dh = std::max(1, std::min(oh, ow*rh/rw));
    const int left = (ow-dw)/2, top = (oh-dh)/2;
    std::fill_n(output, ow*oh, 0xff000000u);
    std::array<int,3840> xs;
    if (dw > int(xs.size())) return E_INVALIDARG;
    for (int dx = 0; dx < dw; ++dx) {
        const int px = mirror ? dw-1-dx : dx;
        xs[dx] = ((2*px+1)*rw)/(2*dw);
    }
    for (int dy = 0; dy < dh; ++dy) {
        const int y = ((2*dy+1)*rh)/(2*dh);
        auto dst = output + (dy+top)*ow + left;
        for (int dx = 0; dx < dw; ++dx) {
            const int x = xs[dx];
            int sx = x, sy = y;
            if (rot == 90) { sx = y; sy = h-1-x; }
            else if (rot == 180) { sx = w-1-x; sy = h-1-y; }
            else if (rot == 270) { sx = w-1-y; sy = x; }
            const BYTE* p = input + ptrdiff_t(sy)*stride + sx*4;
            dst[dx] = 0xff000000u | (uint32_t(p[rgba ? 0 : 2]) << 16) | (uint32_t(p[1]) << 8) | p[rgba ? 2 : 0];
        }
    }
    return S_OK;
}
