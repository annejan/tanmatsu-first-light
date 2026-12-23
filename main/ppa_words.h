// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// The film's words on the badge's panel (src/words.h): the PPA blends each word's alpha picture onto the
// panel, after the present task has scaled the film's picture into it. See ppa_words.c.
#pragma once
#include <stddef.h>
#include "../src/words.h"

bool ppa_words_init(void);
// The words that go with `picture` (one of three picture buffers): call it before the picture is offered
// to the panel, also with n 0 for a picture without words. Makes the words' pictures (words_items()).
void ppa_words_set(const uint16_t* picture, const word_t* w, int n);
// For tpk_display_set_overlay(): runs on the present task.
void ppa_words_draw(const uint16_t* picture, uint16_t* panel, size_t pw, size_t ph, int rotation, void* ctx);
// Since the last call: the time the blends took (on the present task), how many there were, how many
// failed, and the time it took to make the words' pictures (in ppa_words_set(), on the caller's task).
void ppa_words_take_stats(uint32_t* us, uint32_t* items, uint32_t* failed, uint32_t* making);
// Logs what blends of some sizes cost (autorun.txt with a fourth word "bench").
void ppa_words_bench(void);
