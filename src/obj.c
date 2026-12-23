// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// Things in the air and on the land: birds, hot-air balloons, a lighthouse and wind turbines. They are
// drawn into the finished picture, the far ones first. There are no models: each thing is made of a few
// shapes that this file knows how to draw with soft edges.
// - A flat piece (a wing, a blade, a rope) is a band along x or along y: for each column its middle and
//   its height, and the two end pixels take a part of the colour. A thin line is the same with less of it.
// - A balloon is a round shape that turns about an upright line. Each column of it is one run of rows.
//   A pixel knows its place on the shape from two tables: how wide the shape is at that height, and what
//   the angle and the depth are at that part of the width. From those come the gore, its colour and the
//   light. A balloon has its own 3 x 64 colours for a picture: the sky's light, the sun and the burner.
// - A tower is rows of a round column, with the light across it from a table and colours in bands.
// - Light in the air (the lighthouse's beams, a flame, the rays of a flash) is added to the picture, soft
//   towards its edges, with a pattern of dots that hides the steps of 5 bits.
// The land hides a thing from below: for each column that a thing uses, cut[] holds the first hidden row.
// Memory: the tables that a pixel reads are in the fast memory (about 7.1 KB); those that a thing or a
// column reads once are in the large memory (cold_t, 5.6 KB). Only the loops that draw most pixels are HOT
// (spanx, spany, ray, bcols: about 6 KB of code in the fast memory on the badge).
#include "demo.h"
#define LFAR 1100.0f            // the land's far limit
#define MAXN 192
typedef struct { float sx, sy, f; } at_t;      // a thing's foot in the picture, and how far it is
static uint16_t* out_; static const view_t* V;
static float cs_, sn_, roll_, hor_, alt_, fade_, L_[3], amb_[3], sun_[3];    // L_: to the sun, in the view: right, up, ahead
static uint8_t cut[W], fogt[66];
static uint16_t sh_warm[256], sh_red[256], sh_fire[256];       // light to add: [dots 4][strength 64]
static const uint8_t bayer[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
#define DOTS(x, y) (bayer[((x) & 3) | ((y) & 3) << 2])
#define SHADE(t, x, y, k) ((t)[(((x) & 1) | ((y) & 1) << 1) << 6 | (k)])

INLINE int ifloor(float x) { const int i = (int)x; return i - (x < (float)i); }
INLINE int iceil(float x) { const int i = (int)x; return i + (x > (float)i); }
INLINE void px(uint16_t* p, uint32_t c, int k) { if (k >= 32) *p = (uint16_t)c; else if (k > 0) *p = mix565(*p, c, (uint32_t)k); }    // k: 0 to 32
INLINE float lum(const float* c) { return .3f * c[0] + .55f * c[1] + .15f * c[2]; }
INLINE uint16_t lit(const float* a, float sk, float su) { return tone(a[0] * (amb_[0] * sk + sun_[0] * su), a[1] * (amb_[1] * sk + sun_[1] * su), a[2] * (amb_[2] * sk + sun_[2] * su)); }
INLINE uint16_t fog(uint32_t c, uint32_t hz, int fk) { return fk ? mix565(c, hz, (uint32_t)fk) : (uint16_t)c; }
// a point of the eye's space (right, up from the eye, ahead) in the picture
INLINE void vp(float r, float u, float f, float* x, float* y) { const float q = FL / maxf(f, .5f); *x = W / 2 + r * q; *y = hor_ + r * q * roll_ - u * q; }

// ---- what the land hides ----
static void cuts(int x0, int x1, int y0, int y1, float d) {     // for a thing in these columns and rows
    if (x0 < 0) x0 = 0;
    if (x1 > W - 1) x1 = W - 1;
    y0 = y0 < 0 ? 0 : y0 > H - 1 ? H - 1 : y0; y1 = y1 < 0 ? 0 : y1 > H - 1 ? H - 1 : y1;
    for (int x = x0; x <= x1; x++) {
        if (!land_hidden(x, y1, d)) { cut[x] = H; continue; }
        if (land_hidden(x, y0, d)) { cut[x] = 0; continue; }
        int a = y0, b = y1; while (b - a > 1) { const int m = (a + b) >> 1; if (land_hidden(x, m, d)) b = m; else a = m; }
        cut[x] = b;
    }
}
static bool cut1(int x0, int x1, float x, float y, float d) {    // a small thing: all of it or nothing
    const int xi = (int)clampf(x, 0, W - 1), yi = (int)clampf(y, 0, H - 1); const bool hid = land_hidden(xi, yi, d);
    if (x0 < 0) x0 = 0;
    if (x1 > W - 1) x1 = W - 1;
    if (x0 <= x1) memset(cut + x0, hid ? 0 : H, x1 - x0 + 1);
    return !hid;
}
// ---- flat pieces ----
// Along x: at x0 the middle is y0 and the piece is 2 * h0 high; so at x1. a: how much of the colour, 0 to 256.
static HOT void spanx(float x0, float y0, float h0, float x1, float y1, float h1, uint32_t col, int a) {
    if (x0 > x1) { float q = x0; x0 = x1; x1 = q; q = y0; y0 = y1; y1 = q; q = h0; h0 = h1; h1 = q; }
    if (!(x1 > 0) || !(x0 < W) || x1 - x0 < 1e-3f) return;
    const float inv = 1 / (x1 - x0), dy = (y1 - y0) * inv, dh = (h1 - h0) * inv;
    int xa = ifloor(x0), xb = iceil(x1) - 1; if (xa < 0) xa = 0;
    if (xb > W - 1) xb = W - 1;
    for (int x = xa; x <= xb; x++) {
        const float l = maxf(x, x0), r = minf(x + 1, x1), m = (l + r) * .5f - x0, yc = y0 + dy * m, hh = h0 + dh * m;
        const int A = (int)((r - l) * a), lim = cut[x] << 8; int T = (int)(clampf(yc - hh, -8, H + 8) * 256), B = (int)(clampf(yc + hh, -8, H + 8) * 256);
        if (T < 0) T = 0;
        if (B > lim) B = lim;
        if (T >= B) continue;
        int y = T >> 8; const int ye = B >> 8; uint16_t* p = out_ + y * W + x;
        if (y == ye) { px(p, col, (B - T) * A >> 11); continue; }
        px(p, col, (256 - (T & 255)) * A >> 11); p += W;
        const int kf = A >> 3; for (y++; y < ye; y++, p += W) px(p, col, kf);
        if (B & 255) px(p, col, (B & 255) * A >> 11);
    }
}
// Along y: at y0 the middle is x0 and the piece is 2 * h0 wide; so at y1.
static HOT void spany(float y0, float x0, float h0, float y1, float x1, float h1, uint32_t col, int a) {
    if (y0 > y1) { float q = x0; x0 = x1; x1 = q; q = y0; y0 = y1; y1 = q; q = h0; h0 = h1; h1 = q; }
    if (!(y1 > 0) || !(y0 < H) || y1 - y0 < 1e-3f) return;
    const float inv = 1 / (y1 - y0), dx = (x1 - x0) * inv, dh = (h1 - h0) * inv;
    int ya = ifloor(y0), yb = iceil(y1) - 1; if (ya < 0) ya = 0;
    if (yb > H - 1) yb = H - 1;
    for (int y = ya; y <= yb; y++) {
        const float t = maxf(y, y0), b = minf(y + 1, y1), m = (t + b) * .5f - y0, xc = x0 + dx * m, hh = h0 + dh * m;
        const int A = (int)((b - t) * a); int L = (int)(clampf(xc - hh, -8, W + 8) * 256), R = (int)(clampf(xc + hh, -8, W + 8) * 256);
        if (L < 0) L = 0;
        if (R > W << 8) R = W << 8;
        if (L >= R) continue;
        int x = L >> 8; const int xe = R >> 8; uint16_t* p = out_ + y * W;
        if (x == xe) { if (y < cut[x]) px(p + x, col, (R - L) * A >> 11); continue; }
        if (y < cut[x]) px(p + x, col, (256 - (L & 255)) * A >> 11);
        const int kf = A >> 3; for (x++; x < xe; x++) if (y < cut[x]) px(p + x, col, kf);
        if ((R & 255) && y < cut[x]) px(p + x, col, (R & 255) * A >> 11);
    }
}
// A flat piece between two cross lines. Each has its middle (m), its vector across (c) and a least thickness (t), in pixels.
static float lap_;      // pieces that follow each other go this much over each other, so nothing shows through where they meet
static void sect(float mx0, float my0, float cx0, float cy0, float t0, float mx1, float my1, float cx1, float cy1, float t1, uint32_t col, int a) {
    float dx = mx1 - mx0, dy = my1 - my0; const float ax = fabsf(dx), ay = fabsf(dy);
    if (!(ax < 2000 && ay < 2000 && fabsf(mx0) < 4000 && fabsf(my0) < 4000)) return;
    if (ax < .3f && ay < .3f) { const float w = (fabsf(cx0) + fabsf(cx1) + t0 + t1) * .25f, h = (fabsf(cy0) + fabsf(cy1) + t0 + t1) * .25f; spanx(mx0 - w, my0, h, mx0 + w, my0, h, col, a); return; }
    if (lap_ > 0) { const float e = lap_ / maxf(ax, ay); mx0 -= dx * e; my0 -= dy * e; mx1 += dx * e; my1 += dy * e; dx = mx1 - mx0; dy = my1 - my0; }
    if (ax >= ay) { const float k = dy / dx, sl = 1 + .41f * k * k; spanx(mx0, my0, (fabsf(cy0 - cx0 * k) + t0 * sl) * .5f, mx1, my1, (fabsf(cy1 - cx1 * k) + t1 * sl) * .5f, col, a); }
    else { const float k = dx / dy, sl = 1 + .41f * k * k; spany(my0, mx0, (fabsf(cx0 - cy0 * k) + t0 * sl) * .5f, my1, mx1, (fabsf(cx1 - cy1 * k) + t1 * sl) * .5f, col, a); }
}
INLINE void line(float x0, float y0, float w0, float x1, float y1, float w1, uint32_t col, int a) { sect(x0, y0, 0, 0, w0, x1, y1, 0, 0, w1, col, a); }

// ---- light in the air ----
// A soft band. dir 0: along x (a is x, b is y); dir 1: along y. h: half its width; i: its strength in the middle, 0 to 63.
static HOT void ray(int dir, float a0, float b0, float h0, float i0, float a1, float b1, float h1, float i1, const uint16_t* shade) {
    if (a0 > a1) { float q = a0; a0 = a1; a1 = q; q = b0; b0 = b1; b1 = q; q = h0; h0 = h1; h1 = q; q = i0; i0 = i1; i1 = q; }
    const int NA = dir ? H : W, NB = dir ? W : H;
    if (!(a1 > 0) || !(a0 < NA) || a1 - a0 < 1e-3f || !(fabsf(b0) < 4000 && fabsf(b1) < 4000)) return;
    const float inv = 1 / (a1 - a0), db = (b1 - b0) * inv, dh = (h1 - h0) * inv, di = (i1 - i0) * inv;
    int ma = ifloor(a0), mb = iceil(a1) - 1; if (ma < 0) ma = 0;
    if (mb > NA - 1) mb = NA - 1;
    for (int m = ma; m <= mb; m++) {
        const float l = maxf(m, a0), r = minf(m + 1, a1), t = (l + r) * .5f - a0, bc = b0 + db * t; float hh = h0 + dh * t, I = minf(i0 + di * t, 63) * (r - l);
        if (hh < 1) { I *= maxf(hh, 0); hh = 1; }       // thinner than it can be drawn: fainter
        int na = ifloor(bc - hh + .5f), nb = iceil(bc + hh - .5f) - 1; if (na < 0) na = 0;
        if (nb > NB - 1) nb = NB - 1;
        int If = (int)(I * 16); if (If > 1008) If = 1008;
        if (If <= 0 || na > nb) continue;
        const float ih = 1 / hh; const int dv = (int)(ih * 16384); int v = (int)((na + .5f - bc) * ih * 16384);
        if (!dir) {
            if (nb >= cut[m]) nb = cut[m] - 1;
            uint16_t* p = out_ + na * W + m;
            for (int n = na; n <= nb; n++, p += W, v += dv) { int q = 16384 - (v * v >> 14); if (q <= 0) continue; q = q * q >> 14; const int k = ((If * q >> 14) + DOTS(m, n)) >> 4; if (k) *p = add565(*p, SHADE(shade, m, n, k)); }
        } else {
            uint16_t* p = out_ + m * W + na;
            for (int n = na; n <= nb; n++, p++, v += dv) { int q = 16384 - (v * v >> 14); if (q <= 0 || m >= cut[n]) continue; q = q * q >> 14; const int k = ((If * q >> 14) + DOTS(n, m)) >> 4; if (k) *p = add565(*p, SHADE(shade, n, m, k)); }
        }
    }
}
// A soft round light. i: its strength in the middle, 0 to 63.
static void spark(float x, float y, float r, float i, const uint16_t* shade) {
    if (r < 1.2f) { i *= r * r * (1 / 1.44f); r = 1.2f; }
    int x0 = ifloor(x - r + .5f), x1 = iceil(x + r - .5f) - 1, y0 = ifloor(y - r + .5f), y1 = iceil(y + r - .5f) - 1; if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > W - 1) x1 = W - 1;
    if (y1 > H - 1) y1 = H - 1;
    const float If = minf(i, 63) * 16, ir = 1 / (r * r); if (If < 1) return;
    for (int yy = y0; yy <= y1; yy++) { const float dy = yy + .5f - y; uint16_t* p = out_ + yy * W;
        for (int xx = x0; xx <= x1; xx++) { const float dx = xx + .5f - x; float q = 1 - (dx * dx + dy * dy) * ir; if (q <= 0 || yy >= cut[xx]) continue; q *= q; const int k = ((int)(If * q) + DOTS(xx, yy)) >> 4; if (k) p[xx] = add565(p[xx], SHADE(shade, xx, yy, k)); } }
}

// ---- a round tower ----
// Rows ya to yb around column cx, as wide as 2 * ra at the top and 2 * rb at the bottom. pal[band][16]: a colour for each
// light; lev[33]: the light across, left to right; band[65]: the band at each part of by..by + bh, or NULL for band 0.
static void tower(float cx, float ya, float ra, float yb, float rb, const uint16_t* pal, const uint8_t* lev, const uint8_t* band, float by, float bh) {
    if (!(yb > ya) || !(yb > 0) || !(ya < H)) return;
    int y0 = iceil(ya - .5f), y1 = iceil(yb - .5f) - 1; if (y0 < 0) y0 = 0;
    if (y1 > H - 1) y1 = H - 1;
    const float dr = (rb - ra) / (yb - ya), bk = band ? 64 / bh : 0;
    for (int y = y0; y <= y1; y++) {
        const float r = maxf(ra + dr * (y + .5f - ya), .45f), l = cx - r, rr = cx + r; int xs = ifloor(l), xe = ifloor(rr);
        if (xe < 0 || xs >= W) continue;
        int bi = 0; if (band) { bi = (int)((y + .5f - by) * bk); bi = band[bi < 0 ? 0 : bi > 64 ? 64 : bi]; }
        const uint16_t* pp = pal + bi * 16; const int du = (int)(32 * 65536 / (2 * r)); int u = (int)((xs + .5f - l) * du); uint16_t* p = out_ + y * W;
        const int kl = (int)((xs + 1 - l) * 32), kr = (int)((rr - xe) * 32);
        for (int x = xs; x <= xe; x++, u += du) {
            if (x < 0 || x >= W || y >= cut[x]) continue;
            const int ui = u >> 16; const uint16_t c = pp[lev[ui < 0 ? 0 : ui > 32 ? 32 : ui]];
            px(p + x, c, xs == xe ? (int)((rr - l) * 32) : x == xs ? kl : x == xe ? kr : 32);
        }
    }
}
static float cyl[33];           // how much a round column faces the eye, across it
static void levels(uint8_t* lev) {      // the light across an upright round column, 0 to 15
    for (int i = 0; i <= 32; i++) { const float nx = (i - 16) * (1 / 16.0f), w = (nx * L_[0] - cyl[i] * L_[2] + .35f) * (1 / 1.35f); lev[i] = (int)(clampf(w * .8f + .2f * cyl[i], 0, 1) * 15.99f); }
}
static void shades(uint16_t* pal, const float* a, uint32_t hz, int fk, bool few) {  // 16 colours for one ground, dark to light; few: 4 of them, for a thing of a few pixels
    for (int i = 0; i < 16; i++) { if (few && (i & 3)) { pal[i] = pal[i - 1]; continue; } const float l = (few ? i + 1.5f : i) * (1 / 15.0f); pal[i] = fog(lit(a, .5f + .5f * l, l), hz, fk); }
}

// ---- the balloon ----
#define BH 2.0f                 // the envelope, from its mouth to its top, in texels
#define BR 0.86f                // its largest radius
#define BT0 0.40f               // it is widest at this part of the height, from the top
#define BRM 0.24f               // the mouth's radius, of the largest
#define BGAP 0.46f              // from the basket's floor up to the mouth
static struct { uint16_t invr, ci; } prof[256];                // for each 256th of the height: 1 / radius, and the normal's part outwards
static struct { uint8_t ang, nz, rim; } ut[512];               // for each part of the radius: the angle round the axis, how much it faces the eye, and the light on its rim
typedef struct { at_t at[MAXN]; float ptop[258], pbot[258], psn[64], pcs[64], pgl[64], prad[65]; uint8_t ord[MAXN]; } cold_t;    // read once for a thing or for a column: in the large memory
static cold_t* cold;
#define psn cold->psn
#define pcs cold->pcs
#define pgl cold->pgl
#define ptop cold->ptop
#define pbot cold->pbot
#define prad cold->prad
static uint8_t gores[2][256];   // for an angle: gore << 4 | how dark (the seams)
static struct { int a, b, c, sel; } rw[64];
static uint16_t bpal[3 * 64];
static uint8_t cg[64];          // for a design's row and a gore: which of the 3 colours, times 64
static float radius(float t) {
    t = clampf(t, 0, 1); if (t < BT0) { const float q = (BT0 - t) / BT0; return sqrtf(maxf(0, 1 - q * q)); }
    return BRM + (1 - BRM) * cosf((t - BT0) / (1 - BT0) * (PI / 2));
}
static const float fabric[8][3][3] = {
    {{.85f, .10f, .07f}, {.95f, .72f, .08f}, {.08f, .22f, .70f}},      // red, yellow, blue
    {{.92f, .34f, .04f}, {.92f, .90f, .84f}, {.04f, .42f, .48f}},      // orange, white, teal
    {{.78f, .07f, .38f}, {.95f, .68f, .12f}, {.32f, .09f, .55f}},      // magenta, gold, purple
    {{.12f, .52f, .18f}, {.95f, .84f, .18f}, {.92f, .90f, .86f}},      // green, yellow, white
    {{.85f, .10f, .08f}, {.92f, .90f, .86f}, {.10f, .14f, .40f}},      // red, white, navy
    {{.08f, .28f, .75f}, {.92f, .90f, .86f}, {.92f, .52f, .08f}},      // blue, white, orange
    {{.96f, .60f, .08f}, {.80f, .13f, .08f}, {.42f, .07f, .30f}},      // amber, red, plum
    {{.08f, .52f, .58f}, {.95f, .80f, .32f}, {.82f, .18f, .34f}}};     // teal, sand, rose
// One pixel of the envelope. i: the 256th of its height; the rest is the same for a column. sun: there is
// light from the sun or the moon (the caller knows it: without, a pixel is less work).
typedef struct { const uint8_t* gt; int adxn, rot, sg, Xc, Rc, flo, E, sd, dz[4]; } bcol_t;
INLINE uint32_t bpix(const bcol_t* k, int i, int y, bool sun) {
    const int j = i >> 2; int u = k->adxn * prof[i].invr >> 11; if (u > 511) u = 511;
    const int g = k->gt[(k->rot + k->sg * ut[u].ang) & 255], nz = ut[u].nz;
    int L = rw[j].c * nz >> 8;
    if (sun) { L += rw[j].a + (k->Xc * prof[i].ci >> 8); if (L < k->flo) L = k->flo; L += k->E * nz >> 8; }
    L += rw[j].b + (k->Rc * ut[u].rim >> 8) - (g & 15) * k->sd + k->dz[y & 3]; L = L < 0 ? 0 : L > 16127 ? 16127 : L;
    return bpal[cg[rw[j].sel + (g >> 4)] + (L >> 8)];
}
// The envelope's columns x0 to x1. What they need is in bj, so that both cores can draw a large balloon:
// each takes a half of the columns, and they share only tables that nobody writes then.
#define BOTH 9000               // columns times rows from which both cores draw (an estimate: about 2 ms for one core on the badge)
typedef struct { const uint8_t* gt; float cx, R, yt, Hp, wd; int xa, xb, xm, SX, flo, E, sd, rot; bool sun; } bjob_t;
static bjob_t bj;
static HOT void bcols(int x0, int x1) {
    const float cx = bj.cx, R = bj.R, Hp = bj.Hp, iR = 1 / R, kt = 256 / Hp; const int dti = (int)(kt * 65536); const bool sun = bj.sun;
    for (int x = x0; x <= x1; x++) {
        const float dx = x + .5f - cx, adx = fabsf(dx), rho = adx * iR; float cov = R - adx + .5f, rc = rho * 256; if (cov <= 0) continue;
        if (cov > 1) cov = 1;
        if (rc > 252) rc = 252;
        const int ri = (int)rc; const float fr = rc - ri, y0 = bj.yt + dx * roll_, ya = y0 + (ptop[ri] + (ptop[ri + 1] - ptop[ri]) * fr) * Hp, yb = y0 + (pbot[ri] + (pbot[ri + 1] - pbot[ri]) * fr) * Hp;
        int T = (int)(clampf(ya, -8, H + 8) * 256), B = (int)(clampf(yb, -8, H + 8) * 256); const int lim = cut[x] << 8;
        if (T < 0) T = 0;
        if (B > lim) B = lim;
        if (T >= B) continue;
        const int A = (int)(cov * 256), sg = dx < 0 ? -1 : 1, xd = x & 3, ys = T >> 8, ye = (B - 1) >> 8;
        const bcol_t k = {bj.gt, (int)(minf(rho, 1) * 4096), bj.rot, sg, (int)(bj.SX * sg * minf(rho, 1)), (int)(bj.wd * clampf(.45f + sg * L_[0] * 1.2f + .5f * L_[2], .08f, 1)), bj.flo, bj.E, bj.sd, {bayer[xd] << 4, bayer[xd | 4] << 4, bayer[xd | 8] << 4, bayer[xd | 12] << 4}};
        int ti = (int)((ys + .5f - y0) * kt * 65536), y = ys; uint16_t* p = out_ + ys * W + x;
        for (;;) {      // a whole column: only its first and its last row are edges. A column at the side: every row.
            { const int i = ti >> 16, t0 = y << 8 > T ? y << 8 : T, b0 = (y + 1) << 8 < B ? (y + 1) << 8 : B; px(p, bpix(&k, i < 0 ? 0 : i > 255 ? 255 : i, y, true), (b0 - t0) * A >> 11); }
            if (y >= ye) break;
            y++; p += W; ti += dti;
            if (A < 256) continue;
            if (sun) for (; y < ye; y++, p += W, ti += dti) *p = (uint16_t)bpix(&k, ti >> 16, y, true);
            else for (; y < ye; y++, p += W, ti += dti) *p = (uint16_t)bpix(&k, ti >> 16, y, false);
        }
    }
}
static void bhalf(int core) { if (core) bcols(bj.xm + 1, bj.xb); else bcols(bj.xa, bj.xm); }
static void balloon(const obj_t* o, const at_t* a, float sz, uint32_t hz, int fk) {
    const float s = FL / a->f * sz, R = BR * s, Hp = BH * s, cx = a->sx, ym = a->sy - BGAP * s, yt = ym - Hp, shr = fabsf(roll_) * R;
    if (cx + R < 0 || cx - R >= W || a->sy + shr < 0 || yt - shr >= H) return;
    const uint32_t seed = hash3(ifloor(o->x * 2), ifloor(o->y * 2), 5);
    const int design = seed >> 8 & 7, ng = design == 1 || design == 7 ? 12 : 16, turn = seed >> 12 & 3; const uint8_t* const gt = gores[ng == 16];
    const float (*const fab)[3] = fabric[seed & 7];
    // the burner: it moves a little, and by day it lights nothing
    float fl1, fl2; sincos_fast(V->t * 23 + (seed >> 16 & 255), &fl1, &fl2);
    const float G = clampf(o->glow, 0, 1) * (.92f + .08f * fl1), geff = G * (1 - .75f * smooth(0, 9, V->sun));
    const float glc[3] = {2.6f * geff * fade_, 1.2f * geff * fade_, .24f * geff * fade_};
    const float dawn = smooth(-13, -3, V->sun) * (1 - smooth(-1, 4, V->sun)) * fade_ * (1 - .9f * geff) * .6f, dwc[3] = {1.35f * dawn + amb_[0], .46f * dawn + amb_[1], .16f * dawn + amb_[2]};     // the sky where the sun will come, on the rim that faces it
    const float Ya = lum(amb_) * .4f, Ys = lum(sun_), Yg = lum(glc) * .6f, Yd = lum(dwc) * .7f, tot = 1 / (Ya + Ys + Yg + Yd + 1e-4f); const bool sun = Ys > 1e-4f;
    const float wa = Ya * tot * 16128, ws = sun ? Ys * tot * (16128 / 1.3f) : 0, wg = Yg * tot * 16128, wd = Yd * tot * 16128, we = sun ? 0 : wa * .3f;     // without the sun the sky's light on the sides goes into c
    for (int j = 0; j < 64; j++) {
        rw[j].a = (int)(ws * (L_[1] * psn[j] + .3f)); rw[j].c = (int)(-ws * L_[2] * pcs[j] + wg * pgl[j] * .3f + we); rw[j].b = (int)(wa * (.35f + .35f * psn[j]) + wg * pgl[j] * .7f);
        int sh = 0, band = 0;
        switch (design) { case 2: case 7: sh = j >> 3; break; case 3: sh = j < 32 ? j >> 3 : 7 - (j >> 3); break; case 4: band = j >= 21 && j < 31; break; case 5: sh = (j >> 3 & 1) * 2; break; case 6: band = j < 9 || j > 57; break; }
        rw[j].sel = sh + band * 32;
    }
    for (int k = 0; k < 32; k++) {
        const int g = k % ng; int c, cb = 0;
        switch (design) { default: c = g & 1; break; case 1: case 7: c = g % 3; break; case 2: case 3: case 5: c = g >> 1 & 1; break; case 4: c = 0; cb = 1 + (g & 1); break; case 6: c = g & 1; cb = 2; break; }
        cg[k] = (c + turn) % 3 * 64; cg[32 + k] = (cb + turn) % 3 * 64;
    }
    for (int c = 0; c < 3; c++) {       // from the sky's light alone to all the light there is
        int v[3], d[3]; for (int i = 0; i < 3; i++) { const float al = fab[c][i], A = al * amb_[i] * .6f, K = al * (amb_[i] * .4f + sun_[i] + dwc[i] * .7f) + (.08f + al * (.37f + .55f * al)) * glc[i]; v[i] = (int)(minf(A, 1.9f) * 512 * 4096); d[i] = (int)(minf(K, 3.9f) * (512 * 4096 / 63.0f)); }
        for (int l = 0; l < 64; l++) {
            const int r = v[0] >> 12, g = v[1] >> 12, b = v[2] >> 12; v[0] += d[0]; v[1] += d[1]; v[2] += d[2];
            bpal[c * 64 + l] = fog(curve[r > 1023 ? 1023 : r] >> 3 << 11 | curve[g > 1023 ? 1023 : g] >> 2 << 5 | curve[b > 1023 ? 1023 : b] >> 3, hz, fk);
        }
    }
    const int SX = (int)(ws * L_[0]), flo = (int)(ws * 1.3f * .27f * maxf(0, L_[2])), E = sun ? (int)(wa * .3f) + flo * 2 / 5 : 0, sd = (int)(clampf((Hp - 14) * (1 / 40.0f), 0, 1) * 110);
    const float bear = (cx - W / 2) * (1 / FL); const int rot = (int)((o->yaw - V->yaw - bear / (1 + .28f * bear * bear)) * (256 / (2 * PI)) + o->phase * 32) & 255;     // a turn of its own in 8 of its cycles
    int xa = ifloor(cx - R), xb = ifloor(cx + R); if (xa < 0) xa = 0;
    if (xb > W - 1) xb = W - 1;
    cuts(xa, xb, (int)(yt - shr), (int)(a->sy + shr), a->f);
    bj = (bjob_t){gt, cx, R, yt, Hp, wd, xa, xb, (xa + xb) >> 1, SX, flo, E, sd, rot, sun};
    if ((xb - xa) * minf(Hp, H) > BOTH) plat_both(bhalf); else bcols(xa, xb);
    // the basket on its ropes, and the flame
    const float bw = .13f * s, bt = a->sy - .18f * s, mr = BRM * R * .9f, lf = (32 - fk) * (1 / 32.0f) * fade_;
    static const float wood[3] = {.30f, .17f, .07f}, rope[3] = {.035f, .03f, .025f};
    const float warm = geff * 1.2f; const uint16_t cb_ = fog(tone(wood[0] * (amb_[0] + sun_[0] * .6f + warm * 1.6f), wood[1] * (amb_[1] + sun_[1] * .6f + warm * .8f), wood[2] * (amb_[2] + sun_[2] * .6f + warm * .3f)), hz, fk), cr = fog(lit(rope, 1, .4f), hz, fk);
    if (s > 5) { const int al = (int)(clampf(s * .035f, .2f, 1) * 256); const float hw = maxf(.014f * s, .45f);
        for (int k = -1; k <= 1; k += 2) { line(cx + k * mr, ym + .1f * s + k * mr * roll_, hw, cx + k * bw * .9f, bt + k * bw * roll_, hw, cr, al); line(cx + k * mr * .4f, ym + .1f * s + k * mr * .4f * roll_, hw, cx + k * bw * .3f, bt + k * bw * .3f * roll_, hw, cr, al * 2 / 3); } }
    { const float hh = maxf(.09f * s, .5f), w = maxf(bw, .5f), yc = a->sy - .09f * s; spanx(cx - w, yc - w * roll_, hh, cx + w, yc + w * roll_, hh, cb_, (int)(clampf(bw * 2, .3f, 1) * 256));
      if (s > 16) { const float e = .012f * s + .5f; spanx(cx - w - e, bt + e * .5f - w * roll_, e, cx + w + e, bt + e * .5f + w * roll_, e, cr, 256); } }      // its rim
    if (geff > .02f) {
        const float I = 63 * minf(1, geff * 1.6f) * lf, y1 = bt - .04f * s, y3 = ym - .22f * s, w = .05f * s;
        if (w > .6f) {
            ray(1, y1, cx, w * .5f, I, y1 - .14f * s, cx, w, I, sh_fire); ray(1, y1 - .14f * s, cx, w, I, y3, cx, w * .2f, I * .4f, sh_fire);      // the flame: fire outside, white-yellow inside
            ray(1, y1, cx, w * .25f, I, y1 - .12f * s, cx, w * .5f, I, sh_warm); ray(1, y1 - .12f * s, cx, w * .5f, I, y3 + .08f * s, cx, w * .1f, I * .3f, sh_warm);
        }
        if (w < 1.2f) { const int x = (int)cx, y = (int)(ym + .12f * s), k = (int)(63 * minf(1, geff * 1.5f) * lf); if ((unsigned)x < W && (unsigned)y < H && y < cut[x]) { out_[y * W + x] = add565(out_[y * W + x], sh_warm[k]); if (y > 0 && w > .5f) out_[(y - 1) * W + x] = add565(out_[(y - 1) * W + x], sh_fire[k * 2 / 3]); } }     // small: a bright point
        // the light around it in the next picture: the envelope as a lantern, and the flame
        const float gk = geff * lf; const int n = (int)clampf(Hp * .25f, 1, 60); const float stp = Hp / n;
        for (int k = 0; k < n; k++) {
            const float t = (k + .5f) / n, rr = prad[(int)(t * 64)] * R, y = yt + t * Hp, amt = gk * (.35f + .65f * t * t) * minf(1, stp * .25f); const int m = (int)clampf(rr * .5f, 1, 60); const float wc = 2 * rr / m, am = amt * minf(1, wc * .25f);
            for (int q = 0; q < m; q++) glow_add((int)(cx - rr + (q + .5f) * wc), (int)y, (int)(62 * am), (int)(30 * am), (int)(8 * am));
        }
        { const float f = gk * minf(1, .25f + s * .06f); glow_add((int)cx, (int)(ym + .12f * s), (int)(60 * f), (int)(44 * f), (int)(16 * f)); }
    }
}

// ---- the bird ----
#define BIRD 0.36f              // half its span, in texels
static void bird(const obj_t* o, const at_t* a, float sz, uint32_t hz, int fk) {
    const float s = FL / a->f * sz, b = BIRD * s, cx = a->sx, cy = a->sy;
    if (cx < -2 * b - 2 || cx > W + 2 * b + 2 || cy < -2 * b - 2 || cy > H + 2 * b + 2 || b < .25f) return;
    if (!cut1((int)(cx - 1.6f * b - 2), (int)(cx + 1.6f * b + 2), cx, cy, a->f)) return;
    float sr, cr, sb, cbk, s1, c1, s2, c2; sincos_fast(o->yaw - V->yaw, &sr, &cr); sincos_fast(o->phase * (2 * PI), &s1, &c1); sincos_fast(o->phase * (2 * PI) - 1.0f, &s2, &c2);
    { float q, w; sincos_fast(o->phase * .7f + o->yaw * 3, &q, &w); sincos_fast(.3f * q, &sb, &cbk); }      // it rolls a little from side to side
    const float tx = (cx - W / 2) * (1 / FL), ty = (alt_ - o->h) / a->f;
    // the bird's own lines in the picture, for one unit (half the span): ahead, to its right, up
#define AX(dr, du, df, X, Y) const float X = ((dr) - tx * (df)) * b, Y = (-(du) - ty * (df)) * b + X * roll_
    AX(sr, 0, cr, Fx, Fy); AX(cr * cbk, sb, -sr * cbk, Rx, Ry); AX(-cr * sb, cbk, sr * sb, Ux, Uy);
    // the side that the eye sees, and the sun on it
    const float un[3] = {-cr * sb, cbk, sr * sb}, top = ty * un[1] - un[2] - tx * un[0] > 0 ? 1.0f : -1.0f, sunl = maxf(0, top * (un[0] * L_[0] + un[1] * L_[1] + un[2] * L_[2]));
    // a gull: white, the wings grey on top with dark tips. Against a low sun it is a dark shape.
    static const float white[3] = {.88f, .88f, .86f}, grey[3] = {.46f, .49f, .54f}, tip[3] = {.07f, .07f, .08f};
    const float dk = 1 - .93f * clampf(L_[2] * 1.6f - .4f, 0, 1) * (1 - smooth(6, 16, V->sun));
    const uint16_t cw = fog(lit(top > 0 ? grey : white, .8f * dk, (.25f + sunl) * dk), hz, fk), cb = fog(lit(white, dk, (.2f + .6f * sunl) * dk), hz, fk);
    const float a1 = .12f + .62f * s1, a2 = .05f + .80f * s2;
    if (b < 4) {        // far: a "v" that beats
        float q, w; sincos_fast(a1 * .7f + a2 * .6f, &q, &w);
        const float th = .75f + .06f * b; const int al = (int)(clampf(.62f + b * .13f, 0, 1) * 256); const uint16_t cf = fog(lit(white, .95f * dk, (.3f + sunl) * dk), hz, fk);     // far away a gull is white
        const uint16_t cu = fog(lit(grey, .45f * dk, 0), hz, fk);      // a darker line under each wing: the mark shows on light land too
        for (int k = -1; k <= 1; k += 2) {
            const float ex = cx + k * Rx * w + Ux * q * 1.1f - Fx * .12f, ey = cy + k * Ry * w + Uy * q * 1.1f - Fy * .12f;
            if (b > 1.3f) line(cx, cy + .9f, th, ex, ey + .9f, th * .7f, cu, al * 5 / 8);
            line(cx, cy, th, ex, ey, th * .7f, cf, al);
        }
        if (b > 1.8f) line(cx + Fx * .38f, cy + Fy * .38f, th, cx - Fx * .5f, cy - Fy * .5f, th, cb, al);
        return;
    }
    const float mt = maxf(.9f, .035f * b);     // a wing's least thickness
    lap_ = .5f;
    float rx = 0, ry = 0; const bool rim = lum(sun_) > .05f && b > 5 && L_[2] > .35f && V->sun > -2;     // the sun is ahead: its light comes round the edges
    if (rim) { const float dx = V->sunx - cx, dy = V->suny - cy, il = 1 / (sqrtf(dx * dx + dy * dy) + 1); rx = dx * il; ry = dy * il; }
    const uint16_t crim = fog(tone(sun_[0] * .8f, sun_[1] * .7f, sun_[2] * .6f), hz, fk); const int ra = (int)(clampf((b - 5) * .1f, 0, 1) * clampf((L_[2] - .35f) * 3, 0, 1) * 150);
#define EDGE(cx_, cy_, t) maxf(0, (fabsf((cx_) * rx + (cy_) * ry) + (t)) * .5f - .5f)      /* from a cross line's middle to its edge on the sun's side */
    // the tail: a fan
    sect(cx - Fx * .26f, cy - Fy * .26f, Rx * .10f, Ry * .10f, mt, cx - Fx * .60f, cy - Fy * .60f, Rx * .30f, Ry * .30f, mt, cw, 256);
    sect(cx - Fx * .60f, cy - Fy * .60f, Rx * .30f, Ry * .30f, mt, cx - Fx * .66f, cy - Fy * .66f, Rx * .20f, Ry * .20f, mt, cw, 256);
    // the wings: from the body to the wrist, and the hand in two pieces. Each piece has its own light.
    const float rv[3] = {cr * cbk, sb, -sr * cbk}, UL = un[0] * L_[0] + un[1] * L_[1] + un[2] * L_[2], RL = rv[0] * L_[0] + rv[1] * L_[1] + rv[2] * L_[2], UE = un[0] * tx - un[1] * ty + un[2], RE = rv[0] * tx - rv[1] * ty + rv[2];
    float q1, w1, q2, w2; sincos_fast(a1, &q1, &w1); sincos_fast(a2, &q2, &w2);
    for (int k = -1; k <= 1; k += 2) {
        static const float mf[4] = {-.03f, .05f, -.06f, -.21f}, ch[4] = {.40f, .30f, .19f, .02f}; float X[4], Y[4]; uint16_t c[3];
        X[0] = cx + k * Rx * .07f; Y[0] = cy + k * Ry * .07f;
        X[1] = X[0] + (k * Rx * w1 + Ux * q1) * .42f; Y[1] = Y[0] + (k * Ry * w1 + Uy * q1) * .42f;
        X[2] = X[1] + (k * Rx * w2 + Ux * q2) * .32f; Y[2] = Y[1] + (k * Ry * w2 + Uy * q2) * .32f;
        X[3] = X[2] + (k * Rx * w2 + Ux * q2) * .26f; Y[3] = Y[2] + (k * Ry * w2 + Uy * q2) * .26f;
        for (int i = 0; i < 2; i++) {
            const float cs = i ? w2 : w1, sn = i ? q2 : q1, side = cs * UE - k * sn * RE < 0 ? 1.0f : -1.0f, ka = (.72f + .28f * side * (cs * un[1] - k * sn * rv[1])) * dk, ks = (.12f + maxf(0, side * (cs * UL - k * sn * RL))) * dk;
            c[i] = fog(lit(side > 0 ? grey : white, ka, ks), hz, fk); if (i) c[2] = fog(lit(tip, ka, ks), hz, fk);
        }
        for (int i = 0; i < 3; i++) {
            const float x0 = X[i] + Fx * mf[i], y0 = Y[i] + Fy * mf[i], x1 = X[i + 1] + Fx * mf[i + 1], y1 = Y[i + 1] + Fy * mf[i + 1];
            sect(x0, y0, Fx * ch[i], Fy * ch[i], mt, x1, y1, Fx * ch[i + 1], Fy * ch[i + 1], i == 2 ? mt * .6f : mt, c[i], 256);
            if (rim) { const float e0 = EDGE(Fx * ch[i], Fy * ch[i], mt), e1 = EDGE(Fx * ch[i + 1], Fy * ch[i + 1], mt); line(x0 + rx * e0, y0 + ry * e0, .9f, x1 + rx * e1, y1 + ry * e1, i == 2 ? .5f : .9f, crim, ra); }     // on the edge towards the sun
        }
    }
    // the body, from the bill to the tail
    static const float bf[6] = {.52f, .41f, .30f, .10f, -.14f, -.32f}, bw[6] = {.01f, .105f, .095f, .19f, .15f, .07f};
    for (int i = 0; i < 5; i++) sect(cx + Fx * bf[i], cy + Fy * bf[i], 0, 0, maxf(bw[i] * b, i ? .9f : .3f), cx + Fx * bf[i + 1], cy + Fy * bf[i + 1], 0, 0, maxf(bw[i + 1] * b, .9f), cb, 256);
    if (b > 10) { static const float bill[3] = {.62f, .40f, .06f}; sect(cx + Fx * .53f, cy + Fy * .53f, 0, 0, .012f * b, cx + Fx * .44f, cy + Fy * .44f, 0, 0, .06f * b, fog(lit(bill, dk, (.3f + .5f * sunl) * dk), hz, fk), 256); }
    lap_ = 0;
    if (rim) { const float e = maxf(0, .19f * b * .5f - .5f); line(cx + Fx * .3f + rx * e * .55f, cy + Fy * .3f + ry * e * .55f, .9f, cx + Fx * .1f + rx * e, cy + Fy * .1f + ry * e, .9f, crim, ra); line(cx + Fx * .1f + rx * e, cy + Fy * .1f + ry * e, .9f, cx - Fx * .3f + rx * e * .4f, cy - Fy * .3f + ry * e * .4f, .9f, crim, ra); }
}

// ---- the wind turbine ----
#define TUR_H 8.6f              // the hub's height, texels
#define TUR_R 4.2f              // a blade's length
static void turbine(const obj_t* o, const at_t* a, float sz, uint32_t hz, int fk) {
    const float s = FL / a->f * sz, cx = a->sx, by = a->sy, ty = by - TUR_H * s, rp = (TUR_R + 1) * s;
    if (cx + rp < 0 || cx - rp >= W || by + 4 < 0 || ty - rp >= H || s * TUR_H < 1.5f) return;
    if (rp < 12) { if (!cut1((int)(cx - rp), (int)(cx + rp), cx, ty, a->f)) return; }
    else cuts((int)(cx - rp), (int)(cx + rp), (int)(ty - rp), (int)(by + 2), a->f);
    float sr, cr; sincos_fast(o->yaw - V->yaw, &sr, &cr);      // the way it faces, in the view: right and ahead
    static const float white[3] = {.80f, .82f, .84f}, grey[3] = {.55f, .57f, .60f};
    const float r0 = (cx - W / 2) * a->f * (1 / FL), u0 = o->h + TUR_H * sz - alt_, TR = TUR_R * sz;    // the tower's top in the eye's space
    const float face = cr < 0 ? 1.0f : -1.0f, sunl = maxf(0, face * (sr * L_[0] + cr * L_[2]));
    const bool front = cr < 0;      // the rotor is on the eye's side of the tower
    for (int pass = 0; pass < 2; pass++) {
        if ((pass == 0) == front) {     // the tower and the nacelle
            const float rb = .21f * s, rt = .12f * s;
            if (rb >= 1.6f) { static uint16_t pal[16]; uint8_t lev[33]; shades(pal, white, hz, fk, rb < 4); levels(lev); tower(cx, ty, rt, by, rb, pal, lev, NULL, 0, 1); }
            else { const float lt = .45f + .4f * maxf(0, -L_[2]) + .15f * fabsf(L_[0]); spany(ty, cx, maxf(rt, .4f), by, cx, maxf(rb, .5f), fog(lit(white, .85f, lt), hz, fk), (int)(clampf(rb * 2 + .25f, .35f, 1) * 256)); }
            float x0, y0, x1, y1; vp(r0 + sr * .65f * sz, u0 + .05f * sz, a->f + cr * .65f * sz, &x0, &y0); vp(r0 - sr * .85f * sz, u0 + .05f * sz, a->f - cr * .85f * sz, &x1, &y1);
            const float nt = maxf(.46f * s, .9f); line(x0, y0, nt * .8f, x1, y1, nt, fog(lit(grey, .9f, .35f + .5f * maxf(0, L_[1]) + .3f * maxf(0, -L_[2])), hz, fk), (int)(clampf(.46f * s + .2f, .3f, 1) * 256));
        } else {                        // the rotor
            const float hr = r0 + sr * .8f * sz, hf = a->f + cr * .8f * sz, q = FL / maxf(hf, .5f) * sz, txh = hr / maxf(hf, .5f), tyh = -u0 / maxf(hf, .5f);
            float hx, hy; vp(hr, u0, hf, &hx, &hy);
            for (int k = 0; k < 3; k++) {
                float sp, cp; sincos_fast((o->phase + k * (1 / 3.0f)) * (2 * PI), &sp, &cp);
                // along the blade: (cp across, sp up); its width goes the other way in the rotor's plane
                const float dr = cp * cr, du = sp, df = -cp * sr, wr = -sp * cr, wu = cp, wf = sp * sr;
                const float wxs = (wr - txh * wf) * q, wys = (-wu - tyh * wf) * q + wxs * roll_;       // a texel of width in the picture, near the hub
                static const float at_[3] = {.03f, .19f, 1}, wd[3] = {.14f, .34f, .06f}; float X[3], Y[3];
                for (int i = 0; i < 3; i++) vp(hr + dr * at_[i] * TR, u0 + du * at_[i] * TR, hf + df * at_[i] * TR, &X[i], &Y[i]);
                const float mt = maxf(.05f * s, .75f); const int al = (int)(clampf(.05f * s / .75f + .45f, 0, 1) * 256);
                const uint16_t c = fog(lit(white, .8f + .08f * sp, .22f + .78f * sunl + .05f * cp), hz, fk);
                sect(X[0], Y[0], wxs * wd[0], wys * wd[0], mt, X[1], Y[1], wxs * wd[1], wys * wd[1], mt, c, al);
                sect(X[1], Y[1], wxs * wd[1], wys * wd[1], mt, X[2], Y[2], wxs * wd[2], wys * wd[2], mt * .7f, c, al);
            }
            const float hb = maxf(.2f * s, .5f); spanx(hx - hb, hy, hb, hx + hb, hy, hb, fog(lit(white, .9f, .3f + .5f * sunl), hz, fk), (int)(clampf(.4f * s, .3f, 1) * 256));
        }
    }
    if (o->glow > .01f) {       // the red light on top
        float x, y; vp(r0 - sr * .3f * sz, u0 + .32f * sz, a->f - cr * .3f * sz, &x, &y);
        const float g = o->glow * fade_ * (32 - fk) * (1 / 32.0f); spark(x, y, maxf(.2f * s, 1.3f) * (1 + .5f * o->glow), 63 * g, sh_red);
        glow_add((int)x, (int)y, (int)(60 * g), (int)(6 * g), (int)(3 * g));
    }
}

// ---- the lighthouse ----
#define LH_TOP 2.75f            // the tower's top, texels over the foot
#define LH_LAMP 3.05f           // the lamp
static void lighthouse(const obj_t* o, const at_t* a, float sz, uint32_t hz, int fk) {
    const float s = FL / a->f * sz, cx = a->sx, by = a->sy, yl = by - LH_LAMP * s;
#define AT(h) (by - (h) * s)
    const float glow = clampf(o->glow, 0, 1), dim = (32 - fk) * (1 / 32.0f) * fade_;
    if (cx > -s && cx < W + s && AT(3.9f) < H && by + s > 0) {
        cuts((int)(cx - s), (int)(cx + s), (int)AT(3.9f), (int)(by + .2f * s), a->f);
        static const float white[3] = {.86f, .85f, .82f}, red[3] = {.72f, .07f, .05f}, dark[3] = {.10f, .10f, .11f}, roof[3] = {.34f, .06f, .05f}, rock[3] = {.19f, .17f, .15f};
        static uint16_t pal[5 * 16]; uint8_t lev[33]; static uint8_t band[65];
        { const bool few = s < 12; shades(pal, white, hz, fk, few); shades(pal + 16, red, hz, fk, few); shades(pal + 32, dark, hz, fk, few); shades(pal + 64, roof, hz, fk, few); levels(lev); }
        { const float g = glow * fade_; const uint16_t lampc = fog(tone(.05f * amb_[0] + 1.9f * g, .06f * amb_[1] + 1.6f * g, .09f * amb_[2] + .8f * g), hz, fk); for (int i = 0; i < 16; i++) pal[48 + i] = lampc; }
        for (int i = 0; i <= 64; i++) { const float t = i * (1 / 64.0f); band[i] = (t > .16f && t < .38f) || (t > .60f && t < .82f); }
        // the rock: a few slopes, dark
        static const float rx[11] = {-1.18f, -.95f, -.74f, -.55f, -.30f, -.04f, .24f, .42f, .63f, .86f, 1.08f}, rh[11] = {0, .09f, .30f, .25f, .47f, .52f, .45f, .29f, .34f, .11f, 0};
        const uint16_t cside = fog(lit(rock, .6f, .1f + .3f * maxf(0, -L_[2])), hz, fk);
        for (int i = 0; i < 10; i++) {      // each slope: its dark side, and on top of that the face that looks up, with its own light
            const float slope = (rh[i + 1] - rh[i]) / (rx[i + 1] - rx[i]), nl = 1 / sqrtf(1 + slope * slope), l = maxf(0, (-slope * L_[0] + L_[1] - .3f * L_[2]) * nl);
            const float xa = cx + rx[i] * s, xb = cx + rx[i + 1] * s, ta = AT(rh[i]) + rx[i] * s * roll_, tb = AT(rh[i + 1]) + rx[i + 1] * s * roll_, ba = by + .12f * s + rx[i] * s * roll_, bb = by + .12f * s + rx[i + 1] * s * roll_;
            const float da = minf(.17f * s, (ba - ta) * .55f) * .5f, db = minf(.17f * s, (bb - tb) * .55f) * .5f;
            spanx(xa, (ta + ba) * .5f, (ba - ta) * .5f, xb, (tb + bb) * .5f, (bb - tb) * .5f, cside, 256);
            spanx(xa, ta + da, da, xb, tb + db, db, fog(lit(rock, .7f + .5f * nl, l * 1.6f), hz, fk), 256);
        }
        tower(cx, AT(LH_TOP), .215f * s, AT(.30f), .33f * s, pal, lev, band, AT(LH_TOP), (LH_TOP - .30f) * s);
        tower(cx, AT(LH_TOP + .09f), .36f * s, AT(LH_TOP - .02f), .33f * s, pal + 32, lev, NULL, 0, 1);       // the gallery
        tower(cx, AT(LH_TOP + .46f), .18f * s, AT(LH_TOP + .09f), .18f * s, pal + 48, lev, NULL, 0, 1);       // the lamp's room
        tower(cx, AT(LH_TOP + .80f), 0, AT(LH_TOP + .46f), .27f * s, pal + 64, lev, NULL, 0, 1);              // the roof
        if (s > 8) {
            line(cx, AT(LH_TOP + .98f), .5f, cx, AT(LH_TOP + .78f), .5f, pal[32 + 4], 200);
            for (int k = -1; k <= 1; k++) line(cx + k * .18f * s, AT(LH_TOP + .46f), .5f, cx + k * .18f * s, AT(LH_TOP + .09f), .5f, pal[32 + 3], 160);     // the glass's bars
            line(cx - .36f * s, AT(LH_TOP + .24f), .4f, cx + .36f * s, AT(LH_TOP + .24f), .4f, pal[32 + 5], 150);       // the rail
        }
    }
    if (glow < .01f || dim < .05f) return;
    // the lamp, its two beams, and the flash when a beam points at the eye
    const float r0 = (cx - W / 2) * a->f * (1 / FL), u0 = o->h + LH_LAMP * sz - alt_, il = 1 / sqrtf(r0 * r0 + a->f * a->f), night = 1 - .96f * smooth(-7, 1, V->sun);
    const float Lb = clampf(.26f * a->f + 14, 40, 110) * sz;      // a far lighthouse has longer beams, so they stay long in the picture
    const int nb = (int)clampf(s * .8f + 5, 6, 12); const float inb = 1.0f / nb;     // a beam's pieces: fewer for a small one
    memset(cut, H, W);
    float flash = 0;
    for (int k = 0; k < 2; k++) {
        float sr, cr; sincos_fast(o->phase * (2 * PI) + k * PI - V->yaw, &sr, &cr);
        const float ce = -(sr * r0 + cr * a->f) * il, se = sqrtf(maxf(0, 1 - ce * ce)), I0 = 85 * glow * night * dim / maxf(.3f, se);
        { float f = maxf(0, ce); f *= f; f *= f; f *= f; f *= f; f *= f; f *= f; flash += f; }
        float px0 = 0, py0 = 0, h0 = 0, i0 = 0, f0 = 0;
        for (int j = 0; j <= nb; j++) {
            const float t = j * inb, d = t * t * .6f + t * .4f, len = d * Lb; float f = a->f + cr * len, r = r0 + sr * len, cutk = 1;
            if (f < 6) { if (j == 0) break; cutk = 0; f = 6; }
            float x, y; vp(r, u0, f, &x, &y); const float wd = .13f * sz + len * .03f, hw = clampf(wd * FL / f, 1.3f, 48), I = I0 * (1 - d) * sqrtf(sqrtf((1 - d) * .13f * sz / wd)) * cutk;
            if (j > 0) {
                const float dx = x - px0, dy = y - py0, ax = fabsf(dx), ay = fabsf(dy), hm = maxf(hw, h0) + 1;
                if (ax + ay > .3f && (ax < 3000 && ay < 3000)) {
                    const int xa = (int)(minf(x, px0) - (ax >= ay ? 1 : hm)), xb = (int)(maxf(x, px0) + (ax >= ay ? 1 : hm));
                    if (xb >= 0 && xa < W) {
                        cuts(xa, xb, (int)(minf(y, py0) - hm), (int)(maxf(y, py0) + hm), (f + f0) * .5f);
                        if (ax >= ay) { const float sl = 1 + .41f * (dy / dx) * (dy / dx); ray(0, px0, py0, h0 * sl, i0, x, y, hw * sl, I, sh_warm); }
                        else { const float sl = 1 + .41f * (dx / dy) * (dx / dy); ray(1, py0, px0, h0 * sl, i0, y, x, hw * sl, I, sh_warm); }
                    }
                }
            }
            px0 = x; py0 = y; h0 = hw; i0 = I; f0 = f;
            if (!cutk) break;
        }
    }
    if (cx < -40 || cx > W + 40 || yl < -40 || yl > H + 40) return;
    if (!cut1((int)cx - 45, (int)cx + 45, cx, yl, a->f)) return;
    flash = minf(flash, 1) * glow * dim;
    const float base = glow * dim * (.45f + .4f * night), rr = maxf(.2f * s, 1.3f);
    spark(cx, yl, rr * (1 + 1.5f * flash), 63 * minf(1, base + flash), sh_warm); spark(cx, yl, rr + 2.4f, 20 * base, sh_warm);
    if (flash > .02f) {
        const float len = (9 + minf(s, 30) * .9f) * flash * (.5f + .5f * night), I = 63 * minf(1, flash * 1.5f), w = maxf(1, .05f * s);
        ray(0, cx - len * 1.7f, yl - len * 1.7f * roll_, .3f, 0, cx, yl, w, I, sh_warm); ray(0, cx, yl, w, I, cx + len * 1.7f, yl + len * 1.7f * roll_, .3f, 0, sh_warm);
        ray(1, yl - len, cx, .3f, 0, yl, cx, w, I, sh_warm); ray(1, yl, cx, w, I, yl + len, cx, .3f, 0, sh_warm);
        spark(cx, yl, rr * 2 + len * .35f, 40 * flash, sh_warm);
    }
    { const float g = minf(1, base * .75f + flash); for (int k = -1; k <= 1; k++) glow_add((int)cx + 4 * k, (int)yl, (int)(62 * g), (int)(54 * g), (int)(30 * g)); glow_add((int)cx, (int)yl - 4, (int)(62 * g), (int)(54 * g), (int)(30 * g)); glow_add((int)cx, (int)yl + 4, (int)(62 * g), (int)(54 * g), (int)(30 * g)); }     // the lamp's light in the next picture
}

// ---- the boat ----
// A sailing boat. a: along it, from its middle to the bow; s: to starboard; u: up from the water. All in texels: it
// is 9 long and its masthead is 11 over the water.
// What it costs on the badge is first of all how much code it runs through: code that is not in the fast memory is
// read from the flash, 64 bytes at a time, when the cache does not have it, and a picture's work on the land throws it
// out again. So what is needed in many places stands once (ONCE: bp, bcol, sc), all that is drawn goes through the
// span functions that are in the fast memory, and a small boat takes the short way.
#define BOAT_M 11.0f
#define SEA_JUMP 50             // over open water land.c goes on in jumps of up to 47 texels and notes the far end's row for all of a jump
#define ONCE __attribute__((noinline))
typedef struct { float r0, u0, f0, sr, cr, heel, pit, hv, sz, m; } bfr_t;      // where it is and how it lies. m: 1, or -1 for its picture in the water
static bfr_t bf; static uint32_t bhz; static int bfk; static int8_t swob[64];
static ONCE void bp(float a, float s, float u, float* x, float* y) {
    const float sd = s + u * bf.heel;
    vp(bf.r0 + (a * bf.sr + sd * bf.cr) * bf.sz, bf.u0 + bf.m * (a * bf.pit - s * bf.heel + u + bf.hv) * bf.sz, bf.f0 + (a * bf.cr - sd * bf.sr) * bf.sz, x, y);
}
static ONCE uint16_t bcol(const float* a, float sk, float su, float w) {      // a colour in the sky's and the sun's light and in w of the lantern's, behind the haze
    return fog(tone(a[0] * (amb_[0] * sk + sun_[0] * su + w), a[1] * (amb_[1] * sk + sun_[1] * su + w * .7f), a[2] * (amb_[2] * sk + sun_[2] * su + w * .34f)), bhz, bfk);
}
static ONCE void sc(float a, float* s, float* c) { sincos_fast(a, s, c); }
// The first row of rows y0 to y1 in column x that the land hides at the distance d: H if none.
static int hid(int x, int y0, int y1, float d) {
    if (d < 1 || !land_hidden(x, y1, d)) return H;
    if (land_hidden(x, y0, d)) return 0;
    while (y1 - y0 > 1) { const int m = (y0 + y1) >> 1; if (land_hidden(x, m, d)) y1 = m; else y0 = m; }
    return y1;
}
// The same for the water's own rows (a picture in the water, a wake): the water of a row is as far as the row is under
// the horizon (hs: the eye's height over the water, in pixels at 1 texel), and only what is nearer than that hides
// it. Because of the jumps land_hidden() is asked for a point that no jump over this water reaches.
static int hidw(int x, int y0, int y1, float hs) {
    const float hx = hor_ + (x + .5f - W / 2) * roll_; if (y0 < (int)hx + 1) y0 = (int)hx + 1;
#define WROW(y) land_hidden(x, y, hs / ((y) + .5f - hx) - SEA_JUMP)
    if (y0 > y1 || !WROW(y1)) return H;
    if (WROW(y0)) return y0;
    while (y1 - y0 > 1) { const int m = (y0 + y1) >> 1; if (WROW(m)) y1 = m; else y0 = m; }
    return y1;
}
__attribute__((optimize("Os"))) static void boat(const obj_t* o, const at_t* a, float sz, uint32_t hz, int fk) {     // made small, not fast: see above; its pixels are the span functions' work
    const float s = FL / a->f * sz, cx = a->sx, yw = a->sy;       // pixels for a texel; the waterline's row under its middle
    if (s * BOAT_M < 2 || cx < -7 * s - 4 || cx > W + 7 * s + 4 || yw < -13 * s || yw > H + 12 * s) return;
    float sr, cr; sc(o->yaw - V->yaw, &sr, &cr); bhz = hz; bfk = fk;
    // its light: the sails' side that the eye sees. Against a low sun the boat is a black shape; at night the sails are dark, and warm from the lantern.
    const float glow = clampf(o->glow, 0, 1), dim = (32 - fk) * (1 / 32.0f) * fade_, nt = smooth(-8, -3, V->sun), dk = 1 - .95f * clampf(L_[2] * 1.6f - .4f, 0, 1) * (1 - smooth(6, 16, V->sun)), nd = dk * (.15f + .85f * nt);
    const float rx = (cx - W / 2) * a->f * (1 / FL), nr = .22f * sr + .975f * cr, nf = .22f * cr - .975f * sr, side = nr * rx + nf * a->f < 0 ? 1.0f : -1.0f, sl = side * (nr * L_[0] + nf * L_[2]), ks = (.26f + .50f * maxf(0, sl) + .26f * maxf(0, -sl)) * nd, lw = glow * fade_ * .11f;     // ks: the sun on the cloth, or through it; lw: the lantern's light on it
    static const float white[3] = {.92f, .91f, .88f}, hull[3] = {.045f, .06f, .10f}, spar[3] = {.15f, .12f, .09f}, foam[3] = {.80f, .88f, .95f};
    const uint16_t cs = bcol(white, .86f * nd, ks, lw), ch = bcol(hull, dk, .5f * dk, 0);
    const float hs = (alt_ - o->h) * FL, hxc = hor_ + (cx - W / 2) * roll_, far = hs / (a->f + SEA_JUMP - 2); const bool wet = alt_ > o->h + .3f, day = wet && glow < .5f && V->sun > -5 && s > .35f && dk > .25f;      // wet: the eye is over the water, so it sees what lies on it
    if (s < 2) {
        // A boat of a few pixels (under 22 high): the same picture by the short way. It does not rock and stands level
        // in the picture, the land hides all of it or nothing (asked at one point), its picture in the water is two
        // dim bands and its wake one line.
#define BX(a, q) (cx + ((a) * sr + (q) * cr) * s)      /* a place along the boat (a) and to starboard (q): its column */
#define BY(u) (yw - (u) * s)                            /* so high over the water: its row */
        const float xs = BX(-4.3f, 0), xb = BX(4.7f, 0), xm = BX(.6f, 0), xc = BX(-3.6f, .95f), xj = BX(1.1f, .2f), xk = BX(4.6f, 0), xw = day ? BX(-17, 0) : xc, pad = 1.15f * s * fabsf(cr), e = xb >= xs ? pad : -pad;
        const float l = minf(minf(xs, xb), minf(xc, xw)) - pad - 3, r = maxf(maxf(xs, xb), maxf(xc, xw)) + pad + 3; if (r < 0 || l > W - 1) return;
        { const int x = cx < 0 ? 0 : cx > W - 1 ? W - 1 : (int)cx, ym = (int)clampf(yw - 1, 0, H - 1), yf = ifloor(hxc + far) - 2;
          if (land_hidden(x, ym, a->f - SEA_JUMP) || (yf >= 0 && yf <= ym && land_hidden(x, yf, a->f))) return; }
        for (int i = l < 0 ? 0 : (int)l; i <= r && i < W; i++) cut[i] = H;
        if (day) line(xs, yw, maxf(.3f * s, 1), xw, yw + (xw - xs) * roll_, .5f, bcol(foam, 1, .3f + .5f * maxf(0, L_[1]), 0), (int)(dk * dk * 170));
        if (wet) { const float xf = (xk + xc) * .5f, hf = fabsf(xk - xc) * .5f + .3f, d = 10.5f * s, x1 = xf * .55f + xm * .45f; const int al = (int)(dim * (150 - 50 * nt)); const uint16_t cm = mix565(cs, 0, 9);
            spany(yw, xf, hf, yw + d * .45f, x1, hf * .55f, cm, al); spany(yw + d * .45f, x1, hf * .55f, yw + d, xm, .3f, cm, al * 2 / 5); }
        spanx(xs - e, BY(.42f), maxf(.42f * s, .7f), xb + e, BY(.5f), maxf(.5f * s, .7f), ch, 256);
        if (cr > 0) spanx(xj, BY(5.2f), 4.1f * s, fabsf(xk - xj) < 1 ? xj + (xk < xj ? -1 : 1) : xk, BY(1.05f), 0, mix565(cs, 0, 3), 256);
        spanx(xm, BY(6.0f), 4.7f * s, fabsf(xc - xm) < 1 ? xm + (xc < xm ? -1 : 1) : xc, BY(1.4f), 0, cs, 256);
        if (cr <= 0) spanx(xj, BY(5.2f), 4.1f * s, fabsf(xk - xj) < 1 ? xj + (xk < xj ? -1 : 1) : xk, BY(1.05f), 0, mix565(cs, 0, 3), 256);
        if (glow * dim < .03f) return;
        // at night: the lantern at the masthead, a small round light, and its light in the water
        const float g = minf(glow * dim, 1); const int lx = ifloor(xm), ly = ifloor(BY(BOAT_M)), n = wet ? (int)(17 * s) : 0, tick = (int)(V->t * 7);      // at a cut on the beat the film is brighter than 1 for a moment
        for (int k = 0; k < 9; k++) { const int x = lx + k % 3 - 1, y = ly + k / 3 - 1, v = (int)(g * (k == 4 ? 63 : k & 1 ? 34 : 14)); if ((unsigned)x < W && (unsigned)y < H && v) out_[y * W + x] = add565(out_[y * W + x], SHADE(sh_warm, x, y, v)); }
        if ((unsigned)lx < W && (unsigned)ly < H) glow_add(lx, ly, (int)(62 * g), (int)(50 * g), (int)(24 * g));
        for (int i = 1; i < n; i++) { const int on = bayer[(i * 5 + tick) & 15], x = lx + ((bayer[(i * 3 + (tick >> 1)) & 15] * i) >> 8), y = (int)(yw + i + (x + .5f - cx) * roll_), q = i * 11 < n * 6 ? 20 + 60 * i / n : 96 - 70 * i / n, v = (int)(g * q * (8 + on)) >> 5;
            if (on >= 4 && (unsigned)x < W && (unsigned)y < H && v > 0) out_[y * W + x] = add565(out_[y * W + x], SHADE(sh_warm, x, y, v > 63 ? 63 : v)); }
        return;
    }
    float s1, c1; sc(o->phase * (2 * PI), &s1, &c1); const uint16_t cj = bcol(white, .76f * nd, ks * .86f, lw * .6f);
    bf = (bfr_t){rx, o->h - alt_, a->f, sr, cr, .07f + .055f * s1, .022f * c1, .09f * c1, sz, 1};      // it heels to starboard, where its sails are, and rocks about that
    // the points that say how large it is in the picture
    float xs, ys, xb, yb, xt, yt, xtm, ytm; bp(-4.3f, 0, 0, &xs, &ys); bp(4.7f, 0, 0, &xb, &yb); bp(.6f, 0, BOAT_M, &xt, &yt);
    bf.m = -1; bp(.6f, 0, BOAT_M, &xtm, &ytm); bf.m = 1;
    const float pad = 1.15f * s * fabsf(cr), e = (xb >= xs ? pad : -pad), deep = maxf(ytm - (xtm - cx) * roll_ - yw, 2);     // pad: its width, seen from ahead or from behind; deep: the rows of its picture in the water
    const float bl = minf(minf(xs, xb), minf(xt, xtm)) - pad - 1.2f * s - 3, br = maxf(maxf(xs, xb), maxf(xt, xtm)) + pad + 1.2f * s + 3;
    if (br < 0 || bl >= W) return;
    float wk[3][4], wl = bl, wr = br, wt = yw;      // the wake: its two arms from the stern's corners, and the foam between them
    if (day) { for (int k = 0; k < 2; k++) { const float q = k ? 1.0f : -1.0f; bp(-4.1f, q * .55f, 0, &wk[k][0], &wk[k][1]); bp(-17, q * 4.2f, 0, &wk[k][2], &wk[k][3]); wl = minf(wl, wk[k][2] - 2); wr = maxf(wr, wk[k][2] + 2); wt = minf(wt, wk[k][3]); }
        bp(-4.2f, 0, 0, &wk[2][0], &wk[2][1]); bp(-7.2f, 0, 0, &wk[2][2], &wk[2][3]); }
    int nw = wet ? (int)minf(deep * 1.8f + 4, 110) : 0;      // the rows of its picture in the water
    // Hidden by the land, by columns (not each: the land's table is far away for the badge): where land_hidden() says
    // so for a row that open water cannot reach (the row of the water one jump behind the boat), it is land; else ask
    // for a point one jump nearer. What lies on the water is seen where the boat's waterline is seen and no nearer
    // land is in the way.
    uint8_t bc[W]; const int X0 = wl < 0 ? 0 : (int)wl, X1 = wr > W - 1 ? W - 1 : (int)wr; const float bsh = fabsf(roll_) * (wr - wl);
    { const int ya = (int)clampf(yt - bsh - 3, 0, H - 1), yb1 = (int)clampf(yw + 1, 0, H - 1), yv = (int)clampf(minf(wt, yw) - bsh - 2, 0, H - 1), yc = (int)clampf(yw + nw + bsh + 3, 0, H - 1), st = X1 - X0 > 96 ? 8 : 4;
      for (int x = X0; x <= X1; x += st) {
          const float hx = hor_ + (x + .5f - W / 2) * roll_; const int yf = ifloor(hx + far) - 2, wy = (int)(yw + (x + .5f - cx) * roll_);
          const bool land = yf >= 0 && land_hidden(x, yf < H ? yf : H - 1, a->f);
          const int vb = hid(x, ya, yb1 > wy + 1 ? yb1 : wy + 1 < H ? wy + 1 : H - 1, land ? a->f : a->f - SEA_JUMP), vw = !wet || (land && vb <= wy) ? 0 : hidw(x, yv, yc, hs);
          for (int i = x; i < x + st && i <= X1; i++) { bc[i] = vb; cut[i] = vw; }
      } }
    for (int j = 1; j <= 3 && nw; j++) {      // the water must go on towards the eye: the picture ends where land lies in the way (asked at three places)
        const float k = hs / (maxf(yw + nw * j * (1 / 3.0f) - hxc, 1) * a->f);
        if (land_height(V->x + (o->x - V->x) * k, V->y + (o->y - V->y) * k) > o->h + .05f) { nw = nw * (j - 1) / 3; break; }
    }
    // the wake: a light V on the water behind the stern, with foam between its arms at the stern. Not against the low sun: there the boat is one clean dark shape
    if (day) { const uint16_t cw = bcol(foam, 1, .3f + .5f * maxf(0, L_[1]), 0); const float w = maxf(.11f * s, .8f), ex = (wk[1][0] - wk[0][0]) * .7f, ey = (wk[1][1] - wk[0][1]) * .7f; const int al = (int)(dk * dk * 215);
        sect(wk[2][0], wk[2][1], ex, ey, .8f, wk[2][2], wk[2][3], ex * 1.2f, ey * 1.2f, .8f, cw, al / 2);
        for (int k = 0; k < 2; k++) line(wk[k][0], wk[k][1], w, wk[k][2], wk[k][3], w * .5f, cw, al * 3 / 4); }
    // Its picture in the water: the hull, the main sail and the jib, in bands of two rows that move as land.c's mirror
    // does (see the water there): d rows under the waterline the water shows what is d + p * (d + 4) / 512 rows deep,
    // a little to the side, and as much of it as land.c's mirror has in that row (by day a little more: a boat
    // without its picture floats in the air); a band that leans away shows none, so the ripples break the picture into
    // lines. The lantern's light in the water goes with the bands: a long column of short lines that come and go,
    // brightest where the lantern's own picture is.
    if (nw) { float mp[2][7], x0, y0, x1, y1, x2, y2; bf.m = -1;
        const float dark = 1 - smooth(-9, -3, V->sun), slope = .25f - .2f * dark, least = 15 + 7 * dark, fz = 8 / maxf(minf(deep * 1.5f, nw), 1), amp = (.9f + .2f * s) * (1 / 62.0f), ma = dim * (256 / 216.0f);
        const float I0 = glow * dim > .02f ? 60 * glow * dim * (16 / 23.0f) : 0, wd = minf(.25f * s, 1.5f), id = 1 / deep, sx = cx - .5f;
        const int ph = (int)(V->t * 40), yi = ifloor(yw), bh = 2, n = (int)minf(deep * 1.7f, nw), tick = (int)(V->t * 7), yq = (int)(yw * 256), rl = (int)(roll_ * 256);
        const uint16_t cm[2] = {mix565(cs, 0, 9), mix565(cj, 0, 9)};
#define LV(x, y) ((y) - ((x) - cx) * roll_)     /* a row of the picture as a row of the level picture */
        for (int k = 0; k < 2; k++) {      // the two sails: from the foot (so deep, its middle, its half width) to the head
            if (k) { bp(4.6f, 0, 1.05f, &x0, &y0); bp(1.1f, .45f, 1.3f, &x1, &y1); bp(1.15f, 0, 9.3f, &x2, &y2); } else { bp(.6f, 0, 1.3f, &x0, &y0); bp(-3.6f, .95f, 1.4f, &x1, &y1); bp(.55f, 0, 10.7f, &x2, &y2); }
            float* q = mp[k]; q[0] = maxf(LV((x0 + x1) * .5f, (y0 + y1) * .5f) - yw, 0); q[1] = (x0 + x1) * .5f; q[2] = fabsf(x1 - x0) * .5f + .3f; q[3] = maxf(LV(x2, y2) - yw, q[0] + .01f); q[4] = x2; q[5] = .3f; q[6] = 1 / (q[3] - q[0]);
        }
        bp(-4.3f, 0, .85f, &x0, &y0); bp(4.7f, 0, 1.05f, &x1, &y1); bf.m = 1;
        for (int i = 0; i < nw; i += bh) {
            const float dh = maxf(((yi + i) & ~1) + 1 - hxc, .5f); const int zq = (int)minf(hs / dh * 16, 32000), pl = ((int)cx - W / 2) * zq >> 8, p = swob[(zq + ph + (pl >> 1)) & 63] + swob[(zq + (zq >> 1) - ph - pl) & 63];
            const int al = (int)(maxf(27 - dh * slope, least) * maxf(8 - i * fz, 0) * (i < 3 ? 1 : clampf(.6f + p * (1 / 45.0f), 0, 1)) * ma);
            const float sd = p * minf(.25f + i * .07f, amp), d0 = i + p * (1 / 512.0f) * (i + 4 + bh * .5f), d1 = d0 + bh;      // this band shows the rows d0 to d1 of the picture
            if (!i) spanx(xs - e, (ys + y0) * .5f, maxf((y0 - ys) * .5f, .8f), xb + e, (yb + y1) * .5f, maxf((y1 - yb) * .5f, .8f), mix565(ch, 0, 8), al);
            if (al >= 10) for (int k = 0; k < 2; k++) { const float* q = mp[k]; const float t0 = maxf(d0, q[0]), t1 = minf(d1, q[3]); if (t1 <= t0) continue;
                const float u0 = (t0 - q[0]) * q[6], u1 = (t1 - q[0]) * q[6], xa = q[1] + (q[4] - q[1]) * u0 + sd, xc = q[1] + (q[4] - q[1]) * u1 + sd, ya = yw + i + (t0 - d0) + ((xa + xc) * .5f - cx) * roll_;
                spany(ya, xa, maxf(q[2] + (q[5] - q[2]) * u0, .45f), ya + (t1 - t0), xc, maxf(q[2] + (q[5] - q[2]) * u1, .45f), cm[k], al); }
            if (I0 > 0) for (int r = i ? i : 1; r < i + bh && r < n; r++) {
                const int on = bayer[(r * 5 + tick) & 15], to = bayer[(r * 3 + (tick >> 1) + 7) & 15]; if (on < 4) continue;
                const float q = (r + .5f) * id, pr = q < 1 ? .35f + .65f * q * q : 1 - (q - 1) * 1.45f, hw = .55f + wd * q * .7f, x = xt + sd + (to - 7.5f) * (.16f * wd) * q;
                const int I = (int)(I0 * pr * (8 + on) / maxf(1, hw * .7f)), L = (int)(maxf(x - hw, 0) * 256), R = (int)(minf(x + hw, W) * 256); if (I < 16 || L >= R) continue;
                for (int xx = L >> 8; xx <= (R - 1) >> 8; xx++) { const int yy = (yq + (r << 8) + (int)((xx - sx) * rl)) >> 8, c = (xx == L >> 8 ? 256 - (L & 255) : 256) - (xx == (R - 1) >> 8 ? 255 - ((R - 1) & 255) : 0), v = (I * c >> 8) + DOTS(xx, yy);
                    if ((unsigned)yy < cut[xx] && v >= 16) out_[yy * W + xx] = add565(out_[yy * W + xx], SHADE(sh_warm, xx, yy, v >> 4 > 63 ? 63 : v >> 4)); }
            }
        } }
    for (int x = X0; x <= X1; x++) cut[x] = bc[x];      // now what stands on the water
    // the hull from the stern to the bow, with a light line along its top; the cabin on it
    { float x0, y0, x1, y1, x2, y2, x3, y3; const float t = maxf(1.7f - .5f * s, .35f), w = maxf(.14f * s, .7f);
      bp(-4.0f, 0, 0, &x0, &y0); bp(-4.3f, 0, .82f, &x1, &y1); bp(4.15f, 0, 0, &x2, &y2); bp(4.7f, 0, 1.02f, &x3, &y3);
      sect((x0 + x1) * .5f - e, (y0 + y1) * .5f, x1 - x0, y1 - y0, t, (x2 + x3) * .5f + e, (y2 + y3) * .5f, x3 - x2, y3 - y2, t * .8f, ch, 256);
      line(x1 - e, y1 - t * .5f + w * .5f, w, x3 + e, y3 - t * .4f + w * .5f, w, bcol(white, .9f * nd, (.2f + .7f * maxf(0, L_[1])) * nd, 0), (int)(clampf(.5f + .1f * s, 0, 1) * 256));
      { bp(-2.1f, 0, .7f, &x0, &y0); bp(-2.0f, 0, 1.25f, &x1, &y1); bp(.9f, 0, .7f, &x2, &y2); bp(.6f, 0, 1.2f, &x3, &y3);
          sect((x0 + x1) * .5f - e * .45f, (y0 + y1) * .5f, x1 - x0, y1 - y0, .5f, (x2 + x3) * .5f + e * .45f, (y2 + y3) * .5f, x3 - x2, y3 - y2, .5f, bcol(white, .55f * nd, (.2f + .5f * maxf(0, L_[1])) * nd, 0), 256); }
      // the sails: each from an upright edge (the main sail's on the mast, the jib's before it) to its far corner (the end of the boom, the bow); the one that is farther from the eye first
      for (int k = 0; k < 2; k++) if ((k == 0) == (cr > 0)) {
          bp(4.6f, 0, 1.05f, &x0, &y0); bp(1.1f, .45f, 1.3f, &x1, &y1); bp(1.15f, 0, 9.3f, &x2, &y2); const float xe = (x1 + x2) * .5f;
          spanx(xe, (y1 + y2) * .5f, fabsf(y1 - y2) * .5f, fabsf(x0 - xe) < 1 ? xe + (x0 < xe ? -1 : 1) : x0, y0, 0, cj, 256);
      } else {
          bp(.6f, 0, 1.3f, &x0, &y0); bp(-3.6f, .95f, 1.4f, &x1, &y1); bp(.55f, 0, 10.7f, &x2, &y2); const float xe = (x0 + x2) * .5f;
          spanx(xe, (y0 + y2) * .5f, fabsf(y0 - y2) * .5f, fabsf(x1 - xe) < 1 ? xe + (x1 < xe ? -1 : 1) : x1, y1, 0, cs, 256);
      }
      { bp(.6f, 0, .7f, &x0, &y0); const float mw = maxf(.09f * s, .6f); line(x0, y0, mw, xt, yt, mw, bcol(spar, dk, .4f * dk, 0), (int)(clampf(.35f + .2f * s, 0, 1) * 256)); }      // the mast
      if (glow < .02f || dim < .05f) return;
      // at night: lit windows in the cabin, and a lantern at the masthead
      const float g = minf(glow * dim, 1), r = maxf(.22f * s, 1.5f);
      { const float ww = maxf(.2f * s, 1); bp(-1.6f, side * .6f, 1.0f, &x0, &y0); bp(.2f, side * .6f, .98f, &x1, &y1); line(x0, y0, ww, x1, y1, ww, tone(1.9f, 1.25f, .45f), (int)(g * 256));
          const int gx = (int)((x0 + x1) * .5f), gy = (int)((y0 + y1) * .5f); if ((unsigned)gx < W && gy < cut[gx]) glow_add(gx, gy, (int)(34 * g), (int)(22 * g), (int)(8 * g));
          spark(xt, yt, r + 3, 24 * g, sh_warm); }
      spark(xt, yt, r, 63 * g, sh_warm);
      if ((unsigned)(int)xt < W && yt < cut[(int)xt]) for (int k = 0; k < 2; k++) glow_add((int)xt + k, (int)yt, (int)(62 * g), (int)(50 * g), (int)(24 * g)); }
}

// ---- all of them, the far ones first ----
void obj_draw(uint16_t* out, const view_t* v, const obj_t* o, int n) {
    if (n <= 0 || v->fade <= .004f || !cold) return;
    if (n > MAXN) n = MAXN;
    out_ = out; V = v; cs_ = cosf(v->yaw); sn_ = sinf(v->yaw); roll_ = v->roll; hor_ = v->horizon; alt_ = v->alt; fade_ = v->fade;
    { const float e = maxf(v->sun, 2) * (PI / 180), ce = cosf(e), rel = SUN_AZ - v->yaw; L_[0] = ce * sinf(rel); L_[1] = sinf(e); L_[2] = ce * cosf(rel); }    // before the sun is up the light still comes from there
    for (int c = 0; c < 3; c++) { amb_[c] = v->amb[c] * fade_; sun_[c] = v->sunc[c] * fade_; }
    at_t* const at = cold->at; uint8_t* const ord = cold->ord; int m = 0;
    for (int i = 0; i < n; i++) {
        const float dx = o[i].x - v->x, dy = o[i].y - v->y, f = dx * cs_ + dy * sn_, r = dy * cs_ - dx * sn_;
        if (f < 1.5f || f > LFAR) continue;
        const float q = FL / f; at[i].f = f; at[i].sx = W / 2 + r * q; at[i].sy = hor_ + r * q * roll_ + (alt_ - o[i].h) * q;
        int j = m++; for (; j > 0 && at[ord[j - 1]].f < f; j--) ord[j] = ord[j - 1];
        ord[j] = i;
    }
    for (int j = 0; j < m; j++) {
        const int i = ord[j]; const at_t* a = &at[i]; const int k = (int)(a->f * (64 / LFAR)), fk = fogt[k > 64 ? 64 : k];
        if (fk >= 31 && o[i].kind != OBJ_LIGHTHOUSE) continue;
        const uint16_t hz = sky_haze((int)clampf(a->sx, 0, W - 1)); const float sz = o[i].size > 0 ? o[i].size : 1;
        switch (o[i].kind) {
            case OBJ_BIRD: bird(&o[i], a, sz, hz, fk); break;
            case OBJ_BALLOON: balloon(&o[i], a, sz, hz, fk); break;
            case OBJ_LIGHTHOUSE: lighthouse(&o[i], a, sz, hz, fk); break;
            case OBJ_TURBINE: turbine(&o[i], a, sz, hz, fk); break;
            case OBJ_BOAT: boat(&o[i], a, sz, hz, fk); break;
        }
    }
}

// ---- once ----
static void lights(uint16_t* t, float r, float g, float b) {    // a colour at 64 strengths, 4 times: the rests of the division go to dots
    for (int d = 0; d < 4; d++) for (int k = 0; k < 64; k++) { static const uint8_t th[4] = {8, 40, 56, 24}; const int R = (int)(r * 31 * k + th[d]) / 63, G = (int)(g * 63 * k + th[d]) / 63, B = (int)(b * 31 * k + th[d]) / 63; t[d << 6 | k] = (R > 31 ? 31 : R) << 11 | (G > 63 ? 63 : G) << 5 | (B > 31 ? 31 : B); }
}
bool obj_init(void) {
    if (!cold && !(cold = plat_big(sizeof(cold_t)))) return false;
    for (int i = 0; i <= 65; i++) { const float f = i * (1 / 64.0f); fogt[i] = (int)(32 * (1 - expf(-f * f * 3.2f)) + .5f); }
    lights(sh_warm, 1, .88f, .55f); lights(sh_red, 1, .08f, .04f); lights(sh_fire, 1, .62f, .18f);
    for (int i = 0; i <= 32; i++) { const float nx = (i - 16) * (1 / 16.0f); cyl[i] = sqrtf(maxf(0, 1 - nx * nx)); }
    for (int i = 0; i < 256; i++) {
        const float t = (i + .5f) / 256, e = .002f, r = maxf(radius(t), .03f), d = (radius(minf(t + e, 1)) - radius(maxf(t - e, 0))) / (minf(t + e, 1) - maxf(t - e, 0)) * (BR / BH), nl = 1 / sqrtf(1 + d * d);
        prof[i].invr = (int)(minf(1 / r, 31.9f) * 256); prof[i].ci = (int)(minf(nl / r, 31.9f) * 256);
        if ((i & 3) == 2) { psn[i >> 2] = d * nl; pcs[i >> 2] = nl; pgl[i >> 2] = .26f + .74f * powf(t, 1.35f); }
    }
    for (int i = 0; i <= 64; i++) prad[i] = radius(i * (1 / 64.0f));
    for (int i = 0; i < 64; i++) swob[i] = (int8_t)(31 * sinf(i * (2 * PI / 64)));      // the ripples of the water: the same table as land.c has
    for (int k = 0; k < 258; k++) {
        const float rho = minf(k * (1 / 256.0f), 1); ptop[k] = BT0 * (1 - sqrtf(1 - rho * rho));
        pbot[k] = rho <= BRM ? 1 : BT0 + (1 - BT0) * acosf((rho - BRM) / (1 - BRM)) * (2 / PI);
    }
    for (int k = 0; k < 512; k++) { const float u = (k + .5f) / 512; ut[k].ang = (int)(asinf(u) * (256 / (2 * PI)) + .5f); ut[k].nz = (int)(255 * sqrtf(1 - u * u)); const float e = 1 - sqrtf(1 - u * u); ut[k].rim = (int)(255 * e * sqrtf(e)); }
    for (int n = 0; n < 2; n++) for (int a = 0; a < 256; a++) { const float x = a * ((n ? 16 : 12) / 256.0f); const int g = (int)x; const float f = fabsf(2 * (x - g) - 1); gores[n][a] = g << 4 | (int)(15 * f * f * f); }
    return true;
}
