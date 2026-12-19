// exp2 test bench: push 1000 headers with one opcode (or random ones) and
// report cycles per command.   tb <opcode | -1 for random>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include "Vtop.h"
int main(int argc, char **argv)
{
    int fixed = atoi(argv[1]), n = 1000, pushed = 0;
    Vtop t;
    auto tick = [&] { t.clk = 0; t.eval(); t.clk = 1; t.eval(); };
    t.reset = 1; t.go = 0; t.push = 0;
    for (int k = 0; k < 3; k++) tick();
    t.reset = 0;
    uint32_t want = 0, r = 99;
    while (pushed < 500) {  // fill the FIFO before starting, so it never waits
        r ^= r << 13; r ^= r >> 17; r ^= r << 5;
        int op = fixed >= 0 ? fixed : r % 16;
        t.push = 1; t.push_data = (uint32_t)op << 24; want += op * op + 1; pushed++; tick();
    }
    t.go = 1;
    long cycles = 0;
    while (!t.done && cycles < 1000000) {
        r ^= r << 13; r ^= r >> 17; r ^= r << 5;
        int op = fixed >= 0 ? fixed : r % 16;
        t.push = pushed < n && !t.full;
        t.push_data = (uint32_t)op << 24;
        t.eval();
        if (t.push) { want += op * op + 1; pushed++; }
        tick(); cycles++;
    }
    printf("op %3d: %s  %.2f cycles/command\n", fixed, t.total == want ? "OK" : "WRONG", (double)cycles / n);
    return t.total != want;
}
