// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// First Light: from the dark of space to the first sun over the sea. The badge makes all of it at the
// start: the planet, the land, the sky and the music. This file is what the parts share.
#pragma once
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#ifdef ESP_PLATFORM
#include "esp_attr.h"
#define HOT IRAM_ATTR __attribute__((noinline))
#else
#define HOT __attribute__((noinline))
#endif
#define INLINE static inline __attribute__((always_inline))
#define W 400
#define H 240
#define FL 240.0f               // the focal length, in pixels
#define SUN_AZ 0.6f             // where the sun comes up, on the map; the land's shadows are made for it
#define PI 3.14159265f

// ---- the film's time: 120 beats a minute, so a bar is 2 seconds ----
#define BPM 120.0f
#define BEAT (60.0f / BPM)
#define BAR (4 * BEAT)
#define T_SUN (8 * BAR)         //  16 s: the sun comes over the planet's edge; the title
#define T_DIVE (13 * BAR)       //  26 s: down to the night side
#define T_NIGHT (16 * BAR)      //  32 s: under the clouds: the land at night, the beat begins
#define T_AURORA (24 * BAR)     //  48 s: the aurora, the full groove
#define T_RIVERS (32 * BAR)     //  64 s: the rivers of light
#define T_CLOUDS (40 * BAR)     //  80 s: the break: over the clouds, before dawn
#define T_DAWN (48 * BAR)       //  96 s: the drop: the sun comes up over the sea
#define T_BIRDS (56 * BAR)      // 112 s: the second half of the drop
#define T_DAY (64 * BAR)        // 128 s: the day, the names
#define T_FADE (72 * BAR)       // 144 s: the last chord
#define T_END (76 * BAR)        // 152 s

// ---- what the PC and the badge each bring along ----
void*   plat_big(size_t size);               // zeroed; PSRAM on the badge
void*   plat_fast(size_t size);              // zeroed; internal RAM on the badge (PSRAM when that is full)
void    plat_both(void (*work)(int core));   // on both cores, and waits
int64_t plat_us(void);

// ---- what goes with a picture ----
// Words are drawn over the picture on the panel's own 800x480 (main/ on the badge, desktop/ on a PC).
// x, y: the middle of the line's top edge, or its left or right end. size: the capitals' height in panel
// pixels. reveal: how much of the strokes is drawn, 0 to 255. spread: more room between letters, 0 to 255.
enum { ALIGN_MID, ALIGN_LEFT, ALIGN_RIGHT };
typedef struct { const char* s; int16_t x, y; uint8_t size, alpha, align, reveal, spread; uint32_t rgb; } word_t;
#define WORDS 12
typedef struct {
    int w, h;                       // the picture's size: W x H, or smaller for a crowded part; its lines stay W apart
    int nwords; word_t words[WORDS];
    uint8_t led[6][3], keys;        // the six LEDs, and the light behind the keyboard (0 to 100)
} frame_t;

// ---- the film: init once, then a picture for each time ----
bool demo_init(void);
int  demo_ways(int shot, int* xyh);     // after demo_init(): where shot 0, 1, ... begins (x, y, height in texels; the heading in 1/100 rad; its sun in 1/100 degree), to compare a badge with a PC; false past the last
void demo_frame(uint16_t* out, float t, frame_t* f);
typedef struct { uint32_t sky, land, space, obj, glow, all; } stats_t;     // microseconds of the last picture
extern stats_t stats;
// After the film, a flight of one's own over the same land. What the keys ask, each -1 to 1: turn right, climb,
// go faster, make it later (the sun goes up), look up; clouds: over the sea of clouds or under it.
typedef struct { float turn, climb, faster, later, look; bool clouds; } stick_t;
void demo_fly_start(void);                                                  // over the sea, just before sunrise
void demo_fly(uint16_t* out, float dt, const stick_t* in, float t, frame_t* f);    // dt: seconds since the last picture; t: the music's place, for the beat

// ---- the music (synth.c): made a block at a time, the same for the same place in the film ----
void synth_start(int rate, float from);             // from: seconds into the film
void synth_fill(int16_t* out, int frames);          // stereo
// What the music does at a time, for the pictures: each is 1 at its hit and falls to 0.
typedef struct { float kick, snare, hat, bass, lead, pad; float level; int bar, step; } song_t;     // level: how full the music is, 0 to 1; step: 16ths
void song_at(float t, song_t* s);

// ---- one picture's view and light, for the land, the sky and the things ----
enum { WORLD_LAND, WORLD_CLOUDS };
typedef struct {
    float t, x, y, alt, yaw, roll, horizon;     // map texels; alt in texels too; roll: rows for each pixel sideways; horizon: its row
    float sun;                                  // the sun's height, degrees; under 0: not up
    float aurora, fade;                         // 0 to 1
    int   world;                                // WORLD_LAND, or WORLD_CLOUDS: a sea of clouds with peaks in it
    float lights, pulse, flow;                  // the land's lamps, 0 to 1; the beat in them, 0 to 1; how far the light has run along the rivers, in cycles
    float amb[3], sunc[3];                      // sky.c fills these in: the light from the sky and from the sun
    float sunx, suny;                           // sky.c: where the sun is in the picture (also outside it)
} view_t;
// A point of the world in the picture. False when it is behind the eye. h: texels over the sea's floor, as land_height().
INLINE bool view_point(const view_t* v, float wx, float wy, float h, float* sx, float* sy, float* dist) {
    const float dx = wx - v->x, dy = wy - v->y, cs = cosf(v->yaw), sn = sinf(v->yaw), f = dx * cs + dy * sn, r = dy * cs - dx * sn;
    if (f < 1) return false;
    *sx = W / 2 + r * (FL / f); *sy = v->horizon + (*sx - W / 2) * v->roll + (v->alt - h) * (FL / f); *dist = f;
    return true;
}

// sky.c
bool     sky_init(void);
void     sky_set(view_t* v);                                    // before the land
uint16_t sky_haze(int x);                                       // the sky at the horizon, for the land's distance
void     sky_column(uint16_t* col, int x, int rows, float hx);  // rows 0 to rows - 1 of column x; hx: the horizon's row there
// land.c
bool  land_init(void);
float land_height(float x, float y);                            // texels, 0 at the bottom of the sea
float land_top(int world, float x, float y);                    // texels: what the eye must stay over there: the land or the water, in WORLD_CLOUDS the clouds too
void  land_draw(uint16_t* out, const view_t* v);                // the sky too
int   land_river(int k, float* xy, int max);                   // the k-th longest river, from its spring to the sea: up to max points (x, y pairs, texels), about 4 texels apart; returns how many points
bool  land_hidden(int x, int y, float dist);                    // after land_draw: is a point at row y of column x, dist texels away, behind the land?
int   land_towns(float* xyn, int max);                         // the towns and villages, the largest first: x, y (texels, the middle) and its number of lamps, three floats each; returns how many
uint32_t land_sum(void);                                        // one number over the map, the rivers, the lamps and the towns: the same on every build, to compare a badge with a PC
// space.c: the first part, until T_NIGHT
bool space_init(void);
void space_draw(uint16_t* out, float t);
// obj.c: things in the air and on the land, drawn after it
enum { OBJ_BIRD, OBJ_BALLOON, OBJ_LIGHTHOUSE, OBJ_TURBINE, OBJ_BOAT, OBJ_KINDS };     // a boat: h is the sea, yaw its heading, phase its rocking in cycles, glow its lantern at night
typedef struct { uint8_t kind; float x, y, h, yaw, phase, glow, size; } obj_t;     // h: texels, as land_height(); phase: its own movement, cycles; glow: 0 to 1; size: times its own size (0 means 1)
bool obj_init(void);
void obj_draw(uint16_t* out, const view_t* v, const obj_t* o, int n);
// glow.c: what was bright in the last picture is light around it in the next, a quarter of the size
bool glow_init(void);
void glow_clear(void);                                          // at a cut
void glow_fill(int v);                                          // at a cut out of white: the first picture gets this much light all over, 0 to 62
void glow_set(int threshold, int gain);                         // what counts as bright, 0 to 30 of 31; how much comes back, 0 to 16
void glow_tile(uint16_t* px, int sx, int sy, int x0, int y0, int w, int h);  // pixel x, y of the tile is px[y * sy + x * sx]; x0, y0, w, h: multiples of 4
void glow_add(int x, int y, int r, int g, int b);               // light of a thing, at a pixel of the picture; each 0 to 62
void glow_blur(void);                                           // when the picture is done
void glow_rays(float sx, float sy, float k);                    // after the blur: rays away from this point of the picture; k: 0 to 1

#ifdef __riscv                  // one instruction each; the compiler's own comparisons save and restore the FPU's flags
INLINE float maxf(float a, float b) { __asm__("fmax.s %0, %1, %2" : "=f"(a) : "f"(a), "f"(b)); return a; }
INLINE float minf(float a, float b) { __asm__("fmin.s %0, %1, %2" : "=f"(a) : "f"(a), "f"(b)); return a; }
#else
INLINE float maxf(float a, float b) { return a > b ? a : b; }
INLINE float minf(float a, float b) { return a < b ? a : b; }
#endif
INLINE float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
INLINE float smooth(float a, float b, float x) { x = clampf((x - a) / (b - a), 0, 1); return x * x * (3 - 2 * x); }
INLINE float mixf(float a, float b, float t) { return a + (b - a) * t; }
INLINE uint32_t hash(uint32_t a) { a ^= a >> 16; a *= 0x7feb352d; a ^= a >> 15; a *= 0x846ca68b; a ^= a >> 16; return a; }
INLINE uint32_t hash3(int a, int b, int c) { return hash((uint32_t)a * 73856093u ^ hash((uint32_t)b * 19349663u ^ hash((uint32_t)c * 83492791u + 7))); }
INLINE float unit(uint32_t h) { return (float)(int)(h & 0xffffff) * (1 / 16777216.0f); }
INLINE void sincos_fast(float a, float* s, float* c) {  // any angle; within 0.0002. newlib's own take long for large angles
    float n = a * 0.15915494f; n -= (float)(int)(n + (n < 0 ? -.5f : .5f)); a = n * 6.2831853f;
    float x = a > 1.5707963f ? 3.1415927f - a : a < -1.5707963f ? -3.1415927f - a : a, x2 = x * x;
    *s = x * (1 + x2 * (-.16666667f + x2 * (.0083333f - x2 * .000195f)));
    float k = 1 + x2 * (-.5f + x2 * (.04166667f + x2 * (-.00138889f + x2 * .0000245f))); *c = x == a ? k : -k;
}
INLINE uint16_t add565(uint16_t a, uint16_t b) {  // stops at white
    uint32_t s = (uint32_t)a + b, x = (a ^ b ^ s) & 0x10820; s -= x; x -= x >> 5;
    return s | x;
}
INLINE uint16_t mix565(uint32_t a, uint32_t b, uint32_t k) {   // k: 0 (all a) to 32 (all b). Red and blue go together: with 5 bits of k their rests stay apart
    return (((a & 0xf81f) * (32 - k) + (b & 0xf81f) * k) >> 5 & 0xf81f) | (((a & 0x07e0) * (32 - k) + (b & 0x07e0) * k) >> 5 & 0x07e0);
}
extern uint8_t curve[1025];     // light, 0 to 2, to the screen's 0 to 255
INLINE uint16_t tone(float r, float g, float b) {
    int R = curve[(int)(clampf(r, 0, 1.999f) * 512)], G = curve[(int)(clampf(g, 0, 1.999f) * 512)], B = curve[(int)(clampf(b, 0, 1.999f) * 512)];
    return R >> 3 << 11 | G >> 2 << 5 | B >> 3;
}
