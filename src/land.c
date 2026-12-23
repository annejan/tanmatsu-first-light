// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// The land: a map of heights, made from noise at the start, and drawn a column of the screen at a time.
// Each column goes away from the eye over the map and draws what comes out above all that it drew
// before. A texel also has what kind of ground it is, how it faces the sun, and how high the sun must be
// to reach it: one palette for each picture turns that into colours, so the day can come without a new map.
// Both cores take strips of 16 columns; a strip is made in the core's own RAM and then turned into rows.
//
// The map has rivers: water runs down from the high places to the sea, and the largest streams are cut
// into the land. A river's texels hold how far they are from the spring, so the palette can send light
// down the rivers at night; where a river goes over a steep place it is white, falling water. Lamps stand
// at the mouths and along the low rivers and coasts. A second map
// is a sea of clouds, with the land's own peaks through it.
//
// What makes it fast. The map is in tiles of 8x8 texels, a byte each for the height and for the light:
// a tile is one line of the cache, in every direction of flight. A small table in fast RAM has the
// largest height in each tile and around it, and two more for blocks of 32x32 and 64x64: a column asks
// it first, and jumps over land that cannot come out above what it has drawn. Open water is not walked
// at all: its rows are noted, and one pass paints them with the mirror. The loop over the steps has
// whole numbers only, and colours are mixed with one multiplication (see X32).
//
// Near the eye a texel is many pixels wide. There the height and the colour come from between four
// texels, and the colour runs down the column from one step to the next: no blocks.
#include "demo.h"
#define N 1024
#define G (N / 2)
#define SEA 40                  // levels; at and under it is water
#define UP 0.5f                 // texels for one level
#define NK 328                  // the steps of a column (the table needs 326)
#define WR 224                  // the rows of water under the horizon that have their own values
#define FAR 1100.0f
#define SW 16
#define NEAR 72.0f              // texels: nearer than this the land is smooth
#define NEAR_STEP 1.0f
#define NB (NK / 8)             // a column keeps its top row as it was before every 8th step
#define PK (128 * 128 + 256 + 1024)      // the bytes of the table of largest heights: of 8x8, of 64x64 and of 32x32 texels
#define CLOUD 138               // levels: the lowest place of the sea of clouds
// The light byte of the land. 0 to 159: the kind of ground (3 bits), how it faces the sun (2 bits), and which of 5 heights
// the sun must have to reach it (times 32). 160 to 219: a river, and how far from its spring. 220 to 223: a river where it
// falls over a steep place, white water, and how high in the fall (two levels a step). 224 to 231: ground between
// the houses, and how much lamplight falls on it. 232 to 255: a lamp (20 warm ones, 4 cool).
// Over the clouds the byte is another: under 128 a cloud (how it lies in the folds, 2 bits; how it faces the sun,
// 3 bits; the sun's height, 2 bits), from 128 a peak (kind, face, 2 bits for the sun).
#define RIVER 160
#define FALLS 220
#define DROP 6                  // levels down to the next place of a river: from this many on it is a fall
#define LIT 224
#define LAMP 232
#define TN 400                  // the towns and villages that land_towns() knows
// A step away from the eye. zq: how far, texels * 16; sc: rows for one level there, * 512; s8, s32, s64: how many steps stay inside a tile of 8 and those around it, and inside the blocks
// (s8: in its low 4 bits, over them the level of the map); sc8: sc at the last of the s8 steps; fog: of 32; hz: how much of the low land's mist is before it, of 255.
typedef struct { uint16_t zq, sc, sc8; uint8_t s8, s32, s64, fog, hz; } step_t;
static step_t st[NK]; static int nk, kb; static uint16_t rec[128];     // rec: (32 << 11) / n, for the colour that runs down a span of n rows
static uint8_t *hm[2][3], *lm[2][3], *pk[2];    // for each world: heights and light in tiles, each level half as wide as the one before; and its table of largest heights
static const uint8_t *hw[3], *lw[3]; static int world_ = -1;    // the world of this picture
static uint8_t *p8, *p32, *p64; // the largest height in a tile of 8x8 and the 8 tiles around it; the same for blocks of 32x32 and of 64x64
static uint8_t *raw, *lraw, *rc, *g2, *gw, *sh2, *craw, *cao, *clraw;    // rows, while the map is made
static float **lt, *sms;       // while the map is made: the 16 tables of the noise, and the soft step
static uint8_t *tops, *kofz, kfirst[49];
typedef struct { uint16_t zq; uint8_t ws, wh, a6, b6; } wrow_t;     // the water of a row under the horizon: how far it is (texels * 16), how much of its colour is the sea's own and the haze's (of 32: the rest is the mirror), and where its two trains of waves are (of 64)
static uint32_t pal[256], sea; static uint16_t glint; static wrow_t wr[WR]; static int8_t wob[64]; static uint8_t grain[128], mist[64]; static uint16_t lglow[24]; static uint32_t roof; static int roofk;      // pal, sea: colours with room between red, green and blue (X32)
static const view_t* V; static uint16_t *out_, *strip[2]; static int eye_max;
#define RK 12                   // the rivers that land_river() knows
#define RP 256
static float *rpt, rlong; static int rnp[RK];
static volatile int next_;
#if defined(LAND_DEBUG) || defined(LAND_SUMS)
#include <stdio.h>
#endif
#ifdef LAND_DEBUG
#define SAY(...) fprintf(stderr, __VA_ARGS__)
#else
#define SAY(...) (void)0
#endif
// Rows a to b of the column are water: note them for the water pass. They come from the bottom up, so a run often goes on where the last one ended.
#define RN 24
#define WET(a, b) { if (nr && ra[nr - 1] == (b)) ra[nr - 1] = (a); else if (nr < RN) { ra[nr] = (a); rb[nr++] = (b); } else for (int j_ = (a); j_ < (b); j_++) col[j_] = F16(sea); }
// The haze before a step: more with the distance, and more over low land when there is mist. h: the level there.
#define FOG(h) ({ uint32_t f_ = q->fog + ((uint32_t)q->hz * mist[(h) >> 2] >> 8); f_ > 32 ? 32 : f_; })
// A colour with room between red, green and blue: one multiplication then mixes all three. F16 makes a pixel of it again.
#define M32 0x07e0f81fu
#define X32(c) (((uint32_t)(c) | (uint32_t)(c) << 16) & M32)
#define F16(v) ((uint16_t)((v) | (v) >> 16))
INLINE uint32_t mix32(uint32_t a, uint32_t b, uint32_t k) { return (a * (32 - k) + b * k) >> 5 & M32; }      // k: 0 (all a) to 32 (all b)
// The column's top row is about to change at step k: note it for land_hidden(), as it was before every 8th step up to this one.
#define TOPS() while (nb <= k >> 3) tb[nb++] = top
#define TAKE() __atomic_fetch_add(&next_, 1, __ATOMIC_RELAXED)
static void both(void (*f)(int)) { next_ = 0; plat_both(f); }
// Where a texel is: tiles of 64 bytes, and a row of tiles is one tile longer than it needs to be. So the
// tiles above each other do not fall in the same set of the cache.
INLINE uint32_t tix(int x, int y, int m) { return (uint32_t)((y >> 3) * ((N >> (m + 3)) + 1) + (x >> 3)) << 6 | (uint32_t)((y & 7) << 3 | (x & 7)); }
static size_t tiles(int m) { return (size_t)(N >> (m + 3)) * ((N >> (m + 3)) + 1) * 64; }
// ---- once: the shape of the land ----
// The map must be the same on the badge and on a PC, to the last bit: the director looks for its ways on it. So the
// compiler does the sums of this part as they stand. It may not put them in another order, and it may not make one
// instruction of a multiplication and an addition (the badge has such an instruction, and it rounds another way).
#pragma GCC push_options
#pragma GCC optimize("no-fast-math", "no-math-errno", "fp-contract=off")
// sincos_fast() of demo.h once more, made under this part's rule: the badge's compiler stops when it must put that one in here.
INLINE void sincos_map(float a, float* s, float* c) {
    float n = a * 0.15915494f; n -= (float)(int)(n + (n < 0 ? -.5f : .5f)); a = n * 6.2831853f;
    const float x = a > 1.5707963f ? 3.1415927f - a : a < -1.5707963f ? -3.1415927f - a : a, x2 = x * x, k = 1 + x2 * (-.5f + x2 * (.04166667f + x2 * (-.00138889f + x2 * .0000245f)));
    *s = x * (1 + x2 * (-.16666667f + x2 * (.0083333f - x2 * .000195f))); *c = x == a ? k : -k;
}
// Noise from tables: the values at the corners of the cells are made once, a texel mixes four of them.
static float* lattice(int p, int o) { float* l = plat_big((size_t)p * p * 4); if (l) for (int y = 0; y < p; y++) for (int x = 0; x < p; x++) l[y * p + x] = unit(hash3(x, y, o)); return l; }
INLINE float oct(const float* l, int p, int sh, int x, int y) {      // p cells around, a cell is 1 << sh texels
    const int m = (1 << sh) - 1, xi = x >> sh, yi = y >> sh, xj = (xi + 1) & (p - 1), yj = (yi + 1) & (p - 1); const float fx = sms[(x & m) << (10 - sh)], fy = sms[(y & m) << (10 - sh)];
    return mixf(mixf(l[yi * p + xi], l[yi * p + xj], fx), mixf(l[yj * p + xi], l[yj * p + xj], fx), fy);
}
INLINE int at(int x, int y) { return raw[(y & (N - 1)) * N + (x & (N - 1))]; }
static void heights(int core) {
    (void)core; for (int y; (y = TAKE()) < N;) for (int x = 0; x < N; x++) {
        float s = 0, a = .5f; for (int i = 0; i < 6; i++, a *= .5f) s += a * oct(lt[i], 4 << i, 8 - i, x, y);
        const float land = s / (1 - a * 2) - .47f; int h = SEA;
        if (land > 0) {
            float q = 0; a = .5f; for (int i = 0; i < 4; i++, a *= .5f) q += a * oct(lt[6 + i], 8 << i, 7 - i, x, y);
            const float m = smooth(.03f, .16f, land), r = 1 - fabsf(2 * q / (1 - a * 2) - 1); h = SEA + 1 + (int)(land * 260 + m * r * r * 110);
        }
        raw[y * N + x] = h > 255 ? 255 : h;
    }
}
static void halve(const uint8_t* h) { for (int y = 0; y < G; y++) for (int x = 0; x < G; x++) { const uint8_t* a = h + 2 * y * N + 2 * x; g2[y * G + x] = (a[0] + a[1] + a[N] + a[N + 1] + 2) >> 2; } }
// ---- once: the rivers ----
// The water's way from every place to the sea: the sea's edge comes first, then always the lowest place that touches
// what is done, and that place flows to the one it was reached from. A hollow fills up to its rim that way. Where
// much land drains through a place there is a river. Its bed never goes up on the way down, and a valley is cut around it.
static const int8_t DXY[8][2] = {{1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}, {1, -1}};
#define NEXT(c, d) ((((c) / G + DXY[d][1]) & (G - 1)) * G + (((c) % G + DXY[d][0]) & (G - 1)))
#define DOWN(c) NEXT(c, dn[c] - 1)
#define SEG(c) ((dn[c] - 1) & 1 ? 2.83f : 2.0f)
#define LX 4096                 // the most lamps there can be
static int nlamps, ntown; static float* towns; static uint32_t* lxy;      // towns: x, y and lamps of each town and village; lxy: where each lamp is
static bool lamp(int x, int y, int n) {      // a house, two levels high, with a light
    x &= N - 1; y &= N - 1; if (raw[y * N + x] <= SEA + 1 || raw[y * N + x] > 250 || rc[y * N + x]) return false;
    for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) if (rc[((y + j) & (N - 1)) * N + ((x + i) & (N - 1))] >= LAMP) return false;
    if (abs(at(x + 1, y) - at(x - 1, y)) + abs(at(x, y + 1) - at(x, y - 1)) > 7) return false;
    if (nlamps >= LX) return false;
    rc[y * N + x] = LAMP + n; raw[y * N + x] += 2; lxy[nlamps++] = (uint32_t)(y * N + x); return true;
}
// A village: houses around a place. streets: a town, with rows of houses that go out from its middle too.
static void village(int cx, int cy, int count, float r, int seed, int streets) {
    float sx = 0, sy = 0; int n = 0;
#define HOUSE(X, Y, H) { const int x_ = (int)floorf((X) + .5f), y_ = (int)floorf((Y) + .5f); const uint32_t h_ = (H); if (lamp(x_, y_, h_ % 13 == 0 ? 20 + (h_ >> 8) % 4 : (h_ >> 8) % 20)) { sx += x_; sy += y_; n++; } }
    for (int i = 0; i < count; i++) {
        const float dx = (unit(hash3(i, seed, 1)) + unit(hash3(i, seed, 2)) - 1) * r, dy = (unit(hash3(i, seed, 3)) + unit(hash3(i, seed, 4)) - 1) * r;
        HOUSE(cx + dx, cy + dy, hash3(i, seed, 5));
    }
    for (int k = 0; k < streets; k++) {
        float sn, cs; sincos_map(k * (2 * PI / streets) + unit(hash3(k, seed, 11)) * .7f, &sn, &cs); const float len = 14 + unit(hash3(k, seed, 12)) * 18, bend = (unit(hash3(k, seed, 13)) - .5f) * .05f;
        for (float d = 3; d < len; d += 2) { const float side = ((int)d & 2 ? 1.2f : -1.2f), o = bend * d * d; HOUSE(cx + cs * d - sn * (side + o), cy + sn * d + cs * (side + o), hash3((int)d, seed, 14 + k)); }
    }
#undef HOUSE
    if (n && towns && ntown < TN) { float* t = towns + ntown++ * 3; t[0] = sx / n - floorf(sx / n / N) * N; t[1] = sy / n - floorf(sy / n / N) * N; t[2] = n; }
}
// It takes its own room and gives it back, in two parts, so that not all of it is held at one time. False: no room.
static bool rivers(void) {
    // The flood goes by finer heights than the map's, with a little noise in them: so a river winds, and streams on an even slope find each other. Only the land has them: the flood never asks the sea's.
    enum { FINE = 1100 }; uint8_t *g = g2, *dn = plat_big(G * G); int32_t *nx = plat_big(G * G * 4), *ord = plat_big(G * G * 4); uint16_t* gf = plat_big(G * G * 2); int* head = plat_big(2 * FINE * sizeof(int));
    if (!dn || !nx || !ord || !gf || !head) { free(dn); free(nx); free(ord); free(gf); free(head); return false; }
    halve(raw);
    int *tail = head + FINE, n = 0; for (int i = 0; i < FINE; i++) head[i] = tail[i] = -1;
    for (int y = 0; y < G; y++) for (int x = 0; x < G; x++) if (g[y * G + x] > SEA) { const uint8_t* a = raw + 2 * y * N + 2 * x; gf[y * G + x] = (int)(a[0] + a[1] + a[N] + a[N + 1] + 20 + (oct(lt[3], 32, 5, 2 * x, 2 * y) - .5f) * 30 + (oct(lt[5], 128, 3, 2 * x, 2 * y) - .5f) * 12) + (hash3(x, y, 21) & 3); }
#define PUSH(c, l) { nx[c] = -1; if (tail[l] < 0) head[l] = (c); else nx[tail[l]] = (c); tail[l] = (c); }
    for (int c = 0; c < G * G; c++) if (g[c] <= SEA) { dn[c] = 9; for (int d = 0; d < 8; d += 2) if (g[NEXT(c, d)] > SEA) { PUSH(c, 0); break; } }
    for (int l = 0; l < FINE; l++) while (head[l] >= 0) {
        const int c = head[l]; head[l] = nx[c]; if (head[l] < 0) tail[l] = -1; ord[n++] = c;
        const int turn = hash3(c, 3, 3) & 7;     // start at another side each time: on flat land the streams wander and meet
        for (int i = 0; i < 8; i++) { const int d = (turn + i * 3) & 7, b = NEXT(c, d); if (!dn[b]) { dn[b] = 1 + ((d + 4) & 7); int lv = gf[b] > l ? gf[b] : l + 1 + (int)(hash3(b, 4, 4) % 6); if (lv >= FINE) lv = FINE - 1; PUSH(b, lv); } }     // in a hollow the water rises in an uneven way, so the streams through it meet
    }
    free(gf); free(head); free(nx);
    uint8_t *bed = plat_big(G * G), *keep = plat_big(G * G); float *acc = plat_big(G * G * 4), *len = plat_big(G * G * 4), *way = plat_big(2 * 2048 * 4);
    if (!bed || !keep || !acc || !len || !way) { free(dn); free(ord); free(bed); free(keep); free(acc); free(len); free(way); return false; }
    const float RAIN = 150, SHORT = 110, STUB = 50;
    int wet = n;        // from here on, the order holds only the places with rain enough for a stream, in the same order: the walks that follow need no others
    for (int i = n - 1; i >= 0; i--) {      // the rain that runs through a place, and the longest way down to it. All that lies higher comes first, so both are whole when a place has its turn.
        const int c = ord[i]; if (dn[c] == 9) continue; acc[c] += 1 + (g[c] - SEA) * .008f; const int d = DOWN(c); if (dn[d] != 9) acc[d] += acc[c];
        if (acc[c] >= RAIN) { const float l = len[c] + SEG(c); if (len[d] < l) len[d] = l; ord[--wet] = c; }     // wet > i: only what was read is written over
    }
    int mouth[256], nm = 0;
    for (int i = wet; i < n; i++) {       // no short rivers, and no short side streams
        const int c = ord[i], d = DOWN(c); const float l = len[c] + SEG(c);
        if (dn[d] == 9) { keep[c] = l >= SHORT; if (keep[c]) { if (l > rlong) rlong = l; if (nm < 256) mouth[nm++] = c; } }
        else keep[c] = keep[d] && !(l < len[d] && l < STUB);
    }
    if (rlong < 1) rlong = 1;
    for (int c = 0; c < G * G; c++) if (keep[c]) bed[c] = g[c] - 2 > SEA + 1 ? g[c] - 2 : SEA + 1;
    for (int i = n - 1; i >= wet; i--) { const int c = ord[i]; if (!keep[c]) continue; const int d = DOWN(c); if (keep[d] && bed[d] > bed[c]) bed[d] = bed[c] > g[d] - 14 ? bed[c] : g[d] - 14; }
    int cells = 0, falls[4] = {0, 0, 0, 0}; float far[15][15]; for (int j = -7; j <= 7; j++) for (int i = -7; i <= 7; i++) far[j + 7][i + 7] = sqrtf((i + .5f) * (i + .5f) + (j + .5f) * (j + .5f));
    for (int c = 0; c < G * G; c++) if (keep[c]) {
        cells++; { const int dr = bed[c] - (keep[DOWN(c)] ? bed[DOWN(c)] : SEA + 1); falls[0] += dr >= 4; falls[1] += dr >= 6; falls[2] += dr >= 8; falls[3] += dr >= 10; } const int d = DOWN(c), x0 = 2 * (c % G) + 1, y0 = 2 * (c / G) + 1, b = bed[c], be = keep[d] ? bed[d] : SEA + 1, wide = acc[c] < RAIN * 3 ? 0 : acc[c] < RAIN * 9 ? 1 : 2; const float w = wide == 0 ? .75f : wide == 1 ? 1.1f : 1.6f, off = wide == 1 ? .5f : 0;
        for (int j = -7; j <= 7; j++) for (int i = -7; i <= 7; i++) {       // the valley
            const float r = far[j + 7][i + 7] - w, lim = b + (r <= 0 ? 0 : r * (.7f + .2f * r)); uint8_t* t = raw + ((y0 + j) & (N - 1)) * N + ((x0 + i) & (N - 1));
            if (*t > SEA && *t > lim) *t = (int)lim;
        }
        for (int q = 0; q < 4; q++) {    // the water, to the next place
            const float px = x0 + off + q * .5f * DXY[dn[c] - 1][0], py = y0 + off + q * .5f * DXY[dn[c] - 1][1]; const int lv = b + (be - b) * q / 4, code = b - be >= DROP ? FALLS + (lv >> 1 & 3) : RIVER + (int)minf(59, (len[c] + q * .25f * SEG(c)) * 64 / rlong);
            for (int j = (int)floorf(py - w); j <= (int)floorf(py + w); j++) for (int i = (int)floorf(px - w); i <= (int)floorf(px + w); i++) {
                if ((i + .5f - px) * (i + .5f - px) + (j + .5f - py) * (j + .5f - py) > w * w) continue;
                const int t = (j & (N - 1)) * N + (i & (N - 1)); if (raw[t] > SEA) { raw[t] = lv; rc[t] = code; }
            }
        }
    }
    // The longest rivers, each from its spring to the sea, for the camera: every second place, smooth.
    for (int k = 0; k < RK; k++) {
        int best = -1; for (int i = 0; i < nm; i++) if (mouth[i] >= 0 && (best < 0 || len[mouth[i]] > len[mouth[best]])) best = i;
        if (best < 0) break;
        int c = mouth[best], m = 0; mouth[best] = -1; float x = 2 * (c % G) + 1, y = 2 * (c / G) + 1, *wx = way, *wy = way + 2048;
        wx[0] = x + 2 * DXY[dn[c] - 1][0]; wy[0] = y + 2 * DXY[dn[c] - 1][1]; m = 1;     // in the sea
        for (;;) {
            wx[m] = x; wy[m] = y; if (++m >= 2048) break;
            int up = -1; float ul = -1; for (int d = 0; d < 8; d++) { const int b = NEXT(c, d); if (keep[b] && dn[b] - 1 == ((d + 4) & 7) && len[b] > ul) { ul = len[b]; up = d; } }
            if (up < 0) break;
            c = NEXT(c, up); x += 2 * DXY[up][0]; y += 2 * DXY[up][1];
        }
        int np = 0; float* o = rpt + k * RP * 2;
        for (int i = m - 1; i >= 0 && np < RP; i -= (i > 2 ? 2 : 1), np++) { const int a = i < m - 1 ? i + 1 : i, b = i > 0 ? i - 1 : i; o[np * 2] = (wx[a] + 2 * wx[i] + wx[b]) * .25f; o[np * 2 + 1] = (wy[a] + 2 * wy[i] + wy[b]) * .25f; }
        rnp[k] = np; SAY("river %d: %d points, %d places, spring at level %d, from %.0f %.0f to %.0f %.0f\n", k, np, m, raw[((int)wy[m - 1] & (N - 1)) * N + ((int)wx[m - 1] & (N - 1))], wx[m - 1], wy[m - 1], wx[0], wy[0]);
        village((int)wx[1], (int)wy[1], 40 + m / 4, 10, 1000 + k, 9);     // a town where it meets the sea
    }
    // Villages: along the rivers where the land is low, and on low land at the coast.
    for (int c = 0; c < G * G; c++) if (keep[c] && g[c] - SEA < 80 && hash3(c, 7, 7) % 29 == 0) village(2 * (c % G) + 1, 2 * (c / G) + 1, 6 + hash3(c, 8, 8) % 7, 5, c, 0);
    for (int by = 0; by < N; by += 32) for (int bx = 0; bx < N; bx += 32) {
        const uint32_t h = hash3(bx, by, 9); const int x = bx + (h & 31), y = by + (h >> 5 & 31), lv = at(x, y) - SEA; if (lv < 1 || lv > 16 || (h >> 10) % 5 > 2) continue;
        bool coast = false; for (int d = 0; d < 8; d++) if (at(x + DXY[d][0] * 9, y + DXY[d][1] * 9) <= SEA) coast = true;
        if (coast) village(x, y, 8 + (h >> 13) % 9, 6, 5000 + by + bx / 32, 0);
    }
    // The largest first.
    for (int i = 1; i < ntown; i++) { float t[3]; memcpy(t, towns + i * 3, 12); int j = i; for (; j > 0 && towns[(j - 1) * 3 + 2] < t[2]; j--) memcpy(towns + j * 3, towns + (j - 1) * 3, 12); memcpy(towns + j * 3, t, 12); }
    for (int i = 0; i < ntown && i < 16; i++) SAY("town %d: %.0f %.0f, %.0f lamps\n", i, towns[i * 3], towns[i * 3 + 1], towns[i * 3 + 2]);
    SAY("%d towns and villages\n", ntown);
    (void)cells; (void)falls; SAY("rivers: %d places, the longest %.0f texels, %d mouths; %d lamps; places that drop 4, 6, 8, 10 levels or more: %d %d %d %d\n", cells, rlong, nm, nlamps, falls[0], falls[1], falls[2], falls[3]);
    free(dn); free(bed); free(keep); free(ord); free(acc); free(len); free(way);
    // The ground between the houses: lamplight falls on it, more where more lamps are near. Around each lamp, each place adds up the lamps around itself.
    for (int n = 0; n < nlamps; n++) for (int j = -3; j <= 3; j++) for (int i = -3; i <= 3; i++) {
        const int x = (int)(lxy[n] % N) + i, y = (int)(lxy[n] / N) + j, t = (y & (N - 1)) * N + (x & (N - 1)); if (rc[t] || raw[t] <= SEA) continue;
        int sum = 0; for (int v = -3; v <= 3; v++) for (int u = -3; u <= 3; u++) { const int d = u * u + v * v; if (d <= 10 && rc[((y + v) & (N - 1)) * N + ((x + u) & (N - 1))] >= LAMP) sum += d <= 2 ? 3 : d <= 5 ? 2 : 1; }
        if (sum) rc[t] = LIT + (sum > 8 ? 7 : sum - 1);
    }
    return true;
}
int land_towns(float* xyn, int max) { const int n = !towns ? 0 : ntown < max ? ntown : max; if (n > 0) memcpy(xyn, towns, (size_t)n * 12); return n < 0 ? 0 : n; }
int land_river(int k, float* xy, int max) {
    if (k < 0 || k >= RK || !rpt || max < 2) return 0;
    const int n = rnp[k], m = n < max ? n : max; if (n < 2) return 0;
    for (int i = 0; i < m; i++) { const int j = m == n ? i : (int)((int64_t)i * (n - 1) / (m - 1)); xy[i * 2] = rpt[(k * RP + j) * 2]; xy[i * 2 + 1] = rpt[(k * RP + j) * 2 + 1]; }      // more points than asked for: spread, so the last one is the sea
    return m;
}
// ---- once: the light ----
// What stands before the sun, at half the size: the largest rise for each texel of the way to it, times 400.
static bool dry;
// A place looks towards the sun, some steps away: what stands higher there keeps the sun from it, until the sun is as high as that.
// The table has, for each step and each difference of height, how high (255 at most): so the walk is whole numbers only.
// It lies in the fast RAM of the largest heights, which nothing uses before the first picture.
static void shade_table(uint8_t* tab) { for (int s = 1, ns = 0; s < 110; s += 1 + s / 6, ns++) { const float k = 400 * UP / (2 * s); for (int d = 0; d < 256; d++) { const float t = d * k; tab[ns * 256 + d] = t > 255 ? 255 : (int)t; } } }
// The heights at half size for that walk. A row has 128 texels more at each end, its own other end: so a step along the row needs no wrap.
#define GW (G + 256)
static void wide(const uint8_t* h) {
    for (int y = 0; y < G; y++) { uint8_t* o = gw + y * GW + 128; for (int x = 0; x < G; x++) { const uint8_t* a = h + 2 * y * N + 2 * x; o[x] = (a[0] + a[1] + a[N] + a[N + 1] + 2) >> 2; } memcpy(o - 128, o + G - 128, 128); memcpy(o + G, o, 128); }
}
static void shadows(int core) {
    (void)core; const float cs = cosf(SUN_AZ), sn = sinf(SUN_AZ); int dx[24], dy[24], ns = 0; const uint8_t* tab = p8;
    for (int s = 1; s < 110; s += 1 + s / 6, ns++) { dx[ns] = (int)(cs * s); dy[ns] = (int)(sn * s); }      // at most 109 to a side
    for (int y; (y = TAKE()) < G;) {
        const uint8_t *p[24], *hr = gw + y * GW + 128; for (int i = 0; i < ns; i++) p[i] = gw + ((y + dy[i]) & (G - 1)) * GW + 128 + dx[i];
        for (int x = 0; x < G; x++) {
            const int h = hr[x]; int t = 0;
            if (dry || h > SEA) for (int i = 0; i < ns; i++) { const int d = p[i][x] - h; if (d > 0) { const int w = tab[i * 256 + d]; if (w > t) t = w; } }
            sh2[y * G + x] = t;
        }
    }
}
INLINE int shade(int x, int y) {        // between four of them
    const int xi = (x - 1) >> 1 & (G - 1), yi = (y - 1) >> 1 & (G - 1), xj = (xi + 1) & (G - 1), yj = (yi + 1) & (G - 1), fx = x & 1 ? 1 : 3, fy = y & 1 ? 1 : 3;
    return ((sh2[yi * G + xi] * (4 - fx) + sh2[yi * G + xj] * fx) * (4 - fy) + (sh2[yj * G + xi] * (4 - fx) + sh2[yj * G + xj] * fx) * fy) >> 4;
}
static void lights(int core) {
    (void)core;
    for (int y; (y = TAKE()) < N;) for (int x = 0; x < N; x++) {
        const int h = at(x, y); int light = rc[y * N + x];
        if (!light && h > SEA) {
            const int rise = at(x + 2, y + 1) - at(x - 2, y - 1);   // up towards the sun: it faces away
            int face = (int)(1.6f - rise * .3f); face = face < 0 ? 0 : face > 3 ? 3 : face;
            const int w = shade(x, y), wait = w <= 2 ? 0 : w <= 14 ? 1 : w <= 31 ? 2 : w <= 56 ? 3 : 4;
            const int lv = h - SEA, steep = abs(at(x + 1, y) - at(x - 1, y)) + abs(at(x, y + 1) - at(x, y - 1)); const float fine = unit(hash3(x >> 1, y >> 1, 77)), patch = oct(lt[10], 64, 4, x, y);
            const int kind = lv < 3 ? 0 : steep > 9 ? 4 + (fine > .5f) : lv > 150 + (int)(fine * 20) ? 6 + (fine > .6f) : lv > 105 + (int)(patch * 30) ? 3 + (fine > .7f) : patch > .52f ? 2 : fine > .85f ? 3 : 1;
            light = wait << 5 | face << 3 | kind;
        }
        lraw[y * N + x] = light;
    }
}
// The sea of clouds: round heaps with smaller ones on them. This needs nothing of the land, so one core makes it while the other makes the rivers.
static void cloudn(int core) {
    (void)core; for (int y; (y = TAKE()) < N;) for (int x = 0; x < N; x++) {
        static const float wt[4] = {.40f, .32f, .18f, .10f}; float v = 0, fold = 1;
        for (int i = 0; i < 4; i++) { const float b = sqrtf(fabsf(2 * oct(lt[12 + i], 8 << i, 7 - i, x, y) - 1)); v += wt[i] * b; if (i < 3) fold = minf(fold, b * (1 - .15f * i) + .18f * i); }    // fold: near 0 in the folds between the heaps, of every size
        const int c = CLOUD + (int)((oct(lt[11], 4, 8, x, y) - .5f) * 30 + v * 52);
        craw[y * N + x] = c > 255 ? 255 : c; cao[y * N + x] = (int)(clampf(fold, 0, 1) * 254);
    }
}
static bool rok;
static void rivers_clouds(int core) { if (!core) rok = rivers(); cloudn(core); }
// And the land where it is higher than the clouds.
static void cloudm(int core) { (void)core; for (int y; (y = TAKE()) < N;) for (int i = y * N; i < y * N + N; i++) if (raw[i] > craw[i]) { craw[i] = raw[i]; cao[i] = 255; } }
// It writes the light where the folds were: it reads a place's fold before it writes that place.
static void cloudl(int core) {
    (void)core; for (int y; (y = TAKE()) < N;) for (int x = 0; x < N; x++) {
        const int i = y * N + x, w = shade(x, y), wait = w <= 3 ? 0 : w <= 21 ? 1 : w <= 49 ? 2 : 3;
        if (cao[i] == 255) { const int l = lraw[i] >= RIVER ? 1 << 3 | 4 : lraw[i] & 31; clraw[i] = 128 | wait << 5 | l; continue; }
        const int rise = craw[((y + 2) & (N - 1)) * N + ((x + 3) & (N - 1))] + craw[((y + 1) & (N - 1)) * N + ((x + 2) & (N - 1))] - craw[((y - 1) & (N - 1)) * N + ((x - 2) & (N - 1))] - craw[((y - 2) & (N - 1)) * N + ((x - 3) & (N - 1))]; int face = (int)(3.5f - rise * .22f); face = face < 0 ? 0 : face > 7 ? 7 : face;
        clraw[i] = wait << 5 | face << 2 | (cao[i] < 70 ? 0 : cao[i] < 110 ? 1 : cao[i] < 150 ? 2 : 3);
    }
}
// The rows of one level into tiles, and the next level's rows from them: the mean height, and the first texel's light, or a river or a lamp when one of the four has it.
// Rows into tiles: the eight texels of a row that lie in one tile lie side by side there too.
static void rows(int w, int m, const uint8_t* h, const uint8_t* l, int y0, int y1) { const int n = N >> m; uint8_t *th = hm[w][m], *tl = lm[w][m]; for (int y = y0; y < y1; y++) for (int x = 0; x < n; x += 8) { const uint32_t i = tix(x, y, m); memcpy(th + i, h + y * n + x, 8); memcpy(tl + i, l + y * n + x, 8); } }
static void halves(int w, int m, uint8_t* h, uint8_t* l) {
    const int n = N >> m;
    for (int y = 0; y < n / 2; y++) for (int x = 0; x < n / 2; x++) {
        const uint8_t *a = h + 2 * y * n + 2 * x, *b = a + n, *c = l + 2 * y * n + 2 * x; uint8_t k = c[0];
        if (!w) { if (c[1] > k && c[1] >= RIVER) k = c[1]; if (c[n] > k && c[n] >= RIVER) k = c[n]; if (c[n + 1] > k && c[n + 1] >= RIVER) k = c[n + 1]; }
        h[y * (n / 2) + x] = (a[0] + a[1] + b[0] + b[1] + 2) >> 2; l[y * (n / 2) + x] = k;     // in place: what is written lies before what is read next
    }
}
// The first level, by both cores: 64 rows at a time into the tiles, and with them the largest height of each tile (no two cores write the same one).
static int tw_; static uint8_t *th_, *tl_, *tk_;
static void tile0(int core) {
    (void)core;
    for (int c; (c = TAKE()) < N / 64;) {
        rows(tw_, 0, th_, tl_, c * 64, c * 64 + 64);
        for (int y = c * 64; y < c * 64 + 64; y++) { const uint8_t* p = th_ + y * N; uint8_t* a = tk_ + (y >> 3) * 128; for (int x = 0; x < N; x += 8, p += 8, a++) { uint8_t v = *a; for (int k = 0; k < 8; k++) if (p[k] > v) v = p[k]; *a = v; } }
    }
}
// A world into its tiles, from its rows h and l (they are used up), and its table of largest heights. False: no room.
static bool tiles_of(int w, uint8_t* h, uint8_t* l) {
    uint8_t *t = plat_big(PK), *d = pk[w]; for (int m = 0; m < 3; m++) { hm[w][m] = plat_big(tiles(m)); lm[w][m] = plat_big(tiles(m)); if (!hm[w][m] || !lm[w][m]) { free(t); return false; } }
    if (!t) return false;
    tw_ = w; th_ = h; tl_ = l; tk_ = t; both(tile0);
    uint8_t *u = t + 128 * 128, *m32 = u + 256;      // the blocks of 64 and of 32 texels, from the tiles
    for (int y = 0; y < 128; y++) for (int x = 0; x < 128; x++) { const uint8_t v = t[y * 128 + x]; uint8_t* b = u + (y >> 3) * 16 + (x >> 3); if (v > *b) *b = v; uint8_t* e = m32 + (y >> 2) * 32 + (x >> 2); if (v > *e) *e = v; }
    for (int y = 0; y < 128; y++) for (int x = 0; x < 128; x++) { int m = 0; for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) { const int v = t[((y + j) & 127) * 128 + ((x + i) & 127)]; if (v > m) m = v; } d[y * 128 + x] = m; }
    for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) { int m = 0; for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) { const int v = u[((y + j) & 15) * 16 + ((x + i) & 15)]; if (v > m) m = v; } d[128 * 128 + y * 16 + x] = m; }
    for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) { int m = 0; for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) { const int v = m32[((y + j) & 31) * 32 + ((x + i) & 31)]; if (v > m) m = v; } d[128 * 128 + 256 + y * 32 + x] = m; }
    free(t);
    halves(w, 0, h, l); rows(w, 1, h, l, 0, N / 2); halves(w, 1, h, l); rows(w, 2, h, l, 0, N / 4);
    return true;
}
#ifdef LAND_DEBUG
void land_dump(const char* name, int w) {      // the map from above, for a look at it on the PC
    FILE* f = fopen(name, "wb"); fprintf(f, "P6 %d %d 255\n", N, N); long peaks = 0, lamps = 0, river = 0;
    for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
        const int h = hm[w][0][tix(x, y, 0)], l = lm[w][0][tix(x, y, 0)]; uint8_t c[3] = {h, h, h};
        if (!w) { if (h <= SEA) c[0] = 10, c[1] = 20, c[2] = 60; else if (l >= LAMP) c[0] = 255, c[1] = 220, c[2] = 60, lamps++; else if (l >= LIT) c[0] = 110 + (l - LIT) * 12, c[1] = 80 + (l - LIT) * 8, c[2] = 40; else if (l >= RIVER) c[0] = 0, c[1] = (l - RIVER) * 4, c[2] = 255, river++; else { static const uint8_t k[8][3] = {{200, 180, 120}, {60, 120, 40}, {30, 80, 30}, {120, 120, 60}, {110, 100, 95}, {70, 68, 68}, {220, 225, 235}, {250, 250, 255}}; const int s = 40 + (l >> 3 & 3) * 30 + h / 2; for (int i = 0; i < 3; i++) c[i] = k[l & 7][i] * s / 255; } }
        else if (l >= 128) { c[0] = 160; c[1] = 90; c[2] = 40; peaks++; } else { const int s = 60 + (l >> 2 & 7) * 20 + (l & 3) * 18; c[0] = c[1] = c[2] = s; }
        fwrite(c, 1, 3, f);
    }
    fclose(f); if (w) SAY("over the clouds: %.1f %% of the map is land\n", peaks * 100.0 / (N * N)); else SAY("land: %ld lamps, %ld river texels\n", lamps, river);
}
#endif
// One number for the whole map, to compare a badge with a PC: the heights and the light of both worlds, the rivers' points, the lamps and the towns.
static uint32_t sum_;
uint32_t land_sum(void) { return sum_; }
static uint32_t sum_tiles(uint32_t s, const uint8_t* t) { for (size_t i = 0; i < tiles(0); i += 4) { uint32_t u; memcpy(&u, t + i, 4); s = (s ^ u) * 16777619u; } return s; }     // four bytes at a time: it must not make the start longer
// The start. It never goes on with half a map: when a piece of memory is not there, it says false.
// The work room comes and goes in steps, so that the most that is held at one time is 8.7 MB of PSRAM; 5.7 MB stay.
bool land_init(void) {
    // What stays, the small things first.
    towns = plat_big(TN * 12); rpt = plat_big(RK * RP * 2 * 4); tops = plat_big(W * NB); kofz = plat_big((int)FAR + 2); p8 = plat_fast(PK); bool ok = towns && rpt && tops && kofz && p8;
    for (int i = 0; i < 2; i++) { strip[i] = plat_fast(SW * H * 2); pk[i] = plat_big(PK); ok = ok && strip[i] && pk[i]; }
    // The land: its heights, then the rivers and the houses on one core, while the other begins the clouds' shape.
    sms = plat_big(1024 * 4); raw = plat_big(N * N); rc = plat_big(N * N); g2 = plat_big(G * G); craw = plat_big(N * N); cao = clraw = plat_big(N * N); lxy = plat_big(LX * 4); lt = plat_big(16 * sizeof(float*)); ok = ok && sms && raw && rc && g2 && craw && cao && lxy && lt;
    if (!ok) return false;
    for (int i = 0; i < 16; i++) { lt[i] = i < 6 ? lattice(4 << i, 10 + i) : i < 10 ? lattice(8 << (i - 6), 30 + i - 6) : i == 10 ? lattice(64, 50) : lattice(4 << (i - 11), 60 + i - 11); ok = ok && lt[i]; }
    if (!ok) return false;
    p64 = p8 + 128 * 128; p32 = p64 + 256;
    for (int i = 0; i < 1024; i++) { const float f = i / 1024.0f; sms[i] = f * f * (3 - 2 * f); }
    both(heights); both(rivers_clouds); free(lxy); free(g2); g2 = NULL; if (!rok) return false;
    // The land's light.
    lraw = plat_big(N * N); sh2 = plat_big(G * G); gw = plat_big(G * GW); if (!lraw || !sh2 || !gw) return false;
    shade_table(p8); wide(raw); dry = false; both(shadows); both(lights); free(rc); rc = NULL;
    // The clouds: the land's peaks through them, and their light. It goes where their folds were.
    both(cloudm); wide(craw); dry = true; both(shadows); both(cloudl);
    free(gw); free(sh2); free(sms); for (int i = 0; i < 16; i++) free(lt[i]);
    free(lt);
    // Each world into its tiles, and its rows given back before the next one's tiles are taken.
    if (!tiles_of(0, raw, lraw)) return false;
    free(raw); free(lraw);
    if (!tiles_of(1, craw, clraw)) return false;
    free(craw); free(clraw);
    raw = lraw = craw = cao = clraw = gw = sh2 = NULL; sms = NULL;
    uint32_t s = hash3(nlamps, ntown, 1); for (int k = 0; k < RK; k++) { s = hash(s ^ (uint32_t)rnp[k]); for (int i = 0; i < rnp[k] * 2; i++) { uint32_t u; memcpy(&u, rpt + k * RP * 2 + i, 4); s = (s ^ u) * 16777619u; } }
#ifdef LAND_SUMS
    const int64_t u0 = plat_us(); const uint32_t s4 = sum_tiles(sum_tiles(sum_tiles(sum_tiles(s, hm[0][0]), lm[0][0]), hm[1][0]), lm[1][0]); const int us = (int)(plat_us() - u0);
    printf("LANDSUM lamps %d towns %d rivers %08x heights %08x light %08x cloud heights %08x cloud light %08x all %08x in %d us\n", nlamps, ntown, (unsigned)s, (unsigned)sum_tiles(1, hm[0][0]), (unsigned)sum_tiles(1, lm[0][0]), (unsigned)sum_tiles(1, hm[1][0]), (unsigned)sum_tiles(1, lm[1][0]), (unsigned)s4, us);
#endif
    sum_ = sum_tiles(sum_tiles(sum_tiles(sum_tiles(s, hm[0][0]), lm[0][0]), hm[1][0]), lm[1][0]);
    // The steps away from the eye: 1 texel near, longer with the distance, and longer again past 700 texels, where all is haze.
    float z = 1.5f, zs[NK]; for (nk = 0; nk < NK && z < FAR; nk++, z += maxf(NEAR_STEP, .5f + z * .008f) + (z > 700 ? (z - 700) * .02f : 0)) { zs[nk] = z; st[nk].zq = (int)(z * 16); st[nk].sc = (int)(FL / z * 256 + .5f); st[nk].s8 = (z < 280 ? 0 : z < 600 ? 1 : 2) << 4; const float f = z / FAR; st[nk].fog = (int)(32 * (1 - expf(-f * f * 3.2f)) + .5f); st[nk].hz = (int)(255 * (1 - expf(-z / 260))); }
    // A jump stays inside the tiles around the one where it starts: 8 texels less one for a neighbour, and a column at the picture's side goes 1.31 texels for each texel forward.
    for (int k = 0; k < nk; k++) {
        int a = 1, b = 1, c = 1; while (k + a < nk && (zs[k + a] - zs[k]) * 1.31f <= 7) a++; while (k + b < nk && (zs[k + b] - zs[k]) * 1.31f <= 62) b++; while (k + c < nk && (zs[k + c] - zs[k]) * 1.31f <= 30) c++;
        st[k].s8 |= a < 15 ? a : 15; a = st[k].s8 & 15; st[k].s64 = b; st[k].s32 = c; st[k].sc8 = st[k + a - 1].sc;
    }
    for (kb = 0; kb < nk && zs[kb] < NEAR; kb++) {}
    SAY("steps: %d, of them %d near; the last at %.0f texels\n", nk, kb, zs[nk - 1]);
    for (int i = 2; i < 128; i++) rec[i] = (32 << 11) / i;
    for (int i = 0, k = 0; i <= 48; i++) { while (k < nk - 1 && zs[k] < i) k++; kfirst[i] = k; }
    for (int i = 0, k = 0; i < (int)FAR + 2; i++) { while (k < nk - 1 && zs[k + 1] <= i) k++; kofz[i] = k >> 3; }
    for (int i = 0; i < 64; i++) wob[i] = (int)(31 * sinf(i * (2 * PI / 64)));
    for (int i = 0; i < 128; i++) grain[i] = i;      // the grain of rock: the numbers 0 to 127 in a mixed order, so one can ask it three times, for x, y and the height
    for (int i = 127; i > 0; i--) { const int j = hash3(i, 5, 5) % (i + 1), t = grain[i]; grain[i] = grain[j]; grain[j] = t; }
    return true;
}
// The height between four texels: the director asks it, so it is under the same rule.
static float height(int w, float x, float y) {
    int xi = (int)x, yi = (int)y; xi -= x < xi; yi -= y < yi; const float fx = x - xi, fy = y - yi;
#define AT(i, j) hm[w][0][tix((xi + (i)) & (N - 1), (yi + (j)) & (N - 1), 0)]
    return mixf(mixf(AT(0, 0), AT(1, 0), fx), mixf(AT(0, 1), AT(1, 1), fx), fy) * UP;
}
float land_height(float x, float y) { return height(0, x, y); }
float land_top(int world, float x, float y) { return maxf(height(world == WORLD_CLOUDS, x, y), SEA * UP); }
#pragma GCC pop_options
// The top row of the land before a distance is kept for each column: a point under it is behind the land.
bool land_hidden(int x, int y, float dist) {
    if ((unsigned)x >= W || dist < 1) return false;
    return y >= tops[x * NB + kofz[dist < FAR ? (int)dist : (int)FAR]];
}
// ---- each picture ----
// A lamp near the eye is a small bright thing with its light on the ground around it, not a whole lit texel.
// By day it is a house: a block in the house's colour, and its middle is the roof.
// l0 to l3: the four texels' bytes; w0 to w3: how much of each, 32 in all; core: how near to its middle the lamp itself is, of 1024.
static HOT uint32_t lamps(uint32_t l0, uint32_t l1, uint32_t l2, uint32_t l3, int w0, int w1, int w2, int w3, int core) {
    const uint32_t l[4] = {l0, l1, l2, l3}; const int w[4] = {w0, w1, w2, w3};
    uint32_t g = pal[1 << 3 | 4], cc = 0; for (int i = 0; i < 4; i++) if (l[i] < LAMP) { g = pal[l[i]]; break; }       // the ground under a lamp: as a texel beside it
    for (int i = 0; i < 4; i++) cc += (l[i] < LAMP ? pal[l[i]] : g) * (uint32_t)w[i];
    cc = cc >> 5 & M32;
    for (int i = 0; i < 4; i++) if (l[i] >= LAMP) { if (w[i] * 32 > core) return w[i] * 64 > core + 1024 ? mix32(pal[l[i]], roof, roofk) : pal[l[i]]; cc = X32(add565(F16(cc), F16(X32(lglow[l[i] - LAMP]) * (uint32_t)(w[i] * w[i] >> 5) >> 5 & M32))); }
    return cc;
}
static HOT void strips(int core) {
    uint16_t* const sb = strip[core]; const view_t* const v = V;
    const float fx = cosf(v->yaw), fy = sinf(v->yaw), rx = -fy, ry = fx, below = v->alt - eye_max * UP;
    const int CX = (int)(v->x * 1024), CY = (int)(v->y * 1024), A = (int)(clampf(v->alt, -4000, 4000) * 64), DS = A - SEA * 32;
    const uint8_t *const H0 = hw[0], *const L0 = lw[0]; uint8_t ra[RN], rb[RN];
    const int sunx = glint ? (int)clampf(v->sunx, -4000, 4000) : 9000, tick = (int)(v->t * 9), wd0 = 8, lampy = world_ ? 0 : 0xe0;     // lampy: the bits that every lamp's byte has; over the clouds there are no lamps
    const int kstep = world_ ? 2 : 1;       // the clouds are smooth: half the steps near the eye are enough
    const uint32_t litc = world_ ? 256 : LIT;       // over the clouds no byte is this
    const int nmist = mist[SEA >> 2] >= 6 ? 4 : 1 << 30;        // with mist on the low land, a far face of this many rows gets its mist by the row
    const uint32_t rock0 = world_ ? 128 : 0;       // the bytes of ground start here, 128 of them (and 32 more that are never rock)
    for (int s; (s = TAKE()) < W / SW;) {
        for (int c = 0; c < SW; c++) {
            const int x = s * SW + c; uint16_t* const col = sb + c * H; uint8_t* const tb = tops + x * NB;
            const float u = (x - W / 2 + .5f) / FL, hx = clampf(v->horizon + (x - W / 2) * v->roll, -60000, 60000);
            const int DX = (int)((fx + rx * u) * 4096), DY = (int)((fy + ry * u) * 4096), HX = (int)(hx * 16384);
            const uint32_t haze = X32(sky_haze(x));
            int top = H, nr = 0, nb = 0, grad = 0, ph32 = 0, k32 = 0, k64 = 0, pl = SEA; uint32_t pc = 0;       // grad: the step before drew land, in the colour pc; nr: the runs of water in this column, rows ra to rb; pl: the level of what was drawn last
            // The land around the eye is at most eye_max high: nearer than this it is under the picture's bottom edge.
            int k = below > 0 && H - hx > 1 ? kfirst[(int)minf(below * FL / (H - hx), 48)] : 0;
            while (k < nk && top > 0) {
                const step_t* q = st + k;
                int X = CX + (DX * q->zq >> 6), Y = CY + (DY * q->zq >> 6); const int m8 = p8[(Y >> 13 & 127) << 7 | (X >> 13 & 127)];
                int d = A - m8 * 32;
                if (((HX + d * (d > 0 ? q->sc8 : q->sc)) >> 14) >= top) {       // nothing of this tile and those around it comes out: jump
                    grad = 0;
                    int n = q->s8 & 15;
                    if (k < k32) { k += n; continue; }       // the block of 32 was asked a moment ago, and something of it may come out
                    d = A - p32[(Y >> 15 & 31) << 5 | (X >> 15 & 31)] * 32;
                    if (((HX + d * (d > 0 ? q[q->s32 - 1].sc : q->sc)) >> 14) < top) k32 = k + (q->s32 >> 1);
                    else {      // nothing of the block of 32 and those around it comes out either
                        n = q->s32;
                        if (k >= k64) {     // and the block of 64? If something of it may come out, do not ask again at once
                            d = A - p64[(Y >> 16 & 15) << 4 | (X >> 16 & 15)] * 32;
                            if (((HX + d * (d > 0 ? q[q->s64 - 1].sc : q->sc)) >> 14) >= top) n = q->s64; else k64 = k + (q->s64 >> 1);
                        }
                    }
                    k += n;
                    continue;
                }
                if (m8 <= SEA) {                // open water: no texel to read. Mark its rows: the water pass paints them. Over a block of 64 that is all sea, go on at once.
                    int n = q->s8 & 15, sc = q->sc8;
                    if (p32[(Y >> 15 & 31) << 5 | (X >> 15 & 31)] <= SEA) { n = p64[(Y >> 16 & 15) << 4 | (X >> 16 & 15)] <= SEA ? q->s64 : q->s32; sc = q[n - 1].sc; }
                    int y = (HX + DS * sc) >> 14;
                    if (y < top) { if (y < 0) y = 0; TOPS(); WET(y, top); top = y; pl = SEA; }
                    k += n; grad = 0;
                    continue;
                }
                int e = k + (q->s8 & 15);        // these steps stay near this tile: no need to ask again
                if (e < k + 3) e = k + 3 < nk ? k + 3 : nk;     // far away a tile is one step: asking costs more than a step, so do three
                if (k < kb) {       // near the eye a texel is many pixels wide: the height and the colour between four texels, and between two steps down the column
                    const int en = e < kb ? e : kb;
                    for (;;) {
                        const int xb = X - 512, yb = Y - 512, tx = xb >> 10 & (N - 1), ty = yb >> 10 & (N - 1), ax = xb >> 5 & 31, ay = yb >> 5 & 31, w3 = ax * ay >> 5, w1 = ax - w3, w2 = ay - w3, w0 = 32 - ax - ay + w3;     // how much of each of the four texels, 32 in all
                        const uint32_t i = tix(tx, ty, 0); uint32_t i1 = i + 1, i2 = i + 8, i3 = i + 9;
                        if ((tx & 7) == 7 || (ty & 7) == 7) { const int tx1 = (tx + 1) & (N - 1), ty1 = (ty + 1) & (N - 1); i1 = tix(tx1, ty, 0); i2 = tix(tx, ty1, 0); i3 = tix(tx1, ty1, 0); }
                        const int h32 = H0[i] * w0 + H0[i1] * w1 + H0[i2] * w2 + H0[i3] * w3; int y = (HX + (A - h32) * q->sc) >> 14;
                        if (y < top) {
                            if (y < 0) y = 0;
                            const int n = top - y;
                            if (h32 <= SEA * 32) { WET(y, top); grad = 0; }
                            else {
                                const uint32_t l0 = L0[i], l1 = L0[i1], l2 = L0[i2], l3 = L0[i3], f = FOG(h32 >> 5); uint32_t cc = ((l0 | l1 | l2 | l3) & lampy) == 0xe0 ? lamps(l0, l1, l2, l3, w0, w1, w2, w3, 700 - (q->zq >> 2)) : (pal[l0] * w0 + pal[l1] * w1 + pal[l2] * w2 + pal[l3] * w3) >> 5 & M32;
                                if (f) cc = mix32(cc, haze, f);
                                if (!grad || n < 3) { const uint16_t c = F16(cc); for (int j = y; j < top; j++) col[j] = c; }
                                else if (l0 - rock0 >= 128) { const int r = n < 128 ? rec[n] : (32 << 11) / n; for (int j = 0; j < n; j++) { const uint32_t c = mix32(cc, pc, (uint32_t)(j * r) >> 11); col[y + j] = F16(c); } }     // water with light in it, lamps, clouds: smooth
                                else {      // ground: grain in it, that stays on its place. A cell of it is half a texel wide and a quarter high. Rock has more of it than grass, and cracks.
                                    const int r = n < 128 ? rec[n] : (32 << 11) / n, dh = ph32 - h32, g0 = grain[(grain[X >> 9 & 127] + (Y >> 9)) & 127], rock = (l0 & 6) == 4, gm = rock ? 7 : 3, crack = rock ? 119 : 127;
                                    for (int j = 0; j < n; j++) { const uint32_t t = (uint32_t)(j * r) >> 6; const int g = grain[(g0 + ((h32 + (dh * (int)t >> 10)) >> 4)) & 127]; const uint32_t c = mix32(cc, pc, t >> 5) * (uint32_t)(g > crack ? 21 : 32 - (g & gm)) >> 5 & M32; col[y + j] = F16(c); }
                                }
                                pc = cc; ph32 = h32; grad = 1;
                            }
                            TOPS(); top = y;
                        } else grad = 0;
                        if ((k += kstep) >= en || top <= 0) break;
                        q += kstep; X = CX + (DX * q->zq >> 6); Y = CY + (DY * q->zq >> 6);
                    }
                    pl = grad ? ph32 >> 5 : SEA;
                    continue;
                }
                for (;;) {
                    const int mp = q->s8 >> 4; const uint32_t i = mp == 0 ? tix(X >> 10 & (N - 1), Y >> 10 & (N - 1), 0) : mp == 1 ? tix(X >> 11 & (N / 2 - 1), Y >> 11 & (N / 2 - 1), 1) : tix(X >> 12 & (N / 4 - 1), Y >> 12 & (N / 4 - 1), 2);
                    const int h = hw[mp][i]; int y = (HX + (A - h * 32) * q->sc) >> 14;
                    if (y < top) {
                        if (y < 0) y = 0;
                        if (h <= SEA) { WET(y, top); pl = SEA; }
                        else {
                            uint32_t l = lw[mp][i]; if ((l & 0xf8) == litc && !mp) l = lw[1][tix(X >> 11 & (N / 2 - 1), Y >> 11 & (N / 2 - 1), 1)];      // between the houses: from here a house fills its four texels of the next level, so the columns do not miss it and it does not flicker
                            const uint32_t lc = pal[l], ca = mix32(lc, haze, FOG(h)); const int n = top - y;
                            if (n < nmist || mist[pl >> 2] < mist[h >> 2] + 6) { const uint16_t cc = F16(ca); for (int j = y; j < top; j++) col[j] = cc; }
                            else { const uint32_t cb = mix32(lc, haze, FOG(pl)); const int r = n < 128 ? rec[n] : (32 << 11) / n; for (int j = 0; j < n; j++) col[y + j] = F16(mix32(ca, cb, (uint32_t)(j * r) >> 11)); }      // a tall face whose foot stands in the mist: the mist by the row
                            pl = h;
                        }
                        TOPS(); top = y;
                    }
                    if (++k >= e || top <= 0) break;
                    q++; X = CX + (DX * q->zq >> 6); Y = CY + (DY * q->zq >> 6);
                }
            }
            if (top < 0) top = 0;
            while (nb < NB) tb[nb++] = top;
            sky_column(col, x, top, hx);
            if (nr) {       // the water: its own colour with the haze of its distance, and in it what is over its far shore, upside down. Small waves move that picture, and under the sun they flash.
                const int hxi = (int)hx, sdx = abs(x - sunx) * 2, xs = x - W / 2, yg = hxi + sdx - wd0; int y0 = ra[nr - 1], lt = top, pb = y0, p = 0;      // y0: the shore; lt to y0: the land that stands on it; pb: where the water over this run ended
                uint16_t c0 = col[0]; if (top > 6) { if ((col[3] & 0x7e0) < (c0 & 0x7e0)) c0 = col[3]; if ((col[6] & 0x7e0) < (c0 & 0x7e0)) c0 = col[6]; }     // the sky at the top edge, and not a star in it: the darkest of three rows
                const uint32_t sky0 = X32(c0);
                for (int i = nr - 1; i >= 0; i--) {
                    int y = ra[i]; const int b = rb[i];
                    if (y - pb > 2) { y0 = y; lt = pb; }  // a new shore, unless only a row or two of land lay between
                    pb = b;
                    const int m2 = 2 * hxi - y0, dl = y0 - lt, ys = y0 - 4;
                    for (int fresh = 1; y < b; y++, fresh = y & 1) {
                        int dh = y - hxi; if ((unsigned)dh >= WR) dh = dh < 0 ? 0 : WR - 1;
                        const wrow_t* const r = wr + dh;
                        if (fresh) { const int pl = xs * r->zq >> 8; p = wob[(r->a6 + (pl >> 1)) & 63] + wob[(r->b6 - pl) & 63]; }    // two trains of waves on the water, by how far and how far sideways: -62 to 62. Two rows share one value.
                        // The land on the shore is mirrored at the shore. Under its mirror comes the sky's, and that is mirrored at the horizon, in every column the same.
                        const int d = y - y0 + (p * (y - ys) >> 9), from = (d < dl ? y0 - 1 : m2) - d; uint32_t src;
                        if ((unsigned)from < (unsigned)y0) src = X32(col[from]);
                        else if (from < 0 || y0 <= 0) { const int t = y0 <= 0 ? 0 : 32 + (from >> 1); src = t > 0 ? mix32(sea, sky0, t) : sea; }      // what is over the picture's top edge is not known: the mirror fades there
                        else src = X32(col[y0 - 1]);
                        const uint32_t c = (sea * r->ws + haze * r->wh + src * (32u - r->ws - r->wh)) >> 5 & M32;     // flat water far away is a mirror, near the eye one looks into it
                        if (y > yg) {       // the sun's road: flashes that stay on their place of the water and go on and off, more of them on the waves' tops and in the middle of the road
                            const int wd = wd0 + dh, zq = r->zq, X = CX + (DX * zq >> 6), Y = CY + (DY * zq >> 6); const uint32_t h = hash((uint32_t)(X >> 8) * 73856093u ^ (uint32_t)(Y >> 8) * 19349663u), on = ((h >> 8) + tick) & 3;
                            if (on < 2 && (int)(h & 255) * wd * 64 < 190 * (wd - sdx) * (p + 62)) { col[y] = add565(F16(c), on ? glint >> 1 & 0x7bef : glint); continue; }
                        }
                        col[y] = F16(c);
                    }
                }
            }
        }
        glow_tile(sb, H, 1, s * SW, 0, SW, H);
        for (int y = 0; y < H; y++) {      // out, as rows (SW is 16)
            uint16_t* o = out_ + y * W + s * SW; const uint16_t *a = sb + y, *b = a + 4 * H, *c = a + 8 * H, *d = a + 12 * H;
            o[0] = a[0]; o[1] = a[H]; o[2] = a[2 * H]; o[3] = a[3 * H]; o[4] = b[0]; o[5] = b[H]; o[6] = b[2 * H]; o[7] = b[3 * H];
            o[8] = c[0]; o[9] = c[H]; o[10] = c[2 * H]; o[11] = c[3 * H]; o[12] = d[0]; o[13] = d[H]; o[14] = d[2 * H]; o[15] = d[3 * H];
        }
    }
}
// The colours of one picture: what each light byte looks like under this sky.
static void colours16(const view_t* v) {
    static const float kinds[8][3] = {{.62f, .55f, .40f}, {.20f, .34f, .12f}, {.09f, .20f, .08f}, {.38f, .36f, .18f}, {.30f, .28f, .26f}, {.20f, .19f, .19f}, {.85f, .88f, .92f}, {.95f, .96f, .98f}};
    static const float rise[5] = {0, 2, 4.5f, 8, 13}, crise[4] = {0, 2.5f, 5.5f, 10}, moon[5] = {1, 1, .85f, .6f, .35f}, glowc[3] = {1.35f, .42f, .10f};
    const float f = v->fade, night = v->sun < -3, dawn = smooth(-12, -2, v->sun) * (1 - smooth(3, 10, v->sun));   // dawn: the sky where the sun will come shines on what faces it
    const float *am = v->amb, *su = v->sunc;
    if (v->world == WORLD_CLOUDS) {
        for (int i = 0; i < 128; i++) {         // clouds
            const int ao = i & 3, face = i >> 2 & 7, wait = i >> 5; const float fc = face / 7.0f, lit = (night ? moon[wait] : smooth(crise[wait] - .5f, crise[wait] + 1.5f, v->sun)) * (.12f + .88f * fc), sk = (.44f + .19f * ao) * (.8f + .2f * fc), gl = dawn * fc * sqrtf(fc) * .34f * (.4f + .6f * ao / 3);
            pal[i] = tone(.93f * (am[0] * sk + su[0] * lit + glowc[0] * gl) * f, .94f * (am[1] * sk + su[1] * lit + glowc[1] * gl) * f, .97f * (am[2] * sk + su[2] * lit + glowc[2] * gl) * f);
        }
        for (int i = 128; i < 256; i++) {       // peaks
            const float* a = kinds[i & 7]; const int face = i >> 3 & 3, wait = i >> 5 & 3; const float lit = (night ? moon[wait] : smooth(crise[wait] - .5f, crise[wait] + 1.5f, v->sun)) * (.35f + .65f * face / 3), sk = .45f + .55f * face / 3, gl = dawn * face * (1 / 3.0f) * ((i & 7) >= 6 ? .16f : .05f);
            pal[i] = tone(a[0] * (am[0] * sk + su[0] * lit + glowc[0] * gl) * f, a[1] * (am[1] * sk + su[1] * lit + glowc[1] * gl) * f, a[2] * (am[2] * sk + su[2] * lit + glowc[2] * gl) * f);
        }
        return;
    }
    for (int i = 0; i < RIVER; i++) {
        const float* a = kinds[i & 7]; const int face = i >> 3 & 3, wait = i >> 5; const float lit = (night ? moon[wait] : smooth(rise[wait] - .5f, rise[wait] + 1.5f, v->sun)) * (.35f + .65f * face / 3), sk = .45f + .55f * face / 3, gl = dawn * face * (1 / 3.0f) * ((i & 7) >= 6 ? .16f : .04f);
        pal[i] = tone(a[0] * (am[0] * sk + su[0] * lit + glowc[0] * gl) * f, a[1] * (am[1] * sk + su[1] * lit + glowc[1] * gl) * f, a[2] * (am[2] * sk + su[2] * lit + glowc[2] * gl) * f);
    }
    const float w[3] = {am[0] * .35f, am[1] * .45f, am[2] * .6f};
    sea = X32(tone(w[0] * f, w[1] * f, w[2] * f));
    { const float k = smooth(-2, 0, v->sun) * (1 - .5f * smooth(10, 25, v->sun)) * f; glint = k > 0 ? tone(su[0] * k * 1.1f, su[1] * k * 1.1f, su[2] * k * 1.1f) : 0; }      // the sun's road on the water
    // A river: by day water with ripples. At night light runs down it: the first time from the spring to the sea in two bars,
    // then packets, a bright head with a tail, 8 steps of the byte apart.
    const float on = v->flow >= 0 ? v->lights * f : 0, front = v->flow * 32, beat = .75f + .5f * v->pulse;
    const float day = smooth(-3, 3, v->sun) * f;
    for (int i = 0; i < 60; i++) {
        float rp = v->t * .8f - i * .25f; rp -= floorf(rp); rp = maxf(0, 1 - fabsf(rp * 2 - 1) * 2.2f) * day;      // by day: light on the ripples, that run down with the water
        float r = (w[0] * 1.12f + am[0] * .22f * rp) * f, g = (w[1] * 1.16f + am[1] * .24f * rp) * f, b = (w[2] * 1.12f + am[2] * .24f * rp) * f;
        if (on > 0 && front > i - 1) {
            float u = v->flow * 2 - i * (1 / 8.0f); u -= floorf(u); u = 1 - u;      // how far behind a head, 0 to 1
            const float first = clampf(front - i, 0, 1), flash = front < 80 ? maxf(0, 1 - (front - i) * .12f) : 0, head = maxf(0, 1 - u * 3.2f), k = on * first * beat, p = .16f + .5f * (1 - u) * (1 - u) + flash * .8f, c = head * head + flash * flash;
            r += k * (.10f * p + 1.5f * c); g += k * (.62f * p + 1.2f * c); b += k * (.80f * p + .8f * c);
        }
        pal[RIVER + i] = tone(r, g, b);
    }
    // Where a river falls: white water in bands that run down. At night it carries the river's light, from soon after the first light has left the springs.
    for (int i = 0; i < 4; i++) {
        float ph = v->t * 2.5f + i * .25f; ph -= floorf(ph); const float band = fabsf(ph * 2 - 1), wh = (.55f + .55f * band) * day, k = on * smooth(8, 40, front) * beat * (.30f + .55f * band);
        pal[FALLS + i] = tone((w[0] * 1.1f + (am[0] + su[0] * .4f) * wh) * f + k * .55f, (w[1] * 1.1f + (am[1] + su[1] * .4f) * wh) * f + k * 1.0f, (w[2] * 1.1f + (am[2] + su[2] * .4f) * wh) * f + k * 1.1f);
    }
    // The ground between the houses: by day a meadow, at night the lamps' warm light on it.
    for (int i = 0; i < 8; i++) {
        static const float a[3] = {.30f, .35f, .15f}; const float lit = (night ? moon[0] : smooth(rise[0] - .5f, rise[0] + 1.5f, v->sun)) * .57f, sk = .63f, k = v->lights * f * (.03f + .035f * i);      // between grass and dry grass
        pal[LIT + i] = tone(a[0] * (am[0] * sk + su[0] * lit) * f + 1.6f * k, a[1] * (am[1] * sk + su[1] * lit) * f + .85f * k, a[2] * (am[2] * sk + su[2] * lit) * f + .30f * k);
    }
    // A lamp: warm, some cool, each with its own slow flicker. By day a house: red, dark red, ochre or white, with a dark roof.
    static const float house[4][3] = {{.60f, .17f, .11f}, {.45f, .13f, .10f}, {.76f, .56f, .25f}, {.88f, .86f, .80f}};
    const float d = (1 - v->lights) * f, sunl = (night ? moon[0] : smooth(-.5f, 1.5f, v->sun)) * .7f;
    for (int i = 0; i < 24; i++) {
        float sn, cs; sincos_fast(v->t * (2.1f + i * .37f) + i * 1.7f, &sn, &cs);
        const float k = v->lights * f * (.78f + .16f * sn + .06f * cs * sn + .2f * v->pulse), tint = (i % 5) * .06f, *hc = house[i >= 20 ? 3 : i % 5 == 3 ? 2 : i % 5 == 4 ? 1 : 0];
        const float r = i < 20 ? 1.7f : .75f, g = i < 20 ? .95f + tint : 1.05f, b = i < 20 ? .28f + tint : 1.6f;
        lglow[i] = tone(r * k, g * k, b * k);
        pal[LAMP + i] = tone(r * k + hc[0] * (am[0] * .6f + su[0] * sunl) * d, g * k + hc[1] * (am[1] * .6f + su[1] * sunl) * d, b * k + hc[2] * (am[2] * .6f + su[2] * sunl) * d);
    }
    roof = X32(tone(.17f * (am[0] * .6f + su[0] * sunl) * f, .15f * (am[1] * .6f + su[1] * sunl) * f, .16f * (am[2] * .6f + su[2] * sunl) * f)); roofk = (int)(32 * (1 - v->lights));
}
static void colours(const view_t* v) { colours16(v); for (int i = 0; i < 256; i++) pal[i] = X32(pal[i]); }
void land_draw(uint16_t* out, const view_t* v) {
    const int w = v->world == WORLD_CLOUDS;
    if (w != world_) { world_ = w; memcpy(p8, pk[w], PK); for (int m = 0; m < 3; m++) { hw[m] = hm[w][m]; lw[m] = lm[w][m]; } }
    colours(v);
    { const float m = w ? 0 : (.10f + .9f * smooth(-9, -3, v->sun) * (1 - smooth(5, 13, v->sun))) * 30;       // mist lies on the low land around sunrise
      for (int i = 0; i < 64; i++) { const float k = clampf(1 - (i * 4 - SEA - 4) / 70.0f, 0, 1); mist[i] = (int)(m * k * k); } }
    { const float hs = maxf(0, v->alt - SEA * UP) * (FL * 16), dark = 1 - smooth(-9, -3, v->sun), slope = .25f - .2f * dark, least = 9 + 13 * dark; const int ph = (int)(v->t * 40);      // at night the water is a mirror nearly to the eye: the sky's light is all there is to see in it      // the water's rows: the haze is that of the first step that reaches as far
      for (int i = 1, j = nk - 1; i < WR; i++) { const int zq = (int)minf(65535, hs / i), k = (int)maxf(27 - i * slope, least); while (j > 0 && st[j - 1].zq >= zq) j--; const step_t* q = st + j; const int wh = (FOG(SEA) * (32 - k) + 16) >> 5; wr[i] = (wrow_t){zq, 32 - k - wh, wh, (zq + ph) & 63, (zq + (zq >> 1) - ph) & 63}; }
      wr[0] = wr[1]; }
    eye_max = p64[((int)floorf(v->y) >> 6 & 15) << 4 | ((int)floorf(v->x) >> 6 & 15)];
    V = v; out_ = out;
    both(strips);
}
