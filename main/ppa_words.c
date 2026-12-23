// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// The film's words on the panel, the way of Nurd and New's main/ppa_overlay.c: tpk_display calls
// ppa_words_draw() after it has scaled a picture into the panel's framebuffer, and each word is one PPA
// blend there, at the panel's own 800x480: a picture in colours with its own alpha (the ink over its
// shade), or for a word without a shade an alpha picture (a byte a pixel) in one colour, "over" the
// RGB565 framebuffer, in place. The words' pictures are kept in the panel's own order (the panel stands a
// quarter turn: 270 degrees), so nothing is turned or copied. The CPU only fills in a list.
// What a blend costs, measured on the badge (ppa_words_bench(), a part w x h of the panel, microseconds):
// alpha only 700x96: 1432, 350x96: 751, 700x32: 761, 700x16: 566, 120x32: 201, 16x96: 116; in colours
// 700x96: 2015, 350x96: 1042, 700x32: 858, 700x16: 614, 120x32: 221, 16x96: 128. So about 85 for the call,
// 0.4 for each pixel of width (the driver writes whole lines of the panel back from the cache: 480 pixels
// for each pixel of a word's width), and 0.016 (alpha) or 0.024 (colours) for each pixel.
// Each of the three picture buffers has its own list: the words that were made with a picture are drawn
// with that picture.
#include "ppa_words.h"
#include "driver/ppa.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"

#define SLOTS 3
static const char* TAG = "words";
static ppa_client_handle_t client;
static struct { const uint16_t* owner; int n; words_item_t it[WORDS_ITEMS]; } slot[SLOTS];
static volatile uint32_t busy_us, drawn, failures, making_us;

bool ppa_words_init(void) {
    const ppa_client_config_t c = {.oper_type = PPA_OPERATION_BLEND};
    if (!words_init() || ppa_register_client(&c, &client) != ESP_OK) { ESP_LOGE(TAG, "No memory or no PPA: no words"); client = NULL; return false; }
    return true;
}
void ppa_words_set(const uint16_t* picture, const word_t* w, int n) {
    if (!client) return;
    for (int i = 0; i < SLOTS; i++) if (slot[i].owner == picture || !slot[i].owner) { const int64_t t0 = esp_timer_get_time(); slot[i].owner = picture; slot[i].n = n > 0 ? words_items(w, n, slot[i].it, WORDS_ITEMS) : 0; if (n > 0) making_us += (uint32_t)(esp_timer_get_time() - t0); return; }
}
void ppa_words_draw(const uint16_t* picture, uint16_t* panel, size_t pw, size_t ph, int rotation, void* ctx) {
    (void)ctx; int s = 0; while (s < SLOTS && slot[s].owner != picture) s++;
    if (s == SLOTS || !slot[s].n || !client) return;
    const int64_t t0 = esp_timer_get_time();
    for (const words_item_t* q = slot[s].it; q < slot[s].it + slot[s].n; q++) {
        // The Tanmatsu's quarter turn: x, y of the landscape picture is at PANEL_H - 1 - y, x of the panel
        const uint32_t px = (uint32_t)(PANEL_H - (q->y + q->h)), py = (uint32_t)q->x, bw = q->h, bh = q->w;
        if (rotation != 270 || !q->alpha || px + bw > pw || py + bh > ph) { failures++; continue; }
        ppa_blend_oper_config_t b = {
            .in_bg = {.buffer = panel, .pic_w = pw, .pic_h = ph, .block_w = bw, .block_h = bh, .block_offset_x = px, .block_offset_y = py, .blend_cm = PPA_BLEND_COLOR_MODE_RGB565},
            .in_fg = {.buffer = q->argb ? (const void*)q->argb : (const void*)q->a8, .pic_w = q->ih, .pic_h = q->iw, .block_w = bw, .block_h = bh, .block_offset_x = (uint32_t)(q->ih - (q->oy + q->h)), .block_offset_y = q->ox, .blend_cm = q->argb ? PPA_BLEND_COLOR_MODE_ARGB8888 : PPA_BLEND_COLOR_MODE_A8},
            .out = {.buffer = panel, .buffer_size = (pw * ph * 2 + 127) & ~(size_t)127, .pic_w = pw, .pic_h = ph, .block_offset_x = px, .block_offset_y = py, .blend_cm = PPA_BLEND_COLOR_MODE_RGB565},
            .fg_fix_rgb_val = {.r = q->rgb >> 16 & 255, .g = q->rgb >> 8 & 255, .b = q->rgb & 255},
            .mode = PPA_TRANS_MODE_BLOCKING,
        };
        if (q->alpha < 255) { b.fg_alpha_update_mode = PPA_ALPHA_SCALE; b.fg_alpha_scale_ratio = (float)q->alpha / 256.0f; }
        if (ppa_do_blend(client, &b) == ESP_OK) drawn++; else failures++;
    }
    busy_us += (uint32_t)(esp_timer_get_time() - t0);
}
void ppa_words_take_stats(uint32_t* us, uint32_t* items, uint32_t* failed, uint32_t* making) { *us = busy_us; *items = drawn; *failed = failures; *making = making_us; busy_us = 0; drawn = 0; failures = 0; making_us = 0; }

// What a blend costs, by its size: for the notes. Landscape w x h on a panel of its own. argb: the same with a picture in colours.
void ppa_words_bench(void) {
    static const uint16_t shapes[][2] = {{700, 96}, {350, 96}, {700, 32}, {700, 16}, {120, 32}, {16, 96}};
    uint16_t* panel = heap_caps_aligned_calloc(128, 1, PANEL_W * PANEL_H * 2, MALLOC_CAP_SPIRAM); uint8_t* fg = heap_caps_aligned_calloc(128, 1, 700 * 96 * 4, MALLOC_CAP_SPIRAM);
    if (!panel || !fg || !client) return;
    for (int argb = 0; argb < 2; argb++) for (unsigned i = 0; i < sizeof shapes / sizeof shapes[0]; i++) {
        const uint32_t w = shapes[i][0], h = shapes[i][1]; int64_t t0 = esp_timer_get_time(); int ok = 0;
        for (int k = 0; k < 20; k++) {
            ppa_blend_oper_config_t b = {
                .in_bg = {.buffer = panel, .pic_w = PANEL_H, .pic_h = PANEL_W, .block_w = h, .block_h = w, .block_offset_x = 100, .block_offset_y = 50, .blend_cm = PPA_BLEND_COLOR_MODE_RGB565},
                .in_fg = {.buffer = fg, .pic_w = h, .pic_h = w, .block_w = h, .block_h = w, .blend_cm = argb ? PPA_BLEND_COLOR_MODE_ARGB8888 : PPA_BLEND_COLOR_MODE_A8},
                .out = {.buffer = panel, .buffer_size = PANEL_W * PANEL_H * 2, .pic_w = PANEL_H, .pic_h = PANEL_W, .block_offset_x = 100, .block_offset_y = 50, .blend_cm = PPA_BLEND_COLOR_MODE_RGB565},
                .fg_fix_rgb_val = {.r = 255, .g = 255, .b = 255}, .fg_alpha_update_mode = PPA_ALPHA_SCALE, .fg_alpha_scale_ratio = .5f, .mode = PPA_TRANS_MODE_BLOCKING};
            ok += ppa_do_blend(client, &b) == ESP_OK;
        }
        ESP_LOGI(TAG, "BENCH blend %s %ux%u: %d us each, %d of 20 worked", argb ? "argb" : "a8", (unsigned)w, (unsigned)h, (int)((esp_timer_get_time() - t0) / 20), ok);
    }
    heap_caps_free(panel); heap_caps_free(fg);
}
