// exp3 test bench: random VRAM, run one drawing loop, compare every byte
// with the same operation done in C.   tb <mode> x0 y0 x1 y1 [sx sy]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "Vtop.h"
#include "Vtop___024root.h"

int main(int argc, char **argv)
{
    const char *mode = argv[1];
    int x0 = atoi(argv[2]), y0 = atoi(argv[3]), x1 = atoi(argv[4]), y1 = atoi(argv[5]);
    int sx = argc > 7 ? atoi(argv[6]) : 0, sy = argc > 7 ? atoi(argv[7]) : 0, col = 9;
    static uint8_t want[65536];
    Vtop t;
    auto &mem = t.rootp->top__DOT__ram__DOT__mem;
    uint32_t r = 7;
    for (int i = 0; i < 65536; i++) {
        r ^= r << 13; r ^= r >> 17; r ^= r << 5;
        want[i] = (uint8_t)r;
        mem[i] = want[i];
    }
    auto nib = [&](int base, int x, int y) { uint8_t b = want[base + y * 64 + x / 2]; return x & 1 ? b >> 4 : b & 15; };
    auto put = [&](int x, int y, int c) {
        uint8_t &b = want[0x6000 + y * 64 + x / 2];
        b = x & 1 ? (b & 0x0F) | (c << 4) : (b & 0xF0) | c;
    };
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) {
            if (!strcmp(mode, "fill8")) want[y * 128 + x] = col;
            else if (!strcmp(mode, "fill4")) put(x, y, col);
            else { int c = nib(0, sx + x - x0, sy + y - y0); if (c) put(x, y, c); }
        }
    auto tick = [&] { t.clk = 0; t.eval(); t.clk = 1; t.eval(); };
    t.reset = 1; t.go = 0;
    for (int k = 0; k < 3; k++) tick();
    t.reset = 0;
    t.x0 = x0; t.y0 = y0; t.x1 = x1; t.y1 = y1; t.sx = sx; t.sy = sy; t.col = col; t.go = 1;
    long cycles = 0;
    while (!t.done && cycles < 10000000) { tick(); cycles++; }
    int bad = 0;
    for (int i = 0; i < 65536; i++) bad += mem[i] != want[i];
    int px = (x1 - x0) * (y1 - y0);
    printf("%-5s %3dx%-3d %s  %7ld cycles  %.2f cycles/pixel\n", mode, x1 - x0, y1 - y0,
           bad ? "WRONG" : "OK", cycles, (double)cycles / px);
    return bad != 0;
}
