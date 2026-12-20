// M3-I1: hardware divide and square root. Same loop as R3's test program,
// compiled with fdiv.s and fsqrt.s instructions (no -mno-fdiv).
#include <math.h>
#include <stdint.h>
#define PUTW (*(volatile uint32_t *)0x10000000)
static uint32_t bits(float f) { union { float f; uint32_t u; } x = {f}; return x.u; }
int main(void)
{
    float x = 0.5f, acc = 0.0f;
    for (int i = 0; i < 100; i++) {
        x = x * 1.0625f + 0.125f;
        if (x > 8.0f) x = x / 3.0f;
        acc += sqrtf(x);
    }
    PUTW = bits(acc);
    PUTW = (uint32_t)(int)(acc * 16.0f);
    return 0;
}
