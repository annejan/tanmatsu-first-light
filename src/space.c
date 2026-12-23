// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// The first part: the stars, a planet from orbit, the sun over its edge, and the dive into the clouds.
//
// The planet is a real sphere. For the corners of each block of 8x8 pixels the code finds where the eye's
// ray meets it; inside a block it goes in straight steps. Near the edge, where that would bend, each pixel
// takes its own root from a table. The surface is a flat chart of the half of the planet that the film
// sees (looked at from far above its middle), so a place on the sphere becomes a place on the chart with
// two sums and no angles. The chart has the ground's colours, the clouds and the lamps of the towns, made
// from noise and from the film's own land at the start.
// The air and the light are a table by the sun's height at a place and by how flat the eye looks at it:
// made once by a walk through thin air that scatters blue and lets red through. The same table makes the
// blue line before the sun, the red and white arc at the first light, and the haze of the day.
// Where the sun comes up the chart has a bay, and the sea in it mirrors the low sun under the sun's place
// in the picture; the clouds throw long shadows away from the sun.
// In the dive the night side comes near: the moon's light on the clouds, the lamps between them. There a
// chart's texel grows far larger than a block: the chart is read at the corners only, and finer and finer
// noise from a small picture that repeats goes on top, as clouds on a shell of their own over the ground.
// Under the clouds lies the film's own land, far smaller than the chart's continents: a map of its heights
// (sea and land in the moon's light) and its towns as points of light, with roads between them. The eye
// falls the way the film's first shot over the land flies (demo_ways(0), asked at the first picture).
// Colours are 9 bits each until a pixel is written; a pattern of 32x32 thresholds takes them to the
// screen's 5 and 6 bits. Both cores take tiles of 80x24 and make them in their own RAM.
// Internal RAM: the two tiles (2 x 3840 bytes) and the thresholds (4096). All other tables are in PSRAM.
#include "demo.h"
#ifdef SPACE_DUMP
#include <stdio.h>     // tests on the PC only: tools/chart.sh
static size_t big_sum; static void* big_count(size_t n) { big_sum += n; return plat_big(n); }
#define plat_big big_count
static void setup(float t);
#endif
#define TW 80
#define TH 24
#define TXN (W / TW)
#define NT (TXN * (H / TH))
#define GX (TW / 8 + 1)
#define GY (TH / 8 + 1)
#define CW (W / 8 + 1)
#define CH 512                  // the chart's side, texels
#define CM (CH - 1)
#define SC (CH / 2)
#define CG (CH / 8 + 1)         // slow noise is made on a grid of every eighth texel
#define NL 128                  // steps of the sun's height in the table, by its sine: NA steps from LMIN to LA (the night), NB to LB (where the day comes: the light changes fast, so the steps are small), the rest to LC
#define LMIN -0.16f
#define LA -0.06f
#define LB 0.14f
#define LC 0.80f
#define NA 10
#define NB 78
#define LOFF 2621               // -LMIN, with 14 bits after the point
#define LAMPROW 5990            // where the sun is higher than this step (its sine -0.026) no lamp shows
#define LMN (CH / 8)            // the coarse map of where lamps are: its side
#define NLM 1200                // the same as a table for the pixels at the edge: a step for each 16 of that scale
#define ND 64                   // steps of the look: DOUT outside the edge (by the ray's height over the ground), then by the sine of the angle to the ground
#define DOUT 24
#define AIRTOP 0.034f           // planet's radius = 1; the air's light ends this high
#define HS 0.004f               // the air is 1/e as thick this high
#define TAU0 0.13f              // how much blue light the air takes straight down
#define SHADE 3.5f              // the night comes this much sooner than this air would let it: it is far too thick for its planet
#define DIN 0.035f              // further in than this from the edge a block goes in straight steps
#define DET 256                 // the fine noise's side
#define MWW 256                 // the Milky Way's map: along it, and across it from -0.5 to 0.5
#define MWH 64
#define MW0 32                  // steps are rounded down: a little room under and over a table's ends
#define NSTAR 6000
#define SCAP 1300                // stars in a picture, for each core
#define NVIS (2 * SCAP + 2000)    // stars and lamps in a picture
#define NNODE 5200
#define NLAMP 12288
#define TOWNS 120
#define GM 512                  // the land under the dive, as a map of its heights: this many places a side, two texels each
#define BAY 1.6f                // the bay under the sunrise: how deep, where its middle is (radians from the chart's middle along and across the orbit) and how long and wide
#define BAYX .46f
#define BAYY .01f
#define BAYA .34f
#define BAYB .15f
#define GLINT 1.4f
#define VEIL .6f
#define SUNUP 20                // a cloud's shadow: this much of a cloud's thickness (of 255) lower for each texel away from the sun
#define SEEN ((W / 8 + 2) * (H / 8 + 2))       // squares of the picture, with a border: the lamps in one ask once how much cloud is before them
#define TRS 14                  // around the dive's end the chart's lamps are the film's towns: this many texels of the chart
#define H0 0.13f                // the orbit's height
#define PHIK (60 * PI / 180)    // the chart's middle, along the orbit
#define LAT0 (42 * PI / 180)    // and its latitude
#define SCL 400.0f              // texels of the film's land for one radian on the planet
#define TITLE0 (T_SUN + .2f)    // while the title stands the lens spots stay out of its band
#define TITLE1 (T_DIVE - .8f)
#define FALL .91f               // the dive: the eye's height goes down e times in a little more than a second
#define AHEAD .1725f            // and it comes this far on the way, radians: a straight way down, 37 degrees steep
#define HC .0027f                // the clouds are this high over the ground in the dive (the planet's radius = 1)
#define LIFT 9.0f                // and the eye comes no nearer to them than a part of its own height: it falls along with their tops
#define SCL2 18000.0f            // under the dive lies the film's own land, far smaller than the continents: its texels for one radian
#define LGMIN (6 * 256)         // less glow of lamps than this (of 255 * 256) shows nothing in the dive
#define HZC 160                 // far away the night's clouds go into a haze: this much cloud (0 to 255)
#define HZS 154                 // and this light
#define KH (HZC * HZS >> 8)
#define LAYER(tp) (smooth(3, 6, tp) * (1 - smooth(14, 44, tp)))       // how much a layer of fine noise counts, by the pixels for its texel: its shapes must be neither too fine nor larger than the picture
static const int16_t damp[4] = {307, 250, 215, 190};       // how much each layer of fine noise adds to the clouds (256: as much as the chart): the finer ones not much less, so there are clouds of every size as the eye comes down
#ifndef NZMIN
#define NZMIN 1                 // the night's own way is for where a texel of the chart is this many pixels or more
#endif
#define SAMP 190                // and to their light and dark sides

typedef struct { float x, y, z; } v3;
INLINE v3 V(float x, float y, float z) { return (v3){x, y, z}; }
INLINE float dot(v3 a, v3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
INLINE v3 mad(v3 a, float ka, v3 b, float kb) { return V(a.x * ka + b.x * kb, a.y * ka + b.y * kb, a.z * ka + b.z * kb); }
INLINE v3 cross(v3 a, v3 b) { return V(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
INLINE v3 unitv(v3 a) { const float k = 1 / sqrtf(dot(a, a)); return V(a.x * k, a.y * k, a.z * k); }
typedef struct { v3 C, R, U, F; float h; } cam_t;
typedef struct { uint32_t mrb, mg, crb, cg, air, lk, hz, gl; } lt_t;     // the ground's light, the clouds' light, the air's own light, how much of the lamps shows, how much the night's haze hides (0 to 256)
typedef struct { int32_t D, nb, ud, vd, ld, u, v, li, di, mw, m, gz; } corner_t;     // m: pixels for a texel of the chart, where that is least; 8 bits after the point
typedef struct { int32_t A, S, B, Bs, lg, lf, u, v, gu, gv, gw; uint32_t lx, ly; } nz_t;       // a corner of the night in the dive: how much cloud, how light, how much lamp, the clouds' place, the ground's; how much of the land shows and the place on it
typedef struct { uint32_t col[5], sm[3]; uint8_t c[5]; bool sm_ok; } nze_t;      // a block of the dive's night gives its last column to the next: colours, clouds, the layer
typedef struct { int16_t x, y; uint16_t r, g, b; uint8_t big, kf, ha, kind; } vis_t;  // a star or a lamp in the picture: 1/16 pixels; colours with 8 bits after the point. big: 1 a star with a cross; 2 and more: a lamp, with a glow that many pixels wide less 2 (kf: how fast it falls; ha: how strong; kind: its colour)

static const v3 SUN = {0, 0, 1};       // where the sun is: the camera's orbit goes around the y axis
static const float kinds[5][3] = {{.72f, .82f, 1}, {1, 1, 1}, {1, .93f, .76f}, {1, .76f, .52f}, {1, .58f, .42f}};     // the stars' colours
static const float lampc[4][3] = {{1, .58f, .20f}, {1, .66f, .30f}, {1, .86f, .62f}, {.74f, .88f, 1}};       // the lamps': most are orange
static v3 A0, B0, K0, NP, G1, G2, G3;
static uint16_t *surf, *cloud, *det, *sqt, *pix[2], *out_, *node, *nnext, *head; static uint8_t *lamp, *lmax, *rnd, *mwmap, *spk; static lt_t* lt;
static float *invlen, *asn, *ext, *halo, *cgrid, *sx_, *sy_, *sz_, *si_, *towns_; static uint8_t *sc_, *st_, *lpk, *lps; static uint16_t *lpx, *lpy, *hw, *tacc, (*hcol)[64]; static uint8_t *seen, *hmap; static uint16_t *lmap, *lsum; static uint32_t* gt; static int nlamp, ntown;
static struct { float u0, v0, x0, y0, m[4], mi[4]; bool ok; } L;     // the land under the dive: the chart's place of the first shot's start, and from the chart's texels to the land's and back
static uint32_t dth[32 * 32];          // the thresholds: every pixel reads them, so they are in internal RAM
static uint32_t *mwtab, *ltab, *gnear, *gstk, *sptab, *dpal, *spkrow, (*ghost)[64];
static vis_t* vis; static int nnode, nstar, ntown; static uint16_t* tix;
static volatile int next_;
#define TAKE() __atomic_fetch_add(&next_, 1, __ATOMIC_RELAXED)
static void both(void (*f)(int)) { next_ = 0; plat_both(f); }
static struct {
    cam_t cam; v3 Cc, Lc, Sc, Ac, Bc, G1c, G2c, G3c; float c, uc, vc, lc, t, mwk, cc, hc2, lift; v3 Kc;
    int32_t uc16, vc16, lc14, cu, cv; int lamps, white, glare, nghost, glow, moon, coarse, gain; uint32_t deck, lx0, ly0; int32_t din, lu0, lv0;
    float sunx, suny, sunk, sunc[3], gh[5][3], gk, gdx, gdy;
} F;

// ---- colours with 9 bits each, and a bit over each to see when a sum is too much ----
#define GUARD 0x20080200u
#define DMAX 0x00f01c0fu        // the largest threshold of each colour
INLINE uint32_t deep(uint32_t r, uint32_t g, uint32_t b) { return r << 20 | g << 10 | b; }
INLINE uint32_t dadd(uint32_t a, uint32_t b) { const uint32_t s = a + b, m = s & GUARD; return (s | (m - (m >> 9))) & ~GUARD; }
static uint32_t deepf(float r, float g, float b) { return deep((uint32_t)(clampf(r, 0, 1) * 511), (uint32_t)(clampf(g, 0, 1) * 511), (uint32_t)(clampf(b, 0, 1) * 511)); }
INLINE uint16_t pack(uint32_t x, uint32_t d) { x += d; const uint32_t m = x & GUARD; x |= m - (m >> 9); return (uint16_t)((x >> 24 & 31) << 11 | (x >> 13 & 63) << 5 | (x >> 4 & 31)); }
INLINE uint16_t packq(uint32_t x, uint32_t d) { x += d; return (uint16_t)((x >> 24 & 31) << 11 | (x >> 13 & 63) << 5 | (x >> 4 & 31)); }     // for colours that are not near the top
INLINE uint32_t chance(uint32_t d) { return (d >> 16 & 0xf0) | (d & 15); }      // 0 to 255 from a pixel's threshold: it picks between two steps of a table

// ---- noise: a table of chance, and sums of it ----
INLINE float rn(int x, int y, int o) { return rnd[((y + o * 37) & 255) << 8 | ((x + o * 101) & 255)] * (1 / 255.0f); }
static float vnoise(float x, float y, int o) {
    const float x0 = floorf(x), y0 = floorf(y); const int xi = (int)x0, yi = (int)y0; float fx = x - x0, fy = y - y0; fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    return mixf(mixf(rn(xi, yi, o), rn(xi + 1, yi, o), fx), mixf(rn(xi, yi + 1, o), rn(xi + 1, yi + 1, o), fx), fy);
}
static float fbm(float x, float y, int n, int o) { float s = 0, a = .5f; for (int i = 0; i < n; i++, a *= .5f, x = x * 2.03f + 17, y = y * 2.03f + 31) s += a * vnoise(x, y, o + i); return s / (1 - a * 2); }
static float ex(float x) { x = clampf(x, 0, 15.99f) * 64; const int i = (int)x; return mixf(ext[i], ext[i + 1], x - i); }      // e to the power -x

// ---- the camera's way ----
static void camera(float t, cam_t* k) {
    const float s = maxf(t - T_DIVE, 0), fall = expf(-FALL * s * s / (s + 1)), h = H0 * fall, edge0 = acosf(1 / (1 + H0)), a = t - T_SUN;
    // Along the orbit. The sun is at the edge at T_SUN; after that the orbit is slow, so the sun stays under the title.
    // The dive is a straight way down to a place ahead on the night side. The eye looks a little higher than it falls,
    // so the planet's edge stays in the picture's top and turns into a horizon, and all streams away from a point under the middle.
    const float phi = PI / 2 - edge0 + ((a < 0 ? 1.1f * a : .5f * (a - s) + .9f * (1 - expf(-a * (1 / 1.5f)))) + .5f * (1 - expf(-s))) * (PI / 180) + AHEAD * (1 - fall);
    const float row = 180 - 28 * smooth(T_SUN + 1, T_DIVE, t), level = edge0 - atanf((row - H / 2) / FL);       // row: where the edge is in the middle column
    const float sh = .0008f * s * s; float s1, s2, s3, s4, s5, c_;
    sincos_fast(t * 47, &s1, &c_); sincos_fast(t * 71 + 1, &s2, &c_); sincos_fast(t * 53 + 2, &s3, &c_); sincos_fast(t * 83, &s4, &c_); sincos_fast(t * 41 + .5f, &s5, &c_);
    const float pitch = mixf(level, .50f, smooth(0, 3, s)) + sh * (s1 + .6f * s2), yaw = (-21 + .55f * t) * (PI / 180) + .10f * smooth(0, 6, s) + sh * .8f * (s3 + .5f * s4);
    const float roll = (-7 + .12f * t) * (PI / 180) + .20f * sinf(PI * smooth(0, 5.5f, s)) + sh * 1.2f * s5;
    const v3 up = V(sinf(phi), 0, -cosf(phi)), T = V(cosf(phi), 0, sinf(phi)), S = V(0, 1, 0);
    const v3 f1 = mad(T, cosf(yaw), S, sinf(yaw)), r1 = mad(S, cosf(yaw), T, -sinf(yaw));
    const v3 f2 = mad(f1, cosf(pitch), up, -sinf(pitch)), u2 = mad(up, cosf(pitch), f1, sinf(pitch));
    k->F = f2; k->R = mad(r1, cosf(roll), u2, sinf(roll)); k->U = mad(u2, cosf(roll), r1, -sinf(roll)); k->C = V(up.x * (1 + h), 0, up.z * (1 + h)); k->h = h;
}
INLINE v3 tocam(const cam_t* k, v3 a) { return V(dot(a, k->R), -dot(a, k->U), dot(a, k->F)); }      // x right, y down, z ahead
static v3 spin(v3 a, float w) { const float c = cosf(w), s = sinf(w); return mad(mad(a, c, cross(NP, a), s), 1, NP, dot(NP, a) * (1 - c)); }

// ---- once: the air ----
static const float BETA[3] = {.20f, .46f, 1.0f};
// What of the sun's light comes to a point z over the ground, where the sun stands at a height with sine l.
static void sunlight(float z, float l, float* T) {
    float tau;
    if (l >= 0) tau = TAU0 * ex(z / HS) / (l + sqrtf(2 * HS / PI));
    else { const float low = z - l * l * (.5f * SHADE); if (low < -.6f * HS) { T[0] = T[1] = T[2] = 0; return; }    // the ray goes down past the planet first
           tau = TAU0 * ex(maxf(low, 0) / HS) * sqrtf(PI / (2 * HS)) * (1 + smooth(0, sqrtf(2 * HS), -l)) + maxf(-low, 0) * (40 / HS); }
    for (int c = 0; c < 3; c++) T[c] = ex(BETA[c] * tau);
}
// A ray through the air: the light it gathers, and what is left of the light from behind. p: the ray's height over the
// ground where it is lowest, or (in) the sine of the angle at which it meets the ground. l0: the sun's height there.
static void airpath(bool in, float p, float l0, float* gain, float* left) {
    enum { NS = 20 }; const float top = 6 * HS, x1 = in ? -p + sqrtf(p * p + 2 * top) : sqrtf(2 * maxf(top - p, 0)), x0 = in ? 0 : -x1, dx = (x1 - x0) / NS;
    float tau = 0, T[3]; gain[0] = gain[1] = gain[2] = 0;
    for (int i = 0; i < NS; i++) {
        const float x = x1 - (i + .5f) * dx, z = (in ? x * p : p) + x * x * .5f, dt = TAU0 / HS * ex(z / HS) * dx;
        sunlight(z, l0 - .75f * x, T);                              // further along the ray is nearer to the sun
        for (int c = 0; c < 3; c++) gain[c] += BETA[c] * dt * T[c] * ex(BETA[c] * (tau + dt * .5f));
        tau += dt;
    }
    for (int c = 0; c < 3; c++) left[c] = ex(BETA[c] * tau);
}
INLINE float shown(float v) { return sqrtf(clampf(v, 0, 1)); }      // light to the screen's own scale
INLINE float lrow(float l) { return l < LA ? (l - LMIN) * (NA / (LA - LMIN)) : l < LB ? NA + (l - LA) * (NB / (LB - LA)) : NA + NB + (l - LB) * ((NL - NA - NB) / (LC - LB)); }      // the table's step for a height of the sun
INLINE float lof(float r) { return r < NA ? LMIN + r * ((LA - LMIN) / NA) : r < NA + NB ? LA + (r - NA) * ((LB - LA) / NB) : LB + (r - NA - NB) * ((LC - LB) / (NL - NA - NB)); }      // and back
static void air_rows(int core) {
    (void)core;
    for (int li; (li = TAKE()) < NL;) for (int di = 0; di < ND; di++) {
        const float l = lof(li + .5f); const bool in = di >= DOUT; const float p = in ? (di - DOUT + .5f) / 40.0f : (DOUT - di - .5f) * (AIRTOP / DOUT);
        float g[3], left[3], T[3], Tc[3]; airpath(in, p, l, g, left);
        const float dark = li < 2 ? 0 : smooth(-.14f, -.10f, l) * (in ? 1 : minf(1, (di + .5f) / 5));       // the first two steps are the night: nothing at all
        lt_t* e = &lt[li * ND + di];
        const float ka = in ? mixf(1.5f, VEIL, smooth(.02f, .30f, p)) : 1.5f;       // away from the edge the air's veil over the ground is thinner than it would be: the clouds and the sea show
        e->air = deepf(shown(g[0] * ka) * dark, shown(g[1] * ka) * dark, shown(g[2] * ka) * dark);
        e->mrb = e->mg = e->crb = e->cg = e->lk = e->hz = e->gl = 0; if (!in) continue;
        e->hz = (uint32_t)(256 * (1 - smooth(.10f, .40f, p)));      // p: the sine of the angle to the ground
        float Tg[3]; sunlight(0, l, T); sunlight(.7f * HS, l + .01f, Tc); for (int c = 0; c < 3; c++) { Tg[c] = T[c]; T[c] *= T[c]; Tc[c] *= Tc[c]; }       // the low sun on the ground and the clouds: redder than this thin air makes it
        const float lam = maxf(l, 0), sky = .05f * smooth(-.14f, .08f, l) * (li < 2 ? 0 : 1), day = lam * 1.25f / (lam * .35f + .65f), cl = clampf(l + .035f, 0, 1), cday = cl * 1.5f / (cl * .6f + .4f);
        static const float skyc[3] = {.45f, .62f, 1.0f};
        uint32_t m[3], cm[3];
        for (int c = 0; c < 3; c++) {
            m[c] = (uint32_t)(255 * shown((T[c] * day + skyc[c] * sky) * left[c]));
            cm[c] = (uint32_t)(255 * shown((Tc[c] * cday + skyc[c] * sky * 1.6f) * sqrtf(left[c])));
        }
        if (m[1] >= 3) { e->mrb = m[0] << 16 | m[2]; e->mg = m[1]; }       // next to nothing is nothing: then a pixel does not read the chart
        if (cm[1] >= 3) { e->crb = cm[0] << 16 | cm[2]; e->cg = cm[1]; }
        e->lk = (uint32_t)(255 * (1 - smooth(-.13f, -.03f, l)) * left[1]);
        // the sea mirrors the low sun: most where the eye looks along the water, and the air takes its part on both ways
        { const float gf = GLINT * smooth(-.04f, .03f, l) * smooth(.02f, .10f, p) * expf(-p * (1 / .35f)); uint32_t gc[3]; for (int c = 0; c < 3; c++) gc[c] = (uint32_t)(255 * clampf(gf * sqrtf(Tg[c] * left[c]), 0, 1));
          if (gc[0] >= 4) e->gl = gc[0] << 16 | gc[1] << 8 | gc[2]; }
    }
}

// ---- once: the chart ----
static const float LX = 214, LY = 620;      // which part of the film's land is under the camera's way: a coast with towns where the dive ends
INLINE void chart_at(float x, float y, float* qx, float* qy, float* sinlat) {    // where a place on the chart is: radians from its middle along and across the orbit
    float cu = (x - CH / 2) * (1.0f / SC), cv = (y - CH / 2) * (1.0f / SC), r2 = cu * cu + cv * cv;
    if (r2 > .985f) { const float k = sqrtf(.985f / r2); cu *= k; cv *= k; r2 = .985f; }
    const float f = r2 * 256; const int n = (int)f; const float a = mixf(asn[n], asn[n + 1], f - n);
    *qx = cu * a; *qy = cv * a; *sinlat = cv * cosf(LAT0) + sqrtf(1 - r2) * sinf(LAT0);
}
// 0: the sea; 1: the highest tops. Where the sun comes up the land is pushed down into a wide bay, so the sun has water to shine on,
INLINE float ground_at(float qx, float qy) {
    const float dx = (qx - BAYX) * (1 / BAYA), dy = (qy - BAYY) * (1 / BAYB), d = 1 - dx * dx - dy * dy;
    const float e = (land_height(LX + qx * SCL, LY + qy * SCL) - 20) * (1 / 100.0f); if (d <= 0) return e;
    const float b = e - BAY * d * d; return b > 0 ? b * (1 - .85f * smooth(0, .4f, d)) : b;       // and what stays over the water near it is low land: there the towns are
}
enum { C_N1, C_WX, C_WY, C_POP, C_BIG, C_LAND, C_N };
static void coarse_rows(int core) {
    (void)core;
    for (int j; (j = TAKE()) < CG;) for (int i = 0; i < CG; i++) {
        float qx, qy, sl, *o = cgrid + (j * CG + i) * C_N; chart_at(i * 8, j * 8, &qx, &qy, &sl); const float d = 3.5f / SCL;
        o[C_N1] = fbm(qx * 9 + 3, qy * 9 + 7, 3, 21); o[C_WX] = fbm(qx * 2.6f + 11, qy * 2.6f + 5, 2, 40) - .5f; o[C_WY] = fbm(qx * 2.6f + 31, qy * 2.6f + 17, 2, 44) - .5f;
        o[C_POP] = fbm(qx * 7 + 50, qy * 7 + 60, 3, 70); o[C_BIG] = fbm(qx * 1.3f + 9, qy * 1.3f + 2, 2, 60) - .5f;
        o[C_LAND] = ((ground_at(qx, qy) > .004f) * 2 + (ground_at(qx - d, qy - d) > .004f) + (ground_at(qx + d, qy - d) > .004f) + (ground_at(qx - d, qy + d) > .004f) + (ground_at(qx + d, qy + d) > .004f)) * (1 / 6.0f);
    }
}
static void chart_rows(int core) {
    (void)core;
    for (int j; (j = TAKE()) < CH;) for (int i = 0; i < CH; i++) {
        float qx, qy, sl, cf[C_N]; chart_at(i + .5f, j + .5f, &qx, &qy, &sl);
        { const float gx = (i + .5f) * .125f, gy = (j + .5f) * .125f; const int xi = (int)gx, yi = (int)gy; const float fx = gx - xi, fy = gy - yi, *a = cgrid + (yi * CG + xi) * C_N, *b = a + CG * C_N;
          for (int c = 0; c < C_N; c++) cf[c] = mixf(mixf(a[c], a[c + C_N], fx), mixf(b[c], b[c + C_N], fx), fy); }
        const float e = ground_at(qx, qy), n1 = cf[C_N1], fine = rnd[(j & 255) << 8 | (i & 255)] * (1 / 255.0f), lat = fabsf(sl) + (n1 - .5f) * .10f, land = cf[C_LAND];
        float r, g, b;
        if (e <= .003f) { const float sh = smooth(0, .7f, land); r = mixf(.010f, .03f, sh); g = mixf(.040f, .17f, sh); b = mixf(.115f, .24f, sh); }
        else {
            const float dry = smooth(.38f, .62f, n1 + .35f * (1 - fabsf(fabsf(sl) - .42f) * 5)), up = smooth(.16f, .46f, e + (n1 - .5f) * .1f), snow = smooth(.74f, .90f, e + (fine - .5f) * .06f + lat * .25f);
            r = mixf(.05f, .40f, dry); g = mixf(.13f, .31f, dry); b = mixf(.035f, .17f, dry);
            r = mixf(r, .27f, up); g = mixf(g, .23f, up); b = mixf(b, .19f, up);
            r = mixf(r, .86f, snow); g = mixf(g, .89f, snow); b = mixf(b, .93f, snow);
            const float sh = clampf(1 + (e - ground_at(qx + 2.4f / SCL, qy)) * 9, .55f, 1.5f); r *= sh; g *= sh; b *= sh;    // the sun is ahead
        }
        const float ice = smooth(.925f, .955f, lat + (e > .003f ? .02f : 0)); r = mixf(r, .88f, ice); g = mixf(g, .92f, ice); b = mixf(b, .96f, ice);
        r = shown(r) * 31 + fine; g = shown(g) * 63 + fine; b = shown(b) * 31 + fine;
        surf[j * CH + i] = (uint16_t)((int)clampf(r, 0, 31) << 11 | (int)clampf(g, 0, 63) << 5 | (int)clampf(b, 0, 31));
        // the clouds: noise that is pushed around by other noise, so it has streaks and swirls
        const float cn = fbm(qx * 6 + cf[C_WX] * 1.5f + 40, qy * 6 + cf[C_WY] * 1.5f + 40, 5, 50) + .10f * cf[C_BIG];
        cloud[j * CH + i] = (uint16_t)(255 * smooth(.46f, .70f, cn));
        // the lamps: on low land, most near the sea, in groups
        float lp = 0;
        if (e > .003f && ice < .3f) {
            const float bx = (qx - BAYX) * (1 / BAYA), by = (qy - BAYY) * (1 / BAYB), shore = smooth(-.1f, .25f, 1 - bx * bx - by * by);       // more towns on the bay's shore
            const float p = smooth(.40f, .72f, cf[C_POP] + (1 - land) * .35f - e * .9f + shore * .12f), u1 = unit(hash3(i, j, 5));
            if (u1 < p * p * .55f) lp = 90 + 165 * unit(hash3(i, j, 6)) * (.4f + .6f * p);
            lp += 30 * p * p;
        }
        lamp[j * CH + i] = (uint8_t)clampf(lp * (1 - cloud[j * CH + i] * (.85f / 255)), 0, 255);
    }
}
static void cloud_rows(int core) {     // the side of a cloud that faces the sun is light, the other side is in its shade. And where the lamps are, coarsely
    (void)core;
    for (int j; (j = TAKE()) < CH;) for (int i = 0; i < CH; i++) {
        const int c = cloud[j * CH + i] & 255, a = cloud[j * CH + ((i + 2) & CM)] & 255, b = cloud[j * CH + ((i - 2) & CM)] & 255; int s = 200 + (c - a) * 2 + (b - a) / 2 - (c >> 3), sh = 0;
        for (int k = 1; k <= 9; k++) { const int o = (cloud[j * CH + ((i + k) & CM)] & 255) - c - k * SUNUP; sh = o > sh ? o : sh; }       // the sun is low: a cloud nearer to it throws a long shadow, on lower cloud and on the ground
        s = s * (256 - (sh > 120 ? 120 : sh)) >> 8;
        cloud[j * CH + i] |= (uint16_t)((s < 70 ? 70 : s > 255 ? 255 : s) << 8);
        if (lamp[j * CH + i] > 12) lmax[(j >> 3) * (CH / 8) + (i >> 3)] = 1;      // less than that shows nothing
    }
}
static void det_rows(int core) {       // the fine noise: the same at both ends, so it can repeat
    (void)core;
    for (int j; (j = TAKE()) < DET;) for (int i = 0; i < DET; i++) {
        float s = 0, a = .5f;
        for (int o = 0, n = 4; o < 5; o++, n *= 2, a *= .78f) {       // the fine shapes nearly as strong as the wide ones: heaps of cloud, not veils
            const float x = i * (n / (float)DET), y = j * (n / (float)DET); const int xi = (int)x, yi = (int)y; float fx = x - xi, fy = y - yi; fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
#define PN(X, Y) (rnd[((((Y) & (n - 1)) + o * 53) & 255) << 8 | ((((X) & (n - 1)) + o * 29) & 255)] * (1 / 255.0f))
            s += a * mixf(mixf(PN(xi, yi), PN(xi + 1, yi), fx), mixf(PN(xi, yi + 1), PN(xi + 1, yi + 1), fx), fy);
        }
        det[j * DET + i] = (uint16_t)clampf(128 + (s * (1 / 1.617f) - .5f) * 640, 0, 255);
    }
}
static void det_shade(int core) {      // and its light and dark sides
    (void)core;
    for (int j; (j = TAKE()) < DET;) for (int i = 0; i < DET; i++) { const int c = det[j * DET + i] & 255, a = det[j * DET + ((i + 2) & (DET - 1))] & 255, s = 128 + (c - a) * 3; det[j * DET + i] |= (uint16_t)((s < 0 ? 0 : s > 255 ? 255 : s) << 8); }
}

// ---- once: the film's own land under the dive, and its towns as lamps ----
// When the cloud has taken the picture the eye is over the place where the film's first shot over the land begins, and it looks the way that shot flies.
// The director knows that place only after all parts are ready (demo_ways): so this is made at the first picture.
static void under_make(float x0, float y0, float way) {
    cam_t k; camera(T_NIGHT, &k); const float w = .006f * (T_NIGHT - T_SUN); const v3 A = spin(A0, w), B = spin(B0, w), up = unitv(k.C);
    L.u0 = dot(up, A) * SC + CH / 2; L.v0 = dot(up, B) * SC + CH / 2; L.x0 = x0; L.y0 = y0;
    float fu = dot(k.F, A), fv = dot(k.F, B); const float fl = 1 / sqrtf(fu * fu + fv * fv), sg = fu * dot(k.R, B) - fv * dot(k.R, A) > 0 ? 1 : -1; fu *= fl; fv *= fl;
    const float ru = -fv * sg, rv = fu * sg, cs = cosf(way), sn = sinf(way), sc = SCL2 / SC;      // ru, rv: the camera's right on the chart
    L.m[0] = sc * (cs * fu - sn * ru); L.m[1] = sc * (cs * fv - sn * rv); L.m[2] = sc * (sn * fu + cs * ru); L.m[3] = sc * (sn * fv + cs * rv);
    L.mi[0] = L.m[0] / (sc * sc); L.mi[1] = L.m[2] / (sc * sc); L.mi[2] = L.m[1] / (sc * sc); L.mi[3] = L.m[3] / (sc * sc);
}
INLINE float wrap(float d) { return d - 1024 * floorf(d * (1 / 1024.0f) + .5f); }      // the land repeats: the shortest way
static void lamp_put(float x, float y, int kind, int size) { if (nlamp >= NLAMP) return; lpx[nlamp] = (uint16_t)((int)(x * 64 + 65536 * 8) & 0xffff); lpy[nlamp] = (uint16_t)((int)(y * 64 + 65536 * 8) & 0xffff); lpk[nlamp] = (uint8_t)kind; lps[nlamp] = (uint8_t)size; if ((kind & 0x80) && ntown < TOWNS) tix[ntown++] = (uint16_t)nlamp; nlamp++; }
static void lamp_add(float x, float y, uint32_t h, int dim) {      // a lamp, if that place is land. Most are orange, some white
    if (nlamp >= NLAMP || land_height(x, y) < 20.4f) return;
    lamp_put(x, y, (int)((h & 3) | (14 + (h >> 8 & 15) - dim) << 2), 0);
}
static void lamps_make(void) {
    const int n = ntown = land_towns(towns_, TOWNS); int16_t near[TOWNS][3]; nlamp = 0;
    for (int i = 0; i < n; i++) {
        const float x = towns_[i * 3], y = towns_[i * 3 + 1], c = towns_[i * 3 + 2], R = 2.2f + .95f * sqrtf(c); const int bri = (int)(7 + c * .4f);
        lamp_put(x, y, 0x80 | (bri > 31 ? 31 : bri) << 2, (int)(R * 5));       // from far the town is one glow
        // the town: a close middle, and groups of houses around it
        for (int j = 0, want = (int)(c * 2.2f) + 4; j < want; j++) { const uint32_t h = hash3(i, j, 11); const float a = 2 * PI * unit(h), r = R * .55f * unit(hash(h + 1)) * (.25f + .75f * unit(hash(h + 2))); lamp_add(x + r * cosf(a), y + r * sinf(a) * .8f, hash(h + 3), 0); }
        for (int g = 0, ng = 2 + (int)(c * (1 / 9.0f)); g < ng; g++) {
            const uint32_t hg = hash3(i, g, 14); const float ga = 2 * PI * unit(hg), gr = R * (.45f + .75f * unit(hash(hg + 1))), gx = x + gr * cosf(ga), gy = y + gr * sinf(ga);
            for (int j = 0, want = 5 + (int)(hash(hg + 2) % 9); j < want; j++) { const uint32_t h = hash3(i * 64 + g, j, 15); lamp_add(gx + (unit(h) + unit(hash(h + 1)) - 1) * 2.4f, gy + (unit(hash(h + 2)) + unit(hash(h + 3)) - 1) * 2.4f, hash(h + 4), 3); }
        }
        float d0 = 1e9f, d1 = 1e9f, d2 = 1e9f; near[i][0] = near[i][1] = near[i][2] = -1;        // the three towns that are nearest
        for (int j = 0; j < n; j++) if (j != i) {
            const float dx = wrap(towns_[j * 3] - x), dy = wrap(towns_[j * 3 + 1] - y), d = dx * dx + dy * dy;
            if (d < d0) { d2 = d1; near[i][2] = near[i][1]; d1 = d0; near[i][1] = near[i][0]; d0 = d; near[i][0] = (int16_t)j; } else if (d < d1) { d2 = d1; near[i][2] = near[i][1]; d1 = d; near[i][1] = (int16_t)j; } else if (d < d2) { d2 = d; near[i][2] = (int16_t)j; }
        }
    }
    // roads with lamps between towns that are near, where the way is over land; each road bends a little. Near a town the lamps are closer
    for (int i = 0; i < n; i++) for (int q = 0; q < 3; q++) {
        const int j = near[i][q]; if (j < 0 || (j < i && (near[j][0] == i || near[j][1] == i || near[j][2] == i))) continue;      // that one made it already
        const float x = towns_[i * 3], y = towns_[i * 3 + 1], dx = wrap(towns_[j * 3] - x), dy = wrap(towns_[j * 3 + 1] - y), len = sqrtf(dx * dx + dy * dy); if (len > 230 || len < 8) continue;
        const uint32_t h = hash3(i, j, 13); const float bow = (unit(h) - .5f) * .34f * len; int sea = 0, all = 0;
#define ROAD(d) const float f = (d) / len, o = bow * sinf(PI * f) + 2.5f * sinf(f * len * .21f + (h & 7)), rx = x + dx * f - dy / len * o, ry = y + dy * f + dx / len * o;
        for (float d = 3; d < len; d += 4, all++) { ROAD(d) sea += land_height(rx, ry) < 20.4f; }
        if (sea * 6 > all) continue;
        for (float d = 3; d < len - 2;) { ROAD(d) const uint32_t hh = hash(h + (uint32_t)(d * 8)); const float e = minf(d, len - d); lamp_add(rx + (unit(hh) - .5f) * .8f, ry + (unit(hash(hh)) - .5f) * .8f, hash(hh + 1), e < 25 ? 3 : 7); d += e < 25 ? 2.0f : 4.5f; }
    }
#ifdef SPACE_DUMP
    fprintf(stderr, "lamps: %d in towns and on roads\n", nlamp);
#endif
    // and lamps of farms and harbours: on low land, most of them near the sea and near a town
    for (uint32_t i = 0; i < 7000 && nlamp < NLAMP - 16; i++) {
        const float x = unit(hash(i * 3 + 70001)) * 1024, y = unit(hash(i * 3 + 70002)) * 1024, e = land_height(x, y); if (e < 20.4f || e > 62) continue;
        const bool coast = land_height(x + 5, y) < 20 || land_height(x - 5, y) < 20 || land_height(x, y + 5) < 20 || land_height(x, y - 5) < 20; float dn = 1e9f;
        for (int j = 0; j < n; j++) { const float dx = wrap(towns_[j * 3] - x), dy = wrap(towns_[j * 3 + 1] - y); dn = minf(dn, dx * dx + dy * dy); }
        if (unit(hash(i * 3 + 70003)) > (coast ? .75f : .16f) * (.25f + .75f * smooth(90 * 90, 20 * 20, dn)) * smooth(62, 30, e)) continue;
        for (int j = 0, want = 1 + (int)(hash(i + 5) % 3); j < want; j++) lamp_add(x + unit(hash3((int)i, j, 16)) * 1.6f, y + unit(hash3((int)i, j, 17)) * 1.6f, hash3((int)i, j, 18), 6);
    }
}
// The land's heights for the dive: the sea under a half, the land over it, so the coast is a sharp line however near the eye is
static void hmap_rows(int core) {
    (void)core;
    for (int j; (j = TAKE()) < GM;) for (int i = 0; i < GM; i++) { const float e = land_height(i * 2 + 1, j * 2 + 1) - 20.4f; hmap[j * GM + i] = (uint8_t)clampf(128 + e * (e < 0 ? 9 : 1.4f), 0, 255); }
}
// and its colours in the moon's light, for 16 steps of how much of it shows through the clouds: black water (lighter where it is shallow), dark low land, grey hills, snow
static void ground_colours(void) {
    for (int k = 0; k < 16; k++) for (int i = 0; i < 256; i++) {
        const float a = k * (1 / 15.0f), t = (i - 128) * (1 / 127.0f), sh = smooth(.55f, 1, i * (1 / 128.0f)), up = smooth(.15f, .55f, t), snow = smooth(.70f, .95f, t); float r, g, b;
        if (i < 128) { r = .004f + .012f * sh; g = .012f + .030f * sh; b = .034f + .040f * sh; }
        else { r = mixf(mixf(.050f, .105f, up), .20f, snow); g = mixf(mixf(.078f, .112f, up), .23f, snow); b = mixf(mixf(.074f, .125f, up), .29f, snow); }
        gt[k << 8 | i] = deepf(r * a, g * a, b * a);
    }
}
// How many squares of the coarse map have lamps, left of and over each place: so a block of any size knows at once if there are lamps under it
static void lsum_make(void) { for (int y = 0; y < LMN; y++) for (int x = 0; x < LMN; x++) lsum[(y + 1) * (LMN + 1) + x + 1] = (uint16_t)(lmax[y * LMN + x] + lsum[y * (LMN + 1) + x + 1] + lsum[(y + 1) * (LMN + 1) + x] - lsum[y * (LMN + 1) + x]); }
// Near where the dive ends the chart's lamps are these towns, so the glow from far falls apart into the lamps that made it
static void towns_chart(void) {
    enum { RS = TRS, NS = 2 * RS + 1 }; uint16_t *const acc = tacc, *const soft = acc + NS * NS; memset(acc, 0, NS * NS * 4);
    for (int i = 0; i < ntown; i++) for (int c = 0; c < 9; c++) {
        const float dx = wrap(towns_[i * 3] - L.x0) + (c % 3 - 1) * 1024, dy = wrap(towns_[i * 3 + 1] - L.y0) + (c / 3 - 1) * 1024, u = L.u0 + L.mi[0] * dx + L.mi[1] * dy - (int)L.u0 + RS, v = L.v0 + L.mi[2] * dx + L.mi[3] * dy - (int)L.v0 + RS;
        if (u >= 0 && v >= 0 && u < NS && v < NS) acc[(int)v * NS + (int)u] += (uint16_t)(towns_[i * 3 + 2] * 60 + 200);
    }
    for (int j = 1; j < NS - 1; j++) for (int i = 1; i < NS - 1; i++) { const uint16_t* a = acc + j * NS + i; soft[j * NS + i] = (uint16_t)((a[0] * 4 + (a[-1] + a[1] + a[-NS] + a[NS]) * 2 + a[-NS - 1] + a[-NS + 1] + a[NS - 1] + a[NS + 1]) >> 4); }      // soft: a texel of the chart is a wide place
    for (int j = 0; j < NS; j++) for (int i = 0; i < NS; i++) {
        const int x = (int)L.u0 - RS + i, y = (int)L.v0 - RS + j; if ((unsigned)x >= CH || (unsigned)y >= CH) continue;
        const float w = smooth(RS, RS - 5, sqrtf((i - RS) * (i - RS) + (j - RS) * (j - RS))), a = minf(soft[j * NS + i] * .12f, 130) * (1 - (cloud[y * CH + x] & 255) * (.85f / 255)); uint8_t* o = &lamp[y * CH + x]; *o = (uint8_t)mixf(*o, a, w); if (*o > 12) lmax[(y >> 3) * (CH / 8) + (x >> 3)] = 1;
    }
}

// ---- once: the stars and the Milky Way ----
static float milky(float lon, float b) {     // how bright it is at a place: lon 0 to 1 along it (the bright middle at .5), b across it
    const float mid = 1 - 2 * fabsf(lon - .5f), w = .085f + .11f * mid * mid + .03f * vnoise(lon * 14, 3, 80), band = ex(b * b / (2 * w * w));
    const float n = fbm(lon * 46, b * 23 + 9, 3, 84), rb = b - .018f - .05f * (vnoise(lon * 21, 7, 88) - .5f), rift = ex(rb * rb / (2 * .03f * .03f)) * smooth(.25f, .7f, fbm(lon * 60 + 5, b * 30, 2, 90));
    return clampf(band * (.35f + .65f * mid) * (.45f + 1.0f * n) * (1 - .8f * rift), 0, 1);
}
static void stars_make(void) {
    enum { NK = 22 }; cam_t k[NK]; for (int i = 0; i < NK; i++) camera(i < 14 ? i * 2 : i < 19 ? 26 + (i - 13) * .3f : i + 9, &k[i]);     // often where the camera turns fast
    G1 = unitv(mad(k[4].F, 1, k[4].U, .22f)); G3 = unitv(cross(G1, mad(k[4].R, .88f, k[4].U, .47f))); G2 = cross(G3, G1);     // at 8 s the Milky Way crosses the picture, from low on the left to high on the right
    for (int y = 0; y <= MWH; y++) for (int x = 0; x < MWW; x++) mwmap[y * MWW + x] = (uint8_t)(255 * milky(x * (1.0f / MWW), (y - MWH / 2) * (1.0f / MWH)));
    nstar = 0;
    for (uint32_t i = 0; nstar < NSTAR && i < 40000; i++) {
        const float z = 2 * unit(hash(i * 5 + 1)) - 1, a = 2 * PI * unit(hash(i * 5 + 2)), r = sqrtf(1 - z * z); const v3 s = V(r * cosf(a), r * sinf(a), z);
        const float gb = dot(s, G3); if (unit(hash(i * 5 + 3)) > .2f + .8f * expf(-gb * gb / (2 * .17f * .17f))) continue;
        bool seen = false;      // only the stars that the film's camera ever sees
        for (int j = 0; j < NK && !seen; j++) { const float f = dot(s, k[j].F); seen = f > .5f && fabsf(dot(s, k[j].R)) < f * ((W / 2 + 30) / FL) && fabsf(dot(s, k[j].U)) < f * ((H / 2 + 30) / FL); }
        if (!seen) continue;
        const float f = unit(hash(i * 5 + 4)), f2 = f * f, f4 = f2 * f2, f16 = f4 * f4 * f4 * f4, kc = unit(hash(i * 5 + 5)); const int n = nstar++;
        sx_[n] = s.x; sy_[n] = s.y; sz_[n] = s.z; si_[n] = 13 + 26 * f4 + 1100 * f16; st_[n] = (uint8_t)(255 * (1 - f4));
        sc_[n] = kc < .16f ? 0 : kc < .56f ? 1 : kc < .80f ? 2 : kc < .94f ? 3 : 4;
    }
}

// ---- once: a pattern of thresholds with no clumps and no lines: each next one goes where the others are farthest ----
static void dither_make(void) {
    float* const en = asn + 258; uint8_t* const used = (uint8_t*)(en + 1024); memset(used, 0, 1024);
    float ker[49]; for (int i = 0; i < 49; i++) { const int dx = i % 7 - 3, dy = i / 7 - 3; ker[i] = expf(-(dx * dx + dy * dy) / (2 * 1.5f * 1.5f)); }
    for (int i = 0; i < 1024; i++) en[i] = unit(hash(i + 99)) * 1e-3f;
    for (uint32_t n = 0; n < 1024; n++) {
        int best = 0; float m = 1e9f; for (int i = 0; i < 1024; i++) if (!used[i] && en[i] < m) { m = en[i]; best = i; }
        used[best] = 1; dth[best] = deep(n >> 6, 7 - (n >> 7), ((n * 5 + 3) & 1023) >> 6); const int bx = best & 31, by = best >> 5;
        for (int i = 0; i < 49; i++) en[((by + i / 7 - 3) & 31) << 5 | ((bx + i % 7 - 3) & 31)] += ker[i];
    }
}
// the sun's rays in the lens: six, and six thin ones between them
static void spike_rows(int core) {
    (void)core; static const float ln[6][3] = {{12, 46, 1}, {72, 34, .8f}, {132, 40, .9f}, {42, 16, .45f}, {102, 13, .4f}, {162, 18, .45f}};
    for (int y; (y = TAKE()) < 256;) for (int x = 0; x < 256; x++) {
        const float dx = x - 127.5f, dy = y - 127.5f, r2 = dx * dx + dy * dy; float s = 0;
        for (int i = 0; i < 6; i++) { const float cs = cosf(ln[i][0] * (PI / 180)), sn = sinf(ln[i][0] * (PI / 180)), al = fabsf(dx * cs + dy * sn), d = dx * sn - dy * cs, w = .55f + al * .014f; s += ln[i][2] * ex(d * d / (w * w)) * ex(al / ln[i][1]); }
        spk[y * 256 + x] = (uint8_t)(255 * clampf(s, 0, 1) * (1 - smooth(110 * 110, 127 * 127, r2)));
    }
}

bool space_init(void) {
    surf = plat_big((CH * CH + CH + 2) * 2); cloud = plat_big((CH * CH + CH + 2) * 2); lamp = plat_big(CH * CH + CH + 2); lmax = plat_big((CH / 8) * (CH / 8)); det = plat_big((DET * DET + DET + 2) * 2);
    rnd = plat_big(65536); lt = plat_big(sizeof(lt_t) * NL * ND); mwmap = plat_big(MWW * (MWH + 2)); spk = plat_big(65536);
    sqt = plat_big(4096 * 2); ext = plat_big(1025 * sizeof(float)); invlen = plat_big(sizeof(float) * CW * (H / 8 + 1)); halo = plat_big(sizeof(float) * 3 * 1024);
    mwtab = plat_big(64 * 4); ltab = plat_big(256 * 4); dpal = plat_big(512 * 4); spkrow = plat_big(256 * 4); gnear = plat_big((1024 + 1024 + 256) * 4); ghost = plat_big(5 * 64 * 4); head = plat_big(NT * 2);
    sx_ = plat_big(NSTAR * 4); sy_ = plat_big(NSTAR * 4); sz_ = plat_big(NSTAR * 4); si_ = plat_big(NSTAR * 4); sc_ = plat_big(NSTAR); st_ = plat_big(NSTAR);
    vis = plat_big(sizeof(vis_t) * NVIS); node = plat_big(NNODE * 2); nnext = plat_big(NNODE * 2);
    lpx = plat_big(NLAMP * 2); lpy = plat_big(NLAMP * 2); lpk = plat_big(NLAMP); lps = plat_big(NLAMP); towns_ = plat_big(TOWNS * 12); hw = plat_big(64 * 2); hcol = plat_big(4 * 64 * 2); tix = plat_big(TOWNS * 2); lmap = plat_big(NLM * 2); lsum = plat_big((LMN + 1) * (LMN + 1) * 2); seen = plat_big(2 * SEEN); tacc = plat_big((2 * TRS + 1) * (2 * TRS + 1) * 4); hmap = plat_big(GM * GM); gt = plat_big(16 * 256 * 4);
    for (int i = 0; i < 2; i++) pix[i] = plat_fast(TW * TH * 2);
    if (!surf || !cloud || !lamp || !lmax || !det || !rnd || !lt || !mwmap || !spk || !sqt || !ext || !invlen || !halo || !mwtab || !ltab || !dpal || !spkrow || !gnear || !ghost || !head
        || !sx_ || !sy_ || !sz_ || !si_ || !sc_ || !st_ || !vis || !node || !nnext || !lpx || !lpy || !lpk || !lps || !towns_ || !hw || !hcol || !tix || !lmap || !lsum || !seen || !tacc || !hmap || !gt || !pix[0] || !pix[1]) return false;
    gstk = gnear + 1024; sptab = gstk + 1024;
    for (int i = 0; i < 65536; i++) rnd[i] = (uint8_t)(hash((uint32_t)i * 2654435761u + 12345) >> 13);
    for (int i = 0; i <= 1024; i++) ext[i] = expf(-i / 64.0f);
    // What only the start needs is in the room of the fine noise, which is made last: the slow noise's grid, a table for the chart, the thresholds' work room
    _Static_assert(sizeof(float) * (CG * (CG + 1) * C_N + 258 + 1024) + 1024 <= (DET * DET + DET + 2) * 2, "the start's tables do not fit");
    cgrid = (float*)det; asn = cgrid + CG * (CG + 1) * C_N;
    for (int i = 0; i <= 257; i++) { const float r = sqrtf(minf(i / 256.0f, 1)); asn[i] = r < 1e-4f ? 1 : asinf(r) / r; }
    for (int i = 0; i < 4096; i++) sqt[i] = (uint16_t)(sqrtf((i + .5f) / 16384) * 65536);
    for (int y = 0; y <= H / 8; y++) for (int x = 0; x < CW; x++) { const float dx = x * 8 - W / 2, dy = y * 8 - H / 2; invlen[y * CW + x] = 1 / sqrtf(dx * dx + dy * dy + FL * FL); }
    A0 = V(cosf(PHIK), 0, sinf(PHIK)); B0 = V(0, 1, 0); K0 = V(sinf(PHIK), 0, -cosf(PHIK)); NP = mad(K0, sinf(LAT0), B0, cosf(LAT0));
    dither_make();
    stars_make();
    lamps_make(); both(hmap_rows); ground_colours();
    for (int i = 0; i < NLM; i++) { const float r = lrow((i * 16 + 8 - LOFF) * (1 / 16384.0f)) * 256; lmap[i] = (uint16_t)clampf(r, 0, NL * 256 - 257); }
    for (int i = 0; i < 64; i++) { const float m = i * (1 / 63.0f); mwtab[i] = deepf(m * (.20f + .16f * m), m * (.21f + .10f * m), m * .34f); }
    for (int i = 0; i < 64; i++) { hw[i] = (uint16_t)(256 * expf(-i / 8.0f)); for (int c = 0; c < 4; c++) hcol[c][i] = (uint16_t)((int)(lampc[c][0] * i * (31 / 63.0f) + .5f) << 11 | (int)(lampc[c][1] * i + .5f) << 5 | (int)(lampc[c][2] * i * (31 / 63.0f) + .5f)); }
    both(air_rows); both(coarse_rows); both(chart_rows); both(cloud_rows); lsum_make(); both(det_rows); both(det_shade); both(spike_rows);
    for (int y = 0; y < 256; y++) { uint32_t m = 0; for (int x = 0; x < 256; x++) if (spk[y * 256 + x]) m |= 1u << (x >> 3); spkrow[y] = m; }
    for (int i = 0; i < 1024; i++) {        // the glare's shapes: by the distance's square (to 64 pixels), how white it is there, and the streak
        const float r2 = i * 4 + 2, r = sqrtf(r2);
        halo[i] = (3.2f * expf(-r2 / 14) + .75f / (1 + r2 * (1 / 60.0f)) + .34f * expf(-r * (1 / 22.0f))) * (1 - smooth(26, 48, r)); halo[1024 + i] = expf(-r * (1 / 30.0f)); halo[2048 + i] = .5f / powf(1 + i * .18f, 1.25f);
    }
    return true;
}

// ---- each picture: what does not change over it ----
static void setup(float t) {
    cam_t* const k = &F.cam; camera(t, k); F.t = t;
    const float w = .006f * (t - T_SUN); const v3 A = spin(A0, w), B = spin(B0, w);
    // The day comes sooner than the sun's place says: so the sun can stay low under the title while the lit side grows. In the dive that goes away: the sun sets as the eye falls.
    const float ahead = 11 * smooth(T_SUN + .3f, T_DIVE, t) * (1 - smooth(T_DIVE, T_DIVE + 2.4f, t)) * (PI / 180); const v3 light = V(sinf(ahead), 0, cosf(ahead));
    F.Cc = tocam(k, k->C); F.Lc = tocam(k, light); F.Sc = tocam(k, SUN); F.Ac = tocam(k, A); F.Bc = tocam(k, B); F.G1c = tocam(k, G1); F.G2c = tocam(k, G2); F.G3c = tocam(k, G3); F.Kc = tocam(k, cross(B, A));
    F.Ac = mad(F.Ac, SC, F.Ac, 0); F.Bc = mad(F.Bc, SC, F.Bc, 0);
    F.c = dot(k->C, k->C) - 1; F.uc = dot(k->C, A) * SC + CH / 2; F.vc = dot(k->C, B) * SC + CH / 2; F.lc = dot(k->C, light);
    F.din = (int32_t)(DIN * powf(F.c * (1 / (2 * H0 + H0 * H0)), 2 / 3.0f) * 16777216.0f);      // nearer to the ground the edge bends less over a block
    F.uc16 = (int32_t)(F.uc * 65536); F.vc16 = (int32_t)(F.vc * 65536); F.lc14 = (int32_t)(F.lc * 16384);
    // In the dive the clouds are on a shell of their own over the ground: so they come nearer sooner than the lamps, and rush past at the end
    { const float hc = HC * smooth(T_DIVE + 1.6f, T_DIVE + 3.0f, t), gap = maxf(k->h - hc, k->h * (1 / LIFT)), hs = k->h - gap; F.hc2 = 2 * hs + hs * hs; F.cc = F.c - F.hc2; F.lift = k->h / gap; }
    F.cu = (int32_t)(t * .55f * 65536); F.cv = (int32_t)(t * .2f * 65536);        // the clouds drift
    { const float x = L.x0 + L.m[0] * (F.uc - L.u0) + L.m[1] * (F.vc - L.v0) - 1, y = L.y0 + L.m[2] * (F.uc - L.u0) + L.m[3] * (F.vc - L.v0) - 1;      // the land under the dive: where the chart's place under the eye is on it (its map's places are at the odd texels)
      F.lu0 = F.uc16; F.lv0 = F.vc16; F.lx0 = (uint32_t)((x - 1024 * floorf(x * (1 / 1024.0f))) * 65536); F.ly0 = (uint32_t)((y - 1024 * floorf(y * (1 / 1024.0f))) * 65536); }
    F.white = (int)(257 * smooth(T_NIGHT - 1.15f, T_NIGHT - .03f, t)); F.deck = (uint32_t)(300 * smooth(T_NIGHT - 1.5f, T_NIGHT - .7f, t)); F.moon = (int)(256 * smooth(T_DIVE, T_DIVE + 2, t));
    F.mwk = smooth(.6f, 4, t) * (1 - smooth(T_SUN, T_SUN + 2.5f, t)); F.coarse = t > T_DIVE + .3f;      // the sun's glare takes the Milky Way away
    F.gain = (int)(14 * (1 - smooth(T_NIGHT - 1.0f, T_NIGHT - .6f, t))); F.glow = t >= T_SUN && F.gain > 0;     // no glow in the cloud at the end: it would be all of the picture
    static int moon_; static float lk_ = -1;      // what the tables were made for: most pictures need them as they are
    if (F.moon && F.moon != moon_) for (int i = 0; i < 512; i++) { moon_ = F.moon; const float mk = F.moon * (1 / 256.0f), f = i * (1 / 255.0f) * mk; dpal[i] = deepf(minf(mk * .004f + f * (.10f + .22f * f), .96f), minf(mk * .008f + f * (.16f + .24f * f), .96f), minf(mk * .020f + f * (.30f + .22f * f), .96f)); }     // the moon's light on the clouds
    F.lamps = t > 11.5f; const float lk = smooth(11.5f, 17, t); if (F.lamps && lk != lk_) { lk_ = lk; for (int i = 0; i < 256; i++) { const float a = i / 255.0f, v = a * 1.6f * lk; ltab[i] = deepf(v, v * (.62f + .2f * a), v * (.22f + .3f * a * a)); } }
    // the sun: where it is in the picture, and what the air lets through
    const float b = dot(k->C, SUN), D = b * b - F.c; F.sunk = 0; F.glare = 0; F.nghost = 0;
    if (F.Sc.z > .2f) { F.sunx = W / 2 + FL * F.Sc.x / F.Sc.z; F.suny = H / 2 + FL * F.Sc.y / F.Sc.z; } else { F.sunx = F.Sc.x > 0 ? 3 * W : -2 * W; F.suny = -2 * H; }
    if (F.Sc.z > .2f && !(b < 0 && D >= 0)) {
        const float z = b < 0 ? sqrtf(1 - D) - 1 : 1, tau = 2 * TAU0 * sqrtf(PI / (2 * HS)) * ex(z / HS);
        for (int c = 0; c < 3; c++) F.sunc[c] = ex(BETA[c] * tau * 1.6f);
        F.sunk = F.sunc[0];
    }
    F.gk = 0;
    if (F.sunk > .002f && F.Cc.z < -.05f && t < T_DIVE + 2) {      // the sun's path on the sea runs from under the sun towards the place under the eye
        const float dx = F.Cc.x / F.Cc.z * FL + W / 2 - F.sunx, dy = F.Cc.y / F.Cc.z * FL + H / 2 - F.suny, n = 1 / sqrtf(dx * dx + dy * dy + 1e-6f);
        F.gdx = dx * n; F.gdy = dy * n; F.gk = 65536 * minf(F.sunk * 2.5f, 1) * (1 - smooth(T_DIVE, T_DIVE + 2, t));
    }
    if (F.sunk > .002f && F.sunx > -140 && F.sunx < W + 140 && F.suny > -140 && F.suny < H + 140) {
        const float burst = 1 + 1.1f * expf(-(t - T_SUN - .9f) * (t - T_SUN - .9f) * (1 / (2 * .8f * .8f))), kk = F.sunk * burst, *sc = F.sunc; F.glare = 1;
#define TINT(a, wh) deepf((a) * mixf(sc[0], 1, (wh) * F.sunk) * kk, (a) * mixf(sc[1], 1, (wh) * F.sunk) * kk * .96f, (a) * mixf(sc[2], 1, (wh) * F.sunk) * kk * .9f)
        for (int i = 0; i < 1024; i++) { gnear[i] = TINT(halo[i], halo[1024 + i]); const float s = halo[2048 + i] * kk; gstk[i] = deepf(s * .75f * sc[0], s * .85f * sc[1], s * sc[2] * 1.1f); }     // far from the sun the glare has the sun's own colour
        for (int i = 0; i < 256; i++) { const float a = i * (1 / 255.0f) * (burst - .35f); sptab[i] = TINT(a, 1); }
        // the lens: a few weak spots on the line from the sun through the picture's middle; none in the title's band while it stands
        static const float gh[5][6] = {{.30f, 9, .10f, .16f, .10f, 0}, {.52f, 4, .10f, .14f, .20f, 1}, {.74f, 13, .05f, .10f, .13f, 2}, {2.0f, 30, .09f, .07f, .05f, 2}, {2.4f, 8, .12f, .09f, .16f, 1}};
        const float title = smooth(TITLE0, TITLE0 + .6f, t) * (1 - smooth(TITLE1, TITLE1 + .8f, t));
        for (int i = 0; i < 5; i++) {
            const float gx = F.sunx + (W / 2 - F.sunx) * gh[i][0], gy = F.suny + (H / 2 - F.suny) * gh[i][0], r = gh[i][1]; F.gh[i][0] = gx; F.gh[i][1] = gy; F.gh[i][2] = r;
            const float out = 1 - title * (1 - smooth(4, 16, maxf(maxf(68 - gy - r, gy - r - 116), maxf(28 - gx - r, gx - r - 372))));
            for (int j = 0; j < 64; j++) { const float u = sqrtf((j + .5f) / 64), p = gh[i][5] == 0 ? 1 - u * u : gh[i][5] == 1 ? smooth(1, .2f, u) : .45f * smooth(1, .93f, u) + .55f * smooth(.6f, 1, u) * smooth(1, .93f, u), a = p * kk * sc[2] * out;
                           ghost[i][j] = deepf(a * gh[i][2], a * gh[i][3], a * gh[i][4]); }
        }
        F.nghost = 5;
    }
}

// At the first picture: how the film's land lies under the dive. The eye falls the way the film's first shot over the land
// flies, and near where that begins: there, where the most lamps are in the picture in the dive's last seconds (the shot
// itself begins over open water, and that is black from high up).
static void under_aim(void) {
    int o[5] = {403, 972, 98, 429, 0}; demo_ways(0, o); const float way = o[3] * .01f, cs = cosf(way), sn = sinf(way); const int n = ntown; float best = -1, at = 0, off = 0;
    for (int b = -300; b <= 300; b += 50) for (int l = -300; l <= 300; l += 50) {      // b: along the shot's way; l: to its right
        const float x0 = o[0] + b * cs - l * sn, y0 = o[1] + b * sn + l * cs; float sc = 0;
        for (int i = 0; i < n; i++) {
            const float dx = wrap(towns_[i * 3] - x0), dy = wrap(towns_[i * 3 + 1] - y0), f = dx * cs + dy * sn, r = fabsf(dy * cs - dx * sn), c = towns_[i * 3 + 2];
            if (f > -110 && f < 320 && r < .9f * (f + 150)) sc += c;
            if (f > -30 && f < 190 && r < 60 + .6f * (f + 30)) sc += 2 * c;
        }
        sc *= 1 - (fabsf((float)b) + fabsf((float)l)) * (1 / 1500.0f); if (sc > best) { best = sc; at = b; off = l; }
    }
    under_make(o[0] + at * cs - off * sn, o[1] + at * sn + off * cs, way); towns_chart(); lsum_make(); L.ok = true;
#ifdef SPACE_DUMP
    fprintf(stderr, "the dive ends %.0f texels along and %.0f to the right of the first shot's start %d %d (heading %.2f)\n", at, off, o[0], o[1], way);
    fprintf(stderr, "space_init: %zu bytes from plat_big; %d lamps; the land under the dive: chart %.1f %.1f, %.1f %.1f / %.1f %.1f\n", big_sum, nlamp, L.u0, L.v0, L.m[0], L.m[1], L.m[2], L.m[3]);
    { FILE* f = fopen("land.raw", "wb"); for (int y = 0; y < 1024; y++) for (int x = 0; x < 1024; x++) { const uint8_t h = (uint8_t)clampf(land_height(x, y), 0, 255); fwrite(&h, 1, 1, f); } fclose(f);
      static float tw[400 * 3]; const int n = land_towns(tw, 400); f = fopen("towns.raw", "wb"); fwrite(tw, 12, n, f); fclose(f); }
    { FILE* f = fopen("lamps.raw", "wb"); fwrite(lpx, 2, nlamp, f); fwrite(lpy, 2, nlamp, f); fwrite(lpk, 1, nlamp, f); fclose(f); f = fopen("track.txt", "w");
      for (float t = 26; t <= 32.01f; t += .25f) { setup(t); const float h = F.cam.h, nu = (F.uc - CH / 2) / (1 + h) + CH / 2, nv = (F.vc - CH / 2) / (1 + h) + CH / 2; fprintf(f, "%.2f %.2f %.2f %.1f %.5f\n", t, L.x0 + L.m[0] * (nu - L.u0) + L.m[1] * (nv - L.v0), L.y0 + L.m[2] * (nu - L.u0) + L.m[3] * (nv - L.v0), h * SCL2, F.lift); } fclose(f); }
    { FILE* f = fopen("chart.raw", "wb"); fwrite(surf, 2, CH * CH, f); fclose(f); f = fopen("cloud.raw", "wb"); fwrite(cloud, 2, CH * CH, f); fclose(f); f = fopen("lamp.raw", "wb"); fwrite(lamp, 1, CH * CH, f); fclose(f); }
#endif
}

// ---- each picture: the stars that show, in a list for each tile ----
static void link_star(int tile, int s) { if (nnode >= NNODE) return; node[nnode] = (uint16_t)s; nnext[nnode] = head[tile]; head[tile] = (uint16_t)nnode++; }
static bool link_box(float x, float y, int e, int n) {     // into the list of each tile that it touches; e: pixels around its middle
    const int xa = (int)floorf(x - .5f) - e, ya = (int)floorf(y - .5f) - e, xb = xa + 1 + 2 * e, yb = ya + 1 + 2 * e; if (xb < 0 || yb < 0 || xa >= W || ya >= H) return false;
    const int ta = xa < 0 ? 0 : xa / TW, tb = xb >= W ? TXN - 1 : xb / TW, tc = ya < 0 ? 0 : ya / TH, td = yb >= H ? H / TH - 1 : yb / TH;
    for (int ty = tc; ty <= td; ty++) for (int tx = ta; tx <= tb; tx++) link_star(ty * TXN + tx, n);
    return true;
}
// Each core takes every second star, always the same ones, into its own part of the list (as with the lamps)
static struct { float dim; int n[2]; } SF;
static void stars_part(int core) {
    const cam_t* const k = &F.cam; const v3 f = k->F, r = k->R, u = k->U, C = k->C; const float c = F.c, t = F.t; vis_t* v = vis + core * SCAP; vis_t* const end = v + SCAP;
    for (int i = core; i < nstar && v < end; i += 2) {
        const float z = sx_[i] * f.x + sy_[i] * f.y + sz_[i] * f.z; if (z < .6f) continue;
        const float iz = FL / z, x = W / 2 + (sx_[i] * r.x + sy_[i] * r.y + sz_[i] * r.z) * iz, y = H / 2 - (sx_[i] * u.x + sy_[i] * u.y + sz_[i] * u.z) * iz;
        if (x < -2 || y < -2 || x >= W + 1 || y >= H + 1) continue;
        const float b = sx_[i] * C.x + sy_[i] * C.y + sz_[i] * C.z, D = b * b - c; float a = SF.dim;
        if (b < 0) { if (D > -.0015f) continue; a *= smooth(.0015f, 2 * AIRTOP, -D); }   // behind the planet, or dim behind its air
        const float t0 = .15f + st_[i] * (2.2f / 255); a *= smooth(t0, t0 + 1.5f, t);      // the brightest first; all are there at 4 s
        const float in = si_[i] * a; if (in < 7) continue;
        v->x = (int16_t)((x + 8) * 16); v->y = (int16_t)((y + 8) * 16); const float* kc = kinds[sc_[i]];
        v->r = (uint16_t)minf(in * kc[0] * 31, 65535); v->g = (uint16_t)minf(in * kc[1] * 31, 65535); v->b = (uint16_t)minf(in * kc[2] * 31, 65535); v->big = in > 420; v++;
    }
    SF.n[core] = (int)(v - (vis + core * SCAP));
}
static void stars(float t) {
    SF.dim = (1 - .35f * smooth(T_SUN, T_SUN + 1.5f, t)) * (1 - smooth(T_DIVE + 1.5f, T_DIVE + 4, t));
    nnode = 0; memset(head, 0xff, NT * 2); SF.n[0] = SF.n[1] = 0; if (SF.dim <= 0) return;
    plat_both(stars_part);
    for (int c = 0; c < 2; c++) for (int n = c * SCAP; n < c * SCAP + SF.n[c]; n++) { const vis_t* v = &vis[n]; link_box((v->x - 128) * (1 / 16.0f), (v->y - 128) * (1 / 16.0f), v->big, n); }
}
INLINE void spot(uint16_t* px, int x, int y, uint32_t r, uint32_t g, uint32_t b, uint32_t w) {     // w: 0 to 256
    if ((unsigned)x >= TW || (unsigned)y >= TH) return;
    r = r * w >> 16; g = g * w >> 15; b = b * w >> 16;
    px[y * TW + x] = add565(px[y * TW + x], (uint16_t)((r > 31 ? 31 : r) << 11 | (g > 63 ? 63 : g) << 5 | (b > 31 ? 31 : b)));
}
static void tile_stars(uint16_t* px, int i, int tx, int ty) {
    for (uint16_t n = head[i]; n != 0xffff; n = nnext[n]) {
        const vis_t* v = &vis[node[n]]; const int X = v->x - 8 * 16 - 8, Y = v->y - 8 * 16 - 8, x = (X >> 4) - tx, y = (Y >> 4) - ty, fx = X & 15, fy = Y & 15;
        spot(px, x, y, v->r, v->g, v->b, (16 - fx) * (16 - fy)); spot(px, x + 1, y, v->r, v->g, v->b, fx * (16 - fy));
        spot(px, x, y + 1, v->r, v->g, v->b, (16 - fx) * fy); spot(px, x + 1, y + 1, v->r, v->g, v->b, fx * fy);
        if (v->big > 2) {       // a lamp's glow
            const int R = v->big - 2, cx = x + (fx >> 3), cy = y + (fy >> 3), x0 = cx - R < 0 ? 0 : cx - R, x1 = cx + R >= TW ? TW - 1 : cx + R, y0 = cy - R < 0 ? 0 : cy - R, y1 = cy + R >= TH ? TH - 1 : cy + R;
            const uint32_t kf = v->kf, ha = v->ha; const uint16_t* const hc = hcol[v->kind];
            for (int yy = y0; yy <= y1; yy++) for (int xx = x0; xx <= x1; xx++) { const uint32_t n = (uint32_t)((xx - cx) * (xx - cx) + (yy - cy) * (yy - cy)) * kf >> 4; if (n < 40) { const uint32_t l = hw[n] * ha >> 10; if (l) px[yy * TW + xx] = add565(px[yy * TW + xx], hc[l]); } }
        } else if (v->big == 1) {       // a small cross around the brightest stars
            const uint32_t r = v->r >> 3, g = v->g >> 3, b = v->b >> 3; const int cx = x + (fx >> 3), cy = y + (fy >> 3);
            spot(px, cx - 1, cy, r, g, b, 256); spot(px, cx + 1, cy, r, g, b, 256); spot(px, cx, cy - 1, r, g, b, 256); spot(px, cx, cy + 1, r, g, b, 256);
        }
    }
}

// ---- each picture: the tiles ----
INLINE float turns(float y, float x) {      // the angle of a direction, as a part of the circle, 0 to 1; good to 0.0002
    const float ax = fabsf(x), ay = fabsf(y), a = minf(ax, ay) / (maxf(ax, ay) + 1e-9f), s = a * a; float r = (((-.0464964749f * s + .15931422f) * s - .327622764f) * s * a + a) * (1 / (2 * PI));
    if (ay > ax) r = .25f - r;
    if (x < 0) r = .5f - r;
    return y < 0 ? 1 - r : r;
}
INLINE void corner(corner_t* k, int x, int y) {
    const float inv = invlen[(y >> 3) * CW + (x >> 3)], dx = (x - W / 2) * inv, dy = (y - H / 2) * inv, dz = FL * inv;
#define DOT(a) (F.a.x * dx + F.a.y * dy + F.a.z * dz)
    const float b = DOT(Cc), ud = DOT(Ac), vd = DOT(Bc), ld = DOT(Lc); float D = b * b - F.c, l;
    if (b > 0) D = -F.c - b * b;
    k->D = (int32_t)(D * 16777216.0f); k->nb = (int32_t)(-b * 65536); k->ud = (int32_t)(ud * 65536); k->vd = (int32_t)(vd * 65536); k->ld = (int32_t)(ld * 16384);
    if (D > 0) {
        const float q = sqrtf(D), s = F.c / (q - b); l = F.lc + s * ld;
        k->u = (int32_t)((F.uc + s * ud) * 65536); k->v = (int32_t)((F.vc + s * vd) * 65536); k->di = DOUT * 256 + (int32_t)(q * (40 * 256)); if (k->di > ND * 256 - 300) k->di = ND * 256 - 300;
        k->m = (int32_t)minf(q / s * (FL / SC * 256), 1e6f);
    } else { k->u = k->v = k->m = 0; l = F.lc - b * ld; k->di = DOUT * 256 + (int32_t)(maxf(D, -1) * (DOUT / (2 * AIRTOP) * 256)); }
    k->li = (int32_t)(lrow(clampf(l, -1, 1)) * 256); k->li = k->li < 16 ? 16 : k->li > NL * 256 - 300 ? NL * 256 - 300 : k->li;
    k->mw = MW0; k->gz = 0;
    if (F.gk > 0 && D > 0) {        // the sun's path on the sea: a band from under the sun towards the eye, wider as it comes nearer
        const float ax = x - F.sunx, ay = y - F.suny, along = ax * F.gdx + ay * F.gdy, side = ax * F.gdy - ay * F.gdx, w = 11 + .30f * maxf(along, 0);
        k->gz = (int32_t)(F.gk * ex(side * side / (w * w)));
    }
    if (F.mwk > .004f && D < .02f) {
        const float gz = DOT(G3c);
        if (fabsf(gz) < .48f) {
            const float lon = turns(-DOT(G2c), -DOT(G1c)) * MWW, lat = (gz + .5f) * MWH; const int xi = (int)lon, yi = (int)lat; const float fx = lon - xi, fy = lat - yi; const uint8_t *p = mwmap + yi * MWW + (xi & (MWW - 1)), *q = mwmap + yi * MWW + ((xi + 1) & (MWW - 1));
            k->mw = MW0 + (int32_t)(mixf(mixf(p[0], q[0], fx), mixf(p[MWW], q[MWW], fx), fy) * F.mwk * 250);
        }
    }
}
INLINE uint32_t tex565(const uint16_t* t, int32_t u, int32_t v) {    // between four texels; out: blue 10 bits | red 10 bits << 11 | green 11 bits << 21
    const uint32_t fx = (uint32_t)u >> 11 & 31, fy = (uint32_t)v >> 11 & 31, w11 = fx * fy >> 5, w10 = fx - w11, w01 = fy - w11, w00 = 32 - fx - fy + w11;
    const uint16_t* p = t + ((v >> 16 & CM) << 9 | (u >> 16 & CM));
#define EX(a) (((a) | (uint32_t)(a) << 16) & 0x07e0f81fu)
    return EX(p[0]) * w00 + EX(p[1]) * w10 + EX(p[CH]) * w01 + EX(p[CH + 1]) * w11;
}
#define EX2(a) (((a) | (uint32_t)(a) << 8) & 0x00ff00ffu)
INLINE uint32_t tex88(const uint16_t* t, int32_t u, int32_t v) {     // two bytes at once; out: the low one's 16 bits | the high one's << 16
    const uint32_t fx = (uint32_t)u >> 8 & 255, fy = (uint32_t)v >> 8 & 255, w11 = fx * fy >> 8, w10 = fx - w11, w01 = fy - w11, w00 = 256 - fx - fy + w11;
    const uint16_t* p = t + ((v >> 16 & CM) << 9 | (u >> 16 & CM));
    return EX2(p[0]) * w00 + EX2(p[1]) * w10 + EX2(p[CH]) * w01 + EX2(p[CH + 1]) * w11;
}
INLINE uint32_t texd(uint32_t u, uint32_t v) {                       // the fine noise, which repeats
    const uint32_t fx = u >> 8 & 255, fy = v >> 8 & 255, w11 = fx * fy >> 8, w10 = fx - w11, w01 = fy - w11, w00 = 256 - fx - fy + w11;
    const uint32_t x = u >> 16 & (DET - 1), y = v >> 16 & (DET - 1), x1 = (x + 1) & (DET - 1), y1 = (y + 1) & (DET - 1);
    return EX2(det[y << 8 | x]) * w00 + EX2(det[y << 8 | x1]) * w10 + EX2(det[y1 << 8 | x]) * w01 + EX2(det[y1 << 8 | x1]) * w11;
}
INLINE uint32_t texg(uint32_t u, uint32_t v) {                       // the land under the dive, which repeats: 16 bits after the point for a texel; out: 0 to 255
    const uint32_t fx = u >> 9 & 255, fy = v >> 9 & 255, w11 = fx * fy >> 8, w10 = fx - w11, w01 = fy - w11, w00 = 256 - fx - fy + w11, x = u >> 17 & (GM - 1), y = v >> 17 & (GM - 1), x1 = (x + 1) & (GM - 1), y1 = (y + 1) & (GM - 1);
    return (hmap[y * GM + x] * w00 + hmap[y * GM + x1] * w10 + hmap[y1 * GM + x] * w01 + hmap[y1 * GM + x1] * w11) >> 8;
}
INLINE uint32_t tex8(const uint8_t* t, int32_t u, int32_t v) {       // out: 16 bits
    const uint32_t fx = (uint32_t)u >> 8 & 255, fy = (uint32_t)v >> 8 & 255, w11 = fx * fy >> 8, w10 = fx - w11, w01 = fy - w11, w00 = 256 - fx - fy + w11;
    const uint8_t* p = t + ((v >> 16 & CM) << 9 | (u >> 16 & CM));
    return p[0] * w00 + p[1] * w10 + p[CH] * w01 + p[CH + 1] * w11;
}
// A pixel of the planet. u, v: the place on the chart, 16 bits after the point. li, di: the steps in the table.
INLINE uint32_t ground(int32_t u, int32_t v, int li, int di, bool lamps, int32_t gz) {
    const lt_t* const e = lt + (li << 6 | di); uint32_t o = e->air, la = 0;
    if (lamps && e->lk) { const uint32_t lk = e->lk * (256 - (e->hz * (uint32_t)F.moon >> 8)) >> 8; if (lk) la = (tex8(lamp, u, v) >> 8) * lk >> 8; }     // in the dive the far lamps go into the haze
    if (!(e->mg | e->cg)) { if (!F.moon) return la ? dadd(o, ltab[la]) : o; if (e->hz == 256) return dadd(o, dpal[KH]); }       // all haze: no need to read the clouds
    const uint32_t cw = tex88(cloud, u + F.cu, v + F.cv); uint32_t c = (cw >> 8 & 255) + F.deck; c = c > 255 ? 255 : c; const uint32_t cs = c * (cw >> 24) >> 8, k1 = 255 - c, x = e->crb * cs;
    if (F.moon) { o = dadd(o, dpal[cs + ((int32_t)(KH - cs) * (int32_t)e->hz >> 8)]); la = la * (256 - ((c * (256 - e->hz) + HZC * e->hz) * (uint32_t)F.moon >> 16)) >> 8; }      // and the clouds hide them, as in the night's own way
    if (la) o = dadd(o, ltab[la]);
    if (!e->mg) return e->cg ? dadd(o, deep(x >> 23, e->cg * cs >> 7, (x & 0xffff) >> 7)) : o;
    const uint32_t gs = (cw >> 24) < 72 ? 0 : (cw >> 24) > 199 ? 256 : ((cw >> 24) - 72) * 2, k2 = k1 * gs >> 8;      // the ground in a cloud's shadow
    const uint32_t E = tex565(surf, u, v), mrb = (e->mrb * k2) >> 8 & 0x00ff00ffu, mg = e->mg * k2 >> 8;
    o = dadd(o, deep(((E >> 11 & 0x3ff) * (mrb >> 16) >> 9) + (x >> 23), ((E >> 21) * mg >> 10) + (e->cg * cs >> 7), ((E & 0x3ff) * (mrb & 255) >> 9) + ((x & 0xffff) >> 7)));
    if (gz > 16 && e->gl) {      // the sun on the sea, between the clouds. The sea is what is much more blue than red on the chart
        int32_t sea = (int32_t)(E & 0x3ff) - (int32_t)(E >> 11 & 0x3ff) - 110; sea = sea > 128 ? 128 : sea;
        if (sea > 0) { const uint32_t w = ((uint32_t)sea * (uint32_t)gz >> 7) * k2 >> 8, rb = (e->gl & 0x00ff00ffu) * w >> 8 & 0x01ff01ffu; o = dadd(o, deep(rb >> 15 & 0x1fe, ((e->gl >> 8 & 255) * w >> 7) & 0x1fe, rb << 1 & 0x1fe)); }
    }
    return o;
}
INLINE uint32_t half(uint32_t a, uint32_t b) { return (a + b) >> 1 & ~GUARD; }
INLINE int32_t min4(int32_t a, int32_t b, int32_t c, int32_t d) { a = a < b ? a : b; c = c < d ? c : d; return a < c ? a : c; }
INLINE int32_t max4(int32_t a, int32_t b, int32_t c, int32_t d) { a = a > b ? a : b; c = c > d ? c : d; return a > c ? a : c; }
INLINE int32_t absi(int32_t a) { return a < 0 ? -a : a; }
// A value at the four corners of a block, and from there to each pixel: down the two sides, then across
#define EDGE(f) int32_t f##a = c00->f * 16 + (c01->f - c00->f), f##b = c10->f * 16 + (c11->f - c10->f); const int32_t f##da = (c01->f - c00->f) * 2, f##db = (c11->f - c10->f) * 2;
#define ROW(f) const int32_t f##s = (f##b - f##a) >> 7; int32_t f = (f##a >> 4) + (f##s >> 1); f##a += f##da; f##b += f##db;
static HOT void sky_block(uint16_t* px, const corner_t* c00, const corner_t* c10, const corner_t* c01, const corner_t* c11, int X, int Y) {
    EDGE(mw) for (int j = 0; j < 8; j++, px += TW) { const uint32_t* d = dth + ((Y + j) & 31) * 32 + (X & 31); ROW(mw) for (int i = 0; i < 8; i++, mw += mws) px[i] = pack(mwtab[mw >> 10], d[i]); }
}
static HOT void air_block(uint16_t* px, const corner_t* c00, const corner_t* c10, const corner_t* c01, const corner_t* c11, int X, int Y) {
    EDGE(mw) EDGE(li) EDGE(di)
    for (int j = 0; j < 8; j++, px += TW) {
        const uint32_t* d = dth + ((Y + j) & 31) * 32 + (X & 31); ROW(mw) ROW(li) ROW(di)
        for (int i = 0; i < 8; i++, mw += mws, li += lis, di += dis) { const uint32_t n = chance(d[i]); const int x = di + (int)((n * 37 + 101) & 255); uint32_t o = mwtab[mw >> 10]; if (x >= 0) o = dadd(o, lt[((li + (int)n) >> 8) << 6 | x >> 8].air); px[i] = pack(o, d[i]); }
    }
}
// Far enough from the edge the chart's texels are two pixels wide or more: each second pixel is made, the ones between
// take the mean. edge: the last column of the block to the left, if that was made the same way. coarse (in the dive, where
// all moves fast): each second row too.
static HOT void inner_block(uint16_t* px, const corner_t* c00, const corner_t* c10, const corner_t* c01, const corner_t* c11, int X, int Y, uint32_t* edge, bool have, bool lamps, bool coarse) {
    EDGE(u) EDGE(v) EDGE(li) EDGE(di) EDGE(gz)
    uint32_t row[2][5]; int cur = 0;
#define SHADE1(k) ground(u, v, (li + (int)chance(d[k])) >> 8, (di + (int)((chance(d[k]) * 37 + 101) & 255)) >> 8, lamps, gz >> 8)
#define WRITE(p, r, d) for (int i = 0; i < 4; i++) { (p)[2 * i] = pack((r)[i], (d)[2 * i]); (p)[2 * i + 1] = pack(half((r)[i], (r)[i + 1]), (d)[2 * i + 1]); }
    for (int j = 0; j < 8; j++) {
        const uint32_t* d = dth + ((Y + j) & 31) * 32 + (X & 31); ROW(u) ROW(v) ROW(li) ROW(di) ROW(gz)
        if (coarse && (j & 1)) continue;
        uint32_t* const r = row[cur];
        for (int i = 0; i < 5; i++, u += 2 * us, v += 2 * vs, li += 2 * lis, di += 2 * dis, gz += 2 * gzs) { if (!i && have) r[0] = edge[j]; else r[i] = SHADE1(i ? 2 * i - 1 : 0); }
        edge[j] = r[4]; WRITE(px + j * TW, r, d)
        if (coarse) {
            if (j) { const uint32_t *o = row[cur ^ 1], *dm = dth + ((Y + j - 1) & 31) * 32 + (X & 31), m[5] = {half(o[0], r[0]), half(o[1], r[1]), half(o[2], r[2]), half(o[3], r[3]), half(o[4], r[4])}; WRITE(px + (j - 1) * TW, m, dm) }
            cur ^= 1;
        }
    }
    if (coarse) { const uint32_t *o = row[cur ^ 1], *dm = dth + ((Y + 7) & 31) * 32 + (X & 31); WRITE(px + 7 * TW, o, dm) }
}
static HOT void night_block(uint16_t* px, const corner_t* c00, const corner_t* c10, const corner_t* c01, const corner_t* c11, int X, int Y) {     // only lamps
    EDGE(u) EDGE(v) EDGE(di)
    for (int j = 0; j < 8; j++, px += TW) {
        const uint32_t* d = dth + ((Y + j) & 31) * 32 + (X & 31); ROW(u) ROW(v) ROW(di)
        for (int i = 0; i < 8; i++, u += us, v += vs, di += dis) { const uint32_t a = tex8(lamp, u, v) >> 8; if (a) px[i] = pack(ltab[a * lt[(di + (int)chance(d[i])) >> 8].lk >> 8], d[i]); }
    }
}
static HOT void limb_block(uint16_t* px, const corner_t* c00, const corner_t* c10, const corner_t* c01, const corner_t* c11, int X, int Y, bool lamps) {
    EDGE(D) EDGE(nb) EDGE(ud) EDGE(vd) EDGE(ld) EDGE(mw) EDGE(gz) const uint16_t* const lm = lmap;
    for (int j = 0; j < 8; j++, px += TW) {
        const uint32_t* d = dth + ((Y + j) & 31) * 32 + (X & 31); ROW(D) ROW(nb) ROW(ud) ROW(vd) ROW(ld) ROW(mw) ROW(gz)
        for (int i = 0; i < 8; i++, D += Ds, nb += nbs, ud += uds, vd += vds, ld += lds, mw += mws, gz += gzs) {
            const uint32_t n = chance(d[i]), n2 = (n * 37 + 101) & 255; const int32_t q = D < 0 ? 0 : sqt[D >> 10 > 4095 ? 4095 : D >> 10], s = nb - q; uint32_t o;
            int li = (F.lc14 + (int32_t)(((int64_t)s * ld) >> 16) + LOFF) >> 4; li = (lm[li < 0 ? 0 : li > NLM - 1 ? NLM - 1 : li] + (int)n) >> 8;
            if (D < 0) {        // past the edge: the air's own light, and what is behind it
                const int x = DOUT * 256 + ((D >> 8) * (int)(DOUT / (2 * AIRTOP)) >> 8) + (int)n2; o = mwtab[mw >> 10];
                if (x >= 0) o = dadd(o, lt[li << 6 | x >> 8].air);
            } else { int di = (DOUT * 256 + (q * 40 >> 8) + (int)n2) >> 8; di = di > ND - 1 ? ND - 1 : di; o = ground(F.uc16 + (int32_t)(((int64_t)s * ud) >> 16), F.vc16 + (int32_t)(((int64_t)s * vd) >> 16), li, di, lamps, gz >> 8); }
            px[i] = pack(o, d[i]);
        }
    }
}
// The night side in the dive. Where the sum of the chart's clouds and the finer noise is over a half, there is cloud; the
// nearer the eye, the sharper that edge. What is coarse enough is read at the blocks' corners only; one layer (P) is read
// at each fourth pixel, with straight steps between. The towns: a soft glow from far, then finer and finer lamps.
// A corner: all that goes in straight steps over a block. A, B: cloud = A + B * (the layer - a half); S, Bs: the same for its light and dark sides.
static void nz_corner(nz_t* q, const corner_t* k, int P) {
    const float b = k->nb * (-1 / 65536.0f), qc = sqrtf(k->D * (1 / 16777216.0f) + F.hc2), sc = F.cc / (qc - b), mc = minf(qc / sc * (FL / SC), 4000);      // where the ray meets the clouds' shell
    const int32_t u = F.uc16 + (int32_t)(sc * k->ud) + F.cu, v = F.vc16 + (int32_t)(sc * k->vd) + F.cv, deck = (int32_t)F.deck << 8, hz = (int32_t)lt[k->di >> 8].hz, ih = 256 - hz;
    const int32_t kc = (int32_t)(256 * (1 - smooth(6, 60, mc))), G = (int32_t)(256 * clampf(mc * (1 / 20.0f), 1, 3.5f));      // kc: from near the chart says nothing: there are clouds and gaps everywhere. G: the edge gets sharper
    int32_t bd = 32768, bs = 32768, wa = kc, ws = 256;
    q->gw = (int32_t)(smooth(.3f * 256 * (SCL2 / SC), .6f * 256 * (SCL2 / SC), k->m) * ih * F.moon) >> 8;      // the land shows where a place of its map is a pixel or so, and not in the haze
    if (k->m > 1500) { const float du = (k->u - F.lu0) * (1 / 65536.0f), dv = (k->v - F.lv0) * (1 / 65536.0f); q->lx = (uint32_t)(int32_t)((L.m[0] * du + L.m[1] * dv) * 65536) + F.lx0; q->ly = (uint32_t)(int32_t)((L.m[2] * du + L.m[3] * dv) * 65536) + F.ly0; } else q->lx = q->ly = 0;      // (also a little past where it shows: a block needs it at all four corners)
    q->u = u; q->v = v; q->gu = k->u; q->gv = k->v; q->lf = (int32_t)(256 * (1 - smooth(6 * 256, 18 * 256, k->m))); q->lg = F.lamps && q->lf ? (int32_t)tex8(lamp, k->u, k->v) : 0;     // lf: the towns' glow from far goes as the lamps themselves come
    if (P >= 0) {       // (else the chart itself is the layer)
        const uint32_t w = tex88(cloud, u, v); bd = 32768 + (((int32_t)(w & 0xffff) - 32768) * kc >> 8); bs = (int32_t)(w >> 16);
        for (int j = 0; j <= P; j++) {      // each layer comes in as its texel grows from 3 pixels to 6 (it is read at each fourth pixel), and goes again when its shapes get larger than the picture: so a corner says the same in each tile, whatever layers that tile has
            const float wp = LAYER(mc / (4 << 2 * j)); wa = (int32_t)(wp * damp[j]); ws = (int32_t)(wp * SAMP); if (j == P) break; if (!wa) continue;
            const uint32_t x = texd((uint32_t)u << (2 * j + 2), (uint32_t)v << (2 * j + 2)); bd += ((int32_t)(x & 0xffff) - 32768) * wa >> 8; bs += ((int32_t)(x >> 16) - 32768) * ws >> 8;
        }
    }
    // cloud = A + B * (the layer - a half), its light = S + Bs * (the layer - a half); far away both go to the haze
    const int32_t B = wa * G >> 8, A = 32768 + ((bd + deck - 32768) * G >> 8), S = bs;
    q->B = B * ih >> 8; q->A = (A >> 4) * ih / 16 + HZC * hz; q->Bs = ws * ih >> 8; q->S = (S * ih >> 8) + HZS * hz;
}
// How much cloud that way draws at a place, 0 to 255, all its layers: for a lamp under it. u, v: the clouds' place; mc: pixels for a texel there
static int cloud_at(int32_t u, int32_t v, float mc) {
    const int32_t kc = (int32_t)(256 * (1 - smooth(6, 60, mc))), G = (int32_t)(256 * clampf(mc * (1 / 20.0f), 1, 3.5f)); const uint32_t w = tex88(cloud, u, v);
    int32_t bd = 32768 + (((int32_t)(w & 0xffff) - 32768) * kc >> 8);
    for (int j = 0; j < 4; j++) { const int32_t wa = (int32_t)(LAYER(mc / (4 << 2 * j)) * damp[j]); if (!wa) continue; bd += ((int32_t)(texd((uint32_t)u << (2 * j + 2), (uint32_t)v << (2 * j + 2)) & 0xffff) - 32768) * wa >> 8; }
    const int32_t c = (32768 + ((bd + ((int32_t)F.deck << 8) - 32768) * G >> 8)) >> 8; return c < 0 ? 0 : c > 255 ? 255 : c;
}
// The lamps of the film's towns under the dive, as points like the stars. From far a town is one glow; nearer each lamp shows,
// one after the other, and gets a glow of its own. The land repeats: only the towns near the place the eye falls to are there.
static struct { float nu, nv, fu, fv, ex, ey, hx, hy, el, ht, moon, il, smin[16], dmax[16]; int fx16, fy16, rmax, from[2], n[2], room; v3 Aq, Bq; } LF;     // the lamps of this picture: what is the same for all of them
// One lamp of the land (rank: which sixteenth of them it is in; less than 0: a town's glow from far): where it is in the picture and how bright, if at all. Into v: true if it was written
static bool lamp_one(int i, int rank, vis_t* v, uint8_t* sn) {
    const int dxi = (int16_t)(lpx[i] - LF.fx16), dyi = (int16_t)(lpy[i] - LF.fy16);       // the nearest of its places
    const float dx = dxi * (1 / 64.0f), dy = dyi * (1 / 64.0f), r2 = dx * dx + dy * dy; if (r2 > 500 * 500) return false;
    const float gx = dx - LF.ex, gy = dy - LF.ey, ht = LF.ht, far2 = gx * gx + gy * gy + ht * ht; const bool town = rank < 0;       // far2: how far from the eye, texels, as if the ground were flat
    if (town ? far2 < (FL / .45f) * (FL / .45f) : far2 > LF.dmax[rank] * LF.dmax[rank]) return false;
    const float side = gx * LF.hy - gy * LF.hx; if (LF.el > 1 && (side * side > .95f * far2 || gx * LF.hx + gy * LF.hy < -.3f * ht)) return false;       // not in the picture: too far to a side, or behind
    const float cu = LF.fu + L.mi[0] * dx + L.mi[1] * dy, cv = LF.fv + L.mi[2] * dx + L.mi[3] * dy, a = (cu - CH / 2) * (1.0f / SC), b = (cv - CH / 2) * (1.0f / SC), n2 = 1 - a * a - b * b; if (n2 < .02f) return false;
    const float n = sqrtf(n2); const v3 Aq = LF.Aq, Bq = LF.Bq, Kq = F.Kc, pn = V(Aq.x * a + Bq.x * b + Kq.x * n, Aq.y * a + Bq.y * b + Kq.y * n, Aq.z * a + Bq.z * b + Kq.z * n), p = V(pn.x - F.Cc.x, pn.y - F.Cc.y, pn.z - F.Cc.z);
    if (p.z <= 1e-6f) return false;
    const float iz = FL / p.z, x = W / 2 + p.x * iz, y = H / 2 + p.y * iz; if (x < -7 || y < -7 || x >= W + 7 || y >= H + 7) return false;
    const float id = 1 / sqrtf(dot(p, p)), q = -dot(p, pn) * id; if (q < .09f) return false;       // q: the sine of the angle between the eye's ray and the ground there
    const float s = FL * id * (1 / SCL2); float I = (lpk[i] >> 2 & 31) * (1 / 24.0f) * (1 - (1 - smooth(.10f, .40f, q)) * LF.moon) * smooth(500 * 500, 380 * 380, r2), sig;
    if (town) { I *= smooth(.04f, .12f, s) * (1 - smooth(.22f, .45f, s)); sig = maxf(lps[i] * (.6f / 8) * s, .3f); }
    else { I *= smooth(LF.smin[rank], LF.smin[rank] * 1.25f, s) * minf(1.7f, .35f + s); sig = .6f * s; }
    if (I < .03f) return false;
    sn += (((int)y + 8) >> 3) * (W / 8 + 2) + (((int)x + 8) >> 3);       // the cloud between: where the eye's ray goes through the clouds; the lamps in a small square of the picture ask once
    if (*sn == 255) { const int cc = cloud_at((int32_t)((LF.nu + (cu - LF.nu) * LF.il) * 65536) + F.cu, (int32_t)((LF.nv + (cv - LF.nv) * LF.il) * 65536) + F.cv, q * id * F.lift * (FL / SC)); *sn = (uint8_t)(cc > 254 ? 254 : cc); }
    const int c = *sn;
    I *= (255 - c) * (255 - c) * (1 / 65025.0f); if (I < .03f) return false;
    const float* kc = lampc[lpk[i] & 3]; int R = 0; v->kind = lpk[i] & 3;
    v->x = (int16_t)((x + 8) * 16); v->y = (int16_t)((y + 8) * 16); v->r = (uint16_t)minf(I * kc[0] * 7936, 65535); v->g = (uint16_t)minf(I * kc[1] * 7936, 65535); v->b = (uint16_t)minf(I * kc[2] * 7936, 65535); v->kf = v->ha = 0;
    if (sig >= .5f) { sig = minf(sig, 1.5f); R = sig < .8f ? 1 : sig < 1.2f ? 2 : 3; v->kf = (uint8_t)minf(64 / (sig * sig), 255); v->ha = (uint8_t)minf(255 * I * (town ? .9f : .45f) * smooth(.5f, .9f, sig), 255); }
    v->big = (uint8_t)(2 + R); return true;
}
// Each core takes a half of the lamps, always the same half, and has its own part of the list and its own squares: so the picture does not depend on which core was first.
// Lamp i is in sixteenth (i * 37 + 11) & 15, and a sixteenth shows only from near enough: only the ones that can show are gone through
static void lamps_part(int core) {
    vis_t* v = vis + LF.from[core]; vis_t* const end = v + LF.room; uint8_t* const sn = seen + core * SEEN; memset(sn, 255, SEEN);
    for (int n = core; n < ntown && v < end; n += 2) v += lamp_one(tix[n], -1, v, sn);
    for (int r = 0; r <= LF.rmax; r++) for (int i = ((13 * r + 1) & 15) + 16 * core; i < nlamp && v < end; i += 32) if (!(lpk[i] & 0x80)) v += lamp_one(i, r, v, sn);
    LF.n[core] = (int)(v - (vis + LF.from[core]));
}
static void lamps_frame(void) {
    const cam_t* const k = &F.cam; const float h = k->h; LF.ht = h * SCL2; LF.moon = F.moon * (1 / 256.0f); LF.il = 1 / F.lift;
    const float nu = (F.uc - CH / 2) / (1 + h) + CH / 2, nv = (F.vc - CH / 2) / (1 + h) + CH / 2; float fu = nu, fv = nv;       // the chart's place under the eye, and the one the eye falls to
    { const float in = 1 / sqrtf(30 * 30 + FL * FL), dy = 30 * in, dz = FL * in, b = F.Cc.y * dy + F.Cc.z * dz, D = b * b - F.c; if (b < 0 && D > 0) { const float s = F.c / (sqrtf(D) - b); fu = F.uc + s * (F.Ac.y * dy + F.Ac.z * dz); fv = F.vc + s * (F.Bc.y * dy + F.Bc.z * dz); } }
    const float lx = L.x0 + L.m[0] * (fu - L.u0) + L.m[1] * (fv - L.v0), ly = L.y0 + L.m[2] * (fu - L.u0) + L.m[3] * (fv - L.v0);      // that place in the land's texels
    const float ex = L.m[0] * (nu - fu) + L.m[1] * (nv - fv), ey = L.m[2] * (nu - fu) + L.m[3] * (nv - fv), el = sqrtf(ex * ex + ey * ey);      // and from there to under the eye
    LF.nu = nu; LF.nv = nv; LF.fu = fu; LF.fv = fv; LF.ex = ex; LF.ey = ey; LF.el = el; LF.hx = el > 1 ? -ex / el : 0; LF.hy = el > 1 ? -ey / el : 0;       // hx, hy: the way the eye looks, on the land
    LF.fx16 = (int)floorf(lx * 64) & 0xffff; LF.fy16 = (int)floorf(ly * 64) & 0xffff; LF.Aq = mad(F.Ac, 1.0f / SC, F.Ac, 0); LF.Bq = mad(F.Bc, 1.0f / SC, F.Bc, 0);
    LF.rmax = -1; for (int i = 0; i < 16; i++) { LF.smin[i] = .25f + .055f * i; LF.dmax[i] = FL / LF.smin[i]; if (LF.dmax[i] > LF.ht) LF.rmax = i; }       // a lamp shows from where a texel of the land is this part of a pixel: not all at once
    LF.room = (NVIS - 2 * SCAP) / 2; LF.from[0] = 2 * SCAP; LF.from[1] = 2 * SCAP + LF.room; plat_both(lamps_part);
    for (int c = 0; c < 2; c++) for (int n = LF.from[c]; n < LF.from[c] + LF.n[c]; n++) { const vis_t* v = &vis[n]; const int R = v->big - 2; link_box((v->x - 128) * (1 / 16.0f), (v->y - 128) * (1 / 16.0f), R > 1 ? R : 1, n); }
}
// cb: how much cloud each pixel has, for the lamps
// e: the block's last column for the block to its right, which begins there (have: the block to the left gave it); v, up: the same for its last row and the block under it
static HOT void nz_cloud(uint16_t* restrict px, const nz_t* c00, const nz_t* c10, const nz_t* c01, const nz_t* c11, int X, int Y, int P, uint8_t* restrict cb, nze_t* restrict e, bool have, nze_t* restrict v, bool up) {
    const uint32_t *const pal = dpal, *const tone = gt;
    const int sh = 2 * P + 2; uint32_t sm[3][3];        // 12 bits each, so 16 fit in a sum
    const bool clear = max4(c00->A, c10->A, c01->A, c11->A) + max4(c00->B, c10->B, c01->B, c11->B) * 144 < 0;       // no cloud in this block, whatever the layer says: only the land and the sea
    have = have && !clear; const bool hs = have && e->sm_ok, vs = up && v->sm_ok && !clear;
    if (clear) memset(cb, 0, 64);
    else if (vs) { sm[0][0] = v->sm[0]; sm[0][1] = v->sm[1]; sm[0][2] = v->sm[2]; }
    if (!clear) for (int r = vs; r < 3; r++) {
        const int32_t ul = c00->u + ((c01->u - c00->u) * r >> 1), ur = c10->u + ((c11->u - c10->u) * r >> 1), vl = c00->v + ((c01->v - c00->v) * r >> 1), vr = c10->v + ((c11->v - c10->v) * r >> 1);
        if (hs) sm[r][0] = e->sm[r];
        for (int c = hs; c < 3; c++) { const int32_t u = ul + ((ur - ul) * c >> 1), v = vl + ((vr - vl) * c >> 1); sm[r][c] = (P < 0 ? tex88(cloud, u, v) : texd((uint32_t)u << sh, (uint32_t)v << sh)) >> 4 & 0x0fff0fffu; }
    }
    e->sm_ok = v->sm_ok = !clear; if (!clear) { e->sm[0] = sm[0][2]; e->sm[1] = sm[1][2]; e->sm[2] = sm[2][2]; v->sm[0] = sm[2][0]; v->sm[1] = sm[2][1]; v->sm[2] = sm[2][2]; }
    // Rows 0, 2, 4, 6 and one past the end are made, each at every second pixel and one past the end. All between take the mean: the clouds are soft
    uint32_t rows[2][5], *cur = rows[0], *nxt = rows[1];
#define WRQ(p, r, d) { (p)[0] = packq((r)[0], (d)[0]); (p)[1] = packq(half((r)[0], (r)[1]), (d)[1]); (p)[2] = packq((r)[1], (d)[2]); (p)[3] = packq(half((r)[1], (r)[2]), (d)[3]); \
        (p)[4] = packq((r)[2], (d)[4]); (p)[5] = packq(half((r)[2], (r)[3]), (d)[5]); (p)[6] = packq((r)[3], (d)[6]); (p)[7] = packq(half((r)[3], (r)[4]), (d)[7]); }
    for (int r = 0; r < 5; r++) {
        const int j = 2 * r, g = j >> 2, f = 2 * j + 1; uint8_t cc[5] = {0, 0, 0, 0, 0}; uint8_t* const cr = cb + (r < 4 ? j * 8 : 0);
        if (!r && up) for (int n = 0; n < 5; n++) { nxt[n] = v->col[n]; cc[n] = v->c[n]; if (n < 4) cr[2 * n] = cr[2 * n + 1] = cr[2 * n + 8] = cr[2 * n + 9] = cc[n]; }      // the first row is the last row of the block over this one
        else {
        const int32_t B = ((c00->B + c10->B) * (16 - f) + (c01->B + c11->B) * f) >> 5, Bs = ((c00->Bs + c10->Bs) * (16 - f) + (c01->Bs + c11->Bs) * f) >> 5;
        const int32_t Aa = c00->A + ((c01->A - c00->A) * f >> 4), A2 = (c10->A + ((c11->A - c10->A) * f >> 4) - Aa) >> 2, Sa = c00->S + ((c01->S - c00->S) * f >> 4), S2 = (c10->S + ((c11->S - c10->S) * f >> 4) - Sa) >> 2;
        int32_t A = Aa + (A2 >> 2), S = Sa + (S2 >> 2);
        const int32_t gwr = ((c00->gw + c10->gw) * (16 - f) + (c01->gw + c11->gw) * f) >> 5; const uint32_t gw = gwr < 0 ? 0 : gwr > 256 ? 256 : (uint32_t)gwr, xa = c00->lx + (uint32_t)((int32_t)(c01->lx - c00->lx) * f >> 4), ya = c00->ly + (uint32_t)((int32_t)(c01->ly - c00->ly) * f >> 4);
        const uint32_t x2 = (uint32_t)((int32_t)(c10->lx + (uint32_t)((int32_t)(c11->lx - c10->lx) * f >> 4) - xa) >> 2), y2 = (uint32_t)((int32_t)(c10->ly + (uint32_t)((int32_t)(c11->ly - c10->ly) * f >> 4) - ya) >> 2);
#define NZ(n, acc) { const uint32_t a = (acc); int32_t c = (A + (((int32_t)(a & 0xffff) - 32768) * B >> 8)) >> 8, sd = (S + (((int32_t)(a >> 16) - 32768) * Bs >> 8)) >> 8; c = c < 0 ? 0 : c > 255 ? 255 : c; sd &= ~(sd >> 31); \
            nxt[n] = pal[(c * sd >> 8) & 511]; cc[n] = (uint8_t)c; if (r < 4 && n < 4) cr[2 * n] = cr[2 * n + 1] = cr[2 * n + 8] = cr[2 * n + 9] = (uint8_t)c; A += A2; S += S2; }
        if (clear) nxt[0] = nxt[1] = nxt[2] = nxt[3] = nxt[4] = pal[0];
        else {
            const uint32_t *s0 = sm[g], *s1 = sm[g < 2 ? g + 1 : 2], y = (uint32_t)j & 3, k0 = s0[0] * (4 - y) + s1[0] * y, k1 = s0[1] * (4 - y) + s1[1] * y, k2 = s0[2] * (4 - y) + s1[2] * y;
            if (have) { nxt[0] = e->col[r]; cc[0] = e->c[r]; if (r < 4) cr[0] = cr[1] = cr[8] = cr[9] = cc[0]; A += A2; S += S2; } else NZ(0, k0 * 4)
            NZ(1, k0 * 2 + k1 * 2) NZ(2, k1 * 4) NZ(3, k1 * 2 + k2 * 2) NZ(4, k2 * 4)
        }
        if (gw >= 17) for (int n = have; n < 5; n++) { const uint32_t kg = (uint32_t)(255 - cc[n]) * gw >> 12; if (kg) nxt[n] = dadd(nxt[n], tone[kg << 8 | texg(xa + x2 * (uint32_t)n, ya + y2 * (uint32_t)n)]); }      // the land or the sea between the clouds
        }
        e->col[r] = nxt[4]; e->c[r] = cc[4]; if (r == 4) for (int n = 0; n < 5; n++) { v->col[n] = nxt[n]; v->c[n] = cc[n]; }
        if (r) {
            uint16_t* const p = px + (j - 2) * TW; const uint32_t *d0 = dth + ((Y + j - 2) & 31) * 32 + (X & 31), *d1 = dth + ((Y + j - 1) & 31) * 32 + (X & 31);
            const uint32_t m[5] = {half(cur[0], nxt[0]), half(cur[1], nxt[1]), half(cur[2], nxt[2]), half(cur[3], nxt[3]), half(cur[4], nxt[4])};
            WRQ(p, cur, d0) WRQ(p + TW, m, d1)
        }
        { uint32_t* const t = cur; cur = nxt; nxt = t; }
    }
}
// The towns' glow from far, on top where the clouds leave a gap. Two pixels side by side ask once.
static HOT void nz_lamps(uint16_t* restrict px, const nz_t* c00, const nz_t* c10, const nz_t* c01, const nz_t* c11, int X, int Y, uint32_t lk, const uint8_t* restrict cb) {
    const uint32_t *const lp = ltab, moon = (uint32_t)F.moon;
    EDGE(lf) EDGE(gu) EDGE(gv)
    for (int j = 0; j < 8; j++, px += TW, cb += 8) {
        const uint32_t* d = dth + ((Y + j) & 31) * 32 + (X & 31); ROW(lf) ROW(gu) ROW(gv)
        for (int i = 0; i < 8; i += 2, lf += 2 * lfs, gu += 2 * gus, gv += 2 * gvs) {
            const uint32_t a = lf <= 0 ? 0 : (tex8(lamp, gu, gv) >> 8) * (uint32_t)(lf > 256 ? 256 : lf) >> 8; if (a < 6) continue;
            const uint32_t a0 = a * (256 - (cb[i] * moon >> 8)) * lk >> 16, a1 = a * (256 - (cb[i + 1] * moon >> 8)) * lk >> 16;
            if (a0) px[i] = add565(px[i], pack(lp[a0], DMAX - d[i]));
            if (a1) px[i + 1] = add565(px[i + 1], pack(lp[a1], DMAX - d[i + 1]));
        }
    }
}
static HOT void glare(uint16_t* px, int tx, int ty) {
    const int sx = (int)floorf(F.sunx + .5f), sy = (int)floorf(F.suny + .5f);
#define LIGHT(x, g) p[x] = add565(p[x], pack(g, DMAX - d[(tx + (x)) & 31]))      // the thresholds the other way round than the picture under it: together they are smooth
    if (sy + 127 >= ty && sy - 127 < ty + TH && ((sx + 127 >= tx && sx - 127 < tx + TW) || (sy + 6 >= ty && sy - 6 < ty + TH))) for (int y = 0; y < TH; y++) {
        const int dy = ty + y - sy, dy2 = dy * dy; if (dy2 >= 127 * 127) continue;
        uint16_t* p = px + y * TW; const uint32_t* d = dth + ((ty + y) & 31) * 32; const uint8_t* sp = spk + (dy + 128) * 256 + 128 + tx - sx; const uint32_t mask = spkrow[dy + 128];
        int x0 = sx - 127 - tx, x1 = sx + 128 - tx, n0 = sx - 47 - tx, n1 = sx + 48 - tx; x0 = x0 < 0 ? 0 : x0; x1 = x1 > TW ? TW : x1; n0 = n0 < 0 ? 0 : n0; n1 = n1 > TW ? TW : n1;
        if (dy2 <= 36) {        // the streak: the whole row
            for (int x = 0; x < TW; x++) { const int dx = tx + x - sx, dx2 = dx * dx, r2 = dx2 + dy2, e = (dx2 >> 7) + dy2 * 3; uint32_t g = r2 < 2304 ? gnear[r2 >> 2] : 0; if (dx2 < 127 * 127 && sp[x]) g = dadd(g, sptab[sp[x]]); if (e < 1024) g = dadd(g, gstk[e]); if (g) LIGHT(x, g); }
            continue;
        }
        if (dy2 >= 2304) n1 = n0;
        for (int x = n0; x < n1; x++) { const int dx = tx + x - sx, r2 = dx * dx + dy2; uint32_t g = r2 < 2304 ? gnear[r2 >> 2] : 0; if (sp[x]) g = dadd(g, sptab[sp[x]]); if (g) LIGHT(x, g); }     // the round glare
        for (int x = x0; x < x1;) {         // the rays outside of it: by eights, and most have none
            const int c = tx + x - sx + 128; int e = x + 8 - (c & 7); e = e > x1 ? x1 : e;
            if (!(mask >> (c >> 3) & 1)) { x = e; continue; }
            for (; x < e; x++) if (sp[x] && (x < n0 || x >= n1)) LIGHT(x, sptab[sp[x]]);
        }
    }
}
// the lens: a few weak spots
static void ghosts(uint16_t* px, int tx, int ty) {
    for (int i = 0; i < F.nghost; i++) {
        const int gx = (int)F.gh[i][0], gy = (int)F.gh[i][1], r = (int)F.gh[i][2], k = (64 << 16) / (r * r + 1); if (!ghost[i][0] && !ghost[i][40]) continue;
        const int x0 = gx - r < tx ? 0 : gx - r - tx, x1 = gx + r >= tx + TW ? TW - 1 : gx + r - tx, y0 = gy - r < ty ? 0 : gy - r - ty, y1 = gy + r >= ty + TH ? TH - 1 : gy + r - ty;
        for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) { const int dx = tx + x - gx, dy = ty + y - gy, j = (dx * dx + dy * dy) * k >> 16; if (j < 64) px[y * TW + x] = add565(px[y * TW + x], pack(ghost[i][j], DMAX - dth[((ty + y) & 31) * 32 + ((tx + x) & 31)])); }
    }
}
static bool lamps_near(const corner_t* c00, const corner_t* c10, const corner_t* c01, const corner_t* c11) {     // are there lamps under a block? By the coarse map's sums: any size of block costs the same
    int x0 = (min4(c00->u, c10->u, c01->u, c11->u) >> 19) - 1, x1 = (max4(c00->u, c10->u, c01->u, c11->u) >> 19) + 2, y0 = (min4(c00->v, c10->v, c01->v, c11->v) >> 19) - 1, y1 = (max4(c00->v, c10->v, c01->v, c11->v) >> 19) + 2;
    x0 = x0 < 0 ? 0 : x0; y0 = y0 < 0 ? 0 : y0; x1 = x1 > LMN ? LMN : x1; y1 = y1 > LMN ? LMN : y1; if (x0 >= x1 || y0 >= y1) return false;
    return (uint16_t)(lsum[y1 * (LMN + 1) + x1] - lsum[y1 * (LMN + 1) + x0] - lsum[y0 * (LMN + 1) + x1] + lsum[y0 * (LMN + 1) + x0]) != 0;
}
static void tile(int core, int i) {
    const int tx = i % TXN * TW, ty = i / TXN * TH; uint16_t* const px = pix[core];
    corner_t g[GY][GX]; const int32_t din = F.din, dsky = (int32_t)(-2 * AIRTOP * 16777216.0f);
    if (F.white * 2 - (ty + TH - 1) * 256 / H >= 256) { for (int y = 0; y < TH; y++) memset(out_ + (ty + y) * W + tx, 0xff, TW * 2); return; }     // all in the cloud
    // A tile whose four corners are well outside the planet's air is all sky (the edge bends less than two pixels over a tile): then there is nothing to find out
    bool sky = F.mwk <= .004f;
    for (int n = 0; n < 4 && sky; n++) { corner_t* k = &g[n >> 1 ? GY - 1 : 0][n & 1 ? GX - 1 : 0]; corner(k, tx + (n & 1 ? TW : 0), ty + (n >> 1 ? TH : 0)); sky = k->D < dsky - (int32_t)(.012f * 16777216.0f); }
    if (sky && !F.glare && !F.glow && head[i] == 0xffff) { for (int y = 0; y < TH; y++) memset(out_ + (ty + y) * W + tx, 0, TW * 2); return; }      // and no star: black
    memset(px, 0, TW * TH * 2);
    if (!sky) {
    for (int y = 0; y < GY; y++) for (int x = 0; x < GX; x++) corner(&g[y][x], tx + x * 8, ty + y * 8);
    // what each block is
    enum { NONE, SKY, AIR, HAZE, IN, NZ, NIGHT, LIMB }; uint8_t kind[TH / 8][TW / 8]; int32_t mmax = 0;
    for (int by = 0; by < TH / 8; by++) for (int bx = 0; bx < TW / 8; bx++) {
        const corner_t *c00 = &g[by][bx], *c10 = c00 + 1, *c01 = c00 + GX, *c11 = c01 + 1; int k = NONE;
        const int32_t lo = min4(c00->D, c10->D, c01->D, c11->D), hi = max4(c00->D, c10->D, c01->D, c11->D);
        const bool mw = (c00->mw | c10->mw | c01->mw | c11->mw) > MW0, dark = max4(c00->li, c10->li, c01->li, c11->li) < 256;
        if (hi < dsky || (hi < 0 && dark)) k = mw ? SKY : NONE;
        else if (hi < 0) k = AIR;
        else if (F.moon && dark && lo > 0 && (lt[c00->di >> 8].hz & lt[c10->di >> 8].hz & lt[c01->di >> 8].hz & lt[c11->di >> 8].hz & 256)) k = HAZE;       // in the dive, far away on the night side: all haze
        else if (lo < din) k = !dark || F.lamps || F.moon || (mw && lo < 0) ? LIMB : NONE;
        else if (!dark) k = IN;
        else if (F.moon) { const int32_t m = min4(c00->m, c10->m, c01->m, c11->m); if (m >= NZMIN * 256) { k = NZ; mmax = max4(max4(c00->m, c10->m, c01->m, c11->m), mmax, 0, 0); } else k = IN; }
        else if (F.lamps) k = NIGHT;
        kind[by][bx] = (uint8_t)k;
    }
    const float mf = mmax * (1 / 256.0f), ml = mf * F.lift; const int P = ml < 12 ? -1 : ml < 48 ? 0 : ml < 192 ? 1 : ml < 768 ? 2 : 3; nz_t q[GY][GX]; uint64_t have = 0;     // P: the finest layer whose texel is 3 pixels or more somewhere in this tile; -1: the chart itself
    nze_t nv[TW / 8]; int8_t vlast[TW / 8]; memset(vlast, -3, sizeof vlast);
    for (int by = 0; by < TH / 8; by++) {
        uint32_t edge[8]; int last = -2, nlast = -2; nze_t ne;
        for (int bx = 0; bx < TW / 8; bx++) {
            const corner_t *c00 = &g[by][bx], *c10 = c00 + 1, *c01 = c00 + GX, *c11 = c01 + 1; uint16_t* const d = px + by * 8 * TW + bx * 8; const int X = tx + bx * 8, Y = ty + by * 8, k = kind[by][bx];
            if (k == NONE) continue;
            const bool lamps = k >= IN && F.lamps && min4(c00->li, c10->li, c01->li, c11->li) < LAMPROW && lamps_near(c00, c10, c01, c11);       // where the sun is higher no lamp shows
            if (k == HAZE) { const uint32_t o = dpal[KH]; for (int y = 0; y < 8; y++) { const uint32_t* dd = dth + ((Y + y) & 31) * 32 + (X & 31); for (int x = 0; x < 8; x++) d[y * TW + x] = packq(o, dd[x]); } }
            else if (k == SKY) sky_block(d, c00, c10, c01, c11, X, Y);
            else if (k == AIR) air_block(d, c00, c10, c01, c11, X, Y);
            else if (k == LIMB) limb_block(d, c00, c10, c01, c11, X, Y, lamps);
            else if (k == IN) { inner_block(d, c00, c10, c01, c11, X, Y, edge, last == bx - 1, lamps, F.coarse); last = bx; }
            else if (k == NIGHT) { if (lamps) night_block(d, c00, c10, c01, c11, X, Y); }
            else {
                for (int n = 0; n < 4; n++) { const int cy = by + (n >> 1), cx = bx + (n & 1), id = cy * GX + cx; if (!(have >> id & 1)) { nz_corner(&q[cy][cx], &g[cy][cx], P); have |= 1ull << id; } }
                const nz_t *q00 = &q[by][bx], *q10 = q00 + 1, *q01 = q00 + GX, *q11 = q01 + 1;
                uint8_t cb[64]; nz_cloud(d, q00, q10, q01, q11, X, Y, P, cb, &ne, nlast == bx - 1, &nv[bx], vlast[bx] == by - 1); nlast = bx; vlast[bx] = (int8_t)by;
                if (lamps && (q00->lf | q10->lf | q01->lf | q11->lf) && ((q00->lg | q10->lg | q01->lg | q11->lg) > LGMIN || min4(c00->m, c10->m, c01->m, c11->m) < 8 * 256)) { const lt_t* e = lt + ((c00->di + c10->di + c01->di + c11->di) >> 10); const uint32_t lk = e->lk * (256 - (e->hz * (uint32_t)F.moon >> 8)) >> 8; if (lk > 12) nz_lamps(d, q00, q10, q01, q11, X, Y, lk, cb); }
            }
        }
    }
    }
    tile_stars(px, i, tx, ty);
    if (F.glare) { glare(px, tx, ty); ghosts(px, tx, ty); }
    if (F.white) for (int y = 0; y < TH; y++) {        // the cloud takes the picture: what is far (the top) first
        const int k = F.white * 2 - (ty + y) * 256 / H; if (k <= 0) continue;
        uint16_t* p = px + y * TW; const uint32_t* d = dth + ((ty + y) & 31) * 32; const uint32_t k8 = k > 256 ? 256 : (uint32_t)k;
        for (int x = 0; x < TW; x++) {       // red, green and blue go up together, by the same threshold: no tint on the way
            const uint32_t t = chance(d[(tx + x) & 31]), c = p[x], r = c >> 11, g = c >> 6 & 31, b = c & 31, g2 = g + (((31 - g) * k8 + t) >> 8);
            p[x] = (uint16_t)((r + (((31 - r) * k8 + t) >> 8)) << 11 | g2 << 6 | (g2 >> 4) << 5 | (b + (((31 - b) * k8 + t) >> 8)));
        }
    }
    if (F.glow) glow_tile(px, 1, TW, tx, ty, TW, TH);
    for (int y = 0; y < TH; y++) memcpy(out_ + (ty + y) * W + tx, px + y * TW, TW * 2);
}
static void tiles(int core) { for (int i; (i = TAKE()) < NT;) tile(core, i); }

void space_draw(uint16_t* out, float t) {
    if (!L.ok) under_aim();
    setup(t); stars(t); LF.n[0] = LF.n[1] = 0;
    if (F.moon && F.lamps) lamps_frame();
    out_ = out;
    if (!F.glow) { glow_clear(); both(tiles); return; }     // before the sun there is nothing that glows
    glow_set(18, F.gain); both(tiles);
    for (int c = 0; c < 2; c++) for (int i = LF.from[c]; i < LF.from[c] + LF.n[c]; i++) glow_add((vis[i].x >> 4) - 8, (vis[i].y >> 4) - 8, vis[i].r >> 9, vis[i].g >> 9, vis[i].b >> 9);       // the lamps glow
    glow_blur(); if (F.glare && t < T_SUN + 5) glow_rays(F.sunx, F.suny, .85f * minf(F.sunk * 2, 1) * (1 - smooth(T_SUN + 2.5f, T_SUN + 5, t)));       // the rays: in the first seconds of the sun only
}
