/* TWELVESON: a 12-bit sampler and drum machine in the manner of the SP-1200. Sixteen samples in
 * flash, eight voices, sixteen patterns. The samples come from the web page that builds the
 * .bin, or over USB: the synth is a sound card to the computer, and records what it plays.
 *
 * What the keys do depends on the page:
 *
 *   OSC       the pads.  Sliders: tune, fine, start, end, mode, choke group, mixer channel
 *   LFO       the chosen pad at sixteen pitches.  Octave, tune, fine
 *   FILTER    the pads.  Low-pass, and how fast it closes after the hit.  Third slider, GLITCH: the keys
 *             are sixteen punch-in effects, for as long as they are held; SELECT adds feedback, lo-fi or an octave down
 *   AMP       the pads.  Level, decay
 *   ARP       the sixteen steps of the chosen pad.  Tempo, swing, bar, length, pattern, next, quantize, click
 *   SETTINGS  the pads.  Sample over USB, the kit as it was flashed, MIDI channel
 *
 *   the same button again    next slider.  Hold the button and turn SELECT: choose the slider
 *   SELECT turn              the slider's value
 *   SELECT tap               play / stop
 *   knobs                    the synth's analog filter, over everything
 *   hold a page's button and move a knob: OSC start, end.  LFO tune, fine.  FILTER filter, envelope.
 *                            AMP level, decay.  ARP tempo, swing
 *   ARP opened from LFO      the keys are the pad's notes here too: each goes on the cursor's step, and the cursor moves on.
 *                            The same note again: out.  SELECT turn: the cursor, so rests as well.  ARP again: the sliders
 *   on the steps             touch: a hit here or not.  Hold the step and turn SELECT: its pitch.
 *                            Hold it and tap SELECT: accent
 *   hold ARP and             touch a key: choose the pad whose steps these are
 *   hold AMP and             touch a key: mute the pad, or let it sound again
 *   hold FILTER and          touch a key: its glitch.  While recording, glitches go into the pattern too
 *   hold SELECT and          turn: tempo.  Touch a key: pattern 1..16, at the end of the present one
 *                            tap a button: mute its channel of the mixer, 1 to 6, or let it sound again
 *                            hold it for a second. OSC: copy the pattern.  LFO: paste.  AMP: clear.  FILTER: clear
 *                            the chosen pad's hits, or the glitches with GLITCH on the display.  SETTINGS: save
 *                            everything.  ARP: record; when stopped, the first hit starts the pattern
 *   sampling                 SETTINGS, SAMPLEAR, tap SELECT.  Play something on the computer into "JT-4000 SDK".
 *                            Touch a key: where it goes.  Turn SELECT: 12, 8 or 4 bits, or 4 bits and half the rate.
 *                            Tap SELECT: wait for the sound and record.  Again: stop.  Any other button: leave
 *
 * MIDI in: notes 36 to 51 are the pads, 20 to 35 the glitches, 60 to 96 the chosen pad at that pitch; clock, start, stop. */
#include "twelveson.h"
#include "jt4000.h"
#include "jt_dsp.h"
#include "jt_ui.h"

enum { PG_PAD, PG_PITCH, PG_FILTER, PG_AMP, PG_SEQ, PG_KIT, PAGES };
enum { P_TUNE, P_FINE, P_START, P_END, P_MODE, P_CHOKE, P_FILTER, P_FENV, P_LEVEL, P_DECAY, P_OCTAVE,
       P_TEMPO, P_SWING, P_BAR, P_BARS, P_PATTERN, P_NEXT, P_QUANT, P_CLICK, P_SAMPLE, P_RESTORE, P_CHANNEL, P_GLITCH, P_MIXER, P_BANK };
typedef struct { const char *name; uint8_t id; int16_t lo, hi; } item_t;
static const item_t PAD_ITEMS[] = {{"TUNE", P_TUNE, -24, 24}, {"FINO", P_FINE, -50, 50}, {"INICIO", P_START, 0, 255}, {"FIN", P_END, 0, 255},
                                   {"MODO", P_MODE, 0, 2}, {"CHOKE", P_CHOKE, 0, 4}, {"MIXER", P_MIXER, 1, CHANNELS}};
static const item_t PITCH_ITEMS[] = {{"OCTAVA", P_OCTAVE, -2, 2}, {"TUNE", P_TUNE, -24, 24}, {"FINO", P_FINE, -50, 50}};
static const item_t FILTER_ITEMS[] = {{"FILTRO", P_FILTER, 0, 127}, {"F.ENV", P_FENV, 0, 127}, {"GLITCH", P_GLITCH, 0, PUNCHES - 1}};
static const item_t AMP_ITEMS[] = {{"NIVEL", P_LEVEL, 0, 200}, {"DECAY", P_DECAY, 0, 127}};
static const item_t SEQ_ITEMS[] = {{"TEMPO", P_TEMPO, 40, 240}, {"SWING", P_SWING, 0, 25}, {"COMPAS", P_BAR, 0, 3}, {"LARGO", P_BARS, 1, 4},
                                   {"PATTERN", P_PATTERN, 0, 15}, {"SIGUE", P_NEXT, 0, 16}, {"QUANT", P_QUANT, 0, 4}, {"CLICK", P_CLICK, 0, 1}};
static const item_t KIT_ITEMS[] = {{"SAMPLEAR", P_SAMPLE, 0, 0}, {"KIT ORIG", P_RESTORE, 0, 0}, {"MIDI CH", P_CHANNEL, 0, 16}, {"KIT", P_BANK, 0, KITS - 1}};
#define COUNT(a) (uint8_t)(sizeof a / sizeof a[0])
static const struct { const item_t *it; uint8_t n; int8_t knob[2]; } PAGE[PAGES] = {
    {PAD_ITEMS, COUNT(PAD_ITEMS), {2, 3}}, {PITCH_ITEMS, COUNT(PITCH_ITEMS), {1, 2}}, {FILTER_ITEMS, COUNT(FILTER_ITEMS), {0, 1}},
    {AMP_ITEMS, COUNT(AMP_ITEMS), {0, 1}}, {SEQ_ITEMS, COUNT(SEQ_ITEMS), {0, 1}}, {KIT_ITEMS, COUNT(KIT_ITEMS), {-1, -1}}};
static uint8_t page, sel[PAGES];
static int wave_pad = -1;                           /* whose wave is drawn; -1: afresh */
static bool melody, on_notes;
static int octave, cursor, bar;                             /* the PITCH page's shift; the bar the steps show */
static const uint8_t QUANTS[5] = {1, 12, 16, 24, 48};                   /* ticks: off, 1/32, 1/16 triplet, 1/16, 1/8 */

/* ---- patterns to start with, for the kit the .bin comes with ---- */
static const char *const DEMO[][2] = {              /* one string a pad and bar: x hit, X accent, o an octave.. a..g = pitch */
    /* pattern 1: boom bap, two bars */
    {"0/0/0", "X......x..x....."}, {"0/0/1", "....X.......X..."}, {"0/0/2", "x.x.x.x.x.x.x.x."}, {"0/0/12", "X......x..e....."},
    {"0/1/0", "X......x..x..x.."}, {"0/1/1", "....X..x....X..."}, {"0/1/2", "x.x.x.x.x.x.x..."}, {"0/1/3", "..............x."}, {"0/1/12", "X......c..c..e.."},
    /* pattern 2: chopped house */
    {"1/0/0", "X...X...X...X..."}, {"1/0/4", "....X.......X..."}, {"1/0/3", "..x...x...x...x."}, {"1/0/11", "xxxxxxxxxxxxxxxx"}, {"1/0/13", "..x..x....c..c.."},
    /* pattern 3: electro */
    {"2/0/8", "X.....x...X....."}, {"2/0/9", "....X.......X..."}, {"2/0/2", "xxXxxxXxxxXxxxXx"}, {"2/0/10", "...x..x....x..x."}, {"2/0/12", "X..X..c..X..e..g"},
};
static const uint8_t DEMO_BARS[3] = {2, 1, 1};

static void demo_patterns(void) {
    for (int p = 0; p < PATTERNS; p++) { pat[p].n = 0; pat[p].next = 0; pat[p].bars = p < 3 ? DEMO_BARS[p] : 1; }
    for (unsigned i = 0; i < sizeof DEMO / sizeof DEMO[0]; i++) {
        const char *w = DEMO[i][0], *h = DEMO[i][1];
        int pd = w[4] - '0', b = w[2] - '0';
        if (w[5]) pd = pd * 10 + w[5] - '0';
        pattern = (uint8_t)(w[0] - '0');
        for (int s = 0; s < 16; s++) {
            if (h[s] == '.') continue;
            static const int8_t NOTE[7] = {9, 11, 0, 2, 4, 5, 7};       /* a b c d e f g */
            bool letter = h[s] >= 'a' && h[s] <= 'g';
            event_add(pd, (b * 16 + s) * TICKS, letter ? NOTE[h[s] - 'a'] - (h[s] <= 'b' ? 12 : 0) + (h[s] == 'c' ? 3 : 0) : 0, h[s] == 'X', 0);
        }
    }
    pattern = queued = 0;
    changed = 0;
}

/* ---- saving: this firmware keeps to the last 14 KiB of the store, examples/juniper6 to the first 10 ---- */
#define AT_SETTINGS 0x2800
#define AT_PATTERNS 0x2900                          /* 16 of 784 */
#define TAG_SETTINGS JT_TAG('D', 'O', 'S', '1')
#define TAG_PATTERN JT_TAG('D', 'O', 'P', '1')
typedef struct {
    uint32_t kit;
    edit_t ed[PADS];
    uint8_t n[PATTERNS], bars[PATTERNS], next[PATTERNS];                /* bars 0: never saved */
    uint16_t mutes;
    uint8_t tempo, swing, quant, metronome, midi_ch, pattern, selected, channel_mutes;
} settings_t;
static uint8_t kept_n[PATTERNS], kept_bars[PATTERNS], kept_next[PATTERNS];

static void settings_now(settings_t *to);
static bool save_all(void) {
    settings_t c;
    bool ok = true;
    for (int p = 0; p < PATTERNS; p++) {
        if (!(changed >> p & 1)) continue;
        if (jt_store_save((uint16_t)(AT_PATTERNS + 784 * p), TAG_PATTERN, pat[p].e, pat[p].n * (int)sizeof(event_t))) {
            kept_n[p] = pat[p].n; kept_bars[p] = pat[p].bars; kept_next[p] = pat[p].next;
            jt_irq_off(); changed &= ~(1u << p); jt_irq_on();
        } else ok = false;
    }
    settings_now(&c);
    return jt_store_save(AT_SETTINGS, TAG_SETTINGS, &c, sizeof c) && ok;
}
static void settings_now(settings_t *to) {
    settings_t c;
    c.kit = kit.id;
    for (int i = 0; i < PADS; i++) { c.ed[i] = ed[i]; c.ed[i].choke |= (uint8_t)((channel[i] + 1) << 4); }     /* its channel rides in the upper half */
    for (int p = 0; p < PATTERNS; p++) { c.n[p] = kept_n[p]; c.bars[p] = kept_bars[p]; c.next[p] = kept_next[p]; }
    c.mutes = mutes; c.tempo = tempo; c.swing = swing; c.quant = quant; c.metronome = metronome; c.midi_ch = midi_ch;
    c.pattern = queued; c.selected = selected; c.channel_mutes = channel_mutes;
    *to = c;
}
static void settings_use(settings_t c);
static void load_all(void) {
    settings_t c;
    if (!jt_store_load(AT_SETTINGS, TAG_SETTINGS, &c, sizeof c)) return;
    for (int p = 0; p < PATTERNS; p++) {
        if (c.bars[p] < 1 || c.bars[p] > 4 || c.n[p] > EVENTS) continue;
        jt_oled_clear();
        jt_text_mid(4, "CARGANDO");
        jt_frame(16, 18, 96, 8);
        jt_box(18, 20, 92 * (p + 1) / PATTERNS, 4, true);
        jt_oled_flush();
        if (!jt_store_load((uint16_t)(AT_PATTERNS + 784 * p), TAG_PATTERN, pat[p].e, c.n[p] * (int)sizeof(event_t))) continue;
        pat[p].n = kept_n[p] = c.n[p];
        pat[p].bars = kept_bars[p] = c.bars[p];
        pat[p].next = kept_next[p] = c.next[p] > PATTERNS ? 0 : c.next[p];
    }
    for (int k = kit_count(); k-- && c.kit != kit.id;) kit_use(k);     /* the one that was in use; the first, if none is it */
    settings_use(c);
}
static void settings_use(settings_t c) {
    if (c.kit == kit.id) for (int i = 0; i < PADS; i++) {                /* another kit: its own settings */
        int ch = c.ed[i].choke >> 4;
        c.ed[i].choke &= 15;
        if (c.ed[i].choke > 4 || c.ed[i].mode >= MODES) continue;
        ed[i] = c.ed[i];
        if (ch >= 1 && ch <= CHANNELS) channel[i] = (uint8_t)(ch - 1);          /* 0: saved before there was a mixer */
    }
    mutes = c.kit == kit.id ? c.mutes : 0;
    channel_mutes = c.kit == kit.id ? c.channel_mutes & ((1u << CHANNELS) - 1) : 0;
    tempo = c.tempo < 40 || c.tempo > 240 ? 92 : c.tempo;
    swing = c.swing > 25 ? 0 : c.swing;
    quant = c.quant;
    metronome = c.metronome;
    midi_ch = c.midi_ch > 16 ? 0 : c.midi_ch;
    pattern = queued = c.pattern % PATTERNS;
    selected = c.selected % PADS;
}

/* ---- values ---- */
static int get(const item_t *it) {
    volatile edit_t *e = &ed[selected];
    switch (it->id) {
    case P_TUNE: return e->tune;
    case P_FINE: return e->fine;
    case P_START: return e->start;
    case P_END: return e->end;
    case P_MODE: return e->mode;
    case P_CHOKE: return e->choke;
    case P_FILTER: return e->filter;
    case P_FENV: return e->fenv;
    case P_LEVEL: return e->level;
    case P_DECAY: return e->decay;
    case P_OCTAVE: return octave;
    case P_TEMPO: return tempo;
    case P_SWING: return swing;
    case P_BAR: return bar;
    case P_BARS: return pat[pattern].bars;
    case P_PATTERN: return queued;
    case P_NEXT: return pat[pattern].next;
    case P_QUANT: for (int i = 0; i < 5; i++) if (QUANTS[i] == quant) return i; return 3;
    case P_CLICK: return metronome;
    case P_CHANNEL: return midi_ch;
    case P_GLITCH: return punch_layer;
    case P_MIXER: return channel[selected] + 1;
    case P_BANK: return bank;
    default: return 0;
    }
}
static char *put_n(char *b, int n) {                /* 2/4 */
    return jt_num(jt_put(jt_num(b, n + 1), "/"), kit_count());
}
static void say(const char *a, const char *b);
static void change_kit(int n) {
    char l[17];
    if (n >= kit_count()) { say("NO HAY", "ESE KIT"); return; }
    kit_use(n);
    wave_pad = -1;
    put_n(jt_put(l, "KIT "), n);
    say(l, kit.name);
}
static void set(const item_t *it, int x) {
    volatile edit_t *e = &ed[selected];
    x = x < it->lo ? it->lo : x > it->hi ? it->hi : x;
    if (x == get(it)) return;
    switch (it->id) {
    case P_TUNE: e->tune = (int8_t)x; break;
    case P_FINE: e->fine = (int8_t)x; break;
    case P_START: e->start = (uint8_t)(x > e->end ? e->end : x); break;
    case P_END: e->end = (uint8_t)(x < e->start ? e->start : x); break;
    case P_MODE: e->mode = (uint8_t)x; break;
    case P_CHOKE: e->choke = (uint8_t)x; break;
    case P_FILTER: e->filter = (uint8_t)x; break;
    case P_FENV: e->fenv = (uint8_t)x; break;
    case P_LEVEL: e->level = (uint8_t)x; break;
    case P_DECAY: e->decay = (uint8_t)x; break;
    case P_OCTAVE: octave = x; break;
    case P_TEMPO: tempo = (uint8_t)x; break;
    case P_SWING: swing = (uint8_t)x; break;
    case P_BAR: bar = x < pat[pattern].bars ? x : pat[pattern].bars - 1; cursor = bar * 16 + cursor % 16; break;
    case P_BARS: jt_irq_off(); pat[pattern].bars = (uint8_t)x; changed |= 1u << pattern; jt_irq_on(); if (bar >= x) bar = x - 1; break;
    case P_PATTERN: jt_irq_off(); queued = (uint8_t)x; if (!playing) pattern = queued; jt_irq_on(); break;
    case P_NEXT: jt_irq_off(); pat[pattern].next = (uint8_t)x; changed |= 1u << pattern; jt_irq_on(); break;
    case P_QUANT: quant = QUANTS[x]; break;
    case P_CLICK: metronome = (uint8_t)x; break;
    case P_CHANNEL: midi_ch = (uint8_t)x; break;
    case P_GLITCH: punch_layer = (int8_t)x; break;
    case P_MIXER: channel[selected] = (uint8_t)(x - 1); break;
    case P_BANK: if (x < kit_count()) change_kit(x); break;
    }
}
static char *tenths(char *b, float s) {             /* 1.2S */
    int t = (int)(s * 10.0f);
    return jt_put(jt_num(jt_put(jt_num(b, t / 10), "."), t % 10), "S");
}
static void show(const item_t *it, char *b) {
    static const char *const MODES_[] = {"SHOT", "GATE", "LOOP"}, *const Q[] = {"NO", "1/32", "1/16T", "1/16", "1/8"};
    int x = get(it);
    switch (it->id) {
    case P_TUNE: case P_FINE: case P_OCTAVE: jt_num(x > 0 ? jt_put(b, "+") : b, x); break;
    case P_MIXER: jt_num(jt_put(b, "CANAL "), x); break;
    case P_MODE: jt_put(b, MODES_[x % 3]); break;
    case P_CHOKE: if (x) jt_num(b, x); else jt_put(b, "NO"); break;
    case P_FILTER: case P_DECAY: if (x == 127) jt_put(b, "OFF"); else jt_num(b, x); break;
    case P_FENV: if (x) jt_num(b, x); else jt_put(b, "OFF"); break;
    case P_TEMPO: if (ext_clock) jt_put(b, "EXT"); else jt_num(b, x); break;
    case P_SWING: jt_put(jt_num(b, 50 + x), "%"); break;
    case P_BAR: jt_num(jt_put(jt_num(b, x + 1), "/"), pat[pattern].bars); break;
    case P_PATTERN: jt_num(b, x + 1); break;
    case P_NEXT: if (x) jt_num(b, x); else jt_put(b, "SI MISMO"); break;
    case P_QUANT: jt_put(b, Q[x]); break;
    case P_CLICK: jt_put(b, x ? "ON" : "OFF"); break;
    case P_SAMPLE: tenths(b, sampler_seconds(selected)); break;
    case P_RESTORE: jt_put(b, "?"); break;
    case P_CHANNEL: if (x) jt_num(b, x); else jt_put(b, "ALL"); break;
    case P_BANK: put_n(b, x); break;
    default: jt_num(b, x);
    }
}

/* ---- display ---- */
static char said[2][17];
static uint32_t said_until, t_now;
static void say(const char *a, const char *b) { jt_put(said[0], a); jt_put(said[1], b); said_until = t_now + 900; }
static void say_n(const char *a, int n, const char *b) { char l[17]; jt_num(jt_put(l, a), n); say(l, b); }
static void draw_hold(const char *a, uint32_t held, uint32_t total) {
    jt_text_mid(1, a);
    jt_text_mid(12, "SEGUI APRETANDO");
    jt_frame(0, 23, JT_OLED_W, 9);
    jt_box(2, 25, (int)((JT_OLED_W - 4) * held / total), 5, true);
}
static void pad_name(char *b, int pad) {            /* its name, or PAD 5 */
    int n = 0;
    if (kit.pad[pad].fmt != FMT_NONE) while (n < 8 && kit.pad[pad].name[n]) { b[n] = kit.pad[pad].name[n]; n++; }
    b[n] = 0;
    if (!n) jt_num(jt_put(b, "PAD "), pad + 1);
}

#define WAVE_W 62
static uint8_t wave[WAVE_W];
static int wave_x;
static void draw_wave(int x0) {                     /* the chosen pad's sample, what START and END leave of it drawn full */
    const sample_t *s = &kit.pad[selected];
    if (wave_pad != selected) { wave_pad = selected; wave_x = 0; }
    for (int k = 0; k < 16 && wave_x < WAVE_W; k++, wave_x++)          /* a few columns a turn: long samples take a while to read */
        wave[wave_x] = (uint8_t)sample_peek(s, s->len * (uint32_t)wave_x / WAVE_W, (uint32_t)(s->len * (uint32_t)(wave_x + 1) / WAVE_W));
    int a = ed[selected].start * WAVE_W / 256, b = ed[selected].end * WAVE_W / 256;
    if (s->fmt == FMT_NONE) { jt_oled_text(x0 + 11, 16, "VACIO"); return; }
    for (int x = 0; x < wave_x; x++) {
        int h = wave[x] * 10 / 128;
        if (x >= a && x <= b) jt_box(x0 + x, 20 - h, 1, 2 * h + 1, true);
        else { jt_oled_pixel(x0 + x, 20 - h, true); jt_oled_pixel(x0 + x, 20 + h, true); }
    }
    if (a > 0) for (int y = 10; y < 32; y += 2) jt_oled_pixel(x0 + a, y, true);
    if (b < WAVE_W - 1) for (int y = 10; y < 32; y += 2) jt_oled_pixel(x0 + b, y, true);
}

/* ARP opened from LFO, where the keys are the chosen pad's notes: they go on being that. A note goes where the
 * cursor is, which then moves on; the same note again takes it out. SELECT turns the cursor (that is a rest), until
 * ARP pressed again brings the page's sliders. */
static int step_of(int k) { return melody ? cursor : bar * 16 + k; }
static void cursor_by(int n) {
    int len = pat[pattern].bars * 16;
    cursor = ((cursor + n) % len + len) % len;
    bar = cursor / 16;
}

static void draw_steps(void) {
    const pattern_t *p = &pat[pattern];
    uint16_t others = 0;
    for (int i = 0; i < p->n; i++) {
        int st = EV_TICK(p->e[i]) / TICKS - 16 * bar;
        if (st >= 0 && st < 16 && EV_LANE(p->e[i]) != selected) others |= (uint16_t)(1u << st);
    }
    for (int s = 0; s < 16; s++) {
        int x = s * 8;
        const event_t *e = event_find(selected, bar * 16 + s);
        if (e && melody) jt_box(x, 17 - (e->pitch < -13 ? -13 : e->pitch > 14 ? 14 : e->pitch) / 2, 7, EV_ACCENT(*e) ? 4 : 2, true);
        else if (e) {
            int h = EV_ACCENT(*e) ? 14 : 9;
            jt_box(x + 1, 25 - h, 6, h, true);
            if (e->pitch) {                         /* a notch: up or down from the middle */
                int y = 25 - h / 2 - e->pitch / 4;
                jt_box(x + 2, y < 26 - h ? 26 - h : y > 23 ? 23 : y, 4, 1, false);
            }
        } else jt_box(x + 3, s % 4 ? 22 : 20, 2, s % 4 ? 2 : 4, true);
        if (others >> s & 1) jt_box(x + 3, 27, 2, 1, true);
    }
    if (melody) jt_frame(cursor % 16 * 8, 27, 7, 5);
    if (seq_tick_now >= 0 && seq_tick_now / TICKS / 16 == bar) jt_box(seq_tick_now / TICKS % 16 * 8, 29, 8, 3, true);
}

static bool on_glitch(void) { return page == PG_FILTER && PAGE[page].it[sel[page]].id == P_GLITCH; }
static void draw_glitch(void) {
    static const char *const NAME[GLITCHES] = {"REPITE 1/4", "BUILD", "STRETCH", "ECO", "REPITE 1/8", "BAJA 1/8", "SUBE 1/8", "ACORTA 1/8",
                                               "REPITE 1/16", "BAJA 1/16", "SUBE 1/16", "ACORTA 1/16", "REPITE 1/32", "BAJA 1/32", "SUBE 1/32", "ACORTA 1/32"};
    static const char *const LAYER[PUNCHES] = {"", "+FEED", "+LOFI", "+OCT"};
    int g = glitch_hand >= 0 ? glitch_hand : fx_now, y = 0;
    const char *l = LAYER[punch_layer];
    jt_oled_text(0, 0, g >= 0 ? NAME[g] : "GLITCH");
    jt_oled_text(128 - 8 * jt_len(l), 0, l);
    for (int x = 0; x < 128; x++) {                 /* what comes out, as it is */
        int to = 20 - scope[x] * 11 / 100;
        if (x) jt_oled_line(x - 1, y, x, to, true);
        y = to;
    }
}

static void draw_page(void) {
    const item_t *it = &PAGE[page].it[sel[page]];
    char b[17], n[17];
    if (on_glitch()) { draw_glitch(); return; }
    show(it, b);
    if (page == PG_SEQ && melody && on_notes) {
        static const char KEY[] = "C C#D D#E F F#G G#A A#B ";
        const event_t *e = event_find(selected, cursor);
        pad_name(n, selected);
        jt_oled_text(0, 0, n);
        jt_num(b, cursor + 1);
        jt_oled_text(128 - 8 * jt_len(b), 0, b);
        if (e) {
            int x = e->pitch + 24;
            b[0] = KEY[x % 12 * 2]; b[1] = KEY[x % 12 * 2 + 1]; b[2] = 0;
            jt_oled_text(72, 0, b);
        }
        draw_steps();
        return;
    }
    if (page == PG_SEQ) {
        jt_oled_text(0, 0, it->name);
        jt_oled_text(128 - 8 * jt_len(b), 0, b);
        draw_steps();
        return;
    }
    jt_oled_text(0, 0, it->name);
    pad_name(n, selected);
    jt_oled_text(128 - 8 * jt_len(n), 0, n);
    if (it->id == P_RESTORE) { jt_oled_text(0, 14, "SELECT: VOLVER"); jt_oled_text(0, 24, "AL KIT DEL .BIN"); return; }
    jt_text_value(0, 14, 64, b);
    if (it->id == P_SAMPLE) { jt_oled_text(72, 14, "SELECT:"); jt_oled_text(72, 24, "ENTRAR"); }
    else draw_wave(66);
}

/* The six channels, as the six buttons lie: full = sounds, empty = muted; a dot for each pad on it */
static void draw_mixer(void) {
    jt_oled_text(0, 0, "MIXER");
    if (recording) jt_oled_text(104, 0, "REC");
    for (int c = 0; c < CHANNELS; c++) {
        int x = 1 + 21 * c, n = 0;
        bool on = !(channel_mutes >> c & 1);
        if (on) jt_box(x, 10, 20, 16, true); else jt_frame(x, 10, 20, 16);
        for (int r = 0; r < 8; r++)
            for (int k = 0; k < 8; k++)
                if (jt_font[jt_glyph((char)('1' + c))][r] >> k & 1) jt_oled_pixel(x + 6 + k, 14 + r, !on);
        for (int i = 0; i < PADS; i++) if (channel[i] == c && kit.pad[i].fmt != FMT_NONE && n < 9) jt_box(x + 1 + 2 * n++, 29, 1, 2, true);
    }
}

static void draw_knobs(void) {
    for (int i = 0; i < 2; i++) {
        const item_t *it = &PAGE[page].it[PAGE[page].knob[i]];
        char b[17];
        show(it, b);
        jt_oled_text(0, 16 * i, it->name);
        jt_oled_text(128 - 8 * jt_len(b), 16 * i, b);
        jt_frame(0, 9 + 16 * i, 128, 6);
        jt_box(2, 11 + 16 * i, (get(it) - it->lo) * 124 / (it->hi - it->lo), 2, true);
    }
}

static void draw_sampler(void) {
    static const char *const Q[4] = {"12 BITS", "8 BITS", "4 BITS", "4B LARGO"};
    char b[17], *p;
    bool host = jt_usb_audio_streaming();
    if (smp_state == SMP_LISTEN) {
        jt_num(jt_put(b, "PAD "), selected + 1);
        jt_oled_text(0, 0, b);
        jt_oled_text(128 - 8 * jt_len(Q[smp_quality]), 0, Q[smp_quality]);
        p = tenths(b, sampler_seconds(selected));
        *p = 0;
        jt_text_tall(0, 12, b);
        if (host) jt_text_tall(48, 12, "SELECT=REC"); else jt_text_tall(48, 12, "SIN AUDIO");
    } else if (smp_state == SMP_ARMED) {
        jt_oled_text(0, 0, "ESPERO EL SONIDO");
        jt_text_tall(0, 12, host ? "SELECT = YA" : "DALE PLAY EN PC");
    } else {
        jt_oled_text(0, 0, "GRABANDO");
        p = tenths(b, (float)smp_len / (smp_quality == 3 ? PLAY_RATE * 0.5f : PLAY_RATE));
        jt_oled_text(128 - 8 * (int)(p - b), 0, b);
        jt_frame(0, 12, 128, 12);
        jt_box(2, 14, (int)(smp_max ? smp_len * 124 / smp_max : 0), 8, true);
    }
    int m = smp_meter;                              /* 0..127: the last eighth is where the computer is too loud */
    jt_box(0, 29, m, 3, true);
    for (int x = 0; x < 128; x += 16) jt_oled_pixel(x, 28, true);
    jt_box(112, 27, 1, 5, true);
}

/* ---- the main loop ---- */
static jt_ui_t ui;
static jt_knob_t knob[2];
static uint8_t used, knob_page = 0xFE, leds = 0xFF;
static uint32_t since[UI_BUTTONS], boot_until, led_until, sure_until;
static int hold_what = -1, clip_from = -1;
static pattern_t clip;
static uint16_t made, edited;                       /* steps: put there by this touch; changed during it */
static int8_t playing_pitch[16];                    /* what each key started, for letting go */
static int8_t playing_pad[16];

void app_init(void) {
    jt_init();
    engine_init();
    demo_patterns();
    load_all();
    jt_filter(1000, 0);
    jt_audio_init(render);
    jt_audio_rate(PLAY_RATE);
    jt_usb_audio_init(sampler_usb);
    jt_usb_init();
    jt_ui_start(&ui);
    xfer_init();
    jt_knob_park(&knob[0], JT_ADC_CUTOFF);
    jt_knob_park(&knob[1], JT_ADC_RESONANCE);
    for (int i = 0; i < 16; i++) playing_pad[i] = -1;
    boot_until = now_ms() + LOGO_MS;
}

static void strike(int k, int pad, int pitch) {
    playing_pad[k] = (int8_t)pad;
    playing_pitch[k] = (int8_t)pitch;
    jt_irq_off();
    pad_hit(pad, pitch, false);
    jt_irq_on();
}

static void step_touch(int k) {
    int st = bar * 16 + k;
    jt_irq_off();
    if (!event_find(selected, st)) {
        if (event_add(selected, st * TICKS, 0, false, ed[selected].mode == ONE_SHOT ? 0 : 4)) made |= (uint16_t)(1u << k);
        if (!playing) pad_hit(selected, 0, false);
    }
    jt_irq_on();
}
static void note_touch(int k) {
    int pitch = k - 1 + 12 * octave;                /* the C key is the pad as it is */
    if (cursor >= pat[pattern].bars * 16) cursor_by(0);
    jt_irq_off();
    event_t *e = event_find(selected, cursor);
    bool same = e && e->pitch == pitch;
    while ((e = event_find(selected, cursor)) != 0) event_remove(e);
    if (!same) event_add(selected, cursor * TICKS, pitch, false, ed[selected].mode == ONE_SHOT ? 0 : 4);
    jt_irq_on();
    made |= (uint16_t)(1u << k);
}
static void step_leave(int k) {
    uint16_t b = (uint16_t)(1u << k);
    if (!(made & b) && !(edited & b)) {
        event_t *e;
        jt_irq_off();
        while ((e = event_find(selected, bar * 16 + k)) != 0) event_remove(e);
        jt_irq_on();
    }
    made &= (uint16_t)~b;
    edited &= (uint16_t)~b;
}

/* Glitches play one at a time: the last key down; letting go of it brings back another that is still held. */
static uint16_t breaking;
static void glitch_key(int k, bool down) {
    if (down) breaking |= (uint16_t)(1u << k); else breaking &= (uint16_t)~(1u << k);
    int next = down ? k : glitch_hand;
    if (!down && k == glitch_hand) { next = -1; for (int i = 0; i < 16; i++) if (breaking >> i & 1) next = i; }
    if (next == glitch_hand && !down) return;
    jt_irq_off();
    glitch_press(next);
    jt_irq_on();
}

static void keys(void) {
    bool shift = ui.held & UI_BIT(UI_SELECT), amp = ui.held & UI_BIT(UI_AMP), arp = ui.held & UI_BIT(UI_ARP);
    bool steps = page == PG_SEQ && smp_state == SMP_OFF;
    if (!steps) made = edited = 0;
    for (int k = 0; k < 16; k++) {
        if (ui.up >> k & breaking >> k & 1) glitch_key(k, false);
        else if (ui.up >> k & 1) {
            if (melody && steps && made >> k & 1) { made &= (uint16_t)~(1u << k); if (!made) { edited = 0; cursor_by(1); } }
            if (playing_pad[k] >= 0) { jt_irq_off(); pad_release(playing_pad[k]); jt_irq_on(); playing_pad[k] = -1; }
            else if (steps && !(used & UI_BIT(UI_ARP) && arp)) step_leave(k);
        }
        if (!(ui.down >> k & 1)) continue;
        if (smp_state != SMP_OFF) {
            if (smp_state == SMP_LISTEN) { selected = (uint8_t)k; strike(k, k, 0); }
        } else if (shift && !(steps && (made | edited))) {
            jt_irq_off();
            queued = (uint8_t)k;
            if (!playing) pattern = queued;
            jt_irq_on();
            bar = cursor = 0;
            say_n("PATTERN ", k + 1, playing ? "AL TERMINAR" : "");
            used |= UI_BIT(UI_SELECT);
            if (steps) edited |= (uint16_t)(1u << k);   /* letting go of the key is not a touch on its step */
        } else if (amp && page == PG_AMP) {
            char n[17];
            mutes ^= (uint16_t)(1u << k);
            pad_name(n, k);
            say(n, mutes >> k & 1 ? "MUTE" : "SUENA");
            used |= UI_BIT(UI_AMP);
        } else if (page == PG_KIT && ui.held & UI_BIT(UI_SETTINGS) && k < KITS) {
            change_kit(k);
            used |= UI_BIT(UI_SETTINGS);
        } else if (on_glitch() || (page == PG_FILTER && ui.held & UI_BIT(UI_FILTER))) {
            glitch_key(k, true);
            used |= UI_BIT(UI_FILTER);
        } else if (steps && arp) {
            selected = (uint8_t)k;
            used |= UI_BIT(UI_ARP);
            strike(k, k, 0);
            char n[17];
            pad_name(n, k);
            say("PASOS DE", n);
        } else if (steps && melody) {
            if (!recording) note_touch(k);
            strike(k, selected, k - 1 + 12 * octave);
        } else if (steps) step_touch(k);
        else if (page == PG_PITCH) strike(k, selected, k - 1 + 12 * octave);      /* the C key is the pad as it is */
        else { selected = (uint8_t)k; strike(k, k, 0); }
    }
    if (midi_select != 0xFF) { selected = midi_select; midi_select = 0xFF; }
}

static void sampler_tap(void) {
    if (smp_state == SMP_LISTEN) {
        if (t_now < said_until) return;             /* it has just stopped by itself: this tap was meant to stop it */
        jt_oled_clear();
        jt_text_mid(12, "PREPARANDO");
        jt_oled_flush();
        jt_irq_off(); engine_quiet(); jt_irq_on();
        if (!sampler_arm(selected)) { say(smp_max < 512 ? "SIN LUGAR" : "ERROR", "EN LA FLASH"); smp_state = SMP_LISTEN; }
    } else if (smp_state == SMP_ARMED) sampler_begin();
    else sampler_stop();
}

static void select_tap(void) {
    const item_t *it = &PAGE[page].it[sel[page]];
    if (page == PG_KIT && it->id == P_SAMPLE) {
        jt_irq_off(); seq_stop(); recording = false; engine_quiet(); jt_irq_on();
        if (sampler_room(selected) < 1024) say("SIN LUGAR", "ARMA OTRO .BIN");
        else sampler_open();
        return;
    }
    if (page == PG_KIT && it->id == P_RESTORE) {
        if (t_now > sure_until) { say("SEGURO?", "SELECT DE NUEVO"); sure_until = t_now + 3000; return; }
        sure_until = 0;
        jt_irq_off(); seq_stop(); engine_quiet(); jt_irq_on();
        say("KIT ORIGINAL", sampler_restore() ? "LISTO" : "ERROR");
        wave_pad = -1;
        return;
    }
    uint16_t on = page == PG_SEQ ? ui.keys : 0;
    if (on) {                                       /* steps held: accent */
        jt_irq_off();
        for (int k = 0; k < 16; k++) {
            event_t *e = on >> k & 1 ? event_find(selected, step_of(k)) : 0;
            if (e) { e->at ^= 0x8000; changed |= 1u << pattern; }
        }
        jt_irq_on();
        edited |= on;
        return;
    }
    jt_irq_off();
    if (playing) { seq_stop(); recording = false; } else seq_start();
    jt_irq_on();
}

/* A button pressed while SELECT is held: at once its channel off, or on again. Held on, it is no mute after
 * all, that is taken back, and after a second it does what draw_hold asks for. */
#define TAP_MS 300
static uint8_t mute_back;                           /* the channel's bit as it was, and that there is one to take back */
static bool mute_try;
static bool hold_all;                               /* held on after clearing a pattern: three seconds clear them all */
static void shifted(int b) {
    used |= (uint8_t)(UI_BIT(UI_SELECT) | UI_BIT(b));
    mute_back = channel_mutes;
    mute_try = true;
    hold_all = false;
    channel_mutes ^= (uint8_t)UI_BIT(b);
    hold_what = b;
}
static void held_actions(void) {
    if (hold_what < 0) return;
    if (!(ui.held & UI_BIT(UI_SELECT)) || !(ui.held >> hold_what & 1)) { hold_what = -1; return; }
    if (t_now - since[hold_what] < TAP_MS) return;
    if (mute_try) { channel_mutes = mute_back; mute_try = false; }
    if (t_now - since[hold_what] < (hold_all ? 3000 : 1000)) return;
    if (hold_all) {
        jt_irq_off();
        for (int p = 0; p < PATTERNS; p++) { pat[p].n = pat[p].next = 0; pat[p].bars = 1; }
        changed = 0xFFFF;
        jt_irq_on();
        say("PATTERNS", "TODOS BORRADOS");
        hold_what = -1;
        return;
    }
    if (hold_what == UI_ARP) {
        recording = !recording;
        say("GRABAR", !recording ? "OFF" : playing ? "ON" : "ESPERA UN PAD");
    } else if (hold_what == UI_OSC) {
        clip = pat[pattern];
        clip_from = pattern;
        say_n("PATTERN ", pattern + 1, "COPIADO");
    } else if (hold_what == UI_LFO && clip_from < 0) say("NADA", "COPIADO");
    else if (hold_what == UI_SETTINGS) {
        jt_oled_clear();
        jt_text_mid(12, "GUARDANDO");
        jt_oled_flush();
        say(save_all() ? "GUARDADO" : "ERROR", "");
        said_until = now_ms() + 900;
    } else if (hold_what == UI_FILTER) {
        char n[17];
        jt_irq_off();
        for (int i = pat[pattern].n - 1; i >= 0; i--) {
            int lane = EV_LANE(pat[pattern].e[i]);
            if (on_glitch() ? lane >= GLITCHES : lane == selected) event_remove(&pat[pattern].e[i]);
        }
        jt_irq_on();
        if (on_glitch()) jt_put(n, "GLITCHES"); else pad_name(n, selected);
        say(n, "BORRADO");
    } else {
        jt_irq_off();
        if (hold_what == UI_LFO) pat[pattern] = clip;
        else pat[pattern].n = 0;
        changed |= 1u << pattern;
        jt_irq_on();
        say_n("PATTERN ", pattern + 1, hold_what == UI_LFO ? "PEGADO" : "BORRADO");
        if (hold_what == UI_AMP) { hold_all = true; return; }
    }
    hold_what = -1;
}

/* ---- what xfer.c asks for ---- */
int state_read(uint8_t *to) {
    settings_t c;
    if (to) { settings_now(&c); for (unsigned i = 0; i < sizeof c; i++) to[i] = ((uint8_t *)&c)[i]; }
    return sizeof c;
}
void state_write(const uint8_t *from, bool patterns) {
    if (patterns) {
        for (int p = 0; p < PATTERNS; p++) {
            if (pat[p].n > EVENTS) pat[p].n = 0;
            if (pat[p].bars < 1 || pat[p].bars > 4) pat[p].bars = 1;
            if (pat[p].next > PATTERNS) pat[p].next = 0;
        }
        changed = 0xFFFF;
    }
    if (from) {
        settings_t c;
        for (unsigned i = 0; i < sizeof c; i++) ((uint8_t *)&c)[i] = from[i];
        c.kit = kit.id;
        settings_use(c);
    } else mutes = channel_mutes = 0;
    wave_pad = -1;
}
static void notice(const char *a, const char *b) { jt_oled_clear(); jt_text_mid(4, a); jt_text_mid(18, b); jt_oled_flush(); }
bool state_save(void) { notice("GUARDANDO", "NO DESENCHUFES"); return save_all(); }
void xfer_say(int what) {
    if (!what) { notice("LLEGA UN KIT", "NO DESENCHUFES"); return; }
    t_now = now_ms();
    say(what == 1 ? "KIT NUEVO" : "SE CORTO", what == 1 ? "LISTO" : "DE NUEVO");
    boot_until = 0;
}

void app_loop(void) {
    const char *const ASK[UI_SELECT] = {[UI_OSC] = "COPIAR PATTERN", [UI_ARP] = recording ? "DEJAR DE GRABAR" : "GRABAR", [UI_LFO] = "PEGAR PATTERN", [UI_AMP] = "BORRAR PATTERN", [UI_FILTER] = on_glitch() ? "BORRAR GLITCHES" : "BORRAR ESTE PAD", [UI_SETTINGS] = "GUARDAR TODO"};
    t_now = now_ms();
    if (xfer_work(t_now)) return;
    if (sampler_work()) { say_n("PAD ", selected + 1, "GRABADO"); wave_pad = -1; }
    jt_ui_poll(&ui);
    bool shift = ui.held & UI_BIT(UI_SELECT), sampling = smp_state != SMP_OFF;
    uint8_t was = page;
    if (ui.pressed || ui.down || ui.turn) boot_until = 0;                       /* any touch ends the opening */

    for (int b = 0; b < UI_BUTTONS; b++)
        if (ui.pressed >> b & 1) {
            since[b] = t_now;
            used &= (uint8_t)~UI_BIT(b);
            if (b == UI_SELECT) continue;
            if (sampling) { sampler_close(); used |= UI_BIT(b); page = b == UI_SETTINGS ? PG_KIT : (uint8_t)b; }
            else if (shift) shifted(b);
            else if (page != b) {
                if (b == PG_SEQ) { melody = on_notes = page == PG_PITCH; cursor_by(bar * 16 - cursor); }
                page = (uint8_t)b;
                used |= UI_BIT(b);
            }
        }
    for (int b = 0; b < UI_BUTTONS; b++)
        if ((ui.released >> b & 1) && !(used >> b & 1) && t_now - since[b] < 500) {
            if (b == UI_SELECT) { if (sampling) sampler_tap(); else select_tap(); }
            else if (page == b) {
                if (melody && b == PG_SEQ && on_notes) { on_notes = false; sel[b] = 0; continue; }
                sel[b] = (uint8_t)((sel[b] + 1) % PAGE[b].n);
                if (melody && b == PG_SEQ && !sel[b]) on_notes = true;
            }
        }
    int mod = -1;
    for (int b = 0; b < UI_SELECT; b++) if ((ui.held >> b & 1) && !shift && page == b) mod = b;

    if (ui.turn) {
        if (sampling) {
            if (smp_state == SMP_LISTEN) {
                int q = (int)smp_quality + ui.turn;
                smp_quality = (uint8_t)(q < 0 ? 0 : q > 3 ? 3 : q);
                sampler_open();
            }
        } else if (shift) {
            int x = (int)tempo + ui.turn;
            tempo = (uint8_t)(x < 40 ? 40 : x > 240 ? 240 : x);
            say_n("TEMPO ", tempo, "");
            used |= UI_BIT(UI_SELECT);
        } else if (mod >= 0) {
            int n = PAGE[mod].n, s = sel[mod] + ui.turn;
            on_notes = false;
            sel[mod] = (uint8_t)(s < 0 ? 0 : s >= n ? n - 1 : s);
            used |= UI_BIT(mod);
        } else if (page == PG_SEQ && ui.keys) {     /* steps held: their pitch */
            jt_irq_off();
            for (int k = 0; k < 16; k++) {
                event_t *e = ui.keys >> k & 1 ? event_find(selected, step_of(k)) : 0;
                if (!e) continue;
                int x = e->pitch + ui.turn;
                e->pitch = (int8_t)(x < -24 ? -24 : x > 24 ? 24 : x);
                changed |= 1u << pattern;
                char l[17];
                jt_num(e->pitch > 0 ? jt_put(l, "+") : l, e->pitch);
                say("PITCH", l);
            }
            jt_irq_on();
            edited |= ui.keys;
        } else if (page == PG_SEQ && melody && on_notes) cursor_by(ui.turn);
        else {
            const item_t *it = &PAGE[page].it[sel[page]];
            int by = ui.turn;
            if (it->hi - it->lo > 60 && it->id != P_GLITCH && ui.fast) by *= 4;
            set(it, get(it) + by);
        }
    }

    keys();
    held_actions();

    /* knobs: the analog filter over everything, or the held page's pair */
    uint8_t want = mod >= 0 && PAGE[mod].knob[0] >= 0 && t_now - since[mod] > 200 ? (uint8_t)mod : 0xFF;
    if (want != knob_page) { knob_page = want; jt_knob_park(&knob[0], JT_ADC_CUTOFF); jt_knob_park(&knob[1], JT_ADC_RESONANCE); }
    static int master[2] = {1000, 0};
    for (int i = 0; i < 2; i++) {
        int x, pot = i ? JT_ADC_RESONANCE : JT_ADC_CUTOFF;
        const item_t *it = want == 0xFF ? 0 : &PAGE[want].it[PAGE[want].knob[i]];
        if (!jt_knob_read(&knob[i], pot, it ? it->hi - it->lo : 1000, &x)) continue;
        if (it) { set(it, it->lo + x); used |= UI_BIT(want); }
        else { master[i] = x; jt_filter((uint16_t)master[0], (uint16_t)master[1]); }
    }

    /* lights: the open page; ARP on the beat; SETTINGS while recording */
    uint8_t l = (uint8_t)(1u << page);
    if (playing && seq_tick_now / TICKS % 4 == 0) l ^= JT_LED_ARP;
    if ((recording || smp_state == SMP_RECORD) && (t_now / 250 & 1)) l ^= JT_LED_SETTINGS;
    if (hits) { hits = 0; led_until = t_now + 40; }
    bool mixer = shift && !sampling && t_now - since[UI_SELECT] > 250;          /* SELECT held: the lights are the channels that sound */
    if (mixer) l = (uint8_t)(~channel_mutes & ((1u << CHANNELS) - 1));
    if (l != leds) { leds = l; jt_leds(l); }

    /* the display: a piece of the last picture each turn, so the controls never wait for it, and a new
     * picture every 24 ms, or as soon as a control has moved something. Recording, the flash comes first */
    static uint32_t drawn;
    static bool fresh;
    fresh |= page != was || ui.pressed || ui.turn;
    if (jt_oled_send() || (!fresh && t_now - drawn < (smp_state == SMP_RECORD ? 90 : 24))) return;
    fresh = false;
    drawn = t_now;
    if (bar >= pat[pattern].bars) bar = pat[pattern].bars - 1;
    jt_oled_clear();
    if (t_now < boot_until) logo_draw(LOGO_MS - (int)(boot_until - t_now));
    else if (hold_what >= 0 && t_now - since[hold_what] >= TAP_MS) draw_hold(hold_all ? "BORRAR LOS 16" : ASK[hold_what], t_now - since[hold_what] - (hold_all ? 1000 : 0), hold_all ? 2000 : 1000);
    else if (t_now < said_until) {
        if (said[1][0]) { jt_text_mid(3, said[0]); jt_text_tall((128 - 8 * jt_len(said[1])) / 2, 15, said[1]); }
        else jt_text_tall((128 - 8 * jt_len(said[0])) / 2, 8, said[0]);
    } else if (sampling && smp_state != SMP_OFF) draw_sampler();
    else if (!kit_ok) { jt_text_mid(4, "SIN KIT"); jt_text_mid(16, "ARMA EL .BIN EN"); jt_text_mid(24, "LA PAGINA"); }
    else if (mixer) draw_mixer();
    else if (want != 0xFF && glitch_hand < 0) draw_knobs();
    else if (want != 0xFF) draw_glitch();
    else draw_page();
}

#ifdef JT_STEP
/* The page that builds kits has put a new one in the simulated flash: take it, and forget what
 * was changed on the pads in `mask`, whose samples are other ones now. */
void app_kit_changed(int mask) {
    edit_t keep[PADS];
    for (int i = 0; i < PADS; i++) keep[i] = ed[i];
    engine_quiet();
    kit_load();
    for (int i = 0; i < PADS; i++) if (!(mask >> i & 1)) ed[i] = keep[i];
    wave_pad = -1;
}
int app_pad(void) { return selected | bank << 4; }
void app_bank(int n) { if (n < kit_count()) { kit_use(n); wave_pad = -1; } }
#else
int main(void) {
    app_init();
    for (;;) app_loop();
}
#endif
