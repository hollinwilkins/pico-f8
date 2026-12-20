// The SDK's port for R7's console test bench (experiments 3-4): command
// words, read-back words, buttons and debug text through memory-mapped
// registers. Stands in for the M3 RISC-V runtime.
#include <stdint.h>

#include "pf8_port.h"

#define REG(off) (*(volatile uint32_t *)(0x10000000u + (off)))

void pf8_port_gpu_write(uint32_t word) { REG(0x10) = word; }
uint32_t pf8_port_gpu_read(void) { return REG(0x14); }
int pf8_port_buttons(int player) { return player == 0 ? (int)REG(0x18) : 0; }
void pf8_port_print(const char *s)
{
    while (*s) REG(0x08) = (uint8_t)*s++;
}

// The input log's seed (M1's replay was recorded with seed 7).
#ifndef SEED
#define SEED 7
#endif

int main(void)
{
    pf8__startup(SEED);
    for (;;) pf8__frame();   // the bench ends the run after the last frame
}
