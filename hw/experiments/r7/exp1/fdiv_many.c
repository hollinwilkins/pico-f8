// M3-I1: do the core's fdiv.s and fsqrt.s round exactly like the PC?
// 20 000 divisions and square roots of pseudo-random floats (every
// exponent, both signs, some subnormals), hashed. Built for RISC-V and for
// the host; the two hashes must match. NaN results are counted, not hashed:
// RISC-V returns the canonical NaN 0x7fc00000, x86 its own pattern.
#include <math.h>
#include <stdint.h>
#ifdef HOST
#include <stdio.h>
#define PUTW(w) printf("out %08x (%d)\n", (unsigned)(w), (int)(w))
#else
#define PUTW(w) (*(volatile uint32_t *)0x10000000 = (w))
#endif
static uint32_t rng = 1;
static uint32_t next(void) { rng = rng * 1664525u + 1013904223u; return rng; }
static float f(uint32_t u) { union { uint32_t u; float f; } x = {u}; return x.f; }
static uint32_t u(float v) { union { float f; uint32_t u; } x = {v}; return x.u; }
static uint32_t rnd_float(void)
{
    uint32_t r;
    do r = next(); while (((r >> 23) & 0xFF) == 0xFF);   // no infinities or NaNs as inputs
    return r;
}
int main(void)
{
    uint32_t hash = 0, nans = 0;
    for (int i = 0; i < 10000; i++) {
        float a = f(rnd_float()), b = f(rnd_float());
        float q = a / b, s = sqrtf(a);
        if (isnan(q)) nans++; else hash = (hash ^ u(q)) * 16777619u;
        if (isnan(s)) nans++; else hash = (hash ^ u(s)) * 16777619u;
    }
    PUTW(hash);
    PUTW(nans);
    return 0;
}
