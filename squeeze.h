/* The squeezed sample format, FMT_SQ: 1.3 to 2 bits a sample. The synth decodes it (engine.c), the
 * page's encoder (host/squeeze.c, as WebAssembly) decodes it too while it looks for the best code,
 * so both have this file.
 *
 * Each sample is predicted from the last four by weights that learn as they go (as in QOA, by
 * Dominic Szablewski), and what is stored is the correction. Blocks of 120 samples begin with a
 * byte: how many values a correction may take, 1 to 16 (bits 5..7), and how far apart they are
 * (bits 0..4). With 1 nothing follows: silence and dying tails cost 1/15 bit a sample. The others
 * are packed 8, 5, 4, 3 or 2 to a byte, base L, first one lowest.
 * Every 16 blocks there is a key: the four last samples and the weights as they then are. A table
 * in front, 16 bits a key, says where from the sample's start each one lies. */
#ifndef SQUEEZE_H
#define SQUEEZE_H
#include <stdint.h>
#define SQ_BLOCK 120
#define SQ_KEY (16 * SQ_BLOCK)
#define SQ_KEYS(len) (((len) + SQ_KEY - 1) / SQ_KEY)
static const uint8_t SQ_LEVELS[8] = {1, 2, 3, 4, 6, 16, 1, 1}, SQ_PACKED[8] = {0, 8, 5, 4, 3, 2, 0, 0};
static const int16_t SQ_STEP[32] = {2, 3, 4, 5, 7, 9, 12, 16, 21, 28, 38, 51, 69, 92, 124, 167, 224, 300, 403, 542, 728, 977, 1313,
    1764, 2369, 3183, 4275, 5743, 7714, 10362, 13919, 18697};

typedef union { struct { int16_t h[4], w[4]; }; uint32_t two[4]; } sq_mind;          /* h[3]: the sample now */
static inline int sq_clip(int x) { return x > 32767 ? 32767 : x < -32768 ? -32768 : x; }
static inline int sq_guess(const sq_mind *m) {
    uint32_t p = 0;                                 /* it may wrap, and does so alike everywhere */
    for (int i = 0; i < 4; i++) p += (uint32_t)(m->h[i] * m->w[i]);
    return (int32_t)p >> 13;
}
static inline void sq_learn(sq_mind *m, int guess, int r) {
    int d = r >> 4;
    for (int i = 0; i < 4; i++) m->w[i] = (int16_t)sq_clip(m->w[i] + (m->h[i] < 0 ? -d : d));
    m->h[0] = m->h[1]; m->h[1] = m->h[2]; m->h[2] = m->h[3];
    m->h[3] = (int16_t)sq_clip(guess + r);
}

typedef struct { const uint8_t *q; sq_mind m; int16_t step; uint8_t left, blocks, levels, packed, in, byte; } sq_t;
static inline void sq_seek(sq_t *s, const uint8_t *sample, uint32_t key) {     /* before the key's first sample */
    s->q = sample + (sample[2 * key] | sample[2 * key + 1] << 8);
    s->left = s->blocks = 0;
}
static inline void sq_block(sq_t *s) {              /* a block's first byte, and the key before it */
    if (!s->blocks) {
        const struct { sq_mind m; } __attribute__((packed)) *key = (const void *)s->q;
        s->m = key->m;
        s->q += 16;
        s->blocks = 16;
    }
    s->blocks--;
    int b = *s->q++;
    s->levels = SQ_LEVELS[b >> 5];
    s->packed = SQ_PACKED[b >> 5];
    s->step = SQ_STEP[b & 31];
    s->left = SQ_BLOCK;
    s->in = 0;
}
#ifdef __ARM_FEATURE_DSP
/* sq_guess and sq_learn, two numbers to an instruction: 25 to 35 cycles a sample */
#include <arm_acle.h>
static inline void sq_run(sq_t *s, int n) {         /* n samples on */
    while (n > 0) {
        if (!s->left) sq_block(s);
        int now = n < s->left ? n : s->left;
        n -= now;
        s->left = (uint8_t)(s->left - now);
        uint32_t ha = s->m.two[0], hb = s->m.two[1], wa = s->m.two[2], wb = s->m.two[3], byte = s->byte, in = s->in, L = s->levels, packed = s->packed;
        const uint8_t *q = s->q;
        int step = s->step;
        do {
            int r = 0;
            if (packed) {
                if (!in) { byte = *q++; in = packed; }
                in--;
                uint32_t rest = byte / L;
                r = (int)(2 * (byte - rest * L) + 1 - L) * step;
                byte = rest;
            }
            int x = ((int)__smlad((int16x2_t)hb, (int16x2_t)wb, (int)__smuad((int16x2_t)ha, (int16x2_t)wa)) >> 13) + r;
            int d = r >> 4;
            uint32_t up = (uint32_t)(d & 0xFFFF) * 0x10001u, down = (uint32_t)(-d & 0xFFFF) * 0x10001u;
            __ssub16((int16x2_t)ha, 0);
            wa = (uint32_t)__qadd16((int16x2_t)wa, (int16x2_t)__sel((uint8x4_t)up, (uint8x4_t)down));
            __ssub16((int16x2_t)hb, 0);
            wb = (uint32_t)__qadd16((int16x2_t)wb, (int16x2_t)__sel((uint8x4_t)up, (uint8x4_t)down));
            ha = ha >> 16 | hb << 16;
            hb = hb >> 16 | (uint32_t)__ssat(x, 16) << 16;
        } while (--now);
        s->m.two[0] = ha; s->m.two[1] = hb; s->m.two[2] = wa; s->m.two[3] = wb;
        s->byte = (uint8_t)byte;
        s->in = (uint8_t)in;
        s->q = q;
    }
}
#else
static inline void sq_run(sq_t *s, int n) {
    while (n-- > 0) {
        if (!s->left) sq_block(s);
        s->left--;
        int r = 0;
        if (s->packed) {
            if (!s->in) { s->byte = *s->q++; s->in = s->packed; }
            s->in--;
            r = (2 * (s->byte % s->levels) + 1 - s->levels) * s->step;
            s->byte /= s->levels;
        }
        sq_learn(&s->m, sq_guess(&s->m), r);
    }
}
#endif
#endif
