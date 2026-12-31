/* Whole kits over USB, both ways: the web page (web/taller/usb.js) asks, this answers.
 *
 * A message is F0 7D 12, what, a number that comes back with the answer, bytes packed 7 in 8, F7. The page
 * waits for each answer before it asks again. An answer's `what` has 0x40 added, and its first byte is 0 when
 * it went well. Addresses are 3 bytes, low first, in one of three places: 0 the image, 1 the patterns as they
 * are in RAM, 2 the settings (main.c, settings_t).
 *
 *   1            -> protocol, code end (3), kit id (4), bytes of patterns (2), of settings (2), 5: it knows squeezed samples, and several kits
 *   2 0, address -> CRC-32 of that 2 KiB page: the page sends only what differs, and checks all of it at the end
 *   3 place, address                -> 128 bytes
 *   4            sound off; the kit's page is erased, so that no pad plays what is being replaced
 *   5 place, address, bytes         up to 256; the first block of a page erases it
 *   6 flags      done: 1 patterns came, 2 settings came. Both are saved
 *   7            give up
 *
 * Samples may lie under the 64 KiB that the bootloader always sums. From the first page written there until the
 * sum is put right again (6, 7, or six seconds without a word) the synth would not start if it were switched
 * off: it would come up in update mode and want its .bin, as after any flash cut short. */
#include "twelveson.h"
#ifdef JT_HOST
bool xfer_work(uint32_t t) { (void)t; return false; }
void xfer_init(void) {}
#else
#include "jt4000.h"

#define PAGE_BUF ((uint8_t *)ring + 4096)           /* the last page: a small sample, and the trailer */
#define SET_BUF ((uint8_t *)ring + 6144)
#define TAIL JT_FLASH_END
static uint8_t small[24];
static bool active;
static uint32_t heard;

void xfer_init(void) { jt_sysex_box(small, sizeof small); }

static uint32_t crc(const uint8_t *p, int n) {
    uint32_t c = 0xFFFFFFFF;
    while (n--) {
        c ^= *p++;
        for (int k = 0; k < 8; k++) c = c >> 1 ^ (c & 1 ? 0xEDB88320 : 0);
    }
    return ~c;
}
static int unpack(uint8_t *m, int n) {              /* in place */
    int o = 0;
    for (int i = 0; i < n; i += 8)
        for (int k = 1, top = m[i]; k < 8 && i + k < n; k++) m[o++] = (uint8_t)(m[i + k] | (top >> (k - 1) & 1) << 7);
    return o;
}
static void answer(int what, int number, const uint8_t *p, int n) {
    uint8_t m[164] = {0xF0, 0x7D, 0x12, (uint8_t)(what | 0x40), (uint8_t)number};
    int o = 5;
    for (int i = 0; i < n; i += 7) {
        uint8_t *top = &m[o++];
        *top = 0;
        for (int k = 0; k < 7 && i + k < n; k++) { *top |= (uint8_t)(p[i + k] >> 7 << k); m[o++] = p[i + k] & 127; }
    }
    m[o++] = 0xF7;
    jt_midi_send_sysex(m, o);
}

static bool begin(void) {
    jt_irq_off(); seq_stop(); recording = false; engine_quiet(); jt_irq_on();
    sampler_close();
    silent = true;
    jt_delay_ms(8);                                 /* the DAC repeats its last 5 ms while a page is erased */
    kit_ok = false;
    if (!jt_flash_open(ring)) return false;
    jt_flash_all(true);
    for (int i = 0; i < JT_FLASH_PAGE; i++) PAGE_BUF[i] = jt_flash_at(TAIL)[i];
    active = true;
    jt_sysex_box((uint8_t *)ring, 400);
    return jt_flash_erase(KIT_AT, 1);
}
static bool end(void) {
    bool ok = jt_flash_seal(PAGE_BUF);
    jt_flash_all(false);
    return ok;
}
static void leave(void) {
    sampler_forget();
    bank = 0;
    kit_load();
    for (int i = 0; i < RING; i++) ring[i] = 0;
    jt_sysex_box(small, sizeof small);
    active = silent = false;
}

static bool put(int place, uint32_t at, uint8_t *p, int n) {
    if (n <= 0 || n > 256) return false;
    if (place == 1 && at + (uint32_t)n <= sizeof pat) { for (int i = 0; i < n; i++) ((uint8_t *)pat)[at + (uint32_t)i] = p[i]; return true; }
    if (place == 2 && at + (uint32_t)n <= 256) { for (int i = 0; i < n; i++) SET_BUF[at + (uint32_t)i] = p[i]; return true; }
    if (place) return false;
    if (at >= TAIL && at + (uint32_t)n <= TAIL + JT_FLASH_PAGE) { for (int i = 0; i < n; i++) PAGE_BUF[at - TAIL + (uint32_t)i] = p[i]; return true; }
    if (at % JT_FLASH_PAGE == 0 && at != KIT_AT && !jt_flash_erase(at, 1)) return false;
    return jt_flash_write(at, p, n);
}

/* true: a kit is on its way, and nothing else is to be done */
bool xfer_work(uint32_t t) {
    int n = jt_sysex_got();
    if (!n) {
        if (active && t - heard > 6000) { end(); leave(); xfer_say(2); }
        return active;
    }
    heard = t;
    uint8_t *m = active ? (uint8_t *)ring : small, *b = m + 5, r[129] = {0};
    int what = m[3], number = m[4], len = 1, size = unpack(b, n - 6);
    uint32_t at = size >= 4 ? b[1] | b[2] << 8 | (uint32_t)b[3] << 16 : 0;
    bool ok = true;
    if (what == 1) {
        int s = state_read(0);
        uint32_t e = jt_flash_code_end();
        const uint8_t v[] = {0, 1, (uint8_t)e, (uint8_t)(e >> 8), (uint8_t)(e >> 16), (uint8_t)kit.id, (uint8_t)(kit.id >> 8), (uint8_t)(kit.id >> 16),
                             (uint8_t)(kit.id >> 24), (uint8_t)sizeof pat, (uint8_t)(sizeof pat >> 8), (uint8_t)s, (uint8_t)(s >> 8), FMT_SQ + 1};
        for (len = 0; len < (int)sizeof v; len++) r[len] = v[len];
    } else if (what == 2 && size >= 4 && at < TAIL + JT_FLASH_PAGE) {
        uint32_t c = crc(jt_flash_at(at), JT_FLASH_PAGE);
        for (len = 1; len < 5; len++, c >>= 8) r[len] = (uint8_t)c;
    } else if (what == 3) {
        uint8_t s[256];
        const uint8_t *from = jt_flash_at(0);
        uint32_t room = TAIL + JT_FLASH_PAGE;
        if (b[0] == 1) { from = (const uint8_t *)pat; room = sizeof pat; }
        if (b[0] == 2) { room = (uint32_t)state_read(s); from = s; }
        for (len = 1; len < 129 && at < room; len++) r[len] = from[at++];
    } else if (what == 4) { ok = begin(); if (ok) xfer_say(0); else if (active) { end(); leave(); } else silent = false; }
    else if (what == 5) ok = active && put(b[0], at, b + 4, size - 4);
    else if (what == 6 || what == 7) {
        int flags = size ? b[0] : 0;
        if (active) {
            uint8_t s[256];
            for (int i = 0; i < 256; i++) s[i] = SET_BUF[i];
            ok = end();
            leave();
            if (what == 6) { state_write(flags & 2 ? s : 0, flags & 1); ok = ok && kit_ok && (!flags || state_save()); }
            xfer_say(what == 6 && ok ? 1 : 2);
        } else ok = false;
    } else ok = false;
    r[0] = !ok;
    jt_sysex_next();
    answer(what, number, r, ok ? len : 1);
    return active;
}
#endif
