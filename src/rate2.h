// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// The music is made at 22050 Hz and played at 44100 Hz: rate2() makes the samples between. The badge and
// the PC use the same code, so `light wav` gives what the badge plays.
#pragma once
#include <stdint.h>
#define RATE2_BEFORE 3      // frames it reads before `in`
#define RATE2_AFTER 4       // frames it reads after in's last
// in: `frames` stereo frames, with RATE2_BEFORE more before them and RATE2_AFTER after. out: 2 * frames.
void rate2(const int16_t* in, int16_t* out, int frames);
