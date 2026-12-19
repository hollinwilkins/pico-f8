// exp4 test bench: random VRAM, N random sprite-copy commands; checks VRAM
// against C and reports simulated cycles per second.   tb <copies> <n>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include "Vtop.h"
#include "Vtop___024root.h"
int main(int argc, char **argv)
{
    int copies = atoi(argv[1]), n = atoi(argv[2]), pushed = 0;
    static uint8_t want[65536];
    Vtop t;
    auto &mem = t.rootp->top__DOT__ram__DOT__mem;
    uint32_t r = 7;
    for (int i = 0; i < 65536; i++) { r ^= r << 13; r ^= r >> 17; r ^= r << 5; want[i] = mem[i] = (uint8_t)r; }
    auto nib = [&](int x, int y) { uint8_t b = want[y * 64 + x / 2]; return x & 1 ? b >> 4 : b & 15; };
    auto put = [&](int x, int y, int c) {
        uint8_t &b = want[0x6000 + y * 64 + x / 2];
        b = x & 1 ? (b & 0x0F) | (c << 4) : (b & 0xF0) | c;
    };
    auto next_cmd = [&] {
        r ^= r << 13; r ^= r >> 17; r ^= r << 5;
        int op = r % copies, size = 8, x0 = (r >> 8) % 120, y0 = (r >> 16) % 120;
        for (int y = 0; y < size; y++)
            for (int x = 0; x < size; x++) { int c = nib(op * 8 + x, y); if (c) put(x0 + x, y0 + y, c); }
        return (uint32_t)op << 24 | size << 16 | x0 << 8 | y0;
    };
    auto tick = [&] { t.clk = 0; t.eval(); t.clk = 1; t.eval(); };
    t.reset = 1; t.go = 0; t.push = 0;
    for (int k = 0; k < 3; k++) tick();
    t.reset = 0; t.go = 1;
    long cycles = 0;
    uint32_t pending = next_cmd();
    auto t0 = std::chrono::steady_clock::now();
    while (!t.done && cycles < 100000000) {
        t.push = pushed < n && !t.full;
        t.push_data = pending;
        t.eval();
        if (t.push) { pushed++; if (pushed < n) pending = next_cmd(); }
        tick(); cycles++;
    }
    double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    int bad = 0;
    for (int i = 0; i < 65536; i++) bad += mem[i] != want[i];
    printf("copies=%d n=%d %s: %ld cycles (%.1f per command), %.3f s, %.2f M cycles/s\n", copies, n,
           bad ? "WRONG" : "OK", cycles, (double)cycles / n, secs, cycles / secs / 1e6);
    return bad != 0;
}
