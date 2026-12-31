/* The two library functions the compiler calls by itself, for structure copies and for
 * clearing: there is no C library here. */
#include <stddef.h>
#include <stdint.h>

__attribute__((used, optimize("no-tree-loop-distribute-patterns"))) void *memcpy(void *to, const void *from, size_t n) {
    uint8_t *d = to;
    const uint8_t *s = from;
    if ((((uintptr_t)d | (uintptr_t)s) & 3) == 0)
        for (; n >= 4; n -= 4, d += 4, s += 4) *(uint32_t *)d = *(const uint32_t *)s;
    while (n--) *d++ = *s++;
    return to;
}
__attribute__((used, optimize("no-tree-loop-distribute-patterns"))) void *memset(void *to, int v, size_t n) {
    uint8_t *d = to;
    while (n--) *d++ = (uint8_t)v;
    return to;
}
