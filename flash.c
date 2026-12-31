/* Writing the chip's own flash while the firmware runs, inside one fenced area.
 *
 * The area is image offsets 0x10800..0x17800 (0x08018800..0x0801F800). It lies above the
 * 0x10001 bytes the bootloader sums when an image declares the smallest length (docs/
 * BOOTLOADER.md, "Boot decision"), and below the last page, which holds the trailer. The
 * bootloader itself is 100 KiB away: no argument to these functions can reach it.
 *
 * An image with something in the area has to declare a length that covers it, or the
 * flashers refuse it. Writing there would then make the start-up check fail, so erase and
 * write do nothing until jt_flash_open has cut the declared length down to 0x10000. That
 * rewrites the last page, once in the life of a flashed image. Switched off in the 50 ms it
 * takes, the synth has no trailer: it starts in update mode and wants to be flashed again.
 *
 * Registers and bits: ST's stm32g431xx.h (FLASH_TypeDef) and RM0440 section 3.3. The chip
 * has one bank, so code in flash stands still while a page is erased (about 22 ms) or a
 * double word is written (about 85 us). Sound buffers already filled keep playing: a caller
 * that erases must silence its output first, or the last 4 ms repeat. */
#include "jt4000.h"
#include "regs.h"

#define FLASH_ACR  REG32(0x40022000)
#define FLASH_KEYR REG32(0x40022008)
#define FLASH_SR   REG32(0x40022010)
#define FLASH_CR   REG32(0x40022014)
#define FLASH_ECCR REG32(0x40022018)
#define SR_ERRORS  0xC3FAu                          /* OPERR .. OPTVERR */
#define SR_BSY     (1u << 16)
#define CR_PG      1u
#define CR_PER     (1u << 1)
#define CR_STRT    (1u << 16)
#define CR_LOCK    (1u << 31)

#define IMAGE 0x08008000u

#define LAST_PAGE JT_FLASH_END                      /* its last 16 bytes: length, sum, marker, 0 */
#define TRAILER   0x17FF0u
#define SHORTEST  0x10000u                          /* the least length the bootloader accepts */
#define MARKER    0xEFACEFACu

static uint32_t word(uint32_t at) { return *(const volatile uint32_t *)(IMAGE + at); }
static bool open_now(void) { return word(TRAILER) < JT_FLASH_FIRST; }
static uint32_t lowest = JT_FLASH_FIRST;
uint32_t jt_flash_code_end(void) {
    extern uint32_t _sidata, _sdata, _edata;
    uint32_t end = (uint32_t)&_sidata + (uint32_t)&_edata - (uint32_t)&_sdata - IMAGE;
    return (end + JT_FLASH_PAGE - 1) & ~(uint32_t)(JT_FLASH_PAGE - 1);
}
void jt_flash_all(bool on) { lowest = on ? jt_flash_code_end() : JT_FLASH_FIRST; }
static bool inside(uint32_t at, uint32_t n) {
    return at >= lowest && at <= JT_FLASH_END && n <= JT_FLASH_END - at && open_now();
}
static bool ready(void) {
    for (int i = 0; i < 20000000 && (FLASH_SR & SR_BSY); i++) { }
    return !(FLASH_SR & SR_BSY);
}
static bool begin(void) {
    if (!ready()) return false;
    if (FLASH_CR & CR_LOCK) { FLASH_KEYR = 0x45670123; FLASH_KEYR = 0xCDEF89AB; }
    FLASH_SR = SR_ERRORS | 1u;                      /* flags clear when written as 1 */
    return !(FLASH_CR & CR_LOCK);
}
static bool finish(void) {
    bool good = !(FLASH_SR & SR_ERRORS);
    FLASH_CR = CR_LOCK;
    /* the data cache may still hold what was there before */
    FLASH_ACR &= ~(1u << 10);
    FLASH_ACR |= 1u << 12;
    FLASH_ACR &= ~(1u << 12);
    FLASH_ACR |= 1u << 10;
    return good;
}

static bool erase(uint32_t at, int pages) {
    if (!begin()) return false;
    bool good = true;
    for (int i = 0; i < pages && good; i++) {
        uint32_t page = (IMAGE - 0x08000000u + at) / JT_FLASH_PAGE + (uint32_t)i;
        FLASH_CR = CR_PER | page << 3;
        FLASH_CR = CR_PER | page << 3 | CR_STRT;
        good = ready() && !(FLASH_SR & SR_ERRORS);
    }
    return finish() && good;
}

static bool write(uint32_t at, const void *data, int n) {
    const uint8_t *p = data;
    if (!begin()) return false;
    bool good = true;
    for (int i = 0; i < n && good; i += 8) {
        uint32_t w[2];
        for (int b = 0; b < 8; b++) ((uint8_t *)w)[b] = p[i + b];
        FLASH_CR = CR_PG;
        REG32(IMAGE + at + (uint32_t)i) = w[0];
        __asm__ volatile("isb");
        REG32(IMAGE + at + (uint32_t)i + 4) = w[1];
        good = ready() && !(FLASH_SR & SR_ERRORS);
    }
    return finish() && good;
}

bool jt_flash_erase(uint32_t at, int pages) {
    return at % JT_FLASH_PAGE == 0 && pages >= 0 && inside(at, (uint32_t)pages * JT_FLASH_PAGE) && erase(at, pages);
}
bool jt_flash_write(uint32_t at, const void *data, int n) {
    return at % 8 == 0 && n >= 0 && n % 8 == 0 && inside(at, (uint32_t)n) && write(at, data, n);
}

bool jt_flash_open(void *page) {
    uint32_t *keep = page;
    if (open_now()) return true;
    if (word(TRAILER) > TRAILER || word(TRAILER + 8) != MARKER) return false;      /* not an image as it was flashed */
    for (uint32_t i = 0; i < JT_FLASH_PAGE / 4; i++) keep[i] = word(LAST_PAGE + 4 * i);
    return jt_flash_seal(page);
}
bool jt_flash_seal(void *page) {
    uint32_t *keep = page, sum = 0;
    for (uint32_t i = 0; i <= SHORTEST; i++) sum += *jt_flash_at(i);
    keep[(TRAILER - LAST_PAGE) / 4] = SHORTEST;
    keep[(TRAILER - LAST_PAGE) / 4 + 1] = sum;
    keep[(TRAILER - LAST_PAGE) / 4 + 2] = MARKER;
    keep[(TRAILER - LAST_PAGE) / 4 + 3] = 0;
    for (int tries = 0; tries < 3; tries++) {
        bool same = erase(LAST_PAGE, 1) && write(LAST_PAGE, keep, JT_FLASH_PAGE);
        for (uint32_t i = 0; i < JT_FLASH_PAGE / 4 && same; i++) same = keep[i] == word(LAST_PAGE + 4 * i);
        if (same) return true;
    }
    return false;
}

const uint8_t *jt_flash_at(uint32_t at) { return (const uint8_t *)(IMAGE + at); }

/* A double word cut short by switching off reads with an ECC error, which arrives here. The
 * bytes read are wrong and the caller's own check has to notice; hanging would be worse. */
void NMI_Handler(void) { FLASH_ECCR |= 1u << 31; }
