// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// Twice the sample rate: each sample stays, and one new sample comes between two. The new one is a sum
// of the four samples before it and the four after it (a half-band filter of 15 taps; every second tap
// of such a filter is 0, and the middle one is 1). It keeps the sound flat to 8 kHz, is 3 dB down at
// 10 kHz, and the mirror of the sound above 11 kHz is 30 dB down from 14 kHz on. A straight line between
// two samples would lose 3 dB at 8 kHz already and leave the mirror only 10 dB down.
// All of it comes out 0.8 dB softer than it went in: the song's loudest places are flat (its limiter), and
// a new sample between two samples of such a place comes out up to 11 % higher than they are (measured on
// the whole song: 1.087 at the most, for a song that goes to 0.977). So nothing is cut off.
#include "rate2.h"
#include "demo.h"
HOT void rate2(const int16_t* in, int16_t* out, int frames) {
    for (int i = 0; i < frames; i++, in += 2, out += 4) for (int c = 0; c < 2; c++) {
        // the taps 20427, -5478, 2041 and -606 add up to 1/2 a side (32768 in all); here they are 0.912 times that
        int v = (18629 * (in[c] + in[c + 2]) - 4996 * (in[c - 2] + in[c + 4]) + 1861 * (in[c - 4] + in[c + 6]) - 553 * (in[c - 6] + in[c + 8]) + 16384) >> 15;
        out[c] = (int16_t)((in[c] * 29884 + 16384) >> 15); out[c + 2] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
}
