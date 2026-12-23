// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// The film's words (frame_t.words), drawn on the panel's own 800x480 over the scaled picture. The letters
// are strokes made by code: see words.c. The rest of the program gets an alpha picture of each word and
// where it goes: the badge lets the PPA blend them (main/ppa_words.c), a PC does it with words_draw().
#pragma once
#include "demo.h"
#define PANEL_W 800
#define PANEL_H 480
#define WORDS_ITEMS WORDS
#define WORD_PLAIN 0x1000000u    // in a word's rgb: no shade under it (it stands on a dark picture: its blend then costs less)

// One word on the panel: a picture iw x ih, and the part w x h from ox, oy of it that goes to x, y of the
// panel (all of that part is on the panel). The picture is kept column by column and each column from the
// bottom up: pixel x, y is number x * ih + (ih - 1 - y). That is the order of the badge's panel (it stands
// a quarter turn), so the PPA blends it as it is. argb: the ink over its shade, 0xAARRGGBB a pixel. When
// argb is NULL the word has no shade: a8 is its alpha, a byte a pixel, in the colour rgb.
// On the badge a blend costs about 60 + 0.5 * w + 0.016 * w * h microseconds for a8 and
// 60 + 0.5 * w + 0.023 * w * h for argb (w, h: the part's size; measured, main/ppa_words.c).
typedef struct {
    const uint8_t* a8; const uint32_t* argb; uint16_t iw, ih;
    int16_t x, y; uint16_t w, h, ox, oy;
    uint8_t alpha; uint32_t rgb;
} words_item_t;

bool words_init(void);                                      // once; takes 1.5 MB with plat_big()
// The pictures for these words: makes or draws on what is missing, and gives what to blend, in order. A
// word with reveal under 255 is drawn on a little more each time, so reveal must grow while a word shows
// (going back costs a new drawing of the whole word). A word's size, spread and colour should stay as
// they are while it shows: another size or spread is another picture. Not for two tasks at the same time.
int  words_items(const word_t* w, int n, words_item_t* out, int most);
// How much may be drawn in one call of words_items(), in pixels worked on. What does not fit comes in the
// next calls: a large word that shows at once then writes itself in a few pictures. 0: no limit (a PC).
void words_budget(int pixels);
// Make a word's picture now, all of it, whatever it costs: at the start, for a title that must be there at once.
void words_warm(const char* s, int size, int spread, uint32_t rgb);
int  words_width(const char* s, int size, int spread);      // of the ink, in panel pixels
void words_draw(uint16_t* panel, const frame_t* f);         // blends the frame's words into an 800x480 picture
