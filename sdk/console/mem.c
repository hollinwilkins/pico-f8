// The C library functions the SDK and games may need, for the console's
// build with no C library (docs/research/r7-console-cpu.md, section 6).
// GCC itself may call memcpy and memset, for example to copy a struct.
//
// GCC can also turn a loop that copies or fills memory *into* a call to
// memcpy or memset, which here would call itself for ever; the attribute
// stops it doing that inside these functions.
#include <stddef.h>
#include <stdint.h>

#define PLAIN_LOOPS __attribute__((optimize("no-tree-loop-distribute-patterns")))

PLAIN_LOOPS void *memcpy(void *d, const void *s, size_t n)
{
    uint8_t *dp = d;
    const uint8_t *sp = s;
    while (n--) *dp++ = *sp++;
    return d;
}

PLAIN_LOOPS void *memmove(void *d, const void *s, size_t n)
{
    uint8_t *dp = d;
    const uint8_t *sp = s;
    if (dp < sp)
        while (n--) *dp++ = *sp++;
    else
        while (n--) dp[n] = sp[n];
    return d;
}

PLAIN_LOOPS void *memset(void *d, int c, size_t n)
{
    uint8_t *dp = d;
    while (n--) *dp++ = (uint8_t)c;
    return d;
}

int memcmp(const void *a, const void *b, size_t n)
{
    const uint8_t *ap = a, *bp = b;
    for (; n; n--, ap++, bp++)
        if (*ap != *bp) return *ap - *bp;
    return 0;
}
