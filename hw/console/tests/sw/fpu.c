// console_fpu: research R7's test. 10 000 divisions and 10 000 square roots
// of random floats, hashed; the PC gives hash caf2cae2 and 5 006 NaNs
// (docs/research/r7-console-cpu.md, section 4). NaNs are counted, not
// hashed: RISC-V and x86 give different NaN bit patterns.
#include <math.h>

#include "check.h"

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
    CHECK_EQ("hash", hash, 0xcaf2cae2);
    CHECK_EQ("NaN count", nans, 5006);
    return failures;
}
