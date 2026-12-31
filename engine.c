/* TWELVESON's sound: eight voices that read 12-bit samples straight out of flash and step through
 * them without interpolating, at the SP-1200's 26.04 kHz, into the synth's 12-bit DAC.
 *
 * Pitch is changed the SP-1200's way: the read position moves by a fraction and the nearest
 * earlier sample is played, so a sample tuned down repeats some samples and one tuned up
 * skips some. That, the 12 bits and the DAC's unsmoothed 26 kHz steps are the sound. */
#pragma GCC optimize("O2")
#include "twelveson.h"
#include "jt4000.h"
#include "jt_dsp.h"

#define CTRL 16                                     /* samples between sequencer looks: 0.6 ms */

kit_t kit;
bool kit_ok;
volatile uint8_t bank;
volatile edit_t ed[PADS];
volatile uint16_t mutes, hits;
volatile uint8_t channel[PADS], channel_mutes;
pattern_t pat[PATTERNS];
volatile uint8_t pattern, queued, tempo = 92, swing, quant = TICKS, metronome = 1, midi_ch, selected, midi_select = 0xFF;
volatile bool playing, recording, ext_clock, silent;
volatile int seq_tick_now = -1;
volatile uint32_t changed, audio_blocks;

uint32_t now_ms(void) { return (uint32_t)((float)audio_blocks * (JT_AUDIO_BLOCK * 1000.0f / PLAY_RATE)); }

/* ---- the sample formats: these three, and squeeze.h ---- */
static const int16_t STEPS_4[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
    130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060,
    1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484,
    7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
static const int8_t INDEX_4[8] = {-1, -1, -1, -1, 2, 4, 6, 8};
static inline void adpcm_step(adpcm_t *a, int code) {
    int step = STEPS_4[a->index], d = step >> 3;
    if (code & 4) d += step;
    if (code & 2) d += step >> 1;
    if (code & 1) d += step >> 2;
    a->pred += code & 8 ? -d : d;
    a->pred = a->pred > 32767 ? 32767 : a->pred < -32768 ? -32768 : a->pred;
    a->index += INDEX_4[code & 7];
    a->index = a->index < 0 ? 0 : a->index > 88 ? 88 : a->index;
}
int adpcm_encode(adpcm_t *a, int s) {
    int step = STEPS_4[a->index], d = s - a->pred, code = 0;
    if (d < 0) { code = 8; d = -d; }
    if (d >= step) { code |= 4; d -= step; }
    if (d >= step >> 1) { code |= 2; d -= step >> 1; }
    if (d >= step >> 2) code |= 1;
    adpcm_step(a, code);
    return code;
}
static inline int decode_ulaw(int u) {
    u = ~u;
    int t = (((u & 15) << 3) + 0x84) << (u >> 4 & 7);
    return u & 0x80 ? 0x84 - t : t - 0x84;
}
int encode_ulaw(int s) {
    int sign = s < 0 ? 0x80 : 0, e = 7;
    if (s < 0) s = -s;
    if (s > 32635) s = 32635;
    s += 0x84;
    for (int m = 0x4000; e > 0 && !(s & m); m >>= 1) e--;
    return ~(sign | e << 4 | (s >> (e + 3) & 15)) & 0xFF;
}

#pragma GCC optimize("Os")
#include "squeeze.h"
/* A reader: one sample of a pad by number, in any order; 4-bit samples decode from the start
 * of their 256-sample block, so going on is cheap and a jump costs up to 256 steps. Squeezed ones
 * decode from their key, up to 1920 steps: the place a loop goes back to is kept, `mark`. */
typedef struct {
    const uint8_t *p;
    uint8_t fmt;
    int32_t at, mark;                               /* the sample now decoded; the one `back` is at, once passed */
    union { adpcm_t a; sq_t s; };
    sq_t back;
} reader_t;
static void reader_set(reader_t *r, const sample_t *s) { r->p = jt_flash_at(s->at); r->fmt = s->fmt; r->at = r->mark = -1; }
static __attribute__((noinline)) void read_squeezed(reader_t *r, int32_t i) {
    if (r->at < 0 || i < r->at || i > r->at + SQ_KEY) {
        if (r->mark >= 0 && r->at >= r->mark && i >= r->mark && i < r->at) { r->s = r->back; r->at = r->mark; }
        else { sq_seek(&r->s, r->p, (uint32_t)i / SQ_KEY); r->at = i - i % SQ_KEY - 1; }
    }
    i += 3;                                         /* three ahead: the state holds the last four, so the next ones cost nothing */
    if (r->at < r->mark && i >= r->mark) {
        sq_run(&r->s, (int)(r->mark - r->at));
        r->at = r->mark;
        r->back = r->s;
    }
    sq_run(&r->s, (int)(i - r->at));
    r->at = i;
}
#pragma GCC optimize("O2")
static inline int read_sample(reader_t *r, uint32_t i) {
    if (r->fmt == FMT_SQ) {
        if ((uint32_t)r->at - i > 3) read_squeezed(r, (int32_t)i);
        return r->s.m.h[3 - (r->at - (int32_t)i)] & ~15;
    }
    if (r->fmt == FMT_12) {
        const uint8_t *q = r->p + i + (i >> 1);
        int s = i & 1 ? q[0] >> 4 | q[1] << 4 : q[0] | (q[1] & 15) << 8;
        return (int16_t)(s << 4);
    }
    if (r->fmt == FMT_8) return decode_ulaw(r->p[i]) & ~15;
    const uint8_t *b = r->p + (i >> 8) * 132;                           /* 4 bytes of state, 256 nibbles */
    if (r->at < 0 || (int32_t)i < r->at || (i >> 8) != ((uint32_t)r->at >> 8)) {
        r->a.pred = (int16_t)(b[0] | b[1] << 8);
        r->a.index = b[2] > 88 ? 88 : b[2];
        r->at = (int32_t)(i & ~255u) - 1;
    }
    while (r->at < (int32_t)i) {
        r->at++;
        int n = r->at & 255;
        adpcm_step(&r->a, b[4 + (n >> 1)] >> (n & 1 ? 4 : 0) & 15);
    }
    return r->a.pred & ~15;
}
int sample_peek(const sample_t *s, uint32_t from, uint32_t to) {
    reader_t r;
    int top = 0;
    reader_set(&r, s);
    uint32_t step = (to - from) / 24 + 1;
    if (s->fmt == FMT_NONE) return 0;
    for (uint32_t i = from; i < to && i < s->len; i += step) {
        int x = read_sample(&r, i);
        if (x < 0) x = -x;
        if (x > top) top = x;
    }
    return top >> 8;
}

/* ---- voices ---- */
typedef struct {
    reader_t r;
    uint32_t pos, frac, inc, end, loop;             /* whole samples; position and step in 1/65536 */
    float gain, env, fall, z[2], g, g_now, g_fall;
    int32_t ticks;                                  /* sequencer ticks to the note's end, 0 = none */
    uint32_t age;
    uint8_t pad;
    bool on, looping, gated, closing, filtered;
    int now;
} voice_t;
static voice_t v[VOICES];
static uint32_t ages;

static float fall_in(float seconds) { return jt_exp2(-10.0f / (seconds * PLAY_RATE + 1.0f)); }   /* 60 dB in that time, a sample */

static float cutoff(int x) {                        /* 0..126 -> a one-pole's coefficient, 60 Hz to 12 kHz */
    float hz = 60.0f * jt_exp2((float)x * 0.0607f), w = 6.2832f * hz / PLAY_RATE;
    return w / (1.0f + w);
}

#pragma GCC optimize("Os")
static voice_t *voice_start(int pad, int pitch, bool accent, int ticks) {
    const sample_t *s = &kit.pad[pad];
    volatile edit_t *e = &ed[pad];
    if (s->fmt == FMT_NONE || s->len == 0 || (mutes >> pad & 1)) return 0;
    if (punch_layer == PUNCH_OCTAVE) pitch -= 12;
    int best = -1;
    for (int i = 0; i < VOICES; i++) {
        if (!v[i].on) continue;
        /* a pad cuts its own last hit, and every pad of its choke group, as sharing an SP-1200 channel does */
        if (v[i].pad == pad || (e->choke && ed[v[i].pad].choke == e->choke)) { v[i].closing = true; v[i].fall = 0.97f; }
    }
    for (int i = 0; i < VOICES && best < 0; i++) if (!v[i].on) best = i;
    if (best < 0) {
        uint32_t oldest = 0xFFFFFFFF;
        for (int i = 0; i < VOICES; i++) {
            uint32_t a = v[i].closing ? 0 : v[i].age;
            if (a < oldest) { oldest = a; best = i; }
        }
    }
    voice_t *a = &v[best];
    reader_set(&a->r, s);
    a->pos = (uint32_t)(s->len * e->start >> 8);
    a->end = (uint32_t)(s->len * (e->end + 1u) >> 8);
    if (a->end > s->len) a->end = s->len;
    if (a->end < a->pos + 16) a->end = a->pos + 16 > s->len ? s->len : a->pos + 16;
    a->loop = s->loop > a->pos ? s->loop : a->pos;
    if (a->loop + 16 > a->end) a->loop = a->pos;
    a->r.mark = (int32_t)a->loop;
    a->frac = 0;
    float semis = (float)s->tune * 0.01f + (float)(e->tune + pitch) + (float)e->fine * 0.01f;
    float inc = 65536.0f * jt_exp2(semis * (1.0f / 12.0f));
    a->inc = inc > 1048576.0f ? 1048576u : (uint32_t)inc;               /* four octaves up at most */
    a->gain = (float)e->level * (accent ? 0.0125f : 0.0088f);
    a->env = 1.0f;
    float d = (float)e->decay * (1.0f / 127.0f);
    a->fall = e->decay >= 127 ? 1.0f : fall_in(0.02f + 3.0f * d * d);
    a->filtered = e->filter < 127 || e->fenv > 0;
    a->g = e->filter >= 127 ? 0.95f : cutoff(e->filter);
    /* F.ENV: the filter opens with the hit and closes down to FILTER, as on the SP-1200's channels 1 and 2 */
    a->g_now = e->fenv ? 0.95f : a->g;
    float f = 1.0f - (float)e->fenv * (1.0f / 128.0f);
    a->g_fall = 1.0f - jt_exp2(-4.3f / ((0.01f + 1.2f * f * f) * PLAY_RATE));
    a->z[0] = a->z[1] = 0.0f;
    a->looping = e->mode == LOOP;
    a->gated = e->mode != ONE_SHOT;
    a->ticks = a->gated ? ticks : 0;
    a->closing = false;
    a->pad = (uint8_t)pad;
    a->age = ++ages;
    a->now = 0;
    a->on = true;
    hits |= (uint16_t)(1u << pad);
    glitch_mark();
    return a;
}
static void voice_let_go(int pad) {
    for (int i = 0; i < VOICES; i++)
        if (v[i].on && v[i].pad == pad && v[i].gated && !v[i].closing && v[i].ticks == 0) { v[i].closing = true; v[i].fall = 0.985f; }
}

#pragma GCC optimize("O2")
static void voice_run(voice_t *a, float *mix, int n) {
    float env = a->env, fall = a->fall, gain = a->gain * (1.0f / 32768.0f);
    for (int i = 0; i < n; i++) {
        float x = (float)read_sample(&a->r, a->pos);
        if (a->filtered) {
            a->g_now += (a->g - a->g_now) * a->g_fall;
            a->z[0] += (x - a->z[0]) * a->g_now;
            a->z[1] += (a->z[0] - a->z[1]) * a->g_now;
            x = a->z[1];
        }
        mix[i] += x * env * gain;
        env *= fall;
        a->frac += a->inc;
        a->pos += a->frac >> 16;
        a->frac &= 0xFFFF;
        if (a->pos >= a->end) {
            if (!a->looping) { a->on = false; break; }
            a->pos = a->loop + (a->pos - a->end) % (a->end - a->loop);
        }
    }
    a->env = env;
    if (env < 0.0006f) a->on = false;
}

void engine_quiet(void) { for (int i = 0; i < VOICES; i++) v[i].on = false; }

/* from here to the interrupt, what runs now and then: small */
#pragma GCC optimize("Os")
/* ---- pattern editing: called by the main loop with interrupts off, and by recording ---- */
static void touch(void) { changed |= 1u << pattern; }
static event_t *find_near(int pad, int from, int to) {
    pattern_t *p = &pat[pattern];
    for (int i = 0; i < p->n; i++)
        if (EV_LANE(p->e[i]) == pad && (int)EV_TICK(p->e[i]) >= from && (int)EV_TICK(p->e[i]) < to) return &p->e[i];
    return 0;
}
event_t *event_find(int pad, int step) { return find_near(pad, step * TICKS, (step + 1) * TICKS); }
event_t *event_add(int pad, int tick, int pitch, bool accent, int len) {
    pattern_t *p = &pat[pattern];
    event_t *e = find_near(pad, tick, tick + 1);
    if (!e) {
        if (p->n >= EVENTS) return 0;
        e = &p->e[p->n++];
    }
    e->at = (uint16_t)(tick | (pad & 15) << 11 | accent << 15);
    e->pitch = (int8_t)(pad >= GLITCHES ? GLITCH : pitch);
    e->len = (uint8_t)len;
    touch();
    return e;
}
/* ---- sequencer ---- */
static float tick_ph, click, click_ph;
static uint32_t now;                                /* samples since power-on */
static struct { uint32_t last, at[25]; int n, w, ahead; float per; } clk;
static int glitch_ticks;                            /* to the end of the pattern's effect */
#define LIVE 8
/* hits just recorded: under a finger their length still grows, and for a 16th they are not
 * played again by the sequencer when it reaches the place they were moved to */
static struct { event_t *e; uint8_t pad; bool down; int ticks; } live[LIVE];

void event_remove(event_t *e) {
    pattern_t *p = &pat[pattern];
    event_t *last = &p->e[--p->n];
    *e = *last;
    for (int i = 0; i < LIVE; i++) {
        if (live[i].e == e) live[i].e = 0;
        else if (live[i].e == last) live[i].e = e;
    }
    touch();
}

static int swung(int tick) { return (tick / TICKS & 1) ? tick + swing * TICKS / 50 : tick; }     /* 0..25 = 50..75 % */

/* ---- the punch-in effects that play hits again ----
 * An effect takes the place in the pattern where it was, and plays the pattern from there again and again, in
 * steps that get shorter, lower, higher or softer. The pattern goes on underneath, unheard. With the
 * sequencer stopped, or after a hit by hand, it is that hit which comes again. */
enum { AGAIN, DOWN, UP, SHRINK, BUILD, ECHO, STRETCH };
#define BEAT (4 * TICKS)
static const struct { uint8_t every, kind; } FX[GLITCHES] = {
    {BEAT, AGAIN}, {BEAT, BUILD}, {BEAT, STRETCH}, {BEAT * 3 / 4, ECHO},
    {BEAT / 2, AGAIN}, {BEAT / 2, DOWN}, {BEAT / 2, UP}, {BEAT / 2, SHRINK},
    {BEAT / 4, AGAIN}, {BEAT / 4, DOWN}, {BEAT / 4, UP}, {BEAT / 4, SHRINK},
    {BEAT / 8, AGAIN}, {BEAT / 8, DOWN}, {BEAT / 8, UP}, {BEAT / 8, SHRINK}};
volatile int8_t fx_now = -1;
static struct { int from, wait, count, elapsed, since, gate, every, pitch; float gain, tone; uint8_t pattern; bool alone; } fx;
static int last_tick = -1;                          /* the pattern's last hit, and where; the last by hand */
static uint8_t last_pattern, hand_pad = 0xFF;
static int8_t hand_pitch;
static bool by_hand;                                /* the later of the two */

static void cut_all(void) { for (int i = 0; i < VOICES; i++) if (v[i].on) { v[i].closing = true; v[i].ticks = 0; if (v[i].fall > 0.97f) v[i].fall = 0.97f; } }
static bool off(const event_t *e) { return channel_mutes >> channel[EV_PAD(*e)] & 1; }
static bool hit_at(const pattern_t *p, int t) {
    for (int i = 0; i < p->n; i++) if (EV_LANE(p->e[i]) < GLITCHES && !off(&p->e[i]) && swung(EV_TICK(p->e[i])) == t) return true;
    return false;
}
static void fx_hit(int pad, int pitch, bool accent, int ticks) {
    voice_t *a = voice_start(pad, pitch + fx.pitch, accent, ticks < fx.every ? ticks : fx.every);
    if (!a) return;
    a->gain *= fx.gain;
    if (fx.tone > 0.0f && fx.tone < a->g) { a->g = a->g_now = fx.tone; a->filtered = true; }
}
static void fx_fire(void) {
    int kind = FX[fx_now].kind, n = fx.count < 12 ? fx.count : 12;
    fx.every = FX[fx_now].every;
    if (kind == BUILD) fx.every = BEAT >> (fx.elapsed >= 3 * BEAT ? 3 : fx.elapsed / BEAT);
    fx.pitch = kind == DOWN ? -2 * n : kind == UP ? 2 * n : 0;
    fx.gate = fx.every;
    if (kind == SHRINK) {
        fx.gain = jt_exp2(-0.2325f * (float)fx.count);                         /* 1.4 dB each time */
        fx.gate = fx.every * (8 - (n < 7 ? n : 7)) / 8;
    } else if (kind == ECHO && fx.count) {
        fx.gain = jt_exp2(-0.415f * (float)fx.count);                          /* 2.5 dB, and darker: 7, 3, 1.3 kHz .. */
        fx.tone = cutoff(n < 6 ? 132 - 20 * n : 20);
    }
    cut_all();
    fx.since = 0;
    fx.wait = fx.every;
    fx.count++;
}
/* t: the tick; hit: the pattern has one here. true: the pattern is not to be heard */
static bool fx_tick(int t, bool hit) {
    int want = glitch_hand >= 0 ? glitch_hand : glitch_seq;
    if (want < 0) {
        if (fx_now >= 0 && (!playing || hit || t % (2 * TICKS) == 0)) { if (hit && fx_now != FX_STRETCH) cut_all(); fx_now = -1; }
    } else if (want != fx_now && (!playing || t % (FX[want].every <= TICKS / 2 ? TICKS / 2 : TICKS) == 0)) {
        if (fx_now < 0 || fx_now == FX_STRETCH) {
            fx.alone = !playing || (!hit && (by_hand || last_tick < 0));
            if (!fx.alone) {
                int eighth = t - t % (2 * TICKS);
                fx.pattern = hit ? pattern : last_pattern;
                fx.from = hit ? t : last_pattern == pattern && last_tick >= eighth && hit_at(&pat[pattern], eighth) ? eighth : last_tick;
            }
        }
        fx_now = (int8_t)want;
        fx.wait = fx.count = fx.elapsed = 0;
        fx.gain = 1.0f;
        fx.tone = 0.0f;
    }
    if (fx_now < 0 || fx_now == FX_STRETCH) return false;
    if (fx.wait == 0) fx_fire();
    if (fx.since == fx.gate) cut_all();
    else if (fx.since < fx.gate) {
        if (fx.alone) { if (!fx.since) fx_hit(hand_pad < PADS ? hand_pad : selected, hand_pad < PADS ? hand_pitch : 0, false, fx.every); }
        else {
            const pattern_t *p = &pat[fx.pattern];
            int at = (fx.from + fx.since) % (p->bars * 16 * TICKS);
            for (int i = 0; i < p->n; i++) {
                const event_t *e = &p->e[i];
                if (EV_LANE(*e) < GLITCHES && !off(e) && swung(EV_TICK(*e)) == at) fx_hit(EV_PAD(*e), e->pitch, EV_ACCENT(*e), e->len ? e->len * 6 : TICKS);
            }
        }
    }
    fx.since++;
    fx.wait--;
    fx.elapsed++;
    return true;
}

static void one_tick(void) {
    for (int i = 0; i < VOICES; i++)
        if (v[i].on && v[i].ticks > 0 && --v[i].ticks == 0) { v[i].closing = true; v[i].fall = 0.985f; }
    if (glitch_ticks > 0 && --glitch_ticks == 0) glitch_seq = -1;
    if (!playing) { fx_tick(0, false); return; }
    int t = seq_tick_now + 1, len = pat[pattern].bars * 16 * TICKS;
    if (t >= len) {
        t = 0;
        if (queued != pattern) pattern = queued;
        else if (pat[pattern].next) pattern = queued = (uint8_t)(pat[pattern].next - 1);
    }
    seq_tick_now = t;
    pattern_t *p = &pat[pattern];
    uint8_t due[16];
    int n = 0;
    for (int i = 0; i < p->n; i++) {
        event_t *e = &p->e[i];
        if (swung(EV_TICK(*e)) != t) continue;
        bool fresh = false;                         /* just recorded, and already heard under the finger */
        for (int k = 0; k < LIVE; k++) if (live[k].e == e && live[k].ticks < TICKS) fresh = true;
        if (fresh) continue;
        if (EV_LANE(*e) >= GLITCHES) { glitch_seq = (int8_t)EV_PAD(*e); glitch_ticks = e->len * 6; }
        else if (n < 16 && !off(e)) due[n++] = (uint8_t)i;
    }
    if (!fx_tick(t, n > 0) && n) {
        for (int i = 0; i < n; i++) {
            event_t *e = &p->e[due[i]];
            voice_start(EV_PAD(*e), e->pitch, EV_ACCENT(*e), e->len ? e->len * 6 : TICKS);
        }
        last_tick = t;
        last_pattern = pattern;
        by_hand = false;
    }
    for (int k = 0; k < LIVE; k++) if (live[k].e && ++live[k].ticks >= TICKS && !live[k].down) live[k].e = 0;
    if (recording && metronome && t % (4 * TICKS) == 0) { click = t % (16 * TICKS) ? 0.2f : 0.35f; click_ph = 0.0f; }
}

void seq_start(void) {
    seq_tick_now = -1;
    last_tick = -1;
    tick_ph = 1.0f;
    clk.ahead = 0;
    if (queued != pattern) pattern = queued;
    playing = true;
}
void seq_stop(void) {
    playing = false;
    seq_tick_now = -1;
    glitch_seq = -1;
    glitch_ticks = 0;
    for (int i = 0; i < LIVE; i++) live[i].e = 0;
    for (int i = 0; i < VOICES; i++) if (v[i].on && v[i].gated) { v[i].closing = true; v[i].fall = 0.985f; }
}

static void record(int pad, int pitch, bool accent) {                  /* pad: a lane */
    if (!recording || !playing) return;
    int len = pat[pattern].bars * 16 * TICKS, q = quant ? quant : 1, t = seq_tick_now < 0 ? 0 : seq_tick_now;
    int at = (t + q / 2) / q * q % len;
    event_t *e = event_add(pad, at, pitch, accent, pad < PADS && ed[pad].mode == ONE_SHOT ? 0 : 1);
    for (int i = 0; i < LIVE && e; i++) if (!live[i].e) { live[i].e = e; live[i].pad = (uint8_t)pad; live[i].ticks = 0; live[i].down = true; break; }
}
void pad_hit(int pad, int pitch, bool accent) {
    if (recording && !playing) seq_start();         /* recording waits for the first hit, which is step 1 */
    voice_start(pad, pitch, accent, 0);
    hand_pad = (uint8_t)pad;
    hand_pitch = (int8_t)pitch;
    by_hand = true;
    record(pad, pitch, accent);
}
static void record_end(int pad) {
    for (int i = 0; i < LIVE; i++)
        if (live[i].e && live[i].pad == pad && live[i].down) {
            int l = (live[i].ticks + 3) / 6;
            if (pad >= PADS || ed[pad].mode != ONE_SHOT) live[i].e->len = (uint8_t)(l < 1 ? 1 : l > 255 ? 255 : l);
            live[i].down = false;
        }
}

void pad_release(int pad) { voice_let_go(pad); record_end(pad); }
void glitch_press(int effect) {
    if (glitch_hand >= 0) record_end(GLITCHES + glitch_hand);
    glitch_hand = (int8_t)effect;
    if (effect >= 0) record(GLITCHES + effect, GLITCH, false);
}

/* ---- MIDI: notes 36..51 (C2 to D#3) are the pads, 20..35 below them the glitches, 60 and up the chosen pad at that pitch (72 = as it is) ---- */
static void midi_in(const uint8_t ev[4]) {
    int kind = ev[0] & 0x0F, s = ev[1], d1 = ev[2], d2 = ev[3];
    if (kind >= 4 && kind <= 7) return;
    switch (s) {
    case 0xF8:
        if (!ext_clock) { ext_clock = true; clk.n = 0; }
        clk.at[clk.w] = now;
        clk.w = (clk.w + 1) % 25;
        if (clk.n < 25) clk.n++;
        if (clk.n > 1) clk.per = (float)(now - clk.at[(clk.w + 25 - clk.n) % 25]) / (4.0f * (float)(clk.n - 1));
        clk.last = now;
        clk.ahead += 4;
        return;
    case 0xFA: if (playing) seq_stop(); seq_start(); return;
    case 0xFB: playing = true; return;
    case 0xFC: seq_stop(); return;
    }
    if (s >= 0xF0 || (midi_ch && (s & 0x0F) != midi_ch - 1)) return;
    int what = s & 0xF0;
    if (what == 0x90 && d2) {
        if (d1 >= 36 && d1 < 52) { pad_hit(d1 - 36, 0, d2 > 110); midi_select = (uint8_t)(d1 - 36); }
        else if (d1 >= 60 && d1 <= 96) pad_hit(selected, d1 - 72, d2 > 110);
        else if (d1 >= 20 && d1 < 36) glitch_press(d1 - 20);
    } else if (what == 0x80 || what == 0x90) {
        if (d1 >= 36 && d1 < 52) pad_release(d1 - 36);
        else if (d1 >= 60 && d1 <= 96) pad_release(selected);
        else if (d1 - 20 == glitch_hand) glitch_press(-1);
    } else if (what == 0xB0 && (d1 == 120 || d1 == 123)) engine_quiet();
}

#pragma GCC optimize("O2")
/* ---- the interrupt ---- */
void render(int16_t *out, int n) {
    audio_blocks++;
    uint8_t ev[4];
    while (jt_midi_get(ev)) midi_in(ev);
    if (ext_clock && now - clk.last > 13000) { ext_clock = false; clk.n = 0; seq_stop(); }
    float per = ext_clock && clk.per > 20.0f ? clk.per : PLAY_RATE * 60.0f / (96.0f * (float)tempo), inc = (float)CTRL / per;
    bool listen = smp_state != SMP_OFF;
    if (silent) {
        for (int i = 0; i < n; i++) out[i] = 0;
        now += (uint32_t)n;
        return;
    }

    for (int at = 0; at < n; at += CTRL) {
        float mix[CTRL] = {0};
        tick_ph += inc;
        if (ext_clock) {
            while (clk.ahead > 4) { clk.ahead--; one_tick(); }
            if (tick_ph >= 1.0f) { if (clk.ahead > 0) { clk.ahead--; tick_ph -= 1.0f; one_tick(); } else tick_ph = 1.0f; }
        } else while (tick_ph >= 1.0f) { tick_ph -= 1.0f; one_tick(); }
        if (listen) for (int i = 0; i < CTRL; i++) mix[i] = (float)sampler_monitor() * (0.8f / 32768.0f);
        for (int i = 0; i < VOICES; i++) if (v[i].on) voice_run(&v[i], mix, CTRL);
        if (click > 0.001f)
            for (int i = 0; i < CTRL; i++) {
                click_ph += 1800.0f / PLAY_RATE;
                if (click_ph >= 1.0f) click_ph -= 1.0f;
                mix[i] += click_ph < 0.5f ? click : -click;
                click *= 0.99f;
            }
        for (int i = 0; i < CTRL; i++) mix[i] *= 0.52f;
        if (!listen) glitch_run(mix, CTRL);
        for (int i = 0; i < CTRL; i++) {
            /* the mix, limited, and cut to the DAC's 12 bits with no dither: the grit is the point */
            int s = (int)(jt_softclip(mix[i]) * 32000.0f);
            out[at + i] = (int16_t)(s & ~15);
        }
        now += CTRL;
    }
}

#pragma GCC optimize("Os")
void edits_from_kit(int pad) {
    /* for the kit that comes with it: kicks, snares, hats, toms, bass, and what is left */
    static const uint8_t WHERE[PADS] = {0, 1, 2, 2, 1, 1, 3, 3, 0, 1, 3, 2, 4, 5, 5, 2};
    for (int i = 0; i < PADS; i++) {
        if (pad >= 0 && i != pad) continue;
        const sample_t *s = &kit.pad[i];
        channel[i] = WHERE[i];
        ed[i].tune = ed[i].fine = 0;
        ed[i].start = 0;
        ed[i].end = 255;
        ed[i].level = s->level ? s->level : 100;
        ed[i].decay = s->decay ? s->decay : 127;
        ed[i].filter = s->filter ? s->filter : 127;
        ed[i].fenv = 0;
        ed[i].mode = s->mode < MODES ? s->mode : ONE_SHOT;
        ed[i].choke = s->choke <= 4 ? s->choke : 0;
    }
}

uint32_t sample_bytes(const sample_t *s) {
    switch (s->fmt) {
    case FMT_12: return s->len + (s->len + 1) / 2;
    case FMT_8: return s->len;
    case FMT_4: return (s->len + 255) / 256 * 132;
    case FMT_SQ: return s->size;
    default: return 0;
    }
}
int kit_count(void) {
    const kit_t *k = (const kit_t *)jt_flash_at(KIT_AT);
    return k->magic[0] == 'D' && k->more && k->at * 8u + sizeof kit <= 0x17FF0 ? KITS : 1;
}
void kit_use(int n) {
    jt_irq_off();
    engine_quiet();
    bank = (uint8_t)n;
    kit_load();
    jt_irq_on();
}
void kit_load(void) {
    if (bank >= kit_count()) bank = 0;
    const uint8_t *f = jt_flash_at(bank ? ((const kit_t *)jt_flash_at(KIT_AT))->at * 8u + (bank - 1u) * sizeof kit : KIT_AT);
    for (unsigned i = 0; i < sizeof kit; i++) ((uint8_t *)&kit)[i] = f[i];
    kit_ok = kit.magic[0] == 'D' && kit.magic[1] == 'O' && kit.magic[2] == 'C' && kit.magic[3] == 'E' && kit.version == KIT_VERSION;
    for (int i = 0; i < PADS; i++) {                /* never read outside the image, whatever the kit says */
        sample_t *s = &kit.pad[i];
        uint32_t bytes = sample_bytes(s);
        if (s->fmt == FMT_SQ && kit_ok && s->at < 0x17FF0) for (uint32_t k = 0; k < SQ_KEYS(s->len); k++) {
            const uint8_t *t = jt_flash_at(s->at) + 2 * k;
            if (s->len > SQ_LONGEST || (t[0] | t[1] << 8) + 16u > bytes) { s->fmt = FMT_NONE; break; }
        }
        if (!kit_ok || s->fmt > FMT_SQ || s->len > SQ_LONGEST || s->at > 0x17FF0 || bytes > 0x17FF0 + 132 - s->at) s->fmt = FMT_NONE;
    }
    if (!kit_ok) { kit.free_at = KIT_AT; kit.id = 0; }
    edits_from_kit(-1);
}

void engine_init(void) {
    kit_load();
    for (int p = 0; p < PATTERNS; p++) pat[p].bars = 1;
}
