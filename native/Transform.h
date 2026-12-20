#pragma once
#include "Common.h"
#include <emmintrin.h>
#include <xmmintrin.h>

// The first address is the logical top row; a decoded bottom-up buffer has a negative stride.
// All fast paths write directly into the destination; callers can point output at a shared slot.
inline HRESULT fitFrame(const BYTE* input, int w, int h, int stride, bool rgba, int rot, bool mirror,
                        uint32_t* output, int ow, int oh) {
    if (!input || !output || w <= 0 || h <= 0 || w > 16384 || h > 16384 ||
        !validRotation(rot) || std::abs(static_cast<long long>(stride)) < 4ll*w) return E_INVALIDARG;
    constexpr uint32_t black = 0xff000000u;
    if (w == ow && h == oh && rot == 0 && !mirror && !rgba) {
        if (stride == w * 4) {
            std::memcpy(output, input, size_t(w) * h * 4);
        } else {
            for (int y = 0; y < h; ++y) std::memcpy(output + size_t(y)*w, input + ptrdiff_t(y)*stride, size_t(w)*4);
        }
        return S_OK;
    }
    const bool swapped = rot == 90 || rot == 270;
    const int rw = swapped ? h : w, rh = swapped ? w : h;
    const int dw = std::max(1, std::min(ow, oh*rw/rh));
    const int dh = std::max(1, std::min(oh, ow*rh/rw));
    const int left = (ow-dw)/2, top = (oh-dh)/2;
    auto clearBars = [&]() {
        if (top > 0) std::fill_n(output, size_t(top)*ow, black);
        if (top + dh < oh) std::fill_n(output + size_t(top + dh)*ow, size_t(oh - top - dh)*ow, black);
        const int right = ow - left - dw;
        if (left > 0 || right > 0) {
            for (int dy = 0; dy < dh; ++dy) {
                auto row = output + size_t(dy + top)*ow;
                if (left > 0) std::fill_n(row, left, black);
                if (right > 0) std::fill_n(row + left + dw, right, black);
            }
        }
    };
    clearBars();

    // Media Foundation scales a source to fit the output bounds before RGB32 readback, so
    // most file/device frames land here with dw==w and dh==h: letterboxing only.
    if (rot == 0 && !rgba && dw == w && dh == h) {
        for (int dy = 0; dy < dh; ++dy) {
            const BYTE* src = input + ptrdiff_t(dy)*stride;
            auto dst = output + size_t(dy + top)*ow + left;
            if (!mirror) {
                std::memcpy(dst, src, size_t(w)*4);
            } else {
                for (int dx = 0; dx < dw; ++dx) {
                    uint32_t v;
                    std::memcpy(&v, src + size_t(w - 1 - dx)*4, 4);
                    dst[dx] = v | black;
                }
            }
        }
        return S_OK;
    }

    std::array<int,3840> xs;
    if (dw > int(xs.size())) return E_INVALIDARG;
    for (int dx = 0; dx < dw; ++dx) {
        const int px = mirror ? dw-1-dx : dx;
        xs[dx] = ((2*px+1)*rw)/(2*dw);
    }
    auto pack = [&](const BYTE* p) -> uint32_t {
        return rgba ? (black | (uint32_t(p[0]) << 16) | (uint32_t(p[1]) << 8) | p[2])
                    : (black | (uint32_t(p[2]) << 16) | (uint32_t(p[1]) << 8) | p[0]);
    };

    // Browser frames arrive as output-sized RGBA. Swap R/B to BGRA with SSE2; the scalar
    // path below handles rotation, mirror, scaling and unaligned strides.
    if (rot == 0 && rgba && dw == w && dh == h && !mirror && (stride & 3) == 0) {
        const __m128i lowMask = _mm_set1_epi32(0x000000ff);
        const __m128i midMask = _mm_set1_epi32(0x0000ff00);
        const __m128i highMask = _mm_set1_epi32(0x00ff0000);
        const __m128i opaque = _mm_set1_epi32(0xff000000u);
        for (int dy = 0; dy < dh; ++dy) {
            const BYTE* src = input + ptrdiff_t(dy) * stride;
            uint32_t* dst = output + size_t(dy + top) * ow + left;
            int dx = 0;
            for (; dx + 4 <= dw; dx += 4) {
                const __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + size_t(dx) * 4));
                const __m128i r = _mm_slli_epi32(_mm_and_si128(v, lowMask), 16);
                const __m128i g = _mm_and_si128(v, midMask);
                const __m128i b = _mm_srli_epi32(_mm_and_si128(v, highMask), 16);
                _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + dx), _mm_or_si128(_mm_or_si128(r, g), _mm_or_si128(b, opaque)));
            }
            for (; dx < dw; ++dx) dst[dx] = pack(src + size_t(dx) * 4);
        }
        return S_OK;
    }

    if (rot == 0) {
        if ((stride & 3) == 0 && !rgba) {
            for (int dy = 0; dy < dh; ++dy) {
                const int y = ((2*dy+1)*rh)/(2*dh);
                const auto src = reinterpret_cast<const uint32_t*>(input + ptrdiff_t(y)*stride);
                auto dst = output + size_t(dy + top)*ow + left;
                for (int dx = 0; dx < dw; ++dx) dst[dx] = src[xs[dx]] | black;
            }
        } else if (rgba) {
            for (int dy = 0; dy < dh; ++dy) {
                const int y = ((2*dy+1)*rh)/(2*dh);
                auto dst = output + size_t(dy + top)*ow + left;
                if ((stride & 3) == 0) {
                    const auto src = reinterpret_cast<const uint32_t*>(input + ptrdiff_t(y)*stride);
                    for (int dx = 0; dx < dw; ++dx) {
                        const uint32_t v = src[xs[dx]];
                        dst[dx] = black | ((v & 0xffu) << 16) | (v & 0xff00u) | ((v >> 16) & 0xffu);
                    }
                } else {
                    for (int dx = 0; dx < dw; ++dx) dst[dx] = pack(input + ptrdiff_t(y)*stride + size_t(xs[dx])*4);
                }
            }
        } else {
            for (int dy = 0; dy < dh; ++dy) {
                const int y = ((2*dy+1)*rh)/(2*dh);
                auto dst = output + size_t(dy + top)*ow + left;
                for (int dx = 0; dx < dw; ++dx) dst[dx] = pack(input + ptrdiff_t(y)*stride + size_t(xs[dx])*4);
            }
        }
        return S_OK;
    }

    for (int dy = 0; dy < dh; ++dy) {
        const int y = ((2*dy+1)*rh)/(2*dh);
        auto dst = output + size_t(dy + top)*ow + left;
        for (int dx = 0; dx < dw; ++dx) {
            const int x = xs[dx];
            int sx = x, sy = y;
            if (rot == 90) { sx = y; sy = h-1-x; }
            else if (rot == 180) { sx = w-1-x; sy = h-1-y; }
            else { sx = w-1-y; sy = x; } // 270
            dst[dx] = pack(input + ptrdiff_t(sy)*stride + size_t(sx)*4);
        }
    }
    return S_OK;
}
