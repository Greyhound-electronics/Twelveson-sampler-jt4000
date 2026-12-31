/* Sampling over USB. The synth is a sound card to the computer (jt_usb_audio_init): whatever
 * is played into it arrives here at 48 kHz, is filtered and cut down to the sampler's rate,
 * waits in a ring in RAM, and the main loop writes it to flash as it comes. The ring only
 * has to bridge the main loop's turn, so a recording can be as long as the free flash, not
 * the free RAM.
 *
 *   USB interrupt: 48 kHz stereo -> mono -> low-pass -> 26 or 13 kHz -> ring
 *   main loop:     ring -> 12-bit, 8-bit or 4-bit -> flash, 8 bytes at a time
 *   render:        ring -> the output, so what is being sampled is heard as it will sound */
#include "twelveson.h"
#include "jt4000.h"
#include "jt_dsp.h"

#define BEFORE 96                                   /* samples kept from before the sound that starts a recording */
#define THRESHOLD 600                               /* -35 dB */
int16_t ring[RING];
static volatile uint32_t w;                         /* written, ever; the ring holds the last RING */
static uint32_t rd, mon;                            /* read by the recorder; by the monitor */
static volatile uint32_t trigger;                   /* w where the sound began, or 0 */
volatile uint8_t smp_state, smp_quality = 1, smp_meter;
volatile uint32_t smp_len, smp_max;

/* quality: 12 bits, 8 bits, 4 bits, 4 bits at half the rate */
static const struct { uint8_t fmt, half; } QUALITY[4] = {{FMT_12, 0}, {FMT_8, 0}, {FMT_4, 0}, {FMT_4, 1}};

static int target;
static uint32_t base, fill;                         /* image offset of the recording; bytes of it written */
static uint8_t out[264];                            /* encoded bytes waiting to be a multiple of 8, and a 4-bit block's room */
static int out_n;
static adpcm_t enc;
static int last_loud;                               /* the last sample over the noise: the silence after it is dropped */
static bool lost;

/* ---- the USB interrupt ---- */
typedef struct { float b0, b1, b2, a1, a2, z1, z2; } biquad_t;
static biquad_t lp[2];
static void lowpass(biquad_t *f, float hz, float q) {       /* RBJ's low-pass at 48 kHz */
    float ph = hz / 48000.0f, s = jt_sin(ph), c = jt_sin(ph + 0.25f), al = s / (2.0f * q), a0 = 1.0f + al;
    f->b1 = (1.0f - c) / a0;
    f->b0 = f->b2 = f->b1 * 0.5f;
    f->a1 = -2.0f * c / a0;
    f->a2 = (1.0f - al) / a0;
}
static float ratio = PLAY_RATE / 48000.0f;
static void set_rate(void) {
    bool half = QUALITY[smp_quality].half;
    ratio = (half ? 0.5f : 1.0f) * PLAY_RATE / 48000.0f;
    lowpass(&lp[0], half ? 5400.0f : 10800.0f, 0.541f);     /* two of these: a fourth-order Butterworth */
    lowpass(&lp[1], half ? 5400.0f : 10800.0f, 1.307f);
}

void sampler_usb(const int16_t *stereo, int frames) {
    static float ph, last;
    if (smp_state == SMP_OFF) return;
    int top = smp_meter << 8;
    top -= top >> 6;                                /* the meter falls by half in 45 ms */
    for (int i = 0; i < frames; i++) {
        float x = 0.5f * ((float)stereo[2 * i] + (float)stereo[2 * i + 1]);
        for (int k = 0; k < 2; k++) {
            biquad_t *f = &lp[k];
            float y = f->b0 * x + f->z1;
            f->z1 = f->b1 * x - f->a1 * y + f->z2;
            f->z2 = f->b2 * x - f->a2 * y;
            x = y;
        }
        ph += ratio;
        if (ph >= 1.0f) {
            ph -= 1.0f;
            float at = ph / ratio;                  /* how far past the wanted moment this sample is */
            int s = (int)(x + (last - x) * at);
            s = s > 32767 ? 32767 : s < -32768 ? -32768 : s;
            ring[w & (RING - 1)] = (int16_t)s;
            w = w + 1;
            int a = s < 0 ? -s : s;
            if (a > top) top = a;
            if (a > THRESHOLD && smp_state == SMP_ARMED && !trigger) trigger = w;
        }
        last = x;
    }
    smp_meter = (uint8_t)(top >> 8);
}

/* ---- the monitor: keeps 4 to 30 ms behind the USB stream, whose clock is the computer's ---- */
int sampler_monitor(void) {
    static bool again;
    uint32_t behind = w - mon;
    if (behind > 1100 || behind == 0 || behind > RING) {
        if (behind == 0) return 0;                  /* nothing new: silence, and start afresh */
        mon = w - (behind > 400 ? 400 : behind);
        if (w < 400) mon = 0;
    }
    int s = ring[mon & (RING - 1)] & ~15;
    if (QUALITY[smp_quality].half && (again = !again)) return s;        /* at half rate every sample is heard twice */
    mon++;
    return s;
}

/* ---- room ---- */
static uint32_t page_up(uint32_t x) { return (x + JT_FLASH_PAGE - 1) & ~(uint32_t)(JT_FLASH_PAGE - 1); }

/* Where a recording for this pad would start. The pad's own last recording is written over
 * when it is the newest one and no other pad plays it. */
static uint32_t start_of(int pad) {
    const sample_t *s = &kit.pad[pad];
    const kit_t *orig = (const kit_t *)jt_flash_at(KIT_ORIGINAL);
    if (s->fmt != FMT_NONE && s->at >= orig->free_at && s->at % JT_FLASH_PAGE == 0 && page_up(s->at + sample_bytes(s)) == kit.free_at) return s->at;
    return kit.free_at;
}
uint32_t sampler_room(int pad) { return !bank && kit_ok && kit.free_at >= JT_FLASH_FIRST && kit.free_at <= KIT_AT ? KIT_AT - start_of(pad) : 0; }
static uint32_t room_samples(int pad) {
    uint32_t b = sampler_room(pad);
    switch (QUALITY[smp_quality].fmt) {
    case FMT_12: return b * 2 / 3;
    case FMT_8: return b;
    default: return b / 132 * 256;
    }
}
float sampler_seconds(int pad) { return (float)room_samples(pad) / (QUALITY[smp_quality].half ? PLAY_RATE * 0.5f : PLAY_RATE); }

/* ---- the main loop's side ---- */
void sampler_open(void) {
    set_rate();
    smp_meter = 0;
    trigger = 0;
    smp_state = SMP_LISTEN;
}
void sampler_close(void) { smp_state = SMP_OFF; }

/* Everything stops while a page is erased, and the DAC would repeat its last 5 ms: silence first. */
static void hush(bool on) { silent = on; if (on) jt_delay_ms(8); }

/* As flashed, the bootloader's checksum covers the kit as well. The first recording takes the
 * recording area out of it. The ring lends its memory for that: nothing may be listening. */
static bool unlock(void) {
    uint8_t was = smp_state;
    smp_state = SMP_OFF;
    __asm__ volatile("" ::: "memory");
    bool ok = jt_flash_open(ring);
    for (int i = 0; i < RING; i++) ring[i] = 0;
    __asm__ volatile("" ::: "memory");
    smp_state = was;
    return ok;
}

static uint16_t wiped;                              /* pages erased since power-on, a bit each */
void sampler_forget(void) { wiped = 0; }
static bool blank(uint32_t at, uint32_t n) {
    if (!(wiped >> ((at - JT_FLASH_FIRST) / JT_FLASH_PAGE) & 1)) return false;   /* flashed as FF is not the same as erased */
    const uint32_t *p = (const uint32_t *)(const void *)jt_flash_at(at);
    for (uint32_t i = 0; i < n / 4; i++) if (p[i] != 0xFFFFFFFF) return false;
    return true;
}

bool sampler_arm(int pad) {
    target = pad;
    base = start_of(pad);
    set_rate();
    smp_max = room_samples(pad);
    if (smp_max < 512) return false;
    hush(true);
    bool ok = unlock();
    for (uint32_t at = base; at < KIT_AT && ok; at += JT_FLASH_PAGE) {  /* only the pages that need it: less wear */
        ok = blank(at, JT_FLASH_PAGE) || jt_flash_erase(at, 1);
        if (ok) wiped |= (uint16_t)(1u << (at - JT_FLASH_FIRST) / JT_FLASH_PAGE);
    }
    hush(false);
    if (!ok) return false;
    smp_len = fill = 0;
    out_n = last_loud = 0;
    enc = (adpcm_t){0, 0};
    lost = false;
    trigger = 0;
    smp_state = SMP_ARMED;
    return true;
}
void sampler_begin(void) { if (smp_state == SMP_ARMED && !trigger) trigger = w ? w : 1; }

/* one sample into the byte stream of the chosen format */
static void encode(int s) {
    uint32_t i = smp_len;
    switch (QUALITY[smp_quality].fmt) {
    case FMT_12: {
        int x = (s >> 4) & 0xFFF;
        if (i & 1) { out[out_n - 1] |= (uint8_t)(x << 4); out[out_n++] = (uint8_t)(x >> 4); }
        else { out[out_n++] = (uint8_t)x; out[out_n++] = (uint8_t)(x >> 8); }
        break;
    }
    case FMT_8: out[out_n++] = (uint8_t)encode_ulaw(s); break;
    default:
        if ((i & 255) == 0) {                       /* a block begins with the decoder's state */
            if (i == 0) enc.pred = s & ~15;
            out[out_n++] = (uint8_t)enc.pred;
            out[out_n++] = (uint8_t)(enc.pred >> 8);
            out[out_n++] = (uint8_t)enc.index;
            out[out_n++] = 0;
        }
        int c = adpcm_encode(&enc, s);
        if (i & 1) out[out_n - 1] |= (uint8_t)(c << 4);
        else out[out_n++] = (uint8_t)c;
    }
    int a = s < 0 ? -s : s;
    smp_len = i + 1;
    if (a > 200) last_loud = (int)i;
}

static bool to_flash(bool all) {                    /* whole double words; the last byte may still be half filled */
    int n = all ? (out_n + 7) & ~7 : (out_n - 1) & ~7;
    if (n <= 0) return true;
    for (int i = out_n; i < n; i++) out[i] = 0xFF;
    if (!jt_flash_write(base + fill, out, n)) return false;
    fill += (uint32_t)n;
    int left = out_n > n ? out_n - n : 0;
    for (int i = 0; i < left; i++) out[i] = out[n + i];
    out_n = left;
    return true;
}

/* The kit's page is written whole: the kit in use, and the original behind it. It is put together in the ring. */
static bool keep_kit(void) {
    enum { SIZE = 1024 + ((sizeof(kit_t) + 7) & ~7u) };
    uint8_t *page = (uint8_t *)ring, was = smp_state;
    const uint8_t *o = jt_flash_at(KIT_ORIGINAL);
    hush(true);                                     /* and with it the glitches, the ring's other user */
    bool ok = unlock();
    smp_state = SMP_OFF;
    __asm__ volatile("" ::: "memory");
    for (unsigned i = 0; i < SIZE; i++) page[i] = 0xFF;
    for (unsigned i = 0; i < sizeof(kit_t); i++) { page[i] = ((uint8_t *)&kit)[i]; page[1024 + i] = o[i]; }
    ok = ok && jt_flash_erase(KIT_AT, 1) && jt_flash_write(KIT_AT, page, SIZE);
    for (int i = 0; i < RING; i++) ring[i] = 0;
    __asm__ volatile("" ::: "memory");
    smp_state = was;
    hush(false);
    return ok;
}

static void name_it(char *n, int pad) {
    const char *s = "USB ";
    for (int i = 0; i < 8; i++) n[i] = 0;
    for (int i = 0; i < 4; i++) n[i] = s[i];
    n[4] = (char)('0' + (pad + 1) / 10);
    n[5] = (char)('0' + (pad + 1) % 10);
}

static bool finish(void) {                          /* true when there is a recording to keep */
    uint32_t len = smp_len;
    if ((uint32_t)last_loud + 1300 < len) len = (uint32_t)last_loud + 1300;     /* 50 ms after the last sound */
    smp_state = SMP_LISTEN;
    trigger = 0;
    if (!to_flash(true) || lost || len < 64) return false;
    sample_t *s = &kit.pad[target];
    name_it(s->name, target);
    s->at = base;
    s->len = len;
    s->loop = 0;
    s->tune = QUALITY[smp_quality].half ? -1200 : 0;
    s->fmt = QUALITY[smp_quality].fmt;
    s->mode = ONE_SHOT;
    s->level = 100;
    s->decay = s->filter = 127;
    s->choke = 0;
    kit.free_at = page_up(base + sample_bytes(s));
    if (!keep_kit()) return false;
    edits_from_kit(target);
    return true;
}

bool sampler_work(void) {
    if (smp_state == SMP_ARMED && trigger) {
        uint32_t t = trigger;
        rd = t > BEFORE ? t - BEFORE : 0;
        if (w - rd > RING - 64) rd = w - (RING - 64);
        smp_state = SMP_RECORD;
    }
    if (smp_state != SMP_RECORD) return false;
    uint32_t todo = w - rd;
    if (todo > RING) { lost = true; todo = 0; }     /* the main loop was away for longer than the ring lasts */
    while (todo-- && smp_len < smp_max) {
        encode(ring[rd++ & (RING - 1)]);
        if (out_n > 250 && !to_flash(false)) { lost = true; break; }
    }
    if (!to_flash(false)) lost = true;
    if (smp_len >= smp_max || lost) return finish();
    return false;
}
void sampler_stop(void) { if (smp_state == SMP_RECORD || smp_state == SMP_ARMED) smp_state = SMP_RECORD; smp_max = smp_len; }

bool sampler_restore(void) {
    const uint8_t *o = jt_flash_at(KIT_ORIGINAL);
    if (o[0] != 'D' || o[1] != 'O' || o[2] != 'C' || o[3] != 'E') return false;
    bank = 0;
    for (unsigned i = 0; i < sizeof kit; i++) ((uint8_t *)&kit)[i] = o[i];
    bool ok = keep_kit();
    edits_from_kit(-1);
    return ok;
}
