/* The punch-in effects that work on the sound itself; those that play the hits again are in engine.c.
 * What each does follows Presethead's Amenity (github.com/ejtb76/amenity); the code is written for this synth.
 *
 *   stretch    every hit four times slower at its own pitch: 38 ms grains, 10 ms from one to the next
 *   LO-FI      6 kHz and 6 bits, with no filter
 *   FEEDBACK   a 12 ms delay that rings on E, 75 %
 *
 * Stretching needs no more than the first quarter of what lies between two hits, so 157 ms of memory
 * last for 0.6 s. It is the sampler's ring, which the two never want at the same time. */
#include "twelveson.h"
#include "jt4000.h"
#include "jt_dsp.h"

#define MASK (RING - 1)
#define HOP 990u
#define FADE 260u
#define ROOT 316                                    /* E2, 82.4 Hz */
volatile int8_t glitch_hand = -1, glitch_seq = -1, punch_layer;
int8_t scope[128];

static struct { uint32_t t, kept, from, was, age; bool on, full; } st;     /* all counted from the hit */
static int16_t line[ROOT];
static int line_at;
static float fb, held, lofi_ph, pop, last;

static inline float clip1(float x) { return x > 1.0f ? 1.0f : x < -1.0f ? -1.0f : x; }
static inline float grain(uint32_t i) { return i < st.kept ? (float)ring[i & MASK] * (1.0f / 32767.0f) : 0.0f; }

void glitch_mark(void) {                            /* a hit begins with the next sample */
    if (fx_now != FX_STRETCH) return;
    st.t = st.kept = st.from = st.was = st.age = 0;
    st.on = true;
    st.full = false;
    pop = last;                                     /* what is cut off is let out in 2 ms */
}

static float stretched(float in) {
    if (st.kept - st.from >= RING) st.full = true;
    if (!st.full) ring[st.kept++ & MASK] = (int16_t)(clip1(in) * 32767.0f);
    float y = grain(st.from + st.age);
    if (st.t >= HOP && st.age < FADE) {
        float old = grain(st.was + HOP + st.age);
        y = old + (y - old) * (float)st.age * (1.0f / (float)FADE);
    }
    st.t++;
    if (++st.age >= HOP) { st.was = st.from; st.from = st.t >> 2; st.age = 0; }
    return y * 0.8f;
}

/* x: n samples, about -1..1, before the last limiter */
void glitch_run(float *x, int n) {
    static int skip, seen;
    if (fx_now != FX_STRETCH && st.on) { st.on = false; pop = last - x[0]; }
    fb += ((punch_layer == PUNCH_FEEDBACK ? 0.75f : 0.0f) - fb) * 0.1f;
    float level = 1.0f - 0.45f * fb;                /* as loud as without */
    for (int i = 0; i < n; i++) {
        float y = x[i];
        if (st.on) { y = stretched(y); if (st.t == 1) pop -= y; }
        y += pop;
        pop *= 0.92f;
        last = y;
        if (punch_layer == PUNCH_LOFI) {
            lofi_ph += 6000.0f / PLAY_RATE;
            if (lofi_ph >= 1.0f) { lofi_ph -= 1.0f; held = (float)(int)(y * 32.0f + (y >= 0.0f ? 0.5f : -0.5f)) * (1.0f / 32.0f); }
            y = held;
        }
        y = clip1(y + (float)line[line_at] * (1.0f / 32767.0f) * fb);         /* the line always runs: it is right when it comes in */
        line[line_at] = (int16_t)(y * 32767.0f);
        if (++line_at >= ROOT) line_at = 0;
        y *= level;
        x[i] = y;
        /* for the display: one screen from a rising edge, 10 ms wide */
        if (seen < 256) { if (seen & 1) scope[seen >> 1] = (int8_t)(clip1(y) * 100.0f); seen++; }
        else if (++skip > 500 && y >= 0.0f) skip = seen = 0;
    }
}
