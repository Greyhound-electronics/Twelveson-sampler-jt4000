/* The hardware layer without threads or stack switching, for firmwares written as
 * app_init() + app_loop() (examples/juniper6, examples/twelveson).
 *
 * host.c runs a firmware's main() beside the sound and needs a thread, or in the browser
 * WebAssembly stack switching. Here the caller pulls sound and every LOOP_MS of it calls
 * app_loop() once, so the same file works in any browser and in a test script, and runs the
 * same way every time.
 *
 * What is not the real thing: the timing inside a block, USB, and the analog filter, a
 * digital stand-in taken from host.c. The DAC's rate is honoured (jt_audio_rate): its held
 * steps are averaged over each output sample, so the images a 26 kHz DAC leaves above
 * 13 kHz are heard here as they are on the synth. */
#include <string.h>

#include "jt4000.h"
#include "jt_dsp.h"

void app_init(void);
void app_loop(void);

extern uint8_t jt_oled_fb[JT_OLED_W * JT_OLED_H / 8];
static uint8_t front[sizeof jt_oled_fb], leds;
static bool inverted;
static unsigned flushes;
static uint16_t cutoff = 1000, resonance;
static uint8_t in_buttons, in_keys;
static uint16_t in_keyboard, in_pot[2] = {4095, 0};
static int32_t in_encoder;
uint8_t jt_step_midi_queue[64][4];          /* not static: a test writes SysEx pieces into it */
#define midi_q jt_step_midi_queue
static unsigned midi_r;
unsigned jt_step_midi_w;
#define midi_w jt_step_midi_w
static jt_audio_fn render;
static float rate = (float)JT_SAMPLE_RATE;
uint32_t jt_clock_hz = 170000000;

#define LOOP_MS 3.0f                        /* the main loop's turn on the synth, about */
#define OUT_RATE 32000.0f

void jt_init(void) {}
void jt_usb_init(void) {}
void jt_midi_socket_init(void) {}
void jt_poll_escape(void) {}
int jt_board(void) { return JT_BOARD_MICRO; }
void jt_delay_ms(uint32_t ms) { (void)ms; }
void jt_reset(void) {}
void jt_enter_update_mode(void) {}
void jt_irq_off(void) {}
void jt_irq_on(void) {}
bool jt_button_osc(void) { return in_buttons & 1; }
bool jt_button_settings(void) { return in_buttons & 2; }
void jt_leds(uint8_t m) { leds = m; }
void jt_leds_raw(uint8_t a, uint8_t b) { (void)b; leds = a; }
uint16_t jt_pot(int n) { return n == JT_ADC_KEYBOARD ? (in_keyboard ? 52 : 4095) : n >= 0 && n < 2 ? in_pot[n] : 0; }
uint16_t jt_keyboard(void) { return in_keyboard; }

/* The touch keyboard's timer (src/scan.c), every 4 ms of sound. */
static jt_scan_fn scan;
static float until_scan, clock_ms;
void jt_scan_start(jt_scan_fn fn) { scan = fn; }
void jt_scan_hold(void) {}
void jt_scan_release(void) {}

/* The button chip as the real one behaves: asking for the buttons clears them and starts its debounce over,
 * so a button is there only if it has been down, and nobody has asked, for chip_ms. */
static float chip_ms = 14.0f, asked_ms, down_ms[8];
void jt_step_chip(float ms) { chip_ms = ms; }
uint8_t jt_keys_raw(uint8_t out[6]) {
    uint8_t k = 0;
    for (int i = 0; i < 8; i++) if ((in_keys >> i & 1) && clock_ms - (down_ms[i] > asked_ms ? down_ms[i] : asked_ms) >= chip_ms) k |= (uint8_t)(1 << i);
    asked_ms = clock_ms;
    if (out) { memset(out, 0, 6); out[0] = k; }
    return k;
}
static void panel(float ms) {
    static uint8_t was;
    clock_ms += ms;
    for (int i = 0; i < 8; i++) if ((in_keys & ~was) >> i & 1) down_ms[i] = clock_ms;
    was = in_keys;
    if (!scan || (until_scan -= ms) > 0.0f) return;
    until_scan += 4.0f;
    scan(in_keyboard);
}
int jt_keyboard_lowest(uint16_t bits) {
    for (int k = 0; k < JT_KEYBOARD_KEYS; k++) if (bits & JT_KEYBOARD_BIT(k)) return k;
    return -1;
}
int32_t jt_encoder(void) { return in_encoder; }
void jt_audio_init(jt_audio_fn fn) { render = fn; }
void jt_audio_rate(float hz) { rate = hz; }
void jt_filter(uint16_t c, uint16_t r) { cutoff = c > 1000 ? 1000 : c; resonance = r > 1000 ? 1000 : r; }
void jt_oled_invert(bool on) { inverted = on; }
void jt_oled_flush(void) { memcpy(front, jt_oled_fb, sizeof front); flushes++; }
bool jt_oled_send(void) {                   /* one piece a turn, as on the synth */
    for (unsigned i = 0; i < sizeof front; i++)
        if (front[i] != jt_oled_fb[i]) {
            unsigned end = (i | 127) + 1 < i + 64 ? (i | 127) + 1 : i + 64;
            for (; i < end; i++) front[i] = jt_oled_fb[i];
            flushes++;
            return true;
        }
    return false;
}

static uint8_t eeprom[0x8000];
static int eeprom_at = -1;
static bool eeprom_ready;
static void eeprom_blank(void) { if (!eeprom_ready) { memset(eeprom, 0xFF, sizeof eeprom); eeprom_ready = true; } }
bool jt_i2c_write(uint8_t a, const uint8_t *d, int n) {
    if (a != 0x50 || n < 2) return true;
    eeprom_blank();
    eeprom_at = (d[0] << 8 | d[1]) & 0x7FFF;
    for (int i = 2; i < n; i++) eeprom[(eeprom_at & ~63) | ((eeprom_at + i - 2) & 63)] = d[i];
    return true;
}
bool jt_i2c_read(uint8_t a, uint8_t *d, int n) {
    eeprom_blank();
    for (int i = 0; i < n; i++) d[i] = a == 0x50 && eeprom_at >= 0 ? eeprom[(eeprom_at + i) & 0x7FFF] : 0xFF;
    return true;
}

bool jt_midi_get(uint8_t ev[4]) {
    if (midi_r == midi_w) return false;
    memcpy(ev, midi_q[midi_r++ % 64], 4);
    return true;
}
void jt_midi_send(uint8_t a, uint8_t b, uint8_t c) { (void)a; (void)b; (void)c; }
void jt_midi_send_sysex(const uint8_t *m, int n) { (void)m; (void)n; }

/* The last 64 KiB + of flash as the firmware sees it: the page or the test puts a sample kit here. */
uint8_t jt_host_flash[0x18000] __attribute__((aligned(8)));
const uint8_t *jt_flash_at(uint32_t at) { return jt_host_flash + at; }
static uint32_t *const trailer = (uint32_t *)(void *)(jt_host_flash + 0x17FF0);         /* length, sum, marker */
bool jt_flash_open(void *page) {                    /* src/flash.c does this with the page's erase in between */
    if (trailer[0] < 0x10800) return true;
    if (trailer[0] > 0x17FF0 || trailer[2] != 0xEFACEFAC) return false;
    memset(page, 0x55, 2048);                       /* the caller's memory is used: nothing may count on it */
    trailer[0] = 0x10000; trailer[1] = 0;
    for (int i = 0; i <= 0x10000; i++) trailer[1] += jt_host_flash[i];
    return true;
}
bool jt_flash_erase(uint32_t at, int pages) { if (trailer[0] >= 0x10800) return false; memset(jt_host_flash + at, 0xFF, (size_t)pages * 2048); return true; }
bool jt_flash_write(uint32_t at, const void *d, int n) { if (trailer[0] >= 0x10800) return false; memcpy(jt_host_flash + at, d, (size_t)n); return true; }
static void (*usb_take)(const int16_t *, int);
static bool usb_open;
bool jt_usb_audio_streaming(void) { return usb_open; }
void jt_usb_audio_init(void (*fn)(const int16_t *, int)) { usb_take = fn; }

/* ---- what the page or the test calls ---- */
void jt_step_start(void) { app_init(); }
void jt_step_input(int buttons, int keys, int keyboard, int pot0, int pot1, int enc) {
    in_buttons = (uint8_t)buttons; in_keys = (uint8_t)keys; in_keyboard = (uint16_t)keyboard;
    in_pot[0] = (uint16_t)pot0; in_pot[1] = (uint16_t)pot1; in_encoder = enc;
}
void jt_step_midi(int s, int a, int b) {
    uint8_t *e = midi_q[midi_w++ % 64];
    e[0] = (uint8_t)(s >> 4); e[1] = (uint8_t)s; e[2] = (uint8_t)a; e[3] = (uint8_t)b;
}
/* one millisecond (48 frames, stereo) of what a computer would send; frames = 0 closes the stream */
void jt_step_usb_audio(const int16_t *stereo, int frames) {
    usb_open = frames > 0;
    if (frames && usb_take) usb_take(stereo, frames);
}
uint8_t *jt_step_flash(void) { return jt_host_flash; }
uint8_t *jt_step_eeprom(void) { eeprom_blank(); return eeprom; }
int jt_step_leds(void) { return leds; }
static uint8_t pixels[JT_OLED_W * JT_OLED_H];
uint8_t *jt_step_display(void) {
    for (int i = 0; i < JT_OLED_W * JT_OLED_H; i++) {
        int x = i % JT_OLED_W, y = i / JT_OLED_W;
        pixels[i] = (uint8_t)((front[x + (y >> 3) * JT_OLED_W] >> (y & 7) & 1) ^ inverted);
    }
    return pixels;
}
unsigned jt_step_flushes(void) { return flushes; }

static float analog(float x) {
    static float z[4], g_now;
    float hz = 30.0f * jt_exp2((float)cutoff * 0.0095f);
    if (hz > 14000.0f) hz = 14000.0f;
    float w = 3.14159f * hz / OUT_RATE, w2 = w * w;
    float g = w * (1.0f + w2 * (0.33333f + w2 * (0.13333f + w2 * 0.05397f)));
    g_now += (g / (1.0f + g) - g_now) * 0.01f;
    float G = g_now, k = 4.0f * (float)resonance * 0.001f;
    float back = (1.0f - G) * (G * G * G * z[0] + G * G * z[1] + G * z[2] + z[3]);
    float u = jt_softclip((x * (1.0f + 0.4f * k) - k * back) / (1.0f + k * G * G * G * G));
    for (int s = 0; s < 4; s++) { float v = G * (u - z[s]); u = v + z[s]; z[s] = u + v; }
    return u;
}

static int16_t block[JT_AUDIO_BLOCK];
static int at = JT_AUDIO_BLOCK;
static float until_loop;
static float next_sample(void) {
    if (at >= JT_AUDIO_BLOCK) {
        memset(block, 0, sizeof block);
        if (render) render(block, JT_AUDIO_BLOCK);
        at = 0;
        float ms = (float)JT_AUDIO_BLOCK * 1000.0f / rate;
        panel(ms);
        until_loop -= ms;
        if (until_loop <= 0.0f) { until_loop += LOOP_MS; app_loop(); }
    }
    return (float)block[at++] * (1.0f / 32768.0f);
}

/* `frames` samples at 32 kHz; raw != 0 leaves the analog filter out (for measuring). */
static int16_t buffer[4096];
int16_t *jt_step_audio(int frames, int raw) {
    static float held, left;                /* the DAC's present step, and how much of it is still to come */
    float per = OUT_RATE / rate;            /* one DAC sample in output samples */
    if (frames > 4096) frames = 4096;
    for (int i = 0; i < frames; i++) {
        float need = 1.0f, sum = 0.0f;
        while (need > 0.0f) {
            if (left <= 1e-6f) { held = next_sample(); left = per; }
            float t = left < need ? left : need;
            sum += held * t;
            left -= t;
            need -= t;
        }
        buffer[i] = (int16_t)((raw ? sum : analog(sum)) * 32000.0f);
    }
    return buffer;
}
