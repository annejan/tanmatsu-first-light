// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// The film's words. There is no font file: each letter is a few strokes, written below as lines, arcs
// and curves on a grid where a capital is 100 high. words_init() turns them into rows of points. A word
// is drawn as round-ended strokes of even width (1/12 of the capitals' height) into an alpha picture, a
// byte a pixel: each stroke piece sets the pixels near it to how much of the pixel the stroke covers.
// The strokes are drawn in writing order, so a word can write itself: reveal says how far along the
// strokes' length the pen is, and each picture draws only the piece that is new.
// Under 48 pixels the stems and bars are moved onto whole pixels, so that small words stay sharp.
// A word has a shade, so that light words can be read on a light picture: the same strokes 3 pixels wider
// on each side, soft and black. It is drawn with the ink into a second alpha picture, and both go together
// into a picture in colours with its own alpha (the shade under the ink), which is blended in one go:
// one large blend costs the badge less than two (words.h has the numbers). A word that asks for no shade
// (WORD_PLAIN) keeps only its alpha picture.
// The pictures are kept (by the string, the size, the spread and the shade) in 1.5 MB; the oldest go when
// it is full.
#include "words.h"

#define SMALL .76f              // a lowercase letter is a capital of this height
#define SPACE 30                // grid units
#define PAD 5                   // pixels around the ink of a word with a shade (without: 2 and a little)
#define SHADE 3.0f              // how far the shade goes beyond the stroke, pixels
#define SHADE_ALPHA 140         // of 255: how dark it is under a word of full alpha
#define HINT 48                 // under this size the stems go to whole pixels
#define ARENA (3 << 19)
#define ENTRIES 64
#define NPTS 3072
enum { START = 1, KEEP = 2 };   // a point starts a stroke; a point is a corner or an end (the others may be left out when the letter is small)

// ---- the typeface ----
// M x,y: the pen goes down there. L x,y: a line to there. A cx,cy,rx,ry,from,to: an arc, in degrees, 0 is
// to the right and 90 is down. S x,y ...: a smooth curve from where the pen is through these points.
// y 0 is the top of a capital and 100 the line it stands on. The two numbers are the room the letter
// wants on its left and right: 14 beside a stem, 8 beside a round, 3 beside a slope.
static const struct { char c; int8_t l, r; const char* p; } SRC[] = {
    {'A', 3, 3, "M0,100 L42,0 L84,100 M13,68 L71,68"},
    {'B', 14, 8, "M0,0 L0,100 M0,0 L30,0 A30,24,24,24,-90,90 L0,48 M30,48 L32,48 A32,74,26,26,-90,90 L0,100"},
    {'C', 8, 5, "A50,50,51.5,51.5,-40,-320"},
    {'D', 14, 8, "M0,0 L0,100 M0,0 L34,0 A34,50,50,50,-90,90 L0,100"},
    {'E', 14, 5, "M0,0 L0,100 M0,0 L50,0 M0,48 L44,48 M0,100 L50,100"},
    {'F', 14, 4, "M0,0 L0,100 M0,0 L48,0 M0,48 L42,48"},
    {'G', 8, 10, "A50,50,51.5,51.5,-40,-362.2 L56,48"},
    {'H', 14, 14, "M0,0 L0,100 M76,0 L76,100 M0,48 L76,48"},
    {'I', 14, 14, "M0,0 L0,100"},
    {'J', 4, 14, "M46,0 L46,74 A22,74,24,27.5,0,150"},
    {'K', 14, 3, "M0,0 L0,100 M64,0 L0,58 M22,38 L70,100"},
    {'L', 14, 3, "M0,0 L0,100 L48,100"},
    {'M', 14, 14, "M0,100 L0,0 L48,100 L96,0 L96,100"},
    {'N', 14, 14, "M0,100 L0,0 L78,100 L78,0"},
    {'O', 8, 8, "A50,50,51.5,51.5,-90,-450"},
    {'P', 14, 6, "M0,0 L0,100 M0,0 L30,0 A30,26,26,26,-90,90 L0,52"},
    {'Q', 8, 8, "A50,50,51.5,51.5,-90,-450 M64,68 L102,106"},
    {'R', 14, 3, "M0,0 L0,100 M0,0 L30,0 A30,26,26,26,-90,90 L0,52 M30,52 L62,100"},
    {'S', 8, 8, "A27,23,24.5,24.5,-30,-270 A27,74.5,27,27,-90,150"},
    {'T', 4, 4, "M0,0 L72,0 M36,0 L36,100"},
    {'U', 14, 14, "M0,0 L0,64 A37,64,37,37.5,180,0 L74,0"},
    {'V', 3, 3, "M0,0 L40,100 L80,0"},
    {'W', 3, 3, "M0,0 L30,100 L60,0 L90,100 L120,0"},
    {'X', 4, 4, "M0,0 L72,100 M72,0 L0,100"},
    {'Y', 3, 3, "M0,0 L38,52 L76,0 M38,52 L38,100"},
    {'Z', 6, 6, "M0,0 L68,0 L0,100 L68,100"},
    {'0', 8, 8, "A30,50,30,51.5,-90,-450"},
    {'1', 8, 14, "M0,24 L24,0 L24,100"},
    {'2', 8, 8, "A29,29,29,30.5,-170,40 L0,100 L58,100"},
    {'3', 8, 8, "A28,23.5,24,25,-150,90 A28,75,27,26.5,-90,150"},
    {'4', 4, 6, "M46,0 L0,68 L62,68 M46,0 L46,100"},
    {'5', 8, 8, "M52,0 L8,0 L4,45 A26,68,30,33.5,-137,150"},
    {'6', 8, 8, "M46,0 L5.4,51.4 A29,70,30,31.5,-142,-502"},
    {'7', 6, 4, "M0,0 L56,0 L18,100"},
    {'8', 8, 8, "A27,23.5,24,25,90,-270 A27,75,27,26.5,-90,270"},
    {'9', 8, 8, "A29,30,30,31.5,38,-322 L12,100"},
    {'.', 8, 8, "M0,100 L0,100"},
    {',', 8, 8, "M5,98 L0,118"},
    {':', 8, 8, "M0,40 L0,40 M0,100 L0,100"},
    {'-', 8, 8, "M0,56 L32,56"},
    {'+', 8, 8, "M0,54 L48,54 M24,30 L24,78"},
    {'/', 4, 4, "M0,104 L42,-4"},
    {'&', 8, 4, "M74,100 L18,36 S12,22 20,6 34,-1 47,6 50,20 42,36 22,52 6,64 0,80 8,95 28,101.5 48,96 62,80 72,56"},
    {'\'', 8, 8, "M0,0 L0,22"},
    {'!', 12, 12, "M0,0 L0,70 M0,100 L0,100"},
    {'?', 8, 8, "A26,26,26,27.5,-165,35 S36,54 27,63 26,74 M26,100 L26,100"},
    {'(', 8, 4, "A60,50,60,62,-125,-235"},
    {')', 4, 8, "A-60,50,60,62,-55,55"},
    {'=', 8, 8, "M0,42 L48,42 M0,66 L48,66"},
    {'_', 0, 0, "M0,100 L50,100"},        // pieces that join to one line: a bar
};
typedef struct { float x, y; uint8_t f; } pt_t;
typedef struct { uint16_t first, n; float w; int8_t l, r; bool join; } glyph_t;
static pt_t* pt; static int npt; static glyph_t* G;
static bool pen_down; static float pen_x, pen_y;

static void to(float x, float y, int f) { if (npt < NPTS) pt[npt++] = (pt_t){x, y, (uint8_t)(pen_down ? f : START)}; pen_x = x; pen_y = y; pen_down = true; }
static void arc(const float* v) {
    const float a0 = v[4] * (PI / 180), a1 = v[5] * (PI / 180); const int n = (int)(fabsf(v[5] - v[4]) / 5) + 1;
    for (int i = 0; i <= n; i++) {
        const float a = a0 + (a1 - a0) * (float)i / (float)n, x = v[0] + v[2] * cosf(a), y = v[1] + v[3] * sinf(a);
        if (!i && pen_down && fabsf(x - pen_x) + fabsf(y - pen_y) < .05f) continue;
        to(x, y, !i || i == n ? KEEP : 0);
    }
}
static void curve_to(const float* v, int n) {       // Catmull and Rom's curve through the pen's place and n points
    float q[40][2]; if (n > 39) n = 39;
    q[0][0] = pen_x; q[0][1] = pen_y; memcpy(q[1], v, (size_t)n * 2 * sizeof(float));
    for (int i = 0; i < n; i++) {
        const float* a = q[i ? i - 1 : 0], *b = q[i], *c = q[i + 1], *d = q[i + 2 > n ? n : i + 2];
        for (int k = 1; k <= 6; k++) {
            const float t = (float)k / 6.0f, t2 = t * t, t3 = t2 * t; float o[2];
            for (int j = 0; j < 2; j++) o[j] = .5f * (2 * b[j] + (c[j] - a[j]) * t + (2 * a[j] - 5 * b[j] + 4 * c[j] - d[j]) * t2 + (3 * b[j] - a[j] - 3 * c[j] + d[j]) * t3);
            to(o[0], o[1], k == 6 && i == n - 1 ? KEEP : 0);
        }
    }
}
static const char* number(const char* p, float* v) {
    while (*p == ' ' || *p == ',') p++;
    float s = 1, a = 0, k = .1f; if (*p == '-') { s = -1; p++; }
    while (*p >= '0' && *p <= '9') a = a * 10 + (float)(*p++ - '0');
    if (*p == '.') for (p++; *p >= '0' && *p <= '9'; k *= .1f) a += (float)(*p++ - '0') * k;
    *v = s * a; return p;
}
static void letter(const char* p) {
    float v[80]; pen_down = false;
    while (*p) {
        const char c = *p++; int n = 0; if (c == ' ') continue;
        for (;;) { while (*p == ' ' || *p == ',') p++; if (n >= 80 || !(*p == '-' || *p == '.' || (*p >= '0' && *p <= '9'))) break; p = number(p, &v[n++]); }
        if (c == 'M') { pen_down = false; to(v[0], v[1], KEEP); }
        if (c == 'L') for (int i = 0; i + 1 < n; i += 2) to(v[i], v[i + 1], KEEP);
        if (c == 'A' && n == 6) arc(v);
        if (c == 'S') curve_to(v, n / 2);
    }
}

// ---- a stroke piece into an alpha picture ----
static uint8_t cov[256], cov_s[256];    // how much of a pixel the stroke covers, and how dark its shade is there, by the square of the pixel's distance to the stroke's middle
static float cov_r = -1, cov_R, cov_R2, cov_k; static bool cov_shade;
static void cover(float r, bool shade) {
    if (r == cov_r && shade == cov_shade) return;
    cov_r = r; cov_shade = shade; cov_R = r + (shade ? SHADE : .5f); cov_R2 = cov_R * cov_R; cov_k = 256 / cov_R2;
    for (int i = 0; i < 256; i++) {
        const float d = sqrtf(((float)i + .5f) / cov_k), c = clampf(r + .5f - d, 0, 1);
        cov[i] = (uint8_t)(255 * c * (1.25f - .25f * c) + .5f);     // a little more at the edge: thin light lines on a dark picture look thinner than they are
        cov_s[i] = (uint8_t)(255 * (1 - smooth(r - .5f, cov_R, d)) + .5f);
    }
}
// The pictures are kept column by column, each from the bottom up (words.h); the shade's alpha comes after
// the ink's. Gives the pixels it looked at.
static HOT int piece(uint8_t* buf, int bw, int bh, float ax, float ay, float bx, float by) {
    const float R = cov_R, R2 = cov_R2, k = cov_k, dx = bx - ax, dy = by - ay, l2 = dx * dx + dy * dy, inv = l2 > 1e-6f ? 1 / l2 : 0;
    const float xa = minf(ax, bx), xb = maxf(ax, bx), ya = minf(ay, by), yb = maxf(ay, by); const bool shade = cov_shade;
    int x0 = (int)(xa - R), x1 = (int)(xb + R), y0 = (int)(ya - R), y1 = (int)(yb + R), n = 0;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > bw - 1) x1 = bw - 1;
    if (y1 > bh - 1) y1 = bh - 1;
    const bool lean = fabsf(dx) > 1; const float slope = lean ? dy / dx : 0, e = lean ? R * sqrtf(l2) / fabsf(dx) + 1 : 0;    // a column meets the stroke only near where its middle crosses
    for (int x = x0; x <= x1; x++) {
        int c0 = y0, c1 = y1; const float px = (float)x + .5f - ax;
        if (lean) { const float yc = ay + (clampf((float)x + .5f, xa, xb) - ax) * slope; c0 = (int)maxf(yc - e, (float)y0); c1 = (int)minf(yc + e, (float)y1); }
        uint8_t* col = buf + x * bh + bh - 1, *sh = col + bw * bh;
        for (int y = c0; y <= c1; y++) {
            const float py = (float)y + .5f - ay, t = clampf((px * dx + py * dy) * inv, 0, 1), ex = px - t * dx, ey = py - t * dy, d2 = ex * ex + ey * ey;
            if (d2 < R2) { const int i = (int)(d2 * k); const uint8_t c = cov[i]; if (c > col[-y]) col[-y] = c; if (shade && cov_s[i] > sh[-y]) sh[-y] = cov_s[i]; }
        }
        if (c1 >= c0) n += c1 - c0 + 1;
    }
    return n;
}

// ---- a word: where each stroke piece goes, in writing order ----
// Draws the pieces between from and to of the strokes' length. at: the length so far. low: the lowest
// point. x0 to x1: the columns it drew in.
typedef struct { uint8_t* buf; bool shade; int bw, bh, pad; float from, to, at, low; int work, most, x0, x1; } pen_t;
static void stroke(pen_t* p, float ax, float ay, float bx, float by) {
    const float dx = bx - ax, dy = by - ay, len = sqrtf(dx * dx + dy * dy), a0 = p->at, a1 = a0 + len; p->at = a1; p->low = maxf(p->low, maxf(ay, by));
    if (!p->buf || a1 < p->from || a0 >= p->to) return;
    float f0 = 0, f1 = 1;
    if (len > 0) { if (p->from > a0) f0 = (p->from - a0) / len; if (p->to < a1) f1 = (p->to - a0) / len; }
    const float x0 = ax + dx * f0, x1 = ax + dx * f1; const int l = (int)(minf(x0, x1) - cov_R), r = (int)(maxf(x0, x1) + cov_R);
    if (l < p->x0) p->x0 = l;
    if (r > p->x1) p->x1 = r;
    p->work += piece(p->buf, p->bw, p->bh, x0, ay + dy * f0, x1, ay + dy * f1);
    if (p->most && p->work >= p->most && p->to > a1) p->to = a1;      // enough for this picture: the rest comes with the next
}
INLINE float whole(float x) { return (float)(int)(x + .5f); }
INLINE float halfwidth(int size) { return maxf(.75f, (float)size * (1 / 24.0f)); }
// Gives the width of the ink. p->at becomes the length of all strokes.
static float walk(const char* s, int size, int spread, pen_t* p) {
    static const float knot[5] = {0, 48, 52, 68, 100};      // the heights where bars are
    const float r = halfwidth(size), more = (float)(spread * size) * (1 / 256.0f); const bool hint = size < HINT;
    float pen = 0, gap = 0; bool first = true;
    if (p->buf) cover(r, p->shade);
    for (; *s; s++) {
        unsigned c = (unsigned char)*s; const bool low = c >= 'a' && c <= 'z'; if (low) c -= 32;
        const glyph_t* g = &G[c & 127]; const float tall = low ? (float)size * SMALL : (float)size, u = tall * .01f, sc = (tall - 2 * r) * .01f;
        if (!first) pen += gap + (g->join ? -r : (float)g->l * u) + more;
        first = false;
        if (!g->n) { pen += g->w * u; gap = 0; continue; }
        if (hint) pen = whole(pen);
        // sideways: the left, the middle and the right of the letter go to whole pixels; up and down: the bars
        const float hw = g->w * .5f, mid = hint ? whole(hw * sc) : hw * sc, wide = hint ? whole(g->w * sc) : g->w * sc, k0 = hw > 0 ? mid / hw : 0, k1 = hw > 0 ? (wide - mid) / hw : 0;
        const float x0 = (float)p->pad + pen + r, y0 = (float)p->pad + r + (hint ? whole((float)size - tall) : (float)size - tall); float ky[5];
        for (int i = 0; i < 5; i++) ky[i] = hint ? whole(knot[i] * sc) : knot[i] * sc;
        float lx = 0, ly = 0;
        for (int i = g->first; i < g->first + g->n; i++) {
            const float gx = pt[i].x, gy = pt[i].y, x = x0 + (gx <= hw ? gx * k0 : mid + (gx - hw) * k1); float y;
            if (gy <= 0) y = gy * sc;
            else if (gy >= 100) y = ky[4] + (gy - 100) * sc;
            else { int j = 0; while (gy > knot[j + 1]) j++; y = ky[j] + (gy - knot[j]) * (ky[j + 1] - ky[j]) / (knot[j + 1] - knot[j]); }
            y += y0;
            if (pt[i].f & START) { lx = x; ly = y; continue; }
            if (!pt[i].f && (x - lx) * (x - lx) + (y - ly) * (y - ly) < 6) continue;     // a point of a curve, near the last: a small letter needs fewer
            stroke(p, lx, ly, x, y); lx = x; ly = y;
        }
        pen += wide + 2 * r; gap = g->join ? -r : (float)g->r * u;
    }
    return pen;
}

// ---- the pictures that are kept ----
// A word's memory: its ink's alpha picture, and with a shade also the shade's alpha and the picture in colours.
typedef struct { uint32_t hash, stamp, off, bytes, rgb; uint16_t len, w, h; uint8_t size, spread, pad; bool used, shade; float total, drawn, ink; } entry_t;
static entry_t* E; static uint8_t* arena; static uint32_t now = 8; static int budget;

static bool room(entry_t* n, uint32_t bytes) {      // a place in the arena; the ones not asked for the longest go when there is none
    for (;;) {
        uint32_t at = 0; bool moved = true;
        while (moved) { moved = false; for (entry_t* e = E; e < E + ENTRIES; e++) if (e->used && e != n && at < e->off + e->bytes && at + bytes > e->off) { at = e->off + e->bytes; moved = true; } }
        if (at + bytes <= ARENA) { n->off = at; n->bytes = bytes; return true; }
        entry_t* old = NULL;
        for (entry_t* e = E; e < E + ENTRIES; e++) if (e->used && e != n && e->stamp + 3 < now && (!old || e->stamp < old->stamp)) old = e;     // not one that a picture on its way to the panel still shows
        if (!old) return false;
        old->used = false;
    }
}
static entry_t* entry(const char* s, int size, int spread, bool shade) {
    uint32_t h = 2166136261u; int len = 0; for (const char* c = s; *c; c++, len++) h = (h ^ (unsigned char)*c) * 16777619u;
    entry_t* n = NULL;
    for (entry_t* e = E; e < E + ENTRIES; e++) {
        if (e->used && e->hash == h && e->len == len && e->size == size && e->spread == spread && e->shade == shade && e->stamp != now) { e->stamp = now; return e; }    // not twice in one picture: two words with the same letters each get their own
        if (!e->used) { if (!n || n->used) n = e; }
        else if (e->stamp + 3 < now && (!n || (n->used && e->stamp < n->stamp))) n = e;
    }
    if (!n) return NULL;
    pen_t m = {.pad = shade ? PAD : 2 + size / 64}; const float ink = walk(s, size, spread, &m);
    const int w = ((int)ink + 2 * m.pad + 2) & ~1, tall = ((int)(m.low + halfwidth(size)) + m.pad + 2) & ~1;
    n->used = false; if (w > 4 * PANEL_W || !room(n, ((uint32_t)(w * tall * (shade ? 6 : 1)) + 127) & ~127u)) return NULL;
    *n = (entry_t){.hash = h, .stamp = now, .off = n->off, .bytes = n->bytes, .len = (uint16_t)len, .w = (uint16_t)w, .h = (uint16_t)tall, .size = (uint8_t)size, .spread = (uint8_t)spread, .pad = (uint8_t)m.pad, .used = true, .shade = shade, .total = m.at, .drawn = -1, .ink = ink};
    memset(arena + n->off, 0, n->bytes);
    return n;
}
// The ink over its shade, as one picture in colours with an alpha (0xAARRGGBB), for the columns x0 to x1.
static HOT void together(const entry_t* e, int x0, int x1) {
    const int n = e->w * e->h, R = e->rgb >> 16 & 255, Gr = e->rgb >> 8 & 255, B = e->rgb & 255; const uint8_t* a = arena + e->off, *s = a + n; uint32_t* o = (uint32_t*)(arena + e->off + 2 * n);
    if (x0 < 0) x0 = 0;
    if (x1 > e->w - 1) x1 = e->w - 1;
    for (int i = x0 * e->h; i < (x1 + 1) * e->h; i++) {
        const int c = a[i], d = s[i] * SHADE_ALPHA / 255; if (!(c | d)) continue;
        if (c == 255) { o[i] = 0xff000000u | e->rgb; continue; }
        const int al = 255 - (255 - d) * (255 - c) / 255, f = al ? c * 255 / al : 0;      // "over": the alpha of both, and how much of the colour is the ink's
        o[i] = (uint32_t)al << 24 | (uint32_t)(R * f / 255) << 16 | (uint32_t)(Gr * f / 255) << 8 | (uint32_t)(B * f / 255);
    }
}
static void draw_on(entry_t* e, const char* s, float want, uint32_t rgb, int* work, int most) {
    if (want < e->drawn - .5f) { memset(arena + e->off, 0, e->bytes); e->drawn = -1; }     // the pen went back: from the start
    pen_t p = {arena + e->off, e->shade, e->w, e->h, e->pad, e->drawn, want, 0, 0, *work, most, e->w, -1};
    if (want > e->drawn && !(most && *work >= most)) { walk(s, e->size, e->spread, &p); *work = p.work; e->drawn = p.to; }
    if (e->shade && rgb != e->rgb) { e->rgb = rgb; p.x0 = 0; p.x1 = e->w - 1; }       // another colour: all of it again
    if (e->shade && p.x1 >= p.x0) together(e, p.x0, p.x1);
}

bool words_init(void) {
    if (arena) return true;
    pt = plat_big(NPTS * sizeof *pt); G = plat_big(128 * sizeof *G); E = plat_big(ENTRIES * sizeof *E); arena = plat_big(ARENA); if (!pt || !G || !E || !arena) { arena = NULL; return false; }
    for (int i = 0; i < 128; i++) G[i].w = SPACE;
    for (unsigned i = 0; i < sizeof SRC / sizeof SRC[0]; i++) {
        glyph_t* g = &G[(unsigned char)SRC[i].c]; g->first = (uint16_t)npt; letter(SRC[i].p); g->n = (uint16_t)(npt - g->first); g->l = SRC[i].l; g->r = SRC[i].r; g->join = SRC[i].c == '_';
        float a = 1e9f, b = -1e9f; for (int k = g->first; k < npt; k++) { a = minf(a, pt[k].x); b = maxf(b, pt[k].x); }
        for (int k = g->first; k < npt; k++) pt[k].x -= a;
        g->w = b - a;
    }
    return npt < NPTS;
}
void words_budget(int pixels) { budget = pixels; }
int words_width(const char* s, int size, int spread) { pen_t m = {0}; return (int)(walk(s, size, spread, &m) + .5f); }
void words_warm(const char* s, int size, int spread, uint32_t rgb) {
    entry_t* e = s && *s && size >= 6 ? entry(s, size, spread, !(rgb & WORD_PLAIN)) : NULL; int work = 0;
    if (e) { draw_on(e, s, e->total + 1, rgb & 0xffffff, &work, 0); e->stamp = now - 1; }
}
int words_items(const word_t* ws, int n, words_item_t* out, int most) {
    int k = 0, work = 0; now++;
    for (int i = 0; i < n && k < most; i++) {
        const word_t* w = &ws[i]; if (!w->s || !w->s[0] || !w->alpha || w->size < 6) continue;
        entry_t* e = entry(w->s, w->size, w->spread, !(w->rgb & WORD_PLAIN)); if (!e) continue;
        draw_on(e, w->s, w->reveal >= 255 ? e->total + 1 : e->total * (float)w->reveal * (1 / 255.0f), w->rgb & 0xffffff, &work, budget);
        if (e->drawn <= 0) continue;
        int x = w->x - e->pad - (w->align == ALIGN_MID ? (int)(e->ink * .5f + .5f) : w->align == ALIGN_RIGHT ? (int)(e->ink + .5f) : 0), y = w->y - e->pad;
        int ox = x < 0 ? -x : 0, oy = y < 0 ? -y : 0, cw = e->w - ox, ch = e->h - oy;     // only the part on the panel
        if (x + e->w > PANEL_W) cw = PANEL_W - x - ox;
        if (y + e->h > PANEL_H) ch = PANEL_H - y - oy;
        if (cw < 2 || ch < 2) continue;
        out[k++] = (words_item_t){arena + e->off, e->shade ? (const uint32_t*)(arena + e->off + 2 * e->w * e->h) : NULL, e->w, e->h, (int16_t)(x + ox), (int16_t)(y + oy), (uint16_t)cw, (uint16_t)ch, (uint16_t)ox, (uint16_t)oy, w->alpha, w->rgb & 0xffffff};
    }
    return k;
}
void words_draw(uint16_t* panel, const frame_t* f) {
    words_item_t it[WORDS_ITEMS]; const int n = words_items(f->words, f->nwords, it, WORDS_ITEMS);
    for (const words_item_t* q = it; q < it + n; q++) for (int x = 0; x < q->w; x++) for (int y = 0; y < q->h; y++) {
        const int i = (q->ox + x) * q->ih + q->ih - 1 - q->oy - y; const uint32_t c = q->argb ? q->argb[i] : (uint32_t)q->a8[i] << 24 | q->rgb; const int a = (int)(c >> 24) * q->alpha / 255; if (!a) continue;
        uint16_t* d = &panel[(q->y + y) * PANEL_W + q->x + x]; int r = *d >> 11 << 3 | *d >> 13, g = (*d >> 5 & 63) << 2 | (*d >> 9 & 3), b = (*d & 31) << 3 | (*d >> 2 & 7);
        r += ((int)(c >> 16 & 255) - r) * a / 255; g += ((int)(c >> 8 & 255) - g) * a / 255; b += ((int)(c & 255) - b) * a / 255; *d = (uint16_t)(r >> 3 << 11 | g >> 2 << 5 | b >> 3);
    }
}
