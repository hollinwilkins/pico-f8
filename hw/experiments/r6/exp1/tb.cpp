// exp1 test bench: push N words into the FIFO, with a gap pattern, and check
// the design pops each exactly once and adds them correctly.
//   tb <N> <gap>   gap 0 = push every cycle; gap k = push on 1 cycle in k+1
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include "Vtop.h"

int main(int argc, char **argv)
{
    int n = std::atoi(argv[1]), gap = std::atoi(argv[2]);
    Vtop t;
    auto tick = [&] { t.clk = 0; t.eval(); t.clk = 1; t.eval(); };
    t.reset = 1; t.go = 0; t.push = 0;
    for (int k = 0; k < 3; k++) tick();
    t.reset = 0; t.go = 1;
    uint32_t expect = 0, x = 12345;
    int pushed = 0, pops = 0;
    long cycles = 0, first_pop = -1;
    while (!t.done && cycles < 10000000) {
        bool can = pushed < n && (gap == 0 || cycles % (gap + 1) == 0);
        t.push = can && !t.full;
        x ^= x << 13; x ^= x >> 17; x ^= x << 5;
        t.push_data = x;
        t.eval();
        if (t.push) { expect += x; pushed++; }
        if (t.popped) { pops++; if (first_pop < 0) first_pop = cycles; }
        tick();
        cycles++;
    }
    std::printf("n=%d gap=%d: %s, pops=%d, %ld cycles, %.2f cycles/word\n", n, gap,
                t.sum == expect && pops == n ? "OK" : "WRONG", pops, cycles,
                (double)(cycles - first_pop) / n);
    return t.sum == expect && pops == n ? 0 : 1;
}
