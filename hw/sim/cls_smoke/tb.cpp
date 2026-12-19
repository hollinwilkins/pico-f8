// Test bench for the smoke-test design (cls.py): runs it with one colour,
// models its screen memory, and writes the screen as a frame file
// (tools/pf8frame format) so it can be compared with the reference model.
//
//   cls_smoke_tb <colour> <out.frames>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

#include "Vcls.h"

int main(int argc, char **argv)
{
    if (argc != 3) {
        std::fprintf(stderr, "usage: %s <colour> <out.frames>\n", argv[0]);
        return 2;
    }
    static uint8_t screen[8192];
    Vcls top;
    auto tick = [&] {
        top.clk = 0;
        top.eval();
        top.clk = 1;
        top.eval();
    };

    top.reset = 1;
    top.go = 0;
    for (int i = 0; i < 3; i++) tick();
    top.reset = 0;
    top.col = std::atoi(argv[1]) & 0x0F;
    top.go = 1;

    // seq_mem model: a read or write finishes one cycle after content_en.
    long cycles = 0;
    while (!top.done && cycles < 100000) {
        bool en = top.screen_content_en, we = top.screen_write_en;
        unsigned addr = top.screen_addr0;
        uint8_t data = top.screen_write_data;
        tick();
        cycles++;
        if (en && we) screen[addr & 8191] = data;
        top.screen_done = en;
        top.screen_read_data = screen[addr & 8191];
        top.eval();
    }
    if (!top.done) {
        std::fprintf(stderr, "design did not finish\n");
        return 1;
    }
    std::printf("cleared in %ld cycles (%.2f cycles per byte)\n", cycles, cycles / 8192.0);

    // Two pixels per byte, low nibble = left pixel.
    static uint8_t frame[128 * 128];
    for (int i = 0; i < 8192; i++) {
        frame[i * 2] = screen[i] & 0x0F;
        frame[i * 2 + 1] = screen[i] >> 4;
    }
    FILE *f = std::fopen(argv[2], "wb");
    if (!f || std::fwrite(frame, 1, sizeof frame, f) != sizeof frame) return 1;
    std::fclose(f);
    return 0;
}
