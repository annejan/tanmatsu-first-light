// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// The sky of one picture. sky_set() makes a small table of its colours: a height over the horizon every 8
// rows by 33 directions from the sun's (close together near the sun), and only the part that the picture
// shows. A column of the picture takes its colours from that table and goes straight from one to the next.
// A colour is one word while the column is made: red in 10 bits, green and blue in 11 bits each. That is
// 2 or 3 bits more than the screen has, so a pattern of 32 by 32 thresholds can turn it into RGB565
// without bands. Sums and steps of such words are right as long as no colour leaves its bits.
// Over it: high clouds (a small picture of streaks on a flat layer far above, lit by the low sun), the
// curtains of the aurora, stars from a hash of the direction, a few bright stars with a cross, the Milky
// Way, shooting stars at fixed times, a thin moon over the place where the sun will come, and the sun's
// disc with its halo.
#include "demo.h"
#define NA 33                   // directions: 0 to 180 degrees from the sun's, both sides the same
#define NJ 33                   // heights: every 8 rows, to 256
#define DN 32                   // the pattern's side
#define RING 4096               // directions around, for the stars
#define LV 16                   // the aurora's levels of light
#define AU 96                   // steps up a curtain
#define NC 3                    // curtains
#define NB 20                   // bright stars
#define RMAX 992                // white: 248 * 4, 252 * 8, 248 * 8
#define GMAX 2016
#define BMAX 1984
#define MWC 188                 // the Milky Way's highest row: it is a circle that leans 38 degrees
#define MWAZ 5.4f               // where it comes up
#define MR 20                   // the moon's picture reaches this far from its middle
#define MOON 100                // its row over the horizon: 22.6 degrees
#define CM 5                    // the clouds' picture: 64 by 64, and 4 more that are each half as high
#define HCW 700.0f              // the clouds' height over the eye, map texels: how fast they pass
// Internal RAM is short. What a column reads at random for each pixel is there: the thresholds (16 bits each), the clouds'
// picture, the aurora's light and the small tables. What is read in order or seldom is in PSRAM, in one piece.
static struct {
    uint16_t grid[NA][NJ][3];       // the sky's table, 16ths of a unit: written for each picture, read by a column at two directions
    float atanu[W];                 // a column's angle from the middle
    float kd[NJ], kh[NJ], eldeg[NJ], sel[NJ], cel[NJ], belt[NJ], shade[NJ], caz[NA], adeg[NA], gaz[NA], opp[NA];     // for sky_set
    uint8_t sunp[1024];             // the sun's disc and halo by distance squared
    uint8_t moon[2 * MR + 1][2 * MR + 1][2];    // the moon, a column at a time: its lit crescent, and its dark part with the halo
}* B;
#define grid B->grid
#define atanu B->atanu
static float inv8[NJ];
static uint16_t dth[DN][DN]; static uint32_t* alut; static uint8_t* ctex; static const uint16_t coff[CM] = {0, 4096, 6144, 7168, 7680};
static uint8_t nz[512], sbr[64], arcp[2][NJ], bell[64], cfade[NJ]; static uint16_t gazi[NA]; static int8_t sin8[256]; static uint16_t sc565[4][32];
static struct { float az; uint16_t e; uint8_t tint, ph, big; } bs[NB];
static const uint8_t twk[16] = {16, 15, 16, 12, 16, 16, 13, 16, 10, 16, 15, 16, 16, 12, 16, 14};
// The curtains, the far one first. Each is an arc over the side away from the sun, highest in its middle and down to the horizon at both ends,
// as a long band looks from under it. The lower edge's highest row and how far it folds up and down, the height, the light,
// how many folds and rays go around, how fast the rays run (rays a second), and where its middle is.
static const struct { uint8_t foot, amp; uint16_t high, gain, fold, ray; float run, az; } CU[NC] = {{44, 12, 120, 210, 32, 1024, 14, .2f}, {64, 20, 170, 240, 16, 512, -11, -.25f}, {88, 30, 240, 256, 8, 256, 8, .1f}};
static float cosz[NC], sinz[NC];
// ---- one picture's own numbers: nothing changes these while the columns are drawn ----
static float yaw_; static int stars_, twi_;
static int aur_, arc_[2], cur_, grow_, breath_; static uint32_t afold[NC], arip[NC], aenv[NC], aknot[NC], aray[NC], aray2[NC];
static int mw_; static float mws, mwc;
static int nvis; static struct { int16_t x, e; uint16_t c[3]; uint8_t big; } vis[NB];
static int nmet; static struct { float x0, x1, e0, e1; int b; } met[2];
static int sun_on, sun_x, sun_y, sun_k[3], moon_on, moon_x, moon_y, moon_k[2][3];
static int cld_; static int16_t cb_[NJ][3], cs_[NJ][3]; static float eu_, ev_, cdu[2], cdv[2];

// The thresholds: each next one goes where the ones before it are the farthest away (also over the edges).
_Static_assert(LV * AU * 4 >= DN * DN * 6, "the aurora's table is the room that pattern() works in");
static void pattern(void* room) {     // room: 6 KB to work in
    enum { R = 6 }; float* en = room; uint16_t* rank = (uint16_t*)(en + DN * DN); float k[2 * R + 1][2 * R + 1];
    for (int y = -R; y <= R; y++) for (int x = -R; x <= R; x++) k[y + R][x + R] = expf(-(x * x + y * y) / (2 * 1.9f * 1.9f));
    for (int i = 0; i < DN * DN; i++) en[i] = unit(hash(i + 3)) * 1e-3f;
    for (int n = 0; n < DN * DN; n++) {
        int at = 0; for (int i = 1; i < DN * DN; i++) if (en[i] < en[at]) at = i;
        rank[at] = n; en[at] = 1e9f;
        for (int y = -R; y <= R; y++) for (int x = -R; x <= R; x++) en[((at / DN + y) & (DN - 1)) * DN + ((at + x) & (DN - 1))] += k[y + R][x + R];
    }
    // green goes the other way than red: the two rest errors then take away from each other's light
    for (int x = 0; x < DN; x++) for (int y = 0; y < DN; y++) { const uint32_t r = rank[y * DN + x], b = rank[((y + 7) & (DN - 1)) * DN + ((x + 13) & (DN - 1))]; dth[x][y] = ((1023 - r) >> 5) << 11 | (r >> 5) << 6 | b >> 4; }     // green, red, blue: 5, 5 and 6 bits; green and blue are where a colour's word has them
}
// A curtain's light by height (0: its lower edge) for each level: a sharp bright lower edge, green over it, and
// violet towards the top. The strong levels have a white edge. In units of 4: three curtains over each other
// still fit a word, and the column then adds them to the sky with a stop at white.
static void curtains(void) {
    for (int l = 1; l <= LV; l++) for (int u = 0; u < AU; u++) {
        const float I = l / (float)LV, x = u / (AU - 1.0f), edge = smooth(0, .02f, x), body = edge * expf(-x * 5), viol = smooth(.06f, .38f, x) * powf(1 - x, 1.3f) * 1.5f, hot = I * I * edge * expf(-x * 20);
        const float r = I * (.07f * body + .34f * viol) + .66f * hot, g = I * (.60f * body + .05f * viol) + .70f * hot, b = I * (.20f * body + .52f * viol) + .58f * hot;
        alut[(l - 1) * AU + u] = (uint32_t)(minf(r, 1) * (RMAX / 4)) << 22 | (uint32_t)(minf(g, 1) * (GMAX / 4)) << 11 | (uint32_t)(minf(b, 1) * (BMAX / 4));
    }
}
// The clouds' picture, 64 by 64 and the same again at each edge: how thick the cloud is, 0 to 16. Long streaks along
// the first axis, with fine threads in them and here and there ripples across. After it the same picture with
// its second axis halved, 6 times: a column that goes fast over the layer near the horizon takes a smaller one.
static float lat2(int x, int y, int px, int py, int o) { return unit(hash3(x & (px - 1), y & (py - 1), o)); }
static float noise2(float x, float y, int px, int py, int o) {
    const int xi = (int)floorf(x), yi = (int)floorf(y); float fx = x - xi, fy = y - yi; fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    return mixf(mixf(lat2(xi, yi, px, py, o), lat2(xi + 1, yi, px, py, o), fx), mixf(lat2(xi, yi + 1, px, py, o), lat2(xi + 1, yi + 1, px, py, o), fx), fy);
}
static void streaks(void) {
    for (int u = 0; u < 64; u++) for (int v = 0; v < 64; v++) {
        const float a = u * (2 * PI / 64), fv = v + 5 * sinf(a + 1) + 2.5f * sinf(2 * a + 4) + 64, big = noise2(u / 32.0f, fv / 16, 2, 4, 1), mid = noise2(u / 16.0f, fv / 8, 4, 8, 2), fine = noise2(u / 16.0f, fv / 4, 4, 16, 3), hair = noise2(u / 8.0f, fv / 2, 8, 32, 4),
                    rip = smooth(.55f, .8f, noise2(u / 32.0f + 7, fv / 32 + 3, 2, 2, 5)) * (.5f + .5f * sinf(u * (2 * PI * 8 / 64) + 5 * mid)),
                    n = big * .46f + mid * .28f + fine * .20f + hair * .06f + rip * .12f;
        ctex[u * 64 + v] = (int)(16 * smooth(.47f, .70f, n) + .5f);
    }
    for (int m = 1; m < CM; m++) for (int u = 0; u < 64; u++) for (int v = 0; v < 64 >> m; v++) { const uint8_t* s = ctex + coff[m - 1] + (u << (7 - m)) + 2 * v; ctex[coff[m] + (u << (6 - m)) + v] = (s[0] + s[1] + 1) >> 1; }
}
bool sky_init(void) {
    alut = plat_fast(LV * AU * 4); ctex = plat_fast(64 * 124); B = plat_big(sizeof *B); if (!alut || !ctex || !B) return false;
    pattern(alut); curtains(); streaks();
    for (int x = 0; x < W; x++) atanu[x] = atanf((x - W / 2 + .5f) / FL);
    for (int j = 0; j < NJ; j++) {
        const float row = j * 8, e = row / FL, el = atanf(e), deg = el * (180 / PI); B->kd[j] = expf(-e * 4.5f); B->kh[j] = expf(-e * 9); B->eldeg[j] = deg; B->sel[j] = sinf(el); B->cel[j] = cosf(el);
        B->belt[j] = expf(-(deg - 9) * (deg - 9) / 30); B->shade[j] = expf(-deg / 3.5f); arcp[0][j] = (int)(255 * expf(-(row - 30) * (row - 30) / 3600)); arcp[1][j] = (int)(255 * expf(-(row - 44) * (row - 44) / 4200));
        inv8[j] = j ? 1 / row : 0; cfade[j] = (int)(255 * smooth(16, 72, row));
    }
    for (int i = 0; i < NA; i++) { const float a = PI * i * i / ((NA - 1) * (NA - 1)); B->caz[i] = cosf(a); B->adeg[i] = a * (180 / PI); B->gaz[i] = expf(-a * a / 1.5f); gazi[i] = (int)(256 * expf(-a * a / .9f)); B->opp[i] = smooth(1.5f, 2.8f, a); }
    for (int i = 0; i < 512; i++) nz[i] = hash(i * 2654435761u + 99) >> 24;
    for (int i = 0; i < 1024; i++) { const float r = sqrtf(i); B->sunp[i] = (int)(r < 6 ? 255 : r < 7.5f ? 255 - 150 * smooth(6, 7.5f, r) : 105 * expf(-(r - 7.5f) / 5.5f) * (1 - smooth(24, 32, r))); }
    for (int i = 0; i < 64; i++) { const float u = i / 63.0f; sbr[i] = (int)(3 + 5 * u + 23 * u * u * u * u * u * u); bell[i] = (int)(255 * expf(-i / 8.0f)); }
    // The moon: a thin crescent, lit from below where the sun is; a disc of 16 pixels less a larger one that sits a little higher.
    // 16 points for each pixel make its edges soft. Its dark part is just lighter than the sky, and a small halo lies round the lit edge.
    for (int x = -MR; x <= MR; x++) for (int y = -MR; y <= MR; y++) {
        int lit = 0, dark = 0;
        for (int i = 0; i < 16; i++) { const float px = x + (i & 3) * .25f - .375f, py = y + (i >> 2) * .25f - .375f, qx = px - .6f, qy = py + 3.4f; if (px * px + py * py < 64) { if (qx * qx + qy * qy > 8.35f * 8.35f) lit++; else dark++; } }
        const float hd = sqrtf(x * x + (y - 4.0f) * (y - 4.0f)), halo = hd < 17 ? (1 - hd / 17) * (1 - hd / 17) : 0;
        B->moon[x + MR][y + MR][0] = lit * 255 / 16; B->moon[x + MR][y + MR][1] = (int)(dark * (105 / 16.0f) + 150 * halo * (16 - dark) / 16);
    }
    for (int k = 0; k < NC; k++) { cosz[k] = cosf(SUN_AZ + PI + CU[k].az); sinz[k] = sinf(SUN_AZ + PI + CU[k].az); }
    for (int i = 0; i < 256; i++) sin8[i] = (int)(127 * sinf(i * (2 * PI / 256)));
    static const float tint[4][3] = {{1, 1, 1}, {.72f, .84f, 1}, {1, .9f, .62f}, {1, .68f, .42f}};
    for (int t = 0; t < 4; t++) for (int b = 0; b < 32; b++) sc565[t][b] = (int)(b * tint[t][0]) << 11 | (int)(b * 2 * tint[t][1]) << 5 | (int)(b * tint[t][2]);
    for (int i = 0; i < NB; i++) { const uint32_t h = hash(i * 977 + 31); bs[i].az = unit(h) * 2 * PI; bs[i].e = 16 + (hash(h) & 255) * 200 / 256; bs[i].tint = h >> 24 & 3; bs[i].ph = h >> 26 & 15; bs[i].big = i < 9; }
    return true;
}
INLINE float turn(float a) { a *= 1 / (2 * PI); a -= (float)(int)a; return a < 0 ? a + 1 : a; }     // an angle as a part of the circle, 0 to 1
INLINE float half(float a) { a *= 1 / (2 * PI); a -= (float)(int)(a + (a < 0 ? -.5f : .5f)); return a * (2 * PI); }   // -pi to pi
INLINE float disp(float v) { v = clampf(v, 0, 1.998f) * 512; const int i = (int)v; return curve[i] + (curve[i + 1] - curve[i]) * (v - i); }   // light to the screen's 0 to 255, between the table's steps too
INLINE uint32_t drift(float cells, float t, float speed, int seed) { float p = t * speed + seed * 17.3f; p -= cells * (float)(int)(p / cells); if (p < 0) p += cells; return (uint32_t)(p * 256); }   // 24.8, under cells
// Noise along a ring of `cells` (a power of 2) values; p: 24.8. 0 to 255.
INLINE int n1(uint32_t p, int cells, int o) { const int i = p >> 8, f = p & 255, a = nz[((i & (cells - 1)) + o) & 511], b = nz[(((i + 1) & (cells - 1)) + o) & 511]; return a + ((b - a) * f >> 8); }
INLINE int n1s(uint32_t p, int cells, int o) { const int i = p >> 8; int f = p & 255; f = f * f * (768 - 2 * f) >> 16; const int a = nz[((i & (cells - 1)) + o) & 511], b = nz[(((i + 1) & (cells - 1)) + o) & 511]; return a + ((b - a) * f >> 8); }   // rounder
// How much cloud a place of the layer may have, 0 to 256: wide patches with open sky between them. A soft start and a soft end: a patch has no edge.
INLINE int patch(int tu, int tv) { int a = (n1s((uint32_t)((tu * 61 + tv * 9) >> 13), 256, 600) * n1s((uint32_t)((tv * 11 - tu * 23) >> 13), 256, 800) >> 8) - 30; return a < 0 ? 0 : a > 72 ? 256 : a * a * (216 - 2 * a) * 2876 >> 22; }

void sky_set(view_t* v) {
    const float d = v->sun, f = v->fade, night = 1 - smooth(-14, -4, d), blue = smooth(-14, -4, d), day = smooth(-4, 7, d);
    static const float Z[3][3] = {{.007f, .014f, .050f}, {.020f, .046f, .140f}, {.072f, .180f, .420f}}, Hc[3][3] = {{.016f, .036f, .075f}, {.080f, .105f, .200f}, {.330f, .390f, .450f}};
    float zen[3], hor[3];
    for (int c = 0; c < 3; c++) { zen[c] = Z[0][c] + (Z[1][c] - Z[0][c]) * blue + (Z[2][c] - Z[1][c]) * day; hor[c] = Hc[0][c] + (Hc[1][c] - Hc[0][c]) * blue + (Hc[2][c] - Hc[1][c]) * day; }
    const float up = smooth(-1.5f, 4, d), red = 1 - smooth(0, 8, d), tw = smooth(-13, -3, d) * (1 - smooth(2, 9, d)), ey = 1 / (4 + 12 * smooth(-12, -1, d)), su = smooth(-2, 3, d), gold = su * (1 - smooth(5, 12, d)),
                bv = smooth(-9, -3, d) * (1 - smooth(-1, 4, d)), sd = sinf(d * (PI / 180)), cd = cosf(d * (PI / 180));
    // the light for the land: from the sky as it is, a warm low sun, and a little green under the aurora
    for (int c = 0; c < 3; c++) { static const float lowsun[3] = {1.9f, .75f, .25f}, highsun[3] = {1.5f, 1.3f, 1.0f}, glow[3] = {.045f, .016f, .022f}; v->sunc[c] = mixf(highsun[c], lowsun[c], red) * up; v->amb[c] = zen[c] * .9f + hor[c] * .65f + glow[c] * tw; }
    v->amb[0] += .004f * v->aurora; v->amb[1] += (.034f + .008f * v->pulse) * v->aurora; v->amb[2] += .014f * v->aurora;
    // which part of the table this picture needs
    const float rc = fabsf(half(v->yaw - SUN_AZ)), a0 = rc < .7f ? 0 : rc - .7f, a1 = minf(rc + .7f, PI); int i0 = (int)(sqrtf(a0 * (1 / PI)) * (NA - 1)), i1 = (int)(sqrtf(a1 * (1 / PI)) * (NA - 1)) + 1; if (i1 > NA - 1) i1 = NA - 1;
    int j1 = (int)(v->horizon + (W / 2) * fabsf(v->roll)) / 8 + 2; j1 = j1 < 2 ? 2 : j1 > NJ - 1 ? NJ - 1 : j1;
    static const float ramp[12][3] = {{.74f, .54f, .22f}, {.72f, .42f, .12f}, {.64f, .27f, .08f}, {.50f, .16f, .10f}, {.35f, .095f, .13f}, {.215f, .065f, .15f}, {.125f, .045f, .12f}, {.07f, .03f, .08f}, {.036f, .016f, .044f}, {.016f, .007f, .02f}, {.005f, .002f, .006f}, {0, 0, 0}};
    for (int i = i0; i <= i1; i++) {
        const float ax = B->adeg[i] * (1 / 55.0f), ax2 = ax * ax, ov = B->opp[i] * bv;
        for (int j = 0; j <= j1; j++) {
            const float k = B->kd[j]; float r = zen[0] + (hor[0] - zen[0]) * k, g = zen[1] + (hor[1] - zen[1]) * k, b = zen[2] + (hor[2] - zen[2]) * k;
            if (ov > 0) { const float s = 1 - .4f * ov * B->shade[j], p = ov * B->belt[j]; r = r * s + .13f * p; g = g * s + .05f * p; b = b * s + .085f * p; }     // away from the sun: the earth's shadow, and a pink belt over it
            if (tw > 0) {       // before the sun: yellow at its place, then orange, magenta and violet, in rings that are wider than high
                const float ye = B->eldeg[j] * ey, m = sqrtf(ye * ye + ax2) * 5;
                if (m < 10.99f) { const int q = (int)m; const float w = (m - q) * tw, u = tw - w; r += ramp[q][0] * u + ramp[q + 1][0] * w; g += ramp[q][1] * u + ramp[q + 1][1] * w; b += ramp[q][2] * u + ramp[q + 1][2] * w; }
            }
            if (su > 0) {       // the sun is up: a warm glow round it, and gold along the horizon
                const float cg = B->cel[j] * B->caz[i] * cd + B->sel[j] * sd, gl = su / (1 + 46 * (1 - cg)), gh = gold * B->gaz[i] * B->kh[j];
                r += .42f * gl + .40f * gh; g += .35f * gl + .25f * gh; b += .24f * gl + .06f * gh;
            }
            if (v->world == WORLD_CLOUDS) { const float m = B->shade[j] * .5f, y = (r + g + b) * .36f + .012f; r += (y - r) * m; g += (y - g) * m; b += (y - b) * m; }   // over the clouds: their far edge is a pale mist
            grid[i][j][0] = (int)(disp(r * f) * (16 * RMAX / 255.0f)); grid[i][j][1] = (int)(disp(g * f) * (16 * GMAX / 255.0f)); grid[i][j][2] = (int)(disp(b * f) * (16 * BMAX / 255.0f));
        }
        for (int j = j1 + 1; j < NJ; j++) for (int c = 0; c < 3; c++) grid[i][j][c] = grid[i][j1][c];
    }
    const float f1 = minf(f, 1); yaw_ = v->yaw; stars_ = (int)(32 * night * f1); twi_ = (int)(v->t * 7.5f);
    // the high clouds: none at night; dark before the dawn, then pink, and gold towards the sun, when the sun lights them from below; white by day.
    // Where the eye is under their layer (they also drift), and their colours at each height, as the sky's own: the land's far haze takes them too.
    cld_ = (int)(256 * smooth(-13.5f, -7, d) * f1 > 255 ? 255 : 256 * smooth(-13.5f, -7, d) * f1);
    if (cld_) {
        const float ex = v->x * (1 / HCW) + v->t * .011f, ey2 = v->y * (1 / HCW) + v->t * .004f, ca = cosf(SUN_AZ + 1.05f), sa = sinf(SUN_AZ + 1.05f); float eu = 8 * (ex * ca + ey2 * sa), ev = 32 * (ey2 * ca - ex * sa);
        eu -= 64 * (float)(int)(eu * (1 / 64.0f)); ev -= 64 * (float)(int)(ev * (1 / 64.0f)); eu_ = eu; ev_ = ev; cdu[0] = 8 * FL * ca; cdu[1] = 8 * FL * sa; cdv[0] = -32 * FL * sa; cdv[1] = 32 * FL * ca;
        const float lit = smooth(-9.5f, -3, d), dk = smooth(2, 11, d), low = lit * (1 - dk);
        static const float pink[3] = {.60f, .27f, .33f}, gld[3] = {1.05f, .62f, .22f}, white[3] = {.47f, .48f, .50f}, sunny[3] = {.30f, .24f, .12f};
        for (int j = 0; j <= j1; j++) for (int c = 0; c < 3; c++) {
            const float sc = c == 0 ? 16 * RMAX / 255.0f : c == 1 ? 16 * GMAX / 255.0f : 16 * BMAX / 255.0f, base = zen[c] * .8f * (1 - lit) + pink[c] * low * (.75f + .25f * B->kd[j]) + white[c] * dk, sun = (gld[c] - pink[c] * .8f) * low * (.5f + .5f * B->kd[j]) + sunny[c] * dk;
            const float b0 = disp(base * f), b1 = disp((base + sun) * f); cb_[j][c] = (int)(b0 * sc); cs_[j][c] = (int)((b1 - b0) * sc);
        }
    }
    // the Milky Way: its circle, and how much it glows
    mw_ = (int)(255 * night * f1); mws = MWC * sinf(MWAZ), mwc = MWC * cosf(MWAZ);
    // the aurora: a faint low glow first; over 0.12 the curtains come. At T_AURORA they shoot up out of the glow in a
    // second, with a flare of their lower edges on the beat. Then: how far each curtain's folds, knots and rays have moved.
    { const float a = v->aurora, low = sqrtf(a), ta = v->t - T_AURORA, p = 1 - clampf(ta * (1 / 1.2f), 0, 1), gr = ta < 0 ? 1 : 1 - p * p * p, flare = ta < 0 || ta > 3 ? 0 : expf(-ta * 2.2f);
      float cu = smooth(.12f, .7f, a); if (ta > 0 && ta < 2.5f) cu = maxf(cu, smooth(.12f, .2f, a) * (1 - smooth(1.5f, 2.5f, ta)));
      aur_ = (int)(256 * a * f1); arc_[0] = (int)(256 * f1 * low * (2.6f - 2.0f * cu)); arc_[1] = (int)(256 * f1 * cu * (1 + flare)); cur_ = (int)(256 * cu * f1 * (1 + .12f * v->pulse + .8f * flare)); grow_ = (int)(256 * (.06f + .94f * gr)); breath_ = (int)(256 * (1 + .04f * v->pulse)); }
    for (int c = 0; c < NC && cur_; c++) {
        const float s = CU[c].run > 0 ? 1 : -1, t = v->t;
        afold[c] = drift(CU[c].fold, t, .045f * s, c); arip[c] = drift(CU[c].fold * 4, t, -.22f * s, c + 3); aenv[c] = drift(4, t, .017f * s, c + 6);
        aknot[c] = drift(32, t, .8f * s, c + 9); aray[c] = drift(CU[c].ray, t, CU[c].run, c + 12); aray2[c] = drift(CU[c].ray / 4, t, -CU[c].run * .11f, c + 15);
    }
    // the bright stars that this picture shows
    nvis = 0;
    if (stars_) for (int i = 0; i < NB; i++) {
        const float rel = half(bs[i].az - v->yaw); if (fabsf(rel) > .72f) continue;
        float sn, cs; sincos_fast(rel, &sn, &cs); int b = (bs[i].big ? 31 : 24) * twk[(bs[i].ph + twi_) & 15] * stars_ >> 9; const uint16_t* t = sc565[bs[i].tint];
        vis[nvis].x = (int)(W / 2 + FL * sn / cs); vis[nvis].e = bs[i].e; vis[nvis].big = bs[i].big; vis[nvis].c[0] = t[b]; vis[nvis].c[1] = t[b * 5 >> 3]; vis[nvis].c[2] = t[b * 3 >> 3]; nvis++;
    }
    // shooting stars: where on the screen and when; each goes its way in under a second
    static const struct { float t, dur, x, e, dx, de, b; } M[] = {{37.0f, .55f, 250, 96, -130, -34, .7f}, {44.5f, .5f, 90, 110, 120, -40, .6f}, {53.25f, .6f, 300, 120, -150, -48, .8f}, {61.0f, .5f, 120, 84, 110, -26, .6f},
        {70.5f, .55f, 330, 104, -140, -30, .7f}, {84.0f, .9f, 60, 122, 250, -66, 1.0f}, {90.0f, 1.1f, 350, 128, -280, -80, 1.0f}, {93.5f, .5f, 150, 90, 100, -30, .7f}};
    nmet = 0; const float mf = (1 - smooth(-5, -1.5f, d)) * f1;
    for (unsigned i = 0; i < sizeof M / sizeof *M && nmet < 2 && mf > 0; i++) {
        const float p = (v->t - M[i].t) / M[i].dur; if (p <= 0 || p >= 1) continue;
        const float head = p * (2 - p) * .35f + p * .65f, tail = maxf(0, head - .42f * sinf(p * PI) - .04f);
        met[nmet].x0 = M[i].x + M[i].dx * tail; met[nmet].x1 = M[i].x + M[i].dx * head; met[nmet].e0 = M[i].e + M[i].de * tail; met[nmet].e1 = M[i].e + M[i].de * head; met[nmet].b = (int)(31 * M[i].b * mf * smooth(0, .12f, p) * (1 - smooth(.7f, 1, p))); nmet++;
    }
    // the sun: where it is in the picture, its disc and its near halo
    const int sun_r = (int)(sd / cd * FL);
    { const float rel = half(SUN_AZ - v->yaw); const bool ahead = fabsf(rel) < 1.4f;
      v->sunx = ahead ? W / 2 + FL * tanf(rel) : rel > 0 ? 9 * W : -8 * W; v->suny = v->horizon + (v->sunx - W / 2) * v->roll - sun_r; }
    // the moon stands over the place where the sun will come, and pales when it does
    { const float k = (1 - smooth(-1, 3, d)) * f1, dim = k * (1 - smooth(-9, -3, d)); moon_on = k > .01f && v->sunx > -MR && v->sunx < W + MR; moon_x = (int)v->sunx; moon_y = (int)v->suny + sun_r - MOON;
      moon_k[0][0] = (int)(k * 1.2f * RMAX); moon_k[0][1] = (int)(k * 1.15f * GMAX); moon_k[0][2] = (int)(k * 1.0f * BMAX); moon_k[1][0] = (int)(dim * .12f * RMAX); moon_k[1][1] = (int)(dim * .15f * GMAX); moon_k[1][2] = (int)(dim * .22f * BMAX); }
    sun_on = d > -1.6f && f > .02f && v->sunx > -40 && v->sunx < W + 40; sun_x = (int)v->sunx; sun_y = (int)v->suny;
    { const float k = 1.7f * minf(f * f, 1.5f) * smooth(-1.6f, .4f, d), low = 1 - smooth(1, 9, d); sun_k[0] = (int)(k * RMAX); sun_k[1] = (int)(k * GMAX * mixf(.95f, .74f, low)); sun_k[2] = (int)(k * BMAX * mixf(.86f, .36f, low)); }
}
INLINE int around(float az, int* w) {     // which two directions of the table, and how much of the second, 0 to 256
    const float p = sqrtf(fabsf(half(az - SUN_AZ)) * (1 / PI)) * (NA - 1); int i = (int)p; if (i > NA - 2) i = NA - 2;
    *w = (int)((p - i) * 256); return i;
}
uint16_t sky_haze(int x) {
    int w; const int i = around(yaw_ + atanu[x], &w); const uint16_t *a = grid[i][0], *b = grid[i + 1][0];
    const int r = a[0] + ((b[0] - a[0]) * w >> 8), g = a[1] + ((b[1] - a[1]) * w >> 8), bl = a[2] + ((b[2] - a[2]) * w >> 8);
    return (r + 256) >> 9 << 11 | (g + 256) >> 9 << 5 | (bl + 512) >> 10;
}
INLINE uint32_t pack(int r, int g, int b) { return ((uint32_t)r << 22) + ((uint32_t)g << 11) + (uint32_t)b; }      // also for steps under 0
INLINE int part(int x, int s) { return (x + ((x >> 31) & ((1 << s) - 1))) >> s; }       // x over 2^s, towards 0: a step never goes past its end

HOT void sky_column(uint16_t* col, int x, int rows, float hx) {
    if (rows <= 0) return;
    const float az = yaw_ + atanu[x]; const int h0 = (int)hx;
    int w; const int i = around(az, &w); const uint16_t (*g0)[3] = grid[i], (*g1)[3] = grid[i + 1];
    const int ebot = h0 - rows + 1, jlo = ebot <= 0 ? 0 : ebot >= 256 ? NJ - 1 : ebot >> 3, jhi = h0 < 0 ? 0 : h0 >= 248 ? NJ - 1 : (h0 >> 3) + 1;      // the heights that this column needs
    int c[NJ][3];
    for (int j = jlo; j <= jhi; j++) { c[j][0] = g0[j][0] + ((g1[j][0] - g0[j][0]) * w >> 8); c[j][1] = g0[j][1] + ((g1[j][1] - g0[j][1]) * w >> 8); c[j][2] = g0[j][2] + ((g1[j][2] - g0[j][2]) * w >> 8); }
    const float ta = turn(az); const uint32_t ring = (uint32_t)(ta * 65536);      // the direction: 16 bits around
    const float rel = fabsf(half(az - SUN_AZ)); const int away = (int)(256 * smooth(.45f, 1.25f, rel));
    float sn = 0, cs = 1; if (mw_ | cur_ | cld_) sincos_fast(az, &sn, &cs);
    if (mw_) {          // the Milky Way's glow
        const int mid = (int)(sn * mwc - cs * mws), k = mw_ * (150 + n1(ring >> 2, 64, 700)) >> 8;
        int ja = (mid - 45) >> 3, jb = (mid + 52) >> 3; if (ja < jlo) ja = jlo;
        if (jb > jhi) jb = jhi;
        for (int j = ja; j <= jb; j++) { const int dd = abs(j * 8 - mid), q = dd * dd >> 5; if (q < 64) { const int a = bell[q] * k >> 8; c[j][0] += a * 9 >> 2; c[j][1] += a * 5; c[j][2] += a * 7; } }
    }
    struct { const uint32_t* l; int ya, yb, u, du; } cu[NC]; int nc = 0, amin = rows, amax = -1;
    if (aur_ && away) {     // the aurora: a soft glow, and for each curtain its lower edge, its height and its light in this column
        const int n = n1s(ring >> 5, 8, 300), a0 = (arc_[0] * away >> 8) * (140 + n) >> 8, a1 = (arc_[1] * away >> 8) * (120 + n) >> 8;
        for (int j = jlo; j <= jhi && j < 20; j++) { const int a = (arcp[0][j] * a0 + arcp[1][j] * a1) >> 8; c[j][0] += a * 2; c[j][1] += a * 16; c[j][2] += a * 9; }
        for (int k = 0; k < NC && cur_; k++) {
            const float cz = cs * cosz[k] + sn * sinz[k]; if (cz < .03f) continue;
            const int sh = (int)(cz * (1.6f - .6f * cz) * 256);      // how high the arc is here, of its middle: 0 to 256
            const int fc = CU[k].fold, rc = CU[k].ray; const uint32_t pf = (ring * fc >> 8) + afold[k], pp = (ring * fc >> 6) + arip[k];
            const int fa = n1s(pf, fc, k * 40), fb = n1s(pf + 20, fc, k * 40), ra = n1s(pp, fc * 4, 100 + k * 40), rb = n1s(pp + 20, fc * 4, 100 + k * 40);
            int ft = (CU[k].foot * 16 + (CU[k].amp * (fa * 3 + ra - 510) >> 6)) * sh >> 8; const int slope = abs(fb * 3 + rb - fa * 3 - ra);       // the lower edge, 16ths of a row. Where it climbs fast the curtain is seen along its length: more light there
            const uint32_t pr = (ring >> 2) * (rc >> 6) + aray[k];
            const int env = n1s((ring >> 6) + aenv[k], 4, 200 + k * 9), knot = n1s((ring >> 3) + aknot[k], 32, 240 + k * 40), bun = n1(pr / 4 + aray2[k], rc / 4, 500 + k * 100), ray = bun * (130 + n1(pr, rc, 400 + k * 150)) >> 8;
            int e = (env - 80) * 4; e = e < 0 ? 0 : e > 256 ? 256 : e; int steep = slope * 4; steep = steep > 384 ? 384 : steep; const int kn = knot * knot >> 8, kk = kn * kn >> 8;
            int I = CU[k].gain * e >> 8; I = I * (56 + ray) >> 8; I = I * (256 + steep) >> 8; I = I * (176 + kk * 3) >> 8; I = (I * cur_ >> 8) * (sh > 48 ? 96 + (sh * 5 >> 3) : sh * 2 + (sh * 5 >> 3)) >> 8;
            int l = (I * LV + (int)(hash(x * 31 + k) & 255)) >> 8; if (l <= 0) continue;
            if (l > LV) l = LV;
            ft = ft * (128 + (grow_ >> 1)) >> 8; int hi = ((CU[k].high * sh >> 8) * (90 + (bun >> 1) + (ray >> 2) + (kk >> 1)) >> 8) * (grow_ * breath_ >> 8) >> 8; if (hi < 6) hi = 6;
            const int du = (AU << 16) / hi; int yb = h0 - ((ft + 15) >> 4), ya = h0 - ((ft + hi * 16 - 1) >> 4); if (ya < 0) ya = 0;
            if (yb >= rows) yb = rows - 1;
            if (ya > yb) continue;
            int u = (int)(((int64_t)((h0 - ya) * 16 - ft) * du) >> 4); if (u > (AU << 16) - 1) u = (AU << 16) - 1;
            cu[nc].l = alut + (l - 1) * AU; cu[nc].ya = ya; cu[nc].yb = yb; cu[nc].u = u; cu[nc].du = du; nc++; if (ya < amin) amin = ya;
            if (yb > amax) amax = yb;
        }
    }
    if (mw_ | aur_) for (int j = jlo; j <= jhi; j++) { if (c[j][0] > 16 * RMAX) c[j][0] = 16 * RMAX; if (c[j][1] > 16 * GMAX) c[j][1] = 16 * GMAX; if (c[j][2] > 16 * BMAX) c[j][2] = 16 * BMAX; }
    uint32_t P[NJ], D[NJ], acc[H];
    for (int j = jlo; j <= jhi; j++) P[j] = pack(c[j][0] >> 4, c[j][1] >> 4, c[j][2] >> 4);
    for (int j = jlo; j < jhi; j++) D[j] = pack(part(c[j + 1][0] - c[j][0], 7), part(c[j + 1][1] - c[j][1], 7), part(c[j + 1][2] - c[j][2], 7));
    // down the column: over the table's top, then from each height straight to the next, then the horizon's own colour
    int y = 0;
    for (const int n = h0 - 256 < rows ? h0 - 256 : rows - 1; y <= n; y++) acc[y] = P[NJ - 1];
    for (int j = jhi - 1; j >= jlo && y < rows; j--) {
        int ya = h0 - j * 8 - 7, yb = h0 - j * 8; if (yb < y) continue;
        if (ya < y) ya = y;
        if (yb >= rows) yb = rows - 1;
        const uint32_t dv = D[j]; uint32_t vv = P[j] + (uint32_t)(h0 - ya - j * 8) * dv;
        for (int q = ya; q <= yb; q++, vv -= dv) acc[q] = vv;
        y = yb + 1;
    }
    for (; y < rows; y++) acc[y] = P[0];
    if (cld_ && jhi > 2) {          // the high clouds
        // At each height: where the column meets the layer, in the clouds' picture (6.10 bits each way, one word), and how much
        // of the way from the sky's colour to the cloud's a 16th of cloud goes there. Thin near the horizon, and in wide patches.
        const float u = (x - W / 2 + .5f) * (1 / FL), sec = sqrtf(1 + u * u), vu = (cs * cdu[0] + sn * cdu[1]) * sec, vv = (cs * cdv[0] + sn * cdv[1]) * sec;
        const int gz = gazi[i] + ((gazi[i + 1] - gazi[i]) * w >> 8), j0 = jlo < 2 ? 2 : jlo; uint32_t K[NJ], uv[NJ]; int tu[NJ], tv[NJ], cv[NJ];
        for (int j = j0; j <= jhi; j++) {
            tu[j] = (int)((eu_ + vu * inv8[j]) * 1024); tv[j] = (int)((ev_ + vv * inv8[j]) * 1024); uv[j] = ((uint32_t)tu[j] << 16) + ((uint32_t)tv[j] & 0xffff);
            if (!(j & 1) || j == j0 || j == jhi) cv[j] = patch(tu[j], tv[j]);
        }
        for (int j = j0 + 1; j < jhi; j++) if (j & 1) cv[j] = (cv[j - 1] + cv[j + 1]) >> 1;      // the patches are wide: every second height is enough
        for (int j = j0; j <= jhi; j++) {
            const int a = (cv[j] * cfade[j] >> 8) * cld_ >> 8;
            if (!a) { K[j] = 0; continue; }
            int r = cb_[j][0] + (cs_[j][0] * gz >> 8), g = cb_[j][1] + (cs_[j][1] * gz >> 8), b = cb_[j][2] + (cs_[j][2] * gz >> 8);        // never all the way to black or white: the steps between two heights are not exact
            r = r < 16 * 16 ? 16 * 16 : r > 16 * (RMAX - 16) ? 16 * (RMAX - 16) : r; g = g < 16 * 32 ? 16 * 32 : g > 16 * (GMAX - 32) ? 16 * (GMAX - 32) : g; b = b < 16 * 32 ? 16 * 32 : b > 16 * (BMAX - 32) ? 16 * (BMAX - 32) : b;
            K[j] = pack(part((r - c[j][0]) * a, 16), part((g - c[j][1]) * a, 16), part((b - c[j][2]) * a, 16));
        }
        uint32_t jt[DN]; { const uint16_t* t = dth[(x + 11) & (DN - 1)]; for (int n = 0; n < DN; n++) jt[n] = ((uint32_t)(t[n] >> 11) << 21) + ((t[n] & 63) << 4); }      // each pixel looks a little to the side: no blocks where the picture is large
        for (int j = jhi - 1; j >= j0; j--) {
            if (!(K[j] | K[j + 1])) continue;
            int ya = h0 - j * 8 - 7, yb = h0 - j * 8, k = 1; if (ya < 0) { k -= ya; ya = 0; }
            if (yb >= rows) yb = rows - 1;
            if (ya > yb) continue;
            const int du = (tu[j] - tu[j + 1]) / 8, dv = (tv[j] - tv[j + 1]) / 8, av = abs(dv), m = av < 1536 ? j < 3 : av < 3072 ? 1 : av < 6144 ? 2 : av < 12288 ? 3 : 4;
            const uint8_t* T = ctex + coff[m]; const int vs = 10 + m, vm = 63 >> m, us = 6 - m; const uint32_t step = ((uint32_t)du << 16) + (uint32_t)dv, ka = K[j + 1], kd2 = K[j] - K[j + 1]; uint32_t p = uv[j + 1] + (uint32_t)k * step;
            for (int q = ya; q <= yb; q++, k++, p += step) {     // the cloud at this pixel, 0 to 16, times the step at this height
                const uint32_t pp = p + jt[q & (DN - 1)], d = T[((pp >> 26) << us) + ((pp >> vs) & vm)]; if (d) acc[q] += d * ka + (d * k >> 3) * kd2;
            }
        }
    }
    if (sun_on) {       // the sun's disc and its near halo: each colour stops at white
        const int dx = x - sun_x; int ya = sun_y - 31, yb = sun_y + 31; if (yb > h0) yb = h0;
        if (ya < 0) ya = 0;
        if (yb >= rows) yb = rows - 1;
        if (dx > -32 && dx < 32) for (int q = ya; q <= yb; q++) {
            const int dy = q - sun_y, r2 = dx * dx + dy * dy; if (r2 >= 1024) continue;
            const int p = B->sunp[r2]; const uint32_t a = acc[q]; int r = (int)(a >> 22) + (p * sun_k[0] >> 8), g = (int)(a >> 11 & 2047) + (p * sun_k[1] >> 8), b = (int)(a & 2047) + (p * sun_k[2] >> 8);
            acc[q] = pack(r > RMAX ? RMAX : r, g > GMAX ? GMAX : g, b > BMAX ? BMAX : b);
        }
    }
    int md = -1;        // in the moon's columns: how far from its middle, squared
    if (moon_on && x - moon_x >= -MR && x - moon_x <= MR) {
        const int dx = x - moon_x; const uint8_t (*m)[2] = B->moon[dx + MR]; const int mo = MR - moon_y; int ya = moon_y - MR, yb = moon_y + MR; md = dx * dx; if (ya < 0) ya = 0;
        if (yb > h0) yb = h0;
        if (yb >= rows) yb = rows - 1;
        for (int q = ya; q <= yb; q++) {
            const int l = m[q + mo][0], e = m[q + mo][1]; if (!(l | e)) continue;
            const uint32_t a = acc[q]; const int r = (int)(a >> 22) + ((l * moon_k[0][0] + e * moon_k[1][0]) >> 8), g = (int)(a >> 11 & 2047) + ((l * moon_k[0][1] + e * moon_k[1][1]) >> 8), b = (int)(a & 2047) + ((l * moon_k[0][2] + e * moon_k[1][2]) >> 8);
            acc[q] = pack(r > RMAX ? RMAX : r, g > GMAX ? GMAX : g, b > BMAX ? BMAX : b);
        }
    }
    uint32_t dt[DN]; { const uint16_t* t = dth[x & (DN - 1)]; for (int n = 0; n < DN; n++) dt[n] = (t[n] & 0xf83f) | (uint32_t)(t[n] & 0x07c0) << 16; }     // the thresholds of this column, each at its colour's place
    int q = 0;
    if (nc) {           // the curtains: their light in a word of its own, then added to the sky with a stop at white
        uint32_t aur[H]; memset(aur + amin, 0, (amax - amin + 1) * sizeof *aur);
        for (int k = 0; k < nc; k++) { const uint32_t* L = cu[k].l; const int du = cu[k].du; int u = cu[k].u; for (int i = cu[k].ya; i <= cu[k].yb; i++, u -= du) aur[i] += L[u >> 16]; }
        for (; q < amin; q++) { const uint32_t v = acc[q] + dt[q & (DN - 1)]; col[q] = (v >> 16 & 0xf800) | (v >> 11 & 0x07e0) | (v >> 6 & 0x1f); }
        for (; q <= amax; q++) {
            const uint32_t v = acc[q] + dt[q & (DN - 1)], a = aur[q]; uint32_t r = (v >> 22) + (a >> 20 & 0xffc), g = (v >> 11 & 2047) + (a >> 9 & 0x1ffc), b = (v & 2047) + (a << 2 & 0x1ffc);
            if (r > 1023) r = 1023;
            if (g > 2047) g = 2047;
            if (b > 2047) b = 2047;
            col[q] = (r >> 5) << 11 | (g >> 5) << 5 | b >> 6;
        }
    }
    for (; q < rows; q++) { const uint32_t v = acc[q] + dt[q & (DN - 1)]; col[q] = (v >> 16 & 0xf800) | (v >> 11 & 0x07e0) | (v >> 6 & 0x1f); }
#define FREE(q) (md < 0 || md + ((q) - moon_y) * ((q) - moon_y) > 72)       // no star shines through the moon
    if (stars_) {       // the stars of the directions that fall in this column; they pale near the horizon
        const float el = x ? (atanu[x - 1] + atanu[x]) * .5f : 1.5f * atanu[0] - .5f * atanu[1], er = x < W - 1 ? (atanu[x] + atanu[x + 1]) * .5f : 1.5f * atanu[W - 1] - .5f * atanu[W - 2];       // the column's edges: each direction falls in one column
        int s0 = (int)(turn(yaw_ + el) * RING), s1 = (int)(turn(yaw_ + er) * RING); if (s1 < s0) s1 += RING;
        for (int s = s0; s < s1; s++) {
            const uint32_t b = s & (RING - 1); uint32_t h = hash(b * 0x9e3779b1u + 17);
            if ((h & 255) < 150) {
                const int e = 3 + ((int)(h >> 8 & 1023) * 5 >> 4), q = h0 - e;
                if ((unsigned)q < (unsigned)rows && FREE(q)) { int br = sbr[h >> 18 & 63] * twk[((h >> 24) + twi_) & 15] * stars_ >> 9; if (e < 24) br = br * e * 11 >> 8; col[q] = add565(col[q], sc565[h >> 28 & 3][br]); }
            }
            const int mid = (sin8[((b >> 4) - (int)(MWAZ * (256 / (2 * PI)))) & 255] * MWC) >> 7; if (mid < -40) continue;
            for (int n = 0; n < 2; n++) {       // the Milky Way: many faint ones near its circle
                h = hash(b * 0x85ebca6bu + 5 + n);
                const int e = mid + (((int)(h & 255) + (int)(h >> 8 & 255) + (int)(h >> 16 & 255) - 383) * 30 >> 8), q = h0 - e;
                if (e > 2 && (unsigned)q < (unsigned)rows && FREE(q)) { int br = (2 + (int)(h >> 24 & 7)) * twk[((h >> 27) + twi_) & 15] * stars_ >> 9; if (e < 24) br = br * e * 11 >> 8; col[q] = add565(col[q], sc565[h >> 30][br]); }
            }
        }
        for (int k = 0; k < nvis; k++) {        // the bright ones: a point with a small cross
            const int dx = x - vis[k].x, q = h0 - vis[k].e, a = dx < 0 ? -dx : dx; if (a > 2 || q < 2 || q >= rows - 2 || !FREE(q)) continue;
            if (a == 0) { col[q] = add565(col[q], vis[k].c[0]); col[q - 1] = add565(col[q - 1], vis[k].c[1]); col[q + 1] = add565(col[q + 1], vis[k].c[1]); if (vis[k].big) { col[q - 2] = add565(col[q - 2], vis[k].c[2]); col[q + 2] = add565(col[q + 2], vis[k].c[2]); } }
            else if (a == 1 || vis[k].big) col[q] = add565(col[q], vis[k].c[a]);
        }
    }
    for (int k = 0; k < nmet; k++) {            // a shooting star: brightest at its head
        const float x0 = met[k].x0, x1 = met[k].x1, lo = minf(x0, x1), hi = maxf(x0, x1); if (x < lo || x > hi || hi - lo < 1) continue;
        const float p = (x - x0) / (x1 - x0); const int q = h0 - (int)(met[k].e0 + (met[k].e1 - met[k].e0) * p), b = (int)(met[k].b * p * p * p);
        if (q < 1 || q >= rows - 1) continue;
        col[q] = add565(col[q], sc565[0][b]); if (p > .6f) col[q + 1] = add565(col[q + 1], sc565[1][b >> 1]);
        if (p > .92f) col[q - 1] = add565(col[q - 1], sc565[0][b >> 1]);
    }
}
