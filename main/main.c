// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// First Light on the badge. The film plays, then a card shows how fast it ran. F1 plays it again, F
// starts a flight of one's own over the same land, the volume keys work, Esc leaves.
// The music is made ahead, at 22050 Hz, by a task that takes the time the film leaves, into one buffer
// for the whole song. The sound's callback plays from there at twice the rate, and the place it plays is
// the film's clock. A picture goes to the panel at every second refresh, 30 a second, and is made for
// the moment at which it will show. The words go on the panel's own 800x480 (ppa_words.c). The six LEDs
// and the light behind the keys follow the film from a small task. The numbers go to the console and,
// when there is a card, to /sd/firstlight/log.txt.
// /sd/firstlight/autorun.txt makes one run with nobody at the badge: "FROM TO VOLUME", and a fourth word
// for more, or some of these with a + between: "fly" (then 20 s of flight by a script), "shot" (the
// panel's own picture goes to the card: load.raw while the land is made, shot.raw after the film's part,
// fly.raw of the flight, card.raw of the card; 480x800 RGB565 as the panel has it, a quarter turn:
// tools/shot.sh; and with a fifth word, a list of up to 8 film times that go up, as "20,50,76", the
// pictures at those times: shot-020.raw and so on, written when the film's part is over), "bench" (what a blend costs), "mute" (as if the sound did not start),
// "twice" (after the film's part the whole film plays, as after F1; "fly+twice": the film's part, the flight, then the whole film, as F and then F1).
// Internal RAM is short (the film's tables want it): all that is large here is in PSRAM, and so are the
// stacks of the tasks that never touch the flash.
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "../src/demo.h"
#include "../src/rate2.h"
#include "bsp/device.h"
#include "bsp/display.h"
#include "bsp/input.h"
#include "bsp/led.h"
#include "bsp/storage.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "ppa_words.h"
#include "tpk_audio.h"
#include "tpk_crashlog.h"
#include "tpk_display.h"
#include "tpk_panel_refresh.h"
#include "tpk_sdlog.h"

static char const TAG[] = "firstlight";
#define DATA_DIR "/sd/firstlight"
INLINE int64_t now_us(void) { return esp_timer_get_time(); }

// ---- what the drawing code needs ----
void* plat_big(size_t n) {
    void* p = heap_caps_aligned_calloc(128, 1, (n + 127) & ~(size_t)127, MALLOC_CAP_SPIRAM);
    if (!p) ESP_LOGE(TAG, "%u bytes did not fit in PSRAM: %u free, largest block %u", (unsigned)n, (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM));
    return p;
}
void* plat_fast(size_t n) {
    void* p = heap_caps_aligned_calloc(64, 1, (n + 63) & ~(size_t)63, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!p) ESP_LOGW(TAG, "%u bytes did not fit in internal RAM: slower", (unsigned)n);
    return p ? p : plat_big(n);
}
int64_t plat_us(void) { return esp_timer_get_time(); }
static TaskHandle_t helper, film;
static void (*volatile job)(int);
static void helper_task(void* arg) {
    (void)arg;
    for (;;) { ulTaskNotifyTake(pdTRUE, portMAX_DELAY); job(1); xTaskNotifyGive(film); }
}
void plat_both(void (*work)(int)) { job = work; xTaskNotifyGive(helper); work(0); ulTaskNotifyTake(pdTRUE, portMAX_DELAY); }

// ---- the song: made ahead, in pieces, into a buffer; played from there, and that is the film's clock ----
// The buffer is in eight parts of 19 s, each with a few frames of its neighbours at its ends (rate2() reads
// over the ends). While demo_init() works only the part where the film starts and the next are there:
// the land needs much PSRAM for a short time while it is made (10 MB more than it keeps, measured). The
// other parts come after that; small parts also fit when the free PSRAM is in pieces.
#define RATE 22050                                  // what the synth makes; the codec plays twice that
#define PIECE 512                                   // frames the song's task makes at a time
#define SONG ((uint32_t)(T_END * RATE))             // frames in the film
#define PIECES ((SONG + PIECE - 1) / PIECE)
#define EDGE 8                                      // silent frames before and after: rate2() reads over the ends
#define LOOP_A ((uint32_t)(T_DAWN * RATE))          // the flight's music: the drop, again and again
#define LOOP_B ((uint32_t)(T_DAY * RATE))
#define PARTS 8
#define PART ((PIECES + PARTS - 1) / PARTS)         // pieces in a part of the buffer
#define PART_FRAMES (PART * PIECE)
static int16_t* song[PARTS];                        // PSRAM, 13.4 MB together
static uint8_t* made;                               // for each piece: it is there
static volatile bool     playing, song_stop;
static bool sound;                                  // the sound's task runs. Without it the film still plays, by the badge's own clock
static int64_t began_us; static float began_t;      // when the music last started, and where in the film
static volatile uint32_t play;                      // the frame of the film that plays next
static volatile int64_t  play_us;                   // when it was asked for
static volatile uint32_t loop_a, loop_b;            // the flight: from the frame loop_b back to loop_a; 0: straight on
static volatile uint32_t gaps, song_us, hurries;    // callbacks that found no music, what the making cost, times it had to hurry
// The synth starts cold where the song's task jumps to (synth_start()): the notes that sound there, the echo and the
// reverb are not in what it makes next. A jump comes when F is pressed before the whole song is made: the task goes
// to the flight's music and then back to where it was. The song then has a cut there and one at the day's first
// beat. song_cut says so, and the next start of the film asks for the whole song once more (song_again).
static volatile bool     song_cut, song_again;
static float from_s, to_s = T_END;                  // the part of the film that plays: all of it, or what autorun.txt says
static bool timed, timed_fly, timed_shot, timed_card, timed_mute, timed_twice;   // autorun.txt: leave when it is done; fly before that; copy the panel's picture to the card; the film once more

static void IRAM_ATTR fill(int16_t* out, int frames) {
    if (!playing) { memset(out, 0, (size_t)frames * 4); return; }
    play_us = esp_timer_get_time(); uint32_t p = play; const uint32_t la = loop_a, lb = loop_b;
    for (int n = frames / 2; n > 0;) {
        if (lb && p >= lb) p = la;
        int k = n;
        if (lb && p + (uint32_t)k > lb) k = (int)(lb - p);
        if (p < SONG && p + (uint32_t)k > SONG) k = (int)(SONG - p);
        const uint32_t c = p / PART_FRAMES, o = p - c * PART_FRAMES;
        if (o + (uint32_t)k > PART_FRAMES) k = (int)(PART_FRAMES - o);
        if (p >= SONG) memset(out, 0, (size_t)k * 8);
        else if (!made[p / PIECE] || !made[(p + (uint32_t)k - 1) / PIECE]) { memset(out, 0, (size_t)k * 8); gaps++; }
        else rate2(song[c] + (EDGE + o) * 2, out, k);
        out += k * 4; p += (uint32_t)k; n -= k;
    }
    play = p;
}
// The film's clock: the place of the sound that plays now. The callback's times come in steps and not
// evenly (it waits for room in the codec's buffers), so the clock runs on the badge's own and follows the
// sound's place slowly: the pictures move evenly and stay with the music. It never goes back, but for a jump.
static float film_time(void) {
    static float was, ref_t; static int64_t ref_us; uint32_t p; int64_t u; do { p = play; u = play_us; } while (p != play);
    const int64_t n = esp_timer_get_time();
    if (!sound) { float t = began_t + (playing ? (float)(n - began_us) / 1e6f : 0); if (loop_b && t >= T_DAY) t = T_DAWN + fmodf(t - T_DAWN, T_DAY - T_DAWN); return t; }
    if (!playing) { ref_us = n; return was = ref_t = (float)p / RATE; }
    float ago = (float)(n - u) / 1e6f; if (ago > .012f) ago = .012f;
    const float heard = (float)p / RATE - .035f + ago, even = ref_t + (float)(n - ref_us) / 1e6f, off = heard - even;
    ref_t = fabsf(off) > .05f ? heard : even + off * .05f; ref_us = n;      // far off: a start, or the flight's music went round
    if (ref_t > was || ref_t < was - 1) was = ref_t;
    return was;
}
// The first piece that is missing where the music goes next, and how many seconds of music are there before it.
static uint32_t missing(uint32_t a, uint32_t b) { while (a < b && made[a]) a++; return a; }
static uint32_t song_next(float* lead) {
    const uint32_t la = loop_a / PIECE, lb = (loop_b + PIECE - 1) / PIECE, at = play / PIECE < PIECES ? play / PIECE : PIECES; uint32_t b;
    *lead = 1e3f;
    if (loop_b) {
        if ((b = missing(at, lb)) < lb) { *lead = (float)((b - at) * PIECE) / RATE; return b; }
        if ((b = missing(la, at)) < at) { *lead = (float)((lb - at + b - la) * PIECE) / RATE; return b; }
    } else if ((b = missing(at, PIECES)) < PIECES) { *lead = (float)((b - at) * PIECE) / RATE; return b; }
    return missing(0, PIECES);      // nothing is missing ahead: the rest of the song, for another round
}
// Where part c of the buffer meets the next: each gets a copy of the other's last or first frames. b: the piece that was made just now.
static void seam(uint32_t c, uint32_t b) {
    const uint32_t f = (c + 1) * PART; if (c + 1 >= PARTS || !song[c] || !song[c + 1]) return;
    if (made[f - 1] || b == f - 1) memcpy(song[c + 1], song[c] + PART_FRAMES * 2, EDGE * 4);
    if (made[f] || b == f) memcpy(song[c] + (EDGE + PART_FRAMES) * 2, song[c + 1] + EDGE * 2, EDGE * 4);
}
// Under the film's tasks it takes the time they leave. When the music that is ready gets short, it goes
// over them: first between their pictures (a piece, then a tick of sleep), and when that is not enough,
// without a pause.
static void song_task(void* arg) {
    (void)arg; uint32_t at = UINT32_MAX; bool high = false;
    while (!song_stop) {
        if (song_again && !playing) { memset(made, 0, PIECES); at = UINT32_MAX; song_cut = false; song_again = false; }       // only this task writes made[], and nothing plays now
        float lead; const uint32_t b = song_next(&lead);
        if (b >= PIECES) { if (high) { vTaskPrioritySet(NULL, 2); high = false; } vTaskDelay(pdMS_TO_TICKS(200)); continue; }
        const bool hurry = lead < 1.5f || (high && lead < 3);
        if (hurry != high) { vTaskPrioritySet(NULL, hurry ? 6 : 2); high = hurry; if (hurry && playing) hurries++; }
        const uint32_t c = b / PART; if (!song[c]) { vTaskDelay(pdMS_TO_TICKS(20)); continue; }       // that part of the buffer comes when the land is made
        if (at != b) { if (at != UINT32_MAX) song_cut = true; synth_start(RATE, (float)(b * PIECE) / RATE); }
        const int64_t t0 = esp_timer_get_time(); const uint32_t n = SONG - b * PIECE < PIECE ? SONG - b * PIECE : PIECE;
        synth_fill(song[c] + (EDGE + (b - c * PART) * PIECE) * 2, (int)n); if (c) seam(c - 1, b); seam(c, b);
        made[b] = 1; at = b + 1; song_us += (uint32_t)(esp_timer_get_time() - t0);
        if (high && lead > .4f) vTaskDelay(1);
    }
    song_stop = false; vTaskDeleteWithCaps(NULL);
}
static void play_from(float t, bool loop) {     // the music goes on from there
    playing = false; vTaskDelay(pdMS_TO_TICKS(30)); loop_a = loop ? LOOP_A : 0; loop_b = loop ? LOOP_B : 0; play = (uint32_t)(t * RATE); play_us = now_us(); film_time();
    const bool again_ = sound && !loop && song_cut;      // the film, and the song has a cut: all of it once more, as at the first start
    if (again_) { song_again = true; for (int i = 0; i < 60 && song_again; i++) vTaskDelay(pdMS_TO_TICKS(10)); ESP_LOGI(TAG, "The song has a cut (its task had to jump): it is made once more%s", song_again ? ", later: its task did not answer" : ""); }
    float lead; for (int i = 0; sound && i < 300 && (song_next(&lead), lead < (again_ ? 2.0f : .7f)); i++) vTaskDelay(1);       // the first of it must be there
    began_t = t; play_us = began_us = now_us(); playing = true;
}

// ---- the six LEDs and the light behind the keys: from a task of their own, they hang on a slow bus ----
static uint8_t leds_rgb[6][3]; static volatile uint8_t leds_keys; static volatile int leds_run;     // 1: runs, 2: must stop, 0: gone
static void leds_task(void* arg) {
    (void)arg; uint8_t shown[18] = {1}, own = 0; const bool have_keys = bsp_input_get_backlight_brightness(&own) == ESP_OK; uint8_t keys_shown = own;
    bsp_led_set_mode(false);
    while (leds_run == 1) {
        const uint8_t k = leds_keys; uint8_t n[18]; memcpy(n, leds_rgb, 18);     // torn now and then: nobody sees it
        if (have_keys && k != keys_shown && bsp_input_set_backlight_brightness(k) == ESP_OK) keys_shown = k;
        if (memcmp(n, shown, 18)) { for (int i = 0; i < 6; i++) bsp_led_set_pixel_rgb((uint32_t)i, n[i * 3], n[i * 3 + 1], n[i * 3 + 2]); if (bsp_led_send() != ESP_OK) break; memcpy(shown, n, 18); }
        vTaskDelay(pdMS_TO_TICKS(30));
    }
    bsp_led_clear(); bsp_led_send(); bsp_led_set_mode(true);       // the launcher's again
    if (have_keys) bsp_input_set_backlight_brightness(own);
    leds_run = 0; vTaskDeleteWithCaps(NULL);
}
static void lights(const frame_t* f) { memcpy(leds_rgb, f->led, 18); leds_keys = f->keys > 100 ? 100 : f->keys; }

static void leave(void) {
    tpk_crashlog_progress(); ESP_LOGI(TAG, "Leaving"); playing = false;      // not a pause: when the card hangs in the log's last write, the stall detector restarts the badge after 30 s
    if (leds_run == 1) { leds_run = 2; for (int i = 0; i < 40 && leds_run; i++) vTaskDelay(pdMS_TO_TICKS(10)); }
    tpk_audio_stop(); tpk_display_present_wait_ms(500); tpk_sdlog_flush(); tpk_sdlog_stop(); bsp_device_restart_to_launcher();
    for (;;) vTaskDelay(1000);
}

// ---- the pictures and the words over them ----
static uint16_t* pics[3]; static bool words_ok;
static uint16_t* free_picture(const uint16_t* last) {
    for (;;) { for (int i = 0; i < 3; i++) if (pics[i] != last && !tpk_display_picture_busy(pics[i])) return pics[i]; vTaskDelay(1); }
}
static void add(frame_t* f, const char* s, int x, int y, int size, int alpha, int align, int reveal, int spread, uint32_t rgb) {
    if (f->nwords < WORDS && alpha > 0) f->words[f->nwords++] = (word_t){s, (int16_t)x, (int16_t)y, (uint8_t)size, (uint8_t)(alpha > 255 ? 255 : alpha), (uint8_t)align, (uint8_t)(reveal > 255 ? 255 : reveal < 0 ? 0 : reveal), (uint8_t)spread, rgb};
}
static const char line40[] = "________________________________________";    // 40 pieces of a line: a bar
// After a volume key: a thin bar at the top, for a second.
static int64_t volume_us; static char volume_bar[41];
static void volume_words(frame_t* f) {
    const float age = (float)(now_us() - volume_us) / 1e6f; if (!volume_us || age > 1.4f) return;
    const int a = (int)(255 * (1 - smooth(1.0f, 1.4f, age))), n = tpk_audio_get_volume() * 40 / 100, w = words_width(line40, 16, 0);
    memset(volume_bar, '_', 40); volume_bar[n] = 0;
    add(f, "VOLUME", 400 - w / 2 - 14, 22, 12, a * 3 / 4, ALIGN_RIGHT, 255, 40, 0xffffff); add(f, line40, 400 - w / 2, 12, 16, a / 3, ALIGN_LEFT, 255, 0, 0xffffff);
    if (n) add(f, volume_bar, 400 - w / 2, 12, 16, a, ALIGN_LEFT, 255, 0, 0xffd890);
}
// ---- a picture at every second refresh of the panel, never sooner ----
// The panel's task calls panel_hook() when a picture is in the framebuffer, before it flips to it. The
// words go on there. Then it waits for the second refresh after the one at which the picture before was
// flipped, and a flip shows at the refresh that follows: each picture stays two refreshes, 30 a second
// (the panel makes 59.5). A picture that comes too late for its refresh goes at once and is counted.
// The film's task offers a picture when the one before is flipped: the panel's task then has a refresh
// to wait for its framebuffer and a refresh to scale and to blend.
#define PANEL_WORK 6500                             // microseconds: the scale and the words of one picture, at the most
static SemaphoreHandle_t flipped;                   // given when a picture is flipped
static uint16_t* shot; static uint16_t* volatile shot_to; static volatile int shot_ask;      // a test: the panel's task copies its framebuffer to shot_to when shot_ask is 1, and makes it 2
#define SHOTS 8
static float shots_at[SHOTS]; static uint16_t* shots[SHOTS]; static int nshots;      // and the panel's pictures at these times of the film, kept until the film is over
static volatile uint32_t slot_us, refresh_us = 16700, late;     // the refresh at which the last flip was; how long a refresh is (measured); pictures that were late
static volatile bool locked;
static void panel_hook(const uint16_t* picture, uint16_t* panel, size_t pw, size_t ph, int rotation, void* ctx) {
    ppa_words_draw(picture, panel, pw, ph, rotation, ctx);
    if (shot_ask == 1) { memcpy(shot_to, panel, pw * ph * 2); shot_ask = 2; }
    const uint32_t P = refresh_us, last = slot_us, due = last + 2 * P; uint32_t n = (uint32_t)now_us();
    if (!tpk_panel_refresh_available()) { while ((int32_t)((uint32_t)now_us() - due) < -10000 && locked) vTaskDelay(1); slot_us = (uint32_t)now_us(); locked = true; }       // no signal from the panel: by the clock, roughly
    else if (!locked || (int32_t)(n - due) > 200000) { tpk_panel_refresh_wait(40); slot_us = (uint32_t)now_us(); locked = true; }        // the first one, or the first after a pause
    else if ((int32_t)(n - (due - 1500)) < 0) {
        while ((int32_t)((n = (uint32_t)now_us()) - (due - 1500)) < 0) if (!tpk_panel_refresh_wait(40)) break;
        const uint32_t d = n - last; if (d > 2 * P - 1500 && d < 2 * P + 1500) refresh_us = (uint32_t)((int32_t)P + ((int32_t)(d / 2) - (int32_t)P) / 8);
        slot_us = n;
    } else { const uint32_t k = (n + 2000 - last) / P; if (k > 2) late++; slot_us = last + k * P; }      // no time to wait: it goes now. After the refresh that was its own: late
    xSemaphoreGive(flipped);
}
// Seconds from now until the picture that is made next shows, when it is made in time. Call it right
// after show(): the picture offered there is flipped at its refresh (or later, when it was late), the
// next one two refreshes after that, and a flip shows a refresh later.
static float ahead(void) {
    const uint32_t P = refresh_us, last = slot_us, n = (uint32_t)now_us(); uint32_t e = n;
    if (!locked || (int32_t)(n - last) > 200000) return (float)(PANEL_WORK + 3 * P + P / 2) / 1e6f;
    if ((int32_t)(e - (last + P)) < 0) e = last + P;        // the panel's task draws from the refresh after its last flip
    e += PANEL_WORK;
    const uint32_t slot = (int32_t)(e - (last + 2 * P - 1500)) < 0 ? last + 2 * P : last + (e + 2000 - last) / P * P;
    return (float)(int32_t)(slot + 3 * P - n) / 1e6f;
}
static int mode; static bool offered;                // offered: a picture is on its way, and its flip was not waited for
static void show(uint16_t* p, frame_t* f) {       // a picture with its words to the panel, its lights to the LEDs
    volume_words(f); if (!sound && (mode || now_us() - began_us < 8000000)) add(f, "THE SOUND DID NOT START", 400, 458, 12, 170, ALIGN_MID, 255, 50, 0xff9878);
    if (words_ok) ppa_words_set(p, f->words, f->nwords);
    xSemaphoreTake(flipped, 0); tpk_display_present_async_sized(p, (size_t)f->w, (size_t)f->h, W); offered = true; lights(f);
}
static void flip_wait(void);
static void shot_save(const char* name, uint16_t* p, frame_t* f) {     // shows the picture once more, and writes what the panel got
    if (!shot && !(shot = plat_big(PANEL_W * PANEL_H * 2))) return;
    flip_wait(); shot_to = shot; shot_ask = 1; show(p, f); for (int i = 0; i < 50 && shot_ask != 2; i++) vTaskDelay(1);
    FILE* o = fopen(name, "wb"); if (o) { fwrite(shot, 1, PANEL_W * PANEL_H * 2, o); fclose(o); ESP_LOGI(TAG, "The panel's picture is in %s", name); }
}
static void flip_wait(void) { if (offered) { xSemaphoreTake(flipped, pdMS_TO_TICKS(150)); offered = false; } }       // until the picture before is flipped: the panel's task is then free for the next

// While demo_init() works (some seconds, on both cores): a line with a light that goes along it.
static volatile int loading;        // 1: runs, 2: must stop, 0: gone
static void loading_task(void* arg) {
    (void)arg; const int64_t t0 = now_us(); const int w = words_width(line40, 16, 0);
    for (int i = 0; loading == 1; i++) {
        const float t = (float)(now_us() - t0) / 1e6f, k = .5f - .5f * cosf(t * 1.6f); frame_t f = {.w = W, .h = H}; uint16_t* p = pics[i % 3];
        if (tpk_display_picture_busy(p)) { vTaskDelay(1); continue; }
        add(&f, line40, 400 - w / 2, 216, 16, (int)(70 * smooth(0, .6f, t)), ALIGN_LEFT, 255, 0, 0xffffff | WORD_PLAIN);
        add(&f, "______", 400 - w / 2 + (int)(k * (float)(w - w * 6 / 40)), 216, 16, (int)(255 * smooth(.2f, 1, t)), ALIGN_LEFT, 255, 0, 0xffd890 | WORD_PLAIN);
        add(&f, "MAKING THE LAND, THE SKY AND THE MUSIC", 400, 252, 12, (int)(150 * smooth(.3f, 1.2f, t)), ALIGN_MID, 255, 60, 0xffffff | WORD_PLAIN);
        for (int j = 0; j < 6; j++) { const float d = fabsf(k * 5 - (float)j); f.led[j][0] = (uint8_t)(40 * maxf(0, 1 - d)); f.led[j][1] = (uint8_t)(26 * maxf(0, 1 - d)); f.led[j][2] = (uint8_t)(8 * maxf(0, 1 - d)); }
        if (shot && !shot_ask && t > 1.5f) { shot_to = shot; shot_ask = 1; }        // a test: this picture goes to the card as load.raw
        show(p, &f); vTaskDelay(pdMS_TO_TICKS(40));
    }
    loading = 0; vTaskDeleteWithCaps(NULL);
}

// ---- the keys ----
enum { FILM, CARD, FLY };
enum { GO_LEFT = 1, GO_RIGHT = 2, GO_UP = 4, GO_DOWN = 8, GO_W = 16, GO_S = 32, GO_E = 64, GO_Q = 128, GO_N = 256, GO_M = 512 };
static bool again, fly_key, back_key; static unsigned go; static bool clouds;     // go: the flight's keys that are down
static void keys(QueueHandle_t q) {
    static const struct { uint16_t code, bit; } held[] = {{BSP_INPUT_SCANCODE_ESCAPED_GREY_LEFT, GO_LEFT}, {BSP_INPUT_SCANCODE_ESCAPED_GREY_RIGHT, GO_RIGHT}, {BSP_INPUT_SCANCODE_ESCAPED_GREY_UP, GO_UP}, {BSP_INPUT_SCANCODE_ESCAPED_GREY_DOWN, GO_DOWN},
        {BSP_INPUT_SCANCODE_W, GO_W}, {BSP_INPUT_SCANCODE_S, GO_S}, {BSP_INPUT_SCANCODE_E, GO_E}, {BSP_INPUT_SCANCODE_Q, GO_Q}, {BSP_INPUT_SCANCODE_N, GO_N}, {BSP_INPUT_SCANCODE_M, GO_M}};
    bsp_input_event_t e;
    while (q && xQueueReceive(q, &e, 0) == pdTRUE) {
        if (e.type == INPUT_EVENT_TYPE_ACTION && e.args_action.type == BSP_INPUT_ACTION_TYPE_POWER_BUTTON && e.args_action.state) leave();
        if (e.type == INPUT_EVENT_TYPE_SCANCODE) {
            const unsigned code = e.args_scancode.scancode, key = code & ~(unsigned)BSP_INPUT_SCANCODE_RELEASE_MODIFIER; const bool down = !(code & BSP_INPUT_SCANCODE_RELEASE_MODIFIER);
            for (size_t i = 0; i < sizeof held / sizeof held[0]; i++) if (key == held[i].code) go = down ? go | held[i].bit : go & ~(unsigned)held[i].bit;
            if (down && key == BSP_INPUT_SCANCODE_F) fly_key = true;
            if (down && key == BSP_INPUT_SCANCODE_C) clouds = !clouds;
            if (down && key == BSP_INPUT_SCANCODE_SPACE && mode == CARD) again = true;
        }
        if (e.type != INPUT_EVENT_TYPE_NAVIGATION || !e.args_navigation.state) continue;
        switch (e.args_navigation.key) {
            case BSP_INPUT_NAVIGATION_KEY_ESC: back_key = true; break;
            case BSP_INPUT_NAVIGATION_KEY_F1: again = true; break;
            case BSP_INPUT_NAVIGATION_KEY_VOLUME_UP: tpk_audio_set_volume(tpk_audio_get_volume() + 5); volume_us = now_us(); break;
            case BSP_INPUT_NAVIGATION_KEY_VOLUME_DOWN: tpk_audio_set_volume(tpk_audio_get_volume() - 5); volume_us = now_us(); break;
            default: break;
        }
    }
    tpk_crashlog_progress();
}
// The volume the launcher has, for the speaker or for headphones; 75 when it was never set (its own settings: nvs, "system")
static int launcher_volume(void) {
    bool phones = false; nvs_handle_t h; uint8_t v = 75;
    bsp_input_read_action(BSP_INPUT_ACTION_TYPE_AUDIO_JACK, &phones);
    if (nvs_open("system", NVS_READONLY, &h) == ESP_OK) { nvs_get_u8(h, phones ? "hp.volume" : "speaker.volume", &v); nvs_close(h); }
    ESP_LOGI(TAG, "Volume %u, as the launcher has it for the %s", v, phones ? "headphones" : "speaker");
    return v > 100 ? 100 : v;
}

// ---- the numbers ----
typedef struct { int64_t start, beat; int all, sec; float slowest, worst_at; uint32_t words_most, late0, late_was, worst; tpk_display_stats_t shown; } count_t;
// locked = false: the first picture of a part is not late, whenever it comes.
static void count_start(count_t* c) { memset(c, 0, sizeof *c); c->start = c->beat = now_us(); c->slowest = 1e3f; locked = false; c->late0 = c->late_was = late; tpk_display_get_stats(&c->shown); uint32_t a, b, d, e; ppa_words_take_stats(&a, &b, &d, &e); }
// After each picture. True once a second: the caller writes its line then, and this one the music's and the words'.
static bool count(count_t* c, float* fps) {
    const int64_t n = now_us(); c->all++; c->sec++;
    if (n - c->beat < 1000000) return false;
    *fps = (float)c->sec * 1e6f / (float)(n - c->beat); if (*fps < c->slowest) c->slowest = *fps;
    static uint32_t was; const uint32_t s = song_us; float lead; song_next(&lead); uint32_t us, items, failed, making; ppa_words_take_stats(&us, &items, &failed, &making);
    ESP_LOGI(TAG, "music %.1f %% of a core, %.1f s ahead", (float)(s - was) * 100.0f / (float)(n - c->beat), lead < 999 ? lead : loop_b ? (float)(LOOP_B - LOOP_A) / RATE : maxf(0, T_END - (float)play / RATE)); was = s;     // all that follows is there: the rest of the film, or the flight's round
    if (items || failed) { ESP_LOGI(TAG, "words %.2f ms a picture, %u blends, %u failed, %.2f ms a picture to draw them", (float)us / 1e3f / (float)c->sec, (unsigned)items, (unsigned)failed, (float)making / 1e3f / (float)c->sec); if (us / (uint32_t)c->sec > c->words_most) c->words_most = us / (uint32_t)c->sec; }
    if (late != c->late_was) { ESP_LOGI(TAG, "late %u pictures", (unsigned)(late - c->late_was)); c->late_was = late; }
    c->beat = n; c->sec = 0; return true;
}
extern char _instruction_reserved_start, _instruction_reserved_end, _rodata_reserved_start, _rodata_reserved_end, _iram_start, _data_end;
static int app_kb(void) { return (int)(((&_instruction_reserved_end - &_instruction_reserved_start) + (&_rodata_reserved_end - &_rodata_reserved_start) + (&_data_end - &_iram_start) + 256 + 512) / 1024); }      // the parts of the image, and its headers

// ---- the card after the film ----
static char card_fps[40], card_slow[64], card_size[40];
static void card(frame_t* f, float t) {    // t: seconds the card shows
    static const char* small[] = {card_slow, "TWO CORES, NO GPU, NO DATA", "EVERY PIXEL AND EVERY SAMPLE IS WORKED OUT ON THE BADGE", card_size};
    memset(f, 0, sizeof *f); f->w = W; f->h = H;
    add(f, "FIRST LIGHT", 400, 64, 56, 255, ALIGN_MID, (int)(255 * t / 1.6f), 90, 0xfff0d8 | WORD_PLAIN);
    add(f, card_fps, 400, 176, 24, (int)(255 * smooth(1.2f, 2.0f, t)), ALIGN_MID, 255, 50, 0xffd890 | WORD_PLAIN);
    for (int i = 0; i < 4; i++) add(f, small[i], 400, i ? 258 + i * 30 : 218, 14, (int)((i ? 190 : 210) * smooth(1.6f + (float)i * .3f, 2.4f + (float)i * .3f, t)), ALIGN_MID, 255, i ? 30 : 50, (i ? 0xa8c8ff : 0xffffff) | WORD_PLAIN);
    add(f, "F1: AGAIN      F: FLY      ESC: LAUNCHER", 400, 430, 14, (int)(170 * smooth(3.2f, 4, t)), ALIGN_MID, 255, 60, 0xffffff | WORD_PLAIN);
    const float glow = .5f + .5f * sinf(t * 1.3f); for (int i = 0; i < 6; i++) { f->led[i][0] = (uint8_t)(10 + 22 * glow); f->led[i][1] = (uint8_t)(6 + 13 * glow); f->led[i][2] = (uint8_t)(1 + 3 * glow); }
    f->keys = (uint8_t)(12 + 10 * glow);
}

static void film_task(void* arg) {
    (void)arg; QueueHandle_t q = NULL; bsp_input_get_queue(&q); uint16_t* last = NULL; int64_t a = now_us(); int vol = -1;
    ESP_LOGI(TAG, "Start; internal %u free, largest %u", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
    for (int i = 0; i < 3; i++) if (!(pics[i] = tpk_display_alloc_buffer(W, H))) { ESP_LOGE(TAG, "No memory for the pictures"); leave(); }
    if (tpk_display_init(W, H) != ESP_OK) { ESP_LOGE(TAG, "The screen failed"); leave(); }
    if (!(flipped = xSemaphoreCreateBinary())) { ESP_LOGE(TAG, "No memory"); leave(); }
    words_ok = ppa_words_init(); tpk_display_set_overlay(panel_hook, NULL); words_budget(12000);
    { FILE* f = fopen(DATA_DIR "/autorun.txt", "r"); float b = 0, c = T_END; int v = 15; char what[16] = "", list[96] = "";     // a test with nobody at the badge, once
      if (f) { const int k = fscanf(f, "%f %f %d %15s %95s", &b, &c, &v, what, list); fclose(f);
        for (char* at = list; *at && nshots < SHOTS && strstr(what, "shot");) { char* end; shots_at[nshots] = strtof(at, &end); if (end == at) break; nshots++; at = *end == ',' ? end + 1 : end; } remove(DATA_DIR "/autorun.txt"); if (k >= 2 && c > b) { from_s = b; to_s = c; timed = true; timed_fly = strstr(what, "fly"); timed_shot = timed_card = strstr(what, "shot"); timed_mute = strstr(what, "mute"); timed_twice = strstr(what, "twice"); vol = v; if (strstr(what, "bench")) ppa_words_bench(); ESP_LOGI(TAG, "AUTORUN %.1f to %.1f s, volume %d%s%s", b, c, v, timed_fly ? ", then a flight" : "", timed_shot ? ", with the panel's pictures" : ""); } } }
    // The sound and the other tasks start before demo_init() takes the internal RAM it wants: when that is
    // short the pictures get slower, but the film has its sound. The music starts to be made now, and the
    // panel shows that the badge works, while the land is made.
    const uint32_t at = (uint32_t)(from_s * RATE), first = at / PART_FRAMES < PARTS - 1 ? at / PART_FRAMES : PARTS - 1;      // the part where the film starts, and the next: 19 to 38 s of music
    for (uint32_t c = first; c < PARTS && c < first + 2; c++) song[c] = plat_big((PART_FRAMES + 2 * EDGE) * 4);
    made = plat_big(PIECES); play = (uint32_t)(from_s * RATE); tpk_audio_set_volume(vol >= 0 ? vol : launcher_volume());
    sound = !timed_mute && song[first] && made && tpk_audio_start(fill) == ESP_OK && xTaskCreatePinnedToCoreWithCaps(song_task, "song", 16384, NULL, 2, NULL, tskNO_AFFINITY, MALLOC_CAP_SPIRAM) == pdPASS;
    if (!sound) ESP_LOGE(TAG, "The sound did not start: the film plays without it");
    if (timed_shot) shot = plat_big(PANEL_W * PANEL_H * 2);
    loading = 1; if (xTaskCreatePinnedToCoreWithCaps(loading_task, "loading", 4096, NULL, 7, NULL, 0, MALLOC_CAP_SPIRAM) != pdPASS) loading = 0;
    leds_run = 1; if (xTaskCreatePinnedToCoreWithCaps(leds_task, "leds", 3072, NULL, 2, NULL, 0, MALLOC_CAP_SPIRAM) != pdPASS) leds_run = 0;
    ESP_LOGI(TAG, "Tasks started; internal %u free, largest %u; PSRAM %u free, largest %u", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM));
    if (!demo_init()) { ESP_LOGE(TAG, "The memory failed"); leave(); }
    { int w[5]; char line[200]; int n = 0; for (int k = 0;; k++) { const bool more = demo_ways(k, w); if (n && (!more || k % 5 == 0)) { ESP_LOGI(TAG, "ways%s", line); n = 0; } if (!more) break; n += snprintf(line + n, sizeof line - (size_t)n, " %d:%d,%d,%d,%d,%d", k, w[0], w[1], w[2], w[3], w[4]); } }      // the same lines as the PC's: the badge found the same places. Five shots a line: the log cuts a line at 255 letters
    ESP_LOGI(TAG, "Ready in %d ms; internal %u free, largest %u; PSRAM %u free, %u at the least, largest %u", (int)((now_us() - a) / 1000), (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM));
    for (uint32_t c = 0; sound && c < PARTS; c++) if (!song[c] && !(song[c] = plat_big((PART_FRAMES + 2 * EDGE) * 4))) ESP_LOGE(TAG, "No memory for a part of the music: no sound from %.0f to %.0f s", (float)(c * PART_FRAMES) / RATE, (float)((c + 1) * PART_FRAMES) / RATE);        // the rest of the song's buffer
    for (int i = 0; i < nshots; i++) shots[i] = plat_big(PANEL_W * PANEL_H * 2);
    if (loading) { loading = 2; while (loading) vTaskDelay(1); }
    tpk_display_present_wait_ms(500);
    if (shot_ask == 2) { FILE* o = fopen(DATA_DIR "/load.raw", "wb"); if (o) { fwrite(shot, 1, PANEL_W * PANEL_H * 2, o); fclose(o); } }
    shot_ask = 0;
    snprintf(card_size, sizeof card_size, "ALL OF IT IS %d KB", app_kb()); snprintf(card_fps, sizeof card_fps, "NO FILM YET"); card_slow[0] = 0;
    for (mode = FILM;;) {
        frame_t fr; float fps = 0;
        if (mode == FILM) {
            vTaskDelay(pdMS_TO_TICKS(100)); play_from(from_s, false); again = fly_key = back_key = false; if (timed_shot) volume_us = now_us();
            count_t c; count_start(&c); float t = 0, lead = 2.5f * (float)refresh_us / 1e6f; const uint32_t gaps0 = gaps, hurries0 = hurries; int shot_i = 0;
            while ((t = maxf(film_time() + lead, from_s)) < to_s && !again && !fly_key && !back_key) {       // a picture for the moment at which it will show
                keys(q); uint16_t* p = free_picture(last); const int64_t m = now_us(); demo_frame(p, t, &fr); const uint32_t took = (uint32_t)(now_us() - m); if (took > c.worst) { c.worst = took; c.worst_at = t; }
                flip_wait(); if (shot_i < nshots && t >= shots_at[shot_i]) { if (shots[shot_i]) { shot_to = shots[shot_i]; shot_ask = 1; } shot_i++; }       // a test: the panel's task keeps this picture
                show(p, &fr); last = p; lead = ahead();
                if (count(&c, &fps)) ESP_LOGI(TAG, "t %.1f: %.1f fps, all %.1f: sky %.1f land %.1f space %.1f things %.1f glow %.1f ms", t, fps, stats.all / 1e3f, stats.sky / 1e3f, stats.land / 1e3f, stats.space / 1e3f, stats.obj / 1e3f, stats.glow / 1e3f);
            }
            const float secs = (float)(now_us() - c.start) / 1e6f, mean = c.all / maxf(secs, .01f); tpk_display_stats_t d; tpk_display_get_stats(&d); playing = false;
            if (back_key) leave();
            if (c.slowest > 999) c.slowest = mean;
            ESP_LOGI(TAG, "RESULT %d pictures in %.1f s: %.1f a second, %u late, the slowest second %.1f, the slowest picture %.1f ms at %.2f s", c.all, secs, mean, (unsigned)(late - c.late0), c.slowest, c.worst / 1e3f, c.worst_at);
            ESP_LOGI(TAG, "RESULT %u pictures replaced before the panel showed them, %u shown; the words took at most %.2f ms a picture", (unsigned)(d.replaced - c.shown.replaced), (unsigned)(d.presented - c.shown.presented), c.words_most / 1e3f);
            ESP_LOGI(TAG, "RESULT music: %u times no sound was ready, %u times it had to hurry", (unsigned)(gaps - gaps0), (unsigned)(hurries - hurries0));
            ESP_LOGI(TAG, "RESULT internal RAM %u free, %u at the least, largest block %u; PSRAM %u free; the app is %d KB", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), app_kb());
            ESP_LOGI(TAG, "RESULT stacks, bytes never used: film %u, helper %u", (unsigned)uxTaskGetStackHighWaterMark(film), (unsigned)uxTaskGetStackHighWaterMark(helper));
            snprintf(card_fps, sizeof card_fps, "%.1f PICTURES A SECOND", mean); snprintf(card_slow, sizeof card_slow, "%u OF %d CAME LATE, THE SLOWEST SECOND HAD %.1f", (unsigned)(late - c.late0), c.all, c.slowest); tpk_sdlog_sync();
            if (timed_shot && last) shot_save(DATA_DIR "/shot.raw", last, &fr);
            for (int i = 0; i < shot_i; i++) if (shots[i]) { char name[48]; snprintf(name, sizeof name, DATA_DIR "/shot-%03d.raw", (int)(shots_at[i] + .5f)); FILE* o = fopen(name, "wb"); if (o) { fwrite(shots[i], 1, PANEL_W * PANEL_H * 2, o); fclose(o); ESP_LOGI(TAG, "The panel's picture at %.1f s is in %s", shots_at[i], name); } }
            nshots = 0;
            if (timed_twice && !timed_fly) { timed_twice = false; again = true; }       // a test: as if F1 was pressed at the end
            mode = again ? FILM : fly_key || timed_fly ? FLY : CARD; if (again) from_s = 0, to_s = T_END;
            if (timed && !again && !timed_fly && !timed_card) { ESP_LOGI(TAG, "AUTORUN done"); vTaskDelay(pdMS_TO_TICKS(1500)); leave(); }
        } else if (mode == CARD) {
            again = fly_key = back_key = false; const int64_t t0 = now_us();
            while (!again && !fly_key && !back_key) {
                keys(q); uint16_t* p = free_picture(last); memset(p, 0, W * H * 2); card(&fr, (float)(now_us() - t0) / 1e6f); flip_wait(); show(p, &fr); last = p;
                if (timed && now_us() - t0 > 5000000) { shot_save(DATA_DIR "/card.raw", last, &fr); ESP_LOGI(TAG, "AUTORUN done"); vTaskDelay(pdMS_TO_TICKS(1500)); leave(); }
            }
            if (back_key) leave();
            mode = again ? FILM : FLY; from_s = 0; to_s = T_END;
        } else {            // a flight of one's own, to the drop's music
            static const char* help[] = {"ARROWS: TURN, CLIMB      W S: SPEED      E Q: LOOK", "N M: THE SUN      C: CLOUDS      F OR ESC: BACK"};
            const uint32_t gaps0 = gaps, hurries0 = hurries; play_from(T_DAWN, true); again = fly_key = back_key = false; go = 0; clouds = false; demo_fly_start();
            count_t c; count_start(&c); const int64_t t0 = now_us(); float lead = 2.5f * (float)refresh_us / 1e6f; int64_t was = t0;
            while (!again && !fly_key && !back_key) {
                keys(q); const int64_t n = now_us(), at = n + (int64_t)(lead * 1e6f); const float dt = clampf((float)(at - was) / 1e6f, .001f, .1f), age = (float)(n - t0) / 1e6f;      // at: when this picture will show
                stick_t s = {(float)!!(go & GO_RIGHT) - (float)!!(go & GO_LEFT), (float)!!(go & GO_UP) - (float)!!(go & GO_DOWN), (float)!!(go & GO_W) - (float)!!(go & GO_S), (float)!!(go & GO_N) - (float)!!(go & GO_M), (float)!!(go & GO_E) - (float)!!(go & GO_Q), clouds};
                if (timed) { s.turn = .5f * sinf(age * .5f); s.climb = age > 6 && age < 10 ? 1 : age > 13 && age < 16 ? -1 : 0; s.later = age > 4 && age < 14 ? 1 : 0; s.faster = age > 10 ? 1 : 0; s.clouds = age > 16; if (age > 20) break; }      // a test: a slow turn, a climb, later
                float t = maxf(film_time() + lead, T_DAWN); if (t >= T_DAY) t -= T_DAY - T_DAWN;
                uint16_t* p = free_picture(last); const int64_t m = now_us(); demo_fly(p, dt, &s, t, &fr); was = at; const uint32_t took = (uint32_t)(now_us() - m); if (took > c.worst) c.worst = took;
                if (age < 8 && (!timed || timed_shot)) for (int i = 0; i < 2; i++) add(&fr, help[i], 400, 418 + i * 26, 14, (int)(230 * smooth(0, .5f, age) * (1 - smooth(7, 8, age))), ALIGN_MID, 255, 40, 0xffffff);
                flip_wait(); show(p, &fr); last = p; lead = ahead();
                if (timed_shot && age > 5) { shot_save(DATA_DIR "/fly.raw", last, &fr); timed_shot = false; }
                if (count(&c, &fps)) ESP_LOGI(TAG, "fly %.1f: %.1f fps, all %.1f: sky %.1f land %.1f space %.1f things %.1f glow %.1f ms", age, fps, stats.all / 1e3f, stats.sky / 1e3f, stats.land / 1e3f, stats.space / 1e3f, stats.obj / 1e3f, stats.glow / 1e3f);
            }
            const float secs = (float)(now_us() - c.start) / 1e6f; playing = false;
            ESP_LOGI(TAG, "RESULT flight: %d pictures in %.1f s: %.1f a second, %u late, the slowest second %.1f, the slowest picture %.1f ms", c.all, secs, c.all / maxf(secs, .01f), (unsigned)(late - c.late0), c.slowest > 999 ? 0 : c.slowest, c.worst / 1e3f);
            ESP_LOGI(TAG, "RESULT flight's music: %u times no sound was ready, %u times it had to hurry", (unsigned)(gaps - gaps0), (unsigned)(hurries - hurries0)); tpk_sdlog_sync();
            if (timed_twice) { timed_twice = timed_fly = false; again = true; }       // a test, "fly+twice": the film after the flight, as F then F1
            else if (timed && !timed_card) { ESP_LOGI(TAG, "AUTORUN done"); vTaskDelay(pdMS_TO_TICKS(1500)); leave(); }
            mode = again ? FILM : CARD; from_s = 0; to_s = T_END;
        }
    }
}
void app_main(void) {
    const bool crashed = tpk_crashlog_pending(); esp_err_t r = nvs_flash_init();
    if (r == ESP_ERR_NVS_NO_FREE_PAGES || r == ESP_ERR_NVS_NEW_VERSION_FOUND) ESP_LOGW(TAG, "NVS: %s", esp_err_to_name(r));
    const bsp_configuration_t cfg = {.display = {.requested_color_format = BSP_DISPLAY_COLOR_FORMAT_16_565RGB, .num_fbs = 2}};
    if ((r = bsp_device_initialize(&cfg)) != ESP_OK) { ESP_LOGE(TAG, "BSP: %s", esp_err_to_name(r)); return; }
    bool disk = false; for (int i = 0; i < 3 && !disk; i++) { disk = bsp_storage_mount(BSP_STORAGE_TYPE_SDCARD, "/sd") == ESP_OK; if (!disk) vTaskDelay(pdMS_TO_TICKS(300)); }
    if (disk) { mkdir(DATA_DIR, 0777); tpk_sdlog_start(DATA_DIR "/log.txt", DATA_DIR "/log.old.txt"); }
    char elf[17]; esp_app_get_elf_sha256(elf, sizeof elf); ESP_LOGI(TAG, "First Light %s, ELF %s, card %d", esp_app_get_description()->version, elf, disk);
    tpk_crashlog_report(); tpk_sdlog_flush();
    if (crashed) { tpk_sdlog_stop(); bsp_device_restart_to_launcher(); return; }
    tpk_crashlog_watch();
    if (xTaskCreatePinnedToCore(helper_task, "helper", 12288, NULL, 5, &helper, 1) != pdPASS || xTaskCreatePinnedToCore(film_task, "film", 16384, NULL, 5, &film, 0) != pdPASS) ESP_LOGE(TAG, "No memory for the tasks");
}
