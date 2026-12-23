// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// The film's course. The first part is space (space.c). Then nine shots over the land: each has a way
// with one shape, and at the start the code looks on the map for the place where that way sees what the
// shot is about: a fjord, a lake under the aurora, a valley, open sea towards the sun. So another map
// still gives a good film. For each picture: where the eye is, how high the sun is, what shines, the
// things in the air, the words, the LEDs.
#include "demo.h"
#include "words.h"          // only for WORD_PLAIN
#ifndef ESP_PLATFORM
#include <stdio.h>
FILE* demo_trace;               // a PC writes each picture's view here, to check the ways
#endif
stats_t stats;
uint8_t curve[1025];
#define SEA 20.0f               // land_height() of the sea
#define STEP 0.125f             // seconds between two points of a way
#define LEAD 1.0f               // a way begins this long before its shot, and ends 2 s after it
#define CN 128                  // the small map for the search: a cell is 8 texels
static uint8_t* small_;
INLINE float hc(float x, float y) { return small_[((int)floorf(y * .125f) & (CN - 1)) * CN + ((int)floorf(x * .125f) & (CN - 1))]; }
INLINE int wet(float x, float y) { return hc(x, y) <= SEA; }

enum { S_FJORD, S_LAKE, S_RIDGE, S_VALLEY, S_PANO, S_CLOUDS, S_SUNRISE, S_COAST, S_DAY, SHOTS };
typedef struct {
    float t0, t1, speed, clear, floor, look0, look1, sun0, sun1; uint8_t world;
    float yaw; int n; float *x, *y, *a, *h;      // the way's first heading; its points: place, heading, height
} shot_t;
static shot_t shots[SHOTS] = {
    [S_FJORD]   = {T_NIGHT,          T_AURORA,         24, 12, 0,   .34f, .44f, -18, -17, WORLD_LAND},
    [S_LAKE]    = {T_AURORA,         T_AURORA + 4 * BAR, 7, 5,  0,   .53f, .50f, -17, -16, WORLD_LAND},
    [S_RIDGE]   = {T_AURORA + 4 * BAR, T_RIVERS,       26, 13, 0,   .54f, .50f, -16, -15, WORLD_LAND},
    [S_VALLEY]  = {T_RIVERS,         T_RIVERS + 4 * BAR, 22, 20, 0,  .29f, .33f, -15, -14, WORLD_LAND},
    [S_PANO]    = {T_RIVERS + 4 * BAR, T_CLOUDS,       12, 30, 96,  .33f, .30f, -14, -12, WORLD_LAND},
    [S_CLOUDS]  = {T_CLOUDS,         T_DAWN,           13, 12, 0,   .52f, .50f, -10, -2.5f, WORLD_CLOUDS},
    [S_SUNRISE] = {T_DAWN,           T_BIRDS,          30, 5,  0,   .50f, .44f, -1.2f, 4, WORLD_LAND},
    [S_COAST]   = {T_BIRDS,          T_DAY,            34, 10, 0,   .42f, .42f, 4, 8, WORLD_LAND},
    [S_DAY]     = {T_DAY,            T_END,            20, 12, 0,   .40f, .30f, 8, 14, WORLD_LAND},
};
// The heading of a way at u seconds into its shot, from its first heading
static float turn(int s, float u) {
    switch (s) {
        case S_FJORD: return .50f * sinf(u * .33f + .8f) + .18f * sinf(u * .9f);
        case S_LAKE: return .22f * sinf(u * .25f);
        case S_RIDGE: return .45f * sinf(u * .4f + 2);
        case S_PANO: return u * .08f;
        case S_CLOUDS: return -1.45f + 1.25f * smooth(2, 15, u) + .08f * sinf(u * .5f);    // round to the place of the sun
        case S_SUNRISE: return .10f * sinf(u * .45f);
        case S_COAST: return .30f * sinf(u * .4f);
        case S_DAY: return .95f * smooth(0, 15, u) + .12f * sinf(u * .3f) + .17f * (1 - expf(-maxf(u, 0) * .5f));            // round over the land, with the sun behind; it begins with the coast's turn
        default: return 0;
    }
}
// Where the eye looks, from the way's heading: a shot may look aside while it flies on
static float pan(int s, float u) {
    switch (s) {
        case S_RIDGE: return .5f * (1 - smooth(0, 6, u));
        case S_SUNRISE: return .55f * smooth(6.5f, 10.5f, u) * (1 - smooth(12.5f, 16, u));          // a look at the coast in the first sun, and back
        case S_COAST: return .22f + .6f * (1 - smooth(1, 8, u));                              // the land's side: its cliffs stand in the sun
        case S_DAY: return .22f * (1 - smooth(0, 5, u));
        default: return 0;
    }
}
static void way(shot_t* s, int id, float x, float y) {     // from x, y on: the places and the headings
    for (int i = 0; i < s->n; i++) { const float a = s->yaw + turn(id, i * STEP - LEAD); s->x[i] = x; s->y[i] = y; s->a[i] = a; x += cosf(a) * s->speed * STEP; y += sinf(a) * s->speed * STEP; }
}
// How good a place is for a shot: the way is laid out from 0, 0 and tried at sx, sy
// What the making of the ways needs, in PSRAM: internal RAM is for what each picture reads
enum { WAY = 1400, RIV = 700 };
static float *cs_, *sn_, *tmp_, *rxy_, *rd_, *rt_, sunc_, suns_;      // the headings' cosines and sines, for the search; room for heights() and river()
static int16_t* sc_;
enum { TOWNS = 12 }; static float town_[3 * TOWNS]; static int ntown_;      // the large towns, for the night shots
INLINE float wrapd(float d) { return d - 1024 * floorf(d * (1 / 1024.0f) + .5f); }      // the map goes round
static int good(const shot_t* s, int id, float sx, float sy) {
    int score = 0; const int n = s->n, i0 = (int)(LEAD / STEP), i1 = n - (int)(2 / STEP); const float sc = sunc_, ss = suns_;
    for (int i = i0; i < i1; i += 8) {      // once a second
        const float x = sx + s->x[i], y = sy + s->y[i], fx = cs_[i], fy = sn_[i], lx = -fy, ly = fx;
        switch (id) {
            case S_FJORD: { score += 4 * wet(x, y) + (hc(x + 60 * lx, y + 60 * ly) > 45) + (hc(x - 60 * lx, y - 60 * ly) > 45) + (hc(x + 200 * fx, y + 200 * fy) > 50);
                const float u = i * STEP - LEAD; if (u < 3) break;
                if (u > 10.5f) score -= 6 * (hc(x, y) > 34);        // the end stays over the water and the low land, where the lamps are
                float town = 0;                                      // a town ahead that the way reaches when the shot ends: the fjord leads to its lamps
                for (int k = 0; k < ntown_; k++) {
                    const float dx = wrapd(town_[3 * k] - x), dy = wrapd(town_[3 * k + 1] - y), d2 = dx * dx + dy * dy; if (d2 > 420 * 420 || d2 < 12 * 12) continue;
                    const float along = dx * fx + dy * fy; if (along * along < .62f * d2 || along < 0) continue;       // within 38 degrees of the heading
                    if (fabsf(sqrtf(d2) - (16.5f - u) * s->speed) < 45) town = maxf(town, town_[3 * k + 2]);
                }
                score += (int)(town * (u >= 10 ? .16f : .07f));
} break;
            case S_LAKE: score += 3 * wet(x, y); break;
            case S_RIDGE: score += 2 * (hc(x, y) > 50) + (hc(x + 100 * fx, y + 100 * fy) > 40) + (hc(x + 250 * fx, y + 250 * fy) > 40); break;
            case S_PANO: for (int d = 60; d <= 360; d += 60) for (int w = -1; w <= 1; w++) { const float h = hc(x + d * fx + w * d * .6f * lx, y + d * fy + w * d * .6f * ly); score += (h > SEA && h < 60) + 2 * (h > 60) + (d < 200 && h <= SEA); } break;
            case S_CLOUDS: score -= 6 * (hc(x, y) > 58); for (int d = 80; d <= 320; d += 80) for (int w = -1; w <= 1; w++) score += hc(x + d * fx + w * d * .5f * lx, y + d * fy + w * d * .5f * ly) > 70; break;
            case S_SUNRISE: score += 4 * wet(x, y) + (i > n / 2) * ((hc(x + 80 * lx, y + 80 * ly) > 40) + (hc(x - 80 * lx, y - 80 * ly) > 40)); for (int d = 50; d <= 250; d += 50) score += wet(x + d * sc, y + d * ss); break;
            case S_COAST: score += 3 * wet(x, y) + 2 * (hc(x + 40 * lx, y + 40 * ly) > 23) + (hc(x + 90 * lx, y + 90 * ly) > 40) + (hc(x + 90 * lx, y + 90 * ly) > 60) + (hc(x + 150 * lx, y + 150 * ly) > 55) + wet(x - 70 * lx, y - 70 * ly) + wet(x - 70 * sc, y - 70 * ss) + wet(x + 70 * sc, y + 70 * ss); break;
            default: break;
        }
    }
    const float x0 = sx + s->x[i0], y0 = sy + s->y[i0], fx = cs_[i0], fy = sn_[i0], lx = -fy, ly = fx;
    if (id == S_LAKE) { for (int d = 20; d <= 140; d += 20) score += 2 * wet(x0 + d * fx, y0 + d * fy); for (int d = 200; d <= 440; d += 40) for (int w = -1; w <= 1; w++) score += 2 * (hc(x0 + d * fx + w * 140 * lx, y0 + d * fy + w * 140 * ly) > 50); }
    if (id == S_SUNRISE) for (int d = 50; d <= 800; d += 50) score += 3 * (hc(x0 + d * sc, y0 + d * ss) <= SEA + (d > 500 ? 8 : 0));      // open sea to where the sun comes; far hills may stand under it
    return score;
}
static int found_[SHOTS + 1], river_n_;        // for the log: each search's best score, and how long the river was
static void place(int id, const float* yaws, int ny) {      // the best place and first heading on the map
    shot_t* s = &shots[id]; int best = -(1 << 30), bx = 0, by = 0; float byaw = yaws[0];
    for (int k = 0; k < ny; k++) {
        s->yaw = yaws[k]; way(s, id, 0, 0); sunc_ = cosf(SUN_AZ); suns_ = sinf(SUN_AZ); for (int i = 0; i < s->n; i++) { cs_[i] = cosf(s->a[i]); sn_[i] = sinf(s->a[i]); }
        for (int sy = 0; sy < 1024; sy += 32) for (int sx = 0; sx < 1024; sx += 32) { const int g = good(s, id, sx, sy); if (g > best) { best = g; bx = sx; by = sy; byaw = yaws[k]; } }
    }
    s->yaw = byaw; way(s, id, bx, by); found_[id] = best;
}
// Down a valley: from a high place, each step goes where the land falls, with some of the way it came
static float valley(shot_t* s, float x, float y, bool keep) {
    float dx = 0, dy = 0, x0 = x, y0 = y; int n = 0, land = 0; const int lead = (int)(LEAD / STEP);
    for (; n < s->n; n++) {
        const float gx = land_height(x + 10, y) - land_height(x - 10, y), gy = land_height(x, y + 10) - land_height(x, y - 10), l = sqrtf(gx * gx + gy * gy) + .3f;
        dx = dx * .93f - gx / l * .07f; dy = dy * .93f - gy / l * .07f; const float m = sqrtf(dx * dx + dy * dy) + 1e-3f;
        if (keep) { s->x[n] = x; s->y[n] = y; s->a[n] = atan2f(dy, dx); }
        x += dx / m * s->speed * STEP; y += dy / m * s->speed * STEP; land += n >= lead && !wet(x, y);
    }
    return land + sqrtf((x - x0) * (x - x0) + (y - y0) * (y - y0)) * .5f;     // long over land, and far from where it began
}
static void calm(shot_t* s) {     // the headings without the small turns, and without a jump at pi
    for (int k = 0; k < 6; k++) { float w = s->a[0]; for (int i = 1; i < s->n; i++) { float d = s->a[i] - w; d -= 2 * PI * floorf(d / (2 * PI) + .5f); w += d * .25f; s->a[i] = w; } }
}
// Down the longest river, if the land has rivers: its last part, so that the shot ends where the river meets the sea
static bool river(shot_t* s) {
    enum { M = RIV }; float *xy = rxy_, *d = rd_; const int n = land_river(0, xy, M); river_n_ = n; if (n < 50) return false;
    for (int k = 0; k < 3; k++) for (int c = 0; c < 2; c++) { float* t = rt_; for (int i = 0; i < n; i++) { float sum = 0; int m = 0; for (int j = -6; j <= 6; j++) if (i + j >= 0 && i + j < n) { sum += xy[2 * (i + j) + c]; m++; } t[i] = sum / m; } for (int i = 0; i < n; i++) xy[2 * i + c] = t[i]; }
    d[0] = 0; for (int i = 1; i < n; i++) d[i] = d[i - 1] + sqrtf((xy[2 * i] - xy[2 * i - 2]) * (xy[2 * i] - xy[2 * i - 2]) + (xy[2 * i + 1] - xy[2 * i - 1]) * (xy[2 * i + 1] - xy[2 * i - 1]));
    const float need = s->speed * STEP * s->n, from = maxf(0, d[n - 1] + 2.5f * s->speed - need);      // 2.5 s over the sea at the end
    for (int i = 0, j = 0; i < s->n; i++) {
        const float at = from + i * s->speed * STEP; while (j < n - 2 && d[j + 1] < at) j++;
        const float seg = maxf(d[j + 1] - d[j], 1e-3f), k = (at - d[j]) / seg, ex = (xy[2 * j + 2] - xy[2 * j]) / seg, ey = (xy[2 * j + 3] - xy[2 * j + 1]) / seg;   // past the end: straight on
        s->x[i] = xy[2 * j] + ex * seg * k; s->y[i] = xy[2 * j + 1] + ey * seg * k; s->a[i] = atan2f(ey, ex);
    }
    return true;
}
static void heights(shot_t* s, int id) {     // over the land that comes in the next 3 seconds, and then smooth
    float *top = s->h, *tmp = tmp_;
    const float wide = id == S_COAST || id == S_DAY ? 9 : id == S_FJORD ? 7 : 0;        // these two look aside: a slope beside the way counts too
    for (int i = 0; i < s->n; i++) { float m = 0; for (int k = -4; k <= 24; k += 2) { const int j = i + k < 0 ? 0 : i + k >= s->n ? s->n - 1 : i + k; m = maxf(m, land_top(s->world, s->x[j], s->y[j]));
            if (wide > 0) for (int w = 1; w <= 2; w++) { const float ax = -sinf(s->a[j]) * wide * w, ay = cosf(s->a[j]) * wide * w; m = maxf(m, maxf(land_top(s->world, s->x[j] + ax, s->y[j] + ay), land_top(s->world, s->x[j] - ax, s->y[j] - ay)) - 6 * w + 3); } }
        tmp[i] = maxf(m, s->floor - s->clear); }       // a shot's lowest height counts as land, so the way comes to it without a corner
    for (int i = 0; i < s->n; i++) {
        float sum = 0; int c = 0; for (int k = -10; k <= 10; k++) if (i + k >= 0 && i + k < s->n) { sum += tmp[i + k]; c++; }
        const float u = i * STEP - LEAD; float h = sum / c + s->clear;
        if (id == S_FJORD) h += 70 * (1 - smooth(-1, 6, u));                  // down out of the clouds
        if (id == S_DAY) h += 75 * smooth(2, 22, u);                           // and up at the end
        if (id == S_SUNRISE) h += 14 * smooth(9, 16, u);
        if (id == S_COAST) h += 16 * smooth(8, 16, u);                         // the climb begins before the cut
        top[i] = h;
    }
    for (int k = 0; k < 6; k++) {       // and smooth again, but never under the land
        for (int i = 0; i < s->n; i++) tmp[i] = (top[i > 0 ? i - 1 : 0] + 2 * top[i] + top[i + 1 < s->n ? i + 1 : s->n - 1]) * .25f;
        for (int i = 0; i < s->n; i++) top[i] = maxf(tmp[i], land_top(s->world, s->x[i], s->y[i]) + s->clear * .6f);
    }
}
// A way's value at u seconds into its shot: a curve through its points (Catmull and Rom), so the eye's speed has no steps
static float at(const float* a, const shot_t* s, float u) {
    float f = clampf((u + LEAD) / STEP, 0, s->n - 1.001f); const int i = (int)f, n = s->n - 1; f -= i;
    const float p0 = a[i > 0 ? i - 1 : 0], p1 = a[i], p2 = a[i + 1], p3 = a[i + 2 > n ? n : i + 2];
    return p1 + .5f * f * (p2 - p0 + f * (2 * p0 - 5 * p1 + 4 * p2 - p3 + f * (3 * (p1 - p2) + p3 - p0)));
}

// Places for the lighthouses: low land with the sea nearly all round. And a row of turbines beside the coast shot.
#define CAPES 10
#define MILLS 10
static struct { float x, y; } cape[CAPES], mill[MILLS]; static int ncape, nmill;
static void capes(void) {
    int16_t* sc = sc_;
    for (int y = 0; y < CN; y++) for (int x = 0; x < CN; x++) {
        const int h = small_[y * CN + x]; int w = 0; if (h > SEA && h < 36) for (int j = -3; j <= 3; j++) for (int i = -3; i <= 3; i++) w += small_[((y + j) & (CN - 1)) * CN + ((x + i) & (CN - 1))] <= SEA;
        sc[y * CN + x] = (int16_t)w;
    }
    for (ncape = 0; ncape < 6; ncape++) {
        int best = 26, bi = -1; for (int i = 0; i < CN * CN; i++) if (sc[i] > best) { best = sc[i]; bi = i; }
        if (bi < 0) break;
        const int bx = bi % CN, by = bi / CN; cape[ncape].x = bx * 8 + 4; cape[ncape].y = by * 8 + 4;
        for (int j = -14; j <= 14; j++) for (int i = -14; i <= 14; i++) sc[((by + j) & (CN - 1)) * CN + ((bx + i) & (CN - 1))] = 0;       // the next one is not near this one
    }
    static const uint8_t in[] = {S_FJORD, S_LAKE, S_VALLEY, S_PANO};        // and one that each night shot sees: low land at the water, in view late in the shot
    for (unsigned q = 0; q < sizeof in && ncape < CAPES; q++) {
        const shot_t* s = &shots[in[q]]; const float u = (s->t1 - s->t0) * .7f, ex = at(s->x, s, u), ey = at(s->y, s, u), ea = at(s->h, s, u), yaw = at(s->a, s, u);
        float best = 1e9f, bx = 0, by = 0;
        for (int d = 70; d <= 330; d += 10) for (int w = -4; w <= 4; w++) {
            const float a = yaw + w * .11f, x = ex + cosf(a) * d, y = ey + sinf(a) * d, h = land_height(x, y);
            if (h <= SEA + .5f || h > SEA + 9 || d + 30 * abs(w) >= best) continue;
            int sea = 0; for (int k = 0; k < 8; k++) sea += land_height(x + 14 * cosf(k * PI / 4), y + 14 * sinf(k * PI / 4)) <= SEA;
            if (sea < 3) continue;
            bool seen = true; for (int k = 1; k < 24 && seen; k++) { const float f = k / 24.0f; seen = land_height(mixf(ex, x, f), mixf(ey, y, f)) < mixf(ea, h + 8, f); }
            if (seen) { best = d + 30 * abs(w); bx = x; by = y; }
        }
        if (best < 1e9f) { cape[ncape].x = bx; cape[ncape].y = by; ncape++; }
    }
    const shot_t* c = &shots[S_COAST]; nmill = 0;
    for (int i = (int)(LEAD / STEP) + 16; i < c->n && nmill < MILLS; i += 7) for (int d = 30; d <= 110; d += 10) {
        const float x = c->x[i] - sinf(c->a[i]) * d, y = c->y[i] + cosf(c->a[i]) * d, h = land_height(x, y);
        if (h > SEA + 2 && h < 60) { mill[nmill].x = x; mill[nmill].y = y; nmill++; break; }
    }
}
// Boats: on open water beside a shot's way, where the eye passes them. Each sails slowly on.
#define BOATS 12
static struct { float x, y, yaw, speed, t, size; uint16_t shots; } boat[BOATS]; static int nboat;
static bool open_sea(float x, float y, float r) {       // water here and all round
    if (land_height(x, y) > SEA) return false;
    for (int k = 0; k < 8; k++) if (land_height(x + r * cosf(k * PI / 4), y + r * sinf(k * PI / 4)) > SEA || land_height(x + .5f * r * cosf(k * PI / 4 + .4f), y + .5f * r * sinf(k * PI / 4 + .4f)) > SEA) return false;
    return true;
}
// Does a boat that is at x,y at the time tb and sails on along hx,hy stay on water, with room for its wake behind it and a little to each
// side, at every time that one of its shots has it in the picture? Where the eye does not see it, it may cross what it likes.
static bool course(uint16_t shots_, float x, float y, float hx, float hy, float speed, float tb) {
    for (int i = 0; i < SHOTS; i++) if (shots_ >> i & 1) { const shot_t* s = &shots[i];
        for (float tt = s->t0; tt <= s->t1; tt += 1.5f) { const float m = (tt - tb) * speed, px = x + hx * m, py = y + hy * m, u = tt - s->t0, ea = at(s->a, s, u) + pan(i, u);
            const float dx = wrapd(px - at(s->x, s, u)), dy = wrapd(py - at(s->y, s, u));
            if (dx * cosf(ea) + dy * sinf(ea) < .55f * sqrtf(dx * dx + dy * dy)) continue;       // out of the picture, with a margin
            if (land_height(px, py) > SEA || land_height(px - hy * 6, py + hx * 6) > SEA || land_height(px + hy * 6, py - hx * 6) > SEA || land_height(px - hx * 14, py - hy * 14) > SEA) return false; } }
    return true;
}
// One boat for the shots in `shots` (bits), near where the way of shot `id` is at u seconds: the first water, open for `r` texels round,
// from `d0` to `d1` texels in the direction `dir` (from the way's heading; or from the sun's when `sun`). It is there at that time, and sails on.
static bool boat_at(int id, uint16_t shots_, float u, float d0, float d1, float dir, bool sun, float r, float yaw, float speed, float size) {
    if (nboat >= BOATS) return false;
    const shot_t* s = &shots[id]; const float ex = at(s->x, s, u), ey = at(s->y, s, u), a = sun ? SUN_AZ + dir : at(s->a, s, u) + dir;
    for (float d = d0; d <= d1; d += 6) {
        const float x = ex + cosf(a) * d, y = ey + sinf(a) * d;
        if (!open_sea(x, y, r)) continue;
        if (!course(shots_, x, y, cosf(a + yaw), sinf(a + yaw), speed, s->t0 + u)) continue;
        for (int i = 0; i < nboat; i++) if (fabsf(wrapd(boat[i].x - x)) + fabsf(wrapd(boat[i].y - y)) < 50) return false;      // not two together
        boat[nboat].x = x; boat[nboat].y = y; boat[nboat].yaw = a + yaw; boat[nboat].speed = speed; boat[nboat].t = s->t0 + u; boat[nboat].shots = shots_; boat[nboat].size = size; nboat++; return true;
    }
    return false;
}
static void boats(void) {
    nboat = 0;
    boat_at(S_FJORD, 1 << S_FJORD, 5, 70, 150, .18f, false, 18, .3f, 1.5f, 1);            // lanterns on the night water, ahead of the eye
    boat_at(S_FJORD, 1 << S_FJORD, 11, 80, 160, -.34f, false, 18, 2.8f, 1.5f, 1);
    boat_at(S_LAKE, 1 << S_LAKE, 3, 58, 120, .10f, false, 18, 1.7f, .8f, 1);              // on the lake under the aurora, before the towns
    for (int k = 0; k < 5 && !boat_at(S_LAKE, 1 << S_LAKE, 3, 120, 240, -.16f + .09f * k, false, 14, -1.4f, .8f, 1); k++) {}
    // a sail in the sun's road on the water, against the light. It crosses the road while the eye comes, so the eye passes it at a distance:
    // a sail that fills the picture is a flat black shape, and it would cost the film's slowest second 2 ms
    boat_at(S_SUNRISE, 1 << S_SUNRISE, 2.5f, 185, 280, .02f, true, 18, -PI / 2 + .2f, 5, 1.3f);
    boat_at(S_SUNRISE, 1 << S_SUNRISE, 16, 90, 200, -.05f, true, 18, PI / 2 + .2f, 2.2f, 1.5f);
    const uint16_t day = 1 << S_COAST | 1 << S_DAY;                                       // white sails along the coast, between the eye and the land
    for (int k = 0; k < 4; k++) boat_at(S_COAST, day, 3.5f + 4 * k, 34, 80, PI / 2, false, 9, -PI / 2 + .15f * (k & 1 ? 1 : -1), 3, 1);
    for (int k = 0; k < 6 && nboat < BOATS; k++) {                                          // and round the island, seen from above: larger, or the haze takes them
        static const float side[4] = {PI / 2, -PI / 2, PI / 4, -PI / 4}, head[3] = {.9f, -2.2f, 2.4f}; const float u = 9 + 3 * k; bool done = false;
        for (int a = 0; a < 4 && !done; a++) for (int b = 0; b < 3 && !done; b++) done = boat_at(S_DAY, day, u, 40, 260, side[a], false, 14, head[b] - side[a], 2, 2); }
}
bool demo_init(void) {
    for (int i = 0; i < 1025; i++) { float v = i / 512.0f; v = v / (1 + .28f * v) * 1.15f; curve[i] = (int)(255 * powf(clampf(v, 0, 1), .62f) + .5f); }
    if (!sky_init() || !land_init() || !glow_init() || !space_init() || !obj_init()) return false;
    small_ = plat_big(CN * CN); if (!small_) return false;       // only read while the ways are made: PSRAM is fast enough
    float* w = plat_big((3 * WAY + 4 * RIV) * sizeof(float)); sc_ = plat_big(CN * CN * sizeof(int16_t)); if (!w || !sc_) return false;
    cs_ = w; sn_ = w + WAY; tmp_ = w + 2 * WAY; rxy_ = w + 3 * WAY; rd_ = rxy_ + 2 * RIV; rt_ = rd_ + RIV;
    for (int y = 0; y < CN; y++) for (int x = 0; x < CN; x++) small_[y * CN + x] = (uint8_t)land_height(x * 8 + 4, y * 8 + 4);
    ntown_ = land_towns(town_, TOWNS);
    int all = 0; for (int i = 0; i < SHOTS; i++) { shots[i].n = (int)((shots[i].t1 - shots[i].t0 + LEAD + 2) / STEP) + 2; all += shots[i].n; }
    float* pool = plat_big((size_t)all * 4 * sizeof(float)); if (!pool) return false;
    for (int i = 0; i < SHOTS; i++) { shot_t* s = &shots[i]; s->x = pool; s->y = pool + s->n; s->a = pool + 2 * s->n; s->h = pool + 3 * s->n; pool += 4 * s->n; }
    static const float any[8] = {0, PI / 4, PI / 2, 3 * PI / 4, PI, 5 * PI / 4, 3 * PI / 2, 7 * PI / 4};
    static const float north[3] = {SUN_AZ + PI - .5f, SUN_AZ + PI, SUN_AZ + PI + .5f}, sun[1] = {SUN_AZ}, side[3] = {SUN_AZ + PI / 2 - .4f, SUN_AZ + PI / 2, SUN_AZ + PI / 2 + .4f};
    place(S_FJORD, any, 8); place(S_LAKE, north, 3); place(S_RIDGE, north, 3); place(S_PANO, north, 3); place(S_CLOUDS, sun, 1); place(S_SUNRISE, sun, 1); place(S_COAST, side, 3);     // the coast: the land away from the sun, so its cliffs are lit
    { shot_t* s = &shots[S_VALLEY];
      if (!river(s)) { float best = -1, bx = 0, by = 0; for (int y = 8; y < 1024; y += 16) for (int x = 8; x < 1024; x += 16) { const float h = hc(x, y); if (h < 62 || h > 100) continue; const float g = valley(s, x, y, false); if (g > best) { best = g; bx = x; by = y; } } valley(s, bx, by, true); }
      calm(s); }
    { shot_t *s = &shots[S_DAY], *c = &shots[S_COAST]; const int e = (int)((c->t1 - c->t0) / STEP);     // the day goes on where the coast ended
      const int l = (int)(LEAD / STEP); s->yaw = c->a[e + l] - turn(S_DAY, 0); way(s, S_DAY, 0, 0);
      const float ox = c->x[e + l] - s->x[l], oy = c->y[e + l] - s->y[l]; for (int i = 0; i < s->n; i++) { s->x[i] += ox; s->y[i] += oy; } }
    for (int i = 0; i < SHOTS; i++) heights(&shots[i], i);
    { shot_t *s = &shots[S_DAY], *c = &shots[S_COAST]; const int l = (int)(LEAD / STEP), e = (int)((c->t1 - c->t0) / STEP) + l;       // and at the height at which it ended, with its climb
      const float d = c->h[e] - s->h[l], g = (c->h[e] - c->h[e - 8]) / (8 * STEP) - (s->h[l + 8] - s->h[l]) / (8 * STEP);
      for (int i = 0; i < s->n; i++) { const float u = i * STEP - LEAD, k = 1 - smooth(0, 9, u); s->h[i] += k * (d + g * u * (1 - smooth(0, 5, u))); } }
    { shot_t* s = &shots[S_SUNRISE]; const int i0 = (int)(LEAD / STEP); float up = 0;       // the sun comes over what stands on the horizon exactly when the shot begins
      for (int d = 30; d < 1100; d += 6) up = maxf(up, (land_height(s->x[i0] + cosf(SUN_AZ) * d, s->y[i0] + sinf(SUN_AZ) * d) - s->h[i0]) / d);
      s->sun0 = atanf(up) * (180 / PI) - .7f; s->sun1 = s->sun0 + 5; shots[S_COAST].sun0 = s->sun1; shots[S_COAST].sun1 = s->sun1 + 4; shots[S_DAY].sun0 = s->sun1 + 4; shots[S_DAY].sun1 = s->sun1 + 10; }
    capes(); boats();
    return true;
}

// ---- each picture ----
static void say(frame_t* f, const char* s, int x, int y, int size, float in, float out, float t, int align, uint32_t rgb) {    // a line that writes itself from `in` on and fades before `out`
    if (t < in || t >= out || f->nwords >= WORDS) return;
    const float a = smooth(in, in + .4f, t) * (1 - smooth(out - 1.2f, out, t));
    f->words[f->nwords++] = (word_t){s, (int16_t)x, (int16_t)y, (uint8_t)size, (uint8_t)(255 * a), (uint8_t)align, (uint8_t)(255 * smooth(in, in + 1.6f, t)), (uint8_t)(size <= 24 ? 24 : 40), rgb};
}
static void words(frame_t* f, float t) {
    say(f, "A DEMO FOR THE TANMATSU", 400, 396, 18, 5, 12.5f, t, ALIGN_MID, 0x8fa8c8 | WORD_PLAIN);     // over space: no dark edge needed
    if (t >= T_SUN + .4f && t < T_DIVE - 1 && f->nwords < WORDS) {        // the title writes itself as the sun comes
        const float a = smooth(T_SUN + .4f, T_SUN + 1.2f, t) * (1 - smooth(T_DIVE - 3, T_DIVE - 1, t));
        f->words[f->nwords++] = (word_t){"FIRST LIGHT", 400, 150, 68, (uint8_t)(255 * a), ALIGN_MID, (uint8_t)(255 * smooth(T_SUN + .4f, T_SUN + 3, t)), 56, 0xfff4e0 | WORD_PLAIN};
    }
    const float d = T_DAY; const int x = 56;
    say(f, "FIRST LIGHT", x, 296, 40, d + .6f, d + 15.5f, t, ALIGN_LEFT, 0xffffff);        // one line writes itself at a time (1.6 s each): two at once cost a picture its time
    say(f, "TWO CORES, NO GPU, NO DATA FILES", x, 356, 18, d + 2.3f, d + 8.2f, t, ALIGN_LEFT, 0xffffff);
    say(f, "EVERY PIXEL AND EVERY NOTE IS MADE BY CODE", x, 386, 18, d + 4, d + 8.2f, t, ALIGN_LEFT, 0xffffff);
    say(f, "MADE BY ANNE JAN BROUWER WITH CLAUDE", x, 356, 18, d + 8.6f, d + 15.5f, t, ALIGN_LEFT, 0xffffff);
    say(f, "GREETINGS TO BADGE.TEAM, NICOLAI ELECTRONICS,", x, 386, 18, d + 10.3f, d + 15.5f, t, ALIGN_LEFT, 0xffffff);
    say(f, "NURDSPACE AND DEFEEST", x, 416, 18, d + 12, d + 15.5f, t, ALIGN_LEFT, 0xffffff);
}
static void leds(frame_t* f, float t, const song_t* so, const view_t* v) {
    static const float part[][3] = {{.05f, .10f, .40f}, {1, .85f, .6f}, {.1f, .3f, 1}, {.1f, 1, .5f}, {.1f, .9f, 1}, {1, .45f, .08f}, {1, .7f, .2f}, {1, .8f, .4f}, {.9f, .95f, 1}};
    const int p = t < T_SUN ? 0 : t < T_NIGHT ? 1 : t < T_AURORA ? 2 : t < T_RIVERS ? 3 : t < T_CLOUDS ? 4 : t < T_DAWN ? 5 : t < T_BIRDS ? 6 : t < T_DAY ? 7 : 8;
    const float out = 1 - smooth(T_FADE, T_END - 2, t), run = t >= T_RIVERS && t < T_CLOUDS ? 1 : 0;
    for (int i = 0; i < 6; i++) {
        float k = .06f * so->level + .5f * so->kick + .25f * so->lead * (i & 1) + .25f * so->snare * !(i & 1);
        if (run) { float ph = v ? v->flow * 2 - i * (1 / 6.0f) : 0; ph -= floorf(ph); k = .08f + .9f * (ph < .25f ? 1 - ph * 4 : 0) + .3f * so->kick; }
        if (t >= T_SUN && t < T_SUN + 3) k += 1 - smooth(T_SUN, T_SUN + 3, t);
        if (t >= T_DAWN && t < T_DAWN + 3) k += 1 - smooth(T_DAWN, T_DAWN + 3, t);
        k = clampf(k * out, 0, 1);
        for (int c = 0; c < 3; c++) f->led[i][c] = (uint8_t)(255 * k * part[p][c]);
    }
    f->keys = (uint8_t)(clampf((.25f + .75f * so->kick) * so->level * out, 0, 1) * 100);
}
#define THINGS 96
static obj_t things[THINGS];
int demo_ways(int k, int* o) {     // for the log: the badge must find the ways that the PC found
    if (k == SHOTS) { uint32_t h = 0; for (int i = 0; i < CN * CN; i++) h = h * 31 + small_[i];       // one more: the small map, the river, two scores
        uint32_t c = 0; for (int i = 0; i < ncape; i++) c = c * 31 + (uint32_t)lrintf(cape[i].x) * 1024 + (uint32_t)lrintf(cape[i].y); for (int i = 0; i < nmill; i++) c = c * 31 + (uint32_t)lrintf(mill[i].x) * 1024 + (uint32_t)lrintf(mill[i].y); for (int i = 0; i < nboat; i++) c = c * 31 + (uint32_t)lrintf(boat[i].x) * 1024 + (uint32_t)lrintf(boat[i].y);
        o[0] = (int)(h & 0xffffff); o[1] = river_n_; o[2] = found_[S_PANO]; o[3] = found_[S_FJORD]; o[4] = (int)(c & 0xffffff); return 1; }      // and the lighthouses and turbines
    if (k == SHOTS + 1) { const uint32_t m = land_sum(); o[0] = (int)(m >> 16); o[1] = (int)(m & 0xffff); o[2] = ntown_; o[3] = o[4] = 0; return 1; }      // and the land's own number
    if (k < 0 || k > SHOTS + 1) return 0;
    const shot_t* s = &shots[k]; const int i = (int)(LEAD / STEP);
    o[0] = (int)lrintf(s->x[i]); o[1] = (int)lrintf(s->y[i]); o[2] = (int)lrintf(s->h[i]); o[3] = (int)lrintf(s->a[i] * 100); o[4] = (int)lrintf(s->sun0 * 100); return 1;
}
static int cast(const shot_t* s, int id, float u, float t, const song_t* so, const view_t* v) {   // the things of a shot
    int n = 0;
    if (id == S_CLOUDS) for (int i = 0; i < 18; i++) {      // balloons: six that the eye passes close by, twelve that wait where the sun will come
        const uint32_t h = hash(i * 7 + 3); float x, y, z;
        if (i < 6) { const float along = 3.2f + i * 2.3f, a = at(s->a, s, along), sd = (i & 1) ? 1.0f : -1.0f, off = 9 + 9 * unit(h);
            x = at(s->x, s, along) - sinf(a) * sd * off; y = at(s->y, s, along) + cosf(a) * sd * off; z = at(s->h, s, along) - 5 + 7 * unit(h >> 9); }
        else { const float e = s->t1 - s->t0, a = at(s->a, s, e) + (unit(h) - .5f) * .95f, d = 42 + 14 * (i - 6) + 12 * unit(h >> 5);
            x = at(s->x, s, e - 5) + cosf(a) * d; y = at(s->y, s, e - 5) + sinf(a) * d; z = at(s->h, s, e) - 4 + d * (.02f + .12f * unit(h >> 9)); }     // the eye ends among them
        z = maxf(z, land_top(WORLD_CLOUDS, x, y) + 7) + 1.5f * sinf(t * .4f + i);
        const int beat = (int)(t / BEAT), mine = hash(beat * 31 + i) % (t > T_DAWN - 4 * BAR ? 2 : 4) == 0; const float e = t / BEAT - beat;
        const float burn = clampf((mine ? expf(-3 * e) : 0) + smooth(T_DAWN - 2 * BAR, T_DAWN - .3f, t), 0, 1);     // on its own beats, and all together before the sun
        things[n++] = (obj_t){OBJ_BALLOON, x, y, z, unit(h >> 3) * 6, t * .1f + i, burn, i < 6 ? 1.6f : 2.2f};
    }
    if (id == S_SUNRISE || id == S_COAST || id == S_DAY) {  // the flock, ahead of the eye: a V whose leaders fly highest, the last ones nearest
        const float lead = 1.15f, cx = at(s->x, s, u + lead), cy = at(s->y, s, u + lead), ca = at(s->a, s, u + lead), fx = cosf(ca), fy = sinf(ca);
        const int many = id == S_DAY ? 26 : 44; const float come = id == S_SUNRISE ? smooth(2.5f, 7, u) : 1;
        for (int i = 0; i < many; i++) {
            const uint32_t h = hash(i * 13 + 5); const float row = (float)(i / 2 + 1), sd = (i & 1) ? 1.0f : -1.0f;
            const float back = row * 1.05f + 1.2f * sinf(t * .5f + i), out = sd * row * 1.3f + 1.0f * sinf(t * .37f + i * 2.1f), up = 4.5f - row * .3f + .7f * sinf(t * .6f + i * 1.3f);
            const float x = cx - fx * back - fy * out + (1 - come) * fy * 140, y = cy - fy * back + fx * out - (1 - come) * fx * 140;
            things[n++] = (obj_t){OBJ_BIRD, x, y, v->alt + up + 9 * (1 - come), ca + .15f * sinf(t * .4f + i) - (1 - come) * .9f, t * (2.6f + .6f * unit(h)) + unit(h >> 8), 0, id == S_SUNRISE ? 1.3f : 1.8f};
        }
    }
    if (v->sun < 2 && s->world == WORLD_LAND) for (int i = 0; i < ncape; i++)     // the lighthouses: a turn in two bars
        things[n++] = (obj_t){OBJ_LIGHTHOUSE, cape[i].x, cape[i].y, land_height(cape[i].x, cape[i].y), 0, t / (2 * BAR) + i * .37f, 1 - smooth(-4, 2, v->sun), 0};
    if (id == S_COAST || id == S_DAY) for (int i = 0; i < nmill; i++)
        things[n++] = (obj_t){OBJ_TURBINE, mill[i].x, mill[i].y, land_height(mill[i].x, mill[i].y), SUN_AZ + 2.2f, t * .22f + i * .31f, 0, 0};
    for (int i = 0; i < nboat; i++) if (boat[i].shots >> id & 1) { const float d = (t - boat[i].t) * boat[i].speed;
        things[n++] = (obj_t){OBJ_BOAT, boat[i].x + cosf(boat[i].yaw) * d, boat[i].y + sinf(boat[i].yaw) * d, SEA, boat[i].yaw, t * .3f + i * .37f, 1 - smooth(-6, -1, v->sun), boat[i].size}; }
    (void)so; return n;
}
// A night one can see on a panel in a lit room: the sky's own light on the land is brought up to a fixed
// brightness, whatever the sky gives, and a moon shines from where the sun will come, so the land keeps its shape
static void night(view_t* v) {
    static const float moon[3] = {.26f, .38f, .60f};
    const float k = 1 - smooth(-13, -5, v->sun), lum = .3f * v->amb[0] + .6f * v->amb[1] + .1f * v->amb[2], want = .085f * k;
    const float up = lum < want ? minf(want / maxf(lum, 1e-4f), 12) : 1;
    for (int i = 0; i < 3; i++) { v->amb[i] *= up; v->sunc[i] += moon[i] * k; }
}
INLINE float nose(float rows, float most) { return rows / sqrtf(1 + rows * rows / (most * most)); }      // the nose follows the climb, up to a limit that it comes to without a corner
void demo_frame(uint16_t* out, float t, frame_t* f) {
    const int64_t a0 = plat_us(); memset(f, 0, sizeof *f); f->w = W; f->h = H; memset(&stats, 0, sizeof stats);
    song_t so; song_at(t, &so); words(f, t);
    static int was = -1;        // the shot of the picture before; none in the first part, so that a film that was stopped in the fjord still gets its white cut the next time
    if (t < T_NIGHT) { was = -1; leds(f, t, &so, NULL); space_draw(out, t); stats.space = stats.all = (uint32_t)(plat_us() - a0); return; }
    int id = SHOTS - 1; for (int i = 0; i < SHOTS; i++) if (t < shots[i].t1) { id = i; break; }
    const shot_t* s = &shots[id]; const float u = t - s->t0, k = u / (s->t1 - s->t0);
    // A cut: no glow from the shot before. But at the two cuts with white the first picture must be the brightest (without the glow of a
    // picture before it, it came out darker than the second: one dim picture between the white and the flash), so there the glow starts full.
    bool white = false; if (id != was) { white = (id == S_FJORD || id == S_SUNRISE) && u < .1f; if (white) glow_fill(id == S_FJORD ? 62 : 48); else glow_clear(); was = id; }
    view_t v = {.t = t, .x = at(s->x, s, u), .y = at(s->y, s, u), .alt = at(s->h, s, u), .yaw = at(s->a, s, u) + pan(id, u), .world = s->world};
    if (id == S_VALLEY) { const float ax = at(s->x, s, u + 2.4f) - v.x, ay = at(s->y, s, u + 2.4f) - v.y; v.yaw = atan2f(ay, ax); }      // the eye looks into the bend: at where the river will be
    v.roll = clampf((at(s->a, s, u + .5f) - at(s->a, s, u - .5f)) * -.35f, -.3f, .3f);
    v.horizon = H * mixf(s->look0, s->look1, k) + nose((at(s->h, s, u + 1) - at(s->h, s, u - 1)) * 1.6f, id == S_DAY ? 24 : 40);     // nose up when it climbs
    if (id == S_DAY) { const shot_t* c = &shots[S_COAST]; const float e = c->t1 - c->t0;                                  // one move with the coast before it
        v.horizon = mixf(H * c->look1 + nose((at(c->h, c, e + 1) - at(c->h, c, e - 1)) * 1.6f, 40), v.horizon, smooth(0, 3, u)); }
    v.sun = mixf(s->sun0, s->sun1, k);
    v.aurora = (.12f * smooth(T_NIGHT + 6, T_AURORA, t) + .88f * smooth(T_AURORA - .2f, T_AURORA + 1.5f, t)) * (1 - smooth(T_CLOUDS - 12, T_CLOUDS + 6, t));     // it comes with the cut, on the beat
    v.lights = (1 - smooth(-9, -3, v.sun)) * smooth(T_NIGHT + .5f, T_NIGHT + 3, t); v.pulse = so.kick; v.flow = t < T_RIVERS ? -1 : (t - T_RIVERS) / BAR;      // the rivers light up at T_RIVERS
    v.fade = (1 - smooth(T_FADE + 2, T_END - .5f, t)) * (1 + 5 * (1 - smooth(T_NIGHT, T_NIGHT + .9f, t)) + 2.5f * (t >= T_DAWN ? 1 - smooth(T_DAWN, T_DAWN + .7f, t) : 0));    // white at the two cuts on the beat
    if (id != S_FJORD && id != S_SUNRISE && id != S_DAY) v.fade *= 1 + .4f * (1 - smooth(0, .35f, u));     // each cut comes in a little too bright, on the beat
#ifndef ESP_PLATFORM
    if (demo_trace) fprintf(demo_trace, "%.4f %d %.3f %.3f %.3f %.4f %.4f %.2f %.2f\n", t, id, v.x, v.y, v.alt, v.yaw, v.roll, v.horizon, v.sun);
#endif
    glow_set(v.sun > -6 ? 21 : 13, (v.sun > -6 ? 11 : 10) + (int)(4 * so.kick));                              // the glow breathes with the kick
    int64_t a = plat_us(); sky_set(&v); int64_t b = plat_us();
    night(&v);
    land_draw(out, &v); int64_t c = plat_us();
    const int n = white ? 0 : cast(s, id, u, t, &so, &v); if (n) obj_draw(out, &v, things, n);      // no things in the white picture: they are drawn after the glow and would be dark specks in it
    int64_t d = plat_us();
    glow_blur(); if (v.sun > -4) glow_rays(v.sunx, v.suny, .9f * smooth(-4, 0, v.sun) * (1 - .5f * smooth(6, 12, v.sun)));
    leds(f, t, &so, &v);
    stats.sky = (uint32_t)(b - a); stats.land = (uint32_t)(c - b); stats.obj = (uint32_t)(d - c); stats.glow = (uint32_t)(plat_us() - d); stats.all = (uint32_t)(plat_us() - a0);
}
// ---- a flight of one's own ----
static struct { float x, y, alt, yaw, speed, sun, look, roll; } me;
void demo_fly_start(void) {
    const shot_t* s = &shots[S_SUNRISE]; const int i = (int)(LEAD / STEP);
    me.x = s->x[i]; me.y = s->y[i]; me.alt = s->h[i] + 12; me.yaw = SUN_AZ - .35f; me.speed = 24; me.sun = -3.5f; me.look = 0; me.roll = 0; glow_clear();
}
void demo_fly(uint16_t* out, float dt, const stick_t* in, float t, frame_t* f) {
    const int64_t a0 = plat_us(); memset(f, 0, sizeof *f); f->w = W; f->h = H; memset(&stats, 0, sizeof stats);
    dt = clampf(dt, 0, .1f); const int world = in->clouds ? WORLD_CLOUDS : WORLD_LAND;
    me.yaw += in->turn * 1.1f * dt; me.roll += (in->turn * -.22f - me.roll) * minf(1, dt * 4);
    me.speed = clampf(me.speed + in->faster * 30 * dt, 0, 80); me.sun = clampf(me.sun + in->later * 5 * dt, -18, 24); me.look = clampf(me.look + in->look * .5f * dt, -.22f, .3f);
    const float fx = cosf(me.yaw), fy = sinf(me.yaw); me.x += fx * me.speed * dt; me.y += fy * me.speed * dt;
    me.alt = clampf(me.alt + in->climb * 30 * dt, 0, 190);
    float under = 0; for (int d = 0; d <= 4; d++) under = maxf(under, land_top(world, me.x + fx * me.speed * d * .4f, me.y + fy * me.speed * d * .4f));     // what comes in the next 1.6 s
    if (me.alt < under + 4) me.alt += (under + 4 - me.alt) * minf(1, dt * 6);
    song_t so; song_at(t, &so);
    view_t v = {.t = t, .x = me.x, .y = me.y, .alt = me.alt, .yaw = me.yaw, .roll = me.roll, .horizon = H * (.44f + me.look), .sun = me.sun, .world = world, .fade = 1};
    v.aurora = .9f * (1 - smooth(-14, -9, me.sun)); v.lights = 1 - smooth(-9, -3, me.sun); v.pulse = so.kick; v.flow = t / BAR + 2;
    glow_set(v.sun > -6 ? 24 : 13, v.sun > -6 ? 12 : 11);
    sky_set(&v); night(&v);
    land_draw(out, &v);
    int n = 0;
    if (!in->clouds && v.sun < 2) for (int i = 0; i < ncape; i++) things[n++] = (obj_t){OBJ_LIGHTHOUSE, cape[i].x, cape[i].y, land_height(cape[i].x, cape[i].y), 0, t / (2 * BAR) + i * .37f, 1 - smooth(-4, 2, v.sun), 0};
    if (!in->clouds) for (int i = 0; i < nboat; i++) { const float d = fmodf(t, 16) * boat[i].speed; things[n++] = (obj_t){OBJ_BOAT, boat[i].x + cosf(boat[i].yaw) * d, boat[i].y + sinf(boat[i].yaw) * d, SEA, boat[i].yaw, t * .3f + i * .37f, 1 - smooth(-6, -1, v.sun), boat[i].size}; }
    if (!in->clouds) for (int i = 0; i < nmill; i++) things[n++] = (obj_t){OBJ_TURBINE, mill[i].x, mill[i].y, land_height(mill[i].x, mill[i].y), SUN_AZ + 2.2f, t * .22f + i * .31f, v.sun < -2 ? (float)(((int)(t * 2) & 3) == 0) : 0, 0};
    if (in->clouds) for (int i = 0; i < 12; i++) {      // balloons that stay round the eye: each in its own cell of the map
        const int cx = (int)floorf(me.x / 160) + i % 4 - 1, cy = (int)floorf(me.y / 160) + i / 4 - 1; const uint32_t h = hash3(cx, cy, 5); const float x = (cx + unit(h)) * 160, y = (cy + unit(h >> 6)) * 160;
        things[n++] = (obj_t){OBJ_BALLOON, x, y, land_top(WORLD_CLOUDS, x, y) + 10 + 24 * unit(h >> 12), unit(h >> 3) * 6, t * .1f + (h >> 20) % 16, clampf((1 - smooth(-6, 0, v.sun)) * (.3f + so.kick), 0, 1), 1.8f};
    }
    if (n) obj_draw(out, &v, things, n);
    glow_blur(); if (v.sun > -4) glow_rays(v.sunx, v.suny, .9f * smooth(-4, 0, v.sun) * (1 - .5f * smooth(6, 12, v.sun)));
    leds(f, T_DAWN + fmodf(t, 16), &so, &v);
    stats.all = (uint32_t)(plat_us() - a0);
}
#ifndef ESP_PLATFORM
// For the PC: the map from above with the shots' ways, 1024x1024 RGB565
void demo_map(uint16_t* m) {
    for (int y = 0; y < 1024; y++) for (int x = 0; x < 1024; x++) { const float h = land_height(x, y); const int g = (int)(h * 2); m[y * 1024 + x] = h <= SEA ? 0x0149 : (g >> 3) << 11 | (g >> 2) << 5 | (g >> 3); }
    static const uint16_t c[SHOTS] = {0xf800, 0x07e0, 0xffe0, 0x07ff, 0xf81f, 0xffff, 0xfd20, 0x051f, 0xfc10};
    for (int i = 0; i < ncape; i++) for (int d = 0; d < 81; d++) m[(((int)cape[i].y + d / 9 - 4) & 1023) * 1024 + (((int)cape[i].x + d % 9 - 4) & 1023)] = 0xf800;
    for (int i = 0; i < nboat; i++) for (int d = 0; d < 49; d++) m[(((int)boat[i].y + d / 7 - 3) & 1023) * 1024 + (((int)boat[i].x + d % 7 - 3) & 1023)] = 0xffe0;
    for (int i = 0; i < nmill; i++) for (int d = 0; d < 25; d++) m[(((int)mill[i].y + d / 5 - 2) & 1023) * 1024 + (((int)mill[i].x + d % 5 - 2) & 1023)] = 0xffff;
    for (int i = 0; i < SHOTS; i++) { const shot_t* s = &shots[i]; for (int j = (int)(LEAD / STEP); j < s->n - (int)(2 / STEP); j++) for (int d = 0; d < (j == (int)(LEAD / STEP) ? 49 : 4); d++) m[(((int)s->y[j] + d / 7) & 1023) * 1024 + (((int)s->x[j] + d % 7) & 1023)] = c[i]; }
}
#endif
