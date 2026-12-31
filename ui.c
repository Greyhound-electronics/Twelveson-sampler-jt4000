/* Debounced controls and larger lettering; see jt_ui.h. */
#include "jt_ui.h"
#include "jt4000.h"

/* ---- the interrupt's side: jt_scan_start calls this every 4 ms with the touch keys ---- */
#define DIRECT_ON 2                                 /* OSC and SETTINGS, wired to the processor: 4 ms */
#define DIRECT_OFF 5
#define KEY_ON 3                                    /* a touch key: there in three readings, 8 ms from first to last */
#define KEY_OFF 5
static volatile uint8_t held_now, went_down, went_up;
static volatile uint16_t keys_now, keys_down, keys_up, ticks;
static uint8_t quiet[UI_BUTTONS], count[JT_KEYBOARD_KEYS];

static void button(int i, bool on) {
    uint8_t m = (uint8_t)UI_BIT(i);
    if (on == !!(held_now & m)) return;
    held_now ^= m;
    if (on) went_down |= m; else went_up |= m;
}
static void direct(int i, bool raw) {               /* quiet[] counts readings that disagree with the state */
    bool on = held_now >> i & 1;
    if (raw == on) quiet[i] = 0;
    else if (++quiet[i] >= (raw ? DIRECT_ON : DIRECT_OFF)) { quiet[i] = 0; button(i, raw); }
}
void jt_ui_sample(int keyboard) {
    ticks++;
    direct(UI_OSC, jt_button_osc());
    direct(UI_SETTINGS, jt_button_settings());
    if (keyboard < 0) return;
    for (int k = 0; k < JT_KEYBOARD_KEYS; k++) {    /* each key by itself: a chord's fingers never land together */
        uint16_t m = (uint16_t)(1u << k);
        bool raw = keyboard & JT_KEYBOARD_BIT(k), on = keys_now & m;
        if (raw == on) { count[k] = 0; continue; }
        if (++count[k] < (raw ? KEY_ON : KEY_OFF)) continue;
        count[k] = 0;
        keys_now ^= m;
        if (raw) keys_down |= m; else keys_up |= m;
    }
}

/* ---- LFO, FILTER, AMP, ARP and SELECT's push, behind the LED/key chip: jt_keys_raw from the main loop, as
 * every example does, and at their pace ----
 *
 * On a real JT-4000M the examples' buttons work (asked every 14 ms in override, 22 to 38 in groove, 36 in demo),
 * and the same chip read from scan.c's interrupt never showed one. So this is their function, called as they
 * call it, and the interrupt stands still meanwhile. */
#define CHIP_PAUSE 7                                /* ticks of 4 ms between two readings: 33 ms from one to the next */
#define CHIP_OFF 2                                  /* readings without it before a button counts as let go */
static uint16_t asked;

static void chip_poll(void) {
    static const uint8_t KEY[UI_BUTTONS] = {[UI_LFO] = JT_KEY_LFO, [UI_FILTER] = JT_KEY_FILTER, [UI_AMP] = JT_KEY_AMP,
                                            [UI_ARP] = JT_KEY_ARP, [UI_SELECT] = JT_KEY_SELECT};
    if ((uint16_t)(ticks - asked) < CHIP_PAUSE) return;
    jt_scan_hold();
    uint8_t k = jt_keys_raw(0);
    jt_scan_release();
    asked = ticks;                                  /* the pause runs from the end of the reading */
    if (k == 0xFF) return;                          /* nobody answered: a line held high, not six fingers */
    jt_irq_off();
    for (int i = 0; i < UI_BUTTONS; i++) {
        if (!KEY[i]) continue;
        if (k & KEY[i]) { quiet[i] = 0; button(i, true); }                      /* the chip has debounced it: one yes is a press */
        else if ((held_now >> i & 1) && ++quiet[i] >= CHIP_OFF) { quiet[i] = 0; button(i, false); }
    }
    jt_irq_on();
}

/* ---- the main loop's side ---- */
static int32_t enc_last;

/* One change a call for each control, so that a tap that came and went between two calls is still a
 * press in this one and a release in the next. */
void jt_ui_poll(jt_ui_t *u) {
    static uint16_t turned;
    chip_poll();
    jt_irq_off();
    uint8_t now = held_now, dn = went_down, up = went_up;
    uint16_t keys = keys_now, kdn = keys_down, kup = keys_up, t = ticks;
    went_down = went_up = 0;
    keys_down = keys_up = 0;
    jt_irq_on();

    u->pressed = (uint8_t)(~u->held & (now | dn));
    u->released = (uint8_t)(u->held & (~now | up));
    u->held ^= u->pressed | u->released;
    u->down = (uint16_t)(~u->keys & (keys | kdn));
    u->up = (uint16_t)(u->keys & (~keys | kup));
    u->keys ^= u->down | u->up;

    int32_t steps = (jt_encoder() - enc_last) / 8;  /* one click is 8 counts; the remainder stays */
    enc_last += steps * 8;
    u->turn = (int)steps;
    if (steps) {
        u->fast = (uint16_t)(t - turned) <= 7 || steps > 1 || steps < -1;       /* less than 30 ms since the click before */
        turned = t;
    }
}

void jt_ui_start(jt_ui_t *u) {
    jt_scan_start(jt_ui_sample);
    jt_delay_ms(80);                                /* the first readings can show every button held */
    asked = (uint16_t)(ticks - CHIP_PAUSE);
    jt_ui_poll(u);
    u->held = held_now;
    u->keys = keys_now;
    u->pressed = u->released = 0;
    u->down = u->up = 0;
    u->turn = 0;
    enc_last = jt_encoder();
}

void jt_knob_park(jt_knob_t *k, int pot) { k->anchor = (int16_t)jt_pot(pot); k->owns = false; }

bool jt_knob_read(jt_knob_t *k, int pot, int max, int *value) {
    int raw = jt_pot(pot), d = raw - k->anchor;
    if (!k->owns && (d > 90 || d < -90)) { k->owns = true; k->anchor = -1000; }
    if (!k->owns) return false;
    /* once it owns the value, follow it with a little hysteresis: the converter's last bits move */
    if (raw - k->anchor < 12 && raw - k->anchor > -12) return false;
    k->anchor = (int16_t)raw;
    int v = (raw - 24) * (max + 1) / 4000;
    *value = v < 0 ? 0 : v > max ? max : v;
    return true;
}

/* ---- drawing ---- */
void jt_box(int x, int y, int w, int h, bool on) {
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++) jt_oled_pixel(i, j, on);
}
void jt_frame(int x, int y, int w, int h) {
    jt_box(x, y, w, 1, true);
    jt_box(x, y + h - 1, w, 1, true);
    jt_box(x, y, 1, h, true);
    jt_box(x + w - 1, y, 1, h, true);
}
int jt_len(const char *s) { int n = 0; while (s[n]) n++; return n; }

void jt_text_tall(int x, int y, const char *s) {
    for (; *s; s++, x += 8)
        for (int r = 0; r < 16; r++)
            for (int c = 0; c < 8; c++)
                if (jt_font[jt_glyph(*s)][r >> 1] >> c & 1) jt_oled_pixel(x + c, y + r, true);
}
void jt_text_value(int x, int y, int w, const char *s) {
    if (jt_len(s) * 16 <= w) jt_oled_text_big(x, y, s, 2);
    else jt_text_tall(x, y, s);
}
void jt_text_mid(int y, const char *s) { jt_oled_text((JT_OLED_W - 8 * jt_len(s)) / 2, y, s); }

char *jt_put(char *p, const char *s) { while (*s) *p++ = *s++; *p = 0; return p; }
char *jt_num(char *p, int v) {
    char d[8];
    int n = 0;
    if (v < 0) { *p++ = '-'; v = -v; }
    do { d[n++] = (char)('0' + v % 10); v /= 10; } while (v && n < 8);
    while (n) *p++ = d[--n];
    *p = 0;
    return p;
}
char *jt_num2(char *p, int v) { *p++ = (char)('0' + v / 10 % 10); *p++ = (char)('0' + v % 10); *p = 0; return p; }
