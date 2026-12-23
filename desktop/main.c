// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
// The badge's own code on a PC.
// light FPS out.raw [FROM TO]: the film's pictures, raw rgb565le, 400x240, without the words.
// light large FPS out.raw [FROM TO]: 800x480, as the panel shows them: scaled, with the words over them. "-": to stdout.
// light wav out.wav: the music, as the badge plays it.
// light type out.raw: pages that show the words' typeface, 800x480 each.
#include <pthread.h>
#include <stdio.h>
#include <time.h>
#include "../src/demo.h"
#include "../src/rate2.h"
#include "../src/words.h"
void* plat_big(size_t n) { return calloc(1, n); }
void* plat_fast(size_t n) { return calloc(1, n); }
int64_t plat_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000ll + t.tv_nsec / 1000; }
static void* other(void* f) { ((void (*)(int))f)(1); return NULL; }
void plat_both(void (*f)(int)) { pthread_t p; pthread_create(&p, NULL, other, (void*)f); f(0); pthread_join(p, NULL); }
static int wav(const char* name) {       // as the badge: made at 22050 Hz in pieces of 512, then twice the rate
    enum { LOW = 22050, EDGE = 8 }; const uint32_t n = (uint32_t)(T_END * LOW), bytes = n * 2 * 4; FILE* f = fopen(name, "wb"); int16_t* song = calloc((n + 2 * EDGE) * 2, 2); if (!f || !song) return 1;
    const uint32_t h[11] = {0x46464952, 36 + bytes, 0x45564157, 0x20746d66, 16, 2 << 16 | 1, 2 * LOW, 2 * LOW * 4, 16 << 16 | 4, 0x61746164, bytes}; fwrite(h, 4, 11, f);
    synth_start(LOW, 0); for (uint32_t i = 0; i < n; i += 512) synth_fill(song + (EDGE + i) * 2, n - i < 512 ? (int)(n - i) : 512);
    static int16_t b[1024 * 4]; for (uint32_t i = 0; i < n; i += 1024) { const int k = n - i < 1024 ? (int)(n - i) : 1024; rate2(song + (EDGE + i) * 2, b, k); fwrite(b, 4, (size_t)k * 2, f); }
    free(song); return fclose(f);
}
// The panel's picture: w x h of p (lines W apart) scaled to 800x480 with a blend between pixels, as the PPA does it.
static void scale_up(const uint16_t* p, int w, int h, uint16_t* out) {
    for (int y = 0; y < PANEL_H; y++) {
        const float fy = maxf(((float)y + .5f) * (float)h / PANEL_H - .5f, 0); const int y0 = (int)fy, y1 = y0 + 1 < h ? y0 + 1 : y0, ky = (int)((fy - (float)y0) * 256);
        for (int x = 0; x < PANEL_W; x++) {
            const float fx = maxf(((float)x + .5f) * (float)w / PANEL_W - .5f, 0); const int x0 = (int)fx, x1 = x0 + 1 < w ? x0 + 1 : x0, kx = (int)((fx - (float)x0) * 256);
            const uint16_t a = p[y0 * W + x0], b = p[y0 * W + x1], c = p[y1 * W + x0], d = p[y1 * W + x1]; uint16_t o = 0;
            static const int sh[3] = {11, 5, 0}, mask[3] = {31, 63, 31};
            for (int i = 0; i < 3; i++) { const int A = a >> sh[i] & mask[i], B = b >> sh[i] & mask[i], C = c >> sh[i] & mask[i], D = d >> sh[i] & mask[i], top = A * 256 + (B - A) * kx, bot = C * 256 + (D - C) * kx; o |= (uint16_t)((top * 256 + (bot - top) * ky + 32768) >> 16 << sh[i]); }
            out[y * PANEL_W + x] = o;
        }
    }
}
static uint16_t panel[PANEL_W * PANEL_H];
// The typeface on pages: for the eye of who changes a letter in src/words.c.
static void page(FILE* f, int back, const word_t* w, int n) {
    for (int y = 0; y < PANEL_H; y++) for (int x = 0; x < PANEL_W; x++) panel[y * PANEL_W + x] = back == 0 ? 0 : back == 1 ? tone(.02f + .5f * (float)y / PANEL_H, .05f + .25f * (float)y / PANEL_H, .16f + .1f * (float)x / PANEL_W) : tone(1.5f, 1.1f - .5f * (float)y / PANEL_H, .5f);
    for (int i = 0; i < n; i += WORDS) { frame_t fr = {0}; fr.nwords = n - i < WORDS ? n - i : WORDS; memcpy(fr.words, w + i, sizeof(word_t) * (size_t)fr.nwords); words_draw(panel, &fr); }
    fwrite(panel, 2, PANEL_W * PANEL_H, f);
}
static int type(const char* name) {
    FILE* f = fopen(name, "wb"); if (!f || !words_init()) return 1;
    for (int i = 0; i < 1025; i++) { float v = (float)i / 512.0f; v = v / (1 + .28f * v) * 1.15f; curve[i] = (uint8_t)(255 * powf(clampf(v, 0, 1), .62f) + .5f); }
    static const char pan[] = "THE QUICK BROWN FOX JUMPS OVER THE LAZY DOG", mix[] = "Anne Jan Brouwer & the badge: 30.4 pictures a second", low[] = "the quick brown fox jumps over the lazy dog 0123456789";
    const word_t caps[] = {
        {"ABCDEFGHIJKLM", 400, 16, 64, 255, ALIGN_MID, 255, 0, 0xffffff}, {"NOPQRSTUVWXYZ", 400, 106, 64, 255, ALIGN_MID, 255, 0, 0xffffff},
        {"0123456789", 400, 196, 64, 255, ALIGN_MID, 255, 0, 0xffffff}, {".,:-+/&'!?()=_", 400, 286, 64, 255, ALIGN_MID, 255, 16, 0xffffff},
        {"FIRST LIGHT", 400, 386, 64, 255, ALIGN_MID, 255, 80, 0xffe0a0}};
    page(f, 0, caps, 5);
    const word_t sizes[] = {
        {pan, 400, 12, 40, 255, ALIGN_MID, 255, 0, 0xffffff}, {pan, 400, 66, 32, 255, ALIGN_MID, 255, 0, 0xffffff}, {pan, 400, 110, 24, 255, ALIGN_MID, 255, 0, 0xffffff},
        {pan, 400, 146, 20, 255, ALIGN_MID, 255, 0, 0xffffff}, {pan, 400, 176, 16, 255, ALIGN_MID, 255, 0, 0xffffff}, {pan, 400, 202, 16, 255, ALIGN_MID, 255, 40, 0xffffff}, {pan, 400, 228, 12, 255, ALIGN_MID, 255, 40, 0xffffff},
        {mix, 20, 262, 32, 255, ALIGN_LEFT, 255, 0, 0xffffff}, {mix, 20, 306, 24, 255, ALIGN_LEFT, 255, 0, 0xffe0a0}, {mix, 20, 340, 16, 255, ALIGN_LEFT, 255, 0, 0xffffff}, {mix, 780, 366, 16, 160, ALIGN_RIGHT, 255, 30, 0xffffff},
        {low, 20, 392, 20, 255, ALIGN_LEFT, 255, 0, 0xffffff}, {"0123456789 .,:-+/&'!?()= 152 S 30.2 498 KB", 20, 424, 20, 255, ALIGN_LEFT, 255, 0, 0xffffff}, {"TWO CORES, NO GPU, NO DATA: EVERY PIXEL AND EVERY SAMPLE", 20, 454, 16, 255, ALIGN_LEFT, 255, 30, 0xa0c8ff}};
    page(f, 0, sizes, 14); page(f, 1, sizes, 14); page(f, 2, sizes, 14);
    const word_t fit[] = {
        {"HAMBURGEFONTSIV", 400, 16, 56, 255, ALIGN_MID, 255, 0, 0xffffff}, {"AVATAR WAVE TYPOGRAPHY", 400, 96, 48, 255, ALIGN_MID, 255, 0, 0xffffff},
        {"LT LY TA VA AT KO RA FA PA TJ OO HH HO", 400, 166, 40, 255, ALIGN_MID, 255, 0, 0xffffff}, {"HAMBURGEFONTSIV AVATAR WAVE", 400, 226, 24, 255, ALIGN_MID, 255, 0, 0xffffff},
        {"MINIMUM ILLUMINATION 1011 0080", 400, 266, 24, 255, ALIGN_MID, 255, 0, 0xffffff}, {"HAMBURGEFONTSIV AVATAR WAVE MINIMUM", 400, 306, 16, 255, ALIGN_MID, 255, 0, 0xffffff},
        {"FIRST LIGHT", 400, 340, 48, 255, ALIGN_MID, 255, 140, 0xffffff}, {"A FILM FOR A BADGE", 400, 410, 16, 255, ALIGN_MID, 255, 120, 0xffffff}, {"__________", 400, 440, 16, 90, ALIGN_MID, 255, 0, 0xffffff}, {"______", 400, 440, 16, 255, ALIGN_MID, 255, 0, 0xffffff}};
    page(f, 1, fit, 10);
    const word_t write[] = {
        {"FIRST LIGHT", 400, 20, 64, 255, ALIGN_MID, 30, 80, 0xffffff}, {"FIRST LIGHT", 400, 110, 64, 255, ALIGN_MID, 90, 80, 0xffffff}, {"FIRST LIGHT", 400, 200, 64, 255, ALIGN_MID, 150, 80, 0xffffff},
        {"FIRST LIGHT", 400, 290, 64, 255, ALIGN_MID, 215, 80, 0xffffff}, {"FIRST LIGHT", 400, 380, 64, 128, ALIGN_MID, 255, 80, 0xffffff}};
    page(f, 0, write, 5);
    return fclose(f);
}
int main(int n, char** a) {
    if (n == 3 && !strcmp(a[1], "wav")) return wav(a[2]);
    if (n == 3 && !strcmp(a[1], "type")) return type(a[2]);
    const bool large = n > 1 && !strcmp(a[1], "large"); if (large) { a++; n--; }
    if (n < 3) return 1;
    int64_t us = plat_us(); if (!demo_init() || !words_init()) return 1;
    { int w[5]; for (int k = 0; demo_ways(k, w); k++) fprintf(stderr, "%s %d:%d,%d,%d,%d,%d", k % 5 ? "" : k ? "\nways" : "ways", k, w[0], w[1], w[2], w[3], w[4]); fprintf(stderr, "\n"); }      // five shots a line, as the badge's log has them
    fprintf(stderr, "ready in %.0f ms here\n", (double)(plat_us() - us) / 1e3);
    const float fps = (float)atof(a[1]), from = n > 4 ? (float)atof(a[3]) : 0, to = n > 4 ? (float)atof(a[4]) : T_END; FILE* f = strcmp(a[2], "-") ? fopen(a[2], "wb") : stdout; static uint16_t p[W * H]; int k = 0; us = 0; stats_t sum = {0}; frame_t fr;
    if (!f) return 1;
    for (int i = (int)(from * fps); (float)i / fps < to; i++) {
        if (fps < 12) demo_frame(p, (float)i / fps - 1 / 30.0f, &fr);     // a sheet: the glow comes from the picture before, so make the one 1/30 s before first
        int64_t b = plat_us(); demo_frame(p, (float)i / fps, &fr); us += plat_us() - b; k++;
        if (large) { scale_up(p, fr.w, fr.h, panel); words_draw(panel, &fr); fwrite(panel, 2, PANEL_W * PANEL_H, f); } else fwrite(p, 2, W * H, f);
        sum.sky += stats.sky; sum.land += stats.land; sum.space += stats.space; sum.obj += stats.obj; sum.glow += stats.glow;
    }
    if (f != stdout) fclose(f); else fflush(f);
    fprintf(stderr, "%d pictures, %.2f ms each here (sky %.2f, land %.2f, space %.2f, things %.2f, glow %.2f)\n", k, (double)us / 1e3 / k, sum.sky / 1e3 / k, sum.land / 1e3 / k, sum.space / 1e3 / k, sum.obj / 1e3 / k, sum.glow / 1e3 / k); return 0;
}
