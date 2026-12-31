/* The touch keyboard read by a timer, beside whatever the main loop and the sound are doing.
 *
 * jt_scan_start(fn) hands the touch keyboard's I2C bus to the TIM7 interrupt. From then on, fn is
 * called from it every 4 ms with the keys. The interrupt outranks the sound's, so a key is read on
 * time however long a block of sound takes.
 *
 * The waveform is the one i2c.c makes: START, address, bytes, STOP; open drain, about 20 kbit/s.
 * Each interrupt, 16 us apart, is a third of a bit: data, clock up, clock down.
 *
 * The LED/key chip on the other bus is not read here: ui.c does it from the main loop with
 * jt_keys_raw, as every example does. This file did read it once, every 8 and then every 28 ms;
 * on a real JT-4000M LFO, FILTER, AMP and ARP never came, while the examples' did. */
#include "jt4000.h"
#include "regs.h"

#define RCC_APB1ENR1 REG32(0x40021058)
#define TIM7_CR1  REG32(0x40001400)
#define TIM7_DIER REG32(0x4000140C)
#define TIM7_SR   REG32(0x40001410)
#define TIM7_EGR  REG32(0x40001414)
#define TIM7_CNT  REG32(0x40001424)
#define TIM7_PSC  REG32(0x40001428)
#define TIM7_ARR  REG32(0x4000142C)
#define TIM7_IRQ  55
#define NVIC_IPR(n) (*(volatile uint8_t *)(0xE000E400u + (n)))

#define STEP_US 16
#define TURN (4000 / STEP_US)                       /* steps from one reading of the keyboard to the next */

enum { IDLE, START, CLOCK_LOW, DATA, RAISE, SAMPLE, STOP_LOW, STOP_CLOCK, STOP_DATA, REST };
static gpio_t *const g = GPIOA;
#define SDA (1u << 8)
#define SCL (1u << 9)
static uint8_t rx[2];
static volatile uint8_t phase;
static uint8_t at, bit, cur, stretch;
static bool good, wait, done;

static jt_scan_fn take;
static volatile bool running;
static uint16_t now;
static uint32_t one_step;                           /* in processor cycles */

/* Read 2 bytes from 0x65. at 0 is the address, 1 and 2 the bytes. */
static void begin(void) {
    good = true;
    at = bit = stretch = 0;
    cur = 0x65 << 1 | 1;
    phase = START;
}

/* What the data line shows during the clock pulse to come. */
static bool level(void) {
    if (bit == 8) return at != 1;                   /* let go for the chip's answer; ours: more after byte 1, none after 2 */
    return at || (cur & 0x80);
}

static void step(void) {
    if (wait) { wait = false; return; }
    switch (phase) {
    case IDLE: return;
    case START: g->BSRR = SDA << 16; phase = CLOCK_LOW; return;
    case SAMPLE: {
        uint32_t in = g->IDR;
        if (!(in & SCL) && ++stretch < 60) return;                              /* the chip holds the clock: up to 1 ms */
        bool one = in & SDA;
        g->BSRR = SCL << 16;
        phase = DATA;
        if (bit < 8) { cur = (uint8_t)(cur << 1 | one); bit++; return; }
        if (at) rx[at - 1] = cur;
        else good = !one;                                                       /* somebody answered */
        bit = 0;
        if (!good || at == 2) { phase = STOP_LOW; return; }
        if (!at) wait = true;                                                   /* time to look its answer up */
        at++;
        return;
    }
    case CLOCK_LOW: g->BSRR = SCL << 16; phase = DATA; return;
    case DATA: g->BSRR = level() ? SDA : SDA << 16; phase = RAISE; return;
    case RAISE: g->BSRR = SCL; stretch = 0; phase = SAMPLE; return;
    case STOP_LOW: g->BSRR = SDA << 16; phase = STOP_CLOCK; return;
    case STOP_CLOCK: g->BSRR = SCL; phase = STOP_DATA; return;
    case STOP_DATA: g->BSRR = SDA; phase = REST; return;
    case REST: phase = IDLE; done = true; return;
    }
}

void TIM7_IRQHandler(void) {
    static uint8_t skipped;
    TIM7_SR = 0;
    now = (uint16_t)(now + skipped);
    skipped = 0;
    step();
    if (done) { done = false; take(good ? rx[0] | rx[1] << 8 : -1); }
    if (++now >= TURN) {
        now = 0;
        if (phase == IDLE) begin();
    }
    /* nothing on the bus: sleep up to 24 steps, which is what the 16-bit counter holds */
    if (phase == IDLE) {
        int n = TURN - 1 - now;
        skipped = (uint8_t)(n < 0 ? 0 : n > 23 ? 23 : n);
    }
    TIM7_ARR = one_step * (skipped + 1u) - 1;
}

void jt_scan_start(jt_scan_fn fn) {
    if (running) return;
    take = fn;
    /* the sound and USB keep their equal rank, one below this */
    NVIC_IPR(11) = 0x80;
    NVIC_IPR(20) = 0x80;
    NVIC_IPR(TIM7_IRQ) = 0x00;
    RCC_APB1ENR1 |= 1u << 5;                        /* TIM7 */
    (void)RCC_APB1ENR1;
    TIM7_CR1 = 0;
    TIM7_PSC = 0;
    one_step = jt_clock_hz / 1000000 * STEP_US;
    TIM7_ARR = one_step - 1;
    TIM7_CNT = 0;
    TIM7_EGR = 1;
    TIM7_SR = 0;
    TIM7_DIER = 1;
    running = true;
    NVIC_ISER(1) = 1u << (TIM7_IRQ - 32);
    TIM7_CR1 = 1;
}

/* For good: the way out to update mode, which may be taken from inside the USB interrupt. */
void jt_scan_stop(void) {
    TIM7_CR1 = 0;
    NVIC_ICER(1) = 1u << (TIM7_IRQ - 32);
    running = false;
}

/* Around a transfer on the other bus, so that it runs as it does without this timer. Main loop only. */
void jt_scan_hold(void) {
    while (running) {
        jt_irq_off();
        bool rest = phase == IDLE;
        if (rest) TIM7_CR1 = 0;
        jt_irq_on();
        if (rest) return;
    }
}
void jt_scan_release(void) { if (running) TIM7_CR1 = 1; }
