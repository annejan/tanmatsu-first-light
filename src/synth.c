// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// The music of First Light: a song of 76 bars at 120 beats a minute, and the synthesizer that plays it.
// All of it is code: no samples. The song is a function of the place in it: seq() says what starts at
// each 32nd note, and automate() says how each sound is set there. The pictures ask the same seq()
// (song_at()), so they move with the sound. The sound is made in blocks of 32 samples that start at a
// 32nd note: so every hit is on its sample, and the caller's own block size does not change a sample.
//
// The sounds: a kick (a sine that falls to 49 Hz, pushed into a soft clip, and on top of it a knock that
// falls from 900 to 300 Hz after a click: the part of it that the badge's small speaker plays), a bass
// (three saws an octave apart through a low-pass with its own envelope, then a soft clip: the upper two
// carry its line on that speaker), pads and the lead's wide layer (five notes of four detuned saws, two
// left and two right), a lead (three saws through a low-pass), a plucked arpeggio, bells (four sines
// that die, tuned as a glockenspiel's bar), noise for the hats, the clap, the snare, the crashes, the
// swells and the risers, and a boom. An echo of three 16ths goes from left to right and back; a reverb
// of four delay lines that feed each other makes the room: both run at half the rate. The kick ducks
// the pads. A slow limiter and a soft clip keep the sum under full scale.
// Saws are made from a parabola's difference (DPW): that keeps their overtones from folding back.
//
// The key: B minor in the night, D major (the same notes) from the sunrise on.
//
//   bars   chords, one a bar unless said                                   what plays
//    0- 7  B (drone: B1 F#3 B3 F#4)                                        drone, air, far bells: F#5 . A5 . B5 . A5 F#5 | F#5 A5 D6 . B5 . A5; from 4 a slow arpeggio
//    8-15  Gmaj9 . | D/F# . | Em9 . | F#sus4 | F#                          the hit, pads, a slow arpeggio; from 13 a riser, a roll
//   16-23  Bm . | G . | Em . | F#sus4 | F#                                 kick, off-beat bass, hats, the arpeggio; the filter opens
//   24-31  Bm | G | D | A | Bm | G | Em | F#sus4 F#                        clap, rolling bass, the tune on a soft lead
//   32-39  the same; bar 39: no drums, a sweep down                        the tune, brighter, with its lower octave beside it
//   40-47  Gmaj7 | D/F# | Em7 | A | Bm7 | G | Asus4 | A7                   no drums; the tune at half speed on the bell; from 44 the build
//   48-55  D | A/C# | Bm | G | D/F# | G | Asus4 | A                        the drop: everything, the tune in the major
//   56-63  the same                                                        the tune with a higher answer; a ride
//   64-71  the same                                                        the drums thin out; the tune on the bell
//   72-75  Dadd9                                                           the last chord
//
// The tune (16 steps a bar; "F#5:3" is three 16ths long). Its cell: two dotted eighths up to a long note,
// then two eighths down. Bars 1, 3 and 5 share it; bar 7 turns it over from the top.
//   night (24-39):  F#5:3 A5:3 B5:6 A5:2 F#5:2 | E5:8 D5:4 E5:4  | F#5:3 A5:3 D6:6 B5:2 A5:2 | B5:8 A5:4 E5:4 |
//                   F#5:3 A5:3 B5:6 A5:2 F#5:2 | E5:8 A5:4 B5:2 D6:2 | F#6:3 E6:3 D6:6 B5:2 A5:2 | B5:8 A#5:8 |
//   drop (48-55):   as the night, but bar 2 is E5:8 C#5:4 E5:4, bar 4 is B5:8 A5:4 G5:4, and bar 8 is C#6:8 E6:8
//   answer (60-63): A5:3 D6:3 E6:6 D6:2 A5:2 | B5:8 D6:4 E6:2 F#6:2 | A6:3 F#6:3 E6:6 D6:4 | C#6:8 ; then D6 at bar 64
//   The same notes are a minor tune over Bm G D A and a major one over D A/C# Bm G: only the chords change.
//
// The bass: the chord's root (B1 G1 D2 A1 E2 F#1, C#2 under A/C#). Bars 16-23: on the off-beats. From 24:
// the three 16ths after each kick (root, root, octave), the fifth and a step to the next root at the bar's end.
#include "demo.h"
#define BARS 76
#define BLK 32                  // samples between two looks at the envelopes
#define MAXRATE 48000

// ---------------------------------------------------------------- the song
enum { E1 = 28, Fs1 = 30, G1, Gs1, A1, As1, B1, C2, Cs2, D2, Ds2, E2, F2, Fs2, G2, Gs2, A2, As2, B2, C3, Cs3, D3, Ds3, E3, F3, Fs3, G3, Gs3, A3, As3, B3,
       C4, Cs4, D4, Ds4, E4, F4, Fs4, G4, Gs4, A4, As4, B4, C5, Cs5, D5, Ds5, E5, F5, Fs5, G5, Gs5, A5, As5, B5, C6, Cs6, D6, Ds6, E6, F6, Fs6, G6, Gs6, A6, As6, B6, C7, Cs7, D7 };
typedef struct { uint8_t n[4], bass; } chord_t;       // the pads' four notes, and the bass
enum { DRONE, GM9, DF, EM9, FSUS, FS, BM, GG, DD, AA, EM, GM7, EM7, BM7, ASUS, A7, D1, ACS, BM1, GG1, DF1, AA1, DADD9 };
static const chord_t chords[] = {
    [DRONE] = {{B1, Fs3, B3, Fs4}, B1}, [GM9] = {{B3, D4, Fs4, A4}, G1}, [DF] = {{A3, D4, Fs4, A4}, Fs1}, [EM9] = {{G3, B3, D4, Fs4}, E1}, [FSUS] = {{Fs3, B3, Cs4, Fs4}, Fs1}, [FS] = {{Fs3, As3, Cs4, Fs4}, Fs1},
    [BM] = {{Fs3, B3, D4, Fs4}, B1}, [GG] = {{G3, B3, D4, G4}, G1}, [DD] = {{Fs3, A3, D4, Fs4}, D2}, [AA] = {{E3, A3, Cs4, E4}, A1}, [EM] = {{G3, B3, E4, G4}, E2},
    [GM7] = {{G3, B3, D4, Fs4}, G1}, [EM7] = {{E3, G3, B3, D4}, E2}, [BM7] = {{Fs3, A3, B3, D4}, B1}, [ASUS] = {{A3, D4, E4, A4}, A1}, [A7] = {{A3, Cs4, E4, G4}, A1},
    [D1] = {{D4, Fs4, A4, D5}, D2}, [ACS] = {{Cs4, E4, A4, Cs5}, Cs2}, [BM1] = {{B3, D4, Fs4, B4}, B1}, [GG1] = {{B3, D4, G4, B4}, G1}, [DF1] = {{A3, D4, Fs4, A4}, Fs1}, [AA1] = {{Cs4, E4, A4, Cs5}, A1},
    [DADD9] = {{D3, A3, Fs4, E5}, D2},
};
static const uint8_t bar_chord[BARS] = {
    DRONE, DRONE, DRONE, DRONE, DRONE, DRONE, DRONE, DRONE, GM9, GM9, DF, DF, EM9, EM9, FSUS, FS, BM, BM, GG, GG, EM, EM, FSUS, FS,
    BM, GG, DD, AA, BM, GG, EM, FSUS, BM, GG, DD, AA, BM, GG, EM, FSUS,        // bars 31 and 39: F# from the middle on
    GM7, DF, EM7, AA, BM7, GG, ASUS, A7, D1, ACS, BM1, GG1, DF1, GG1, ASUS, AA1, D1, ACS, BM1, GG1, DF1, GG1, ASUS, AA1, D1, ACS, BM1, GG1, DF1, GG1, ASUS, AA1,
    DADD9, DADD9, DADD9, DADD9,
};
static int chord_id(int bar, int st) { bar = bar < 0 ? 0 : bar >= BARS ? BARS - 1 : bar; return (bar == 31 || bar == 39) && st >= 8 ? FS : bar_chord[bar]; }

typedef struct { uint8_t at, len, note; } tn_t;       // at and len in 16ths; a list ends with len 0
#define X {0, 0, 0}
static const tn_t T1[] = {{0, 3, Fs5}, {3, 3, A5}, {6, 6, B5}, {12, 2, A5}, {14, 2, Fs5}, X}, T2n[] = {{0, 8, E5}, {8, 4, D5}, {12, 4, E5}, X}, T2d[] = {{0, 8, E5}, {8, 4, Cs5}, {12, 4, E5}, X},
    T3[] = {{0, 3, Fs5}, {3, 3, A5}, {6, 6, D6}, {12, 2, B5}, {14, 2, A5}, X}, T4n[] = {{0, 8, B5}, {8, 4, A5}, {12, 4, E5}, X}, T4d[] = {{0, 8, B5}, {8, 4, A5}, {12, 4, G5}, X},
    T6[] = {{0, 8, E5}, {8, 4, A5}, {12, 2, B5}, {14, 2, D6}, X}, T7[] = {{0, 3, Fs6}, {3, 3, E6}, {6, 6, D6}, {12, 2, B5}, {14, 2, A5}, X}, T8n[] = {{0, 8, B5}, {8, 8, As5}, X}, T8d[] = {{0, 8, Cs6}, {8, 8, E6}, X},
    T5h[] = {{0, 3, A5}, {3, 3, D6}, {6, 6, E6}, {12, 2, D6}, {14, 2, A5}, X}, T6h[] = {{0, 8, B5}, {8, 4, D6}, {12, 2, E6}, {14, 2, Fs6}, X}, T7h[] = {{0, 3, A6}, {3, 3, Fs6}, {6, 6, E6}, {12, 4, D6}, X}, T8h[] = {{0, 8, Cs6}, X}, TEND[] = {{0, 12, D6}, X};
static const tn_t* const lead_bars[BARS] = {[24] = T1, T2n, T3, T4n, T1, T6, T7, T8n, T1, T2n, T3, T4n, T1, T6, T7, T8n, [48] = T1, T2d, T3, T4d, T1, T6, T7, T8d, T1, T2d, T3, T4d, T5h, T6h, T7h, T8h, TEND};
// the bell: far notes in the dark, a slow line over the first chords, the tune at half speed in the break, and the tune again at the end
static const tn_t I0[] = {{8, 1, Fs5}, X}, I1[] = {{8, 1, A5}, X}, I2[] = {{8, 1, B5}, X}, I3[] = {{8, 1, A5}, X}, I4[] = {{0, 1, Fs5}, X}, I5[] = {{0, 1, Fs5}, {6, 1, A5}, {12, 1, D6}, X}, I6[] = {{12, 1, B5}, X}, I7[] = {{4, 1, A5}, X}, Y74[] = {{0, 1, D6}, X},
    S10[] = {{0, 1, A5}, X}, S12[] = {{0, 1, B5}, X}, S14[] = {{0, 1, Cs6}, X}, S15[] = {{0, 1, As5}, X},
    K40[] = {{0, 1, Fs5}, {6, 1, A5}, {12, 1, B5}, X}, K41[] = {{8, 1, A5}, {12, 1, Fs5}, X}, K42[] = {{0, 1, E5}, X}, K43[] = {{0, 1, Cs5}, {8, 1, E5}, X}, K44[] = {{0, 1, Fs5}, {6, 1, A5}, {12, 1, D6}, X}, K45[] = {{8, 1, B5}, {12, 1, A5}, X},
    K46[] = {{0, 1, B5}, {4, 1, D6}, {8, 1, E6}, {12, 1, Fs6}, X}, K47[] = {{0, 1, A6}, {2, 1, E6}, {4, 1, A6}, {6, 1, E6}, {8, 1, A6}, {10, 1, E6}, {12, 1, A6}, X},
    Y69[] = {{0, 1, E5}, X}, Y70[] = {{0, 1, E6}, {8, 1, D6}, X}, Y71[] = {{0, 1, Cs6}, {8, 1, A5}, X}, Y72[] = {{0, 1, D5}, {4, 1, Fs5}, {8, 1, A5}, {12, 1, D6}, X}, Y73[] = {{0, 1, Fs6}, X};
static const tn_t* const bell_bars[BARS] = {I0, I1, I2, I3, I4, I5, I6, I7, [10] = S10, [12] = S12, [14] = S14, S15, [40] = K40, K41, K42, K43, K44, K45, K46, K47, [64] = T1, T2d, T3, T4d, T1, Y69, Y70, Y71, Y72, Y73, Y74};
static const uint8_t dark[24] = {B4, Fs5, D5, Fs5, B4, Fs5, E5, Fs5, B4, Fs5, D5, A5, B4, D5, Fs5, A5, B5, D6, Fs6, A6};      // the arpeggio before the first light: a note a beat, then a run up
static const uint8_t gliss[10] = {B4, D5, Fs5, A5, B5, D6, Fs6, A6, B6, D7};        // up the first chord in 32nds, at the first light
static const uint8_t arp_up[16] = {0, 2, 1, 3, 2, 4, 3, 5, 4, 6, 5, 7, 6, 5, 4, 2}, arp_332[16] = {4, 2, 3, 4, 2, 3, 4, 2, 5, 3, 4, 5, 3, 4, 6, 3};   // which note of the chord; from 4 on an octave up

typedef struct { uint8_t kick, clap, snare, hat, ohat, ride, crash, boom, bass, blen, lead, llen, bell, arp, avel; } ev_t;   // loudness 1 to 127, or a note; lengths in 32nds
static const tn_t* find(const tn_t* p, int st) { if (p) for (; p->len; p++) if (p->at == st) return p; return NULL; }
static bool in_scale(int n) { return 0xAD6 >> (n % 12) & 1; }        // D major and B minor
static int near(int n, int d) { n += d; return in_scale(n) ? n : n + d; }        // the scale's next note up or down
static int approach(int bar) {  // the bass's last 16th: a step from the next root, on the side it comes from
    const int c = chord_id(bar, 15), r = chords[c].bass, nx = chords[chord_id(bar + 1, 0)].bass;
    if (c == FS) return As1;
    if (nx == r) return r + 12;
    int a = near(nx, r < nx ? -1 : 1); if (a == r) a = near(nx, r < nx ? 1 : -1);
    return a;
}
static bool kick_at(int bar, int st) {
    if (st & 3) return false;
    return (bar >= 16 && bar < 39) || (bar >= 48 && bar < 66) || ((bar == 66 || bar == 67) && !(st & 7)) || (bar == 68 && !st);
}
static int snare_at(int bar, int t) {       // fills and rolls; t in 32nds
    const int st = t >> 1, on = !(t & 1);
    switch (bar) {
        case 15: return on ? 8 + st * 3 : st >= 12 ? 30 + (t - 24) * 4 : 0;
        case 23: return on && st >= 12 ? 40 + (st - 12) * 12 : 0;
        case 27: case 35: case 51: case 59: return on && st >= 14 ? 55 + (st - 14) * 30 : 0;
        case 31: case 55: return on && st >= 12 ? 55 + (st - 12) * 16 : 0;
        case 44: return on && !(st & 3) ? 40 + st : 0;
        case 45: return on && !(st & 1) ? 52 + st : 0;
        case 46: return on ? 64 + st * 2 : 0;
        case 47: return st > 12 ? 0 : st == 12 ? (on ? 127 : 0) : st < 8 ? (on ? 84 + st * 2 : 0) : 100 + (t - 16) * 3;
        case 63: return st >= 12 ? 90 + (t - 24) * 4 : on && st >= 8 ? 60 + (st - 8) * 8 : 0;
    }
    return 0;
}
// What starts at a 32nd note of the film. Nothing else decides the notes: the sound and the pictures both ask here.
static void seq(int s, ev_t* e) {
    memset(e, 0, sizeof *e); if (s < 0 || s >= BARS * 32) return;
    const int bar = s >> 5, t = s & 31, st = t >> 1; const bool on = !(t & 1), full = (bar >= 24 && bar < 39) || (bar >= 48 && bar < 64);
    const int ci = chord_id(bar, st), r = chords[ci].bass;
    e->snare = (uint8_t)snare_at(bar, t);
    if (bar == 8 && t < 10) e->bell = gliss[t];
    if (!on) return;
    if (kick_at(bar, st) || (bar == 47 && st == 12)) e->kick = bar >= 66 ? 100 : bar < 47 ? 108 : 127;
    if ((st == 4 || st == 12) && (full || bar == 64 || bar == 65 || (bar == 47 && st == 12))) e->clap = 110;
    if (full) { const int k = st & 3; if (k == 2 && bar >= 32) e->ohat = bar >= 48 ? 105 : 85; else e->hat = k == 2 ? 100 : k == 0 ? 30 : k == 3 ? 62 : 44; }
    else if (bar >= 16 && bar < 24) { if ((st & 3) == 2) e->hat = bar < 20 ? 105 : 120; else if (bar >= 20 && (st & 1)) e->hat = 45; }
    else if (bar >= 64 && bar < 70) { if ((st & 3) == 2) e->hat = bar < 68 ? 70 : 40; }
    if (bar >= 56 && bar < 64 && !(st & 3)) e->ride = 90;
    if (!st) {
        e->crash = bar == 8 ? 255 : bar == 16 ? 140 : bar == 24 || bar == 32 ? 70 : bar == 40 ? 40 : bar == 48 ? 170 : bar == 56 ? 85 : bar == 60 ? 50 : bar == 64 ? 75 : bar == 72 ? 25 : 0;
        e->boom = bar == 8 ? 96 : bar == 16 ? 100 : bar == 40 ? 60 : bar == 48 ? 127 : bar == 72 ? 45 : 0;
    }
    // the bass
    if (bar >= 8 && bar < 16) { if (!st && !(bar & 1)) { e->bass = (uint8_t)r; e->blen = 62; } }
    else if (bar >= 16 && bar < 24) { if ((st & 3) == 2) { e->bass = (uint8_t)((bar & 1) && st == 14 ? approach(bar) : r + ((bar & 1) && st == 10 ? 12 : 0)); e->blen = 3; } }
    else if (full || bar == 64 || bar == 65) { if (st & 3) { int n = r + 7; if (!in_scale(n) || ci == DF1) n = r + 8; e->bass = (uint8_t)(st == 15 ? approach(bar) : st == 14 ? n : r + ((st & 3) == 3 ? 12 : 0)); e->blen = 2; } }
    else if (bar == 39) { if (!st) { e->bass = (uint8_t)(r + 12); e->blen = 16; } }
    else if (bar >= 40 && bar < 46) { if (!st) { e->bass = (uint8_t)r; e->blen = 30; } }
    else if (bar == 46 || bar == 47) { if (!(st & 1) && !(bar == 47 && st >= 14)) { e->bass = (uint8_t)(A1 + ((st & 3) == 2 ? 12 : 0)); e->blen = 3; } }
    else if (bar == 66 || bar == 67) { if ((st & 3) == 2) { e->bass = (uint8_t)r; e->blen = 3; } }
    else if (bar >= 68 && bar < 72) { if (!st) { e->bass = (uint8_t)r; e->blen = 28; } }
    else if (bar == 72) { if (!st) { e->bass = D2; e->blen = 110; } }
    // the tune: the lead, or the bell
    const tn_t* n = find(lead_bars[bar], st); if (n) { e->lead = n->note; e->llen = (uint8_t)(n->len * 2); }
    n = find(bell_bars[bar], st); if (n) e->bell = n->note;
    // the arpeggio
    int every = 0, up = 0; const uint8_t* pat = arp_up; int k = st;
    if (bar >= 4 && bar < 7) { if (!(st & 3)) { e->arp = dark[(bar - 4) * 4 + (st >> 2)]; e->avel = (uint8_t)(50 + (bar - 4) * 16 + (st ? 0 : 12)); } }
    else if (bar == 7) { if (!(st & 1)) { e->arp = dark[12 + (st >> 1)]; e->avel = (uint8_t)(64 + st * 2); } }
    if (bar >= 8 && bar < 13) { every = 2; k = (st >> 1) + (bar & 1) * 8; }
    else if (bar >= 13 && bar < 16) { every = 1; up = bar == 15 ? 12 : 0; }
    else if (bar >= 16 && bar < 39) { every = 1; pat = arp_332; }
    else if (bar == 39 || (bar >= 40 && bar < 46) || (bar >= 64 && bar < 70)) { every = 2; k = (st >> 1) + (bar & 1) * 8; }
    else if (bar == 46 || bar == 47) { every = bar == 47 && st > 12 ? 0 : 1; up = bar == 47 ? 12 : 0; }
    else if (bar >= 48 && bar < 64) { every = 1; pat = arp_332; up = bar >= 56 ? 12 : 0; }
    if (every && !(st & (every - 1))) {
        const int p = pat[k & 15]; int n = chords[ci].n[p & 3] + 12 * (p >> 2) + 12 + up; if (n > D7) n -= 12;
        e->arp = (uint8_t)n;
        e->avel = pat == arp_332 ? (st == 0 || st == 3 || st == 6 || st == 8 || st == 11 || st == 14 ? 115 : 70) : (st & 3) ? 80 : 105;
    }
}

// What the music does at a time, for the pictures. kick, snare (the clap too), hat and bass: 1 at the hit
// (less for a soft one), gone in 0.25, 0.3, 0.12 and 0.25 s. lead: the tune's notes, on the lead or on the
// bell; it starts at 0.4 for the lowest note (D4) to 1 for the highest (A6) and is gone in 0.75 s.
// pad: 1 where a chord begins, gone in 2 s. level: how full the music is, 0 to 1.
INLINE float fall(float age, float len) { const float x = 1 - age / len; return x > 0 ? x * x : 0; }
void song_at(float t, song_t* s) {
    static const float lv[][2] = {{0, .05f}, {7, .12f}, {8, .35f}, {13, .4f}, {16, .6f}, {24, .75f}, {32, .85f}, {39, .85f}, {40, .35f}, {44, .4f}, {47.9f, .7f}, {48, 1}, {64, 1}, {66, .7f}, {68, .5f}, {72, .35f}, {75.5f, 0}, {77, 0}};
    memset(s, 0, sizeof *s); if (t < 0) return;
    if (t >= T_END) { s->bar = BARS - 1; s->step = 15; return; }
    const float p = t * (32 / BAR), tb = t * (1 / BAR); const int k = (int)p; s->bar = k >> 5; s->step = (k >> 1) & 15;
    int i = 0; while (lv[i + 1][0] <= tb) i++;
    s->level = mixf(lv[i][1], lv[i + 1][1], (tb - lv[i][0]) / (lv[i + 1][0] - lv[i][0]));
    int got = 0;
    for (int j = 0; j < 12 && got != 31; j++) {     // back through the last 0.75 s
        ev_t e; seq(k - j, &e); const float age = (p - (float)(k - j)) * (BAR / 32);
        if (!(got & 1) && e.kick) { got |= 1; s->kick = fall(age, .25f) * e.kick * (1 / 127.0f); }
        if (!(got & 2) && (e.clap || e.snare)) { got |= 2; s->snare = fall(age, .3f) * (e.clap > e.snare ? e.clap : e.snare) * (1 / 127.0f); }
        if (!(got & 4) && (e.hat || e.ohat)) { got |= 4; s->hat = fall(age, .12f) * (e.hat > e.ohat ? e.hat : e.ohat) * (1 / 127.0f); }
        if (!(got & 8) && e.bass) { got |= 8; s->bass = fall(age, .25f); }
        const int n = e.lead ? e.lead : s->bar != 8 ? e.bell : 0;
        if (!(got & 16) && n) { got |= 16; s->lead = fall(age, .75f) * (.4f + .6f * clampf((n - D4) * (1.0f / (A6 - D4)), 0, 1)); }
    }
    if (s->bar >= 8) { int h = k >> 4; const int c = chord_id(h >> 1, (h & 1) * 8); while (h > 16 && chord_id((h - 1) >> 1, ((h - 1) & 1) * 8) == c) h--; s->pad = fall((p - (float)(h * 16)) * (BAR / 32), 2); }
}

// ---------------------------------------------------------------- the synthesizer
unsigned synth_mute;            // for tests on a PC: what stays silent; 0 on the badge
enum { M_KICK = 1, M_BASS = 2, M_LEAD = 4, M_ARP = 8, M_PAD = 16, M_BELL = 32, M_PERC = 64, M_NOISE = 128, M_ECHO = 256, M_REVERB = 512, M_LIMIT = 1024 };
#define NSLOT 5                 // the chord's four notes, and the lead's wide layer (the riser's tone when no lead plays)
#define NBELL 6
#define NPART 4                 // a bell's partials
#define NAP 4                   // all-passes before the reverb
#define G_KICK .24f
#define G_KNOCK .42f
#define KICK_F(e1) (49 + 150 * (e1))                       // Hz: the kick's low part falls to 49 Hz (G1)
#define KNOCK_F(e2, e3) (310 + 620 * (e2) + 2600 * (e3))    // its knock falls from 900 to 300 Hz, after a click from 3.5 kHz
#define G_BASS .17f
#define G_LEAD .085f
#define G_LAYER .055f
#define G_ARP .15f
#define G_PAD .052f
#define G_BELL .17f
#define G_HAT .11f
#define G_CLAP .36f
#define G_SNARE .17f
#define G_RIDE .05f
#define G_CRASH .08f
#define G_BOOM .26f

typedef struct {                // how the sounds are set at a place in the song; automate() fills it in, the blocks follow it smoothly
    float pg, pc, php, pump;            // the pads: loudness, low-pass and high-pass in Hz, how deep the kick ducks them
    float lg, lc, le, lsus, loct, layg, laytr;   // the lead: loudness, filter and how far its envelope opens it, what stays of a long note, an octave on top, the wide layer and its pitch against the lead
    float ag, ac, bg, bc, be;           // the arpeggio and the bass: loudness and filter
    float rfb, rsw, rsp, rsr, rsb, es;  // the reverb: how long, and what goes in from the lead and arpeggio, the pads, the drums and the bells; the echo's share of lead and arpeggio
    float ng, nfc, nk, nlp, nbp, nhp;   // the noise that rises and falls: loudness, filter, damping, and which of the filter's three outputs
    float zg, znote;                    // the riser's tone
    float bellv;                        // how hard the bell is struck
} par_t;
#define NPAR (sizeof(par_t) / sizeof(float))
typedef struct { uint32_t p[4]; float inc, tgt, pl, pr; } slot_t;      // four saws: two left, two right; the last parabolas of each side
typedef struct { float y1[NPART], y2[NPART], c[NPART], d[NPART], a, ka; } bell_t;     // each partial: y = c * y1 - d * y2, a sine that dies; a: about how loud it still is
static struct {
    float hz, pi_r, inv32, slew, glide;         // phase steps for 1 Hz; pi / rate; 32nds a sample
    float kick_p1, kick_p2, kick_p3, kick_a, kick_b, hat_c, hat_o, ride, clap_s, clap_l, snare, snare_t, bass_f, bass_att, bass_rel;
    float lead_att, lead_rel, lead_dec, lead_fdec, lead_glide, arp_d, arp_f, crash, crash_l, boom_a, boom_p, boom_n, lim_rel, gate;
    float echo_damp, echo_hp, rev_damp, rev_hp;
    uint32_t vib; int kick_hold, clap_gap, elen, rlen[4], alen[NAP]; float rshare[4];
} K;
static int rate_;
static float note_inc[128], rn[BLK + 1];
static float *el, *er, *rl[4], *al[NAP];        // the echo's two lines, the reverb's four, and the all-passes before it
static par_t A, C;                              // where the settings go, and where they are
static struct {
    uint32_t pos, at, next; int s32;            // the sample in the film; where this 32nd began and where the next begins; the next 32nd
    int16_t out[BLK * 2]; int outn, outi;
    uint32_t k_p, k_q; int32_t k_inc, k_qinc; float k_a, k_b, k_e1, k_e2, k_e3; int k_hold, k_on;
    uint32_t b_p, b_inc; float b_c, b_pz, b_lp, b_bp, b_a, b_v, b_fe, b_dc; int b_gate;
    uint32_t l_p[3], l_vp; float l_inc, l_tgt, l_pz, l_ic1, l_ic2, l_a, l_v, l_att, l_dec, l_fe, l_env; int l_gate, l_age;
    uint32_t a_p; float a_inc, a_pz, a_ic1, a_ic2, a_a, a_v, a_fe; int a_hit;
    uint32_t nz, nzl, nzr; float h_e, h_k, h_z, c_e, c_v, c_lp, c_bp, s_e, s_t, s_z; uint32_t s_p; int c_n;
    uint32_t r_p[3]; float r_e, r_z;
    slot_t slot[NSLOT]; float f_l1, f_l2, f_lh, f_r1, f_r2, f_rh, pad_g, lay_g;
    bell_t bell[NBELL]; int bell_at;
    float n_l1, n_l2, n_r1, n_r2, cr_e, cr_k, cr_zl, cr_zr; uint32_t bo_p; float bo_a, bo_e, bo_n, bo_z;
    int e_i; float e_zl, e_zr, e_hp; int r_i[4], a_i[NAP]; float r_z4[4], r_hp; int fx_odd; float fx_pe, fx_pr, fx_ol, fx_or;
    float lim, g_out;
} S;

static float dk(float seconds, int every) { return expf(-(float)every / ((float)rate_ * seconds)); }    // what stays after `every` samples of a fall that takes `seconds` to 1/e
INLINE float sq(float x) { return x * x; }
INLINE float ramp(float x, float a, float b) { return clampf((x - a) / (b - a), 0, 1); }
INLINE float clamp1(float x) { return minf(maxf(x, -1), 1); }
INLINE float sinp(uint32_t p) { const float x = (float)(int32_t)p * (1 / 2147483648.0f), y = x * (4 - 4 * fabsf(x)); return y * (.775f + .225f * fabsf(y)); }   // a sine from the phase, within 0.001
INLINE float white(uint32_t* s) { uint32_t x = *s; x ^= x << 13; x ^= x >> 17; x ^= x << 5; *s = x; return (float)(int32_t)x * (1 / 2147483648.0f); }
INLINE float inc_of(float note) { const int i = (int)note; return mixf(note_inc[i], note_inc[i + 1], note - (float)i); }
INLINE float lp_a(float hz) { const float w = 2 * hz * K.pi_r; return 1 - 1 / (1 + w * (1 + w * (.5f + w * .16667f))); }      // a one-pole low-pass's step for a cutoff
typedef struct { float a1, a2, a3, k; } tpt_t;      // a state-variable filter that stays stable up to the top (Zavalishin, as written by Simper)
static tpt_t tpt(float hz, float k) { const float w = minf(hz * K.pi_r, 1.25f), w2 = w * w, g = w * (1 + w2 * (.33333f + w2 * (.13333f + w2 * .05397f))); tpt_t c; c.k = k; c.a1 = 1 / (1 + g * (g + k)); c.a2 = g * c.a1; c.a3 = g * c.a2; return c; }
#define TPT(c, in, ic1, ic2, v1, v2) { const float v3_ = (in) - ic2; v1 = c.a1 * ic1 + c.a2 * v3_; v2 = ic2 + c.a2 * ic1 + c.a3 * v3_; ic1 = 2 * v1 - ic1; ic2 = 2 * v2 - ic2; }   // v1: band, v2: low
static uint32_t step_pos(int k) { return (uint32_t)(((uint64_t)(uint32_t)k * (uint32_t)rate_) >> 4); }      // the sample where a 32nd begins: 16 of them a second

static void tables(int rate) {
    rate_ = rate; K.hz = 4294967296.0f / (float)rate; K.pi_r = PI / (float)rate; K.inv32 = 16.0f / (float)rate;
    for (int i = 0; i < 128; i++) note_inc[i] = 440 * powf(2, (float)(i - 69) / 12.0f) * K.hz;
    for (int i = 1; i <= BLK; i++) rn[i] = 1.0f / (float)i;
    K.slew = 1 - dk(.03f, BLK); K.glide = 1 - dk(.025f, BLK);
    K.kick_p1 = dk(.030f, BLK); K.kick_p2 = dk(.011f, BLK); K.kick_p3 = dk(.0016f, BLK); K.kick_a = dk(.048f, 1); K.kick_b = dk(.026f, 1); K.kick_hold = (int)(.016f * (float)rate / BLK);
    K.hat_c = dk(.014f, 1); K.hat_o = dk(.10f, 1); K.ride = dk(.15f, 1); K.clap_s = dk(.005f, 1); K.clap_l = dk(.07f, 1); K.clap_gap = (int)(.0095f * (float)rate / BLK); K.snare = dk(.06f, 1); K.snare_t = dk(.04f, 1);
    K.bass_f = dk(.09f, BLK); K.bass_att = 1 - dk(.0012f, BLK); K.bass_rel = 1 - dk(.008f, BLK);
    K.lead_att = 1 - dk(.003f, BLK); K.lead_rel = 1 - dk(.035f, BLK); K.lead_dec = dk(.20f, BLK); K.lead_fdec = dk(.25f, BLK); K.lead_glide = 1 - dk(.007f, BLK); K.vib = (uint32_t)(5.6f * BLK * K.hz);
    K.arp_d = dk(.10f, BLK); K.arp_f = dk(.045f, BLK); K.crash = dk(.40f, 1); K.crash_l = dk(.75f, 1);
    K.boom_a = dk(.65f, 1); K.boom_p = dk(.07f, BLK); K.boom_n = dk(.20f, 1); K.lim_rel = 1 - dk(.25f, BLK); K.gate = 1 / (.012f * (float)rate);
    K.echo_damp = lp_a(2 * 2600); K.echo_hp = lp_a(2 * 250); K.rev_damp = lp_a(2 * 3200); K.rev_hp = lp_a(2 * 180);     // the echo and the reverb run at half the rate
    static const float rs[4] = {.0411f, .0531f, .0672f, .0790f}, as[NAP] = {.0071f, .0113f, .0037f, .0053f};        // seconds
    K.elen = rate * 3 / 16; for (int i = 0; i < NAP; i++) K.alen[i] = (int)(as[i] * (float)rate * .5f) | 1;
    for (int i = 0; i < 4; i++) { K.rlen[i] = (int)(rs[i] * (float)rate * .5f) | 1; K.rshare[i] = rs[i] / rs[3]; }       // a short line comes around more often: it must lose less each time, or its tones die first and the long line's ring on
}

// How every sound is set at a 32nd note of the song. The blocks go there in about 30 ms, so a step here is not heard.
static void automate(int s) {
    const float tb = (float)s * (1 / 32.0f); const int bar = s >> 5; par_t* a = &A; memset(a, 0, sizeof *a); a->znote = C.znote;
    const bool drop = bar >= 48 && bar < 64;
    // the pads
    if (tb < 8) { const float x = ramp(tb, 6.5f, 8); a->pg = (.35f + .75f * ramp(tb, 0, 1.5f) - .12f * ramp(tb, 3.5f, 4.5f)) * (1 + .25f * x * x); a->pc = 800 + 300 * sinp((uint32_t)(tb * (4294967296.0f / 5))) + 300 * ramp(tb, 4, 6.5f) + 1600 * x * x * x; a->php = 30; }
    else if (tb < 16) { const float x = tb - 8; a->pg = .8f + .6f * sq(1 - ramp(x, 0, 2.5f)); a->pc = 2800 + 6000 * sq(1 - ramp(x, 0, 3)) + 3000 * sq(ramp(tb, 13, 16)); a->php = 90; }
    else if (tb < 24) { a->pg = .8f; a->pc = 600 * (1 + 2.6f * sq(ramp(tb, 16, 24))); a->php = 150; a->pump = .55f; }
    else if (tb < 40) { a->pg = tb < 32 ? .8f : .9f; a->pc = (2500 + 500 * ramp(tb, 31, 33)) * (1 - .85f * ramp(tb, 39, 40)); a->php = 150; a->pump = .6f; }
    else if (tb < 48) { const float x = ramp(tb, 43.5f, 47.75f); a->pg = .9f + .15f * x; a->pc = 1500 + 6000 * x * x * x; a->php = 110 + 300 * x * x; }
    else if (tb < 64) { a->pg = 1.5f; a->pc = 8500; a->php = 170; a->pump = .8f; }
    else if (tb < 72) { a->pg = .9f; a->pc = 6500 - 3500 * ramp(tb, 64, 72); a->php = 140; a->pump = .6f; }
    else { a->pg = 1 - ramp(tb, 74.6f, 75.6f); a->pc = 3000 - 900 * ramp(tb, 73.5f, 75.5f); a->php = 90; }
    // the lead
    if (bar < 32) { a->lg = 1.2f; a->lc = 1300; a->le = 2600; a->lsus = .45f; }
    else if (bar < 48) { a->lg = 1.2f; a->lc = 2600; a->le = 3600; a->lsus = .6f; a->layg = .7f; a->laytr = -12; a->loct = .25f; }
    else { a->lg = 1.33f; a->lc = 5000; a->le = 3200; a->lsus = .8f; a->layg = 1.1f; a->loct = bar >= 56 ? .45f : 0; }
    // the riser's tone: it takes the lead's layer while the lead is silent
    if (tb >= 8 && tb < 12) { a->zg = 1.6f * sq(1 - (tb - 8) * .25f); a->znote = A5; }       // the first light's shimmer: the chord's top note an octave up
    if (tb >= 13 && tb < 16) { const float x = (tb - 13) * (1 / 3.0f); a->zg = .32f * x * x; a->znote = Fs3 + 24 * x * sqrtf(x); }
    if (tb >= 44 && tb < 47.875f) { const float x = (tb - 44) * (1 / 3.875f); a->zg = .42f * x * x; a->znote = A3 + 36 * x * sqrtf(x); }
    // the arpeggio and the bass
    a->ag = tb < 8 ? 1.05f : tb < 13 ? 1.3f : tb < 16 ? 1.3f + .3f * ramp(tb, 13, 16) : tb < 24 ? 1 + .25f * ramp(tb, 16, 24) : tb < 40 ? .8f : tb < 46 ? .55f : tb < 48 ? .55f + .4f * ramp(tb, 46, 47.9f) : tb < 56 ? .8f : tb < 64 ? 1.1f : .7f * (1 - ramp(tb, 66, 70));
    a->ac = tb < 8 ? 1500 + 1500 * ramp(tb, 4, 8) : tb < 13 ? 3600 : tb < 16 ? 3600 + 2000 * ramp(tb, 13, 16) : tb < 24 ? 900 + 2400 * sq(ramp(tb, 16, 24)) : tb < 40 ? 3400 : tb < 46 ? 2000 : tb < 48 ? 2000 + 4500 * ramp(tb, 46, 47.9f) : tb < 64 ? 5000 : 3000;
    if (tb < 16) { a->bg = .55f; a->bc = 340; a->be = 300; }
    else if (tb < 24) { const float x = ramp(tb, 16, 24); a->bg = .85f; a->bc = 330 + 470 * x * x; a->be = 800 + 1200 * x; }
    else if (tb < 40) { a->bg = .85f; a->bc = 800; a->be = 2000; }
    else if (tb < 48) { const float x = ramp(tb, 46, 47.9f); a->bg = .75f - .1f * x; a->bc = 300 + 800 * x * x; a->be = 250 + 1000 * x; }
    else if (tb < 66) { a->bg = 1; a->bc = 1000; a->be = 2100; }
    else { a->bg = .85f * sq(1 - ramp(tb, 72.5f, 75.3f)); a->bc = 450; a->be = 600; }
    // the room
    a->rfb = tb < 8 ? .845f : tb < 16 ? .815f : tb < 40 ? .66f : tb < 48 ? .80f : tb < 64 ? .675f : tb < 72 ? .785f : .845f;       // it rings 2.6 s in the dark, 1.1 s in the groove
    a->rsw = drop ? .16f : tb >= 16 && tb < 40 ? .20f : .30f; a->rsp = tb < 16 || (tb >= 40 && tb < 48) || tb >= 64 ? .22f : .10f; a->rsr = tb >= 44 && tb < 48 ? .10f : .22f; a->rsb = tb < 8 ? .55f : .40f; a->es = drop ? .42f : .5f;
    // the noise that rises and falls
    static const struct { float a, b; uint8_t kind; } nev[] = {{0, 6.5f, 0}, {6.5f, 8, 1}, {13, 16, 2}, {16, 17.5f, 3}, {23, 24, 1}, {31, 32, 1}, {39, 40, 3}, {44, 47.875f, 2}, {48, 50, 3}, {55, 56, 1}, {63, 64, 1}, {64, 66, 3}, {71, 72, 1}};
    a->nfc = 1000; a->nk = 1;
    for (unsigned i = 0; i < sizeof nev / sizeof *nev; i++) if (tb >= nev[i].a && tb < nev[i].b) {
        const float x = (tb - nev[i].a) / (nev[i].b - nev[i].a);
        switch (nev[i].kind) {
            case 0: a->ng = .030f * ramp(tb, 0, 2); a->nfc = 2600 + 1400 * sinp((uint32_t)(tb * (4294967296.0f / 7))); a->nk = 1.2f; a->nbp = 1; break;       // air
            case 1: a->ng = (tb < 8 ? .25f : .30f) * x * x * x; a->nfc = 2500 + 4500 * x; a->nk = 1; a->nhp = 1; if (tb < 8) { a->ng += .030f; a->nbp = 1 - x; a->nhp = x; } break;                                                       // a cymbal backwards
            case 2: a->ng = (tb < 20 ? .6f : 1) * (.04f + .12f * x * x); a->nfc = 350 + 7000 * x * x * x; a->nk = .45f; a->nbp = 1; a->nhp = .3f * x; break;                           // a riser
            default: a->ng = .26f * sq(1 - x); a->nfc = 250 + 6500 * sq(sq(1 - x)); a->nk = .5f; a->nbp = 1; break;                                           // a sweep down
        }
    }
    a->bellv = tb < 4 ? .40f : tb < 8 ? .35f : tb < 8.5f ? .75f : tb < 16 ? .5f : tb < 46 ? .8f : tb < 47 ? .5f : tb < 48 ? .32f : tb < 72 ? .75f - .15f * ramp(tb, 64, 72) : .55f;
    if (C.zg < .001f) C.znote = a->znote;        // a new tone starts on its pitch
    if (synth_mute & M_PAD) a->pg = 0;
    if (synth_mute & M_NOISE) a->ng = a->zg = 0;
    if (synth_mute & M_LEAD) a->lg = a->layg = 0;
    if (synth_mute & M_ARP) a->ag = 0;
    if (synth_mute & M_BASS) a->bg = 0;
    const chord_t* c = &chords[chord_id(bar, (s & 31) >> 1)]; for (int i = 0; i < 4; i++) S.slot[i].tgt = note_inc[c->n[i]];
}

// ---- what starts at a 32nd ----
static void bell_on(int note, float v, float len) {   // four partials as a glockenspiel's bar has them; the high ones die first
    static const float ratio[NPART] = {1, 2, 2.756f, 5.404f}, amp[NPART] = {1, .30f, .22f, .16f}, tau[NPART] = {.75f, .40f, .25f, .09f};
    bell_t* b = &S.bell[S.bell_at]; for (int i = 1; i < NBELL; i++) { bell_t* o = &S.bell[(S.bell_at + i) % NBELL]; if (o->a < b->a) b = o; }      // the quietest one goes
    S.bell_at = (int)(b - S.bell + 1) % NBELL;
    const float w = note_inc[note] * (2 * PI / 4294967296.0f);
    for (int k = 0; k < NPART; k++) {
        const float wk = w * ratio[k], x = 1 / ((float)rate_ * tau[k] * len), r = 1 - x + .5f * x * x; float sn, cs; sincos_fast(wk, &sn, &cs);
        b->c[k] = 2 * r * cs; b->d[k] = r * r; b->y2[k] = 0; b->y1[k] = wk < 2.8f ? v * amp[k] * sn : 0;
    }
    const float x = 1 / ((float)rate_ * tau[0] * len); b->a = v; b->ka = 1 - BLK * x;
}
static void lines_clear(void) {
    memset(el, 0, (size_t)K.elen * sizeof(float)); memset(er, 0, (size_t)K.elen * sizeof(float));
    for (int i = 0; i < 4; i++) memset(rl[i], 0, (size_t)K.rlen[i] * sizeof(float)); for (int i = 0; i < NAP; i++) memset(al[i], 0, (size_t)K.alen[i] * sizeof(float));
}
static void tick(int s) {
    ev_t e; seq(s, &e); automate(s); const unsigned m = synth_mute;
    if (s == 47 * 32 + 28) {    // the silence before the drop: nothing that rang comes back after it
        lines_clear(); for (int i = 0; i < NBELL; i++) S.bell[i].a = 0;
        S.e_zl = S.e_zr = S.e_hp = S.r_hp = S.fx_ol = S.fx_or = S.a_a = 0; memset(S.r_z4, 0, sizeof S.r_z4);
    }
    if (S.b_gate && !--S.b_gate) {}
    if (S.l_gate) S.l_gate--;
    if (e.kick && !(m & M_KICK)) { S.k_p = S.k_q = 0; S.k_e1 = S.k_e2 = S.k_e3 = 1; S.k_a = S.k_b = e.kick * (1 / 127.0f); S.k_hold = K.kick_hold; S.k_inc = (int32_t)(KICK_F(1) * K.hz); S.k_qinc = (int32_t)(KNOCK_F(1, 1) * K.hz); S.k_on = 1; S.h_e *= .3f; }
    if (!(m & M_PERC)) {
        if (e.hat) { S.h_e = e.hat * (1 / 127.0f); S.h_k = K.hat_c; }
        if (e.ohat) { S.h_e = e.ohat * (1 / 127.0f); S.h_k = K.hat_o; }
        if (e.clap) { S.c_v = e.clap * (1 / 127.0f); S.c_e = S.c_v; S.c_n = 0; }
        if (e.snare) { S.s_e = S.s_t = e.snare * (1 / 127.0f); S.s_p = 0; }
        if (e.ride) S.r_e = e.ride * (1 / 127.0f);
    }
    if (!(m & M_NOISE)) {
        if (e.crash) { S.cr_e = e.crash * (1 / 127.0f); S.cr_k = e.crash >= 150 ? K.crash_l : K.crash; }      // the two big ones ring longer
        if (e.boom) { S.bo_a = e.boom * (1 / 127.0f); S.bo_n = S.bo_a; S.bo_e = 1; S.bo_p = 0; }
    }
    if (e.bass) { S.b_inc = (uint32_t)note_inc[e.bass]; S.b_c = 1 / (note_inc[e.bass] * 4294967296.0f); S.b_p = 0; S.b_pz = 0; S.b_fe = 1; S.b_gate = e.blen; S.b_v = 1; }
    if (e.lead) { S.l_tgt = note_inc[e.lead]; if (S.l_env < .01f) S.l_inc = S.l_tgt; S.l_gate = e.llen; S.l_v = 1; S.l_dec = S.l_fe = 1; S.l_age = 0; }
    if (e.arp) { S.a_inc = note_inc[e.arp]; S.a_v = e.avel * (1 / 127.0f); S.a_fe = 1; S.a_hit = 1; }
    if (e.bell && !(m & M_BELL)) { if ((s >> 5) == 8) bell_on(e.bell, A.bellv * (.45f + .06f * (float)(s & 31)), .35f); else bell_on(e.bell, A.bellv, s < 8 * 32 ? 1.5f : 1); }
}

// ---- the sounds: each adds n samples to a line ----
HOT static void kick_run(float* out, int n) {     // the low sweep for the chest; a knock and a click for the small speaker, which plays little under 300 Hz
    const int32_t d = ((int32_t)(KICK_F(S.k_e1) * K.hz) - S.k_inc) / n; S.k_e1 *= K.kick_p1;
    const float dec = S.k_hold-- > 0 ? 1 : K.kick_a; uint32_t p = S.k_p; int32_t inc = S.k_inc; float a = S.k_a;
    for (int i = 0; i < n; i++) { p += (uint32_t)inc; inc += d; const float x = clamp1(sinp(p) * a * 1.45f); out[i] += x * (1.5f - .5f * x * x) * G_KICK; a *= dec; }
    S.k_p = p; S.k_inc = inc; S.k_a = a; if (a < 1e-4f) S.k_on = 0;
    if (S.k_b > 1e-3f) {
        const int32_t e = ((int32_t)(KNOCK_F(S.k_e2, S.k_e3) * K.hz) - S.k_qinc) / n; S.k_e2 *= K.kick_p2; S.k_e3 *= K.kick_p3; float b = S.k_b * G_KNOCK; const float kb = K.kick_b; p = S.k_q; inc = S.k_qinc;
        for (int i = 0; i < n; i++) { p += (uint32_t)inc; inc += e; out[i] += sinp(p) * b; b *= kb; }
        S.k_q = p; S.k_qinc = inc; S.k_b = b * (1 / G_KNOCK);
    }
}
HOT static void bass_run(float* out, int n) {
    const float tgt = S.b_gate > 0 ? S.b_v : 0, a1 = S.b_a + (tgt - S.b_a) * (tgt > S.b_a ? K.bass_att : K.bass_rel), da = (a1 - S.b_a) * rn[n];
    if (a1 < 1e-4f && tgt == 0) { S.b_a = 0; return; }
    const float w = minf((C.bc + C.be * S.b_fe) * K.pi_r, .45f), f = 2 * w * (1 - w * w * .16667f), c = S.b_c, g = G_BASS * C.bg; S.b_fe *= K.bass_f;
    uint32_t p = S.b_p; const uint32_t inc = S.b_inc; float pz = S.b_pz, lp = S.b_lp, bp = S.b_bp, a = S.b_a, dc = S.b_dc;
    for (int i = 0; i < n; i++) {
        p += inc; const float x = (float)(int32_t)p, x1 = (float)(int32_t)(p << 1), x2 = (float)(int32_t)(p << 2), pp = x * x * .36f + x1 * x1 * (.62f / 2) + x2 * x2 * (.55f / 4), saw = (pp - pz) * c; pz = pp;     // the note, and one and two octaves over it: those the small speaker plays
        lp += f * bp; bp += f * (saw - lp - .55f * bp);
        const float y = clamp1(lp * a * 1.5f), o = y * (1.5f - .5f * y * y); dc += .004f * (o - dc); out[i] += (o - dc) * g; a += da;
    }
    S.b_p = p; S.b_pz = pz; S.b_lp = lp; S.b_bp = bp; S.b_a = a1; S.b_dc = dc;
}
HOT static void lead_run(float* out, int n) {
    const bool on = S.l_gate > 0; S.l_att += ((on ? 1.0f : 0.0f) - S.l_att) * (on ? K.lead_att : K.lead_rel); S.l_dec *= K.lead_dec; S.l_fe *= K.lead_fdec;
    const float env = S.l_att * (C.lsus + (1 - C.lsus) * S.l_dec); S.l_env = env;
    const float a1 = env * S.l_v * C.lg * G_LEAD, da = (a1 - S.l_a) * rn[n];
    if (env < 1e-4f && !on) { S.l_a = 0; S.l_att = 0; S.l_env = 0; return; }
    S.l_inc += (S.l_tgt - S.l_inc) * K.lead_glide; S.l_vp += K.vib; S.l_age++;
    const float inc = S.l_inc * (1 + sinp(S.l_vp) * .0035f * minf((float)S.l_age * (BLK * 2.2f) / (float)rate_, 1)), c = 1 / (inc * 4294967296.0f), og = C.loct * .5f;
    const uint32_t i0 = (uint32_t)inc, i1 = (uint32_t)(inc * 1.0046f), i2 = (uint32_t)(inc * .9957f); const tpt_t t = tpt(C.lc + C.le * S.l_fe, .9f);
    uint32_t p0 = S.l_p[0], p1 = S.l_p[1], p2 = S.l_p[2]; float pz = S.l_pz, ic1 = S.l_ic1, ic2 = S.l_ic2, a = S.l_a, v1, v2;
    for (int i = 0; i < n; i++) {
        p0 += i0; p1 += i1; p2 += i2; const float x0 = (float)(int32_t)p0, x1 = (float)(int32_t)p1, x2 = (float)(int32_t)p2, x3 = (float)(int32_t)(p0 << 1);
        const float pp = x0 * x0 + x1 * x1 + x2 * x2 + x3 * x3 * og, saw = (pp - pz) * c; pz = pp;
        TPT(t, saw, ic1, ic2, v1, v2); out[i] += v2 * a; a += da;
    }
    S.l_p[0] = p0; S.l_p[1] = p1; S.l_p[2] = p2; S.l_pz = pz; S.l_ic1 = ic1; S.l_ic2 = ic2; S.l_a = a1;
}
HOT static void arp_run(float* out, int n) {
    const float a1 = S.a_hit ? S.a_v * C.ag * G_ARP : S.a_a * K.arp_d, da = (a1 - S.a_a) * rn[n]; S.a_hit = 0;
    if (a1 < 1e-5f) { S.a_a = 0; return; }
    const float inc = S.a_inc, c = 1 / (inc * 4294967296.0f); const uint32_t i0 = (uint32_t)inc; const tpt_t t = tpt(C.ac * (.25f + .75f * S.a_fe), .7f); S.a_fe *= K.arp_f;
    uint32_t p = S.a_p; float pz = S.a_pz, ic1 = S.a_ic1, ic2 = S.a_ic2, a = S.a_a, v1, v2;
    for (int i = 0; i < n; i++) {
        p += i0; const float x0 = (float)(int32_t)p, x1 = (float)(int32_t)(p << 1), pp = x0 * x0 + x1 * x1 * .3f, saw = (pp - pz) * c; pz = pp;
        TPT(t, saw, ic1, ic2, v1, v2); out[i] += v2 * a; a += da;
    }
    S.a_p = p; S.a_pz = pz; S.a_ic1 = ic1; S.a_ic2 = ic2; S.a_a = a1;
}
HOT static void perc_run(float* dry, float* wet, int n) {       // hats and ride to the dry line; clap and snare to the line that goes to the reverb
    float wn[BLK]; uint32_t z = S.nz; for (int i = 0; i < n; i++) { z ^= z << 13; z ^= z >> 17; z ^= z << 5; wn[i] = (float)(int32_t)z * (1 / 2147483648.0f); } S.nz = z;
    if (S.h_e > 1e-4f) { float e = S.h_e * G_HAT, w0 = S.h_z; const float k = S.h_k; for (int i = 0; i < n; i++) { const float w = wn[i]; dry[i] += (w - w0) * e; w0 = w; e *= k; } S.h_e = e * (1 / G_HAT); S.h_z = w0; }
    if (S.c_e > 1e-4f) {        // three short bursts and a tail: hands that do not land together
        if (++S.c_n <= 3 * K.clap_gap && S.c_n % K.clap_gap == 0) S.c_e = S.c_v;
        const float k = S.c_n < 3 * K.clap_gap ? K.clap_s : K.clap_l, w = 1350 * K.pi_r, f = 2 * w * (1 - w * w * .16667f); float e = S.c_e * G_CLAP, lp = S.c_lp, bp = S.c_bp;
        for (int i = 0; i < n; i++) { lp += f * bp; bp += f * (wn[i] - lp - .7f * bp); wet[i] += bp * e; e *= k; }
        S.c_e = e * (1 / G_CLAP); S.c_lp = lp; S.c_bp = bp;
    }
    if (S.s_e > 1e-4f) {        // noise, and a tone that falls: the snare's skin
        float e = S.s_e * G_SNARE, te = S.s_t * G_SNARE * 1.4f, w0 = S.s_z; uint32_t p = S.s_p; const uint32_t inc = (uint32_t)((185 + 90 * S.s_t) * K.hz); const float k = K.snare, kt = K.snare_t;
        for (int i = 0; i < n; i++) { const float w = wn[i]; p += inc; wet[i] += (w * .45f + (w - w0) * .55f) * e + sinp(p) * te; w0 = w; e *= k; te *= kt; }
        S.s_e = e * (1 / G_SNARE); S.s_t = te * (1 / (G_SNARE * 1.4f)); S.s_z = w0; S.s_p = p;
    }
    if (S.r_e > 1e-4f) {        // three square waves, one sign: metal
        const uint32_t i0 = (uint32_t)(3825 * K.hz), i1 = (uint32_t)(4725 * K.hz), i2 = (uint32_t)(5450 * K.hz); uint32_t p0 = S.r_p[0], p1 = S.r_p[1], p2 = S.r_p[2]; float e = S.r_e * G_RIDE, z0 = S.r_z; const float k = K.ride;
        for (int i = 0; i < n; i++) { p0 += i0; p1 += i1; p2 += i2; const float m = (int32_t)(p0 ^ p1 ^ p2) < 0 ? -1.0f : 1.0f; dry[i] += (m - z0 + wn[i] * .6f) * e; z0 = m; e *= k; }
        S.r_p[0] = p0; S.r_p[1] = p1; S.r_p[2] = p2; S.r_e = e * (1 / G_RIDE); S.r_z = z0;
    }
}
HOT static void chord_run(slot_t* u, slot_t* v, float* l, float* r, int n) {     // two notes of the chord, each four saws: adds their parabolas; the difference is taken after the sum
    const float cu = 1 / (u->inc * 4294967296.0f), cv = 1 / (v->inc * 4294967296.0f);
    const uint32_t i0 = (uint32_t)(u->inc * .9929f), i1 = (uint32_t)(u->inc * 1.0043f), i2 = (uint32_t)(u->inc * .9966f), i3 = (uint32_t)(u->inc * 1.0082f);
    const uint32_t j0 = (uint32_t)(v->inc * .9929f), j1 = (uint32_t)(v->inc * 1.0043f), j2 = (uint32_t)(v->inc * .9966f), j3 = (uint32_t)(v->inc * 1.0082f);
    uint32_t p0 = u->p[0], p1 = u->p[1], p2 = u->p[2], p3 = u->p[3], q0 = v->p[0], q1 = v->p[1], q2 = v->p[2], q3 = v->p[3]; float a = 0, b = 0, c = 0, d = 0;
    for (int i = 0; i < n; i++) {
        p0 += i0; p1 += i1; p2 += i2; p3 += i3; q0 += j0; q1 += j1; q2 += j2; q3 += j3;
        const float x0 = (float)(int32_t)p0, x1 = (float)(int32_t)p1, x2 = (float)(int32_t)p2, x3 = (float)(int32_t)p3, y0 = (float)(int32_t)q0, y1 = (float)(int32_t)q1, y2 = (float)(int32_t)q2, y3 = (float)(int32_t)q3;
        a = x0 * x0 + x1 * x1; b = x2 * x2 + x3 * x3; c = y0 * y0 + y1 * y1; d = y2 * y2 + y3 * y3;
        l[i] += a * cu + c * cv; r[i] += b * cu + d * cv;
    }
    u->p[0] = p0; u->p[1] = p1; u->p[2] = p2; u->p[3] = p3; v->p[0] = q0; v->p[1] = q1; v->p[2] = q2; v->p[3] = q3; u->pl = a; u->pr = b; v->pl = c; v->pr = d;
}
HOT static void layer_run(slot_t* v, float* l, float* r, int n, float g0, float g1) {       // four saws around the lead's note (or the riser's), two on each side
    const float inc = v->inc, c = 1 / (inc * 4294967296.0f); float g = g0 * c; const float dg = (g1 * c - g) * rn[n];
    const uint32_t i0 = (uint32_t)(inc * .9929f), i1 = (uint32_t)(inc * 1.0043f), i2 = (uint32_t)(inc * .9966f), i3 = (uint32_t)(inc * 1.0082f);
    uint32_t p0 = v->p[0], p1 = v->p[1], p2 = v->p[2], p3 = v->p[3]; float pl = v->pl, pr = v->pr;
    for (int i = 0; i < n; i++) {
        p0 += i0; p1 += i1; p2 += i2; p3 += i3; const float x0 = (float)(int32_t)p0, x1 = (float)(int32_t)p1, x2 = (float)(int32_t)p2, x3 = (float)(int32_t)p3, a = x0 * x0 + x1 * x1, b = x2 * x2 + x3 * x3;
        l[i] = (a - pl) * g; r[i] = (b - pr) * g; pl = a; pr = b; g += dg;
    }
    v->p[0] = p0; v->p[1] = p1; v->p[2] = p2; v->p[3] = p3; v->pl = pl; v->pr = pr;
}
// The pads' end: the difference that makes saws of the parabolas, the loudness, then two soft low-passes and a high-pass on each side.
HOT static void pad_filter(const float* al, const float* ar, const float* yl, const float* yr, float* l, float* r, float* rev, int n, float pl, float pr, float g, float g1) {
    const float a = lp_a(minf(C.pc, .45f * (float)rate_)), h = lp_a(C.php), send = C.rsp, dg = (g1 - g) * rn[n]; float l1 = S.f_l1, l2 = S.f_l2, lh = S.f_lh, r1 = S.f_r1, r2 = S.f_r2, rh = S.f_rh;
    for (int i = 0; i < n; i++) {
        const float sl = (al[i] - pl) * g + yl[i] + 1e-18f, sr = (ar[i] - pr) * g + yr[i] + 1e-18f; pl = al[i]; pr = ar[i]; g += dg;
        l1 += a * (sl - l1); l2 += a * (l1 - l2); lh += h * (l2 - lh); r1 += a * (sr - r1); r2 += a * (r1 - r2); rh += h * (r2 - rh);
        const float x = l2 - lh, y = r2 - rh; l[i] += x; r[i] += y; rev[i] += (x + y) * send;
    }
    S.f_l1 = l1; S.f_l2 = l2; S.f_lh = lh; S.f_r1 = r1; S.f_r2 = r2; S.f_rh = rh;
}
HOT static void bell_run(bell_t* b, float* l, float* r, int n, float gl, float gr) {
    float a1 = b->y1[0], a2 = b->y2[0], b1 = b->y1[1], b2 = b->y2[1], c1 = b->y1[2], c2 = b->y2[2], d1 = b->y1[3], d2 = b->y2[3];
    const float ac = b->c[0], ad = b->d[0], bc = b->c[1], bd = b->d[1], cc = b->c[2], cd = b->d[2], dc = b->c[3], dd = b->d[3];
    for (int i = 0; i < n; i++) {
        const float a0 = ac * a1 - ad * a2, b0 = bc * b1 - bd * b2, c0 = cc * c1 - cd * c2, d0 = dc * d1 - dd * d2, y = a0 + b0 + c0 + d0;
        a2 = a1; a1 = a0; b2 = b1; b1 = b0; c2 = c1; c1 = c0; d2 = d1; d1 = d0; l[i] += y * gl; r[i] += y * gr;
    }
    b->y1[0] = a1; b->y2[0] = a2; b->y1[1] = b1; b->y2[1] = b2; b->y1[2] = c1; b->y2[2] = c2; b->y1[3] = d1; b->y2[3] = d2;
    b->a *= b->ka; if (b->a < 4e-4f) b->a = 0;
    if (fabsf(b1) < 1e-15f && fabsf(b2) < 1e-15f) b->y1[1] = b->y2[1] = 0;       // no numbers too small for the FPU to like
    if (fabsf(c1) < 1e-15f && fabsf(c2) < 1e-15f) b->y1[2] = b->y2[2] = 0;
    if (fabsf(d1) < 1e-15f && fabsf(d2) < 1e-15f) b->y1[3] = b->y2[3] = 0;
}
HOT static void noise_run(float* l, float* r, float* rev, int n) {      // the noise that rises and falls: a filter that moves; and the crash: noise that fades
    if (C.ng > 1e-4f) {
        const tpt_t t = tpt(C.nfc, C.nk); const float g = C.ng, glp = C.nlp, gbp = C.nbp, ghp = C.nhp; uint32_t zl = S.nzl, zr = S.nzr; float a1 = S.n_l1, a2 = S.n_l2, b1 = S.n_r1, b2 = S.n_r2, v1, v2;
        for (int i = 0; i < n; i++) {
            const float wl = white(&zl), wr = white(&zr);
            TPT(t, wl, a1, a2, v1, v2); const float x = (v2 * glp + v1 * gbp + (wl - t.k * v1 - v2) * ghp) * g;
            TPT(t, wr, b1, b2, v1, v2); const float y = (v2 * glp + v1 * gbp + (wr - t.k * v1 - v2) * ghp) * g;
            l[i] += x; r[i] += y; rev[i] += (x + y) * .25f;
        }
        S.nzl = zl; S.nzr = zr; S.n_l1 = a1; S.n_l2 = a2; S.n_r1 = b1; S.n_r2 = b2;
    }
    if (S.cr_e > 1e-4f) {
        uint32_t zl = S.nzl, zr = S.nzr; float e = S.cr_e * G_CRASH, z0 = S.cr_zl, z1 = S.cr_zr; const float k = S.cr_k;
        for (int i = 0; i < n; i++) { const float wl = white(&zl), wr = white(&zr), x = (wl - z0 + wl * .25f) * e, y = (wr - z1 + wr * .25f) * e; z0 = wl; z1 = wr; l[i] += x; r[i] += y; rev[i] += (x + y) * .2f; e *= k; }
        S.nzl = zl; S.nzr = zr; S.cr_e = e * (1 / G_CRASH); S.cr_zl = z0; S.cr_zr = z1;
    }
    if (S.bo_a > 1e-4f) {       // the boom: a low sine that falls, and a thump of dull noise for the small speaker
        const uint32_t inc = (uint32_t)((38 + 70 * S.bo_e) * K.hz); S.bo_e *= K.boom_p; uint32_t p = S.bo_p, z = S.nz; float a = S.bo_a * G_BOOM, e = S.bo_n * G_BOOM * 2.4f, lp = S.bo_z; const float ka = K.boom_a, kn = K.boom_n, f = lp_a(900);
        for (int i = 0; i < n; i++) { p += inc; lp += f * (white(&z) - lp); const float x = clamp1(sinp(p) * a * 1.5f), y = x * (1.5f - .5f * x * x) + lp * e; l[i] += y; r[i] += y; a *= ka; e *= kn; }
        S.bo_p = p; S.nz = z; S.bo_a = a * (1 / G_BOOM); S.bo_n = e * (1 / (G_BOOM * 2.4f)); S.bo_z = lp;
    }
}
HOT static void echo_run(const float* in, float* l, float* r, float* rev, int n) {      // in to the left, the left to the right, the right back to the left: each time duller and softer
    int i = S.e_i; float zl = S.e_zl, zr = S.e_zr, hp = S.e_hp; const float d = K.echo_damp, h = K.echo_hp; const int len = K.elen;
    for (int j = 0; j < n; j++) {
        const float dl = el[i], dr = er[i]; zl += d * (dl - zl); zr += d * (dr - zr); hp += h * (in[j] - hp);
        el[i] = in[j] - hp + zr * .52f + 1e-18f; er[i] = zl * .72f; if (++i == len) i = 0;
        l[j] = dl; r[j] = dr; rev[j] += (dl + dr) * .12f;
    }
    S.e_i = i; S.e_zl = zl; S.e_zr = zr; S.e_hp = hp;
}
HOT static void reverb_run(const float* in, float* l, float* r, int n) {        // all-passes smear what comes in; four lines of different lengths feed each other, each a little duller every time around
    int i0 = S.r_i[0], i1 = S.r_i[1], i2 = S.r_i[2], i3 = S.r_i[3], j0 = S.a_i[0], j1 = S.a_i[1], j2 = S.a_i[2], j3 = S.a_i[3]; float z0 = S.r_z4[0], z1 = S.r_z4[1], z2 = S.r_z4[2], z3 = S.r_z4[3], hp = S.r_hp;
    float *const r0 = rl[0], *const r1 = rl[1], *const r2 = rl[2], *const r3 = rl[3], *const a0 = al[0], *const a1 = al[1], *const a2 = al[2], *const a3 = al[3]; const float d = K.rev_damp, h = K.rev_hp;
    const float q = 1 - C.rfb, g0 = 1 - q * K.rshare[0], g1 = 1 - q * K.rshare[1], g2 = 1 - q * K.rshare[2], g3 = 1 - q;
    for (int j = 0; j < n; j++) {
        hp += h * (in[j] - hp); float x = in[j] - hp + 1e-18f, v, y;
        y = a0[j0]; v = x - y * .6f; a0[j0] = v; x = y + v * .6f; if (++j0 == K.alen[0]) j0 = 0;
        y = a1[j1]; v = x - y * .6f; a1[j1] = v; x = y + v * .6f; if (++j1 == K.alen[1]) j1 = 0;
        y = a2[j2]; v = x - y * .55f; a2[j2] = v; x = y + v * .55f; if (++j2 == K.alen[2]) j2 = 0;
        y = a3[j3]; v = x - y * .55f; a3[j3] = v; x = y + v * .55f; if (++j3 == K.alen[3]) j3 = 0;
        const float d0 = r0[i0], d1 = r1[i1], d2 = r2[i2], d3 = r3[i3]; z0 += d * (d0 - z0); z1 += d * (d1 - z1); z2 += d * (d2 - z2); z3 += d * (d3 - z3);
        const float s = (z0 + z1 + z2 + z3) * .5f;
        r0[i0] = x + (z0 - s) * g0; r1[i1] = x + (z1 - s) * g1; r2[i2] = (z2 - s) * g2 - x; r3[i3] = (z3 - s) * g3 - x;
        if (++i0 == K.rlen[0]) i0 = 0; if (++i1 == K.rlen[1]) i1 = 0; if (++i2 == K.rlen[2]) i2 = 0; if (++i3 == K.rlen[3]) i3 = 0;
        l[j] += d0 - d2; r[j] += d1 - d3;
    }
    S.r_i[0] = i0; S.r_i[1] = i1; S.r_i[2] = i2; S.r_i[3] = i3; S.a_i[0] = j0; S.a_i[1] = j1; S.a_i[2] = j2; S.a_i[3] = j3; S.r_z4[0] = z0; S.r_z4[1] = z1; S.r_z4[2] = z2; S.r_z4[3] = z3; S.r_hp = hp;
}

// The echo and the reverb run at half the rate: two samples in make one, and each one out is drawn to two with a straight line.
HOT static void fx_run(const float* ei, const float* ri, float* l, float* r, int n) {
    float he[BLK / 2 + 1], hr[BLK / 2 + 1], wl[BLK / 2 + 1], wr[BLK / 2 + 1]; int m = 0, i = 0; const int odd = S.fx_odd;
    if (odd) { he[0] = (S.fx_pe + ei[0]) * .5f; hr[0] = (S.fx_pr + ri[0]) * .5f; m = i = 1; }
    for (; i + 1 < n; i += 2, m++) { he[m] = (ei[i] + ei[i + 1]) * .5f + 1e-18f; hr[m] = (ri[i] + ri[i + 1]) * .5f; }
    const int tail = i < n; if (tail) { S.fx_pe = ei[i]; S.fx_pr = ri[i]; }
    if (synth_mute & M_ECHO) { memset(wl, 0, sizeof wl); memset(wr, 0, sizeof wr); } else echo_run(he, wl, wr, hr, m);
    if (!(synth_mute & M_REVERB)) reverb_run(hr, wl, wr, m);
    float ol = S.fx_ol, or_ = S.fx_or; int j = 0; i = 0;
    if (odd) { l[0] += (ol + wl[0]) * .5f; r[0] += (or_ + wr[0]) * .5f; ol = wl[0]; or_ = wr[0]; j = i = 1; }
    for (; i + 1 < n; i += 2, j++) { l[i] += ol; r[i] += or_; l[i + 1] += (ol + wl[j]) * .5f; r[i + 1] += (or_ + wr[j]) * .5f; ol = wl[j]; or_ = wr[j]; }
    if (tail) { l[i] += ol; r[i] += or_; }
    S.fx_odd = tail; S.fx_ol = ol; S.fx_or = or_;
}
// ---- a block: up to 32 samples, to the next 32nd note at most ----
HOT static void block(void) {
    static float bd[BLK], bw[BLK], br[BLK], sl[BLK], sr[BLK], pl[BLK], pr[BLK], yl[BLK], yr[BLK], ei[BLK], ri[BLK];    // lines: dry; lead and arpeggio; clap and snare; left; right; the pads before their filter; to the echo; to the reverb
    if (S.pos >= step_pos(BARS * 32)) { memset(S.out, 0, sizeof S.out); S.outn = BLK; S.outi = 0; return; }
    if (S.pos == S.next) { tick(S.s32); S.at = S.next; S.next = step_pos(++S.s32); }
    const int left = (int)(S.next - S.pos), room = BLK - (int)((S.pos - S.at) & (BLK - 1)), n = left < room ? left : room;
    { float* c = (float*)&C; const float* a = (const float*)&A; for (unsigned i = 0; i < NPAR; i++) { const float d = a[i] - c[i]; c[i] = fabsf(d) < 1e-7f ? a[i] : c[i] + d * K.slew; } }
    memset(bd, 0, sizeof bd); memset(bw, 0, sizeof bw); memset(br, 0, sizeof br); memset(sl, 0, sizeof sl); memset(sr, 0, sizeof sr); memset(ei, 0, sizeof ei); memset(ri, 0, sizeof ri);
    // the kick ducks the pads: down at the kick, back up in 0.6 of a beat
    const int cur = S.s32 - 1; float duck = 1;
    if (C.pump > .01f && kick_at(cur >> 5, (cur >> 3 & 3) * 4)) { const float ph = minf(((float)(cur & 7) + (float)(S.pos - S.at) * K.inv32) * (.125f / .6f), 1); duck = 1 - C.pump * (1 - ph * ph); }
    if (S.k_on) kick_run(bd, n);
    if (S.b_a > 0 || S.b_gate > 0) bass_run(bd, n);
    if (S.l_att > 0 || S.l_gate > 0) lead_run(bw, n); else S.l_env = 0;
    if (S.a_a > 0 || S.a_hit) arp_run(bw, n);
    if (S.h_e > 1e-4f || S.c_e > 1e-4f || S.s_e > 1e-4f || S.r_e > 1e-4f) perc_run(bd, br, n);
    // the pads, and the lead's wide layer or the riser's tone
    {
        const float g1 = C.pg * duck * G_PAD; const bool chord = g1 > 1e-5f || S.pad_g > 1e-5f; float pvl = 0, pvr = 0, lg1; slot_t* v = &S.slot[4];
        if (C.zg > .001f) { v->inc = inc_of(C.znote); lg1 = C.zg * G_LAYER; }
        else { if (S.l_inc >= 1) v->inc = S.l_inc * (C.laytr < -6 ? .5f : 1); lg1 = S.l_env * C.layg * C.lg * G_LAYER; }
        const bool layer = (lg1 > 1e-5f || S.lay_g > 1e-5f) && v->inc >= 1;
        if (chord || layer) {
            memset(pl, 0, sizeof pl); memset(pr, 0, sizeof pr);
            if (chord) {
                for (int i = 0; i < 4; i++) { slot_t* u = &S.slot[i]; if (u->inc < 1 || u->tgt > u->inc * 1.5f || u->tgt < u->inc * .66f) u->inc = u->tgt; else u->inc += (u->tgt - u->inc) * K.glide;      // a small step glides, a leap does not
                    const float c = 1 / (u->inc * 4294967296.0f); pvl += u->pl * c; pvr += u->pr * c; }
                chord_run(&S.slot[0], &S.slot[1], pl, pr, n); chord_run(&S.slot[2], &S.slot[3], pl, pr, n);
            }
            if (layer) layer_run(v, yl, yr, n, S.lay_g, lg1); else { memset(yl, 0, sizeof yl); memset(yr, 0, sizeof yr); }
            pad_filter(pl, pr, yl, yr, sl, sr, ri, n, pvl, pvr, chord ? S.pad_g : 0, chord ? g1 : 0);
        }
        S.pad_g = chord ? g1 : 0; S.lay_g = layer ? lg1 : 0;
    }
    // the bells: each a little to one side
    static const float pan[NBELL][2] = {{.85f, .45f}, {.45f, .85f}, {.72f, .58f}, {.58f, .72f}, {.80f, .50f}, {.50f, .80f}}; bool bells = false;
    for (int i = 0; i < NBELL; i++) if (S.bell[i].a > 0) { if (!bells) { memset(pl, 0, sizeof pl); memset(pr, 0, sizeof pr); bells = true; } bell_run(&S.bell[i], pl, pr, n, pan[i][0] * G_BELL, pan[i][1] * G_BELL); }
    if (bells) { const float sb = C.rsb; for (int i = 0; i < n; i++) { const float m = pl[i] + pr[i]; sl[i] += pl[i]; sr[i] += pr[i]; ei[i] += m * .45f; ri[i] += m * sb; } }
    noise_run(sl, sr, ri, n);
    // the echo and the room
    { const float es = C.es, rw = C.rsw, rr = C.rsr; for (int i = 0; i < n; i++) { ei[i] += bw[i] * es; ri[i] += bw[i] * rw + br[i] * rr; bd[i] += bw[i] + br[i]; } }
    fx_run(ei, ri, sl, sr, n);
    // the sum: a slow limiter, then a soft clip, so nothing goes over
    float pk = 0, sum = 0; for (int i = 0; i < n; i++) { sl[i] += bd[i]; sr[i] += bd[i]; sum += sl[i] + sr[i]; pk = maxf(pk, maxf(fabsf(sl[i]), fabsf(sr[i]))); }
    if (!(fabsf(sum) < 1e6f)) {     // not a number, or far too large: it would stay in the filters and the lines for ever. Start again at this place.
        const uint32_t pos = S.pos + (uint32_t)n; synth_start(rate_, (float)pos / (float)rate_); memset(S.out, 0, sizeof S.out); S.outn = n; S.outi = 0; return;
    }
    const uint32_t pe = S.pos + (uint32_t)n, q0 = step_pos(47 * 32 + 28), q1 = step_pos(48 * 32);      // the silence before the drop: a fall of 12 ms that ends where it begins
    const float gate = pe > q1 ? 1 : pe >= q0 ? 0 : minf((float)(q0 - pe) * K.gate, 1), end = ramp((float)pe, (float)step_pos(74 * 32 + 24), (float)step_pos(75 * 32 + 23)), master = gate * (1 - end);
    float lim = S.lim + (1 - S.lim) * K.lim_rel; if (pk * lim > .88f) lim = .88f / pk;
    S.lim = lim; const float g1 = lim * master; if (S.pos == q1) S.g_out = g1;        // after the silence: all at once, no fade
    const float dg = (g1 - S.g_out) * rn[n]; float g = S.g_out; S.g_out = g1;
    if (synth_mute & M_LIMIT) { for (int i = 0; i < n; i++) { S.out[i * 2] = (int16_t)(clamp1(sl[i] * master) * 32000); S.out[i * 2 + 1] = (int16_t)(clamp1(sr[i] * master) * 32000); } }
    else for (int i = 0; i < n; i++) { const float x = clamp1(sl[i] * g), y = clamp1(sr[i] * g); S.out[i * 2] = (int16_t)(x * (1.5f - .5f * x * x) * 32000); S.out[i * 2 + 1] = (int16_t)(y * (1.5f - .5f * y * y) * 32000); g += dg; }
    S.pos += (uint32_t)n; S.outn = n; S.outi = 0;
}

void synth_start(int rate, float from) {
    if (rate > MAXRATE) rate = MAXRATE;
    if (!el) {      // once: the lines, for the highest rate
        const int e = MAXRATE * 3 / 16 + 1, r = (int)(.04f * MAXRATE) + 2, a = (int)(.006f * MAXRATE) + 2; float* m = plat_big((size_t)(2 * e + 4 * r + NAP * a) * sizeof(float)); if (!m) return;
        el = m; er = m + e; for (int i = 0; i < 4; i++) rl[i] = m + 2 * e + i * r; for (int i = 0; i < NAP; i++) al[i] = m + 2 * e + 4 * r + i * a;
    }
    if (rate != rate_) tables(rate);
    memset(&S, 0, sizeof S); lines_clear();
    S.nz = 0x2545f491u; S.nzl = 0x9e3779b9u; S.nzr = 0x7f4a7c15u; S.lim = S.g_out = 1; memset(&C, 0, sizeof C);
    for (int i = 0; i < NSLOT; i++) for (int k = 0; k < 4; k++) S.slot[i].p[k] = hash((uint32_t)(i * 4 + k + 1));
    for (int k = 0; k < 3; k++) S.l_p[k] = hash((uint32_t)(100 + k));
    // the place: the next 32nd at or after it starts the notes; what does not start with a note (the pads, the settings) is there at once
    if (!(from > 0)) from = 0;
    if (from > T_END) from = T_END;
    S.pos = (uint32_t)(from * (float)rate); int k = (int)(from * 16); while (k > 0 && step_pos(k) > S.pos) k--; while (step_pos(k) < S.pos) k++;
    S.s32 = k; S.next = step_pos(k); S.at = k ? step_pos(k - 1) : 0;
    automate(k && S.next > S.pos ? k - 1 : k); C = A;
}
HOT void synth_fill(int16_t* out, int frames) {
    if (!el) { memset(out, 0, (size_t)frames * 4); return; }
    while (frames > 0) {
        if (S.outi == S.outn) block();
        const int k = frames < S.outn - S.outi ? frames : S.outn - S.outi;
        memcpy(out, S.out + S.outi * 2, (size_t)k * 4); out += k * 2; S.outi += k; frames -= k;
    }
}
