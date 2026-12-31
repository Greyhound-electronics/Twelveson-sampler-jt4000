/* JT-4000 SDK: debounced controls and larger lettering, shared by firmwares whose main loop
 * is a function called over and over (examples/juniper6, examples/twelveson).
 *
 * The touch keys, OSC and SETTINGS are read by a timer (scan.c), the other buttons by jt_ui_poll the way
 * the examples do it; the rules that turn readings into presses are in ui.c. */
#ifndef JT_UI_H
#define JT_UI_H

#include <stdbool.h>
#include <stdint.h>

/* button bits, in the order they sit on the panel */
enum { UI_OSC, UI_LFO, UI_FILTER, UI_AMP, UI_ARP, UI_SETTINGS, UI_SELECT, UI_BUTTONS };
#define UI_BIT(n) (1u << (n))

typedef struct {
    uint8_t held, pressed, released;       /* UI_BIT(..) */
    uint16_t keys, down, up;               /* touch keys, bit n = key n, 0 the lowest */
    int turn;                              /* SELECT clicks since the last poll */
    bool fast;                             /* and the knob is being spun: clicks less than 30 ms apart */
} jt_ui_t;
void jt_ui_start(jt_ui_t *u);              /* starts the timer and settles the first readings: 80 ms */
void jt_ui_poll(jt_ui_t *u);               /* every turn of the main loop, the more often the better */
void jt_ui_sample(int keyboard);           /* what the timer calls */

/* A knob that takes over a value only once it has been moved. */
typedef struct { int16_t anchor; bool owns; } jt_knob_t;
void jt_knob_park(jt_knob_t *k, int pot);          /* do nothing until it is moved */
bool jt_knob_read(jt_knob_t *k, int pot, int max, int *value);   /* true while it owns the value: 0..max */

/* ---- drawing ---- */
void jt_box(int x, int y, int w, int h, bool on);  /* filled */
void jt_frame(int x, int y, int w, int h);
void jt_text_tall(int x, int y, const char *s);    /* 8 x 16 letters */
void jt_text_value(int x, int y, int w, const char *s);  /* 16 x 16 when it fits in w, else 8 x 16 */
void jt_text_mid(int y, const char *s);            /* 8 x 8, centred */
int jt_len(const char *s);
char *jt_put(char *p, const char *s);              /* append text; returns the end, which it terminates */
char *jt_num(char *p, int v);                      /* append a number, minus sign included */
char *jt_num2(char *p, int v);                     /* two digits, 00..99 */

#endif
