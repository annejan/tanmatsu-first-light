// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// The glow of one picture is added to the next (from Fold and Shatter): each tile gives and takes while it
// is in the core's own RAM, so no pass over the finished picture is needed. Three colours in one word:
// blue from bit 0, red from bit 11 and green from bit 21, 10 bits or more each. From there two shifts
// make a pixel. A cell's values stay at or under 62: more would not fit a pixel's 5 bits.
// New here: rays away from the sun, made on the small picture after the blur.
#include "demo.h"
#define GW (W / 4)
#define GH (H / 4)
#define SIX 0x07e1f83fu          // 6 bits of each colour
#define EIGHT 0x1fe7f8ffu        // 8 bits of each
static uint32_t *now, *last, *tmp; static int th_ = 9, gain_ = 16;
// now and last are read and written while the land's strips are made: internal RAM. The third is only for the
// blur's first pass: in internal RAM too while there is room (the rays swap it with last), else it would
// have to be PSRAM.
bool glow_init(void) { now = plat_fast(4 * GW * GH); last = plat_fast(4 * (GW + 1) * (GH + 1)); tmp = plat_fast(4 * (GW + 1) * (GH + 1)); return now && last && tmp; }
void glow_clear(void) { memset(last, 0, 4 * (GW + 1) * (GH + 1)); memset(now, 0, 4 * GW * GH); }
// A cut that comes out of white: the first picture after it gets this much light all over (0 to 62), as if the picture before it had been that bright.
void glow_fill(int v) { const uint32_t c = (uint32_t)(v < 0 ? 0 : v > 62 ? 62 : v) * (1u << 21 | 1u << 11 | 1u); for (int i = 0; i < (GW + 1) * (GH + 1); i++) last[i] = c; memset(now, 0, 4 * GW * GH); }
void glow_set(int threshold, int gain) { th_ = threshold < 0 ? 0 : threshold > 30 ? 30 : threshold; gain_ = gain < 0 ? 0 : gain > 16 ? 16 : gain; }
INLINE uint32_t bright(uint32_t c, int th) {  // what is over the threshold; green | red | blue, 0 to 31
    int r = (int)(c >> 11) - th, g = (int)(c >> 6 & 31) - th, b = (int)(c & 31) - th;
    return (uint32_t)(g > 0 ? g : 0) << 21 | (uint32_t)(r > 0 ? r : 0) << 11 | (uint32_t)(b > 0 ? b : 0);
}
INLINE uint32_t most62(uint32_t v) { uint32_t b = v & 0x3ff, r = v >> 11 & 0x3ff, g = v >> 21; return (g > 62 ? 62 : g) << 21 | (r > 62 ? 62 : r) << 11 | (b > 62 ? 62 : b); }
HOT void glow_tile(uint16_t* px, int sx, int sy, int x0, int y0, int w, int h) {
    const int th = th_;
    for (int y = 0; y < h; y += 4) for (int x = 0; x < w; x += 4) {
        uint16_t* p = px + y * sy + x * sx;
        now[((y0 + y) >> 2) * GW + ((x0 + x) >> 2)] = (bright(p[0], th) + bright(p[sy + 2 * sx], th) + bright(p[2 * sy + sx], th) + bright(p[3 * sy + 3 * sx], th)) >> 1 & SIX;  // to 62
        const uint32_t* l = last + ((y0 + y) >> 2) * (GW + 1) + ((x0 + x) >> 2);
        uint32_t a = l[0], b = l[1], c = l[GW + 1], d = l[GW + 2];
        if (!(a | b | c | d)) continue;
        for (int j = 0; j < 4; j++, p += sy) {  // each value to 62
            uint32_t m = (a * (4 - j) + c * j) >> 2 & EIGHT, n = (b * (4 - j) + d * j) >> 2 & EIGHT, v = m * 4, e = n - m;  // v: 0 to 248 each
            for (int i = 0; i < 4; i++, v += e) p[i * sx] = add565(p[i * sx], (v >> 3 & 0xf81f) | (v >> 18 & 0x07e0));
        }
    }
}
void glow_add(int x, int y, int r, int g, int b) {
    if ((unsigned)x >= W || (unsigned)y >= H) return;
    uint32_t* c = &now[(y >> 2) * GW + (x >> 2)]; *c = most62(*c + ((uint32_t)g << 21 | (uint32_t)r << 11 | (uint32_t)b));
}
static void edge(void) { for (int y = 0; y < GH; y++) last[y * (GW + 1) + GW] = last[y * (GW + 1) + GW - 1]; memcpy(last + GH * (GW + 1), last + (GH - 1) * (GW + 1), 4 * (GW + 1)); }
static volatile int next_; static int SX_, SY_, K_;
#define TAKE() __atomic_fetch_add(&next_, 1, __ATOMIC_RELAXED)
static void both(void (*f)(int)) { next_ = 0; plat_both(f); }
// 1 2 3 4 3 2 1 over 16, along and then down; both cores take rows
static HOT void along(int core) {
    (void)core;
    for (int y; (y = TAKE()) < GH;) {
        const uint32_t* s = now + y * GW; uint32_t* d = tmp + y * GW;
        for (int x = 0; x < GW; x++) {
            uint32_t v = s[x] * 4;
            v += 3 * (s[x > 0 ? x - 1 : 0] + s[x < GW - 1 ? x + 1 : GW - 1]) + 2 * (s[x > 1 ? x - 2 : 0] + s[x < GW - 2 ? x + 2 : GW - 1]) + s[x > 2 ? x - 3 : 0] + s[x < GW - 3 ? x + 3 : GW - 1];
            d[x] = v >> 4 & SIX;
        }
    }
}
static HOT void down(int core) {
    (void)core; const uint32_t g = (uint32_t)gain_;
    for (int y; (y = TAKE()) < GH;) {
        const uint32_t* s = tmp + y * GW; uint32_t* d = last + y * (GW + 1);
        int a1 = y > 0 ? -GW : 0, b1 = y < GH - 1 ? GW : 0, a2 = y > 1 ? -2 * GW : a1, b2 = y < GH - 2 ? 2 * GW : b1, a3 = y > 2 ? -3 * GW : a2, b3 = y < GH - 3 ? 3 * GW : b2;
        for (int x = 0; x < GW; x++) {
            const uint32_t* q = s + x; uint32_t v = q[0] * 4 + 3 * (q[a1] + q[b1]) + 2 * (q[a2] + q[b2]) + q[a3] + q[b3];
            d[x] = ((v >> 4 & SIX) * g) >> 4 & SIX;
        }
    }
}
void glow_blur(void) { both(along); both(down); edge(); }
// Each cell takes what lies between it and the sun: 8 places over 0.7 of the way
static HOT void rays(int core) {
    (void)core; const int SX = SX_, SY = SY_, K = K_;
    for (int y; (y = TAKE()) < GH;) for (int x = 0; x < GW; x++) {
        int px = x << 16 | 0x8000, py = y << 16 | 0x8000; const int dx = (int)(((int64_t)(SX - px) * 5734) >> 16), dy = (int)(((int64_t)(SY - py) * 5734) >> 16);     // 0.7 / 8
        uint32_t s = 0;
        for (int i = 0; i < 8; i++) {
            px += dx; py += dy; const int cx = px >> 16, cy = py >> 16;
            if ((unsigned)cx < GW && (unsigned)cy < GH) s += last[cy * (GW + 1) + cx];     // what is outside the picture gives nothing: no band from the edge's cells
        }
        tmp[y * (GW + 1) + x] = most62(last[y * (GW + 1) + x] + (((s >> 3 & SIX) * (uint32_t)K) >> 4 & SIX));
    }
}
void glow_rays(float sx, float sy, float k) {
    K_ = (int)(clampf(k, 0, 1) * 16); if (!K_) return;
    SX_ = (int)(clampf(sx, -4 * W, 5 * W) * (65536 / 4)); SY_ = (int)(clampf(sy, -4 * H, 5 * H) * (65536 / 4));
    both(rays); uint32_t* q = last; last = tmp; tmp = q; edge();
}
