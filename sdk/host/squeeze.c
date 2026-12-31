/* The encoder of squeezed samples (examples/twelveson/squeeze.h), for the page: web/taller/wasm.sh.
 *
 * For every block it looks for the corrections that sound closest to the original for their size:
 * the error is weighed so that it may be larger where the sound itself is strong (its spectrum by
 * linear prediction) and while it is loud, and `price` says what a byte is worth. Several
 * ways through a block are followed at once, because each correction changes the predictions after it. */
#include <math.h>
#include <string.h>
#include "../examples/twelveson/squeeze.h"
#define P 10
#define MANY 4
#define MAX (1 << 20)
typedef struct { sq_mind m; float cost, e[P], z[P]; } way_t;            /* last errors, and weighed */
static int16_t pcm[MAX];
static uint8_t out[MAX * 2 / 3];
static float A1[P], A2[P], weight;
static int size;

static float block(const way_t *from, const int16_t *x, int m, int mode, int scale, int many, float limit, way_t *end, uint8_t *codes) {
    static way_t w[2][MANY];
    static uint8_t c[2][MANY][SQ_BLOCK];
    int n = 1, now = 0, L = SQ_LEVELS[mode], step = SQ_STEP[scale];
    w[0][0] = *from;
    w[0][0].cost = 0;
    for (int i = 0; i < m; i++) {
        struct { float cost, z, e; int way, k; } best[MANY];
        int have = 0, guess[MANY];
        for (int j = 0; j < n; j++) {
            const way_t *u = &w[now][j];
            guess[j] = sq_guess(&u->m);
            float base = 0;
            for (int k = 0; k < P; k++) base += A1[k] * u->e[k] - A2[k] * u->z[k];
            int k0 = 0, k1 = L - 1;
            if (L > 4) {                            /* only the four around the place where the weighed error is nothing */
                float want = ((float)(x[i] - guess[j]) + base) / (float)step;
                want = want > 40 ? 40 : want < -40 ? -40 : want;
                int mid = (int)floorf((want + (float)(L - 1)) * 0.5f);
                k0 = mid - 1 < 0 ? 0 : mid - 1 > L - 4 ? L - 4 : mid - 1;
                k1 = k0 + 3;
            }
            for (int k = k0; k <= k1; k++) {
                float e = (float)(x[i] - sq_clip(guess[j] + (2 * k + 1 - L) * step)), z = e + base, cost = u->cost + z * z * weight;
                if (cost >= limit || (have == many && cost >= best[have - 1].cost)) continue;
                int at = have < many ? have++ : have - 1;
                for (; at > 0 && best[at - 1].cost > cost; at--) best[at] = best[at - 1];
                best[at].cost = cost; best[at].z = z; best[at].e = e; best[at].way = j; best[at].k = k;
            }
        }
        if (!have) return 1e30f;
        for (int j = 0; j < have; j++) {
            way_t *t = &w[!now][j];
            const way_t *u = &w[now][best[j].way];
            t->m = u->m;
            sq_learn(&t->m, guess[best[j].way], (2 * best[j].k + 1 - L) * step);
            t->cost = best[j].cost;
            for (int k = P - 1; k > 0; k--) { t->e[k] = u->e[k - 1]; t->z[k] = u->z[k - 1]; }
            t->e[0] = best[j].e;
            t->z[0] = best[j].z;
            memcpy(c[!now][j], c[now][best[j].way], (size_t)i);
            c[!now][j][i] = (uint8_t)best[j].k;
        }
        now = !now;
        n = have;
    }
    *end = w[now][0];
    memcpy(codes, c[now][0], (size_t)m);
    return end->cost;
}

static void listen(int at, int n) {                 /* the spectrum around a block -> A1, A2 */
    float R[P + 1] = {0}, a[P + 1] = {1}, v[320];
    for (int i = 0; i < 320; i++) {
        int q = at + SQ_BLOCK / 2 - 160 + i;
        v[i] = q >= 0 && q < n ? (float)pcm[q] * (0.5f - 0.5f * cosf(6.2831853f * ((float)i + 0.5f) / 320.0f)) : 0.0f;
    }
    for (int k = 0; k <= P; k++) for (int i = k; i < 320; i++) R[k] += v[i] * v[i - k];
    float E = R[0] = R[0] * 1.0005f + 100.0f;
    for (int i = 1; i <= P; i++) {
        float k = -R[i], t[P + 1];
        for (int j = 1; j < i; j++) k -= a[j] * R[i - j];
        k /= E;
        memcpy(t, a, sizeof t);
        for (int j = 1; j < i; j++) a[j] = t[j] + k * t[i - j];
        a[i] = k;
        E *= 1.0f - k * k;
    }
    for (int i = 0; i < P; i++) { A1[i] = a[i + 1] * powf(0.9f, (float)(i + 1)); A2[i] = a[i + 1] * powf(0.5f, (float)(i + 1)); }
}

__attribute__((export_name("sq_pcm"))) int16_t *sq_pcm(void) { return pcm; }
__attribute__((export_name("sq_out"))) uint8_t *sq_out(void) { return out; }
/* -> bytes, 0 when it does not fit a 16-bit table */
__attribute__((export_name("sq_encode"))) int sq_encode(int n, float price) {
    static const int BYTES[8] = {0, 8, 5, 4, 3, 2};
    if (n < 1 || n > MAX) return 0;
    way_t way;
    int guess[6] = {0, 20, 18, 16, 14, 8};
    float loud = 0;
    memset(&way, 0, sizeof way);
    way.m.w[3] = 1 << 14;
    way.m.w[2] = -(1 << 13);
    size = 2 * SQ_KEYS(n);
    for (int at = 0; at < n; at += SQ_BLOCK) {
        int m = n - at < SQ_BLOCK ? n - at : SQ_BLOCK;
        if (at % SQ_KEY == 0) {
            if (size > 65000) return 0;
            out[at / SQ_KEY * 2] = (uint8_t)size;
            out[at / SQ_KEY * 2 + 1] = (uint8_t)(size >> 8);
            for (int i = 0; i < 8; i++) { int x = i < 4 ? way.m.h[i] : way.m.w[i - 4]; out[size++] = (uint8_t)x; out[size++] = (uint8_t)(x >> 8); }
        }
        listen(at, n);
        float zx[P] = {0}, en = 0;                  /* how loud it is, weighed: a loud moment covers the next ones */
        for (int i = -P; i < m; i++) {
            float t = at + i >= 0 ? (float)pcm[at + i] : 0.0f;
            for (int k = 0; k < P; k++) t += (at + i - 1 - k >= 0 ? A1[k] * (float)pcm[at + i - 1 - k] : 0.0f) - A2[k] * zx[k];
            for (int k = P - 1; k > 0; k--) zx[k] = zx[k - 1];
            zx[0] = t;
            if (i >= 0) en += t * t;
        }
        en /= (float)m;
        loud = en > loud * 0.6f ? en : loud * 0.6f;
        weight = powf(loud + 100.0f, -0.8f);

        /* one way first, to find each mode's step; then the best ones with all */
        way_t end, kept = way;
        uint8_t code[SQ_BLOCK], keep[SQ_BLOCK];
        float cost[6], top = 1e30f;
        int step[6], mode = 0, scale = 0;
        for (int q = 0; q < 6; q++) {
            float bytes = price * (float)(1 + (q ? (m + BYTES[q] - 1) / BYTES[q] : 0));
            int s = q ? guess[q] : 0;
            float c = block(&way, pcm + at, m, q, s, 1, 1e29f, &end, code);
            for (int dir = -1; q && dir <= 1; dir += 2)
                for (int wide = 4; wide; wide >>= 1)
                    for (;;) {
                        int t = s + dir * wide;
                        if (t < 0 || t > 31) break;
                        float d = block(&way, pcm + at, m, q, t, 1, c, &end, code);
                        if (d >= c) break;
                        c = d;
                        s = t;
                    }
            step[q] = s;
            if (q) guess[q] = s;
            cost[q] = c + bytes;
        }
        for (int turn = 0; turn < 3; turn++) {
            int q = 0;
            for (int i = 1; i < 6; i++) if (cost[i] < cost[q]) q = i;
            float bytes = price * (float)(1 + (q ? (m + BYTES[q] - 1) / BYTES[q] : 0));
            for (int s = q ? step[q] - 1 : 0; s <= (q ? step[q] + 1 : 0); s++) {
                if (s < 0 || s > 31) continue;
                float c = block(&way, pcm + at, m, q, s, MANY, top - bytes, &end, code) + bytes;
                if (c < top) { top = c; kept = end; memcpy(keep, code, sizeof keep); mode = q; scale = s; }
            }
            cost[q] = 1e30f;
        }
        way = kept;
        out[size++] = (uint8_t)(mode << 5 | scale);
        for (int i = 0; mode && i < m; i += BYTES[mode]) {
            int b = 0;
            for (int k = BYTES[mode] - 1; k >= 0; k--) b = b * SQ_LEVELS[mode] + (i + k < m ? keep[i + k] : 0);
            out[size++] = (uint8_t)b;
        }
    }
    return size > 65535 ? 0 : size;
}
