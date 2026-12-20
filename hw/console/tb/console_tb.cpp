// Test bench for the whole console (hw/console/rtl/pf8_console.sv): loads a
// program through the loader port, the way the PS will, runs it, and checks
// how it ends.
//
//   console_tb <program.bin> [-c max-cycles] [-s seed] [-b bad-accesses] [-x exit-code] [-t trace.vcd from to]
//
//   program.bin  a flat RV32 image, loaded at address 0 (P1-P3; carts in P4)
//   -c           fail after this many cycles (default 50 000 000)
//   -s           the value of the SEED register (default 1)
//   -b           the number of bad accesses the program makes on purpose
//                (default 0)
//   -x           the exit code the program should end with (default 0)
//   -t           write a waveform of cycles [from, to) (needs a --trace build)
//
// Debug text (DEBUG_CHAR) goes to stdout. The run passes if the program
// writes the expected exit code (-x, default 0) to EXIT and made exactly the expected number of bad accesses
// (-b); it fails on any other exit code or count, or at the cycle limit. An
// exception in the program shows as exit code 0xE000_0000 + mcause
// (sdk/console/crt0.S).
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "Vpf8_console.h"
#if VM_TRACE
#include "verilated_vcd_c.h"
#endif

static constexpr uint32_t kRamWords = 32768;   // 128 KB

int main(int argc, char **argv)
{
    const char *prog = nullptr, *trace = nullptr;
    long max_cycles = 50'000'000, trace_from = 0, trace_to = 0;
    uint32_t seed = 1, want_bad = 0, want_code = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-c") && i + 1 < argc) max_cycles = atol(argv[++i]);
        else if (!strcmp(argv[i], "-s") && i + 1 < argc) seed = (uint32_t)strtoul(argv[++i], nullptr, 0);
        else if (!strcmp(argv[i], "-b") && i + 1 < argc) want_bad = (uint32_t)strtoul(argv[++i], nullptr, 0);
        else if (!strcmp(argv[i], "-x") && i + 1 < argc) want_code = (uint32_t)strtoul(argv[++i], nullptr, 0);
        else if (!strcmp(argv[i], "-t") && i + 3 < argc) {
            trace = argv[++i];
            trace_from = atol(argv[++i]);
            trace_to = atol(argv[++i]);
        } else if (argv[i][0] != '-' && !prog) prog = argv[i];
        else {
            fprintf(stderr, "usage: %s <program.bin> [-c max-cycles] [-s seed] [-b bad] [-x code] [-t trace.vcd from to]\n", argv[0]);
            return 2;
        }
    }
    if (!prog) {
        fprintf(stderr, "usage: %s <program.bin> [-c max-cycles] [-s seed] [-b bad] [-x code] [-t trace.vcd from to]\n", argv[0]);
        return 2;
    }

    std::vector<uint32_t> image(kRamWords, 0);
    FILE *f = fopen(prog, "rb");
    if (!f) { perror(prog); return 2; }
    size_t bytes = fread(image.data(), 1, kRamWords * 4, f);
    bool too_big = fgetc(f) != EOF;
    fclose(f);
    if (too_big) { fprintf(stderr, "%s: bigger than program RAM (128 KB)\n", prog); return 2; }

    Vpf8_console t;
    long cyc = 0;
#if VM_TRACE
    VerilatedVcdC *vcd = nullptr;
    if (trace) {
        Verilated::traceEverOn(true);
        vcd = new VerilatedVcdC;
        t.trace(vcd, 99);
        vcd->open(trace);
    }
#else
    if (trace) fprintf(stderr, "not built with --trace; ignoring -t\n");
#endif
    auto edge = [&](int clk) {
        t.clk = clk;
        t.eval();
#if VM_TRACE
        if (vcd && cyc >= trace_from && cyc < trace_to) vcd->dump((uint64_t)(2 * cyc + (clk ? 1 : 0)));
#endif
    };
    auto cycle = [&] { edge(0); edge(1); cyc++; };

    // Reset: rst_n (and run) start high, rst_n falls, then the loader holds
    // the core in reset with run low while it loads (pf8_console.sv).
    t.rst_n = 1; t.run = 1; t.load_en = 0; t.load_cart = 0;
    t.seed = 0; t.boot_addr = 0;
    edge(0);
    t.rst_n = 0;
    for (int i = 0; i < 4; i++) cycle();
    t.run = 0;
    cycle();
    t.rst_n = 1;
    cycle();

    // Load: every word of program RAM, the program then zeros, so .bss
    // starts at zero.
    t.load_en = 1;
    for (uint32_t a = 0; a < kRamWords; a++) {
        t.load_addr = a;
        t.load_data = image[a];
        cycle();
    }
    t.load_en = 0;
    t.seed = seed;
    t.boot_addr = 0;
    t.run = 1;
    long load_cycles = cyc;

    auto start = std::chrono::steady_clock::now();
    bool exited = false;
    uint32_t code = 0;
    while (cyc - load_cycles < max_cycles) {
        cycle();
        if (t.debug_valid) putchar(t.debug_char);
        if (t.exit_valid) { exited = true; code = t.exit_code; break; }
    }
    double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    long ran = cyc - load_cycles;
#if VM_TRACE
    if (vcd) vcd->close();
#endif
    fflush(stdout);
    uint32_t bad = t.bad_access;
    printf("program %zu bytes, %ld cycles, exit 0x%x, %u bad accesses; %.0f cycles/s\n", bytes, ran,
           code, bad, ran / (secs > 0 ? secs : 1));
    if (!exited) printf("FAIL: no exit within %ld cycles\n", max_cycles);
    else if (code != want_code && code >= 0xE0000000u) printf("FAIL: exception, mcause %u\n", code & 0xFFFF);
    else if (code != want_code) printf("FAIL: exit code 0x%x, expected 0x%x\n", code, want_code);
    if (bad != want_bad) printf("FAIL: %u bad accesses, expected %u\n", bad, want_bad);
    return exited && code == want_code && bad == want_bad ? 0 : 1;
}
