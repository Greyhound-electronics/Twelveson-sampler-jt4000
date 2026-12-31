/* TWELVESON: the kit in flash, the sound engine and sequencer (engine.c), and sampling over USB
 * (sampler.c), as the panel (main.c) sees them. */
#ifndef TWELVESON_H
#define TWELVESON_H
#include <stdbool.h>
#include <stdint.h>

#define PADS 16
#define VOICES 8
#define PLAY_RATE 26040.0f                          /* the SP-1200's sampling rate, and this firmware's DAC rate */

/* ---- the kit: what the web page packs behind the code ----
 * Offsets are from the start of the image. The page puts the samples in a kit anywhere from
 * the end of the code to KIT_AT, and one more in the last page; tools/twelveson_kit.mjs and the
 * page share the code that does it (web/kit.js). USB recordings go between `free_at` and
 * KIT_AT, which lies in the area flash.c may write. */
#define KIT_AT 0x17000u                             /* this page: the kit, and the kit as it was flashed */
#define KIT_ORIGINAL (KIT_AT + 1024u)
#define KIT_VERSION 1
enum { FMT_NONE, FMT_12, FMT_8, FMT_4, FMT_SQ };    /* 12-bit packed, 8-bit mu-law, 4-bit ADPCM, squeezed (squeeze.h) */
#define SQ_LONGEST 0xC0000u                         /* samples in one */
enum { ONE_SHOT, GATE, LOOP, MODES };
typedef struct {
    char name[8];                                   /* not terminated when full */
    uint32_t at, len, loop;                         /* image offset; samples; first sample of the loop */
    int16_t tune;                                   /* cents, so that TUNE 0 plays it as it was loaded */
    uint8_t fmt, mode, level, decay, filter, choke; /* level 100 = as it is; decay and filter 127 = off */
    uint16_t size, spare;                           /* size: bytes, of a squeezed one */
} sample_t;                                         /* 32 bytes */
typedef struct {
    char magic[4];                                  /* "DOCE" */
    uint8_t version, more;                          /* more: kits besides this one. v9 could have 3, now the first is used. They share the samples' area .. */
    uint16_t at;                                    /* .. and lie in it one after the other, from here: image offset / 8 */
    uint32_t id, free_at;                           /* free_at: first page a USB recording may use */
    char name[16];
    sample_t pad[PADS];
} kit_t;                                            /* 544 bytes */
extern kit_t kit;                                   /* the one in use */
extern bool kit_ok;
#define KITS 2
extern volatile uint8_t bank;                       /* which, 0 or 1. Only the first can be recorded into */
int kit_count(void);
void kit_use(int n);                                /* its pads as they came; the patterns stay */

/* ---- what can be changed on the synth, a pad ---- */
typedef struct { int8_t tune, fine; uint8_t start, end, level, decay, filter, fenv, mode, choke; } edit_t;
extern volatile edit_t ed[PADS];
extern volatile uint16_t mutes;
#define CHANNELS 6                                  /* the mixer: every pad is on one, and the pattern's hits on a muted one are not played */
extern volatile uint8_t channel[PADS], channel_mutes;                   /* 0..5; bit n = channel n */
uint32_t sample_bytes(const sample_t *s);           /* of flash that it takes */
void edits_from_kit(int pad);                       /* pad, or -1: all of them */

/* ---- patterns: a list of hits ---- */
#define PATTERNS 16
#define EVENTS 192
#define TICKS 24                                    /* in a 16th: 96 a beat, as on the SP-1200 */
#define NOWHERE 0xFFFF
typedef struct { uint16_t at; int8_t pitch; uint8_t len; } event_t;     /* at: tick, bits 0..10; pad, 11..14; accent, 15. len: in quarter 16ths, 0 = until it ends */
typedef struct { event_t e[EVENTS]; uint8_t n, bars, next, spare; } pattern_t;                  /* next: 0 = itself again, else a pattern 1..16 */
#define EV_TICK(e) ((e).at & 0x7FF)
#define EV_PAD(e) ((e).at >> 11 & 15)
#define EV_ACCENT(e) ((e).at >> 15)
#define GLITCH 100                                  /* as a pitch: the event is an effect of glitch.c, its number in the pad's place */
#define GLITCHES 16                                 /* and lanes 16..31, where a pad's number is asked for, are those effects */
#define EV_LANE(e) (EV_PAD(e) + ((e).pitch == GLITCH ? GLITCHES : 0))
extern pattern_t pat[PATTERNS];
extern volatile uint8_t pattern, queued;
extern volatile uint32_t changed;                   /* bit p: pattern p differs from what is saved */
event_t *event_find(int pad, int step);             /* the hit of a pad in a 16th, or 0 */
event_t *event_add(int pad, int tick, int pitch, bool accent, int len);
void event_remove(event_t *e);

/* ---- transport and settings ---- */
extern volatile bool playing, recording, ext_clock, silent;        /* silent: the output is held at zero */
extern volatile uint8_t tempo, swing, quant, metronome, midi_ch, selected;                      /* quant: ticks, 1 = none */
extern volatile int seq_tick_now;                   /* tick that sounds, -1 stopped */
extern volatile uint32_t audio_blocks;
extern volatile uint16_t hits;                      /* pads that have just sounded: the display clears it */
void seq_start(void);
void seq_stop(void);
void pad_hit(int pad, int pitch, bool accent);      /* played by hand: recorded too */
void pad_release(int pad);
void engine_init(void);
void kit_load(void);                                /* read the kit's page again */
void engine_quiet(void);
uint32_t now_ms(void);
void render(int16_t *out, int n);
extern volatile uint8_t midi_select;
int sample_peek(const sample_t *s, uint32_t from, uint32_t to);         /* loudest of a stretch, 0..127: for the wave on the display */
int encode_ulaw(int s);
typedef struct { int pred, index; } adpcm_t;
int adpcm_encode(adpcm_t *a, int s);                /* one nibble */

/* the name at power-on (logo.c) */
#define LOGO_MS 2400
void logo_draw(int ms);

/* ---- punch-in effects (engine.c, glitch.c) ----
 * 0 to 3: again every 1/4; build, 1/4 to 1/32 in four beats; stretch; echo, every dotted 1/8
 * 4 to 7, 8 to 11, 12 to 15: again every 1/8, 1/16, 1/32: as it is, a tone lower each time, a tone higher, shorter and softer */
#define FX_STRETCH 2
enum { PUNCH_NONE, PUNCH_FEEDBACK, PUNCH_LOFI, PUNCH_OCTAVE, PUNCHES };
extern volatile int8_t glitch_hand, glitch_seq;     /* the effect a finger holds; the pattern's; -1 none */
extern volatile int8_t punch_layer;                 /* PUNCH_..: over everything, with an effect or without */
extern volatile int8_t fx_now;                      /* the one that sounds: it comes in on the next 16th and leaves on a hit */
extern int8_t scope[128];
void glitch_run(float *x, int n);
void glitch_mark(void);                             /* a hit begins now */
void glitch_press(int effect);                      /* recorded too; -1 lets go */

/* ---- whole kits over USB (xfer.c); what it needs of main.c ---- */
void xfer_init(void);
bool xfer_work(uint32_t t);                         /* main loop, every turn. true: do nothing else */
void xfer_say(int what);                            /* 0 it begins, 1 done, 2 cut short */
int state_read(uint8_t *to);                        /* the settings as they are now; 0: only how many bytes */
void state_write(const uint8_t *from, bool patterns);       /* settings, or 0; patterns: new ones lie in pat[] */
bool state_save(void);

/* ---- sampling over USB ---- */
#define RING 4096                                   /* 157 ms. Shared: the recorder's, or the glitches' */
extern int16_t ring[RING];
enum { SMP_OFF, SMP_LISTEN, SMP_ARMED, SMP_RECORD, SMP_FULL };
extern volatile uint8_t smp_state, smp_quality, smp_meter;
extern volatile uint32_t smp_len, smp_max;          /* samples recorded, and room */
void sampler_open(void);                            /* listen: the USB sound is heard through the synth */
void sampler_close(void);
bool sampler_arm(int pad);                          /* clears the room it needs: about 0.3 s */
void sampler_begin(void);                           /* do not wait for a sound */
bool sampler_work(void);                            /* main loop, every turn: moves samples to flash. true when a recording has just been kept */
void sampler_stop(void);
void sampler_forget(void);                          /* the flash has been written by somebody else */
bool sampler_restore(void);                         /* the kit as it was flashed, recordings gone */
uint32_t sampler_room(int pad);                     /* bytes */
float sampler_seconds(int pad);
int sampler_monitor(void);                          /* render: the next sample to hear, 16 bits */
void sampler_usb(const int16_t *stereo, int frames);
#endif
